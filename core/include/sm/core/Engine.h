// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/AudioTypes.h"
#include "sm/core/SmoothedValue.h"

#include <atomic>

namespace sm
{

/**
 * Top-level signal-chain engine shared by the standalone app and every plug-in format.
 *
 * Milestone M0: input gain -> (empty chain) -> output gain. The block graph arrives in M2.
 * Parameter setters may be called from any thread; process() picks the new values up lock-free.
 */
class Engine
{
public:
    static constexpr float minGainDb = -24.0f;
    static constexpr float maxGainDb = 24.0f;

    void prepare(const ProcessSpec& spec);
    void reset() noexcept;
    void process(AudioView audio) noexcept;

    void setInputGainDb(float decibels) noexcept;
    void setOutputGainDb(float decibels) noexcept;

    const ProcessSpec& getSpec() const noexcept { return spec; }

private:
    static float clampGain(float decibels) noexcept;
    static void applyGain(AudioView audio, int start, int count, float gain) noexcept;

    ProcessSpec spec;

    std::atomic<float> inputGainDb{0.0f};
    std::atomic<float> outputGainDb{0.0f};

    SmoothedValue inputGain;
    SmoothedValue outputGain;
};

} // namespace sm
