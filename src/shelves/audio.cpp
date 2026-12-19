#include "audio.h"
#include "config.h"
#include "settings.h"

#include <Arduino.h>
#include <atomic>
#include <driver/adc.h>
#include <driver/i2s.h>
#include <esp_timer.h>

namespace
{
    constexpr i2s_port_t PORT = I2S_NUM_0;

    constexpr adc1_channel_t adcChannel(int pin)
    {
        switch (pin)
        {
        case 36: return ADC1_CHANNEL_0;
        case 37: return ADC1_CHANNEL_1;
        case 38: return ADC1_CHANNEL_2;
        case 39: return ADC1_CHANNEL_3;
        case 32: return ADC1_CHANNEL_4;
        case 33: return ADC1_CHANNEL_5;
        case 34: return ADC1_CHANNEL_6;
        case 35: return ADC1_CHANNEL_7;
        default: return ADC1_CHANNEL_MAX;
        }
    }
    constexpr adc1_channel_t MIC_CHANNEL = adcChannel(MIC_PIN);
    static_assert(MIC_CHANNEL != ADC1_CHANNEL_MAX, "MIC_PIN must be an ADC1 pin, 32..39: ADC2 doesn't work alongside WiFi");

    audio::Analyzer analyzer; // big: kept off the task's stack
    audio::PairOrder order;

    // Shared with the other tasks, under mux.
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    audio::Features latest;
    audio::Features unread; // merged since the last read()
    bool taken = true;
    audio::Status micStatus{MIC_SAMPLE_RATE, 0, 0, false};

    // Raw samples for the network task: written here, read there. Only
    // takes the memory once someone asks for them.
    constexpr uint32_t RAW_SIZE = 16384; // 0.8 s
    uint16_t *rawRing = nullptr;
    std::atomic<uint32_t> rawWritten{0};
    std::atomic<bool> rawOn{false};
    uint32_t rawRead = 0; // the reader's alone

    void check(esp_err_t err, const char *what)
    {
        if (err != ESP_OK)
            Serial.printf("Microphone: %s failed: %s\n", what, esp_err_to_name(err));
    }

    void startI2s()
    {
        i2s_config_t cfg = {};
        cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_ADC_BUILT_IN);
        cfg.sample_rate = MIC_SAMPLE_RATE;
        cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
        cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
        cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
        cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
        cfg.dma_buf_count = 8; // 51 ms: room for the task to be held up a while
        cfg.dma_buf_len = audio::HOP;
        cfg.use_apll = false;
        check(i2s_driver_install(PORT, &cfg, 0, nullptr), "i2s_driver_install");
        check(i2s_set_adc_mode(ADC_UNIT_1, MIC_CHANNEL), "i2s_set_adc_mode");
        check(adc1_config_width(ADC_WIDTH_BIT_12), "adc1_config_width");
        check(adc1_config_channel_atten(MIC_CHANNEL, ADC_ATTEN_DB_12), "adc1_config_channel_atten"); // 0..~3.1 V
        check(i2s_adc_enable(PORT), "i2s_adc_enable");
    }

    // Levels: the highest of the two. The rest: the newest.
    void merge(audio::Features &into, const audio::Features &f)
    {
        audio::Features m = f;
        m.level = max(into.level, f.level);
        m.bass = max(into.bass, f.bass);
        m.mid = max(into.mid, f.mid);
        m.treble = max(into.treble, f.treble);
        for (int b = 0; b < audio::NUM_BANDS; b++)
        {
            m.bands[b] = max(into.bands[b], f.bands[b]);
            m.flux[b] = max(into.flux[b], f.flux[b]);
        }
        for (int r = 0; r < 3; r++)
        {
            m.rel[r] = max(into.rel[r], f.rel[r]);
            m.att[r] = max(into.att[r], f.att[r]);
        }
        into = m;
    }

    void publish(const audio::Features &f)
    {
        portENTER_CRITICAL(&mux);
        latest = f;
        if (taken)
            unread = f;
        else
            merge(unread, f);
        taken = false;
        portEXIT_CRITICAL(&mux);
    }

    void task(void *)
    {
        static uint16_t buf[audio::HOP];
        float rate = MIC_SAMPLE_RATE;
        analyzer.begin(rate);

        int64_t countSince = esp_timer_get_time(), rangeSince = countSince;
        uint32_t counted = 0;
        uint16_t lo = 4095, hi = 0;

        for (;;)
        {
            size_t bytes = 0;
            i2s_read(PORT, buf, sizeof(buf), &bytes, portMAX_DELAY);
            int n = bytes / sizeof(buf[0]);

            // The ADC puts its channel number in the top 4 bits.
            for (int i = 0; i < n; i++)
            {
                buf[i] &= 0x0FFF;
                lo = min(lo, buf[i]);
                hi = max(hi, buf[i]);
            }
            order.fix(buf, n);
            if (rawOn.load(std::memory_order_acquire))
            {
                uint32_t w = rawWritten.load(std::memory_order_relaxed);
                for (int i = 0; i < n; i++)
                    rawRing[(w + i) % RAW_SIZE] = buf[i];
                rawWritten.store(w + n, std::memory_order_release);
            }

            // The I2S clock only gets close to the rate asked for: measure it,
            // and give the analysis the real one so its bands sit right.
            int64_t now = esp_timer_get_time();
            counted += n;
            if (now - countSince >= 2000000)
            {
                float measured = counted * 1e6f / (now - countSince);
                counted = 0;
                countSince = now;
                if (fabsf(measured - rate) > rate * 0.03f)
                {
                    rate = measured;
                    analyzer.begin(rate);
                }
                portENTER_CRITICAL(&mux);
                micStatus.sampleRate = measured;
                portEXIT_CRITICAL(&mux);
            }
            if (now - rangeSince >= 500000)
            {
                portENTER_CRITICAL(&mux);
                micStatus.rawMin = lo;
                micStatus.rawMax = hi;
                micStatus.swapped = order.swapped();
                portEXIT_CRITICAL(&mux);
                lo = 4095;
                hi = 0;
                rangeSince = now;
            }

            analyzer.tuning.gateDb = settings::get(settings::GATE);
            analyzer.tuning.rangeDb = settings::get(settings::RANGE);
            analyzer.tuning.beatDb = settings::get(settings::BEAT);
            analyzer.tuning.tiltDb = settings::get(settings::TILT);
            if (analyzer.push(buf, n))
                publish(analyzer.features());
        }
    }
}

namespace audio
{
    void begin()
    {
        startI2s();
        // Core 0, beside WiFi: core 1 is the LEDs' alone (main.cpp). It
        // mostly waits for the DMA, which holds 51 ms of sound.
        xTaskCreatePinnedToCore(task, "audio", 4096, nullptr, 5, nullptr, 0);
    }

    Features read()
    {
        portENTER_CRITICAL(&mux);
        Features f = taken ? latest : unread;
        taken = true;
        portEXIT_CRITICAL(&mux);
        return f;
    }

    Features peek()
    {
        portENTER_CRITICAL(&mux);
        Features f = latest;
        portEXIT_CRITICAL(&mux);
        return f;
    }

    Status status()
    {
        portENTER_CRITICAL(&mux);
        Status s = micStatus;
        portEXIT_CRITICAL(&mux);
        return s;
    }

    void streamRaw(bool on)
    {
        if (on && !rawRing)
            rawRing = (uint16_t *)malloc(RAW_SIZE * sizeof(uint16_t));
        if (on && !rawRing)
            return; // no room
        if (on && !rawOn)
            rawRead = rawWritten.load(std::memory_order_acquire);
        rawOn.store(on, std::memory_order_release);
    }

    int readRaw(uint16_t *dst, int max, int min, uint32_t *first)
    {
        if (!rawRing)
            return 0;
        uint32_t w = rawWritten.load(std::memory_order_acquire);
        if (w - rawRead > RAW_SIZE - 512) // fell behind: skip to recent ones
            rawRead = w - RAW_SIZE / 2;
        int n = (int)(w - rawRead);
        if (n < min)
            return 0;
        if (n > max)
            n = max;
        *first = rawRead;
        for (int i = 0; i < n; i++)
            dst[i] = rawRing[(rawRead + i) % RAW_SIZE];
        rawRead += n;
        return n;
    }
}
