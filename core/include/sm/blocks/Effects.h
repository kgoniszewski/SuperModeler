// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/Block.h"
#include "sm/core/SmoothedValue.h"
#include "sm/dsp/Biquad.h"
#include "sm/dsp/Compressor.h"
#include "sm/dsp/Oversampler.h"
#include "sm/fx/GreenDrive.h"

#include <array>
#include <atomic>
#include <memory>

namespace sm::blocks
{

/** Feed-forward compressor with a soft knee. Stereo, linked detector. */
class CompressorBlock final : public Block
{
public:
    enum Param { threshold, ratio, attack, release, level };
    static BlockInfo describe();
    explicit CompressorBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;

    /** Current gain reduction in dB (<= 0), for a meter. Any thread. */
    float getGainReductionDb() const noexcept { return reductionDb.load(std::memory_order_relaxed); }

    static constexpr double kneeDb = 6.0;

private:
    dsp::Compressor compressor;
    SmoothedValue makeup;
    std::atomic<float> reductionDb{0.0f};
};

/**
 * Green overdrive: the TS-style clipping stage (fx::GreenDriveStage, 4x oversampled), then the
 * pedal's 723 Hz low-pass and a tone control modelled as a high shelf. Mono.
 */
class GreenDriveBlock final : public Block
{
public:
    enum Param { drive, tone, level };
    static BlockInfo describe();
    explicit GreenDriveBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;
    int getLatencySamples() const noexcept override;

    /** Volts at the pedal input for a full-scale sample (as for the amps). */
    static constexpr double inputVoltsAtFullScale = 1.0;

private:
    void updateTone(double toneValue) noexcept;

    double fs = 48000.0;
    dsp::Oversampler oversampler;
    fx::GreenDriveStage stage;
    double driveNow = 0.5, toneNow = 0.5;
    double lowPassCoeff = 0.0, lowPassState = 0.0;
    dsp::Biquad toneShelf, dcBlock;
    SmoothedValue outputGain;
};

/**
 * Studio EQ: low cut, low shelf, two parametric mids, high shelf, high cut and level. Stereo.
 * Settings glide every 32 samples, so sweeps do not click.
 */
class ParametricEqBlock final : public Block
{
public:
    enum Param
    {
        lowCut,
        lowFreq,
        lowGain,
        mid1Freq,
        mid1Gain,
        mid1Q,
        mid2Freq,
        mid2Gain,
        mid2Q,
        highFreq,
        highGain,
        highCut,
        level,
        numParams
    };
    static BlockInfo describe();
    explicit ParametricEqBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;

    /** Magnitude of the current filters at a frequency (for tests and a curve display). */
    double magnitudeAt(double frequency) const noexcept;

    static constexpr int numBands = 6;
    static constexpr int updateInterval = 32;

private:
    void glide(bool snap) noexcept;

    double fs = 48000.0;
    std::array<double, numParams> current{};
    std::array<dsp::Biquad, numBands> filters[2];
    SmoothedValue gain;
};

} // namespace sm::blocks
