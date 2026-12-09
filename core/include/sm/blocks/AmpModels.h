// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/amp/TubeAmp.h"
#include "sm/core/Block.h"

#include <string_view>
#include <vector>

namespace sm::blocks
{

/**
 * An amp model: its block description (id, name, knobs) and its circuit. Parameter i of the block
 * drives control i of the design, normalised to 0..1.
 */
struct AmpModel
{
    BlockInfo info;
    amp::AmpDesign design;
};

/** Every amp model, in menu order. */
const std::vector<AmpModel>& ampModels();

/** nullptr if no amp model has this type id. */
const AmpModel* findAmpModel(std::string_view typeId);

} // namespace sm::blocks
