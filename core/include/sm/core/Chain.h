// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/AudioTypes.h"
#include "sm/core/Block.h"
#include "sm/core/SmoothedValue.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sm
{

/** One block in a layout: its stable slot id, its type and its (shared) parameter values. */
struct ChainBlockRef
{
    uint32_t slotId = 0;
    std::string typeId;
    std::shared_ptr<ParameterStore> store;
};

/** A step of the chain: one block, or a split into paths A and B merged by a mixer. */
struct ChainNode
{
    enum class Kind
    {
        Block,
        Split
    };
    Kind kind = Kind::Block;
    ChainBlockRef block;                     // Kind::Block
    std::vector<ChainBlockRef> pathA, pathB; // Kind::Split
    ChainBlockRef mixer;                     // Kind::Split: a util.mixer block

    static ChainNode single(ChainBlockRef ref);
    static ChainNode split(std::vector<ChainBlockRef> a, std::vector<ChainBlockRef> b, ChainBlockRef mixer);
};

/** The structure of a signal chain. Plain data: built and edited on the message thread. */
struct ChainLayout
{
    std::vector<ChainNode> nodes;
};

/**
 * A ready-to-run chain of block instances, built from a layout off the audio thread.
 *
 *  - Mono blocks get one channel (a stereo signal is summed first); the signal becomes stereo at
 *    the first stereo block or split and the output is always stereo.
 *  - Each block's on/off switch fades over 10 ms. A switched-off block still delays its signal by
 *    the block's latency, so the chain's latency never changes with the switches.
 *  - The two paths of a split are latency-aligned before they are mixed.
 */
class ChainProcessor
{
public:
    /**
     * Creates and prepares the blocks. Blocks whose slot also exists in `previous` copy its
     * non-parameter state (a loaded IR). Unknown block types are skipped. Non-audio thread.
     */
    static std::unique_ptr<ChainProcessor> build(const ChainLayout& layout, const ProcessSpec& spec,
                                                 const ChainProcessor* previous = nullptr);
    ~ChainProcessor();

    /** Audio thread. */
    void reset() noexcept;

    /**
     * Audio thread. Processes `numSamples` (<= maxBlockSize) in place; left/right are both written.
     * With inputStereo false only `left` is read.
     */
    void process(float* left, float* right, int numSamples, bool inputStereo) noexcept;

    int getLatencySamples() const noexcept { return latency; }
    double getTailSeconds() const noexcept;

    /** The live block for a slot, or nullptr. */
    Block* findBlock(uint32_t slotId) const noexcept;

    uint64_t generation = 0; // set by the owner, for safe retirement

private:
    struct Stage;
    struct Path;
    struct Step;

    ChainProcessor() = default;

    ProcessSpec spec;
    std::vector<std::unique_ptr<Step>> steps;
    std::vector<float> scratch[4]; // path B left/right, block dry left/right
    int latency = 0;
};

} // namespace sm
