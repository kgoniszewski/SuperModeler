// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/PitchDetector.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

using Catch::Matchers::WithinAbs;
using sm::dsp::Note;
using sm::dsp::PitchDetector;

namespace
{
double centsOff(double measured, double expected)
{
    return 1200.0 * std::log2(measured / expected);
}

/** A plucked string (Karplus-Strong), rich in harmonics like a real guitar. */
std::vector<float> pluck(double rate, double frequency, double seconds)
{
    std::vector<float> out(static_cast<size_t>(rate * seconds));
    // The two-point average delays by half a sample; the all-pass makes up the rest of the period.
    const double period = rate / frequency - 0.5;
    const auto length = static_cast<size_t>(period - 0.1);
    const double fraction = period - static_cast<double>(length);
    const double c = (1.0 - fraction) / (1.0 + fraction);
    std::vector<double> line(length);
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> noise(-0.5, 0.5);
    for (auto& v : line)
        v = noise(rng);
    double apIn = 0.0, apOut = 0.0, last = 0.0;
    for (size_t i = 0; i < out.size(); ++i)
    {
        const size_t k = i % length;
        const double lowpassed = 0.5 * (line[k] + last) * 0.998;
        last = line[k];
        apOut = c * lowpassed + apIn - c * apOut; // fractional delay
        apIn = lowpassed;
        line[k] = apOut;
        out[i] = static_cast<float>(last);
    }
    return out;
}

PitchDetector::Reading detect(const std::vector<float>& input, double rate)
{
    PitchDetector d;
    d.prepare(rate);
    for (size_t pos = 0; pos + 128 <= input.size(); pos += 128)
        d.push(input.data() + pos, 128);
    return d.latest();
}
} // namespace

TEST_CASE("Tuner finds the pitch of a sine within a cent (two at the top of the range)")
{
    const double rate = GENERATE(44100.0, 48000.0, 96000.0);
    const double frequency = GENERATE(41.2, 82.41, 110.0, 196.0, 329.63, 880.0, 1318.5);
    std::vector<float> x(static_cast<size_t>(rate * 0.4));
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = 0.3f * static_cast<float>(std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / rate));
    const auto r = detect(x, rate);
    INFO(rate << " Hz, " << frequency << " Hz -> " << r.frequency);
    REQUIRE(r.frequency > 0.0f);
    // Above 1 kHz a period is under 12 analysis samples and interpolation loses a little.
    REQUIRE(std::abs(centsOff(r.frequency, frequency)) < (frequency < 1000.0 ? 1.0 : 2.0));
    REQUIRE(r.clarity > 0.9f);
}

TEST_CASE("Tuner finds the fundamental of a plucked string, not a harmonic")
{
    const double frequency = GENERATE(61.74, 82.41, 110.0, 146.83, 196.0, 246.94, 329.63);
    const double rate = 48000.0;
    const auto x = pluck(rate, frequency, 0.5);
    const auto r = detect(x, rate);
    INFO(frequency << " Hz -> " << r.frequency);
    REQUIRE(std::abs(centsOff(r.frequency, frequency)) < 3.0);
}

TEST_CASE("Tuner shows nothing for silence and noise")
{
    REQUIRE(detect(std::vector<float>(24000, 0.0f), 48000.0).frequency == 0.0f);
    std::vector<float> noise(24000);
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> u(-0.3f, 0.3f);
    for (auto& v : noise)
        v = u(rng);
    REQUIRE(detect(noise, 48000.0).frequency == 0.0f);
}

TEST_CASE("Frequencies map to the nearest note and cents")
{
    auto n = Note::fromFrequency(440.0);
    REQUIRE(n.name() == "A");
    REQUIRE(n.octave() == 4);
    REQUIRE_THAT(n.cents, WithinAbs(0.0, 1e-4));

    n = Note::fromFrequency(82.41);
    REQUIRE(n.name() == "E");
    REQUIRE(n.octave() == 2);
    REQUIRE_THAT(n.cents, WithinAbs(0.0, 0.1));

    n = Note::fromFrequency(440.0 * std::pow(2.0, 0.2 / 12.0)); // 20 cents sharp
    REQUIRE(n.name() == "A");
    REQUIRE_THAT(n.cents, WithinAbs(20.0, 1e-3));

    n = Note::fromFrequency(432.0, 432.0); // another reference pitch
    REQUIRE(n.name() == "A");
    REQUIRE_THAT(n.cents, WithinAbs(0.0, 1e-4));

    n = Note::fromFrequency(277.18); // C#4
    REQUIRE(n.name() == "C#");
    REQUIRE(n.octave() == 4);
}
