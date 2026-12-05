// Steambot Chronicles' cheats: toggles the player sets in the window's Cheats tab (F2, runtime/app/sbc_cheats_ui.cpp)
// or, for runs without a window, from the environment (SBC_CHEAT_HEALTH=1, SBC_CHEAT_FUEL=1, SBC_CHEAT_BOOST=1,
// SBC_CHEAT_MONEY=1, SBC_CHEAT_FULL=1, SBC_CHEAT_KILLS=1). Applied on the game's thread at each frame's end.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sbc::cheats
{
    enum class Cheat
    {
        InfiniteHealth, // the Trotmobile's HP kept at its maximum
        InfiniteFuel,   // its fuel kept at its maximum
        InfiniteBoost,  // its boost kept at its maximum
        InfiniteMoney,  // the money kept at kMoney
        NeverHungry,    // Vanilla's stomach kept at "sated"
        OneHitKills,    // the other Trotmobiles' HP kept at 1: the next hit takes it to 0 (the game's own defeat)
        Count,
    };
    bool enabled(Cheat cheat);
    void setEnabled(Cheat cheat, bool on);
    constexpr int32_t kMoney = 9999999;

    // What the tab shows: the player's Trotmobile (HP, fuel, boost: current / maximum), the money, the stomach, and
    // whether the game has set them up yet.
    struct Status
    {
        bool ready = false;
        float hp = 0, hpMax = 0, fuel = 0, fuelMax = 0, boost = 0, boostMax = 0;
        int32_t money = 0, stomach = 0;
        float x = 0, y = 0, z = 0;
        bool hasPosition = false;
        int area = 0, subMap = 0, entrance = 0; // the stage (StageSet's numbers)
    };
    // The maps a warp can take (the disc's M_<area>_<map>.BIN; area 10 has no map file): area, map, a name.
    struct Destination
    {
        int area, subMap;
        const char *name;
    };
    extern const Destination kDestinations[];
    extern const size_t kDestinationCount;
    Status status();

    // Position bookmarks: the player's place in the current area, saved and restored (the same area only).
    void requestSavePosition(int slot);
    void requestLoadPosition(int slot);
    bool hasSavedPosition(int slot);
    std::string positionStatus();
    constexpr int kPositionSlots = 4;

    // A warp to another map: the game's own stage change (area 1-25, its sub-map, an entrance of that map), made at the
    // next frame in play.
    void requestWarp(int area, int subMap, int entrance);

    // Once a frame, on the game thread (the frame boundary): the enabled cheats' writes to the game's state.
    void apply(uint8_t *ram, uint64_t frame);
    // The sticks a walk (SBC_CHEAT_WALK_AT: the left one) or a drive (SBC_CHEAT_DRIVE_AT: both; "<frame>:chase"
    // follows the nearest other machine, and adds its punches and dash to `buttons`, PadButton bits) pushes now; false
    // when none is under way (the sticks left as they were).
    bool walkStick(uint8_t &lx, uint8_t &ly, uint8_t &rx, uint8_t &ry, uint16_t &buttons);
    // The window's Cheats tab (only in the window build).
    void registerMenu();
} // namespace sbc::cheats
