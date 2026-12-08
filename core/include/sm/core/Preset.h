// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/Chain.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sm
{

/** A user IR as stored in a preset: the samples themselves, so the preset works anywhere. */
struct StoredImpulse
{
    std::vector<float> samples;
    double sampleRate = 48000.0;
    std::string name;
};

/** One host-automatable control mapped onto a block parameter ("enabled" = the on/off switch). */
struct AutomationTarget
{
    uint32_t slotId = 0;
    std::string parameterId;

    static constexpr std::string_view enabledId = "enabled";
    bool operator==(const AutomationTarget&) const = default;
};

/**
 * Everything that makes a sound: the chain, its values, user IRs and the automation map. The same
 * JSON format is used for presets, the plug-in state and the standalone app.
 */
struct Preset
{
    static constexpr int currentVersion = 1;

    std::string name;
    float inputGainDb = 0.0f;
    float outputGainDb = -6.0f;
    ChainLayout layout;
    std::map<uint32_t, StoredImpulse> impulses;          // by cab slot id
    std::vector<std::optional<AutomationTarget>> automation; // index = host control number
};

/** JSON text of a preset. */
std::string toJson(const Preset& preset);

/**
 * Reads a preset. Unknown block types and parameters are skipped and listed in `warnings`;
 * missing parameters keep their defaults. Returns nullopt (and sets `error`) only for text that
 * is not a SuperModeler preset or comes from a newer format version.
 */
std::optional<Preset> fromJson(std::string_view json, std::string& error, std::vector<std::string>* warnings = nullptr);

} // namespace sm
