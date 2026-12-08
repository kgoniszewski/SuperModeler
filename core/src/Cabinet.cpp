// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/Cabinet.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sm::dsp
{

namespace
{
const float builtInImpulse[] = {
#include "SyntheticCab4x10.inc"
};
constexpr double builtInRate = 48000.0;

double energy(const std::vector<float>& v)
{
    double e = 0.0;
    for (float x : v)
        e += static_cast<double>(x) * x;
    return e;
}
} // namespace

Cabinet::Cabinet()
{
    useBuiltIn();
}

Cabinet::~Cabinet()
{
    delete pending.exchange(nullptr);
    delete retired.exchange(nullptr);
}

std::vector<float> Cabinet::resample(const std::vector<float>& in, double fromRate, double toRate)
{
    if (std::abs(fromRate - toRate) < 1e-6 || in.empty())
        return in;

    const double ratio = toRate / fromRate;
    const auto outLength = static_cast<size_t>(std::ceil(static_cast<double>(in.size()) * ratio));
    const double cutoff = std::min(1.0, ratio); // low-pass when downsampling
    constexpr int halfWidth = 32;

    std::vector<float> out(outLength);
    for (size_t n = 0; n < outLength; ++n)
    {
        const double t = static_cast<double>(n) / ratio;
        const auto centre = static_cast<long>(std::floor(t));
        double acc = 0.0;
        for (long k = centre - halfWidth + 1; k <= centre + halfWidth; ++k)
        {
            if (k < 0 || k >= static_cast<long>(in.size()))
                continue;
            const double x = (t - static_cast<double>(k)) * cutoff;
            const double sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
            const double w = 0.5 * (1.0 + std::cos(std::numbers::pi * (t - static_cast<double>(k)) / halfWidth));
            acc += in[static_cast<size_t>(k)] * cutoff * sinc * w;
        }
        out[n] = static_cast<float>(acc);
    }
    return out;
}

void Cabinet::prepare(double newRate)
{
    std::lock_guard lock(mutex);
    sampleRate = newRate;
    rebuildLocked();
}

void Cabinet::useBuiltIn()
{
    std::lock_guard lock(mutex);
    sourceImpulse.assign(std::begin(builtInImpulse), std::end(builtInImpulse));
    sourceRate = builtInRate;
    sourceName = builtInName();
    builtIn = true;
    rebuildLocked();
}

void Cabinet::loadUserImpulse(std::vector<float> impulse, double rate, std::string name)
{
    if (impulse.empty() || rate <= 0.0)
        return;

    // Trim to the maximum length with a short fade, then match the built-in level.
    const auto maxLength = static_cast<size_t>(maxImpulseSeconds * rate);
    if (impulse.size() > maxLength)
    {
        impulse.resize(maxLength);
        const size_t fade = std::min<size_t>(maxLength / 8, 2048);
        for (size_t i = 0; i < fade; ++i)
            impulse[maxLength - 1 - i] *= static_cast<float>(i) / static_cast<float>(fade);
    }

    const std::vector<float> reference(std::begin(builtInImpulse), std::end(builtInImpulse));
    const double e = energy(impulse);
    if (e > 0.0)
    {
        // Same response level means the same energy x sample rate (Parseval, band-limited IR).
        const double gain = std::sqrt(energy(reference) * builtInRate / (e * rate));
        for (auto& v : impulse)
            v = static_cast<float>(v * gain);
    }

    std::lock_guard lock(mutex);
    sourceImpulse = std::move(impulse);
    sourceRate = rate;
    sourceName = std::move(name);
    builtIn = false;
    rebuildLocked();
}

bool Cabinet::isUsingBuiltIn() const
{
    std::lock_guard lock(mutex);
    return builtIn;
}

std::vector<float> Cabinet::getUserImpulse() const
{
    std::lock_guard lock(mutex);
    return builtIn ? std::vector<float>{} : sourceImpulse;
}

double Cabinet::getUserImpulseRate() const
{
    std::lock_guard lock(mutex);
    return sourceRate;
}

std::string Cabinet::getImpulseName() const
{
    std::lock_guard lock(mutex);
    return sourceName;
}

void Cabinet::freeRetired()
{
    delete retired.exchange(nullptr, std::memory_order_acq_rel);
}

void Cabinet::rebuildLocked()
{
    freeRetired();

    // resample() keeps signal amplitude; an impulse response also scales with the sample period,
    // so the filter keeps the same frequency response at every rate.
    auto ir = resample(sourceImpulse, sourceRate, sampleRate);
    const auto periodRatio = static_cast<float>(sourceRate / sampleRate);
    for (auto& v : ir)
        v *= periodRatio;
    auto conv = std::make_unique<Convolver>();
    conv->setImpulse(ir.data(), static_cast<int>(ir.size()));

    // A previous build the audio thread has not picked up yet is simply replaced.
    delete pending.exchange(conv.release(), std::memory_order_acq_rel);
}

void Cabinet::process(float* data, int numSamples) noexcept
{
    // Pick up a new convolver if the retire slot is free (it is freed off the audio thread).
    if (pending.load(std::memory_order_acquire) != nullptr && retired.load(std::memory_order_acquire) == nullptr)
    {
        Convolver* next = pending.exchange(nullptr, std::memory_order_acq_rel);
        if (next != nullptr)
        {
            retired.store(active.release(), std::memory_order_release);
            active.reset(next);
        }
    }

    const bool on = enabled.load(std::memory_order_relaxed);
    if (on && !wasEnabled)
        reset();
    wasEnabled = on;

    if (active && on)
        active->process(data, numSamples);
}

void Cabinet::reset() noexcept
{
    if (active)
        active->reset();
}

} // namespace sm::dsp
