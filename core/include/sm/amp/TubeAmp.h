// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/amp/PowerAmp.h"
#include "sm/amp/ToneStack.h"
#include "sm/amp/TriodeStage.h"
#include "sm/circuit/LinearCircuit.h"

#include <span>
#include <variant>
#include <vector>

namespace sm::amp
{

/** Where a model element takes a value from: one of the amp's controls (0..1), or a fixed value. */
struct ControlRef
{
    int control = -1;   // index into the controls passed to TubeAmp::setControls(), or -1
    double fixed = 0.5; // used when control is -1

    static ControlRef knob(int index) { return {index, 0.0}; }
    static ControlRef constant(double value) { return {-1, value}; }
};

/**
 * Description of a tube amp as a chain of circuit elements, so a new model is data, not code:
 *
 *   preamp elements (in order) -> power section (phase inverter, output tubes, feedback, sag)
 *
 * Input is volts at the input jack. Output is normalised (about +-1 at full power).
 */
struct AmpDesign
{
    /** Common-cathode triode stage (circuit model). */
    struct Stage
    {
        TriodeStageParams params;
        double supplyFollow = 0.5; // how much of the power-supply sag this stage's B+ sees (0..1)
    };

    /**
     * Potentiometer used as a divider (volume, gain, master). Without a bright cap it is a plain
     * gain with a 10 ms glide; with one, a small circuit: the cap bypasses the top of the pot, so
     * highs pass more at low settings, as in the real amps.
     */
    struct Pot
    {
        ControlRef position;
        bool audioTaper = true;
        double ohms = 1e6;
        double brightCap = 0.0; // farads across the top of the pot, 0 = none
        ControlRef bright = ControlRef::constant(1.0); // > 0.5 connects the bright cap
    };

    /** Passive FMV tone stack (circuit model). */
    struct Tone
    {
        ToneStackParams params;
        ControlRef treble, middle, bass;
    };

    /** Cathode follower, grey-box: grid current limits positive swings early, cutoff limits late. */
    struct Follower
    {
        double posKnee = 25.0, posMax = 40.0, negKnee = 80.0, negMax = 110.0;
    };

    /**
     * Any passive R/C network with pots and switches, described node by node (node 0 is ground).
     * For tone stacks and pot networks that are not the FMV type. The network is driven by an ideal
     * voltage source at its input node; put the driving stage's output resistance in as a resistor.
     */
    struct Network
    {
        enum class Taper
        {
            linear,
            audio
        };
        enum class Kind
        {
            resistor,  // value ohms
            capacitor, // value farads
            potTop,    // (1 - taper(position)) * value: lug 3 to wiper
            potBottom, // taper(position) * value: wiper to lug 1
            rheostat,  // taper(position) * value: a pot used as a variable resistor
            switched   // value ohms when the control is above 0.5, open otherwise
        };
        struct Part
        {
            Kind kind;
            int a, b;
            double value;
            ControlRef control = ControlRef::constant(0.5);
            Taper taper = Taper::audio;
        };
        int numNodes = 2; // including ground
        int input = 1, output = 1;
        std::vector<Part> parts;
    };

    /** Fixed linear gain or loss, e.g. a mixing resistor network. */
    struct Gain
    {
        double factor = 1.0;
    };

    using Element = std::variant<Stage, Pot, Tone, Follower, Gain, Network>;

    std::vector<Element> preamp;
    PowerAmpParams power;
    ControlRef presence = ControlRef::constant(0.0);

    /** Rectifier switch: above 0.5 adds tubeRectifierSag to the power section's sag. */
    ControlRef tubeRectifier = ControlRef::constant(0.0);
    double tubeRectifierSag = 0.0;
};

/** Runs an AmpDesign. Allocates only in prepare(). */
class TubeAmp
{
public:
    void prepare(double sampleRate, const AmpDesign& design);
    void reset() noexcept;

    /**
     * Control values 0..1, indexed as the design's ControlRefs. Call at most once per block.
     * Volume-type pots glide over 10 ms unless snap is set (use snap right after prepare()).
     */
    void setControls(std::span<const double> values, bool snap = false) noexcept;

    double processSample(double vin) noexcept;

private:
    enum class Kind
    {
        stage,
        pot,
        tone,
        follower,
        gain,
        network
    };
    struct Slot
    {
        Kind kind;
        int index; // into the pool of that kind
    };

    struct PotState
    {
        AmpDesign::Pot design;
        double gain = 0.1, target = 0.1, step = 0.0;
        circuit::LinearCircuit circuit{4, 1};
        int rTop = -1, rBottom = -1, rBright = -1;
        bool useCircuit = false;
        double lastPosition = -1.0;
        bool lastBright = false;
    };

    struct NetworkState
    {
        AmpDesign::Network design;
        circuit::LinearCircuit circuit{2, 1};
        std::vector<int> resistorIndex; // per part, -1 for capacitors
    };

    void preparePot(PotState& pot);
    void prepareNetwork(NetworkState& net);
    void setNetwork(NetworkState& net) noexcept;
    void setPot(PotState& pot, double position, bool bright, bool snap) noexcept;
    double processPot(PotState& pot, double x) noexcept;
    static double follower(const AmpDesign::Follower& f, double x) noexcept;
    double value(const ControlRef& ref) const noexcept;

    AmpDesign design;
    std::vector<Slot> slots;
    std::vector<TriodeStage> stages;
    std::vector<double> stageSupply, stageFollow;
    std::vector<PotState> pots;
    std::vector<ToneStack> tones;
    std::vector<AmpDesign::Tone> toneDesigns;
    std::vector<AmpDesign::Follower> followers;
    std::vector<double> gains;
    std::vector<NetworkState> networks;
    std::vector<double> controls;
    PowerAmp power;
    double fs = 192000.0;
    bool prepared = false;
};

} // namespace sm::amp
