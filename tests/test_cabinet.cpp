// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/Cabinet.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{
double rms(const std::vector<float>& v, size_t from, size_t to)
{
    double e = 0.0;
    for (size_t i = from; i < to; ++i)
        e += static_cast<double>(v[i]) * v[i];
    return std::sqrt(e / static_cast<double>(to - from));
}

/** Sum of squares of the cab's impulse response times the sample rate: equal when the response level is. */
double impulseEnergyPerSecond(sm::dsp::Cabinet& cab, double rate)
{
    std::vector<float> x(static_cast<size_t>(rate)); // 1 s
    x[0] = 1.0f;
    cab.process(x.data(), static_cast<int>(x.size()));
    double e = 0.0;
    for (float v : x)
        e += static_cast<double>(v) * v;
    return e * rate;
}
} // namespace

TEST_CASE("IR resampling keeps a tone's frequency and level")
{
    const double from = 44100.0, to = 96000.0, hz = 1000.0;
    std::vector<float> in(4410);
    for (size_t i = 0; i < in.size(); ++i)
        in[i] = static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / from));

    const auto out = sm::dsp::Cabinet::resample(in, from, to);
    REQUIRE(out.size() == 9600);

    // Away from the edges, the output is the same sine sampled at the new rate.
    double maxError = 0.0;
    for (size_t n = 200; n < out.size() - 200; ++n)
    {
        const double expected = std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(n) / to);
        maxError = std::max(maxError, std::abs(out[n] - expected));
    }
    REQUIRE(maxError < 2e-3);

    // Downsampling removes content above the new Nyquist frequency.
    std::vector<float> high(9600);
    for (size_t i = 0; i < high.size(); ++i)
        high[i] = static_cast<float>(std::sin(2.0 * std::numbers::pi * 30000.0 * static_cast<double>(i) / 96000.0));
    const auto down = sm::dsp::Cabinet::resample(high, 96000.0, 48000.0);
    REQUIRE(rms(down, 200, down.size() - 200) < 0.02);
}

TEST_CASE("Built-in cab has the same loudness at every sample rate")
{
    sm::dsp::Cabinet cab;
    cab.prepare(48000.0);
    const double reference = impulseEnergyPerSecond(cab, 48000.0);
    REQUIRE(reference > 0.0);
    REQUIRE(cab.isUsingBuiltIn());
    REQUIRE(cab.getImpulseName() == sm::dsp::Cabinet::builtInName());

    for (double rate : {44100.0, 88200.0, 96000.0})
    {
        sm::dsp::Cabinet other;
        other.prepare(rate);
        REQUIRE_THAT(impulseEnergyPerSecond(other, rate), WithinRel(reference, 0.05));
    }
}

TEST_CASE("User IR is swapped in, level-matched, and can be replaced by the built-in")
{
    sm::dsp::Cabinet cab;
    cab.prepare(48000.0);
    const double builtInEnergy = impulseEnergyPerSecond(cab, 48000.0);

    // A loud two-tap IR at 44.1 kHz; it must come out as loud as the built-in one.
    std::vector<float> ir(441, 0.0f);
    ir[0] = 4.0f;
    ir[100] = -2.0f;
    cab.loadUserImpulse(ir, 44100.0, "Two taps");
    REQUIRE_FALSE(cab.isUsingBuiltIn());
    REQUIRE(cab.getImpulseName() == "Two taps");

    cab.reset();
    REQUIRE_THAT(impulseEnergyPerSecond(cab, 48000.0), WithinRel(builtInEnergy, 0.05));

    // Several loads in a row without audio in between: the last one wins and nothing leaks.
    std::vector<float> dirac(64, 0.0f);
    dirac[0] = 1.0f;
    cab.loadUserImpulse(dirac, 48000.0, "first");
    cab.loadUserImpulse(dirac, 48000.0, "second");
    REQUIRE(cab.getImpulseName() == "second");
    std::vector<float> x(256, 0.0f);
    x[10] = 1.0f;
    cab.reset();
    cab.process(x.data(), 256);
    const float gain = static_cast<float>(std::sqrt(builtInEnergy / 48000.0));
    REQUIRE_THAT(x[10], WithinAbs(gain, 1e-4));
    REQUIRE_THAT(x[11], WithinAbs(0.0, 1e-6));

    cab.useBuiltIn();
    REQUIRE(cab.isUsingBuiltIn());
}

TEST_CASE("Over-long user IRs are trimmed and a disabled cab passes audio through")
{
    sm::dsp::Cabinet cab;
    cab.prepare(48000.0);

    std::vector<float> longIr(48000 * 3, 0.001f); // 3 s
    longIr[0] = 1.0f;
    cab.loadUserImpulse(longIr, 48000.0, "long");

    // Anything after maxImpulseSeconds is gone.
    std::vector<float> x(48000, 0.0f);
    x[0] = 1.0f;
    cab.process(x.data(), static_cast<int>(x.size()));
    const auto end = static_cast<size_t>(sm::dsp::Cabinet::maxImpulseSeconds * 48000.0);
    for (size_t i = end; i < x.size(); ++i)
        REQUIRE(std::abs(x[i]) <= 1e-7f);

    cab.setEnabled(false);
    std::vector<float> y{0.5f, -0.25f, 0.125f};
    cab.process(y.data(), 3);
    REQUIRE(y[0] == 0.5f);
    REQUIRE(y[1] == -0.25f);
}
