// Steambot Chronicles' 3D, native: the IMD library's geometry primitives drawn from the game's model data.
//
// ImdCallPrimDrv (0x22e9a0) calls each primitive type's driver (docs/RECOMP_NOTES.md, "The 3D"). The geometry types'
// mode-4 drivers send the primitive's prebuilt VIF batches to a VU1 program; here the batches are read as the game's
// model data instead and drawn by BozoEngine's renderer. No VU program runs and no GS packet is made.
//
// A batch: two GIF tags unpacked to VU1 address 0 (PACKED, NREG 3; NLOOP the strip's vertices), then the vertices
// unpacked at address 2 as V4-16 vectors, NLOOP x stride of them:
//   0: the position (integers; w 0 starts a strip, +1 / -1 the winding)
//   1: the normal (x 1/32768); the first vertex's w x 1/32768 is the batch's position scale
//   2: s, t (x 1/4096, over the texture's 2^TW x 2^TH), q, w
//   3 (type 73): the prelit colour, R, G, B, A (0x80 is 1.0)
//   3, 4 (type 88): the weights of the 8 bone slots (x 1/4096)
// Type 72 / 73 (rigid): +0x10 the DMA `ret` tag of the VIF data; the object's matrix (VU 0-3, from the type-16 driver)
// and world to GS screen (VU 48-51), in the VU staging buffer in the scratchpad (0x70000240), the VU's row order.
// Type 88 (skinned): +0x10 eight bone slots (coordinate indices, -1 unused), +0x30 the tag; the driver's 0x23aea0
// leaves each slot's matrix (the bone's world matrix x its bind matrix) in the scratchpad at slot x 0x40: a native site
// after it skins the vertices (sum of weight x position x bone) and draws them through the screen matrix.
// The texture: the TEXimage the last type-33 material primitive took (its driver's TexGetTEXimage, a native site).
#include "sbc_port.h"
#include "bozo/port.h"
#include "bozo/render/renderer.h"
#include "bozo/render/texture.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace sbc::draw3d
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
        int16_t rd16(uint32_t a)
        {
            int16_t v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 2);
            return v;
        }

        bool trace()
        {
            static const bool on = std::getenv("SBC_TRACE_3D") != nullptr;
            return on;
        }
        bool off()
        {
            static const bool on = std::getenv("SBC_3D_OFF") != nullptr;
            return on;
        }

        uint32_t g_textureImage = 0; // the TEXimage the last material primitive took

        struct Mesh
        {
            Material material;
            float matrix[16];
            std::vector<Vertex> vertices;
            std::shared_ptr<const Texture> texture;
        };
        std::vector<Mesh> g_meshes;
        uint64_t g_primitives = 0, g_triangles = 0, g_skinned = 0;

        using Matrix = float[4][4];

        // A 4x4 in the VU's order (rows: x, y, z, translation) from the scratchpad, at a byte offset.
        void matrixAt(const uint8_t *spr, uint32_t offset, Matrix m) { std::memcpy(m, spr + (offset & 0x3FFFu), 64); }
        // Row vectors: (p x A) x B = p x (A B).
        void multiply(const Matrix a, const Matrix b, Matrix out)
        {
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j];
        }

        // The VU program's lights, in the object's space: three directions (VU 64-66, the object's normalised rows
        // times them) and their colours (VU 72-74), the ambient (VU 75). A vertex's colour: ambient + the sum of
        // max(0, normal . direction) x colour, 0x80 being 1.0.
        struct Lights
        {
            float direction[3][3]; // [axis][light]
            float colour[3][3], ambient[3];
            bool on = false;
        };
        Lights lightsOf(const uint8_t *spr, const Matrix object)
        {
            Lights l;
            static const bool disabled = std::getenv("SBC_3D_NO_LIGHTS") != nullptr;
            if (disabled)
                return l;
            Matrix light, colour;
            matrixAt(spr, 0x240u + 64u * 16u, light);
            matrixAt(spr, 0x240u + 72u * 16u, colour);
            for (int i = 0; i < 3; ++i)
            {
                const float length = std::sqrt(object[i][0] * object[i][0] + object[i][1] * object[i][1] + object[i][2] * object[i][2]);
                const float k = length > 0 ? 1.0f / length : 0.0f;
                for (int j = 0; j < 3; ++j)
                    l.direction[i][j] = k * (object[i][0] * light[0][j] + object[i][1] * light[1][j] + object[i][2] * light[2][j]);
            }
            for (int j = 0; j < 3; ++j)
                for (int c = 0; c < 3; ++c)
                    l.colour[j][c] = colour[j][c];
            for (int c = 0; c < 3; ++c)
                l.ambient[c] = colour[3][c];
            l.on = true;
            return l;
        }
        uint32_t lit(const Lights &l, const float n[3])
        {
            float rgb[3] = {l.ambient[0], l.ambient[1], l.ambient[2]};
            for (int j = 0; j < 3; ++j)
            {
                const float d = n[0] * l.direction[0][j] + n[1] * l.direction[1][j] + n[2] * l.direction[2][j];
                if (d > 0)
                    for (int c = 0; c < 3; ++c)
                        rgb[c] += d * l.colour[j][c];
            }
            uint32_t out = 0x80000000u;
            for (int c = 0; c < 3; ++c)
            {
                const float v = rgb[c] * 128.0f;
                out |= static_cast<uint32_t>(v < 0 ? 0 : v > 255 ? 255 : v) << (8 * c);
            }
            return out;
        }

        // The material's colour as the VU program takes it: the type-32 primitive's diffuse (VU 56 in the staging buffer,
        // 128 = 1.0) times the global colour (*(gp-0x7d5c) + 0x30, ImdSetColor 0x22e0e0; the game's fades). Its alpha
        // scales every vertex's (a faded object, the camera's occluders); its colour the lit vertices'.
        struct MaterialColour
        {
            float rgba[4] = {1, 1, 1, 1};
        };
        MaterialColour materialColourOf(const uint8_t *spr, uint32_t gp)
        {
            MaterialColour m;
            static const bool disabled = std::getenv("SBC_3D_NO_MATERIAL") != nullptr;
            if (disabled)
                return m;
            float diffuse[4], global[4];
            std::memcpy(diffuse, spr + 0x240u + 56u * 16u, 16);
            const uint32_t state = rd32(gp - 0x7d5cu);
            if ((state & 0xF0000000u) == 0x70000000u) // the IMD state may live in the scratchpad
                std::memcpy(global, spr + ((state + 0x30u) & 0x3FF0u), 16);
            else
                std::memcpy(global, g_ram + ((state + 0x30u) & 0x1FFFFFFu), 16);
            if (static int traced = 0; std::getenv("SBC_TRACE_MATERIAL") && traced++ < 12)
                std::printf("[sbc:3d] material diffuse %g %g %g %g global %g %g %g %g (%08x %08x)\n", diffuse[0], diffuse[1],
                            diffuse[2], diffuse[3], global[0], global[1], global[2], global[3], rd32(state + 0x30u), rd32(state + 0x3cu));
            for (int c = 0; c < 4; ++c)
            {
                const float d = diffuse[c] / 128.0f, g = global[c];
                m.rgba[c] = (d >= 0 && d < 4 ? d : 1.0f) * (g >= 0 && g < 4 ? g : 1.0f);
            }
            return m;
        }
        uint32_t withMaterial(uint32_t rgba, const MaterialColour &m, bool colour)
        {
            uint32_t out = 0;
            for (int c = 0; c < 4; ++c)
            {
                float v = static_cast<float>((rgba >> (8 * c)) & 0xFFu);
                if (c == 3 || colour)
                    v *= m.rgba[c];
                out |= static_cast<uint32_t>(v < 0 ? 0 : v > 255 ? 255 : v) << (8 * c);
            }
            return out;
        }

        // The current material's texture and how its s, t map onto the decoded image.
        struct MaterialTexture
        {
            std::shared_ptr<const Texture> texture;
            float uScale = 1.0f, vScale = 1.0f;
            bool alpha = true; // TEX0.TCC
        };
        MaterialTexture materialTexture()
        {
            MaterialTexture t;
            if (!g_textureImage)
                return t;
            t.texture = draw2d::textureOfImage(g_ram, g_textureImage);
            if (!t.texture)
                return t;
            uint64_t tex0;
            std::memcpy(&tex0, g_ram + ((g_textureImage + 0x20u) & 0x1FFFFFFu), 8);
            const uint32_t tw = static_cast<uint32_t>(tex0 >> 26) & 15u, th = static_cast<uint32_t>(tex0 >> 30) & 15u;
            t.alpha = ((tex0 >> 34) & 1u) != 0;
            t.uScale = static_cast<float>(1u << tw) / static_cast<float>(t.texture->width);
            t.vScale = static_cast<float>(1u << th) / static_cast<float>(t.texture->height);
            return t;
        }

        // Each batch of the VIF data whose DMA tag is at `tag`: its vertex count, stride (vectors) and first vector's
        // address, handed to `take`.
        template <class Take> void batches(uint32_t tag, Take &&take)
        {
            const uint32_t end = tag + 0x10 + (rd32(tag) & 0xFFFFu) * 16u;
            uint32_t at = tag + 8, nloop = 0;
            while (at < end)
            {
                const uint32_t code = rd32(at), cmd = (code >> 24) & 0x7Fu, imm = code & 0xFFFFu, num = (code >> 16) & 0xFFu;
                at += 4;
                if (cmd >= 0x60u)
                {
                    const uint32_t vn = (cmd >> 2) & 3u, vl = cmd & 3u, n = num ? num : 256u;
                    const uint32_t bits = vl == 3u ? 16u : (32u >> vl) * (vn + 1u);
                    const uint32_t words = (n * bits + 31u) / 32u;
                    if (cmd == 0x6Cu && (imm & 0x3FFu) == 0) // the batch's GIF tags
                        nloop = rd32(at) & 0x7FFFu;
                    else if (cmd == 0x6Du && nloop && n >= nloop * 3u) // the vertices
                        take(nloop, n / nloop, at);
                    at += words * 4u;
                    continue;
                }
                if (cmd == 0x20u)
                    at += 4;
                else if (cmd == 0x30u || cmd == 0x31u)
                    at += 16;
                else if (cmd == 0x4Au)
                    at += (num ? num : 256u) * 8u;
                else if (cmd == 0x50u || cmd == 0x51u)
                    at += (imm ? imm : 65536u) * 16u;
            }
        }

        // A batch's strip as triangles, each vertex placed by `position(vertex address, scale, out)`.
        template <class Position>
        void strip(uint32_t count, uint32_t stride, uint32_t at, const MaterialTexture &t, const Lights &lights,
                   const MaterialColour &material, std::vector<Vertex> &triangles, Position &&position)
        {
            const uint32_t bytes = stride * 8u;
            const float scale = static_cast<float>(rd16(at + 8 + 6)) / 32768.0f;
            std::vector<Vertex> s(count);
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint32_t v = at + i * bytes;
                Vertex &o = s[i];
                float normal[3] = {rd16(v + 8) / 32768.0f, rd16(v + 10) / 32768.0f, rd16(v + 12) / 32768.0f};
                position(v, scale, o, normal);
                o.u = rd16(v + 16) / 4096.0f * t.uScale;
                o.v = rd16(v + 18) / 4096.0f * t.vScale;
                static const bool noPrelit = std::getenv("SBC_3D_NO_PRELIT") != nullptr; // a diagnostic
                if (stride == 4 && !noPrelit) // type 73's prelit colour
                    o.rgba = (rd16(v + 24) & 0xFFu) | ((rd16(v + 26) & 0xFFu) << 8) | ((rd16(v + 28) & 0xFFu) << 16) |
                             ((rd16(v + 30) & 0xFFu) << 24);
                else if (lights.on)
                    o.rgba = lit(lights, normal);
                else
                    o.rgba = 0x80808080u;
                o.rgba = withMaterial(o.rgba, material, false); // the alpha (the colour is in the lights already)
            }
            for (uint32_t i = 2; i < count; ++i)
            {
                if (rd16(at + i * bytes + 6) == 0) // a strip starts here
                    continue;
                triangles.push_back(s[i - 2]);
                triangles.push_back(s[i - 1]);
                triangles.push_back(s[i]);
            }
        }

        void keep(const Matrix matrix, const MaterialTexture &t, std::vector<Vertex> &&triangles)
        {
            // Triangles reaching behind the camera: the VU program clips them; drawn as they are, the divide by w turns
            // them across the screen. Those with a vertex nearer than the near distance are dropped.
            static const float nearW = [] {
                const char *e = std::getenv("SBC_3D_NEAR");
                return e ? static_cast<float>(std::atof(e)) : 0.5f;
            }();
            size_t kept = 0;
            for (size_t i = 0; i + 2 < triangles.size(); i += 3)
            {
                bool front = true;
                for (size_t k = 0; k < 3 && front; ++k)
                {
                    const Vertex &v = triangles[i + k];
                    const float w = v.x * matrix[0][3] + v.y * matrix[1][3] + v.z * matrix[2][3] + matrix[3][3];
                    front = w > nearW;
                }
                if (!front)
                    continue;
                if (kept != i)
                    for (size_t k = 0; k < 3; ++k)
                        triangles[kept + k] = triangles[i + k];
                kept += 3;
            }
            triangles.resize(kept);
            if (triangles.empty())
                return;
            Mesh mesh;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    mesh.matrix[4 * i + j] = matrix[i][j];
            mesh.texture = t.texture;
            Material &m = mesh.material;
            m.textured = t.texture != nullptr;
            // PRIM's ABE: (Cs - Cd) As + Cd; texels with no alpha are not drawn (the GS's alpha test: cut-outs).
            m.blend = Material::Blend::Alpha;
            m.alphaTest = true;
            m.alphaFunc = Material::AlphaFunc::Greater;
            m.alphaRef = 0;
            m.depthTest = true;
            m.depthWrite = true;
            m.tex0 = t.texture ? t.texture->key : 0;
            m.textureAlpha = t.alpha;
            g_triangles += triangles.size() / 3;
            mesh.vertices = std::move(triangles);
            g_meshes.push_back(std::move(mesh));
        }

        // Types 72 and 73, mode 4: rigid, through the object's matrix.
        void drawGeometry(uint8_t *rdram, R5900Context *ctx, Runtime *rt)
        {
            g_ram = rdram;
            const uint32_t prim = ctx->r[4].uw[0];
            ctx->r[2].ud[0] = 0;
            ctx->pc = ctx->r[31].uw[0];
            if (off() || !prim)
                return;
            ++g_primitives;
            const uint8_t *spr = bozo::port::scratchpad(rt);
            Matrix object, screen, toScreen;
            matrixAt(spr, 0x240u, object);
            matrixAt(spr, 0x240u + 48u * 16u, screen);
            multiply(object, screen, toScreen);
            if (const char *e = std::getenv("SBC_TRACE_DARK"); e && render::frames() == std::strtoull(e, nullptr, 0))
                if (const MaterialTexture d = materialTexture(); d.texture)
                {
                    uint64_t sum = 0;
                    for (uint32_t c : d.texture->rgba)
                        sum += (c & 0xFF) + ((c >> 8) & 0xFF) + ((c >> 16) & 0xFF);
                    const uint64_t mean = sum / (3 * (d.texture->rgba.empty() ? 1 : d.texture->rgba.size()));
                    if (mean < 24)
                        std::printf("[sbc:dark] %08x flags %08x TEXimage %08x %ux%u mean %llu\n", prim, rd32(prim + 8),
                                    g_textureImage, d.texture->width, d.texture->height, static_cast<unsigned long long>(mean));
                }
            if (const char *e = std::getenv("SBC_TRACE_OBJECTS"); e && render::frames() == std::strtoull(e, nullptr, 0))
                std::printf("[sbc:obj] rigid %08x flags %08x texture %08x object t %.3f %.3f %.3f\n", prim, rd32(prim + 8),
                            g_textureImage, object[3][0], object[3][1], object[3][2]);
            const MaterialTexture t = materialTexture();
            // Lit only when the primitive asks for it (flags +8 & 0x60000000: the driver's lighting paths, 0x2366b0 /
            // 0x236aa0); the world's own geometry is drawn with its texture as it is.
            const Lights lights = (rd32(prim + 8) & 0x60000000u) ? lightsOf(spr, object) : Lights{};
            const MaterialColour material = materialColourOf(spr, ctx->r[28].uw[0]);
            std::vector<Vertex> triangles;
            batches(prim + 0x10, [&](uint32_t count, uint32_t stride, uint32_t at) {
                strip(count, stride, at, t, lights, material, triangles, [](uint32_t v, float scale, Vertex &o, float *) {
                    o.x = rd16(v) * scale;
                    o.y = rd16(v + 2) * scale;
                    o.z = rd16(v + 4) * scale;
                });
            });
            keep(toScreen, t, std::move(triangles));
        }
    } // namespace

    // The type-33 material driver at 0x2390fc, after its TexGetTEXimage: s1 is the material's TEXimage (0: none).
    bool materialSite(uint8_t *, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_textureImage = ctx->r[17].uw[0];
        return false; // the instruction runs as it is
    }

    // Type 88's driver at 0x23a898, after 0x23aea0 left the bone slots' matrices in the scratchpad: s4 the primitive.
    bool skinnedSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        g_ram = rdram;
        const uint32_t prim = ctx->r[20].uw[0];
        static const bool noSkin = std::getenv("SBC_3D_NO_SKIN") != nullptr; // a diagnostic
        if (off() || noSkin || !prim)
            return false;
        ++g_primitives;
        ++g_skinned;
        const uint8_t *spr = bozo::port::scratchpad(rt);
        Matrix bones[8], screen, identity = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
        bool used[8];
        uint32_t boneCount = 0;
        for (uint32_t k = 0; k < 8; ++k)
        {
            used[k] = static_cast<int32_t>(rd32(prim + 0x10 + 4 * k)) >= 0;
            boneCount += used[k];
            matrixAt(spr, k * 0x40u, bones[k]);
        }
        // One bone: 0x23aea0 made its matrix the object's (VU 0-3) itself; the vertices go through it alone.
        if (boneCount == 1)
            for (uint32_t k = 0; k < 8; ++k)
                std::memcpy(bones[k], identity, sizeof identity);
        matrixAt(spr, 0x240u + 48u * 16u, screen);
        // The character's placement: the object's matrix (VU 0-3), after the bones' skinning matrices.
        Matrix object, toScreen;
        matrixAt(spr, 0x240u, object);
        // The bones' matrices already hold the character's rotation (and scale) but not its place: with several bones the
        // object's matrix (the character's root) adds only its translation.
        Matrix place = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {object[3][0], object[3][1], object[3][2], 1}};
        multiply(boneCount > 1 ? place : object, screen, toScreen);
        if (static const bool noObject = std::getenv("SBC_3D_SKIN_NO_OBJECT") != nullptr; noObject && boneCount > 1)
            std::memcpy(toScreen, screen, sizeof screen); // a diagnostic
        if (const char *e = std::getenv("SBC_TRACE_OBJECTS"); e && render::frames() == std::strtoull(e, nullptr, 0))
            std::printf("[sbc:obj] skinned %08x bones %u texture %08x object t %.3f %.3f %.3f\n", prim, boneCount,
                        g_textureImage, object[3][0], object[3][1], object[3][2]);
        const MaterialTexture t = materialTexture();
        const Lights lights = lightsOf(spr, object);
        const MaterialColour material = materialColourOf(spr, ctx->r[28].uw[0]);
        std::vector<Vertex> triangles;
        batches(prim + 0x30, [&](uint32_t count, uint32_t stride, uint32_t at) {
            strip(count, stride, at, t, lights, material, triangles, [&](uint32_t v, float scale, Vertex &o, float *normal) {
                const float p[3] = {rd16(v) * scale, rd16(v + 2) * scale, rd16(v + 4) * scale};
                float w[4] = {0, 0, 0, 0}, n[3] = {0, 0, 0}, total = 0;
                for (uint32_t k = 0; k < 8; ++k)
                {
                    const float weight = stride >= 5 ? rd16(v + 24 + 2 * k) / 4096.0f : (k == 0 ? 1.0f : 0.0f);
                    if (!weight || !used[k])
                        continue;
                    total += weight;
                    for (int j = 0; j < 4; ++j)
                        w[j] += weight * (p[0] * bones[k][0][j] + p[1] * bones[k][1][j] + p[2] * bones[k][2][j] + bones[k][3][j]);
                    for (int j = 0; j < 3; ++j)
                        n[j] += weight * (normal[0] * bones[k][0][j] + normal[1] * bones[k][1][j] + normal[2] * bones[k][2][j]);
                }
                if (total == 0)
                    for (int j = 0; j < 4; ++j)
                        w[j] = p[0] * bones[0][0][j] + p[1] * bones[0][1][j] + p[2] * bones[0][2][j] + bones[0][3][j];
                o.x = w[0];
                o.y = w[1];
                o.z = w[2];
                if (total != 0)
                {
                    const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                    if (length > 0)
                        for (int j = 0; j < 3; ++j)
                            normal[j] = n[j] / length;
                }
            });
        });
        (void)identity;
        if (static int traced = 0; std::getenv("SBC_TRACE_SKIN") && render::frames() >= std::strtoull(std::getenv("SBC_TRACE_SKIN"), nullptr, 0) && traced < 6 && !triangles.empty())
        {
            ++traced;
            std::printf("[sbc:skin] prim %08x bones", prim);
            for (uint32_t k = 0; k < 8; ++k)
                if (used[k])
                    std::printf(" [%d: t %.2f %.2f %.2f | x %.2f %.2f %.2f]", static_cast<int32_t>(rd32(prim + 0x10 + 4 * k)),
                                bones[k][3][0], bones[k][3][1], bones[k][3][2], bones[k][0][0], bones[k][0][1], bones[k][0][2]);
            std::printf("\n[sbc:skin]   first vertex world %.2f %.2f %.2f; object matrix t %.2f %.2f %.2f\n", triangles[0].x,
                        triangles[0].y, triangles[0].z, reinterpret_cast<const float *>(spr + 0x240u)[12],
                        reinterpret_cast<const float *>(spr + 0x240u)[13], reinterpret_cast<const float *>(spr + 0x240u)[14]);
            std::printf("[sbc:skin]   object x %.2f %.2f %.2f  y %.2f %.2f %.2f  z %.2f %.2f %.2f\n", object[0][0], object[0][1],
                        object[0][2], object[1][0], object[1][1], object[1][2], object[2][0], object[2][1], object[2][2]);
        }
        keep(toScreen, t, std::move(triangles));
        return false; // the driver goes on (its VU packets are not drawn)
    }

    void install(bozo::port::Registry &r)
    {
        r.registerFunction(0x237df0, drawGeometry); // IMD type 72, mode 4
        r.registerFunction(0x23b1f0, drawGeometry); // IMD type 73 (a colour a vertex), mode 4
    }

    void submit(Renderer &renderer)
    {
        for (const Mesh &m : g_meshes)
            renderer.draw(m.material, m.matrix, m.vertices.data(), static_cast<uint32_t>(m.vertices.size()), m.texture);
        if (trace() && !g_meshes.empty())
            std::printf("[sbc:3d] %zu meshes (%llu skinned), %llu triangles\n", g_meshes.size(),
                        static_cast<unsigned long long>(g_skinned), static_cast<unsigned long long>(g_triangles));
        g_meshes.clear();
        g_primitives = g_triangles = g_skinned = 0;
    }
} // namespace sbc::draw3d
