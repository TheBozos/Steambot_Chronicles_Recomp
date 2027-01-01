// The camera on foot. Its control 0x1396f0 reads the right stick (0x164ae0: axis 4 across, 5 up and down; less 0x80)
// and, for a stick pushed 64 or more, moves the camera's angle (+0x28 of the object at 0x57d370) by 5 degrees a frame
// and its height (+0x2c, -3 to 0.5) by 0.15: a stick to the right takes from the angle, a stick down adds to the height.
// Only the sign of each axis and its square count, so negating an axis here swaps its two ways and nothing else. The
// Trotmobile's controls and the left stick's look in first person read the pad on their own: they stay as they are.
#include "sbc_camera.h"
#include "sbc_options.h"
#include "sbc_port.h"

#include <cstdio>
#include <cstring>

namespace sbc::camera
{
    bool site(uint8_t *rdram, R5900Context *ctx, Runtime *, uint32_t)
    {
        int32_t x = ctx->r[20].sw[0], y = ctx->r[19].sw[0]; // right and down positive
        if (options::get(options::kCameraSide))
            ctx->r[20].sd[0] = x = -x;
        if (options::get(options::kCameraHeight))
            ctx->r[19].sd[0] = y = -y;
        if (SBC_ENV("SBC_TRACE_CAMERA"))
        {
            uint32_t object;
            float angle = 0, height = 0;
            std::memcpy(&object, rdram + 0x57d370u, 4);
            std::memcpy(&angle, rdram + ((object + 0x28u) & 0x1FFFFFCu), 4);
            std::memcpy(&height, rdram + ((object + 0x2cu) & 0x1FFFFFCu), 4);
            std::printf("[sbc:camera] %llu stick %d,%d angle %.4f height %.4f\n",
                        static_cast<unsigned long long>(render::frames()), x, y, angle, height);
        }
        return false; // the instruction runs as it is
    }
} // namespace sbc::camera
