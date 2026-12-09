// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/dsp/Convolver.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace sm::dsp
{

/**
 * Cabinet block: convolution with the built-in IR or a user IR.
 *
 * Threading: prepare(), loadUserImpulse() and useBuiltIn() run on a non-audio thread; they build a
 * new convolver and hand it to the audio thread through an atomic slot. process() picks it up at
 * the start of a block without locking or freeing memory; the old convolver is freed on the next
 * non-audio call.
 */
class Cabinet
{
public:
    Cabinet();
    ~Cabinet();

    void prepare(double sampleRate);

    /** User IR at its own sample rate; it is resampled and level-matched to the built-in IR. */
    void loadUserImpulse(std::vector<float> impulse, double sampleRate, std::string name);
    void useBuiltIn();

    bool isUsingBuiltIn() const;
    /** The loaded user IR (trimmed and level-matched) and its sample rate; empty for the built-in. */
    std::vector<float> getUserImpulse() const;
    double getUserImpulseRate() const;
    std::string getImpulseName() const;

    void setEnabled(bool on) noexcept { enabled.store(on, std::memory_order_relaxed); }

    /** Clears the convolution tail. Audio thread. */
    void reset() noexcept;
    void process(float* data, int numSamples) noexcept;

    /** Longest IR accepted, in seconds; longer ones are cut with a fade-out. */
    static constexpr double maxImpulseSeconds = 0.5;

    static const char* builtInName() { return "4x10 Open Back (synthetic)"; }

    /** Windowed-sinc resampling, for preparing IRs off the audio thread. */
    static std::vector<float> resample(const std::vector<float>& in, double fromRate, double toRate);

private:
    void rebuildLocked();
    void freeRetired();

    mutable std::mutex mutex; // guards the source IR and building; never taken by process()
    std::vector<float> sourceImpulse;
    double sourceRate = 48000.0;
    std::string sourceName;
    bool builtIn = true;
    double sampleRate = 48000.0;

    std::unique_ptr<Convolver> active;            // audio thread only
    std::atomic<Convolver*> pending{nullptr};     // built, waiting for the audio thread
    std::atomic<Convolver*> retired{nullptr};     // swapped out, waiting to be freed
    std::atomic<bool> enabled{true};
    bool wasEnabled = true; // audio thread only: a re-enabled cab starts with an empty tail
};

} // namespace sm::dsp
