// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cmath>

namespace sm::dsp
{

/** Noise gate with hysteresis, hold and smoothed gain. Sits before the amp, at the base rate. */
class NoiseGate
{
public:
    void prepare(double sampleRate)
    {
        fs = sampleRate;
        envCoeff = std::exp(-1.0 / (0.002 * fs));
        attackCoeff = std::exp(-1.0 / (0.001 * fs));
        releaseCoeff = std::exp(-1.0 / (0.08 * fs));
        holdSamples = static_cast<int>(0.05 * fs);
        reset();
    }

    void reset() noexcept
    {
        envelope = 0.0;
        gain = 1.0;
        open = true;
        holdCounter = 0;
    }

    /** Threshold in dBFS; at or below -96 the gate is off. */
    void setThresholdDb(double db) noexcept
    {
        enabled = db > -96.0;
        openLevel = std::pow(10.0, db / 20.0);
        closeLevel = openLevel * 0.5; // 6 dB hysteresis
    }

    double processSample(double x) noexcept
    {
        if (!enabled)
            return x;

        const double a = std::abs(x);
        envelope = a > envelope ? a : envCoeff * envelope + (1.0 - envCoeff) * a;

        if (envelope > openLevel)
        {
            open = true;
            holdCounter = holdSamples;
        }
        else if (envelope < closeLevel && holdCounter-- <= 0)
            open = false;

        const double target = open ? 1.0 : 0.0;
        const double c = target > gain ? attackCoeff : releaseCoeff;
        gain = c * gain + (1.0 - c) * target;
        return x * gain;
    }

    bool isOpen() const noexcept { return open; }

private:
    double fs = 48000.0;
    double envCoeff = 0.0, attackCoeff = 0.0, releaseCoeff = 0.0;
    double envelope = 0.0, gain = 1.0;
    double openLevel = 0.0, closeLevel = 0.0;
    int holdSamples = 0, holdCounter = 0;
    bool open = true, enabled = false;
};

} // namespace sm::dsp
