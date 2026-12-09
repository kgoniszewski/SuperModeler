// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/AudioTypes.h"
#include "sm/core/Parameter.h"

#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace sm
{

enum class BlockCategory
{
    Utility,
    Dynamics,
    Drive,
    Amp,
    Cab,
    Eq,
    Modulation,
    Delay,
    Reverb,
};

const char* toString(BlockCategory category) noexcept;

/** What a block type is, independent of any instance. */
struct BlockInfo
{
    std::string typeId; // stable, stored in presets, e.g. "amp.us_tweed_bass"
    std::string name;   // shown to the user
    BlockCategory category = BlockCategory::Utility;
    bool stereo = false; // false: processes one channel (a stereo input is summed to mono first)
    std::vector<ParameterSpec> parameters;

    /** Index of a parameter id, or -1. */
    int indexOf(const std::string& parameterId) const noexcept;
};

/**
 * Base class of every block in the signal chain (amp, cab, delay, EQ...).
 *
 * Threading contract:
 *  - prepare() runs on a non-audio thread while the block is not processing; it may allocate.
 *  - reset() and process() run on the audio thread: no allocation, no locks, no I/O.
 *  - setParameter()/getParameter() may be called from any thread; process() reads the values once
 *    per call and smooths them where a jump would click.
 */
class Block
{
public:
    explicit Block(BlockInfo info);
    virtual ~Block() = default;

    Block(const Block&) = delete;
    Block& operator=(const Block&) = delete;

    const BlockInfo& getInfo() const noexcept { return info; }
    int getNumParameters() const noexcept { return static_cast<int>(info.parameters.size()); }

    /** Plain value in the parameter's own range (clamped). Any thread. */
    void setParameter(int index, float value) noexcept;
    float getParameter(int index) const noexcept;
    void setParameter(const std::string& parameterId, float value) noexcept;

    /** spec.numChannels is 1 for mono blocks, 2 for stereo blocks. */
    virtual void prepare(const ProcessSpec& spec) = 0;
    virtual void reset() noexcept = 0;
    /** audio has 1 channel for a mono block, 2 for a stereo block; numSamples <= maxBlockSize. */
    virtual void process(AudioView audio) noexcept = 0;

    /** Latency added at the host sample rate. */
    virtual int getLatencySamples() const noexcept { return 0; }
    /** How long the block keeps sounding after its input stops (delays, reverbs). */
    virtual double getTailSeconds() const noexcept { return 0.0; }

protected:
    /** Shorthand for process(): the current value of a parameter. */
    float param(int index) const noexcept { return values[static_cast<size_t>(index)].load(std::memory_order_relaxed); }

private:
    BlockInfo info;
    std::unique_ptr<std::atomic<float>[]> values;
};

} // namespace sm
