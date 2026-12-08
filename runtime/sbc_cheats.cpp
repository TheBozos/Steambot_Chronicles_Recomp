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
#include <vector>

namespace sbc::cheats
{
    namespace
    {
        constexpr uint32_t kStomach = 0x587404, kMoneyAt = 0x587408;
        constexpr uint32_t kStoryFlags = 0x5662f0; // a bit per flag (0x117710 tests, 0x117940 sets)
        constexpr uint32_t kPeriod = 0x58bd10;     // the time of day (0x1ab9b0 advances it, 0x1ab9f0 sets it)
        // The stage (StageSet 0x12db80: area, sub-map, entrance) and the request the main loop takes (0x12dbd0's flag,
        // read by 0x10d420, which switches the game to mode 7 and the stage load 0x1312d0).
        constexpr uint32_t kStageArea = 0x57c170, kStageSub = 0x57c178, kStageEntry = 0x57c180, kStageRequest = 0x57c2e8;
        std::atomic<int> g_warpArea{-1}, g_warpSub{0}, g_warpEntry{0};
        constexpr uint32_t kPlayerMachine = 0x58f660, kMachines = 0x58f690, kMachineCount = 4;
        constexpr uint32_t kHpMax = 0x50, kHp = 0x54, kFuelMax = 0x5c, kFuel = 0x60, kBoostMax = 0x64, kBoost = 0x68;
        constexpr uint32_t kCharacters = 0x58f640; // ids 0..6; 0 the player
        constexpr uint32_t kEnemies = 0x58a170, kEnemyCount = 0x58a158, kEnemySize = 0x4d0, kRamSize = 0x2000000;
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

        // The walk (SBC_CHEAT_WALK_AT): the stick angle walkStick pushes (0 up, pi / 2 right), set on the game thread
        // and read there by the pad.
        std::atomic<bool> g_walking{false};
        std::atomic<float> g_walkAngle{0.0f}, g_walkPush{1.0f};

        float wrapAngle(float a)
        {
            constexpr float kPi = 3.14159265f;
            while (a > kPi)
                a -= 2 * kPi;
            while (a < -kPi)
                a += 2 * kPi;
            return a;
        }

        // One frame of the walk. His step this frame (the angle atan2(dx, dz), as his facing) came from the stick angle
        // pushed before it: step = s * angle + offset, with s +1 or -1 (the camera's handedness) and the offset its
        // turn. Both mappings are kept, each corrected by the step, and the one that predicted the steps best steers.
        void stepWalk(const char *spec, const uint8_t *ram, uint32_t vanilla, bool hasPosition, uint64_t frame)
        {
            static bool parsed = false;
            static unsigned long long start = 0;
            static std::vector<std::array<float, 2>> points;
            static size_t next = 0;
            static uint64_t since = 0;
            static bool stepped = false;
            static float lastX = 0, lastZ = 0, pushed = 0;
            static float offset[2] = {0, 0}, error[2] = {0.5f, 0.6f};
            if (!parsed)
            {
                parsed = true;
                start = std::strtoull(spec, nullptr, 10);
                for (const char *p = std::strchr(spec, ':'); p && *p;)
                {
                    float x = 0, z = 0;
                    if (std::sscanf(p, ":%f:%f", &x, &z) != 2)
                        break;
                    points.push_back({x, z});
                    p = std::strchr(p + 1, ':');
                    p = p ? std::strchr(p + 1, ':') : nullptr;
                }
            }
            if (frame < start || next >= points.size() || !hasPosition)
            {
                g_walking = false;
                stepped = false;
                return;
            }
            const float x = readFloat(ram, vanilla + kPosition), z = readFloat(ram, vanilla + kPosition + 8);
            if (stepped)
            {
                const float dx = x - lastX, dz = z - lastZ;
                if (std::hypot(dx, dz) > 0.005f)
                {
                    const float step = std::atan2(dx, dz);
                    for (int h = 0; h < 2; ++h)
                    {
                        const float s = h == 0 ? 1.0f : -1.0f;
                        const float miss = wrapAngle(step - (s * pushed + offset[h]));
                        error[h] = 0.85f * error[h] + 0.15f * std::fabs(miss);
                        offset[h] = wrapAngle(offset[h] + 0.3f * miss);
                    }
                }
            }
            if (since == 0)
                since = frame;
            const auto &to = points[next];
            const float distance = std::hypot(to[0] - x, to[1] - z);
            // Held still for 90 frames (a wall, a kerb, a talk): near the point counts as reached, else the walk ends.
            static float stillX = 0, stillZ = 0;
            static uint64_t stillFrame = 0;
            if (std::hypot(x - stillX, z - stillZ) > 0.1f || stillFrame == 0)
            {
                stillX = x;
                stillZ = z;
                stillFrame = frame;
            }
            const bool still = frame - stillFrame > 90;
            if (still && distance >= 1.5f)
            {
                std::printf("[sbc:walk] stopped short of point %zu (%.2f, %.2f) at %.2f, %.2f (frame %llu); walk ended\n",
                            next, to[0], to[1], x, z, static_cast<unsigned long long>(frame));
                next = points.size();
                g_walking = false;
                return;
            }
            if (distance < 0.4f || still)
            {
                std::printf("[sbc:walk] reached point %zu (%.2f, %.2f) at %.2f, %.2f, frame %llu\n", next, to[0], to[1], x,
                            z, static_cast<unsigned long long>(frame));
                since = frame;
                stillFrame = frame;
                if (++next >= points.size())
                {
                    g_walking = false;
                    stepped = false;
                    return;
                }
            }
            else if (frame - since > 1800)
            {
                std::printf("[sbc:walk] stuck short of point %zu (%.2f, %.2f) at %.2f, %.2f (frame %llu); walk ended\n",
                            next, to[0], to[1], x, z, static_cast<unsigned long long>(frame));
                next = points.size();
                g_walking = false;
                return;
            }
            const auto &target = points[next];
            const int h = error[0] <= error[1] ? 0 : 1;
            const float s = h == 0 ? 1.0f : -1.0f;
            const float heading = std::atan2(target[0] - x, target[1] - z);
            pushed = wrapAngle(s * (heading - offset[h]));
            g_walkAngle = pushed;
            g_walkPush = std::hypot(target[0] - x, target[1] - z) < 1.0f ? 0.6f : 1.0f;
            g_walking = true;
            stepped = true;
            lastX = x;
            lastZ = z;
            if (frame % 60 == 0)
                std::printf("[sbc:walk] frame %llu at %.2f, %.2f, %.1f to point %zu, mapping %+.0f %.2f (miss %.2f / %.2f)\n",
                            static_cast<unsigned long long>(frame), x, z, distance, next, s, offset[h], error[0], error[1]);
        }

        // The drive (SBC_CHEAT_DRIVE_AT): the two sticks' push up (-1 to 1, up positive), tank steering.
        std::atomic<bool> g_driving{false};
        std::atomic<float> g_driveLeft{0.0f}, g_driveRight{0.0f};
        std::atomic<uint16_t> g_driveButtons{0}; // a chase's punches and dash (bozo::libs::PadButton bits)
        constexpr uint16_t kL2 = 1u << 8, kR2 = 1u << 9, kL1 = 1u << 10, kR1 = 1u << 11;

        // One frame of the drive: the player's Trotmobile (its position +0xf80, its heading +0xf94) steered through the
        // points. Its way (atan2(dx, dz) of a frame's move) is the heading (plus a small offset, learnt while it moves);
        // left up with right down raises the heading. Far off the way it turns in place, a little off it arcs (one
        // stick up), else both sticks up.
        void stepDrive(const char *spec, const uint8_t *ram, uint64_t frame)
        {
            static bool parsed = false;
            static unsigned long long start = 0;
            static std::vector<std::array<float, 2>> points;
            static size_t next = 0;
            static uint64_t since = 0, stillFrame = 0;
            static float lastX = 0, lastZ = 0, stillX = 0, stillZ = 0, stillHeading = 0, offset = 0;
            static bool moved = false, chase = false, chaseField = false;
            if (!parsed)
            {
                parsed = true;
                start = std::strtoull(spec, nullptr, 10);
                // "<frame>:chase": the target is the nearest other machine with HP left, followed every frame.
                // "<frame>:chasefield": the nearest of the field's enemies in use with HP left instead (a boss on the
                // airship's deck is one of those, not a machine slot).
                const char *colon = std::strchr(spec, ':');
                chase = colon && std::strncmp(colon + 1, "chase", 5) == 0;
                chaseField = colon && std::strncmp(colon + 1, "chasefield", 10) == 0;
                if (chase)
                    points.push_back({0.0f, 0.0f});
                for (const char *p = std::strchr(spec, ':'); p && *p;)
                {
                    float x = 0, z = 0;
                    if (std::sscanf(p, ":%f:%f", &x, &z) != 2)
                        break;
                    points.push_back({x, z});
                    p = std::strchr(p + 1, ':');
                    p = p ? std::strchr(p + 1, ':') : nullptr;
                }
            }
            const uint32_t machine = pointerAt(ram, kPlayerMachine);
            if (frame < start || next >= points.size() || !machine)
            {
                g_driving = false;
                return;
            }
            const float x = readFloat(ram, machine + 0xf80), z = readFloat(ram, machine + 0xf88);
            const float heading = readFloat(ram, machine + 0xf94);
            // Only a free move teaches: one sliding along a wall goes another way than the heading, and slower.
            if (moved && std::hypot(x - lastX, z - lastZ) > 0.2f)
            {
                const float miss = wrapAngle(std::atan2(x - lastX, z - lastZ) - heading - offset);
                if (std::fabs(miss) < 0.3f)
                    offset = wrapAngle(offset + 0.2f * miss);
            }
            if (since == 0)
                since = frame;
            if (std::hypot(x - stillX, z - stillZ) > 0.3f || std::fabs(wrapAngle(heading - stillHeading)) > 0.1f ||
                stillFrame == 0)
            {
                stillX = x;
                stillZ = z;
                stillHeading = heading;
                stillFrame = frame;
            }
            if (chase)
            {
                float best = 1e9f;
                bool found = false;
                // The field's enemies: records of kEnemySize from *(kEnemies), +0 in use, HP maximum / current at +0x14 /
                // +0x18, the position at +0xb0 (a deck boss leaves that zero and keeps it at +0xf0).
                if (chaseField)
                {
                    const uint32_t enemies = pointerAt(ram, kEnemies);
                    const int32_t count = readInt(ram, kEnemyCount);
                    for (int32_t k = 0; enemies && k < count && k < 256; ++k)
                    {
                        const uint32_t e = enemies + kEnemySize * static_cast<uint32_t>(k);
                        if (e + kEnemySize >= kRamSize || !ram[e] || readFloat(ram, e + 0x18) <= 0 ||
                            readFloat(ram, e + 0x14) > 5000.0f) // the airship itself (9999) is no target
                            continue;
                        uint32_t at = e + 0xb0;
                        if (readFloat(ram, at) == 0 && readFloat(ram, at + 8) == 0)
                            at = e + 0xf0;
                        const float mx = readFloat(ram, at), mz = readFloat(ram, at + 8);
                        const float d = std::hypot(mx - x, mz - z);
                        if ((mx != 0 || mz != 0) && d < best)
                        {
                            best = d;
                            points[0] = {mx, mz};
                            found = true;
                        }
                    }
                }
                for (uint32_t k = 0; !chaseField && k < kMachineCount; ++k)
                {
                    const uint32_t m = pointerAt(ram, kMachines + 4 * k);
                    if (!m || m == machine || readFloat(ram, m + kHpMax) <= 0 || readFloat(ram, m + kHp) <= 0)
                        continue;
                    const float mx = readFloat(ram, m + 0xf80), mz = readFloat(ram, m + 0xf88);
                    if (mx == 0 && mz == 0)
                        continue;
                    const float d = std::hypot(mx - x, mz - z);
                    if (d < best)
                    {
                        best = d;
                        points[0] = {mx, mz};
                        found = true;
                    }
                }
                if (!found)
                {
                    g_driving = false;
                    return;
                }
                // In reach (a punch's about 4.5): face it, else close in; never "reached", never given up.
                const float aim = wrapAngle(std::atan2(points[0][0] - x, points[0][1] - z) - heading - offset);
                float left = 1.0f, right = 1.0f;
                if (std::fabs(aim) > 0.6f || (best < 3.5f && std::fabs(aim) > 0.25f))
                {
                    left = aim > 0 ? 1.0f : -1.0f;
                    right = -left;
                }
                else if (best < 3.5f)
                    left = right = 0.0f;
                else if (std::fabs(aim) > 0.12f)
                    (aim > 0 ? right : left) = 0.0f;
                if (best >= 3.5f && frame - stillFrame > 45 && frame - stillFrame <= 75)
                    left = right = -1.0f;
                if (best < 3.5f)
                    stillFrame = frame;
                // In reach and in front: L1 and R1 in turn (6 frames each); far off and straight ahead: the dash.
                uint16_t buttons = 0;
                if (best < 4.5f && std::fabs(aim) < 0.5f && frame % 12 < 6)
                    buttons = (frame / 12) % 2 ? kR1 : kL1;
                else if (best > 8.0f && std::fabs(aim) < 0.3f)
                    buttons = kL2 | kR2;
                g_driveButtons = buttons;
                g_driveLeft = left;
                g_driveRight = right;
                g_driving = true;
                moved = best >= 3.5f;
                lastX = x;
                lastZ = z;
                if (frame % 60 == 0)
                    std::printf("[sbc:drive] frame %llu chasing (%.1f, %.1f) from %.1f, %.1f: %.1f away, aim %.2f\n",
                                static_cast<unsigned long long>(frame), points[0][0], points[0][1], x, z, best, aim);
                return;
            }
            const auto &to = points[next];
            const float distance = std::hypot(to[0] - x, to[1] - z);
            if (distance < 3.0f)
            {
                std::printf("[sbc:drive] reached point %zu (%.1f, %.1f) at %.1f, %.1f, frame %llu\n", next, to[0], to[1], x,
                            z, static_cast<unsigned long long>(frame));
                since = frame;
                stillFrame = frame;
                if (++next >= points.size())
                {
                    g_driving = false;
                    return;
                }
            }
            else if (frame - stillFrame > 240 || frame - since > 3600)
            {
                std::printf("[sbc:drive] stopped short of point %zu (%.1f, %.1f) at %.1f, %.1f (frame %llu); drive ended\n",
                            next, to[0], to[1], x, z, static_cast<unsigned long long>(frame));
                next = points.size();
                g_driving = false;
                return;
            }
            const auto &target = points[next];
            const float error = wrapAngle(std::atan2(target[0] - x, target[1] - z) - heading - offset);
            float left = 1.0f, right = 1.0f;
            if (std::fabs(error) > 0.6f)
            {
                left = error > 0 ? 1.0f : -1.0f;
                right = -left;
            }
            else if (std::fabs(error) > 0.12f)
                (error > 0 ? right : left) = 0.0f;
            // Wedged (against a wall, a turn blocked): back off a little, then try again.
            if (frame - stillFrame > 45 && frame - stillFrame <= 75)
                left = right = -1.0f;
            g_driveLeft = left;
            g_driveRight = right;
            g_driving = true;
            moved = true;
            lastX = x;
            lastZ = z;
            if (frame % 60 == 0)
                std::printf("[sbc:drive] frame %llu at %.1f, %.1f, %.1f (%.1f from point %zu), heading %.2f, way offset "
                            "%.2f, error %.2f\n",
                            static_cast<unsigned long long>(frame), x, readFloat(ram, machine + 0xf84), z, distance, next,
                            heading, offset, error);
        }
    } // namespace

    bool walkStick(uint8_t &lx, uint8_t &ly, uint8_t &rx, uint8_t &ry, uint16_t &buttons)
    {
        if (g_driving)
        {
            const auto stick = [](float up) { return static_cast<uint8_t>(std::lround(128.0f - 127.0f * up)); };
            lx = rx = 128;
            ly = stick(g_driveLeft);
            ry = stick(g_driveRight);
            buttons |= g_driveButtons;
            return true;
        }
        if (!g_walking)
            return false;
        const float a = g_walkAngle, push = 127.0f * g_walkPush;
        lx = static_cast<uint8_t>(std::lround(128.0f + push * std::sin(a)));
        ly = static_cast<uint8_t>(std::lround(128.0f - push * std::cos(a)));
        return true;
    }

    // Every map on the disc (M_<area>_<map>; area 10 has no map file). The names: what each one shows at its entrance 0
    // (warps from the beach, every one loading into play); Seagull Beach and Neuhafen are the game's own. Left out: M_19_02
    // (warped to from the story's opening it does not fit in memory: the game's pools come out empty and its map script
    // never starts, docs/RECOMP_NOTES.md).
    const Destination kDestinations[] = {
        {1, 1, "Seagull Beach"},
        {2, 1, "Country road with a windmill"},
        {3, 1, "Town street (bus stop)"},
        {3, 2, "Indoor arena"},
        {3, 3, "Canal street"},
        {3, 4, "Room with a window"},
        {4, 1, "Canyon road"},
        {5, 1, "Open plain"},
        {6, 1, "Walled yard"},
        {7, 1, "Night road by a train"},
        {8, 1, "Industrial yard"},
        {9, 1, "City street at night"},
        {9, 2, "Rooftop"},
        {9, 3, "Room"},
        {11, 1, "Tunnel"},
        {12, 1, "Pit stop"},
        {13, 1, "Brick square"},
        {14, 1, "Neuhafen"},
        {14, 2, "Neuhafen: arena"},
        {14, 3, "Neuhafen: kitchen"},
        {15, 1, "Tree-lined road"},
        {16, 1, "Paved plaza"},
        {16, 2, "Street"},
        {17, 1, "Forest"},
        {18, 1, "Mine entrance"},
        {19, 1, "Farmland"},
        {19, 3, "Seafront with a lighthouse"},
        {20, 1, "Hills by a lake"},
        {21, 1, "Area 21"},
        {22, 1, "River bank"},
        {23, 1, "Cave lake"},
        {24, 1, "Hangar"},
        {25, 1, "Workshop"},
    };
    const size_t kDestinationCount = sizeof kDestinations / sizeof kDestinations[0];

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
    void requestWarp(int area, int subMap, int entrance)
    {
        g_warpSub.store(subMap, std::memory_order_relaxed);
        g_warpEntry.store(entrance, std::memory_order_relaxed);
        g_warpArea.store(area, std::memory_order_relaxed);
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
        // SBC_RAND_SEED=<hex>: rand()'s state (newlib's 64-bit next, *(0x4844c0) + 0xa8 = 0x484278) set to that value at
        // every frame end, as a PCSX2 cheat can (patch=1 writes it each vsync): M_21_01's vault draws its rooms with
        // rand() the frame the map is built, so the two sides build the same vault only from the same state.
        if (static const char *e = std::getenv("SBC_RAND_SEED"); e)
        {
            const uint64_t seed = std::strtoull(e, nullptr, 16);
            std::memcpy(ram + 0x484278, &seed, 8);
        }
        // SBC_TRACE_ENTRANCES=1: a map's entrances (the 0x40-byte records at *(0x57c1a8) the stage matches its
        // entrance against, 0x12fac0; +0xa negative ends them) each time the stage changes.
        if (static const bool entrances = std::getenv("SBC_TRACE_ENTRANCES") != nullptr; entrances)
        {
            static uint32_t last = ~0u;
            const uint32_t list = pointerAt(ram, 0x57c1a8);
            int32_t area, sub, entry;
            std::memcpy(&area, ram + kStageArea, 4);
            std::memcpy(&sub, ram + kStageSub, 4);
            std::memcpy(&entry, ram + kStageEntry, 4);
            const uint32_t key = static_cast<uint32_t>(area * 100 + sub) ^ list << 8;
            if (list && key != last)
            {
                last = key;
                // The places (0x12f380 matches the entrance against +0xe; a negative +0xe ends them).
                uint32_t count = 0;
                for (uint32_t at = list; count < 4096 && at + 0x40 < 0x2000000u; at += 0x40, ++count)
                {
                    int16_t id;
                    std::memcpy(&id, ram + at + 0xe, 2);
                    if (id < 0)
                        break;
                }
                std::printf("[sbc:cheats] area %d map %d entrance %d (frame %llu): %u places%c", area, sub, entry,
                            static_cast<unsigned long long>(frame), count, 10);
                // Their ids and positions (the entrances a warp can name).
                for (uint32_t i = 0; i < count && i < 64; ++i)
                {
                    const uint32_t at = list + i * 0x40u;
                    int16_t id;
                    float p[3];
                    std::memcpy(&id, ram + at + 0xe, 2);
                    std::memcpy(p, ram + at + 0x10, sizeof p);
                    std::printf("[sbc:cheats]   place %u: id %d at (%.0f, %.0f, %.0f)%c", i, id, p[0], p[1], p[2], 10);
                }
            }
        }
        // SBC_WARP_OPENING=<area>:<sub-map>:<entrance>: New Game's first stage (the beach's opening, area 1 entrance 10)
        // made that one instead, as PCSX2's reference cheat does it (tools/pcsx2/warp_opening.pnach): the same start on
        // both for comparisons.
        if (static const char *e = std::getenv("SBC_WARP_OPENING"); e)
        {
            int32_t area, entry;
            std::memcpy(&area, ram + kStageArea, 4);
            std::memcpy(&entry, ram + kStageEntry, 4);
            int to[3];
            if (area == 1 && entry == 10 && std::sscanf(e, "%d:%d:%d", &to[0], &to[1], &to[2]) == 3)
            {
                std::memcpy(ram + kStageArea, &to[0], 4);
                std::memcpy(ram + kStageSub, &to[1], 4);
                std::memcpy(ram + kStageEntry, &to[2], 4);
                std::printf("[sbc:cheats] the opening's stage made area %d, map %d, entrance %d (frame %llu)\n", to[0], to[1],
                            to[2], static_cast<unsigned long long>(frame));
            }
        }
        // SBC_WARP=<frame>:<area>:<sub-map>:<entrance>: a warp requested at that frame (tests).
        // Several, comma-separated.
        if (static const char *e = std::getenv("SBC_WARP"); e)
            for (const char *p = e; p && *p;)
            {
                unsigned long long at = 0;
                int area = 0, sub = 0, entry = 0;
                if (std::sscanf(p, "%llu:%d:%d:%d", &at, &area, &sub, &entry) == 4 && frame == at)
                    requestWarp(area, sub, entry);
                p = std::strchr(p, ',');
                if (p)
                    ++p;
            }
        if (const int area = g_warpArea.load(std::memory_order_relaxed); area >= 0)
        {
            const uint32_t sub = static_cast<uint32_t>(g_warpSub.load()), entry = static_cast<uint32_t>(g_warpEntry.load());
            int32_t request;
            std::memcpy(&request, ram + kStageRequest, 4);
            if (request == 0 && (pointerAt(ram, kCharacters) || pointerAt(ram, kPlayerMachine))) // on foot or riding
            {
                const uint32_t a = static_cast<uint32_t>(area);
                std::memcpy(ram + kStageArea, &a, 4);
                std::memcpy(ram + kStageSub, &sub, 4);
                std::memcpy(ram + kStageEntry, &entry, 4);
                const int32_t one = 1;
                std::memcpy(ram + kStageRequest, &one, 4);
                g_warpArea.store(-1, std::memory_order_relaxed);
                std::lock_guard<std::mutex> lock(g_lock);
                char text[128];
                std::snprintf(text, sizeof text, "warping to area %d, map %u, entrance %u (frame %llu)", area, sub, entry,
                              static_cast<unsigned long long>(frame));
                setPositionStatus(text);
            }
        }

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
            // The field's enemies (the bandits' machines, not in the machine slots): *(0x58a158) records of 0x4d0 bytes
            // from *(0x58a170) (0x180c80 finds one by its group, the short at +0x52), +0 in use, HP maximum / current
            // floats at +0x14 / +0x18 (1550 for the plateau's bandits).
            if (enabled(Cheat::OneHitKills))
            {
                const uint32_t enemies = pointerAt(ram, kEnemies);
                const int32_t count = readInt(ram, kEnemyCount);
                for (int32_t k = 0; enemies && k < count && k < 256; ++k)
                {
                    const uint32_t e = enemies + kEnemySize * static_cast<uint32_t>(k);
                    // A record held at 9999 (the airship in chapter 10, set so by its script) is scenery, left as is.
                    if (e + kEnemySize < kRamSize && ram[e] && readFloat(ram, e + 0x14) > 0 &&
                        readFloat(ram, e + 0x14) < 5000.0f && readFloat(ram, e + 0x18) > 1.0f)
                        writeFloat(ram, e + 0x18, 1.0f);
                }
            }
            // SBC_TRACE_ENEMIES=<n> (tests): every n frames, the player's machine and the field's enemies in use (list
            // index, position at +0xb0); where they go shows which ground joins which.
            if (static const int every = std::getenv("SBC_TRACE_ENEMIES") ? std::atoi(std::getenv("SBC_TRACE_ENEMIES")) : 0;
                every > 0 && frame % static_cast<unsigned>(every) == 0)
            {
                std::printf("[sbc:enemies] %llu me %.1f %.1f %.1f", static_cast<unsigned long long>(frame),
                            readFloat(ram, player + 0xf80), readFloat(ram, player + 0xf84), readFloat(ram, player + 0xf88));
                const uint32_t enemies = pointerAt(ram, kEnemies);
                const int32_t count = readInt(ram, kEnemyCount);
                for (int32_t k = 0; enemies && k < count && k < 256; ++k)
                {
                    const uint32_t e = enemies + kEnemySize * static_cast<uint32_t>(k);
                    if (e + kEnemySize < kRamSize && ram[e])
                        std::printf(" | %d %.1f %.1f %.1f", k, readFloat(ram, e + 0xb0), readFloat(ram, e + 0xb4),
                                    readFloat(ram, e + 0xb8));
                }
                std::printf("\n");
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
        // SBC_CHEAT_BESIDE_TROTMOBILE_AT=<frame>[:dx:dz] (tests): Vanilla put beside the player's Trotmobile at that frame,
        // dx / dz from it (default 0, 2), where its menu (Board Trotmobile, Save Data: 0x1cedc0 opens 0x27a2c0 with CROSS)
        // is reached. The machine's position is at +0xf80 (0x1ebb20 finds its parking object from there).
        if (static const char *e = std::getenv("SBC_CHEAT_BESIDE_TROTMOBILE_AT"); e && hasPosition)
        {
            unsigned long long at = 0;
            float dx = 0.0f, dz = 2.0f;
            std::sscanf(e, "%llu:%f:%f", &at, &dx, &dz);
            if (const uint32_t own = pointerAt(ram, kPlayerMachine); frame == at && own)
            {
                const float x = readFloat(ram, own + 0xf80) + dx, y = readFloat(ram, own + 0xf84),
                            z = readFloat(ram, own + 0xf88) + dz;
                for (uint32_t c : kPositionCopies)
                {
                    writeFloat(ram, vanilla + c, x);
                    writeFloat(ram, vanilla + c + 4, y);
                    writeFloat(ram, vanilla + c + 8, z);
                }
                char text[128];
                std::snprintf(text, sizeof text, "moved beside the Trotmobile: %.2f, %.2f, %.2f (frame %llu)", x, y, z,
                              static_cast<unsigned long long>(frame));
                setPositionStatus(text);
            }
        }
        // SBC_CHEAT_TELEPORT_AT=<frame>:<x>:<y>:<z>[:<facing>] (tests): Vanilla on foot moved to that point at that frame,
        // every copy of his position as a bookmark's, and turned to the facing if one is given (radians, his heading
        // (sin, cos) in x, z; the copies are the ones a held facing shows in RAM). Several, comma-separated.
        if (static const char *e = std::getenv("SBC_CHEAT_TELEPORT_AT"); e && hasPosition)
            for (const char *p = e; p && *p;)
            {
                unsigned long long at = 0;
                float to[3] = {}, facing = 0.0f;
                const int fields = std::sscanf(p, "%llu:%f:%f:%f:%f", &at, &to[0], &to[1], &to[2], &facing);
                if (fields >= 4 && frame == at)
                {
                    for (uint32_t c : kPositionCopies)
                        for (int k = 0; k < 3; ++k)
                            writeFloat(ram, vanilla + c + 4 * k, to[k]);
                    if (fields == 5)
                    {
                        static constexpr uint32_t kFacingCopies[] = {0x24, 0x2c4, 0x344, 0x364, 0x854};
                        static constexpr uint32_t kFacingGlobals[] = {0x57c560, 0x590574, 0x5905f4, 0x590614,
                                                                      0x590634, 0x5906c0, 0x5e2624, 0x5e2af4};
                        for (uint32_t c : kFacingCopies)
                            writeFloat(ram, vanilla + c, facing);
                        for (uint32_t a : kFacingGlobals)
                            writeFloat(ram, a, facing);
                    }
                    char text[128];
                    std::snprintf(text, sizeof text, "teleported: %.2f, %.2f, %.2f (frame %llu)", to[0], to[1], to[2],
                                  static_cast<unsigned long long>(frame));
                    setPositionStatus(text);
                    std::printf("[sbc:cheats] %s\n", text);
                }
                p = std::strchr(p, ',');
                if (p)
                    ++p;
            }
        // SBC_CHEAT_FLAG_AT=<frame>:<flag> (tests): a story flag set at that frame, the bit 0x117940 sets (byte
        // 0x5662f0 + flag / 8, bit flag % 8), e.g. a bandit group's "beaten" flag; a negative flag clears it.
        // Several, comma-separated.
        if (static const char *e = std::getenv("SBC_CHEAT_FLAG_AT"); e)
            for (const char *p = e; p && *p;)
            {
                unsigned long long at = 0;
                int signedFlag = 0;
                if (std::sscanf(p, "%llu:%d", &at, &signedFlag) == 2 && frame == at && signedFlag > -10000 &&
                    signedFlag < 10000)
                {
                    // A negative flag clears it instead (replaying a scene that already set its flag).
                    const unsigned flag = static_cast<unsigned>(signedFlag < 0 ? -signedFlag : signedFlag);
                    const uint8_t bit = static_cast<uint8_t>(1u << (flag % 8));
                    if (signedFlag < 0)
                        ram[kStoryFlags + flag / 8] &= static_cast<uint8_t>(~bit);
                    else
                        ram[kStoryFlags + flag / 8] |= bit;
                    std::printf("[sbc:cheats] flag %u %s (frame %llu)\n", flag, signedFlag < 0 ? "cleared" : "set",
                                static_cast<unsigned long long>(frame));
                }
                p = std::strchr(p, ',');
                if (p)
                    ++p;
            }
        // SBC_CHEAT_DEFEAT_AT=<frame>:<index> (tests): the field enemy at that list index (as SBC_TRACE_ENEMIES numbers
        // them) brought to HP 0 at that frame; the game's own code sees the defeat and plays what follows. For an enemy
        // the machine's arms cannot reach (Eurydika's E171, Dudley on his tower, wants a missile arm). Several,
        // comma-separated.
        if (static const char *e = std::getenv("SBC_CHEAT_DEFEAT_AT"); e)
            for (const char *p = e; p && *p;)
            {
                unsigned long long at = 0;
                int index = -1;
                if (std::sscanf(p, "%llu:%d", &at, &index) == 2 && frame == at && index >= 0 && index < 256)
                {
                    const uint32_t enemies = pointerAt(ram, kEnemies);
                    const uint32_t foe = enemies + kEnemySize * static_cast<uint32_t>(index);
                    if (enemies && index < readInt(ram, kEnemyCount) && foe + kEnemySize < kRamSize &&
                        readFloat(ram, foe + 0x14) > 0)
                    {
                        writeFloat(ram, foe + 0x18, 0.0f);
                        std::printf("[sbc:cheats] enemy %d defeated (frame %llu)\n", index,
                                    static_cast<unsigned long long>(frame));
                    }
                }
                p = std::strchr(p, ',');
                if (p)
                    ++p;
            }
        // SBC_CHEAT_PERIOD=<0..3> (tests): the time of day held every frame (0 morning, 1 day, 2 evening, 3 night), as
        // a PCSX2 cheat's constant write does: the same lighting on both for a reference.
        if (static const char *e = std::getenv("SBC_CHEAT_PERIOD"); e && *e >= '0' && *e <= '3' && !e[1])
        {
            const uint32_t period = static_cast<uint32_t>(*e - '0');
            std::memcpy(ram + kPeriod, &period, 4);
        }
        // SBC_CHEAT_WALK_AT=<frame>:<x>:<z>[:<x>:<z>...] (tests): from that frame Vanilla walks to each point in turn by
        // the left stick (walkStick), as a player would; the sections load as he crosses their edges, which a teleport
        // skips. The stick is camera-relative and the camera changes on its own, so the stick-to-world mapping (a turn,
        // and which way round) is learnt from his steps each frame.
        if (static const char *e = std::getenv("SBC_CHEAT_WALK_AT"); e)
            stepWalk(e, ram, vanilla, hasPosition, frame);
        // SBC_CHEAT_DRIVE_AT=<frame>:<x>:<z>[:<x>:<z>...] (tests): the player's Trotmobile, ridden in the field, driven
        // through those points with both sticks (stepDrive).
        if (static const char *e = std::getenv("SBC_CHEAT_DRIVE_AT"); e)
            stepDrive(e, ram, frame);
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
        std::memcpy(&g_status.area, ram + kStageArea, 4);
        std::memcpy(&g_status.subMap, ram + kStageSub, 4);
        std::memcpy(&g_status.entrance, ram + kStageEntry, 4);
        if (hasPosition)
        {
            g_status.x = readFloat(ram, vanilla + kPosition);
            g_status.y = readFloat(ram, vanilla + kPosition + 4);
            g_status.z = readFloat(ram, vanilla + kPosition + 8);
        }
    }
} // namespace sbc::cheats
