// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/Chain.h"

#include <optional>
#include <string_view>

namespace sm
{

/** Where a block sits in a layout. path is -1 for a top-level block, 0 or 1 for split path A or B. */
struct ChainPosition
{
    size_t node = 0;
    int path = -1;
    size_t index = 0;
};

/**
 * Editing operations on a ChainLayout, for the UI and presets. Message thread. Slot ids are unique
 * within a layout and never reused while it lives, so automation and IRs follow a block when it moves.
 */
namespace chain
{
/** A fresh reference with default parameter values, or nullopt for an unknown type. */
std::optional<ChainBlockRef> makeBlock(uint32_t slotId, std::string_view typeId);

uint32_t nextSlotId(const ChainLayout& layout);

/** Every block of the layout, mixers included, in signal order. */
std::vector<const ChainBlockRef*> allBlocks(const ChainLayout& layout);
const ChainBlockRef* findBlock(const ChainLayout& layout, uint32_t slotId);
std::optional<ChainPosition> positionOf(const ChainLayout& layout, uint32_t slotId);

/** Adds a block of a type at the end of the chain; returns its slot id (0 if the type is unknown). */
uint32_t append(ChainLayout& layout, std::string_view typeId);
/** Adds a block before `position` (a top-level position inserts a new node); returns its slot id. */
uint32_t insert(ChainLayout& layout, const ChainPosition& position, std::string_view typeId);
/** Removes a block; an emptied split stays (with its mixer) until removeSplit. */
bool remove(ChainLayout& layout, uint32_t slotId);
/**
 * Moves a block before `to`, given as in the layout before the move (as for insert). Moving a block
 * from position 4 to 2 puts it before the block now at 2, which moves one place on.
 */
bool move(ChainLayout& layout, uint32_t slotId, ChainPosition to);
/**
 * Swaps a block for another type in the same place, e.g. one amp model for another. The block keeps
 * its slot id and on/off state; its parameters start at the new type's defaults. False for an unknown
 * type or slot, and for mixers (a split's mixer can't be swapped, nor a block swapped for one).
 */
bool replace(ChainLayout& layout, uint32_t slotId, std::string_view typeId);

/** Adds an empty A/B split before top-level node `node`; returns the mixer's slot id. */
uint32_t insertSplit(ChainLayout& layout, size_t node);
/** Removes a split, keeping path A's blocks in its place. */
bool removeSplit(ChainLayout& layout, size_t node);
} // namespace chain

} // namespace sm
