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
    presenceState = lastOut = sagEnvelope = 0.0;
    supplyRatio = 1.0;
    for (auto* b : {&lowCut, &resonance, &highCut})
        b->s1 = b->s2 = 0.0;
}

double PowerAmp::processSample(double vin) noexcept
{
    // Feedback from the previous output sample; presence low-passes it, so highs get less feedback.
    presenceState = (1.0 - presenceCoeff) * lastOut + presenceCoeff * presenceState;
    const double highs = lastOut - presenceState;
    const double feedback = p.feedbackVolts * (lastOut - presenceAmount * highs);

    // Phase inverter: gain, then soft limit of each output swing.
    const double piOut = p.phaseInverterSwing * std::tanh(p.phaseInverterGain * (vin - feedback) / p.phaseInverterSwing);

    // Output tubes in push-pull around the bias point.
    const double i1 = tubeCurrent(piOut - p.biasVolts);
    const double i2 = tubeCurrent(-piOut - p.biasVolts);
    const double raw = (i1 - i2) / fullScale;

    // Plate saturation: headroom follows the (sagging) supply.
    const double headroom = supplyRatio;
    const double out = headroom * std::tanh(raw / headroom);
    lastOut = out;

    // Sag: the supply drops with the average current draw.
    const double draw = std::abs(out);
    const double coeff = draw > sagEnvelope ? sagAttack : sagRelease;
    sagEnvelope = coeff * sagEnvelope + (1.0 - coeff) * draw;
    supplyRatio = std::max(0.6, 1.0 - p.sagAmount * sagEnvelope);

    return highCut.process(resonance.process(lowCut.process(out)));
}

} // namespace sm::amp
