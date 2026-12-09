// SPDX-License-Identifier: GPL-3.0-only
#include "sm/fx/GreenDrive.h"

#include <algorithm>
#include <cmath>

namespace sm::fx
{

namespace
{
/** Audio-taper pot: 10% at the middle of the travel. */
double audioTaper(double x) noexcept
{
    x = std::clamp(x, 0.0, 1.0);
    return (std::pow(10.0, 2.0 * (x - 1.0)) - 0.01) / 0.99;
}
} // namespace

void GreenDriveStage::prepare(double sampleRate) noexcept
{
    T = 1.0 / sampleRate;
    reset();
}

void GreenDriveStage::reset() noexcept
{
    vLeg = iLegPrev = vdPrev = iCfPrev = 0.0;
}

void GreenDriveStage::setDrive(double drive) noexcept
{
    gFeedback = 1.0 / (rFixed + rPot * audioTaper(drive));
}

double GreenDriveStage::processSample(double vin) noexcept
{
    // Input leg: series R and C to ground, driven by the inverting input (= vin).
    const double zc = 0.5 * T / cLeg;
    const double i = (vin - vLeg - zc * iLegPrev) / (rLeg + zc);
    vLeg += zc * (i + iLegPrev);
    iLegPrev = i;

    // Feedback network carries i: gF v + Cf dv/dt + 2 Is sinh(v / nVt) = i.
    const double gC = 2.0 * cFeedback / T;
    const double rhs = i + gC * vdPrev + iCfPrev; // terms not depending on v
    const double gLin = gFeedback + gC;
    // The root lies between 0 and the smaller of the linear-only and the diode-only solutions.
    const double bound = std::min(std::abs(rhs) / gLin, diodeNVt * std::asinh(std::abs(rhs) / (2.0 * diodeIs)));
    double lo = rhs < 0.0 ? -bound : 0.0, hi = rhs < 0.0 ? 0.0 : bound;
    double v = std::clamp(vdPrev, lo, hi);

    int it = 0;
    for (; it < 30; ++it)
    {
        const double e = std::exp(v / diodeNVt);
        const double ei = 1.0 / e;
        const double f = gLin * v + diodeIs * (e - ei) - rhs;
        const double df = gLin + diodeIs * (e + ei) / diodeNVt;
        if (f > 0.0)
            hi = v;
        else if (f < 0.0)
            lo = v;
        else
            break;
        double next = v - f / df;
        if (next <= lo || next >= hi)
            next = 0.5 * (lo + hi);
        const double step = next - v;
        v = next;
        if (std::abs(step) < 1e-7)
            break;
    }
    lastIterations = it + 1;

    iCfPrev = gC * (v - vdPrev) - iCfPrev;
    vdPrev = v;

    const double out = vin + v;
    return rail * std::tanh(out / rail);
}

} // namespace sm::fx
