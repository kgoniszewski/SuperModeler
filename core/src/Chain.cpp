// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/Chain.h"

#include "sm/blocks/Blocks.h"

#include <algorithm>

namespace sm
{

ChainNode ChainNode::single(ChainBlockRef ref)
{
    ChainNode n;
    n.kind = Kind::Block;
    n.block = std::move(ref);
    return n;
}

ChainNode ChainNode::split(std::vector<ChainBlockRef> a, std::vector<ChainBlockRef> b, ChainBlockRef mixerRef)
{
    ChainNode n;
    n.kind = Kind::Split;
    n.pathA = std::move(a);
    n.pathB = std::move(b);
    n.mixer = std::move(mixerRef);
    return n;
}

namespace
{
constexpr double switchSeconds = 0.01;

/** Fixed delay for up to two channels, sized at build time. */
class DelayLine
{
public:
    void prepare(int delaySamples, int maxBlock)
    {
        delay = delaySamples;
        length = static_cast<size_t>(delaySamples + maxBlock + 1);
        for (auto& b : buffers)
            b.assign(delay > 0 ? length : 0, 0.0f);
        pos = 0;
    }

    void reset() noexcept
    {
        for (auto& b : buffers)
            std::fill(b.begin(), b.end(), 0.0f);
    }

    /** In place, for `channels` (1 or 2) channels. */
    void process(float* const* data, int channels, int numSamples) noexcept
    {
        if (delay <= 0)
            return;
        for (int i = 0; i < numSamples; ++i)
        {
            const size_t readPos = (pos + length - static_cast<size_t>(delay)) % length;
            for (int ch = 0; ch < channels; ++ch)
            {
                auto& b = buffers[ch];
                b[pos] = data[ch][i];
                data[ch][i] = b[readPos];
            }
            pos = (pos + 1) % length;
        }
    }

    int getDelay() const noexcept { return delay; }

private:
    std::vector<float> buffers[2];
    size_t length = 0, pos = 0;
    int delay = 0;
};
} // namespace

struct ChainProcessor::Stage
{
    uint32_t slotId = 0;
    std::unique_ptr<Block> block;
    DelayLine dryDelay; // aligns the dry signal with the block's latency
    SmoothedValue mix;  // 1 = block on
    bool idle = false;  // fully off in the last call: not processed
};

struct ChainProcessor::Path
{
    std::vector<Stage> stages;
    DelayLine align; // pads the shorter path of a split
    int latency = 0;

    void reset() noexcept
    {
        for (auto& s : stages)
        {
            s.block->reset();
            s.dryDelay.reset();
            const bool on = s.block->isEnabled();
            s.idle = !on;
            s.mix.setCurrentAndTarget(on ? 1.0f : 0.0f);
        }
        align.reset();
    }

    /** Runs the stages on (left, right); `stereo` tracks whether right carries its own signal. */
    void process(float* left, float* right, int n, bool& stereo, float* dryL, float* dryR) noexcept
    {
        for (auto& s : stages)
        {
            Block& block = *s.block;
            const bool on = block.isEnabled();
            s.mix.setTarget(on ? 1.0f : 0.0f);
            if (on && s.idle)
                block.reset(); // switched back on after a rest: start from a clean state

            const bool blockStereo = block.getInfo().stereo;
            const bool fullyOff = !on && !s.mix.isSmoothing();
            const bool fullyOn = on && !s.mix.isSmoothing();
            s.idle = fullyOff;

            // The dry signal, delayed like the block would delay it.
            std::copy(left, left + n, dryL);
            std::copy(stereo ? right : left, (stereo ? right : left) + n, dryR);
            float* dry[] = {dryL, dryR};
            s.dryDelay.process(dry, 2, n);

            if (fullyOff)
            {
                std::copy(dryL, dryL + n, left);
                std::copy(dryR, dryR + n, right);
                continue;
            }

            if (blockStereo)
            {
                if (!stereo)
                    std::copy(left, left + n, right);
                float* ch[] = {left, right};
                block.process({ch, 2, n});
                stereo = true;
            }
            else
            {
                if (stereo)
                    for (int i = 0; i < n; ++i)
                        left[i] = 0.5f * (left[i] + right[i]);
                float* ch[] = {left};
                block.process({ch, 1, n});
                if (fullyOn)
                {
                    stereo = false;
                    continue;
                }
                std::copy(left, left + n, right);
                stereo = true; // while fading, dry may still be stereo
            }

            if (!fullyOn)
                for (int i = 0; i < n; ++i)
                {
                    const float g = s.mix.next();
                    left[i] = g * left[i] + (1.0f - g) * dryL[i];
                    right[i] = g * right[i] + (1.0f - g) * dryR[i];
                }
        }
    }
};

struct ChainProcessor::Step
{
    Path a, b; // a single block is a path of one; a split uses both
    std::unique_ptr<blocks::MixerBlock> mixer;
};

std::unique_ptr<ChainProcessor> ChainProcessor::build(const ChainLayout& layout, const ProcessSpec& processSpec,
                                                      const ChainProcessor* previous)
{
    std::unique_ptr<ChainProcessor> chain(new ChainProcessor());
    chain->spec = processSpec;
    const int maxBlock = processSpec.maxBlockSize;

    auto makePath = [&](const std::vector<ChainBlockRef>& refs, Path& path) {
        for (const auto& ref : refs)
        {
            auto block = blocks::createBlock(ref.typeId, ref.store);
            if (!block || ref.typeId == blocks::mixerTypeId)
                continue;
            if (previous != nullptr)
                if (const Block* old = previous->findBlock(ref.slotId); old && old->getInfo().typeId == ref.typeId)
                    block->copyStateFrom(*old);
            block->prepare({processSpec.sampleRate, maxBlock, block->getInfo().stereo ? 2 : 1});

            Stage stage;
            stage.slotId = ref.slotId;
            stage.dryDelay.prepare(block->getLatencySamples(), maxBlock);
            stage.mix.prepare(processSpec.sampleRate, switchSeconds);
            path.latency += block->getLatencySamples();
            stage.block = std::move(block);
            path.stages.push_back(std::move(stage));
        }
    };

    for (const auto& node : layout.nodes)
    {
        auto step = std::make_unique<Step>();
        if (node.kind == ChainNode::Kind::Block)
        {
            makePath({node.block}, step->a);
            if (step->a.stages.empty())
                continue;
            chain->latency += step->a.latency;
        }
        else
        {
            makePath(node.pathA, step->a);
            makePath(node.pathB, step->b);
            const int longest = std::max(step->a.latency, step->b.latency);
            step->a.align.prepare(longest - step->a.latency, maxBlock);
            step->b.align.prepare(longest - step->b.latency, maxBlock);
            step->mixer = std::make_unique<blocks::MixerBlock>(node.mixer.store);
            step->mixer->prepare({processSpec.sampleRate, maxBlock, 2});
            chain->latency += longest;
        }
        chain->steps.push_back(std::move(step));
    }

    for (auto& s : chain->scratch)
        s.assign(static_cast<size_t>(maxBlock), 0.0f);
    chain->reset();
    return chain;
}

ChainProcessor::~ChainProcessor() = default;

void ChainProcessor::reset() noexcept
{
    for (auto& step : steps)
    {
        step->a.reset();
        step->b.reset();
        if (step->mixer)
            step->mixer->reset();
    }
}

void ChainProcessor::process(float* left, float* right, int n, bool inputStereo) noexcept
{
    bool stereo = inputStereo;
    float* bl = scratch[0].data();
    float* br = scratch[1].data();
    float* dryL = scratch[2].data();
    float* dryR = scratch[3].data();

    for (auto& step : steps)
    {
        if (!step->mixer)
        {
            step->a.process(left, right, n, stereo, dryL, dryR);
            continue;
        }

        // Split: B starts from a copy of the signal, A works in place.
        std::copy(left, left + n, bl);
        std::copy(stereo ? right : left, (stereo ? right : left) + n, br);
        bool stereoB = stereo;
        step->a.process(left, right, n, stereo, dryL, dryR);
        step->b.process(bl, br, n, stereoB, dryL, dryR);

        if (!stereo)
            std::copy(left, left + n, right);
        if (!stereoB)
            std::copy(bl, bl + n, br);
        float* aCh[] = {left, right};
        float* bCh[] = {bl, br};
        step->a.align.process(aCh, 2, n);
        step->b.align.process(bCh, 2, n);
        step->mixer->mix({aCh, 2, n}, {bCh, 2, n}, {aCh, 2, n});
        stereo = true;
    }

    if (!stereo)
        std::copy(left, left + n, right);
}

double ChainProcessor::getTailSeconds() const noexcept
{
    double tail = 0.0;
    for (const auto& step : steps)
        for (const Path* path : {&step->a, &step->b})
            for (const auto& s : path->stages)
                tail = std::max(tail, s.block->getTailSeconds());
    return tail;
}

Block* ChainProcessor::findBlock(uint32_t slotId) const noexcept
{
    for (const auto& step : steps)
        for (const Path* path : {&step->a, &step->b})
            for (const auto& s : path->stages)
                if (s.slotId == slotId)
                    return s.block.get();
    return nullptr;
}

} // namespace sm
