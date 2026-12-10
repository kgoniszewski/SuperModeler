// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/blocks/AmpModels.h"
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
    explicit GateBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;

private:
    dsp::NoiseGate gate;
};

/** A tube amp model (see AmpModels.h), 4x oversampled inside the block. Mono. */
class TubeAmpBlock final : public Block
{
public:
    explicit TubeAmpBlock(const AmpModel& model, std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;
    int getLatencySamples() const noexcept override;

    /** Volts at the amp input for a full-scale sample. */
    static constexpr double inputVoltsAtFullScale = 1.0;

private:
    void updateControls(bool snap) noexcept;

    const AmpModel& model;
    dsp::Oversampler oversampler;
    amp::TubeAmp amp;
    std::vector<double> current; // normalised controls, gliding towards the parameters
    float outputTrim = 1.0f;
};

/** Cabinet impulse response: built-in or loaded by the user. Mono. */
class CabBlock final : public Block
{
public:
    enum Param { level };
    static BlockInfo describe();
    explicit CabBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;

    void copyStateFrom(const Block& other) override;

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
    explicit DelayBlock(std::shared_ptr<ParameterStore> store = nullptr);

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
    explicit VolumeBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;

private:
    SmoothedValue gain;
};

/**
 * Merges the two paths of a split: level and pan for each. Not a block in the menu; every split
 * owns one, and its parameters are automatable like a block's.
 */
class MixerBlock final : public Block
{
public:
    enum Param { levelA, panA, levelB, panB };
    static BlockInfo describe();
    explicit MixerBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    /** Unused: a mixer has two inputs; see mix(). */
    void process(AudioView) noexcept override {}

    /** out = A and B with their levels and pans. All views are stereo; out may alias a. */
    void mix(AudioView a, AudioView b, AudioView out) noexcept;

private:
    SmoothedValue gains[4]; // A left, A right, B left, B right
};

/** Every block type a user can add, in menu order. */
const std::vector<BlockInfo>& blockTypes();

/** Type id of the split mixer. */
inline constexpr std::string_view mixerTypeId = "util.mixer";

/**
 * A new block of the given type (including the mixer), or nullptr if the type is unknown.
 * With a store, the block shares it. Not for the audio thread.
 */
std::unique_ptr<Block> createBlock(std::string_view typeId, std::shared_ptr<ParameterStore> store = nullptr);

} // namespace sm::blocks
