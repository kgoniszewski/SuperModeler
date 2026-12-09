// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <vector>

namespace sm::circuit
{

/**
 * Small linear R/C circuit driven by one ideal voltage source, solved by modified nodal analysis
 * with trapezoidal capacitor companions (equivalent to the bilinear transform).
 *
 * Node 0 is ground. Build the circuit once, then call prepare(). Resistors can be changed later
 * (pots); the system is re-solved lazily on the next sample. The solved system is kept in
 * state-space form over the capacitor states, so a sample costs O(c^2) for c capacitors, plus O(c)
 * per node read, whatever the number of nodes.
 */
class LinearCircuit
{
public:
    explicit LinearCircuit(int numNodes, int inputNode);

    /** @returns an element index usable with setResistance(). */
    int addResistor(int a, int b, double ohms);
    void addCapacitor(int a, int b, double farads);

    void setResistance(int resistorIndex, double ohms) noexcept;

    void prepare(double sampleRate);
    void reset() noexcept;

    /** Advances one sample with the given source voltage. */
    void processSample(double vin) noexcept;

    double nodeVoltage(int node) const noexcept;

private:
    struct Resistor
    {
        int a, b;
        double g;
    };
    struct Capacitor
    {
        int a, b;
        double c, g = 0.0; // capacitance and companion conductance
    };

    void rebuild() noexcept;
    double voltageOf(int node, double vin) const noexcept;

    int numNodes, inputNode;
    double fs = 48000.0;
    std::vector<Resistor> resistors;
    std::vector<Capacitor> capacitors;

    // Unknown nodes are all nodes except ground and the input.
    std::vector<int> unknownIndex; // node -> row, or -1
    int numUnknowns = 0;
    std::vector<double> gInverse;  // numUnknowns^2
    std::vector<double> workMatrix; // numUnknowns^2, scratch for rebuild()
    std::vector<double> gToInput;  // coupling of each row to the input node
    // State space over the capacitor history currents j (c of them):
    //   node voltage v_r = nodeFromInput[r] * u + nodeFromState[r] . j
    //   j' = stateFromState * j + stateFromInput * u
    std::vector<double> nodeFromInput, nodeFromState; // numUnknowns, numUnknowns x c
    std::vector<double> stateFromState, stateFromInput; // c x c, c
    std::vector<double> state, previousState;           // c
    double lastInput = 0.0;
    bool dirty = true;
};

} // namespace sm::circuit
