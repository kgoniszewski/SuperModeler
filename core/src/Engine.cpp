// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/Engine.h"

#include <algorithm>

namespace sm
{

namespace
{
constexpr double gainRampSeconds = 0.02;
}

void Engine::prepare(const ProcessSpec& newSpec)
{
    spec = newSpec;
    inputGain.prepare(spec.sampleRate, gainRampSeconds);
    outputGain.prepare(spec.sampleRate, gainRampSeconds);
    reset();
}

void Engine::reset() noexcept
{
    inputGain.setCurrentAndTarget(decibelsToGain(inputGainDb.load(std::memory_order_relaxed)));
    outputGain.setCurrentAndTarget(decibelsToGain(outputGainDb.load(std::memory_order_relaxed)));
}

void Engine::setInputGainDb(float decibels) noexcept
{
    inputGainDb.store(clampGain(decibels), std::memory_order_relaxed);
}

void Engine::setOutputGainDb(float decibels) noexcept
{
    outputGainDb.store(clampGain(decibels), std::memory_order_relaxed);
}

float Engine::clampGain(float decibels) noexcept
{
    return std::clamp(decibels, minGainDb, maxGainDb);
}

void Engine::applyGain(AudioView audio, int start, int count, float gain) noexcept
{
    for (int ch = 0; ch < audio.numChannels; ++ch)
    {
        float* data = audio.channel(ch) + start;
        for (int i = 0; i < count; ++i)
            data[i] *= gain;
    }
}

void Engine::process(AudioView audio) noexcept
{
    if (audio.numSamples <= 0 || audio.numChannels <= 0)
        return;

    inputGain.setTarget(decibelsToGain(inputGainDb.load(std::memory_order_relaxed)));
    outputGain.setTarget(decibelsToGain(outputGainDb.load(std::memory_order_relaxed)));

    // Per-sample loop only while a ramp is running; the steady state uses a constant gain.
    for (int i = 0; i < audio.numSamples; ++i)
    {
        if (!inputGain.isSmoothing() && !outputGain.isSmoothing())
        {
            const float gain = inputGain.getTarget() * outputGain.getTarget();
            if (!exactlyEqual(gain, 1.0f))
                applyGain(audio, i, audio.numSamples - i, gain);
            return;
        }

        const float gain = inputGain.next() * outputGain.next();
        for (int ch = 0; ch < audio.numChannels; ++ch)
            audio.channel(ch)[i] *= gain;
    }
}

} // namespace sm
