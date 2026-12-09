// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/PowerAmp.h"
#include "sm/amp/ToneStack.h"
#include "sm/amp/AmpDesigns.h"
#include "sm/circuit/LinearCircuit.h"
#include "sm/dsp/NoiseGate.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{
double sinePeak(auto&& process, double amplitude, double freq, double fs, double seconds = 0.3)
{
    double peak = 0.0;
    const int n = static_cast<int>(fs * seconds);
    for (int i = 0; i < n; ++i)
    {
        const double y = process(amplitude * std::sin(2.0 * std::numbers::pi * freq * i / fs));
        if (i > n / 2)
            peak = std::max(peak, std::abs(y));
    }
    return peak;
}
} // namespace

TEST_CASE("LinearCircuit RC low-pass matches the analogue magnitude")
{
    // in --R-- out --C-- gnd, corner 1 kHz.
    const double r = 10e3, c = 1.0 / (2.0 * std::numbers::pi * 1000.0 * r);
    for (double f : {100.0, 1000.0, 5000.0})
    {
        sm::circuit::LinearCircuit lc(3, 1);
        lc.addResistor(1, 2, r);
        lc.addCapacitor(2, 0, c);
        lc.prepare(192000.0);
        const double peak = sinePeak([&](double x) { lc.processSample(x); return lc.nodeVoltage(2); }, 1.0, f, 192000.0);
        const double expected = 1.0 / std::sqrt(1.0 + (f / 1000.0) * (f / 1000.0));
        INFO(f << " Hz");
        REQUIRE_THAT(peak, WithinAbs(expected, 0.01));
    }
}

TEST_CASE("LinearCircuit resistor changes take effect")
{
    sm::circuit::LinearCircuit lc(3, 1);
    lc.addResistor(1, 2, 1e3);
    const int bottom = lc.addResistor(2, 0, 1e3);
    lc.prepare(48000.0);
    lc.processSample(1.0);
    REQUIRE_THAT(lc.nodeVoltage(2), WithinAbs(0.5, 1e-12));
    lc.setResistance(bottom, 3e3);
    lc.processSample(1.0);
    REQUIRE_THAT(lc.nodeVoltage(2), WithinAbs(0.75, 1e-12));
}

TEST_CASE("Audio taper is 10 percent at half rotation")
{
    REQUIRE_THAT(sm::amp::ToneStack::audioTaper(0.0), WithinAbs(0.0, 1e-12));
    REQUIRE_THAT(sm::amp::ToneStack::audioTaper(0.5), WithinAbs(0.1, 1e-12));
    REQUIRE_THAT(sm::amp::ToneStack::audioTaper(1.0), WithinAbs(1.0, 1e-12));
}

TEST_CASE("Tone stack treble knob moves the high end")
{
    auto highs = [](double treble) {
        sm::amp::ToneStack ts;
        ts.prepare(96000.0);
        ts.setControls(treble, 0.5, 0.5);
        return sinePeak([&](double x) { return ts.processSample(x); }, 1.0, 5000.0, 96000.0);
    };
    REQUIRE(highs(1.0) > 2.0 * highs(0.2));
}

TEST_CASE("Power amp output is bounded, roughly symmetric and sags under load")
{
    sm::amp::PowerAmp pa;
    pa.prepare(192000.0);
    double pos = 0.0, neg = 0.0;
    const int n = 192000;
    for (int i = 0; i < n; ++i)
    {
        const double y = pa.processSample(20.0 * std::sin(2.0 * std::numbers::pi * 200.0 * i / 192000.0));
        if (i > n / 2)
        {
            pos = std::max(pos, y);
            neg = std::min(neg, y);
        }
    }
    REQUIRE(pos < 1.6);
    REQUIRE(-neg < 1.6);
    REQUIRE_THAT(pos / -neg, WithinAbs(1.0, 0.15)); // push-pull cancels most even-order asymmetry
    REQUIRE(pa.getSupplyRatio() < 0.95);
    REQUIRE(pa.getSupplyRatio() >= 0.6);
}

TEST_CASE("Noise gate closes on noise and opens on playing")
{
    sm::dsp::NoiseGate gate;
    gate.prepare(48000.0);
    gate.setThresholdDb(-50.0);

    double last = 1.0;
    for (int i = 0; i < 48000; ++i)
        last = gate.processSample(((i * 7919) % 200 - 100) * 1e-6); // ~ -80 dBFS noise
    REQUIRE_FALSE(gate.isOpen());
    REQUIRE(std::abs(last) < 1e-6);

    double peak = 0.0;
    for (int i = 0; i < 4800; ++i)
        peak = std::max(peak, std::abs(gate.processSample(0.3 * std::sin(i * 0.05))));
    REQUIRE(gate.isOpen());
    REQUIRE(peak > 0.25);
}

TEST_CASE("Tweed amp: silence in, silence out; more volume, more output")
{
    constexpr double fs = 192000.0;
    sm::amp::TubeAmp amp;
    amp.prepare(fs, sm::amp::designs::usTweedBass());
    for (int i = 0; i < 20000; ++i)
        REQUIRE(std::abs(amp.processSample(0.0)) < 1e-6);

    auto level = [&](double volume) {
        sm::amp::TubeAmp a;
        a.prepare(fs, sm::amp::designs::usTweedBass());
        const double knobs[] = {volume, 0.6, 0.5, 0.5, 0.5};
        a.setControls(knobs, true);
        return sinePeak([&](double x) { return a.processSample(x); }, 0.05, 220.0, fs, 0.25);
    };
    const double quiet = level(0.1), loud = level(0.5);
    REQUIRE(quiet > 0.01);
    REQUIRE(loud > 2.0 * quiet);
    REQUIRE(loud < 2.0);
}

namespace
{
/** RMS of the output, and the amplitude of its 3rd harmonic, for a 220 Hz sine (second half). */
std::pair<double, double> render(const sm::amp::AmpDesign& design, std::vector<double> knobs, double amplitude)
{
    constexpr double fs = 192000.0;
    sm::amp::TubeAmp a;
    a.setControls(knobs);
    a.prepare(fs, design);
    double sumSquares = 0.0, third = 0.0;
    const int n = 96000;
    for (int i = 0; i < n; ++i)
    {
        const double t = 2.0 * std::numbers::pi * i / fs;
        const double y = a.processSample(amplitude * std::sin(220.0 * t));
        if (i >= n / 2)
        {
            sumSquares += y * y;
            third += y * std::sin(660.0 * t);
        }
    }
    return {std::sqrt(sumSquares / (n / 2)), 2.0 * third / (n / 2)};
}
} // namespace

TEST_CASE("Amp models match their golden output")
{
    // 220 Hz sine at 0.3 V. Recorded when each model was tuned; a change here changes the sound,
    // so update the values only on purpose. The tolerance allows for floating-point contraction
    // differences between compilers and CPUs.
    struct Golden
    {
        const char* model;
        double volume, rms, third;
    };
    const auto g = GENERATE(Golden{"tweed", 0.2, 0.6452699574, 0.0489356834},
                            Golden{"tweed", 0.5, 0.7964337931, 0.1792609085},
                            Golden{"tweed", 0.9, 0.8041546848, 0.2384003281},
                            Golden{"twin", 0.2, 0.05580266107, 0.0001143421812},
                            Golden{"twin", 0.5, 0.3015604821, 0.004196194921},
                            Golden{"twin", 0.9, 0.8559584638, 0.2788829675});
    const bool tweed = std::string_view(g.model) == "tweed";
    const auto [rms, third] = tweed ? render(sm::amp::designs::usTweedBass(), {g.volume, 0.7, 0.3, 0.6, 0.8}, 0.3)
                                    : render(sm::amp::designs::usCleanTwin(), {g.volume, 0.6, 0.5, 0.4, 1.0}, 0.3);
    INFO(g.model << " volume " << g.volume);
    REQUIRE_THAT(rms, WithinRel(g.rms, 1e-4));
    REQUIRE_THAT(third, WithinRel(g.third, 1e-3) || WithinAbs(g.third, 1e-6));
}

TEST_CASE("US Clean Twin stays clean where the tweed breaks up")
{
    // Same input, Volume at 4 of 10: the twin is the clean amp of the pair.
    auto thirdRatio = [](const sm::amp::AmpDesign& d, std::vector<double> knobs) {
        const auto [rms, third] = render(d, std::move(knobs), 0.2);
        return std::abs(third) / (rms * std::sqrt(2.0));
    };
    const double twin = thirdRatio(sm::amp::designs::usCleanTwin(), {0.4, 0.6, 0.5, 0.4, 0.0});
    const double tweed = thirdRatio(sm::amp::designs::usTweedBass(), {0.4, 0.6, 0.5, 0.4, 0.5});
    INFO("3rd harmonic ratio: twin " << twin << ", tweed " << tweed);
    REQUIRE(twin < 0.02);
    REQUIRE(tweed > 3.0 * twin);

    // Turned up, it does break up.
    REQUIRE(thirdRatio(sm::amp::designs::usCleanTwin(), {1.0, 0.6, 0.5, 0.4, 0.0}) > 0.05);
}

TEST_CASE("US Clean Twin bright switch lifts highs at low volume only")
{
    auto level = [](double volume, double bright, double freq) {
        constexpr double fs = 192000.0;
        sm::amp::TubeAmp a;
        const double knobs[] = {volume, 0.5, 0.5, 0.5, bright};
        a.setControls(knobs);
        a.prepare(fs, sm::amp::designs::usCleanTwin());
        return sinePeak([&](double x) { return a.processSample(x); }, 0.01, freq, fs, 0.2);
    };
    const double lowGain = level(0.3, 1.0, 4000.0) / level(0.3, 0.0, 4000.0);
    const double fullGain = level(1.0, 1.0, 4000.0) / level(1.0, 0.0, 4000.0);
    INFO("bright gain at 4 kHz: volume 3 " << lowGain << ", volume 10 " << fullGain);
    REQUIRE(lowGain > 1.5);
    REQUIRE_THAT(fullGain, WithinAbs(1.0, 0.05));
    REQUIRE_THAT(level(0.3, 1.0, 100.0) / level(0.3, 0.0, 100.0), WithinAbs(1.0, 0.05));
}
