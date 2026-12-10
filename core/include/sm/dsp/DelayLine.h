// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace sm::dsp
{

/**
 * Mono delay line with a power-of-two buffer. Write one sample per tick with push(), then read
 * any number of taps behind it. prepare() allocates; nothing else does.
 */
class DelayLine
{
public:
    void prepare(size_t maxDelaySamples)
    {
        size_t size = 4;
        while (size < maxDelaySamples + 4)
            size <<= 1;
        buffer.assign(size, 0.0f);
        mask = size - 1;
        writePos = 0;
    }

    void reset() noexcept
    {
        std::fill(buffer.begin(), buffer.end(), 0.0f);
        writePos = 0;
    }

    void push(float x) noexcept
    {
        writePos = (writePos + 1) & mask;
        buffer[writePos] = x;
    }

    /** The sample pushed `delay` ticks ago (0 = the latest). */
    float read(size_t delay) const noexcept { return buffer[(writePos - delay) & mask]; }

    /** Linear interpolation between taps; delay >= 0. */
    float readLinear(double delay) const noexcept
    {
        const auto i = static_cast<size_t>(delay);
        const auto f = static_cast<float>(delay - static_cast<double>(i));
        const float a = read(i), b = read(i + 1);
        return a + f * (b - a);
    }

    /** Cubic Hermite interpolation; delay >= 1. Smoother than linear for modulated delays. */
    float readCubic(double delay) const noexcept
    {
        const auto i = static_cast<size_t>(delay);
        const auto f = static_cast<float>(delay - static_cast<double>(i));
        const float ym1 = read(i - 1), y0 = read(i), y1 = read(i + 1), y2 = read(i + 2);
        const float c1 = 0.5f * (y1 - ym1);
        const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
        const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
        return ((c3 * f + c2) * f + c1) * f + y0;
    }

private:
    std::vector<float> buffer = std::vector<float>(4, 0.0f);
    size_t mask = 3;
    size_t writePos = 0;
};

} // namespace sm::dsp
