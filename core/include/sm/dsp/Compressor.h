// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <cmath>

namespace sm::dsp
{

/**
 * Feed-forward compressor gain computer: peak level in dB, soft knee, then attack/release
 * smoothing of the gain reduction (in dB, so the release sounds even at any depth).
 * processLevel() takes the detector input (for a stereo pair, the larger magnitude) and returns
 * the gain to apply.
 */
class Compressor
{
public:
    void prepare(double sampleRate) noexcept
    {
        fs = sampleRate;
        setTimes(attackMs, releaseMs);
        reset();
    }

    void reset() noexcept { reductionDb = 0.0; }

    void setThresholdDb(double t) noexcept { thresholdDb = t; }
    void setRatio(double r) noexcept { slope = 1.0 / std::max(1.0, r) - 1.0; }
    void setKneeDb(double k) noexcept { kneeDb = std::max(0.0, k); }

    void setTimes(double attack, double release) noexcept
    {
        attackMs = attack;
        releaseMs = release;
        attackCoeff = std::exp(-1.0 / (std::max(0.01, attack) * 1e-3 * fs));
        releaseCoeff = std::exp(-1.0 / (std::max(1.0, release) * 1e-3 * fs));
    }

    /** Static curve: gain change in dB (<= 0) for an input level in dB. */
    double staticReductionDb(double levelDb) const noexcept
    {
        const double over = levelDb - thresholdDb;
        if (2.0 * over <= -kneeDb)
            return 0.0;
        if (2.0 * over < kneeDb)
        {
            const double x = over + 0.5 * kneeDb;
            return slope * x * x / (2.0 * kneeDb);
        }
        return slope * over;
    }

    double processLevel(double magnitude) noexcept
    {
        const double levelDb = 20.0 * std::log10(std::max(magnitude, 1e-6));
        const double target = staticReductionDb(levelDb);
        const double c = target < reductionDb ? attackCoeff : releaseCoeff;
        reductionDb = target + c * (reductionDb - target);
        return std::pow(10.0, reductionDb * 0.05);
    }

    double getReductionDb() const noexcept { return reductionDb; }

private:
    double fs = 48000.0;
    double thresholdDb = -20.0, slope = -0.75, kneeDb = 6.0;
    double attackMs = 10.0, releaseMs = 150.0;
    double attackCoeff = 0.0, releaseCoeff = 0.0;
    double reductionDb = 0.0;
};

} // namespace sm::dsp
