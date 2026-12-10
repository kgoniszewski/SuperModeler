// SPDX-License-Identifier: GPL-3.0-only
// sm_factory_presets: writes the factory presets that ship inside the plug-in.
//
//   sm_factory_presets <out-dir>
//
// Writes <out-dir>/<Category>/<Name>.smpreset and <out-dir>/index.txt, the presets in browser order
// ("Category/Name.smpreset" per line). Every preset is levelled to the same loudness on a synthetic
// guitar, so stepping through them never jumps in volume. Names must be unique across categories:
// the plug-in finds the embedded files by file name.
#include "sm/core/Preset.h"

#include "PresetTools.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace
{
using sm::tools::BlockSetting;

struct Factory
{
    std::string category;
    std::string name;
    std::vector<BlockSetting> chain;
};

std::vector<Factory> presets()
{
    const BlockSetting gate{"dyn.noise_gate", {{"threshold", -70.0f}}};
    const BlockSetting tightGate{"dyn.noise_gate", {{"threshold", -55.0f}}};
    const BlockSetting cab{"cab.ir", {}};
    const BlockSetting squash{"dyn.compressor", {{"threshold", -28.0f}, {"ratio", 4.0f}, {"level", 9.0f}}};
    return {
        // Clean
        {"Clean", "Twin Sparkle",
         {gate, {"amp.us_clean_twin", {{"volume", 3.0f}, {"treble", 6.5f}, {"bright", 1.0f}}}, cab,
          {"reverb.spring", {{"mix", 20.0f}}}}},
        {"Clean", "Compressed Chorus",
         {gate, squash, {"amp.us_clean_twin", {{"volume", 3.5f}}}, cab, {"mod.chorus", {{"mix", 40.0f}}},
          {"reverb.hall", {{"mix", 22.0f}}}}},
        {"Clean", "Tweed Clean",
         {gate, {"amp.us_tweed_bass", {{"volume", 2.5f}}}, cab, {"reverb.spring", {{"mix", 15.0f}}}}},
        {"Clean", "Chime",
         {gate, {"amp.brit_top_boost", {{"volume", 3.0f}, {"treble", 6.5f}, {"cut", 3.0f}}}, cab,
          {"reverb.hall", {{"mix", 15.0f}}}}},
        // Crunch
        {"Crunch", "Tweed Breakup", {gate, {"amp.us_tweed_bass", {{"volume", 6.0f}}}, cab}},
        {"Crunch", "Edge of Twin", {gate, {"amp.us_clean_twin", {{"volume", 6.5f}, {"treble", 6.0f}}}, cab}},
        {"Crunch", "Top Boost Crunch",
         {gate, {"amp.brit_top_boost", {{"volume", 6.5f}, {"cut", 4.0f}}}, cab}},
        {"Crunch", "Brit Rhythm", {gate, {"amp.brit_800", {{"gain", 4.5f}, {"master", 5.0f}}}, cab}},
        // Drive
        {"Drive", "Tweed Full Up",
         {gate, {"amp.us_tweed_bass", {{"volume", 9.5f}, {"treble", 6.0f}, {"bass", 4.0f}}}, cab}},
        {"Drive", "Cranked Top Boost", {gate, {"amp.brit_top_boost", {{"volume", 8.5f}, {"cut", 5.0f}}}, cab}},
        {"Drive", "Brit Lead",
         {gate, {"drive.green", {{"drive", 2.0f}, {"tone", 6.0f}, {"level", 8.0f}}},
          {"amp.brit_800", {{"gain", 8.0f}, {"master", 5.0f}}}, cab,
          {"delay.digital", {{"time", 380.0f}, {"mix", 18.0f}}}, {"reverb.hall", {{"mix", 15.0f}}}}},
        {"Drive", "Green Twin",
         {gate, {"drive.green", {{"drive", 6.0f}, {"level", 6.0f}}}, {"amp.us_clean_twin", {{"volume", 5.0f}}},
          cab}},
        // High Gain
        {"High Gain", "Modern Rhythm",
         {tightGate, {"amp.cali_recto_modern", {{"gain", 7.0f}, {"middle", 4.0f}}}, cab}},
        {"High Gain", "Tube Rectifier Chug",
         {tightGate, {"amp.cali_recto_modern", {{"gain", 5.5f}, {"tube_rectifier", 1.0f}}}, cab}},
        {"High Gain", "Recto Lead",
         {gate, {"drive.green", {{"drive", 1.0f}, {"tone", 6.0f}, {"level", 8.0f}}},
          {"amp.cali_recto_modern", {{"gain", 7.5f}}}, cab,
          {"eq.parametric", {{"mid1_freq", 800.0f}, {"mid1_gain", 2.0f}}},
          {"delay.digital", {{"time", 420.0f}, {"mix", 20.0f}}}, {"reverb.hall", {{"mix", 18.0f}}}}},
        // Ambient
        {"Ambient", "Hall of Twins",
         {gate, squash, {"amp.us_clean_twin", {{"volume", 3.0f}}}, cab,
          {"mod.chorus", {{"mix", 35.0f}, {"depth", 60.0f}}},
          {"delay.digital", {{"time", 450.0f}, {"feedback", 45.0f}, {"mix", 30.0f}}},
          {"reverb.hall", {{"decay", 6.0f}, {"mix", 40.0f}}}}},
        {"Ambient", "Spring Swamp",
         {gate, {"amp.us_tweed_bass", {{"volume", 4.0f}}}, cab,
          {"reverb.spring", {{"dwell", 7.0f}, {"decay", 4.0f}, {"mix", 45.0f}}},
          {"delay.digital", {{"time", 300.0f}, {"feedback", 20.0f}, {"mix", 15.0f}}}}},
    };
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: sm_factory_presets <out-dir>\n");
        return 1;
    }
    const std::filesystem::path dir = argv[1];
    constexpr float targetDb = -18.0f;
    try
    {
        const auto input = sm::tools::guitar(48000.0, 12.0);
        std::set<std::string> names;
        std::filesystem::create_directories(dir);
        std::ofstream index(dir / "index.txt");
        for (const auto& p : presets())
        {
            if (!names.insert(p.name).second)
                throw std::runtime_error("duplicate preset name " + p.name);
            auto preset = sm::tools::makePreset(p.chain, p.name);
            sm::tools::level(preset, input, targetDb);
            std::filesystem::create_directories(dir / p.category);
            const auto file = p.name + ".smpreset";
            std::ofstream(dir / p.category / file) << sm::toJson(preset);
            index << p.category << '/' << file << '\n';
            std::printf("%-10s %-22s output %+5.1f dB\n", p.category.c_str(), p.name.c_str(), preset.outputGainDb);
        }
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
