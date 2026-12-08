// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/amp/TweedAmp.h"
#include "sm/core/Block.h"
#include "sm/core/SmoothedValue.h"
#include "sm/dsp/Cabinet.h"
#include "sm/dsp/NoiseGate.h"
#include "sm/dsp/Oversampler.h"

#include <memory>
#include <string_view>
#include <vector>

namespace sm::blocks
{

/** Noise gate with hysteresis and hold. Mono. */
class GateBlock final : public Block
{
public:
    enum Param { threshold };
    static BlockInfo describe();
    GateBlock();

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;

private:
    dsp::NoiseGate gate;
};

/** US Tweed Bass amp, 4x oversampled inside the block. Mono. */
class TweedAmpBlock final : public Block
{
public:
    enum Param { volume, treble, middle, bass, presence };
    static BlockInfo describe();
    TweedAmpBlock();

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;
    int getLatencySamples() const noexcept override;

    /** Volts at the amp input for a full-scale sample. */
    static constexpr double inputVoltsAtFullScale = 1.0;

private:
    void updateControls() noexcept;

    dsp::Oversampler oversampler;
    amp::TweedAmp amp;
    amp::TweedAmp::Controls current;
};

/** Cabinet impulse response: built-in or loaded by the user. Mono. */
class CabBlock final : public Block
{
public:
    enum Param { level };
    static BlockInfo describe();
    CabBlock();

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;

    /** The IR loaders must be called from a non-audio thread. */
    dsp::Cabinet& getCabinet() noexcept { return cabinet; }
    const dsp::Cabinet& getCabinet() const noexcept { return cabinet; }

private:
    dsp::Cabinet cabinet;
    SmoothedValue gain;
};

/** Digital stereo delay with feedback tone control. Time changes glide (no clicks). */
class DelayBlock final : public Block
{
public:
    enum Param { time, feedback, mix, tone };
    static BlockInfo describe();
    DelayBlock();

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;
    double getTailSeconds() const noexcept override;

    static constexpr double maxDelaySeconds = 2.0;

private:
    double fs = 48000.0;
    std::vector<float> lines[2];
    size_t writePos = 0;
    double delaySamples = 0.0; // smoothed towards the target
    double toneState[2] = {0.0, 0.0};
    SmoothedValue feedbackGain, wet, dry;
};

/** Volume in dB. Stereo. */
class VolumeBlock final : public Block
{
public:
    enum Param { gainDb };
    static BlockInfo describe();
    VolumeBlock();

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;

private:
    SmoothedValue gain;
};

/** Every block type, in menu order. */
const std::vector<BlockInfo>& blockTypes();

/** A new block of the given type, or nullptr if the type is unknown. Not for the audio thread. */
std::unique_ptr<Block> createBlock(std::string_view typeId);

} // namespace sm::blocks
