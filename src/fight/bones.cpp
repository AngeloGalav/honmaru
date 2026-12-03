#include "fight/bones.h"

#include "base/ee_float.h"

namespace t4r::fight {

u32 node_index(ByteSpan ram, u32 id) {
    u32 v = id & 0xFFFF;
    if (v >= 0x6F)
        return 0xD;
    return rd16(ram, 0x2B0AC8 + 2 * v);
}

void bone_adjust(ByteSpan ram, u32 fighter, u32 id, u32& px, u32& pz) {
    u32 kind;
    switch (id) {
        case 0x03: kind = 4; break;
        case 0x04: kind = 5; break;
        case 0x08: kind = 2; break;
        case 0x0C: kind = 3; break;
        case 0x10: kind = 0; break;
        case 0x14: kind = 1; break;
        default: return;
    }
    u32 e = 0x1CE6630 + kind * 0x70 + rd16(ram, fighter + 0x3E) * 0x310 + 0x50;
    u32 tx = ee::from_int(ee::to_int(rd32(ram, e + 0x00)));
    u32 tz = ee::from_int(ee::to_int(rd32(ram, e + 0x08)));
    if (ee::compare(0u, rd32(ram, e + 0x04)) < 0) { // 0.0 < entry y
        px = ee::sub(px, tx);
        pz = ee::sub(pz, tz);
    } else {
        px = ee::add(px, tx);
        pz = ee::add(pz, tz);
    }
}

} // namespace t4r::fight
