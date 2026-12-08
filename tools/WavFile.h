// SPDX-License-Identifier: GPL-3.0-only
// Minimal RIFF/WAVE reader and writer for developer tools: PCM 16/24/32-bit and IEEE float 32-bit.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace sm::tools
{

struct WavData
{
    double sampleRate = 48000.0;
    int numChannels = 1;
    std::vector<std::vector<float>> channels; // planar, normalised to [-1, 1]

    size_t numFrames() const { return channels.empty() ? 0 : channels.front().size(); }
};

/** Throws std::runtime_error with a readable message on failure. */
WavData readWav(const std::string& path);

/** Writes IEEE float 32-bit. Throws std::runtime_error on failure. */
void writeWav(const std::string& path, const WavData& data);

} // namespace sm::tools
