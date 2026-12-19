#include "analyzer.h"

#include <math.h>
#include <string.h>

namespace audio
{
    namespace
    {
        constexpr float TAU = 6.2831853f;
        constexpr float FULL_SCALE = 2048;    // amplitude of a sine filling the 12-bit ADC
        constexpr float WINDOW_RMS = 0.6124f; // sqrt(3/8): a Hann window keeps this much of a signal
        constexpr float RELEASE_DB_S = 4;     // how fast the loudest-lately falls after a loud part
        constexpr float GATE_SOFT_DB = 4;     // fade in over this much above the gate
        constexpr float BEAT_MIN_S = 0.2f;    // at most 300 beats a minute
        constexpr float HIT_MIN_S = 0.06f;    // and 1000 hits
        constexpr float KICK_SHARE_DB = 12;   // a beat's kick range is at most this far below the whole input
        constexpr float KICK_NEAR_DB = 6;     // and this far below the loudest kicks lately
        constexpr float CENTROID_S = 0.3f;    // smoothing of the centroid
        // MilkDrop's timings for rel and att: att rises in 45 ms and falls
        // in 100 ms; the average they're against takes a few seconds.
        constexpr float ATT_RISE_S = 0.045f, ATT_FALL_S = 0.1f, REL_AVG_S = 2.5f;
        // For quiet: the loudness now (over a second, so drums don't count
        // as breaks), against the usual loudness: that rises to a louder part
        // in 4 s and falls over 30 s. Quiet starts QUIET_FROM_DB below the
        // usual and is full QUIET_RANGE_DB further. Tuned on recordings of
        // the mic: 0 through loud parts, 0.2 to 0.4 in quieter ones.
        constexpr float SHORT_S = 1.0f, USUAL_RISE_S = 4, USUAL_FALL_S = 30;
        constexpr float QUIET_FROM_DB = 4, QUIET_RANGE_DB = 8;

        constexpr float F_LO = 40, F_HI = 10000;

        float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
        // How far an exponential follower moves towards its target in dt.
        float toward(float dt, float tau) { return 1 - expf(-dt / tau); }
        float toDb(float amp) { return 20 * log10f(amp / FULL_SCALE + 1e-9f); }
        // The amplitude of a sine with this much power in the FFT.
        float ampOf(float power) { return 2 * sqrtf(power) / (FFT_SIZE * WINDOW_RMS); }
    }

    void Analyzer::Ref::update(float db, float dt)
    {
        peak = db > peak ? db : peak - RELEASE_DB_S * dt;
    }

    float Analyzer::Ref::norm(float db, float range) const
    {
        return clamp01((db - peak + range) / range);
    }

    void Analyzer::begin(float sampleRate)
    {
        rate = sampleRate;
        for (int i = 0; i < FFT_SIZE; i++)
            window[i] = 0.5f - 0.5f * cosf(TAU * i / FFT_SIZE);
        for (int k = 0; k < FFT_SIZE / 2; k++)
        {
            cosT[k] = cosf(TAU * k / FFT_SIZE);
            sinT[k] = sinf(TAU * k / FFT_SIZE);
        }

        float binHz = rate / FFT_SIZE;
        auto bin = [binHz](float hz)
        {
            int k = (int)lroundf(hz / binHz);
            return k < 1 ? 1 : k > FFT_SIZE / 2 ? FFT_SIZE / 2 : k;
        };

        // Log-spaced bands, each at least one bin wide (the low ones are just that).
        float hi = fminf(F_HI, rate * 0.45f);
        edge[0] = bin(F_LO);
        for (int b = 1; b <= NUM_BANDS; b++)
        {
            int e = bin(F_LO * powf(hi / F_LO, (float)b / NUM_BANDS));
            edge[b] = e > edge[b - 1] ? e : edge[b - 1] + 1;
            if (edge[b] > FFT_SIZE / 2)
                edge[b] = FFT_SIZE / 2;
        }
        for (int b = 0; b < NUM_BANDS; b++)
        {
            float centre = binHz * sqrtf((float)edge[b] * edge[b + 1]);
            octaves[b] = fmaxf(0, log2f(centre / 250));
        }

        bassLo = bin(F_LO);
        bassHi = bin(250);
        midHi = bin(2000);
        gateLo = bin(100);
        gateHi = midHi;
        trebleHi = bin(hi);
        kickLo = 1;
        kickHi = bin(150);
        if (kickHi <= kickLo)
            kickHi = kickLo + 1;

        for (int t = 0; t < HISTORY; t++)
        {
            kickHist[t] = trebleHist[t] = -100;
            for (int b = 0; b < NUM_BANDS; b++)
                bandHist[t][b] = -100;
        }
    }

    bool Analyzer::push(const uint16_t *samples, int n)
    {
        bool updated = false;
        for (int i = 0; i < n; i++)
        {
            ring[fill++] = samples[i];
            if (fill == FFT_SIZE)
            {
                analyse();
                memmove(ring, ring + HOP, (FFT_SIZE - HOP) * sizeof(float));
                fill = FFT_SIZE - HOP;
                updated = true;
            }
        }
        return updated;
    }

    // In-place radix-2 FFT of re/im.
    void Analyzer::fft()
    {
        for (int i = 1, j = 0; i < FFT_SIZE; i++)
        {
            int bit = FFT_SIZE >> 1;
            for (; j & bit; bit >>= 1)
                j ^= bit;
            j ^= bit;
            if (i < j)
            {
                float t = re[i];
                re[i] = re[j];
                re[j] = t;
                t = im[i];
                im[i] = im[j];
                im[j] = t;
            }
        }
        for (int len = 2; len <= FFT_SIZE; len <<= 1)
        {
            int step = FFT_SIZE / len;
            for (int i = 0; i < FFT_SIZE; i += len)
                for (int k = 0; k < len / 2; k++)
                {
                    float wr = cosT[k * step], wi = -sinT[k * step];
                    int a = i + k, b = a + len / 2;
                    float xr = re[b] * wr - im[b] * wi;
                    float xi = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - xr;
                    im[b] = im[a] - xi;
                    re[a] += xr;
                    im[a] += xi;
                }
        }
    }

    // Power in bins [lo, hi), once analyse() has left it in re[].
    float Analyzer::sumBins(int lo, int hi) const
    {
        float s = 0;
        for (int k = lo; k < hi; k++)
            s += re[k];
        return s;
    }

    void Analyzer::analyse()
    {
        const float dt = HOP / rate;
        const float range = tuning.rangeDb > 1 ? tuning.rangeDb : 1;

        // The mic's output sits at about half the supply: take that off.
        float mean = 0;
        for (int i = 0; i < FFT_SIZE; i++)
            mean += ring[i];
        mean /= FFT_SIZE;
        float sq = 0;
        for (int i = 0; i < FFT_SIZE; i++)
        {
            float x = ring[i] - mean;
            sq += x * x;
            re[i] = x * window[i];
            im[i] = 0;
        }
        float wholeDb = toDb(sqrtf(sq / FFT_SIZE) * sqrtf(2));

        fft();
        for (int k = 0; k < FFT_SIZE / 2; k++)
            re[k] = re[k] * re[k] + im[k] * im[k]; // power, from here on

        // The gate listens from 100 Hz to 2 kHz: where music is loud, and
        // the MAX9814's hiss (mostly treble) and mains hum are not.
        float inputDb = toDb(ampOf(sumBins(gateLo, gateHi)));
        out.inputDb = inputDb;

        // 0 in silence, rising to 1 just above the gate: noise stays dark.
        float g = clamp01((inputDb - tuning.gateDb) / GATE_SOFT_DB);
        bool active = g > 0;

        if (active)
            levelRef.update(wholeDb, dt);
        out.level = g * levelRef.norm(wholeDb, range);

        float bandDb[NUM_BANDS];
        float loudest = -200;
        for (int b = 0; b < NUM_BANDS; b++)
        {
            bandDb[b] = toDb(ampOf(sumBins(edge[b], edge[b + 1]))) + tuning.tiltDb * octaves[b];
            loudest = fmaxf(loudest, bandDb[b]);
        }
        if (active)
            bandRef.update(loudest, dt);
        for (int b = 0; b < NUM_BANDS; b++)
            out.bands[b] = g * bandRef.norm(bandDb[b], range);

        float bassDb = toDb(ampOf(sumBins(bassLo, bassHi)));
        float midDb = toDb(ampOf(sumBins(bassHi, midHi)));
        float trebleDb = toDb(ampOf(sumBins(midHi, trebleHi)));
        if (active)
        {
            bassRef.update(bassDb, dt);
            midRef.update(midDb, dt);
            trebleRef.update(trebleDb, dt);
        }
        out.bass = g * bassRef.norm(bassDb, range);
        out.mid = g * midRef.norm(midDb, range);
        out.treble = g * trebleRef.norm(trebleDb, range);

        // MilkDrop's rel and att.
        const float rangeDb[3] = {bassDb, midDb, trebleDb};
        for (int r = 0; r < 3; r++)
        {
            float amp = powf(10, rangeDb[r] / 20);
            avg[r] += (amp - avg[r]) * toward(dt, amp > avg[r] ? ATT_RISE_S : ATT_FALL_S);
            if (active)
                longAvg[r] = longAvg[r] > 0 ? longAvg[r] + (amp - longAvg[r]) * toward(dt, REL_AVG_S) : amp;
            float usual = longAvg[r] > 1e-6f ? longAvg[r] : 1e-6f;
            out.rel[r] = g * amp / usual;
            out.att[r] = g * avg[r] / usual;
        }

        // Quiet: how far the loudness now is below the usual.
        float power = powf(10, wholeDb / 10);
        float shortPower = powf(10, shortDb / 10);
        shortPower += (power - shortPower) * toward(dt, SHORT_S);
        shortDb = 10 * log10f(shortPower + 1e-12f);
        if (active && usualDb < -90) // the first sound: start from there
            usualDb = shortDb;
        else if (active)
            usualDb += (shortDb - usualDb) * toward(dt, shortDb > usualDb ? USUAL_RISE_S : USUAL_FALL_S);
        out.quiet = 1 - g * (1 - clamp01((usualDb - shortDb - QUIET_FROM_DB) / QUIET_RANGE_DB));

        // Centroid: where the spectrum's weight sits, as shown in the bands.
        float num = 0, den = 0;
        for (int b = 0; b < NUM_BANDS; b++)
        {
            num += b * out.bands[b];
            den += out.bands[b];
        }
        if (den > 0.01f)
            out.centroid += (num / den / (NUM_BANDS - 1) - out.centroid) * (1 - expf(-dt / CENTROID_S));

        // Jumps: how far each thing rose above its lowest in the last few
        // frames. A note held, or a bass line, stays level; a drum jumps.
        // above: how far it is above the loudest of the last HISTORY frames.
        const int slot = histPos++ % HISTORY;
        auto jump = [slot](float *hist, int stride, float now, float *above = nullptr)
        {
            float lo = 1e9f, hi = -1e9f;
            for (int t = 1; t <= HISTORY; t++)
            {
                float h = hist[((slot - t + HISTORY) % HISTORY) * stride];
                if (t <= RISE)
                    lo = fminf(lo, h);
                hi = fmaxf(hi, h);
            }
            hist[slot * stride] = now;
            if (above)
                *above = now - hi;
            return now - lo;
        };

        // Each band, as long as it is loud enough to show, and only for a new
        // attack: a low band wobbles a lot while a kick dies away.
        for (int b = 0; b < NUM_BANDS; b++)
        {
            float above;
            float rise = jump(&bandHist[0][b], NUM_BANDS, bandDb[b], &above);
            out.flux[b] = g * clamp01(out.bands[b] * 2) * clamp01(1 + above / 3) *
                          clamp01((rise - 0.5f * tuning.beatDb) / tuning.beatDb);
        }

        // Beats: the kick drum's range, carrying a good share of the sound
        // (not just noise down there).
        float kickDb = toDb(ampOf(sumBins(kickLo, kickHi)));
        float kickRise = jump(kickHist, 1, kickDb);
        sinceBeat += dt;
        if (active)
            kickRef.update(kickDb, dt);
        // Rising fast, carrying a good share of the sound, and nearly as
        // loud as the loudest kicks lately: not a bass note in between.
        if (beatArmed && g > 0.5f && kickRise > tuning.beatDb && kickDb > wholeDb - KICK_SHARE_DB &&
            kickDb > kickRef.peak - KICK_NEAR_DB && sinceBeat > BEAT_MIN_S)
        {
            out.beats++;
            out.beatStrength = clamp01(kickRise / (3 * tuning.beatDb));
            beatArmed = false;
            sinceBeat = 0;
        }
        else if (kickRise < tuning.beatDb * 0.5f)
            beatArmed = true;

        // Hits: the treble (hi-hats, snares, claps), loud enough against the
        // treble of the last few seconds.
        float trebleRise = jump(trebleHist, 1, trebleDb);
        sinceHit += dt;
        if (hitArmed && g > 0.5f && trebleRise > tuning.beatDb && out.treble > 0.5f && sinceHit > HIT_MIN_S)
        {
            out.hits++;
            out.hitStrength = clamp01(trebleRise / (3 * tuning.beatDb));
            hitArmed = false;
            sinceHit = 0;
        }
        else if (trebleRise < tuning.beatDb * 0.5f)
            hitArmed = true;
    }

    void PairOrder::fix(uint16_t *s, int n)
    {
        // Steps across each pair boundary: as they are (1 -> 2), and as they
        // would be swapped (0 -> 3). The wrong order steps over three samples.
        float a = 0, c = 0;
        for (int i = 0; i + 3 < n; i += 2)
        {
            float d1 = (float)s[i + 2] - s[i + 1], d3 = (float)s[i + 3] - s[i];
            a += d1 * d1;
            c += d3 * d3;
        }
        asIs = asIs * 0.99f + a;
        crossed = crossed * 0.99f + c;
        if (crossed < asIs * 0.5f)
            swap = true;
        else if (asIs < crossed * 0.5f)
            swap = false;

        if (swap)
            for (int i = 0; i + 1 < n; i += 2)
            {
                uint16_t t = s[i];
                s[i] = s[i + 1];
                s[i + 1] = t;
            }
    }
}
