// SPDX-License-Identifier: GPL-3.0-only
// Plug-in shell tests: state round trip, M1 state migration, host controls.
#include "../src/PluginProcessor.h"

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using Catch::Matchers::WithinAbs;

namespace
{
struct Juce
{
    juce::ScopedJuceInitialiser_GUI init;
};

float blockValue(const SuperModelerProcessor& p, uint32_t slot, const char* param)
{
    const auto* ref = sm::chain::findBlock(p.getLayout(), slot);
    const auto info = sm::blocks::createBlock(ref->typeId)->getInfo();
    return ref->store->get(static_cast<size_t>(info.indexOf(param)));
}
} // namespace

TEST_CASE("Plug-in state round-trips the chain, values, IR and automation")
{
    Juce juce;
    SuperModelerProcessor a;
    a.prepareToPlay(48000.0, 256);

    const auto delay = a.appendBlock("delay.digital");
    REQUIRE(delay != 0);
    a.setBlockParameter(2, 0, 7.5f); // amp volume
    a.setBlockEnabled(delay, true);
    REQUIRE(a.controlFor(2, 0) != nullptr); // auto-assigned to a host control
    REQUIRE(a.controlFor(2, 0)->getName(100) == "US Tweed Bass Volume");
    REQUIRE(a.controlFor(delay, -1)->getName(100) == "Digital Delay On");

    juce::MemoryBlock state;
    a.getStateInformation(state);

    SuperModelerProcessor b;
    b.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(b.getLayout().nodes.size() == a.getLayout().nodes.size());
    REQUIRE_THAT(blockValue(b, 2, "volume"), WithinAbs(7.5, 1e-6));
    REQUIRE(sm::chain::findBlock(b.getLayout(), delay)->store->enabled.load());
    REQUIRE(b.controlFor(2, 0)->getName(100) == "US Tweed Bass Volume");

    // Host automation reaches the block.
    b.controlFor(2, 0)->setValue(0.0f);
    REQUIRE_THAT(blockValue(b, 2, "volume"), WithinAbs(0.0, 1e-6));

    // Removing a block frees its controls.
    b.removeBlock(delay);
    REQUIRE(b.controlFor(delay, -1) == nullptr);
}

TEST_CASE("State saved by M1 (parameter XML) opens as the equivalent chain")
{
    Juce juce;
    juce::XmlElement xml("SuperModeler");
    auto param = [&](const char* id, double v) {
        auto* p = xml.createNewChildElement("PARAM");
        p->setAttribute("id", id);
        p->setAttribute("value", v);
    };
    param("input_gain", 2.0);
    param("output_gain", -9.0);
    param("gate_threshold", -50.0);
    param("amp_volume", 8.0);
    param("amp_treble", 3.0);
    param("cab_enabled", 0.0);

    juce::ValueTree cab("CabImpulse");
    const float samples[] = {1.0f, 0.5f, -0.25f};
    cab.setProperty("name", "Old IR", nullptr);
    cab.setProperty("sampleRate", 44100.0, nullptr);
    cab.setProperty("samples", juce::MemoryBlock(samples, sizeof samples), nullptr);
    xml.addChildElement(cab.createXml().release());

    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary(xml, state);

    SuperModelerProcessor p;
    p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE_THAT(blockValue(p, 1, "threshold"), WithinAbs(-50.0, 1e-6));
    REQUIRE_THAT(blockValue(p, 2, "volume"), WithinAbs(8.0, 1e-6));
    REQUIRE_THAT(blockValue(p, 2, "treble"), WithinAbs(3.0, 1e-6));
    REQUIRE_FALSE(sm::chain::findBlock(p.getLayout(), 3)->store->enabled.load());
    REQUIRE(p.getImpulseName(3) == "Old IR");
    REQUIRE(p.makePreset().impulses.at(3).samples.size() == 3);
    REQUIRE_THAT(p.makePreset().outputGainDb, WithinAbs(-9.0, 1e-4));
}

TEST_CASE("Factory presets are built in, load, and step round in order")
{
    Juce juce;
    SuperModelerProcessor p;
    p.prepareToPlay(48000.0, 256);
    const auto& entries = p.getPresetLibrary().entries();
    std::vector<size_t> factory;
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].factory)
            factory.push_back(i);
    REQUIRE(factory.size() >= 16);
    REQUIRE(entries[0].factory);
    REQUIRE(entries[0].category == "Clean");

    for (const auto i : factory)
    {
        INFO(entries[i].name);
        REQUIRE(p.loadLibraryPreset(i).isEmpty());
        REQUIRE(p.getCurrentPresetIndex() == i);
        REQUIRE(p.getPresetName().toStdString() == entries[i].name);
        REQUIRE(sm::chain::findBlock(p.getLayout(), 1) != nullptr);
    }

    // From a sound that is not in the library, next starts at the top and previous at the bottom.
    p.applyPreset(p.makePreset());
    REQUIRE_FALSE(p.getCurrentPresetIndex().has_value());
    p.stepPreset(+1);
    REQUIRE(p.getCurrentPresetIndex() == size_t{0});
    p.stepPreset(-1);
    REQUIRE(p.getCurrentPresetIndex() == entries.size() - 1);
    p.stepPreset(+1);
    REQUIRE(p.getCurrentPresetIndex() == size_t{0});
    p.stepPreset(+1);
    REQUIRE(p.getCurrentPresetIndex() == size_t{1});

    // Host state keeps the place in the library, by name.
    juce::MemoryBlock state;
    p.getStateInformation(state);
    SuperModelerProcessor q;
    q.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(q.getCurrentPresetIndex() == size_t{1});
}

TEST_CASE("The tuner reads the input and mutes the output while active")
{
    Juce juce;
    SuperModelerProcessor p;
    p.prepareToPlay(48000.0, 256);
    double t = 0.0;
    auto run = [&](int blocks) {
        juce::AudioBuffer<float> buffer(2, 256);
        juce::MidiBuffer midi;
        float peak = 0.0f;
        for (int b = 0; b < blocks; ++b)
        {
            buffer.clear();
            for (int i = 0; i < 256; ++i, t += 1.0 / 48000.0)
                buffer.setSample(0, i, 0.3f * static_cast<float>(std::sin(2.0 * 3.141592653589793 * 110.0 * t)));
            p.processBlock(buffer, midi);
            if (b > 0) // the first block ramps
                peak = std::max(peak, buffer.getMagnitude(0, 256));
        }
        return peak;
    };

    REQUIRE(run(40) > 0.01f);
    REQUIRE(p.getTunerReading().frequency == 0.0f); // not analysed while off

    p.setTunerActive(true);
    REQUIRE(run(40) == 0.0f);
    REQUIRE_THAT(p.getTunerReading().frequency, WithinAbs(110.0, 0.1));

    p.setTunerMutes(false);
    REQUIRE(run(4) > 0.01f);
    p.setTunerActive(false);
    REQUIRE(run(4) > 0.01f);
}

TEST_CASE("The amp model selector swaps the amp in place; shared knobs keep their host controls")
{
    Juce juce;
    SuperModelerProcessor p;
    p.prepareToPlay(48000.0, 256);

    const uint32_t amp = 2; // the default chain's amp: US Tweed Bass
    REQUIRE(sm::chain::findBlock(p.getLayout(), amp)->typeId == "amp.us_tweed_bass");
    const auto before = sm::chain::positionOf(p.getLayout(), amp);
    auto* trebleControl = p.controlFor(amp, 1);
    auto* onControl = p.controlFor(amp, -1);
    REQUIRE(trebleControl != nullptr);
    p.setBlockEnabled(amp, false);
    const int version = p.getLayoutVersion();

    REQUIRE(p.replaceBlock(amp, "amp.brit_800"));
    REQUIRE(p.getLayoutVersion() != version);
    const auto* ref = sm::chain::findBlock(p.getLayout(), amp);
    REQUIRE(ref->typeId == "amp.brit_800");
    REQUIRE(sm::chain::positionOf(p.getLayout(), amp)->node == before->node);
    REQUIRE_FALSE(ref->store->enabled.load());
    REQUIRE_THAT(blockValue(p, amp, "gain"), WithinAbs(6.0, 1e-6)); // new model's default

    // Treble and the on switch stay on their host controls, now named for the new model.
    REQUIRE(p.controlFor(amp, 1) == trebleControl);
    REQUIRE(trebleControl->getName(100) == "Brit 800 Treble");
    REQUIRE(p.controlFor(amp, -1) == onControl);
    // Every knob of the new model has a host control (Gain and Master took free ones).
    for (int i = 0; i < 6; ++i)
        REQUIRE(p.controlFor(amp, i) != nullptr);

    // The same model again, an unknown one or a non-amp slot change nothing.
    REQUIRE_FALSE(p.replaceBlock(amp, "amp.brit_800"));
    REQUIRE_FALSE(p.replaceBlock(amp, "amp.nope"));
    REQUIRE_FALSE(p.replaceBlock(999, "amp.brit_800"));

    // The swap survives a state round trip.
    juce::MemoryBlock state;
    p.getStateInformation(state);
    SuperModelerProcessor q;
    q.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(sm::chain::findBlock(q.getLayout(), amp)->typeId == "amp.brit_800");
}
