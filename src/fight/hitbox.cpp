#include "fight/hitbox.h"

#include "base/ee_float.h"

namespace t4r::fight {
namespace {

// The original's fn_001B4F08: bone id -> node index in the pass-B node array (the id >= 0x6f
// answer, 0xd, is unreachable from hitbox_build, which handles those ids itself).
u32 node_index(ByteSpan ram, u32 id) {
    u32 v = id & 0xFFFF;
    if (v >= 0x6F)
        return 0xD;
    return rd16(ram, 0x2B0AC8 + 2 * v);
}

// The original's fn_001B4210: shift the scratch point (px, pz) by the offset-table entry for
// (fighter+0x3e, kind(id)); subtract when the entry's y is above zero, add otherwise. Ids that
// are not 3, 4, 8, 0xc, 0x10 or 0x14 leave the point alone.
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

} // namespace

void hitbox_build(std::span<u8> ram, u32 fighter) {
    u32 list = rd32(ram, fighter + 0xC0) + 0x2C;
    u32 count = rd8(ram, fighter + 0x17D);
    if (rd32(ram, fighter + 0x4C) == 0) {
        // Pass A (move record): each box's bone from the skeleton, adjusted by the offset table.
        u32 skel = rd32(ram, rd32(ram, fighter + 0xF08) + 0x18C);
        u32 bone = skel + 0x70; // ids >= 0x6f other than 0x70/0x71 keep the previous bone
        for (u32 i = 0; i < count; i++) {
            if (rd8(ram, list + 2 * i + 1) != 0)
                continue; // skipped entry: its slot keeps last frame's point
            u32 id = rd8(ram, list + 2 * i);
            u32 out = fighter + i * 0x18 + 0x33C;
            if (id < 0x6F)
                bone = id * 0x90 + skel + 0x70;
            else if (id == 0x70)
                bone = fighter + 0x610;
            else if (id == 0x71)
                bone = fighter + 0x620;
            u32 px = rd32(ram, bone + 0x00);
            u32 pz = rd32(ram, bone + 0x08);
            bone_adjust(ram, fighter, id, px, pz);
            wr32(ram, out + 0x00, u32(ee::to_int(px)));
            wr32(ram, out + 0x04, u32(ee::to_int(rd32(ram, bone + 0x04))));
            wr32(ram, out + 0x08, u32(ee::to_int(pz)));
            count = rd8(ram, fighter + 0x17D); // reloaded after each processed entry only
        }
    } else if ((rd32(ram, fighter + 0x4C) ^ 6) == 0) {
        // Pass B (node array): plain node world points, no offset adjustment.
        u32 nodes = rd32(ram, rd32(ram, fighter + 0xF0C) + 0x24);
        u32 src = fighter + 0xE00; // ids >= 0x6f reuse the previous entry's source
        for (u32 i = 0; i < count; i++) {
            if (rd8(ram, list + 2 * i + 1) != 0)
                continue;
            u32 id = rd8(ram, list + 2 * i);
            u32 out = fighter + i * 0x18 + 0x33C;
            if (id < 0x6F)
                src = nodes + (node_index(ram, id) << 6) + 0x30;
            wr32(ram, out + 0x00, u32(ee::to_int(rd32(ram, src + 0x00))));
            wr32(ram, out + 0x04, u32(ee::to_int(rd32(ram, src + 0x04))));
            wr32(ram, out + 0x08, u32(ee::to_int(rd32(ram, src + 0x08))));
            count = rd8(ram, fighter + 0x17D);
        }
    }
}

} // namespace t4r::fight
