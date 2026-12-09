// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/AmpDesigns.h"

namespace sm::amp::designs
{

/*
 * "Cali Recto Modern": a 1990s high-gain head with two rectifier options, Modern channel.
 *
 *   V1A -> Gain network (bright cap) -> V2A -> V2B (cold) -> V3A -> cathode follower
 *   -> FMV tone stack -> Master -> long-tail PI -> 4 x 6L6, diode or tube rectifier
 *
 * Values are typical of this family of circuits from public analyses, not a measured unit; see
 * docs/models/cali-recto-modern.md.
 */
AmpDesign caliRectoModern()
{
    enum
    {
        gain,
        treble,
        middle,
        bass,
        presence,
        master,
        tubeRectifier
    };
    using N = AmpDesign::Network;

    TriodeStageParams v1a;
    v1a.supplyVoltage = 400.0;
    v1a.plateResistor = 100e3;
    v1a.cathodeResistor = 1.5e3;
    v1a.cathodeCapacitor = 22e-6;
    v1a.gridStopper = 34e3;
    v1a.couplingCapacitor = 22e-9;
    v1a.loadResistor = 10e6; // the gain network below is the load

    enum
    {
        nIn = 1,
        nTop,
        nWiper,
        nBright,
        numNodes
    };
    N gainNetwork;
    gainNetwork.numNodes = numNodes;
    gainNetwork.input = nIn;
    gainNetwork.output = nWiper;
    gainNetwork.parts = {
        {N::Kind::resistor, nIn, nTop, 38e3}, // V1A plate output resistance
        {N::Kind::potTop, nTop, nWiper, 1e6, ControlRef::knob(gain), N::Taper::audio},
        {N::Kind::potBottom, nWiper, 0, 1e6, ControlRef::knob(gain), N::Taper::audio},
        {N::Kind::capacitor, nTop, nBright, 180e-12},
        {N::Kind::resistor, nBright, nWiper, 1.0},
    };

    TriodeStageParams v2a;
    v2a.supplyVoltage = 400.0;
    v2a.plateResistor = 100e3;
    v2a.cathodeResistor = 1.5e3;
    v2a.cathodeCapacitor = 1e-6; // partial bypass: tightens the lows before the next stages
    v2a.gridStopper = 1e3;
    v2a.couplingCapacitor = 22e-9;
    v2a.loadResistor = 470e3;

    TriodeStageParams v2b = v2a;
    v2b.cathodeResistor = 10e3; // cold, unbypassed: asymmetric clipping
    v2b.cathodeCapacitor = 0.0;
    v2b.gridStopper = 470e3;
    v2b.couplingCapacitor = 22e-9;
    v2b.loadResistor = 470e3;

    TriodeStageParams v3a = v2a;
    v3a.cathodeResistor = 1.5e3;
    v3a.cathodeCapacitor = 0.68e-6;
    v3a.gridStopper = 470e3;
    v3a.couplingCapacitor = 100e-9;
    v3a.loadResistor = 1e6; // simplification: DC-coupled to the cathode follower in the real amp

    ToneStackParams tone;
    tone.sourceResistance = 1.5e3; // cathode follower
    tone.trebleCap = 500e-12;
    tone.bassCap = 22e-9;
    tone.midCap = 22e-9;
    tone.slopeResistor = 47e3;
    tone.treblePot = 250e3;
    tone.bassPot = 250e3;
    tone.midPot = 25e3;
    tone.loadResistance = 1e6; // Master

    PowerAmpParams power;
    power.phaseInverterGain = 25.0;
    power.phaseInverterSwing = 85.0;
    power.biasVolts = 45.0;
    power.cutoffVolts = 55.0;
    power.kneeVolts = 4.0;
    power.feedbackVolts = 2.5;
    power.presenceCornerHz = 2500.0;
    power.sagAmount = 0.1; // diode rectifier
    power.sagAttackMs = 20.0;
    power.sagReleaseMs = 150.0;
    power.lowCutHz = 50.0;
    power.lowResonanceHz = 90.0;
    power.highCutHz = 8000.0;

    AmpDesign d;
    d.preamp = {
        AmpDesign::Stage{v1a, 0.4},
        gainNetwork,
        AmpDesign::Stage{v2a, 0.4},
        AmpDesign::Gain{0.3}, // interstage divider
        AmpDesign::Stage{v2b, 0.4},
        AmpDesign::Gain{0.15}, // interstage divider
        AmpDesign::Stage{v3a, 0.4},
        AmpDesign::Follower{},
        AmpDesign::Tone{tone, ControlRef::knob(treble), ControlRef::knob(middle), ControlRef::knob(bass)},
        AmpDesign::Pot{ControlRef::knob(master)},
    };
    d.power = power;
    d.presence = ControlRef::knob(presence);
    d.tubeRectifier = ControlRef::knob(tubeRectifier);
    d.tubeRectifierSag = 0.2; // the tube rectifier sags much more: softer attack, "bloom"
    return d;
}

} // namespace sm::amp::designs
