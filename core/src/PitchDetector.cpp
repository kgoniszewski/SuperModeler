// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/PitchDetector.h"

#include <algorithm>
#include <cmath>

namespace sm::dsp
{

void PitchDetector::prepare(double sampleRate)
{
    decimation = std::max(1, static_cast<int>(std::lround(sampleRate / 12000.0)));
    rate = sampleRate / decimation;
    // Fundamentals stop well below 2 kHz; two sections keep harmonics above the new Nyquist out.
    for (auto& f : antiAlias)
        f.setCoefficients(BiquadCoefficients::lowPass(sampleRate, std::min(2000.0, 0.4 * rate)));
    window = static_cast<int>(std::lround(rate * 0.085));
    maxLag = static_cast<int>(std::ceil(rate / minFrequency));
    minLag = std::max(2, static_cast<int>(std::floor(rate / maxFrequency)));
    hop = static_cast<int>(std::lround(rate * 0.021));
    ring.assign(static_cast<size_t>(window + maxLag), 0.0f);
    buffer.assign(ring.size(), 0.0f);
    difference.assign(static_cast<size_t>(maxLag + 2), 0.0f);
    reset();
}

void PitchDetector::reset() noexcept
{
    for (auto& f : antiAlias)
        f.reset();
    std::fill(ring.begin(), ring.end(), 0.0f);
    writePos = 0;
    phase = 0;
    sinceAnalysis = 0;
    frequency.store(0.0f);
    clarity.store(0.0f);
    level.store(-120.0f);
}

void PitchDetector::push(const float* samples, int count) noexcept
{
    if (ring.empty())
        return;
    for (int i = 0; i < count; ++i)
    {
        double x = samples[i];
        for (auto& f : antiAlias)
            x = f.processSample(x);
        if (++phase < decimation)
            continue;
        phase = 0;
        ring[writePos] = static_cast<float>(x);
        writePos = (writePos + 1) % ring.size();
        if (++sinceAnalysis >= hop)
        {
            sinceAnalysis = 0;
            analyse();
        }
    }
}

void PitchDetector::analyse() noexcept
{
    std::copy(ring.begin() + static_cast<std::ptrdiff_t>(writePos), ring.end(), buffer.begin());
    std::copy(ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(writePos),
              buffer.begin() + static_cast<std::ptrdiff_t>(ring.size() - writePos));
    const float* x = buffer.data();
    const auto n = static_cast<size_t>(window);

    double energy = 0.0;
    for (size_t j = 0; j < n; ++j)
        energy += static_cast<double>(x[j]) * x[j];
    const float db = static_cast<float>(10.0 * std::log10(energy / static_cast<double>(n) + 1e-14));
    level.store(db);
    if (db < -65.0f)
    {
        frequency.store(0.0f);
        clarity.store(0.0f);
        return;
    }

    // Difference function and its cumulative mean normalised form, in place.
    difference[0] = 1.0f;
    double running = 0.0;
    for (int tau = 1; tau <= maxLag; ++tau)
    {
        double d = 0.0;
        const float* y = x + tau;
        for (size_t j = 0; j < n; ++j)
        {
            const double diff = static_cast<double>(x[j]) - y[j];
            d += diff * diff;
        }
        running += d;
        difference[static_cast<size_t>(tau)] = running > 0.0 ? static_cast<float>(d * tau / running) : 1.0f;
    }

    // The first dip under the threshold, followed to its minimum; else the global minimum.
    constexpr float threshold = 0.15f;
    int best = -1;
    for (int tau = minLag; tau < maxLag; ++tau)
        if (difference[static_cast<size_t>(tau)] < threshold)
        {
            while (tau + 1 < maxLag && difference[static_cast<size_t>(tau + 1)] < difference[static_cast<size_t>(tau)])
                ++tau;
            best = tau;
            break;
        }
    if (best < 0)
    {
        best = minLag;
        for (int tau = minLag; tau < maxLag; ++tau)
            if (difference[static_cast<size_t>(tau)] < difference[static_cast<size_t>(best)])
                best = tau;
    }
    const float c = 1.0f - std::clamp(difference[static_cast<size_t>(best)], 0.0f, 1.0f);
    clarity.store(c);
    if (c < 0.6f || best <= minLag || best >= maxLag - 1)
    {
        frequency.store(0.0f);
        return;
    }

    // Parabolic interpolation around the dip for a sub-sample period, on the raw difference
    // function: its dip is close to a parabola, the normalised one is skewed at short periods.
    auto raw = [&](int tau) {
        double d = 0.0;
        for (size_t j = 0; j < n; ++j)
        {
            const double diff = static_cast<double>(x[j]) - x[j + static_cast<size_t>(tau)];
            d += diff * diff;
        }
        return d;
    };
    const double a = raw(best - 1), b = raw(best), cc = raw(best + 1);
    const double denom = a - 2.0 * b + cc;
    const double shift = std::abs(denom) > 1e-12 ? std::clamp(0.5 * (a - cc) / denom, -1.0, 1.0) : 0.0;
    frequency.store(static_cast<float>(rate / (best + shift)));
}

PitchDetector::Reading PitchDetector::latest() const noexcept
{
    return {frequency.load(), clarity.load(), level.load()};
}

std::string Note::name() const
{
    static const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return names[((midi % 12) + 12) % 12];
}

Note Note::fromFrequency(double frequency, double a4)
{
    const double semitones = 12.0 * std::log2(frequency / a4) + 69.0;
    const double nearest = std::round(semitones);
    return {static_cast<int>(nearest), static_cast<float>(100.0 * (semitones - nearest))};
}

} // namespace sm::dsp
