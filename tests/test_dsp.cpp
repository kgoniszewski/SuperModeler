// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/Biquad.h"
#include "sm/dsp/Oversampler.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{
double rms(const std::vector<float>& x, size_t from)
{
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i)
        sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(x.size() - from));
}

std::vector<float> sine(double freq, double fs, size_t n)
{
    std::vector<float> x(n);
    for (size_t i = 0; i < n; ++i)
        x[i] = static_cast<float>(std::sin(2.0 * std::numbers::pi * freq * static_cast<double>(i) / fs));
    return x;
}

double toDb(double g) { return 20.0 * std::log10(g); }
} // namespace

TEST_CASE("Biquad low-pass and high-pass have -3 dB at the corner")
{
    sm::dsp::Biquad lp, hp;
    lp.setCoefficients(sm::dsp::BiquadCoefficients::lowPass(48000.0, 1000.0));
    hp.setCoefficients(sm::dsp::BiquadCoefficients::highPass(48000.0, 1000.0));

    REQUIRE_THAT(toDb(lp.magnitudeAt(48000.0, 1000.0)), WithinAbs(-3.01, 0.05));
    REQUIRE_THAT(toDb(hp.magnitudeAt(48000.0, 1000.0)), WithinAbs(-3.01, 0.05));
    REQUIRE_THAT(lp.magnitudeAt(48000.0, 10.0), WithinAbs(1.0, 1e-3));
    REQUIRE(lp.magnitudeAt(48000.0, 10000.0) < 0.02);
}

TEST_CASE("Biquad peak filter boosts by the requested gain")
{
    sm::dsp::Biquad pk;
    pk.setCoefficients(sm::dsp::BiquadCoefficients::peak(48000.0, 800.0, 1.0, 6.0));
    REQUIRE_THAT(toDb(pk.magnitudeAt(48000.0, 800.0)), WithinAbs(6.0, 0.01));
}

TEST_CASE("Biquad fromAnalog matches an analogue first-order low-pass")
{
    // H(s) = 1 / (1 + s RC), RC for a 500 Hz corner.
    const double rc = 1.0 / (2.0 * std::numbers::pi * 500.0);
    sm::dsp::Biquad f;
    f.setCoefficients(sm::dsp::BiquadCoefficients::fromAnalog(96000.0, 1.0, 0.0, 0.0, 1.0, rc, 0.0));
    REQUIRE_THAT(toDb(f.magnitudeAt(96000.0, 500.0)), WithinAbs(-3.01, 0.05));
}

TEST_CASE("Oversampler round trip keeps the audio band flat")
{
    for (int stages : {1, 2, 3})
    {
        for (double freq : {100.0, 1000.0, 10000.0, 18000.0})
        {
            sm::dsp::Oversampler os;
            constexpr int block = 256;
            os.prepare(stages, block);

            const auto in = sine(freq, 48000.0, 188 * block);
            std::vector<float> out(in.size());
            for (size_t pos = 0; pos < in.size(); pos += block)
            {
                float* up = os.upsample(in.data() + pos, block);
                os.downsample(up, out.data() + pos, block);
            }

            INFO("stages " << stages << ", " << freq << " Hz");
            REQUIRE_THAT(toDb(rms(out, 4800) / rms(in, 4800)), WithinAbs(0.0, 0.05));
        }
    }
}

TEST_CASE("Oversampler rejects content above the base-rate Nyquist when downsampling")
{
    sm::dsp::Oversampler os;
    constexpr int block = 128;
    os.prepare(1, block);

    // 30 kHz at 96 kHz would alias to 18 kHz at 48 kHz without the filter.
    const auto high = sine(30000.0, 96000.0, 96000);
    std::vector<float> out(48000);
    for (size_t pos = 0; pos < out.size(); pos += block)
        os.downsample(high.data() + 2 * pos, out.data() + pos, block);

    REQUIRE(toDb(rms(out, 4800) / rms(high, 0)) < -80.0);
}

TEST_CASE("Oversampler reports its latency")
{
    sm::dsp::Oversampler os;
    os.prepare(2, 64);
    REQUIRE(os.getFactor() == 4);
    REQUIRE_THAT(os.getLatencyInSamples(), WithinRel(31.0 + 15.5, 1e-9));
}
