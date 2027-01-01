// The camera on foot (runtime/sbc_camera.cpp): the right stick's two ways, each swapped on request.
#pragma once

#include "bozo/context.h"

#include <cstdint>

namespace sbc::camera
{
    // The camera's read of the right stick (native site 0x139938): its two axes, each negated when its option is on.
    bool site(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t pc);
}
