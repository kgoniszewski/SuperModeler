// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/Engine.h"

#include <algorithm>
#include <cmath>

namespace sm
{

namespace
{
constexpr double gainRampSeconds = 0.02;
constexpr int oversamplingStages = 2; // 4x
constexpr double controlGlide = 0.25; // per block, towards the knob target
} // namespace

void Engine::prepare(const ProcessSpec& newSpec)
{
    spec = newSpec;
    inputGain.prepare(spec.sampleRate, gainRampSeconds);
    outputGain.prepare(spec.sampleRate, gainRampSeconds);

    gate.prepare(spec.sampleRate);
    oversampler.prepare(oversamplingStages, spec.maxBlockSize);
    amp.prepare(spec.sampleRate * oversampler.getFactor());
    cabinet.prepare(spec.sampleRate);

    currentControls = {controls.volume.load(), controls.treble.load(), controls.middle.load(), controls.bass.load(),
                       controls.presence.load()};
    amp.setControls(currentControls);
    reset();
}

void Engine::reset() noexcept
{
    inputGain.setCurrentAndTarget(decibelsToGain(inputGainDb.load(std::memory_order_relaxed)));
    outputGain.setCurrentAndTarget(decibelsToGain(outputGainDb.load(std::memory_order_relaxed)));
    gate.reset();
    oversampler.reset();
    amp.reset();
    cabinet.reset();
}

int Engine::getLatencySamples() const noexcept
{
    return static_cast<int>(std::lround(oversampler.getLatencyInSamples()));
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

void Engine::updateAmpControls() noexcept
{
    auto glide = [](double& current, float target) { current += controlGlide * (target - current); };
    glide(currentControls.volume, controls.volume.load(std::memory_order_relaxed));
    glide(currentControls.treble, controls.treble.load(std::memory_order_relaxed));
    glide(currentControls.middle, controls.middle.load(std::memory_order_relaxed));
    glide(currentControls.bass, controls.bass.load(std::memory_order_relaxed));
    glide(currentControls.presence, controls.presence.load(std::memory_order_relaxed));
    amp.setControls(currentControls);
}

void Engine::processChunk(float* mono, int numSamples) noexcept
{
    for (int i = 0; i < numSamples; ++i)
        mono[i] = static_cast<float>(gate.processSample(mono[i] * inputGain.next()));

    if (!ampBypassed.load(std::memory_order_relaxed))
    {
        updateAmpControls();
        for (int i = 0; i < numSamples; ++i)
            mono[i] = static_cast<float>(mono[i] * inputVoltsAtFullScale);

        float* up = oversampler.upsample(mono, numSamples);
        const int upCount = numSamples * oversampler.getFactor();
        for (int i = 0; i < upCount; ++i)
            up[i] = static_cast<float>(amp.processSample(up[i]));
        oversampler.downsample(up, mono, numSamples);
    }

    cabinet.process(mono, numSamples);

    for (int i = 0; i < numSamples; ++i)
        mono[i] *= outputGain.next();
}

void Engine::process(AudioView audio) noexcept
{
    if (audio.numSamples <= 0 || audio.numChannels <= 0)
        return;

    inputGain.setTarget(decibelsToGain(inputGainDb.load(std::memory_order_relaxed)));
    outputGain.setTarget(decibelsToGain(outputGainDb.load(std::memory_order_relaxed)));
    gate.setThresholdDb(gateDb.load(std::memory_order_relaxed));

    // Mono guitar chain on channel 0, in chunks no larger than prepared for.
    float* mono = audio.channel(0);
    for (int pos = 0; pos < audio.numSamples; pos += spec.maxBlockSize)
        processChunk(mono + pos, std::min(spec.maxBlockSize, audio.numSamples - pos));

    for (int ch = 1; ch < audio.numChannels; ++ch)
        std::copy(mono, mono + audio.numSamples, audio.channel(ch));
}

} // namespace sm
