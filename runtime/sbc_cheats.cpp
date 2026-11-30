// Steambot Chronicles' cheats (sbc_cheats.h). The ELF is stripped: the fields are named from the code that uses them.
//
// - The Trotmobiles: four machine slots of 0xa360 bytes from 0x58f6a0, their pointers at 0x58f690 [4], the player's at
//   0x58f660 (0x1e95c0 / 0x1e9570 index them, 0x1eec50 the damage: *(0x58f690 + 4 n) + 0x54 -= damage, floored at 0).
//   Each holds (maximum, current) floats: HP +0x50 / +0x54, fuel +0x5c / +0x60, boost +0x64 / +0x68 (338 / 640 / 50 for
//   Vanilla's first Trotmobile; the PS2 raw codes 2058F6F0 / F700 / F708 agree).
// - The money: the int at 0x587408 (Money 99,999,999's raw code 20587408); the stomach at 0x587404 (3 sated).
// - The characters: 0x1d7920 (id) returns *(0x58f640 + 4 id) for an id under 7, the player's (Vanilla's) being id 0;
//   a character's position is its +0x10 (x, y, z, 1; y grows downward), set at its creation from the map's place
//   (SetChrPlayer 0x1576a0 -> 0x1d7540 -> 0x1e43b0).
// - One-hit kills: every machine but the player's keeps HP 1 (when it has an HP maximum): the next hit takes it to 0 and
//   the game's own damage code and defeat follow.
#include "sbc_cheats.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace sbc::cheats
{
    namespace
    {
        constexpr uint32_t kStomach = 0x587404, kMoneyAt = 0x587408;
        constexpr uint32_t kPlayerMachine = 0x58f660, kMachines = 0x58f690, kMachineCount = 4;
        constexpr uint32_t kHpMax = 0x50, kHp = 0x54, kFuelMax = 0x5c, kFuel = 0x60, kBoostMax = 0x64, kBoost = 0x68;
        constexpr uint32_t kCharacters = 0x58f640; // ids 0..6; 0 the player
        constexpr uint32_t kPosition = 0x10;
        // The character's copies of its position (all equal in play; +0x330 / +0x350 the step before).
        constexpr uint32_t kPositionCopies[] = {0x10, 0x270, 0x2b0, 0x2d0, 0x330, 0x350, 0x440, 0x800, 0x840, 0x860};
        constexpr int32_t kSated = 3;

        bool fromEnvironment(const char *name)
        {
            const char *e = std::getenv(name);
            return e && *e && *e != '0';
        }

        std::atomic<bool> g_on[static_cast<int>(Cheat::Count)] = {
            fromEnvironment("SBC_CHEAT_HEALTH"), fromEnvironment("SBC_CHEAT_FUEL"),  fromEnvironment("SBC_CHEAT_BOOST"),
            fromEnvironment("SBC_CHEAT_MONEY"),  fromEnvironment("SBC_CHEAT_FULL"),  fromEnvironment("SBC_CHEAT_KILLS")};

        std::mutex g_lock; // the status and the bookmarks, between the game's thread and the window's
        Status g_status;
        std::array<std::array<float, 3>, kPositionSlots> g_saved{};
        std::array<bool, kPositionSlots> g_hasSaved{};
        std::atomic<int> g_saveRequest{-1}, g_loadRequest{-1};
        std::string g_positionStatus;

        uint32_t pointerAt(const uint8_t *ram, uint32_t a)
        {
            uint32_t v;
            std::memcpy(&v, ram + a, 4);
            v &= 0x1FFFFFFu;
            return v >= 0x100000u && v < 0x2000000u - 0x1000u ? v : 0u;
        }
        float readFloat(const uint8_t *ram, uint32_t a)
        {
            float v;
            std::memcpy(&v, ram + a, 4);
            return std::isfinite(v) ? v : 0.0f;
        }
        void writeFloat(uint8_t *ram, uint32_t a, float v) { std::memcpy(ram + a, &v, 4); }
        int32_t readInt(const uint8_t *ram, uint32_t a)
        {
            int32_t v;
            std::memcpy(&v, ram + a, 4);
            return v;
        }

        // A (maximum, current) pair kept full.
        void fill(uint8_t *ram, uint32_t machine, uint32_t maxAt, uint32_t at)
        {
            const float most = readFloat(ram, machine + maxAt);
            if (most > 0 && readFloat(ram, machine + at) < most)
                writeFloat(ram, machine + at, most);
        }

        void setPositionStatus(const std::string &s)
        {
            g_positionStatus = s;
            std::printf("[sbc:cheats] %s\n", s.c_str());
        }

        // SBC_CHEAT_SAVE_AT=<frame> / SBC_CHEAT_LOAD_AT=<frame>: bookmark 1 saved / restored at that frame (tests).
        uint64_t frameFromEnvironment(const char *name)
        {
            const char *e = std::getenv(name);
            return e ? std::strtoull(e, nullptr, 0) : 0;
        }
    } // namespace

    bool enabled(Cheat cheat) { return g_on[static_cast<int>(cheat)].load(std::memory_order_relaxed); }
    void setEnabled(Cheat cheat, bool on) { g_on[static_cast<int>(cheat)].store(on, std::memory_order_relaxed); }

    Status status()
    {
        std::lock_guard<std::mutex> lock(g_lock);
        return g_status;
    }

    void requestSavePosition(int slot)
    {
        if (slot >= 0 && slot < kPositionSlots)
            g_saveRequest.store(slot, std::memory_order_relaxed);
    }
    void requestLoadPosition(int slot)
    {
        if (slot >= 0 && slot < kPositionSlots)
            g_loadRequest.store(slot, std::memory_order_relaxed);
    }
    bool hasSavedPosition(int slot)
    {
        std::lock_guard<std::mutex> lock(g_lock);
        return slot >= 0 && slot < kPositionSlots && g_hasSaved[slot];
    }
    std::string positionStatus()
    {
        std::lock_guard<std::mutex> lock(g_lock);
        return g_positionStatus;
    }

    void apply(uint8_t *ram, uint64_t frame)
    {
        static const uint64_t saveAt = frameFromEnvironment("SBC_CHEAT_SAVE_AT"), loadAt = frameFromEnvironment("SBC_CHEAT_LOAD_AT");
        if (saveAt && frame == saveAt)
            requestSavePosition(0);
        if (loadAt && frame == loadAt)
            requestLoadPosition(0);

        const uint32_t player = pointerAt(ram, kPlayerMachine);
        const bool machineReady = player && readFloat(ram, player + kHpMax) > 0;
        if (machineReady)
        {
            if (enabled(Cheat::InfiniteHealth))
                fill(ram, player, kHpMax, kHp);
            if (enabled(Cheat::InfiniteFuel))
                fill(ram, player, kFuelMax, kFuel);
            if (enabled(Cheat::InfiniteBoost))
                fill(ram, player, kBoostMax, kBoost);
            if (enabled(Cheat::OneHitKills))
                for (uint32_t k = 0; k < kMachineCount; ++k)
                {
                    const uint32_t m = pointerAt(ram, kMachines + 4 * k);
                    if (m && m != player && readFloat(ram, m + kHpMax) > 0 && readFloat(ram, m + kHp) > 1.0f)
                        writeFloat(ram, m + kHp, 1.0f);
                }
            if (enabled(Cheat::InfiniteMoney) && readInt(ram, kMoneyAt) != kMoney)
                std::memcpy(ram + kMoneyAt, &kMoney, 4);
            if (enabled(Cheat::NeverHungry) && readInt(ram, kStomach) != kSated)
                std::memcpy(ram + kStomach, &kSated, 4);
        }

        // The player character (Vanilla on foot): its position, the bookmarks.
        const uint32_t vanilla = pointerAt(ram, kCharacters);
        const bool hasPosition = vanilla && readFloat(ram, vanilla + kPosition + 12) == 1.0f;
        std::lock_guard<std::mutex> lock(g_lock);
        if (const int slot = g_saveRequest.exchange(-1, std::memory_order_relaxed); slot >= 0)
        {
            if (hasPosition)
            {
                for (int c = 0; c < 3; ++c)
                    g_saved[slot][c] = readFloat(ram, vanilla + kPosition + 4 * c);
                g_hasSaved[slot] = true;
                char text[128];
                std::snprintf(text, sizeof text, "bookmark %d saved: %.2f, %.2f, %.2f (frame %llu)", slot + 1, g_saved[slot][0],
                              g_saved[slot][1], g_saved[slot][2], static_cast<unsigned long long>(frame));
                setPositionStatus(text);
            }
            else
                setPositionStatus("no player to bookmark (not in play)");
        }
        if (const int slot = g_loadRequest.exchange(-1, std::memory_order_relaxed); slot >= 0)
        {
            if (hasPosition && g_hasSaved[slot])
            {
                // Every copy the character keeps (its position, the coordinate block's, the place's, the last step's).
                for (uint32_t at : kPositionCopies)
                    for (int c = 0; c < 3; ++c)
                        writeFloat(ram, vanilla + at + 4 * c, g_saved[slot][c]);
                char text[128];
                std::snprintf(text, sizeof text, "moved to bookmark %d: %.2f, %.2f, %.2f (frame %llu)", slot + 1, g_saved[slot][0],
                              g_saved[slot][1], g_saved[slot][2], static_cast<unsigned long long>(frame));
                setPositionStatus(text);
            }
            else
                setPositionStatus(hasPosition ? "that bookmark is empty" : "no player to move (not in play)");
        }

        g_status.ready = machineReady;
        if (machineReady)
        {
            g_status.hp = readFloat(ram, player + kHp);
            g_status.hpMax = readFloat(ram, player + kHpMax);
            g_status.fuel = readFloat(ram, player + kFuel);
            g_status.fuelMax = readFloat(ram, player + kFuelMax);
            g_status.boost = readFloat(ram, player + kBoost);
            g_status.boostMax = readFloat(ram, player + kBoostMax);
            g_status.money = readInt(ram, kMoneyAt);
            g_status.stomach = readInt(ram, kStomach);
        }
        g_status.hasPosition = hasPosition;
        if (hasPosition)
        {
            g_status.x = readFloat(ram, vanilla + kPosition);
            g_status.y = readFloat(ram, vanilla + kPosition + 4);
            g_status.z = readFloat(ram, vanilla + kPosition + 8);
        }
    }
} // namespace sbc::cheats
