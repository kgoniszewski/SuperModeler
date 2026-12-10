// SPDX-License-Identifier: GPL-3.0-only
#include "sm/blocks/Blocks.h"

#include "sm/blocks/Effects.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>

namespace sm::blocks
{

namespace
{
constexpr double rampSeconds = 0.02;
constexpr double controlGlide = 0.25; // per block, towards the knob target
} // namespace

// ---- Gate ------------------------------------------------------------------------------------

BlockInfo GateBlock::describe()
{
    return {"dyn.noise_gate", "Noise Gate", BlockCategory::Dynamics, false,
            {ParameterSpec::linear("threshold", "Threshold", -96.0f, -20.0f, -60.0f, "dB")}};
}

GateBlock::GateBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

void GateBlock::prepare(const ProcessSpec& spec)
{
    gate.prepare(spec.sampleRate);
}

void GateBlock::reset() noexcept
{
    gate.reset();
}

void GateBlock::process(AudioView audio) noexcept
{
    gate.setThresholdDb(param(threshold));
    float* x = audio.channel(0);
    for (int i = 0; i < audio.numSamples; ++i)
        x[i] = static_cast<float>(gate.processSample(x[i]));
}

// ---- Amp -------------------------------------------------------------------------------------

TubeAmpBlock::TubeAmpBlock(const AmpModel& m, std::shared_ptr<ParameterStore> store)
    : Block(m.info, std::move(store)), model(m)
{
}

void TubeAmpBlock::prepare(const ProcessSpec& spec)
{
    oversampler.prepare(2, spec.maxBlockSize); // 4x
    amp.prepare(spec.sampleRate * oversampler.getFactor(), model.design);
    current.assign(model.info.parameters.size(), 0.0);
    outputTrim = static_cast<float>(std::pow(10.0, model.outputTrimDb / 20.0));
    updateControls(true);
    reset();
}

void TubeAmpBlock::reset() noexcept
{
    oversampler.reset();
    amp.reset();
}

int TubeAmpBlock::getLatencySamples() const noexcept
{
    return static_cast<int>(std::lround(oversampler.getLatencyInSamples()));
}

void TubeAmpBlock::updateControls(bool snap) noexcept
{
    const auto& specs = model.info.parameters;
    for (size_t i = 0; i < current.size(); ++i)
    {
        const double target = specs[i].toNormalised(param(static_cast<int>(i)));
        const bool continuous = specs[i].curve == ParameterCurve::Linear || specs[i].curve == ParameterCurve::Logarithmic;
        current[i] = snap || !continuous ? target : current[i] + controlGlide * (target - current[i]);
    }
    amp.setControls(current, snap);
}

void TubeAmpBlock::process(AudioView audio) noexcept
{
    updateControls(false);
    float* x = audio.channel(0);
    const int n = audio.numSamples;
    for (int i = 0; i < n; ++i)
        x[i] = static_cast<float>(x[i] * inputVoltsAtFullScale);

    float* up = oversampler.upsample(x, n);
    const int upCount = n * oversampler.getFactor();
    for (int i = 0; i < upCount; ++i)
        up[i] = static_cast<float>(amp.processSample(up[i]));
    oversampler.downsample(up, x, n);
    for (int i = 0; i < n; ++i)
        x[i] *= outputTrim;
}

// ---- Cab -------------------------------------------------------------------------------------

BlockInfo CabBlock::describe()
{
    return {"cab.ir", "Cab IR", BlockCategory::Cab, false,
            {ParameterSpec::linear("level", "Level", -24.0f, 12.0f, 0.0f, "dB")}};
}

CabBlock::CabBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

void CabBlock::copyStateFrom(const Block& other)
{
    const auto* cab = dynamic_cast<const CabBlock*>(&other);
    if (cab == nullptr || cab->cabinet.isUsingBuiltIn())
        return;
    cabinet.loadUserImpulse(cab->cabinet.getUserImpulse(), cab->cabinet.getUserImpulseRate(),
                            cab->cabinet.getImpulseName());
}

void CabBlock::prepare(const ProcessSpec& spec)
{
    cabinet.prepare(spec.sampleRate);
    gain.prepare(spec.sampleRate, rampSeconds);
    reset();
}

void CabBlock::reset() noexcept
{
    cabinet.reset();
    gain.setCurrentAndTarget(decibelsToGain(param(level)));
}

void CabBlock::process(AudioView audio) noexcept
{
    float* x = audio.channel(0);
    cabinet.process(x, audio.numSamples);
    gain.setTarget(decibelsToGain(param(level)));
    for (int i = 0; i < audio.numSamples; ++i)
        x[i] *= gain.next();
}

// ---- Delay -----------------------------------------------------------------------------------

BlockInfo DelayBlock::describe()
{
    return {"delay.digital",
            "Digital Delay",
            BlockCategory::Delay,
            true,
            {ParameterSpec::logarithmic("time", "Time", 20.0f, 2000.0f, 400.0f, "ms"),
             ParameterSpec::linear("feedback", "Feedback", 0.0f, 95.0f, 35.0f, "%"),
             ParameterSpec::linear("mix", "Mix", 0.0f, 100.0f, 30.0f, "%"),
             ParameterSpec::logarithmic("tone", "Tone", 1000.0f, 20000.0f, 6000.0f, "Hz")}};
}

DelayBlock::DelayBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

void DelayBlock::prepare(const ProcessSpec& spec)
{
    fs = spec.sampleRate;
    const auto length = static_cast<size_t>(std::ceil(maxDelaySeconds * fs)) + 4;
    for (auto& line : lines)
        line.assign(length, 0.0f);
    feedbackGain.prepare(fs, rampSeconds);
    wet.prepare(fs, rampSeconds);
    dry.prepare(fs, rampSeconds);
    reset();
}

void DelayBlock::reset() noexcept
{
    for (auto& line : lines)
        std::fill(line.begin(), line.end(), 0.0f);
    writePos = 0;
    delaySamples = param(time) * 1e-3 * fs;
    toneState[0] = toneState[1] = 0.0;
    feedbackGain.setCurrentAndTarget(param(feedback) * 0.01f);
    const float m = param(mix) * 0.01f;
    wet.setCurrentAndTarget(m);
    dry.setCurrentAndTarget(1.0f - m);
}

double DelayBlock::getTailSeconds() const noexcept
{
    // Time for the feedback to decay by 60 dB.
    const double fb = std::max(0.01, static_cast<double>(param(feedback)) * 0.01);
    return param(time) * 1e-3 * std::ceil(-3.0 / std::log10(fb));
}

void DelayBlock::process(AudioView audio) noexcept
{
    const double target = std::clamp(param(time) * 1e-3 * fs, 2.0, maxDelaySeconds * fs);
    feedbackGain.setTarget(param(feedback) * 0.01f);
    const float m = param(mix) * 0.01f;
    wet.setTarget(m);
    dry.setTarget(1.0f - m);
    const double toneCoeff = std::exp(-2.0 * std::numbers::pi * param(tone) / fs);
    const double glide = 1.0 - std::exp(-1.0 / (0.05 * fs)); // time changes glide over ~50 ms

    const size_t length = lines[0].size();
    const int channels = std::min(audio.numChannels, 2);
    for (int i = 0; i < audio.numSamples; ++i)
    {
        delaySamples += glide * (target - delaySamples);
        const double readPos = static_cast<double>(writePos) + static_cast<double>(length) - delaySamples;
        const auto i0 = static_cast<size_t>(readPos);
        const auto frac = static_cast<float>(readPos - static_cast<double>(i0));
        const float fb = feedbackGain.next(), w = wet.next(), d = dry.next();

        for (int ch = 0; ch < channels; ++ch)
        {
            auto& line = lines[ch];
            const float a = line[i0 % length], b = line[(i0 + 1) % length];
            const float delayed = a + frac * (b - a);
            toneState[ch] = (1.0 - toneCoeff) * delayed + toneCoeff * toneState[ch];
            float* x = audio.channel(ch);
            const auto repeat = static_cast<float>(toneState[ch]); // tone shapes every repeat
            line[writePos] = x[i] + fb * repeat;
            x[i] = d * x[i] + w * repeat;
        }
        writePos = (writePos + 1) % length;
    }
}

// ---- Volume ----------------------------------------------------------------------------------

BlockInfo VolumeBlock::describe()
{
    return {"util.volume", "Volume", BlockCategory::Utility, true,
            {ParameterSpec::linear("gain", "Gain", -60.0f, 12.0f, 0.0f, "dB")}};
}

VolumeBlock::VolumeBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

void VolumeBlock::prepare(const ProcessSpec& spec)
{
    gain.prepare(spec.sampleRate, rampSeconds);
    reset();
}

void VolumeBlock::reset() noexcept
{
    gain.setCurrentAndTarget(decibelsToGain(param(gainDb)));
}

void VolumeBlock::process(AudioView audio) noexcept
{
    gain.setTarget(decibelsToGain(param(gainDb)));
    for (int i = 0; i < audio.numSamples; ++i)
    {
        const float g = gain.next();
        for (int ch = 0; ch < audio.numChannels; ++ch)
            audio.channel(ch)[i] *= g;
    }
}

// ---- Mixer ----------------------------------------------------------------------------------

BlockInfo MixerBlock::describe()
{
    return {std::string(mixerTypeId),
            "Mixer",
            BlockCategory::Utility,
            true,
            {ParameterSpec::linear("level_a", "Level A", -60.0f, 12.0f, 0.0f, "dB"),
             ParameterSpec::linear("pan_a", "Pan A", -100.0f, 100.0f, 0.0f, "%"),
             ParameterSpec::linear("level_b", "Level B", -60.0f, 12.0f, 0.0f, "dB"),
             ParameterSpec::linear("pan_b", "Pan B", -100.0f, 100.0f, 0.0f, "%")}};
}

MixerBlock::MixerBlock(std::shared_ptr<ParameterStore> store) : Block(describe(), std::move(store)) {}

namespace
{
/** Left and right gains for a level and a pan (-100..100), constant power, unity at centre. */
void panGains(float levelDb, float pan, float& left, float& right) noexcept
{
    const float g = decibelsToGain(levelDb);
    const double angle = (static_cast<double>(pan) * 0.01 + 1.0) * std::numbers::pi * 0.25; // 0..pi/2
    left = static_cast<float>(g * std::cos(angle) * std::numbers::sqrt2);
    right = static_cast<float>(g * std::sin(angle) * std::numbers::sqrt2);
}
} // namespace

void MixerBlock::prepare(const ProcessSpec& spec)
{
    for (auto& g : gains)
        g.prepare(spec.sampleRate, rampSeconds);
    reset();
}

void MixerBlock::reset() noexcept
{
    float l = 0.0f, r = 0.0f;
    panGains(param(levelA), param(panA), l, r);
    gains[0].setCurrentAndTarget(l);
    gains[1].setCurrentAndTarget(r);
    panGains(param(levelB), param(panB), l, r);
    gains[2].setCurrentAndTarget(l);
    gains[3].setCurrentAndTarget(r);
}

void MixerBlock::mix(AudioView a, AudioView b, AudioView out) noexcept
{
    float l = 0.0f, r = 0.0f;
    panGains(param(levelA), param(panA), l, r);
    gains[0].setTarget(l);
    gains[1].setTarget(r);
    panGains(param(levelB), param(panB), l, r);
    gains[2].setTarget(l);
    gains[3].setTarget(r);

    for (int i = 0; i < out.numSamples; ++i)
    {
        const float al = a.channel(0)[i], ar = a.channel(1)[i], bl = b.channel(0)[i], br = b.channel(1)[i];
        out.channel(0)[i] = gains[0].next() * al + gains[2].next() * bl;
        out.channel(1)[i] = gains[1].next() * ar + gains[3].next() * br;
    }
}

// ---- Registry --------------------------------------------------------------------------------

namespace
{
struct Entry
{
    BlockInfo info;
    std::function<std::unique_ptr<Block>(std::shared_ptr<ParameterStore>)> create;
};

template <typename T>
Entry entry()
{
    return {T::describe(), [](std::shared_ptr<ParameterStore> store) { return std::make_unique<T>(std::move(store)); }};
}

const std::vector<Entry>& registry()
{
    static const std::vector<Entry> entries = [] {
        std::vector<Entry> v{entry<GateBlock>(), entry<CompressorBlock>(), entry<GreenDriveBlock>()};
        for (const auto& m : ampModels())
            v.push_back({m.info, [&m](std::shared_ptr<ParameterStore> store) {
                             return std::make_unique<TubeAmpBlock>(m, std::move(store));
                         }});
        for (auto e : {entry<CabBlock>(), entry<ParametricEqBlock>(), entry<ChorusBlock>(),
                        entry<DelayBlock>(), entry<SpringReverbBlock>(), entry<HallReverbBlock>(),
                        entry<VolumeBlock>()})
            v.push_back(std::move(e));
        return v;
    }();
    return entries;
}
} // namespace

const std::vector<BlockInfo>& blockTypes()
{
    static const std::vector<BlockInfo> infos = [] {
        std::vector<BlockInfo> v;
        for (const auto& e : registry())
            v.push_back(e.info);
        return v;
    }();
    return infos;
}

std::unique_ptr<Block> createBlock(std::string_view typeId, std::shared_ptr<ParameterStore> store)
{
    if (typeId == mixerTypeId)
        return std::make_unique<MixerBlock>(std::move(store));
    for (const auto& e : registry())
        if (e.info.typeId == typeId)
            return e.create(std::move(store));
    return nullptr;
}

} // namespace sm::blocks
