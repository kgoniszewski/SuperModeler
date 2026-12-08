// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <cmath>

namespace sm::amp
{

/**
 * Static triode model.
 *  - Plate current: Koren (1996) equation.
 *  - Grid current: Cohen & Helie (2010) soft-diode fit.
 *
 * Constants are published 12AX7 fits; they are reference values to be checked against
 * measured curves later, not measurements of a particular tube.
 */
struct TriodeParams
{
    double mu = 100.0;
    double ex = 1.4;
    double kg1 = 1060.0;
    double kp = 600.0;
    double kvb = 300.0;

    double gridG = 6.06e-4;  // Gg
    double gridC = 13.9;     // Cg
    double gridXi = 1.354;   // xi
    double gridI0 = 3.917e-8; // Ig0

    static TriodeParams ecc83() { return {}; }
};

class Triode
{
public:
    explicit Triode(const TriodeParams& p = TriodeParams::ecc83()) : params(p) {}

    /** Plate current in amperes for grid-cathode and plate-cathode voltages. */
    double plateCurrent(double vgk, double vpk) const noexcept
    {
        if (vpk <= 0.0)
            return 0.0;
        const double x = params.kp * (1.0 / params.mu + vgk / std::sqrt(params.kvb + vpk * vpk));
        const double e1 = (vpk / params.kp) * softplus(x);
        return e1 > 0.0 ? std::pow(e1, params.ex) / params.kg1 : 0.0;
    }

    /** Grid current in amperes (flows grid -> cathode). */
    double gridCurrent(double vgk) const noexcept
    {
        const double s = softplus(params.gridC * vgk) / params.gridC;
        return params.gridG * std::pow(s, params.gridXi) + params.gridI0;
    }

    struct PlateEval
    {
        double current = 0.0, dVgk = 0.0, dVpk = 0.0;
    };

    /** Plate current and its partial derivatives, sharing the transcendental work. */
    PlateEval plateCurrentWithDerivatives(double vgk, double vpk) const noexcept
    {
        if (vpk <= 0.0)
            return {};
        const double s = std::sqrt(params.kvb + vpk * vpk);
        const double x = params.kp * (1.0 / params.mu + vgk / s);
        const double sp = softplus(x);
        const double sig = sigmoid(x);
        const double e1 = (vpk / params.kp) * sp;
        if (e1 <= 0.0)
            return {};
        const double ip = std::pow(e1, params.ex) / params.kg1;
        const double dIpdE1 = params.ex * ip / e1;
        const double dE1dVgk = vpk * sig / s;
        const double dE1dVpk = sp / params.kp - vpk * vpk * vgk * sig / (s * s * s);
        return {ip, dIpdE1 * dE1dVgk, dIpdE1 * dE1dVpk};
    }

    struct GridEval
    {
        double current = 0.0, dVgk = 0.0;
    };

    GridEval gridCurrentWithDerivative(double vgk) const noexcept
    {
        const double cx = params.gridC * vgk;
        const double s = softplus(cx) / params.gridC;
        const double sPow = std::pow(s, params.gridXi);
        const double ig = params.gridG * sPow + params.gridI0;
        const double d = s > 0.0 ? params.gridG * params.gridXi * sPow / s * sigmoid(cx) : 0.0;
        return {ig, d};
    }

    const TriodeParams& getParams() const noexcept { return params; }

private:
    static double sigmoid(double x) noexcept { return 1.0 / (1.0 + std::exp(-x)); }

    /** log(1 + e^x) without overflow. */
    static double softplus(double x) noexcept
    {
        return x > 30.0 ? x : std::log1p(std::exp(x));
    }

    TriodeParams params;
};

} // namespace sm::amp
