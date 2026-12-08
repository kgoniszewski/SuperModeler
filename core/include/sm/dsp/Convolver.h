// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/dsp/FFT.h"

#include <complex>
#include <vector>

namespace sm::dsp
{

/**
 * Zero-latency mono convolver for cabinet impulse responses.
 *
 * The first `headLength` taps run as a direct FIR, so the output has no delay. The remaining taps
 * run as a uniformly partitioned FFT convolution (block = headLength): a block of input is
 * transformed once, and its contribution lands exactly `headLength` samples later, which is where
 * those taps start.
 *
 * setImpulse() allocates and must not be called on the audio thread; process() does not allocate.
 */
class Convolver
{
public:
    static constexpr int headLength = 128;

    void setImpulse(const float* impulse, int length);
    void reset() noexcept;

    int getImpulseLength() const noexcept { return impulseLength; }

    void process(float* data, int numSamples) noexcept;

private:
    using Spectrum = std::vector<std::complex<double>>;

    int impulseLength = 0;

    // Head: direct FIR.
    std::vector<float> head;        // headLength taps
    std::vector<float> headHistory; // circular, headLength
    int headPos = 0;

    // Tail: uniformly partitioned FFT convolution.
    FFT fft;
    int fftSize = 2 * headLength;
    std::vector<Spectrum> tailPartitions; // spectra of tail taps, one per block
    std::vector<Spectrum> inputSpectra;   // frequency-domain delay line of input blocks
    int inputSpectraPos = 0;
    std::vector<float> inputBlock;        // current input block being filled
    std::vector<double> previousBlock;    // last block, for the overlap of the FFT frame
    std::vector<double> tailOutput;       // headLength samples ready to add
    Spectrum work, accumulator;
    int blockFill = 0;
};

} // namespace sm::dsp
