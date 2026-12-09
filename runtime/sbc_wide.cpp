// Widescreen (the Video tab's Widescreen, PS2X_WIDESCREEN=1): a 16:9 picture that shows more at the sides.
//
// The game builds every camera's matrices in one function, 0x25fb30 (a sceVu0ViewScreenMatrix with the clip matrix and
// the clip-to-screen matrix besides): f12 the focal length (568), f13 / f14 the aspect terms (1, 0.94), f15 / f16 the
// screen's centre (2048, 2048), a3 the clip window's half size (320 x 240, 0x3d3c30 or 0x3d3c40), a0 / a1 / a2 the
// three matrices out. In widescreen the aspect's x term is narrowed 3/4 (the view 4/3 wider in the same 640 x 448
// frame) and the clip window's half width made 4/3 wider (the clip planes at the frame's edges again, the clip-to-screen
// matrix's x the same 320): the game's own culling, particles and the native 3D all use the wider view. The window
// shows the frame at 16:9 (bozo::app::setPictureAspect), and the 2D is narrowed back to its shape about the edge each
// piece is near (sbc_2d.cpp), the movies drawn 4:3 in the middle (sbc_movie.cpp).
#include "sbc_port.h"
#include <cstdlib>
#include <cstring>

namespace sbc::wide
{
    namespace
    {
        bool (*g_wanted)() = nullptr;
        void (*g_shown)(bool) = nullptr;
        bool g_on = false;
        bool g_told = false, g_toldWide = false;

        bool wanted()
        {
            if (g_wanted)
                return g_wanted();
            static const bool env = [] { const char *e = std::getenv("PS2X_WIDESCREEN"); return e && (e[0] == '1' || e[0] == 'o' || e[0] == 'O'); }();
            return env;
        }
    } // namespace

    void setSource(bool (*isWanted)(), void (*shown)(bool))
    {
        g_wanted = isWanted;
        g_shown = shown;
        g_on = wanted();
    }

    bool on() { return g_on; }

    void frameEnd()
    {
        g_on = wanted();
        if (g_shown && (!g_told || g_toldWide != g_on))
        {
            g_shown(g_on);
            g_told = true;
            g_toldWide = g_on;
        }
    }

    // 0x25fb40: lwc1 f3,(a3), the clip window's half width (its first use; f13, the aspect's x term, is read later).
    bool projectionSite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        if (!g_on)
            return false;
        float half;
        std::memcpy(&half, rdram + (ctx->r[7].uw[0] & 0x1FFFFFCu), 4);
        ctx->f[3] = half * (4.0f / 3.0f);
        ctx->f[13] *= 0.75f;
        return true;
    }
} // namespace sbc::wide
