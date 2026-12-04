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

void keyframe_row_decode(std::span<u8> ram, u32 source, u32 dst, s32 row, s32 count) {
    // Rows at or past the header count live raw in the second block; the walk compares
    // row + 1 against the u16 count at source+0x00.
    if (row + 1 >= s32(rd16(ram, source))) {
        for (s32 i = 0; i < count; i++)
            wr16(ram, dst + u32(i) * 2, rd16(ram, source + 0x8C + u32(i) * 2));
        return;
    }
    // Base row, then chained delta ops (one per element, (row-1) & 0xF + 1 of them).
    for (s32 i = 0; i < count; i++)
        wr16(ram, dst + u32(i) * 2, rd16(ram, source + 2 + u32(i) * 2));
    if (row == 0)
        return;
    // Group index: row-1 for row >= 1, row+14 otherwise (the movn at 0x1845C0).
    const s32 grp_src = (row - 1 > -1) ? row - 1 : row + 14;
    const s32 inner = s32(u32(row - 1) & 0xF) + 1;
    u32 a2 = source + 2 * u32(rd16(ram, source + 0x116 + 2 * u32(grp_src >> 4)));
    u32 t1 = 0;
    s32 t2 = 0;
    s32 t6 = 0, t7 = 0, t8 = 0;
    u32 t9 = 0;
    for (s32 t0 = 0; t0 < count; t0++) {
        // Control word: low 9 bits = word offset to the next element's control word (from
        // this one), bits 9..15 = the first payload bits.
        u32 s0 = a2;
        t1 = rd16(ram, a2);
        t2 = 16;
        a2 += 2;
        s0 += 2 * (t1 & 0x1FF);
        t1 = u32(s32(t1) >> 9);
        t2 -= 9;
        s32 t4 = s16(rd16(ram, dst + u32(t0) * 2));
        u32 a3 = 0;
        const u32 s1 = ((0xFF00FFBCu >> (t0 / 3)) & 1u) ? 4u : 2u;
        for (s32 t5 = 0; t5 < inner; t5++) {
            if (t2 < 16) {
                t1 += rd16(ram, a2) << (u32(t2) & 31);
                a2 += 2;
                t2 += 16;
            }
            if (a3 != 0) {
                a3--; // Repeat the previous code (second nibble of a code >= 8).
            } else {
                t9 = t1 & 0xF;
                t2 -= 4;
                t1 = u32(s32(t1) >> 4);
                if (t9 >= 8) {
                    a3 = (t1 & 0xF) + 1;
                    t2 -= 4;
                    t1 = u32(s32(t1) >> 4);
                    t9 -= 8;
                }
            }
            switch (t9) {
            case 0:
                break; // No delta, no payload bits.
            case 1: t8 = -84; t6 = 6; t7 = 0x3F; break;
            case 2: t8 = -20; t6 = 4; t7 = 0xF; break;
            case 3: t8 = -4; t6 = 2; t7 = 3; break;
            case 4: t8 = 1; t6 = 2; t7 = 3; break;
            case 5: t8 = 5; t6 = 4; t7 = 0xF; break;
            case 6: t8 = 21; t6 = 6; t7 = 0x3F; break;
            default: { // 7: 12-bit signed absolute value.
                if (t2 < 12) {
                    t1 += rd16(ram, a2) << (u32(t2) & 31);
                    a2 += 2;
                    t2 += 16;
                }
                const s32 v = s32(t1 << 20) >> 20;
                t2 -= 12;
                t1 = u32(s32(t1) >> 12);
                t4 = s16(u32(v << s1));
                break;
            }
            }
            if (t9 >= 1 && t9 <= 6) {
                const s32 v = s32(t1 & t7) + t8;
                t2 -= t6;
                t1 = u32(s32(t1) >> (u32(t6) & 31));
                t4 = s16(u32(t4) + u32(v << s1));
            }
        }
        wr16(ram, dst + u32(t0) * 2, u16(t4));
        a2 = s0;
        t1 = 0;
        t2 = 0;
    }
}

} // namespace t4r::fight
