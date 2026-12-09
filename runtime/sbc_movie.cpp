// Steambot Chronicles' movies: Sony's sample player (0x271390) decoding with BozoEngine's native libmpeg, its pictures
// shown by the port.
//
// The player's vblank callback 0x26f470 (installed through libgraph's sync-V callback) sends the picture it holds with
// GIF DMA and flips with sceGsSwapDBuff (0x23def0) once a picture is due. There is no GS: libmpeg's decoded pictures
// come here (bozo::render::setMoviePictureHook), and that flip publishes the latest one over the whole screen and ends
// the host frame, as the game's frame kick does outside the movies. sceGsSwapDBuff from anywhere else (the game's
// display mode functions, every frame) is the engine's own answer.
#include "sbc_port.h"
#include "bozo/port.h"
#include "bozo/render/movie.h"
#include "bozo/render/renderer.h"
#include "bozo/render/texture.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>

namespace sbc::movie
{
    namespace
    {
        std::mutex g_mutex;
        std::shared_ptr<const bozo::render::Texture> g_picture;
        uint64_t g_version = 0, g_flips = 0;

        void onPicture(uint32_t, uint32_t width, uint32_t height, const uint8_t *rgba)
        {
            auto t = std::make_shared<bozo::render::Texture>();
            t->width = width;
            t->height = height;
            t->rgba.resize(static_cast<size_t>(width) * height);
            std::memcpy(t->rgba.data(), rgba, t->rgba.size() * 4);
            for (uint32_t &p : t->rgba)
                p |= 0xFF000000u; // the movie is opaque
            t->key = 0x73626d6f76696500ull; // "sbmovie"
            std::lock_guard<std::mutex> lock(g_mutex);
            t->version = ++g_version;
            g_picture = std::move(t);
        }

        bool fromPlayer(uint32_t ra) { return ra >= 0x26f470u && ra < 0x26f700u; }

        // sceGsSwapDBuff(db, field).
        void swapDBuff(uint8_t *, R5900Context *ctx, Runtime *rt)
        {
            const uint32_t caller = ctx->r[31].uw[0];
            if (!fromPlayer(caller))
            {
                if (!bozo::port::host(rt).callLibrary(rt, ctx, 0x23def0u))
                {
                    ctx->r[2].ud[0] = 0;
                    ctx->pc = caller;
                }
                return;
            }
            std::shared_ptr<const bozo::render::Texture> picture;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                picture = g_picture;
            }
            auto &renderer = bozo::render::Renderer::instance();
            bozo::render::Screen screen;
            screen.originX = 0;
            screen.originY = 0;
            screen.width = 640;
            screen.height = 448;
            renderer.beginFrame(screen);
            if (picture)
            {
                // (Widescreen: the 4:3 picture in the middle of the 16:9 frame, 480 of its 640 columns.)
                const float width = wide::on() ? 480.0f : 640.0f;
                renderer.setBackdrop(picture, screen, (640.0f - width) * 0.5f, 0, width, 448);
            }
            renderer.publishOverlay(screen);
            renderer.endFrame();
            ++g_flips;
            static const bool trace = std::getenv("SBC_TRACE_MOVIES") != nullptr;
            if (trace && g_flips % 60 == 1)
                std::printf("[sbc:movie] flip %llu, picture %llu (%ux%u)\n", static_cast<unsigned long long>(g_flips),
                            static_cast<unsigned long long>(g_version), picture ? picture->width : 0u,
                            picture ? picture->height : 0u);
            ctx->r[2].ud[0] = 0;
            ctx->pc = caller;
            bozo::port::frameEnd(rt, ctx);
            ctx->r[2].ud[0] = 0;
        }
    } // namespace

    void install(bozo::port::Registry &r)
    {
        bozo::render::setMoviePictureHook(onPicture);
        r.registerFunction(0x23def0, swapDBuff); // sceGsSwapDBuff
    }

    // The 2D's frame after a movie starts afresh (the renderer's frame was the movie's).
    uint64_t flips() { return g_flips; }
} // namespace sbc::movie
