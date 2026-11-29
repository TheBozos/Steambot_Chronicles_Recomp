// Steambot Chronicles' native port boundary. No hardware execution or interpreter fallback.
//
// Overrides: each registerFunction(0x...) below is listed for bozo-externals by tools/sbc_overrides_list.py, so a direct
// call in the generated code reaches the port's function. Native instruction sites: each `case 0x...u: // native site`
// line is listed as a "native 0xADDR" external: the instruction is replaced by the handler, inline.
// docs/RECOMP_NOTES.md says why each one is there.
#include "sbc_port.h"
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
    } // namespace

    void setLibraries(bozo::libs::Libraries *libraries) { gLibraries = libraries; }
    bozo::libs::Libraries *libraries() { return gLibraries; }

    void install(Runtime &, bozo::port::Registry &)
    {
        // Nothing yet: the boot's stops are answered here one by one (docs/RECOMP_NOTES.md, "Boot").
    }
} // namespace sbc
