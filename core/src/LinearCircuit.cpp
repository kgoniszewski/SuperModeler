// SPDX-License-Identifier: GPL-3.0-only
#include "sm/circuit/LinearCircuit.h"

#include "sm/core/SmoothedValue.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <utility>

namespace sm::circuit
{

LinearCircuit::LinearCircuit(int nodes, int input) : numNodes(nodes), inputNode(input)
{
    assert(input > 0 && input < nodes);
    unknownIndex.assign(static_cast<size_t>(nodes), -1);
    for (int n = 1; n < nodes; ++n)
        if (n != input)
            unknownIndex[static_cast<size_t>(n)] = numUnknowns++;

    const auto u = static_cast<size_t>(numUnknowns);
    gInverse.assign(u * u, 0.0);
    workMatrix.assign(u * u, 0.0);
    gToInput.assign(u, 0.0);
    rhs.assign(u, 0.0);
    solution.assign(u, 0.0);
}

int LinearCircuit::addResistor(int a, int b, double ohms)
{
    resistors.push_back({a, b, 1.0 / ohms});
    dirty = true;
    return static_cast<int>(resistors.size()) - 1;
}

void LinearCircuit::addCapacitor(int a, int b, double farads)
{
    capacitors.push_back({a, b, farads});
    dirty = true;
}

void LinearCircuit::setResistance(int index, double ohms) noexcept
{
    auto& r = resistors[static_cast<size_t>(index)];
    const double g = 1.0 / std::max(ohms, 1e-3); // a pot at its end stop is a short, not a division by zero
    if (!exactlyEqual(g, r.g))
    {
        r.g = g;
        dirty = true;
    }
}

void LinearCircuit::prepare(double sampleRate)
{
    fs = sampleRate;
    for (auto& c : capacitors)
        c.g = 2.0 * c.c * fs;
    dirty = true;
    reset();
}

void LinearCircuit::reset() noexcept
{
    for (auto& c : capacitors)
        c.j = 0.0;
    std::fill(solution.begin(), solution.end(), 0.0);
    lastInput = 0.0;
}

void LinearCircuit::rebuild() noexcept
{
    const int n = numUnknowns;
    // Work buffers are sized in the constructor: no allocation here, knobs move on the audio thread.
    auto& g = workMatrix;
    std::fill(g.begin(), g.end(), 0.0);
    std::fill(gToInput.begin(), gToInput.end(), 0.0);

    auto stamp = [&](int a, int b, double cond) {
        const int ra = a > 0 ? unknownIndex[static_cast<size_t>(a)] : -1;
        const int rb = b > 0 ? unknownIndex[static_cast<size_t>(b)] : -1;
        if (ra >= 0)
            g[static_cast<size_t>(ra * n + ra)] += cond;
        if (rb >= 0)
            g[static_cast<size_t>(rb * n + rb)] += cond;
        if (ra >= 0 && rb >= 0)
        {
            g[static_cast<size_t>(ra * n + rb)] -= cond;
            g[static_cast<size_t>(rb * n + ra)] -= cond;
        }
        // Terms against the known input node move to the right-hand side.
        if (ra >= 0 && b == inputNode)
            gToInput[static_cast<size_t>(ra)] += cond;
        if (rb >= 0 && a == inputNode)
            gToInput[static_cast<size_t>(rb)] += cond;
    };

    for (const auto& r : resistors)
        stamp(r.a, r.b, r.g);
    for (const auto& c : capacitors)
        stamp(c.a, c.b, c.g);

    // Gauss-Jordan inversion with partial pivoting; n is small (< 10).
    auto& inv = gInverse;
    std::fill(inv.begin(), inv.end(), 0.0);
    for (int i = 0; i < n; ++i)
        inv[static_cast<size_t>(i * n + i)] = 1.0;

    for (int col = 0; col < n; ++col)
    {
        int pivot = col;
        for (int r = col + 1; r < n; ++r)
            if (std::abs(g[static_cast<size_t>(r * n + col)]) > std::abs(g[static_cast<size_t>(pivot * n + col)]))
                pivot = r;
        if (pivot != col)
            for (int k = 0; k < n; ++k)
            {
                std::swap(g[static_cast<size_t>(col * n + k)], g[static_cast<size_t>(pivot * n + k)]);
                std::swap(inv[static_cast<size_t>(col * n + k)], inv[static_cast<size_t>(pivot * n + k)]);
            }

        const double d = g[static_cast<size_t>(col * n + col)];
        for (int k = 0; k < n; ++k)
        {
            g[static_cast<size_t>(col * n + k)] /= d;
            inv[static_cast<size_t>(col * n + k)] /= d;
        }
        for (int r = 0; r < n; ++r)
        {
            if (r == col)
                continue;
            const double f = g[static_cast<size_t>(r * n + col)];
            for (int k = 0; k < n; ++k)
            {
                g[static_cast<size_t>(r * n + k)] -= f * g[static_cast<size_t>(col * n + k)];
                inv[static_cast<size_t>(r * n + k)] -= f * inv[static_cast<size_t>(col * n + k)];
            }
        }
    }
    dirty = false;
}

double LinearCircuit::voltageOf(int node, double vin) const noexcept
{
    if (node == 0)
        return 0.0;
    if (node == inputNode)
        return vin;
    return solution[static_cast<size_t>(unknownIndex[static_cast<size_t>(node)])];
}

void LinearCircuit::processSample(double vin) noexcept
{
    if (dirty)
        rebuild();

    const int n = numUnknowns;
    for (int i = 0; i < n; ++i)
        rhs[static_cast<size_t>(i)] = gToInput[static_cast<size_t>(i)] * vin;

    // Capacitor history currents: current J flows into node a and out of node b.
    for (const auto& c : capacitors)
    {
        const int ra = c.a > 0 ? unknownIndex[static_cast<size_t>(c.a)] : -1;
        const int rb = c.b > 0 ? unknownIndex[static_cast<size_t>(c.b)] : -1;
        if (ra >= 0)
            rhs[static_cast<size_t>(ra)] += c.j;
        if (rb >= 0)
            rhs[static_cast<size_t>(rb)] -= c.j;
    }

    for (int i = 0; i < n; ++i)
    {
        double acc = 0.0;
        const double* row = gInverse.data() + static_cast<size_t>(i * n);
        for (int k = 0; k < n; ++k)
            acc += row[k] * rhs[static_cast<size_t>(k)];
        solution[static_cast<size_t>(i)] = acc;
    }

    // Trapezoidal update: i = g v - j, then j' = g v + i = 2 g v - j.
    for (auto& c : capacitors)
    {
        const double v = voltageOf(c.a, vin) - voltageOf(c.b, vin);
        c.j = 2.0 * c.g * v - c.j;
    }
    lastInput = vin;
}

double LinearCircuit::nodeVoltage(int node) const noexcept
{
    return voltageOf(node, lastInput);
}

} // namespace sm::circuit
