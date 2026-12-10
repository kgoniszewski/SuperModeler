// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/PresetLibrary.h"

#include "sm/blocks/Blocks.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <system_error>

namespace sm
{

namespace fs = std::filesystem;

namespace
{
std::string lower(std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::optional<std::string> readFile(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

constexpr const char* favouritesFile = "favourites.json";
} // namespace

std::string PresetLibrary::safeFileName(std::string_view name)
{
    std::string out;
    for (const char c : name)
    {
        const auto u = static_cast<unsigned char>(c);
        out += (u < 32 || std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos) ? '_' : c;
    }
    const auto first = out.find_first_not_of(". ");
    out = first == std::string::npos ? std::string() : out.substr(first);
    while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
        out.pop_back();
    if (out.size() > 120)
        out.resize(120);
    return out.empty() ? "Untitled" : out;
}

void PresetLibrary::describe(PresetEntry& e, const Preset& preset) const
{
    auto add = [&](const ChainBlockRef& ref) {
        const auto block = blocks::createBlock(ref.typeId);
        if (block == nullptr)
            return;
        const auto& info = block->getInfo();
        e.blockNames.push_back(info.name);
        if (e.ampName.empty() && info.category == BlockCategory::Amp)
            e.ampName = info.name;
    };
    for (const auto& node : preset.layout.nodes)
    {
        if (node.kind == ChainNode::Kind::Block)
            add(node.block);
        else
        {
            for (const auto& r : node.pathA)
                add(r);
            for (const auto& r : node.pathB)
                add(r);
        }
    }
}

bool PresetLibrary::addFactory(const std::string& category, const std::string& json)
{
    std::string error;
    const auto preset = fromJson(json, error);
    if (!preset)
        return false;
    PresetEntry e;
    e.name = preset->name.empty() ? "Untitled" : preset->name;
    e.category = category;
    e.factory = true;
    e.json = json;
    e.key = "factory/" + category + "/" + e.name;
    describe(e, *preset);
    factoryEntries.push_back(std::move(e));
    rescan();
    return true;
}

void PresetLibrary::setUserFolder(const fs::path& folder)
{
    userFolder = folder;
    loadFavourites();
    rescan();
}

void PresetLibrary::rescan()
{
    all = factoryEntries;
    if (userFolder.empty())
        return;

    std::vector<PresetEntry> user;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(userFolder, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec))
    {
        if (it->is_directory(ec))
        {
            if (it.depth() >= 1) // categories are one level deep
                it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || it->path().extension() != extension)
            continue;
        const auto text = readFile(it->path());
        if (!text)
            continue;
        std::string error;
        const auto preset = fromJson(*text, error);
        if (!preset)
            continue;
        PresetEntry e;
        e.name = it->path().stem().string();
        e.category = it.depth() == 1 ? it->path().parent_path().filename().string() : std::string();
        e.path = it->path();
        e.key = "user/" + fs::relative(it->path(), userFolder, ec).generic_string();
        describe(e, *preset);
        user.push_back(std::move(e));
    }
    std::sort(user.begin(), user.end(), [](const PresetEntry& a, const PresetEntry& b) {
        const auto ca = lower(a.category), cb = lower(b.category);
        return ca != cb ? ca < cb : lower(a.name) < lower(b.name);
    });
    all.insert(all.end(), std::make_move_iterator(user.begin()), std::make_move_iterator(user.end()));
}

std::vector<size_t> PresetLibrary::search(std::string_view query) const
{
    std::vector<std::string> words;
    std::istringstream in{lower(query)};
    for (std::string w; in >> w;)
        words.push_back(w);

    std::vector<size_t> out;
    for (size_t i = 0; i < all.size(); ++i)
    {
        const auto& e = all[i];
        std::string hay = lower(e.name + " " + e.category + " " + e.ampName);
        for (const auto& b : e.blockNames)
            hay += " " + lower(b);
        if (std::all_of(words.begin(), words.end(), [&](const std::string& w) { return hay.find(w) != std::string::npos; }))
            out.push_back(i);
    }
    return out;
}

std::optional<Preset> PresetLibrary::load(size_t index, std::string& error) const
{
    if (index >= all.size())
    {
        error = "no such preset";
        return std::nullopt;
    }
    const auto& e = all[index];
    std::string text = e.json;
    if (!e.factory)
    {
        const auto file = readFile(e.path);
        if (!file)
        {
            error = "can't read " + e.path.string();
            return std::nullopt;
        }
        text = *file;
    }
    auto preset = fromJson(text, error);
    if (preset)
        preset->name = e.name;
    return preset;
}

std::optional<size_t> PresetLibrary::save(const Preset& preset, const std::string& name, const std::string& category,
                                          std::string& error)
{
    if (userFolder.empty())
    {
        error = "no user preset folder";
        return std::nullopt;
    }
    const auto fileName = safeFileName(name);
    const fs::path folder = category.empty() ? userFolder : userFolder / safeFileName(category);
    std::error_code ec;
    fs::create_directories(folder, ec);
    if (ec)
    {
        error = "can't create " + folder.string() + ": " + ec.message();
        return std::nullopt;
    }
    const fs::path path = folder / (fileName + std::string(extension));
    Preset copy = preset;
    copy.name = fileName;
    {
        std::ofstream out(path, std::ios::binary | std::ios::trunc);
        out << toJson(copy);
        if (!out)
        {
            error = "can't write " + path.string();
            return std::nullopt;
        }
    }
    rescan();
    return find("user/" + fs::relative(path, userFolder, ec).generic_string());
}

bool PresetLibrary::remove(size_t index, std::string& error)
{
    if (index >= all.size() || all[index].factory)
    {
        error = "factory presets can't be deleted";
        return false;
    }
    std::error_code ec;
    if (!fs::remove(all[index].path, ec))
    {
        error = "can't delete " + all[index].path.string();
        return false;
    }
    favourites.erase(all[index].key);
    saveFavourites();
    rescan();
    return true;
}

std::optional<size_t> PresetLibrary::find(std::string_view key) const
{
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].key == key)
            return i;
    return std::nullopt;
}

bool PresetLibrary::isFavourite(size_t index) const
{
    return index < all.size() && favourites.count(all[index].key) > 0;
}

void PresetLibrary::setFavourite(size_t index, bool favourite)
{
    if (index >= all.size())
        return;
    if (favourite)
        favourites.insert(all[index].key);
    else
        favourites.erase(all[index].key);
    saveFavourites();
}

void PresetLibrary::loadFavourites()
{
    favourites.clear();
    if (const auto text = readFile(userFolder / favouritesFile))
    {
        const auto j = nlohmann::json::parse(*text, nullptr, false);
        if (j.is_array())
            for (const auto& k : j)
                if (k.is_string())
                    favourites.insert(k.get<std::string>());
    }
}

void PresetLibrary::saveFavourites() const
{
    if (userFolder.empty())
        return;
    std::error_code ec;
    fs::create_directories(userFolder, ec);
    std::ofstream(userFolder / favouritesFile) << nlohmann::json(favourites).dump(1);
}

} // namespace sm
