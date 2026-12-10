// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cmath>
#include <numbers>

namespace sm::dsp
{

/** Normalised second-order section: b0 + b1 z^-1 + b2 z^-2 over 1 + a1 z^-1 + a2 z^-2. */
struct BiquadCoefficients
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;

    /** Butterworth-style RBJ low-pass. */
    static BiquadCoefficients lowPass(double sampleRate, double frequency, double q = 0.7071067811865476)
    {
        const double w = omega(sampleRate, frequency);
        const double alpha = std::sin(w) / (2.0 * q);
        const double c = std::cos(w);
        return normalise((1.0 - c) / 2.0, 1.0 - c, (1.0 - c) / 2.0, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
    }

    static BiquadCoefficients highPass(double sampleRate, double frequency, double q = 0.7071067811865476)
    {
        const double w = omega(sampleRate, frequency);
        const double alpha = std::sin(w) / (2.0 * q);
        const double c = std::cos(w);
        return normalise((1.0 + c) / 2.0, -(1.0 + c), (1.0 + c) / 2.0, 1.0 + alpha, -2.0 * c, 1.0 - alpha);
    }

    /** Peaking EQ, gain in dB. */
    static BiquadCoefficients peak(double sampleRate, double frequency, double q, double gainDb)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = omega(sampleRate, frequency);
        const double alpha = std::sin(w) / (2.0 * q);
        const double c = std::cos(w);
        return normalise(1.0 + alpha * a, -2.0 * c, 1.0 - alpha * a, 1.0 + alpha / a, -2.0 * c, 1.0 - alpha / a);
    }

    /** RBJ low shelf with shelf slope 1, gain in dB. */
    static BiquadCoefficients lowShelf(double sampleRate, double frequency, double gainDb)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = omega(sampleRate, frequency);
        const double c = std::cos(w);
        const double beta = std::sin(w) * std::sqrt(2.0 * a); // 2 sqrt(A) alpha at S = 1
        return normalise(a * ((a + 1.0) - (a - 1.0) * c + beta), 2.0 * a * ((a - 1.0) - (a + 1.0) * c),
                         a * ((a + 1.0) - (a - 1.0) * c - beta), (a + 1.0) + (a - 1.0) * c + beta,
                         -2.0 * ((a - 1.0) + (a + 1.0) * c), (a + 1.0) + (a - 1.0) * c - beta);
    }

    /** RBJ high shelf with shelf slope 1, gain in dB. */
    static BiquadCoefficients highShelf(double sampleRate, double frequency, double gainDb)
    {
        const double a = std::pow(10.0, gainDb / 40.0);
        const double w = omega(sampleRate, frequency);
        const double c = std::cos(w);
        const double beta = std::sin(w) * std::sqrt(2.0 * a);
        return normalise(a * ((a + 1.0) + (a - 1.0) * c + beta), -2.0 * a * ((a - 1.0) + (a + 1.0) * c),
                         a * ((a + 1.0) + (a - 1.0) * c - beta), (a + 1.0) - (a - 1.0) * c + beta,
                         2.0 * ((a - 1.0) - (a + 1.0) * c), (a + 1.0) - (a - 1.0) * c - beta);
    }

    /**
     * Bilinear transform of an analogue section (B0 + B1 s + B2 s^2) / (A0 + A1 s + A2 s^2).
     * Used for circuit-derived transfer functions such as tone stacks.
     */
    static BiquadCoefficients fromAnalog(double sampleRate, double B0, double B1, double B2, double A0, double A1,
                                         double A2)
    {
        const double k = 2.0 * sampleRate;
        const double k2 = k * k;
        return normalise(B0 + B1 * k + B2 * k2, 2.0 * B0 - 2.0 * B2 * k2, B0 - B1 * k + B2 * k2,
                         A0 + A1 * k + A2 * k2, 2.0 * A0 - 2.0 * A2 * k2, A0 - A1 * k + A2 * k2);
    }

private:
    /**
     * Angular frequency, kept below Nyquist: a corner set in Hz (a tone stack's 6 kHz, say) can lie
     * above it at very low sample rates, where the formulas would give an unstable filter.
     */
    static double omega(double sampleRate, double frequency) noexcept
    {
        const double f = frequency < 1.0 ? 1.0 : (frequency > 0.49 * sampleRate ? 0.49 * sampleRate : frequency);
        return 2.0 * std::numbers::pi * f / sampleRate;
    }

    static BiquadCoefficients normalise(double b0, double b1, double b2, double a0, double a1, double a2)
    {
        return {b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
    }
};

/** Transposed direct form II biquad with double-precision state. */
class Biquad
{
public:
    void setCoefficients(const BiquadCoefficients& c) noexcept { coeffs = c; }
    void reset() noexcept { s1 = s2 = 0.0; }

    double processSample(double x) noexcept
    {
        const double y = coeffs.b0 * x + s1;
        s1 = coeffs.b1 * x - coeffs.a1 * y + s2;
        s2 = coeffs.b2 * x - coeffs.a2 * y;
        return y;
    }

    /** Magnitude response at a frequency, for tests and plots. */
    double magnitudeAt(double sampleRate, double frequency) const noexcept
    {
        const double w = 2.0 * std::numbers::pi * frequency / sampleRate;
        const double cr = std::cos(w), ci = -std::sin(w), c2r = std::cos(2 * w), c2i = -std::sin(2 * w);
        const double nr = coeffs.b0 + coeffs.b1 * cr + coeffs.b2 * c2r, ni = coeffs.b1 * ci + coeffs.b2 * c2i;
        const double dr = 1.0 + coeffs.a1 * cr + coeffs.a2 * c2r, di = coeffs.a1 * ci + coeffs.a2 * c2i;
        return std::sqrt((nr * nr + ni * ni) / (dr * dr + di * di));
    }

private:
    BiquadCoefficients coeffs;
    double s1 = 0.0, s2 = 0.0;
};

} // namespace sm::dsp
