// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/Engine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace
{
struct StereoBuffer
{
    explicit StereoBuffer(int size, float fill) : left(static_cast<size_t>(size), fill), right(static_cast<size_t>(size), fill)
    {
        pointers = {left.data(), right.data()};
    }

    sm::AudioView view() { return {pointers.data(), 2, static_cast<int>(left.size())}; }

    std::vector<float> left, right;
    std::array<float*, 2> pointers{};
};

void prepare(sm::Engine& engine, int blockSize = 256)
{
    engine.prepare({48000.0, blockSize, 2});
}
} // namespace

TEST_CASE("Engine at 0 dB is a bit-exact passthrough")
{
    sm::Engine engine;
    prepare(engine);
    StereoBuffer buffer(256, 0.25f);
    engine.process(buffer.view());

    for (size_t i = 0; i < buffer.left.size(); ++i)
    {
        REQUIRE(buffer.left[i] == 0.25f);
        REQUIRE(buffer.right[i] == 0.25f);
    }
}

TEST_CASE("Engine gain change ramps smoothly and settles at the target")
{
    sm::Engine engine;
    prepare(engine);
    engine.setOutputGainDb(-6.0f);

    // 20 ms ramp at 48 kHz = 960 samples; process 4 blocks of 256.
    float previous = 1.0f;
    for (int block = 0; block < 4; ++block)
    {
        StereoBuffer buffer(256, 1.0f);
        engine.process(buffer.view());

        for (float sample : buffer.left)
        {
            REQUIRE(sample <= previous);                  // monotonic, no overshoot
            REQUIRE(previous - sample < 0.001f);          // no audible jump between samples
            previous = sample;
        }
    }

    REQUIRE_THAT(previous, WithinAbs(0.501187, 1e-5));
}

TEST_CASE("Engine clamps gain to the supported range")
{
    sm::Engine engine;
    prepare(engine);
    engine.setInputGainDb(100.0f);
    engine.reset();

    StereoBuffer buffer(16, 1.0f);
    engine.process(buffer.view());
    REQUIRE_THAT(buffer.left.back(), WithinAbs(sm::decibelsToGain(sm::Engine::maxGainDb), 1e-3));
}

TEST_CASE("Engine handles empty buffers")
{
    sm::Engine engine;
    prepare(engine);
    StereoBuffer buffer(0, 0.0f);
    engine.process(buffer.view());
    SUCCEED();
}

TEST_CASE("Engine output stays finite")
{
    sm::Engine engine;
    prepare(engine);
    engine.setInputGainDb(24.0f);
    engine.setOutputGainDb(-24.0f);

    StereoBuffer buffer(256, 0.0f);
    for (size_t i = 0; i < buffer.left.size(); ++i)
        buffer.left[i] = buffer.right[i] = std::sin(static_cast<float>(i) * 0.1f);

    engine.process(buffer.view());
    for (float sample : buffer.left)
        REQUIRE(std::isfinite(sample));
}
