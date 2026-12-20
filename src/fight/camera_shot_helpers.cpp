// The camera shot helpers (the original's 0x215E88 / 0x21D9E0 / 0x21E310): the FOV look-at
// builder, the shot-pair blend and push-out, and the shot distance metric. Facts in
// docs/specs/camera_shot_helpers.md.

#include "fight/camera_shot_helpers.h"

#include "base/ee_float.h"
#include "fight/frame.h"
#include "fight/vec4.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {
namespace {

constexpr u32 kOne = 0x3F800000u;        // 1.0
constexpr u32 kHalf = 0x3F000000u;       // 0.5
constexpr u32 k180 = 0x43340000u;        // 180.0
constexpr u32 k500 = 0x43FA0000u;        // 500.0
constexpr u32 k4000 = 0x457A0000u;       // 4000.0
constexpr u32 k270 = 0x43870000u;        // 270.0
constexpr u32 k100 = 0x42C80000u;        // 100.0
constexpr u32 kNeg1120 = 0xC48C0000u;    // −1120.0
constexpr u32 kSixteenth = 0x3D800000u;  // 1/16
constexpr u32 kUpQuad = 0x317A60;        // the up vector (0, −1, 0, 1)
constexpr u32 kShotTbl = 0x2CA540;       // the camera shot record table

} // namespace

void camera_lookat_fov(std::span<u8> ram, u32 sp, u32 dst, u32 eye, u32 target, u32 fov) {
    // §1.1: the half-angle in radians; the original calls SDK tanf and discards the result
    // (f0 is overwritten before any use), so the value is computed and dropped here too.
    u32 ang = ee::mul(fov, rd32(ram, 0x3554E8)); // · π
    ang = ee::mul(ang, kHalf);
    (void)sdk::tanf(ee::div(ang, k180)); // the jal 0x297C20
    // §1.2: the up quad, a plain copy (no alignment mask) to sp+0.
    for (u32 k = 0; k < 4; k++)
        wr32(ram, sp + 4 * k, rd32(ram, kUpQuad + 4 * k));
    // §1.3: the eye quad — the lq masks the low 4 bits of the address.
    for (u32 k = 0; k < 4; k++)
        wr32(ram, sp + 0x10 + 4 * k, rd32(ram, (eye & ~15u) + 4 * k));
    // §1.4: dir = target − eye, w = 1.0 (the store rides the jal's delay slot).
    wr32(ram, sp + 0x20, ee::sub(rd32(ram, target), rd32(ram, eye)));
    wr32(ram, sp + 0x24, ee::sub(rd32(ram, target + 4), rd32(ram, eye + 4)));
    wr32(ram, sp + 0x28, ee::sub(rd32(ram, target + 8), rd32(ram, eye + 8)));
    wr32(ram, sp + 0x2C, kOne);
    flow_lookat_matrix(ram, dst, sp + 0x10, sp + 0x20, sp); // the jal 0x1D5DF0
}

u32 camera_shot_blend(std::span<u8> ram, u32 sp, u32 out_a, u32 out_b, u32 px, u32 py, u32 pz,
                      u32 pw, u32 flag, u32 f12, u32 f13, u32 w,
                      u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 u = ee::sub(kOne, w); // f22 = 1 − w
    const u32 ret = ee::add(ee::mul(f12, w), ee::mul(f13, u)); // f24, the return value
    for (u32 k = 0; k < 3; k++) // outA = X·w + Z·(1−w), w component 1.0
        wr32(ram, out_a + 4 * k,
             ee::add(ee::mul(rd32(ram, px + 4 * k), w), ee::mul(rd32(ram, pz + 4 * k), u)));
    wr32(ram, out_a + 0xC, kOne);
    for (u32 k = 0; k < 3; k++) // outB = Y·w + W·(1−w) (the z store rides the beqz delay slot)
        wr32(ram, out_b + 4 * k,
             ee::add(ee::mul(rd32(ram, py + 4 * k), w), ee::mul(rd32(ram, pw + 4 * k), u)));
    wr32(ram, out_b + 0xC, kOne);
    if (flag == 0)
        return ret;
    // The two jal 0x21DAE8/0x21DAFC to fn_0021CA58 leave its frame bytes behind at [sp-0x20]:
    // the squared difference quad (the 0x1D4D38/0x1D4D78 temps) and the saved return address
    // at [sp-0x10]. fn_0021B4B8 (unported) later reads those slots as stale inputs, so the
    // port has to leave the same bytes there.
    auto dist_jal = [&](u32 pa, u32 pb, u32 ra) {
        for (u32 k = 0; k < 4; k++) {
            const u32 d = ee::sub(rd32(ram, (pa & ~15u) + 4 * k), rd32(ram, (pb & ~15u) + 4 * k));
            wr32(ram, sp - 0x20 + 4 * k, ee::mul(d, d));
        }
        wr32(ram, sp - 0x10, ra);
        return flow_dist_3d(ram, pa, pb, call);
    };
    const u32 d0 = dist_jal(px, py, 0x21DAF0); // the jal 0x21CA58 (a0 = 0x2CA540 ignored)
    const u32 d1 = dist_jal(pz, pw, 0x21DB04); // the second jal 0x21CA58
    const u32 d = ee::add(ee::mul(d0, w), ee::mul(d1, u));
    vec::sub4_to(ram, sp, out_a, out_b);
    vec::normalize3_to(ram, sp, sp);
    sdk::quad_scale3(ram, sp, sp, d);
    for (u32 k = 0; k < 3; k++) // outA = outB + v — the base is outB, not the old outA
        wr32(ram, out_a + 4 * k, ee::add(rd32(ram, out_b + 4 * k), rd32(ram, sp + 4 * k)));
    wr32(ram, out_a + 0xC, kOne);
    return ret;
}

u32 camera_shot_distance(std::span<u8> ram, u32 sp, u32 mat, u32 pivot, u32 obj1, u32 obj2,
                         u32 fov) {
    flow_copy16_by_3c(ram, sp + 0x40, kShotTbl, obj1); // the jal 0x21D770
    flow_copy16_by_3c(ram, sp + 0x50, kShotTbl, obj2);
    // Push each row 500.0 horizontally away from the pivot. The mov.s $f12, $f20 (500.0) at
    // 0x21E3CC rides the FIRST quad_scale3 jal's delay slot — delay slots run before the
    // callee's first instruction — so both pushes scale by 500.0 (spec §3.2).
    for (const u32 q : {0x40u, 0x50u}) {
        vec::sub4_to(ram, sp + 0xA0, sp + q, pivot);
        wr32(ram, sp + 0xA4, 0u);  // v.y = 0 (after the subtraction — horizontal only)
        wr32(ram, sp + 0xAC, kOne);
        vec::normalize3_to(ram, sp + 0xA0, sp + 0xA0);
        sdk::quad_scale3(ram, sp + 0xA0, sp + 0xA0, k500);
        vec::add4_to(ram, sp + q, sp + q, sp + 0xA0);
    }
    // The FOV look-at from the eye M to the pivot P; its matrix lands at sp+0x00 — the
    // daddu $a0, $sp at 0x21E434 is that jal's delay slot.
    camera_lookat_fov(ram, sp + 0xA0, sp, mat, pivot, fov);
    // Both rows projected by that look-at matrix (a1 = sp rides each jal's delay slot).
    vec::vec_mat_to(ram, sp + 0x60, sp, sp + 0x40); // the jal 0x1D5750
    vec::vec_mat_to(ram, sp + 0x70, sp, sp + 0x50); // the jal 0x1D5750
    const s32 i1x = ee::to_int(ee::mul(rd32(ram, sp + 0x60), kSixteenth));
    const s32 i2x = ee::to_int(ee::mul(rd32(ram, sp + 0x70), kSixteenth));
    const s32 i1y = ee::to_int(ee::mul(rd32(ram, sp + 0x64), kSixteenth));
    const s32 i2y = ee::to_int(ee::mul(rd32(ram, sp + 0x74), kSixteenth));
    wr32(ram, sp + 0x80, u32(i1x)); // the original's dead frame stores, in its order
    wr32(ram, sp + 0x90, u32(i2x));
    wr32(ram, sp + 0x84, u32(i1y));
    wr32(ram, sp + 0x94, u32(i2y));
    wr32(ram, sp + 0x98, ee::to_int(ee::mul(rd32(ram, sp + 0x78), kSixteenth)));
    wr32(ram, sp + 0x88, ee::to_int(ee::mul(rd32(ram, sp + 0x68), kSixteenth)));
    u32 fx = ee::from_int(s32(u32(i2x) - u32(i1x))); // subu then cvt.s.w, then the bc1tl abs
    if (ee::compare(fx, 0) < 0)
        fx = ee::neg(fx);
    u32 fy = ee::from_int(s32(u32(i2y) - u32(i1y)));
    if (ee::compare(fy, 0) < 0)
        fy = ee::neg(fy);
    fx = ee::sub(ee::div(ee::mul(fx, k4000), k270), kNeg1120);
    fy = ee::div(ee::mul(fy, k4000), k100);
    u32 f = ee::compare(fy, fx) < 0 ? fx : fy; // the c.lt.s/bc1f max pair at 0x21E544
    if (ee::compare(f, k4000) < 0)
        f = k4000; // the bc1tl floor
    const u32 cap = rd32(ram, 0x355780);
    if (ee::compare(cap, f) < 0)
        f = cap; // the bc1tl cap
    return f;
}

} // namespace t4r::fight
