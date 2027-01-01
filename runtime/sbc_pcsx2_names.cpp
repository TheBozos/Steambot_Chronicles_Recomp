// The names PCSX2 gives the game's textures (bozo/render/pcsx2_names.h), so that a texture pack made for PCSX2 is found.
// PCSX2 hashes a texture as the GS holds it: its blocks of 256 bytes, each in the GS's own arrangement of its pixels. The
// game uploads a texture in the format it is drawn with (TIM2 data, rows from the top), so its blocks are its rows
// arranged here; no GS memory is kept. Checked against PCSX2's own texture dump of the same places (docs/RECOMP_NOTES.md,
// "PCSX2's texture packs").
#include "sbc_port.h"

#include "bozo/render/pcsx2_names.h"
#include "bozo/xxh3.h"

#include <bit>
#include <cstdio>
#include <cstring>

namespace sbc::draw2d
{
    namespace
    {
        // The place of each pixel in its block: CT32 words, T8 bytes, T4 nibbles.
        constexpr uint8_t kColumn32[8][8] = {{0, 1, 4, 5, 8, 9, 12, 13},         {2, 3, 6, 7, 10, 11, 14, 15},
                                             {16, 17, 20, 21, 24, 25, 28, 29},   {18, 19, 22, 23, 26, 27, 30, 31},
                                             {32, 33, 36, 37, 40, 41, 44, 45},   {34, 35, 38, 39, 42, 43, 46, 47},
                                             {48, 49, 52, 53, 56, 57, 60, 61},   {50, 51, 54, 55, 58, 59, 62, 63}};
        constexpr uint8_t kColumn8[16][16] = {
            {0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54},
            {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62},
            {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23},
            {41, 45, 57, 61, 9, 13, 25, 29, 43, 47, 59, 63, 11, 15, 27, 31},
            {96, 100, 112, 116, 64, 68, 80, 84, 98, 102, 114, 118, 66, 70, 82, 86},
            {104, 108, 120, 124, 72, 76, 88, 92, 106, 110, 122, 126, 74, 78, 90, 94},
            {65, 69, 81, 85, 97, 101, 113, 117, 67, 71, 83, 87, 99, 103, 115, 119},
            {73, 77, 89, 93, 105, 109, 121, 125, 75, 79, 91, 95, 107, 111, 123, 127},
            {128, 132, 144, 148, 160, 164, 176, 180, 130, 134, 146, 150, 162, 166, 178, 182},
            {136, 140, 152, 156, 168, 172, 184, 188, 138, 142, 154, 158, 170, 174, 186, 190},
            {161, 165, 177, 181, 129, 133, 145, 149, 163, 167, 179, 183, 131, 135, 147, 151},
            {169, 173, 185, 189, 137, 141, 153, 157, 171, 175, 187, 191, 139, 143, 155, 159},
            {224, 228, 240, 244, 192, 196, 208, 212, 226, 230, 242, 246, 194, 198, 210, 214},
            {232, 236, 248, 252, 200, 204, 216, 220, 234, 238, 250, 254, 202, 206, 218, 222},
            {193, 197, 209, 213, 225, 229, 241, 245, 195, 199, 211, 215, 227, 231, 243, 247},
            {201, 205, 217, 221, 233, 237, 249, 253, 203, 207, 219, 223, 235, 239, 251, 255}};
        constexpr uint16_t kColumn4[16][32] = {
            {0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106, 4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110},
            {16, 24, 48, 56, 80, 88, 112, 120, 18, 26, 50, 58, 82, 90, 114, 122, 20, 28, 52, 60, 84, 92, 116, 124, 22, 30, 54, 62, 86, 94, 118, 126},
            {65, 73, 97, 105, 1, 9, 33, 41, 67, 75, 99, 107, 3, 11, 35, 43, 69, 77, 101, 109, 5, 13, 37, 45, 71, 79, 103, 111, 7, 15, 39, 47},
            {81, 89, 113, 121, 17, 25, 49, 57, 83, 91, 115, 123, 19, 27, 51, 59, 85, 93, 117, 125, 21, 29, 53, 61, 87, 95, 119, 127, 23, 31, 55, 63},
            {192, 200, 224, 232, 128, 136, 160, 168, 194, 202, 226, 234, 130, 138, 162, 170, 196, 204, 228, 236, 132, 140, 164, 172, 198, 206, 230, 238, 134, 142, 166, 174},
            {208, 216, 240, 248, 144, 152, 176, 184, 210, 218, 242, 250, 146, 154, 178, 186, 212, 220, 244, 252, 148, 156, 180, 188, 214, 222, 246, 254, 150, 158, 182, 190},
            {129, 137, 161, 169, 193, 201, 225, 233, 131, 139, 163, 171, 195, 203, 227, 235, 133, 141, 165, 173, 197, 205, 229, 237, 135, 143, 167, 175, 199, 207, 231, 239},
            {145, 153, 177, 185, 209, 217, 241, 249, 147, 155, 179, 187, 211, 219, 243, 251, 149, 157, 181, 189, 213, 221, 245, 253, 151, 159, 183, 191, 215, 223, 247, 255},
            {256, 264, 288, 296, 320, 328, 352, 360, 258, 266, 290, 298, 322, 330, 354, 362, 260, 268, 292, 300, 324, 332, 356, 364, 262, 270, 294, 302, 326, 334, 358, 366},
            {272, 280, 304, 312, 336, 344, 368, 376, 274, 282, 306, 314, 338, 346, 370, 378, 276, 284, 308, 316, 340, 348, 372, 380, 278, 286, 310, 318, 342, 350, 374, 382},
            {321, 329, 353, 361, 257, 265, 289, 297, 323, 331, 355, 363, 259, 267, 291, 299, 325, 333, 357, 365, 261, 269, 293, 301, 327, 335, 359, 367, 263, 271, 295, 303},
            {337, 345, 369, 377, 273, 281, 305, 313, 339, 347, 371, 379, 275, 283, 307, 315, 341, 349, 373, 381, 277, 285, 309, 317, 343, 351, 375, 383, 279, 287, 311, 319},
            {448, 456, 480, 488, 384, 392, 416, 424, 450, 458, 482, 490, 386, 394, 418, 426, 452, 460, 484, 492, 388, 396, 420, 428, 454, 462, 486, 494, 390, 398, 422, 430},
            {464, 472, 496, 504, 400, 408, 432, 440, 466, 474, 498, 506, 402, 410, 434, 442, 468, 476, 500, 508, 404, 412, 436, 444, 470, 478, 502, 510, 406, 414, 438, 446},
            {385, 393, 417, 425, 449, 457, 481, 489, 387, 395, 419, 427, 451, 459, 483, 491, 389, 397, 421, 429, 453, 461, 485, 493, 391, 399, 423, 431, 455, 463, 487, 495},
            {401, 409, 433, 441, 465, 473, 497, 505, 403, 411, 435, 443, 467, 475, 499, 507, 405, 413, 437, 445, 469, 477, 501, 509, 407, 415, 439, 447, 471, 479, 503, 511}};
    } // namespace

    uint64_t pcsx2Name(uint32_t psm, uint32_t width, uint32_t height, const uint8_t *texels, const std::vector<uint32_t> &palette,
                       uint64_t registers, const Part &part)
    {
        const uint32_t bits = psm == 0x14 ? 4u : psm == 0x13 ? 8u : psm == 0x00 ? 32u : 0u;
        if (bits == 0)
            return 0;
        // The size the GS draws it with, a power of two each way. Where less than that is drawn the game clamps to it
        // (CLAMP_1, region): PCSX2 then hashes the region's texels alone, and has the region's size in the name. A region of
        // the whole width is still hashed by blocks, all those it touches.
        uint32_t tw = static_cast<uint32_t>(registers >> 26) & 15u, th = static_cast<uint32_t>(registers >> 30) & 15u;
        if ((1u << tw) < width || (1u << th) < height)
            tw = std::bit_width(width - 1), th = std::bit_width(height - 1);
        const uint64_t tex0 = (uint64_t(psm) << 20) | (uint64_t(tw) << 26) | (uint64_t(th) << 30);
        const uint32_t w = part.width ? part.width : width, h = part.height ? part.height : height;
        bozo::render::Pcsx2Name name;
        name.regionWidth = w == (1u << tw) ? 0u : w;
        name.regionHeight = h == (1u << th) ? 0u : h;
        static std::vector<uint8_t> bytes; // what is hashed, in one piece
        if (!name.regionWidth && bozo::render::Pcsx2Name::hashedByBlocks(tex0))
        {
            const uint32_t bw = bits == 4 ? 32u : bits == 8 ? 16u : 8u, bh = bits == 32 ? 8u : 16u;
            const uint32_t top = part.y / bh * bh, bottom = (part.y + h + bh - 1) / bh * bh;
            bytes.assign(static_cast<size_t>(w) * (bottom - top) * bits / 8, 0);
            uint8_t *block = bytes.data();
            for (uint32_t y = top; y < bottom; y += bh)
                for (uint32_t x = 0; x < w; x += bw, block += 256)
                    for (uint32_t r = 0; r < bh && y + r < height; ++r)
                    {
                        const uint8_t *row = texels + (static_cast<size_t>(y + r) * width + x) * bits / 8;
                        if (bits == 32)
                            for (uint32_t c = 0; c < 8; ++c)
                                std::memcpy(block + kColumn32[r][c] * 4, row + c * 4, 4);
                        else if (bits == 8)
                            for (uint32_t c = 0; c < 16; ++c)
                                block[kColumn8[r][c]] = row[c];
                        else
                            for (uint32_t c = 0; c < 32; ++c)
                            {
                                const uint32_t index = (c & 1) ? row[c / 2] >> 4 : row[c / 2] & 15u, at = kColumn4[r][c];
                                block[at / 2] |= static_cast<uint8_t>(index << ((at & 1) * 4));
                            }
                    }
        }
        else // a region, or smaller than a block: its texels row by row, an index a byte
        {
            bytes.clear();
            for (uint32_t y = part.y; y < part.y + h; ++y)
                for (uint32_t x = part.x; x < part.x + w; ++x)
                {
                    const size_t i = static_cast<size_t>(y) * width + x;
                    if (bits == 4)
                        bytes.push_back((i & 1) ? texels[i / 2] >> 4 : texels[i / 2] & 15u);
                    else
                        bytes.insert(bytes.end(), texels + i * bits / 8, texels + (i + 1) * bits / 8);
                }
        }
        name.texture = bozo::hash::xxh3_64(bytes.data(), bytes.size());
        name.palette = palette.empty() ? 0u : bozo::hash::xxh3_64(palette.data(), palette.size() * 4);
        name.format = bozo::render::Pcsx2Name::formatOf(tex0, 0);
        // SBC_TRACE_PCSX2_NAMES=1: each name, to compare with PCSX2's own dump.
        if (SBC_ENV("SBC_TRACE_PCSX2_NAMES"))
            std::printf("[sbc:pcsx2] %s %ux%u\n", name.text().c_str(), w, h);
        return name.key();
    }
} // namespace sbc::draw2d
