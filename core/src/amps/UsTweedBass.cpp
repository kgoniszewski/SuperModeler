// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/AmpDesigns.h"

namespace sm::amp::designs
{

AmpDesign usTweedBass()
{
    enum
    {
        volume,
        treble,
        middle,
        bass,
        presence
    };

    TriodeStageParams v1;
    v1.supplyVoltage = 330.0;
    v1.plateResistor = 100e3;
    v1.cathodeResistor = 820.0;
    v1.cathodeCapacitor = 25e-6;
    v1.gridStopper = 68e3;
    v1.couplingCapacitor = 20e-9;
    v1.loadResistor = 1e6; // volume pot

    TriodeStageParams v2 = v1;
    v2.gridStopper = 1e3; // the volume wiper drives the grid directly
    v2.couplingCapacitor = 100e-9;
    v2.loadResistor = 1e6; // simplification: the real stage is DC-coupled to the cathode follower

    AmpDesign d;
    d.preamp = {
        AmpDesign::Stage{v1},
        AmpDesign::Pot{ControlRef::knob(volume)},
        AmpDesign::Stage{v2},
        AmpDesign::Follower{},
        AmpDesign::Tone{ToneStackParams{}, ControlRef::knob(treble), ControlRef::knob(middle), ControlRef::knob(bass)},
    };
    d.power = PowerAmpParams{};
    d.presence = ControlRef::knob(presence);
    return d;
}

} // namespace sm::amp::designs
