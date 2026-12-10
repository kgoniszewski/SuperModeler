// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/Preset.h"

#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace sm
{

/** One preset as the browser lists it. */
struct PresetEntry
{
    std::string name;
    std::string category;   // folder: "Clean", "Crunch"... for user presets the sub-folder, or empty
    bool factory = false;
    std::filesystem::path path; // user presets: the file; factory presets: empty
    std::string json;           // factory presets: the text; user presets: read on load
    std::string ampName;        // first amp in the chain, for the list and the search
    std::vector<std::string> blockNames; // every block in the chain, in order

    /** Stable key for favourites: "factory/<category>/<name>" or "user/<relative path>". */
    std::string key;
};

/**
 * Factory presets (built into the binary) plus the user's preset folder (`*.smpreset`, one level
 * of sub-folders as categories). Message thread only; reads and writes files.
 */
class PresetLibrary
{
public:
    static constexpr std::string_view extension = ".smpreset";

    /** Adds a built-in preset. Text that is not a preset is skipped (returns false). */
    bool addFactory(const std::string& category, const std::string& json);

    /** Sets the user folder (created when a preset is saved) and rescans it. */
    void setUserFolder(const std::filesystem::path& folder);
    const std::filesystem::path& getUserFolder() const noexcept { return userFolder; }

    /** Reads the user folder again (factory presets stay). */
    void rescan();

    /** Factory presets first (in the order added), then user presets sorted by category and name. */
    const std::vector<PresetEntry>& entries() const noexcept { return all; }

    /** Indices of entries whose name, category, amp or block names contain every word of `query`. */
    std::vector<size_t> search(std::string_view query) const;

    /** The preset of an entry, or nullopt with `error` set. */
    std::optional<Preset> load(size_t index, std::string& error) const;

    /**
     * Saves a preset as `<user folder>/<category>/<name>.smpreset` (no category: in the folder itself),
     * replacing a file of that name, then rescans. Returns the new entry's index, or nullopt with
     * `error` set. Names are cleaned of characters that are not allowed in file names.
     */
    std::optional<size_t> save(const Preset& preset, const std::string& name, const std::string& category,
                               std::string& error);

    /** Deletes a user preset file. Factory presets can't be removed. */
    bool remove(size_t index, std::string& error);

    /** Index of the entry with this key, if any (to find the current preset after a rescan). */
    std::optional<size_t> find(std::string_view key) const;

    bool isFavourite(size_t index) const;
    /** Stored in `<user folder>/favourites.json`. */
    void setFavourite(size_t index, bool favourite);

    /** Names a file may not hold are replaced; leading dots and spaces removed; never empty. */
    static std::string safeFileName(std::string_view name);

private:
    void describe(PresetEntry& e, const Preset& preset) const;
    void loadFavourites();
    void saveFavourites() const;

    std::vector<PresetEntry> factoryEntries;
    std::vector<PresetEntry> all;
    std::filesystem::path userFolder;
    std::set<std::string> favourites;
};

} // namespace sm
