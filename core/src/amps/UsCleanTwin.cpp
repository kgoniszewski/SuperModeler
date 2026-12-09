// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/AmpDesigns.h"

namespace sm::amp::designs
{

/*
 * "US Clean Twin": a mid-1960s 2x12 combo with a blackface preamp, normal channel.
 *
 *   V1A -> tone stack (fed straight from the plate) -> Volume (bright cap) -> V1B
 *   -> mixing resistors -> long-tail phase inverter -> 4 x 6L6, fixed bias, solid-state rectifier
 *
 * Big headroom: clean up to the middle of the Volume knob with a normal pickup.
 */
AmpDesign usCleanTwin()
{
    enum
    {
        volume,
        treble,
        middle,
        bass,
        bright
    };

    TriodeStageParams v1a;
    v1a.supplyVoltage = 270.0;
    v1a.plateResistor = 100e3;
    v1a.cathodeResistor = 1.5e3;
    v1a.cathodeCapacitor = 25e-6;
    v1a.gridStopper = 34e3; // two 68 k input resistors in parallel (high input)
    // The tone stack loads the plate directly. The stage is modelled unloaded (open-circuit
    // voltage) and the tone stack sees the plate's output resistance as its source: the
    // Thevenin equivalent of the same connection.
    v1a.couplingCapacitor = 1e-6;
    v1a.loadResistor = 10e6;

    ToneStackParams tone;
    tone.sourceResistance = 38e3; // Rp || rp of the 12AX7 at this operating point
    tone.trebleCap = 250e-12;
    tone.bassCap = 100e-9;
    tone.midCap = 47e-9;
    tone.slopeResistor = 100e3;
    tone.treblePot = 250e3;
    tone.bassPot = 250e3;
    tone.midPot = 10e3;
    tone.loadResistance = 1e6; // Volume pot

    TriodeStageParams v1b = v1a;
    v1b.gridStopper = 1e3;
    v1b.couplingCapacitor = 22e-9;
    v1b.loadResistor = 1e6;

    PowerAmpParams power;
    power.phaseInverterGain = 25.0;
    power.phaseInverterSwing = 90.0;
    power.biasVolts = 52.0;
    power.cutoffVolts = 62.0;
    power.kneeVolts = 4.0;
    power.feedbackVolts = 4.5; // more negative feedback than the tweed: tighter, cleaner
    power.presenceCornerHz = 3000.0;
    power.sagAmount = 0.08;    // solid-state rectifier, big filter caps
    power.sagAttackMs = 15.0;
    power.sagReleaseMs = 120.0;
    power.lowCutHz = 45.0;
    power.lowResonanceHz = 95.0;
    power.highCutHz = 10000.0;

    AmpDesign d;
    d.preamp = {
        AmpDesign::Stage{v1a, 0.3},
        AmpDesign::Tone{tone, ControlRef::knob(treble), ControlRef::knob(middle), ControlRef::knob(bass)},
        AmpDesign::Pot{ControlRef::knob(volume), true, 1e6, 120e-12, ControlRef::knob(bright)},
        AmpDesign::Stage{v1b, 0.3},
        AmpDesign::Gain{0.45}, // 220 k mixing resistor into the phase inverter grid network
    };
    d.power = power;
    d.presence = ControlRef::constant(0.0); // no presence control: full feedback at all frequencies
    return d;
}

} // namespace sm::amp::designs
