// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/TriodeStage.h"

#include <cmath>

namespace sm::amp
{

namespace
{
constexpr int maxIterations = 50;
// Newton converges quadratically: the error left after a step of d volts is of order d^2 / 100 V
// here, so stopping once a step is below 10 mV leaves about 1 uV. Renders of a DI through the
// highest-gain model differ from a 1e-9 V tolerance by -133 dB RMS (-106 dB peak).
constexpr double tolerance = 1e-2; // volts

/** Solves a 3x3 system through its adjugate (one division). Returns false if singular. */
bool solve3(const double a[3][3], const double b[3], double x[3]) noexcept
{
    const double c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    const double c01 = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    const double c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    const double det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
    if (std::abs(det) < 1e-300)
        return false;

    const double c10 = a[0][2] * a[2][1] - a[0][1] * a[2][2];
    const double c11 = a[0][0] * a[2][2] - a[0][2] * a[2][0];
    const double c12 = a[0][1] * a[2][0] - a[0][0] * a[2][1];
    const double c20 = a[0][1] * a[1][2] - a[0][2] * a[1][1];
    const double c21 = a[0][2] * a[1][0] - a[0][0] * a[1][2];
    const double c22 = a[0][0] * a[1][1] - a[0][1] * a[1][0];
    const double inv = 1.0 / det;
    x[0] = (c00 * b[0] + c10 * b[1] + c20 * b[2]) * inv;
    x[1] = (c01 * b[0] + c11 * b[1] + c21 * b[2]) * inv;
    x[2] = (c02 * b[0] + c12 * b[1] + c22 * b[2]) * inv;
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
        if (digdg < 1e-12)
        {
            // No grid conduction (the usual case): the grid row decouples, leaving a 2x2 system.
            dx[0] = f[0] / gs;
            const double b1 = -f[1] - jac[1][0] * dx[0];
            const double b2 = -f[2] - jac[2][0] * dx[0];
            const double det = jac[1][1] * jac[2][2] - jac[1][2] * jac[2][1];
            if (std::abs(det) < 1e-300)
                return false;
            dx[1] = (b1 * jac[2][2] - jac[1][2] * b2) / det;
            dx[2] = (jac[1][1] * b2 - b1 * jac[2][1]) / det;
        }
        else
        {
            const double negF[3] = {-f[0], -f[1], -f[2]};
            if (!solve3(jac, negF, dx))
                return false;
        }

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
