// SPDX-License-Identifier: GPL-3.0-only
// Renders a sine through one TriodeStage and prints one output sample per line.
// Used by tools/spice/compare_triode_stage.py to check the model against ngspice.
#include "sm/amp/TriodeStage.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numbers>

int main(int argc, char** argv)
{
    if (argc < 5)
    {
        std::fprintf(stderr, "usage: sm_stage_probe <amplitude V> <frequency Hz> <sample rate> <seconds>\n");
        return 1;
    }
    const double amplitude = std::atof(argv[1]);
    const double frequency = std::atof(argv[2]);
    const double fs = std::atof(argv[3]);
    const double seconds = std::atof(argv[4]);

    sm::amp::TriodeStage stage;
    stage.prepare(fs, {});

    const long n = std::lround(seconds * fs);
    for (long i = 0; i <= n; ++i)
    {
        const double x = amplitude * std::sin(2.0 * std::numbers::pi * frequency * static_cast<double>(i) / fs);
        std::printf("%.9g\n", stage.processSample(x));
    }
    return 0;
}
