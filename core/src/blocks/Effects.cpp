// SPDX-License-Identifier: GPL-3.0-only
#include "sm/blocks/Effects.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sm::blocks
{

namespace
{
constexpr double rampSeconds = 0.02;
constexpr double controlGlide = 0.25; // per update, towards the knob target

/** Audio-taper pot: 10% at the middle of the travel. */
double audioTaper(double x) noexcept
{
    x = std::clamp(x, 0.0, 1.0);
    return (std::pow(10.0, 2.0 * (x - 1.0)) - 0.01) / 0.99;
}
} // namespace

// ---- Compressor ------------------------------------------------------------------------------

BlockInfo CompressorBlock::describe()
{
    return {"dyn.compressor",
            "Compressor",
            BlockCategory::Dynamics,
            true,
            {ParameterSpec::linear("threshold", "Threshold", -60.0f, 0.0f, -20.0f, "dB"),
             ParameterSpec::logarithmic("ratio", "Ratio", 1.0f, 20.0f, 4.0f),
             ParameterSpec::logarithmic("attack", "Attack", 0.1f, 100.0f, 10.0f, "ms"),
             ParameterSpec::logarithmic("release", "Release", 10.0f, 1000.0f, 150.0f, "ms"),
             ParameterSpec::linear("level", "Level", -12.0f, 24.0f, 0.0f, "dB")}};
}

CompressorBlock::CompressorBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

void CompressorBlock::prepare(const ProcessSpec& spec)
{
    compressor.prepare(spec.sampleRate);
    compressor.setKneeDb(kneeDb);
    makeup.prepare(spec.sampleRate, rampSeconds);
    reset();
}

void CompressorBlock::reset() noexcept
{
    compressor.reset();
    makeup.setCurrentAndTarget(decibelsToGain(param(level)));
    reductionDb.store(0.0f, std::memory_order_relaxed);
}

void CompressorBlock::process(AudioView audio) noexcept
{
    compressor.setThresholdDb(param(threshold));
    compressor.setRatio(param(ratio));
    compressor.setTimes(param(attack), param(release));
    makeup.setTarget(decibelsToGain(param(level)));

    const int channels = std::min(audio.numChannels, 2);
    float* l = audio.channel(0);
    float* r = channels > 1 ? audio.channel(1) : nullptr;
    for (int i = 0; i < audio.numSamples; ++i)
    {
        const double peak = r != nullptr ? std::max(std::abs(l[i]), std::abs(r[i])) : std::abs(l[i]);
        const auto g = static_cast<float>(compressor.processLevel(peak)) * makeup.next();
        l[i] *= g;
        if (r != nullptr)
            r[i] *= g;
    }
    reductionDb.store(static_cast<float>(compressor.getReductionDb()), std::memory_order_relaxed);
}

// ---- Green Drive -----------------------------------------------------------------------------

BlockInfo GreenDriveBlock::describe()
{
    return {"drive.green",
            "Green Drive",
            BlockCategory::Drive,
            false,
            {ParameterSpec::knob("drive", "Drive", 5.0f), ParameterSpec::knob("tone", "Tone", 5.0f),
             ParameterSpec::knob("level", "Level", 5.0f)}};
}

GreenDriveBlock::GreenDriveBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

void GreenDriveBlock::prepare(const ProcessSpec& spec)
{
    fs = spec.sampleRate;
    oversampler.prepare(2, spec.maxBlockSize); // 4x
    stage.prepare(fs * oversampler.getFactor());
    // The pedal's 1k / 0.22uF low-pass after the clipping stage.
    lowPassCoeff = std::exp(-2.0 * std::numbers::pi * 723.0 / fs);
    dcBlock.setCoefficients(dsp::BiquadCoefficients::highPass(fs, 10.0, 0.5));
    outputGain.prepare(fs, rampSeconds);
    reset();
}

void GreenDriveBlock::reset() noexcept
{
    oversampler.reset();
    stage.reset();
    lowPassState = 0.0;
    toneShelf.reset();
    dcBlock.reset();
    driveNow = getInfo().parameters[drive].toNormalised(param(drive));
    stage.setDrive(driveNow);
    toneNow = getInfo().parameters[tone].toNormalised(param(tone));
    updateTone(toneNow);
    outputGain.setCurrentAndTarget(static_cast<float>(2.0 * audioTaper(getInfo().parameters[level].toNormalised(param(level)))));
}

int GreenDriveBlock::getLatencySamples() const noexcept
{
    return static_cast<int>(std::lround(oversampler.getLatencyInSamples()));
}

void GreenDriveBlock::updateTone(double toneValue) noexcept
{
    // Grey-box tone control: from the bare 723 Hz roll-off (dark) to a lift that keeps the
    // response near flat up to about 3 kHz (bright).
    toneShelf.setCoefficients(dsp::BiquadCoefficients::highShelf(fs, 1200.0, 20.0 * toneValue));
}

void GreenDriveBlock::process(AudioView audio) noexcept
{
    const auto& specs = getInfo().parameters;
    driveNow += controlGlide * (specs[drive].toNormalised(param(drive)) - driveNow);
    stage.setDrive(driveNow);
    const double toneTarget = specs[tone].toNormalised(param(tone));
    if (std::abs(toneTarget - toneNow) > 1e-4)
    {
        toneNow += controlGlide * (toneTarget - toneNow);
        updateTone(toneNow);
    }
    outputGain.setTarget(static_cast<float>(2.0 * audioTaper(specs[level].toNormalised(param(level)))));

    float* x = audio.channel(0);
    const int n = audio.numSamples;
    for (int i = 0; i < n; ++i)
        x[i] = static_cast<float>(x[i] * inputVoltsAtFullScale);

    float* up = oversampler.upsample(x, n);
    const int upCount = n * oversampler.getFactor();
    for (int i = 0; i < upCount; ++i)
        up[i] = static_cast<float>(stage.processSample(up[i]));
    oversampler.downsample(up, x, n);

    for (int i = 0; i < n; ++i)
    {
        lowPassState = (1.0 - lowPassCoeff) * dcBlock.processSample(x[i]) + lowPassCoeff * lowPassState;
        x[i] = static_cast<float>(toneShelf.processSample(lowPassState) / inputVoltsAtFullScale) * outputGain.next();
    }
}

// ---- Parametric EQ ---------------------------------------------------------------------------

BlockInfo ParametricEqBlock::describe()
{
    return {"eq.parametric",
            "Parametric EQ",
            BlockCategory::Eq,
            true,
            {ParameterSpec::logarithmic("low_cut", "Low Cut", 20.0f, 500.0f, 20.0f, "Hz"),
             ParameterSpec::logarithmic("low_freq", "Low Freq", 40.0f, 500.0f, 100.0f, "Hz"),
             ParameterSpec::linear("low_gain", "Low Gain", -15.0f, 15.0f, 0.0f, "dB"),
             ParameterSpec::logarithmic("mid1_freq", "Mid 1 Freq", 100.0f, 2000.0f, 400.0f, "Hz"),
             ParameterSpec::linear("mid1_gain", "Mid 1 Gain", -15.0f, 15.0f, 0.0f, "dB"),
             ParameterSpec::logarithmic("mid1_q", "Mid 1 Q", 0.3f, 5.0f, 1.0f),
             ParameterSpec::logarithmic("mid2_freq", "Mid 2 Freq", 500.0f, 8000.0f, 2000.0f, "Hz"),
             ParameterSpec::linear("mid2_gain", "Mid 2 Gain", -15.0f, 15.0f, 0.0f, "dB"),
             ParameterSpec::logarithmic("mid2_q", "Mid 2 Q", 0.3f, 5.0f, 1.0f),
             ParameterSpec::logarithmic("high_freq", "High Freq", 1000.0f, 16000.0f, 5000.0f, "Hz"),
             ParameterSpec::linear("high_gain", "High Gain", -15.0f, 15.0f, 0.0f, "dB"),
             ParameterSpec::logarithmic("high_cut", "High Cut", 2000.0f, 20000.0f, 20000.0f, "Hz"),
             ParameterSpec::linear("level", "Level", -12.0f, 12.0f, 0.0f, "dB")}};
}

ParametricEqBlock::ParametricEqBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store))
{
}

void ParametricEqBlock::prepare(const ProcessSpec& spec)
{
    fs = spec.sampleRate;
    gain.prepare(fs, rampSeconds);
    reset();
}

void ParametricEqBlock::reset() noexcept
{
    for (auto& channel : filters)
        for (auto& f : channel)
            f.reset();
    glide(true);
    gain.setCurrentAndTarget(decibelsToGain(param(level)));
}

void ParametricEqBlock::glide(bool snap) noexcept
{
    const auto& specs = getInfo().parameters;
    bool changed = snap;
    for (size_t i = 0; i < level; ++i) // level is applied by `gain`
    {
        const double target = specs[i].toNormalised(param(static_cast<int>(i)));
        const double delta = target - current[i];
        if (snap || std::abs(delta) < 1e-5)
        {
            changed = changed || std::abs(delta) > 0.0;
            current[i] = target;
        }
        else
        {
            current[i] += controlGlide * delta;
            changed = true;
        }
    }
    if (!changed)
        return;

    auto value = [&](Param p) { return static_cast<double>(specs[p].fromNormalised(static_cast<float>(current[p]))); };
    const double nyquistGuard = 0.45 * fs;
    const std::array<dsp::BiquadCoefficients, numBands> c{
        dsp::BiquadCoefficients::highPass(fs, std::min(value(lowCut), nyquistGuard)),
        dsp::BiquadCoefficients::lowShelf(fs, std::min(value(lowFreq), nyquistGuard), value(lowGain)),
        dsp::BiquadCoefficients::peak(fs, std::min(value(mid1Freq), nyquistGuard), value(mid1Q), value(mid1Gain)),
        dsp::BiquadCoefficients::peak(fs, std::min(value(mid2Freq), nyquistGuard), value(mid2Q), value(mid2Gain)),
        dsp::BiquadCoefficients::highShelf(fs, std::min(value(highFreq), nyquistGuard), value(highGain)),
        dsp::BiquadCoefficients::lowPass(fs, std::min(value(highCut), nyquistGuard))};
    for (auto& channel : filters)
        for (size_t b = 0; b < numBands; ++b)
            channel[b].setCoefficients(c[b]);
}

double ParametricEqBlock::magnitudeAt(double frequency) const noexcept
{
    double m = gain.getTarget();
    for (const auto& f : filters[0])
        m *= f.magnitudeAt(fs, frequency);
    return m;
}

void ParametricEqBlock::process(AudioView audio) noexcept
{
    gain.setTarget(decibelsToGain(param(level)));
    const int channels = std::min(audio.numChannels, 2);
    for (int start = 0; start < audio.numSamples; start += updateInterval)
    {
        glide(false);
        const int end = std::min(audio.numSamples, start + updateInterval);
        for (int i = start; i < end; ++i)
        {
            const float g = gain.next();
            for (int ch = 0; ch < channels; ++ch)
            {
                double y = audio.channel(ch)[i];
                for (auto& f : filters[ch])
                    y = f.processSample(y);
                audio.channel(ch)[i] = static_cast<float>(y) * g;
            }
        }
    }
}

} // namespace sm::blocks
