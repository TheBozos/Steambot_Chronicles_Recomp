// Steambot Chronicles' 3D, native: the IMD library's geometry primitives drawn from the game's model data.
//
// ImdCallPrimDrv (0x22e9a0) calls each primitive type's driver (docs/RECOMP_NOTES.md, "The 3D"). Type 72's mode-4
// driver (0x237df0) sends the primitive's prebuilt VIF batches to a VU1 program; here the batches are read as the game's
// model data instead and drawn by BozoEngine's renderer. No VU program runs and no GS packet is made.
//
// A type-72 primitive: +8 flags, +0x10 a DMA `ret` tag whose data (VIF) is the batches: two GIF tags unpacked to VU1
// address 0 (PACKED, NREG 3; NLOOP the strip's vertices), then the vertices unpacked at address 2, V4-16, three vectors
// each: the position (integers; w the strip's flag), the normal (x 1/32768; the first vertex's w x 1/32768 is the
// batch's position scale), the texture coordinates (s, t x 1/4096 over the texture's 2^TW x 2^TH, then q, w).
// The transform: the object's matrix (VU 0-3, from the type-16 driver) then world to GS screen (VU 48-51), both from
// the VU staging buffer in the scratchpad (gp-0x7c60), in the VU's row-vector order. The texture: the TEXimage the
// last type-33 material primitive took (its driver's TexGetTEXimage, seen at a native site).
#include "sbc_port.h"
#include "bozo/port.h"
#include "bozo/render/renderer.h"
#include "bozo/render/texture.h"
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

        uint32_t g_textureImage = 0; // the TEXimage the last material primitive took

        struct Mesh
        {
            Material material;
            float matrix[16];
            std::vector<Vertex> vertices;
            std::shared_ptr<const Texture> texture;
        };
        std::vector<Mesh> g_meshes;
        uint64_t g_primitives = 0, g_triangles = 0, g_untextured = 0;

        // A 4x4 in the VU's order (rows: x, y, z, translation) from the scratchpad.
        void matrixAt(const uint8_t *spr, uint32_t qword, float m[4][4])
        {
            std::memcpy(m, spr + ((0x240u + qword * 16u) & 0x3FFFu), 64);
        }

        // Type 72, mode 4.
        void drawGeometry(uint8_t *rdram, R5900Context *ctx, Runtime *rt)
        {
            g_ram = rdram;
            const uint32_t prim = ctx->r[4].uw[0];
            ctx->r[2].ud[0] = 0;
            ctx->pc = ctx->r[31].uw[0];
            static const bool off = std::getenv("SBC_3D_OFF") != nullptr;
            if (off || !prim)
                return;
            ++g_primitives;
            const uint8_t *spr = bozo::port::scratchpad(rt);
            float object[4][4], screen[4][4];
            matrixAt(spr, 0, object);
            matrixAt(spr, 48, screen);
            // Object to screen, rows: C[i] = sum_k O[i][k] * S[k].
            float c[4][4];
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    c[i][j] = object[i][0] * screen[0][j] + object[i][1] * screen[1][j] + object[i][2] * screen[2][j] +
                              object[i][3] * screen[3][j];

            std::shared_ptr<const Texture> texture;
            float uScale = 1.0f, vScale = 1.0f;
            if (g_textureImage)
            {
                texture = draw2d::textureOfImage(rdram, g_textureImage);
                if (texture)
                {
                    uint64_t tex0;
                    std::memcpy(&tex0, rdram + ((g_textureImage + 0x20u) & 0x1FFFFFFu), 8);
                    const uint32_t tw = static_cast<uint32_t>(tex0 >> 26) & 15u, th = static_cast<uint32_t>(tex0 >> 30) & 15u;
                    uScale = static_cast<float>(1u << tw) / static_cast<float>(texture->width);
                    vScale = static_cast<float>(1u << th) / static_cast<float>(texture->height);
                }
            }

            // The batches.
            const uint32_t tag = rd32(prim + 0x10);
            const uint32_t end = prim + 0x20 + (tag & 0xFFFFu) * 16u;
            uint32_t at = prim + 0x18;
            std::vector<Vertex> triangles;
            float scale = 1.0f;
            while (at < end)
            {
                const uint32_t code = rd32(at), cmd = (code >> 24) & 0x7Fu, imm = code & 0xFFFFu, num = (code >> 16) & 0xFFu;
                at += 4;
                if (cmd >= 0x60u)
                {
                    const uint32_t vn = (cmd >> 2) & 3u, vl = cmd & 3u, n = num ? num : 256u;
                    const uint32_t bits = vl == 3u ? 16u : (32u >> vl) * (vn + 1u);
                    const uint32_t words = (n * bits + 31u) / 32u;
                    if (cmd == 0x6Du && n >= 9) // the vertices: V4-16, three vectors each
                    {
                        const uint32_t count = n / 3;
                        scale = static_cast<float>(rd16(at + 8 + 6)) / 32768.0f;
                        std::vector<Vertex> strip(count);
                        for (uint32_t i = 0; i < count; ++i)
                        {
                            const uint32_t v = at + i * 24u;
                            Vertex &o = strip[i];
                            o.x = rd16(v) * scale;
                            o.y = rd16(v + 2) * scale;
                            o.z = rd16(v + 4) * scale;
                            o.u = rd16(v + 16) / 4096.0f * uScale;
                            o.v = rd16(v + 18) / 4096.0f * vScale;
                            o.rgba = 0x80808080u;
                        }
                        for (uint32_t i = 2; i < count; ++i)
                        {
                            triangles.push_back(strip[i - 2]);
                            triangles.push_back(strip[i - 1]);
                            triangles.push_back(strip[i]);
                        }
                    }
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
            if (triangles.empty())
                return;
            if (!texture)
                ++g_untextured;
            if (trace() && !texture && g_untextured < 20)
                std::printf("[sbc:3d] primitive %08x: no texture (material TEXimage %08x)\n", prim, g_textureImage);
            Mesh mesh;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    mesh.matrix[4 * i + j] = c[i][j];
            mesh.texture = texture;
            Material &m = mesh.material;
            m.textured = texture != nullptr;
            m.blend = Material::Blend::Opaque;
            m.depthTest = true;
            m.depthWrite = true;
            m.tex0 = texture ? texture->key : 0;
            m.textureAlpha = true;
            g_triangles += triangles.size() / 3;
            mesh.vertices = std::move(triangles);
            g_meshes.push_back(std::move(mesh));
        }
    } // namespace

    // The type-33 material driver at 0x2390fc, after its TexGetTEXimage: s1 is the material's TEXimage (0: none).
    bool materialSite(uint8_t *, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_textureImage = ctx->r[17].uw[0];
        return false; // the instruction runs as it is
    }

    void install(bozo::port::Registry &r)
    {
        r.registerFunction(0x237df0, drawGeometry); // IMD type 72, mode 4
    }

    void submit(Renderer &renderer)
    {
        for (const Mesh &m : g_meshes)
            renderer.draw(m.material, m.matrix, m.vertices.data(), static_cast<uint32_t>(m.vertices.size()), m.texture);
        if (trace() && !g_meshes.empty())
            std::printf("[sbc:3d] %zu meshes (%llu untextured), %llu primitives, %llu triangles\n", g_meshes.size(),
                        static_cast<unsigned long long>(g_untextured), static_cast<unsigned long long>(g_primitives),
                        static_cast<unsigned long long>(g_triangles));
        g_meshes.clear();
        g_primitives = g_triangles = g_untextured = 0;
    }
} // namespace sbc::draw3d
