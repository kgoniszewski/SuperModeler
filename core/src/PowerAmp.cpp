// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/PowerAmp.h"

#include "sm/dsp/Biquad.h"

#include <algorithm>
#include <numbers>

namespace sm::amp
{

namespace
{
template <typename B>
void setFrom(B& b, const dsp::BiquadCoefficients& c)
{
    b.b0 = c.b0;
    b.b1 = c.b1;
    b.b2 = c.b2;
    b.a1 = c.a1;
    b.a2 = c.a2;
}
} // namespace

void PowerAmp::prepare(double sampleRate, const PowerAmpParams& params)
{
    fs = sampleRate;
    p = params;

    // Push-pull difference at full positive drive (grid at 0 V on one side, cut off on the other).
    // Grid swing: phase inverter +-swing around -bias, with margin.
    const double lo = -p.biasVolts - p.phaseInverterSwing - 10.0, hi = -p.biasVolts + p.phaseInverterSwing + 10.0;
    tubeTable.build(lo, hi, 1.0 / 32.0, [this](double g) {
        constexpr double d = 1e-4;
        return dsp::HermiteTable::Result{tubeCurrentExact(g),
                                         (tubeCurrentExact(g + d) - tubeCurrentExact(g - d)) / (2.0 * d)};
    });
    fullScale = tubeCurrent(0.0) - tubeCurrent(-2.0 * p.biasVolts);

    presenceCoeff = std::exp(-2.0 * std::numbers::pi * p.presenceCornerHz / fs);
    sagAttack = std::exp(-1.0 / (p.sagAttackMs * 1e-3 * fs));
    sagRelease = std::exp(-1.0 / (p.sagReleaseMs * 1e-3 * fs));

    setFrom(lowCut, dsp::BiquadCoefficients::highPass(fs, p.lowCutHz, 0.7));
    setFrom(resonance, dsp::BiquadCoefficients::peak(fs, p.lowResonanceHz, 1.4, 3.0));
    setFrom(highCut, dsp::BiquadCoefficients::lowPass(fs, p.highCutHz, 0.6));
    reset();
}

void PowerAmp::reset() noexcept
{
    presenceState = lastOut = previousOut = sagEnvelope = 0.0;
    supplyRatio = 1.0;
    for (auto* b : {&lowCut, &resonance, &highCut})
        b->s1 = b->s2 = 0.0;
}

double PowerAmp::transfer(double drive, double& derivative) const noexcept
{
    // Phase inverter: gain, then soft limit of each output swing.
    const double g = p.phaseInverterGain / p.phaseInverterSwing;
    const double t = std::tanh(g * drive);
    const double piOut = p.phaseInverterSwing * t;
    const double dPi = p.phaseInverterGain * (1.0 - t * t);

    // Output tubes in push-pull around the bias point.
    const auto [i1, d1] = tubeCurrentWithDerivative(piOut - p.biasVolts);
    const auto [i2, d2] = tubeCurrentWithDerivative(-piOut - p.biasVolts);
    const double raw = (i1 - i2) / fullScale;
    const double dRaw = (d1 + d2) / fullScale * dPi;

    // Plate saturation: headroom follows the (sagging) supply.
    const double headroom = supplyRatio;
    const double s = std::tanh(raw / headroom);
    derivative = (1.0 - s * s) * dRaw;
    return headroom * s;
}

double PowerAmp::processSample(double vin) noexcept
{
    // Global negative feedback, solved within the sample (a one-sample-late feedback loop is
    // unstable at these loop gains and oscillates at Nyquist). Presence low-passes the fed-back
    // signal, so highs get less feedback:
    //   lp  = (1 - c) * out + c * lpPrevious
    //   fb  = feedbackVolts * (out - presence * (out - lp)) = k * out + j
    const double c = presenceCoeff;
    const double k = p.feedbackVolts * (1.0 - presenceAmount * c);
    const double j = p.feedbackVolts * presenceAmount * c * presenceState;

    // Solve out = transfer(vin - k * out - j). The right side falls as out rises, so the root is
    // unique; Newton from the previous sample, falling back to bisection if a step overshoots.
    if (p.feedbackVolts <= 0.0)
    {
        // No feedback: nothing to solve.
        double slope = 0.0;
        const double direct = transfer(vin - j, slope);
        previousOut = lastOut;
        lastOut = direct;
        lastIterations = 1;
        return finish(direct);
    }

    // Start from the previous two outputs extrapolated, clamped into the bracket.
    double lo = -supplyRatio, hi = supplyRatio;
    double out = std::clamp(2.0 * lastOut - previousOut, lo, hi);
    previousOut = lastOut;
    int iteration = 0;
    for (; iteration < 30; ++iteration)
    {
        double slope = 0.0;
        const double residual = out - transfer(vin - k * out - j, slope);
        if (residual > 0.0)
            hi = out;
        else
            lo = out;
        const double step = residual / (1.0 + k * slope);
        double next = out - step;
        if (next < lo || next > hi)
            next = 0.5 * (lo + hi);
        out = next;
        // Newton converges quadratically: after a step this small the error is of order 1e-7 of
        // full power (about -140 dB).
        if (std::abs(step) < 1e-3)
            break;
    }
    lastIterations = iteration + 1;
    lastOut = out;
    return finish(out);
}

double PowerAmp::finish(double out) noexcept
{
    presenceState = (1.0 - presenceCoeff) * out + presenceCoeff * presenceState;

    // Sag: the supply drops with the average current draw.
    const double draw = std::abs(out);
    const double coeff = draw > sagEnvelope ? sagAttack : sagRelease;
    sagEnvelope = coeff * sagEnvelope + (1.0 - coeff) * draw;
    supplyRatio = std::max(0.6, 1.0 - p.sagAmount * sagEnvelope);

    return highCut.process(resonance.process(lowCut.process(out)));
}

} // namespace sm::amp
