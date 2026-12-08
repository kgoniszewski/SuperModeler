// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <memory>
#include <vector>

namespace sm::dsp
{

/**
 * Mono 2^N oversampler built from cascaded linear-phase half-band FIR stages (polyphase).
 * Used around nonlinear blocks only, to keep aliasing out of the audio band.
 *
 * prepare() allocates; upsample()/downsample() do not.
 */
class Oversampler
{
public:
    Oversampler();
    ~Oversampler();
    Oversampler(Oversampler&&) noexcept;
    Oversampler& operator=(Oversampler&&) noexcept;

    /** @param stages number of 2x stages (1 = 2x, 2 = 4x, 3 = 8x). */
    void prepare(int stages, int maxBlockSize);
    void reset() noexcept;

    int getFactor() const noexcept { return 1 << numStages; }

    /** Group delay of an up + down round trip, in samples at the base rate. */
    double getLatencyInSamples() const noexcept;

    /** Upsamples `numSamples` input samples; returns a pointer to numSamples * factor samples. */
    float* upsample(const float* input, int numSamples) noexcept;

    /** Downsamples numSamples * factor samples from `oversampled` into `output`. */
    void downsample(const float* oversampled, float* output, int numSamples) noexcept;

private:
    struct Stage;
    int numStages = 0;
    std::vector<std::unique_ptr<Stage>> stagesData;
};

} // namespace sm::dsp
