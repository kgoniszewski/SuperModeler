// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/amp/TweedAmp.h"
#include "sm/core/AudioTypes.h"
#include "sm/core/SmoothedValue.h"
#include "sm/dsp/Cabinet.h"
#include "sm/dsp/NoiseGate.h"
#include "sm/dsp/Oversampler.h"

#include <atomic>

namespace sm
{

/**
 * Top-level signal-chain engine shared by the standalone app and every plug-in format.
 *
 * Milestone M1: input gain -> noise gate -> [4x oversampled] US Tweed Bass amp -> cabinet IR -> output gain.
 * The chain is mono (guitar); the result is copied to every output channel.
 * The block graph arrives in M2. Parameter setters may be called from any thread.
 */
class Engine
{
public:
    static constexpr float minGainDb = -24.0f;
    static constexpr float maxGainDb = 24.0f;
    static constexpr float gateOffDb = -96.0f;

    /** Volts at the amp input for a full-scale (0 dBFS) sample. */
    static constexpr double inputVoltsAtFullScale = 1.0;

    struct AmpControls
    {
        std::atomic<float> volume{0.35f}, treble{0.6f}, middle{0.5f}, bass{0.5f}, presence{0.5f};
    };

    void prepare(const ProcessSpec& spec);
    void reset() noexcept;
    void process(AudioView audio) noexcept;

    void setInputGainDb(float decibels) noexcept;
    void setOutputGainDb(float decibels) noexcept;
    void setGateThresholdDb(float decibels) noexcept { gateDb.store(decibels, std::memory_order_relaxed); }
    void setAmpBypassed(bool bypassed) noexcept { ampBypassed.store(bypassed, std::memory_order_relaxed); }
    AmpControls& ampControls() noexcept { return controls; }

    void setCabEnabled(bool on) noexcept { cabinet.setEnabled(on); }
    /** The cabinet block; its IR loaders must be called from a non-audio thread. */
    dsp::Cabinet& getCabinet() noexcept { return cabinet; }
    const dsp::Cabinet& getCabinet() const noexcept { return cabinet; }

    /** Latency added by oversampling, in samples at the host rate. */
    int getLatencySamples() const noexcept;

    const ProcessSpec& getSpec() const noexcept { return spec; }

private:
    static float clampGain(float decibels) noexcept;
    void processChunk(float* mono, int numSamples) noexcept;
    void updateAmpControls() noexcept;

    ProcessSpec spec;

    std::atomic<float> inputGainDb{0.0f};
    std::atomic<float> outputGainDb{-6.0f};
    std::atomic<float> gateDb{gateOffDb};
    std::atomic<bool> ampBypassed{false};
    AmpControls controls;

    SmoothedValue inputGain;
    SmoothedValue outputGain;

    dsp::NoiseGate gate;
    dsp::Oversampler oversampler;
    amp::TweedAmp amp;
    dsp::Cabinet cabinet;
    amp::TweedAmp::Controls currentControls;
};

} // namespace sm
