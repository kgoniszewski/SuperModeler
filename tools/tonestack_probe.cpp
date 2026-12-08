// SPDX-License-Identifier: GPL-3.0-only
// Prints the impulse response of the FMV tone stack, one sample per line.
// Used by tools/spice/compare_tone_stack.py.
#include "sm/amp/ToneStack.h"

#include <cstdio>
#include <cstdlib>

int main(int argc, char** argv)
{
    if (argc < 6)
    {
        std::fprintf(stderr, "usage: sm_tonestack_probe <sample rate> <treble> <middle> <bass> <samples>\n");
        return 1;
    }
    sm::amp::ToneStack ts;
    ts.prepare(std::atof(argv[1]));
    ts.setControls(std::atof(argv[2]), std::atof(argv[3]), std::atof(argv[4]));
    const long n = std::atol(argv[5]);
    for (long i = 0; i < n; ++i)
        std::printf("%.12g\n", ts.processSample(i == 0 ? 1.0 : 0.0));
    return 0;
}
