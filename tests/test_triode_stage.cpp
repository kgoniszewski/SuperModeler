// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/TriodeStage.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

using Catch::Matchers::WithinAbs;

namespace
{
struct Swing
{
    double peakPos = 0.0, peakNeg = 0.0;
    int maxIterations = 0;
};

Swing run(sm::amp::TriodeStage& stage, double amplitude, double fs = 96000.0)
{
    stage.reset();
    Swing s;
    const int n = static_cast<int>(fs * 0.4);
    for (int i = 0; i < n; ++i)
    {
        const double y = stage.processSample(amplitude * std::sin(2.0 * std::numbers::pi * 1000.0 * i / fs));
        if (i > n / 2)
        {
            s.peakPos = std::max(s.peakPos, y);
            s.peakNeg = std::min(s.peakNeg, y);
        }
        s.maxIterations = std::max(s.maxIterations, stage.getLastIterations());
    }
    return s;
}
} // namespace

TEST_CASE("Koren 12AX7 plate current is in the expected range")
{
    const sm::amp::Triode t;
    // Data-sheet region: roughly 0.3-1.5 mA around Vgk = -1.5 V, Vpk = 200-250 V.
    REQUIRE(t.plateCurrent(-1.5, 200.0) > 0.3e-3);
    REQUIRE(t.plateCurrent(-1.5, 250.0) < 1.5e-3);
    REQUIRE(t.plateCurrent(-10.0, 200.0) < 1e-6); // cut off
    REQUIRE(t.plateCurrent(0.0, -5.0) == 0.0);
}

TEST_CASE("Analytic triode derivatives match finite differences")
{
    const sm::amp::Triode t;
    constexpr double h = 1e-6;
    for (double vgk : {-6.0, -2.0, -0.5, 0.0, 0.4})
    {
        for (double vpk : {20.0, 120.0, 250.0})
        {
            const auto p = t.plateCurrentWithDerivatives(vgk, vpk);
            // The fast paths use lookup tables: equal to the direct formula to ~1e-9 relative.
            const double ip = t.plateCurrent(vgk, vpk);
            REQUIRE_THAT(p.current, WithinAbs(ip, 1e-15 + 1e-8 * ip));
            const double dg = (t.plateCurrent(vgk + h, vpk) - t.plateCurrent(vgk - h, vpk)) / (2 * h);
            const double dp = (t.plateCurrent(vgk, vpk + h) - t.plateCurrent(vgk, vpk - h)) / (2 * h);
            REQUIRE_THAT(p.dVgk, WithinAbs(dg, 1e-9 + 1e-5 * std::abs(dg)));
            REQUIRE_THAT(p.dVpk, WithinAbs(dp, 1e-9 + 1e-5 * std::abs(dp)));
        }
        const auto g = t.gridCurrentWithDerivative(vgk);
        const double dgg = (t.gridCurrent(vgk + h) - t.gridCurrent(vgk - h)) / (2 * h);
        const double ig = t.gridCurrent(vgk);
        REQUIRE_THAT(g.current, WithinAbs(ig, 1e-15 + 1e-8 * ig));
        REQUIRE_THAT(g.dVgk, WithinAbs(dgg, 1e-9 + 1e-5 * std::abs(dgg)));
    }
}

TEST_CASE("Triode lookup tables match the direct formulas across the whole range")
{
    const sm::amp::Triode t;
    double worstGrid = 0.0, worstPlate = 0.0;
    for (double vgk = -8.0; vgk < 62.0; vgk += 0.000731)
    {
        const double exact = t.exactGridCurrentWithDerivative(vgk).current;
        const double fast = t.gridCurrentWithDerivative(vgk).current;
        worstGrid = std::max(worstGrid, std::abs(fast - exact) / (exact + 1e-12));
    }
    for (double vgk = -10.0; vgk < 2.0; vgk += 0.0137)
        for (double vpk = 5.0; vpk < 450.0; vpk += 3.1)
        {
            const double exact = t.plateCurrent(vgk, vpk);
            const double fast = t.plateCurrentWithDerivatives(vgk, vpk).current;
            worstPlate = std::max(worstPlate, std::abs(fast - exact) / (exact + 1e-9));
        }
    REQUIRE(worstGrid < 1e-5); // worst case is a ~1e-13 A error on the knee of the soft diode
    REQUIRE(worstPlate < 1e-6);
}

TEST_CASE("Triode stage sits at a sensible DC operating point")
{
    sm::amp::TriodeStage stage;
    stage.prepare(96000.0, {});
    const auto q = stage.getQuiescentPoint();

    REQUIRE(q.plate > 150.0);
    REQUIRE(q.plate < 280.0);
    REQUIRE(q.cathode > 0.8);
    REQUIRE(q.cathode < 2.5);
    REQUIRE_THAT(q.grid, WithinAbs(0.0, 0.05));
}

TEST_CASE("Triode stage has 12AX7-like small-signal gain and stays put at idle")
{
    sm::amp::TriodeStage stage;
    stage.prepare(96000.0, {});

    const auto s = run(stage, 0.01);
    const double gain = (s.peakPos - s.peakNeg) / 0.02;
    REQUIRE(gain > 40.0);
    REQUIRE(gain < 65.0);

    stage.reset();
    for (int i = 0; i < 1000; ++i)
        REQUIRE_THAT(stage.processSample(0.0), WithinAbs(0.0, 1e-6));
}

TEST_CASE("Triode stage saturates asymmetrically and converges quickly when overdriven")
{
    sm::amp::TriodeStage stage;
    stage.prepare(96000.0, {});

    const auto s = run(stage, 8.0);
    REQUIRE(s.peakPos < 120.0);      // clipped: far below 8 V x small-signal gain
    REQUIRE(-s.peakNeg < 120.0);
    REQUIRE(s.peakPos != s.peakNeg); // tube clipping is not symmetric
    REQUIRE(s.maxIterations <= 10);
}

TEST_CASE("Triode stage follows supply sag")
{
    sm::amp::TriodeStage stage;
    stage.prepare(96000.0, {});
    const auto full = run(stage, 4.0);

    sm::amp::TriodeStage sagged;
    sagged.prepare(96000.0, [] {
        sm::amp::TriodeStageParams p;
        p.supplyVoltage = 250.0;
        return p;
    }());
    const auto low = run(sagged, 4.0);
    REQUIRE(low.peakPos - low.peakNeg < full.peakPos - full.peakNeg);
}
