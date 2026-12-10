// SPDX-License-Identifier: GPL-3.0-only
#include "sm/blocks/Blocks.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <set>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

TEST_CASE("Parameter specs map values, normalised positions and text")
{
    const auto lin = sm::ParameterSpec::linear("g", "Gain", -60.0f, 12.0f, 0.0f, "dB");
    REQUIRE_THAT(lin.toNormalised(-60.0f), WithinAbs(0.0, 1e-6));
    REQUIRE_THAT(lin.toNormalised(12.0f), WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(lin.fromNormalised(lin.toNormalised(-7.5f)), WithinAbs(-7.5, 1e-4));
    REQUIRE(lin.clamp(40.0f) == 12.0f);
    REQUIRE(lin.toText(-7.5f) == "-7.50 dB");

    const auto log = sm::ParameterSpec::logarithmic("t", "Time", 20.0f, 2000.0f, 400.0f, "ms");
    REQUIRE_THAT(log.fromNormalised(0.5f), WithinRel(200.0, 1e-4)); // geometric middle
    REQUIRE(log.toText(400.0f) == "400 ms");

    const auto choice = sm::ParameterSpec::choice("m", "Mode", {"Raw", "Vintage", "Modern"}, 1);
    REQUIRE(choice.maxValue == 2.0f);
    REQUIRE(choice.clamp(1.4f) == 1.0f);
    REQUIRE(choice.toText(2.0f) == "Modern");
    REQUIRE(sm::ParameterSpec::toggle("on", "On", true).toText(1.0f) == "On");
}

TEST_CASE("Every block type has a unique id, unique parameter ids and valid defaults")
{
    std::set<std::string> typeIds;
    for (const auto& info : sm::blocks::blockTypes())
    {
        INFO(info.typeId);
        REQUIRE(typeIds.insert(info.typeId).second);
        std::set<std::string> paramIds;
        for (const auto& p : info.parameters)
        {
            REQUIRE(paramIds.insert(p.id).second);
            REQUIRE(p.minValue < p.maxValue);
            REQUIRE(p.defaultValue >= p.minValue);
            REQUIRE(p.defaultValue <= p.maxValue);
        }
        auto block = sm::blocks::createBlock(info.typeId);
        REQUIRE(block != nullptr);
        REQUIRE(block->getInfo().typeId == info.typeId);
    }
    REQUIRE(sm::blocks::createBlock("no.such.block") == nullptr);
}

TEST_CASE("Every block processes a guitar-level signal and stays finite at any setting")
{
    for (const auto& info : sm::blocks::blockTypes())
    {
        INFO(info.typeId);
        auto block = sm::blocks::createBlock(info.typeId);
        const int channels = info.stereo ? 2 : 1;
        block->prepare({48000.0, 256, channels});

        std::vector<float> l(256), r(256);
        float* ptrs[] = {l.data(), r.data()};
        for (float setting : {0.0f, 1.0f, 0.5f})
        {
            for (int p = 0; p < block->getNumParameters(); ++p)
                block->setParameter(p, info.parameters[static_cast<size_t>(p)].fromNormalised(setting));
            for (int b = 0; b < 40; ++b)
            {
                for (int i = 0; i < 256; ++i)
                    l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] =
                        0.3f * std::sin(0.05f * static_cast<float>(b * 256 + i));
                block->process({ptrs, channels, 256});
                for (int i = 0; i < 256; ++i)
                    REQUIRE(std::isfinite(l[static_cast<size_t>(i)]));
            }
        }
    }
}

TEST_CASE("Every block stays finite at odd and extreme sample rates")
{
    // Hosts and validators try rates from 1 kHz to 768 kHz; filter corners above Nyquist must not blow up.
    for (const double rate : {1000.0, 1234.57, 2000.0, 4000.0, 8000.0, 11025.0, 22050.0, 192000.0, 768000.0})
        for (const auto& info : sm::blocks::blockTypes())
        {
            INFO(info.typeId << " at " << rate << " Hz");
            auto block = sm::blocks::createBlock(info.typeId);
            const int channels = info.stereo ? 2 : 1;
            block->prepare({rate, 256, channels});
            std::vector<float> l(256), r(256);
            float* ptrs[] = {l.data(), r.data()};
            uint32_t seed = 1;
            bool finite = true;
            for (int b = 0; b < 20 && finite; ++b)
            {
                for (int i = 0; i < 256; ++i)
                {
                    seed = seed * 1664525u + 1013904223u;
                    l[static_cast<size_t>(i)] = r[static_cast<size_t>(i)] = static_cast<float>(seed >> 8) / 8388608.0f - 1.0f;
                }
                block->process({ptrs, channels, 256});
                for (int i = 0; i < 256; ++i)
                    finite = finite && std::isfinite(l[static_cast<size_t>(i)]) && std::isfinite(r[static_cast<size_t>(i)]);
            }
            REQUIRE(finite);
        }
}

TEST_CASE("Block parameters clamp and are found by id")
{
    sm::blocks::VolumeBlock volume;
    volume.setParameter("gain", 100.0f);
    REQUIRE(volume.getParameter(sm::blocks::VolumeBlock::gainDb) == 12.0f);
    volume.setParameter("unknown", 1.0f); // ignored
    volume.setParameter(99, 1.0f);        // ignored
    REQUIRE(volume.getParameter(99) == 0.0f);
}

TEST_CASE("Delay repeats an impulse after the set time, scaled by mix and feedback")
{
    sm::blocks::DelayBlock delay;
    delay.setParameter("time", 100.0f);    // 4800 samples
    delay.setParameter("feedback", 50.0f); // second repeat at half level
    delay.setParameter("mix", 100.0f);     // wet only
    delay.setParameter("tone", 20000.0f);
    delay.prepare({48000.0, 512, 2});

    std::vector<float> l(48000 / 4, 0.0f), r(l.size(), 0.0f);
    l[0] = r[0] = 1.0f;
    for (size_t pos = 0; pos < l.size(); pos += 512)
    {
        float* ptrs[] = {l.data() + pos, r.data() + pos};
        delay.process({ptrs, 2, static_cast<int>(std::min<size_t>(512, l.size() - pos))});
    }

    auto peakAround = [&](size_t centre) {
        float peak = 0.0f;
        for (size_t i = centre - 4; i < centre + 8; ++i)
            peak = std::max(peak, std::abs(l[i]));
        return peak;
    };
    REQUIRE(std::abs(l[0]) < 1e-6f);          // dry is off
    REQUIRE(peakAround(4800) > 0.6f);           // the tone filter softens the click a little
    REQUIRE_THAT(peakAround(9600) / peakAround(4800), WithinRel(0.5, 0.1));
    REQUIRE(delay.getTailSeconds() > 0.5);
}

TEST_CASE("Amp block reports the oversampling latency and responds to Volume")
{
    sm::blocks::TubeAmpBlock amp(*sm::blocks::findAmpModel("amp.us_tweed_bass"));
    amp.prepare({48000.0, 256, 1});
    REQUIRE(amp.getLatencySamples() == 47);

    auto rms = [&](float volume) {
        amp.setParameter("volume", volume);
        amp.reset();
        std::vector<float> x(256);
        double e = 0.0;
        for (int b = 0; b < 100; ++b)
        {
            for (int i = 0; i < 256; ++i)
                x[static_cast<size_t>(i)] = 0.05f * std::sin(0.06f * static_cast<float>(b * 256 + i));
            float* p[] = {x.data()};
            amp.process({p, 1, 256});
            if (b >= 50)
                for (float v : x)
                    e += static_cast<double>(v) * v;
        }
        return std::sqrt(e / (50.0 * 256.0));
    };
    REQUIRE(rms(8.0f) > 2.0 * rms(1.0f));
}
