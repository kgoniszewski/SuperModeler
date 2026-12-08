// SPDX-License-Identifier: GPL-3.0-only
#include "WavFile.h"

#include <cstring>
#include <fstream>
#include <stdexcept>

namespace sm::tools
{

namespace
{
uint32_t le32(const unsigned char* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24); }
uint16_t le16(const unsigned char* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

void put32(std::ofstream& f, uint32_t v)
{
    const unsigned char b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
    f.write(reinterpret_cast<const char*>(b), 4);
}
void put16(std::ofstream& f, uint16_t v)
{
    const unsigned char b[2] = {uint8_t(v), uint8_t(v >> 8)};
    f.write(reinterpret_cast<const char*>(b), 2);
}
} // namespace

WavData readWav(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        throw std::runtime_error("cannot open " + path);

    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (bytes.size() < 12 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        throw std::runtime_error(path + " is not a RIFF/WAVE file");

    uint16_t format = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const unsigned char* pcm = nullptr;
    size_t pcmSize = 0;

    for (size_t pos = 12; pos + 8 <= bytes.size();)
    {
        const unsigned char* chunk = bytes.data() + pos;
        const uint32_t size = le32(chunk + 4);
        const size_t body = pos + 8;
        if (body + size > bytes.size() && std::memcmp(chunk, "data", 4) != 0)
            break;

        if (std::memcmp(chunk, "fmt ", 4) == 0 && size >= 16)
        {
            format = le16(chunk + 8);
            channels = le16(chunk + 10);
            rate = le32(chunk + 12);
            bits = le16(chunk + 22);
            if (format == 0xFFFE && size >= 26) // WAVE_FORMAT_EXTENSIBLE: sub-format in the GUID
                format = le16(chunk + 32);
        }
        else if (std::memcmp(chunk, "data", 4) == 0)
        {
            pcm = chunk + 8;
            pcmSize = std::min<size_t>(size, bytes.size() - body);
        }
        pos = body + size + (size & 1);
    }

    if (!pcm || channels == 0 || rate == 0)
        throw std::runtime_error(path + ": missing fmt or data chunk");

    const bool isFloat = format == 3;
    if (!(format == 1 || isFloat) || (isFloat && bits != 32) || (!isFloat && bits != 16 && bits != 24 && bits != 32))
        throw std::runtime_error(path + ": unsupported sample format (use PCM 16/24/32 or float 32)");

    const size_t bytesPerSample = bits / 8;
    const size_t frames = pcmSize / (bytesPerSample * channels);

    WavData out;
    out.sampleRate = rate;
    out.numChannels = channels;
    out.channels.assign(channels, std::vector<float>(frames));

    for (size_t i = 0; i < frames; ++i)
    {
        for (size_t c = 0; c < channels; ++c)
        {
            const unsigned char* s = pcm + (i * channels + c) * bytesPerSample;
            float v = 0.0f;
            if (isFloat)
                std::memcpy(&v, s, 4);
            else if (bits == 16)
                v = static_cast<int16_t>(le16(s)) / 32768.0f;
            else if (bits == 24)
            {
                int32_t x = s[0] | (s[1] << 8) | (s[2] << 16);
                if (x & 0x800000)
                    x -= 0x1000000; // sign-extend
                v = static_cast<float>(x) / 8388608.0f;
            }
            else
                v = static_cast<float>(static_cast<int32_t>(le32(s)) / 2147483648.0);
            out.channels[c][i] = v;
        }
    }
    return out;
}

void writeWav(const std::string& path, const WavData& data)
{
    std::ofstream f(path, std::ios::binary);
    if (!f)
        throw std::runtime_error("cannot write " + path);

    const auto channels = static_cast<uint16_t>(data.channels.size());
    const auto frames = static_cast<uint32_t>(data.numFrames());
    const uint32_t dataBytes = frames * channels * 4;
    const auto rate = static_cast<uint32_t>(data.sampleRate);

    f.write("RIFF", 4);
    put32(f, 36 + dataBytes);
    f.write("WAVEfmt ", 8);
    put32(f, 16);
    put16(f, 3); // IEEE float
    put16(f, channels);
    put32(f, rate);
    put32(f, rate * channels * 4);
    put16(f, static_cast<uint16_t>(channels * 4));
    put16(f, 32);
    f.write("data", 4);
    put32(f, dataBytes);

    for (uint32_t i = 0; i < frames; ++i)
        for (uint16_t c = 0; c < channels; ++c)
            f.write(reinterpret_cast<const char*>(&data.channels[c][i]), 4);

    if (!f)
        throw std::runtime_error("write failed: " + path);
}

} // namespace sm::tools
