// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/amp/Triode.h"

namespace sm::amp
{

/**
 * Component values of a common-cathode triode gain stage:
 *
 *   in --Rs--+ grid            B+ --Rp--+ plate --Cc--+-- out
 *                                       |             |
 *                 cathode +--Rk--+     triode         RL (next grid leak)
 *                         +--Ck--+-- gnd              |
 *                                                     gnd
 */
struct TriodeStageParams
{
    double supplyVoltage = 330.0; // B+
    double plateResistor = 100e3; // Rp
    double cathodeResistor = 1.5e3; // Rk
    double cathodeCapacitor = 22e-6; // Ck (0 = unbypassed)
    double gridStopper = 68e3;    // Rs
    double couplingCapacitor = 22e-9; // Cc
    double loadResistor = 1e6;    // RL
    TriodeParams tube = TriodeParams::ecc83();
};

/**
 * Nodal model of one stage, solved per sample with Newton-Raphson. Capacitors use
 * trapezoidal companion models, so the stage is exact up to the discretisation of Ck and Cc.
 * Output is the voltage across RL, i.e. what the next stage's grid sees (no DC).
 *
 * The supply voltage can change per sample (power-supply sag).
 */
class TriodeStage
{
public:
    void prepare(double sampleRate, const TriodeStageParams& params);
    void reset() noexcept; // back to the DC operating point

    double processSample(double vin) noexcept;
    void setSupplyVoltage(double volts) noexcept { supply = volts; }

    struct OperatingPoint
    {
        double grid = 0.0, plate = 0.0, cathode = 0.0;
    };
    const OperatingPoint& getQuiescentPoint() const noexcept { return quiescent; }
    const OperatingPoint& getState() const noexcept { return state; }

    /** Newton iterations used by the last sample, for profiling. */
    int getLastIterations() const noexcept { return lastIterations; }

private:
    bool solve(double vin, double gk, double jk, double gc, double jc, OperatingPoint& v) noexcept;

    TriodeStageParams p;
    Triode triode;
    double fs = 48000.0;
    double supply = 330.0;

    OperatingPoint quiescent, state, previous;

    // Capacitor companion states: voltage and current from the previous sample.
    double ckV = 0.0, ckI = 0.0;
    double ccV = 0.0, ccI = 0.0;

    int lastIterations = 0;
};

} // namespace sm::amp
