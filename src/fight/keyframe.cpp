#include "fight/keyframe.h"

#include "base/ee_float.h"

namespace t4r::fight {

void keyframe_scale(std::span<u8> ram, u32 buf, u32 fighter) {
    const u32 a = ee::add(rd32(ram, fighter + 0xDB4), rd32(ram, fighter + 0x100));
    const u32 b = rd32(ram, fighter + 0xDB8);
    for (const u32 off : {0u, 8u, 0x10u, 0x18u})
        wr32(ram, buf + off, ee::mul(rd32(ram, buf + off), a));
    for (const u32 off : {4u, 0x14u})
        wr32(ram, buf + off, ee::mul(rd32(ram, buf + off), b));
}

} // namespace t4r::fight
