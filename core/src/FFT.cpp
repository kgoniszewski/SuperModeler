// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/FFT.h"

#include <cassert>
#include <cmath>
#include <numbers>
#include <utility>

namespace sm::dsp
{

void FFT::prepare(int size)
{
    assert(size > 1 && (size & (size - 1)) == 0);
    n = size;

    int bits = 0;
    while ((1 << bits) < n)
        ++bits;

    bitReverse.resize(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i)
    {
        int r = 0;
        for (int b = 0; b < bits; ++b)
            r |= ((i >> b) & 1) << (bits - 1 - b);
        bitReverse[static_cast<size_t>(i)] = r;
    }

    twiddles.resize(static_cast<size_t>(n / 2));
    for (int k = 0; k < n / 2; ++k)
        twiddles[static_cast<size_t>(k)] = std::polar(1.0, -2.0 * std::numbers::pi * k / n);
}

void FFT::transform(std::complex<double>* data, bool inverse) const noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const int r = bitReverse[static_cast<size_t>(i)];
        if (r > i)
            std::swap(data[i], data[r]);
    }

    for (int len = 2; len <= n; len <<= 1)
    {
        const int half = len / 2;
        const int step = n / len;
        for (int start = 0; start < n; start += len)
        {
            for (int k = 0; k < half; ++k)
            {
                auto w = twiddles[static_cast<size_t>(k * step)];
                if (inverse)
                    w = std::conj(w);
                const auto u = data[start + k];
                const auto v = data[start + k + half] * w;
                data[start + k] = u + v;
                data[start + k + half] = u - v;
            }
        }
    }
}

void FFT::forward(std::complex<double>* data) const noexcept
{
    transform(data, false);
}

void FFT::inverse(std::complex<double>* data) const noexcept
{
    transform(data, true);
    const double scale = 1.0 / n;
    for (int i = 0; i < n; ++i)
        data[i] *= scale;
}

} // namespace sm::dsp
