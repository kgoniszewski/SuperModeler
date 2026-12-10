// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/dsp/Biquad.h"

#include <array>
#include <atomic>
#include <string>
#include <vector>

namespace sm::dsp
{

/**
 * Monophonic pitch detection for the tuner (YIN: de Cheveigné and Kawahara, 2002).
 *
 * The input is low-passed and decimated to about 12 kHz, then a ~85 ms window is analysed every
 * ~21 ms. Covers 40 Hz (drop-tuned 7-strings, bass) to 1.4 kHz. Allocation happens in prepare();
 * push() is real-time safe and runs the analysis inline, so call it only while the tuner is shown.
 */
class PitchDetector
{
public:
    static constexpr double minFrequency = 40.0;
    static constexpr double maxFrequency = 1400.0;

    struct Reading
    {
        float frequency = 0.0f; // Hz; 0 when there is no clear pitch
        float clarity = 0.0f;   // 0..1, how periodic the signal is
        float levelDb = -120.0f;
    };

    void prepare(double sampleRate);
    void reset() noexcept;

    /** Audio thread: feed mono input. */
    void push(const float* samples, int count) noexcept;

    /** Any thread: forget the last reading (shows "no pitch" until the next analysis). */
    void clearReading() noexcept
    {
        frequency.store(0.0f);
        clarity.store(0.0f);
        level.store(-120.0f);
    }

    /** Any thread: the last analysis. */
    Reading latest() const noexcept;

    /** Rate the analysis runs at, for tests. */
    double analysisRate() const noexcept { return rate; }

private:
    void analyse() noexcept;

    double rate = 12000.0;
    int decimation = 4, phase = 0;
    std::array<Biquad, 2> antiAlias;
    int window = 1024, maxLag = 300, minLag = 8, hop = 256;
    std::vector<float> ring;   // last window + maxLag decimated samples
    size_t writePos = 0;
    std::vector<float> buffer; // the ring in order, oldest first, for the analysis
    std::vector<float> difference;
    int sinceAnalysis = 0;
    std::atomic<float> frequency{0.0f}, clarity{0.0f}, level{-120.0f};
};

/** A frequency as the nearest equal-tempered note. */
struct Note
{
    int midi = 69;      // 69 = A4
    float cents = 0.0f; // -50..+50 from the note
    std::string name() const;   // "E", "F#"...
    int octave() const noexcept { return midi / 12 - 1; }
    static Note fromFrequency(double frequency, double a4 = 440.0);
};

} // namespace sm::dsp
