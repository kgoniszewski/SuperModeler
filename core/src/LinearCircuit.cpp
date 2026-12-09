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
    const auto u = static_cast<size_t>(numUnknowns), c = capacitors.size();
    nodeFromInput.assign(u, 0.0);
    nodeFromState.assign(u * c, 0.0);
    stateFromState.assign(c * c, 0.0);
    stateFromInput.assign(c, 0.0);
    state.assign(c, 0.0);
    previousState.assign(c, 0.0);
    dirty = true;
    reset();
}

void LinearCircuit::reset() noexcept
{
    std::fill(state.begin(), state.end(), 0.0);
    std::fill(previousState.begin(), previousState.end(), 0.0);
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

    // Node voltages from the input and from each capacitor's history current (it flows into node a
    // and out of node b).
    const auto c = capacitors.size();
    for (int r = 0; r < n; ++r)
    {
        const double* row = inv.data() + static_cast<size_t>(r * n);
        double fromInput = 0.0;
        for (int k = 0; k < n; ++k)
            fromInput += row[k] * gToInput[static_cast<size_t>(k)];
        nodeFromInput[static_cast<size_t>(r)] = fromInput;
        for (size_t m = 0; m < c; ++m)
        {
            const auto& cap = capacitors[m];
            const int ra = cap.a > 0 ? unknownIndex[static_cast<size_t>(cap.a)] : -1;
            const int rb = cap.b > 0 ? unknownIndex[static_cast<size_t>(cap.b)] : -1;
            double v = 0.0;
            if (ra >= 0)
                v += row[ra];
            if (rb >= 0)
                v -= row[rb];
            nodeFromState[static_cast<size_t>(r) * c + m] = v;
        }
    }

    // Trapezoidal update j' = 2 g (v_a - v_b) - j, written in terms of the state.
    auto terminal = [&](int node, size_t m, double& fromInput) {
        // Contribution of a node's voltage to the state coefficient m; fromInput collects the
        // input term.
        if (node == 0)
            return 0.0;
        if (node == inputNode)
        {
            fromInput = 1.0;
            return 0.0;
        }
        const auto r = static_cast<size_t>(unknownIndex[static_cast<size_t>(node)]);
        fromInput = nodeFromInput[r];
        return nodeFromState[r * c + m];
    };
    for (size_t k = 0; k < c; ++k)
    {
        const auto& cap = capacitors[k];
        double inputA = 0.0, inputB = 0.0;
        for (size_t m = 0; m < c; ++m)
        {
            const double va = terminal(cap.a, m, inputA);
            const double vb = terminal(cap.b, m, inputB);
            stateFromState[k * c + m] = 2.0 * cap.g * (va - vb) - (k == m ? 1.0 : 0.0);
        }
        if (c == 0)
            break;
        stateFromInput[k] = 2.0 * cap.g * (inputA - inputB);
    }
    dirty = false;
}

double LinearCircuit::voltageOf(int node, double vin) const noexcept
{
    if (node == 0)
        return 0.0;
    if (node == inputNode)
        return vin;
    const auto r = static_cast<size_t>(unknownIndex[static_cast<size_t>(node)]);
    const size_t c = previousState.size();
    double v = nodeFromInput[r] * vin;
    const double* coeffs = nodeFromState.data() + r * c;
    for (size_t m = 0; m < c; ++m)
        v += coeffs[m] * previousState[m];
    return v;
}

void LinearCircuit::processSample(double vin) noexcept
{
    if (dirty)
        rebuild();

    // The node voltages of this sample depend on the states before the update.
    const size_t c = state.size();
    std::copy(state.begin(), state.end(), previousState.begin());
    for (size_t k = 0; k < c; ++k)
    {
        const double* row = stateFromState.data() + k * c;
        double next = stateFromInput[k] * vin;
        for (size_t m = 0; m < c; ++m)
            next += row[m] * previousState[m];
        state[k] = next;
    }
    lastInput = vin;
}

double LinearCircuit::nodeVoltage(int node) const noexcept
{
    return voltageOf(node, lastInput);
}

} // namespace sm::circuit
