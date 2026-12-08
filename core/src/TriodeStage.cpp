// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/TriodeStage.h"

#include <cmath>

namespace sm::amp
{

namespace
{
constexpr int maxIterations = 50;
// Newton converges quadratically, so once a step is below 1e-4 V the remaining error is orders of
// magnitude smaller; renders differ from a 1e-9 V tolerance by about -180 dB.
constexpr double tolerance = 1e-4; // volts

/** Solves a 3x3 system in place (Cramer's rule is enough at this size). Returns false if singular. */
bool solve3(const double a[3][3], const double b[3], double x[3]) noexcept
{
    const double det = a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1])
                       - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0])
                       + a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
    if (std::abs(det) < 1e-300)
        return false;

    for (int c = 0; c < 3; ++c)
    {
        double m[3][3];
        for (int r = 0; r < 3; ++r)
            for (int k = 0; k < 3; ++k)
                m[r][k] = k == c ? b[r] : a[r][k];
        x[c] = (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
                + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]))
               / det;
    }
    return true;
}
} // namespace

void TriodeStage::prepare(double sampleRate, const TriodeStageParams& params)
{
    fs = sampleRate;
    p = params;
    triode = Triode(p.tube);
    supply = p.supplyVoltage;

    // DC operating point: capacitors open (zero conductance, zero history current), input 0.
    OperatingPoint v{0.0, 0.6 * supply, 1.5};
    solve(0.0, 0.0, 0.0, 0.0, 0.0, v);
    quiescent = v;
    reset();
}

void TriodeStage::reset() noexcept
{
    state = quiescent;
    previous = quiescent;
    supply = p.supplyVoltage;
    ckV = quiescent.cathode;
    ckI = 0.0;
    ccV = quiescent.plate; // RL carries no DC current, so the output node sits at 0 V
    ccI = 0.0;
}

bool TriodeStage::solve(double vin, double gk, double jk, double gc, double jc, OperatingPoint& v) noexcept
{
    // Coupling cap + RL reduce to a current drawn from the plate: i = (gc*vp - jc) / (1 + gc*RL).
    const double rl = p.loadResistor;
    const double gOut = gc / (1.0 + gc * rl);
    const double jOut = jc / (1.0 + gc * rl);

    const double gs = 1.0 / p.gridStopper;
    const double gp = 1.0 / p.plateResistor;
    const double gr = 1.0 / p.cathodeResistor;

    for (lastIterations = 0; lastIterations < maxIterations; ++lastIterations)
    {
        const double vgk = v.grid - v.cathode;
        const double vpk = v.plate - v.cathode;

        const auto plate = triode.plateCurrentWithDerivatives(vgk, vpk);
        const auto gridI = triode.gridCurrentWithDerivative(vgk);
        const double ip = plate.current, dipdg = plate.dVgk, dipdp = plate.dVpk;
        const double ig = gridI.current, digdg = gridI.dVgk;

        // KCL residuals: grid, plate, cathode (currents leaving each node are negative).
        const double f[3] = {
            (vin - v.grid) * gs - ig,
            (supply - v.plate) * gp - ip - (gOut * v.plate - jOut),
            ip + ig - v.cathode * gr - (gk * v.cathode - jk),
        };

        // Jacobian with respect to (grid, plate, cathode).
        const double jac[3][3] = {
            {-gs - digdg, 0.0, digdg},
            {-dipdg, -gp - dipdp - gOut, dipdg + dipdp},
            {dipdg + digdg, dipdp, -dipdg - dipdp - digdg - gr - gk},
        };

        double dx[3];
        const double negF[3] = {-f[0], -f[1], -f[2]};
        if (!solve3(jac, negF, dx))
            return false;

        // Damp large steps: the exponential grid current can overshoot from a far start.
        double maxStep = std::max({std::abs(dx[0]), std::abs(dx[1]), std::abs(dx[2])});
        const double scale = maxStep > 10.0 ? 10.0 / maxStep : 1.0;
        v.grid += scale * dx[0];
        v.plate += scale * dx[1];
        v.cathode += scale * dx[2];

        if (maxStep * scale < tolerance)
        {
            ++lastIterations;
            return true;
        }
    }
    return false;
}

double TriodeStage::processSample(double vin) noexcept
{
    const double t = 1.0 / fs;
    const double gk = p.cathodeCapacitor > 0.0 ? 2.0 * p.cathodeCapacitor / t : 0.0;
    const double jk = gk * ckV + ckI;
    const double gc = 2.0 * p.couplingCapacitor / t;
    const double jc = gc * ccV + ccI;

    // Initial guess: linear extrapolation from the last two samples (one Newton step saved on
    // smooth signals); fall back to the last sample if that fails.
    OperatingPoint v{2.0 * state.grid - previous.grid, 2.0 * state.plate - previous.plate,
                     2.0 * state.cathode - previous.cathode};
    if (!solve(vin, gk, jk, gc, jc, v))
    {
        v = state;
        if (!solve(vin, gk, jk, gc, jc, v))
            v = state; // keep the last valid state rather than emit garbage
    }

    previous = state;
    state = v;

    // Update companion histories.
    const double iCk = gk * v.cathode - jk;
    ckV = v.cathode;
    ckI = iCk;

    const double iCc = (gc * v.plate - jc) / (1.0 + gc * p.loadResistor);
    const double vOut = iCc * p.loadResistor;
    ccV = v.plate - vOut;
    ccI = iCc;

    return vOut;
}

} // namespace sm::amp
