// SPDX-License-Identifier: GPL-3.0-only
#include "sm/core/ChainEdit.h"

#include "sm/blocks/Blocks.h"

#include <algorithm>

namespace sm::chain
{

std::optional<ChainBlockRef> makeBlock(uint32_t slotId, std::string_view typeId)
{
    const auto block = blocks::createBlock(typeId);
    if (!block)
        return std::nullopt;
    return ChainBlockRef{slotId, std::string(typeId), block->getParameterStore()};
}

std::vector<const ChainBlockRef*> allBlocks(const ChainLayout& layout)
{
    std::vector<const ChainBlockRef*> out;
    for (const auto& node : layout.nodes)
    {
        if (node.kind == ChainNode::Kind::Block)
        {
            out.push_back(&node.block);
            continue;
        }
        for (const auto& b : node.pathA)
            out.push_back(&b);
        for (const auto& b : node.pathB)
            out.push_back(&b);
        out.push_back(&node.mixer);
    }
    return out;
}

uint32_t nextSlotId(const ChainLayout& layout)
{
    uint32_t highest = 0;
    for (const auto* b : allBlocks(layout))
        highest = std::max(highest, b->slotId);
    return highest + 1;
}

const ChainBlockRef* findBlock(const ChainLayout& layout, uint32_t slotId)
{
    for (const auto* b : allBlocks(layout))
        if (b->slotId == slotId)
            return b;
    return nullptr;
}

std::optional<ChainPosition> positionOf(const ChainLayout& layout, uint32_t slotId)
{
    for (size_t n = 0; n < layout.nodes.size(); ++n)
    {
        const auto& node = layout.nodes[n];
        if (node.kind == ChainNode::Kind::Block)
        {
            if (node.block.slotId == slotId)
                return ChainPosition{n, -1, 0};
            continue;
        }
        for (int p = 0; p < 2; ++p)
        {
            const auto& path = p == 0 ? node.pathA : node.pathB;
            for (size_t i = 0; i < path.size(); ++i)
                if (path[i].slotId == slotId)
                    return ChainPosition{n, p, i};
        }
    }
    return std::nullopt;
}

namespace
{
bool insertRef(ChainLayout& layout, const ChainPosition& position, ChainBlockRef ref)
{
    if (position.path < 0)
    {
        const size_t at = std::min(position.node, layout.nodes.size());
        layout.nodes.insert(layout.nodes.begin() + static_cast<long>(at), ChainNode::single(std::move(ref)));
        return true;
    }
    if (position.node >= layout.nodes.size() || layout.nodes[position.node].kind != ChainNode::Kind::Split)
        return false;
    auto& node = layout.nodes[position.node];
    auto& path = position.path == 0 ? node.pathA : node.pathB;
    const size_t at = std::min(position.index, path.size());
    path.insert(path.begin() + static_cast<long>(at), std::move(ref));
    return true;
}

std::optional<ChainBlockRef> take(ChainLayout& layout, uint32_t slotId)
{
    const auto pos = positionOf(layout, slotId);
    if (!pos)
        return std::nullopt;
    auto& node = layout.nodes[pos->node];
    if (pos->path < 0)
    {
        auto ref = std::move(node.block);
        layout.nodes.erase(layout.nodes.begin() + static_cast<long>(pos->node));
        return ref;
    }
    auto& path = pos->path == 0 ? node.pathA : node.pathB;
    auto ref = std::move(path[pos->index]);
    path.erase(path.begin() + static_cast<long>(pos->index));
    return ref;
}
} // namespace

uint32_t append(ChainLayout& layout, std::string_view typeId)
{
    return insert(layout, {layout.nodes.size(), -1, 0}, typeId);
}

uint32_t insert(ChainLayout& layout, const ChainPosition& position, std::string_view typeId)
{
    if (typeId == blocks::mixerTypeId)
        return 0;
    auto ref = makeBlock(nextSlotId(layout), typeId);
    if (!ref)
        return 0;
    const uint32_t id = ref->slotId;
    return insertRef(layout, position, std::move(*ref)) ? id : 0;
}

bool remove(ChainLayout& layout, uint32_t slotId)
{
    return take(layout, slotId).has_value();
}

bool move(ChainLayout& layout, uint32_t slotId, ChainPosition to)
{
    const auto from = positionOf(layout, slotId);
    if (!from)
        return false;
    ChainLayout backup = layout;
    auto ref = take(layout, slotId);
    // Positions are given as before the move: taking the block out first shifts what follows it.
    if (from->path < 0 && to.node > from->node)
        --to.node;
    else if (from->path >= 0 && to.path == from->path && to.node == from->node && to.index > from->index)
        --to.index;
    if (!insertRef(layout, to, std::move(*ref)))
    {
        layout = std::move(backup);
        return false;
    }
    return true;
}

bool replace(ChainLayout& layout, uint32_t slotId, std::string_view typeId)
{
    if (typeId == blocks::mixerTypeId)
        return false;
    const auto* current = findBlock(layout, slotId);
    if (current == nullptr || current->typeId == blocks::mixerTypeId)
        return false;
    auto fresh = makeBlock(slotId, typeId);
    if (!fresh)
        return false;
    fresh->store->enabled = current->store->enabled.load();
    for (auto& node : layout.nodes)
    {
        if (node.kind == ChainNode::Kind::Block && node.block.slotId == slotId)
            node.block = std::move(*fresh);
        for (auto* path : {&node.pathA, &node.pathB})
            for (auto& b : *path)
                if (b.slotId == slotId)
                    b = std::move(*fresh);
    }
    return true;
}

uint32_t insertSplit(ChainLayout& layout, size_t node)
{
    auto mixer = makeBlock(nextSlotId(layout), blocks::mixerTypeId);
    const uint32_t id = mixer->slotId;
    const size_t at = std::min(node, layout.nodes.size());
    layout.nodes.insert(layout.nodes.begin() + static_cast<long>(at), ChainNode::split({}, {}, std::move(*mixer)));
    return id;
}

bool removeSplit(ChainLayout& layout, size_t node)
{
    if (node >= layout.nodes.size() || layout.nodes[node].kind != ChainNode::Kind::Split)
        return false;
    auto pathA = std::move(layout.nodes[node].pathA);
    layout.nodes.erase(layout.nodes.begin() + static_cast<long>(node));
    for (size_t i = 0; i < pathA.size(); ++i)
        layout.nodes.insert(layout.nodes.begin() + static_cast<long>(node + i), ChainNode::single(std::move(pathA[i])));
    return true;
}

} // namespace sm::chain
