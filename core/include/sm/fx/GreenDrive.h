// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace sm::fx
{

/**
 * Clipping stage of a classic green overdrive (TS-style): a non-inverting op-amp whose input leg
 * is 4.7k + 47nF to ground and whose feedback is the drive resistance in parallel with 51pF and a
 * pair of anti-parallel silicon diodes. The op-amp is ideal apart from a soft clamp at the rails.
 *
 * Per sample: the input-leg current follows from the leg's capacitor state (trapezoidal, no
 * iteration), and the same current flows through the feedback network, whose voltage is found
 * with Newton's method. Output = input + feedback voltage. Run it oversampled.
 */
class GreenDriveStage
{
public:
    void prepare(double sampleRate) noexcept;
    void reset() noexcept;

    /** 0..1 drive pot (audio taper applied here). */
    void setDrive(double drive) noexcept;

    double processSample(double vin) noexcept;

    /** Newton iterations of the last sample, for the bench. */
    int getLastIterations() const noexcept { return lastIterations; }

    static constexpr double rLeg = 4.7e3, cLeg = 47e-9;
    static constexpr double rFixed = 51e3, rPot = 500e3, cFeedback = 51e-12;
    static constexpr double diodeIs = 2.52e-9, diodeNVt = 1.752 * 0.025852;
    static constexpr double rail = 4.5;

private:
    double T = 1.0 / 192000.0;
    double gFeedback = 1.0 / rFixed;
    // input leg (R + C in series): capacitor voltage and the previous current
    double vLeg = 0.0, iLegPrev = 0.0;
    // feedback capacitor: previous voltage and current
    double vdPrev = 0.0, iCfPrev = 0.0;
    int lastIterations = 0;
};

} // namespace sm::fx
