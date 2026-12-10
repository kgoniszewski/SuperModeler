// SPDX-License-Identifier: GPL-3.0-only
#include "sm/blocks/Blocks.h"
#include "sm/core/ChainEdit.h"
#include "sm/core/Preset.h"

#include <catch2/catch_test_macros.hpp>

#include <string>

namespace
{
std::vector<std::string> types(const sm::ChainLayout& layout)
{
    std::vector<std::string> out;
    for (const auto* b : sm::chain::allBlocks(layout))
        out.push_back(b->typeId);
    return out;
}

float value(const sm::ChainLayout& layout, uint32_t slot, const char* param)
{
    const auto* ref = sm::chain::findBlock(layout, slot);
    const auto info = sm::blocks::createBlock(ref->typeId)->getInfo();
    return ref->store->get(static_cast<size_t>(info.indexOf(param)));
}
} // namespace

TEST_CASE("Chain editing: append, insert, move, remove and splits")
{
    sm::ChainLayout layout;
    const auto amp = sm::chain::append(layout, "amp.us_tweed_bass");
    const auto cab = sm::chain::append(layout, "cab.ir");
    const auto gate = sm::chain::insert(layout, {0, -1, 0}, "dyn.noise_gate");
    REQUIRE(types(layout) == std::vector<std::string>{"dyn.noise_gate", "amp.us_tweed_bass", "cab.ir"});
    REQUIRE(gate == 3); // ids are never reused, order of creation
    REQUIRE(sm::chain::append(layout, "no.such.type") == 0);
    REQUIRE(sm::chain::append(layout, sm::blocks::mixerTypeId) == 0); // mixers come with splits

    // A split after the cab, with a delay on path B.
    const auto mixer = sm::chain::insertSplit(layout, 3);
    const auto delay = sm::chain::insert(layout, {3, 1, 0}, "delay.digital");
    REQUIRE(sm::chain::positionOf(layout, delay)->path == 1);
    REQUIRE(sm::chain::findBlock(layout, mixer)->typeId == sm::blocks::mixerTypeId);

    // Move the gate to the end of path A, then the amp after the cab.
    REQUIRE(sm::chain::move(layout, gate, {3, 0, 0})); // positions are given as before the move
    REQUIRE(sm::chain::positionOf(layout, gate)->path == 0);
    REQUIRE(sm::chain::move(layout, amp, {2, -1, 0}));
    REQUIRE(sm::chain::positionOf(layout, amp)->node == 1);
    REQUIRE(sm::chain::positionOf(layout, cab)->node == 0);

    REQUIRE(sm::chain::remove(layout, delay));
    REQUIRE_FALSE(sm::chain::remove(layout, delay));
    REQUIRE(sm::chain::removeSplit(layout, 2)); // path A (the gate) stays in its place
    REQUIRE(types(layout) == std::vector<std::string>{"cab.ir", "amp.us_tweed_bass", "dyn.noise_gate"});
}

TEST_CASE("Moving a block in front of another shifts the rest on, in series and inside a path")
{
    sm::ChainLayout layout;
    const auto gate = sm::chain::append(layout, "dyn.noise_gate");
    const auto drive = sm::chain::append(layout, "drive.green");
    const auto amp = sm::chain::append(layout, "amp.brit_800");
    const auto delay = sm::chain::append(layout, "delay.digital");
    const auto cab = sm::chain::append(layout, "cab.ir");

    // Position 4 to 2 (indices 3 to 1): drive and amp move one place right.
    REQUIRE(sm::chain::move(layout, delay, {1, -1, 0}));
    REQUIRE(types(layout) == std::vector<std::string>{"dyn.noise_gate", "delay.digital", "drive.green", "amp.brit_800", "cab.ir"});
    // And back: before the cab (index 4 as the chain stands).
    REQUIRE(sm::chain::move(layout, delay, {4, -1, 0}));
    REQUIRE(types(layout) == std::vector<std::string>{"dyn.noise_gate", "drive.green", "amp.brit_800", "delay.digital", "cab.ir"});
    // To the very end and the very start.
    REQUIRE(sm::chain::move(layout, gate, {5, -1, 0}));
    REQUIRE(sm::chain::positionOf(layout, gate)->node == 4);
    REQUIRE(sm::chain::move(layout, gate, {0, -1, 0}));
    REQUIRE(sm::chain::positionOf(layout, gate)->node == 0);

    // Inside a split path the same rule holds.
    const auto split = sm::chain::insertSplit(layout, 5);
    (void)split;
    REQUIRE(sm::chain::move(layout, drive, {5, 0, 0}));
    REQUIRE(sm::chain::move(layout, amp, {4, 0, 1}));
    REQUIRE(sm::chain::move(layout, delay, {3, 0, 2}));
    // Path A is now drive, amp, delay; move drive in front of delay (index 2 before the move).
    REQUIRE(sm::chain::move(layout, drive, {2, 0, 2}));
    const auto& pathA = layout.nodes[2].pathA;
    REQUIRE(pathA.size() == 3);
    REQUIRE(pathA[0].slotId == amp);
    REQUIRE(pathA[1].slotId == drive);
    REQUIRE(pathA[2].slotId == delay);
    // To the end of the path.
    REQUIRE(sm::chain::move(layout, amp, {2, 0, 3}));
    REQUIRE(layout.nodes[2].pathA.back().slotId == amp);
    REQUIRE(sm::chain::positionOf(layout, cab)->node == 1);
}

TEST_CASE("Replacing a block swaps its type in place and keeps its slot and switch")
{
    sm::ChainLayout layout;
    const auto gate = sm::chain::append(layout, "dyn.noise_gate");
    const auto amp = sm::chain::append(layout, "amp.us_clean_twin");
    const auto cab = sm::chain::append(layout, "cab.ir");
    const auto* ref = sm::chain::findBlock(layout, amp);
    ref->store->set(0, 9.0f);
    ref->store->enabled = false;

    REQUIRE(sm::chain::replace(layout, amp, "amp.cali_recto_modern"));
    REQUIRE(types(layout) == std::vector<std::string>{"dyn.noise_gate", "amp.cali_recto_modern", "cab.ir"});
    ref = sm::chain::findBlock(layout, amp);
    REQUIRE(ref != nullptr);
    REQUIRE_FALSE(ref->store->enabled.load());
    REQUIRE(ref->store->size() == 7);
    REQUIRE(value(layout, amp, "gain") == 6.0f); // the new model's default, not the old Volume 9
    REQUIRE(sm::chain::nextSlotId(layout) == cab + 1);

    // Inside a split path too.
    sm::chain::insertSplit(layout, 2);
    REQUIRE(sm::chain::move(layout, amp, {2, 1, 0}));
    REQUIRE(sm::chain::replace(layout, amp, "amp.brit_800"));
    REQUIRE(layout.nodes[1].pathB.at(0).typeId == "amp.brit_800");

    // Unknown types, unknown slots and mixers are refused and change nothing.
    REQUIRE_FALSE(sm::chain::replace(layout, amp, "amp.nope"));
    REQUIRE_FALSE(sm::chain::replace(layout, 999, "amp.brit_800"));
    REQUIRE_FALSE(sm::chain::replace(layout, gate, sm::blocks::mixerTypeId));
    REQUIRE_FALSE(sm::chain::replace(layout, layout.nodes[1].mixer.slotId, "amp.brit_800"));
    REQUIRE(types(layout) == std::vector<std::string>{"dyn.noise_gate", "amp.brit_800", "util.mixer", "cab.ir"});
}

TEST_CASE("Presets round-trip through JSON: chain, values, switches, IRs and automation")
{
    sm::Preset preset;
    preset.name = "Test";
    preset.inputGainDb = 3.0f;
    auto& layout = preset.layout;
    const auto amp = sm::chain::append(layout, "amp.us_tweed_bass");
    const auto cab = sm::chain::append(layout, "cab.ir");
    const auto mixer = sm::chain::insertSplit(layout, 2);
    const auto delay = sm::chain::insert(layout, {2, 1, 0}, "delay.digital");

    sm::chain::findBlock(layout, amp)->store->set(0, 7.25f);
    sm::chain::findBlock(layout, delay)->store->enabled = false;
    sm::chain::findBlock(layout, mixer)->store->set(1, -40.0f);
    preset.impulses[cab] = {{1.0f, -0.5f, 0.25f, 1e-7f, -3.0f}, 44100.0, "My IR"};
    preset.automation = {sm::AutomationTarget{amp, "volume"}, std::nullopt,
                         sm::AutomationTarget{delay, std::string(sm::AutomationTarget::enabledId)}};

    const std::string json = sm::toJson(preset);
    std::string error;
    std::vector<std::string> warnings;
    const auto back = sm::fromJson(json, error, &warnings);
    REQUIRE(back.has_value());
    REQUIRE(warnings.empty());
    REQUIRE(back->name == "Test");
    REQUIRE(back->inputGainDb == 3.0f);
    REQUIRE(types(back->layout) == types(layout));
    REQUIRE(value(back->layout, amp, "volume") == 7.25f);
    REQUIRE(value(back->layout, mixer, "pan_a") == -40.0f);
    REQUIRE_FALSE(sm::chain::findBlock(back->layout, delay)->store->enabled.load());
    REQUIRE(back->impulses.at(cab).samples == preset.impulses[cab].samples); // bit-exact
    REQUIRE(back->impulses.at(cab).sampleRate == 44100.0);
    REQUIRE(back->automation == preset.automation);
    REQUIRE(sm::toJson(*back) == json);
}

TEST_CASE("Preset reading tolerates unknown content and rejects foreign or newer files")
{
    std::string error;
    REQUIRE_FALSE(sm::fromJson("not json", error).has_value());
    REQUIRE_FALSE(sm::fromJson(R"({"format":"something-else"})", error).has_value());
    REQUIRE_FALSE(sm::fromJson(R"({"format":"supermodeler-preset","version":99})", error).has_value());
    REQUIRE(error.find("newer") != std::string::npos);

    std::vector<std::string> warnings;
    const auto preset = sm::fromJson(R"({
        "format": "supermodeler-preset", "version": 1,
        "chain": [
            {"slot": 1, "type": "amp.us_tweed_bass", "params": {"volume": 99, "fizz": 1}},
            {"slot": 2, "type": "amp.from_the_future"},
            {"slot": 1, "type": "cab.ir"}
        ],
        "automation": [{"slot": 1, "param": "volume"}, {"slot": 2, "param": "x"}]
    })",
                                     error, &warnings);
    REQUIRE(preset.has_value());
    REQUIRE(types(preset->layout) == std::vector<std::string>{"amp.us_tweed_bass"});
    REQUIRE(value(preset->layout, 1, "volume") == 10.0f); // clamped
    REQUIRE(value(preset->layout, 1, "treble") == 6.0f);  // default
    REQUIRE(warnings.size() == 3);                        // fizz, unknown type, duplicate slot
    REQUIRE(preset->automation.size() == 2);
    REQUIRE(preset->automation[0].has_value());
    REQUIRE_FALSE(preset->automation[1].has_value()); // its block was skipped
}
