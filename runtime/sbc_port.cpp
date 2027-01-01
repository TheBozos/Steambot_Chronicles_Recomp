// Steambot Chronicles' native port boundary. No hardware execution or interpreter fallback.
//
// Overrides: each registerFunction(0x...) below is listed for bozo-externals by tools/sbc_overrides_list.py, so a direct
// call in the generated code reaches the port's function. Native instruction sites: each `case 0x...u: // native site`
// line is listed as a "native 0xADDR" external: the instruction is replaced by the handler, inline.
// docs/RECOMP_NOTES.md says why each one is there.
#include "sbc_port.h"
#include "sbc_steer.h"
#include "sbc_camera.h"
#include "bozo/ee/dispatcher.h"
#include "bozo/libs/guest.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace sbc
{
    namespace
    {
        bozo::libs::Libraries *gLibraries = nullptr;

        // The file system's calls (sceOpen, sceCdSearchFile): the engine's own answer; SBC_TRACE_FILES=1 prints each
        // one's path and result.
        template <const char *Name> void traceFile(uint8_t *, R5900Context *ctx, Runtime *rt)
        {
            const bozo::libs::Function *f = gLibraries ? gLibraries->find(Name) : nullptr;
            bozo::libs::Guest g(*rt, ctx);
            const bool search = std::strcmp(Name, "sceCdSearchFile") == 0;
            const std::string path = g.string(search ? g.arg(1) : g.arg(0));
            const uint32_t ra = ctx->r[31].uw[0];
            if (f)
                f->handler(*gLibraries, g);
            static const bool on = std::getenv("SBC_TRACE_FILES") != nullptr;
            if (on)
                std::printf("[sbc:file] %s(\"%s\") = %d (from %x)\n", Name, path.c_str(), ctx->r[2].sw[0], ra);
            ctx->pc = ra;
        }
        [[maybe_unused]] constexpr char kSceOpen[] = "sceOpen", kSceCdSearchFile[] = "sceCdSearchFile";

        [[maybe_unused]] void returnZero(uint8_t *, R5900Context *ctx, Runtime *)
        {
            ctx->r[2].ud[0] = 0;
            ctx->pc = ctx->r[31].uw[0];
        }

        // The movie player (0x271390: Sony's sample, threads 0x2711b0 reading and demuxing, 0x273390 decoding) plays
        // each movie to its end (runtime/sbc_movie.cpp shows the pictures); SBC_SKIP_MOVIES=1 skips them: its caller
        // (the scene 0x143010) uses no result (docs/RECOMP_NOTES.md, "Movies").
        void skipMovie(uint8_t *, R5900Context *ctx, Runtime *)
        {
            static const bool trace = std::getenv("SBC_TRACE_MOVIES") != nullptr;
            if (trace)
                std::printf("[sbc:movie] skipped (from %x)\n", ctx->r[31].uw[0]);
            ctx->r[2].ud[0] = 0;
            ctx->pc = ctx->r[31].uw[0];
        }

        // The area title card ("- Egret Brook, Downstream -" and its lines; 0x2de000, its state at 0x631fc0: +0 shown,
        // +0xc 1 up / 2 fading out, +0x14 the newest line, +0x18 the lines' fade, +0x3c its settings, +8 of them the
        // lines) is up while the area loads: the loading mode (0x10d4a0) asks 0x130d50 each frame whether the load is
        // done (*(0x57c2c8) == 0), then starts play, whose start script ends the card. On the PS2 the load takes about
        // 8.7 s and the text types out first; the port loads in under 2 s and the card went after two lines (and the
        // arrival scene with it). Natively the load counts as done once the card's text is out too: its last line shown
        // and faded in (+0x18 + 4i reaching 1; the game's own test 0x2de190 waits a line's time more, where PCSX2's card
        // goes with the last line). SBC_FAST_CARDS=1: play as soon as loaded.
        uint32_t rdWord(const uint8_t *ram, uint32_t a)
        {
            uint32_t v;
            std::memcpy(&v, ram + (a & 0x1FFFFFFu), 4);
            return v;
        }

        bool cardTextOut(const uint8_t *ram)
        {
            if (ram[0x631fc0u] == 0 || rdWord(ram, 0x631fccu) != 1)
                return true;
            const uint32_t lines = rdWord(ram, rdWord(ram, 0x631ffcu) + 8u);
            uint32_t count = 0;
            while (lines && count < 8 && rdWord(ram, lines + count * 4u) != 0)
                ++count;
            if (count == 0)
                return true;
            float fade;
            std::memcpy(&fade, ram + 0x631fd8u + (count - 1) * 4u, 4);
            return rdWord(ram, 0x631fd4u) >= count - 1 && fade >= 1.0f;
        }

        void loadDone(uint8_t *rdram, R5900Context *ctx, Runtime *)
        {
            static const bool fast = std::getenv("SBC_FAST_CARDS") != nullptr;
            const bool loaded = rdWord(rdram, 0x57c2c8u) == 0;
            const bool done = loaded && (fast || cardTextOut(rdram));
            static bool held = false;
            if (SBC_ENV("SBC_TRACE_CARD") && held != (loaded && !done))
                std::printf("[sbc:card] frame %llu: %s\n", static_cast<unsigned long long>(render::frames()),
                            held ? "the card's text is out, play starts" : "loaded; play waits for the card's text");
            held = loaded && !done;
            ctx->r[2].ud[0] = done ? 1u : 0u;
            ctx->pc = ctx->r[31].uw[0];
        }

        bool nativeInstruction(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t pc)
        {
            switch (pc)
            {
            case 0x0025f0dcu: // native site: sw a0,-0x7000(v1): VIF1 CHCR = 0x145, the frame's chain (sbc_render.cpp)
                return render::kick(rdram, ctx, rt);
            // The graphics registers the game's own code touches (sbc_render.cpp registerSite): no DMAC, VIF or GS.
            case 0x0025f09cu: // native site: sw zero,-0x6fe0(v0): the kick's D1_QWC
            case 0x0025f0a4u: // native site: sw v1,-0x6fd0(v0): the kick's D1_TADR
            case 0x00264438u: // native site: sd v1,0x1000(v0): CSR = 2 (FINISH cleared) before the kick
            case 0x002644ccu: // native site: ld v1,0x1000(v0): CSR in the vblank handler (FIELD)
            case 0x0026471cu: // native site: ld v1,0x1000(v0): CSR in the GS handler (FINISH)
            case 0x0026479cu: // native site: sd v1,0x1000(v0): CSR = 2 in the GS handler
            case 0x0026f494u: // native site: ld a0,0x1000(v0): CSR (FIELD)
            case 0x002633ccu: // native site: lw a0,(s0): D2_CHCR before the draw environment's sceDmaSend (0x263060)
            case 0x002633e4u: // native site: sw v0,(s0): D2_CHCR (TTE off)
            case 0x00264be0u: // native site: lw a0,(s1): D2_CHCR before the clear's sceDmaSend
            case 0x00264bf8u: // native site: sw v0,(s1): D2_CHCR (TTE off)
            // The display mode functions (0x263790, 0x263b34, 0x263ec4): PMODE, DISPFB1/2, DISPLAY1/2, EXTWRITE.
            case 0x00263790u: // native site: sd a0,(v1): PMODE
            case 0x002637a8u: // native site: sd a0,0x90(v1): DISPFB2
            case 0x002637ccu: // native site: sd a1,0xa0(v1): DISPLAY2
            case 0x002637d4u: // native site: sd a1,0x70(v1): DISPFB1
            case 0x002637d8u: // native site: sd a0,0x80(v1): DISPLAY1
            case 0x002637dcu: // native site: sd zero,0xd0(v1): EXTWRITE
            case 0x00263b34u: // native site: sd: PMODE
            case 0x00263b4cu: // native site: sd: DISPFB2
            case 0x00263b70u: // native site: sd: DISPLAY2
            case 0x00263b78u: // native site: sd: DISPFB1
            case 0x00263b7cu: // native site: sd: DISPLAY1
            case 0x00263b80u: // native site: sd: EXTWRITE
            case 0x00263ec4u: // native site: sd: PMODE
            case 0x00263edcu: // native site: sd: DISPFB2
            case 0x00263f00u: // native site: sd: DISPLAY2
            case 0x00263f08u: // native site: sd: DISPFB1
            case 0x00263f0cu: // native site: sd: DISPLAY1
            case 0x00263f10u: // native site: sd: EXTWRITE
                return render::registerSite(rdram, ctx, rt, pc);
            case 0x00238a90u: // native site: addiu sp,sp,-0x110, the type-72 prelight's lit bake (a trace)
                return draw3d::bakeSite(rdram, ctx, rt, pc);
            case 0x00238c80u: // native site: ld ra,0xa0(sp), the lit bake's end (a trace)
                return draw3d::bakeEndSite(rdram, ctx, rt, pc);
            case 0x001af6a0u: // native site: addiu sp,sp,-0xb0, ScrnEffHueAdd's first instruction (the haze's place)
                return draw3d::hazeSite(rdram, ctx, rt, pc);
            case 0x0011ce20u: // native site: addiu a0,zero,0xa before 0x11c8a0's 0x265290 call, the shadow volumes' darkening (a2 its colour)
                return draw3d::shadowSite(rdram, ctx, rt, pc);
            case 0x0010aea0u: // native site: addiu sp,sp,-0x60, the particle sprite's first instruction (a2 the particle, a3 its screen position)
                return draw3d::particleSite(rdram, ctx, rt, pc);
            case 0x0010ad48u: // native site: move a0,v0 in the particle list 0x10abb0: the group's TEXimage (v0)
                return draw3d::particleImageSite(rdram, ctx, rt, pc);
            case 0x0012b400u: // native site: addiu sp,sp,-0x150, the depth of field's sprite (a0 its parameters, t0 the Z plane)
                return draw3d::focusSite(rdram, ctx, rt, pc);
            case 0x0025ec40u: // native site: addiu sp,sp,-0x10, DmaBeginPacket's first instruction (a bucket switch)
                return draw3d::bucketSite(rdram, ctx, rt, pc);
            case 0x00238d80u: // native site: lw v0,-0x7c60(gp) in the IMD type-32 material driver (s0 the primitive)
                return draw3d::colourMaterialSite(rdram, ctx, rt, pc);
            case 0x0011d1ecu: // native site: lqc2 vf8,0x80(s0) in the map objects' loop 0x11d130, before its distance test (a trace)
                return draw3d::objectCullSite(rdram, ctx, rt, pc);
            case 0x002390fcu: // native site: lw v0,-0x7c60(gp) in the IMD type-33 material driver: its TEXimage (s1)
                return draw3d::materialSite(rdram, ctx, rt, pc);
            case 0x0023a898u: // native site: lw a0,-0x7d5c(gp) in the IMD type-88 driver, after its bone matrices (0x23aea0)
                return draw3d::skinnedSite(rdram, ctx, rt, pc);
            case 0x0013eec0u: // native site: lw v1,0x1b4(s5) in the water plane's draw 0x13ed10, after its TexGetTEXimage
                return draw3d::waterImageSite(rdram, ctx, rt, pc);
            case 0x0013f1fcu: // native site: lw v0,0x44c(sp) in 0x13ed10, its material and lights staged
                return draw3d::waterSite(rdram, ctx, rt, pc);
            case 0x0038badcu: // native site: after the HiWater draw 0x38b8f0's TexGetTEXimage / TexLoadImagePacket (s5)
                return draw3d::hiWaterImageSite(rdram, ctx, rt, pc);
            case 0x0038bf44u: // native site: lw v0,(s0) in 0x38b8f0, the HiWater sheet's matrix, material and lights staged
                return draw3d::hiWaterSite(rdram, ctx, rt, pc);
            case 0x0023bc28u: // native site: lw v1,-0x7d5c(gp) in the IMD type-100 driver, after its morph set-up (0x23c0b0)
                return draw3d::morphSite(rdram, ctx, rt, pc);
            case 0x00301e70u: // native site: addiu sp,sp,-0x110, the town minimap's build (its sprites into textures 27, 28)
            case 0x0030238cu: // native site: ld ra,0x90(sp), the minimap build's end (both of its paths)
                return draw2d::minimapSite(rdram, ctx, rt, pc);
            case 0x002629a0u: // native site: dsll v1,a1,0x10, FRAME_1's set-up (a3 its FBMSK)
            case 0x00262aacu: // native site: dsll v1,a1,1, TEST_1's set-up past its ZTE branch (t0 DATE, t1 DATM)
                return draw2d::gsStateSite(rdram, ctx, rt, pc);
            case 0x002837b0u: // native site: addiu sp,sp,-0x20, the frame preview's copy (0x632d0c's; a0 its object)
                return draw2d::offscreenCopySite(rdram, ctx, rt, pc);
            case 0x0025fb40u: // native site: lwc1 f3,(a3) in the camera matrices 0x25fb30: the clip window's half width (widescreen)
                return wide::projectionSite(rdram, ctx, rt, pc);
            case 0x0021b18cu: // native site: lw v0,0x8c(sp), the flying Trotmobile's sticks read (sp + 0x80 to 0x8c)
            case 0x0021be48u: // native site: mult a1,s3,s3, the machine's other control loop, its sticks read (s3, s2, s5, s6)
            case 0x0021d548u: // native site: lw v0,0xec(sp), the ground machine's sticks read (sp + 0xe0 to 0xec)
                return steer::site(rdram, ctx, rt, pc);
            case 0x00139938u: // native site: mult v1,s4,s4, the camera on foot, its right stick read (s4 across, s3 down)
                return camera::site(rdram, ctx, rt, pc);
            case 0x00261a20u: // native site: addiu sp,sp,-0x50, TexLoadImagePacket2's first instruction (the image it loads)
                draw3d::textureLoadSite(rdram, ctx, rt, pc);
                return probe::site(rdram, ctx, rt, pc);
            default: return probe::site(rdram, ctx, rt, pc);
            }
        }
    } // namespace

    void setLibraries(bozo::libs::Libraries *libraries) { gLibraries = libraries; }
    bozo::libs::Libraries *libraries() { return gLibraries; }

    void install(Runtime &, bozo::port::Registry &r)
    {
        // The boot's stops, answered one by one (docs/RECOMP_NOTES.md, "Boot").
        // sceVpu0Reset (libvu0): resets VU0 and VIF0 through VIF0_FBRST (0x10003830) and VU0's registers. No VU0 or VIF0
        // hardware is modelled, so there is nothing to reset. Called once, by the game's graphics init 0x263fc0
        // between sceGsResetPath and sceGsResetGraph.
        r.registerFunction(0x2405f0, returnZero);
        if (std::getenv("SBC_SKIP_MOVIES"))
            r.registerFunction(0x271390, skipMovie);
        // SBC_TRACE_FILES=1: the file system's opens and searches with their results (the engine answers them).
        if (std::getenv("SBC_TRACE_FILES"))
        {
            r.registerFunction(0x250968, traceFile<kSceOpen>);         // sceOpen
            r.registerFunction(0x259608, traceFile<kSceCdSearchFile>); // sceCdSearchFile
        }
        r.registerFunction(0x130d50, loadDone); // the stage load's end, after the title card's text (loadDone above)
        draw2d::install(r);
        draw3d::install(r);
        movie::install(r);
        r.nativeGraphics(&nativeInstruction);
    }
} // namespace sbc
