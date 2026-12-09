// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/Preset.h"

#include "sm/blocks/Blocks.h"
#include "sm/core/ChainEdit.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstring>

namespace sm
{

using nlohmann::json;

namespace
{
constexpr const char* formatName = "supermodeler-preset";

// ---- base64 for IR samples (little-endian float32) -------------------------------------------

constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string encodeFloats(const std::vector<float>& samples)
{
    std::vector<unsigned char> bytes(samples.size() * 4);
    for (size_t i = 0; i < samples.size(); ++i)
    {
        uint32_t bits = 0;
        std::memcpy(&bits, &samples[i], 4);
        for (int b = 0; b < 4; ++b)
            bytes[i * 4 + static_cast<size_t>(b)] = static_cast<unsigned char>(bits >> (8 * b));
    }

    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (size_t i = 0; i < bytes.size(); i += 3)
    {
        const uint32_t n = static_cast<uint32_t>(bytes[i]) << 16
                           | (i + 1 < bytes.size() ? static_cast<uint32_t>(bytes[i + 1]) << 8 : 0u)
                           | (i + 2 < bytes.size() ? static_cast<uint32_t>(bytes[i + 2]) : 0u);
        out += alphabet[(n >> 18) & 63];
        out += alphabet[(n >> 12) & 63];
        out += i + 1 < bytes.size() ? alphabet[(n >> 6) & 63] : '=';
        out += i + 2 < bytes.size() ? alphabet[n & 63] : '=';
    }
    return out;
}

std::optional<std::vector<float>> decodeFloats(const std::string& text)
{
    std::array<int, 256> lookup{};
    lookup.fill(-1);
    for (int i = 0; i < 64; ++i)
        lookup[static_cast<unsigned char>(alphabet[i])] = i;

    std::vector<unsigned char> bytes;
    uint32_t buffer = 0;
    int bits = 0;
    for (char c : text)
    {
        if (c == '=')
            break;
        const int v = lookup[static_cast<unsigned char>(c)];
        if (v < 0)
            return std::nullopt;
        buffer = (buffer << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            bytes.push_back(static_cast<unsigned char>(buffer >> bits));
        }
    }
    if (bytes.size() % 4 != 0)
        return std::nullopt;

    std::vector<float> samples(bytes.size() / 4);
    for (size_t i = 0; i < samples.size(); ++i)
    {
        uint32_t u = 0;
        for (int b = 0; b < 4; ++b)
            u |= static_cast<uint32_t>(bytes[i * 4 + static_cast<size_t>(b)]) << (8 * b);
        std::memcpy(&samples[i], &u, 4);
    }
    return samples;
}

// ---- blocks ----------------------------------------------------------------------------------

json blockToJson(const ChainBlockRef& ref, const Preset& preset)
{
    json params = json::object();
    if (const auto block = blocks::createBlock(ref.typeId))
    {
        const auto& specs = block->getInfo().parameters;
        for (size_t i = 0; i < specs.size() && i < ref.store->size(); ++i)
            params[specs[i].id] = ref.store->get(i);
    }
    json j = {{"slot", ref.slotId}, {"type", ref.typeId}, {"enabled", ref.store->enabled.load()}, {"params", params}};
    if (const auto it = preset.impulses.find(ref.slotId); it != preset.impulses.end())
        j["ir"] = {{"name", it->second.name},
                   {"sample_rate", it->second.sampleRate},
                   {"samples_f32le_base64", encodeFloats(it->second.samples)}};
    return j;
}

std::optional<ChainBlockRef> blockFromJson(const json& j, Preset& preset, std::vector<std::string>& warnings)
{
    const auto type = j.value("type", std::string{});
    const auto slot = j.value("slot", 0u);
    auto ref = chain::makeBlock(slot, type);
    if (!ref || slot == 0)
    {
        warnings.push_back("skipped unknown block type '" + type + "'");
        return std::nullopt;
    }

    const auto block = blocks::createBlock(type);
    const auto& info = block->getInfo();
    ref->store->enabled = j.value("enabled", true);
    if (const auto params = j.find("params"); params != j.end() && params->is_object())
        for (const auto& [id, value] : params->items())
        {
            const int index = info.indexOf(id);
            if (index < 0 || !value.is_number())
            {
                warnings.push_back("skipped parameter '" + id + "' of '" + type + "'");
                continue;
            }
            const auto& spec = info.parameters[static_cast<size_t>(index)];
            ref->store->set(static_cast<size_t>(index), spec.clamp(value.get<float>()));
        }

    if (const auto ir = j.find("ir"); ir != j.end() && ir->is_object())
    {
        auto samples = decodeFloats(ir->value("samples_f32le_base64", std::string{}));
        if (samples && !samples->empty())
            preset.impulses[slot] = {std::move(*samples), ir->value("sample_rate", 48000.0), ir->value("name", std::string{})};
        else
            warnings.push_back("skipped an unreadable IR in slot " + std::to_string(slot));
    }
    return ref;
}
} // namespace

std::string toJson(const Preset& preset)
{
    json chainJson = json::array();
    for (const auto& node : preset.layout.nodes)
    {
        if (node.kind == ChainNode::Kind::Block)
        {
            chainJson.push_back(blockToJson(node.block, preset));
            continue;
        }
        json a = json::array(), b = json::array();
        for (const auto& r : node.pathA)
            a.push_back(blockToJson(r, preset));
        for (const auto& r : node.pathB)
            b.push_back(blockToJson(r, preset));
        chainJson.push_back({{"split", {{"a", a}, {"b", b}, {"mixer", blockToJson(node.mixer, preset)}}}});
    }

    json automation = json::array();
    for (const auto& target : preset.automation)
        automation.push_back(target ? json{{"slot", target->slotId}, {"param", target->parameterId}} : json(nullptr));

    const json j = {{"format", formatName},
                    {"version", Preset::currentVersion},
                    {"name", preset.name},
                    {"input_gain_db", preset.inputGainDb},
                    {"output_gain_db", preset.outputGainDb},
                    {"chain", chainJson},
                    {"automation", automation}};
    return j.dump(1);
}

std::optional<Preset> fromJson(std::string_view text, std::string& error, std::vector<std::string>* warningsOut)
{
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object() || j.value("format", std::string{}) != formatName)
    {
        error = "not a SuperModeler preset";
        return std::nullopt;
    }
    const int version = j.value("version", 0);
    if (version > Preset::currentVersion)
    {
        error = "made by a newer SuperModeler (format " + std::to_string(version) + ")";
        return std::nullopt;
    }
    // Migrations from older versions go here, oldest first.

    std::vector<std::string> warnings;
    Preset preset;
    preset.name = j.value("name", std::string{});
    preset.inputGainDb = j.value("input_gain_db", 0.0f);
    preset.outputGainDb = j.value("output_gain_db", -6.0f);

    std::vector<uint32_t> seen;
    auto unique = [&](const std::optional<ChainBlockRef>& ref) {
        if (!ref)
            return false;
        if (std::find(seen.begin(), seen.end(), ref->slotId) != seen.end())
        {
            warnings.push_back("skipped a block with duplicate slot " + std::to_string(ref->slotId));
            return false;
        }
        seen.push_back(ref->slotId);
        return true;
    };

    if (const auto chainJson = j.find("chain"); chainJson != j.end() && chainJson->is_array())
        for (const auto& node : *chainJson)
        {
            if (const auto split = node.find("split"); split != node.end())
            {
                std::vector<ChainBlockRef> a, b;
                for (const char* key : {"a", "b"})
                    if (const auto path = split->find(key); path != split->end() && path->is_array())
                        for (const auto& bj : *path)
                            if (auto ref = blockFromJson(bj, preset, warnings); unique(ref))
                                (key[0] == 'a' ? a : b).push_back(std::move(*ref));
                std::optional<ChainBlockRef> mixer;
                if (const auto m = split->find("mixer"); m != split->end())
                    mixer = blockFromJson(*m, preset, warnings);
                if (!unique(mixer))
                {
                    mixer = chain::makeBlock(0, blocks::mixerTypeId); // given an id below
                    mixer->slotId = 0;
                }
                preset.layout.nodes.push_back(ChainNode::split(std::move(a), std::move(b), std::move(*mixer)));
            }
            else if (auto ref = blockFromJson(node, preset, warnings); unique(ref))
                preset.layout.nodes.push_back(ChainNode::single(std::move(*ref)));
        }

    // A split whose mixer was missing gets a fresh slot id.
    for (auto& node : preset.layout.nodes)
        if (node.kind == ChainNode::Kind::Split && node.mixer.slotId == 0)
            node.mixer.slotId = chain::nextSlotId(preset.layout);

    if (const auto automation = j.find("automation"); automation != j.end() && automation->is_array())
        for (const auto& a : *automation)
        {
            if (a.is_object() && chain::findBlock(preset.layout, a.value("slot", 0u)) != nullptr)
                preset.automation.push_back(AutomationTarget{a.value("slot", 0u), a.value("param", std::string{})});
            else
                preset.automation.push_back(std::nullopt);
        }

    if (warningsOut)
        *warningsOut = std::move(warnings);
    return preset;
}

} // namespace sm
