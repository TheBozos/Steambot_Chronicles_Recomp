// The Trotmobile's steering (runtime/sbc_steer.cpp): the game's own, a stick for each side of the machine, or simple
// steering, the left stick alone (up / down drives, left / right turns).
#pragma once

#include "bozo/context.h"

#include <cstdint>



namespace sbc::steer
{
    bool simple();
    // Set from the pause menu or the settings window; kept in the player's file (useFile) when there is one.
    void setSimple(bool on);
    // The player's file, <user folder>/steambot.ini: read now, written by setSimple. A run that plays nobody's game (a
    // hidden window, a pad script) has none unless PS2X_USER_DIR names a folder, and keeps the original steering unless SBC_SIMPLE_STEERING=1.
    void useFile();
    // The machine's reads of the sticks (native sites 0x21b18c, 0x21be48, 0x21d548): the four axes replaced.
    bool site(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t pc);
    // The settings window's Game tab (only in the window build).
    void registerMenu();
}
