// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/circuit/LinearCircuit.h"

namespace sm::amp
{

/** Component values of a passive treble/bass/middle ("FMV") tone stack. */
struct ToneStackParams
{
    double sourceResistance = 1.5e3; // driving stage output impedance (cathode follower)
    double trebleCap = 250e-12;      // C1
    double bassCap = 20e-9;          // C2
    double midCap = 20e-9;           // C3
    double slopeResistor = 56e3;     // R4
    double treblePot = 250e3;        // R1
    double bassPot = 1e6;            // R2
    double midPot = 25e3;            // R3
    double loadResistance = 1e6;     // next grid
};

/**
 * FMV tone stack as a circuit: knobs move pot resistances, so the interaction between the
 * controls is the real one, not an EQ approximation.
 *
 *   in --Rs--+--C1-- T --(1-t)R1-- W(out) --t*R1-- B --l*R2-- C --m*R3-- gnd
 *            |                     |               |         |
 *            +--R4-- A --C2--------+---------------+         |
 *                    +--C3-------------------------------------+
 *   (C2 joins A and B; C3 joins A and C; RL from W to ground)
 */
class ToneStack
{
public:
    ToneStack();

    void prepare(double sampleRate, const ToneStackParams& params = {});
    void reset() noexcept { circuit.reset(); }

    /** Knob positions 0..1 (pot tapers are applied here). */
    void setControls(double treble, double middle, double bass) noexcept;

    double processSample(double vin) noexcept
    {
        circuit.processSample(vin);
        return circuit.nodeVoltage(nodeOut);
    }

    /** Audio-taper approximation: 10 % resistance at half rotation. */
    static double audioTaper(double knob) noexcept;

    enum Node
    {
        nodeIn = 1,
        nodeSource,
        nodeTrebleTop,
        nodeOut,
        nodeBassTop,
        nodeSlope,
        nodeMidTop,
        numNodes
    };

private:
    ToneStackParams p;
    circuit::LinearCircuit circuit;
    int rTrebleTop = -1, rTrebleBottom = -1, rBass = -1, rMid = -1;
};

} // namespace sm::amp
