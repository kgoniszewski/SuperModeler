// SPDX-License-Identifier: GPL-3.0-only
#include "sm/blocks/Blocks.h"
#include "sm/core/PresetLibrary.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <random>

namespace fs = std::filesystem;

namespace
{
sm::Preset makePreset(const std::string& name, const std::vector<std::string>& types)
{
    sm::Preset p;
    p.name = name;
    uint32_t slot = 1;
    for (const auto& t : types)
    {
        const auto info = sm::blocks::createBlock(t)->getInfo();
        p.layout.nodes.push_back(
            sm::ChainNode::single({slot++, t, std::make_shared<sm::ParameterStore>(info.parameters)}));
    }
    return p;
}

struct TempFolder
{
    fs::path path;
    TempFolder()
    {
        std::random_device rd;
        path = fs::temp_directory_path() / ("sm_presets_" + std::to_string(rd()));
        fs::create_directories(path);
    }
    ~TempFolder()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};
} // namespace

TEST_CASE("Preset library lists factory and user presets, searches and saves")
{
    sm::PresetLibrary lib;
    REQUIRE(lib.addFactory("Crunch", sm::toJson(makePreset("Brit Rhythm", {"dyn.noise_gate", "amp.brit_800", "cab.ir"}))));
    REQUIRE(lib.addFactory("Clean", sm::toJson(makePreset("Twin Sparkle", {"amp.us_clean_twin", "reverb.spring"}))));
    REQUIRE_FALSE(lib.addFactory("Clean", "not a preset"));
    REQUIRE(lib.entries().size() == 2);
    REQUIRE(lib.entries()[0].ampName == "Brit 800");
    REQUIRE(lib.entries()[1].blockNames == std::vector<std::string>{"US Clean Twin", "Spring Reverb"});

    TempFolder tmp;
    {
        std::ofstream(tmp.path / "Loose.smpreset") << sm::toJson(makePreset("x", {"amp.us_tweed_bass"}));
        fs::create_directories(tmp.path / "Leads" / "Deeper");
        std::ofstream(tmp.path / "Leads" / "Solo.smpreset") << sm::toJson(makePreset("x", {"amp.cali_recto_modern"}));
        std::ofstream(tmp.path / "Leads" / "Deeper" / "Hidden.smpreset") << sm::toJson(makePreset("x", {}));
        std::ofstream(tmp.path / "Leads" / "broken.smpreset") << "{";
        std::ofstream(tmp.path / "notes.txt") << "hello";
    }
    lib.setUserFolder(tmp.path);
    REQUIRE(lib.entries().size() == 4); // 2 factory + Loose + Leads/Solo
    REQUIRE(lib.entries()[2].name == "Loose");
    REQUIRE(lib.entries()[3].category == "Leads");
    REQUIRE(lib.entries()[3].key == "user/Leads/Solo.smpreset");

    REQUIRE(lib.search("recto").size() == 1);
    REQUIRE(lib.search("spring twin").size() == 1);
    REQUIRE(lib.search("").size() == 4);
    REQUIRE(lib.search("nothing-like-this").empty());

    std::string error;
    const auto loaded = lib.load(3, error);
    REQUIRE(loaded);
    REQUIRE(loaded->name == "Solo");

    // Save into a new category; unsafe characters are replaced.
    const auto saved = lib.save(*loaded, "My: Lead?", "Leads", error);
    REQUIRE(saved);
    REQUIRE(lib.entries()[*saved].name == "My_ Lead_");
    REQUIRE(fs::exists(tmp.path / "Leads" / "My_ Lead_.smpreset"));

    // Favourites survive a new library on the same folder.
    lib.setFavourite(0, true);
    lib.setFavourite(*saved, true);
    sm::PresetLibrary again;
    REQUIRE(again.addFactory("Crunch", lib.entries()[0].json));
    again.setUserFolder(tmp.path);
    REQUIRE(again.isFavourite(0));
    REQUIRE(again.isFavourite(*again.find("user/Leads/My_ Lead_.smpreset")));

    REQUIRE_FALSE(lib.remove(0, error)); // factory
    const auto mine = *lib.find("user/Leads/My_ Lead_.smpreset");
    REQUIRE(lib.remove(mine, error));
    REQUIRE_FALSE(lib.find("user/Leads/My_ Lead_.smpreset"));

    REQUIRE(sm::PresetLibrary::safeFileName("..") == "Untitled");
    REQUIRE(sm::PresetLibrary::safeFileName(" .hidden") == "hidden");
}
