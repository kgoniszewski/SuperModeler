// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/TweedAmp.h"

#include <cmath>

namespace sm::amp
{

void TweedAmp::prepare(double sampleRate)
{
    fs = sampleRate;

    TriodeStageParams s1;
    s1.supplyVoltage = v1Supply;
    s1.plateResistor = 100e3;
    s1.cathodeResistor = 820.0;
    s1.cathodeCapacitor = 25e-6;
    s1.gridStopper = 68e3;
    s1.couplingCapacitor = 20e-9;
    s1.loadResistor = 1e6; // volume pot
    v1.prepare(fs, s1);

    TriodeStageParams s2 = s1;
    s2.gridStopper = 1e3;   // volume wiper drives the grid directly
    s2.couplingCapacitor = 100e-9;
    s2.loadResistor = 1e6; // simplification: the real stage is DC-coupled to the cathode follower
    v2.prepare(fs, s2);

    toneStack.prepare(fs);
    power.prepare(fs);
    setControls(controls);
    volumeGain = volumeTarget;
    reset();
}

void TweedAmp::reset() noexcept
{
    v1.reset();
    v2.reset();
    toneStack.reset();
    power.reset();
}

void TweedAmp::setControls(const Controls& c) noexcept
{
    controls = c;
    volumeTarget = ToneStack::audioTaper(c.volume);
    volumeStep = (volumeTarget - volumeGain) / (0.01 * fs); // 10 ms glide
    toneStack.setControls(c.treble, c.middle, c.bass);
    power.setPresence(c.presence);
}

double TweedAmp::cathodeFollower(double x) noexcept
{
    // Grey-box: the follower conducts grid current on large positive swings (soft, early limit)
    // and cuts off only on much larger negative swings.
    constexpr double posKnee = 25.0, posMax = 40.0, negKnee = 80.0, negMax = 110.0;
    if (x > posKnee)
        return posKnee + (posMax - posKnee) * std::tanh((x - posKnee) / (posMax - posKnee));
    if (x < -negKnee)
        return -negKnee - (negMax - negKnee) * std::tanh((-x - negKnee) / (negMax - negKnee));
    return x;
}

double TweedAmp::processSample(double vin) noexcept
{
    if (std::abs(volumeGain - volumeTarget) > std::abs(volumeStep))
        volumeGain += volumeStep;
    else
        volumeGain = volumeTarget;

    // The preamp supply follows the power supply, less strongly (separate filter stages).
    const double ratio = 1.0 - 0.5 * (1.0 - power.getSupplyRatio());
    v1.setSupplyVoltage(v1Supply * ratio);
    v2.setSupplyVoltage(v2Supply * ratio);

    double x = v1.processSample(vin);
    x = v2.processSample(x * volumeGain);
    x = cathodeFollower(x);
    x = toneStack.processSample(x);
    return power.processSample(x);
}

} // namespace sm::amp
