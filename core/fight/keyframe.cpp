#include "fight/keyframe.h"

#include "base/ee_float.h"
#include "fight/speed.h"
#include "sdk/modf.h"
#include "sdk/trig.h"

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
        // lui 0xFF + ori 0xFFBC = 0x00FFFFBC; bit (t0/3) picks the delta scale 4 vs 2.
        const u32 s1 = ((0x00FFFFBCu >> (t0 / 3)) & 1u) ? 4u : 2u;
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

void keyframe_sample(std::span<u8> ram, u32 source, u32 out, u32 fighter, u32 blend, const MotionWork& work) {
    // The original decodes rows into the scratch globals; so does this port.
    const u32 kScratchA = work.rows, kScratchB = work.next_rows;
    const auto [frac, ipart] = sdk::modff(blend);
    const u32 mode = rd32(ram, fighter + 0x4C);
    const u32 state = rd32(ram, 0x2DFBBC);
    // Gate (0x184818..0x184868): with mode in [1, 7] and the global NOT one of the two live
    // pointers the row is always taken directly; otherwise a fraction below 1e-5 takes the row
    // directly and anything else blends rows int and int+1.
    const bool force_direct =
        mode >= 1 && mode <= 7 && state != 0x2DFC44u && state != 0x2DFC84u;
    // The parameter vector has a hole at +0xC: elements sit at 0, 4, 8, 0x10, 0x14, 0x18
    // (exactly the offsets fn @ 0x182CC8 scales), and +0xC is left untouched.
    static constexpr u32 kOff[6] = {0u, 4u, 8u, 0x10u, 0x14u, 0x18u};
    if (force_direct || ee::compare(frac, rd32(ram, 0x355AEC)) < 0) {
        const s32 r = ee::to_int(blend);
        keyframe_row_decode(ram, source, kScratchA, r, 6);
        for (u32 i = 0; i < 6; i++) {
            u32 v = ee::from_int(s16(rd16(ram, kScratchA + i * 2)));
            if (i == 2 || i == 5)
                v = ee::neg(v);
            wr32(ram, out + kOff[i], v);
        }
        return;
    }
    const s32 r = ee::to_int(ipart);
    keyframe_row_decode(ram, source, kScratchA, r, 6);
    keyframe_row_decode(ram, source, kScratchB, r + 1, 6);
    const u32 w = ee::sub(0x3F800000u, frac);
    for (u32 i = 0; i < 6; i++) {
        u32 v = ee::add(ee::mul(ee::from_int(s16(rd16(ram, kScratchA + i * 2))), w),
                        ee::mul(ee::from_int(s16(rd16(ram, kScratchB + i * 2))), frac));
        if (i == 2 || i == 5)
            v = ee::neg(v);
        wr32(ram, out + kOff[i], v);
    }
}

u32 keyframe_sample_rotate(std::span<u8> ram, u32 fighter, u32 source, u32 out, u32 blend,
                           u32 sp) {
    const u32 mode = rd32(ram, fighter + 0x4C);
    // The beqz at 0x1A159C sends mode 0 to the same jal speed_smooth as mode 6, so both modes
    // smooth first; every other mode jumps past the whole sample/rotate block.
    if (mode == 0 || mode == 6) {
        speed_smooth(ram, fighter);
        keyframe_sample(ram, source, sp, fighter, blend);
        keyframe_scale(ram, sp, fighter);
        const u32 v0 = rd32(ram, fighter), v1 = rd32(ram, fighter + 4), v2 = rd32(ram, fighter + 8);
        const u32 kf0 = rd32(ram, sp), kf1 = rd32(ram, sp + 4), kf2 = rd32(ram, sp + 8);
        const u32 ang = ee::mul(ee::from_int(s32(s16(0u - rd16(ram, fighter + 0xE)))),
                                rd32(ram, 0x354BC8));  // 2π/65536
        const u32 c = sdk::cosf(ang), s = sdk::sinf(ang);
        wr32(ram, out, ee::add(v0, ee::add(ee::mul(kf0, c), ee::mul(kf2, s))));
        wr32(ram, out + 4, ee::add(v1, kf1));
        wr32(ram, out + 8, ee::add(v2, ee::sub(ee::mul(kf0, s), ee::mul(kf2, c))));
    }
    // The copy runs when mode != 0 and mode < 8 (mode >= 8 branches past it to the epilogue).
    // For mode 6 it overwrites the rotation above.
    if (mode != 0 && mode < 8) {
        wr32(ram, out, rd32(ram, fighter));
        wr32(ram, out + 4, rd32(ram, fighter + 4));
        wr32(ram, out + 8, rd32(ram, fighter + 8));
        wr32(ram, out + 0xC, 0x3F800000u);  // 1.0
    }
    return mode < 8 ? 1u : 0u;  // the sltiu residue
}

} // namespace t4r::fight
