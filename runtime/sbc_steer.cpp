// The Trotmobile's steering. The machine's control loops read the two sticks as a tank's: each is one of eight
// directions, and the pair picks the move (0x21d460 on the ground, measured on the vision ranch at 30 frames a second):
//   both one way         runs that way without turning (0.40 units a frame): forward, back, or a sidestep
//   one up, one down     turns in place, towards the stick that is down (4.6 degrees a frame)
//   one up, one sideways runs in an arc (0.32 units and 2.3 degrees a frame); one down, one sideways, backwards
// Simple steering gives the machine the pair that does what the left stick points at, so its speeds, its dash (L2) and
// its jump (R2) stay the game's. The right stick moves it without turning (both sticks that way: the sidestep, which
// the left stick alone would lose). Only the machine's own reads change: the pad stays as it is for everything else
// (on foot, the menus, the towns' destination list, the cameras). docs/RECOMP_NOTES.md, "The Trotmobile's steering".
#include "sbc_steer.h"
#include "sbc_options.h"
#include "sbc_port.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sbc::steer
{
    namespace
    {
        constexpr uint32_t kFlight = 0x21b18cu, kAir = 0x21be48u, kGround = 0x21d548u; // the sites

        struct Stick
        {
            int32_t x = 0, y = 0; // -128 to 127: right and down positive
        };
        // The game leaves a stick pushed less than 64 alone (x * x + y * y < 0x1001).
        bool pushed(const Stick &s) { return s.x * s.x + s.y * s.y >= 0x1001; }

        // The eight directions, clockwise from up, and the pair of them that each direction of the left stick stands
        // for on the ground. Right turns right going backwards too.
        enum Way { N, NE, E, SE, S, SW, W, NW };
        constexpr Way kPairs[8][2] = {{N, N}, {N, E}, {N, S}, {W, S}, {S, S}, {S, E}, {S, N}, {W, N}};

        Way wayOf(const Stick &s)
        {
            const double eighths = std::atan2(double(s.x), double(-s.y)) / 0.7853981633974483;
            return static_cast<Way>((static_cast<int>(std::lround(eighths)) + 8) % 8);
        }
        // A stick pushed `push` far one of the four straight ways.
        Stick stick(Way way, int32_t push)
        {
            return {way == E ? push : way == W ? -push : 0, way == S ? push : way == N ? -push : 0};
        }

        void steer(Stick &left, Stick &right, bool flying)
        {
            if (pushed(right))
                left = right;
            else if (!pushed(left))
                return;
            else if (flying)
                right = left; // the flying machine answers the sticks together: a turn is both sideways
            else
            {
                const double length = std::hypot(double(left.x), double(left.y));
                const int32_t push = std::min(127, static_cast<int32_t>(std::lround(length)));
                const Way way = wayOf(left);
                left = stick(kPairs[way][0], push);
                right = stick(kPairs[way][1], push);
            }
        }
    } // namespace

    // Before the instruction after the reads; the instruction then runs as it is.
    bool site(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t pc)
    {
        const bool traced = SBC_ENV("SBC_TRACE_STEERING") != nullptr;
        const bool on = options::get(options::kSimpleSteering) != 0;
        if (!on && !traced)
            return false;
        const auto word = [&](uint32_t address) { return rdram + (address & 0x1FFFFFCu); };
        const auto read = [&](uint32_t address) { int32_t v; std::memcpy(&v, word(address), 4); return v; };
        const auto readFloat = [&](uint32_t address) { float v; std::memcpy(&v, word(address), 4); return v; };
        const uint32_t machine = ctx->r[20].uw[0];
        // +4 the machine's driver: 0 and 1 the pads, 2 and up the game's own (0x2cb1f0 made its sticks).
        const int32_t driver = read(machine + 4);
        Stick left, right;
        const uint32_t at = ctx->r[29].uw[0] + (pc == kFlight ? 0x80u : 0xe0u); // right y, right x, left y, left x
        if (pc == kAir)
            left = {ctx->r[19].sw[0], ctx->r[18].sw[0]}, right = {ctx->r[21].sw[0], ctx->r[22].sw[0]};
        else
            left = {read(at + 12), read(at + 8)}, right = {read(at + 4), read(at)};
        const Stick wasLeft = left, wasRight = right;
        if (on && driver < 2)
        {
            steer(left, right, pc == kFlight);
            if (pc == kAir)
            {
                ctx->r[19].sd[0] = left.x;
                ctx->r[18].sd[0] = left.y;
                ctx->r[21].sd[0] = right.x;
                ctx->r[22].sd[0] = right.y;
            }
            else
            {
                const int32_t words[4] = {right.y, right.x, left.y, left.x};
                for (uint32_t k = 0; k < 4; ++k)
                    std::memcpy(word(at + 4 * k), &words[k], 4);
            }
        }
        if (traced)
            std::printf("[sbc:steer] %llu %x driver %d pad %d,%d %d,%d as %d,%d %d,%d mode %d state %d at %.3f %.3f %.3f "
                        "heading %.4f\n",
                        static_cast<unsigned long long>(render::frames()), pc, driver, wasLeft.x, wasLeft.y, wasRight.x,
                        wasRight.y, left.x, left.y, right.x, right.y, read(machine + 0xbc), read(machine + 0x88) & 0xffff,
                        readFloat(machine + 0xf80), readFloat(machine + 0xf84), readFloat(machine + 0xf88),
                        readFloat(machine + 0xf94));
        return false;
    }
} // namespace sbc::steer
