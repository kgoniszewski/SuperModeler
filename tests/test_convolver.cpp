// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/Convolver.h"
#include "sm/dsp/FFT.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <random>
#include <vector>

using Catch::Matchers::WithinAbs;

TEST_CASE("FFT forward then inverse is the identity and finds a tone's bin")
{
    sm::dsp::FFT fft;
    fft.prepare(64);
    std::vector<std::complex<double>> x(64), original(64);
    for (int i = 0; i < 64; ++i)
        original[static_cast<size_t>(i)] = x[static_cast<size_t>(i)] = std::cos(2.0 * 3.141592653589793 * 5.0 * i / 64.0);

    fft.forward(x.data());
    REQUIRE_THAT(std::abs(x[5]), WithinAbs(32.0, 1e-9));
    REQUIRE_THAT(std::abs(x[6]), WithinAbs(0.0, 1e-9));

    fft.inverse(x.data());
    for (int i = 0; i < 64; ++i)
        REQUIRE_THAT(x[static_cast<size_t>(i)].real(), WithinAbs(original[static_cast<size_t>(i)].real(), 1e-12));
}

TEST_CASE("Convolver matches direct convolution with zero latency, any block size")
{
    std::mt19937 rng(42);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

    for (int irLength : {1, 100, 128, 129, 1000, 4096})
    {
        std::vector<float> ir(static_cast<size_t>(irLength));
        for (auto& v : ir)
            v = dist(rng) * 0.1f;

        std::vector<float> input(6000);
        for (auto& v : input)
            v = dist(rng);

        // Reference: direct convolution, same length as the input.
        std::vector<double> expected(input.size(), 0.0);
        for (size_t n = 0; n < input.size(); ++n)
            for (int k = 0; k < irLength && static_cast<size_t>(k) <= n; ++k)
                expected[n] += static_cast<double>(ir[static_cast<size_t>(k)]) * input[n - static_cast<size_t>(k)];

        sm::dsp::Convolver conv;
        conv.setImpulse(ir.data(), irLength);

        std::vector<float> data = input;
        std::uniform_int_distribution<int> blockDist(1, 700);
        for (size_t pos = 0; pos < data.size();)
        {
            const int n = std::min(blockDist(rng), static_cast<int>(data.size() - pos));
            conv.process(data.data() + pos, n);
            pos += static_cast<size_t>(n);
        }

        INFO("IR length " << irLength);
        for (size_t n = 0; n < data.size(); ++n)
            REQUIRE_THAT(data[n], WithinAbs(expected[n], 1e-4));
    }
}

TEST_CASE("Convolver without an impulse passes audio through untouched")
{
    sm::dsp::Convolver conv;
    std::vector<float> data{0.1f, -0.2f, 0.3f};
    conv.process(data.data(), 3);
    REQUIRE(data == std::vector<float>{0.1f, -0.2f, 0.3f});
}
