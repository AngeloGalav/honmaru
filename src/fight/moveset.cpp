#include "fight/moveset.h"

namespace t4r::fight {

u32 moveset_indirect(ByteSpan ram, u32 header, u32 i) { return rd32(ram, header + 0x14 + i * 4); }

u32 moveset_record(ByteSpan ram, u32 fighter, u32 id) {
    if ((id & 0x8000) == 0) {
        u32 base;
        if (s32(id) < s32(rd32(ram, rd32(ram, fighter + 0xb8) + 0x120))) {
            base = rd32(ram, rd32(ram, fighter + 0xb8) + 0x11c);
        } else if (s32(rd32(ram, rd32(ram, rd32(ram, fighter + 0x60) + 0xb8) + 0x120)) <
                   s32(rd32(ram, rd32(ram, fighter + 0x54) + 0x120))) {
            base = rd32(ram, rd32(ram, fighter + 0x54) + 0x11c);
        } else {
            base = rd32(ram, rd32(ram, rd32(ram, fighter + 0x60) + 0x54) + 0x11c);
        }
        return base + id * 0x34;
    }
    u32 own = rd32(ram, fighter + 0x54);
    return rd32(ram, own + 0x11c) + moveset_indirect(ram, own, id & 0xffff7fffu) * 0x34;
}

} // namespace t4r::fight
