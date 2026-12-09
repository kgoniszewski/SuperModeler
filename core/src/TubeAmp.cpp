// SPDX-License-Identifier: GPL-3.0-only
#include "sm/amp/TubeAmp.h"

#include "sm/core/SmoothedValue.h"

#include <algorithm>
#include <cmath>

namespace sm::amp
{

namespace
{
enum PotNode
{
    potIn = 1,
    potWiper,
    potBright,
    numPotNodes
};
constexpr double brightOn = 1.0, brightOff = 1e12;

template <typename F>
void forEachRef(const AmpDesign& d, F&& f)
{
    f(d.presence);
    f(d.tubeRectifier);
    for (const auto& e : d.preamp)
    {
        if (const auto* p = std::get_if<AmpDesign::Pot>(&e))
        {
            f(p->position);
            f(p->bright);
        }
        else if (const auto* t = std::get_if<AmpDesign::Tone>(&e))
        {
            f(t->treble);
            f(t->middle);
            f(t->bass);
        }
        else if (const auto* n = std::get_if<AmpDesign::Network>(&e))
        {
            for (const auto& part : n->parts)
                f(part.control);
        }
    }
}
} // namespace

void TubeAmp::prepare(double sampleRate, const AmpDesign& d)
{
    fs = sampleRate;
    design = d;
    slots.clear();
    stages.clear();
    stageSupply.clear();
    stageFollow.clear();
    pots.clear();
    tones.clear();
    toneDesigns.clear();
    followers.clear();
    gains.clear();
    networks.clear();

    int numControls = 0;
    forEachRef(design, [&](const ControlRef& r) { numControls = std::max(numControls, r.control + 1); });
    // Controls set before prepare() are kept; new ones start at their middle position.
    controls.resize(static_cast<size_t>(numControls), 0.5);

    for (const auto& e : design.preamp)
    {
        if (const auto* s = std::get_if<AmpDesign::Stage>(&e))
        {
            slots.push_back({Kind::stage, static_cast<int>(stages.size())});
            stages.emplace_back().prepare(fs, s->params);
            stageSupply.push_back(s->params.supplyVoltage);
            stageFollow.push_back(s->supplyFollow);
        }
        else if (const auto* p = std::get_if<AmpDesign::Pot>(&e))
        {
            slots.push_back({Kind::pot, static_cast<int>(pots.size())});
            auto& pot = pots.emplace_back();
            pot.design = *p;
            preparePot(pot);
        }
        else if (const auto* t = std::get_if<AmpDesign::Tone>(&e))
        {
            slots.push_back({Kind::tone, static_cast<int>(tones.size())});
            tones.emplace_back().prepare(fs, t->params);
            toneDesigns.push_back(*t);
        }
        else if (const auto* f = std::get_if<AmpDesign::Follower>(&e))
        {
            slots.push_back({Kind::follower, static_cast<int>(followers.size())});
            followers.push_back(*f);
        }
        else if (const auto* g = std::get_if<AmpDesign::Gain>(&e))
        {
            slots.push_back({Kind::gain, static_cast<int>(gains.size())});
            gains.push_back(g->factor);
        }
        else if (const auto* n = std::get_if<AmpDesign::Network>(&e))
        {
            slots.push_back({Kind::network, static_cast<int>(networks.size())});
            auto& net = networks.emplace_back();
            net.design = *n;
            prepareNetwork(net);
        }
    }

    power.prepare(fs, design.power);
    prepared = true;
    setControls(controls, true);
    reset();
}

void TubeAmp::preparePot(PotState& pot)
{
    pot.useCircuit = pot.design.brightCap > 0.0;
    pot.lastPosition = -1.0;
    if (!pot.useCircuit)
        return;

    pot.circuit = circuit::LinearCircuit(numPotNodes, potIn);
    pot.rTop = pot.circuit.addResistor(potIn, potWiper, pot.design.ohms * 0.5);
    pot.rBottom = pot.circuit.addResistor(potWiper, 0, pot.design.ohms * 0.5);
    pot.circuit.addCapacitor(potIn, potBright, pot.design.brightCap);
    // The bright switch is a resistor in series with the cap: a short when on, open when off.
    pot.rBright = pot.circuit.addResistor(potBright, potWiper, brightOn);
    pot.circuit.prepare(fs);
}

void TubeAmp::prepareNetwork(NetworkState& net)
{
    using K = AmpDesign::Network::Kind;
    const auto& d = net.design;
    net.circuit = circuit::LinearCircuit(d.numNodes, d.input);
    net.resistorIndex.assign(d.parts.size(), -1);
    for (size_t i = 0; i < d.parts.size(); ++i)
    {
        const auto& part = d.parts[i];
        if (part.kind == K::capacitor)
            net.circuit.addCapacitor(part.a, part.b, part.value);
        else
            net.resistorIndex[i] = net.circuit.addResistor(part.a, part.b, part.value);
    }
    net.circuit.prepare(fs);
}

void TubeAmp::setNetwork(NetworkState& net) noexcept
{
    using K = AmpDesign::Network::Kind;
    const auto& parts = net.design.parts;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        const auto& part = parts[i];
        if (part.kind == K::capacitor || part.kind == K::resistor)
            continue;
        const double position = std::clamp(value(part.control), 0.0, 1.0);
        const double t = part.taper == AmpDesign::Network::Taper::audio ? ToneStack::audioTaper(position) : position;
        double ohms = part.value;
        switch (part.kind)
        {
        case K::potTop: ohms = (1.0 - t) * part.value; break;
        case K::potBottom:
        case K::rheostat: ohms = t * part.value; break;
        case K::switched: ohms = position > 0.5 ? part.value : brightOff; break;
        default: break;
        }
        net.circuit.setResistance(net.resistorIndex[i], ohms);
    }
}

void TubeAmp::reset() noexcept
{
    for (auto& s : stages)
        s.reset();
    for (auto& t : tones)
        t.reset();
    for (auto& p : pots)
        if (p.useCircuit)
            p.circuit.reset();
    for (auto& n : networks)
        n.circuit.reset();
    power.reset();
}

double TubeAmp::value(const ControlRef& ref) const noexcept
{
    if (ref.control < 0 || static_cast<size_t>(ref.control) >= controls.size())
        return ref.fixed;
    return controls[static_cast<size_t>(ref.control)];
}

void TubeAmp::setControls(std::span<const double> values, bool snap) noexcept
{
    if (!prepared)
    {
        controls.assign(values.begin(), values.end()); // prepare() applies them
        return;
    }
    const size_t n = std::min(values.size(), controls.size());
    if (values.data() != controls.data())
        std::copy_n(values.begin(), n, controls.begin());

    for (auto& pot : pots)
        setPot(pot, value(pot.design.position), value(pot.design.bright) > 0.5, snap);
    for (size_t i = 0; i < tones.size(); ++i)
    {
        const auto& t = toneDesigns[i];
        tones[i].setControls(value(t.treble), value(t.middle), value(t.bass));
    }
    for (auto& net : networks)
        setNetwork(net);
    power.setPresence(value(design.presence));
    power.setSagAmount(design.power.sagAmount + (value(design.tubeRectifier) > 0.5 ? design.tubeRectifierSag : 0.0));
}

void TubeAmp::setPot(PotState& pot, double position, bool bright, bool snap) noexcept
{
    position = std::clamp(position, 0.0, 1.0);
    const double a = pot.design.audioTaper ? ToneStack::audioTaper(position) : position;

    if (!pot.useCircuit)
    {
        pot.target = a;
        if (snap)
        {
            pot.gain = a;
            pot.step = 0.0;
        }
        else
        {
            pot.step = (pot.target - pot.gain) / (0.01 * fs); // 10 ms glide
        }
        return;
    }

    // Circuit pots move once per block (the block already glides its controls).
    if (exactlyEqual(pot.lastPosition, a) && pot.lastBright == bright)
        return;
    pot.lastPosition = a;
    pot.lastBright = bright;
    pot.circuit.setResistance(pot.rTop, (1.0 - a) * pot.design.ohms);
    pot.circuit.setResistance(pot.rBottom, a * pot.design.ohms);
    pot.circuit.setResistance(pot.rBright, bright ? brightOn : brightOff);
}

double TubeAmp::processPot(PotState& pot, double x) noexcept
{
    if (pot.useCircuit)
    {
        pot.circuit.processSample(x);
        return pot.circuit.nodeVoltage(potWiper);
    }
    if (std::abs(pot.gain - pot.target) > std::abs(pot.step))
        pot.gain += pot.step;
    else
        pot.gain = pot.target;
    return x * pot.gain;
}

double TubeAmp::follower(const AmpDesign::Follower& f, double x) noexcept
{
    if (x > f.posKnee)
        return f.posKnee + (f.posMax - f.posKnee) * std::tanh((x - f.posKnee) / (f.posMax - f.posKnee));
    if (x < -f.negKnee)
        return -f.negKnee - (f.negMax - f.negKnee) * std::tanh((-x - f.negKnee) / (f.negMax - f.negKnee));
    return x;
}

double TubeAmp::processSample(double vin) noexcept
{
    // Preamp supplies follow the power supply, less strongly (separate filter stages).
    const double sag = 1.0 - power.getSupplyRatio();
    for (size_t i = 0; i < stages.size(); ++i)
        stages[i].setSupplyVoltage(stageSupply[i] * (1.0 - stageFollow[i] * sag));

    double x = vin;
    for (const auto& slot : slots)
    {
        const auto i = static_cast<size_t>(slot.index);
        switch (slot.kind)
        {
        case Kind::stage: x = stages[i].processSample(x); break;
        case Kind::pot: x = processPot(pots[i], x); break;
        case Kind::tone: x = tones[i].processSample(x); break;
        case Kind::follower: x = follower(followers[i], x); break;
        case Kind::gain: x *= gains[i]; break;
        case Kind::network:
            networks[i].circuit.processSample(x);
            x = networks[i].circuit.nodeVoltage(networks[i].design.output);
            break;
        }
    }
    return power.processSample(x);
}

} // namespace sm::amp
