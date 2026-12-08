// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace sm::dsp
{

/**
 * Lookup table for a smooth function on a uniform grid, with cubic Hermite interpolation of the
 * stored values and exact derivatives. The interpolant is C1, so Newton solvers that use its
 * value and derivative still converge quadratically. Error is O(h^4).
 */
class HermiteTable
{
public:
    struct Result
    {
        double value = 0.0, derivative = 0.0;
    };

    /** fn(x) must return {f(x), f'(x)}. Builds (max - min) / step + 1 nodes. */
    template <typename Fn>
    void build(double minX, double maxX, double step, Fn&& fn)
    {
        x0 = minX;
        h = step;
        invH = 1.0 / step;
        const auto count = static_cast<size_t>(std::ceil((maxX - minX) / step)) + 1;
        nodes.resize(count);
        for (size_t i = 0; i < count; ++i)
        {
            const Result r = fn(minX + static_cast<double>(i) * step);
            nodes[i] = {r.value, r.derivative * step}; // derivative pre-scaled to the unit interval
        }
        x1 = minX + static_cast<double>(count - 1) * step;
    }

    double minX() const noexcept { return x0; }
    double maxX() const noexcept { return x1; }
    bool contains(double x) const noexcept { return x >= x0 && x < x1; }

    /** Requires contains(x). */
    Result operator()(double x) const noexcept
    {
        const double u = (x - x0) * invH;
        const auto i = static_cast<size_t>(u);
        const double t = u - static_cast<double>(i);
        const Node& a = nodes[i];
        const Node& b = nodes[i + 1];

        // Hermite basis in Horner form: p(t) = a.f + t (a.d + t (c2 + t c3)).
        const double df = b.f - a.f;
        const double c2 = 3.0 * df - 2.0 * a.d - b.d;
        const double c3 = -2.0 * df + a.d + b.d;
        const double value = a.f + t * (a.d + t * (c2 + t * c3));
        const double slope = (a.d + t * (2.0 * c2 + t * 3.0 * c3)) * invH;
        return {value, slope};
    }

private:
    struct Node
    {
        double f, d;
    };
    std::vector<Node> nodes;
    double x0 = 0.0, x1 = 0.0, h = 1.0, invH = 1.0;
};

} // namespace sm::dsp
