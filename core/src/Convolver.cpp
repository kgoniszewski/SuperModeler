// SPDX-License-Identifier: GPL-3.0-only
#include "sm/dsp/Convolver.h"

#include <algorithm>

namespace sm::dsp
{

void Convolver::setImpulse(const float* impulse, int length)
{
    impulseLength = std::max(0, length);

    head.assign(static_cast<size_t>(headLength), 0.0f);
    std::copy(impulse, impulse + std::min(length, headLength), head.begin());
    headHistory.assign(static_cast<size_t>(headLength), 0.0f);

    fft.prepare(fftSize);
    const int tailLength = std::max(0, length - headLength);
    const int numPartitions = (tailLength + headLength - 1) / headLength;

    tailPartitions.assign(static_cast<size_t>(numPartitions), Spectrum(static_cast<size_t>(fftSize)));
    for (int p = 0; p < numPartitions; ++p)
    {
        auto& spec = tailPartitions[static_cast<size_t>(p)];
        for (int i = 0; i < headLength; ++i)
        {
            const int tap = headLength + p * headLength + i;
            spec[static_cast<size_t>(i)] = tap < length ? impulse[tap] : 0.0;
        }
        fft.forward(spec.data());
    }

    inputSpectra.assign(static_cast<size_t>(std::max(1, numPartitions)), Spectrum(static_cast<size_t>(fftSize)));
    inputBlock.assign(static_cast<size_t>(headLength), 0.0f);
    previousBlock.assign(static_cast<size_t>(headLength), 0.0);
    tailOutput.assign(static_cast<size_t>(headLength), 0.0);
    work.assign(static_cast<size_t>(fftSize), {});
    accumulator.assign(static_cast<size_t>(fftSize), {});
    reset();
}

void Convolver::reset() noexcept
{
    std::fill(headHistory.begin(), headHistory.end(), 0.0f);
    headPos = 0;
    for (auto& s : inputSpectra)
        std::fill(s.begin(), s.end(), std::complex<double>{});
    inputSpectraPos = 0;
    std::fill(inputBlock.begin(), inputBlock.end(), 0.0f);
    std::fill(previousBlock.begin(), previousBlock.end(), 0.0);
    std::fill(tailOutput.begin(), tailOutput.end(), 0.0);
    blockFill = 0;
}

void Convolver::process(float* data, int numSamples) noexcept
{
    if (impulseLength == 0)
        return;

    const auto numPartitions = static_cast<int>(tailPartitions.size());

    for (int i = 0; i < numSamples; ++i)
    {
        const float x = data[i];

        // Head FIR.
        headPos = (headPos + 1) % headLength;
        headHistory[static_cast<size_t>(headPos)] = x;
        double y = 0.0;
        for (int k = 0; k < headLength; ++k)
            y += static_cast<double>(head[static_cast<size_t>(k)])
                 * headHistory[static_cast<size_t>((headPos - k + headLength) % headLength)];

        // Tail contribution computed from earlier blocks.
        y += tailOutput[static_cast<size_t>(blockFill)];

        inputBlock[static_cast<size_t>(blockFill)] = x;
        data[i] = static_cast<float>(y);

        if (++blockFill < headLength)
            continue;
        blockFill = 0;

        if (numPartitions == 0)
            continue;

        // Overlap-save frame: [previous block | current block].
        for (int k = 0; k < headLength; ++k)
        {
            work[static_cast<size_t>(k)] = previousBlock[static_cast<size_t>(k)];
            work[static_cast<size_t>(headLength + k)] = inputBlock[static_cast<size_t>(k)];
            previousBlock[static_cast<size_t>(k)] = inputBlock[static_cast<size_t>(k)];
        }
        fft.forward(work.data());

        inputSpectraPos = (inputSpectraPos + numPartitions - 1) % numPartitions;
        std::copy(work.begin(), work.end(), inputSpectra[static_cast<size_t>(inputSpectraPos)].begin());

        std::fill(accumulator.begin(), accumulator.end(), std::complex<double>{});
        for (int p = 0; p < numPartitions; ++p)
        {
            const auto& in = inputSpectra[static_cast<size_t>((inputSpectraPos + p) % numPartitions)];
            const auto& h = tailPartitions[static_cast<size_t>(p)];
            for (int k = 0; k < fftSize; ++k)
                accumulator[static_cast<size_t>(k)] += in[static_cast<size_t>(k)] * h[static_cast<size_t>(k)];
        }
        fft.inverse(accumulator.data());

        // The second half of the frame is the valid (non-wrapped) part.
        for (int k = 0; k < headLength; ++k)
            tailOutput[static_cast<size_t>(k)] = accumulator[static_cast<size_t>(headLength + k)].real();
    }
}

} // namespace sm::dsp
