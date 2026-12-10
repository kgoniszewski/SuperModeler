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

// ---- Chorus ----------------------------------------------------------------------------------

BlockInfo ChorusBlock::describe()
{
    return {"mod.chorus",
            "Chorus",
            BlockCategory::Modulation,
            true,
            {ParameterSpec::logarithmic("rate", "Rate", 0.1f, 5.0f, 0.8f, "Hz"),
             ParameterSpec::linear("depth", "Depth", 0.0f, 100.0f, 50.0f, "%"),
             ParameterSpec::linear("mix", "Mix", 0.0f, 100.0f, 50.0f, "%"),
             ParameterSpec::logarithmic("tone", "Tone", 2000.0f, 20000.0f, 8000.0f, "Hz")}};
}

ChorusBlock::ChorusBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

void ChorusBlock::prepare(const ProcessSpec& spec)
{
    fs = spec.sampleRate;
    for (auto& line : lines)
        line.prepare(static_cast<size_t>(std::ceil((centreMs + maxSwingMs) * 1e-3 * fs)) + 4);
    swing.prepare(fs, rampSeconds);
    wet.prepare(fs, rampSeconds);
    dry.prepare(fs, rampSeconds);
    reset();
}

void ChorusBlock::reset() noexcept
{
    for (auto& line : lines)
        line.reset();
    phase = 0.0;
    toneState[0] = toneState[1] = 0.0;
    swing.setCurrentAndTarget(static_cast<float>(param(depth) * 0.01 * maxSwingMs * 1e-3 * fs));
    const float m = param(mix) * 0.01f;
    wet.setCurrentAndTarget(m);
    dry.setCurrentAndTarget(1.0f - m);
}

void ChorusBlock::process(AudioView audio) noexcept
{
    swing.setTarget(static_cast<float>(param(depth) * 0.01 * maxSwingMs * 1e-3 * fs));
    const float m = param(mix) * 0.01f;
    wet.setTarget(m);
    dry.setTarget(1.0f - m);
    const double increment = param(rate) / fs;
    const double toneCoeff = std::exp(-2.0 * std::numbers::pi * std::min<double>(param(tone), 0.45 * fs) / fs);
    const double centre = centreMs * 1e-3 * fs;
    const int channels = std::min(audio.numChannels, 2);

    for (int i = 0; i < audio.numSamples; ++i)
    {
        const double sw = swing.next();
        const float w = wet.next(), d = dry.next();
        for (int ch = 0; ch < channels; ++ch)
        {
            const double lfo = std::sin(2.0 * std::numbers::pi * (phase + 0.25 * ch));
            float* x = audio.channel(ch);
            lines[ch].push(x[i]);
            const double delayed = lines[ch].readCubic(centre + sw * lfo);
            toneState[ch] = (1.0 - toneCoeff) * delayed + toneCoeff * toneState[ch];
            x[i] = d * x[i] + w * static_cast<float>(toneState[ch]);
        }
        phase += increment;
        if (phase >= 1.0)
            phase -= 1.0;
    }
}

// ---- Spring reverb ---------------------------------------------------------------------------

namespace
{
// Round trip of each spring and the delay of its diffuser, left and right; no two share a ratio,
// so their echoes never line up.
constexpr double springLengthMs[2][SpringReverbBlock::numSprings] = {{33.3, 41.9, 50.3}, {36.7, 45.1, 55.9}};
constexpr double springDiffuserMs[2][SpringReverbBlock::numSprings] = {{7.3, 5.9, 8.9}, {6.7, 8.3, 5.3}};
}

BlockInfo SpringReverbBlock::describe()
{
    return {"reverb.spring",
            "Spring Reverb",
            BlockCategory::Reverb,
            true,
            {ParameterSpec::knob("dwell", "Dwell", 5.0f),
             ParameterSpec::logarithmic("decay", "Decay", 0.5f, 6.0f, 2.0f, "s"),
             ParameterSpec::logarithmic("tone", "Tone", 1500.0f, 6000.0f, 3500.0f, "Hz"),
             ParameterSpec::linear("mix", "Mix", 0.0f, 100.0f, 25.0f, "%")}};
}

SpringReverbBlock::SpringReverbBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store))
{
}

void SpringReverbBlock::prepare(const ProcessSpec& spec)
{
    fs = spec.sampleRate;
    stretch = std::clamp(static_cast<int>(std::lround(fs / (2.0 * dispersionCutoff))), 1, maxStretch);
    for (int ch = 0; ch < 2; ++ch)
        for (int k = 0; k < numSprings; ++k)
        {
            auto& s = springs[ch][k];
            s.diffuserLength = static_cast<size_t>(std::lround(springDiffuserMs[ch][k] * 1e-3 * fs));
            s.length = static_cast<size_t>(std::lround(springLengthMs[ch][k] * 1e-3 * fs)) - s.diffuserLength;
            s.loop.prepare(s.length + 1);
            s.diffuser.prepare(s.diffuserLength + 1);
        }
    wet.prepare(fs, rampSeconds);
    dry.prepare(fs, rampSeconds);
    drive.prepare(fs, rampSeconds);
    reset();
}

void SpringReverbBlock::reset() noexcept
{
    for (auto& channel : springs)
        for (auto& s : channel)
    {
        s.loop.reset();
        s.diffuser.reset();
        for (auto& row : s.apX)
            std::fill(std::begin(row), std::end(row), 0.0f);
        for (auto& row : s.apY)
            std::fill(std::begin(row), std::end(row), 0.0f);
        s.lowPass = s.highPass = s.highPassIn = 0.0;
        s.feedback = 0.0f;
    }
    apPos = 0;
    const float m = param(mix) * 0.01f;
    wet.setCurrentAndTarget(m);
    dry.setCurrentAndTarget(1.0f - m);
    drive.setCurrentAndTarget(static_cast<float>(std::pow(10.0, param(dwell) * 0.1))); // 1..10
}

double SpringReverbBlock::getTailSeconds() const noexcept
{
    return param(decay);
}

float SpringReverbBlock::runSpring(Spring& s, float input, double lowPassCoeff) noexcept
{
    // Dispersion: stretched all-passes y[n] = a x[n] + x[n-K] - a y[n-K].
    auto x = input + s.feedback;
    const auto a = static_cast<float>(allpassCoeff);
    for (int k = 0; k < numAllpasses; ++k)
    {
        const float y = a * x + s.apX[k][apPos] - a * s.apY[k][apPos];
        s.apX[k][apPos] = x;
        s.apY[k][apPos] = y;
        x = y;
    }
    // Diffuser: a Schroeder all-pass, so each round trip comes back smeared, not as one click.
    const auto g = static_cast<float>(diffuserGain);
    const float held = s.diffuser.read(s.diffuserLength - 1);
    const float v = x + g * held;
    s.diffuser.push(v);
    x = held - g * v;

    const float delayed = s.loop.read(s.length - 1);
    s.loop.push(x);

    s.lowPass = (1.0 - lowPassCoeff) * delayed + lowPassCoeff * s.lowPass;
    constexpr double hpPole = 0.995; // about 40 Hz at 48 kHz: keeps the loop free of rumble
    s.highPass = hpPole * (s.highPass + s.lowPass - s.highPassIn);
    s.highPassIn = s.lowPass;
    s.feedback = static_cast<float>(s.feedbackGain * s.highPass);
    return static_cast<float>(s.highPass);
}

void SpringReverbBlock::process(AudioView audio) noexcept
{
    const float m = param(mix) * 0.01f;
    wet.setTarget(m);
    dry.setTarget(1.0f - m);
    drive.setTarget(static_cast<float>(std::pow(10.0, param(dwell) * 0.1)));
    const double lowPassCoeff = std::exp(-2.0 * std::numbers::pi * param(tone) / fs);
    for (auto& channel : springs)
        for (auto& s : channel)
            s.feedbackGain = std::pow(10.0, -3.0 * static_cast<double>(s.length + s.diffuserLength)
                                                / (fs * static_cast<double>(param(decay))));
    const float springMix = 1.0f / std::sqrt(static_cast<float>(numSprings));

    const int channels = std::min(audio.numChannels, 2);
    for (int i = 0; i < audio.numSamples; ++i)
    {
        const float g = drive.next(), w = wet.next(), d = dry.next();
        const float norm = 1.0f / std::sqrt(g);
        for (int ch = 0; ch < 2; ++ch)
        {
            float* x = audio.channel(std::min(ch, channels - 1));
            // The tank driver: a soft clipper, louder and more compressed as Dwell goes up.
            const float in = std::tanh(g * x[i]) * norm;
            float out = 0.0f;
            for (auto& s : springs[ch])
                out += runSpring(s, in, lowPassCoeff);
            out *= springMix;
            if (ch < channels)
                x[i] = d * x[i] + w * out;
        }
        apPos = apPos + 1 == stretch ? 0 : apPos + 1;
    }
}

// ---- Hall reverb -----------------------------------------------------------------------------

namespace
{
constexpr double hallLineMs[HallReverbBlock::numLines] = {31.1, 37.3, 41.9, 47.5, 53.9, 61.7, 67.3, 73.9};
constexpr double diffuserMs[HallReverbBlock::numDiffusers] = {4.8, 3.6, 12.7, 9.3};
constexpr double diffuserGain = 0.6;
constexpr double modulationMs = 0.25;
constexpr double modulationHz[4] = {0.51, 0.63, 0.77, 0.91};
} // namespace

BlockInfo HallReverbBlock::describe()
{
    return {"reverb.hall",
            "Hall Reverb",
            BlockCategory::Reverb,
            true,
            {ParameterSpec::logarithmic("decay", "Decay", 0.5f, 10.0f, 2.5f, "s"),
             ParameterSpec::linear("predelay", "Pre-delay", 0.0f, static_cast<float>(maxPredelayMs), 20.0f, "ms"),
             ParameterSpec::logarithmic("damping", "Damping", 1000.0f, 16000.0f, 6000.0f, "Hz"),
             ParameterSpec::linear("mix", "Mix", 0.0f, 100.0f, 25.0f, "%")}};
}

HallReverbBlock::HallReverbBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

void HallReverbBlock::prepare(const ProcessSpec& spec)
{
    fs = spec.sampleRate;
    predelayLine.prepare(static_cast<size_t>(std::ceil(maxPredelayMs * 1e-3 * fs)) + 4);
    for (int k = 0; k < numDiffusers; ++k)
    {
        diffuserLength[k] = static_cast<size_t>(std::lround(diffuserMs[k] * 1e-3 * fs));
        diffusers[k].prepare(diffuserLength[k] + 1);
    }
    for (int k = 0; k < numLines; ++k)
    {
        lineLength[k] = hallLineMs[k] * 1e-3 * fs;
        lines[k].prepare(static_cast<size_t>(std::ceil(lineLength[k] + modulationMs * 1e-3 * fs)) + 4);
    }
    wet.prepare(fs, rampSeconds);
    dry.prepare(fs, rampSeconds);
    predelaySamples.prepare(fs, 0.1);
    reset();
}

void HallReverbBlock::reset() noexcept
{
    predelayLine.reset();
    for (auto& d : diffusers)
        d.reset();
    for (auto& l : lines)
        l.reset();
    std::fill(std::begin(damp), std::end(damp), 0.0);
    lfoPhase = 0.0;
    lastDecay = lastDamping = -1.0;
    updateLoop();
    const float m = param(mix) * 0.01f;
    wet.setCurrentAndTarget(m);
    dry.setCurrentAndTarget(1.0f - m);
    predelaySamples.setCurrentAndTarget(static_cast<float>(param(predelay) * 1e-3 * fs));
}

double HallReverbBlock::getTailSeconds() const noexcept
{
    return param(decay) + param(predelay) * 1e-3;
}

void HallReverbBlock::updateLoop() noexcept
{
    const double t60 = param(decay), cutoff = std::min<double>(param(damping), 0.45 * fs);
    if (exactlyEqual(t60, lastDecay) && exactlyEqual(cutoff, lastDamping))
        return;
    lastDecay = t60;
    lastDamping = cutoff;
    for (int k = 0; k < numLines; ++k)
        gains[k] = std::pow(10.0, -3.0 * lineLength[k] / (fs * t60));
    dampCoeff = std::exp(-2.0 * std::numbers::pi * cutoff / fs);
}

void HallReverbBlock::process(AudioView audio) noexcept
{
    updateLoop();
    const float m = param(mix) * 0.01f;
    wet.setTarget(m);
    dry.setTarget(1.0f - m);
    predelaySamples.setTarget(static_cast<float>(param(predelay) * 1e-3 * fs));
    const double modDepth = modulationMs * 1e-3 * fs;
    const double lfoStep = 1.0 / fs;
    const int channels = std::min(audio.numChannels, 2);
    float* l = audio.channel(0);
    float* r = audio.channel(channels - 1);
    const double inv = 1.0 / std::sqrt(static_cast<double>(numLines));

    for (int i = 0; i < audio.numSamples; ++i)
    {
        predelayLine.push(0.5f * (l[i] + r[i]));
        auto x = predelayLine.readLinear(predelaySamples.next());

        for (int k = 0; k < numDiffusers; ++k)
        {
            const float v = diffusers[k].read(diffuserLength[k] - 1);
            const auto w = static_cast<float>(x + diffuserGain * v);
            diffusers[k].push(w);
            x = static_cast<float>(v - diffuserGain * w);
        }

        double o[numLines], u[numLines];
        for (int k = 0; k < numLines; ++k)
        {
            double delay = lineLength[k] - 1.0;
            if (k < 4)
                delay += modDepth * (1.0 + std::sin(2.0 * std::numbers::pi * (modulationHz[k] * lfoPhase + 0.25 * k)));
            o[k] = lines[k].readCubic(delay);
            damp[k] = (1.0 - dampCoeff) * o[k] + dampCoeff * damp[k];
            u[k] = gains[k] * damp[k];
        }
        // Fast Walsh-Hadamard transform (orthonormal after scaling).
        for (int len = 1; len < numLines; len <<= 1)
            for (int start = 0; start < numLines; start += 2 * len)
                for (int j = start; j < start + len; ++j)
                {
                    const double a = u[j], b = u[j + len];
                    u[j] = a + b;
                    u[j + len] = a - b;
                }
        for (int k = 0; k < numLines; ++k)
            lines[k].push(static_cast<float>(u[k] * inv + ((k & 1) != 0 ? -x : x)));

        const auto outL = static_cast<float>(0.5 * (o[0] - o[2] + o[4] - o[6]));
        const auto outR = static_cast<float>(0.5 * (o[1] - o[3] + o[5] - o[7]));
        const float w = wet.next(), d = dry.next();
        l[i] = d * l[i] + w * outL;
        if (channels > 1)
            r[i] = d * r[i] + w * outR;

        lfoPhase += lfoStep;
        if (lfoPhase >= 1000.0)
            lfoPhase -= 1000.0;
    }
}

} // namespace sm::blocks
