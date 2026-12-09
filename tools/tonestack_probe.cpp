// SPDX-License-Identifier: GPL-3.0-only
// Prints the impulse response of an amp model's FMV tone stack, one sample per line, or with
// --values its component values. Used by tools/spice/compare_tone_stack.py.
//
//   sm_tonestack_probe <sample rate> <treble> <middle> <bass> <samples> [model]
//   sm_tonestack_probe --values [model]
//
// model: an amp type id such as amp.us_clean_twin; default amp.us_tweed_bass.
#include "sm/blocks/AmpModels.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <variant>

namespace
{
const sm::amp::ToneStackParams* findToneStack(const char* typeId)
{
    const auto* model = sm::blocks::findAmpModel(typeId);
    if (model == nullptr)
        return nullptr;
    for (const auto& e : model->design.preamp)
        if (const auto* t = std::get_if<sm::amp::AmpDesign::Tone>(&e))
            return &t->params;
    return nullptr;
}
} // namespace

int main(int argc, char** argv)
{
    const bool values = argc >= 2 && std::string(argv[1]) == "--values";
    const char* model = values ? (argc >= 3 ? argv[2] : "amp.us_tweed_bass") : (argc >= 7 ? argv[6] : "amp.us_tweed_bass");
    const auto* p = findToneStack(model);
    if ((!values && argc < 6) || p == nullptr)
    {
        std::fprintf(stderr, "usage: sm_tonestack_probe <sample rate> <treble> <middle> <bass> <samples> [model]\n"
                             "       sm_tonestack_probe --values [model]\n");
        return 1;
    }
    if (values)
    {
        // R_SRC C1 C2 C3 R4 R1 R2 R3 RL
        std::printf("%.12g %.12g %.12g %.12g %.12g %.12g %.12g %.12g %.12g\n", p->sourceResistance, p->trebleCap,
                    p->bassCap, p->midCap, p->slopeResistor, p->treblePot, p->bassPot, p->midPot, p->loadResistance);
        return 0;
    }
    sm::amp::ToneStack ts;
    ts.prepare(std::atof(argv[1]), *p);
    ts.setControls(std::atof(argv[2]), std::atof(argv[3]), std::atof(argv[4]));
    const long n = std::atol(argv[5]);
    for (long i = 0; i < n; ++i)
        std::printf("%.12g\n", ts.processSample(i == 0 ? 1.0 : 0.0));
    return 0;
}
