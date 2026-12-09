// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/amp/TubeAmp.h"

namespace sm::amp::designs
{

/**
 * Circuit descriptions of the amp models. Control indices match the parameter order of the
 * corresponding block (see sm/blocks/AmpModels.h). Reference circuits are described in docs/models.
 */

/** Controls: volume, treble, middle, bass, presence. */
AmpDesign usTweedBass();

/** Controls: volume, treble, middle, bass, bright. */
AmpDesign usCleanTwin();

} // namespace sm::amp::designs
