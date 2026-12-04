#include "fight/setup.h"

#include "base/ee_float.h"

namespace t4r::fight {

void reaction_frame_count(std::span<u8> ram, u32 fighter) {
    const u32 cls = rd16(ram, fighter + 0x324);
    if (cls - 0x5C >= 3) // unsigned: only the classes 0x5C..0x5E count
        return;
    if (s16(rd16(ram, fighter + 0x2CE)) == 0)
        wr16(ram, fighter + 0x2CC, 0);
    else if (s16(rd16(ram, fighter + 0x31E)) == s16(cls))
        wr16(ram, fighter + 0x2CC, u16(rd16(ram, fighter + 0x2CC) + 1));
    const u32 rec = rd32(ram, fighter + 0x334);
    wr16(ram, fighter + 0x31E, u16(cls));
    wr16(ram, fighter + 0x2CE, u16(rd8(ram, rec + 0x1C) + 10));
}

u32 reaction_exit_ok(ByteSpan ram, u32 fighter) {
    if (rd8(ram, fighter + 0x178) == 3)
        return 0;
    const u32 rec = rd32(ram, fighter + 0x334);
    if (rd8(ram, rec + 0x30) == 0)
        return 1;
    if (rd8(ram, rec + 0x1C) < rd8(ram, rec + 0x30))
        return 0;
    if (s32(rd8(ram, rec + 0x31)) < s16(rd16(ram, fighter + 0x94)))
        return 0;
    return 1;
}

s32 move_clock(std::span<u8> ram, u32 fighter) {
    s32 clock = 0;
    if ((rd32(ram, rd32(ram, fighter + 0xC0) + 0x28) & 4) == 0) {
        s32 half = s16(rd16(ram, fighter + 0x2C2));
        half = (half + (half < 0 ? 1 : 0)) >> 1; // halved toward zero
        clock = s16(u16(rd16(ram, fighter + 0x286) + u16(half)));
    }
    wr16(ram, fighter + 0x2C4, rd8(ram, rd32(ram, fighter + 0x334) + 0x1C));
    return clock < 0x42 ? clock : 0x42;
}

void move_clock_blend(std::span<u8> ram, u32 a, u32 b) {
    const u32 rec_b = rd32(ram, b + 0x334);
    const u32 extra = rd8(ram, rec_b + 0x1F);
    if (extra != 0) {
        wr16(ram, a + 0x2C4, u16(extra + rd8(ram, rd32(ram, a + 0x334) + 0x1C)));
    } else {
        // Both branches of the frame-count compare store b's frame count (the negative one
        // jumps straight to the store with that value already in the delay slot).
        wr16(ram, a + 0x2C4, rd8(ram, rec_b + 0x1C));
        s32 v = s16(rd16(ram, a + 0x2C4));
        if (v < 0) {
            wr16(ram, a + 0x2C4, 0);
            v = 0;
        }
        if (v >= 0x12D)
            wr16(ram, a + 0x2C4, 0x12C);
    }
    u32 seen;
    if (s16(rd16(ram, a + 0x2C2)) >= 0x42) {
        wr16(ram, a + 0x2C2, 0x42);
        seen = 0x42;
    } else {
        seen = rd16(ram, a + 0x2C2);
    }
    if (s16(u16(seen)) < 0x23)
        wr16(ram, a + 0x2C2, 0x22);
}

void pos_from_source(std::span<u8> ram, u32 fighter) {
    const u32 mode = rd32(ram, fighter + 0x4C);
    if (mode == 0 || mode == 6) {
        wr32(ram, fighter + 0x00, rd32(ram, fighter + 0x14));
        wr32(ram, fighter + 0x08, rd32(ram, fighter + 0x1C));
    } else if (mode < 8) {
        wr32(ram, fighter + 0x00, rd32(ram, fighter + 0xE00));
        wr32(ram, fighter + 0x08, rd32(ram, fighter + 0xE08));
    }
    // Modes ≥ 8 (other than 0 and 6) copy nothing.
}

void reaction_block_apply(std::span<u8> ram, u32 fighter, u32 anim) {
    anim &= 0x3F;
    const u32 block = rd32(ram, fighter + 0x338);
    u32 base_off, blk_off, t1_off, sub_off;
    if (anim == 0x1C) {
        base_off = 0x7C; blk_off = 0x1E; t1_off = 0x2A; sub_off = 0x04;
    } else if (anim == 0x1D) {
        base_off = 0x7C; blk_off = 0x20; t1_off = 0x2C; sub_off = 0x08;
    } else if (anim == 0x1E) {
        base_off = 0x7C; blk_off = 0x22; t1_off = 0x2E; sub_off = 0x0C;
    } else {
        base_off = 0x8A; blk_off = 0x1C; t1_off = 0x28; sub_off = 0x00;
    }
    const s32 delta = s16(u16(rd16(ram, fighter + base_off) - (rd16(ram, block + blk_off) - 0x8000u)));
    const u32 sub = rd32(ram, block + sub_off);
    wr32(ram, fighter + 0x314, sub);
    wr32(ram, fighter + 0x2B8, rd32(ram, sub + 0x08));
    wr16(ram, fighter + 0x2AE, rd16(ram, sub + 0x00));
    wr32(ram, fighter + 0x2E8, ee::int_to_f(s16(rd16(ram, sub + 0x02))).bits);
    wr16(ram, fighter + 0x2B4, u16(delta));
    wr16(ram, fighter + 0x2B0, rd16(ram, sub + 0x04));
    wr16(ram, fighter + 0x2B2, u16(delta));
    const u32 mode = rd32(ram, fighter + 0x4C);
    if (mode != 1 && mode != 4 && mode != 5) {
        const u16 face = u16(rd16(ram, fighter + 0x7E) - u16(s16(rd16(ram, block + t1_off))));
        wr16(ram, fighter + 0x0E, face);
        wr16(ram, fighter + 0x7E, face);
    }
}

void setup_clear_104(std::span<u8> ram, u32 fighter) {
    for (u32 i = 0; i < 3; i++)
        wr32(ram, fighter + 0x104 + 4 * i, 0);
}

void setup_clear_118(std::span<u8> ram, u32 fighter) {
    for (u32 i = 0; i < 4; i++)
        wr32(ram, fighter + 0x118 + 12 * i, 0);
}

void setup_clear_pad_row(std::span<u8> ram, u32 fighter) {
    wr32(ram, u32(0x1CE6C50 + s32(s16(rd16(ram, fighter + 0x3C))) * 0x14) + 4, 0);
}

} // namespace t4r::fight
