// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/AmpDesigns.h"

namespace sm::amp::designs
{

/*
 * "Brit 800": an early-1980s 100 W master-volume head (the 2203 circuit), high input.
 *
 *   V1B -> 470 k || 470 pF into the Gain pot -> V1A "cold clipper" (10 k unbypassed cathode)
 *   -> V2A -> cathode follower V2B -> FMV tone stack -> Master -> long-tail PI -> 4 x EL34
 */
AmpDesign brit800()
{
    enum
    {
        gain,
        treble,
        middle,
        bass,
        presence,
        master
    };

    TriodeStageParams v1b;
    v1b.supplyVoltage = 300.0;
    v1b.plateResistor = 100e3;
    v1b.cathodeResistor = 2.7e3;
    v1b.cathodeCapacitor = 0.68e-6; // bypassed only above a few hundred hertz: a tight low end
    v1b.gridStopper = 68e3;
    v1b.couplingCapacitor = 22e-9;
    v1b.loadResistor = 10e6; // the gain network below is the real load (modelled as its own circuit)

    // 470 k with a 470 pF treble peaker in series with the 1 M Gain pot (audio taper).
    enum
    {
        nIn = 1,
        nSource,
        nTop,
        nWiper,
        numNodes
    };
    using N = AmpDesign::Network;
    N gainNetwork;
    gainNetwork.numNodes = numNodes;
    gainNetwork.input = nIn;
    gainNetwork.output = nWiper;
    gainNetwork.parts = {
        {N::Kind::resistor, nIn, nSource, 38e3},  // V1B plate output resistance
        {N::Kind::resistor, nSource, nTop, 470e3},
        {N::Kind::capacitor, nSource, nTop, 470e-12},
        {N::Kind::potTop, nTop, nWiper, 1e6, ControlRef::knob(gain), N::Taper::audio},
        {N::Kind::potBottom, nWiper, 0, 1e6, ControlRef::knob(gain), N::Taper::audio},
    };

    TriodeStageParams v1a;
    v1a.supplyVoltage = 300.0;
    v1a.plateResistor = 100e3;
    v1a.cathodeResistor = 10e3; // unbypassed and biased cold: clips on the negative half early
    v1a.cathodeCapacitor = 0.0;
    v1a.gridStopper = 1e3;
    v1a.couplingCapacitor = 22e-9;
    v1a.loadResistor = 470e3;

    TriodeStageParams v2a;
    v2a.supplyVoltage = 300.0;
    v2a.plateResistor = 100e3;
    v2a.cathodeResistor = 820.0;
    v2a.cathodeCapacitor = 0.68e-6;
    v2a.gridStopper = 470e3; // series grid resistor after the cold clipper
    v2a.couplingCapacitor = 100e-9;
    v2a.loadResistor = 1e6; // simplification: DC-coupled to the cathode follower in the real amp

    ToneStackParams tone;
    tone.sourceResistance = 1.5e3; // cathode follower
    tone.trebleCap = 470e-12;
    tone.bassCap = 22e-9;
    tone.midCap = 22e-9;
    tone.slopeResistor = 33e3;
    tone.treblePot = 220e3;
    tone.bassPot = 1e6;
    tone.midPot = 25e3;
    tone.loadResistance = 1e6; // Master pot

    PowerAmpParams power;
    power.phaseInverterGain = 25.0;
    power.phaseInverterSwing = 80.0;
    power.biasVolts = 38.0;
    power.cutoffVolts = 46.0;
    power.kneeVolts = 3.0;
    power.feedbackVolts = 3.0;
    power.presenceCornerHz = 2500.0;
    power.sagAmount = 0.12; // solid-state rectifier
    power.sagAttackMs = 20.0;
    power.sagReleaseMs = 150.0;
    power.lowCutHz = 60.0;
    power.lowResonanceHz = 110.0;
    power.highCutHz = 8000.0;

    AmpDesign d;
    d.preamp = {
        AmpDesign::Stage{v1b, 0.4},
        gainNetwork,
        AmpDesign::Stage{v1a, 0.4},
        AmpDesign::Stage{v2a, 0.4},
        AmpDesign::Follower{},
        AmpDesign::Tone{tone, ControlRef::knob(treble), ControlRef::knob(middle), ControlRef::knob(bass)},
        AmpDesign::Pot{ControlRef::knob(master)},
    };
    d.power = power;
    d.presence = ControlRef::knob(presence);
    return d;
}

} // namespace sm::amp::designs
