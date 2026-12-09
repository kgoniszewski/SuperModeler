// SPDX-License-Identifier: GPL-3.0-only
// sm_render: run a WAV file (or a generated sine) through a SuperModeler model offline.
//
//   sm_render <in.wav | sine:HZ> <out.wav> [options]
//
// Options:
//   --model NAME           amp model: tweed (default), twin, topboost, 800, recto, a full type id such as
//                          amp.us_clean_twin,
//                          or stage (one 12AX7 stage)
//   --ID K                 any knob of the model by its parameter id (--volume, --treble, --bright...),
//                          normalised 0..1
//   --gate DB              noise gate threshold in dBFS (default off)
//   --input-volts V        peak volts at the model input for a full-scale (0 dBFS) sample, default 0.5
//   --oversample N         number of 2x stages around the model (0-3), default 2 (= 4x)
//   --output-volts V       model output volts that map to 0 dBFS, default 50
//   --normalize            scale the result so its peak is -1 dBFS (overrides --output-volts)
//   --ir FILE              cabinet impulse response (WAV) after the amp; default: the built-in cab
//   --no-cab               skip the cabinet
#include "WavFile.h"

#include "sm/amp/TriodeStage.h"
#include "sm/blocks/AmpModels.h"
#include "sm/dsp/Cabinet.h"
#include "sm/dsp/NoiseGate.h"
#include "sm/dsp/Oversampler.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <stdexcept>
#include <map>
#include <string>
#include <vector>

namespace
{
struct Options
{
    std::string input, output, model = "tweed";
    std::map<std::string, double> knobs;
    double gateDb = -120.0;
    double inputVolts = 0.5;
    double outputVolts = 50.0;
    int oversampleStages = 2;
    bool normalize = false;
    bool cab = true;
    std::string irFile;
};

[[noreturn]] void usage()
{
    std::fprintf(stderr, "usage: sm_render <in.wav | sine:HZ> <out.wav> [--model tweed|twin|topboost|800|recto|TYPE_ID|stage]\n"
                         "                 [--input-volts V] [--volume K] [--treble K] [--KNOB_ID K]...\n"
                         "                 [--gate DB] [--oversample N] [--output-volts V] [--normalize]\n"
                         "                 [--ir FILE | --no-cab]\n");
    std::exit(2);
}

Options parse(int argc, char** argv)
{
    if (argc < 3)
        usage();
    Options o;
    o.input = argv[1];
    o.output = argv[2];
    for (int i = 3; i < argc; ++i)
    {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc)
                usage();
            return argv[++i];
        };
        if (a == "--model")
            o.model = next();
        else if (a == "--input-volts")
            o.inputVolts = std::stod(next());
        else if (a == "--output-volts")
            o.outputVolts = std::stod(next());
        else if (a == "--oversample")
            o.oversampleStages = std::stoi(next());
        else if (a == "--gate")
            o.gateDb = std::stod(next());
        else if (a == "--normalize")
            o.normalize = true;
        else if (a == "--ir")
            o.irFile = next();
        else if (a == "--no-cab")
            o.cab = false;
        else if (a.rfind("--", 0) == 0 && a.size() > 2)
            o.knobs[a.substr(2)] = std::stod(next());
        else
            usage();
    }
    if (o.oversampleStages < 0 || o.oversampleStages > 3)
        usage();
    return o;
}

const sm::blocks::AmpModel* findModel(const std::string& name)
{
    if (name == "tweed")
        return sm::blocks::findAmpModel("amp.us_tweed_bass");
    if (name == "twin")
        return sm::blocks::findAmpModel("amp.us_clean_twin");
    if (name == "topboost")
        return sm::blocks::findAmpModel("amp.brit_top_boost");
    if (name == "800")
        return sm::blocks::findAmpModel("amp.brit_800");
    if (name == "recto")
        return sm::blocks::findAmpModel("amp.cali_recto_modern");
    return sm::blocks::findAmpModel(name);
}

sm::tools::WavData loadInput(const std::string& spec)
{
    if (spec.rfind("sine:", 0) == 0)
    {
        sm::tools::WavData d;
        d.sampleRate = 48000.0;
        const double hz = std::stod(spec.substr(5));
        d.channels.assign(1, std::vector<float>(96000));
        for (size_t i = 0; i < d.channels[0].size(); ++i)
            d.channels[0][i] =
                static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / d.sampleRate));
        return d;
    }
    return sm::tools::readWav(spec);
}
} // namespace

int main(int argc, char** argv)
{
    const Options opt = parse(argc, argv);

    try
    {
        const auto in = loadInput(opt.input);

        // Guitar is mono: mix all channels down.
        std::vector<float> mono(in.numFrames(), 0.0f);
        for (const auto& ch : in.channels)
            for (size_t i = 0; i < mono.size(); ++i)
                mono[i] += ch[i] / static_cast<float>(in.channels.size());

        constexpr int block = 256;
        sm::dsp::Oversampler os;
        os.prepare(opt.oversampleStages, block);
        const double fsOs = in.sampleRate * os.getFactor();
        sm::amp::TriodeStage stage;
        stage.prepare(fsOs, {});
        const bool isAmp = opt.model != "stage";
        const sm::blocks::AmpModel* model = isAmp ? findModel(opt.model) : nullptr;
        if (isAmp && model == nullptr)
            throw std::runtime_error("unknown model: " + opt.model);
        sm::amp::TubeAmp amp;
        if (isAmp)
        {
            std::vector<double> controls;
            for (const auto& spec : model->info.parameters)
                controls.push_back(spec.toNormalised(spec.defaultValue));
            for (const auto& [id, value] : opt.knobs)
            {
                const int index = model->info.indexOf(id);
                if (index < 0)
                    throw std::runtime_error("model " + model->info.typeId + " has no knob " + id);
                controls[static_cast<size_t>(index)] = value;
            }
            amp.prepare(fsOs, model->design);
            amp.setControls(controls, true);
        }
        sm::dsp::NoiseGate gate;
        gate.prepare(in.sampleRate);
        gate.setThresholdDb(opt.gateDb);
        const double outputVolts = isAmp ? 1.0 : opt.outputVolts; // the amp output is already normalised

        sm::dsp::Cabinet cab;
        cab.prepare(in.sampleRate);
        cab.setEnabled(opt.cab);
        if (!opt.irFile.empty())
        {
            const auto ir = sm::tools::readWav(opt.irFile);
            cab.loadUserImpulse(ir.channels.at(0), ir.sampleRate, opt.irFile);
        }

        // Pad with the oversampler latency so the tail is not cut off, then drop it at the start.
        const auto latency = static_cast<size_t>(std::ceil(os.getLatencyInSamples()));
        const size_t total = mono.size() + latency;
        const size_t padded = (total + block - 1) / block * block;
        mono.resize(padded, 0.0f);
        std::vector<float> out(padded);

        const auto start = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos < padded; pos += block)
        {
            float x[block];
            for (int i = 0; i < block; ++i)
                x[i] = static_cast<float>(gate.processSample(mono[pos + i]) * opt.inputVolts);

            float* up = os.upsample(x, block);
            for (int i = 0; i < block * os.getFactor(); ++i)
                up[i] = static_cast<float>(isAmp ? amp.processSample(up[i]) : stage.processSample(up[i]));
            os.downsample(up, out.data() + pos, block);
            cab.process(out.data() + pos, block);
        }
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

        sm::tools::WavData result;
        result.sampleRate = in.sampleRate;
        result.channels.assign(1, std::vector<float>(out.begin() + static_cast<long>(latency),
                                                     out.begin() + static_cast<long>(total)));

        float peak = 0.0f;
        for (float v : result.channels[0])
            peak = std::max(peak, std::abs(v));
        const double scale = opt.normalize && peak > 0.0f ? 0.891 / peak : 1.0 / outputVolts;
        for (float& v : result.channels[0])
            v = static_cast<float>(v * scale);

        sm::tools::writeWav(opt.output, result);

        const double audioSeconds = static_cast<double>(result.numFrames()) / in.sampleRate;
        std::printf("%s -> %s\n", opt.input.c_str(), opt.output.c_str());
        std::printf("  %.2f s of audio at %.0f Hz, %dx oversampling, cab: %s\n", audioSeconds, in.sampleRate,
                    os.getFactor(), opt.cab ? cab.getImpulseName().c_str() : "off");
        std::printf("  model peak output %.3f %s, written peak %.2f dBFS\n", peak, isAmp ? "(full power = 1)" : "V",
                    20.0 * std::log10(peak * scale));
        std::printf("  processing time %.3f s (%.1fx faster than real time, %.2f%% of one core)\n", seconds,
                    audioSeconds / seconds, 100.0 * seconds / audioSeconds);
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
    return 0;
}
