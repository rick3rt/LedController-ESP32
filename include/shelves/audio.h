#pragma once

#include "analyzer.h"

// The microphone: a MAX9814 on an ADC1 pin, sampled by the I2S peripheral
// into DMA buffers, analysed on a task of its own on core 0.

namespace audio
{
    struct Status
    {
        float sampleRate; // measured, samples a second
        uint16_t rawMin, rawMax; // ADC readings over the last half second, 0..4095
        bool swapped;            // the ADC's samples arrive in swapped pairs (PairOrder)
    };

    void begin();

    // For the render loop: the features since the last call. Levels are the
    // highest since then, so a short peak between two frames still shows.
    Features read();
    // For the app: the latest features, without taking them.
    Features peek();
    Status status();
}
