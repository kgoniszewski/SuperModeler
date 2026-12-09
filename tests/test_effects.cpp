// SPDX-License-Identifier: GPL-3.0-only
#include "sm/blocks/Effects.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace
{
constexpr double fs = 48000.0;
constexpr int blockSize = 256;

/** Runs a sine through a block for `seconds`; returns the RMS of the last half (channel 0). */
double sineRms(sm::Block& block, double frequency, double amplitude, double seconds = 0.5)
{
    const int channels = block.getInfo().stereo ? 2 : 1;
    std::vector<float> l(blockSize), r(blockSize);
    float* ptrs[] = {l.data(), r.data()};
    const int blocks = static_cast<int>(seconds * fs) / blockSize;
    double energy = 0.0;
    int count = 0;
    for (int b = 0; b < blocks; ++b)
    {
        for (int i = 0; i < blockSize; ++i)
            l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = static_cast<float>(
                amplitude * std::sin(2.0 * std::numbers::pi * frequency * (b * blockSize + i) / fs));
        block.process({ptrs, channels, blockSize});
        if (b >= blocks / 2)
            for (float v : l)
            {
                energy += static_cast<double>(v) * v;
                ++count;
            }
    }
    return std::sqrt(energy / count);
}

double toDb(double x)
{
    return 20.0 * std::log10(x);
}

/** Level of one harmonic (Goertzel) of a block's steady-state output, relative to the fundamental. */
std::vector<double> harmonics(sm::Block& block, double frequency, double amplitude, int count)
{
    const int n = 1 << 14;
    std::vector<float> x(static_cast<size_t>(n) * 2);
    for (size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(amplitude * std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / fs));
    for (size_t pos = 0; pos < x.size(); pos += blockSize)
    {
        float* p[] = {x.data() + pos};
        block.process({p, 1, blockSize});
    }
    std::vector<double> out;
    for (int h = 1; h <= count; ++h)
    {
        double re = 0.0, im = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double w = 2.0 * std::numbers::pi * frequency * h * i / fs;
            const double hann = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * i / n);
            re += hann * x[static_cast<size_t>(n + i)] * std::cos(w);
            im += hann * x[static_cast<size_t>(n + i)] * std::sin(w);
        }
        out.push_back(std::hypot(re, im));
    }
    return out;
}
} // namespace

TEST_CASE("Biquad shelves reach their gain away from the corner and stay flat on the other side")
{
    sm::dsp::Biquad low, high;
    low.setCoefficients(sm::dsp::BiquadCoefficients::lowShelf(fs, 200.0, 9.0));
    high.setCoefficients(sm::dsp::BiquadCoefficients::highShelf(fs, 3000.0, -6.0));
    REQUIRE_THAT(toDb(low.magnitudeAt(fs, 20.0)), WithinAbs(9.0, 0.2));
    REQUIRE_THAT(toDb(low.magnitudeAt(fs, 200.0)), WithinAbs(4.5, 0.1)); // half the gain at the corner
    REQUIRE_THAT(toDb(low.magnitudeAt(fs, 10000.0)), WithinAbs(0.0, 0.1));
    REQUIRE_THAT(toDb(high.magnitudeAt(fs, 20000.0)), WithinAbs(-6.0, 0.2));
    REQUIRE_THAT(toDb(high.magnitudeAt(fs, 3000.0)), WithinAbs(-3.0, 0.1));
    REQUIRE_THAT(toDb(high.magnitudeAt(fs, 50.0)), WithinAbs(0.0, 0.05));
}

TEST_CASE("Compressor follows its static curve above the threshold and leaves quiet signals alone")
{
    sm::blocks::CompressorBlock comp;
    comp.setParameter("threshold", -20.0f);
    comp.setParameter("ratio", 4.0f);
    comp.setParameter("attack", 1.0f);
    comp.setParameter("release", 50.0f);
    comp.prepare({fs, blockSize, 2});

    // A sine's peak is 3 dB above its RMS; the detector works on peaks.
    const double loudPeakDb = -6.0;
    const double outRms = sineRms(comp, 1000.0, std::pow(10.0, loudPeakDb / 20.0));
    const double expectedPeakDb = -20.0 + (loudPeakDb + 20.0) / 4.0;
    // A peak detector with release pumps a little within each cycle: allow 1 dB.
    REQUIRE_THAT(toDb(outRms * std::numbers::sqrt2), WithinAbs(expectedPeakDb, 1.0));
    REQUIRE(comp.getGainReductionDb() < -8.0f);

    comp.reset();
    const double quiet = 0.01; // -40 dB peak, far below threshold and knee
    REQUIRE_THAT(sineRms(comp, 1000.0, quiet) * std::numbers::sqrt2, WithinAbs(quiet, quiet * 0.01));

    comp.setParameter("level", 6.0f);
    comp.reset();
    REQUIRE_THAT(toDb(sineRms(comp, 1000.0, quiet) * std::numbers::sqrt2 / quiet), WithinAbs(6.0, 0.1));
}

TEST_CASE("Green Drive clips harder with Drive, gets brighter with Tone and reports its latency")
{
    sm::blocks::GreenDriveBlock drive;
    drive.prepare({fs, blockSize, 1});
    REQUIRE(drive.getLatencySamples() > 0);

    auto thirdHarmonic = [&](float driveKnob) {
        drive.setParameter("drive", driveKnob);
        drive.reset();
        const auto h = harmonics(drive, 220.0, 0.05, 3);
        return h[2] / h[0];
    };
    const double low = thirdHarmonic(0.0f), high = thirdHarmonic(10.0f);
    INFO("H3/H1 at drive 0: " << low << ", at drive 10: " << high);
    REQUIRE(high > 2.0 * low);
    REQUIRE(high > 0.05);

    // Tone: ratio of a 3 kHz to a 300 Hz tone through a clean-ish setting.
    drive.setParameter("drive", 0.0f);
    auto brightness = [&](float toneKnob) {
        drive.setParameter("tone", toneKnob);
        drive.reset();
        const double treble = sineRms(drive, 3000.0, 0.002);
        drive.reset();
        return treble / sineRms(drive, 300.0, 0.002);
    };
    REQUIRE(toDb(brightness(10.0f)) > toDb(brightness(0.0f)) + 12.0);

    // Level scales the output.
    drive.setParameter("tone", 5.0f);
    drive.setParameter("level", 10.0f);
    drive.reset();
    const double loud = sineRms(drive, 500.0, 0.05);
    drive.setParameter("level", 5.0f);
    drive.reset();
    REQUIRE(toDb(loud / sineRms(drive, 500.0, 0.05)) > 15.0);
}

TEST_CASE("Parametric EQ is flat at its defaults and each band lands where it is set")
{
    sm::blocks::ParametricEqBlock eq;
    eq.prepare({fs, blockSize, 2});
    for (double f : {100.0, 400.0, 1000.0, 5000.0})
        REQUIRE_THAT(toDb(eq.magnitudeAt(f)), WithinAbs(0.0, 0.1));

    eq.setParameter("mid1_freq", 800.0f);
    eq.setParameter("mid1_gain", 12.0f);
    eq.setParameter("high_gain", -6.0f);
    eq.setParameter("low_cut", 100.0f);
    eq.setParameter("level", 3.0f);
    // Settings glide: run a little audio, then the filters match the knobs.
    const double rms = sineRms(eq, 800.0, 0.1);
    REQUIRE_THAT(toDb(eq.magnitudeAt(800.0)), WithinAbs(15.0, 0.2));
    REQUIRE_THAT(toDb(rms * std::numbers::sqrt2 / 0.1), WithinAbs(15.0, 0.3));
    REQUIRE_THAT(toDb(eq.magnitudeAt(16000.0)), WithinAbs(-6.0 + 3.0, 0.5)); // high shelf plus level
    REQUIRE(toDb(eq.magnitudeAt(30.0)) < -15.0);
}
