// The juggle-wall per-frame processor (fight/juggle_wall_tick.h): the port of 0x242040, ported
// routine-by-routine in the original's order of operations (docs/specs/juggle_wall_tick.md).

#include "fight/juggle_wall_tick.h"

#include "base/ee_float.h"
#include "fight/demo.h"
#include "fight/dispatch.h"
#include "fight/frame.h"
#include "fight/vec4.h"
#include "sdk/atan2.h"
#include "sdk/rand.h"
#include "sdk/trig.h"

namespace t4r::fight {

namespace {

// The FPU's own comparison semantics as the interpreter implements them: ee::compare reports
// NaN as equal to every value, so c.lt.s with a NaN is false but c.le.s and c.eq.s are true.
bool f_lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
bool f_le(u32 a, u32 b) { return ee::compare(a, b) <= 0; }
bool f_eq(u32 a, u32 b) { return ee::compare(a, b) == 0; }

s16 lh(std::span<u8> ram, u32 a) { return s16(rd16(ram, a)); }

// The angle fold the record paths use (0x242AEC, 0x242FC8, 0x243208): subtract 2π when π < v,
// add 2π when v < −π, else leave v alone. The add sits in a bc1tl delay slot, which the CPU
// skips when the branch is not taken (the interpreter's branch(..., likely) does the same), so
// the −π test is live, not dead code.
u32 fold_pi(u32 v, u32 pi, u32 neg_pi, u32 two_pi) {
    if (f_lt(pi, v))
        return ee::sub(v, two_pi);
    if (f_lt(v, neg_pi))
        return ee::add(v, two_pi);
    return v;
}

// lq/sq: the low 4 address bits are ignored.
void copy_quad(std::span<u8> ram, u32 dst, u32 src) {
    dst &= ~15u;
    src &= ~15u;
    for (u32 k = 0; k < 4; k++)
        wr32(ram, dst + 4 * k, rd32(ram, src + 4 * k));
}

// The bone counter step (0x24226C): the ceiling path decrements and stores (the b at 0x242278
// lands on the store at 0x242290), the floor path increments and stores, else the counter is
// read unchanged. Then the clamp: +0x64 = 0 when x < 4 (delay slot of the bnez at 0x2422C8),
// x − 3 when x >= 4, overwritten by x + 3 when x < −3 (0x2422E4).
void bone_step(std::span<u8> ram, u32 e, u32 cmask, u32 fmask, u32 g) {
    s32 x = s32(rd32(ram, e + 0x60));
    if (cmask & g)
        wr32(ram, e + 0x60, u32(--x));
    else if (fmask & g)
        wr32(ram, e + 0x60, u32(++x));
    if (x >= 7) {
        wr32(ram, e + 0x60, 6);
        x = 6;
    } else if (x < -6) {
        wr32(ram, e + 0x60, u32(-6));
        x = -6;
    }
    wr32(ram, e + 0x64, 0);
    if (x >= 4)
        wr32(ram, e + 0x64, u32(x - 3));
    else if (x < -3)
        wr32(ram, e + 0x64, u32(x + 3));
}

// The zero loops (0x24210C/0x242170 prologue, 0x2423F0 demo path): the swl/swr pairs zero the
// words +0x60 and +0x64 (each pair covers one word), plus the +0x21 and +0x20 bytes, of each
// bone of one side of both blocks. +0x68 is not touched.
void zero_side(std::span<u8> ram, u32 side_off) {
    for (u32 b = 0; b < 7; b++)
        for (u32 base : {0x2D3C50u, 0x2D3630u}) {
            const u32 e = base + side_off + b * 0x70;
            wr32(ram, e + 0x60, 0);
            wr32(ram, e + 0x64, 0);
            wr8(ram, e + 0x21, 0);
            wr8(ram, e + 0x20, 0);
        }
}

// arm630 (0x24267C): arm a 630-block entry, gated on its +0x20 flag (a busy entry is left
// untouched; the loop advances either way).
void arm630(std::span<u8> ram, u32 base630, u32 s7, u32 s4, u32 fn, u32 i) {
    const u32 g1 = rd32(ram, 0x2D35C8 + s4 * 4), g2 = rd32(ram, 0x2D35E0 + s4 * 4);
    const u32 e = base630 + g1 * 0x70;
    if (s16(rd16(ram, e + 0x20)) != 0)
        return;
    wr16(ram, e + 0x2C, u16(g1));
    wr32(ram, e + 0x30, fn);
    wr32(ram, e + 0x24, 0);
    wr16(ram, e + 0x20, 1);
    wr32(ram, e + 0x34, s7 + g2 * 0x90 + 0x70);
    wr16(ram, e + 0x22, u16(i));
}

// arm C50 (0x2428E0/0x242988): arm a C50-block entry with the 32-byte struct copy from sp+0x00;
// `v24` is stored over +0x24 after the copy when non-zero (arm2's 5).
void arm_c50(std::span<u8> ram, u32 sp, u32 baseC50, u32 s7, u32 g1, u32 g2, u32 i, u32 fn,
             u32 v24) {
    const u32 e = baseC50 + g1 * 0x70;
    wr32(ram, e + 0x24, 0);
    wr16(ram, e + 0x20, 1);
    for (u32 k = 0; k < 8; k++)
        wr32(ram, e + 4 * k, rd32(ram, sp + 4 * k));
    if (v24 != 0)
        wr32(ram, e + 0x24, v24);
    wr32(ram, e + 0x34, s7 + g2 * 0x90 + 0x70);
    wr16(ram, e + 0x2C, u16(g1));
    wr32(ram, e + 0x30, fn);
    wr16(ram, e + 0x22, u16(i));
}

// The height interpolation the ceiling-gained, big-loop and timer paths share: with
// R3 = s7 + g3·0x90, R2 = s7 + g2·0x90 and den = R3.74 − R2.74, the result quad at dst is
// the R3 quad when den == 0 or t > 1.2, the g4-record quad when t < −0.3, else the VU0 lerp
// R3·t + R2·(1−t); t = (f − R2.74)/den. Returns the t < −0.3 / t > 1.2 flag (−1/0/1).
int lerp_block(std::span<u8> ram, u32 dst, u32 s7, u32 g3, u32 g2, u32 g4, u32 f,
               const u32 m30, const u32 m12) {
    const u32 R3 = s7 + g3 * 0x90, R2 = s7 + g2 * 0x90;
    const u32 r2h = rd32(ram, R2 + 0x74);
    const u32 den = ee::sub(rd32(ram, R3 + 0x74), r2h);
    if (f_eq(den, 0)) {
        copy_quad(ram, dst, R3 + 0x70);
        return 0;
    }
    const u32 t = ee::div(ee::sub(f, r2h), den);
    if (f_lt(t, m30)) {
        copy_quad(ram, dst, s7 + g4 * 0x90 + 0x70);
        return -1;
    }
    if (f_lt(m12, t)) {
        copy_quad(ram, dst, R3 + 0x70);
        return 1;
    }
    vec::lerp4_to(ram, dst, R3 + 0x70, R2 + 0x70, t);
    return 0;
}

} // namespace

u32 juggle_wall_tick(std::span<u8> ram, u32 sp,
                     u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    for (u32 k = 0; k < 0x160; k += 4) // the spark records keep what the stack held in the bytes nobody writes
        wr32(ram, sp + k, 0);
    // The unported callees, through the dispatcher.
    auto call1 = [&](u32 addr, u32 a0) {
        const u32 x[1] = {a0};
        call(ram, addr, x, 1);
    };
    auto call2 = [&](u32 addr, u32 a0, u32 a1) {
        const u32 x[2] = {a0, a1};
        call(ram, addr, x, 2);
    };
    auto call3 = [&](u32 addr, u32 a0, u32 a1, u32 a2) {
        const u32 x[3] = {a0, a1, a2};
        call(ram, addr, x, 3);
    };

    // ---- 1. Prologue (0x242040) ----
    wr32(ram, 0x357AB4, rd32(ram, 0x357AB4) + 1);
    wr32(ram, 0x357AB8, rd32(ram, 0x357AB8) - 1);
    wr32(ram, 0x357ABC, rd32(ram, 0x357ABC) - 1);
    if (flow_get_3579a8_if7(ram) == 0)
        flow_request_357a68(ram, 0x2409F0, 1);
    u32 sum = ee::add(rd32(ram, 0x35735C), rd32(ram, 0x3559B4));
    wr32(ram, 0x35735C, sum); // the store is the branch delay slot — it always runs
    if (f_le(0x3F800000u, sum))
        wr32(ram, 0x35735C, sum = ee::sub(sum, 0x3F800000u));
    if (flow_get_357784(ram) != 0)
        for (u32 side = 0; side < 2; side++)
            zero_side(ram, side * 0x310);

    // ---- 2. Per-player loop (i = sp+0x50, 0 then 1) ----
    for (u32 i = 0; i < 2; i++) {
        const u32 fp = flow_addr_1ce6da0(i);
        const u32 fmask = near_floor_mask(ram, i);   // a3
        const u32 cmask = near_ceiling_mask(ram, i); // the local at sp+0x5C
        const u32 fgained = near_floor_gained(ram, i); // the local at sp+0x64
        const u32 base630 = 0x2D3630 + i * 0x310;
        const u32 baseC50 = 0x2D3C50 + i * 0x310;
        // The demo-bit branch's delay slot (0x2423EC) reloads a0 = i, so the per-side index for
        // the fighter table and the 0x357AB8/AC0 slots is i·4.
        const u32 idx = i * 4;

        // 2.1 bone counter loop (0x242240). Both blocks get the bone height diff at +0x68:
        // the C50 copy at 0x242320 and the 630 copy at 0x2423D0, same bone each iteration.
        for (u32 b = 0; b < 7; b++) {
            const u32 g = rd32(ram, 0x2D35B0 + b * 4);
            bone_step(ram, baseC50 + b * 0x70, cmask, fmask, g);
            bone_step(ram, base630 + b * 0x70, cmask, fmask, g);
            const u32 diff = u32(ee::to_int(ee::sub(rd32(ram, fp + 8), rd32(ram, fp + 4))));
            wr32(ram, baseC50 + b * 0x70 + 0x68, diff);
            wr32(ram, base630 + b * 0x70 + 0x68, diff);
        }

        // 2.2 demo gate (0x2423DC): (0x3579E0 & (0x40 << i)) == 0 zeroes the side and jumps to
        // the loop-back at 0x243358 — no state loop, no reset ticks, no move-record call.
        if (!demo_bit(ram, 0x40, s32(i))) {
            zero_side(ram, i * 0x310);
            continue;
        }

        const u32 fighter = rd32(ram, 0x2A9420 + idx);
        const u32 mrec = rd32(ram, fighter + 0xC0);
        const u32 s7 = rd32(ram, rd32(ram, fighter + 0xF08) + 0x18C);

        if (rd32(ram, 0x356C18) != 0) {
            // 2.3 state loop (0x2424C8), s4 = 0..1. s2 (the loop's next-counter) is s4 + 1 on
            // every path, including the busy arm630 exit at 0x2426C0, so s4 simply advances.
            for (s32 s4 = 0; s4 < 2; s4++) {
                if (flow_get_357d5c(ram) == 5) {
                    const s32 c64 = s32(rd32(ram, baseC50 + s4 * 0x70 + 0x64));
                    if (c64 > 0) {
                        arm630(ram, base630, s7, s32(s4), 0x241640, i);
                        continue;
                    }
                    if (c64 == 0)
                        continue;
                    const u32 s1 = base630 + s4 * 0x70;
                    if (s16(rd16(ram, s1 + 0x20)) != 0) {
                        if (s32(rd32(ram, s1 + 0x28)) > 0) {
                            // one record from s1 + 0·0x10 (0x242570): the bgtzl after the call
                            // is always taken (s0 == 1 in the jal delay slot), so the loop body
                            // runs exactly once and the bnel second pass is dead code.
                            wr16(ram, sp + 0x40, 0);
                            wr32(ram, sp + 0x30, u32(ee::to_int(rd32(ram, s1 + 0x40))));
                            wr32(ram, sp + 0x48, rd32(ram, s1 + 0x4C));
                            wr32(ram, sp + 0x34, u32(ee::to_int(rd32(ram, s1 + 0x44))));
                            wr16(ram, sp + 0x42, 0);
                            wr16(ram, sp + 0x44, 0);
                            wr32(ram, sp + 0x38, u32(ee::to_int(rd32(ram, s1 + 0x48))));
                            call2(0x23C178, 0x30, sp + 0x30);
                        }
                        wr16(ram, s1 + 0x20, 0); // both exits, and the blez exit at 0x2425E4
                    }
                    if ((fgained & rd32(ram, 0x2D35B0 + s4 * 4)) != 0 &&
                        s32(rd32(ram, 0x35734C)) >= 21) {
                        wr32(ram, 0x35734C, 0);
                        call1(0x226D98, 0xD);
                    }
                    continue;
                }
                if (flow_get_357d5c(ram) == 8)
                    arm630(ram, base630, s7, s32(s4), 0x241938, i);
            }

            // 2.4 ceiling-gained loop (0x2426D4), s4 = 4..5. The s4 == 5 cmask gate (bnel at
            // 0x242888) and the 0x357AB8 gate (bgezl at 0x24289C) jump to the loop increment with
            // their own s4++ in the delay slot, so they advance s4 by two.
            const u32 cgained = near_ceiling_gained(ram, i);
            if (cgained != 0)
                for (s32 s4 = 4; s4 < 6;) {
                    if ((cgained & rd32(ram, 0x2D35B0 + s4 * 4)) == 0) {
                        s4++;
                        continue;
                    }
                    const u32 g1 = rd32(ram, 0x2D35C8 + s4 * 4), g2 = rd32(ram, 0x2D35E0 + s4 * 4),
                            g3 = rd32(ram, 0x2D3610 + s4 * 4), g4 = rd32(ram, 0x2D35F8 + s4 * 4);
                    const u32 f4 = rd32(ram, fp + g1 * 0xC + 8);
                    lerp_block(ram, sp + 0x20, s7, g3, g2, g4, f4, rd32(ram, 0x3559B8),
                               rd32(ram, 0x3559BC));
                    const u32 qx = rd32(ram, sp + 0x20), qz = rd32(ram, sp + 0x28);
                    wr32(ram, sp + 0x04, u32(ee::to_int(f4)));
                    wr32(ram, sp + 0x00, u32(ee::to_int(qx)));
                    wr32(ram, sp + 0x24, f4);
                    wr32(ram, sp + 0x08, u32(ee::to_int(qz)));
                    if (s4 == 5 && (cmask & rd32(ram, 0x2D35C0)) != 0) {
                        s4 += 2;
                        continue;
                    }
                    if (s32(rd32(ram, 0x357AB8 + idx)) >= 0) {
                        s4 += 2;
                        continue;
                    }
                    if ((rd32(ram, mrec + 0x28) & 0x20) != 0 ||
                        s16(rd16(ram, rd32(ram, 0x2A9420) + 0x14C)) != 0 ||
                        s16(rd16(ram, rd32(ram, 0x2A9424) + 0x14C)) != 0) {
                        wr32(ram, 0x357AB8 + idx, 0x23);
                        arm_c50(ram, sp, baseC50, s7, g1, g2, i, 0x240F30, 0);
                    } else if (rd8(ram, fighter + 0x261) != 0 || // lbu at 0x242970, a0 = fighter
                               rd8(ram, fighter + 0x17D) != 0) { // bnel delay skipped: a0 stays
                        wr32(ram, 0x357AB8 + idx, 0x23);
                        arm_c50(ram, sp, baseC50, s7, g1, g2, i, 0x240F30, 5);
                    }
                    s4++;
                }

            // 2.5 ceiling-lost loop (0x242A28), s4 = 0..3
            const u32 clost = near_ceiling_lost(ram, i);
            if (clost != 0)
                for (u32 s4 = 0; s4 < 4; s4++) {
                    if ((clost & rd32(ram, 0x2D35B0 + s4 * 4)) == 0)
                        continue;
                    const u32 g1 = rd32(ram, 0x2D35C8 + s4 * 4);
                    const u32 S = flow_addr_1ce6630_step(u32(lh(ram, fighter + 0x3C)), g1);
                    copy_quad(ram, sp + 0x20, S);
                    const u32 qx = rd32(ram, sp + 0x20), qz = rd32(ram, sp + 0x28);
                    wr32(ram, sp + 0x00, u32(ee::to_int(qx)));
                    wr32(ram, sp + 0x08, u32(ee::to_int(qz)));
                    wr16(ram, sp + 0x10, 0);
                    wr32(ram, sp + 0x04, u32(ee::to_int(rd32(ram, fp + s4 * 0xC + 8))));
                    wr16(ram, sp + 0x12, 0);
                    wr16(ram, sp + 0x14, 0);
                    wr32(ram, sp + 0x18,
                         fold_pi(ee::add(rd32(ram, fighter + 0x20), rd32(ram, 0x3559C4)),
                                 rd32(ram, 0x3559C8), rd32(ram, 0x3559CC), rd32(ram, 0x3559C0)));
                    call2(0x23C178, 0xB, sp);
                    const u32 g2 = rd32(ram, 0x2D35E0 + s4 * 4);
                    const u32 e = baseC50 + g1 * 0x70;
                    wr16(ram, e + 0x20, 1);
                    wr16(ram, e + 0x2C, u16(g1));
                    wr32(ram, e + 0x34, s7 + g2 * 0x90 + 0x70);
                    wr32(ram, e + 0x24, 0);
                    wr32(ram, e + 0x30, 0x241278);
                    wr16(ram, e + 0x22, u16(i));
                }

            // 2.6 the big loop (0x242BE0), s4 = 0..5
            const u32 f23 = 0x3F800000u, f22 = rd32(ram, 0x3559D0), f27 = rd32(ram, 0x3559D4),
                    f26 = rd32(ram, 0x3559D8), f25 = rd32(ram, 0x3559DC),
                    f24 = rd32(ram, 0x3559E0);
            for (u32 s4 = 0; s4 < 6; s4++) {
                if ((cmask & rd32(ram, 0x2D35B0 + s4 * 4)) == 0) { // gate miss (0x2432DC)
                    wr32(ram, 0x1CDF680 + s4 * 4 + i * 0x1C, rd32(ram, 0x355A08));
                    continue;
                }
                const s32 n = s32(rd32(ram, 0x357AB4) + idx + s4 * 2);
                bool to_merge = false;
                u32 f20 = 0, slot = 0;
                if (n % 10 == 0 && s4 < 2) {
                    slot = 0x357AC0 + idx + s4 * 2;
                    const u32 r = sdk::rand_lcg(ram);
                    wr16(ram, slot, u16(rd16(ram, slot) + (r & 0x1FFF)));
                    const u32 state = flow_get_357d5c(ram);
                    if (state == 2) { // atan2 of the g2 bone (0x2D35E0) about −π/2
                        const u32 g2 = rd32(ram, 0x2D35E0 + s4 * 4),
                                g1 = rd32(ram, 0x2D35C8 + s4 * 4);
                        copy_quad(ram, sp + 0x20, s7 + g2 * 0x90 + 0x70);
                        wr32(ram, sp + 0x24, rd32(ram, fp + g1 * 0xC + 8));
                        f20 = ee::add(sdk::atan2f(ee::neg(rd32(ram, sp + 0x28)),
                                                  rd32(ram, sp + 0x20)),
                                      rd32(ram, 0x3559E4));
                        to_merge = true;
                    } else if (state == 5 || state == 21) {
                        const u32 g1 = rd32(ram, 0x2D35C8 + s4 * 4);
                        const u32 f4 = rd32(ram, fp + g1 * 0xC + 8);
                        if (f_lt(0x41F00000u, ee::sub(f4, rd32(ram, fp + g1 * 0xC + 4)))) {
                            f20 = rd32(ram, 0x3559E8); // π
                            const int r = lerp_block(
                                ram, sp + 0x20, s7, rd32(ram, 0x2D3610 + s4 * 4),
                                rd32(ram, 0x2D35E0 + s4 * 4), rd32(ram, 0x2D35F8 + s4 * 4), f4,
                                f27, f26);
                            wr32(ram, sp + 0x24, f4);
                            to_merge = (r == 0);
                        }
                    } else {
                        f20 = 0;
                        const u32 g1 = rd32(ram, 0x2D35C8 + s4 * 4);
                        const u32 f3 = rd32(ram, fp + g1 * 0xC + 8);
                        const int r = lerp_block(
                            ram, sp + 0x20, s7, rd32(ram, 0x2D3610 + s4 * 4),
                            rd32(ram, 0x2D35E0 + s4 * 4), rd32(ram, 0x2D35F8 + s4 * 4), f3, f27,
                            f26);
                        wr32(ram, sp + 0x24, f3);
                        to_merge = (r == 0);
                    }
                }
                if (to_merge) { // 0x242F44
                    const u32 u = rd16(ram, slot);
                    const u32 qx = rd32(ram, sp + 0x20), qy = rd32(ram, sp + 0x24),
                            qz = rd32(ram, sp + 0x28);
                    wr32(ram, sp + 0x00, u32(ee::to_int(qx)));
                    wr16(ram, sp + 0x10, 0);
                    wr32(ram, sp + 0x04, u32(ee::to_int(qy)));
                    wr16(ram, sp + 0x12, 0);
                    wr32(ram, sp + 0x08, u32(ee::to_int(qz)));
                    wr16(ram, sp + 0x14, 0);
                    // the two paths (0x242F88/0x242F98) scale the signed slot value by the same
                    // constant, 0x3559EC and 0x3559F0 (both 9.58738e-05)
                    const u32 scale =
                        (s16(u) >= 0) ? rd32(ram, 0x3559EC) : rd32(ram, 0x3559F0);
                    u32 a = ee::add(sdk::cosf(ee::mul(scale, ee::from_int(s32(s16(u))))), f23);
                    a = ee::mul(a, rd32(ram, 0x3559F4));
                    a = fold_pi(ee::sub(f20, a), f25, f24, f22);
                    wr32(ram, sp + 0x18, a);
                    call2(0x23C178, 0xA, sp);
                    a = ee::add(rd32(ram, sp + 0x18),
                                ee::mul(sdk::rand_float_0_to_1(ram), rd32(ram, 0x3559F8)));
                    wr32(ram, sp + 0x18, fold_pi(a, f25, f24, f22));
                    call2(0x23C178, 0xA, sp);
                }
                // timer block (0x243044): s0 = 0x1CDF680 + s4·4 + i·0x1C
                const u32 s0t = 0x1CDF680 + s4 * 4 + i * 0x1C;
                const u32 tm = rd32(ram, s0t);
                if (!f_le(0, tm)) { // tm < 0 (or NaN): cool down by 1.0
                    wr32(ram, s0t, ee::add(tm, f23));
                    continue;
                }
                const u32 g1 = rd32(ram, 0x2D35C8 + s4 * 4), g2 = rd32(ram, 0x2D35E0 + s4 * 4);
                const u32 S = flow_addr_1ce6630_step(u32(lh(ram, fighter + 0x3C)), g1);
                vec::sub4_to(ram, sp + 0x30, S, s7 + g2 * 0x90 + 0x70);
                const vec::V4 v = vec::load(ByteSpan(ram), (sp + 0x30) & ~15u);
                const u32 dot = vec::dot3(v, v);
                const u32 acc = ee::add(rd32(ram, s0t), dot);
                wr32(ram, s0t, acc); // delay-slot store, always
                if (!f_le(rd32(ram, 0x3559FC), acc))
                    continue; // tm + dot < 7000: keep counting
                wr32(ram, s0t, rd32(ram, 0x355A00)); // −4.9
                {
                    const u32 f3 = rd32(ram, fp + g1 * 0xC + 8);
                    lerp_block(ram, sp + 0x20, s7, rd32(ram, 0x2D3610 + s4 * 4),
                               rd32(ram, 0x2D35E0 + s4 * 4), rd32(ram, 0x2D35F8 + s4 * 4), f3,
                               f27, f26);
                    const u32 qx = rd32(ram, sp + 0x20), qz = rd32(ram, sp + 0x28);
                    wr32(ram, sp + 0x04, u32(ee::to_int(f3)));
                    wr32(ram, sp + 0x00, u32(ee::to_int(qx)));
                    wr32(ram, sp + 0x24, f3);
                    wr32(ram, sp + 0x08, u32(ee::to_int(qz)));
                    wr16(ram, sp + 0x10, 0);
                    wr16(ram, sp + 0x12, 0);
                    wr16(ram, sp + 0x14, 0);
                    wr32(ram, sp + 0x18,
                         fold_pi(ee::add(rd32(ram, fighter + 0x20), rd32(ram, 0x355A04)), f25,
                                 f24, f22));
                    call2(0x23C178, 0xB, sp);
                    if (f_lt(0x45C80000u, dot) && s4 < 4) {
                        const u32 e = baseC50 + g1 * 0x70;
                        wr16(ram, e + 0x20, 1);
                        wr16(ram, e + 0x2C, u16(g1));
                        wr32(ram, e + 0x24, 0);
                        wr32(ram, e + 0x34, s7 + g2 * 0x90 + 0x70);
                        wr32(ram, e + 0x30, 0x241448);
                        wr16(ram, e + 0x22, u16(i));
                    }
                }
            }

            // 2.7 tail (0x243304): the two reset ticks, then the move-record call. They go
            // through the dispatcher so their 0x70 frames shift the handlers' nested sp.
            call1(0x243568, 0);
            call1(0x2433E8, 0);
        }
        if (rd8(ram, mrec + 0x2C) == 0x73 &&
            s32(lh(ram, fighter + 0x94)) == s32(rd8(ram, mrec + 0x30)))
            call3(0x2407E0, fighter, s7 + 0x32E0,
                  rd8(ram, mrec + 0x31) - u32(lh(ram, fighter + 0x94)));
    }

    // ---- 3. Epilogue (0x243364) ----
    const u32 counter = rd32(ram, 0x35734C) + 1;
    wr32(ram, 0x35734C, counter);
    return counter; // $v0 = the new counter: the frame's caller reads it
}

} // namespace t4r::fight
