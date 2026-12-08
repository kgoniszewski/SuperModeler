// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/ToneStack.h"

#include <algorithm>
#include <cmath>

namespace sm::amp
{

ToneStack::ToneStack() : circuit(numNodes, nodeIn) {}

double ToneStack::audioTaper(double knob) noexcept
{
    constexpr double base = 81.0; // (b^0.5 - 1) / (b - 1) = 0.1
    knob = std::clamp(knob, 0.0, 1.0);
    return (std::pow(base, knob) - 1.0) / (base - 1.0);
}

void ToneStack::prepare(double sampleRate, const ToneStackParams& params)
{
    p = params;
    circuit = circuit::LinearCircuit(numNodes, nodeIn);

    circuit.addResistor(nodeIn, nodeSource, p.sourceResistance);
    circuit.addCapacitor(nodeSource, nodeTrebleTop, p.trebleCap);
    rTrebleTop = circuit.addResistor(nodeTrebleTop, nodeOut, p.treblePot * 0.5);
    rTrebleBottom = circuit.addResistor(nodeOut, nodeBassTop, p.treblePot * 0.5);
    circuit.addResistor(nodeSource, nodeSlope, p.slopeResistor);
    circuit.addCapacitor(nodeSlope, nodeBassTop, p.bassCap);
    rBass = circuit.addResistor(nodeBassTop, nodeMidTop, p.bassPot * 0.5);
    circuit.addCapacitor(nodeSlope, nodeMidTop, p.midCap);
    rMid = circuit.addResistor(nodeMidTop, 0, p.midPot * 0.5);
    circuit.addResistor(nodeOut, 0, p.loadResistance);

    circuit.prepare(sampleRate);
    setControls(0.5, 0.5, 0.5);
}

void ToneStack::setControls(double treble, double middle, double bass) noexcept
{
    const double t = audioTaper(treble);
    circuit.setResistance(rTrebleTop, (1.0 - t) * p.treblePot);
    circuit.setResistance(rTrebleBottom, t * p.treblePot);
    circuit.setResistance(rBass, audioTaper(bass) * p.bassPot);
    circuit.setResistance(rMid, std::clamp(middle, 0.0, 1.0) * p.midPot); // linear taper
}

} // namespace sm::amp
