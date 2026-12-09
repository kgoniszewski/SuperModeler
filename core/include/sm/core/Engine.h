// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/AudioTypes.h"
#include "sm/core/Chain.h"
#include "sm/core/SmoothedValue.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace sm
{

/**
 * Top-level engine shared by the standalone app and every plug-in format:
 * input gain -> block chain -> output gain.
 *
 * Threading:
 *  - prepare(), setLayout(), findBlock() and collectGarbage(): message thread.
 *  - process(): audio thread; never allocates, locks or frees.
 *  - gain setters: any thread.
 *
 * A new layout is built off the audio thread and swapped in with a 30 ms crossfade, so editing
 * the chain while playing does not click. Parameter values live in the layout's ParameterStores
 * and reach the playing blocks directly, with no rebuild.
 */
class Engine
{
public:
    static constexpr float minGainDb = -24.0f;
    static constexpr float maxGainDb = 24.0f;
    static constexpr double crossfadeSeconds = 0.03;

    Engine();
    ~Engine();

    void prepare(const ProcessSpec& spec);
    void reset() noexcept;

    /**
     * Audio thread. Channel 0 is the guitar; with two or more input channels and stereoInput true,
     * channel 1 is used too. Output goes to the first two channels (more are filled with channel 0).
     */
    void process(AudioView audio, bool stereoInput = false) noexcept;

    /** Builds the chain for this layout and hands it to the audio thread. */
    void setLayout(const ChainLayout& layout);
    const ChainLayout& getLayout() const noexcept { return layout; }

    /** The block now playing for a slot (for IR loading, meters). Message thread. */
    Block* findBlock(uint32_t slotId) const noexcept;

    /** Frees chains the audio thread no longer uses. Message thread; also done by setLayout(). */
    void collectGarbage();

    void setInputGainDb(float decibels) noexcept;
    void setOutputGainDb(float decibels) noexcept;

    /** Latency of the newest layout, in samples at the host rate. */
    int getLatencySamples() const noexcept;
    double getTailSeconds() const noexcept;

    const ProcessSpec& getSpec() const noexcept { return spec; }

private:
    static float clampGain(float decibels) noexcept;
    void publish(std::shared_ptr<ChainProcessor> chain);
    void processChunk(float* left, float* right, int numSamples, bool stereo) noexcept;

    ProcessSpec spec;
    bool prepared = false;
    ChainLayout layout;

    // Message thread ownership.
    std::shared_ptr<ChainProcessor> newest;
    std::vector<std::shared_ptr<ChainProcessor>> graveyard;
    uint64_t nextGeneration = 1;

    // Hand-over to the audio thread.
    std::atomic<ChainProcessor*> pending{nullptr};
    std::atomic<uint64_t> oldestInUse{0}; // published by the audio thread

    // Audio thread.
    ChainProcessor* active = nullptr;
    ChainProcessor* fadingOut = nullptr;
    int fadeRemaining = 0, fadeLength = 1;
    std::vector<float> inL, inR, oldL, oldR;

    std::atomic<float> inputGainDb{0.0f};
    std::atomic<float> outputGainDb{0.0f};
    SmoothedValue inputGain, outputGain;
};

} // namespace sm
