// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/AmpDesigns.h"

namespace sm::amp::designs
{

/*
 * "Brit Top Boost": an early-1960s 2x12 combo with 4 x EL84 in cathode-biased class A/B, no
 * negative feedback, and the treble/bass "top boost" circuit.
 *
 *   V1 gain stage -> Volume -> top boost gain stage -> cathode follower -> treble/bass network
 *   -> mixer stage -> Cut -> long-tail PI -> 4 x EL84, tube rectifier
 *
 * The treble/bass network is provisional: commonly quoted part values in a topology not yet checked
 * against the original drawing (see docs/models/brit-top-boost.md).
 */
AmpDesign britTopBoost()
{
    enum
    {
        volume,
        treble,
        bass,
        cut
    };
    using N = AmpDesign::Network;

    TriodeStageParams v1;
    v1.supplyVoltage = 265.0;
    v1.plateResistor = 220e3;
    v1.cathodeResistor = 1.5e3;
    v1.cathodeCapacitor = 25e-6;
    v1.gridStopper = 68e3;
    v1.couplingCapacitor = 10e-9;
    v1.loadResistor = 1e6;

    TriodeStageParams boost = v1;
    boost.gridStopper = 1e3;
    boost.cathodeResistor = 1.5e3;
    boost.couplingCapacitor = 100e-9;
    boost.loadResistor = 1e6; // simplification: DC-coupled to the cathode follower in the real amp

    // Treble pot fed through 50 pF; its bottom and the bass pot hang off a 100 k / 10 k divider
    // through 22 nF caps. Provisional: see docs/models/brit-top-boost.md.
    enum
    {
        tIn = 1,
        tSource,
        tTrebleTop,
        tOut,
        tBassTop,
        tBassBottom,
        tMid,
        tNodes
    };
    N tone;
    tone.numNodes = tNodes;
    tone.input = tIn;
    tone.output = tOut;
    tone.parts = {
        {N::Kind::resistor, tIn, tSource, 1.5e3}, // cathode follower output resistance
        {N::Kind::capacitor, tSource, tTrebleTop, 50e-12},
        {N::Kind::potTop, tTrebleTop, tOut, 1e6, ControlRef::knob(treble), N::Taper::audio},
        {N::Kind::potBottom, tOut, tBassTop, 1e6, ControlRef::knob(treble), N::Taper::audio},
        {N::Kind::resistor, tSource, tMid, 100e3},
        {N::Kind::capacitor, tMid, tBassTop, 22e-9},
        {N::Kind::rheostat, tBassTop, tBassBottom, 1e6, ControlRef::knob(bass), N::Taper::audio},
        {N::Kind::capacitor, tBassBottom, 0, 22e-9},
        {N::Kind::resistor, tMid, 0, 10e3},
        {N::Kind::resistor, tOut, 0, 1e6}, // mixer stage grid leak
    };

    TriodeStageParams mixer = v1;
    mixer.gridStopper = 1e3;
    mixer.cathodeResistor = 1.5e3;
    mixer.cathodeCapacitor = 0.0; // unbypassed
    mixer.couplingCapacitor = 47e-9;
    mixer.loadResistor = 1e6;

    // Cut: pot and 4.7 nF across the phase inverter, modelled as a shelving low-pass before it.
    enum
    {
        cIn = 1,
        cOut,
        cMid,
        cNodes
    };
    N cutNetwork;
    cutNetwork.numNodes = cNodes;
    cutNetwork.input = cIn;
    cutNetwork.output = cOut;
    cutNetwork.parts = {
        {N::Kind::resistor, cIn, cOut, 50e3},
        {N::Kind::potTop, cOut, cMid, 250e3, ControlRef::knob(cut), N::Taper::linear},
        {N::Kind::capacitor, cMid, 0, 4.7e-9},
    };

    PowerAmpParams power;
    power.phaseInverterGain = 10.0;
    power.phaseInverterSwing = 30.0;
    power.biasVolts = 10.0;  // cathode bias, close to class A
    power.cutoffVolts = 16.0;
    power.kneeVolts = 2.0;
    power.feedbackVolts = 0.0; // no global feedback
    power.sagAmount = 0.25;    // tube rectifier
    power.sagAttackMs = 30.0;
    power.sagReleaseMs = 200.0;
    power.lowCutHz = 70.0;
    power.lowResonanceHz = 100.0;
    power.highCutHz = 7000.0;

    AmpDesign d;
    d.preamp = {
        AmpDesign::Stage{v1, 0.6},
        AmpDesign::Pot{ControlRef::knob(volume)}, // the channel volume feeds the top boost stage
        AmpDesign::Stage{boost, 0.6},
        AmpDesign::Follower{12.0, 20.0, 60.0, 80.0},
        tone,
        AmpDesign::Stage{mixer, 0.6},
        AmpDesign::Gain{0.04}, // mixing resistors and the phase inverter's input divider
        cutNetwork,
    };
    d.power = power;
    return d;
}

} // namespace sm::amp::designs
