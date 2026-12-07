// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/SmoothedValue.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using Catch::Matchers::WithinAbs;

TEST_CASE("SmoothedValue reaches the target after exactly the ramp length")
{
    sm::SmoothedValue value;
    value.prepare(1000.0, 0.01); // 10 samples
    value.setCurrentAndTarget(0.0f);
    value.setTarget(1.0f);

    float last = 0.0f;
    for (int i = 0; i < 10; ++i)
    {
        const float v = value.next();
        REQUIRE(v > last);
        last = v;
    }

    REQUIRE(last == 1.0f);
    REQUIRE_FALSE(value.isSmoothing());
    REQUIRE(value.next() == 1.0f);
}

TEST_CASE("SmoothedValue with zero ramp jumps immediately")
{
    sm::SmoothedValue value;
    value.prepare(48000.0, 0.0);
    value.setTarget(0.5f);
    REQUIRE_FALSE(value.isSmoothing());
    REQUIRE(value.next() == 0.5f);
}

TEST_CASE("decibelsToGain")
{
    REQUIRE(sm::decibelsToGain(0.0f) == 1.0f);
    REQUIRE_THAT(sm::decibelsToGain(-6.0f), WithinAbs(0.501187, 1e-5));
    REQUIRE_THAT(sm::decibelsToGain(20.0f), WithinAbs(10.0, 1e-4));
    REQUIRE(sm::decibelsToGain(-120.0f) == 0.0f);
}
