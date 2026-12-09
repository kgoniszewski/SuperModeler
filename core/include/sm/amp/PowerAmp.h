// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/dsp/HermiteTable.h"

#include <cmath>

namespace sm::amp
{

/**
 * Grey-box push-pull class-AB power section: phase inverter, two output tubes, supply sag,
 * global negative feedback with presence, and output-transformer/speaker band limits.
 *
 * Unlike the preamp stages this is not a component-level circuit: shapes and constants are chosen
 * to reproduce the known behaviour (crossover at low level, soft symmetric saturation, compression
 * as the supply sags). It is the first candidate for a full circuit model after M1.
 */
struct PowerAmpParams
{
    double phaseInverterGain = 20.0;
    double phaseInverterSwing = 70.0;  // volts, soft limit of each PI output
    double biasVolts = 45.0;           // idle grid bias of the output tubes
    double cutoffVolts = 55.0;         // grid voltage below which a tube stops conducting
    double kneeVolts = 4.0;            // softness of the cutoff knee
    double feedbackVolts = 3.0;        // feedback at full output, at the PI input
    double presenceCornerHz = 3000.0;
    double sagAmount = 0.25;           // supply drop at sustained full output (fraction)
    double sagAttackMs = 25.0;
    double sagReleaseMs = 180.0;
    double lowCutHz = 55.0;            // output transformer / cabinet low end
    double lowResonanceHz = 110.0;     // speaker resonance seen through the transformer
    double highCutHz = 9000.0;
};

class PowerAmp
{
public:
    void prepare(double sampleRate, const PowerAmpParams& params = {});
    void reset() noexcept;

    /** @param presence 0..1 removes highs from the feedback path (brighter, more aggressive). */
    void setPresence(double presence) noexcept { presenceAmount = presence; }

    /** Supply drop at sustained full output (fraction); replaces PowerAmpParams::sagAmount. */
    void setSagAmount(double amount) noexcept { p.sagAmount = amount; }

    /** Input: volts from the tone stack. Output: normalised, about +-1 at full power. */
    double processSample(double vin) noexcept;

    /** Supply as a fraction of nominal (1 = no sag), for the preamp to follow. */
    double getSupplyRatio() const noexcept { return supplyRatio; }

    /** Feedback-loop iterations used by the last sample, for profiling. */
    int getLastIterations() const noexcept { return lastIterations; }

private:
    /** Output tube current for a grid voltage; table lookup over the working range. */
    double tubeCurrent(double grid) const noexcept { return tubeCurrentWithDerivative(grid).value; }

    dsp::HermiteTable::Result tubeCurrentWithDerivative(double grid) const noexcept
    {
        if (tubeTable.contains(grid))
            return tubeTable(grid);
        constexpr double d = 1e-4;
        return {tubeCurrentExact(grid), (tubeCurrentExact(grid + d) - tubeCurrentExact(grid - d)) / (2.0 * d)};
    }

    /** Phase inverter, output tubes and plate saturation, for a drive voltage at the PI input. */
    double transfer(double drive, double& derivative) const noexcept;

    /** Presence filter, sag and output filters, after the output sample is known. */
    double finish(double out) noexcept;

    double tubeCurrentExact(double grid) const noexcept
    {
        const double x = (grid + p.cutoffVolts) / p.kneeVolts;
        const double sp = x > 30.0 ? x : std::log1p(std::exp(x));
        return std::pow(p.kneeVolts * sp, 1.5);
    }

    dsp::HermiteTable tubeTable;

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1 = 0, s2 = 0;
        double process(double x) noexcept
        {
            const double y = b0 * x + s1;
            s1 = b1 * x - a1 * y + s2;
            s2 = b2 * x - a2 * y;
            return y;
        }
    };

    PowerAmpParams p;
    double fs = 48000.0;
    double fullScale = 1.0;
    double presenceAmount = 0.5;
    double presenceCoeff = 0.0, presenceState = 0.0;
    double lastOut = 0.0, previousOut = 0.0;
    int lastIterations = 0;
    double sagEnvelope = 0.0, sagAttack = 0.0, sagRelease = 0.0, supplyRatio = 1.0;
    Biquad lowCut, resonance, highCut;
};

} // namespace sm::amp
