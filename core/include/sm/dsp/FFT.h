// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <complex>
#include <vector>

namespace sm::dsp
{

/**
 * Iterative radix-2 complex FFT. Portable reference implementation; an Accelerate/vDSP backend
 * can replace it on Apple platforms without changing callers.
 * prepare() allocates; forward()/inverse() do not.
 */
class FFT
{
public:
    void prepare(int size);
    int getSize() const noexcept { return n; }

    /** In-place forward transform (no scaling). */
    void forward(std::complex<double>* data) const noexcept;

    /** In-place inverse transform, scaled by 1/N. */
    void inverse(std::complex<double>* data) const noexcept;

private:
    void transform(std::complex<double>* data, bool inverse) const noexcept;

    int n = 0;
    std::vector<int> bitReverse;
    std::vector<std::complex<double>> twiddles; // e^{-2 pi i k / n}, k < n/2
};

} // namespace sm::dsp
