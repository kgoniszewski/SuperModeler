// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/Block.h"
#include "sm/core/SmoothedValue.h"
#include "sm/dsp/Biquad.h"
#include "sm/dsp/Compressor.h"
#include "sm/dsp/DelayLine.h"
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

/** Two modulated delay lines with quadrature LFOs (left 0°, right 90°). Stereo. */
class ChorusBlock final : public Block
{
public:
    enum Param { rate, depth, mix, tone };
    static BlockInfo describe();
    explicit ChorusBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;
    double getTailSeconds() const noexcept override { return 0.05; }

    static constexpr double centreMs = 7.0, maxSwingMs = 4.0;

private:
    double fs = 48000.0;
    dsp::DelayLine lines[2];
    double phase = 0.0;
    double toneState[2] = {0.0, 0.0};
    SmoothedValue swing, wet, dry;
};

/**
 * Spring reverb tank, grey-box: per channel three springs of different lengths, each = dispersion
 * (a cascade of stretched first-order all-passes, giving the chirp), an all-pass diffuser that
 * smears each round trip, a round-trip delay with feedback, and a low-pass at the spring's cut-off.
 * Three incommensurate springs (as in a real three-spring tank) and the diffuser keep the echoes
 * from lining up into a steady flutter tone. Dwell drives the tank through a soft clipper, like
 * the driver tube. Stereo.
 */
class SpringReverbBlock final : public Block
{
public:
    enum Param { dwell, decay, tone, mix };
    static BlockInfo describe();
    explicit SpringReverbBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;
    double getTailSeconds() const noexcept override;

    static constexpr int numSprings = 3; // per channel
    static constexpr int numAllpasses = 30;
    static constexpr int maxStretch = 32;
    static constexpr double allpassCoeff = 0.6;
    static constexpr double dispersionCutoff = 4000.0; // Hz, sets the stretch factor
    static constexpr double diffuserGain = 0.6;

private:
    struct Spring
    {
        dsp::DelayLine loop, diffuser;
        size_t length = 1, diffuserLength = 1;
        float apX[numAllpasses][maxStretch] = {};
        float apY[numAllpasses][maxStretch] = {};
        double lowPass = 0.0, highPass = 0.0, highPassIn = 0.0;
        double feedbackGain = 0.0;
        float feedback = 0.0f;
    };

    float runSpring(Spring& s, float input, double lowPassCoeff) noexcept;

    double fs = 48000.0;
    int stretch = 6;
    int apPos = 0;
    Spring springs[2][numSprings];
    SmoothedValue wet, dry, drive;
};

/**
 * Hall reverb: pre-delay, four series all-pass diffusers, then an 8-line feedback delay network
 * (Hadamard matrix, per-line damping, four lines slowly modulated). Stereo.
 */
class HallReverbBlock final : public Block
{
public:
    enum Param { decay, predelay, damping, mix };
    static BlockInfo describe();
    explicit HallReverbBlock(std::shared_ptr<ParameterStore> store = nullptr);

    void prepare(const ProcessSpec& spec) override;
    void reset() noexcept override;
    void process(AudioView audio) noexcept override;
    double getTailSeconds() const noexcept override;

    static constexpr int numLines = 8;
    static constexpr int numDiffusers = 4;
    static constexpr double maxPredelayMs = 200.0;

private:
    void updateLoop() noexcept;

    double fs = 48000.0;
    dsp::DelayLine predelayLine;
    dsp::DelayLine diffusers[numDiffusers];
    size_t diffuserLength[numDiffusers] = {};
    dsp::DelayLine lines[numLines];
    double lineLength[numLines] = {};
    double gains[numLines] = {};
    double damp[numLines] = {};
    double dampCoeff = 0.0;
    double lfoPhase = 0.0;
    double lastDecay = -1.0, lastDamping = -1.0;
    SmoothedValue wet, dry;
    SmoothedValue predelaySamples;
};

} // namespace sm::blocks
