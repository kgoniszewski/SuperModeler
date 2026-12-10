// SPDX-License-Identifier: GPL-3.0-only
// Shared by the preset tools: building a preset from block settings and levelling it.
#pragma once

#include "sm/blocks/Blocks.h"
#include "sm/core/Engine.h"
#include "sm/core/Preset.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace sm::tools
{
struct BlockSetting
{
    std::string typeId;
    std::vector<std::pair<std::string, float>> values; // parameter id -> plain value
};

/** Plucked notes (Karplus-Strong), about -10 dBFS peak, like a hot DI. Same as sm_bench. */
inline std::vector<float> guitar(double rate, double seconds)
{
    std::vector<float> out(static_cast<size_t>(rate * seconds), 0.0f);
    std::mt19937 rng(1);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    const double notes[] = {82.4, 110.0, 146.8, 196.0, 246.9, 329.6};
    const auto noteLength = static_cast<size_t>(rate * 0.5);
    for (size_t start = 0, n = 0; start < out.size(); start += noteLength, ++n)
    {
        const auto period = static_cast<size_t>(rate / notes[n % 6]);
        std::vector<float> line(period);
        for (auto& v : line)
            v = noise(rng);
        for (size_t i = 0; i < noteLength && start + i < out.size(); ++i)
        {
            const size_t k = i % period;
            const float next = line[(k + 1) % period];
            out[start + i] += 0.3f * line[k];
            line[k] = 0.996f * 0.5f * (line[k] + next);
        }
    }
    return out;
}

/** A preset of single blocks in series, every parameter at its default unless set. */
inline sm::Preset makePreset(const std::vector<BlockSetting>& chain, const std::string& name)
{
    sm::Preset preset;
    preset.name = name;
    preset.inputGainDb = 0.0f;
    uint32_t slot = 1;
    for (const auto& b : chain)
    {
        const auto block = sm::blocks::createBlock(b.typeId);
        if (block == nullptr)
            throw std::runtime_error("unknown block " + b.typeId);
        const auto& info = block->getInfo();
        auto store = std::make_shared<sm::ParameterStore>(info.parameters);
        for (size_t i = 0; i < info.parameters.size(); ++i)
            store->set(i, info.parameters[i].defaultValue);
        for (const auto& [id, value] : b.values)
        {
            const int index = info.indexOf(id);
            if (index < 0)
                throw std::runtime_error(b.typeId + " has no parameter " + id);
            store->set(static_cast<size_t>(index), info.parameters[static_cast<size_t>(index)].clamp(value));
        }
        preset.layout.nodes.push_back(sm::ChainNode::single({slot++, b.typeId, store}));
    }
    return preset;
}

/** RMS in dBFS of the chain's output on the synthetic guitar, with no output gain. */
inline double loudnessDb(const sm::Preset& preset, const std::vector<float>& input)
{
    constexpr int block = 256;
    sm::Engine engine;
    engine.setLayout(preset.layout);
    engine.prepare({48000.0, block, 2});
    engine.setOutputGainDb(0.0f);
    std::vector<float> l(input), r(input.size(), 0.0f);
    double energy = 0.0;
    size_t count = 0;
    for (size_t pos = 0; pos + block <= l.size(); pos += block)
    {
        float* ch[] = {l.data() + pos, r.data() + pos};
        engine.process({ch, 2, block});
        if (pos >= input.size() / 4) // skip the start-up
            for (size_t i = pos; i < pos + block; ++i)
            {
                energy += 0.5 * (static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i]);
                ++count;
            }
    }
    return 10.0 * std::log10(energy / static_cast<double>(count) + 1e-30);
}

/** Sets the preset's output gain so the synthetic guitar comes out at `targetDb` RMS. */
inline void level(sm::Preset& preset, const std::vector<float>& input, float targetDb)
{
    const float gain = std::clamp(targetDb - static_cast<float>(loudnessDb(preset, input)), sm::Engine::minGainDb,
                                  sm::Engine::maxGainDb);
    preset.outputGainDb = std::round(gain * 10.0f) / 10.0f;
}
} // namespace sm::tools
