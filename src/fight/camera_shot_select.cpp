// The camera shot selector (the original's 0x2172E0): the routine the camera director runs to
// place the camera around the two fighters. Facts in docs/specs/camera_shot_select.md; every
// delay slot below was checked against the raw words, and the traps are called out in comments.

#include "fight/camera_shot_select.h"

#include <algorithm>
#include "base/ee_float.h"
#include "fight/camera_height.h"
#include "fight/camera_shot_helpers.h"
#include "fight/frame.h"
#include "fight/stage.h"
#include "fight/vec4.h"
#include "sdk/acos.h"
#include "sdk/atan2.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {
namespace {

constexpr u32 kTbl = 0x002CA540u; // the camera shot record table
constexpr u32 kG = 0x01CC98C0u;   // the camera block

// mtc1 immediates the routine builds with lui.
constexpr u32 k1 = 0x3F800000u;   // 1.0
constexpr u32 kHalf = 0x3F000000u; // 0.5
constexpr u32 k3_2 = 0x3FC00000u; // 1.5 (the yaw-diff energy scale, 0x218120)
constexpr u32 k65536 = 0x47800000u;
constexpr u32 k25 = 0x41C80000u;
constexpr u32 k360 = 0x43B40000u;
constexpr u32 k300 = 0x43960000u;
constexpr u32 k800 = 0x44480000u;
constexpr u32 k780 = 0x44430000u;
constexpr u32 k2000 = 0x44FA0000u;
constexpr u32 k4000 = 0x457A0000u;
constexpr u32 k1000 = 0x447A0000u;
constexpr u32 k60 = 0x42700000u;
constexpr u32 k15_5 = 0x41780000u;
constexpr u32 k15 = 0x41700000u;
constexpr u32 k5 = 0x40A00000u;
constexpr u32 k100 = 0x42C80000u;
constexpr u32 k12 = 0x41400000u;
constexpr u32 k50 = 0x42480000u;

// The lui 0xFFFF/0x1 wrap idiom: x > 32768 -> x - 65536; x < -32768 -> x + 65536.
s32 wrap16(s32 x) {
    if (x > 32768)
        x -= 65536;
    else if (x < -32768)
        x += 65536;
    return x;
}

// trunc(acosf(dot) * 65536 * 0.5 / pi) — the turn scale of the simple-path yaw (0x217590).
s32 acos_turn(u32 dot, u32 pi) {
    return ee::to_int(ee::div(ee::mul(ee::mul(sdk::acosf(dot), k65536), kHalf), pi));
}

void copy_quad(std::span<u8> ram, u32 dst, u32 src) { // the original's lq/sq pairs
    for (u32 i = 0; i < 4; i++)
        wr32(ram, dst + 4 * i, rd32(ram, src + 4 * i));
}

} // namespace

void camera_shot_select(std::span<u8> ram, u32 a, u32 b, u32 flag, u32 sp,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const auto f = [&](u32 addr) { return rd32(ram, addr); };
    // Frame quads (the original's sp-relative slots; the pointer bookkeeping slots are locals).
    const u32 rowA = sp, rowB = sp + 0x10, tgt = sp + 0x20, pos = sp + 0x30, rec40 = sp + 0x40,
            place = sp + 0x50, q1 = sp + 0x60, q2 = sp + 0x70, q3 = sp + 0x80;

    // §1 entry. f26 = 0.06; the flag store rides the flow_get_1cc9900 delay slot.
    u32 f26 = f(0x355564);
    if (flow_get_1cc9900(ram) != 0)
        wr32(ram, kG + 0x40, rd32(ram, kG + 0x40) - 1);
    if (flow_get_1cc98fc(ram) != 0) { // the G[0x3C] zero rides the flow_set_1cc9900_5 delay slot
        flag = 1;
        wr32(ram, kG + 0x3C, 0);
        flow_set_1cc9900_5(ram);
    }
    flow_copy16_by_3c(ram, rowA, kTbl, a);
    flow_copy16_by_3c(ram, rowB, kTbl, b);
    // The atan2 delta: f12 = rowB.x - rowA.x before the jal, f13 = rowB.z - rowA.z in its delay
    // slot; the store rides the bnez delay slot, so it happens on every path (0x2173D0).
    u32 atan = atan2_turn_16(ram, ee::sub(rd32(ram, rowB), rd32(ram, rowA)),
                             ee::sub(rd32(ram, rowB + 8), rd32(ram, rowA + 8)));
    u32 yaw = 0;

    const bool full = rd32(ram, kTbl + 0x288) == 0 && rd32(ram, kTbl + 0x1A8) == 0 &&
                      rd32(ram, kTbl + 0xC8) == 0;
    if (!full) {
        // §2 simple path: the slot-0 shot as position/target, midpoint of the two fighters.
        camera_slot_10_copy(ram, pos, 0);
        camera_slot_640_copy(ram, tgt, 0);
        flow_get_1cc9620_34(ram, 0); // result dead
        if (((rd32(ram, 0x2CA7B0) | rd32(ram, 0x2CA6D0) | rd32(ram, 0x2CA5F0)) ^ 2) == 0)
            flag = 1;
        flow_midpoint_pair(ram, q3, a, b, 1, 1); // the midpoint lands at sp+0x80
        vec::sub4_to(ram, q1, rowA, q3); // q1 = rowA - mid
        vec::sub4_to(ram, q2, pos, q3);  // q2 = the pos quad - mid (not rowB)
        wr32(ram, q1 + 4, 0);            // q1.y = 0
        wr32(ram, q2 + 0xC, k1);         // q2.w = 1.0
        wr32(ram, q2 + 4, 0);            // q2.y = 0
        wr32(ram, q1 + 0xC, k1);         // q1.w = 1.0 (the first normalize3_to delay slot)
        vec::normalize3_to(ram, q1, q1);
        vec::normalize3_to(ram, q2, q2);
        const u32 dot = vec::dot3(vec::load(ram, q1), vec::load(ram, q2));
        s32 y;
        if (rd8(ram, a + 0x19F) == 0) {
            if (ee::compare(dot, 0) > 0) {
                if (ee::compare(sdk::cosf(f(0x355568)), dot) < 0)
                    y = 0x11C7;
                else
                    y = 0x4000 - acos_turn(dot, f(0x355574));
            } else if (ee::compare(dot, sdk::cosf(f(0x35556C))) < 0)
                y = 0x11C7;
            else
                y = 0x4000 - acos_turn(dot, f(0x355574));
        } else {
            if (ee::compare(dot, 0) > 0) {
                if (ee::compare(sdk::cosf(f(0x355570)), dot) < 0)
                    y = 0x91C7;
                else
                    y = 0xC000 - acos_turn(dot, f(0x355574));
            } else if (ee::compare(dot, sdk::cosf(f(0x355578))) < 0)
                y = 0x6E39; // the bc1t delay-slot constant; the acos +0x4000 path is NaN-only
            else
                y = acos_turn(dot, f(0x35557C)) + 0x4000;
        }
        yaw = u32(y + s32(atan)); // unmasked — only the full path masks (0x217630)
    } else {
        // §3 full path: the shot source is the slot-0 shot when TBL[0x270] == 4, else the
        // camera block's own quads.
        if (rd32(ram, kTbl + 0x270) == 4) {
            camera_slot_10_copy(ram, pos, 0);
            camera_slot_640_copy(ram, tgt, 0);
            flow_get_1cc9620_34(ram, 0); // result dead
        } else {
            flow_copy_1cc98c0(ram, pos);
            flow_copy_1cc98d0(ram, tgt);
            flow_get_f_1cc98e0(ram); // result dead
        }
        vec::sub4_to(ram, q1, tgt, pos); // q1 = tgt - pos
        vec::sub4_to(ram, q2, rowB, rowA);
        vec::sub4_to(ram, q3, rowA, rowB);
        for (u32 i = 0; i < 3; i++) { // zero y and w of all three (all before the normalizes)
            wr32(ram, q1 + 0x10 * i + 4, 0);
            wr32(ram, q1 + 0x10 * i + 0xC, 0);
        }
        vec::normalize3_to(ram, q1, q1);
        vec::normalize3_to(ram, q2, q2);
        vec::normalize3_to(ram, q3, q3); // a0 IS reloaded to sp+0x80 (0x217710)
        const u32 f20 = vec::dot3(vec::load(ram, q1), vec::load(ram, q2));
        const u32 f21 = vec::dot3(vec::load(ram, q1), vec::load(ram, q3));
        // Flip test (0x217744). a3 = A.move is set on every full-path route: the bc1tl delay slot
        // 0x217750 when the first gate passes, the plain-bc1t delay slot 0x217768 (runs always)
        // when it fails. So the caller's a3 is dead; the move-19 hold below sees A.move.
        const u32 amove = rd16(ram, a + 0x168);
        const auto wrap_test = [&] {
            const s32 d = wrap16(s32(atan) - s32(rd32(ram, kG + 0x2C)));
            if (!(u32(d + 0x3FFF) < 0x7FFF)) // |d| >= 0x4000
                atan += 0x8000;
        };
        if (ee::compare(sdk::cosf(f(0x355580)), f20) < 0) {
            wrap_test();
        } else if (ee::compare(sdk::cosf(f(0x355580)), f21) < 0) {
            wrap_test();
        } else if (amove == 22)
            wrap_test();
        else if (rd16(ram, b + 0x168) == 22)
            wrap_test(); // 0x21777C: B.move == 22 -> v1 = 0x8000, wrap test
        else if (rd32(ram, kG + 0x48) >= 60) {
            // G[0x48] >= 60 (the beql at 0x21778C) -> flip iff A+0x19F == 1.
            if (rd8(ram, a + 0x19F) == 1)
                atan += 0x8000;
        } else
            wrap_test(); // G[0x48] < 60 falls through with v1 = 0x8000 to the wrap test
        // Rate limit. t1 = atan rides the bc1f delay slot (0x217850), so it is set on both paths.
        u32 rate;
        if (rd32(ram, kG + 0x48) < 60)
            rate = 0;
        else if (ee::compare(k800, rd32(ram, kTbl + 0x3C)) < 0)
            rate = k1;
        else
            rate = ee::add(ee::mul(ee::sub(k1, ee::div(rd32(ram, kTbl + 0x3C), k800)), f(0x355584)),
                           k1);
        const s32 rateInt = ee::to_int(ee::div(ee::mul(ee::mul(rate, k25), k65536), k360));
        const s32 d = wrap16(s32(atan) - s32(rd32(ram, kG + 0x2C)));
        if (rateInt < d)
            yaw = u32(s32(atan) - rateInt);
        else if (d < -rateInt)
            yaw = u32(s32(atan) + rateInt);
        else
            yaw = rd32(ram, kG + 0x2C);
        // Hold (0x217930): TBL[0x3C] < 300, or A's move id 19, or B's move id 19 forces the
        // stored yaw.
        if (ee::compare(rd32(ram, kTbl + 0x3C), k300) < 0 || amove == 19 ||
            rd16(ram, b + 0x168) == 19)
            yaw = rd32(ram, kG + 0x2C);
        yaw &= 0xFFFF;
    }

    // §5/§6 merge: place the camera around the blended record at the metric distance.
    const u32 yaw16 = yaw & 0xFFFF;
    const u32 yawf = ee::from_int(32767 < yaw16 ? s32(yaw16) - 65536 : s32(yaw16));
    u32 f21;
    if (flag != 0) {
        flow_midpoint_pair(ram, rec40, a, b, 1, 1);
        const u32 d38 = rd32(ram, kTbl + 0x38);
        f21 = ee::compare(d38, k2000) < 0
                  ? k4000
                  : ee::add(ee::div(ee::mul(ee::sub(d38, k2000), f(0x35558C)), f(0x355588)), k4000);
        copy_quad(ram, place, rec40);
        wr32(ram, place, ee::add(rd32(ram, place), ee::mul(f21, sdk::sinf(ee::mul(yawf, f(0x355590))))));
        wr32(ram, place + 8,
             ee::add(rd32(ram, place + 8), ee::mul(f21, sdk::cosf(ee::mul(yawf, f(0x355598))))));
        for (u32 i = 0; i < 2; i++) { // two refinement passes (0x217B18)
            flow_lerp_pair_by_dist(ram, rec40, place, a, b, 1, 1, call);
            f21 = camera_shot_distance(ram, sp - 0x140, place, rec40, a, b, k50);
            copy_quad(ram, place, rec40);
            wr32(ram, place,
                 ee::add(rd32(ram, place), ee::mul(f21, sdk::sinf(ee::mul(yawf, f(0x3555A0))))));
            wr32(ram, place + 8,
                 ee::add(rd32(ram, place + 8), ee::mul(f21, sdk::cosf(ee::mul(yawf, f(0x3555A0))))));
        }
    } else {
        flow_lerp_pair_by_dist(ram, rec40, pos, a, b, 1, 1, call);
        f21 = camera_shot_distance(ram, sp - 0x140, pos, rec40, a, b, k50);
        copy_quad(ram, place, rec40);
        wr32(ram, place,
             ee::add(rd32(ram, place), ee::mul(f21, sdk::sinf(ee::mul(yawf, f(0x3555A4))))));
        wr32(ram, place + 8,
             ee::add(rd32(ram, place + 8), ee::mul(f21, sdk::cosf(ee::mul(yawf, f(0x3555AC))))));
    }

    // §7 common tail: floor, pitch, rot offset, ceiling/layer counters, energy, final adjust.
    // The floor call (the jal 0x217D14) runs as machine code in the original and its prologue
    // leaves its frame behind at [sp-0x30..sp-0x08]; fn_0021B4B8 (unported) later reads the
    // f21 slot back as a float input (stale-stack contract, spec §7.1). The callee's f20 save
    // ([sp-0x10]) is overwritten by the blend's own f24 save before any consumer, so it is
    // not reproduced here.
    u32 f1 = 0u;
    if (rd32(ram, collision_off_addr()) != 1) {
        wr32(ram, sp - 0x30, place); // the callee's sd s0 (= a0)
        wr32(ram, sp - 0x2C, 0);
        wr32(ram, sp - 0x20, 0x217D1C); // the callee's sd ra
        wr32(ram, sp - 0x1C, 0);
        wr32(ram, sp - 0x08, f21); // the callee's swc1 f21 — consumed by fn_0021B4B8
        f1 = stage_max_height_floor_1_4(ram, place);
    }
    if (ee::compare(f1, f(0x356C38)) == 0 || ee::compare(f1, f(0x356C3C)) <= 0)
        f1 = rd32(ram, kG + 0x44);
    else
        wr32(ram, kG + 0x44, f1);
    const u32 pitch = sdk::atan2f(ee::sub(ee::add(f1, k1000), rd32(ram, place + 4)), f21);
    // The pitch angle in 16-bit turn units, wrapped to signed, negated, then capped: movz sets
    // a3 = 0xAAA whenever a3 >= 0xAAB (so positive pitches are capped at 0xAAA; negatives and
    // small values pass through).
    s32 a3v = wrap16(s32(ee::to_int(ee::mul(pitch, f(0x3555B4))) & 0xFFFF));
    a3v = -a3v;
    if (a3v >= 0xAAB)
        a3v = 0xAAA;
    if (flag != 0)
        wr32(ram, kG + 0x28, u32(a3v));
    else {
        const s32 old = s32(rd32(ram, kG + 0x28));
        a3v = ee::to_int(ee::add(ee::mul(ee::from_int(a3v - old), f(0x3555B8)), ee::from_int(old)));
        wr32(ram, kG + 0x28, u32(a3v));
    }
    // The rot callee reads a3 = the pitch (a3v), t0 = negu of the yaw at sp+0xA4 (integer
    // negation, masked to 16 bits inside), t1 = 0 (facing), f12 = f21 (the distance).
    flow_rot_offset_xyz(ram, sp + 0x90, sp + 0x94, sp + 0x98, u32(a3v), u32(-s32(yaw)), 0, f21,
                        sp - 0xE0); // the callee's own frame (0xE0), below this one

    // sp+0x50..0x58 = rec40 + rot (the stores ride the bc1f delay slots, all always run).
    wr32(ram, place, ee::add(rd32(ram, rec40), rd32(ram, sp + 0x90)));
    wr32(ram, place + 4, ee::add(rd32(ram, rec40 + 4), rd32(ram, sp + 0x94)));
    wr32(ram, place + 8, ee::add(rd32(ram, rec40 + 8), rd32(ram, sp + 0x98)));
    const u32 f20 = rd32(ram, kTbl + 0x38);
    const bool high = ee::compare(f(0x3555BC), f20) < 0; // 3750 < TBL[0x38]
    // The ceiling counter: high AND the layer over the placement is the -max sentinel -> ++
    // (capped at 60); otherwise -- (floored at 0).
    if (high && ee::compare(stage_layer_max_height(ram, place, 3), f(0x356C3C)) == 0)
        wr32(ram, kG + 0x30, u32(std::min(s32(rd32(ram, kG + 0x30)) + 1, 60)));
    else
        wr32(ram, kG + 0x30, u32(std::max(s32(rd32(ram, kG + 0x30)) - 1, 0)));
    if (rd32(ram, collision_off_addr()) == 1 ||
        ee::compare(stage_layer_max_height(ram, rowA, 2), f(0x356C3C)) == 0 ||
        ee::compare(stage_layer_max_height(ram, rowB, 2), f(0x356C3C)) == 0)
        wr32(ram, kG + 0x34, u32(std::max(s32(rd32(ram, kG + 0x34)) - 1, 0)));
    else
        wr32(ram, kG + 0x34, u32(std::min(s32(rd32(ram, kG + 0x34)) + 1, 60)));
    u32 f23 = 0, f24 = 0;
    if (high) {
        const u32 rise =
            ee::mul(ee::div(ee::from_int(s32(rd32(ram, kG + 0x30))), k60), ee::sub(f20, f(0x3555C0)));
        const u32 fy = ee::div(rise, f(0x3555C4));
        const u32 fx = ee::div(rise, k15_5);
        if (ee::compare(0u, fx) < 0)
            f23 = fx;
        if (ee::compare(0u, fy) < 0)
            f24 = fy;
    }
    const u32 g34 = ee::div(ee::mul(ee::from_int(s32(rd32(ram, kG + 0x34))), k100), k60);
    const u32 t23 = ee::mul(g34, k12);
    const u32 t24 = ee::mul(g34, f(0x3555C8));
    if (ee::compare(f23, t23) < 0)
        f23 = t23;
    if (ee::compare(f24, t24) < 0)
        f24 = t24;
    // Yaw-diff energy against the raw atan delta (sp+0xA0, not the final yaw).
    const s32 g2c = s32(rd32(ram, kG + 0x2C));
    const s32 d = g2c < s32(atan) ? wrap16(s32(atan) - g2c) : wrap16(g2c - s32(atan));
    const u32 fe = d - 0x11C7 > 0 ? ee::mul(ee::from_int(d - 0x11C7), k3_2) : 0u;
    if (rd16(ram, a + 0x14C) == 0 && rd16(ram, b + 0x14C) == 0) {
        u32 old = rd32(ram, kG + 0x38);
        if (ee::compare(old, fe) < 0) { // increase: f1 lands first, then old + 15 on a big gap
            if (ee::compare(old, k780) < 0) {
                old = ee::compare(k15, ee::sub(fe, old)) < 0 ? ee::add(old, k15) : fe;
                wr32(ram, kG + 0x38, old);
            }
        }
        old = rd32(ram, kG + 0x38);
        if (ee::compare(fe, old) < 0) { // decrease: f1 lands first, then old - 5 on a big gap
            old = ee::compare(k5, ee::sub(old, fe)) < 0 ? ee::sub(old, k5) : fe;
            wr32(ram, kG + 0x38, old);
        }
    } else {
        const u32 old = rd32(ram, kG + 0x38);
        wr32(ram, kG + 0x38, ee::compare(k5, old) < 0 ? ee::sub(old, k5) : 0u);
    }
    const u32 f25 = rd32(ram, kG + 0x38);
    if (ee::compare(f23, f25) < 0)
        f23 = f25;
    // Final adjust: raise the placement, then re-place it f21 away from the record along q.
    const u32 raised_y = ee::add(rd32(ram, place + 4), f23);
    wr32(ram, place + 4, raised_y);
    wr32(ram, rec40 + 4, ee::add(rd32(ram, rec40 + 4), f24));
    vec::sub4_to(ram, q1, place, rec40);
    vec::normalize3_to(ram, q1, q1);
    sdk::quad_scale3(ram, q1, q1, f21);
    vec::add4_to(ram, place, q1, rec40);
    camera_quad_clamp(ram, kTbl, place);

    // The f26 weight block runs only when flag == 0 (0x218290).
    if (flag == 0) {
        const u32 am = rd16(ram, a + 0x168);
        for (u32 i = 0, e = 0x317AB0; i < 7; i++, e += 8) {
            const u32 id = rd32(ram, e);
            if (am == id || rd16(ram, b + 0x168) == id) {
                const u32 w = rd32(ram, e + 4);
                if (ee::compare(f26, w) < 0)
                    f26 = w;
            }
        }
        if (am == 21 && rd16(ram, b + 0x168) == 21)
            f26 = ee::mul(f26, f(0x3555CC));
        // f1 = G[0x24] rides the beqz delay slot at 0x21832C, so it is set on BOTH paths; only
        // the f26 = 0.06 reset (0x218330) is gated on G[0x48] < 60.
        const u32 f1c = rd32(ram, kG + 0x24);
        if (rd32(ram, kG + 0x48) < 60)
            f26 = f(0x3555D0);
        if (ee::compare(f1c, f26) < 0)
            f26 = ee::add(f1c, f(0x3555D4));
        else if (ee::compare(f26, f1c) < 0)
            f26 = ee::sub(f1c, f(0x3555D8));
        // fn_0021D9E0's prologue saves the caller's f23/f24 at [base+0x88]/[base+0x90];
        // fn_0021B4B8 (unported) reads the f24 slot back as f13 (stale-stack contract, spec §7.1).
        wr32(ram, sp - 0x18, f23); // = (sp - 0xA0) + 0x88, the blend's frame base + 0x88
        wr32(ram, sp - 0x10, f24); // = (sp - 0xA0) + 0x90
        camera_shot_blend(ram, sp - 0xA0, q1, q2, place, rec40, pos, tgt, 1, 0, 0, f26, call);
        copy_quad(ram, place, q1); // sp+0x50 = outA, sp+0x40 = outB
        copy_quad(ram, rec40, q2);
    }
    // Stores (always): the camera block, the yaw, the 0x1CC9660 pair with G[0x24] = f26 riding
    // its delay slot, then the shot-mode counter.
    flow_set_1cc98c0_quads_f(ram, place, rec40, k50);
    wr32(ram, kG + 0x2C, yaw);
    flow_set_1cc9660_pair_word_f(ram, place, rec40, 0, k50);
    wr32(ram, kG + 0x24, f26);
    if (rd32(ram, kG + 0x48) < 120)
        wr32(ram, kG + 0x48, rd32(ram, kG + 0x48) + 1);
}

} // namespace t4r::fight
