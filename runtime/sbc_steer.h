// The Trotmobile's steering (runtime/sbc_steer.cpp): the game's own, a stick for each side of the machine, or simple
// steering, the left stick alone (up / down drives, left / right turns): options::kSimpleSteering.
#pragma once

#include "bozo/context.h"

#include <cstdint>

namespace sbc::steer
{
    // The machine's reads of the sticks (native sites 0x21b18c, 0x21be48, 0x21d548): the four axes replaced.
    bool site(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t pc);
}
