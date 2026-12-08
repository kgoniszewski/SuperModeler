// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/amp/PowerAmp.h"
#include "sm/amp/ToneStack.h"
#include "sm/amp/TriodeStage.h"

namespace sm::amp
{

/**
 * "US Tweed Bass": a 4x10 tweed bass/guitar amp of the late 1950s (see docs for the reference).
 *
 *   V1 gain stage -> Volume -> V2 gain stage -> cathode follower -> FMV tone stack
 *   -> phase inverter + push-pull power section (feedback, presence, sag)
 *
 * Runs at the oversampled rate. Input is volts at the input jack; output is normalised (about
 * +-1 at full power), before any cabinet.
 */
class TweedAmp
{
public:
    struct Controls
    {
        double volume = 0.5, treble = 0.6, middle = 0.5, bass = 0.5, presence = 0.5;
    };

    void prepare(double sampleRate);
    void reset() noexcept;

    /** Call at most once per block; tone-stack changes re-solve a small matrix. */
    void setControls(const Controls& c) noexcept;

    double processSample(double vin) noexcept;

private:
    static double cathodeFollower(double x) noexcept;

    TriodeStage v1, v2;
    ToneStack toneStack;
    PowerAmp power;
    Controls controls;
    double volumeGain = 0.1, volumeTarget = 0.1, volumeStep = 0.0;
    double v1Supply = 330.0, v2Supply = 330.0;
    double fs = 192000.0;
};

} // namespace sm::amp
