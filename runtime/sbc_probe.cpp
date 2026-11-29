// Probes (a development tool): native sites at the first instruction of the game's 2D, texture and TIM2 functions
// that count each call and run the instruction as it is (they return false). SBC_PROBE=<frame>: the calls counted from
// that frame on, printed at the end of the run (which of the game's own draw functions a screen uses).
#include "sbc_port.h"
#include "bozo/port.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace sbc::probe
{
    namespace
    {
        std::map<uint32_t, uint64_t> g_counts;
        uint64_t g_from = ~0ull;
    } // namespace

    // SBC_DUMP_SPRITES=1: at g2dSpriteSetPkt (0x222780), each texture's records once: the sprite (a0, 0x50 bytes), its
    // texture descriptor (+0x40), the TEXimage (TexGetTEXimage's table at gp-0x7cc0) and its transfer packets.
    void dumpSprite(uint8_t *ram, const R5900Context *ctx)
    {
        static std::set<int> seen;
        auto rd32 = [&](uint32_t a) { uint32_t v; std::memcpy(&v, ram + (a & 0x1FFFFFFu), 4); return v; };
        auto bytes = [&](const char *what, uint32_t a, uint32_t n) {
            std::printf("[sbc:dump] %s %08x:", what, a);
            for (uint32_t i = 0; i < n; i += 4)
                std::printf("%s%08x", i % 32 ? " " : "\n[sbc:dump]   ", rd32(a + i));
            std::printf("\n");
        };
        const uint32_t sprite = ctx->r[4].uw[0], desc = rd32(sprite + 0x40);
        const int16_t id = static_cast<int16_t>(rd32(desc) & 0xFFFF);
        if (!seen.insert(id).second)
            return;
        const uint32_t gp = ctx->r[28].uw[0];
        bytes("sprite", sprite, 0x50);
        bytes("desc", desc, 0x10);
        if (id < 0 || id >= static_cast<int32_t>(rd32(gp - 0x7cccu)))
            return;
        const uint32_t image = rd32(rd32(gp - 0x7cc0u) + 4u * static_cast<uint32_t>(id));
        bytes("teximage", image, 0x80);
        if (rd32(image))
            bytes("level0 packet", rd32(image), 0xc0);
        if (rd32(image + 0x10))
            bytes("clut packet", rd32(image + 0x10), 0x80);
    }

    bool site(uint8_t *ram, R5900Context *ctx, Runtime *rt, uint32_t pc)
    {
        if (pc == 0x222780u)
            if (static const bool dump = std::getenv("SBC_DUMP_SPRITES") != nullptr; dump)
                dumpSprite(ram, ctx);
        static const bool on = [] {
            if (const char *e = std::getenv("SBC_PROBE"))
                g_from = std::strtoull(e, nullptr, 0);
            return std::getenv("SBC_PROBE") != nullptr;
        }();
        if (!on)
            return false;
        switch (pc)
        {
            case 0x00221170u: // native site: probe 0x221170 (counted, then run)
            case 0x00221210u: // native site: probe 0x221210 (counted, then run)
            case 0x00221260u: // native site: probe 0x221260 (counted, then run)
            case 0x002213a0u: // native site: probe 0x2213a0 (counted, then run)
            case 0x002215c4u: // native site: probe 0x2215c0 (counted, then run)
            case 0x002215f4u: // native site: probe 0x2215f0 (counted, then run)
            case 0x00221620u: // native site: probe 0x221620 (counted, then run)
            case 0x00221664u: // native site: probe 0x221660 (counted, then run)
            case 0x00221674u: // native site: probe 0x221670 (counted, then run)
            case 0x00221680u: // native site: probe 0x221680 (counted, then run)
            case 0x00221740u: // native site: probe 0x221740 (counted, then run)
            case 0x00221870u: // native site: probe 0x221870 (counted, then run)
            case 0x00222010u: // native site: probe 0x222010 (counted, then run)
            case 0x00222150u: // native site: probe 0x222150 (counted, then run)
            case 0x002222a0u: // native site: probe 0x2222a0 (counted, then run)
            case 0x002223f0u: // native site: probe 0x2223f0 (counted, then run)
            case 0x002224b4u: // native site: probe 0x2224b0 (counted, then run)
            case 0x002224c0u: // native site: probe 0x2224c0 (counted, then run)
            case 0x00222590u: // native site: probe 0x222590 (counted, then run)
            case 0x002226b4u: // native site: probe 0x2226b0 (counted, then run)
            case 0x00222780u: // native site: probe 0x222780 (counted, then run)
            case 0x002229e0u: // native site: probe 0x2229e0 (counted, then run)
            case 0x00222aa0u: // native site: probe 0x222aa0 (counted, then run)
            case 0x00222b90u: // native site: probe 0x222b90 (counted, then run)
            case 0x00222c80u: // native site: probe 0x222c80 (counted, then run)
            case 0x00222d70u: // native site: probe 0x222d70 (counted, then run)
            case 0x00223030u: // native site: probe 0x223030 (counted, then run)
            case 0x00223170u: // native site: probe 0x223170 (counted, then run)
            case 0x00223270u: // native site: probe 0x223270 (counted, then run)
            case 0x00223370u: // native site: probe 0x223370 (counted, then run)
            case 0x00223500u: // native site: probe 0x223500 (counted, then run)
            case 0x00223690u: // native site: probe 0x223690 (counted, then run)
            case 0x002236f0u: // native site: probe 0x2236f0 (counted, then run)
            case 0x00223ae0u: // native site: probe 0x223ae0 (counted, then run)
            case 0x00223c60u: // native site: probe 0x223c60 (counted, then run)
            case 0x00223db0u: // native site: probe 0x223db0 (counted, then run)
            case 0x00224020u: // native site: probe 0x224020 (counted, then run)
            case 0x00224130u: // native site: probe 0x224130 (counted, then run)
            case 0x00224530u: // native site: probe 0x224530 (counted, then run)
            case 0x002245a0u: // native site: probe 0x2245a0 (counted, then run)
            case 0x002245e4u: // native site: probe 0x2245e0 (counted, then run)
            case 0x002245f0u: // native site: probe 0x2245f0 (counted, then run)
            case 0x002248e0u: // native site: probe 0x2248e0 (counted, then run)
            case 0x00224ad0u: // native site: probe 0x224ad0 (counted, then run)
            case 0x00224ae0u: // native site: probe 0x224ae0 (counted, then run)
            case 0x00224b40u: // native site: probe 0x224b40 (counted, then run)
            case 0x00225180u: // native site: probe 0x225180 (counted, then run)
            case 0x00225190u: // native site: probe 0x225190 (counted, then run)
            case 0x002251a0u: // native site: probe 0x2251a0 (counted, then run)
            case 0x002251d0u: // native site: probe 0x2251d0 (counted, then run)
            case 0x00225210u: // native site: probe 0x225210 (counted, then run)
            case 0x00225230u: // native site: probe 0x225230 (counted, then run)
            case 0x002252a0u: // native site: probe 0x2252a0 (counted, then run)
            case 0x002252b0u: // native site: probe 0x2252b0 (counted, then run)
            case 0x00225310u: // native site: probe 0x225310 (counted, then run)
            case 0x00225330u: // native site: probe 0x225330 (counted, then run)
            case 0x00225370u: // native site: probe 0x225370 (counted, then run)
            case 0x00225380u: // native site: probe 0x225380 (counted, then run)
            case 0x002253b0u: // native site: probe 0x2253b0 (counted, then run)
            case 0x002253c0u: // native site: probe 0x2253c0 (counted, then run)
            case 0x002253d0u: // native site: probe 0x2253d0 (counted, then run)
            case 0x00225550u: // native site: probe 0x225550 (counted, then run)
            case 0x002257b0u: // native site: probe 0x2257b0 (counted, then run)
            case 0x00225840u: // native site: probe 0x225840 (counted, then run)
            case 0x002258a0u: // native site: probe 0x2258a0 (counted, then run)
            case 0x00225910u: // native site: probe 0x225910 (counted, then run)
            case 0x00225920u: // native site: probe 0x225920 (counted, then run)
            case 0x00225940u: // native site: probe 0x225940 (counted, then run)
            case 0x00225960u: // native site: probe 0x225960 (counted, then run)
            case 0x00260a80u: // native site: probe 0x260a80 (counted, then run)
            case 0x00260bc0u: // native site: probe 0x260bc0 (counted, then run)
            case 0x00260c00u: // native site: probe 0x260c00 (counted, then run)
            case 0x00260ca0u: // native site: probe 0x260ca0 (counted, then run)
            case 0x00260da4u: // native site: probe 0x260da0 (counted, then run)
            case 0x00260db4u: // native site: probe 0x260db0 (counted, then run)
            case 0x00260dc4u: // native site: probe 0x260dc0 (counted, then run)
            case 0x00260dd0u: // native site: probe 0x260dd0 (counted, then run)
            case 0x00260f10u: // native site: probe 0x260f10 (counted, then run)
            case 0x00261130u: // native site: probe 0x261130 (counted, then run)
            case 0x00261350u: // native site: probe 0x261350 (counted, then run)
            case 0x00261470u: // native site: probe 0x261470 (counted, then run)
            case 0x00261570u: // native site: probe 0x261570 (counted, then run)
            case 0x00261580u: // native site: probe 0x261580 (counted, then run)
            case 0x00261590u: // native site: probe 0x261590 (counted, then run)
            case 0x00261610u: // native site: probe 0x261610 (counted, then run)
            case 0x002616a0u: // native site: probe 0x2616a0 (counted, then run)
            case 0x00261710u: // native site: probe 0x261710 (counted, then run)
            case 0x00261a14u: // native site: probe 0x261a10 (counted, then run)
            case 0x00261a20u: // native site: probe 0x261a20 (counted, then run)
            case 0x00261cd0u: // native site: probe 0x261cd0 (counted, then run)
            case 0x00261fb0u: // native site: probe 0x261fb0 (counted, then run)
            case 0x002621c0u: // native site: probe 0x2621c0 (counted, then run)
            case 0x00262240u: // native site: probe 0x262240 (counted, then run)
            case 0x002622d4u: // native site: probe 0x2622d0 (counted, then run)
            case 0x002622e0u: // native site: probe 0x2622e0 (counted, then run)
            case 0x00262340u: // native site: probe 0x262340 (counted, then run)
            case 0x00262350u: // native site: probe 0x262350 (counted, then run)
            case 0x00262360u: // native site: probe 0x262360 (counted, then run)
            case 0x002623c0u: // native site: probe 0x2623c0 (counted, then run)
            case 0x00262550u: // native site: probe 0x262550 (counted, then run)
            case 0x002625b0u: // native site: probe 0x2625b0 (counted, then run)
            case 0x002626d4u: // native site: probe 0x2626d0 (counted, then run)
            case 0x00262720u: // native site: probe 0x262720 (counted, then run)
            case 0x002627b0u: // native site: probe 0x2627b0 (counted, then run)
            case 0x00262840u: // native site: probe 0x262840 (counted, then run)
            case 0x002628b0u: // native site: probe 0x2628b0 (counted, then run)
            case 0x00262920u: // native site: probe 0x262920 (counted, then run)
            case 0x002629a0u: // native site: probe 0x2629a0 (counted, then run)
            case 0x00262a20u: // native site: probe 0x262a20 (counted, then run)
            case 0x00262aa4u: // native site: probe 0x262aa0 (counted, then run)
            case 0x00262b50u: // native site: probe 0x262b50 (counted, then run)
            case 0x00262bf0u: // native site: probe 0x262bf0 (counted, then run)
            case 0x00262c70u: // native site: probe 0x262c70 (counted, then run)
            case 0x00262ce0u: // native site: probe 0x262ce0 (counted, then run)
            case 0x0026af00u: // native site: probe 0x26af00 (counted, then run)
            case 0x0026b4c0u: // native site: probe 0x26b4c0 (counted, then run)
            if (render::frames() >= g_from)
                ++g_counts[pc];
            return false;
        default: return false;
        }
        (void)rt;
    }

    void report()
    {
        for (const auto &[pc, n] : g_counts)
            std::printf("[sbc:probe] %08x %llu\n", pc, static_cast<unsigned long long>(n));
    }
} // namespace sbc::probe
