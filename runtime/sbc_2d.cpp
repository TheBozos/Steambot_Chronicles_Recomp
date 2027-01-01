// Steambot Chronicles' 2D, native: the game's own sprite calls drawn by BozoEngine's renderer, their textures decoded
// from the game's own TIM2 data in EE memory. No GIF packet is read and no GS memory is kept.
//
// g2dSpriteSetPkt (0x222780) takes a 0x50-byte sprite record (docs/RECOMP_NOTES.md, "Drawing"):
//   +0x00 x, +0x02 y (shorts), +0x04 Z, +0x08 flags (& 1 a colour per corner, & 2 rotated, & 4 bilinear),
//   +0x0c / +0x0e the pivot (shorts), +0x10 / +0x14 the scale, +0x20 / +0x24 / +0x28 the rotations, +0x30 RGBA (four
//   corners from +0x30 with flags & 1), +0x40 the texture descriptor {id, w, h, u0, v0, u1, v1} (shorts).
// The game builds a matrix from them (0x221870, VU0 macro code): the corner less the pivot, scaled, rotated, moved to the
// position, scaled by the screen's terms (gp-0x7fe4 / gp-0x7fe0) and offset (gp-0x7fec / gp-0x7fe8, GS units). The
// same steps run here; the quad is kept with the packet bucket current at the call (gp-0x7e80), and the frame's quads
// go to the renderer in bucket order at the kick (sbc_render.cpp), as the DMA chain would have drawn them.
//
// The texture: TexGetTEXimage's table (gp-0x7cc0, count gp-0x7ccc) gives the TEXimage, whose level-0 packet (+0) and
// CLUT packet (+0x10) are the game's own image transfers: BITBLTBUF (format), TRXREG (size) and a DMA REF tag to the
// TIM2 texels or colours. Those bytes are decoded once (keyed by their hash): indexed formats through the CLUT in the
// GS's CSM1 order.
#include "sbc_port.h"
#include "bozo/hash.h"
#include "bozo/port.h"
#include "bozo/render/renderer.h"
#include "bozo/render/texture.h"
#include "bozo/render/texture_replace.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace sbc::draw2d
{
    namespace
    {
        using bozo::render::Material;
        using bozo::render::Renderer;
        using bozo::render::Texture;
        using bozo::render::Vertex;

        uint8_t *g_ram = nullptr;
        uint32_t rd32(uint32_t a)
        {
            uint32_t v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 4);
            return v;
        }
        uint64_t rd64(uint32_t a)
        {
            uint64_t v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 8);
            return v;
        }
        int16_t rd16s(uint32_t a)
        {
            int16_t v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 2);
            return v;
        }
        float rdf(uint32_t a)
        {
            float v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 4);
            return v;
        }
        const uint8_t *ptr(uint32_t a) { return g_ram + (a & 0x1FFFFFFu); }

        bool trace()
        {
            static const bool on = std::getenv("SBC_TRACE_2D") != nullptr;
            return on;
        }

        // ---- Textures ------------------------------------------------------------------------------------------------

        // One of the game's image transfers (a TEXimage's packet): its format, size and the EE bytes it sends.
        struct Transfer
        {
            uint32_t psm = 0, width = 0, height = 0, data = 0, bytes = 0;
            bool valid = false;
        };
        Transfer transferOf(uint32_t packet)
        {
            Transfer t;
            if (!packet)
                return t;
            for (uint32_t q = 1; q < 16; ++q)
            {
                const uint32_t at = packet + q * 16u;
                const uint64_t lo = rd64(at);
                const uint32_t w2 = rd32(at + 8), w3 = rd32(at + 12);
                if (((lo >> 28) & 7u) == 3u && ((w3 >> 24) & 0x7Eu) == 0x50u) // a REF tag with DIRECT: the data
                {
                    t.data = static_cast<uint32_t>(lo >> 32) & 0x0FFFFFF0u;
                    t.bytes = static_cast<uint32_t>(lo & 0xFFFFu) * 16u;
                    t.valid = t.width && t.height;
                    return t;
                }
                if (w3 == 0 && (w2 & 0xFFu) == 0x50u) // A+D BITBLTBUF
                    t.psm = static_cast<uint32_t>(lo >> 56) & 0x3Fu;
                else if (w3 == 0 && (w2 & 0xFFu) == 0x52u) // A+D TRXREG
                {
                    t.width = static_cast<uint32_t>(lo) & 0xFFFu;
                    t.height = static_cast<uint32_t>(lo >> 32) & 0xFFFu;
                }
            }
            return t;
        }

        uint32_t bitsPerPixel(uint32_t psm)
        {
            switch (psm)
            {
            case 0x00: return 32; // CT32
            case 0x01: return 24; // CT24
            case 0x02: case 0x0A: return 16; // CT16, CT16S
            case 0x13: return 8;  // T8
            case 0x14: return 4;  // T4
            default: return 0;
            }
        }

        uint32_t colour16(uint16_t c)
        {
            const uint32_t r = (c & 31u) << 3, g = ((c >> 5) & 31u) << 3, b = ((c >> 10) & 31u) << 3;
            return r | (g << 8) | (b << 16) | ((c & 0x8000u) ? 0x80000000u : 0u);
        }

        // The CLUT's colours in index order (CSM1: the 16-wide image the game uploads, read in the GS's order).
        std::vector<uint32_t> paletteOf(const Transfer &c, uint32_t entries)
        {
            std::vector<uint32_t> out(entries, 0);
            const uint32_t bpp = bitsPerPixel(c.psm);
            if (!c.valid || (bpp != 32 && bpp != 16) || c.width == 0)
                return out;
            for (uint32_t i = 0; i < entries; ++i)
            {
                uint32_t x, y;
                if (entries == 16)
                {
                    x = i & 7u;
                    y = i >> 3;
                }
                else
                    bozo::render::csm1Position(i, x, y);
                const uint32_t at = y * c.width + x;
                if (at * (bpp / 8) + bpp / 8 > c.bytes)
                    continue;
                if (bpp == 32)
                {
                    uint32_t v;
                    std::memcpy(&v, ptr(c.data) + at * 4, 4);
                    out[i] = v;
                }
                else
                {
                    uint16_t v;
                    std::memcpy(&v, ptr(c.data) + at * 2, 2);
                    out[i] = colour16(v);
                }
            }
            return out;
        }

        struct CachedTexture
        {
            uint64_t hash = 0;
            std::shared_ptr<const Texture> texture;
            uint64_t frame = ~0ull, glance = 0; // the frame that last hashed it all, and its glance() then
            bool named = false;                 // decoded with its PCSX2 name
        };
        // A quick look at a texture's data: its palette and 64 places spread over its texels. Within one frame it stands
        // for the whole (hashed at the frame's first use): a texture is drawn with many times a frame.
        uint64_t glance(const Transfer &t, uint32_t bytes, const Transfer &c)
        {
            const uint8_t *texels = ptr(t.data);
            uint64_t words[66] = {(uint64_t(t.width) << 32) | t.height, t.psm};
            for (uint32_t i = 0; i < 64 && bytes >= 8; ++i)
                std::memcpy(&words[2 + i], texels + static_cast<uint64_t>(bytes - 8) * i / 63u, 8);
            const uint64_t hash = bozo::hash::xxh64(words, sizeof words, 0);
            return c.valid ? bozo::hash::xxh64(ptr(c.data), c.bytes, hash) : hash;
        }
        // Whether textures need the names PCSX2 gives them: a texture pack is on.
        bool pcsx2Names()
        {
            return SBC_ENV("SBC_TRACE_PCSX2_NAMES") || bozo::render::TextureReplacements::instance().active();
        }
        std::unordered_map<uint64_t, CachedTexture> g_textures; // by (texel address, CLUT address)
        uint64_t g_textureVersion = 0;

        // The TEXimage's texture as RGBA (alpha as the GS has it: 0x80 opaque), or null when it is not decodable.
        std::shared_ptr<const Texture> textureOf(uint32_t image)
        {
            const Transfer t = transferOf(rd32(image));
            // SBC_TRACE_TEXTURE_FAILS=1: each TEXimage not decoded, once, with what its packet holds.
            static const bool fails = std::getenv("SBC_TRACE_TEXTURE_FAILS") != nullptr;
            static std::unordered_map<uint32_t, bool> failed;
            if (!t.valid)
            {
                if (fails && !failed[image])
                {
                    failed[image] = true;
                    const uint32_t packet = rd32(image);
                    std::printf("[sbc:2d] texture %08x: no transfer found in packet %08x (format %02x %ux%u):", image, packet,
                                t.psm, t.width, t.height);
                    for (uint32_t q = 0; q < 8 && packet; ++q)
                        std::printf(" %08x%08x_%08x%08x", rd32(packet + q * 16u + 12), rd32(packet + q * 16u + 8),
                                    rd32(packet + q * 16u + 4), rd32(packet + q * 16u));
                    std::printf("\n");
                }
                return nullptr;
            }
            const uint32_t bpp = bitsPerPixel(t.psm);
            if (!bpp || static_cast<uint64_t>(t.width) * t.height * bpp / 8 > t.bytes)
            {
                if (trace() || (fails && !failed[image] && (failed[image] = true)))
                    std::printf("[sbc:2d] texture %08x: format %02x %ux%u in %u bytes not decoded\n", image, t.psm, t.width,
                                t.height, t.bytes);
                return nullptr;
            }
            const Transfer c = bpp <= 8 ? transferOf(rd32(image + 0x10)) : Transfer{};
            const uint32_t texelBytes = t.width * t.height * bpp / 8;
            const uint64_t key = (static_cast<uint64_t>(t.data) << 32) | c.data;
            CachedTexture &slot = g_textures[key];
            const uint64_t look = glance(t, texelBytes, c);
            const bool named = pcsx2Names(), known = slot.named || !named;
            if (slot.texture && known && slot.frame == render::frames() && slot.glance == look)
                return slot.texture;
            slot.frame = render::frames();
            slot.glance = look;
            uint64_t hash = bozo::hash::xxh64(ptr(t.data), texelBytes, t.psm);
            if (c.valid)
                hash = bozo::hash::xxh64(ptr(c.data), c.bytes, hash);
            if (slot.texture && known && slot.hash == hash)
                return slot.texture;

            auto tex = std::make_shared<Texture>();
            tex->width = t.width;
            tex->height = t.height;
            tex->rgba.resize(static_cast<size_t>(t.width) * t.height);
            tex->key = key;
            tex->version = ++g_textureVersion;
            tex->asset = true;
            const uint8_t *src = ptr(t.data);
            const size_t count = tex->rgba.size();
            std::vector<uint32_t> palette;
            if (bpp == 8 || bpp == 4)
            {
                palette = paletteOf(c, bpp == 8 ? 256u : 16u);
                for (size_t i = 0; i < count; ++i)
                {
                    const uint32_t index = bpp == 8 ? src[i] : (i & 1 ? src[i / 2] >> 4 : src[i / 2] & 15u);
                    tex->rgba[i] = palette[index];
                }
            }
            else if (bpp == 32)
                std::memcpy(tex->rgba.data(), src, count * 4);
            else if (bpp == 24)
                for (size_t i = 0; i < count; ++i)
                    tex->rgba[i] = src[i * 3] | (src[i * 3 + 1] << 8) | (src[i * 3 + 2] << 16) | 0x80000000u;
            else
                for (size_t i = 0; i < count; ++i)
                {
                    uint16_t v;
                    std::memcpy(&v, src + i * 2, 2);
                    tex->rgba[i] = colour16(v);
                }
            if (named)
                tex->pcsx2 = pcsx2Name(t.psm, t.width, t.height, src, palette, rd64(image + 0x20u));
            if (trace())
                std::printf("[sbc:2d] texture %08x: format %02x %ux%u texels %08x CLUT %08x (%02x) decoded\n", image, t.psm,
                            t.width, t.height, t.data, c.data, c.psm);
            slot.hash = hash;
            slot.named = named;
            slot.texture = tex;
            return slot.texture;
        }

        // A texture pack made for PCSX2 replaces a sheet's parts one by one: each sprite clamps to its own (CLAMP_1, region),
        // and PCSX2 takes that region for the texture. So with a pack on, a sprite that shows a part of its texture is
        // drawn from a texture of that part alone, when the pack has one for it; otherwise from the whole, as ever.
        std::shared_ptr<const Texture> packPart(const std::shared_ptr<const Texture> &texture, uint32_t image, const Part &part)
        {
            auto &pack = bozo::render::TextureReplacements::instance();
            if (!pcsx2Names())
                return nullptr;
            struct Cut
            {
                uint64_t version = 0;
                std::shared_ptr<const Texture> texture;
            };
            static std::map<std::tuple<uint64_t, uint64_t, uint64_t>, Cut> cuts; // by texture and part
            if (cuts.size() > 4096) // a part that moves over its sheet is a new one each time
                cuts.clear();
            Cut &cut = cuts[{texture->key, uint64_t(part.x) << 32 | part.y, uint64_t(part.width) << 32 | part.height}];
            if (!cut.texture || cut.version != texture->version)
            {
                const Transfer t = transferOf(rd32(image));
                if (!t.valid || t.width != texture->width || t.height != texture->height)
                    return nullptr;
                const uint32_t bpp = bitsPerPixel(t.psm);
                const Transfer c = bpp <= 8 ? transferOf(rd32(image + 0x10)) : Transfer{};
                auto made = std::make_shared<Texture>();
                made->width = part.width;
                made->height = part.height;
                made->rgba.reserve(static_cast<size_t>(part.width) * part.height);
                for (uint32_t y = part.y; y < part.y + part.height; ++y)
                {
                    const auto row = texture->rgba.begin() + static_cast<size_t>(y) * texture->width + part.x;
                    made->rgba.insert(made->rgba.end(), row, row + part.width);
                }
                made->version = ++g_textureVersion;
                made->key = bozo::hash::xxh64(&part, sizeof part, texture->key);
                made->asset = true;
                made->pcsx2 = pcsx2Name(t.psm, t.width, t.height, ptr(t.data),
                                        bpp <= 8 ? paletteOf(c, bpp == 8 ? 256u : 16u) : std::vector<uint32_t>{},
                                        rd64(image + 0x20u), part);
                cut.version = texture->version;
                cut.texture = made;
            }
            bool loading = false;
            return pack.active() && pack.find(cut.texture, loading) ? cut.texture : nullptr;
        }

        // ---- The frame's quads ---------------------------------------------------------------------------------------

        struct Quad
        {
            uint32_t bucket = 0, order = 0;
            Material material;
            Vertex v[6];
            std::shared_ptr<const Texture> texture;
            bool text = false;  // a glyph of the font system's (widescreen: text joins what is a word's gap from it)
            int16_t id = -1;    // the sprite's texture id (a trace)
            uint32_t caller = 0; // g2dSpriteSetPkt's caller (a trace)
            uint16_t glyph = 0xFFFFu; // a glyph's index in the font (the text read back: the pause menu's rows)
            bool offscreen = false;   // its texture is the off-screen image (draw3d::kOffscreenImage): drawn into the frame
        };
        std::vector<Quad> g_quads;
        uint32_t g_order = 0;
        // Whether the sprite is drawn before the point (bucket, quads made) in the frame's order: buckets in turn, each in
        // the order its sprites were made.
        bool before(const Quad &q, uint32_t bucket, uint32_t quads)
        {
            return q.bucket < bucket || (q.bucket == bucket && q.order < quads);
        }

        struct Screen
        {
            float offsetX = 0, offsetY = 0, scaleX = 1, scaleY = 1;
        };
        Screen screenOf(uint32_t gp)
        {
            Screen s;
            s.offsetX = static_cast<float>(static_cast<int32_t>(rd32(gp - 0x7fecu)));
            s.offsetY = static_cast<float>(static_cast<int32_t>(rd32(gp - 0x7fe8u)));
            s.scaleX = rdf(gp - 0x7fe4u);
            s.scaleY = rdf(gp - 0x7fe0u);
            return s;
        }
        Screen g_screen;
        bool g_screenKnown = false;
        // The screen as the game's globals have it now (each sprite, and each frame at the kick: a frame with no sprite,
        // the first after a state load, still finds the 3D's origin, not 0, 0 with everything drawn off the screen).
        void learnScreen(uint32_t gp)
        {
            const Screen s = screenOf(gp);
            if (!g_screenKnown || std::memcmp(&s, &g_screen, sizeof s) != 0)
            {
                g_screen = s;
                g_screenKnown = true;
                if (trace())
                    std::printf("[sbc:2d] screen offset (%g, %g) scale (%g, %g)\n", s.offsetX, s.offsetY, s.scaleX, s.scaleY);
            }
        }

        // ---- The town minimap ----------------------------------------------------------------------------------------
        // 0x301e70 builds it in the GS's memory each frame, through textures 27 and 28 (TEXimages *(0x636a2c) and
        // *(0x636a30), 128 x 128 at 0..127 of their own frames): it clears 27 and draws the map (a 120 x 112 part of the
        // town's map texture, its alpha up to 63) into it, re-declares 27 as PSMCT16S and copies its upper halves (blue,
        // alpha) column by column into 28, draws the round mask there (a 120 x 120 soft disc, RGB 0) with ALPHA (Cd - Cs)
        // x As, copies the halves back and redraws the map's colours with the alpha masked: the map's colours with its
        // alpha times the disc's. The minimap then draws texture 27 over its dark backdrop. Natively: the sprites drawn
        // while 0x301e70 runs are kept here instead of the screen, and that picture is composed from them on the CPU
        // (alpha = map alpha x disc alpha >> 7), then drawn wherever texture 27 is. SBC_NO_MINIMAP=1 draws the sprites as
        // they come (the old white boxes; a diagnostic).
        struct MinimapSprite
        {
            std::shared_ptr<const Texture> texture;
            uint32_t image = 0;
            float x0 = 0, y0 = 0, x1 = 0, y1 = 0; // in the build's frame (0..127)
            float u0 = 0, v0 = 0, u1 = 0, v1 = 0; // texels
        };
        bool g_minimapBuilding = false;
        std::vector<MinimapSprite> g_minimapSprites;
        std::shared_ptr<Texture> g_minimap;
        uint64_t g_minimapHash = 0;
        constexpr uint32_t kMinimapImage = 0x636a2cu, kMinimapWork = 0x636a30u; // the TEXimages of textures 27 and 28
        constexpr uint32_t kMinimapSize = 128;

        uint32_t texelAt(const Texture &t, float u, float v)
        {
            const int32_t x = std::clamp(static_cast<int32_t>(std::floor(u)), 0, static_cast<int32_t>(t.width) - 1);
            const int32_t y = std::clamp(static_cast<int32_t>(std::floor(v)), 0, static_cast<int32_t>(t.height) - 1);
            return t.rgba[static_cast<size_t>(y) * t.width + static_cast<size_t>(x)];
        }

        // The picture 0x301e70 leaves in texture 27, from the sprites it drew: the first textured one (not 27 / 28) the
        // map, the next one with another texture the mask; each sampled nearest (TEX1 LCM 1, MMAG 0), as the GS does.
        void composeMinimap()
        {
            const uint32_t image27 = rd32(kMinimapImage), image28 = rd32(kMinimapWork);
            const MinimapSprite *map = nullptr, *mask = nullptr;
            for (const MinimapSprite &s : g_minimapSprites)
            {
                if (!s.texture || s.image == image27 || s.image == image28)
                    continue;
                if (!map)
                    map = &s;
                else if (!mask && s.image != map->image)
                    mask = &s;
            }
            if (!map || !mask)
                return;
            std::vector<uint32_t> pixels(kMinimapSize * kMinimapSize, 0u);
            for (uint32_t y = 0; y < kMinimapSize; ++y)
                for (uint32_t x = 0; x < kMinimapSize; ++x)
                {
                    const float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
                    if (px < map->x0 || px >= map->x1 || py < map->y0 || py >= map->y1)
                        continue;
                    const uint32_t m = texelAt(*map->texture, map->u0 + (px - map->x0) * (map->u1 - map->u0) / (map->x1 - map->x0),
                                               map->v0 + (py - map->y0) * (map->v1 - map->v0) / (map->y1 - map->y0));
                    uint32_t maskAlpha = 0;
                    if (px >= mask->x0 && px < mask->x1 && py >= mask->y0 && py < mask->y1)
                        maskAlpha = texelAt(*mask->texture,
                                            mask->u0 + (px - mask->x0) * (mask->u1 - mask->u0) / (mask->x1 - mask->x0),
                                            mask->v0 + (py - mask->y0) * (mask->v1 - mask->v0) / (mask->y1 - mask->y0)) >> 24;
                    const uint32_t alpha = ((m >> 24) * maskAlpha) >> 7;
                    pixels[y * kMinimapSize + x] = (m & 0x00FFFFFFu) | (alpha << 24);
                }
            const uint64_t hash = bozo::hash::xxh64(pixels.data(), pixels.size() * 4, 0x301e70u);
            if (g_minimap && hash == g_minimapHash)
                return;
            auto tex = std::make_shared<Texture>();
            tex->width = tex->height = kMinimapSize;
            tex->rgba = std::move(pixels);
            tex->key = 0x301e7000000000ull;
            tex->version = ++g_textureVersion;
            g_minimap = std::move(tex);
            g_minimapHash = hash;
        }

        // ---- Alpha masks (FRAME_1's FBMSK, TEST_1's DATE) ----------------------------------------------------------
        // The menus cut a sprite to a shape through the frame's alpha: the map page's magnifier (mn_pmap, 0x64b5b0 on)
        // sets FRAME_1 with FBMSK 0xffffff (0x2629a0(fbp, 10, psm, 0xffffff): only alpha is written), clears a 200 x 200
        // square's alpha (an untextured sprite, RGBA 0), stamps the lens's disc into it (texture 15031, alpha 0x80),
        // unmasks the frame, sets TEST_1 with DATE 1 / DATM 1 (0x262aa0(.., t0 1, t1 1, ..): only where the target's
        // alpha is 0x80 or more) and draws the zoomed map (texture 17800): the map inside the disc. Natively: the sprites
        // drawn under the alpha-only mask are kept (not drawn), and a sprite drawn under DATE gets a texture of its own,
        // its texels where the kept sprites' alpha passes the test (the last kept sprite at that point decides, as the
        // last write of the alpha would); with no kept sprite under it, the sprite draws as it is.
        // ---- The garage's frame preview -------------------------------------------------------------------------------
        // The frame list's box (0x2dfd40) first calls 0x2837b0 (through 0x632d0c, its object 0x632c00): TEXimage *(+0xe0)
        // (texture 31) placed at 0x35c0 (0x2621c0: PSMCT32 128 x 128), then the GS copies the part's model, drawn into
        // 0x2300 (draw3d's off-screen draws), there. The TEXimage has no transfer of its own; its sprite samples the
        // renderer's off-screen image instead.
        uint32_t g_offscreenImage = 0;

        uint32_t g_frameMask = 0; // FRAME_1's FBMSK, as last set (0x2629a0's a3)
        int g_date = 0;           // TEST_1: 0 no DATE, 1 DATM 0 (pass where alpha < 0x80), 2 DATM 1 (where alpha >= 0x80)
        struct AlphaSprite
        {
            std::shared_ptr<const Texture> texture;
            float x0 = 0, y0 = 0, x1 = 0, y1 = 0; // screen (GS) coordinates
            float u0 = 0, v0 = 0, u1 = 0, v1 = 0; // texels
            uint32_t alpha = 0;                   // the vertex alpha (0x80 = 1.0)
        };
        std::vector<AlphaSprite> g_alphaSprites;
        struct Masked
        {
            uint64_t hash = 0;
            std::shared_ptr<Texture> texture;
        };
        std::map<int, Masked> g_masked; // per texture id: the last masked texture made for it

        // The target's alpha at a screen point as the kept sprites left it; 0 where none covers it (the menu's markers
        // outside the lens are not drawn on the console: the frame's alpha there fails DATM 1).
        int maskAlphaAt(float x, float y)
        {
            for (auto it = g_alphaSprites.rbegin(); it != g_alphaSprites.rend(); ++it)
            {
                const AlphaSprite &s = *it;
                if (x < s.x0 || x >= s.x1 || y < s.y0 || y >= s.y1)
                    continue;
                if (!s.texture)
                    return static_cast<int>(s.alpha);
                const uint32_t t = texelAt(*s.texture, s.u0 + (x - s.x0) * (s.u1 - s.u0) / (s.x1 - s.x0),
                                           s.v0 + (y - s.y0) * (s.v1 - s.v0) / (s.y1 - s.y0));
                return static_cast<int>(std::min<uint32_t>(0xFFu, ((t >> 24) * s.alpha) >> 7)); // MODULATE
            }
            return 0;
        }

        // The sprite's texels (u0, v0)-(u1, v1), drawn at (x0, y0)-(x1, y1), with those failing the DATE test cleared;
        // null when every texel passes (the sprite as it is), and hidden set when none does.
        std::shared_ptr<const Texture> maskedTexture(int id, const Texture &source, float x0, float y0, float x1, float y1,
                                                     float u0, float v0, float u1, float v1, bool &hidden)
        {
            hidden = false;
            const int width = static_cast<int>(std::lround(std::fabs(u1 - u0))), height = static_cast<int>(std::lround(std::fabs(v1 - v0)));
            if (width <= 0 || height <= 0 || width > 1024 || height > 1024 || x1 == x0 || y1 == y0)
                return nullptr;
            const float ul = std::min(u0, u1), vt = std::min(v0, v1);
            std::vector<uint32_t> pixels(size_t(width) * height, 0u);
            size_t passed = 0;
            for (int j = 0; j < height; ++j)
                for (int i = 0; i < width; ++i)
                {
                    const float u = ul + static_cast<float>(i) + 0.5f, v = vt + static_cast<float>(j) + 0.5f;
                    const float x = x0 + (u - u0) * (x1 - x0) / (u1 - u0), y = y0 + (v - v0) * (y1 - y0) / (v1 - v0);
                    if ((maskAlphaAt(x, y) >= 0x80) == (g_date == 2))
                    {
                        pixels[size_t(j) * width + i] = texelAt(source, u, v);
                        ++passed;
                    }
                }
            hidden = passed == 0;
            if (passed == 0 || passed == pixels.size())
                return nullptr;
            Masked &slot = g_masked[id];
            const uint64_t hash = bozo::hash::xxh64(pixels.data(), pixels.size() * 4, static_cast<uint64_t>(width) << 32 | height);
            if (slot.texture && slot.hash == hash)
                return slot.texture;
            auto tex = std::make_shared<Texture>();
            tex->width = static_cast<uint32_t>(width);
            tex->height = static_cast<uint32_t>(height);
            tex->rgba = std::move(pixels);
            tex->key = 0xDA7E000000000000ull | static_cast<uint16_t>(id);
            tex->version = ++g_textureVersion;
            slot = {hash, tex};
            return tex;
        }

        // g2dSpriteSetPkt(sprite): the quad kept for the kick instead of the packet.
        void spriteSetPkt(uint8_t *rdram, R5900Context *ctx, Runtime *)
        {
            g_ram = rdram;
            const uint32_t sprite = ctx->r[4].uw[0], gp = ctx->r[28].uw[0];
            ctx->r[2].ud[0] = 0;
            ctx->pc = ctx->r[31].uw[0];
            const uint32_t desc = rd32(sprite + 0x40);
            if (!desc)
                return;
            // The menu book's sway (#140): a few seconds into a page, the menu adds a draw-list node at layer 5 (0x281f20
            // registers 0x281e50 when slot *(0x5f7690) is set) and moves the page's content to layer 3. On the console
            // the frame is then drawn into one buffer, and that node draws the bare page (15006, opaque) into the other
            // one, under the first buffer's picture mapped back on as a waving grid of triangle strips (the VU1 draws
            // that come with it, textured from the frame at 0x2300). Here everything goes to the one frame, so the bare
            // page went over the content, which the warped grid would have put back: the text washed out. The page from
            // 0x281e50 (its call returns to 0x281efc) is left out; what stays is the PS2's picture without the sway.
            // A new game's questions have the same node, 0x2ae390 (registered by 0x2ae4d0), the same code but for its
            // table: there the whole page went blank each time it swayed (#156). Its call returns to 0x2ae43c.
            if (const uint32_t from = ctx->r[31].uw[0]; from == 0x281efcu || from == 0x2ae43cu)
            {
                if (trace())
                    std::printf("[sbc:2d] sprite %08x: the book's sway page (%s), not drawn\n", sprite,
                                from == 0x281efcu ? "0x281e50" : "0x2ae390");
                return;
            }
            const int16_t id = rd16s(desc);
            std::shared_ptr<const Texture> texture;
            uint32_t image = 0;
            if (id >= 0 && id < static_cast<int32_t>(rd32(gp - 0x7cccu)))
                if ((image = rd32(rd32(gp - 0x7cc0u) + 4u * static_cast<uint32_t>(id))))
                    texture = textureOf(image);
            // A texture id with no TEXimage (none loaded in its slot, or past the table; 0x7ff0-0x7ff2 are the frame
            // buffers): the game prints an error and draws nothing (0x222864 to 0x222944). The arena's fighter card had a
            // white square (15151) and grey boxes (15150) from such sprites drawn without their texture.
            static const bool drawImageless = std::getenv("SBC_2D_DRAW_IMAGELESS") != nullptr; // a diagnostic
            if (!drawImageless && id >= 0 && (id < 0x7ff0 || id > 0x7ff2) && !image)
            {
                if (trace())
                    std::printf("[sbc:2d] sprite %08x texture %d has no TEXimage: not drawn\n", sprite, id);
                return;
            }
            static const bool noMinimap = std::getenv("SBC_NO_MINIMAP") != nullptr; // a diagnostic
            if (!noMinimap && !g_minimapBuilding && image && image == rd32(kMinimapImage) && g_minimap)
                texture = g_minimap; // texture 27: the picture 0x301e70 built
            // The frame preview's texture (g_offscreenImage): no transfer, the off-screen image sampled; its size from the
            // TEX0 its placement left at +0x58.
            static const bool noOffscreen = std::getenv("SBC_3D_NO_OFFSCREEN") != nullptr;
            const bool offscreen = !noOffscreen && !texture && image && image == g_offscreenImage;
            float imageWidth = 1.0f, imageHeight = 1.0f;
            if (offscreen)
            {
                const uint64_t tex0 = rd64(image + 0x58u);
                imageWidth = static_cast<float>(1u << ((tex0 >> 26) & 15u));
                imageHeight = static_cast<float>(1u << ((tex0 >> 30) & 15u));
            }
            // SBC_DUMP_2D_TEXTURE=<id>[,<id>...]: those textures, decoded, to build/texture2d_<id>.pam once each (a diagnostic).
            if (static const char *dump = std::getenv("SBC_DUMP_2D_TEXTURE"); dump && texture)
            {
                static std::map<int, bool> dumped;
                const std::string list = std::string(",") + dump + ",";
                if (!dumped[id] && list.find("," + std::to_string(id) + ",") != std::string::npos)
                {
                    dumped[id] = true;
                    char name[64];
                    std::snprintf(name, sizeof name, "build/texture2d_%d.pam", id);
                    if (FILE *f = std::fopen(name, "wb"))
                    {
                        std::fprintf(f, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", texture->width,
                                     texture->height);
                        std::fwrite(texture->rgba.data(), 4, texture->rgba.size(), f);
                        std::fclose(f);
                        std::printf("[sbc:2d] texture %d (image %08x) %ux%u dumped to %s\n", id,
                                    rd32(rd32(gp - 0x7cc0u) + 4u * static_cast<uint32_t>(id)), texture->width, texture->height, name);
                    }
                }
            }
            learnScreen(gp);
            const Screen &s = g_screen;

            const uint32_t flags = rd32(sprite + 8);
            const float w = rd16s(desc + 2), h = rd16s(desc + 4);
            float u0 = rd16s(desc + 8), v0 = rd16s(desc + 0xa), u1 = rd16s(desc + 0xc), v1 = rd16s(desc + 0xe);
            if (texture && texture != g_minimap && !g_minimapBuilding && std::min({u0, v0, u1, v1}) >= 0.0f)
            {
                const Part part{static_cast<uint32_t>(std::min(u0, u1)), static_cast<uint32_t>(std::min(v0, v1)),
                                static_cast<uint32_t>(std::abs(u1 - u0)), static_cast<uint32_t>(std::abs(v1 - v0))};
                if (part.width && part.height && part.x + part.width <= texture->width && part.y + part.height <= texture->height &&
                    (part.width < texture->width || part.height < texture->height))
                    if (auto cut = packPart(texture, image, part))
                    {
                        texture = cut;
                        u0 -= static_cast<float>(part.x), u1 -= static_cast<float>(part.x);
                        v0 -= static_cast<float>(part.y), v1 -= static_cast<float>(part.y);
                    }
            }
            const float px = rd16s(sprite + 0xc), py = rd16s(sprite + 0xe);
            const float sx = rdf(sprite + 0x10), sy = rdf(sprite + 0x14);
            const float x = rd16s(sprite), y = rd16s(sprite + 2);
            const float rx = rdf(sprite + 0x20), ry = rdf(sprite + 0x24), rz = rdf(sprite + 0x28);
            const bool rotated = (flags & 2u) != 0;
            // Flag 4: bilinear (0x262b50's TEX1 MMAG / MMIN 1), the UVs half a texel on (0x221870: texel x 16 | 8);
            // otherwise point sampling (MMAG / MMIN 0), the UVs 1/16 texel on (| 1).
            const bool bilinear = (flags & 4u) != 0;
            const float uvOffset = bilinear ? 0.5f : 1.0f / 16.0f;

            // The corners in the game's order: (0,0), (0,h), (w,0), (w,h), each with its UV and colour.
            const float cx[4] = {0, 0, w, w}, cy[4] = {0, h, 0, h};
            const float cu[4] = {u0, u0, u1, u1}, cv[4] = {v0, v1, v0, v1};
            Vertex corner[4];
            for (int i = 0; i < 4; ++i)
            {
                float vx = (cx[i] - px) * sx, vy = (cy[i] - py) * sy, vz = 0;
                if (rotated)
                {
                    // Rz, then Ry, then Rx (the game's 0x2222a0, 0x222150, 0x222010 in that order).
                    const float cz = std::cos(rz), sz = std::sin(rz);
                    float tx = cz * vx - sz * vy, ty = sz * vx + cz * vy;
                    vx = tx;
                    vy = ty;
                    const float cyy = std::cos(ry), syy = std::sin(ry);
                    tx = cyy * vx + syy * vz;
                    const float tz = -syy * vx + cyy * vz;
                    vx = tx;
                    vz = tz;
                    const float cxx = std::cos(rx), sxx = std::sin(rx);
                    ty = cxx * vy - sxx * vz;
                    vy = ty;
                }
                Vertex &v = corner[i];
                v.x = (vx + x) * s.scaleX + s.offsetX;
                v.y = (vy + y) * s.scaleY + s.offsetY;
                v.z = 0;
                const float tw = texture ? static_cast<float>(texture->width) : imageWidth;
                const float th = texture ? static_cast<float>(texture->height) : imageHeight;
                v.u = (cu[i] + uvOffset) / tw;
                v.v = (cv[i] + uvOffset) / th;
                v.rgba = rd32(sprite + 0x30 + ((flags & 1u) ? 4u * static_cast<uint32_t>(i) : 0u));
            }

            if (g_minimapBuilding && !noMinimap)
            {
                // Drawn into the minimap's work textures, not the screen: kept for composeMinimap (the build's frame
                // has the screen's offset and scale; its sprites are not rotated).
                MinimapSprite k;
                k.texture = texture;
                k.image = image;
                const float scaleX = s.scaleX ? s.scaleX : 1.0f, scaleY = s.scaleY ? s.scaleY : 1.0f;
                k.x0 = (corner[0].x - s.offsetX) / scaleX, k.y0 = (corner[0].y - s.offsetY) / scaleY;
                k.x1 = (corner[3].x - s.offsetX) / scaleX, k.y1 = (corner[3].y - s.offsetY) / scaleY;
                k.u0 = u0, k.v0 = v0, k.u1 = u1, k.v1 = v1;
                if (k.x1 < k.x0)
                    std::swap(k.x0, k.x1), std::swap(k.u0, k.u1);
                if (k.y1 < k.y0)
                    std::swap(k.y0, k.y1), std::swap(k.v0, k.v1);
                if (k.x1 > k.x0 && k.y1 > k.y0)
                    g_minimapSprites.push_back(std::move(k));
                return;
            }

            if (g_frameMask == 0xFFFFFFu && !rotated)
            {
                // Only the frame's alpha is written: kept as a mask for the DATE draws after it.
                AlphaSprite k;
                k.texture = texture;
                k.x0 = corner[0].x, k.y0 = corner[0].y, k.x1 = corner[3].x, k.y1 = corner[3].y;
                k.u0 = u0, k.v0 = v0, k.u1 = u1, k.v1 = v1;
                k.alpha = corner[0].rgba >> 24;
                if (k.x1 < k.x0)
                    std::swap(k.x0, k.x1), std::swap(k.u0, k.u1);
                if (k.y1 < k.y0)
                    std::swap(k.y0, k.y1), std::swap(k.v0, k.v1);
                if (trace())
                    std::printf("[sbc:2d] sprite %08x texture %d into the frame's alpha (%g, %g)-(%g, %g) alpha %02x\n", sprite,
                                id, k.x0, k.y0, k.x1, k.y1, k.alpha);
                if (k.x1 > k.x0 && k.y1 > k.y0)
                    g_alphaSprites.push_back(std::move(k));
                return;
            }
            bool hidden = false;
            if (g_date && texture && !rotated && !g_alphaSprites.empty())
                if (auto masked = maskedTexture(id, *texture, corner[0].x, corner[0].y, corner[3].x, corner[3].y, u0, v0, u1, v1, hidden))
                {
                    // Its own texture, the texels failing the test cleared: the whole of it on the sprite.
                    texture = masked;
                    const float uvs[4][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
                    for (int i = 0; i < 4; ++i)
                    {
                        corner[i].u = u1 < u0 ? 1.0f - uvs[i][0] : uvs[i][0];
                        corner[i].v = v1 < v0 ? 1.0f - uvs[i][1] : uvs[i][1];
                    }
                    if (trace())
                        std::printf("[sbc:2d] sprite %08x texture %d masked by the frame's alpha (DATM %d)\n", sprite, id,
                                    g_date - 1);
                }
            if (hidden)
            {
                if (trace())
                    std::printf("[sbc:2d] sprite %08x texture %d fails the destination alpha test everywhere\n", sprite, id);
                return;
            }

            Quad q;
            q.id = id;
            q.caller = ctx->r[31].uw[0];
            q.bucket = rd32(gp - 0x7e80u);
            q.order = g_order++;
            q.texture = texture;
            Material &m = q.material;
            m.textured = texture != nullptr;
            // Flag 0x100: added to the screen (0x22297c: ALPHA_1 Cs x As + Cd, TEST_1 alpha greater than 0x10), as the
            // map page's lens glints over the zoomed map; otherwise blended (ALPHA_1 (Cs - Cd) x As + Cd).
            const bool additive = (flags & 0x100u) != 0;
            m.blend = additive ? Material::Blend::Additive : Material::Blend::Alpha;
            m.alphaTest = additive;
            m.alphaRef = additive ? 0x10 : 0;
            m.depthTest = false;
            m.depthWrite = false;
            m.nearest = !bilinear;
            m.clampU = m.clampV = true;
            m.textureAlpha = true;
            m.tex0 = texture ? texture->key : 0;
            if (offscreen)
            {
                // DECAL, no texture alpha (TEX0 TFX 1, TCC 0): the image's colour at the sprite's alpha.
                q.offscreen = true;
                m.textured = true;
                m.fromFrame = 1;
                m.source = draw3d::kOffscreenImage;
                m.textureAlpha = false;
                m.textureFunction = Material::TextureFunction::Decal;
            }
            const int order[6] = {0, 1, 2, 2, 1, 3};
            for (int i = 0; i < 6; ++i)
                q.v[i] = corner[order[i]];
            if (trace())
                std::printf("[sbc:2d] sprite %08x bucket %u texture %d (%gx%g uv %g,%g-%g,%g) at (%g, %g)-(%g, %g) rgba %08x flags %x\n",
                            sprite, q.bucket, id, w, h, u0, v0, u1, v1, corner[0].x, corner[0].y, corner[3].x, corner[3].y,
                            corner[0].rgba, flags);
            if (trace())
                std::printf("[sbc:2d]   from %08x, sp %08x (its saved ra %08x)\n", ctx->r[31].uw[0], ctx->r[29].uw[0],
                            rd32(ctx->r[29].uw[0]));
            g_quads.push_back(std::move(q));
        }

        // A text glyph (0x223170, from the font system's string drawer 0x223030 after it decoded the glyph into the
        // glyph TEXimage at 0x5bc4b0 with _g2dFontDecode): a0 the string entry (+4 x, +8 y, +0xc w, +0x10 h as ints in
        // the font's units, +0x14 Z, +0x20..+0x2c R, G, B, A), a1 the sprite template (UV at +0x30 and +0x40, 12.4
        // texels). The game's screen terms: offset gp-0x7fdc / gp-0x7fd8, scale gp-0x7fd4 / gp-0x7fd0.
        void glyph(uint8_t *rdram, R5900Context *ctx, Runtime *)
        {
            g_ram = rdram;
            const uint32_t entry = ctx->r[4].uw[0], tmpl = ctx->r[5].uw[0], gp = ctx->r[28].uw[0];
            ctx->pc = ctx->r[31].uw[0];
            const std::shared_ptr<const Texture> texture = textureOf(0x5bc4b0u);
            const float sx = rdf(gp - 0x7fd4u), sy = rdf(gp - 0x7fd0u);
            const int32_t ox = static_cast<int32_t>(rd32(gp - 0x7fdcu)), oy = static_cast<int32_t>(rd32(gp - 0x7fd8u));
            const int32_t x = static_cast<int32_t>(rd32(entry + 4)), y = static_cast<int32_t>(rd32(entry + 8));
            const int32_t w = static_cast<int32_t>(rd32(entry + 0xc)), h = static_cast<int32_t>(rd32(entry + 0x10));
            const float x0 = static_cast<float>(ox + static_cast<int32_t>(static_cast<float>(x) * sx));
            const float y0 = static_cast<float>(oy + static_cast<int32_t>(static_cast<float>(y) * sy));
            const float x1 = x0 + static_cast<float>(static_cast<int32_t>(static_cast<float>(w) * sx));
            const float y1 = y0 + static_cast<float>(static_cast<int32_t>(static_cast<float>(h) * sy));
            const uint32_t uv0 = rd32(tmpl + 0x30), uv1 = rd32(tmpl + 0x40);
            const float tw = texture ? static_cast<float>(texture->width) : 1.0f, th = texture ? static_cast<float>(texture->height) : 1.0f;
            const float u0 = static_cast<float>(uv0 & 0x3FFFu) / 16.0f / tw, v0 = static_cast<float>((uv0 >> 16) & 0x3FFFu) / 16.0f / th;
            const float u1 = static_cast<float>(uv1 & 0x3FFFu) / 16.0f / tw, v1 = static_cast<float>((uv1 >> 16) & 0x3FFFu) / 16.0f / th;
            const uint32_t rgba = (rd32(entry + 0x20) & 0xFFu) | ((rd32(entry + 0x24) & 0xFFu) << 8) |
                                  ((rd32(entry + 0x28) & 0xFFu) << 16) | ((rd32(entry + 0x2c) & 0xFFu) << 24);
            Quad q;
            q.bucket = rd32(gp - 0x7e80u);
            q.order = g_order++;
            q.texture = texture;
            q.text = true;
            q.glyph = static_cast<uint16_t>(rd32(entry) & 0xFFFFu);
            Material &m = q.material;
            m.textured = texture != nullptr;
            m.blend = Material::Blend::Alpha;
            m.depthTest = false;
            m.depthWrite = false;
            m.nearest = false;
            m.clampU = m.clampV = true;
            m.textureAlpha = true;
            m.tex0 = texture ? texture->key : 0;
            const float cx[4] = {x0, x0, x1, x1}, cy[4] = {y0, y1, y0, y1};
            const float cu[4] = {u0, u0, u1, u1}, cv[4] = {v0, v1, v0, v1};
            Vertex corner[4];
            for (int i = 0; i < 4; ++i)
            {
                corner[i].x = cx[i];
                corner[i].y = cy[i];
                corner[i].u = cu[i];
                corner[i].v = cv[i];
                corner[i].rgba = rgba;
            }
            const int order[6] = {0, 1, 2, 2, 1, 3};
            for (int i = 0; i < 6; ++i)
                q.v[i] = corner[order[i]];
            g_quads.push_back(std::move(q));
        }

        bozo::render::Screen rendererScreen()
        {
            bozo::render::Screen s;
            s.originX = g_screen.offsetX;
            s.originY = g_screen.offsetY;
            s.width = 640.0f * (g_screen.scaleX ? g_screen.scaleX : 1.0f);
            s.height = 448.0f * (g_screen.scaleY ? g_screen.scaleY : 1.0f);
            return s;
        }
    } // namespace

    std::shared_ptr<const bozo::render::Texture> textureOfImage(uint8_t *rdram, uint32_t image)
    {
        g_ram = rdram;
        return textureOf(image);
    }

    namespace
    {
        // The menus' copy of the screen (0x27fa80, from 0x27f640 and 0x2807e0 as a menu opens; M_03_02's entrance too):
        // the 640 x 448 frame buffer read back in 64 x 224 tiles (0x27fc70: sceGsSetDefStoreImage, sceGsExecStoreImage)
        // and halved (0x27fb60: 2 x 2 averages, alpha 0x80) into ten buffers of 32 x 224 pixels at *(0x5f5c90 + 4 n), the
        // columns of a 320 x 224 picture the menu is drawn over. Natively: the picture the window presents next
        // (Renderer::readPicture: the 3D, the 2D, before the settings window), averaged down to 320 x 224 and laid out the
        // same way. Nothing presents (headless): the buffers stay as they are.
        bool g_grabbed = false; // the menus' copy of the screen filled once (the save's picture is made from it)

        void screenGrab(uint8_t *rdram, R5900Context *ctx, Runtime *)
        {
            ctx->pc = ctx->r[31].uw[0];
            g_ram = rdram;
            const bozo::render::Screen s = rendererScreen();
            std::vector<uint32_t> rgba;
            if (!Renderer::instance().readPicture(0.0f, 0.0f, s.width, s.height, 320, 224, rgba) || rgba.size() != 320u * 224u)
            {
                if (static int told = 0; told++ < 4)
                    std::printf("[sbc:2d] screen grab (0x27fa80): no picture (nothing presents); the menu's background buffers "
                                "are left as they are\n");
                return;
            }
            for (uint32_t n = 0; n < 10; ++n)
            {
                const uint32_t buffer = rd32(0x5f5c90u + 4u * n) & 0x1FFFFFFu;
                if (buffer < 0x100000u || buffer + 32u * 224u * 4u > 0x2000000u)
                    continue;
                for (uint32_t y = 0; y < 224; ++y)
                    std::memcpy(g_ram + buffer + y * 32u * 4u, &rgba[y * 320u + n * 32u], 32u * 4u);
            }
            g_grabbed = true;
            if (static int told = 0; told++ < 4 || trace())
                std::printf("[sbc:2d] screen grab (0x27fa80): the presented picture, 320 x 224, into the ten buffers at "
                            "0x5f5c90\n");
        }

        // The save's picture: 0x316d50 (from the save's state 0x31b3f0) reads back a 64 x 64 GS target that 0x31b440's
        // draws filled, with 0x3170a0(block, x, y, width, height, buffer): sceGsSetDefStoreImage / sceGsExecStoreImage in
        // strips, then each pixel's alpha set to 0x80. That target is not drawn natively. The picture is the one the menu
        // shows behind the save book: the menus' copy of the screen in its ten buffers at 0x5f5c90 (the screen grab above,
        // slate-tinted by the save screen's fade as on the console, whose menu draws those buffers as they are), averaged
        // down to width x height; without a copy (headless), the presented picture.
        void storeImage(uint8_t *rdram, R5900Context *ctx, Runtime *)
        {
            ctx->pc = ctx->r[31].uw[0];
            g_ram = rdram;
            const int width = static_cast<int16_t>(ctx->r[7].uw[0]), height = static_cast<int16_t>(ctx->r[8].uw[0]);
            const uint32_t buffer = ctx->r[9].uw[0] & 0x1FFFFFFu;
            if (width <= 0 || height <= 0 || buffer < 0x100000u || buffer + uint64_t(width) * height * 4u > 0x2000000u)
                return;
            std::vector<uint32_t> out(size_t(width) * height, 0x80000000u);
            uint32_t columns[10];
            bool copy = g_grabbed;
            for (uint32_t n = 0; n < 10 && copy; ++n)
            {
                columns[n] = rd32(0x5f5c90u + 4u * n) & 0x1FFFFFFu;
                copy = columns[n] >= 0x100000u && columns[n] + 32u * 224u * 4u <= 0x2000000u;
            }
            // (Widescreen: the copy is the wide scene; the picture is its middle, 240 of its 320 columns, in its shape.)
            const int from = wide::on() ? 40 : 0, span = 320 - 2 * from;
            if (copy)
                for (int y = 0; y < height; ++y)
                    for (int x = 0; x < width; ++x)
                    {
                        // A box average over the 320 x 224 copy (32-pixel columns, one per buffer).
                        const int x0 = from + x * span / width, x1 = std::max(x0 + 1, from + (x + 1) * span / width);
                        const int y0 = y * 224 / height, y1 = std::max(y0 + 1, (y + 1) * 224 / height);
                        uint32_t sum[3] = {}, n = 0;
                        for (int v = y0; v < y1; ++v)
                            for (int u = x0; u < x1; ++u, ++n)
                            {
                                const uint32_t p = rd32(columns[u / 32] + uint32_t(v * 32 + u % 32) * 4u);
                                for (int c = 0; c < 3; ++c)
                                    sum[c] += (p >> (8 * c)) & 0xFF;
                            }
                        out[size_t(y) * width + x] = sum[0] / n | (sum[1] / n) << 8 | (sum[2] / n) << 16 | 0x80000000u;
                    }
            else
            {
                const bozo::render::Screen s = rendererScreen();
                std::vector<uint32_t> rgba;
                const float cut = wide::on() ? s.width / 8.0f : 0.0f;
                if (Renderer::instance().readPicture(cut, 0.0f, s.width - 2.0f * cut, s.height, width, height, rgba) &&
                    rgba.size() == out.size())
                    for (size_t i = 0; i < out.size(); ++i)
                        out[i] = (rgba[i] & 0xFFFFFFu) | 0x80000000u;
            }
            std::memcpy(g_ram + buffer, out.data(), out.size() * 4u);
            if (static int told = 0; told++ < 4 || trace())
                std::printf("[sbc:2d] save picture (0x3170a0): %d x %d into %x, from the %s\n", width, height, buffer,
                            copy ? "menu's copy of the screen" : "presented picture");
        }
    } // namespace

    bool minimapSite(uint8_t *rdram, R5900Context *, Runtime *, uint32_t pc)
    {
        g_ram = rdram;
        if (pc == 0x301e70u)
        {
            g_minimapBuilding = true;
            g_minimapSprites.clear();
        }
        else if (g_minimapBuilding)
        {
            g_minimapBuilding = false;
            composeMinimap();
            if (static int traced = 0; trace() && traced++ < 4)
                std::printf("[sbc:2d] minimap: %zu sprites kept, picture %s\n", g_minimapSprites.size(),
                            g_minimap ? "composed" : "not composed");
        }
        return false; // the instruction runs as it is
    }

    bool offscreenCopySite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_ram = rdram;
        const uint32_t object = ctx->r[4].uw[0], gp = ctx->r[28].uw[0];
        const uint32_t id = rd32(object + 0xe0u);
        const uint32_t image = id < rd32(gp - 0x7cccu) ? rd32(rd32(gp - 0x7cc0u) + 4u * id) : 0u;
        if (image != g_offscreenImage && trace())
            std::printf("[sbc:2d] the frame preview's texture %u: TEXimage %08x (its copy from %04x)\n", id, image,
                        rd32(object + 0x20u) & 0x3FFFu);
        g_offscreenImage = image;
        return false; // the function runs as it is
    }

    bool gsStateSite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t pc)
    {
        g_ram = rdram;
        if (pc == 0x2629a0u)
        {
            g_frameMask = ctx->r[7].uw[0] & 0xFFFFFFFFu; // FRAME_1's FBMSK (a3)
            if (trace())
                std::printf("[sbc:2d] FRAME fbp %x fbw %u psm %x mask %08x after %u quads, from %08x\n", ctx->r[4].uw[0],
                            ctx->r[5].uw[0], ctx->r[6].uw[0], g_frameMask, g_order, ctx->r[31].uw[0]);
        }
        else
            g_date = ctx->r[8].uw[0] & 1u ? 1 + static_cast<int>(ctx->r[9].uw[0] & 1u) : 0; // TEST_1's DATE (t0), DATM (t1)
        return false; // the instruction runs as it is
    }

    void install(bozo::port::Registry &r)
    {
        Renderer &renderer = Renderer::instance();
        renderer.setEnabled(true);
        renderer.setPresentsAlone(true);
        renderer.setClearColour(0);
        r.registerFunction(0x222780, spriteSetPkt); // g2dSpriteSetPkt
        r.registerFunction(0x223170, glyph);        // the font system's glyph sprite
        r.registerFunction(0x27fa80, screenGrab);   // the menus' half-size copy of the screen
        r.registerFunction(0x3170a0, storeImage);   // the save's picture, read back from a GS target
    }

    uint32_t quadsMade() { return g_order; }

    bool madeBefore(uint32_t bucket, uint32_t quads)
    {
        return std::any_of(g_quads.begin(), g_quads.end(), [&](const Quad &q) { return before(q, bucket, quads); });
    }

    namespace
    {
        // ---- Widescreen ----------------------------------------------------------------------------------------------
        // A wide frame (sbc_wide.cpp: the 3D 4/3 wider in the same 640 x 448 frame, shown 16:9): the 2D, made for 4:3,
        // would be stretched 4/3. It is narrowed 3/4 instead, which keeps its shapes, in one of three ways:
        // - Stretched with the picture: a quad over the whole width in a frame with 3D (a fade, the pause's dim, a
        //   cutscene's bars), and the menus' copy of the screen (0x27f740's ten columns: the wide scene, behind the book).
        // - A picture (a textured quad over the whole screen from a large texture: the title's frame, the book's page):
        //   the frame's 2D narrowed about the middle as one, so the page and what is on it keep their places, cut at
        //   the 4:3 picture's edges (the title's panorama, wider than the screen); beside it the copy of the screen, or
        //   black.
        // - Otherwise piece by piece, each about the edge it is near: the pieces are the quads whose extents touch (a
        //   panel, its frame, its text: text joins what is within a word's gap of it, or a line's below it, other
        //   sprites only what they touch); a quad over most of the screen, or a thin one over most of its width (a band),
        //   is a piece of its own, and a piece wholly inside one joins it (its content). A piece within a quarter of the width of an edge (not across the middle)
        //   keeps its distance from that edge (the HUD, the side menus), and so does one across the middle but close to
        //   one edge and far from the other (the town's map, on the right); any other about the middle (dialogue,
        //   prompts).
        // SBC_WIDE_TRACE=1 prints each frame's quads, their pieces and anchors.
        constexpr uint32_t kScreenCopyDraw = 0x27f740u; // the menus' copy of the screen, drawn (ten 64 x 448 columns)

        // A sprite's quad (two triangles over a rectangle, u and v along its axes) cut to the columns [x0, x1], its
        // texture coordinates with it; a turned one (not along the axes) is left whole.
        void clipX(Quad &q, float x0, float x1)
        {
            float lo = 1e9f, hi = -1e9f;
            for (const Vertex &v : q.v)
                lo = std::min(lo, v.x), hi = std::max(hi, v.x);
            if (lo >= x0 && hi <= x1)
                return;
            float uLo = 0, uHi = 0;
            for (const Vertex &v : q.v)
            {
                if (v.x != lo && v.x != hi)
                    return;
                (v.x == lo ? uLo : uHi) = v.u;
            }
            for (const Vertex &v : q.v)
                if ((v.x == lo ? uLo : uHi) != v.u)
                    return;
            if (hi <= x0 || lo >= x1)
            {
                for (Vertex &v : q.v)
                    v.x = lo, v.rgba &= 0x00FFFFFFu; // (wholly outside: nothing)
                return;
            }
            const float a = std::max(lo, x0), b = std::min(hi, x1);
            for (Vertex &v : q.v)
            {
                const float x = v.x == lo ? a : b;
                v.u = uLo + (uHi - uLo) * (x - lo) / (hi - lo);
                v.x = x;
            }
        }

        void adaptWide(std::vector<Quad> &quads, const bozo::render::Screen &s, bool scene)
        {
            const float left = s.originX, w = s.width, right = left + w, top = s.originY, h = s.height, mid = left + w * 0.5f;
            static const bool traced = std::getenv("SBC_WIDE_TRACE") != nullptr;
            struct Box { size_t quad; float x0, y0, x1, y1; };
            std::vector<Box> boxes;
            std::vector<size_t> narrowed; // a picture's frame: every quad but the copy
            bool picture = false;
            for (size_t i = 0; i < quads.size(); ++i)
            {
                const Quad &q = quads[i];
                Box b{i, 1e9f, 1e9f, -1e9f, -1e9f};
                for (const Vertex &v : q.v)
                    b.x0 = std::min(b.x0, v.x), b.x1 = std::max(b.x1, v.x), b.y0 = std::min(b.y0, v.y), b.y1 = std::max(b.y1, v.y);
                const bool whole = b.x0 <= left + 0.5f && b.x1 >= right - 0.5f;
                if (traced)
                    std::printf("[sbc:wide] quad %zu %s id %d caller %08x rgba %08x %.1f,%.1f-%.1f,%.1f\n", i,
                                q.caller == kScreenCopyDraw ? "copy" : whole ? "whole" : q.text ? "text" : "sprite", q.id,
                                q.caller, q.v[0].rgba, b.x0 - left, b.y0 - top, b.x1 - left, b.y1 - top);
                if (q.caller == kScreenCopyDraw)
                    continue;
                // (A picture's texels span 256 or more across: the pause's dim, a small piece of its sheet stretched
                // over the screen, is not one.)
                float u0 = 1e9f, u1 = -1e9f;
                for (const Vertex &v : q.v)
                    u0 = std::min(u0, v.u), u1 = std::max(u1, v.u);
                if (whole && q.texture && (u1 - u0) * float(q.texture->width) >= 256.0f && b.y1 - b.y0 > 0.5f * h)
                    picture = true;
                narrowed.push_back(i);
                if (whole && scene)
                    continue;
                if (!whole && !(b.x1 <= left || b.x0 >= right || b.y1 <= top || b.y0 >= top + h))
                    boxes.push_back(b);
            }
            if (picture)
            {
                const float x0 = mid - w * 0.375f, x1 = mid + w * 0.375f;
                for (size_t i : narrowed)
                {
                    for (Vertex &v : quads[i].v)
                        v.x = mid + (v.x - mid) * 0.75f;
                    clipX(quads[i], x0, x1);
                }
                if (traced)
                    std::printf("[sbc:wide] a picture: %zu quads narrowed about the middle\n", narrowed.size());
                return;
            }
            if (boxes.empty())
                return;
            std::vector<size_t> order(boxes.size()), parent(boxes.size());
            for (size_t i = 0; i < boxes.size(); ++i)
                order[i] = parent[i] = i;
            std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return boxes[a].x0 < boxes[b].x0; });
            const auto find = [&](size_t i) { while (parent[i] != i) i = parent[i] = parent[parent[i]]; return i; };
            constexpr float kTextGapX = 10.0f, kGapX = 1.0f, kGapY = 1.0f, kTextGapY = 8.0f;
            const auto large = [&](const Box &b) { return b.x1 - b.x0 > 0.35f * w && b.y1 - b.y0 > 0.35f * h; };
            // A band: a thin sprite over most of the width (the concert's lyric bar). A piece of its own, as a large one:
            // what only touches it (the note lane above it, through the crowd's "Boooo!") keeps its own anchor.
            const auto band = [&](const Box &b) {
                return !quads[b.quad].text && b.x1 - b.x0 > 0.8f * w && b.y1 - b.y0 < 0.15f * h;
            };
            const auto alone = [&](const Box &b) { return large(b) || band(b); };
            // What lies wholly inside a band (its lyric) is its content, joined to it below and to nothing else: a long
            // line would otherwise reach what touches the band.
            std::vector<char> banded(boxes.size(), 0);
            for (const Box &B : boxes)
                if (band(B))
                    for (size_t i = 0; i < boxes.size(); ++i)
                        if (&boxes[i] != &B && boxes[i].x0 >= B.x0 - 1.0f && boxes[i].x1 <= B.x1 + 1.0f &&
                            boxes[i].y0 >= B.y0 - 1.0f && boxes[i].y1 <= B.y1 + 1.0f)
                            banded[i] = 1;
            for (size_t a = 0; a < order.size(); ++a)
                for (size_t c = a + 1; c < order.size() && boxes[order[c]].x0 <= boxes[order[a]].x1 + kTextGapX; ++c)
                {
                    const Box &p = boxes[order[a]], &q = boxes[order[c]];
                    const bool text = quads[p.quad].text || quads[q.quad].text;
                    const bool bothText = quads[p.quad].text && quads[q.quad].text;
                    if (!text && q.x0 > p.x1 + kGapX)
                        continue;
                    if (alone(p) || alone(q) || banded[order[a]] || banded[order[c]])
                        continue;
                    const float gapY = bothText ? kTextGapY : kGapY;
                    if (q.y0 <= p.y1 + gapY && p.y0 <= q.y1 + gapY)
                        parent[find(order[c])] = find(order[a]);
                }
            // A band's own caps (sprites as tall as it, at its ends: the garage's title bar, its left end under "Port
            // Motors") join it, with what joined them: the bar stays whole. What only touches it at another height (the
            // concert's "Boooo!") does not.
            for (size_t b = 0; b < boxes.size(); ++b)
                if (band(boxes[b]))
                {
                    const Box &B = boxes[b];
                    for (size_t i = 0; i < boxes.size(); ++i)
                    {
                        const Box &C = boxes[i];
                        if (i != b && !alone(C) && std::fabs(C.y0 - B.y0) <= 1.0f && std::fabs(C.y1 - B.y1) <= 1.0f &&
                            C.x1 >= B.x0 - 1.0f && C.x0 <= B.x1 + 1.0f)
                            parent[find(i)] = find(b);
                    }
                }
            std::vector<float> g0(boxes.size()), g1(boxes.size()), h0(boxes.size()), h1(boxes.size());
            const auto extents = [&]
            {
                std::fill(g0.begin(), g0.end(), 1e9f), std::fill(g1.begin(), g1.end(), -1e9f);
                std::fill(h0.begin(), h0.end(), 1e9f), std::fill(h1.begin(), h1.end(), -1e9f);
                for (size_t i = 0; i < boxes.size(); ++i)
                {
                    const size_t r = find(i);
                    g0[r] = std::min(g0[r], boxes[i].x0), g1[r] = std::max(g1[r], boxes[i].x1);
                    h0[r] = std::min(h0[r], boxes[i].y0), h1[r] = std::max(h1[r], boxes[i].y1);
                }
            };
            extents();
            for (size_t l = 0; l < boxes.size(); ++l)
            {
                if (!alone(boxes[l]))
                    continue;
                const Box &L = boxes[l];
                for (size_t i = 0; i < boxes.size(); ++i)
                    if (const size_t r = find(i); r == i && r != find(l) && g0[r] >= L.x0 - 1.0f && g1[r] <= L.x1 + 1.0f &&
                                                  h0[r] >= L.y0 - 1.0f && h1[r] <= L.y1 + 1.0f)
                        parent[r] = find(l);
            }
            extents();
            for (size_t i = 0; i < boxes.size(); ++i)
            {
                const size_t r = find(i);
                const float marginLeft = g0[r] - left, marginRight = right - g1[r];
                const bool across = g0[r] < mid && g1[r] > mid;
                float anchor = mid;
                if (!across && g1[r] <= mid && marginLeft < 0.25f * w)
                    anchor = left;
                else if (!across && g0[r] >= mid && marginRight < 0.25f * w)
                    anchor = right;
                else if (across && marginLeft < 0.1f * w && marginRight > 3.0f * std::max(marginLeft, 8.0f))
                    anchor = left;
                else if (across && marginRight < 0.1f * w && marginLeft > 3.0f * std::max(marginRight, 8.0f))
                    anchor = right;
                Quad &q = quads[boxes[i].quad];
                if (traced)
                    std::printf("[sbc:wide]   quad %zu piece %zu %.1f-%.1f anchor %.0f\n", boxes[i].quad, r, g0[r] - left,
                                g1[r] - left, anchor - left);
                for (Vertex &v : q.v)
                    v.x = anchor + (v.x - anchor) * 0.75f;
            }
        }
    } // namespace

    namespace
    {
        // ---- The port's menu in the pause menu (sbc_menu.cpp), in the game's font ------------------------------------
        // The font system's font (its header *(0x5bc448), "FONT"): 24 x 24 glyphs in pairs, a pair's 4-bit texels two
        // glyphs' 2 bits each (the first glyph the low two). *(0x5bc44c) the glyphs (0x90 bytes a glyph, a pair's 0x120
        // bytes together), *(0x5bc450) each code's glyph (shorts, 0xffff none). The texture the game draws a glyph from
        // (TEXimage 0x5bc4b0, its CLUT picking the glyph's two bits) is white, alpha 0, 0x2a, 0x55, 0x80; the vertex
        // colour tints it. Widths: 0x428da0, 8 bytes a character {code, 0, x, y, width} (shorts), the advance
        // size / 2 + width x size / 24 (0x2253f8, 0x223c60), at the size the glyph is drawn (24 its own).
        constexpr uint32_t kFontHeader = 0x5bc448u, kFontGlyphs = 0x5bc44cu, kFontCodes = 0x5bc450u, kFontWidths = 0x428da0u;
        constexpr uint32_t kFontMagic = 0x544e4f46u; // "FONT"
        // The codes 32 to 127 in an atlas: 24 x 24 glyphs, each in a 32 x 32 cell with 4 clear texels around it, so that
        // filtering (and the levels texture smoothing makes) never reaches a neighbour's glyph: the game draws each glyph
        // from a 24 x 24 texture of its own.
        constexpr int kCell = 24, kPad = 4, kStride = kCell + 2 * kPad, kAtlasColumns = 16, kAtlasRows = 6;

        struct PortFont
        {
            uint32_t glyphs = 0, codes = 0;
            uint64_t hash = 0;
            std::shared_ptr<Texture> atlas;
            bool has[128] = {};
            int16_t x[128] = {}, y[128] = {}, width[128] = {};
            bool widths = false;
            std::unordered_map<uint16_t, char> code; // a glyph's character (the text read back)
        };
        PortFont g_font;

        bool fontReady()
        {
            const uint32_t header = rd32(kFontHeader), glyphs = rd32(kFontGlyphs), codes = rd32(kFontCodes);
            if (!header || header >= 0x2000000u || rd32(header) != kFontMagic || !glyphs || glyphs >= 0x2000000u || !codes ||
                codes >= 0x2000000u)
                return false;
            if (!g_font.widths)
            {
                g_font.widths = true;
                for (uint32_t a = kFontWidths, n = 0; n < 256u && ptr(a)[0]; a += 8u, ++n)
                {
                    const uint8_t c = ptr(a)[0];
                    if (c < 128u)
                    {
                        int16_t v[3];
                        std::memcpy(v, ptr(a + 2u), sizeof v);
                        g_font.x[c] = v[0], g_font.y[c] = v[1], g_font.width[c] = v[2];
                    }
                }
            }
            const uint64_t hash = bozo::hash::xxh64(ptr(codes + 64u), 192u, glyphs);
            if (g_font.atlas && g_font.hash == hash && g_font.glyphs == glyphs)
                return true;
            auto atlas = std::make_shared<Texture>();
            atlas->width = kStride * kAtlasColumns;
            atlas->height = kStride * kAtlasRows;
            atlas->rgba.assign(static_cast<size_t>(atlas->width) * atlas->height, 0x00FFFFFFu);
            atlas->key = 0x5bc0f0e700000000ull ^ (hash & 0xFFFFFFFFull);
            atlas->version = ++g_textureVersion;
            g_font.code.clear();
            static const uint32_t alpha[4] = {0x00u, 0x2au, 0x55u, 0x80u};
            for (uint32_t c = 32; c < 128u; ++c)
            {
                uint16_t index;
                std::memcpy(&index, ptr(codes + 2u * c), 2);
                g_font.has[c] = index != 0xFFFFu;
                if (!g_font.has[c])
                    continue;
                g_font.code.emplace(index, static_cast<char>(c));
                const uint8_t *pair = ptr(glyphs + (index & ~1u) * 0x90u);
                const uint32_t shift = (index & 1u) * 2u;
                const uint32_t cx = (c - 32u) % kAtlasColumns * kStride + kPad, cy = (c - 32u) / kAtlasColumns * kStride + kPad;
                for (uint32_t y = 0; y < kCell; ++y)
                    for (uint32_t x = 0; x < kCell; ++x)
                    {
                        const uint8_t byte = pair[y * 12u + x / 2u];
                        const uint32_t v = ((x & 1u ? byte >> 4 : byte & 15u) >> shift) & 3u;
                        atlas->rgba[(cy + y) * atlas->width + cx + x] = 0x00FFFFFFu | alpha[v] << 24;
                    }
            }
            g_font.glyphs = glyphs, g_font.codes = codes, g_font.hash = hash, g_font.atlas = atlas;
            return true;
        }

        float advance(unsigned char c, float size)
        {
            const int s = static_cast<int>(size);
            return static_cast<float>(s / 2 + static_cast<int>(static_cast<float>(c < 128u ? g_font.width[c] : 0) * size / 24.0f));
        }

        float textWidth(const std::string &text, float size)
        {
            float w = 0;
            for (const char ch : text)
                w += advance(static_cast<unsigned char>(ch), size);
            return w;
        }

        // A line of the port's in the game's font, as the game draws its glyphs (its 640 x 448 frame on the screen).
        void addLine(const menu::Line &line, const bozo::render::Screen &s)
        {
            const float kx = s.width / 640.0f, ky = s.height / 448.0f;
            float x = line.align == menu::Align::Centre ? line.x - textWidth(line.text, line.size) * 0.5f : line.x;
            for (const char ch : line.text)
            {
                const unsigned char c = static_cast<unsigned char>(ch);
                if (c > 32u && c < 128u && g_font.has[c])
                {
                    const float x0 = s.originX + (x + static_cast<float>(g_font.x[c]) * line.size / 24.0f) * kx;
                    const float y0 = s.originY + (line.y + static_cast<float>(g_font.y[c]) * line.size / 24.0f) * ky;
                    const float x1 = x0 + line.size * kx, y1 = y0 + line.size * ky;
                    const float tw = static_cast<float>(g_font.atlas->width), th = static_cast<float>(g_font.atlas->height);
                    const float u0 = static_cast<float>((c - 32u) % kAtlasColumns * kStride + kPad) / tw;
                    const float v0 = static_cast<float>((c - 32u) / kAtlasColumns * kStride + kPad) / th;
                    const float u1 = u0 + kCell / tw, v1 = v0 + kCell / th;
                    Quad q;
                    q.bucket = ~0u;
                    q.order = g_order++;
                    q.texture = g_font.atlas;
                    q.text = true;
                    Material &m = q.material;
                    m.textured = true;
                    m.blend = Material::Blend::Alpha;
                    m.depthTest = false;
                    m.depthWrite = false;
                    m.nearest = false;
                    m.clampU = m.clampV = true;
                    m.textureAlpha = true;
                    m.tex0 = g_font.atlas->key;
                    const float cx[4] = {x0, x0, x1, x1}, cy[4] = {y0, y1, y0, y1};
                    const float cu[4] = {u0, u0, u1, u1}, cv[4] = {v0, v1, v0, v1};
                    const int order[6] = {0, 1, 2, 2, 1, 3};
                    for (int i = 0; i < 6; ++i)
                    {
                        Vertex &v = q.v[i];
                        v.x = cx[order[i]], v.y = cy[order[i]], v.u = cu[order[i]], v.v = cv[order[i]];
                        v.rgba = line.rgba;
                    }
                    g_quads.push_back(std::move(q));
                }
                x += advance(c, line.size);
            }
        }

        // The pause menu (START): "~PAUSE~", a sprite of texture 15099 (its sheet; the whole-screen dim is another piece
        // of it), then the rows, lines of text under it, the last "Resume.". Read from the frame's 2D (the rows' glyphs
        // back to their characters), handed to the port's menu, and its lines added.
        constexpr int16_t kPauseSheet = 15099;

        void portMenu(const bozo::render::Screen &s)
        {
            const float kx = s.width / 640.0f, ky = s.height / 448.0f;
            menu::Pause pause;
            size_t title = g_quads.size();
            float titleBottom = 0;
            for (size_t i = 0; i < g_quads.size(); ++i)
            {
                const Quad &q = g_quads[i];
                if (q.text || q.id != kPauseSheet)
                    continue;
                float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
                for (const Vertex &v : q.v)
                    x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
                if (x1 - x0 < 0.6f * s.width && y1 - y0 < 40.0f * ky)
                    title = i, titleBottom = y1;
            }
            struct Row
            {
                float y, x;
                std::vector<std::pair<float, uint16_t>> glyphs;
                std::vector<size_t> quads;
            };
            std::vector<Row> rows;
            const bool font = title < g_quads.size() && g_ram && fontReady(); // (only for the pause menu)
            if (font)
                for (size_t i = title + 1; i < g_quads.size(); ++i)
                {
                    const Quad &q = g_quads[i];
                    if (!q.text)
                        continue;
                    float x0 = 1e9f, y0 = 1e9f;
                    for (const Vertex &v : q.v)
                        x0 = std::min(x0, v.x), y0 = std::min(y0, v.y);
                    if (y0 < titleBottom)
                        continue;
                    auto it = std::find_if(rows.begin(), rows.end(), [&](const Row &r) { return std::fabs(r.y - y0) < 1.0f; });
                    if (it == rows.end())
                    {
                        rows.push_back({y0, x0, {}, {}});
                        it = rows.end() - 1;
                        pause.size = (q.v[5].y - q.v[0].y) / ky;
                        pause.rgba = (q.v[0].rgba & 0x00FFFFFFu) | 0x80000000u;
                    }
                    it->x = std::min(it->x, x0);
                    it->glyphs.push_back({x0, q.glyph});
                    it->quads.push_back(i);
                }
            std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.y < b.y; });
            if (!rows.empty())
            {
                // The last row reads "Resume." (the pause menu, not its question "Return?" with Yes / No).
                Row &last = rows.back();
                std::sort(last.glyphs.begin(), last.glyphs.end());
                std::string text;
                for (const auto &g : last.glyphs)
                {
                    const auto it = g_font.code.find(g.second);
                    text += it == g_font.code.end() ? '?' : it->second;
                }
                pause.shown = text == "Resume.";
                pause.rows = static_cast<int>(rows.size());
                pause.x = (last.x - s.originX) / kx;
                pause.lastY = (last.y - s.originY) / ky;
                pause.pitch = rows.size() > 1 ? (rows[1].y - rows[0].y) / ky : 24.0f;
                pause.size = std::max(8.0f, pause.size);
                if (static std::string told; trace() && told != text)
                    std::printf("[sbc:2d] pause menu? %zu rows, the last \"%s\"\n", rows.size(), (told = text).c_str());
            }
            std::vector<menu::Line> lines;
            const menu::Look look = menu::frame(g_ram, pause, lines);
            if (pause.shown && (look.hideGame || look.steadyGame))
            {
                std::vector<size_t> drop;
                for (const Row &r : rows)
                    for (const size_t i : r.quads)
                    {
                        if (look.hideGame)
                            drop.push_back(i);
                        else
                            for (Vertex &v : g_quads[i].v)
                                v.rgba = (v.rgba & 0x00FFFFFFu) | 0x80000000u;
                    }
                if (look.hideGame)
                    drop.push_back(title);
                std::sort(drop.begin(), drop.end());
                for (size_t k = drop.size(); k-- > 0;)
                    g_quads.erase(g_quads.begin() + static_cast<std::ptrdiff_t>(drop[k]));
            }
            if (font)
                for (const menu::Line &line : lines)
                    addLine(line, s);
        }
    } // namespace

    void publish(uint8_t *rdram, uint32_t gp)
    {
        if (rdram && gp)
        {
            g_ram = rdram;
            learnScreen(gp);
        }
        Renderer &renderer = Renderer::instance();
        const bozo::render::Screen screen = rendererScreen();
        renderer.beginFrame(screen); // the frame's quads are kept until here (a movie's frames come between)
        const bool no3d = !draw3d::pending();
        const bool frameUncleared = !draw3d::drawsIntoFrame(); // nothing 3D in the frame itself (an off-screen portrait aside)
        draw3d::submit(renderer, screen); // the frame's 3D (with the screen effects where the game called them), the 2D over it
        std::stable_sort(g_quads.begin(), g_quads.end(),
                         [](const Quad &a, const Quad &b) { return a.bucket != b.bucket ? a.bucket < b.bucket : a.order < b.order; });
        // A frame with no 3D in it is drawn over the last one on the console (nothing clears the GS's frame): the map
        // page's book, a full-screen sprite whose middle is nearly transparent, drawn over itself frame after frame,
        // settles on its own colours there. So does the Item page's, whose only 3D is Vanilla's portrait, drawn into an
        // off-screen target (#140: the port showed its black clear through the page's middle, a dark smudge under the
        // item's text). Natively: such a first sprite (the whole screen, its vertex alpha 1.0) drawn opaque.
        if (frameUncleared && !g_quads.empty())
        {
            Quad &first = g_quads.front();
            float x0 = first.v[0].x, y0 = first.v[0].y, x1 = x0, y1 = y0;
            bool full = true;
            for (const Vertex &v : first.v)
            {
                x0 = std::min(x0, v.x), y0 = std::min(y0, v.y), x1 = std::max(x1, v.x), y1 = std::max(y1, v.y);
                full = full && (v.rgba >> 24) >= 0x80u;
            }
            if (full && first.material.blend == Material::Blend::Alpha && first.texture && x0 <= screen.originX &&
                y0 <= screen.originY && x1 >= screen.originX + screen.width && y1 >= screen.originY + screen.height)
            {
                first.material.blend = Material::Blend::Opaque;
                if (static uint64_t told = 0; told != first.material.tex0 || trace())
                {
                    told = first.material.tex0;
                    std::printf("[sbc:2d] a frame with no 3D in it: its first sprite (the whole screen) drawn opaque\n");
                }
            }
        }
        portMenu(screen); // the port's rows in the pause menu (sbc_menu.cpp)
        if (wide::on())
            adaptWide(g_quads, screen, !no3d);
        // The screen effects the game called after some of this 2D (the menus' grading, between their copy of the screen
        // and the book): on the console they go over the sprites drawn before them. Natively those sprites are drawn into
        // the frame (screen space, as the effects' own passes are), each effect over them, and the rest stays 2D.
        size_t first = 0;
        const std::vector<draw3d::LateEffect> late = draw3d::takeLateEffects();
        if (!late.empty())
        {
            static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            renderer.setKey(0);
            for (const draw3d::LateEffect &e : late)
            {
                for (; first < g_quads.size() && before(g_quads[first], e.bucket, e.quads); ++first)
                {
                    const Quad &q = g_quads[first];
                    renderer.draw(q.material, identity, q.v, 6, q.texture);
                }
                if (trace())
                    std::printf("[sbc:2d] screen effect %08x over the first %zu sprites (bucket %u, %u made before it)\n",
                                e.object, first, e.bucket, e.quads);
                draw3d::screenEffects(renderer, screen, e.object);
            }
        }
        // A sprite of the off-screen image (the garage's frame preview) samples one of the renderer's images, which only
        // the frame's draws can: it and the sprites before it go into the frame (screen space, as above), the rest stays 2D.
        size_t last = g_quads.size();
        for (size_t i = g_quads.size(); i-- > first;)
            if (g_quads[i].offscreen)
            {
                last = i;
                break;
            }
        if (last < g_quads.size())
        {
            static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            renderer.setKey(0);
            for (; first <= last; ++first)
                renderer.draw(g_quads[first].material, identity, g_quads[first].v, 6, g_quads[first].texture);
        }
        for (size_t i = first; i < g_quads.size(); ++i)
            renderer.drawOverlay(g_quads[i].material, g_quads[i].v, 6, g_quads[i].texture);
        renderer.publishOverlay(screen);
        renderer.endFrame();
        g_quads.clear();
        g_order = 0;
        g_alphaSprites.clear();
    }
} // namespace sbc::draw2d
