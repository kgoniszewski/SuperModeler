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

/** Controls: volume, treble, bass, cut. */
AmpDesign britTopBoost();

/** Controls: gain (preamp volume), treble, middle, bass, presence, master. */
AmpDesign brit800();

/** Controls: gain, treble, middle, bass, presence, master, tube rectifier (switch). */
AmpDesign caliRectoModern();

} // namespace sm::amp::designs
