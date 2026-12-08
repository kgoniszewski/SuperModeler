// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "sm/core/AudioTypes.h"

namespace sm
{

/**
 * Base class of every block in the signal chain (amp, cab, delay, EQ...).
 *
 * Threading contract:
 *  - prepare() and reset() run on a non-audio thread while the block is not processing.
 *  - process() runs on the audio thread: no allocation, no locks, no I/O.
 */
class Block
{
public:
    virtual ~Block() = default;

    virtual void prepare(const ProcessSpec& spec) = 0;
    virtual void reset() = 0;
    virtual void process(AudioView audio) noexcept = 0;
};

} // namespace sm
