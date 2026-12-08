// SPDX-License-Identifier: GPL-3.0-only
#include "WavFile.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>

TEST_CASE("WAV float round trip keeps samples and format")
{
    sm::tools::WavData d;
    d.sampleRate = 44100.0;
    d.channels = {{0.0f, 0.5f, -1.0f, 0.25f}, {1.0f, -0.5f, 0.0f, -0.25f}};
    const auto path = (std::filesystem::temp_directory_path() / "sm_wav_roundtrip.wav").string();

    sm::tools::writeWav(path, d);
    const auto r = sm::tools::readWav(path);
    std::remove(path.c_str());

    REQUIRE(r.sampleRate == 44100.0);
    REQUIRE(r.channels.size() == 2);
    REQUIRE(r.channels == d.channels);
}

TEST_CASE("WAV reader decodes 16- and 24-bit PCM")
{
    const auto path = (std::filesystem::temp_directory_path() / "sm_wav_pcm.wav").string();
    auto writePcm = [&](int bits, const std::vector<unsigned char>& samples) {
        std::ofstream f(path, std::ios::binary);
        auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) f.put(static_cast<char>(v >> (8 * i))); };
        auto u16 = [&](uint16_t v) { f.put(static_cast<char>(v)); f.put(static_cast<char>(v >> 8)); };
        const auto size = static_cast<uint32_t>(samples.size());
        f.write("RIFF", 4); u32(36 + size); f.write("WAVEfmt ", 8); u32(16);
        u16(1); u16(1); u32(48000); u32(48000 * static_cast<uint32_t>(bits / 8)); u16(static_cast<uint16_t>(bits / 8));
        u16(static_cast<uint16_t>(bits));
        f.write("data", 4); u32(size);
        f.write(reinterpret_cast<const char*>(samples.data()), static_cast<std::streamsize>(samples.size()));
    };

    writePcm(16, {0x00, 0x40, 0x00, 0xC0}); // +0.5, -0.5
    auto r = sm::tools::readWav(path);
    REQUIRE(r.channels[0] == std::vector<float>{0.5f, -0.5f});

    writePcm(24, {0x00, 0x00, 0x40, 0x00, 0x00, 0xC0}); // +0.5, -0.5
    r = sm::tools::readWav(path);
    REQUIRE(r.channels[0] == std::vector<float>{0.5f, -0.5f});
    std::remove(path.c_str());
}
