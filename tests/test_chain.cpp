// SPDX-License-Identifier: GPL-3.0-only
#include "sm/blocks/Blocks.h"
#include "sm/core/Engine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <memory>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace
{
sm::ChainBlockRef make(uint32_t slot, std::string_view type)
{
    const auto block = sm::blocks::createBlock(type);
    return {slot, std::string(type), std::make_shared<sm::ParameterStore>(block->getInfo().parameters)};
}

void set(const sm::ChainBlockRef& r, const char* param, float value)
{
    const auto info = sm::blocks::createBlock(r.typeId)->getInfo();
    r.store->set(static_cast<size_t>(info.indexOf(param)), value);
}

/** Runs `samples` of the signal through the engine in blocks of `block`; returns the left output. */
std::vector<float> run(sm::Engine& engine, const std::vector<float>& input, int block, std::vector<float>* rightOut = nullptr)
{
    std::vector<float> left(input), right(input.size(), 0.0f);
    for (size_t pos = 0; pos < input.size(); pos += static_cast<size_t>(block))
    {
        const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), input.size() - pos));
        float* ch[] = {left.data() + pos, right.data() + pos};
        engine.process({ch, 2, n});
    }
    if (rightOut)
        *rightOut = right;
    return left;
}

float maxStep(const std::vector<float>& x)
{
    float m = 0.0f;
    for (size_t i = 1; i < x.size(); ++i)
        m = std::max(m, std::abs(x[i] - x[i - 1]));
    return m;
}
} // namespace

TEST_CASE("Chain latency adds up in series and takes the longer path of a split")
{
    sm::ChainLayout layout;
    layout.nodes.push_back(sm::ChainNode::single(make(1, "amp.us_tweed_bass")));
    layout.nodes.push_back(sm::ChainNode::split({make(2, "amp.us_tweed_bass")}, {make(3, "util.volume")},
                                                make(4, sm::blocks::mixerTypeId)));
    const auto chain = sm::ChainProcessor::build(layout, {48000.0, 128, 2});
    REQUIRE(chain->getLatencySamples() == 47 + 47);
    REQUIRE(chain->findBlock(2) != nullptr);
    REQUIRE(chain->findBlock(4) == nullptr); // the mixer is not a slot block
    REQUIRE(chain->findBlock(99) == nullptr);
}

TEST_CASE("Split paths are latency-aligned before mixing")
{
    // A: the amp (47 samples late), muted at the mixer. B: nothing. The output is B, delayed 47.
    auto mixer = make(3, sm::blocks::mixerTypeId);
    set(mixer, "level_a", -60.0f);
    sm::ChainLayout layout;
    layout.nodes.push_back(sm::ChainNode::split({make(1, "amp.us_tweed_bass")}, {}, mixer));

    sm::Engine engine;
    engine.setLayout(layout);
    engine.prepare({48000.0, 64, 2});
    REQUIRE(engine.getLatencySamples() == 47);

    std::vector<float> input(512, 0.0f);
    input[10] = 1.0f;
    const auto out = run(engine, input, 64);
    REQUIRE_THAT(out[57], WithinAbs(1.0, 0.01)); // B's impulse, plus a trace of A
    REQUIRE(std::abs(out[10]) < 0.01f);
}

TEST_CASE("Switching a block off and on fades without clicks and keeps latency")
{
    auto volume = make(1, "util.volume");
    set(volume, "gain", -20.0f);
    sm::ChainLayout layout;
    layout.nodes.push_back(sm::ChainNode::single(volume));

    sm::Engine engine;
    engine.setLayout(layout);
    engine.prepare({48000.0, 128, 2});

    const std::vector<float> ones(4800, 0.5f);
    auto out = run(engine, ones, 128);
    REQUIRE_THAT(out.back(), WithinAbs(0.05, 1e-4));

    volume.store->enabled = false; // 10 ms fade to the dry signal
    out = run(engine, ones, 128);
    REQUIRE(maxStep(out) < 0.002f);
    REQUIRE(out.back() == 0.5f); // fully off: exactly the dry signal

    volume.store->enabled = true;
    out = run(engine, ones, 128);
    REQUIRE(maxStep(out) < 0.002f);
    REQUIRE_THAT(out.back(), WithinAbs(0.05, 1e-4));
}

TEST_CASE("A new layout crossfades in while audio plays")
{
    sm::Engine engine;
    engine.prepare({48000.0, 128, 2});
    const std::vector<float> ones(4800, 0.5f);
    run(engine, ones, 128);

    auto volume = make(1, "util.volume");
    set(volume, "gain", -20.0f);
    sm::ChainLayout layout;
    layout.nodes.push_back(sm::ChainNode::single(volume));
    engine.setLayout(layout);

    const auto out = run(engine, ones, 128);
    REQUIRE(maxStep(out) < 0.002f); // 30 ms fade from 0.5 to 0.05
    REQUIRE_THAT(out.back(), WithinAbs(0.05, 1e-4));

    // Parameter changes reach the playing block without a rebuild.
    set(volume, "gain", 0.0f);
    const auto later = run(engine, ones, 128);
    REQUIRE_THAT(later.back(), WithinAbs(0.5, 1e-4));

    // Many quick layout changes: the engine keeps up and frees what it no longer uses.
    for (int i = 0; i < 20; ++i)
    {
        engine.setLayout(i % 2 ? layout : sm::ChainLayout{});
        run(engine, std::vector<float>(256, 0.5f), 128);
    }
    engine.collectGarbage();
    SUCCEED();
}

TEST_CASE("A mono amp chain becomes stereo at a stereo block and a loaded IR survives a rebuild")
{
    auto delay = make(3, "delay.digital");
    sm::ChainLayout layout;
    layout.nodes.push_back(sm::ChainNode::single(make(1, "amp.us_tweed_bass")));
    layout.nodes.push_back(sm::ChainNode::single(make(2, "cab.ir")));
    layout.nodes.push_back(sm::ChainNode::single(delay));

    sm::Engine engine;
    engine.setLayout(layout);
    engine.prepare({48000.0, 128, 2});

    std::vector<float> input(9600);
    for (size_t i = 0; i < input.size(); ++i)
        input[i] = 0.1f * std::sin(0.03f * static_cast<float>(i));
    std::vector<float> right;
    const auto left = run(engine, input, 128, &right);
    REQUIRE(left == right); // mono source: both sides equal

    auto* cab = dynamic_cast<sm::blocks::CabBlock*>(engine.findBlock(2));
    REQUIRE(cab != nullptr);
    std::vector<float> ir(64, 0.0f);
    ir[0] = 1.0f;
    cab->getCabinet().loadUserImpulse(ir, 48000.0, "Test IR");

    set(delay, "mix", 50.0f);
    engine.setLayout(layout); // rebuild: the new cab copies the user IR
    auto* rebuilt = dynamic_cast<sm::blocks::CabBlock*>(engine.findBlock(2));
    REQUIRE(rebuilt != cab);
    REQUIRE(rebuilt->getCabinet().getImpulseName() == "Test IR");
}
