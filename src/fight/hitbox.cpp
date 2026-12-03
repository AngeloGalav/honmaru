#include "fight/hitbox.h"

#include "base/ee_float.h"
#include "fight/bones.h"

namespace t4r::fight {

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
