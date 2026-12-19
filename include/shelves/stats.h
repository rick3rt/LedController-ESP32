#pragma once

#include <atomic>
#include <stdint.h>

// How the LEDs keep up, for the app: frames shown in the last second, and
// the slowest of them. A slow frame means the LED output was held up.
namespace stats
{
    inline std::atomic<uint16_t> fps{0};
    inline std::atomic<uint16_t> slowestMs{0};
}
