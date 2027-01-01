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
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <map>
#include <string>
#include <memory>
#include <vector>

namespace sbc::draw3d
{
    namespace
    {
        // SBC_3D_PICK's frame: the first one from the given kick on.
        bool pickKick(unsigned long long kick)
        {
            static unsigned long long chosen = ~0ull;
            if (chosen == ~0ull && render::frames() >= kick)
            {
                chosen = render::frames();
                std::printf("[sbc:pick] kick %llu\n", chosen);
            }
            return render::frames() == chosen;
        }

        // A trace's frame: the first kick from the given one on (a load can skip the exact kick).
        bool firstKickFrom(unsigned long long kick)
        {
            static unsigned long long chosen = ~0ull;
            if (chosen == ~0ull && render::frames() >= kick)
                chosen = render::frames();
            return render::frames() == chosen;
        }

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
        uint32_t g_currentPrim = 0;  // the primitive being drawn (traces)

        // The frame's vertices, every mesh's in one buffer that keeps its room from frame to frame (a block of its own for
        // each mesh, taken and given back each frame, was a tenth of the drawing's time in Cuckoo Forest).
        std::vector<Vertex> g_vertices;
        // A mesh's: its run of them. Two meshes may share one (the failing texels' second draw).
        class VertexRun
        {
        public:
            template <class List> void take(const List &v)
            {
                first_ = g_vertices.size();
                count_ = v.size();
                g_vertices.insert(g_vertices.end(), v.begin(), v.end());
            }
            const Vertex *data() const { return g_vertices.data() + first_; }
            size_t size() const { return count_; }

        private:
            size_t first_ = 0, count_ = 0;
        };
        struct Mesh
        {
            Material material;
            float matrix[16];
            VertexRun vertices;
            std::shared_ptr<const Texture> texture;
            uint32_t bucket = 0; // the packet bucket its driver wrote into (gp-0x7e80): the kick sends them in order
            uint32_t prim = 0;   // the primitive (traces)
            size_t order = 0;    // its place in the drivers' order
            size_t created = 0;  // its place among the frame's meshes as they were made (the drivers' call order)
            // Interpolation (the window's frames between the game's, Renderer::setKey / setParts): what the mesh is from
            // one game frame to the next (its draw's object, the primitive's instance, its place in the draw) and its
            // matrix as camera x object (columns: the screen's, VU 48-51, and the object's, VU 0-3). 0: not keyed.
            uint64_t key = 0, base = 0;
            bool parts = false;
            uint32_t track = 0; // a screen-space particle's own address: its corners between the frames (drawTracked)
            // A posed mesh's triangles (skinned, morphed: their vertices move in the object's space), each its place in
            // the draw's lists before culling (0: a clip's piece), so the renderer can draw each corner between the
            // frames' poses (drawTracked with the matrix).
            std::vector<uint32_t> pose;
            float camera[16], object[16];
            // Drawn into an off-screen GS target (kOffscreenImage), not the frame: the target's XYOFFSET (GS pixels) and
            // size, which submit maps onto the renderer's screen so the image holds what the target would.
            bool offscreen = false;
            float offscreenX = 0, offscreenY = 0, offscreenWidth = 0, offscreenHeight = 0;
            bool offscreenWide = false; // its camera widened (wide::projectionSite: x 0.75 about the middle), undone
        };
        std::vector<Mesh> g_meshes;
        // The scratchpad whose GS registers say where keep()'s meshes go, for the outline copies keepAll makes (kept
        // without GS state of their own): the Item page's portrait outlines go to its off-screen target, not the frame.
        const uint8_t *g_outlineTarget = nullptr;
        uint32_t g_bucket = 0; // the current packet bucket (DmaBeginPacket 0x25ec40 keeps it at gp-0x7e80)
        uint32_t g_gp = 0;     // the game's gp, for its IMD globals
        uint32_t g_material = 0; // the last type-32 material primitive (+0x10 diffuse, +0x20 emission: VU 56, 57)
        uint64_t g_primitives = 0, g_triangles = 0, g_skinned = 0;
        bool g_stencilFresh = true; // the next shadow volume empties the stencil first (a frame's first, or after a darkening)
        // A shadow slab being kept (a geometry primitive with flags 0x10000000: 0x2379d0's draw), and whether its first part
        // empties the stencil.
        bool g_slab = false, g_slabFresh = false;

        using Matrix = float[4][4];

        // A 4x4 in the VU's order (rows: x, y, z, translation) from the scratchpad, at a byte offset.
        void matrixAt(const uint8_t *spr, uint32_t offset, Matrix m) { std::memcpy(m, spr + (offset & 0x3FFFu), 64); }
        // Four floats handled at once (the compiler's vectors: SSE, NEON).
        typedef float Four __attribute__((vector_size(16)));
        // A matrix by its rows, and a corner through it: x, y, z, w.
        struct Rows
        {
            Four r[4];
            explicit Rows(const Matrix m) { std::memcpy(r, m, sizeof r); }
            Four operator()(const Vertex &v) const { return v.x * r[0] + v.y * r[1] + v.z * r[2] + r[3]; }
        };
        // Row vectors: (p x A) x B = p x (A B).
        void multiply(const Matrix a, const Matrix b, Matrix out)
        {
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    out[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j];
        }
        // A draw's object for interpolation (ObjectScope): its id (the primitive, or the water's descriptor), its instance
        // (instanceOf: the same number from one frame to the next), its camera and object parts (Mesh::camera, object) and the tag of the next
        // mesh keep() makes for it (keepAll's lists and outlines tag their own, so a list left empty shifts no other).
        struct Parts
        {
            bool on = false;
            uint32_t id = 0, instance = 0, tag = 0;
            float camera[16], object[16];
        };
        Parts g_parts;
        // The places one id was drawn at, in the last frame and in this one. A model stands at many places (the town's
        // windows, lamps, fences), each drawn only while in view: numbered by their order in the frame, one leaving the view
        // as another came in were taken for one object, and the frames between the game's drew it on its way across the
        // town (#159: 20 to 90 units in a frame, hundreds of pieces a second while the camera turned). So a draw goes by
        // where it is (the object's part is in the world): the place it was drawn at, or a step away from it.
        struct Instance
        {
            float object[16];
            uint32_t number = 0;
            float step = -1.0f; // how far it came since the frame before (-1: not known, new)
            bool taken = false; // (in the last frame's list: this frame has it)
        };
        struct Places
        {
            std::vector<Instance> last, now;
        };
        std::unordered_map<uint32_t, Places> g_places;
        uint32_t g_instanceNumber = 0;
        uint32_t instanceOf(uint32_t id, const Matrix object)
        {
            // What stood still, or is new, does not leap (it starts to move by less than half a unit a frame; Vanilla
            // runs 0.2); what moves goes on by up to twice its last step. A new one's leap may be a fast object's first
            // (a train, a shot), or another model coming into view: taken for a new one again, but its step kept, so the
            // next one like it is known for a movement.
            constexpr float kSame = 1e-3f, kStart = 0.5f, kLeap = 5.0f;
            Places &places = g_places[id];
            Instance *found = nullptr;
            float best = 0.0f, leap = -1.0f;
            for (Instance &i : places.last)
            {
                if (i.taken)
                    continue;
                const float *t = &i.object[12];
                float step = std::hypot(object[3][0] - t[0], object[3][1] - t[1], object[3][2] - t[2]);
                if (step > std::max(kStart, 2.0f * i.step))
                {
                    if (i.step < 0.0f && step < kLeap && (leap < 0.0f || step < leap))
                        leap = step;
                    continue;
                }
                // (Of several at one place, the one turned alike: a wheel, a pair of shutters.)
                float turn = 0.0f;
                for (int k = 0; k < 12; ++k)
                    turn += std::fabs(object[k / 4][k % 4] - i.object[k]);
                if (const float apart = step + 0.1f * turn; !found || apart < best)
                {
                    found = &i;
                    best = apart;
                    if (apart < kSame)
                        break;
                }
            }
            Instance now;
            std::memcpy(now.object, object, sizeof now.object);
            if (found)
            {
                found->taken = true;
                now.number = found->number;
                const float *t = &found->object[12];
                now.step = std::hypot(object[3][0] - t[0], object[3][1] - t[1], object[3][2] - t[2]);
            }
            else
            {
                now.number = g_instanceNumber++;
                now.step = leap;
            }
            places.now.push_back(now);
            return now.number;
        }
        // At a frame's end: this frame's places are the last frame's.
        void nextPlaces()
        {
            for (auto it = g_places.begin(); it != g_places.end();)
            {
                Places &places = it->second;
                if (places.now.empty())
                {
                    it = g_places.erase(it);
                    continue;
                }
                std::swap(places.last, places.now);
                places.now.clear();
                ++it;
            }
        }
        // A posed draw (PoseScope: the skinned and morphed sites): keepAll numbers its triangles, and keep() carries the
        // numbers (g_keepPose, parallel to the triangles it is given) through its clip into the meshes.
        bool g_posed = false;
        std::vector<uint32_t> *g_keepPose = nullptr;
        struct PoseScope
        {
            PoseScope() { g_posed = Renderer::instance().interpolating(); }
            ~PoseScope() { g_posed = false; }
            PoseScope(const PoseScope &) = delete;
            PoseScope &operator=(const PoseScope &) = delete;
        };
        uint64_t mixKey(uint64_t x)
        {
            x += 0x9e3779b97f4a7c15ull;
            x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
            x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
            return x ^ (x >> 31);
        }
        // The draw's matrix is object x screen (row vectors); flattened row by row they are the renderer's columns, so
        // its camera x object is the screen's flattening times the object's.
        struct ObjectScope
        {
            ObjectScope(uint32_t id, const Matrix object, const Matrix screen)
            {
                g_parts.on = Renderer::instance().interpolating(); // (the keys serve the frames between the game's only)
                if (!g_parts.on)
                    return;
                g_parts.id = id;
                g_parts.instance = instanceOf(id, object);
                g_parts.tag = 0;
                std::memcpy(g_parts.camera, screen, sizeof g_parts.camera);
                std::memcpy(g_parts.object, object, sizeof g_parts.object);
            }
            ~ObjectScope() { g_parts.on = false; }
            ObjectScope(const ObjectScope &) = delete;
            ObjectScope &operator=(const ObjectScope &) = delete;
        };
        // The inverse (Gauss-Jordan, partial pivoting); false for a singular matrix.
        bool invert(const Matrix m, Matrix out)
        {
            double a[4][8];
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 8; ++j)
                    a[i][j] = j < 4 ? m[i][j] : (j - 4 == i ? 1.0 : 0.0);
            for (int c = 0; c < 4; ++c)
            {
                int p = c;
                for (int r = c + 1; r < 4; ++r)
                    if (std::abs(a[r][c]) > std::abs(a[p][c]))
                        p = r;
                if (std::abs(a[p][c]) < 1e-12)
                    return false;
                if (p != c)
                    for (int j = 0; j < 8; ++j)
                        std::swap(a[p][j], a[c][j]);
                const double d = a[c][c];
                for (int j = 0; j < 8; ++j)
                    a[c][j] /= d;
                for (int r = 0; r < 4; ++r)
                    if (r != c && a[r][c] != 0.0)
                    {
                        const double f = a[r][c];
                        for (int j = 0; j < 8; ++j)
                            a[r][j] -= f * a[c][j];
                    }
            }
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    out[i][j] = static_cast<float>(a[i][j + 4]);
            return true;
        }

        // VU1 data memory as the game's packets leave it, for what the drivers send through the DMA chain rather than
        // the scratchpad staging: the material's VU 56-59 (0x238d70: UNPACK V4-32 of +0x20..+0x40 to 57-59, then
        // +0x10 x the global colour to 56; the material animations at 0x234000.. send their 0x380.. copy to 56-59). The
        // packets appended at *(gp-0x7d10) since the last look are read as the VIF would; an UNPACK V4-32 without FLG
        // writes the shadow. The chain restarts when its buffer is sent (the pointer goes back): read from there on.
        // The packets go into 128 buckets (DmaBeginPacket 0x25ec40 switches *(gp-0x7e80); every bucket writes at the same
        // pointer, so the buffer interleaves them) and the frame's chain sends bucket 0, then CALLs 1-127 in order
        // (DmaFlushPacket 0x25efb0): the VU sees the uploads in that order, not as they were written. Each bucket keeps its
        // own shadow (bucketSite parses the chain at every switch); a draw takes a qword from its own bucket, else the
        // buckets before it, else what the last frame left. SBC_3D_CHAIN_LINEAR=1: one shadow, the writing order.
        struct VuShadow
        {
            float q[1024][4];
            uint32_t stamp[1024]; // the frame (g_vuFrame) that wrote it, 0 never
        };
        std::vector<VuShadow> g_vuBuckets(128);
        VuShadow g_vuCarry{}; // the previous frames' last values (stamp 1: set)
        uint32_t g_vuFrame = 1, g_parseBucket = 0;
        uint64_t g_vuFrameOf = ~0ull;
        bool chainLinear()
        {
            static const bool linear = std::getenv("SBC_3D_CHAIN_LINEAR") != nullptr;
            return linear;
        }
        // A new frame: the last one's buckets folded in their DMA order into the carry.
        void newVuFrame()
        {
            const uint64_t frame = render::frames();
            if (frame == g_vuFrameOf)
                return;
            g_vuFrameOf = frame;
            for (const VuShadow &b : g_vuBuckets)
                for (uint32_t n = 0; n < 1024; ++n)
                    if (b.stamp[n] == g_vuFrame)
                    {
                        std::memcpy(g_vuCarry.q[n], b.q[n], 16);
                        g_vuCarry.stamp[n] = 1;
                    }
            ++g_vuFrame;
        }
        const uint8_t *g_spr = nullptr;
        uint32_t g_chainSeen[128] = {}; // a bucket's write pointer when last read (each bucket has its own buffer)
        uint64_t g_chainSeenFrame[128] = {}; // the frame (render::frames() + 1) of that read
        uint64_t g_chainResets = 0, g_chainUnpacks = 0;
        // len bytes at a (the scratchpad at 0x70000000, or with a DMA tag's SPR bit), or null when they run out of it.
        const uint8_t *bytesAt(uint32_t a, uint32_t len = 16, bool tagAddress = false)
        {
            if ((a & 0xF0000000u) == 0x70000000u || (tagAddress && (a & 0x80000000u)))
                return g_spr && (a & 0x3FFFu) + len <= 0x4000u ? g_spr + (a & 0x3FFFu) : nullptr;
            return (a & 0x1FFFFFFu) + static_cast<uint64_t>(len) <= 0x2000000u ? g_ram + (a & 0x1FFFFFFu) : nullptr;
        }
        bool traceChain();
        // The VIF's stream as the DMA sends it, read where its pieces lie (tags, packets, the primitives' own data): most of
        // it is geometry the VU's memory shadow has no use for, passed over unread.
        class ChainStream
        {
        public:
            void clear() { pieces_.clear(), size_ = 0, at_ = 0; }
            void add(const uint8_t *data, size_t bytes)
            {
                pieces_.push_back({data, size_, bytes});
                size_ += bytes;
            }
            void addZeros(size_t bytes) { add(nullptr, bytes); }
            size_t size() const { return size_; }
            // The first word from `at` on that is not 0, or the end of the piece that holds `at` (no earlier than the last
            // read's place): the packets carry over 100,000 NOPs a frame.
            size_t pastZeros(size_t at)
            {
                find(at);
                const Piece &piece = pieces_[at_];
                const size_t end = piece.from + piece.bytes;
                if (!piece.data)
                    return end;
                const uint8_t *p = piece.data + (at - piece.from);
                uint32_t word;
                std::memcpy(&word, p, 4);
                if (word)
                    return at;
                for (uint64_t two[2]; at + 16 <= end; at += 16, p += 16)
                {
                    std::memcpy(two, p, 16);
                    if (two[0] | two[1])
                        break;
                }
                for (; at + 4 <= end; at += 4, p += 4)
                {
                    std::memcpy(&word, p, 4);
                    if (word)
                        break;
                }
                return at;
            }
            // `bytes` from `at` on (no earlier than the last read's place, and inside the stream).
            void read(size_t at, void *out, size_t bytes)
            {
                find(at);
                uint8_t *to = static_cast<uint8_t *>(out);
                for (size_t k = at_; bytes; ++k)
                {
                    const size_t skip = at - pieces_[k].from, part = std::min(bytes, pieces_[k].bytes - skip);
                    if (pieces_[k].data)
                        std::memcpy(to, pieces_[k].data + skip, part);
                    else
                        std::memset(to, 0, part);
                    to += part, at += part, bytes -= part;
                }
            }

        private:
            struct Piece
            {
                const uint8_t *data; // null: zeros
                size_t from, bytes;
            };
            void find(size_t at)
            {
                while (at >= pieces_[at_].from + pieces_[at_].bytes)
                    ++at_;
            }
            std::vector<Piece> pieces_;
            size_t size_ = 0, at_ = 0;
        };
        void vifStream(ChainStream &s)
        {
            uint32_t cl = 1, wl = 1;
            size_t i = 0;
            const auto word = [&](size_t at) {
                uint32_t v;
                s.read(at, &v, 4);
                return v;
            };
            while (i + 4 <= s.size())
            {
                if (const size_t past = s.pastZeros(i); past != i) // NOPs
                {
                    i = past;
                    continue;
                }
                const uint32_t code = word(i);
                i += 4;
                const uint32_t cmd = (code >> 24) & 0x7Fu, num = (code >> 16) & 0xFFu, imm = code & 0xFFFFu;
                if ((cmd & 0x60u) == 0x60u)
                {
                    const uint32_t vn = (cmd >> 2) & 3u, vl = cmd & 3u, n = num ? num : 256u;
                    const uint32_t bits = (32u >> vl) * (vn + 1u) * n;
                    const size_t bytes = ((bits + 31u) / 32u) * 4u;
                    if (vn == 3 && vl == 0 && !(imm & 0x8000u) && i + bytes <= s.size())
                        for (uint32_t k = 0; k < n; ++k)
                        {
                            const uint32_t at = ((imm & 0x3FFu) + (wl ? (k / wl) * cl + k % wl : k)) & 0x3FFu;
                            VuShadow &vu = g_vuBuckets[g_parseBucket];
                            s.read(i + 16u * k, vu.q[at], 16);
                            vu.stamp[at] = g_vuFrame;
                            ++g_chainUnpacks;
                            if (at >= 56u && at <= 59u && traceChain())
                                std::printf("[sbc:chain]       UNPACK %08x bucket %u VU%u %g %g %g %g\n", code, g_parseBucket,
                                            at, vu.q[at][0], vu.q[at][1], vu.q[at][2], vu.q[at][3]);
                        }
                    i += bytes;
                    continue;
                }
                switch (cmd)
                {
                case 0x01: cl = imm & 0xFFu, wl = (imm >> 8) & 0xFFu; break;
                case 0x05:
                    if (traceChain())
                        std::printf("[sbc:chain]       STMOD %u bucket %u\n", imm & 3u, g_parseBucket);
                    break;
                case 0x20: i += 4; break;
                case 0x30:
                case 0x31:
                    if (traceChain() && i + 16 <= s.size())
                        std::printf("[sbc:chain]       %s %08x %08x %08x %08x bucket %u\n", cmd == 0x30u ? "STROW" : "STCOL", word(i),
                                    word(i + 4), word(i + 8), word(i + 12), g_parseBucket);
                    i += 16;
                    break;
                case 0x4A: i += (num ? num : 256u) * 8u; break;
                case 0x50:
                case 0x51: i = ((i + 15) & ~size_t(15)) + (imm ? imm : 65536u) * 16u; break;
                default: break;
                }
            }
        }
        void followChain()
        {
            if (!g_gp || !g_ram)
                return;
            newVuFrame();
            const uint32_t bucket = rd32(g_gp - 0x7e80u);
            g_parseBucket = chainLinear() || bucket >= 128u ? 0u : bucket;
            // DmaBeginPacket points *(gp-0x7d10) at the bucket's own buffer (its +0x1c) and *(gp-0x7d20) at that
            // buffer's start (+0x18): each bucket is read from where it was left, or from its start in a new frame.
            const uint32_t now = rd32(g_gp - 0x7d10u);
            uint32_t &seen = g_chainSeen[g_parseBucket];
            uint32_t p = seen;
            seen = now;
            if (uint64_t &frame = g_chainSeenFrame[g_parseBucket]; frame != render::frames() + 1)
            {
                frame = render::frames() + 1;
                if (!chainLinear())
                    p = 0; // a new frame: the bucket's buffer from its start
            }
            const auto usable = [&](uint32_t from) { return from && now >= from && now - from <= 0x100000u; };
            if (!usable(p) || (!chainLinear() && p < rd32(g_gp - 0x7d20u)))
            {
                ++g_chainResets;
                p = chainLinear() ? 0u : rd32(g_gp - 0x7d20u);
                if (!usable(p))
                    return;
            }
            static ChainStream s; // keeps its room
            s.clear();
            while (p + 16 <= now && s.size() < (4u << 20))
            {
                const uint8_t *tag = bytesAt(p);
                if (!tag)
                    break;
                uint64_t t;
                std::memcpy(&t, tag, 8);
                const uint32_t qwc = static_cast<uint32_t>(t & 0xFFFFu), id = static_cast<uint32_t>(t >> 28) & 7u;
                const uint32_t addr = static_cast<uint32_t>(t >> 32);
                // The tag's upper half goes to the VIF (TTE): its two codes, aligned as a qword with NOPs before them.
                s.addZeros(8);
                s.add(tag + 8, 8);
                const bool inline_ = id == 1 || id == 2 || id == 5 || id == 6 || id == 7;
                const uint8_t *data = qwc ? (inline_ ? bytesAt(p + 16, 16u * qwc) : bytesAt(addr, 16u * qwc, true)) : nullptr;
                if (data && qwc)
                    s.add(data, 16u * qwc);
                p += 16u + (inline_ ? 16u * qwc : 0u);
            }
            vifStream(s);
        }
        // SBC_TRACE_CHAIN=<kick>: the materials, uploads and draws of that one kick.
        bool traceChain()
        {
            static const char *e = std::getenv("SBC_TRACE_CHAIN");
            static int lines = 0;
            static const unsigned long long kick = e ? std::strtoull(e, nullptr, 0) : 0;
            return e && render::frames() == kick && lines++ < 40000; // one kick
        }
        bool traceLit()
        {
            // SBC_TRACE_LIT=1: every lit vertex; =<prim>,..: those primitives' only.
            static const char *e = std::getenv("SBC_TRACE_LIT");
            if (!e)
                return false;
            if (std::strcmp(e, "1") == 0)
                return true;
            char hex[16];
            std::snprintf(hex, sizeof hex, "%x", g_currentPrim);
            return std::strstr(e, hex) != nullptr;
        }
        bool traceStw()
        {
            static const bool on = std::getenv("SBC_TRACE_STW") != nullptr;
            return on;
        }
        // The VU1 qword n as the chain left it, or null when no packet set it.
        const float *vuQword(uint32_t n)
        {
            followChain();
            n &= 0x3FFu;
            const uint32_t bucket = rd32(g_gp - 0x7e80u);
            for (int b = chainLinear() || bucket >= 128u ? 0 : static_cast<int>(bucket); b >= 0; --b)
                if (g_vuBuckets[b].stamp[n] == g_vuFrame)
                    return g_vuBuckets[b].q[n];
            return g_vuCarry.stamp[n] ? g_vuCarry.q[n] : nullptr;
        }

        // The VU programs' lighting (the IMD microcode's kernels; 0x1f70 for type 88, mode 0 L_25c8 for type 72): the
        // staged directions (VU 64-66, a light a column) dotted with the vertex's normal as it is stored (object or bind
        // space; the staged lights are the frame's, in world space, the same for every mesh: the PS2 lights that way, so
        // the port does too), colour = (ambient VU75 + the sum of max(0, n . L_j) x VU72-74) x the material's diffuse
        // (VU 56, 128 = 1.0) + its emission (VU 57). Toon (type 72 with flags 0x800, mode 5: L_2098 / L_2c50): s = 0.5 +
        // 0.5 n . L0, t = 0.5 into the material's ramp texture, colour (light 0 + ambient) x 128 x VU108 (VU124 x the
        // global colour; 1 on the beach).
        struct Lights
        {
            float direction[3][3]; // [axis][light]
            float colour[3][3], ambient[3];
            float diffuse[3] = {128, 128, 128}, emission[3] = {0, 0, 0};
            bool on = false, toon = false;
            uint32_t toonColour = 0x80808080u;
        };
        Lights lightsOf(const uint8_t *spr, const Matrix object, bool objectSpace = false)
        {
            Lights l;
            static const bool disabled = std::getenv("SBC_3D_NO_LIGHTS") != nullptr;
            if (disabled)
                return l;
            Matrix light, colour;
            matrixAt(spr, 0x240u + 64u * 16u, light);
            matrixAt(spr, 0x240u + 72u * 16u, colour);
            static const bool turned = std::getenv("SBC_3D_LIGHTS_OBJECT") != nullptr; // a diagnostic: by the object's rows
            static const float sign = std::getenv("SBC_3D_LIGHTS_NEGATE") ? -1.0f : 1.0f; // a diagnostic
            const bool raw = !(objectSpace || turned);
            for (int i = 0; i < 3; ++i)
            {
                const float length = std::sqrt(object[i][0] * object[i][0] + object[i][1] * object[i][1] + object[i][2] * object[i][2]);
                const float k = length > 0 ? 1.0f / length : 0.0f;
                for (int j = 0; j < 3; ++j)
                    l.direction[i][j] = sign * (raw ? light[i][j]
                                                    : k * (object[i][0] * light[0][j] + object[i][1] * light[1][j] + object[i][2] * light[2][j]));
            }
            for (int j = 0; j < 3; ++j)
                for (int c = 0; c < 3; ++c)
                    l.colour[j][c] = colour[j][c];
            for (int c = 0; c < 3; ++c)
                l.ambient[c] = colour[3][c];
            // The material's diffuse and emission (VU 56, 57) as the kernels apply them, as the chain sent them
            // (vuQword). SBC_3D_NO_LIT_MATERIAL=1 leaves them at 1.0 and 0; SBC_3D_LIT_MATERIAL=1 takes them from the
            // last material primitive or the staging instead (a diagnostic: not the mesh's own).
            static const bool noMaterial = std::getenv("SBC_3D_NO_LIT_MATERIAL") != nullptr; // a diagnostic
            static const bool useMaterial = std::getenv("SBC_3D_LIT_MATERIAL") != nullptr; // a diagnostic
            const float *sentDiffuse = vuQword(56), *sentEmission = vuQword(57);
            if (!noMaterial && !useMaterial && sentDiffuse && sentEmission)
                for (int c = 0; c < 3; ++c)
                {
                    l.diffuse[c] = sentDiffuse[c] >= 0 && sentDiffuse[c] < 1024 ? sentDiffuse[c] : 128.0f;
                    l.emission[c] = sentEmission[c] >= 0 && sentEmission[c] < 1024 ? sentEmission[c] : 0.0f;
                }
            if (useMaterial)
            {
                // From the material primitive itself (the staging slot is reused before the skinned driver's site).
                float d[4], e[4];
                if (g_material && g_ram)
                {
                    std::memcpy(d, g_ram + ((g_material + 0x10u) & 0x1FFFFF0u), 16);
                    std::memcpy(e, g_ram + ((g_material + 0x20u) & 0x1FFFFF0u), 16);
                }
                else
                {
                    std::memcpy(d, spr + 0x240u + 56u * 16u, 16);
                    std::memcpy(e, spr + 0x240u + 57u * 16u, 16);
                }
                for (int c = 0; c < 3; ++c)
                {
                    l.diffuse[c] = d[c] >= 0 && d[c] < 1024 ? d[c] : 128.0f;
                    l.emission[c] = e[c] >= 0 && e[c] < 1024 ? e[c] : 0.0f;
                }
            }
            l.on = true;
            return l;
        }
        // The rigid programs (MPG 0x3cd3f0: types 72, 73 and the morph's) never load the lights themselves: their
        // kernels use vf5-vf7 as the object's setup program (address 0, run with its matrix) left them, the staged
        // lights (VU 64-67) turned into the object's space by its normalized rows (0x01f0-0x02b8, also kept at VU 68-70).
        // The skinned program (0x3c9400) loads VU 64-66 as they are (L_0e98). SBC_3D_RIGID_LIGHTS_RAW=1: raw for both.
        bool rigidLightsTurned()
        {
            static const bool raw = std::getenv("SBC_3D_RIGID_LIGHTS_RAW") != nullptr; // a diagnostic
            return !raw;
        }
        // The program entry's mode bits: the drivers index their entry tables by (the IMD state's +0x64 halfword | the
        // primitive's flags +8) & 0x3f (0x2361a0 / 0x2361e0 for type 88, 0x42ade0 for 72 / 73). Bit 3 picks mode 1 (vi2 1:
        // L_20c8 in 0x3c9400, L_2720 in 0x3cd3f0), which does not light: VU 56 x the s, t vector's w + VU 57.
        uint32_t modeBits(uint32_t prim)
        {
            uint32_t bits = rd32(prim + 8);
            if (const uint32_t state = g_gp ? rd32(g_gp - 0x7d5cu) : 0; state)
                if (const uint8_t *q = bytesAt(state + 0x64u, 2))
                    bits |= static_cast<uint32_t>(q[0]) | static_cast<uint32_t>(q[1]) << 8;
            return bits;
        }
        // Mode 1 as lit() computes it: no light, an ambient of 1.0 (lit() then gives diffuse x w + emission).
        // SBC_3D_MODE1_LIT=1 lights those meshes as mode 0 (a diagnostic, the earlier choice).
        void unlitMode(Lights &l, uint32_t prim)
        {
            static const bool lit = std::getenv("SBC_3D_MODE1_LIT") != nullptr;
            // A shadow slab's colour pass is (flags | 8): mode 1 (0x2379d0's a1).
            if (lit || !l.on || !((modeBits(prim) & 8u) || (rd32(prim + 8) & 0x10000000u)))
                return;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    l.direction[i][j] = l.colour[i][j] = 0;
            for (float &a : l.ambient)
                a = 1.0f;
        }
        // Toon shading for a type-72 primitive with flags 0x800.
        // VU108 is the geometry driver's (0x230a48): the qword at *(gp-0x7c60) + 0x7c0 (+0x10 with flags 0x1000, +0x20
        // with 0x2000000; 0x22fc30 copies the IMD state's +0x40 / +0x50 to the second and third) x the global colour.
        void makeToon(Lights &l, const uint8_t *spr, uint32_t flags)
        {
            float vu124[4], global[4] = {1, 1, 1, 1};
            std::memcpy(vu124, spr + 0x240u + 124u * 16u, 16);
            static const bool staged = std::getenv("SBC_3D_TOON_STAGED") != nullptr; // a diagnostic: the staging's VU124
            if (const uint32_t table = g_gp ? rd32(g_gp - 0x7c60u) : 0; table && !staged)
                if (const uint8_t *q = bytesAt(table + 0x7c0u + ((flags & 0x1000u) ? 0x10u : 0u) + ((flags & 0x2000000u) ? 0x20u : 0u)))
                    std::memcpy(vu124, q, 16);
            if (traceChain())
                std::printf("[sbc:chain] toon %08x flags %08x TEXimage %08x colour %g %g %g %g light0 %g %g %g ambient %g %g %g\n",
                            g_currentPrim, flags, g_textureImage, vu124[0], vu124[1], vu124[2], vu124[3], l.colour[0][0],
                            l.colour[0][1], l.colour[0][2], l.ambient[0], l.ambient[1], l.ambient[2]);
            const uint32_t state = g_gp ? rd32(g_gp - 0x7d5cu) : 0;
            if (state)
            {
                if ((state & 0xF0000000u) == 0x70000000u)
                    std::memcpy(global, spr + ((state + 0x30u) & 0x3FF0u), 16);
                else
                    std::memcpy(global, g_ram + ((state + 0x30u) & 0x1FFFFF0u), 16);
            }
            l.toon = true;
            l.toonColour = 0x80000000u;
            for (int c = 0; c < 3; ++c)
            {
                const float g = global[c] >= 0 && global[c] < 4 ? global[c] : 1.0f, m = vu124[c] >= 0 && vu124[c] < 4 ? vu124[c] : 1.0f;
                const float v = (l.colour[0][c] + l.ambient[c]) * 128.0f * m * g;
                l.toonColour |= static_cast<uint32_t>(v < 0 ? 0 : v > 255 ? 255 : v) << (8 * c);
            }
        }
        uint32_t lit(const Lights &l, const float n[3], float stw = 1.0f)
        {
            float rgb[3] = {l.ambient[0], l.ambient[1], l.ambient[2]};
            for (int j = 0; j < 3; ++j)
            {
                const float d = n[0] * l.direction[0][j] + n[1] * l.direction[1][j] + n[2] * l.direction[2][j];
                if (d > 0)
                    for (int c = 0; c < 3; ++c)
                        rgb[c] += d * l.colour[j][c];
                if (static int traced = 0; traceLit() && traced < 3000 && traceChain() && ++traced)
                    std::printf("[sbc:lit] %08x n %.2f %.2f %.2f L%d %.2f %.2f %.2f C %.2f %.2f %.2f d %.2f\n", g_currentPrim,
                                n[0], n[1], n[2], j, l.direction[0][j], l.direction[1][j], l.direction[2][j],
                                l.colour[j][0], l.colour[j][1], l.colour[j][2], d);
            }
            uint32_t out = 0x80000000u;
            for (int c = 0; c < 3; ++c)
            {
                const float v = rgb[c] * l.diffuse[c] * stw + l.emission[c];
                out |= static_cast<uint32_t>(v < 0 ? 0 : v > 255 ? 255 : v) << (8 * c);
            }
            if (static int traced = 0; traceLit() && traced < 3000 && traceChain() && ++traced)
                std::printf("[sbc:lit] %08x ambient %.2f diffuse %.1f w %.3f emission %.1f -> %08x\n", g_currentPrim, l.ambient[0],
                            l.diffuse[0], stw, l.emission[0], out);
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
            // As the chain sent it (0x238d70 already multiplied it by the global colour).
            static const bool staged = std::getenv("SBC_3D_MATERIAL_STAGED") != nullptr; // a diagnostic
            if (const float *sent = vuQword(56); sent && !staged)
            {
                for (int c = 0; c < 4; ++c)
                    m.rgba[c] = sent[c] >= 0 && sent[c] < 512 ? sent[c] / 128.0f : 1.0f;
                return m;
            }
            const uint32_t state = rd32(gp - 0x7d5cu);
            if ((state & 0xF0000000u) == 0x70000000u) // the IMD state may live in the scratchpad
                std::memcpy(global, spr + ((state + 0x30u) & 0x3FF0u), 16);
            else
                std::memcpy(global, g_ram + ((state + 0x30u) & 0x1FFFFFFu), 16);
            if (static int traced = 0; SBC_ENV("SBC_TRACE_MATERIAL") && traced++ < 12)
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
            uint32_t out = colour ? 0u : rgba & 0xFFFFFFu;
            for (int c = colour ? 0 : 3; c < 4; ++c)
            {
                const float v = static_cast<float>((rgba >> (8 * c)) & 0xFFu) * m.rgba[c];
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
        uint64_t gsRegister(const uint8_t *spr, uint32_t reg);
        float facing(const float matrix[4][4], const Vertex *v);
        std::vector<uint32_t> g_loadedImages; // every TEXimage TexLoadImagePacket2 loaded (textureLoadSite)
        bool g_ownTexture = false;            // the draw names its TEXimage itself (the water plane): no TEX0 lookup
        uint64_t rd64(uint32_t a)
        {
            uint64_t v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFF8u), 8);
            return v;
        }
        // The TEXimage the draw's TEX0_1 shows. A TEXimage keeps the TEX0 its load returned at +0x58 (TexLoadImagePacket2:
        // TBP and CBP where it is resident); some materials set TEX0 without the type-33 driver (M_23_01's waterfall
        // foam), so g_textureImage is then the last textured material's (a sunrise backdrop: flat white there). When the
        // register's TBP is not that image's, the texture table (TexGetTEXimage's, *(gp-0x7cc0), *(gp-0x7ccc) entries)
        // gives the image resident there. SBC_3D_TEXIMAGE_ONLY=1: the last material's image always (the earlier choice).
        uint32_t imageOfTex0(uint32_t image)
        {
            if (!g_gp || !g_spr || g_ownTexture || SBC_ENV("SBC_3D_TEXIMAGE_ONLY"))
                return image;
            const uint64_t tex0 = gsRegister(g_spr, 0x06);
            constexpr uint64_t where = 0x3FFFull | (0x3Full << 20) | (0x3FFFull << 37); // TBP0, PSM, CBP
            if (!tex0 || (image && (rd64(image + 0x58u) & where) == (tex0 & where)))
                return image;
            static std::map<uint64_t, uint32_t> found;
            static uint64_t foundFrame = ~0ull;
            if (foundFrame != render::frames())
            {
                found.clear();
                foundFrame = render::frames();
            }
            if (auto it = found.find(tex0 & where); it != found.end())
                return it->second ? it->second : image;
            uint32_t match = 0;
            const auto resident = [&](uint32_t candidate) {
                return candidate >= 0x100000u && candidate < 0x2000000u && (rd64(candidate + 0x58u) & where) == (tex0 & where);
            };
            const uint32_t table = rd32(g_gp - 0x7cc0u), count = rd32(g_gp - 0x7cccu);
            if (table >= 0x100000u && table < 0x2000000u && count < 0x4000u)
                for (uint32_t i = 0; i < count && !match; ++i)
                    if (resident(rd32(table + 4u * i)))
                        match = rd32(table + 4u * i);
            // Images outside the table (a map's own, loaded by TexLoadImagePacket2): the latest load first.
            for (auto it = g_loadedImages.rbegin(); it != g_loadedImages.rend() && !match; ++it)
                if (resident(*it))
                    match = *it;
            if (static int traced = 0; !match && SBC_ENV("SBC_TRACE_TEX0") && traced++ < 20)
                std::printf("[sbc:tex0] TEX0_1 %016llx: no TEXimage resident there (the material's %08x, %zu loaded)\n",
                            static_cast<unsigned long long>(tex0), image, g_loadedImages.size());
            found[tex0 & where] = match;
            static std::map<uint64_t, uint32_t> tracedPairs; // each TEX0 and its TEXimage once
            if (match && SBC_ENV("SBC_TRACE_TEX0") && tracedPairs.emplace(tex0 ^ match, match).second)
                std::printf("[sbc:tex0] TEX0_1 %016llx: TEXimage %08x (the material's %08x)\n",
                            static_cast<unsigned long long>(tex0), match, image);
            return match ? match : image;
        }
        MaterialTexture materialTexture()
        {
            MaterialTexture t;
            const uint32_t image = imageOfTex0(g_textureImage);
            if (!image)
                return t;
            t.texture = draw2d::textureOfImage(g_ram, image);
            // SBC_DUMP_TEXTURE=<TEXimage>: the decoded texture to build/texture_<TEXimage>.ppm, once (a diagnostic);
            // SBC_DUMP_TEXTURE=ramps: every 16-texel-high texture (the toon ramps), once each; =all: every texture.
            // SBC_DUMP_TEXTURE_KICK=<kick>: not before that kick.
            static const char *dumpWhich = std::getenv("SBC_DUMP_TEXTURE");
            static std::map<uint32_t, bool> dumpedImages;
            if (dumpWhich && t.texture &&
                (std::strcmp(dumpWhich, "all") == 0 ||
                 (std::strcmp(dumpWhich, "ramps") == 0 ? t.texture->height == 16 : std::strtoul(dumpWhich, nullptr, 16) == image)))
                if (bool &dumped = dumpedImages[image];
                    !dumped && (!SBC_ENV("SBC_DUMP_TEXTURE_KICK") ||
                                render::frames() >= std::strtoull(SBC_ENV("SBC_DUMP_TEXTURE_KICK"), nullptr, 10)))
                {
                    dumped = true;
                    char name[64];
                    std::snprintf(name, sizeof name, "build/texture_%08x.ppm", image);
                    if (FILE *f = std::fopen(name, "wb"))
                    {
                        std::fprintf(f, "P6 %u %u 255\n", t.texture->width, t.texture->height);
                        for (uint32_t c : t.texture->rgba)
                        {
                            const unsigned char px[3] = {static_cast<unsigned char>(c), static_cast<unsigned char>(c >> 8),
                                                         static_cast<unsigned char>(c >> 16)};
                            std::fwrite(px, 1, 3, f);
                        }
                        std::fclose(f);
                    }
                    // Its alpha (0x80 opaque) as a grey image beside it.
                    std::snprintf(name, sizeof name, "build/texture_%08x_alpha.pgm", image);
                    if (FILE *f = std::fopen(name, "wb"))
                    {
                        std::fprintf(f, "P5 %u %u 255\n", t.texture->width, t.texture->height);
                        for (uint32_t c : t.texture->rgba)
                        {
                            const unsigned char a = static_cast<unsigned char>(c >> 24);
                            std::fwrite(&a, 1, 1, f);
                        }
                        std::fclose(f);
                    }
                }
            if (!t.texture)
                return t;
            uint64_t tex0;
            std::memcpy(&tex0, g_ram + ((image + 0x20u) & 0x1FFFFFFu), 8);
            const uint32_t tw = static_cast<uint32_t>(tex0 >> 26) & 15u, th = static_cast<uint32_t>(tex0 >> 30) & 15u;
            t.alpha = ((tex0 >> 34) & 1u) != 0;
            if (static const bool tfx = std::getenv("SBC_TRACE_TFX") != nullptr; tfx)
            {
                static std::map<uint32_t, bool> seen;
                if (!seen[image])
                {
                    seen[image] = true;
                    uint64_t sum = 0;
                    for (uint32_t c : t.texture->rgba)
                        sum += (c & 0xFF) + ((c >> 8) & 0xFF) + ((c >> 16) & 0xFF);
                    std::printf("[sbc:tfx] prim %08x type %u TEXimage %08x TEX0 %016llx TFX %u TCC %u %ux%u mean %llu\n",
                                g_currentPrim, rd32(g_currentPrim), image, static_cast<unsigned long long>(tex0),
                                static_cast<unsigned>((tex0 >> 35) & 3u), static_cast<unsigned>((tex0 >> 34) & 1u),
                                t.texture->width, t.texture->height,
                                static_cast<unsigned long long>(sum / (3 * std::max<size_t>(1, t.texture->rgba.size()))));
                }
            }
            t.uScale = static_cast<float>(1u << tw) / static_cast<float>(t.texture->width);
            t.vScale = static_cast<float>(1u << th) / static_cast<float>(t.texture->height);
            return t;
        }

        // The batch being read holds V4-32 floats (types 64 and 65: one UNPACK V4-32 to VU 0 carries the two GIF tags
        // and the vertices, which the VU program uses as they are, VU 110.y being 0) rather than V4-16 integers (types
        // 72, 73: the GIF tags, then an UNPACK V4-16 to VU 2 that L_1000 turns to floats with the batch's scale).
        bool g_wideBatch = false;
        // The batch's GIF tag sets PRIM (PRE) without IIP: the GS shades each triangle flat, in its last vertex's colour
        // (the one that kicks it). M_19_03's platform (PRIM 0x64): a cube whose corners carry each face's normal in turn,
        // so a face's corners are lit differently; the PS2 shows each face in one colour. SBC_3D_ALWAYS_GOURAUD=1
        // interpolates them anyway (a diagnostic, the earlier choice).
        bool g_flatBatch = false;
        bool flatPrim(uint32_t tagHigh)
        {
            static const bool gouraud = std::getenv("SBC_3D_ALWAYS_GOURAUD") != nullptr;
            return !gouraud && ((tagHigh >> 14) & 1u) && !((tagHigh >> 15) & 0x8u);
        }
        float f32At(uint32_t a)
        {
            const uint32_t u = rd32(a);
            float f;
            std::memcpy(&f, &u, 4);
            return f;
        }
        // Component c of vector n of the vertex at v: a V4-16 integer times `unit` (what one of its steps is worth), or
        // the float as it is.
        float field(uint32_t v, uint32_t n, uint32_t c, float unit)
        {
            return g_wideBatch ? f32At(v + n * 16u + c * 4u) : static_cast<float>(rd16(v + n * 8u + c * 2u)) * unit;
        }
        // The vertex's strip flag (its position's w): 0 starts a strip, else the triangle's winding by its sign. A float
        // batch's start is the integer 1 (a denormal, 0 to the VU), its windings +-1.0.
        int stripFlag(uint32_t v)
        {
            if (!g_wideBatch)
                return rd16(v + 6);
            const float f = f32At(v + 12);
            return std::fabs(f) < 1e-30f ? 0 : f < 0 ? -1 : 1;
        }

        // Each batch of the VIF data whose DMA tag is at `tag`: its vertex count, stride (vectors) and first vector's
        // address, handed to `take` (g_wideBatch set while a float batch is taken).
        template <class Take> void batches(uint32_t tag, Take &&take)
        {
            const uint32_t end = tag + 0x10 + (rd32(tag) & 0xFFFFu) * 16u;
            uint32_t at = tag + 8, nloop = 0, prim = 0;
            bool flat = false;
            while (at < end)
            {
                const uint32_t code = rd32(at), cmd = (code >> 24) & 0x7Fu, imm = code & 0xFFFFu, num = (code >> 16) & 0xFFu;
                if (static const bool codes = std::getenv("SBC_TRACE_VIF_CODES") != nullptr; codes && traceChain())
                    std::printf("[sbc:chain]       VIF %08x at %08x: %08x %08x %08x %08x\n", code, at, rd32(at + 4), rd32(at + 8),
                                rd32(at + 12), rd32(at + 16));
                at += 4;
                if (cmd >= 0x60u)
                {
                    const uint32_t vn = (cmd >> 2) & 3u, vl = cmd & 3u, n = num ? num : 256u;
                    const uint32_t bits = vl == 3u ? 16u : (32u >> vl) * (vn + 1u);
                    const uint32_t words = (n * bits + 31u) / 32u;
                    if (cmd == 0x6Cu && (imm & 0x3FFu) == 0 && n > 2u && (rd32(at) & 0x7FFFu) &&
                        (n - 2u) % (rd32(at) & 0x7FFFu) == 0)
                    {
                        // Types 64 / 65: the GIF tags and the batch's float vertices in one (VU 0, 1, then 2 on).
                        const uint32_t count = rd32(at) & 0x7FFFu;
                        g_wideBatch = true;
                        g_flatBatch = flatPrim(rd32(at + 4));
                        take(count, (n - 2u) / count, at + 32u, (rd32(at + 4) >> 15) & 0x7FFu);
                        g_wideBatch = g_flatBatch = false;
                        nloop = 0;
                    }
                    else if (cmd == 0x6Cu && (imm & 0x3FFu) == 0) // the batch's GIF tags: NLOOP, PRIM
                    {
                        nloop = rd32(at) & 0x7FFFu;
                        prim = (rd32(at + 4) >> 15) & 0x7FFu;
                        flat = flatPrim(rd32(at + 4));
                        if (traceChain())
                            std::printf("[sbc:chain]     batch %08x GIF tag %08x %08x %08x %08x PRE %u PRIM %03x\n", g_currentPrim,
                                        rd32(at), rd32(at + 4), rd32(at + 8), rd32(at + 12), (rd32(at + 4) >> 14) & 1u, prim);
                    }
                    else if (cmd == 0x6Du && nloop && n >= nloop * 3u) // the vertices
                    {
                        g_flatBatch = flat;
                        take(nloop, n / nloop, at, prim);
                        g_flatBatch = false;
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
        }

        // A batch's strip as triangles, each vertex placed by `position(vertex address, scale, out)`.
        template <class Position>
        void strip(uint32_t count, uint32_t stride, uint32_t at, const MaterialTexture &t, const Lights &lights,
                   const MaterialColour &material, std::vector<Vertex> &triangles, Position &&position, uint32_t stAt = 16)
        {
            const uint32_t bytes = stride * (g_wideBatch ? 16u : 8u);
            const uint32_t stVector = stAt / 8u; // the s, t vector's index
            const float scale = g_wideBatch ? 1.0f : static_cast<float>(rd16(at + 8 + 6)) / 32768.0f;
            // SBC_TRACE_VERTS=<primitive>: its batches' first vertices as the VIF data holds them, once each (a diagnostic).
            if (const char *e = SBC_ENV("SBC_TRACE_VERTS"); e && std::strtoul(e, nullptr, 16) == g_currentPrim)
                if (static int printed = 0; printed++ < 6)
                {
                    std::printf("[sbc:verts] %08x batch %u vertices stride %u at %08x:\n", g_currentPrim, count, stride, at);
                    for (uint32_t i = 0; i < count && i < 4; ++i)
                    {
                        std::printf("[sbc:verts]  ");
                        for (uint32_t w = 0; w < stride * 4; ++w)
                            if (g_wideBatch)
                                std::printf(" %g", f32At(at + i * bytes + w * 4));
                            else
                                std::printf(" %5d", static_cast<int16_t>(rd16(at + i * bytes + w * 2)));
                        std::printf("\n");
                    }
                }
            static std::vector<Vertex> s; // the strip's vertices (keeps its room)
            s.assign(count, Vertex{});
            static const bool noStw = std::getenv("SBC_3D_NO_STW") != nullptr; // a diagnostic
            static const bool noPrelit = std::getenv("SBC_3D_NO_PRELIT") != nullptr; // a diagnostic
            static const bool noVertexColour = std::getenv("SBC_3D_NO_VERTEX_COLOUR") != nullptr; // a diagnostic
            const bool tellStw = traceStw() && lights.on;
            for (uint32_t i = 0; i < count; ++i)
            {
                const uint32_t v = at + i * bytes;
                Vertex &o = s[i];
                float normal[3] = {field(v, 1, 0, 1.0f / 32768.0f), field(v, 1, 1, 1.0f / 32768.0f),
                                   field(v, 1, 2, 1.0f / 32768.0f)};
                position(v, scale, o, normal);
                o.u = field(v, stVector, 0, 1.0f / 4096.0f) * t.uScale;
                o.v = field(v, stVector, 1, 1.0f / 4096.0f) * t.vScale;
                // The s, t vector's w (ITOF12): the kernels scale the lit colour by it (L_1f70: VU56 x w; the toon's too).
                const float stw = noStw ? 1.0f : field(v, stVector, 3, 1.0f / 4096.0f);
                if (static int traced = 0; tellStw && traced++ < 4000)
                    std::printf("[sbc:stw] %08x %g\n", g_currentPrim, stw);
                if (stride == 4 && !noPrelit) // type 73's (65's) prelit colour: 0x80 is 1.0, up to 0xFF (2.0) and past it
                {
                    // Mode 0 (L_15c8, entries 0x370 for type 73 and 0x2d0 for 65) lights it: the colour times (ambient + the
                    // sum of max(0, normal . direction) x colour), the material's diffuse and emission left out, then
                    // clamped to 255; mode 1 (unlitMode: an ambient of 1, no light) leaves it as it is.
                    // SBC_3D_PRELIT_UNLIT=1: never lit (a diagnostic, the earlier choice).
                    // Flags 0x400: the drivers (0x23b654 for 73, 0x235874 for 65) skip the entry table for a fixed entry
                    // (*(gp - 0x7ec0) 0x390 / 0x3a0; 65's 0x2f0 / 0x300) whose vi2 0x41 / 0x61 (0x1 / 0x21) is mode 1:
                    // the prelit colour as it is (Neuhafen's brick walls; lit by the night's 0.18 ambient they were
                    // near black). SBC_3D_PRELIT_LIT_ALWAYS=1 lights them too (a diagnostic, the earlier choice).
                    static const bool litAlways = SBC_ENV("SBC_3D_PRELIT_LIT_ALWAYS") != nullptr;
                    const bool fixedUnlit = !litAlways && (rd32(g_currentPrim + 8) & 0x400u) != 0;
                    static const bool prelitUnlit = std::getenv("SBC_3D_PRELIT_UNLIT") != nullptr;
                    float light[3] = {1.0f, 1.0f, 1.0f};
                    if (lights.on && !lights.toon && !prelitUnlit && !fixedUnlit)
                    {
                        for (int c = 0; c < 3; ++c)
                            light[c] = lights.ambient[c];
                        for (int j = 0; j < 3; ++j)
                        {
                            const float d = normal[0] * lights.direction[0][j] + normal[1] * lights.direction[1][j] +
                                            normal[2] * lights.direction[2][j];
                            if (d > 0)
                                for (int c = 0; c < 3; ++c)
                                    light[c] += d * lights.colour[j][c];
                        }
                    }
                    o.rgba = 0;
                    for (uint32_t c = 0; c < 4; ++c)
                    {
                        const float value = field(v, 3, c, 1.0f) * (c < 3 ? light[c] : 1.0f);
                        o.rgba |= static_cast<uint32_t>(value < 0 ? 0 : value > 255 ? 255 : value) << (8 * c);
                    }
                    // SBC_TRACE_PRELIT=1: the first 40 vertices; =<prim> (hex): that primitive's, with its normal and light.
                    if (const char *e = SBC_ENV("SBC_TRACE_PRELIT"); e)
                    {
                        static int traced = 0;
                        const uint32_t only = static_cast<uint32_t>(std::strtoul(e, nullptr, 16));
                        if (only > 1 ? only == g_currentPrim && traced++ < 24 : traced++ < 40)
                            std::printf("[sbc:prelit] %08x %d %d %d %d -> %08x normal %.2f %.2f %.2f light %.3f %.3f %.3f "
                                        "(lights %d toon %d ambient %.3f %.3f %.3f)\n",
                                        g_currentPrim, rd16(v + 24), rd16(v + 26), rd16(v + 28), rd16(v + 30), o.rgba, normal[0],
                                        normal[1], normal[2], light[0], light[1], light[2], lights.on ? 1 : 0,
                                        lights.toon ? 1 : 0, lights.ambient[0], lights.ambient[1], lights.ambient[2]);
                    }
                }
                else if (stride == 3 && !lights.on && !noVertexColour)
                {
                    // Type 72's second vector is the vertex's baked colour (R, G, B, 0x80 = 1.0; w the batch's scale),
                    // not a normal: the sand darker toward the sea, the shade under the rocks.
                    o.rgba = 0x80000000u;
                    for (uint32_t c = 0; c < 3; ++c)
                    {
                        const int32_t value = static_cast<int32_t>(field(v, 1, c, 1.0f));
                        o.rgba |= static_cast<uint32_t>(value < 0 ? 0 : value > 255 ? 255 : value) << (8 * c);
                    }
                }
                else if (lights.toon)
                {
                    const float d = normal[0] * lights.direction[0][0] + normal[1] * lights.direction[1][0] +
                                    normal[2] * lights.direction[2][0];
                    o.u = (0.5f + 0.5f * d) * t.uScale;
                    o.v = 0.5f * t.vScale;
                    o.rgba = 0x80000000u;
                    for (int c = 0; c < 3; ++c)
                    {
                        const float value = static_cast<float>((lights.toonColour >> (8 * c)) & 0xFFu) * stw;
                        o.rgba |= static_cast<uint32_t>(value < 0 ? 0 : value > 255 ? 255 : value) << (8 * c);
                    }
                }
                else if (lights.on)
                    o.rgba = lit(lights, normal, stw);
                else
                    o.rgba = 0x80808080u;
                // The material gives the alpha (VU 56.w); its colour is in lit() already.
                o.rgba = withMaterial(o.rgba, material, false);
            }
            for (uint32_t i = 2; i < count; ++i)
            {
                const int flag = stripFlag(at + i * bytes);
                if (flag == 0) // a strip starts here
                    continue;
                // The flag's sign is the triangle's winding (the VU program's culling): the triangles are kept with one
                // winding, so that the outlines can tell their back faces.
                triangles.push_back(s[flag < 0 ? i - 1 : i - 2]);
                triangles.push_back(s[flag < 0 ? i - 2 : i - 1]);
                triangles.push_back(s[i]);
                if (g_flatBatch) // the kick vertex's colour for the whole triangle
                    for (size_t k = triangles.size() - 3; k < triangles.size() - 1; ++k)
                        triangles[k].rgba = s[i].rgba;
            }
        }

        // A GS register as the game's shadows hold it (*(gp-0x7cb8) + reg x 8, sent with its packets): what the
        // material's driver set for the draw that follows (0x22f8d0: ALPHA_1, TEST_1, ZBUF_1; FOGCOL).
        uint64_t gsRegister(const uint8_t *spr, uint32_t reg)
        {
            if (!g_gp || !spr)
                return 0;
            const uint32_t at = rd32(g_gp - 0x7cb8u) + reg * 8u;
            uint64_t v;
            if ((at & 0xF0000000u) == 0x70000000u) // in the scratchpad
                std::memcpy(&v, spr + (at & 0x3FF8u), 8);
            else
                std::memcpy(&v, g_ram + (at & 0x1FFFFF8u), 8);
            return v;
        }

        // The shadow volumes' screen matrix (0x264c50's inverted Z buffer, Z' = 0xffffff - Z) with the scene's depth back:
        // z / w = 0xffffff - Z'. The matrix by its rows, flattened.
        void sceneDepth(float matrix[16])
        {
            for (int i = 0; i < 4; ++i)
                matrix[4 * i + 2] = 16777215.0f * matrix[4 * i + 3] - matrix[4 * i + 2];
        }
        void keep(const Matrix matrix, const MaterialTexture &t, std::vector<Vertex> &&triangles, bool textured,
                  const uint8_t *spr, bool fogged, bool lit = false)
        {
            // The pose numbers keepAll gave these triangles (one a triangle), if any; taken here, so a nested keep() has none.
            std::vector<uint32_t> pose;
            if (g_keepPose && g_keepPose->size() * 3u == triangles.size())
                pose = std::move(*g_keepPose);
            g_keepPose = nullptr;
            // The meshes this call makes keyed for interpolation (ObjectScope), on every way out; a posed one's triangles
            // numbered when the mesh has them all (its clip's pieces 0).
            struct Keyed
            {
                const std::vector<uint32_t> &pose;
                size_t before = g_meshes.size();
                uint32_t tag = g_parts.tag++;
                ~Keyed()
                {
                    if (!g_parts.on)
                        return;
                    for (size_t i = before; i < g_meshes.size(); ++i)
                    {
                        Mesh &m = g_meshes[i];
                        const uint64_t what = mixKey((uint64_t(g_parts.id) << 32) ^ (uint64_t(tag) << 8) ^ (i - before));
                        m.key = mixKey(what ^ (uint64_t(g_parts.instance) << 20)) | 1u;
                        m.base = m.key; // each object its own: nothing alike for the renderer to tell apart
                        m.parts = true;
                        std::memcpy(m.camera, g_parts.camera, sizeof m.camera);
                        std::memcpy(m.object, g_parts.object, sizeof m.object);
                        // A shadow volume's camera has the inverted depth (below): back to the scene's here as in its
                        // matrix, or the frames drawn between the game's count nothing and have no shadow (#161).
                        if (m.material.stencilDepthFail)
                            sceneDepth(m.camera);
                        if (!pose.empty() && pose.size() * 3u == m.vertices.size())
                            m.pose = pose;
                    }
                }
            } keyed{pose};
            // PRIM without TME: no texture; the colour is the material's (VU 56, 128 = 1.0), its alpha too (the blob
            // shadows under the characters, the dark sheets). A lit mesh's colours have VU 56 in them already (the
            // kernels' colour does not depend on TME); a baked one's are the vertex's own (L_29f0: VU 56's alpha only). SBC_3D_UNTEXTURED_MATERIAL_TWICE=1: again (a diagnostic).
            static const bool twice = std::getenv("SBC_3D_UNTEXTURED_MATERIAL_TWICE") != nullptr;
            if (!textured && spr && (!lit || twice))
            {
                // The vertex's own colour (0x80 = 1.0) times the material's.
                float diffuse[4];
                std::memcpy(diffuse, spr + 0x240u + 56u * 16u, 16);
                static const bool staged = std::getenv("SBC_3D_MATERIAL_STAGED") != nullptr; // a diagnostic
                if (const float *sent = vuQword(56); sent && !staged)
                    std::memcpy(diffuse, sent, 16);
                if (SBC_ENV("SBC_3D_UNTEXTURED_NO_MATERIAL")) // a diagnostic
                    for (float &d : diffuse)
                        d = 128.0f;
                for (Vertex &v : triangles)
                {
                    uint32_t rgba = 0;
                    for (int c = 0; c < 4; ++c)
                    {
                        const float d = diffuse[c] * static_cast<float>((v.rgba >> (8 * c)) & 0xFFu) / 128.0f;
                        rgba |= static_cast<uint32_t>(d < 0 ? 0 : d > 255 ? 255 : d) << (8 * c);
                    }
                    v.rgba = rgba;
                }
            }
            // PRIM's FGE: the VU program's F is clamp(VU78.z + VU78.w / w, VU78.x, VU78.y) (0..255, 255 no fog); the GS
            // takes the colour toward FOGCOL by 1 - F / 255.
            // The IMD programs the game uses (MPG 0x3cd3f0 for types 72 / 73, 0x3c9400 for 88) leave every vertex at
            // F = 0xff (L_2250: XYZF's F 0xff; the VU78 kernel sits behind a vi2 bit no entry sets): no GS fog, whatever
            // PRIM's FGE and FOGCOL say. The distance haze is the screen effect (screenEffects). SBC_3D_GS_FOG=1 applies it.
            static const bool gsFog = std::getenv("SBC_3D_GS_FOG") != nullptr; // a diagnostic
            const bool fog = fogged && spr && gsFog;
            if (fog)
            {
                float f[4];
                std::memcpy(f, spr + 0x240u + 78u * 16u, 16);
                for (Vertex &v : triangles)
                {
                    const float w = v.x * matrix[0][3] + v.y * matrix[1][3] + v.z * matrix[2][3] + matrix[3][3];
                    float F = w > 0 ? f[2] + f[3] / w : f[1];
                    F = F < f[0] ? f[0] : F > f[1] ? f[1] : F;
                    v.fog = F / 255.0f;
                }
            }
            // Triangles reaching behind the camera: the VU program clips them; drawn as they are, the divide by w turns
            // them across the screen. They are clipped below, against the VU program's clip volume or w = the near
            // distance (w is linear in the object's space, so the cut vertices interpolate there).
            static const float nearW = [] {
                const char *e = std::getenv("SBC_3D_NEAR");
                return e ? static_cast<float>(std::atof(e)) : 0.5f;
            }();
            const auto wOf = [&](const Vertex &v) {
                return v.x * matrix[0][3] + v.y * matrix[1][3] + v.z * matrix[2][3] + matrix[3][3];
            };
            const auto cut = [](const Vertex &a, const Vertex &b, float f) {
                Vertex o = a;
                o.x = a.x + (b.x - a.x) * f;
                o.y = a.y + (b.y - a.y) * f;
                o.z = a.z + (b.z - a.z) * f;
                o.u = a.u + (b.u - a.u) * f;
                o.v = a.v + (b.v - a.v) * f;
                o.fog = a.fog + (b.fog - a.fog) * f;
                o.q = a.q + (b.q - a.q) * f;
                o.rgba = 0;
                for (int c = 0; c < 4; ++c)
                {
                    const float ca = static_cast<float>((a.rgba >> (8 * c)) & 0xFFu);
                    const float cb = static_cast<float>((b.rgba >> (8 * c)) & 0xFFu);
                    o.rgba |= static_cast<uint32_t>(ca + (cb - ca) * f + 0.5f) << (8 * c);
                }
                return o;
            };
            // SBC_TRACE_RGB=<kick>:<rrggbb hex>: the meshes of that kick with a vertex of that colour (each channel within 2),
            // before the near clip: primitive, type, flags, TEXimage, triangles and their screen extent (a diagnostic).
            if (static const char *e = std::getenv("SBC_TRACE_RGB"); e)
            {
                unsigned long long at = 0;
                unsigned rgb = 0;
                if (std::sscanf(e, "%llu:%x", &at, &rgb) == 2 && pickKick(at))
                {
                    bool match = false;
                    for (const Vertex &v : triangles)
                    {
                        bool near = true;
                        for (int c = 0; c < 3; ++c)
                            near = near && std::abs(static_cast<int>((v.rgba >> (8 * c)) & 0xFFu) -
                                                    static_cast<int>((rgb >> (16 - 8 * c)) & 0xFFu)) <= 2;
                        match = match || near;
                    }
                    if (match)
                    {
                        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, wMin = 1e9f;
                        for (const Vertex &v : triangles)
                        {
                            const float w = v.x * matrix[0][3] + v.y * matrix[1][3] + v.z * matrix[2][3] + matrix[3][3];
                            wMin = std::min(wMin, w);
                            if (w <= 0)
                                continue;
                            const float sx = (v.x * matrix[0][0] + v.y * matrix[1][0] + v.z * matrix[2][0] + matrix[3][0]) / w - 1728;
                            const float sy = (v.x * matrix[0][1] + v.y * matrix[1][1] + v.z * matrix[2][1] + matrix[3][1]) / w - 1824;
                            x0 = std::min(x0, sx), y0 = std::min(y0, sy), x1 = std::max(x1, sx), y1 = std::max(y1, sy);
                        }
                        std::printf("[sbc:rgb] prim %08x type %u flags %08x TEXimage %08x textured %d lit %d bucket %u: %zu triangles, "
                                    "rgba %08x, screen (%.0f,%.0f)-(%.0f,%.0f), w min %.2f\n",
                                    g_currentPrim, rd32(g_currentPrim), rd32(g_currentPrim + 8), g_textureImage, textured ? 1 : 0,
                                    lit ? 1 : 0, g_bucket, triangles.size() / 3, triangles[0].rgba, x0, y0, x1, y1, wMin);
                    }
                }
            }
            // SBC_TRACE_COLOURS=<kick>:<prim hex>: that primitive's vertex colours in that kick (mean, max per channel; a
            // diagnostic, to set against a GS dump's).
            if (static const char *e = std::getenv("SBC_TRACE_COLOURS"); e)
            {
                unsigned long long at = 0;
                unsigned primWanted = 0;
                if (std::sscanf(e, "%llu:%x", &at, &primWanted) == 2 && g_currentPrim == primWanted && pickKick(at) &&
                    !triangles.empty())
                {
                    double sum[4] = {};
                    uint32_t top[4] = {};
                    for (const Vertex &v : triangles)
                        for (int c = 0; c < 4; ++c)
                        {
                            const uint32_t x = (v.rgba >> (8 * c)) & 0xFFu;
                            sum[c] += x;
                            top[c] = std::max(top[c], x);
                        }
                    const double n = static_cast<double>(triangles.size());
                    std::printf("[sbc:colours] prim %08x textured %d lit %d: %zu vertices, mean %.1f %.1f %.1f %.1f, max %u %u %u %u\n",
                                g_currentPrim, textured ? 1 : 0, lit ? 1 : 0, triangles.size(), sum[0] / n, sum[1] / n, sum[2] / n,
                                sum[3] / n, top[0], top[1], top[2], top[3]);
                }
            }
            // SBC_TRACE_AT=<kick>:<x>:<y>: the meshes of that kick with a triangle in front of the camera over that pixel
            // (640-wide frame), whatever the depth test later keeps: primitive, type, TEXimage and the triangle's w (a diagnostic).
            if (static const char *e = std::getenv("SBC_TRACE_AT"); e)
            {
                unsigned long long at = 0;
                float px = 0, py = 0;
                if (std::sscanf(e, "%llu:%f:%f", &at, &px, &py) == 3 && pickKick(at))
                    for (size_t i = 0; i + 2 < triangles.size(); i += 3)
                    {
                        float s[3][3];
                        bool front = true;
                        for (int k = 0; k < 3; ++k)
                        {
                            const Vertex &v = triangles[i + k];
                            const float w = v.x * matrix[0][3] + v.y * matrix[1][3] + v.z * matrix[2][3] + matrix[3][3];
                            front = front && w > 0;
                            s[k][0] = (v.x * matrix[0][0] + v.y * matrix[1][0] + v.z * matrix[2][0] + matrix[3][0]) / w - 1728;
                            s[k][1] = (v.x * matrix[0][1] + v.y * matrix[1][1] + v.z * matrix[2][1] + matrix[3][1]) / w - 1824;
                            s[k][2] = w;
                        }
                        if (!front)
                            continue;
                        const float d = (s[1][1] - s[2][1]) * (s[0][0] - s[2][0]) + (s[2][0] - s[1][0]) * (s[0][1] - s[2][1]);
                        if (d == 0)
                            continue;
                        const float a = ((s[1][1] - s[2][1]) * (px - s[2][0]) + (s[2][0] - s[1][0]) * (py - s[2][1])) / d;
                        const float b = ((s[2][1] - s[0][1]) * (px - s[2][0]) + (s[0][0] - s[2][0]) * (py - s[2][1])) / d;
                        if (a < 0 || b < 0 || a + b > 1)
                            continue;
                        std::printf("[sbc:at] prim %08x type %u flags %08x TEXimage %08x bucket %u triangle %zu: (%.1f,%.1f w %.2f) "
                                    "(%.1f,%.1f w %.2f) (%.1f,%.1f w %.2f) rgba %08x object (%.2f %.2f %.2f)\n",
                                    g_currentPrim, rd32(g_currentPrim), rd32(g_currentPrim + 8), g_textureImage, g_bucket, i / 3,
                                    s[0][0], s[0][1], s[0][2], s[1][0], s[1][1], s[1][2], s[2][0], s[2][1], s[2][2],
                                    triangles[i].rgba, triangles[i].x, triangles[i].y, triangles[i].z);
                    }
            }
            // SBC_TRACE_CLIP=<kick>:<prim hex>: that primitive's triangles reaching the near plane, before the clip, each
            // vertex's screen x / w, y / w (from 1728 / 1824), z / w and w (a diagnostic).
            if (static const char *e = std::getenv("SBC_TRACE_CLIP"); e)
            {
                unsigned long long at = 0;
                unsigned primWanted = 0;
                if (std::sscanf(e, "%llu:%x", &at, &primWanted) == 2 && g_currentPrim == primWanted && pickKick(at) && spr)
                    for (int r = 0; r < 4; ++r)
                    {
                        const float *o = reinterpret_cast<const float *>(spr + 0x240u + r * 16u);
                        const float *k = reinterpret_cast<const float *>(spr + 0x240u + (32u + r) * 16u);
                        const float *q = reinterpret_cast<const float *>(spr + 0x240u + (48u + r) * 16u);
                        std::printf("[sbc:clip] row %d object %g %g %g %g | clip VU%d %g %g %g %g | screen VU%d %g %g %g %g\n", r, o[0],
                                    o[1], o[2], o[3], 32 + r, k[0], k[1], k[2], k[3], 48 + r, q[0], q[1], q[2], q[3]);
                    }
                if (std::sscanf(e, "%llu:%x", &at, &primWanted) == 2 && g_currentPrim == primWanted && pickKick(at))
                    for (size_t i = 0; i + 2 < triangles.size(); i += 3)
                    {
                        float c[3][4];
                        bool near = false;
                        for (int k = 0; k < 3; ++k)
                        {
                            const Vertex &v = triangles[i + k];
                            for (int j = 0; j < 4; ++j)
                                c[k][j] = v.x * matrix[0][j] + v.y * matrix[1][j] + v.z * matrix[2][j] + matrix[3][j];
                            near = near || c[k][3] <= nearW;
                        }
                        std::printf("[sbc:clip] triangle %zu%s:", i / 3, near ? " near" : "");
                        for (int k = 0; k < 3; ++k)
                            std::printf(" (x %.1f y %.1f z %.1f w %.3f | %.1f %.1f %.0f rgba %08x uv %.4f %.4f)", c[k][0], c[k][1], c[k][2],
                                        c[k][3], c[k][0] / c[k][3] - 1728, c[k][1] / c[k][3] - 1824, c[k][2] / c[k][3],
                                        triangles[i + k].rgba, triangles[i + k].u, triangles[i + k].v);
                        std::printf("\n");
                    }
            }
            // The VU program's own clip volume (L_3888, a polygon clipped plane by plane): CLIP.xyz against w in VU 32-35's
            // space (the clip matrix, after the object's: |x|, |y|, |z| <= w). Its x and y planes are the screen's edges
            // (M_24_01: x 0 to 640, y -1.6 to 449.6, as the GS dump's cut vertices sit), its z planes w 0.2 and far beyond.
            // A triangle with a corner outside goes to the GS as the pieces inside, their new corners' colours taken
            // where the edges cross the planes; the GS then shades each piece across the screen. Drawn whole instead,
            // the colours spread over the whole triangle off the screen's edges (M_24_01's light beam, from w 0.2 to 20:
            // its on-screen part three times as bright). Here: the draw's matrix (x Screen, VU 48-51) x Screen^-1 x Clip,
            // so the cut vertices interpolate in the object's space as the VU's do in clip space. Without the scratchpad
            // (the outline copies, the water sites): the near plane alone, at w SBC_3D_NEAR (0.5).
            // SBC_3D_CLIP_NEAR_ONLY=1: the near plane alone everywhere (a diagnostic, the earlier choice).
            Matrix toClip = {};
            bool clipVolume = false;
            if (spr && !SBC_ENV("SBC_3D_CLIP_NEAR_ONLY"))
            {
                Matrix screen, clip, unscreen, unscreenClip;
                matrixAt(spr, 0x240u + 48u * 16u, screen);
                matrixAt(spr, 0x240u + 32u * 16u, clip);
                if (invert(screen, unscreen))
                {
                    multiply(unscreen, clip, unscreenClip);
                    multiply(matrix, unscreenClip, toClip);
                    clipVolume = true;
                }
            }
            const Rows clipRows(toClip);
            const int planes = clipVolume ? 6 : 1;
            // Frames drawn between the game's (Renderer::interpolating): the screen's edges pushed out by half the screen
            // on each side, so a picture drawn back toward the older frame's camera shows no cut edge (a guard band);
            // the colours along those far cuts are no longer the GS's, the price of the smoother picture.
            const float edge = Renderer::instance().interpolating() ? 2.0f : 1.0f;
            // The vertex's distance inside plane p (negative: outside).
            const auto inside = [&](const Vertex &v, int p) {
                if (!clipVolume)
                    return wOf(v) - nearW;
                const int axis = p >> 1;
                const float c = v.x * toClip[0][axis] + v.y * toClip[1][axis] + v.z * toClip[2][axis] + toClip[3][axis];
                const float w = v.x * toClip[0][3] + v.y * toClip[1][3] + v.z * toClip[2][3] + toClip[3][3];
                const float reach = axis < 2 ? w * edge : w;
                return (p & 1) ? reach - c : reach + c;
            };
            static std::vector<Vertex> pieces; // keeps its room (not used across the calls below)
            pieces.clear();
            size_t kept = 0;
            for (size_t i = 0; i + 2 < triangles.size(); i += 3)
            {
                const Vertex *const tri = &triangles[i];
                uint32_t out = 0, allOut = (1u << planes) - 1u;
                for (int k = 0; k < 3; ++k)
                {
                    uint32_t bits = 0;
                    if (clipVolume) // inside() for the six planes, the corner through the matrix once
                    {
                        const Four c = clipRows(tri[k]);
                        const float side = c[3] * edge;
                        bits = (side + c[0] < 0 ? 1u : 0u) | (side - c[0] < 0 ? 2u : 0u) | (side + c[1] < 0 ? 4u : 0u) |
                               (side - c[1] < 0 ? 8u : 0u) | (c[3] + c[2] < 0 ? 16u : 0u) | (c[3] - c[2] < 0 ? 32u : 0u);
                    }
                    else
                        bits = inside(tri[k], 0) < 0 ? 1u : 0u;
                    out |= bits;
                    allOut &= bits;
                }
                if (!out)
                {
                    if (kept != i)
                        for (size_t k = 0; k < 3; ++k)
                            triangles[kept + k] = tri[k];
                    if (!pose.empty())
                        pose[kept / 3] = pose[i / 3];
                    kept += 3;
                    continue;
                }
                if (allOut) // wholly outside one plane
                    continue;
                // The polygon inside each plane in turn, in the triangle's order (its winding kept).
                Vertex poly[9], next[9];
                int n = 3;
                for (int k = 0; k < 3; ++k)
                    poly[k] = tri[k];
                for (int p = 0; p < planes && n >= 3; ++p)
                {
                    if (!((out >> p) & 1u))
                        continue;
                    float d[9];
                    for (int k = 0; k < n; ++k)
                        d[k] = inside(poly[k], p);
                    int m = 0;
                    for (int k = 0; k < n; ++k)
                    {
                        const int l = (k + 1) % n;
                        const bool inK = d[k] >= 0, inL = d[l] >= 0;
                        if (inK)
                            next[m++] = poly[k];
                        if (inK != inL && m < 9)
                            next[m++] = cut(poly[k], poly[l], d[k] / (d[k] - d[l]));
                    }
                    n = m;
                    for (int k = 0; k < n; ++k)
                        poly[k] = next[k];
                }
                for (int k = 1; k + 1 < n; ++k)
                {
                    pieces.push_back(poly[0]);
                    pieces.push_back(poly[k]);
                    pieces.push_back(poly[k + 1]);
                }
            }
            triangles.resize(kept);
            triangles.insert(triangles.end(), pieces.begin(), pieces.end());
            if (!pose.empty())
            {
                pose.resize(kept / 3);
                pose.insert(pose.end(), pieces.size() / 3, 0u);
            }
            if (triangles.empty())
                return;
            // SBC_3D_PICK=<kick>:<x>:<y>: in the first frame from that kick on, each mesh with a triangle over the screen
            // pixel (x, y) of 640 x 448 (the GS's 1728 + x, 1824 + y), after the near clip and the cull: which primitive
            // draws there, and at what w (a diagnostic).
            if (static const char *pick = std::getenv("SBC_3D_PICK"); pick)
            {
                unsigned long long kick = 0;
                float px = 0, py = 0;
                if (std::sscanf(pick, "%llu:%f:%f", &kick, &px, &py) == 3 && pickKick(kick))
                {
                    const float gx = 1728.0f + px, gy = 1824.0f + py;
                    for (size_t i = 0; i + 2 < triangles.size(); i += 3)
                    {
                        float sx[3], sy[3], sw[3];
                        bool behind = false;
                        for (int c = 0; c < 3; ++c)
                        {
                            const Vertex &v = triangles[i + c];
                            const float w = v.x * matrix[0][3] + v.y * matrix[1][3] + v.z * matrix[2][3] + matrix[3][3];
                            behind = behind || w <= 0;
                            sw[c] = w;
                            sx[c] = (v.x * matrix[0][0] + v.y * matrix[1][0] + v.z * matrix[2][0] + matrix[3][0]) / w;
                            sy[c] = (v.x * matrix[0][1] + v.y * matrix[1][1] + v.z * matrix[2][1] + matrix[3][1]) / w;
                        }
                        if (behind)
                            continue;
                        const auto edge = [&](int a, int b) { return (sx[b] - sx[a]) * (gy - sy[a]) - (sy[b] - sy[a]) * (gx - sx[a]); };
                        const float e0 = edge(0, 1), e1 = edge(1, 2), e2 = edge(2, 0);
                        if (!((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)))
                            continue;
                        const Vertex &v = triangles[i];
                        std::printf("[sbc:pick] w %.2f %.2f %.2f bucket %u fogged %d\n", sw[0], sw[1], sw[2], g_bucket, fogged ? 1 : 0);
                        std::printf("[sbc:pick] prim %08x type %u flags %08x TEXimage %08x textured %d lit %d: %zu triangles, "
                                    "hit (%.0f,%.0f) (%.0f,%.0f) (%.0f,%.0f) rgba %08x uv %.3f %.3f / %.3f %.3f / %.3f %.3f\n",
                                    g_currentPrim, rd32(g_currentPrim), rd32(g_currentPrim + 8), g_textureImage, textured ? 1 : 0,
                                    lit ? 1 : 0, triangles.size() / 3, sx[0] - 1728, sy[0] - 1824, sx[1] - 1728, sy[1] - 1824,
                                    sx[2] - 1728, sy[2] - 1824, v.rgba, triangles[i].u, triangles[i].v, triangles[i + 1].u,
                                    triangles[i + 1].v, triangles[i + 2].u, triangles[i + 2].v);
                        float gz[3];
                        for (int c = 0; c < 3; ++c)
                        {
                            const Vertex &u = triangles[i + c];
                            gz[c] = (u.x * matrix[0][2] + u.y * matrix[1][2] + u.z * matrix[2][2] + matrix[3][2]) / sw[c];
                        }
                        std::printf("[sbc:pick] z/w %.1f %.1f %.1f\n", gz[0], gz[1], gz[2]);
                        if (const float *q = vuQword(109))
                            std::printf("[sbc:pick] VU109 %g %g %g %g\n", q[0], q[1], q[2], q[3]);
                        else
                            std::printf("[sbc:pick] VU109 not sent\n");
                        std::printf("[sbc:pick] object corners (%.3f %.3f %.3f) (%.3f %.3f %.3f) (%.3f %.3f %.3f) rgba %08x %08x %08x\n",
                                    triangles[i].x, triangles[i].y, triangles[i].z, triangles[i + 1].x, triangles[i + 1].y,
                                    triangles[i + 1].z, triangles[i + 2].x, triangles[i + 2].y, triangles[i + 2].z,
                                    triangles[i].rgba, triangles[i + 1].rgba, triangles[i + 2].rgba);
                        break;
                    }
                }
            }
            // SBC_TRACE_BIG=<kick>: the meshes with a triangle over 20,000 pixels on screen (what covers the view).
            if (const char *e = SBC_ENV("SBC_TRACE_BIG"); e && render::frames() == std::strtoull(e, nullptr, 0))
            {
                float biggest = 0;
                for (size_t i = 0; i + 2 < triangles.size(); i += 3)
                {
                    float sx[3], sy[3];
                    for (int k = 0; k < 3; ++k)
                    {
                        const Vertex &v = triangles[i + k];
                        const float w = v.x * matrix[0][3] + v.y * matrix[1][3] + v.z * matrix[2][3] + matrix[3][3];
                        sx[k] = (v.x * matrix[0][0] + v.y * matrix[1][0] + v.z * matrix[2][0] + matrix[3][0]) / w;
                        sy[k] = (v.x * matrix[0][1] + v.y * matrix[1][1] + v.z * matrix[2][1] + matrix[3][1]) / w;
                    }
                    const float area = std::fabs((sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0])) / 2;
                    biggest = area > biggest ? area : biggest;
                }
                if (biggest > 20000)
                    std::printf("[sbc:big] prim %08x flags %08x TEXimage %08x tcc %d vertex rgba %08x biggest %.0f px, %zu triangles\n",
                                g_currentPrim, rd32(g_currentPrim + 8), g_textureImage, t.alpha ? 1 : 0, triangles[0].rgba,
                                biggest, triangles.size() / 3);
            }
            // SBC_TRACE_BOXES=<kick>[-<last kick>]: every mesh's primitive, TEXimage, triangle count and screen box (its
            // triangles in front of the camera, 640x448) with its w range (a diagnostic: which draws a part of the view is
            // made of).
            if (const char *e = SBC_ENV("SBC_TRACE_BOXES"); e && [&] {
                    char *end = nullptr;
                    const unsigned long long from = std::strtoull(e, &end, 0);
                    const unsigned long long to = end && *end == '-' ? std::strtoull(end + 1, nullptr, 0) : from;
                    return render::frames() >= from && render::frames() <= to;
                }())
            {
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, w0 = 1e9f, w1 = -1e9f;
                for (const Vertex &v : triangles)
                {
                    const float w = v.x * matrix[0][3] + v.y * matrix[1][3] + v.z * matrix[2][3] + matrix[3][3];
                    if (w <= 0)
                        continue;
                    const float x = (v.x * matrix[0][0] + v.y * matrix[1][0] + v.z * matrix[2][0] + matrix[3][0]) / w - 1728;
                    const float y = (v.x * matrix[0][1] + v.y * matrix[1][1] + v.z * matrix[2][1] + matrix[3][1]) / w - 1824;
                    x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
                    w0 = std::min(w0, w), w1 = std::max(w1, w);
                }
                std::printf("[sbc:box] kick %llu prim %08x type %u TEXimage %08x TEX0 %016llx %zu triangles x %.0f..%.0f y "
                            "%.0f..%.0f w %.1f..%.1f\n",
                            static_cast<unsigned long long>(render::frames()), g_currentPrim, rd32(g_currentPrim), g_textureImage,
                            g_textureImage ? static_cast<unsigned long long>(rd64(g_textureImage + 0x58u)) : 0ull,
                            triangles.size() / 3, x0, x1, y0, y1, w0, w1);
            }
            // SBC_3D_FALSE_COLOUR=1: every mesh untextured in a colour made from its TEXimage (which texture draws what).
            if (static const bool falseColour = std::getenv("SBC_3D_FALSE_COLOUR") != nullptr; falseColour)
            {
                const uint32_t h = (g_textureImage * 2654435761u) | 0x80000000u;
                for (Vertex &v : triangles)
                    v.rgba = (h & 0x7F7F7F) | 0x80000000u;
                if (static uint32_t printed = 0; SBC_ENV("SBC_TRACE_BIG") && printed++ < 400)
                    std::printf("[sbc:colour] TEXimage %08x -> %06x\n", g_textureImage, (h & 0x7F7F7F) * 2);
            }
            Mesh mesh;
            mesh.bucket = g_bucket;
            mesh.prim = g_currentPrim;
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    mesh.matrix[4 * i + j] = matrix[i][j];
            static const bool falseColourMode = std::getenv("SBC_3D_FALSE_COLOUR") != nullptr;
            mesh.texture = falseColourMode || !textured ? nullptr : t.texture;
            Material &m = mesh.material;
            m.textured = mesh.texture != nullptr;
            // PRIM without TME: the GS draws the vertex colour as it is (0x80 is 128 of 255, not the modulation's 1.0).
            // SBC_3D_UNTEXTURED_DOUBLED=1: as a modulation, twice as bright (a diagnostic, the earlier choice).
            static const bool doubled = std::getenv("SBC_3D_UNTEXTURED_DOUBLED") != nullptr;
            m.directColour = !textured && !falseColourMode && !doubled;
            // The GS state the material's driver left: ALPHA (0x44 (Cs - Cd) As + Cd; 0x48 Cs As + Cd, the glows; 0x42
            // Cd - Cs As, the shadows), ZBUF's ZMSK (no depth written), FOGCOL. Texels with no alpha are not drawn (the
            // GS's alpha test: cut-outs).
            const uint64_t alphaRegister = gsRegister(spr, 0x42), zbuf = gsRegister(spr, 0x4e);
            // FRAME's FBMSK: a draw that leaves the colour channels alone writes a mask for a later full-screen pass
            // (0xffff00ff: green only, the shadow masks), not a picture.
            static const bool noFrameMask = std::getenv("SBC_3D_NO_FRAME_MASK") != nullptr; // a diagnostic
            static const bool showMasked = std::getenv("SBC_3D_SHOW_MASKED") != nullptr; // a diagnostic: in red
            // A shadow slab (0x2379d0, for a geometry primitive with flags 0x10000000 while the IMD state's byte +0x724
            // is set: the Trotmobile's and the characters' soft shadows, a few nested closed meshes under them): the
            // primitive's faces toward the camera, alpha only, with Z ALWAYS (alpha 0) then the draw's own Z test
            // with FBA 1 (bit 7 set where they are in front of the scene); the faces away (VU 109.y -1), FBA 0 (bit 7
            // cleared where they are in front too); then the faces toward the camera again in the primitive's own
            // state, through the unlit program ((flags | 8) & 0x3f: VU56 x w + VU57, the (8, 8, 8) of the soft
            // shadows) with the destination alpha test: what lies inside the mesh. Here the stencil counts the faces
            // that pass the depth test, toward up, away down, and the colour pass draws where the count is not 0.
            bool slabColour = false;
            if (g_slab)
            {
                std::vector<Vertex> toward, away;
                for (size_t i = 0; i + 2 < triangles.size(); i += 3)
                {
                    std::vector<Vertex> &side = facing(matrix, &triangles[i]) > 0 ? toward : away;
                    side.insert(side.end(), triangles.begin() + static_cast<std::ptrdiff_t>(i),
                                triangles.begin() + static_cast<std::ptrdiff_t>(i) + 3);
                }
                for (int pass = 0; pass < 2; ++pass)
                {
                    const std::vector<Vertex> &faces = pass == 0 ? toward : away;
                    if (faces.empty())
                        continue;
                    Mesh count;
                    count.bucket = mesh.bucket;
                    count.prim = mesh.prim;
                    std::memcpy(count.matrix, mesh.matrix, sizeof count.matrix);
                    Material &c = count.material;
                    c.textured = false;
                    c.directColour = true;
                    c.blend = Material::Blend::Opaque;
                    c.alphaTest = false;
                    c.depthTest = true;
                    c.depthWrite = false;
                    c.colourMask = 0;
                    c.stencilOp = pass == 0 ? Material::StencilOp::IncrementWrap : Material::StencilOp::DecrementWrap;
                    c.stencilClear = g_slabFresh;
                    g_slabFresh = false;
                    g_triangles += faces.size() / 3;
                    count.vertices.take(faces);
                    g_meshes.push_back(std::move(count));
                }
                triangles = std::move(toward);
                slabColour = true;
                if (triangles.empty())
                    return;
            }
            static const bool noShadowVolumes = SBC_ENV("SBC_3D_NO_SHADOW_VOLUMES") != nullptr; // a diagnostic
            if (!noFrameMask && !showMasked && !noShadowVolumes && spr && (gsRegister(spr, 0x4c) >> 32) == 0xffff00ffu)
            {
                // The shadow volumes (0x11c8a0, its loop's 0x229210 per caster: the map's sheds, fences, rocks). The
                // game inverts the Z buffer first (0x264c50: Z drawn as a PSMCT32 frame, 0xff - Cd per byte, so Z
                // becomes 0xffffff - Z) and draws the volumes through a screen matrix whose z is inverted alike (VU 48-51's
                // z column 0xffffff w - the scene's), so their GEQUAL passes where a face lies behind the scene: a z-fail
                // count. The frame's green counts, from 0x7f: the faces toward the camera down (ALPHA 0x62, drawn first),
                // those away up (0x68), Cs (0, 1, 0); a pixel inside a volume ends at 0x80 (bit 7, which two PSMCT16S
                // copies move into the alpha for the darkening's destination alpha test). Here the target's stencil
                // counts on the depth test's failure, through the matrix with the scene's depth back, the face's side its
                // winding on the screen (facing(): right with a corner behind the camera too); the darkening draws
                // where the count is not 0 (the PS2's bit 7 is a count of 1 to 128). The first volume after a darkening
                // empties the count again (the game's 0x265290 green fill to 0x7f).
                std::vector<Vertex> toward, away;
                // SBC_TRACE_SHADOW=<kick>: each volume of that kick, its screen extent and depth (a diagnostic).
                if (const char *e = SBC_ENV("SBC_TRACE_SHADOW"); e && firstKickFrom(std::strtoull(e, nullptr, 0)))
                {
                    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, z0 = 1e30f, z1 = -1e30f;
                    size_t behind = 0;
                    for (const Vertex &v : triangles)
                    {
                        float c[4];
                        for (int j = 0; j < 4; ++j)
                            c[j] = v.x * matrix[0][j] + v.y * matrix[1][j] + v.z * matrix[2][j] + matrix[3][j];
                        if (c[3] <= 0)
                        {
                            ++behind;
                            continue;
                        }
                        x0 = std::min(x0, c[0] / c[3] - 1728), x1 = std::max(x1, c[0] / c[3] - 1728);
                        y0 = std::min(y0, c[1] / c[3] - 1824), y1 = std::max(y1, c[1] / c[3] - 1824);
                        z0 = std::min(z0, c[2] / c[3]), z1 = std::max(z1, c[2] / c[3]);
                    }
                    std::printf("[sbc:shadow] volume prim %08x type %u flags %08x bucket %u: %zu triangles, x %.0f..%.0f y %.0f..%.0f "
                                "z %.0f..%.0f, %zu corners behind\n",
                                g_currentPrim, rd32(g_currentPrim), rd32(g_currentPrim + 8), mesh.bucket, triangles.size() / 3, x0,
                                x1, y0, y1, z0, z1, behind);
                }
                for (size_t i = 0; i + 2 < triangles.size(); i += 3)
                {
                    std::vector<Vertex> &side = facing(matrix, &triangles[i]) > 0 ? toward : away;
                    side.insert(side.end(), triangles.begin() + static_cast<std::ptrdiff_t>(i),
                                triangles.begin() + static_cast<std::ptrdiff_t>(i) + 3);
                }
                if (const char *e = SBC_ENV("SBC_TRACE_SHADOW"); e && firstKickFrom(std::strtoull(e, nullptr, 0)))
                    std::printf("[sbc:shadow]   %zu toward, %zu away\n", toward.size() / 3, away.size() / 3);
                for (int pass = 0; pass < 2; ++pass)
                {
                    std::vector<Vertex> &faces = pass == 0 ? toward : away;
                    if (faces.empty())
                        continue;
                    Mesh volume;
                    volume.bucket = mesh.bucket;
                    volume.prim = mesh.prim;
                    // The volumes' depth is the inverted buffer's (0x264c50 before them: the Z buffer drawn as a
                    // PSMCT32 frame, Cs 0xff - Cd per byte, FBMSK the top byte: Z becomes 0xffffff - Z): back to the
                    // scene's, z / w = 0xffffff - Z.
                    std::memcpy(volume.matrix, matrix, sizeof volume.matrix);
                    sceneDepth(volume.matrix);
                    Material &s = volume.material;
                    s.textured = false;
                    s.directColour = true;
                    s.blend = Material::Blend::Opaque;
                    s.alphaTest = false;
                    s.depthTest = true;
                    s.depthWrite = false;
                    s.colourMask = 0;
                    // GEQUAL against the inverted depth passes where the face lies behind the scene: a z-fail count,
                    // the faces away from the camera up (ALPHA 0x68), those toward it down (0x62).
                    s.stencilOp = pass == 0 ? Material::StencilOp::DecrementWrap : Material::StencilOp::IncrementWrap;
                    s.stencilDepthFail = true;
                    s.stencilClear = g_stencilFresh;
                    g_stencilFresh = false;
                    // SBC_3D_SHADOW_DIAG=3: the volumes' faces where they pass the depth test, toward the camera red,
                    // away blue (a diagnostic).
                    if (const char *diag = SBC_ENV("SBC_3D_SHADOW_DIAG"); diag && diag[0] == '3')
                    {
                        s.colourMask = 0xFu;
                        s.blend = Material::Blend::Additive;
                        s.depthTest = diag[1] != 'a'; // 3a: all of them, the depth test off
                        for (Vertex &v : faces)
                            v.rgba = pass == 0 ? 0x80000030u : 0x80300000u;
                    }
                    g_triangles += faces.size() / 3;
                    volume.vertices.take(faces);
                    g_meshes.push_back(std::move(volume));
                }
                return;
            }
            // An off-screen target: FRAME narrower than the screen (FBW 1 to 4: up to 256 pixels) with the colour written
            // and the alpha kept (FBMSK 0xff000000). The garage's frame preview (the frame list's box, 0x2dfd40): the part's
            // model drawn into 0x2300 (FBP 0x118, FBW 2, XYOFFSET 1984 / 1984, SCISSOR 128 x 128), copied to 0x35c0 by way
            // of the frame's alpha (PSMT8 to PSMT8H and back: a byte copy) and drawn as texture 31 (PSMCT32, DECAL, no
            // texture alpha). Natively the meshes go into an image of the renderer's, which that sprite samples
            // (draw2d). SBC_3D_NO_OFFSCREEN=1: left out, as masked draws are (the white box before).
            const uint8_t *target = spr ? spr : g_outlineTarget;
            const uint64_t frameRegister = target ? gsRegister(target, 0x4c) : 0;
            const uint32_t frameBufferWidth = static_cast<uint32_t>(frameRegister >> 16) & 0x3Fu;
            static const bool noOffscreen = SBC_ENV("SBC_3D_NO_OFFSCREEN") != nullptr;
            if (!noOffscreen && target && (frameRegister >> 32) == 0xFF000000u && frameBufferWidth >= 1 && frameBufferWidth <= 4)
            {
                const uint64_t offset = gsRegister(target, 0x18), scissor = gsRegister(target, 0x40);
                uint32_t width = static_cast<uint32_t>((scissor >> 16) & 0x7FFu) + 1u;
                uint32_t height = static_cast<uint32_t>((scissor >> 48) & 0x7FFu) + 1u;
                if (width > frameBufferWidth * 64u || height > 1024u)
                    width = height = frameBufferWidth * 64u;
                mesh.offscreen = true;
                mesh.offscreenX = static_cast<float>(offset & 0xFFFFu) / 16.0f;
                mesh.offscreenY = static_cast<float>((offset >> 32) & 0xFFFFu) / 16.0f;
                mesh.offscreenWidth = static_cast<float>(width);
                mesh.offscreenHeight = static_cast<float>(height);
                mesh.offscreenWide = wide::on();
                m.target = kOffscreenImage;
                m.targetWidth = static_cast<uint16_t>(width);
                m.targetHeight = static_cast<uint16_t>(height);
                m.colourMask = 7u;
                if (static int told = 0; trace() && told++ < 4)
                    std::printf("[sbc:3d] off-screen draw: FRAME %016llx, XYOFFSET %g, %g, %u x %u\n",
                                static_cast<unsigned long long>(frameRegister), mesh.offscreenX, mesh.offscreenY, width, height);
            }
            else if (!noFrameMask && spr && (frameRegister >> 32) != 0)
            {
                if (!showMasked)
                    return;
                for (Vertex &v : triangles)
                    v.rgba = 0x800000FFu;
                mesh.texture = nullptr;
                m.textured = false;
            }
            m.blend = Material::Blend::Alpha;
            m.alphaTest = true;
            m.alphaFunc = Material::AlphaFunc::Greater;
            m.alphaRef = 0;
            m.depthTest = true;
            m.depthWrite = true;
            static const bool noGsState = std::getenv("SBC_3D_NO_GS_STATE") != nullptr; // a diagnostic
            // TEST_1 (ATE, ATST, AREF, AFAIL): the characters' and the world's draws test alpha >= 0x40 and, failing,
            // still write the colour but not the depth (AFAIL RGB_ONLY): a hair card's faint tips blend over what is
            // behind them without hiding the cards drawn after. Here the failing texels are a second draw of the mesh
            // with the opposite test and no depth write. SBC_3D_ALPHA_ANY=1: alpha > 0 with depth (the earlier choice).
            static const bool alphaAny = std::getenv("SBC_3D_ALPHA_ANY") != nullptr; // a diagnostic
            bool failPass = false;
            uint8_t failMask = 0xFu;
            if (!noGsState && spr && !alphaAny)
            {
                const uint64_t test = gsRegister(spr, 0x47);
                if (test & 1u)
                {
                    using F = Material::AlphaFunc;
                    static const F funcs[8] = {F::Never, F::Always, F::Less, F::LessEqual, F::Equal, F::GreaterEqual, F::Greater,
                                               F::NotEqual};
                    m.alphaFunc = funcs[(test >> 1) & 7u];
                    m.alphaRef = static_cast<uint8_t>((test >> 4) & 0xFFu);
                    const uint32_t afail = static_cast<uint32_t>(test >> 12) & 3u;
                    failPass = afail == 1u || afail == 3u; // FB_ONLY, RGB_ONLY (ZB_ONLY writes no colour: not drawn)
                    failMask = afail == 3u ? 0x7u : 0xFu;
                }
                else
                    m.alphaTest = false;
            }
            if (!noGsState && spr)
            {
                m.depthWrite = ((zbuf >> 32) & 1u) == 0;
                if ((alphaRegister & 0xFFu) == 0x48u)
                    m.blend = Material::Blend::Additive;
                else if ((alphaRegister & 0xFFu) == 0x42u && !SBC_ENV("SBC_3D_SHADOW_DARKEN"))
                {
                    // Cd - Cs As (the blob and cliff shadows): the GS's own blend, A 0, B Cs, C As, D Cd, per channel (a
                    // colour subtracted: Neuhafen's blobs go dark purple).
                    m.gsBlend = true;
                    m.blendA = 2;
                    m.blendB = 0;
                    m.blendC = 0;
                    m.blendD = 1;
                }
                else if ((alphaRegister & 0xFFu) == 0x42u)
                {
                    // SBC_3D_SHADOW_DARKEN=1 (a diagnostic, the earlier choice): a darkening, Cd (1 - As lum(Cs)).
                    for (Vertex &v : triangles)
                    {
                        const float r = static_cast<float>(v.rgba & 0xFFu), g = static_cast<float>((v.rgba >> 8) & 0xFFu),
                                    b = static_cast<float>((v.rgba >> 16) & 0xFFu), a = static_cast<float>(v.rgba >> 24);
                        const float darken = a * ((r + g + b) / (3.0f * 128.0f));
                        v.rgba = static_cast<uint32_t>(darken > 255.0f ? 255.0f : darken) << 24;
                    }
                }
            }
            if (fog)
            {
                m.fog = true;
                m.fogColour = static_cast<uint32_t>(gsRegister(spr, 0x3d)) & 0xFFFFFFu;
            }
            if (static const char *e = std::getenv("SBC_TRACE_BLEND"); e && firstKickFrom(std::strtoull(e, nullptr, 0)))
                std::printf("[sbc:blend] %08x flags %08x FRAME %016llx TEST %llx ALPHA %02x ZMSK %d fog %d textured %d "
                            "TEXimage %08x colour %08x, %zu triangles\n",
                            g_currentPrim, rd32(g_currentPrim + 8), static_cast<unsigned long long>(gsRegister(spr, 0x4c)),
                            static_cast<unsigned long long>(gsRegister(spr, 0x47)),
                            static_cast<unsigned>(alphaRegister & 0xFFu), static_cast<int>((zbuf >> 32) & 1u),
                            fog ? 1 : 0, m.textured ? 1 : 0, g_textureImage, triangles.empty() ? 0u : triangles[0].rgba,
                            triangles.size() / 3);
            if (static const char *e = std::getenv("SBC_TRACE_BLEND"); e && firstKickFrom(std::strtoull(e, nullptr, 0)))
                std::printf("[sbc:blend]   %08x TEX0_1 %016llx TEX1_1 %016llx CLAMP_1 %016llx PRMODE %llx\n", g_currentPrim,
                            static_cast<unsigned long long>(gsRegister(spr, 0x06)),
                            static_cast<unsigned long long>(gsRegister(spr, 0x14)),
                            static_cast<unsigned long long>(gsRegister(spr, 0x08)),
                            static_cast<unsigned long long>(gsRegister(spr, 0x1b)));
            m.tex0 = t.texture ? t.texture->key : 0;
            m.textureAlpha = t.alpha;
            m.stencilNotZero = slabColour;
            // The failing texels' draw, only when some can fail: a texel or a vertex alpha under AREF.
            if (failPass && m.alphaTest && m.alphaFunc != Material::AlphaFunc::Always)
            {
                static std::map<const Texture *, uint8_t> lowest; // a texture's lowest alpha
                uint8_t low = 0x80u;
                if (m.textured && t.texture && t.alpha)
                {
                    auto it = lowest.find(t.texture.get());
                    if (it == lowest.end())
                    {
                        uint8_t a = 0xFFu;
                        for (uint32_t c : t.texture->rgba)
                            a = std::min<uint8_t>(a, static_cast<uint8_t>(c >> 24));
                        if (lowest.size() > 4096)
                            lowest.clear();
                        it = lowest.emplace(t.texture.get(), a).first;
                    }
                    low = it->second;
                }
                for (const Vertex &v : triangles)
                    low = std::min<uint8_t>(low, static_cast<uint8_t>(v.rgba >> 24));
                if (low < m.alphaRef || m.alphaFunc == Material::AlphaFunc::Never)
                {
                    using F = Material::AlphaFunc;
                    Mesh failing = mesh;
                    Material &f = failing.material;
                    switch (m.alphaFunc)
                    {
                    case F::Never: f.alphaFunc = F::Always; break;
                    case F::Less: f.alphaFunc = F::GreaterEqual; break;
                    case F::LessEqual: f.alphaFunc = F::Greater; break;
                    case F::Equal: f.alphaFunc = F::NotEqual; break;
                    case F::GreaterEqual: f.alphaFunc = F::Less; break;
                    case F::Greater: f.alphaFunc = F::LessEqual; break;
                    case F::NotEqual: f.alphaFunc = F::Equal; break;
                    default: break;
                    }
                    f.depthWrite = false;
                    f.colourMask = failMask;
                    mesh.vertices.take(triangles);
                    failing.vertices = mesh.vertices;
                    g_triangles += triangles.size() / 3;
                    g_meshes.push_back(std::move(mesh));
                    g_meshes.push_back(std::move(failing)); // after the passing texels: the faint tips over them
                    g_triangles += g_meshes.back().vertices.size() / 3;
                    return;
                }
            }
            g_triangles += triangles.size() / 3;
            mesh.vertices.take(triangles);
            g_meshes.push_back(std::move(mesh));
        }

        // Which flags (+8) light a rigid primitive: none. Flags 0x60000000 are the toon outline passes (0x2366b0,
        // 0x236aa0: the primitive again at XYOFFSET +- the width, in the colour at +0xc), not lighting; the world's
        // geometry is drawn with its texture (and prelit colour) as it is. SBC_3D_LIGHT_MASK=<flags> lights some.
        uint32_t lightMask()
        {
            static const uint32_t mask = [] {
                const char *e = std::getenv("SBC_3D_LIGHT_MASK");
                return e ? static_cast<uint32_t>(std::strtoul(e, nullptr, 0)) : 0u;
            }();
            return mask;
        }
        // A primitive's batches sorted by their PRIM's TME (1) and FGE (2): each kind its own draw.
        uint32_t kindOf(uint32_t gsPrim) { return ((gsPrim & 0x10u) ? 1u : 0u) | ((gsPrim & 0x20u) ? 2u : 0u); }
        // The toon outline (flags +8 & 0x60000000, the DMA tag's byte +8 zero: 0x2366b0 / 0x236aa0 / 0x237140): before the
        // primitive, its geometry again without texture in a flat colour (the tag's bytes +0xc..+0xe, times light 0's
        // colour, VU 72, when +0xa is 1) four times, XYOFFSET moved by +-(width, width) (the tag's byte +9, 0 meaning
        // 0x20, times the IMD state's +0x734, in 1/16 pixels; the state's +0x725 turns them on).
        struct Outline
        {
            bool on = false;
            float pixels = 0;
            uint32_t rgba = 0;
        };
        Outline outlineOf(uint32_t prim, uint32_t tag, const uint8_t *spr)
        {
            Outline o;
            static const bool none = std::getenv("SBC_3D_NO_OUTLINES") != nullptr; // a diagnostic
            if (none || !g_gp || !spr || !(rd32(prim + 8) & 0x60000000u) || (rd32(tag + 8) & 0xFFu))
                return o;
            const uint32_t state = rd32(g_gp - 0x7d5cu);
            uint8_t enabled;
            float scale;
            if ((state & 0xF0000000u) == 0x70000000u)
            {
                enabled = spr[(state + 0x725u) & 0x3FFFu];
                std::memcpy(&scale, spr + ((state + 0x734u) & 0x3FFCu), 4);
            }
            else
            {
                enabled = g_ram[(state + 0x725u) & 0x1FFFFFFu];
                std::memcpy(&scale, g_ram + ((state + 0x734u) & 0x1FFFFFCu), 4);
            }
            uint32_t width = (rd32(tag + 8) >> 8) & 0xFFu;
            width = width ? width : 0x20u;
            const int32_t units = static_cast<int32_t>(static_cast<float>(width) * scale);
            if (!enabled || units <= 0)
                return o;
            o.on = true;
            o.pixels = static_cast<float>(units) / 16.0f;
            float colour[3] = {static_cast<float>((rd32(tag + 0xc)) & 0xFFu), static_cast<float>((rd32(tag + 0xc) >> 8) & 0xFFu),
                               static_cast<float>((rd32(tag + 0xc) >> 16) & 0xFFu)};
            if (((rd32(tag + 8) >> 16) & 0xFFu) == 1u)
            {
                float light[4];
                std::memcpy(light, spr + 0x240u + 72u * 16u, 16);
                for (int c = 0; c < 3; ++c)
                    colour[c] *= light[c];
            }
            // An untextured colour: the GS's display byte as it is (keep() draws untextured colours directly; halved
            // under SBC_3D_UNTEXTURED_DOUBLED, which doubles them).
            static const bool doubled = std::getenv("SBC_3D_UNTEXTURED_DOUBLED") != nullptr;
            o.rgba = 0x80000000u;
            for (int c = 0; c < 3; ++c)
            {
                const float v = doubled ? colour[c] / 2.0f : colour[c];
                o.rgba |= static_cast<uint32_t>(v < 0 ? 0 : v > 255 ? 255 : v) << (8 * c);
            }
            if (static int traced = 0; trace() && traced++ < 4)
                std::printf("[sbc:3d] outline %08x: %.2f px, colour %08x\n", prim, o.pixels, o.rgba);
            return o;
        }

        // A triangle's facing on screen: the determinant of its corners' (x, y, w) after the matrix, which is the screen
        // area (positive for the front faces) times the three w. Unlike the area of the divided corners its sign holds
        // when corners lie behind the camera (w < 0): the camera's side of the triangle's plane, as the VU's test.
        // The determinant of the corners' x, y, w.
        float facing(const Rows &matrix, const Vertex *v)
        {
            const Four a = matrix(v[0]), b = matrix(v[1]), c = matrix(v[2]);
            return a[0] * (b[1] * c[3] - b[3] * c[1]) - a[1] * (b[0] * c[3] - b[3] * c[0]) + a[3] * (b[0] * c[1] - b[1] * c[0]);
        }
        float facing(const Matrix matrix, const Vertex *v)
        {
            return facing(Rows(matrix), v);
        }

        void keepAll(const Matrix matrix, const MaterialTexture &t, std::vector<Vertex> (&lists)[4], const uint8_t *spr,
                     const Outline &outline = Outline{}, bool lit = false)
        {
            // A posed draw: each triangle numbered by its list and place (the same triangle in every frame's draw).
            std::vector<uint32_t> pose[4];
            if (g_posed)
                for (uint32_t k = 0; k < 4; ++k)
                {
                    pose[k].resize(lists[k].size() / 3);
                    for (size_t i = 0; i < pose[k].size(); ++i)
                        pose[k][i] = (k << 28) | static_cast<uint32_t>(i + 1);
                }
            if (outline.on)
            {
                // The back faces only (the VU program flips its culling for the outline, VU 109.y = -1): an inverted hull.
                static const float side = std::getenv("SBC_3D_OUTLINE_FRONT") ? -1.0f : 1.0f; // a diagnostic
                std::vector<Vertex> all;
                std::vector<uint32_t> allPose;
                for (uint32_t k = 0; k < 4; ++k)
                {
                    const auto &list = lists[k];
                    for (size_t i = 0; i + 2 < list.size(); i += 3)
                    {
                        if (facing(matrix, &list[i]) * side > 0)
                            continue;
                        all.insert(all.end(), list.begin() + static_cast<std::ptrdiff_t>(i),
                                   list.begin() + static_cast<std::ptrdiff_t>(i + 3));
                        if (g_posed)
                            allPose.push_back(pose[k][i / 3]);
                    }
                }
                for (Vertex &v : all)
                {
                    v.rgba = outline.rgba;
                    v.fog = 1.0f;
                }
                static const float signs[4][2] = {{-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
                float camera[16];
                std::memcpy(camera, g_parts.camera, sizeof camera);
                for (int s = 0; s < 4; ++s)
                {
                    const auto &sign = signs[s];
                    Matrix shifted;
                    std::memcpy(shifted, matrix, sizeof shifted);
                    for (int i = 0; i < 4; ++i)
                    {
                        shifted[i][0] += sign[0] * outline.pixels * matrix[i][3];
                        shifted[i][1] += sign[1] * outline.pixels * matrix[i][3];
                        // The same shift after the screen's matrix: the camera part of the shifted one.
                        g_parts.camera[4 * i + 0] = camera[4 * i + 0] + sign[0] * outline.pixels * camera[4 * i + 3];
                        g_parts.camera[4 * i + 1] = camera[4 * i + 1] + sign[1] * outline.pixels * camera[4 * i + 3];
                    }
                    std::vector<Vertex> copy = all;
                    std::vector<uint32_t> copyPose = allPose;
                    g_parts.tag = 16u + static_cast<uint32_t>(s);
                    g_keepPose = g_posed ? &copyPose : nullptr;
                    g_outlineTarget = spr;
                    keep(shifted, t, std::move(copy), false, nullptr, false);
                    g_outlineTarget = nullptr;
                }
                std::memcpy(g_parts.camera, camera, sizeof camera);
            }
            // The IMD programs cull back faces (rigid L_2250, skinned L_1bf8): a triangle whose normal, times its strip
            // winding and VU 109.y (1.0 from every driver; -1 for the outline pass), points away from the camera (VU 117)
            // gets the GS's ADC bit and is not drawn. Here the triangles keep one winding (strip()), so the back faces
            // are the ones facing() does not find positive, those reaching behind the camera too: the camera inside a
            // closed box (M_19_03's platform at (120, 0, -30)) sees only back faces, and none is drawn. A two-sided
            // board's dark underside, coplanar with its top, would otherwise cover it. SBC_3D_NO_CULL=1 draws both sides
            // (a diagnostic, the earlier choice).
            static const bool noCull = std::getenv("SBC_3D_NO_CULL") != nullptr;
            // SBC_3D_NO_CULL_PRIMS=<prim>,..: those primitives' both sides (a diagnostic).
            const bool primBothSides = [] {
                static const char *e = std::getenv("SBC_3D_NO_CULL_PRIMS");
                if (!e)
                    return false;
                char hex[16];
                std::snprintf(hex, sizeof hex, "%08x", g_currentPrim);
                return std::strstr(e, hex) != nullptr;
            }();
            // A shadow slab (keep()): nothing while the IMD state's +0x724 is 0 (0x2379d0 returns), else both sides.
            static const bool noSlabs = SBC_ENV("SBC_3D_NO_SHADOW_SLABS") != nullptr; // a diagnostic: drawn as meshes
            const bool slab = !noSlabs && (rd32(g_currentPrim + 8) & 0x10000000u) != 0;
            if (slab)
            {
                const uint32_t state = g_gp ? rd32(g_gp - 0x7d5cu) : 0;
                const uint8_t *on = state ? bytesAt(state + 0x724u, 1) : nullptr;
                if (!on || !on[0])
                    return;
            }
            // The shadow volumes (FRAME FBMSK 0xffff00ff, keep()): both sides, one counting up, the other down.
            const bool volume = slab || (spr && (gsRegister(spr, 0x4c) >> 32) == 0xffff00ffu);
            for (uint32_t k = 0; k < 4 && !noCull && !primBothSides && !volume; ++k)
            {
                std::vector<Vertex> &list = lists[k];
                const Rows rows(matrix);
                size_t kept = 0;
                for (size_t i = 0; i + 2 < list.size(); i += 3)
                {
                    if (facing(rows, &list[i]) <= 0)
                        continue;
                    if (kept != i)
                        for (int c = 0; c < 3; ++c)
                            list[kept + c] = list[i + c];
                    if (g_posed)
                        pose[k][kept / 3] = pose[k][i / 3];
                    kept += 3;
                }
                list.resize(kept);
                if (g_posed)
                    pose[k].resize(kept / 3);
            }
            g_slab = slab;
            g_slabFresh = true;
            for (uint32_t k = 0; k < 4; ++k)
                if (!lists[k].empty())
                {
                    g_parts.tag = k;
                    g_keepPose = g_posed ? &pose[k] : nullptr;
                    keep(matrix, t, std::move(lists[k]), (k & 1u) != 0, spr, (k & 2u) != 0, lit);
                }
            if (slab)
                g_stencilFresh = true; // the next shadow volume empties the count the slab left
            g_slab = false;
        }
        // Untextured batches (PRIM without TME): the material's colour, drawn with the GS state like the rest (the blob
        // shadows; the far sea's dark sheets, which the fog turns to the horizon's colour).
        bool skipUntextured(uint32_t gsPrim)
        {
            static const bool none = std::getenv("SBC_3D_NO_UNTEXTURED") != nullptr; // a diagnostic
            return none && !(gsPrim & 0x10u);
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
            g_currentPrim = prim;
            g_gp = ctx->r[28].uw[0];
            g_bucket = rd32(g_gp - 0x7e80u);
            ++g_primitives;
            const uint8_t *spr = bozo::port::scratchpad(rt);
            g_spr = spr;
            Matrix object, screen, toScreen;
            matrixAt(spr, 0x240u, object);
            matrixAt(spr, 0x240u + 48u * 16u, screen);
            multiply(object, screen, toScreen);
            ObjectScope scope(prim, object, screen);
            const bool isVolume = (gsRegister(spr, 0x4c) >> 32) == 0xffff00ffu;
            // SBC_TRACE_CALLS=<kick>: each call with its primitive, object translation and callers (a diagnostic).
            if (const char *e = SBC_ENV("SBC_TRACE_CALLS"); e && render::frames() == std::strtoull(e, nullptr, 0))
            {
                std::printf("[sbc:call] prim %08x type %u ra %08x object t %.2f %.2f %.2f, stack", prim, rd32(prim),
                            ctx->r[31].uw[0], object[3][0], object[3][1], object[3][2]);
                // Return addresses on the stack (a word after a jal or jalr): the callers, roughly.
                const uint32_t sp = ctx->r[29].uw[0];
                for (uint32_t a = sp, n = 0; a < sp + 0x600u && n < 8; a += 4)
                {
                    const uint32_t v = rd32(a);
                    if (v < 0x100008u || v >= 0x3c0000u || (v & 3u))
                        continue;
                    const uint32_t call = rd32(v - 8u);
                    if ((call >> 26) == 3u || ((call >> 26) == 0u && (call & 0x3Fu) == 9u))
                        std::printf(" %08x", v), ++n;
                }
                std::printf("\n");
            }
            if (const char *e = SBC_ENV("SBC_TRACE_SHADOW"); e && isVolume && firstKickFrom(std::strtoull(e, nullptr, 0)))
                std::printf("[sbc:shadow] volume prim %08x object rows %.2f %.2f %.2f / %.2f %.2f %.2f / %.2f %.2f %.2f t %.2f %.2f "
                            "%.2f, VU122 %g %g %g\n",
                            prim, object[0][0], object[0][1], object[0][2], object[1][0], object[1][1], object[1][2], object[2][0],
                            object[2][1], object[2][2], object[3][0], object[3][1], object[3][2],
                            reinterpret_cast<const float *>(spr + 0x240u + 122u * 16u)[0],
                            reinterpret_cast<const float *>(spr + 0x240u + 122u * 16u)[1],
                            reinterpret_cast<const float *>(spr + 0x240u + 122u * 16u)[2]);
            if (const char *e = SBC_ENV("SBC_TRACE_DARK"); e && render::frames() == std::strtoull(e, nullptr, 0))
                if (const MaterialTexture d = materialTexture(); d.texture)
                {
                    uint64_t sum = 0, alpha = 0;
                    for (uint32_t c : d.texture->rgba)
                    {
                        sum += (c & 0xFF) + ((c >> 8) & 0xFF) + ((c >> 16) & 0xFF);
                        alpha += c >> 24;
                    }
                    const uint64_t n = d.texture->rgba.empty() ? 1 : d.texture->rgba.size();
                    const uint64_t mean = sum / (3 * n);
                    if (mean < 24)
                    {
                        uint64_t tex0;
                        std::memcpy(&tex0, g_ram + ((g_textureImage + 0x20u) & 0x1FFFFFFu), 8);
                        std::printf("[sbc:dark] %08x flags %08x TEXimage %08x %ux%u mean %llu alpha %llu TCC %d PSM %02x "
                                    "CPSM %02x\n",
                                    prim, rd32(prim + 8), g_textureImage, d.texture->width, d.texture->height,
                                    static_cast<unsigned long long>(mean), static_cast<unsigned long long>(alpha / n),
                                    d.alpha ? 1 : 0, static_cast<int>((tex0 >> 20) & 0x3F),
                                    static_cast<int>((tex0 >> 51) & 0xF));
                    }
                }
            if (const char *e = SBC_ENV("SBC_TRACE_OBJECTS"); e && render::frames() == std::strtoull(e, nullptr, 0))
                if (static bool once = false; !once)
                {
                    // The camera: the world point the screen matrix sends to x = y = w = 0 (columns 0, 1, 3).
                    once = true;
                    const int col[3] = {0, 1, 3};
                    float a[3][4];
                    for (int r = 0; r < 3; ++r)
                    {
                        for (int i = 0; i < 3; ++i)
                            a[r][i] = screen[i][col[r]];
                        a[r][3] = -screen[3][col[r]];
                    }
                    const auto det3 = [](float m[3][3]) {
                        return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                               m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                               m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
                    };
                    float m[3][3], c[3];
                    for (int r = 0; r < 3; ++r)
                        for (int i = 0; i < 3; ++i)
                            m[r][i] = a[r][i];
                    const float d = det3(m);
                    for (int k = 0; k < 3; ++k)
                    {
                        for (int r = 0; r < 3; ++r)
                            for (int i = 0; i < 3; ++i)
                                m[r][i] = i == k ? a[r][3] : a[r][i];
                        c[k] = d != 0 ? det3(m) / d : 0;
                    }
                    std::printf("[sbc:obj] camera %.3f %.3f %.3f\n", c[0], c[1], c[2]);
                }
            if (const char *e = SBC_ENV("SBC_TRACE_OBJECTS"); e && render::frames() == std::strtoull(e, nullptr, 0))
                std::printf("[sbc:obj] rigid %08x type %u flags %08x texture %08x TEX0 %08x%08x object t %.3f %.3f %.3f rows %.2f "
                            "%.2f %.2f / %.2f %.2f %.2f / %.2f %.2f %.2f\n",
                            prim, rd32(prim), rd32(prim + 8), g_textureImage, g_textureImage ? rd32(g_textureImage + 0x5c) : 0u,
                            g_textureImage ? rd32(g_textureImage + 0x58) : 0u, object[3][0], object[3][1], object[3][2], object[0][0],
                            object[0][1], object[0][2], object[1][0], object[1][1], object[1][2], object[2][0], object[2][1],
                            object[2][2]);
            const MaterialTexture t = materialTexture();
            // SBC_3D_SKIP_IMAGES=<TEXimage>,..: those textures' rigid meshes are not drawn (a diagnostic: what draws what).
            if (static const char *skip = std::getenv("SBC_3D_SKIP_IMAGES"); skip && g_textureImage)
            {
                char hex[16];
                std::snprintf(hex, sizeof hex, "%x", g_textureImage);
                if (std::strstr(skip, hex))
                    return;
            }
            // SBC_3D_SKIP_PRIMS=<primitive>,..: those rigid primitives are not drawn (a diagnostic).
            if (static const char *skip = std::getenv("SBC_3D_SKIP_PRIMS"); skip)
            {
                char hex[16];
                std::snprintf(hex, sizeof hex, "%x", prim);
                if (std::strstr(skip, hex))
                    return;
            }
            // Not lit (lightMask: the world's geometry carries its own colour).
            // Flags +8 & 0x400: the vertices carry a baked colour (type 72's second vector); without it a normal, lit by
            // the staged lights (the poles, the rocks' loose stones, the wreckage, Vanilla's hair).
            const bool baked = (rd32(prim + 8) & 0x400u) != 0 && (rd32(prim) == 72u || rd32(prim) == 64u);
            Lights lights = !baked || (rd32(prim + 8) & lightMask()) ? lightsOf(spr, object, rigidLightsTurned()) : Lights{};
            static const bool noToon = std::getenv("SBC_3D_NO_TOON") != nullptr; // a diagnostic
            if (!baked && !noToon && (rd32(prim) == 72u || rd32(prim) == 64u) && (rd32(prim + 8) & 0x800u) && lights.on)
                makeToon(lights, spr, rd32(prim + 8));
            else if (!baked)
                unlitMode(lights, prim);
            const Lights &untexturedLights = lights;
            if (traceChain())
                std::printf("[sbc:chain] entries toon %x baked %x / %x (state +0x64 %x)\n", rd32(g_gp - 0x7ee8u),
                            rd32(g_gp - 0x7ef0u), rd32(g_gp - 0x7eecu), modeBits(prim) & ~rd32(prim + 8));
            if (traceChain())
                std::printf("[sbc:chain] rigid %08x bucket %u type %u modes %08x diffuse %g %g %g emission %g %g %g chain %08x resets %llu\n",
                            prim, g_bucket, rd32(prim), modeBits(prim), lights.diffuse[0], lights.diffuse[1], lights.diffuse[2],
                            lights.emission[0], lights.emission[1], lights.emission[2], rd32(g_gp - 0x7d10u),
                            static_cast<unsigned long long>(g_chainResets));
            if (traceChain())
                for (uint32_t n : {64u, 65u, 66u, 67u, 72u, 73u, 74u, 75u})
                {
                    const float *sent = vuQword(n), *staged = reinterpret_cast<const float *>(spr + 0x240u + n * 16u);
                    std::printf("[sbc:chain]   VU%u staged %.3f %.3f %.3f %.3f sent %s %.3f %.3f %.3f %.3f\n", n, staged[0],
                                staged[1], staged[2], staged[3], sent ? "yes" : "no", sent ? sent[0] : 0.0f,
                                sent ? sent[1] : 0.0f, sent ? sent[2] : 0.0f, sent ? sent[3] : 0.0f);
                }
            const MaterialColour material = materialColourOf(spr, ctx->r[28].uw[0]);
            static std::vector<Vertex> lists[4]; // the game's thread only; they keep their room from draw to draw
            for (std::vector<Vertex> &list : lists)
                list.clear();
            batches(prim + 0x10, [&](uint32_t count, uint32_t stride, uint32_t at, uint32_t gsPrim) {
                if (static const char *e = std::getenv("SBC_TRACE_UNTEXTURED");
                    e && !(gsPrim & 0x10u) && render::frames() == std::strtoull(e, nullptr, 0))
                {
                    const float *d = reinterpret_cast<const float *>(spr + 0x240u + 56u * 16u);
                    std::printf("[sbc:untex] %08x flags %08x gsPrim %03x %u vertices stride %u, VU56 %g %g %g %g, mode %u, "
                                "TEXimage %08x, tag %08x %08x %08x %08x\n",
                                prim, rd32(prim + 8), gsPrim, count, stride, d[0], d[1], d[2], d[3],
                                rd32(ctx->r[28].uw[0] - 0x7d4cu), g_textureImage, rd32(at - 0x14), rd32(at - 0x10),
                                rd32(at - 0x0c), rd32(at - 0x08));
                    const float *f = reinterpret_cast<const float *>(spr + 0x240u + 76u * 16u);
                    const uint32_t regs = rd32(ctx->r[28].uw[0] - 0x7cb8u);
                    const auto reg = [&](uint32_t r) {
                        uint64_t v;
                        if ((regs & 0xF0000000u) == 0x70000000u)
                            std::memcpy(&v, spr + ((regs + r * 8) & 0x3FF8u), 8);
                        else
                            std::memcpy(&v, g_ram + ((regs + r * 8) & 0x1FFFFF8u), 8);
                        return v;
                    };
                    std::printf("[sbc:untex]   VU76 %g %g %g %g VU77 %g %g %g %g VU78 %g %g %g %g FOGCOL %llx ALPHA %llx "
                                "TEST %llx ZBUF %llx FBA %llx FRAME %llx\n",
                                f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11],
                                static_cast<unsigned long long>(reg(0x3d)), static_cast<unsigned long long>(reg(0x42)),
                                static_cast<unsigned long long>(reg(0x47)), static_cast<unsigned long long>(reg(0x4e)),
                                static_cast<unsigned long long>(reg(0x4a)), static_cast<unsigned long long>(reg(0x4c)));
                }
                if (skipUntextured(gsPrim))
                    return;
                strip(count, stride, at, t, (gsPrim & 0x10u) ? lights : untexturedLights, material, lists[kindOf(gsPrim)],
                      [](uint32_t v, float scale, Vertex &o, float *) {
                    o.x = field(v, 0, 0, scale);
                    o.y = field(v, 0, 1, scale);
                    o.z = field(v, 0, 2, scale);
                });
            });
            if (const char *e = SBC_ENV("SBC_TRACE_MODES"); e && render::frames() == std::strtoull(e, nullptr, 0))
            {
                const float *vu = reinterpret_cast<const float *>(spr + 0x240u);
                std::printf("[sbc:mode] L0 %.3f %.3f %.3f rowx %.2f %.2f %.2f\n", vu[64 * 4], vu[65 * 4], vu[66 * 4], object[0][0],
                            object[0][1], object[0][2]);
                std::printf("[sbc:mode] %08x flags %08x TEXimage %08x %ux%u VU56 %g %g %g %g VU57 %g %g %g VU124 %g %g %g %g "
                            "VU125 %g %g %g VU126 %g %g %g VU110 %08x %08x\n",
                            prim, rd32(prim + 8), g_textureImage, t.texture ? t.texture->width : 0, t.texture ? t.texture->height : 0,
                            vu[56 * 4], vu[56 * 4 + 1], vu[56 * 4 + 2], vu[56 * 4 + 3], vu[57 * 4], vu[57 * 4 + 1], vu[57 * 4 + 2],
                            vu[124 * 4], vu[124 * 4 + 1], vu[124 * 4 + 2], vu[124 * 4 + 3], vu[125 * 4], vu[125 * 4 + 1],
                            vu[125 * 4 + 2], vu[126 * 4], vu[126 * 4 + 1], vu[126 * 4 + 2],
                            *reinterpret_cast<const uint32_t *>(spr + 0x240u + 110u * 16u),
                            *reinterpret_cast<const uint32_t *>(spr + 0x240u + 110u * 16u + 4));
            }
            if (const char *e = SBC_ENV("SBC_TRACE_BLACK"); e && render::frames() == std::strtoull(e, nullptr, 0))
            {
                size_t dark = 0, all = 0;
                for (const auto &list : lists)
                    for (const Vertex &v : list)
                    {
                        ++all;
                        dark += ((v.rgba & 0xFFu) < 12u && ((v.rgba >> 8) & 0xFFu) < 12u && ((v.rgba >> 16) & 0xFFu) < 12u);
                    }
                if (all && dark * 2 > all)
                    std::printf("[sbc:black] %08x type %u flags %08x TEXimage %08x texture %d lit %d: %zu of %zu dark\n", prim,
                                rd32(prim), rd32(prim + 8), g_textureImage, t.texture ? 1 : 0, lights.on ? 1 : 0, dark, all);
            }
            if (traceChain())
            {
                uint64_t sum = 0, alpha = 0;
                if (t.texture)
                    for (uint32_t c : t.texture->rgba)
                    {
                        sum += (c & 0xFF) + ((c >> 8) & 0xFF) + ((c >> 16) & 0xFF);
                        alpha += c >> 24;
                    }
                const uint64_t n = t.texture && !t.texture->rgba.empty() ? t.texture->rgba.size() : 1;
                std::printf("[sbc:chain]   %08x TEXimage %08x texture %ux%u mean %llu alpha %llu version %llu; vertices "
                            "untextured %zu textured %zu fogged %zu %zu\n",
                            prim, g_textureImage, t.texture ? t.texture->width : 0, t.texture ? t.texture->height : 0,
                            static_cast<unsigned long long>(sum / (3 * n)), static_cast<unsigned long long>(alpha / n),
                            static_cast<unsigned long long>(t.texture ? t.texture->version : 0), lists[0].size(),
                            lists[1].size(), lists[2].size(), lists[3].size());
                const float *vu56 = vuQword(56);
                std::printf("[sbc:chain]   %08x VU56 %g %g %g %g first rgba %08x %08x %08x %08x\n", prim, vu56 ? vu56[0] : -1.0f,
                            vu56 ? vu56[1] : -1.0f, vu56 ? vu56[2] : -1.0f, vu56 ? vu56[3] : -1.0f,
                            lists[0].empty() ? 0u : lists[0][0].rgba, lists[1].empty() ? 0u : lists[1][0].rgba,
                            lists[2].empty() ? 0u : lists[2][0].rgba, lists[3].empty() ? 0u : lists[3][0].rgba);
            }
            keepAll(toScreen, t, lists, spr, outlineOf(prim, prim + 0x10, spr), (lights.on && !lights.toon) || baked);
        }
    } // namespace

    // The type-32 material driver's 0x238d70 (0x238d80, s0 the primitive): its diffuse and emission for the lights.
    bool colourMaterialSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        g_ram = rdram;
        g_material = ctx->r[16].uw[0];
        g_gp = ctx->r[28].uw[0];
        g_spr = bozo::port::scratchpad(rt);
        followChain(); // what came before this material
        if (traceChain())
        {
            const float *d = reinterpret_cast<const float *>(rdram + ((g_material + 0x10u) & 0x1FFFFF0u));
            std::printf("[sbc:chain] material %08x bucket %u flags %08x +10 %g %g %g %g chain %08x resets %llu unpacks %llu\n", g_material,
                        rd32(g_gp - 0x7e80u), rd32(g_material + 8), d[0], d[1], d[2], d[3], rd32(g_gp - 0x7d10u),
                        static_cast<unsigned long long>(g_chainResets), static_cast<unsigned long long>(g_chainUnpacks));
        }
        return false;
    }

    // The type-72 prelight pass's lit bake (0x238a90; 0x238770 picks it for a primitive without flags 8, then sets 0x400):
    // a vertex's colour = clamp(colour matrix (IMD table +0x480) x clamp(light matrix (+0x440, the object's) x normal)) x
    // (+0x720 x the s, t vector's w) + +0x730. SBC_TRACE_BAKE=1 prints what it bakes with (a diagnostic).
    uint32_t g_bakeData = 0;
    int16_t g_bakeIn[12] = {};
    float g_bakeTable[0x80][4] = {}; // the IMD table's 0x400..0x7ff at the bake's entry
    bool bakeSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        // SBC_TRACE_BAKE=1: the first 200 bakes; =<address>: the bakes of the vertices within 0x2000 bytes after it.
        static const char *e = std::getenv("SBC_TRACE_BAKE");
        static const uint32_t from = e && std::strcmp(e, "1") != 0 ? static_cast<uint32_t>(std::strtoul(e, nullptr, 16)) : 0u;
        static int traced = 0;
        g_bakeData = 0;
        if (!e || traced >= 200 || (from && ctx->r[5].uw[0] - from >= 0x2000u))
            return false;
        ++traced;
        g_ram = rdram;
        const uint32_t gp = ctx->r[28].uw[0], table = rd32(gp - 0x7c60u);
        const auto q = [&](uint32_t a) {
            float v[4];
            if ((a & 0xF0000000u) == 0x70000000u)
                std::memcpy(v, bozo::port::scratchpad(rt) + (a & 0x3FF0u), 16);
            else
                std::memcpy(v, rdram + (a & 0x1FFFFF0u), 16);
            char s[96];
            std::snprintf(s, sizeof s, "(%.3g %.3g %.3g %.3g)", v[0], v[1], v[2], v[3]);
            return std::string(s);
        };
        std::printf("[sbc:bake] kick %llu count %u data %08x table %08x\n", static_cast<unsigned long long>(render::frames()),
                    ctx->r[4].uw[0], ctx->r[5].uw[0], table);
        std::printf("[sbc:bake]   world lights +400 %s %s %s %s\n", q(table + 0x400).c_str(), q(table + 0x410).c_str(),
                    q(table + 0x420).c_str(), q(table + 0x430).c_str());
        std::printf("[sbc:bake]   object lights +440 %s %s %s %s\n", q(table + 0x440).c_str(), q(table + 0x450).c_str(),
                    q(table + 0x460).c_str(), q(table + 0x470).c_str());
        std::printf("[sbc:bake]   colours +480 %s %s %s %s\n", q(table + 0x480).c_str(), q(table + 0x490).c_str(),
                    q(table + 0x4a0).c_str(), q(table + 0x4b0).c_str());
        std::printf("[sbc:bake]   material +720 %s +730 %s object rows %s %s %s\n", q(table + 0x720).c_str(),
                    q(table + 0x730).c_str(), q(table).c_str(), q(table + 0x10).c_str(), q(table + 0x20).c_str());
        g_bakeData = ctx->r[5].uw[0];
        const uint32_t v = g_bakeData;
        for (int k = 0; k < 12; ++k)
            g_bakeIn[k] = rd16(v + 2 * k);
        for (uint32_t k = 0; k < 0x40; ++k)
        {
            const uint32_t a = table + 0x400u + 16u * k;
            if ((a & 0xF0000000u) == 0x70000000u)
                std::memcpy(g_bakeTable[k], bozo::port::scratchpad(rt) + (a & 0x3FF0u), 16);
            else
                std::memcpy(g_bakeTable[k], rdram + (a & 0x1FFFFF0u), 16);
        }
        std::printf("[sbc:bake]   first vertex q0 %d %d %d %d q1 %d %d %d %d q2 %d %d %d %d\n", rd16(v), rd16(v + 2), rd16(v + 4),
                    rd16(v + 6), rd16(v + 8), rd16(v + 10), rd16(v + 12), rd16(v + 14), rd16(v + 16), rd16(v + 18),
                    rd16(v + 20), rd16(v + 22));
        return false;
    }
    // The lit bake's end (0x238c80): what it wrote into the first vertex (SBC_TRACE_BAKE).
    bool bakeEndSite(uint8_t *rdram, R5900Context *, Runtime *, uint32_t)
    {
        static int traced = 0;
        if (traced >= 200 || !g_bakeData)
            return false;
        ++traced;
        g_ram = rdram;
        const uint32_t v = g_bakeData;
        // The same bake natively: d = clamp01(L x n + row 3), c = clamp01(C x d), colour = clamp(c x m x w + e, 0, 255).
        const float n[4] = {g_bakeIn[4] / 32768.0f, g_bakeIn[5] / 32768.0f, g_bakeIn[6] / 32768.0f, g_bakeIn[7] / 32768.0f};
        const float w = g_bakeIn[11] / 4096.0f;
        const auto row = [](uint32_t off) { return g_bakeTable[(off - 0x400u) / 16u]; };
        float d[4], c[4], out[4];
        for (int j = 0; j < 4; ++j)
        {
            d[j] = row(0x440)[j] * n[0] + row(0x450)[j] * n[1] + row(0x460)[j] * n[2] + row(0x470)[j];
            d[j] = d[j] < 0 ? 0 : d[j] > 1 ? 1 : d[j];
        }
        for (int j = 0; j < 4; ++j)
        {
            c[j] = row(0x480)[j] * d[0] + row(0x490)[j] * d[1] + row(0x4a0)[j] * d[2] + row(0x4b0)[j] * d[3];
            c[j] = c[j] < 0 ? 0 : c[j] > 1 ? 1 : c[j];
            out[j] = c[j] * row(0x720)[j] * w + (j < 3 ? row(0x730)[j] : 0.0f);
        }
        std::printf("[sbc:bake]   baked q1 %d %d %d %d expected %.1f %.1f %.1f (n %.2f %.2f %.2f w %.2f d %.2f %.2f %.2f %.2f)\n",
                    rd16(v + 8), rd16(v + 10), rd16(v + 12), rd16(v + 14), out[0], out[1], out[2], n[0], n[1], n[2], w, d[0],
                    d[1], d[2], d[3]);
        return false;
    }

    // ScrnEffHueAdd (0x1af6a0) as the game calls it: the bucket its packets go into and the meshes before it.
    uint32_t g_hazeBucket = ~0u, g_hazePacket = 0;
    // Each ScrnEffHueAdd call of the frame: its object (a0), its bucket and the meshes made before it. The effect's
    // packets go out where it is called: the meshes made after it (in its bucket or a later one) are drawn over it
    // (M_02_01: the sky dome and the glows come after the call, so the haze never reaches them).
    struct EffectCall
    {
        uint32_t object, bucket;
        size_t created;
        bool shadow = false;  // the shadow volumes' darkening (shadowSite) instead of a screen effect
        bool focus = false;   // a depth-of-field sprite (focusSite) instead of a screen effect
        uint32_t colour = 0;  // its RGBAQ (R in the low byte, A 0x80 for 1.0)
        uint8_t alpha = 0;    // its ALPHA register's low byte (a focus sprite's: its FIX)
        uint32_t z = 0;       // a focus sprite's Z plane
        int32_t offsetX = 0, offsetY = 0, inset = 0; // a focus sprite's position offset (1/16 pixel) and UV inset (pixels)
        bool nearest = false; // a focus sprite's TEX1: point sampling
        bool previous = false; // a focus sprite's TEX0: the display buffer (the frame shown last), not the draw buffer
        uint32_t quads2d = 0; // the frame's 2D sprites made before the call (draw2d::quadsMade)
    };
    std::vector<EffectCall> g_effectCalls;
    // The screen effects called after some of the frame's 2D of their bucket (the menus' grading, called between their
    // copy of the screen and the book over it): left to draw2d::publish, which draws them among the 2D.
    std::vector<LateEffect> g_lateEffects;
    size_t g_hazeAt = 0;
    bool hazeSite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_ram = rdram;
        g_hazeBucket = rd32(ctx->r[28].uw[0] - 0x7e80u);
        g_hazeAt = g_meshes.size();
        EffectCall call{ctx->r[4].uw[0], g_hazeBucket, g_meshes.size()};
        call.quads2d = draw2d::quadsMade();
        g_effectCalls.push_back(call);
        if (SBC_ENV("SBC_TRACE_HAZE_CALLS"))
            std::printf("[sbc:haze] ScrnEffHueAdd(%08x) kick %llu bucket %u after %zu meshes and %u sprites, from %08x\n",
                        ctx->r[4].uw[0], static_cast<unsigned long long>(render::frames()), g_hazeBucket, g_hazeAt,
                        call.quads2d, ctx->r[31].uw[0]);
        if (const char *e = SBC_ENV("SBC_TRACE_BUCKETS"); e && render::frames() == std::strtoull(e, nullptr, 0))
            std::printf("[sbc:bucket] ScrnEffHueAdd(%08x) in bucket %u after %zu meshes, from %08x\n", ctx->r[4].uw[0],
                        g_hazeBucket, g_hazeAt, ctx->r[31].uw[0]);
        g_hazePacket = rd32(ctx->r[28].uw[0] - 0x7d10u);
        return false; // the instruction runs as it is
    }

    // 0x11c8a0's darkening, before its 0x265290 call (0x11ce20): full-screen sprites in a2's colour (0x11c820's the shadows,
    // 0x3d33e0 R, G, B, A: (10, 0, 10, 0x23) on M_02_01; 0x11c7a0's 0x3d33f0) blended by the ALPHA its caller gave (sp
    // +0xe0: 0x44, 0x48), where the destination alpha test passes: where the volumes' count says shadow.
    bool shadowSite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_ram = rdram;
        // 0x11c8a0 runs twice a frame, each with its own list: the shadows (0x11c820) and the light patches (0x11c7a0,
        // ALPHA 0x48, added). Each empties the count first (0x265290's green fill), so a list whose volumes draw nothing
        // changes nothing. Here the count is emptied by the first volume: with none since the last darkening it is still
        // the other list's, and the light was added all over the shadow, a grey sheet (#161).
        if (g_stencilFresh)
            return false;
        const uint32_t sp = ctx->r[29].uw[0];
        EffectCall call{0, rd32(ctx->r[28].uw[0] - 0x7e80u), g_meshes.size()};
        call.shadow = true;
        call.colour = ctx->r[6].uw[0];
        call.alpha = static_cast<uint8_t>(rd32(sp + 0xe0u));
        g_effectCalls.push_back(call);
        g_stencilFresh = true;
        if (const char *e = SBC_ENV("SBC_TRACE_BUCKETS"); e && render::frames() == std::strtoull(e, nullptr, 0))
            std::printf("[sbc:bucket] shadow darkening %08x ALPHA %02x in bucket %u after %zu meshes\n", call.colour, call.alpha,
                        call.bucket, call.created);
        return false; // the instruction runs as it is
    }

    // The depth of field (0x12b7d0, from the late task 0x10fc30 after the particles), when *(0x3d3c18) is set: its
    // parameters at *(0x57bf50) (+0 mode, +4 planes n, +8 near and +0xc far distances, +0x10 R, G, B, A). Modes 0 and 1
    // (0x12b260): n distances from near to far, each projected through the screen matrix (*(0x55c720) + 0x40: Z =
    // 80.6 + 3355000 / d on the warp maps) to a Z plane, and 0x12b400 builds one sprite per plane: the frame being drawn
    // read back as its texture (TEX0 the draw buffer, CT32, TCC 0, HIGHLIGHT2: texel + Af), over 640 x 448 at that Z,
    // TEST Z GEQUAL, ZBUF masked, ALPHA 0x64 FIX f: Cd + (Cs - Cd) x f / 128. Mode 0: bilinear, FIX 16, UV (2, 2) to
    // (638, 446) (a slight zoom); mode 1: point sampled, FIX 48, UV (0, 0) to (640, 448) half a pixel up and left. So
    // all but the nearest pixels take an eighth of a blurred copy, then each farther plane's pixels another (M_01_01:
    // 0.1, 10.05 and 20 units, Z 33553350, 333943, 167846). Mode 1 (the hit reaction's 20 frames, below) takes its
    // TEX0 from the display object (*(gp-0x7d80)) +0x2b6 / +0x2b8 where mode 0 takes +0x2ba / +0x2bc: FBP 0, the
    // display buffer, not 0x8c, the draw buffer. It blends the frame shown last into this one: a motion blur, the
    // camera shake trailing a ghost. Mode 2 (0x12ace0, tiled sprites) isn't drawn.
    // A native site at 0x12b400's first instruction: a0 the parameters, a2 / a3 the offset (1/16 pixel), t0 the Z, t1
    // the FIX, t2 the inset.
    bool focusSite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_ram = rdram;
        const uint32_t params = ctx->r[4].uw[0];
        EffectCall call{0, rd32(ctx->r[28].uw[0] - 0x7e80u), g_meshes.size()};
        call.focus = true;
        call.colour = rd32(params + 0x10);
        call.offsetX = static_cast<int32_t>(ctx->r[6].uw[0]);
        call.offsetY = static_cast<int32_t>(ctx->r[7].uw[0]);
        call.z = ctx->r[8].uw[0];
        call.alpha = static_cast<uint8_t>(ctx->r[9].uw[0]);
        call.inset = static_cast<int32_t>(ctx->r[10].uw[0]);
        call.nearest = rd32(params) == 1u;
        call.previous = call.nearest;
        g_effectCalls.push_back(call);
        if (static int traced = 0; SBC_ENV("SBC_TRACE_FOCUS") && traced++ < 12)
            std::printf("[sbc:focus] mode %u plane Z %u FIX %u inset %d offset (%d, %d) colour %08x bucket %u after %zu meshes\n",
                        rd32(params), call.z, call.alpha, call.inset, call.offsetX, call.offsetY, call.colour, call.bucket,
                        call.created);
        return false; // the instruction runs as it is
    }

    // The particles (dust, smoke: the Trotmobile's and the convoy's feet on M_07_01). 0x10a6c0 opens their bucket
    // (*(0x55cc80)) and sets the GS: ALPHA 0x48, CLAMP, TEST alpha >= 0x30 and Z GEQUAL, ZBUF writing Z. 0x10abb0 walks
    // their depth table (*(0x55cc60), 0x1000 heads; each a list of groups: +0 next, +4 the particles, +0xc a texture
    // id loaded once by TexGetTEXimage and TexLoadImagePacket2), each particle node (+0 next, +4 the particle, +0x10
    // its screen position: GS x, y, Z and a size factor w) with TEST by the particle's blend (+4): below 2, alpha
    // GEQUAL 0x40 with FB_ONLY on failure, else NEVER with FB_ONLY (no Z). 0x10aea0 makes the sprite: skipped when the
    // particle's alpha (+0x3c) is under 0.05; corners (-0.5, -0.5) and (0.5, 0.5) x its size (+0x20) x w x f12 (the
    // camera's +0x238) about the position, dropped if either is outside the GS's 0..4096 (sceVu0ClipScreen); ST (0, 0)
    // to (1, 1); RGBA from +0x30 (floats, 0x80 is 1.0); PRIM 0x76 (textured) or, +8 negative, 0x66; ALPHA 0x44, 0x44,
    // 0x48, 0x42 by +4 (0x3d1a20). The port keeps each as a screen-space mesh in the bucket, where the game made it.
    uint32_t g_particleImage = 0;
    bool particleImageSite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_ram = rdram;
        g_particleImage = ctx->r[2].uw[0]; // TexGetTEXimage's result, about to be loaded
        return false;
    }
    bool particleSite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_ram = rdram;
        static const bool none = SBC_ENV("SBC_3D_NO_PARTICLES") != nullptr; // a diagnostic
        if (off() || none || ctx->r[5].sw[0] < 7)
            return false; // the instruction runs as it is
        const uint32_t particle = ctx->r[6].uw[0], position = ctx->r[7].uw[0];
        const auto f32 = [](uint32_t a) {
            float v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 4);
            return v;
        };
        if (f32(particle + 0x3c) < 0.05f)
            return false;
        const float scale = f32(position + 0xc) * ctx->f[12];
        const float sx = f32(particle + 0x20) * scale, sy = f32(particle + 0x24) * scale;
        const float px = f32(position), py = f32(position + 4), pz = f32(position + 8);
        // XYZF2 in 12.4 (vftoi4): the corners to 1/16 pixel, Z whole.
        const float x0 = std::trunc((px - 0.5f * sx) * 16.0f) / 16.0f, y0 = std::trunc((py - 0.5f * sy) * 16.0f) / 16.0f;
        const float x1 = std::trunc((px + 0.5f * sx) * 16.0f) / 16.0f, y1 = std::trunc((py + 0.5f * sy) * 16.0f) / 16.0f;
        const auto outside = [](float x, float y) { return !(x > 0 && y > 0 && x < 4096.0f && y < 4096.0f); };
        if (outside(px - 0.5f * sx, py - 0.5f * sy) || outside(px + 0.5f * sx, py + 0.5f * sy))
            return false;
        const float z = std::trunc(pz);
        uint32_t rgba = 0;
        for (int k = 0; k < 4; ++k)
            rgba |= (static_cast<uint32_t>(static_cast<int32_t>(f32(particle + 0x30 + 4u * k))) & 0xFFu) << (8 * k);
        const uint32_t blend = rd32(particle + 4);
        const bool textured = static_cast<int32_t>(rd32(particle + 8)) >= 0;

        Mesh mesh;
        static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        std::memcpy(mesh.matrix, identity, sizeof identity);
        mesh.bucket = rd32(ctx->r[28].uw[0] - 0x7e80u);
        mesh.prim = particle;
        mesh.track = particle;
        Material &m = mesh.material;
        if (textured && g_particleImage)
        {
            mesh.texture = draw2d::textureOfImage(g_ram, g_particleImage);
            const uint64_t tex0 = rd64(g_particleImage + 0x58u);
            m.textureAlpha = ((tex0 >> 34) & 1u) != 0;
            m.textureFunction = static_cast<Material::TextureFunction>((tex0 >> 35) & 3u);
        }
        m.textured = textured && mesh.texture != nullptr;
        m.tex0 = mesh.texture ? mesh.texture->key : 0;
        m.clampU = m.clampV = true;
        const uint8_t alpha = static_cast<uint8_t>(blend < 4 ? (blend < 2 ? 0x44u : blend == 2 ? 0x48u : 0x42u) : 0x44u);
        m.gsBlend = true;
        m.blendA = alpha & 3u;
        m.blendB = (alpha >> 2) & 3u;
        m.blendC = (alpha >> 4) & 3u;
        m.blendD = (alpha >> 6) & 3u;
        m.depthTest = true;
        m.depthWrite = false;
        const auto corner = [&](float x, float y, float u, float v) {
            Vertex o;
            o.x = x, o.y = y, o.z = z, o.u = u, o.v = v, o.rgba = rgba;
            return o;
        };
        mesh.vertices.take(std::array<Vertex, 6>{corner(x0, y0, 0, 0), corner(x1, y0, 1, 0), corner(x0, y1, 0, 1),
                                                 corner(x1, y0, 1, 0), corner(x1, y1, 1, 1), corner(x0, y1, 0, 1)});
        g_triangles += 2;
        if (blend < 2)
        {
            // TEST: alpha GEQUAL 0x40 writes the frame and Z; the rest (FB_ONLY) the frame alone, after them.
            Mesh failing = mesh;
            m.alphaTest = true;
            m.alphaFunc = Material::AlphaFunc::GreaterEqual;
            m.alphaRef = 0x40;
            m.depthWrite = true;
            failing.material.alphaTest = true;
            failing.material.alphaFunc = Material::AlphaFunc::Less;
            failing.material.alphaRef = 0x40;
            g_meshes.push_back(std::move(mesh));
            g_meshes.push_back(std::move(failing));
        }
        else
            g_meshes.push_back(std::move(mesh));
        if (static int traced = 0; SBC_ENV("SBC_TRACE_PARTICLES") && traced++ < 16)
            std::printf("[sbc:particle] %08x blend %u image %08x (%g, %g)-(%g, %g) Z %g rgba %08x bucket %u\n", particle, blend,
                        textured ? g_particleImage : 0u, x0, y0, x1, y1, z, rgba, g_meshes.back().bucket);
        return false; // the game's packet is made as well (never sent)
    }

    // DmaBeginPacket (0x25ec40), before it switches the bucket: what the bucket being left wrote goes to its shadow.
    bool bucketSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        g_ram = rdram;
        g_gp = ctx->r[28].uw[0];
        g_spr = bozo::port::scratchpad(rt);
        if (!chainLinear())
            followChain();
        // SBC_TRACE_BUCKETS=<kick>: each bucket switch of that kick, with the meshes so far and the caller (a diagnostic).
        if (const char *e = SBC_ENV("SBC_TRACE_BUCKETS"); e && render::frames() == std::strtoull(e, nullptr, 0))
            std::printf("[sbc:bucket] begin %u (was %u) after %zu meshes, from %08x\n", ctx->r[4].uw[0], rd32(g_gp - 0x7e80u),
                        g_meshes.size(), ctx->r[31].uw[0]);
        // SBC_TRACE_FOCUS=1: the depth of field's parameters (*(0x57bf50), set by 0x12bcd0) each time they change.
        if (static const bool trace = SBC_ENV("SBC_TRACE_FOCUS") != nullptr; trace)
        {
            static uint32_t last[6] = {~0u};
            const uint32_t p = rd32(0x57bf50u);
            const uint32_t now[6] = {p, p ? rd32(p) : 0, p ? rd32(p + 4) : 0, rd32(0x3d3c18u), p ? rd32(p + 0x10) : 0,
                                     p ? rd32(p + 0x14) : 0};
            if (std::memcmp(now, last, sizeof now))
            {
                std::memcpy(last, now, sizeof now);
                std::printf("[sbc:focus] frame %llu parameters %08x mode %u planes %u enabled %u rgba %08x +14 %08x %08x %08x %08x\n",
                            static_cast<unsigned long long>(render::frames()), p, now[1], now[2], now[3], now[4], now[5],
                            p ? rd32(p + 0x18) : 0, p ? rd32(p + 0x1c) : 0, p ? rd32(p + 0x20) : 0);
            }
        }
        return false; // the instruction runs as it is
    }

    // TexLoadImagePacket2 (0x261a20): a0 the TEXimage it loads (its TEX0 kept at +0x58 once loaded).
    bool textureLoadSite(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_ram = rdram;
        const uint32_t image = ctx->r[4].uw[0];
        if (image >= 0x100000u && image < 0x2000000u &&
            std::find(g_loadedImages.begin(), g_loadedImages.end(), image) == g_loadedImages.end())
        {
            if (g_loadedImages.size() >= 4096)
                g_loadedImages.erase(g_loadedImages.begin());
            g_loadedImages.push_back(image);
        }
        return false; // the instruction runs as it is
    }

    // The map objects' loop 0x11d130 (s0 the object), before its distance test: SBC_TRACE_CULL=<kick> prints the object's
    // position (+0x80), the matrix it is sent through (*(0x55c710) + 0x340), the view z and the object's limit (+0x268).
    bool objectCullSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        g_ram = rdram;
        if (const char *e = SBC_ENV("SBC_TRACE_CULL"); e && render::frames() == std::strtoull(e, nullptr, 0))
        {
            const uint8_t *spr = bozo::port::scratchpad(rt);
            const auto f = [&](uint32_t a) {
                float v;
                std::memcpy(&v, (a >> 28) == 7u ? spr + (a & 0x3FFCu) : rdram + (a & 0x1FFFFFCu), 4);
                return v;
            };
            const uint32_t o = ctx->r[16].uw[0], m = rd32(0x55c710u) + 0x340u;
            float z = f(m + 56u);
            for (int k = 0; k < 3; ++k)
                z += f(m + 16u * k + 8u) * f(o + 0x80u + 4u * k);
            std::printf("[sbc:cull] %08x pos %.2f %.2f %.2f view z %.2f limit %.2f, matrix at %08x:", o, f(o + 0x80u),
                        f(o + 0x84u), f(o + 0x88u), z, f(o + 0x268u), m);
            for (int k = 0; k < 16; ++k)
                std::printf(" %.3f", f(m + 4u * k));
            std::printf("\n");
        }
        return false; // the instruction runs as it is
    }

    // The type-33 material driver at 0x2390fc, after its TexGetTEXimage: s1 is the material's TEXimage (0: none).
    bool materialSite(uint8_t *, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_textureImage = ctx->r[17].uw[0];
        // SBC_TRACE_MATERIALS=<kick>: each TEXimage the type-33 driver selects in that kick, with its primitive (a diagnostic).
        if (const char *e = SBC_ENV("SBC_TRACE_MATERIALS"); e && render::frames() == std::strtoull(e, nullptr, 0))
            std::printf("[sbc:material] prim %08x TEXimage %08x TEX0 %016llx\n", ctx->r[16].uw[0], g_textureImage,
                        g_textureImage ? static_cast<unsigned long long>(rd64(g_textureImage + 0x58u)) : 0ull);
        return false; // the instruction runs as it is
    }

    // Type 100's driver at 0x23bc28, after 0x23c0b0 staged its morph (s0 the primitive): each vertex is N position /
    // normal pairs (the targets, N = prim +0x50, VU 77.y) and its s, t; the VU program blends the targets by the weights
    // at VU 92-93 (prim +0x30..0x4c) and draws the result as type 72 does. The sea's waves on the shore.
    bool morphSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        g_ram = rdram;
        const uint32_t prim = ctx->r[16].uw[0];
        static const bool noMorph = std::getenv("SBC_3D_NO_MORPH") != nullptr; // a diagnostic
        if (off() || noMorph || !prim)
            return false;
        const uint8_t *spr = bozo::port::scratchpad(rt);
        const uint32_t state = rd32(ctx->r[28].uw[0] - 0x7d5cu);
        const uint32_t skip = (state & 0xF0000000u) == 0x70000000u
                                  ? *reinterpret_cast<const uint32_t *>(spr + ((state + 0x528u) & 0x3FFCu))
                                  : rd32(state + 0x528u);
        // SBC_TRACE_MORPH=<kick>: each type-100 call of that kick: the primitive, its flags, the skip word, its targets
        // and its batches (vertices, vector stride, GS PRIM) (a diagnostic).
        const bool traceMorph = [] {
            const char *e = SBC_ENV("SBC_TRACE_MORPH");
            return e && render::frames() == std::strtoull(e, nullptr, 0);
        }();
        if (traceMorph)
        {
            {
                float w[8], pw[8];
                std::memcpy(w, spr + 0x240u + 92u * 16u, sizeof w);
                std::memcpy(pw, g_ram + prim + 0x30, sizeof pw);
                std::printf("[sbc:morph] weights VU92 %g %g %g %g %g %g %g %g prim+0x30 %g %g %g %g %g %g %g %g\n", w[0], w[1], w[2], w[3],
                            w[4], w[5], w[6], w[7], pw[0], pw[1], pw[2], pw[3], pw[4], pw[5], pw[6], pw[7]);
            }
            std::printf("[sbc:morph] prim %08x flags %08x skip %08x targets %u TEXimage %08x\n", prim, rd32(prim + 8), skip,
                        rd32(prim + 0x50), g_textureImage);
            batches(prim + 0x70, [&](uint32_t count, uint32_t stride, uint32_t, uint32_t gsPrim) {
                std::printf("[sbc:morph]   batch %u vertices, stride %u, PRIM %03x\n", count, stride, gsPrim);
            });
        }
        if (skip) // the driver draws nothing then
            return false;
        g_currentPrim = prim;
        g_gp = ctx->r[28].uw[0];
        g_bucket = rd32(g_gp - 0x7e80u);
        ++g_primitives;
        Matrix object, screen, toScreen;
        matrixAt(spr, 0x240u, object);
        matrixAt(spr, 0x240u + 48u * 16u, screen);
        multiply(object, screen, toScreen);
        ObjectScope scope(prim, object, screen);
        uint32_t targets = rd32(prim + 0x50);
        targets = targets < 1 ? 1 : targets > 8 ? 8 : targets;
        float weights[8];
        std::memcpy(weights, spr + 0x240u + 92u * 16u, sizeof weights);
        if (static int traced = 0; trace() && traced++ < 4)
            std::printf("[sbc:3d] morph %08x: %u targets, weights %g %g %g %g\n", prim, targets, weights[0], weights[1],
                        weights[2], weights[3]);
        const MaterialTexture t = materialTexture();
        const Lights lights = (rd32(prim + 8) & lightMask()) ? lightsOf(spr, object, rigidLightsTurned()) : Lights{};
        const MaterialColour material = materialColourOf(spr, ctx->r[28].uw[0]);
        std::vector<Vertex> lists[4];
        batches(prim + 0x70, [&](uint32_t count, uint32_t stride, uint32_t at, uint32_t gsPrim) {
            if (skipUntextured(gsPrim) || stride != 2u * targets + 1u)
                return;
            strip(
                count, stride, at, t, lights, material, lists[kindOf(gsPrim)],
                [&](uint32_t v, float scale, Vertex &o, float *normal) {
                    float position[3] = {0, 0, 0};
                    for (int c = 0; c < 3; ++c)
                        normal[c] = 0;
                    for (uint32_t k = 0; k < targets; ++k)
                        for (int c = 0; c < 3; ++c)
                        {
                            position[c] += weights[k] * rd16(v + 16u * k + 2u * c);
                            normal[c] += weights[k] * rd16(v + 16u * k + 8u + 2u * c) / 32768.0f;
                        }
                    o.x = position[0] * scale;
                    o.y = position[1] * scale;
                    o.z = position[2] * scale;
                },
                16u * targets);
        });
        PoseScope posed;
        keepAll(toScreen, t, lists, spr, outlineOf(prim, prim + 0x70, spr), lights.on);
        return false; // the driver goes on (its VU packets are not drawn)
    }

    namespace
    {
        // What the water's VU program (0x3c6e20) shades a vertex with: the eye in the object's space (the camera at VU
        // 112; the object's rows orthonormal), the material (VU 56-58) and the lights (VU 64-75), from the staging.
        struct WaterLook
        {
            float eyeWorld[3], eye[3], diffuse[4], add[4], specular[4];
            Lights lights;
        };
        WaterLook waterLookOf(const uint8_t *spr, const Matrix objectMatrix)
        {
            WaterLook w;
            std::memcpy(w.eyeWorld, spr + 0x240u + 112u * 16u, 12);
            for (int j = 0; j < 3; ++j)
            {
                w.eye[j] = 0;
                for (int i = 0; i < 3; ++i)
                    w.eye[j] += (w.eyeWorld[i] - objectMatrix[3][i]) * objectMatrix[j][i];
            }
            std::memcpy(w.diffuse, spr + 0x240u + 56u * 16u, 16);
            std::memcpy(w.add, spr + 0x240u + 57u * 16u, 16);
            std::memcpy(w.specular, spr + 0x240u + 58u * 16u, 16);
            w.lights = lightsOf(spr, objectMatrix);
            return w;
        }
        // A vertex at (o.x, o.y, o.z) with the normal n (any length): the texture by the reflected eye vector,
        // R = 2 (N.V) N - V: s, t = 0.5 + 0.5 (Rx, Rz) (Rx^2 + Rz^2); colour = diffuse x VU56 + VU57 + specular x VU58
        // (specular = light 0's colour x max(0, (1 - k) + k L0.R), k = VU58.w), alpha VU56.w.
        void shadeWater(Vertex &o, const float (&normal)[3], const WaterLook &w, const MaterialTexture &tex)
        {
            float n[3] = {normal[0], normal[1], normal[2]};
            float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (float &c : n)
                c /= length > 0 ? length : 1.0f;
            float v[3] = {w.eye[0] - o.x, w.eye[1] - o.y, w.eye[2] - o.z};
            length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            for (float &c : v)
                c /= length > 0 ? length : 1.0f;
            const float nv = n[0] * v[0] + n[1] * v[1] + n[2] * v[2];
            const float reflected[3] = {2 * nv * n[0] - v[0], 2 * nv * n[1] - v[1], 2 * nv * n[2] - v[2]};
            const float spread = reflected[0] * reflected[0] + reflected[2] * reflected[2];
            o.u = (0.5f + 0.5f * reflected[0] * spread) * tex.uScale;
            o.v = (0.5f + 0.5f * reflected[2] * spread) * tex.vScale;
            const Lights &lights = w.lights;
            float diffuse[3] = {lights.ambient[0], lights.ambient[1], lights.ambient[2]};
            for (int j = 0; j < 3; ++j)
            {
                const float dot = n[0] * lights.direction[0][j] + n[1] * lights.direction[1][j] + n[2] * lights.direction[2][j];
                if (dot > 0)
                    for (int c = 0; c < 3; ++c)
                        diffuse[c] += dot * lights.colour[j][c];
            }
            const float l0r = reflected[0] * lights.direction[0][0] + reflected[1] * lights.direction[1][0] +
                              reflected[2] * lights.direction[2][0];
            const float sharpness = w.specular[3];
            float specular = (1 - sharpness) + sharpness * l0r;
            specular = specular > 0 ? specular : 0;
            o.rgba = 0;
            for (int c = 0; c < 3; ++c)
            {
                const float value = diffuse[c] * w.diffuse[c] + w.add[c] + specular * lights.colour[0][c] * w.specular[c];
                o.rgba |= static_cast<uint32_t>(value < 0 ? 0 : value > 255 ? 255 : value) << (8 * c);
            }
            const float alpha = w.diffuse[3];
            o.rgba |= static_cast<uint32_t>(alpha < 0 ? 0 : alpha > 255 ? 255 : alpha) << 24;
        }
    }

    // The water module (0x13e000-0x143000) draws its planes with its own VU1 program (not IMD): 0x13ed10 for each of
    // the 32 slots at 0x57faf0 (0x300 bytes; the object, a g3d coordinate, at +0x140, its descriptor at +0xc0).
    // 0x13eec0, after its TexGetTEXimage(*(material + 0x38)): s1 the plane's TEXimage.
    namespace
    {
        uint32_t g_waterImage = 0;
    }
    bool waterImageSite(uint8_t *, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_waterImage = ctx->r[17].uw[0];
        return false;
    }

    // 0x13f1fc, once a plane a frame, its material (VU 56-58) and lights (VU 64-75) staged and the object's matrix in VU
    // 0-3: s5 the object, *(sp + 0x44c) the descriptor. The descriptor's height field (+0x74, +0x60 x +0x64 vertices,
    // +0x6c bytes a row; +0x30 the origin, +0x40 the cell) is the surface: P = (x0 + k cell, y0 + H[r][k], z0 + r cell).
    // The VU program (the water's own microcode at 0x3c6e20, byte 0x2d0) maps the texture by the reflected eye vector,
    // R = 2 (N.V) N - V: s, t = 0.5 + 0.5 (Rx, Rz) (Rx^2 + Rz^2); colour = diffuse x VU56 + VU57 + specular x VU58
    // (specular = light 0's colour x max(0, (1 - k) + k L0.R), k = VU58.w), alpha VU56.w; ALPHA 0x44, depth written, no
    // fog. The shore foam (descriptor +0x24) follows: 32 flat layers count into the alpha, then a grey blend by it.
    bool waterSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        g_ram = rdram;
        static const bool noWater = std::getenv("SBC_3D_NO_WATER") != nullptr; // a diagnostic
        if (off() || noWater)
            return false;
        const uint32_t object = ctx->r[21].uw[0], desc = rd32(ctx->r[29].uw[0] + 0x44c);
        if (!object || !desc)
            return false;
        const uint8_t *spr = bozo::port::scratchpad(rt);
        const auto f32 = [](uint32_t a) {
            float v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 4);
            return v;
        };
        const uint32_t width = rd32(desc + 0x60), height = rd32(desc + 0x64), pitch = rd32(desc + 0x6c),
                       field = rd32(desc + 0x74);
        if (!field || width < 2 || height < 2 || width > 4096 || height > 4096 || pitch < width * 4)
            return false;
        g_currentPrim = object;
        g_gp = ctx->r[28].uw[0];
        g_bucket = rd32(g_gp - 0x7e80u);
        const float x0 = f32(desc + 0x30), y0 = f32(desc + 0x34), z0 = f32(desc + 0x38), cell = f32(desc + 0x40);
        Matrix objectMatrix, screen, toScreen;
        matrixAt(spr, 0x240u, objectMatrix);
        matrixAt(spr, 0x240u + 48u * 16u, screen);
        multiply(objectMatrix, screen, toScreen);
        ObjectScope scope(desc, objectMatrix, screen);
        const WaterLook look = waterLookOf(spr, objectMatrix);
        const float(&eyeWorld)[3] = look.eyeWorld, (&eye)[3] = look.eye, (&diffuseColour)[4] = look.diffuse,
                   (&addColour)[4] = look.add, (&specularColour)[4] = look.specular;
        const Lights &lights = look.lights;
        const uint32_t saved = g_textureImage;
        g_textureImage = g_waterImage;
        g_ownTexture = true; // the water module sets its TEXimage itself: the register shadow's TEX0 is another draw's
        const MaterialTexture tex = materialTexture();
        g_ownTexture = false;
        g_textureImage = saved;
        const auto h = [&](int32_t r, int32_t k) {
            r = r < 0 ? 0 : r >= static_cast<int32_t>(height) ? static_cast<int32_t>(height) - 1 : r;
            k = k < 0 ? 0 : k >= static_cast<int32_t>(width) ? static_cast<int32_t>(width) - 1 : k;
            return f32(field + static_cast<uint32_t>(r) * pitch + static_cast<uint32_t>(k) * 4u);
        };
        std::vector<Vertex> grid(static_cast<size_t>(width) * height);
        for (int32_t r = 0; r < static_cast<int32_t>(height); ++r)
            for (int32_t k = 0; k < static_cast<int32_t>(width); ++k)
            {
                Vertex &o = grid[static_cast<size_t>(r) * width + k];
                o.x = x0 + k * cell;
                static const float heightSign = std::getenv("SBC_3D_WATER_NEGATE") ? -1.0f : 1.0f; // a diagnostic
                o.y = y0 + heightSign * h(r, k);
                o.z = z0 + r * cell;
                // The normal from the neighbours (0x140940): (dx + d, -cell, dz - d), d along the diagonal.
                const float d = 0.7071f * (h(r - 1, k + 1) - h(r + 1, k - 1));
                const float n[3] = {h(r, k + 1) - h(r, k - 1) + d, -cell, h(r + 1, k) - h(r - 1, k) - d};
                shadeWater(o, n, look, tex);
            }
        std::vector<Vertex> triangles;
        triangles.reserve(static_cast<size_t>(width - 1) * (height - 1) * 6);
        for (uint32_t r = 0; r + 1 < height; ++r)
            for (uint32_t k = 0; k + 1 < width; ++k)
            {
                const Vertex &a = grid[r * width + k], &b = grid[(r + 1) * width + k], &c = grid[r * width + k + 1],
                             &d = grid[(r + 1) * width + k + 1];
                triangles.insert(triangles.end(), {a, b, c, b, d, c});
            }
        if (static int traced = 0; trace() && traced++ < 2)
            std::printf("[sbc:3d] water %08x: %ux%u, cell %g, TEXimage %08x, colour %08x\n", object, width, height, cell,
                        g_waterImage, grid[0].rgba);
        // SBC_TRACE_WAVES=<every>: the height field's spread every that many kicks (a diagnostic).
        if (const char *e = SBC_ENV("SBC_TRACE_WAVES"); e && std::strtoull(e, nullptr, 0) && render::frames() % std::strtoull(e, nullptr, 0) == 0)
        {
            double sum = 0, sum2 = 0, lo = 1e30, hi = -1e30, slope = 0;
            for (int32_t r = 0; r < static_cast<int32_t>(height); ++r)
                for (int32_t k = 0; k < static_cast<int32_t>(width); ++k)
                {
                    const double v = h(r, k);
                    sum += v;
                    sum2 += v * v;
                    lo = v < lo ? v : lo;
                    hi = v > hi ? v : hi;
                    slope += std::fabs(h(r, k + 1) - h(r, k - 1));
                }
            const double n = static_cast<double>(width) * height, mean = sum / n;
            std::printf("[sbc:waves] kick %llu %08x mean %.4f sd %.4f min %.4f max %.4f mean |dh| %.4f\n",
                        static_cast<unsigned long long>(render::frames()), object, mean, std::sqrt(std::fmax(0.0, sum2 / n - mean * mean)),
                        lo, hi, slope / n);
            std::printf("[sbc:waves]   origin %.4f %.4f %.4f staged at %.4f %.4f %.4f object +0x70 %.4f %.4f %.4f\n", x0, y0, z0,
                        objectMatrix[3][0], objectMatrix[3][1], objectMatrix[3][2], f32(object + 0x70), f32(object + 0x74),
                        f32(object + 0x78));
        }
        // SBC_TRACE_WATER=<kick>: the plane's material, lights, texture and a few vertex colours (a diagnostic).
        if (const char *e = SBC_ENV("SBC_TRACE_WATER"); e && render::frames() == std::strtoull(e, nullptr, 0))
        {
            std::printf("[sbc:water] %08x packets from %08x (kick %llu)\n", object, rd32(g_gp - 0x7d10u),
                        static_cast<unsigned long long>(render::frames()));
            std::printf("[sbc:water] %08x %ux%u VU56 %g %g %g %g VU57 %g %g %g %g VU58 %g %g %g %g\n", object, width, height,
                        diffuseColour[0], diffuseColour[1], diffuseColour[2], diffuseColour[3], addColour[0], addColour[1],
                        addColour[2], addColour[3], specularColour[0], specularColour[1], specularColour[2], specularColour[3]);
            for (int i = 0; i < 4; ++i)
            {
                float q[4];
                std::memcpy(q, spr + 0x240u + (40u + i) * 16u, 16);
                std::printf("[sbc:water]   object row %d %g %g %g %g | VU%d %g %g %g %g\n", i, objectMatrix[i][0],
                            objectMatrix[i][1], objectMatrix[i][2], objectMatrix[i][3], 40 + i, q[0], q[1], q[2], q[3]);
            }
            std::printf("[sbc:water]   eye world %g %g %g -> object %g %g %g; plane origin %g %g %g cell %g\n", eyeWorld[0],
                        eyeWorld[1], eyeWorld[2], eye[0], eye[1], eye[2], x0, y0, z0, cell);
            if (const float *q = vuQword(117))
                std::printf("[sbc:water]   VU117 as sent %g %g %g %g\n", q[0], q[1], q[2], q[3]);
            // Every grid vertex on screen (x, y, z / w, height) to build/water_grid_<object>.txt, for matching a GS dump.
            {
                char name[64];
                std::snprintf(name, sizeof name, "build/water_grid_%08x.txt", object);
                if (FILE *f = std::fopen(name, "w"))
                {
                    for (int32_t r = 0; r < static_cast<int32_t>(height); ++r)
                        for (int32_t k = 0; k < static_cast<int32_t>(width); ++k)
                        {
                            const Vertex &v = grid[static_cast<size_t>(r) * width + k];
                            float c[4];
                            for (int j = 0; j < 4; ++j)
                                c[j] = v.x * toScreen[0][j] + v.y * toScreen[1][j] + v.z * toScreen[2][j] + toScreen[3][j];
                            if (c[3] > 0)
                                std::fprintf(f, "%d %d %.3f %.3f %.1f %.5f\n", r, k, c[0] / c[3], c[1] / c[3], c[2] / c[3], h(r, k));
                        }
                    std::fclose(f);
                }
            }
            // The plane's GS depth by screen row (z / w through VU 48-51, as the renderer and the VU program take it),
            // over the columns 2101-2235 (the middle of the 640-pixel window, XYOFFSET 1728).
            for (int row : {280, 300, 320, 340, 360, 380})
            {
                const float gy = 1824.0f + row * 448.0f / 720.0f;
                std::vector<float> zs, us, vs;
                for (const Vertex &v : grid)
                {
                    float c[4];
                    for (int j = 0; j < 4; ++j)
                        c[j] = v.x * toScreen[0][j] + v.y * toScreen[1][j] + v.z * toScreen[2][j] + toScreen[3][j];
                    if (c[3] <= 0)
                        continue;
                    const float sx = c[0] / c[3], sy = c[1] / c[3];
                    if (std::fabs(sy - gy) < 3 && sx > 2101 && sx < 2235)
                    {
                        zs.push_back(c[2] / c[3]);
                        us.push_back(v.u / tex.uScale);
                        vs.push_back(v.v / tex.vScale);
                    }
                }
                if (!zs.empty())
                {
                    std::sort(zs.begin(), zs.end());
                    std::sort(us.begin(), us.end());
                    std::sort(vs.begin(), vs.end());
                    std::printf("[sbc:water]   row %d (GS y %.0f): %zu vertices, median Z %.0f, u %.3f..%.3f (median %.3f), "
                                "v %.3f..%.3f (median %.3f)\n",
                                row, gy, zs.size(), zs[zs.size() / 2], us.front(), us.back(), us[us.size() / 2], vs.front(),
                                vs.back(), vs[vs.size() / 2]);
                }
            }
            for (uint32_t n : {32u, 33u, 34u, 35u, 48u, 49u, 50u, 51u, 109u})
            {
                float s[4];
                std::memcpy(s, spr + 0x240u + n * 16u, 16);
                const float *q = vuQword(n);
                std::printf("[sbc:water]   VU%u staged %g %g %g %g sent %s %g %g %g %g\n", n, s[0], s[1], s[2], s[3],
                            q ? "yes" : "no", q ? q[0] : 0.0f, q ? q[1] : 0.0f, q ? q[2] : 0.0f, q ? q[3] : 0.0f);
            }
            for (uint32_t n = 86; n <= 92; ++n)
            {
                float s[4];
                std::memcpy(s, spr + 0x240u + n * 16u, 16);
                const float *q = vuQword(n);
                std::printf("[sbc:water]   VU%u staged %g %g %g %g sent %s %g %g %g %g\n", n, s[0], s[1], s[2], s[3],
                            q ? "yes" : "no", q ? q[0] : 0.0f, q ? q[1] : 0.0f, q ? q[2] : 0.0f, q ? q[3] : 0.0f);
            }
            std::printf("[sbc:water]   ambient %g %g %g L0 colour %g %g %g dir %g %g %g\n", lights.ambient[0], lights.ambient[1],
                        lights.ambient[2], lights.colour[0][0], lights.colour[0][1], lights.colour[0][2], lights.direction[0][0],
                        lights.direction[1][0], lights.direction[2][0]);
            if (tex.texture)
            {
                uint64_t sum[4] = {0, 0, 0, 0};
                for (uint32_t c : tex.texture->rgba)
                    for (int k = 0; k < 4; ++k)
                        sum[k] += (c >> (8 * k)) & 0xFFu;
                const uint64_t n = tex.texture->rgba.empty() ? 1 : tex.texture->rgba.size();
                std::printf("[sbc:water]   texture %08x %ux%u TCC %d uScale %g vScale %g mean %llu %llu %llu alpha %llu\n",
                            g_waterImage, tex.texture->width, tex.texture->height, tex.alpha ? 1 : 0, tex.uScale, tex.vScale,
                            static_cast<unsigned long long>(sum[0] / n), static_cast<unsigned long long>(sum[1] / n),
                            static_cast<unsigned long long>(sum[2] / n), static_cast<unsigned long long>(sum[3] / n));
                if (FILE *f = std::fopen("build/water_texture.pam", "wb"))
                {
                    std::fprintf(f, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n",
                                 tex.texture->width, tex.texture->height);
                    for (uint32_t c : tex.texture->rgba)
                    {
                        const unsigned char px[4] = {static_cast<unsigned char>(c), static_cast<unsigned char>(c >> 8),
                                                     static_cast<unsigned char>(c >> 16), static_cast<unsigned char>(c >> 24)};
                        std::fwrite(px, 1, 4, f);
                    }
                    std::fclose(f);
                }
            }
            for (uint32_t r = 0; r < height; r += height / 4 ? height / 4 : 1)
                std::printf("[sbc:water]   row %u colour %08x %08x uv %.3f %.3f\n", r, grid[r * width].rgba,
                            grid[r * width + width / 2].rgba, grid[r * width + width / 2].u, grid[r * width + width / 2].v);
        }
        // The shore foam (descriptor +0x24), as the water module draws it (0x13f594 on): the frame's green set to 25, then
        // 32 flat layers (huge quads, the plane's height - 0.008 down to + 0.054 in steps of 0.002, y down) drawn depth
        // tested against the ground, no depth written, each adding FIX 3 or 4 (103 in all) to green where it lies above
        // the ground; that count is moved into the frame's alpha (a 16-bit copy), the plane drawn with its alpha masked
        // (FBMSK 0xff000000), then the plane again in mode 2 (colour VU108 = 128 on PRIM 0x7c, ST 0: the texture's corner
        // texel) blended by the destination alpha (ALPHA 0x11: (Cd - texel) Ad + texel). Where the ground lies within 0.06
        // under the layers the water turns toward that grey: a thin bright line along the waterline, which moves up and
        // down the sand with the plane's tide (object + 0x74, 300 game frames). The layers' heights come from the
        // module's globals (0x3d46b0 step, 0x3d46b8 count, 0x3d46c0 first, 0x3d46c8 / 0x3d46d0 the count's start and
        // sum), constant in every RAM snapshot taken. Here the layers write the frame's alpha directly, top down, each the
        // count so far (the deepest one above the ground is the last to pass), the plane keeps the alpha, and the last
        // pass reads it (checked against a PCSX2 GS dump of the beach). SBC_3D_NO_FOAM=1 leaves it out.
        static const bool noFoam = std::getenv("SBC_3D_NO_FOAM") != nullptr; // a diagnostic
        const bool foam = !noFoam && (rd32(desc + 0x24) & 0xFFu);
        const auto custom = [&](std::vector<Vertex> &&v, auto &&set) {
            const size_t before = g_meshes.size();
            keep(toScreen, tex, std::move(v), false, nullptr, false);
            for (size_t i = before; i < g_meshes.size(); ++i)
                set(g_meshes[i].material);
        };
        std::vector<Vertex> water = triangles;
        if (foam)
        {
            // The game's extent (VU88 -4000, steps of 8000), not the plane's: the plane's edge vertices carry their wave
            // heights, so flat layers cut at the grid's edge left a strip inside that edge with no count, and the last
            // pass drew it as a thin grey line across the open water wherever the edge was in view (PCSX2: none).
            const float xa = -4000.0f, xb = 4000.0f, za = -4000.0f, zb = 4000.0f;
            const auto layer = [&](float y, uint32_t alpha) {
                Vertex a, b, c, d;
                a.x = xa, a.z = za, b.x = xb, b.z = za, c.x = xa, c.z = zb, d.x = xb, d.z = zb;
                for (Vertex *v : {&a, &b, &c, &d})
                {
                    v->y = y; // the layers' VU88.y is 0: the object's height plus the offset
                    v->rgba = alpha << 24;
                }
                return std::vector<Vertex>{a, c, b, b, c, d};
            };
            // The count's start, over the plane (the game clears the whole screen's green).
            custom(layer(0.0f, 25u), [](Material &m) {
                m.blend = Material::Blend::AlphaOnly;
                m.alphaTest = false;
                m.depthTest = false;
                m.depthWrite = false;
            });
            static const uint8_t fix[32] = {3, 3, 3, 3, 4, 3, 3, 3, 3, 4, 3, 3, 3, 4, 3, 3, 3, 3, 4, 3, 3, 3, 4, 3, 3, 3, 3, 4, 3, 3, 3, 4};
            uint32_t count = 25;
            for (int i = 0; i < 32; ++i)
            {
                count += fix[i];
                custom(layer(-0.008f + 0.002f * static_cast<float>(i), count), [](Material &m) {
                    m.blend = Material::Blend::AlphaOnly;
                    m.alphaTest = false;
                    m.depthTest = true;
                    m.depthWrite = false;
                });
            }
        }
        ++g_primitives;
        {
            const size_t before = g_meshes.size();
            keep(toScreen, tex, std::move(triangles), tex.texture != nullptr, nullptr, false);
            if (foam)
                for (size_t i = before; i < g_meshes.size(); ++i)
                    g_meshes[i].material.colourMask = 0x7u; // the count stays in the alpha
            if (const char *e = SBC_ENV("SBC_TRACE_WATER"); e && render::frames() == std::strtoull(e, nullptr, 0))
                for (size_t i = before; i < g_meshes.size(); ++i)
                {
                    const Material &m = g_meshes[i].material;
                    std::printf("[sbc:water]   mesh %zu: depthWrite %d depthTest %d alphaTest %d func %d ref %u blend %d gsBlend %d "
                                "mask %x textured %d\n",
                                i, m.depthWrite, m.depthTest, m.alphaTest, static_cast<int>(m.alphaFunc), m.alphaRef,
                                static_cast<int>(m.blend), m.gsBlend, m.colourMask, m.textured);
                }
        }
        if (foam)
        {
            // PRIM 0x7c (textured), the colour VU108 = 128 (the texel modulated by 1.0). Its ST are all 0 (mode 2 sends no texture coordinates): every pixel takes the sphere map's corner texel, the
            // light grey outside the disc (136, 139, 140), so the shallow strip turns grey: the PS2's bright line along the
            // waterline, which rises and falls with the plane's tide. SBC_3D_FOAM_SHOW=ad draws white by the count instead
            // (white where few layers passed; a diagnostic).
            static const bool showAd = [] {
                const char *show = std::getenv("SBC_3D_FOAM_SHOW");
                return show && std::strcmp(show, "ad") == 0;
            }();
            for (Vertex &v : water)
            {
                v.rgba = showAd ? 0x80ffffffu : 0x80808080u;
                v.u = v.v = 0.0f;
            }
            const size_t before = g_meshes.size();
            keep(toScreen, tex, std::move(water), tex.texture != nullptr && !showAd, nullptr, false);
            for (size_t i = before; i < g_meshes.size(); ++i)
            {
                Material &m = g_meshes[i].material;
                m.gsBlend = true;
                m.blendA = 1; // Cd
                m.blendB = 0; // Cs
                m.blendC = 1; // Ad
                m.blendD = 0; // Cs
                m.alphaTest = false;
                m.depthWrite = false;
                m.colourMask = 0x7u;
            }
        }
        return false;
    }

    // The "HiWater" module (0x389000-0x38d000; the stage's water entries whose +0x10 has 0x10000, 0x141de0 -> 0x389b10)
    // draws a rippling sheet with the water's VU1 program (0x3c6e20), 0x38b8f0 for each of the 20 slots at 0x63e640
    // (0x1a0 bytes; the object at +0x194). 0x38badc, after its TexGetTEXimage(*(object + 0x50)): s5 the TEXimage.
    namespace
    {
        uint32_t g_hiWaterImage = 0;
    }
    bool hiWaterImageSite(uint8_t *, R5900Context *ctx, Runtime *, uint32_t)
    {
        g_hiWaterImage = ctx->r[21].uw[0];
        return false;
    }

    // 0x38bf44, the object's matrix (*(object + 0x14) + 0x40) in VU 0-3, its material (VU 56-58, 0x22a830(object +
    // 0x54)) and lights staged, before 0x38b550 sends the surface: s0 the object, *(object) its mesh, *(mesh + 0x30) the
    // grid ("mWTR": +0, +4 the window's first cell in x, z; +8 the cell; +0xc, +0x10 the window's cells; +0x14, +0x18 the
    // whole sheet's cells; +0x3c the window's heights, (+0xc + 1) x (+0x10 + 1) floats, x fastest). The window is a
    // rippling mesh (0x38b380: y the height, the border's 0; the normal from the neighbours' differences over one cell);
    // the eight blocks around it (0x38c260, the flags at object + 0x60, those past the sheet's edge cleared) are flat (normal
    // (0, -1, 0)) out to the sheet's edges. Shaded as the water plane (shadeWater): M_21_01's vault, a faint blue sheet
    // (alpha 38) over the floor, ALPHA 0x44, depth written. SBC_3D_NO_HIWATER=1 leaves it out (a diagnostic).
    bool hiWaterSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        g_ram = rdram;
        static const bool noHiWater = std::getenv("SBC_3D_NO_HIWATER") != nullptr;
        if (off() || noHiWater)
            return false;
        const uint32_t object = ctx->r[16].uw[0];
        const uint32_t mesh = object ? rd32(object) : 0, grid = mesh ? rd32(mesh + 0x30) : 0;
        if (!grid)
            return false;
        const auto f32 = [](uint32_t a) {
            float v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 4);
            return v;
        };
        const int32_t x0 = static_cast<int32_t>(rd32(grid)), z0 = static_cast<int32_t>(rd32(grid + 4));
        const int32_t width = static_cast<int32_t>(rd32(grid + 0xc)), height = static_cast<int32_t>(rd32(grid + 0x10));
        const int32_t totalX = static_cast<int32_t>(rd32(grid + 0x14)), totalZ = static_cast<int32_t>(rd32(grid + 0x18));
        const float cell = f32(grid + 8);
        const uint32_t heights = rd32(grid + 0x3c);
        if (!heights || width < 1 || height < 1 || width > 1024 || height > 1024 || totalX < 1 || totalZ < 1 ||
            totalX > 100000 || totalZ > 100000 || !(cell > 0))
            return false;
        g_currentPrim = object;
        g_gp = ctx->r[28].uw[0];
        g_bucket = rd32(g_gp - 0x7e80u);
        const uint8_t *spr = bozo::port::scratchpad(rt);
        Matrix objectMatrix, screen, toScreen;
        matrixAt(spr, 0x240u, objectMatrix);
        matrixAt(spr, 0x240u + 48u * 16u, screen);
        multiply(objectMatrix, screen, toScreen);
        ObjectScope scope(object, objectMatrix, screen);
        const WaterLook look = waterLookOf(spr, objectMatrix);
        const uint32_t saved = g_textureImage;
        g_textureImage = g_hiWaterImage;
        g_ownTexture = true; // the module uploads its texture itself (TexLoadImagePacket): the register shadow is another draw's
        const MaterialTexture tex = materialTexture();
        g_ownTexture = false;
        g_textureImage = saved;
        // The window: heights at the vertices, 0 on its border (0x38b380), the normal (dx, -cell, dz) from the central
        // differences, as the VU program builds it (its texture coordinates match PCSX2's GS dumps at every vertex, cells
        // 0.75 and 1.5): the slope over one cell, not two, so the ripples tilt it twice as much as the surface's own
        // normal would.
        const auto h = [&](int32_t r, int32_t k) {
            if (r <= 0 || k <= 0 || r >= height || k >= width)
                return 0.0f;
            return f32(heights + static_cast<uint32_t>(r * (width + 1) + k) * 4u);
        };
        std::vector<Vertex> triangles;
        std::vector<Vertex> row0, row1;
        const auto quadRows = [&](const std::vector<Vertex> &a, const std::vector<Vertex> &b) {
            for (size_t k = 0; k + 1 < a.size(); ++k)
                triangles.insert(triangles.end(), {a[k], b[k], a[k + 1], b[k], b[k + 1], a[k + 1]});
        };
        for (int32_t r = 0; r <= height; ++r)
        {
            row1.assign(static_cast<size_t>(width) + 1, Vertex{});
            for (int32_t k = 0; k <= width; ++k)
            {
                Vertex &o = row1[static_cast<size_t>(k)];
                o.x = static_cast<float>(x0 + k) * cell;
                o.y = h(r, k);
                o.z = static_cast<float>(z0 + r) * cell;
                const float n[3] = {h(r, k + 1) - h(r, k - 1), -cell, h(r + 1, k) - h(r - 1, k)};
                shadeWater(o, n, look, tex);
            }
            if (r)
                quadRows(row0, row1);
            row0.swap(row1);
        }
        // The eight flat blocks around it, out to the sheet's edges (a block past an edge is not drawn), cut in steps of
        // at most ten cells (the texture follows the reflected eye vector, interpolated between the vertices).
        const float xs[4] = {0.0f, static_cast<float>(x0) * cell, static_cast<float>(x0 + width) * cell, static_cast<float>(totalX) * cell};
        const float zs[4] = {0.0f, static_cast<float>(z0) * cell, static_cast<float>(z0 + height) * cell, static_cast<float>(totalZ) * cell};
        const float up[3] = {0.0f, -1.0f, 0.0f};
        for (int bz = 0; bz < 3; ++bz)
            for (int bx = 0; bx < 3; ++bx)
            {
                if ((bx == 1 && bz == 1) || !(xs[bx + 1] > xs[bx]) || !(zs[bz + 1] > zs[bz]))
                    continue;
                const int nx = std::max(1, static_cast<int>(std::ceil((xs[bx + 1] - xs[bx]) / (10.0f * cell))));
                const int nz = std::max(1, static_cast<int>(std::ceil((zs[bz + 1] - zs[bz]) / (10.0f * cell))));
                for (int r = 0; r <= nz; ++r)
                {
                    row1.assign(static_cast<size_t>(nx) + 1, Vertex{});
                    for (int k = 0; k <= nx; ++k)
                    {
                        Vertex &o = row1[static_cast<size_t>(k)];
                        o.x = xs[bx] + (xs[bx + 1] - xs[bx]) * static_cast<float>(k) / static_cast<float>(nx);
                        o.y = 0.0f;
                        o.z = zs[bz] + (zs[bz + 1] - zs[bz]) * static_cast<float>(r) / static_cast<float>(nz);
                        shadeWater(o, up, look, tex);
                    }
                    if (r)
                        quadRows(row0, row1);
                    row0.swap(row1);
                }
            }
        if (static int traced = 0; trace() && traced++ < 2)
            std::printf("[sbc:3d] hiwater %08x: window %d,%d %dx%d of %dx%d, cell %g, TEXimage %08x, colour %08x, %zu triangles\n",
                        object, x0, z0, width, height, totalX, totalZ, cell, g_hiWaterImage, triangles.empty() ? 0u : triangles[0].rgba,
                        triangles.size() / 3);
        // The VU program culls the back faces (0x2260 on: the screen cross product's z, times the winding's sign, not
        // positive sets the ADC bit): the sheet seen from below (M_20_01's sea) is not drawn. SBC_3D_HIWATER_CULL=-1
        // keeps the other side instead (a diagnostic).
        static const float cullSign = [] {
            const char *e = std::getenv("SBC_3D_HIWATER_CULL");
            return e ? static_cast<float>(std::atof(e)) : 1.0f;
        }();
        if (cullSign != 0)
        {
            size_t kept = 0;
            for (size_t i = 0; i + 2 < triangles.size(); i += 3)
            {
                if (cullSign * facing(toScreen, &triangles[i]) <= 0)
                    continue;
                for (int c = 0; c < 3; ++c)
                    triangles[kept + c] = triangles[i + c];
                kept += 3;
            }
            triangles.resize(kept);
        }
        if (static int traced = 0; trace() && traced++ < 2)
            std::printf("[sbc:3d] hiwater %08x: %zu triangles facing the camera\n", object, triangles.size() / 3);
        ++g_primitives;
        keep(toScreen, tex, std::move(triangles), tex.texture != nullptr, nullptr, false);
        return false;
    }

    // Type 88's driver at 0x23a898, after 0x23aea0 left the bone slots' matrices in the scratchpad: s4 the primitive.
    bool skinnedSite(uint8_t *rdram, R5900Context *ctx, Runtime *rt, uint32_t)
    {
        g_ram = rdram;
        const uint32_t prim = ctx->r[20].uw[0];
        static const bool noSkin = std::getenv("SBC_3D_NO_SKIN") != nullptr; // a diagnostic
        if (off() || noSkin || !prim)
            return false;
        g_currentPrim = prim;
        g_gp = ctx->r[28].uw[0];
        g_bucket = rd32(g_gp - 0x7e80u);
        ++g_primitives;
        ++g_skinned;
        const uint8_t *spr = bozo::port::scratchpad(rt);
        g_spr = spr;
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
        // The bones' matrices are world matrices (0x23aea0: a node's world matrix times its bind inverse); with several
        // bones 0x23aea0 takes an origin off their translations (*(gp - 0x7c60) + 0x7a0, VU 122), and the VU program puts
        // it back: the character's place is that origin, not the object's matrix (VU 0-3: a driver's is the vehicle's
        // seat, elsewhere). SBC_3D_SKIN_OBJECT_PLACE=1: the object's translation (a diagnostic, the earlier choice).
        const float *origin = reinterpret_cast<const float *>(spr + 0x240u + 0x7a0u);
        static const bool objectPlace = SBC_ENV("SBC_3D_SKIN_OBJECT_PLACE") != nullptr;
        Matrix place = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0},
                        {objectPlace ? object[3][0] : origin[0], objectPlace ? object[3][1] : origin[1],
                         objectPlace ? object[3][2] : origin[2], 1}};
        multiply(boneCount > 1 ? place : object, screen, toScreen);
        ObjectScope scope(prim, boneCount > 1 ? place : object, screen);
        if (static const bool noObject = std::getenv("SBC_3D_SKIN_NO_OBJECT") != nullptr; noObject && boneCount > 1)
            std::memcpy(toScreen, screen, sizeof screen); // a diagnostic
        if (const char *e = SBC_ENV("SBC_TRACE_OBJECTS"); e && render::frames() == std::strtoull(e, nullptr, 0))
            std::printf("[sbc:obj] skinned %08x bones %u texture %08x object t %.3f %.3f %.3f origin %.3f %.3f %.3f\n", prim,
                        boneCount, g_textureImage, object[3][0], object[3][1], object[3][2], origin[0], origin[1], origin[2]);
        const MaterialTexture t = materialTexture();
        // The driver picks the program set by the bone count (0x23a990): under 2 bones set 1 (0x900.., L_09d0), whose
        // kernels light with the setup program's vf5-vf7 (the lights turned into the object's space by its normalized
        // rows, the object's matrix being the one bone's) and the stored normal; from 2 bones set 3 (0x4d0.., L_0570),
        // which loads VU 64-66 as they are (L_0e98) and lights the normal the skinning kernels (L_1330: L_2d00.. for 2-6
        // bones, L_1418 for 7-8) passed through the weighted bones' matrices, not normalized again.
        // SBC_3D_BIND_NORMALS=1: the world lights on the stored normal for both (a diagnostic, the earlier choice).
        static const bool bindNormals = std::getenv("SBC_3D_BIND_NORMALS") != nullptr;
        Lights lights = lightsOf(spr, object, boneCount < 2 && !bindNormals);
        // Flags 0x800: toon (0x23abf8): CLAMP 5, VU108 the toon colour table's qword x the global colour as for type 72,
        // the entry from 0x42afb0 (vi2 5 / 0x85: L_1a40 puts s, t = 0.5 + 0.5 n . L0, 0.5, L_25f8 colours it) — the
        // skin's ramp (the faces, arms). SBC_3D_NO_TOON=1: Lambert with the mesh's s, t (a diagnostic).
        static const bool noToon = std::getenv("SBC_3D_NO_TOON") != nullptr;
        if (!noToon && (rd32(prim + 8) & 0x800u) && lights.on)
            makeToon(lights, spr, rd32(prim + 8));
        else
            unlitMode(lights, prim);
        if (traceChain())
            std::printf("[sbc:chain] skinned %08x modes %08x diffuse %g %g %g emission %g %g %g chain %08x resets %llu\n", prim,
                        modeBits(prim), lights.diffuse[0], lights.diffuse[1], lights.diffuse[2], lights.emission[0], lights.emission[1],
                        lights.emission[2], rd32(g_gp - 0x7d10u), static_cast<unsigned long long>(g_chainResets));
        if (traceChain())
            for (uint32_t n : {64u, 65u, 66u, 67u, 72u, 75u})
            {
                const float *sent = vuQword(n), *staged = reinterpret_cast<const float *>(spr + 0x240u + n * 16u);
                std::printf("[sbc:chain]   VU%u staged %.3f %.3f %.3f %.3f sent %s %.3f %.3f %.3f %.3f\n", n, staged[0], staged[1],
                            staged[2], staged[3], sent ? "yes" : "no", sent ? sent[0] : 0.0f, sent ? sent[1] : 0.0f,
                            sent ? sent[2] : 0.0f, sent ? sent[3] : 0.0f);
            }
        if (const char *e = SBC_ENV("SBC_TRACE_LIGHTS"); e && render::frames() == std::strtoull(e, nullptr, 0))
        {
            const float *v = reinterpret_cast<const float *>(spr + 0x240u + 64u * 16u);
            std::printf("[sbc:lights] %08x bones %u material %08x diffuse %g %g %g emission %g %g %g TEXimage %08x L0 %.2f %.2f "
                        "%.2f\n",
                        prim, boneCount, g_material, lights.diffuse[0], lights.diffuse[1], lights.diffuse[2], lights.emission[0],
                        lights.emission[1], lights.emission[2], g_textureImage, v[0], v[4], v[8]);
        }
        const MaterialColour material = materialColourOf(spr, ctx->r[28].uw[0]);
        std::vector<Vertex> lists[4];
        batches(prim + 0x30, [&](uint32_t count, uint32_t stride, uint32_t at, uint32_t gsPrim) {
            if (skipUntextured(gsPrim))
                return;
            strip(count, stride, at, t, lights, material, lists[kindOf(gsPrim)], [&](uint32_t v, float scale, Vertex &o, float *normal) {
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
                // From 2 bones the kernels light the skinned normal as it comes out (scale and weights included).
                if (boneCount > 1 && !bindNormals)
                    for (int j = 0; j < 3; ++j)
                        normal[j] = n[j];
            });
        });
        (void)identity;
        const std::vector<Vertex> &triangles = !lists[3].empty() ? lists[3] : lists[1];
        if (static int traced = 0; SBC_ENV("SBC_TRACE_SKIN") && render::frames() >= std::strtoull(SBC_ENV("SBC_TRACE_SKIN"), nullptr, 0) && traced < 40 && !triangles.empty())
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
        PoseScope posed;
        keepAll(toScreen, t, lists, spr, outlineOf(prim, prim + 0x30, spr), lights.on && !lights.toon);
        return false; // the driver goes on (its VU packets are not drawn)
    }

    void install(bozo::port::Registry &r)
    {
        r.registerFunction(0x237df0, drawGeometry); // IMD type 72, mode 4
        r.registerFunction(0x23b1f0, drawGeometry); // IMD type 73 (a colour a vertex), mode 4
        r.registerFunction(0x230750, drawGeometry); // IMD type 64 (72 with float vertices), mode 4
        r.registerFunction(0x235420, drawGeometry); // IMD type 65 (73 with float vertices), mode 4
    }

    namespace
    {
        // The palette effects (kinds 1..6); SBC_NO_PALETTE_EFFECTS=1 leaves them out (a diagnostic).
        bool palettes() { return !SBC_ENV("SBC_NO_PALETTE_EFFECTS"); }

        // A 256-colour CLUT in RAM (CSM1: entries 8..15 and 16..23 of every 32 swapped) as a 256 x 1 texture, kept while
        // its bytes stay the same.
        std::shared_ptr<const Texture> palette(uint32_t clut)
        {
            static std::map<uint32_t, std::shared_ptr<Texture>> made;
            static uint64_t versions = 0;
            std::vector<uint32_t> rgba(256);
            for (uint32_t i = 0; i < 256; ++i)
            {
                uint32_t x, y;
                bozo::render::csm1Position(i, x, y);
                rgba[i] = rd32(clut + (y * 16u + x) * 4u);
            }
            std::shared_ptr<Texture> &texture = made[clut];
            if (!texture || texture->rgba != rgba)
            {
                auto fresh = std::make_shared<Texture>();
                fresh->width = 256;
                fresh->height = 1;
                fresh->rgba = std::move(rgba);
                fresh->key = 0x5342435000000000ull | clut; // "SBCP" and the CLUT's address
                fresh->version = ++versions;
                texture = fresh;
            }
            return texture;
        }

        // A Fill's colour (kind 0) as a palette of 256 equal entries (R in the low byte, alpha 0x80): the palette pass then
        // draws the fill with the GS's own blend in bytes, whatever the entry's blend and mode.
        std::shared_ptr<const Texture> solidPalette(uint32_t rgb)
        {
            static std::map<uint32_t, std::shared_ptr<Texture>> made;
            std::shared_ptr<Texture> &texture = made[rgb];
            if (!texture)
            {
                texture = std::make_shared<Texture>();
                texture->width = 256;
                texture->height = 1;
                texture->rgba.assign(256, 0x80000000u | (rgb & 0xFFFFFFu));
                texture->key = 0x5342434600000000ull | (rgb & 0xFFFFFFu); // "SBCF" and the colour
                texture->version = 1;
            }
            return texture;
        }
    } // namespace

    // ScrnEffHueAdd (0x1af6a0, each frame; the object at *(0x58bdf0)): the game turns the depth buffer into
    // D = min(255, Z >> (24 - p)) (ZSys 0x1adf20; p at +0x64f0), then for each enabled entry of the active page
    // (+0x6328; four of 0x38 bytes from +0x632c, a page 0xe0) writes Ad = CLUT[D] into the frame's alpha (DAlphaSys
    // 0x1adcd0; the CLUT from 0x1acf60: v = min(256, 256 ln(1 + D / 2^k) / ln(1 + 256 / 2^k)), Ad = (128 - v / 2) x
    // alpha (+4) x the global alpha (+0x64fc); flags +0x2c bit 0 takes v / 2, bit 1 reverses D) and fills the screen in
    // the entry's HSV colour (+0x14..+0x1c) blended by it (FillSys 0x1aee00): blend 2 adds, rgb += C Ad / 128. On the
    // beach two entries add a warm and a violet haze by distance (the lavender far scene and sky). Natively: one
    // additive full-screen draw per channel whose colour comes from the depth (the renderer's depth lookup, every D). Kinds
    // 1..6 (Sepia, GrayScale, Metalic, System; Neuhafen's grading) draw a palette by the scene's luminance instead, a
    // pass of their own each, in entry order (docs/RECOMP_NOTES.md).
    void screenEffects(Renderer &renderer, const bozo::render::Screen &screen, uint32_t object)
    {
        static const bool none = std::getenv("SBC_NO_SCREEN_EFFECTS") != nullptr; // a diagnostic
        if (none || !g_ram)
            return;
        const auto f32 = [](uint32_t a) {
            float v;
            std::memcpy(&v, g_ram + (a & 0x1FFFFFFu), 4);
            return v;
        };
        if (object < 0x100000u || object >= 0x2000000u)
            return;
        const uint32_t page = rd32(object + 0x6328u);
        if (page > 3)
            return;
        const float shift = f32(object + 0x64f0u + page * 8u), global = f32(object + 0x64fcu + page * 4u);
        if (!(shift >= 0 && shift <= 24))
            return;
        static std::map<uint32_t, bool> dumped; // SBC_DUMP_SCREFF=<kick>: each object once, build/tmp/screff_<object>.bin
        if (const char *at = SBC_ENV("SBC_DUMP_SCREFF"); at && !dumped[object] && render::frames() >= std::strtoull(at, nullptr, 10))
        {
            dumped[object] = true;
            char name[64];
            std::snprintf(name, sizeof name, "build/tmp/screff_%08x.bin", object);
            if (FILE *f = std::fopen(name, "wb"))
            {
                std::fwrite(&object, 4, 1, f);
                std::fwrite(g_ram + object, 1, 0x6600, f);
                std::fwrite(g_ram + 0x3eba80u, 1, 0x40, f);
                std::fclose(f);
                std::printf("[sbc:3d] screen effect object %08x dumped at frame %llu\n", object,
                            static_cast<unsigned long long>(render::frames()));
            }
        }
        // The entry's Ad at D (DAlphaSys's CLUT from 0x1acf60, one entry per D), a whole number as the GS has it.
        const auto alphaAt = [&](uint32_t e, int d) {
            const float alpha = f32(e + 4), b = std::pow(2.0f, f32(e + 0x30));
            const uint32_t flags = rd32(e + 0x2c);
            if (flags & 2u)
                d = 255 - d;
            if (rd32(e + 0x24) != 0)
            {
                // A curve from a table instead (0x1aceb0): the alpha byte of the table *(0x3eba80 + 4 x +0x28) at D
                // (none: the object's identity ramp at +0x2c00), a CLUT in CSM1 order; flags bit 0 takes 128 - it.
                // Egret Brook's two fills: the haze strongest in the middle distance, none on the nearest pixels.
                const uint32_t table = rd32(0x3eba80u + rd32(e + 0x28) * 4u);
                const uint32_t source = table ? table : object + 0x2c00u;
                const int slot = (d & ~0x18) | ((d & 8) << 1) | ((d & 0x10) >> 1);
                const int a = g_ram[(source + slot * 4u + 3u) & 0x1FFFFFFu];
                return std::floor(static_cast<float>((flags & 1u) ? 128 - a : a) * alpha * global);
            }
            const int curve = std::min(256, static_cast<int>(256.0f * std::log(1.0f + d / b) / std::log(1.0f + 256.0f / b)));
            const float base = (flags & 1u) ? static_cast<float>(curve >> 1) : 128.0f - static_cast<float>(curve >> 1);
            return std::floor(base * alpha * global);
        };
        // The same in 64 steps of four (the renderer's colour depth lookup, which the alpha passes below go through).
        const auto destinationAlpha = [&](uint32_t e, float ad[64]) {
            for (int bucket = 0; bucket < 64; ++bucket)
                ad[bucket] = alphaAt(e, bucket * 4 + 2);
        };
        const auto corner = [](float x, float y, float u, float v) {
            Vertex o;
            o.x = x, o.y = y, o.z = 0, o.u = u, o.v = v, o.rgba = 0x80808080u;
            return o;
        };
        const float x0 = screen.originX, y0 = screen.originY, x1 = x0 + screen.width, y1 = y0 + screen.height;
        const Vertex quad[6] = {corner(x0, y0, 0, 0), corner(x1, y0, 1, 0), corner(x0, y1, 0, 1),
                                corner(x1, y0, 1, 0), corner(x1, y1, 1, 1), corner(x0, y1, 0, 1)};
        static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        const auto depthProcessing = [&]() {
            auto processing = std::make_shared<Material::ImageProcessing>();
            processing->depthLookup = true;
            processing->depthColours = true;
            // The renderer's index is (1 - window depth) x scale = Z / depthMax x scale: one entry per four steps of D.
            processing->depthScale = screen.depthMax / (std::pow(2.0f, 24.0f - shift) * 4.0f);
            return processing;
        };
        const auto fullScreen = [] {
            Material m;
            m.textured = false;
            m.alphaTest = false;
            m.depthTest = false;
            m.depthWrite = false;
            return m;
        };

        // The fills (kind 0) in a row add up: their sum, drawn before the next kind's entry, one additive draw per
        // channel through the renderer's grey depth lookup (256 steps: every D, as the GS's CLUT has it; the empty
        // sky's D 0 takes Ad at 0, which a steep curve puts well above D 1..3's, M_03_03's b 2^1.25: 130 against 114).
        float added[256][3] = {};
        bool pending = false;
        const auto drawFills = [&]() {
            if (!pending)
                return;
            pending = false;
            for (int k = 0; k < 3; ++k)
            {
                auto processing = std::make_shared<Material::ImageProcessing>();
                processing->depthLookup = true;
                processing->depthScale = screen.depthMax / std::pow(2.0f, 24.0f - shift); // index D
                bool any = false;
                for (int d = 0; d < 256; ++d)
                {
                    processing->depthWeights[d] = std::min(1.0f, added[d][k]);
                    any = any || added[d][k] > 0;
                    added[d][k] = 0;
                }
                if (!any)
                    continue;
                Material m = fullScreen();
                m.blend = Material::Blend::Additive;
                m.colourMask = static_cast<uint8_t>(1u << k);
                m.imageProcessing = processing;
                renderer.draw(m, identity, quad, 6);
            }
        };

        // Kinds 1..6 look a palette up by the frame's luminance as the scene left it (0x1af120: R 38, G 75, B 14 in
        // 128ths, each a FIX pass): its copy in image 1. The game builds it once, before the entries (0x1afec4, when an
        // enabled entry's kind needs it: byte 0 of the kind's record at 0x3eb770 + kind x 20, kinds 1..6), so the
        // palettes see the scene without the entries' fills (M_13_01's grey grading after its violet haze).
        bool copied = false;
        constexpr uint8_t kSceneCopy = 1;
        const auto copyScene = [&]() {
            if (copied)
                return;
            copied = true;
            Material m = fullScreen();
            m.blend = Material::Blend::Opaque;
            m.fromFrame = 1;
            m.source = 0;
            m.target = kSceneCopy;
            m.nearest = true;
            renderer.draw(m, identity, quad, 6);
        };
        for (uint32_t i = 0; i < 4; ++i)
        {
            const uint32_t e = object + 0x632cu + page * 0xe0u + i * 0x38u;
            const uint32_t kind = rd32(e + 0xc), blend = rd32(e);
            if (g_ram[e + 8] && kind >= 1 && kind <= 6 && blend != 9 && blend != 10 && blend != 11)
                copyScene();
        }
        for (uint32_t i = 0; i < 4; ++i)
        {
            const uint32_t e = object + 0x632cu + page * 0xe0u + i * 0x38u;
            if (!g_ram[e + 8])
                continue;
            const uint32_t blend = rd32(e), kind = rd32(e + 0xc), mode = rd32(e + 0x20), flags = rd32(e + 0x2c);
            // A Fill's colour: the entry's HSV (degrees, 0..1, 0..1) to RGB (0x1ad9c0), 0..1 before the bytes.
            float rgb[3] = {0, 0, 0}, lift = 0;
            if (kind == 0)
            {
                const float h = f32(e + 0x14), s = f32(e + 0x18), v = f32(e + 0x1c);
                const float c = v * s, hh = std::fmod(h < 0 ? h + 360.0f : h, 360.0f) / 60.0f;
                const float x = c * (1 - std::fabs(std::fmod(hh, 2.0f) - 1));
                lift = v - c;
                switch (static_cast<int>(hh))
                {
                case 0: rgb[0] = c, rgb[1] = x, rgb[2] = 0; break;
                case 1: rgb[0] = x, rgb[1] = c, rgb[2] = 0; break;
                case 2: rgb[0] = 0, rgb[1] = c, rgb[2] = x; break;
                case 3: rgb[0] = 0, rgb[1] = x, rgb[2] = c; break;
                case 4: rgb[0] = x, rgb[1] = 0, rgb[2] = c; break;
                default: rgb[0] = c, rgb[1] = 0, rgb[2] = x; break;
                }
            }
            if (kind == 0 && blend == 2 && mode == 1)
            {
                for (int d = 0; d < 256; ++d)
                {
                    // Each entry is a fill of its own on the GS: an integer colour (the RGBAQ bytes), blended by
                    // (Cs x Ad) >> 7 + Cd, so every entry adds a whole number of levels, rounded down.
                    // SBC_HAZE_FLOAT=1 adds them unrounded (a diagnostic).
                    static const bool unrounded = std::getenv("SBC_HAZE_FLOAT") != nullptr;
                    const float ad = alphaAt(e, d);
                    for (int k = 0; k < 3; ++k)
                    {
                        const float colour = std::round(std::clamp(rgb[k] + lift, 0.0f, 1.0f) * 255.0f);
                        added[d][k] += unrounded ? (rgb[k] + lift) * ad / 128.0f : std::floor(colour * ad / 128.0f) / 255.0f;
                    }
                }
                pending = true;
                if (static int traced = 0; SBC_ENV("SBC_TRACE_HAZE") && traced++ < 4)
                    std::printf("[sbc:haze] entry %u rgb %.3f %.3f %.3f alpha %g global %g flags %x\n", i, rgb[0] + lift,
                                rgb[1] + lift, rgb[2] + lift, f32(e + 4), global, flags);
                continue;
            }
            // The other Fills (FillSys 0x1aee00: the same ALPHA table and C as below, the entry's colour as a sprite) and
            // kinds 1..6 (0x1ae820): the palette's entry at the pixel's luminance (a PSMT8H texture through the CLUT),
            // blended by the blend's A, B, D (0x3eb800) and, mode 1, the depth's Ad (DAlphaSys first writes it into the
            // frame's alpha), else FIX = 128 x alpha x global. The palette: kind 6 (System) a gradient of the table at
            // 0x3eba80 (entry +0x10; none: the object's identity ramp at +0x2c00), kinds 1..5 the one their per-frame
            // function made at +0x2c00 + (entry + 4) x 0x400.
            if (kind > 6 || blend > 6 || mode > 1 || !palettes())
            {
                if (static int traced = 0; traced++ < 4)
                    std::printf("[sbc:3d] screen effect entry %u: blend %u kind %u mode %u not drawn\n", i, blend, kind, mode);
                continue;
            }
            uint32_t clut = object + 0x2c00u + (i + 4) * 0x400u;
            if (kind == 6)
            {
                const uint32_t table = rd32(0x3eba80u + rd32(e + 0x10) * 4u);
                clut = table ? table : object + 0x2c00u;
            }
            drawFills();
            copyScene();
            if (mode == 1)
            {
                // DAlphaSys: Ad = CLUT[D] into the frame's alpha (its colour kept).
                float ad[64];
                destinationAlpha(e, ad);
                auto processing = depthProcessing();
                // The target keeps alpha 0x80 as 255: the byte that reads back as ad (floor(byte x 128 / 255)).
                for (int bucket = 0; bucket < 64; ++bucket)
                    processing->depthWeights[4 * bucket + 3] = std::min(1.0f, std::ceil(ad[bucket] * 255.0f / 128.0f) / 255.0f);
                Material m = fullScreen();
                m.blend = Material::Blend::AlphaOnly;
                m.imageProcessing = processing;
                renderer.draw(m, identity, quad, 6);
            }
            const uint32_t *form = reinterpret_cast<const uint32_t *>(g_ram + 0x3eb800u + blend * 16u);
            auto processing = std::make_shared<Material::ImageProcessing>();
            processing->paletteSource = kSceneCopy;
            processing->paletteWeights = {38, 75, 14};
            Material m = fullScreen();
            m.textured = true;
            m.textureFunction = Material::TextureFunction::Decal;
            m.nearest = true;
            m.gsBlend = true;
            m.blendA = static_cast<uint8_t>(form[0]);
            m.blendB = static_cast<uint8_t>(form[1]);
            m.blendD = static_cast<uint8_t>(form[2]);
            m.blendC = mode == 1 ? 1 : 2;
            const float fix = 128.0f * (f32(e + 4) * global);
            m.blendFix = mode == 1 ? 0x80 : static_cast<uint8_t>(std::clamp(fix, 0.0f, 255.0f));
            m.colourMask = 7; // FRAME.FBMSK 0xff000000: the frame's alpha kept
            m.imageProcessing = processing;
            uint32_t fill = 0;
            for (int k = 0; k < 3; ++k)
                fill |= static_cast<uint32_t>(std::round(std::clamp(rgb[k] + lift, 0.0f, 1.0f) * 255.0f)) << (8 * k);
            const auto texture = kind == 0 ? solidPalette(fill) : palette(clut);
            m.tex0 = texture->key;
            renderer.draw(m, identity, quad, 6, texture);
            if (static int traced = 0; SBC_ENV("SBC_TRACE_HAZE") && traced++ < 4)
                std::printf("[sbc:haze] entry %u kind %u blend %u (%u %u %u) mode %u fix %u palette %08x fill %06x\n", i, kind,
                            blend, form[0], form[1], form[2], mode, m.blendFix, kind == 0 ? 0u : clut, kind == 0 ? fill : 0u);
        }
        drawFills();
    }

    // The shadow volumes' darkening (shadowSite): the whole screen in its colour, by its ALPHA, where the stencil counts.
    void shadowDarkening(Renderer &renderer, const bozo::render::Screen &screen, const EffectCall &call)
    {
        static const bool none = SBC_ENV("SBC_3D_NO_SHADOW_VOLUMES") != nullptr; // a diagnostic
        if (none)
            return;
        if (static int traced = 0; SBC_ENV("SBC_TRACE_SHADOW") && traced++ < 8)
        {
            size_t volumes = 0;
            for (const Mesh &m : g_meshes)
                volumes += m.material.stencilOp != Material::StencilOp::None;
            std::printf("[sbc:shadow] darkening %08x ALPHA %02x bucket %u after %zu meshes; %zu volume meshes this frame\n",
                        call.colour, call.alpha, call.bucket, call.created, volumes);
        }
        const auto corner = [&](float x, float y) {
            Vertex o;
            o.x = x, o.y = y, o.z = 0, o.u = 0, o.v = 0, o.rgba = call.colour;
            return o;
        };
        const float x0 = screen.originX, y0 = screen.originY, x1 = x0 + screen.width, y1 = y0 + screen.height;
        const Vertex quad[6] = {corner(x0, y0), corner(x1, y0), corner(x0, y1), corner(x1, y0), corner(x1, y1), corner(x0, y1)};
        static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        Material m;
        m.textured = false;
        m.directColour = true;
        m.alphaTest = false;
        m.depthTest = false;
        m.depthWrite = false;
        m.gsBlend = true;
        m.blendA = call.alpha & 3u;
        m.blendB = (call.alpha >> 2) & 3u;
        m.blendC = (call.alpha >> 4) & 3u;
        m.blendD = (call.alpha >> 6) & 3u;
        m.colourMask = 7; // FRAME 0x8c: the frame's alpha (the count's copy) kept
        m.stencilNotZero = true;
        // SBC_3D_SHADOW_DIAG=1: the darkening in opaque red (where the count is); 2: without the count (everywhere).
        if (const char *diag = SBC_ENV("SBC_3D_SHADOW_DIAG"); diag && (diag[0] == '1' || diag[0] == '2'))
        {
            m.gsBlend = false;
            m.blend = Material::Blend::Opaque;
            m.stencilNotZero = diag[0] == '1';
            Vertex *v = const_cast<Vertex *>(quad);
            for (int i = 0; i < 6; ++i)
                v[i].rgba = 0x800000ffu;
        }
        renderer.draw(m, identity, quad, 6);
    }

    // A depth-of-field sprite (focusSite): the frame so far, read back at its UVs, blended by its FIX where the scene is
    // at or behind its Z plane.
    void focusSprite(Renderer &renderer, const bozo::render::Screen &screen, const EffectCall &call)
    {
        static const bool none = SBC_ENV("SBC_3D_NO_FOCUS") != nullptr; // a diagnostic
        if (none)
            return;
        // The nearest plane's Z can exceed the 24 bits the renderer's depth spans (the game's Z buffer is 32-bit, its
        // scene within 24): at the top it still passes everywhere the scene is.
        const float z = std::min(static_cast<float>(call.z), screen.depthMax);
        // The GS samples a pixel at its top left corner, the GPU at its centre: mode 1's half pixel up and left puts
        // the GS's samples on the texels' centres, a copy texel for pixel. Here that is the half pixel already, and
        // the game's would make each point sample read the texel up and left of its own (a diagonal smear, the
        // previous frame's fed back over the 20 frames).
        const int32_t centre = call.nearest ? 8 : 0;
        const float x0 = screen.originX + (call.offsetX + centre) / 16.0f;
        const float y0 = screen.originY + (call.offsetY + centre) / 16.0f;
        const float x1 = x0 + 640.0f, y1 = y0 + 448.0f;
        const float u0 = static_cast<float>(call.inset), v0 = u0, u1 = 640.0f - u0, v1 = 448.0f - v0;
        // HIGHLIGHT2 adds the vertex alpha (Af 4) to round the GS's truncating blend; the GPU's blend rounds already.
        const uint32_t rgba = call.colour & 0x00ffffffu;
        const auto corner = [&](float x, float y, float u, float v) {
            Vertex o;
            o.x = x, o.y = y, o.z = z, o.u = u, o.v = v, o.rgba = rgba;
            return o;
        };
        Vertex quad[6] = {corner(x0, y0, u0, v0), corner(x1, y0, u1, v0), corner(x0, y1, u0, v1),
                          corner(x1, y0, u1, v0), corner(x1, y1, u1, v1), corner(x0, y1, u0, v1)};
        static const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        Material m;
        m.textured = true;
        m.nearest = call.nearest;
        if (call.previous)
        {
            // Mode 1 reads the display buffer: the frame shown last, its UVs over the screen from 0 to 1. Its
            // planes blend that frame into this one, a motion blur trailing the hit's camera shake.
            m.fromFrame = 1;
            m.source = Material::kPreviousFrame;
            for (Vertex &v : quad)
                v.u /= 640.0f, v.v /= 448.0f;
        }
        else
            m.sampleTarget = true;
        m.clampU = m.clampV = true;
        m.textureFunction = Material::TextureFunction::Highlight2;
        m.textureAlpha = false;
        m.depthTest = true;
        m.depthWrite = false;
        m.gsBlend = true;
        m.blendA = 0, m.blendB = 1, m.blendC = 2, m.blendD = 1; // ALPHA 0x64
        m.blendFix = call.alpha;
        renderer.draw(m, identity, quad, 6);
    }

    bool pending() { return !g_meshes.empty() || !g_effectCalls.empty(); }

    bool drawsIntoFrame()
    {
        return !g_effectCalls.empty() || std::any_of(g_meshes.begin(), g_meshes.end(), [](const Mesh &m) { return !m.offscreen; });
    }

    std::vector<LateEffect> takeLateEffects() { return std::move(g_lateEffects); }

    void submit(Renderer &renderer, const bozo::render::Screen &screen)
    {
        static const bool wrapDepth = SBC_ENV("SBC_3D_WRAP_DEPTH") != nullptr; // a diagnostic: the earlier choice
        for (size_t i = 0; i < g_meshes.size(); ++i)
        {
            g_meshes[i].created = i;
            // The scene's triangles are cut at the camera's near plane here (keep()): a corner there a step past the
            // depth range is the nearest, not the farthest it would wrap to.
            g_meshes[i].material.depthClamp = !wrapDepth;
        }
        // The game's order: its packets go out bucket by bucket (the sky and the opaque world before the translucent
        // layers that blend over them), each bucket in the order its drivers wrote it.
        static const bool callOrder = std::getenv("SBC_3D_CALL_ORDER") != nullptr; // a diagnostic: the drivers' order
        // Their places sorted, not the meshes themselves (a mesh is most of a kilobyte).
        static std::vector<Mesh *> ordered;
        ordered.clear();
        for (Mesh &m : g_meshes)
            ordered.push_back(&m);
        if (!callOrder)
            std::stable_sort(ordered.begin(), ordered.end(), [](const Mesh *a, const Mesh *b) { return a->bucket < b->bucket; });
        for (size_t i = 0; i < ordered.size(); ++i)
            ordered[i]->order = i;
        if (const char *e = SBC_ENV("SBC_TRACE_HAZE_ORDER"); e && !g_meshes.empty() && pickKick(std::strtoull(e, nullptr, 0)))
            {
                std::printf("[sbc:order] haze bucket %u after %zu of %zu meshes, its packets from %08x (kick %llu)\n",
                            g_hazeBucket, g_hazeAt, g_meshes.size(), g_hazePacket,
                            static_cast<unsigned long long>(render::frames()));
                for (const Mesh *m : ordered)
                    std::printf("[sbc:order]   mesh %zu bucket %u prim %08x %s\n", m->order, m->bucket, m->prim,
                                m->order == g_hazeAt ? "<- haze before this one" : "");
            }
        if (trace() && !g_meshes.empty())
        {
            std::map<uint32_t, uint32_t> buckets;
            for (const Mesh &m : g_meshes)
                ++buckets[m.bucket];
            std::printf("[sbc:3d] buckets:");
            for (const auto &[b, n] : buckets)
                std::printf(" %u:%u", b, n);
            std::printf("\n");
        }
        // The screen effects where the game called them: after the meshes of earlier buckets and of their own bucket made
        // before the call. SBC_SCREEN_EFFECTS_LAST=1: all after the 3D (a diagnostic, the earlier choice).
        static const bool effectsLast = SBC_ENV("SBC_SCREEN_EFFECTS_LAST") != nullptr;
        // The calls in the meshes' order: by bucket (a later call can go into an earlier bucket: the depth of field
        // after the particles), in call order within one.
        std::stable_sort(g_effectCalls.begin(), g_effectCalls.end(),
                         [](const EffectCall &a, const EffectCall &b) { return a.bucket < b.bucket; });
        // A screen effect called after 2D of its own bucket (or of an earlier one) goes over that 2D on the console: the
        // menus' grading over their copy of the screen. draw2d::publish draws those among the 2D, after the 3D.
        g_lateEffects.clear();
        g_effectCalls.erase(std::remove_if(g_effectCalls.begin(), g_effectCalls.end(),
                                           [](const EffectCall &e) {
                                               if (e.shadow || e.focus || !draw2d::madeBefore(e.bucket, e.quads2d))
                                                   return false;
                                               g_lateEffects.push_back({e.object, e.bucket, e.quads2d});
                                               return true;
                                           }),
                            g_effectCalls.end());
        size_t next = 0;
        const auto before = [](const EffectCall &e, const Mesh &m) {
            return e.bucket < m.bucket || (e.bucket == m.bucket && e.created <= m.created);
        };
        for (const Mesh *mesh : ordered)
        {
            const Mesh &m = *mesh;
            while (!effectsLast && next < g_effectCalls.size() && before(g_effectCalls[next], m))
            {
                const EffectCall &call = g_effectCalls[next++];
                renderer.setKey(0); // full-screen: nothing to interpolate
                if (call.shadow)
                    shadowDarkening(renderer, screen, call);
                else if (call.focus)
                    focusSprite(renderer, screen, call);
                else
                    screenEffects(renderer, screen, call.object);
            }
            const uint32_t count = static_cast<uint32_t>(m.vertices.size());
            if (m.offscreen)
            {
                // Into the off-screen image: the target's pixel (X - offset) on the renderer's screen scaled to the image
                // (the renderer maps its screen onto a target's whole viewport). Not interpolated: the picture is the
                // game frame's.
                float matrix[16];
                std::memcpy(matrix, m.matrix, sizeof matrix);
                // In widescreen the game's cameras are 4/3 wider (wide::projectionSite) and the picture 0.75 as wide
                // about the target's middle; the sprite showing it keeps its 4:3 shape, so that is undone here.
                const float wideX = m.offscreenWide ? 4.0f / 3.0f : 1.0f;
                const float middle = m.offscreenX + m.offscreenWidth / 2.0f;
                const float sx = screen.width / m.offscreenWidth * wideX, sy = screen.height / m.offscreenHeight;
                const float tx = screen.originX + screen.width / m.offscreenWidth * (middle * (1.0f - wideX) - m.offscreenX);
                const float ty = screen.originY - m.offscreenY * sy;
                for (int c = 0; c < 4; ++c)
                {
                    matrix[4 * c + 0] = sx * matrix[4 * c + 0] + tx * matrix[4 * c + 3];
                    matrix[4 * c + 1] = sy * matrix[4 * c + 1] + ty * matrix[4 * c + 3];
                }
                renderer.setKey(0);
                renderer.draw(m.material, matrix, m.vertices.data(), count, m.texture);
                continue;
            }
            if (m.track && renderer.interpolating())
            {
                // Each triangle by the particle and its place in the quad (the failing texels' copy: the same ones).
                static thread_local std::vector<uint64_t> ids;
                ids.resize(count / 3u);
                for (uint32_t t = 0; t < count / 3u; ++t)
                    ids[t] = mixKey(uint64_t(m.track) << 8 | t) | 1u;
                renderer.drawTracked(m.material, m.vertices.data(), count, m.texture, ids.data());
                continue;
            }
            renderer.setKey(m.key, m.base);
            if (m.parts)
                renderer.setParts(m.camera, m.object);
            if (m.key && !m.pose.empty() && renderer.interpolating())
            {
                // A posed mesh: each triangle by the mesh (its key) and its number (clip pieces: none).
                static thread_local std::vector<uint64_t> ids;
                ids.resize(m.pose.size());
                for (size_t t = 0; t < ids.size(); ++t)
                    ids[t] = m.pose[t] ? mixKey(m.key ^ (uint64_t(m.pose[t]) << 1)) | 1u : 0u;
                renderer.drawTracked(m.material, m.matrix, m.vertices.data(), count, m.texture, ids.data());
                continue;
            }
            renderer.draw(m.material, m.matrix, m.vertices.data(), count, m.texture);
        }
        renderer.setKey(0);
        for (; next < g_effectCalls.size(); ++next)
        {
            const EffectCall &call = g_effectCalls[next];
            if (call.shadow)
                shadowDarkening(renderer, screen, call);
            else if (call.focus)
                focusSprite(renderer, screen, call);
            else
                screenEffects(renderer, screen, call.object);
        }
        g_effectCalls.clear();
        g_stencilFresh = true;
        if (trace() && !g_meshes.empty())
            std::printf("[sbc:3d] kick %llu: %zu meshes (%llu skinned), %llu triangles\n",
                        static_cast<unsigned long long>(render::frames()), g_meshes.size(),
                        static_cast<unsigned long long>(g_skinned), static_cast<unsigned long long>(g_triangles));
        g_meshes.clear();
        g_vertices.clear();
        nextPlaces();
        g_primitives = g_triangles = g_skinned = 0;
    }
} // namespace sbc::draw3d
