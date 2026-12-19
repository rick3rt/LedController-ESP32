#pragma once

#include <stdint.h>

// Turns raw microphone samples into what the effects use: loudness, a
// spectrum, bass / mid / treble, beats (kicks) and hits (hi-hats, snares). Plain C++ without the ESP32, so it
// can be tried out on a PC.
//
// Levels are in dB against a sine filling the whole ADC range (0 dB). Most
// outputs are 0..1 against the loudest of the last few seconds (automatic
// gain), so the effects look the same at any volume. The MAX9814 adds its own
// gain control in front of that.

namespace audio
{
    constexpr int FFT_SIZE = 512; // samples per analysis: 25.6 ms at 20 kHz
    constexpr int HOP = 128;      // new samples between analyses: every 6.4 ms at 20 kHz
    constexpr int NUM_BANDS = 16; // spectrum bands, 40 Hz .. 10 kHz, log spaced

    struct Tuning
    {
        float gateDb = -19; // input (100 Hz..2 kHz) quieter than this is silence: everything goes dark
        float rangeDb = 30; // levels this far below the recent loudest show as 0
        float beatDb = 11;  // how far the kick range (or the treble, for hits) has to jump within ~50 ms
        float tiltDb = 3;   // spectrum boost per octave above 250 Hz (music has little treble)
    };

    struct Features
    {
        float level = 0;                     // overall loudness 0..1
        float bands[NUM_BANDS] = {};         // spectrum, low to high, 0..1
        float bass = 0, mid = 0, treble = 0; // 0..1, each against its own recent loudest
        float centroid = 0;                  // 0 dull / bassy .. 1 bright / sharp
        float flux[NUM_BANDS] = {};          // how much each band just jumped, 0..1: hits band by band
        uint32_t beats = 0;                  // counts up on every beat (kick drum)
        float beatStrength = 0;              // of the latest beat, 0..1
        uint32_t hits = 0;                   // counts up on every hit in the treble: hi-hats, snares, claps
        float hitStrength = 0;               // of the latest hit, 0..1
        float inputDb = -100;                // input level from 100 Hz to 2 kHz, to set the gate by

        // Bass, mid and treble the way MilkDrop hears them: each against its
        // own average of the last few seconds, so 1 is as loud as usual, 2
        // twice that. Steady sound, noise too, sits at 1: only what changes
        // moves. rel is now, att a little smoothed, for things that glide.
        float rel[3] = {}, att[3] = {}; // [Range]
        // 0 while the music is as loud as it has been lately, rising to 1
        // as it gets quieter (a break, a quiet intro) and in silence.
        float quiet = 1;
    };
    enum Range : uint8_t
    {
        BASS,
        MID,
        TREBLE
    };

    // Puts each pair of samples from the ESP32's I2S ADC in the right order.
    // Depending on the chip and driver they can arrive swapped (1 0 3 2 ...),
    // which would mirror the sound into the treble. Music, with most of its
    // energy far below a quarter of the sample rate, changes little from one
    // sample to the next, so the right order is the one with the smaller steps
    // between pairs: measured all along, changed once it's clear.
    class PairOrder
    {
    public:
        void fix(uint16_t *samples, int n);
        bool swapped() const { return swap; }

    private:
        float asIs = 0, crossed = 0; // step energy each way, leaky sums
        bool swap = false;
    };

    class Analyzer
    {
    public:
        Tuning tuning;

        // Call again when the sample rate turns out to be different.
        void begin(float sampleRate);
        // Raw 12-bit ADC samples, any number. True when features() changed.
        bool push(const uint16_t *samples, int n);
        const Features &features() const { return out; }

    private:
        // The loudest level lately: follows a peak at once, then falls slowly.
        struct Ref
        {
            float peak = -30;
            void update(float db, float dt);
            float norm(float db, float range) const;
        };

        void analyse();
        void fft();
        float sumBins(int lo, int hi) const;

        float rate = 20000;
        float ring[FFT_SIZE];
        int fill = 0;
        float re[FFT_SIZE], im[FFT_SIZE];
        float window[FFT_SIZE];
        float cosT[FFT_SIZE / 2], sinT[FFT_SIZE / 2];

        // FFT bins, as [lo, hi) ranges
        int edge[NUM_BANDS + 1];
        float octaves[NUM_BANDS]; // above 250 Hz, for the tilt
        int bassLo, bassHi, midHi, trebleHi, kickLo, kickHi, gateLo, gateHi;

        Ref levelRef, bandRef, bassRef, midRef, trebleRef, kickRef;
        float avg[3] = {}, longAvg[3] = {}; // amplitudes, for rel and att
        float shortDb = -100, usualDb = -100; // for quiet
        // Recent frames, to see how far something just jumped: the rise is
        // from the lowest of the last RISE frames (51 ms at 20 kHz), and a
        // band's jump only counts above the loudest of all HISTORY (102 ms).
        static constexpr int RISE = 8, HISTORY = 16;
        float kickHist[HISTORY], trebleHist[HISTORY], bandHist[HISTORY][NUM_BANDS];
        uint8_t histPos = 0;
        float sinceBeat = 1, sinceHit = 1;
        bool beatArmed = true, hitArmed = true;
        Features out;
    };
}
