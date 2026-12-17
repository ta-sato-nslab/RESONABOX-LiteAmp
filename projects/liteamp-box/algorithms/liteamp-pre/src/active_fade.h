#pragma once
#include <stdint.h>

// A new target starts a full 12 ms linear ramp from the current gain.
struct ActiveFade {
    float gain, start, destination;
    uint32_t length, elapsed;

    void init(float sample_rate, float initial)
    {
        length = static_cast<uint32_t>(sample_rate * 0.012f + 0.5f);
        if (length == 0u) length = 1u;
        gain = start = destination = initial;
        elapsed = length;
    }

    void target(float value)
    {
        if (value == destination) return;
        start = gain;
        destination = value;
        elapsed = 0u;
    }

    float next()
    {
        if (elapsed < length) {
            ++elapsed;
            gain = elapsed == length ? destination
                : start + (destination - start) * (static_cast<float>(elapsed) / static_cast<float>(length));
        }
        return gain;
    }

    bool silent() const { return destination == 0.0f && gain == 0.0f; }
};
