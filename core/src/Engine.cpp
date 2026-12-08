// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/Engine.h"

#include <algorithm>
#include <cmath>

namespace sm
{

namespace
{
constexpr double gainRampSeconds = 0.02;
}

Engine::Engine() = default;
Engine::~Engine() = default;

void Engine::prepare(const ProcessSpec& newSpec)
{
    // The host has stopped audio: everything can be replaced directly.
    spec = newSpec;
    prepared = true;
    inputGain.prepare(spec.sampleRate, gainRampSeconds);
    outputGain.prepare(spec.sampleRate, gainRampSeconds);
    for (auto* v : {&inL, &inR, &oldL, &oldR})
        v->assign(static_cast<size_t>(spec.maxBlockSize), 0.0f);
    fadeLength = std::max(1, static_cast<int>(crossfadeSeconds * spec.sampleRate));

    auto chain = std::shared_ptr<ChainProcessor>(ChainProcessor::build(layout, spec, newest.get()));
    chain->generation = nextGeneration++;
    pending.store(nullptr);
    fadingOut = nullptr;
    fadeRemaining = 0;
    active = chain.get();
    oldestInUse.store(chain->generation);
    graveyard.clear();
    newest = std::move(chain);
    reset();
}

void Engine::reset() noexcept
{
    inputGain.setCurrentAndTarget(decibelsToGain(inputGainDb.load(std::memory_order_relaxed)));
    outputGain.setCurrentAndTarget(decibelsToGain(outputGainDb.load(std::memory_order_relaxed)));
    if (active != nullptr)
        active->reset();
}

void Engine::setLayout(const ChainLayout& newLayout)
{
    layout = newLayout;
    if (!prepared)
        return;
    auto chain = std::shared_ptr<ChainProcessor>(ChainProcessor::build(layout, spec, newest.get()));
    chain->generation = nextGeneration++;
    publish(std::move(chain));
}

void Engine::publish(std::shared_ptr<ChainProcessor> chain)
{
    graveyard.push_back(newest);
    newest = std::move(chain);
    // A chain still waiting is simply replaced; it stays in the graveyard until it is safe to free.
    pending.exchange(newest.get(), std::memory_order_acq_rel);
    collectGarbage();
}

void Engine::collectGarbage()
{
    const uint64_t inUse = oldestInUse.load(std::memory_order_acquire);
    const ChainProcessor* waiting = pending.load(std::memory_order_acquire);
    std::erase_if(graveyard, [&](const std::shared_ptr<ChainProcessor>& c) {
        return !c || (c->generation < inUse && c.get() != waiting);
    });
}

Block* Engine::findBlock(uint32_t slotId) const noexcept
{
    return newest ? newest->findBlock(slotId) : nullptr;
}

int Engine::getLatencySamples() const noexcept
{
    return newest ? newest->getLatencySamples() : 0;
}

double Engine::getTailSeconds() const noexcept
{
    return newest ? newest->getTailSeconds() : 0.0;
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

void Engine::processChunk(float* left, float* right, int n, bool stereo) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const float g = inputGain.next();
        left[i] *= g;
        if (stereo)
            right[i] *= g;
    }

    // Take a new chain when no crossfade is running.
    if (fadingOut == nullptr)
        if (ChainProcessor* next = pending.exchange(nullptr, std::memory_order_acq_rel))
        {
            fadingOut = active;
            active = next;
            fadeRemaining = fadingOut != nullptr ? fadeLength : 0;
            if (fadingOut == nullptr)
                oldestInUse.store(active->generation, std::memory_order_release);
        }

    if (fadingOut != nullptr)
    {
        std::copy(left, left + n, oldL.data());
        std::copy(stereo ? right : left, (stereo ? right : left) + n, oldR.data());
        fadingOut->process(oldL.data(), oldR.data(), n, stereo);
    }

    if (active != nullptr)
        active->process(left, right, n, stereo);
    else if (!stereo)
        std::copy(left, left + n, right);

    if (fadingOut != nullptr)
    {
        for (int i = 0; i < n; ++i)
        {
            const float t = fadeRemaining > 0 ? static_cast<float>(fadeRemaining) / static_cast<float>(fadeLength) : 0.0f;
            left[i] = (1.0f - t) * left[i] + t * oldL[static_cast<size_t>(i)];
            right[i] = (1.0f - t) * right[i] + t * oldR[static_cast<size_t>(i)];
            if (fadeRemaining > 0)
                --fadeRemaining;
        }
        if (fadeRemaining == 0)
        {
            fadingOut = nullptr;
            oldestInUse.store(active->generation, std::memory_order_release);
        }
    }

    for (int i = 0; i < n; ++i)
    {
        const float g = outputGain.next();
        left[i] *= g;
        right[i] *= g;
    }
}

void Engine::process(AudioView audio, bool stereoInput) noexcept
{
    if (audio.numSamples <= 0 || audio.numChannels <= 0)
        return;

    inputGain.setTarget(decibelsToGain(inputGainDb.load(std::memory_order_relaxed)));
    outputGain.setTarget(decibelsToGain(outputGainDb.load(std::memory_order_relaxed)));

    const bool stereo = stereoInput && audio.numChannels >= 2;
    float* left = audio.channel(0);
    for (int pos = 0; pos < audio.numSamples; pos += spec.maxBlockSize)
    {
        const int n = std::min(spec.maxBlockSize, audio.numSamples - pos);
        // With a mono output there is no right channel to write: use scratch.
        float* right = audio.numChannels >= 2 ? audio.channel(1) + pos : inR.data();
        processChunk(left + pos, right, n, stereo);
    }

    for (int ch = 2; ch < audio.numChannels; ++ch)
        std::copy(left, left + audio.numSamples, audio.channel(ch));
}

} // namespace sm
