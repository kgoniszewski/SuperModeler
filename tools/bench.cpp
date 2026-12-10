// SPDX-License-Identifier: GPL-3.0-only
// sm_bench: CPU cost of the M1 signal chain and of each of its parts, as a percentage of one core
// in real time. Self-contained (synthetic guitar signal), so CI runners can run it.
//
//   sm_bench [--seconds S] [--rate HZ] [--block N] [--volume K]
#include "sm/amp/PowerAmp.h"
#include "sm/amp/ToneStack.h"
#include "sm/amp/TriodeStage.h"
#include "sm/blocks/Blocks.h"
#include "sm/core/Engine.h"
#include "sm/dsp/Cabinet.h"
#include "sm/dsp/Oversampler.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <numbers>
#include <random>
#include <string>
#include <vector>

namespace
{
struct Options
{
    double seconds = 10.0;
    double rate = 48000.0;
    int block = 128;
    double volume = 0.5;
};

Options parse(int argc, char** argv)
{
    Options o;
    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (i + 1 >= argc)
            break;
        if (a == "--seconds")
            o.seconds = std::atof(argv[++i]);
        else if (a == "--rate")
            o.rate = std::atof(argv[++i]);
        else if (a == "--block")
            o.block = std::atoi(argv[++i]);
        else if (a == "--volume")
            o.volume = std::atof(argv[++i]);
    }
    return o;
}

/** Plucked notes (Karplus-Strong), about -10 dBFS peak, like a hot DI. */
std::vector<float> guitar(double rate, double seconds)
{
    std::vector<float> out(static_cast<size_t>(rate * seconds), 0.0f);
    std::mt19937 rng(1);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    const double notes[] = {82.4, 110.0, 146.8, 196.0, 246.9, 329.6};
    const auto noteLength = static_cast<size_t>(rate * 0.5);
    for (size_t start = 0, n = 0; start < out.size(); start += noteLength, ++n)
    {
        const auto period = static_cast<size_t>(rate / notes[n % 6]);
        std::vector<float> line(period);
        for (auto& v : line)
            v = noise(rng);
        for (size_t i = 0; i < noteLength && start + i < out.size(); ++i)
        {
            const size_t k = i % period;
            const float next = line[(k + 1) % period];
            out[start + i] += 0.3f * line[k];
            line[k] = 0.996f * 0.5f * (line[k] + next);
        }
    }
    return out;
}

double timeIt(const std::function<void()>& fn)
{
    const auto t0 = std::chrono::steady_clock::now();
    fn();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

volatile double sink = 0.0; // keeps results alive
} // namespace

int main(int argc, char** argv)
{
    const Options opt = parse(argc, argv);
    const auto input = guitar(opt.rate, opt.seconds);
    const auto frames = static_cast<int>(input.size());
    const double osRate = opt.rate * 4.0;

    std::printf("sm_bench: %.0f s of audio at %.0f Hz, block %d, 4x oversampling (%.0f Hz inside)\n", opt.seconds,
                opt.rate, opt.block, osRate);
    auto report = [&](const char* name, double seconds) {
        std::printf("  %-34s %6.2f %% of one core\n", name, 100.0 * seconds / opt.seconds);
    };

    // Full engine, as the plug-in runs it.
    auto benchChain = [&](const std::vector<std::string>& types, const std::string& name) {
        sm::Engine engine;
        sm::ChainLayout layout;
        for (const auto& type : types)
        {
            const auto info = sm::blocks::createBlock(type)->getInfo();
            auto store = std::make_shared<sm::ParameterStore>(info.parameters);
            if (info.indexOf("volume") >= 0)
                store->set(static_cast<size_t>(info.indexOf("volume")), static_cast<float>(opt.volume * 10.0));
            layout.nodes.push_back(sm::ChainNode::single({static_cast<uint32_t>(layout.nodes.size() + 1), type, store}));
        }
        engine.setLayout(layout);
        engine.prepare({opt.rate, opt.block, 2});
        std::vector<float> buffer(input), right(input.size());
        const double t = timeIt([&] {
            for (int pos = 0; pos + opt.block <= frames; pos += opt.block)
            {
                float* ch[] = {buffer.data() + pos, right.data() + pos};
                engine.process({ch, 2, opt.block});
            }
        });
        sink = buffer[buffer.size() / 2];
        report(("Engine: " + name).c_str(), t);
    };
    for (const auto& model : sm::blocks::ampModels())
        benchChain({"dyn.noise_gate", model.info.typeId, "cab.ir"}, "gate, " + model.info.name + ", cab");
    for (const auto& type : {"dyn.compressor", "drive.green", "eq.parametric", "mod.chorus", "delay.digital", "reverb.spring", "reverb.hall"})
        benchChain({type}, sm::blocks::createBlock(type)->getInfo().name + " alone");
    // The budget case: an amp, a cab and four effects.
    benchChain({"dyn.compressor", "drive.green", "amp.cali_recto_modern", "cab.ir", "eq.parametric", "delay.digital"},
               "comp, drive, Recto, cab, EQ, delay");
    benchChain({"drive.green", "amp.us_clean_twin", "cab.ir", "mod.chorus", "delay.digital", "reverb.hall"},
               "drive, Twin, cab, chorus, delay, hall");

    // The parts, each fed with the signal it sees in the chain.
    sm::dsp::Oversampler os;
    os.prepare(2, opt.block);
    std::vector<float> up(input.size() * 4);
    report("Oversampler up + down", timeIt([&] {
               std::vector<float> down(static_cast<size_t>(opt.block));
               for (int pos = 0; pos + opt.block <= frames; pos += opt.block)
               {
                   const float* u = os.upsample(const_cast<float*>(input.data()) + pos, opt.block);
                   std::copy(u, u + opt.block * 4, up.begin() + pos * 4);
                   os.downsample(const_cast<float*>(u), down.data(), opt.block);
               }
           }));

    std::vector<double> x(up.begin(), up.end());
    sm::amp::TriodeStageParams s1;
    s1.cathodeResistor = 820.0;
    s1.cathodeCapacitor = 25e-6;
    s1.couplingCapacitor = 20e-9;
    sm::amp::TriodeStage v1;
    v1.prepare(osRate, s1);
    long iterations = 0;
    report("Triode stage V1 (Newton)", timeIt([&] {
               for (auto& v : x)
               {
                   v = v1.processSample(v);
                   iterations += v1.getLastIterations();
               }
           }));
    std::printf("    mean Newton iterations per sample: %.2f\n",
                static_cast<double>(iterations) / static_cast<double>(x.size()));

    const double volumeGain = sm::amp::ToneStack::audioTaper(opt.volume);
    sm::amp::TriodeStageParams s2 = s1;
    s2.gridStopper = 1e3;
    s2.couplingCapacitor = 100e-9;
    sm::amp::TriodeStage v2;
    v2.prepare(osRate, s2);
    iterations = 0;
    report("Triode stage V2 (Newton)", timeIt([&] {
               for (auto& v : x)
               {
                   v = v2.processSample(v * volumeGain);
                   iterations += v2.getLastIterations();
               }
           }));
    std::printf("    mean Newton iterations per sample: %.2f\n",
                static_cast<double>(iterations) / static_cast<double>(x.size()));

    for (auto& v : x)
        v = std::clamp(v, -110.0, 40.0);

    sm::amp::ToneStack tone;
    tone.prepare(osRate);
    tone.setControls(0.6, 0.5, 0.5);
    report("Tone stack (MNA circuit)", timeIt([&] {
               for (auto& v : x)
                   v = tone.processSample(v);
           }));

    sm::amp::PowerAmp power;
    power.prepare(osRate);
    iterations = 0;
    report("Power amp (grey-box, feedback solved)", timeIt([&] {
               for (auto& v : x)
               {
                   v = power.processSample(v);
                   iterations += power.getLastIterations();
               }
           }));
    std::printf("    mean feedback iterations per sample: %.2f\n",
                static_cast<double>(iterations) / static_cast<double>(x.size()));

    sm::dsp::Cabinet cab;
    cab.prepare(opt.rate);
    std::vector<float> cabBuffer(input);
    report("Cabinet IR (built-in)", timeIt([&] {
               for (int pos = 0; pos + opt.block <= frames; pos += opt.block)
                   cab.process(cabBuffer.data() + pos, opt.block);
           }));

    sink = x[x.size() / 2] + cabBuffer[cabBuffer.size() / 2];
    return 0;
}
