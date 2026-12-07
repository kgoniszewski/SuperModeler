// SuperModeler - free guitar amp modeler
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace sm
{

/** Settings a processor receives before audio starts. Never changes while audio runs. */
struct ProcessSpec
{
    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    int numChannels = 2;
};

/** Non-owning view over planar float audio. The DSP core never allocates on the audio thread. */
struct AudioView
{
    float* const* channels = nullptr;
    int numChannels = 0;
    int numSamples = 0;

    float* channel(int index) const noexcept { return channels[index]; }
};

} // namespace sm
