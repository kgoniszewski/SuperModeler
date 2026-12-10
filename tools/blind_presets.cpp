// SPDX-License-Identifier: GPL-3.0-only
// sm_blind_presets: writes the preset set for the M3 blind listening test.
//
//   sm_blind_presets <out-dir> [--seed N]
//
// Writes "Test 01.smpreset" ... in a shuffled order, and key.csv (code -> sound) for the person
// running the test only. Every preset is levelled to the same loudness on a synthetic guitar, so
// louder never means better. Two sounds appear twice under different codes to measure how
// consistent each listener is.
#include "sm/blocks/Blocks.h"
#include "sm/core/Engine.h"
#include "sm/core/Preset.h"

#include "PresetTools.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace
{
using sm::tools::BlockSetting;

struct Sound
{
    std::string name;  // for the key only
    std::string style; // what a listener should play: clean, crunch, high gain
    std::vector<BlockSetting> chain;
};

std::vector<Sound> sounds()
{
    const BlockSetting gate{"dyn.noise_gate", {{"threshold", -70.0f}}};
    const BlockSetting tightGate{"dyn.noise_gate", {{"threshold", -55.0f}}};
    const BlockSetting cab{"cab.ir", {}};
    return {
        {"US Clean Twin, clean, bright, spring", "clean",
         {gate, {"amp.us_clean_twin", {{"volume", 3.0f}, {"bright", 1.0f}}}, cab,
          {"reverb.spring", {{"mix", 22.0f}}}}},
        {"US Clean Twin, edge of break-up", "clean/crunch",
         {gate, {"amp.us_clean_twin", {{"volume", 6.5f}, {"treble", 6.0f}}}, cab}},
        {"US Tweed Bass, crunch", "crunch",
         {gate, {"amp.us_tweed_bass", {{"volume", 6.0f}}}, cab}},
        {"US Tweed Bass, full up", "crunch/drive",
         {gate, {"amp.us_tweed_bass", {{"volume", 9.5f}, {"treble", 6.0f}, {"bass", 4.0f}}}, cab}},
        {"Brit Top Boost, chime", "clean/crunch",
         {gate, {"amp.brit_top_boost", {{"volume", 4.0f}, {"treble", 6.0f}, {"cut", 3.0f}}}, cab}},
        {"Brit Top Boost, cranked", "crunch/drive",
         {gate, {"amp.brit_top_boost", {{"volume", 8.5f}, {"cut", 5.0f}}}, cab}},
        {"Brit 800, crunch", "crunch",
         {gate, {"amp.brit_800", {{"gain", 5.0f}, {"master", 5.0f}}}, cab}},
        {"Brit 800 + Green Drive, lead", "drive/lead",
         {gate, {"drive.green", {{"drive", 2.0f}, {"tone", 6.0f}, {"level", 8.0f}}},
          {"amp.brit_800", {{"gain", 8.0f}, {"master", 5.0f}}}, cab}},
        {"Cali Recto Modern, high gain", "high gain",
         {tightGate, {"amp.cali_recto_modern", {{"gain", 7.0f}, {"middle", 4.0f}}}, cab}},
        {"Cali Recto Modern, tube rectifier, rhythm", "high gain",
         {tightGate, {"amp.cali_recto_modern", {{"gain", 5.5f}, {"tube_rectifier", 1.0f}}}, cab}},
        {"US Clean Twin + compressor, chorus, hall", "clean",
         {gate, {"dyn.compressor", {{"threshold", -28.0f}, {"ratio", 4.0f}, {"level", 9.0f}}},
          {"amp.us_clean_twin", {{"volume", 3.5f}}}, cab, {"mod.chorus", {{"mix", 40.0f}}},
          {"reverb.hall", {{"mix", 25.0f}, {"decay", 3.0f}}}}},
        {"Brit 800, lead with delay and hall", "drive/lead",
         {gate, {"amp.brit_800", {{"gain", 7.0f}, {"master", 5.0f}}}, cab,
          {"eq.parametric", {{"mid1_freq", 800.0f}, {"mid1_gain", 2.0f}}},
          {"delay.digital", {{"time", 380.0f}, {"mix", 20.0f}}}, {"reverb.hall", {{"mix", 18.0f}}}}},
    };
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: sm_blind_presets <out-dir> [--seed N]\n");
        return 1;
    }
    const std::filesystem::path dir = argv[1];
    unsigned seed = 2026;
    for (int i = 2; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--seed")
            seed = static_cast<unsigned>(std::atoi(argv[++i]));
    constexpr float targetDb = -20.0f;

    try
    {
        std::filesystem::create_directories(dir);
        const auto all = sounds();
        // Every sound once, plus two repeats (a clean and a high-gain one) for consistency.
        std::vector<size_t> order(all.size());
        for (size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        order.push_back(0);
        order.push_back(8);
        // Shuffle until a repeat is at least 6 places from its twin and no amp plays twice in a row,
        // so neither is easy to spot.
        auto ampOf = [&](size_t i) {
            auto name = all[i].name.substr(0, all[i].name.find_first_of(",+"));
            while (!name.empty() && name.back() == ' ')
                name.pop_back();
            return name;
        };
        auto acceptable = [&] {
            for (size_t i = 0; i + 1 < order.size(); ++i)
                if (ampOf(order[i]) == ampOf(order[i + 1]))
                    return false;
            for (size_t repeat : {size_t{0}, size_t{8}})
            {
                std::vector<size_t> at;
                for (size_t i = 0; i < order.size(); ++i)
                    if (order[i] == repeat)
                        at.push_back(i);
                if (at[1] - at[0] < 6)
                    return false;
            }
            return true;
        };
        std::mt19937 rng(seed);
        do
            std::shuffle(order.begin(), order.end(), rng);
        while (!acceptable());

        const auto input = sm::tools::guitar(48000.0, 12.0);
        std::ofstream key(dir / "key.csv");
        key << "code,sound,style,output_gain_db,repeat\n";
        std::vector<int> seen(all.size(), 0);
        for (size_t n = 0; n < order.size(); ++n)
        {
            char code[32];
            std::snprintf(code, sizeof code, "Test %02d", static_cast<int>(n + 1));
            const auto& sound = all[order[n]];
            auto preset = sm::tools::makePreset(sound.chain, code);
            sm::tools::level(preset, input, targetDb);
            std::ofstream(dir / (std::string(code) + ".smpreset")) << sm::toJson(preset);
            key << code << ",\"" << sound.name << "\"," << sound.style << ',' << preset.outputGainDb << ','
                << (seen[order[n]]++ > 0 ? "yes" : "no") << '\n';
            std::printf("%s  %-48s output %+5.1f dB\n", code, sound.name.c_str(), preset.outputGainDb);
        }
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
