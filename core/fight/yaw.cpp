// The reaction yaw chain, ported routine by routine from the facts in docs/specs/yaw_chain.md
// (the originals' 0x252B88, 0x252D38, 0x252C28, 0x1844D8, 0x184A98, 0x1A0D40). The original
// keeps its matrix block and intermediate quaternions on its own stack and hands the caller
// only the final quaternion at frame+0x20; this port keeps that block in local scratch.

#include "fight/yaw.h"

#include <vector>

#include "base/ee_float.h"
#include "base/ee_vec.h"
#include "fight/keyframe.h"
#include "fight/speed.h"
#include "fight/vec4.h"
#include "sdk/acos.h"
#include "sdk/atan2.h"
#include "sdk/modf.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

constexpr u32 kOne = 0x3F800000u, kHalf = 0x3F000000u, kNegOne = 0xBF800000u, kZero = 0u;
// Verified ROM floats: pi at 0x355AF4 / 0x355AF8, 1e-5 at 0x355AF0 / 0x355C00, 2^-15.
constexpr u32 kPi = 0x40490FDBu, kEps = 0x3727C5ACu, k2p15 = 0x38000000u;
// The original's fixed row scratch and the "live" pointer gate of the row-count branch.
constexpr u32 kRowA = 0x2D96A0, kRowB = 0x2D9CA0, kLivePtr = 0x2DFBBC;

// float(s16 at ram[base+off]) * pi * 2^-15, in the original's multiply order.
u32 row_angle(std::span<u8> ram, u32 base, u32 off) {
    const u32 f = ee::from_int(s32(s16(rd16(ram, base + off))));
    return ee::mul(ee::mul(f, kPi), k2p15);
}

// fn @ 0x252B88's arithmetic on plain words: q = (axis.xyz * sin(theta/2), cos(theta/2)).
void quat_axis_q(const u32 axis[4], u32 theta, u32 q[4]) {
    const u32 h = ee::mul(theta, kHalf);
    const u32 s = sdk::sinf(h), c = sdk::cosf(h);
    q[0] = ee::mul(axis[0], s);
    q[1] = ee::mul(axis[1], s);
    q[2] = ee::mul(axis[2], s);
    q[3] = c;
}

// fn @ 0x252D38's arithmetic on plain words.
void quat_slerp_q(const u32 qa[4], const u32 qb[4], u32 frac, u32 q[4]) {
    u32 dot = ee::mul(qa[0], qb[0]);
    dot = ee::add(dot, ee::mul(qa[1], qb[1]));
    dot = ee::add(dot, ee::mul(qa[2], qb[2]));
    dot = ee::add(dot, ee::mul(qa[3], qb[3]));
    if (ee::compare(kOne, dot) < 0)
        dot = kOne;
    if (ee::compare(dot, kNegOne) < 0)
        dot = kNegOne;

    u32 th, wa, wb;
    if (ee::compare(kZero, dot) < 0) {
        th = sdk::ieee754_acosf(dot);
        wa = sdk::sinf(ee::mul(th, ee::sub(kOne, frac)));
        wb = sdk::sinf(ee::mul(th, frac));
    } else {
        th = sdk::ieee754_acosf(ee::neg(dot));
        wa = sdk::sinf(ee::mul(th, ee::sub(kOne, frac)));
        wb = ee::neg(sdk::sinf(ee::mul(th, frac)));
    }

    if (ee::compare(ee::abs(th), kEps) < 0) { // |th| < 1e-5: copy qa
        for (u32 i = 0; i < 4; ++i)
            q[i] = qa[i];
        return;
    }
    const u32 inv = ee::div(kOne, sdk::sinf(th));
    for (u32 i = 0; i < 4; ++i)
        q[i] = ee::mul(ee::add(ee::mul(qa[i], wa), ee::mul(qb[i], wb)), inv);
}

// The original's per-row block: rot_y matrix (pitch), composed with rot_y (yaw), then the
// quaternion about row 2 of the matrix by rot_y (roll). The matrix block is the original's
// stack scratch (rows at +0x00..0x3F, row 2 = the axis at +0x20 of the block at +0x20).
void row_quat(std::span<u8> ram, u32 rowbase, u32 q[4]) {
    std::vector<u8> blk(0x40, 0);
    sdk::rot_y_write(blk, 0x00, row_angle(ram, rowbase, 0x0C));
    sdk::rot_y_compose(blk, 0x00, 0x00, row_angle(ram, rowbase, 0x0E));
    const u32 axis[4] = {rd32(blk, 0x20), rd32(blk, 0x24), rd32(blk, 0x28), rd32(blk, 0x2C)};
    quat_axis_q(axis, row_angle(ram, rowbase, 0x10), q);
}

} // namespace

void quat_axis(std::span<u8> ram, u32 dst, u32 axis, u32 theta) {
    const u32 ax[4] = {rd32(ram, axis), rd32(ram, axis + 0x4), rd32(ram, axis + 0x8),
                       rd32(ram, axis + 0xC)};
    u32 q[4];
    quat_axis_q(ax, theta, q);
    for (u32 i = 0; i < 4; ++i)
        wr32(ram, dst + 4 * i, q[i]);
}

void quat_slerp(std::span<u8> ram, u32 dst, u32 qa, u32 qb, u32 frac) {
    u32 a[4], b[4], q[4];
    for (u32 i = 0; i < 4; ++i) {
        a[i] = rd32(ram, qa + 4 * i);
        b[i] = rd32(ram, qb + 4 * i);
    }
    quat_slerp_q(a, b, frac, q);
    for (u32 i = 0; i < 4; ++i)
        wr32(ram, dst + 4 * i, q[i]);
}

void quat_matrix_words_to(const u32 q[4], u32 out[16]) {
    // q = the quaternion only: the three 1D4DB8 scales are m[i]*q0, m[i]*q1, m[i]*q2 (the
    // scratch scr0/scr1/scr2 below), and every output word is a sum/difference of two of those
    // products, doubled or subtracted from 1 as noted. out[12..14] are left as they were, as
    // the original leaves them untouched in its stack buffer.
#if T4R_EE_VEC
    ee::v4::quat_rows(q, out);
    out[0x3C / 4] = kOne;
    return;
#endif
    const u32 q0 = q[0], q1 = q[1], q2 = q[2], q3 = q[3];
    const auto twice = [](u32 x) { return ee::add(x, x); };
    const auto one_minus_2x = [](u32 x) { return ee::sub(ee::sub(kOne, x), x); };
    const u32 s00 = ee::mul(q0, q0), s11 = ee::mul(q1, q1), s22 = ee::mul(q2, q2);
    const u32 p10 = ee::mul(q1, q0), p20 = ee::mul(q2, q0), p30 = ee::mul(q3, q0);
    const u32 p21 = ee::mul(q2, q1), p31 = ee::mul(q3, q1), p32 = ee::mul(q3, q2);
    out[0x00 / 4] = one_minus_2x(ee::add(s11, s22));
    out[0x04 / 4] = twice(ee::sub(p10, p32));
    out[0x08 / 4] = twice(ee::add(p20, p31));
    out[0x0C / 4] = kZero;
    out[0x10 / 4] = twice(ee::add(p10, p32));
    out[0x14 / 4] = one_minus_2x(ee::add(s00, s22));
    out[0x18 / 4] = twice(ee::sub(p21, p30));
    out[0x1C / 4] = kZero;
    out[0x20 / 4] = twice(ee::sub(p20, p31));
    out[0x24 / 4] = twice(ee::add(p21, p30));
    out[0x28 / 4] = one_minus_2x(ee::add(s00, s11));
    out[0x2C / 4] = kZero;
    out[0x3C / 4] = kOne;
}

void quat_matrix_words(std::span<u8> ram, u32 out, const u32 q[4]) {
    u32 m[16] = {};
    quat_matrix_words_to(q, m);
    for (u32 i = 0; i < 12; i++)
        wr32(ram, out + 4 * i, m[i]);
    wr32(ram, out + 0x3C, m[15]); // out[12..14] stay untouched, as in the original
}

void quat_matrix(std::span<u8> ram, u32 out, u32 m) {
    const u32 q[4] = {rd32(ram, m + 0x0), rd32(ram, m + 0x4), rd32(ram, m + 0x8),
                      rd32(ram, m + 0xC)};
    quat_matrix_words(ram, out, q);
}

void quat_from_matrix(std::span<u8> ram, u32 out, u32 m) {
    constexpr u32 kQuarter = 0x3E800000u;  // the lui 0x3E80 constant
    const u32 m00 = rd32(ram, m + 0x00), m01 = rd32(ram, m + 0x04), m02 = rd32(ram, m + 0x08);
    const u32 m10 = rd32(ram, m + 0x10), m11 = rd32(ram, m + 0x14), m12 = rd32(ram, m + 0x18);
    const u32 m20 = rd32(ram, m + 0x20), m21 = rd32(ram, m + 0x24), m22 = rd32(ram, m + 0x28);
    const auto q4 = [](u32 x) { return ee::mul(x, kQuarter); };
    const u32 x2 = q4(ee::sub(ee::sub(ee::add(m00, kOne), m11), m22));  // f1
    const u32 y2 = q4(ee::sub(ee::add(ee::sub(kOne, m00), m11), m22));  // f2
    const u32 z2 = q4(ee::add(ee::sub(ee::sub(kOne, m00), m11), m22));  // f9
    const u32 s_xy = q4(ee::add(m01, m10));  // f8
    const u32 s_xz = q4(ee::add(m20, m02));  // f5
    const u32 s_yz = q4(ee::add(m12, m21));  // f7
    const u32 s_wx = q4(ee::sub(m21, m12));  // f14: fixes w's sign when x² is largest
    const u32 s_wy = q4(ee::sub(m02, m20));  // f10: fixes w's sign when y² is largest
    const u32 s_wz = q4(ee::sub(m10, m01));  // f3: fixes w's sign when z² is largest
    u32 x = ee::sqrt(x2), y = ee::sqrt(y2), z = ee::sqrt(z2);
    u32 w = ee::sqrt(ee::sub(ee::sub(ee::sub(kOne, x2), y2), z2));  // f4
    // The x²/y² branches' b lands on the z² branch's bc1tl, so its delay slot (neg.s f0) runs
    // under the last compare of the taken branch — w's sign is fixed in every path.
    if (ee::compare(y2, x2) < 0 && ee::compare(z2, x2) < 0) {  // x² largest
        if (ee::compare(s_xy, kZero) < 0) y = ee::neg(y);
        if (ee::compare(s_xz, kZero) < 0) z = ee::neg(z);
        if (ee::compare(s_wx, kZero) < 0) w = ee::neg(w);
    } else if (ee::compare(z2, y2) < 0) {  // y² largest
        if (ee::compare(s_yz, kZero) < 0) z = ee::neg(z);
        if (ee::compare(s_xy, kZero) < 0) x = ee::neg(x);
        if (ee::compare(s_wy, kZero) < 0) w = ee::neg(w);
    } else {  // z² largest
        if (ee::compare(s_xz, kZero) < 0) x = ee::neg(x);
        if (ee::compare(s_yz, kZero) < 0) y = ee::neg(y);
        if (ee::compare(s_wz, kZero) < 0) w = ee::neg(w);
    }
    wr32(ram, out + 0x00, x);
    wr32(ram, out + 0x04, y);
    wr32(ram, out + 0x08, z);
    wr32(ram, out + 0x0C, w);
}

u32 quat_yaw(std::span<u8> ram, u32 m) {
    // The original builds the whole matrix into its own stack local and reads back only
    // out[0] and out[2], so those two are computed directly here.
    const u32 q0 = rd32(ram, m + 0x0), q1 = rd32(ram, m + 0x4), q2 = rd32(ram, m + 0x8),
            q3 = rd32(ram, m + 0xC);
    const u32 x0 = ee::add(ee::mul(q1, q1), ee::mul(q2, q2));
    const u32 out0 = ee::sub(ee::sub(kOne, x0), x0);
    const u32 x2 = ee::add(ee::mul(q2, q0), ee::mul(q3, q1));
    const u32 out2 = ee::add(x2, x2);
    return sdk::atan2f(ee::neg(out2), out0);
}

void yaw_params(std::span<u8> ram, u32 source, u32 frame, u32 fighter, u32 t) {
    const auto [frac, ipart] = sdk::modff(t);
    (void)ipart;
    const u32 mode = rd32(ram, fighter + 0x4C);
    const u32 live = rd32(ram, kLivePtr);
    // Modes 1..7 go through the live-pointer check (dead -> single row); mode 0 and mode >= 8
    // (the branch at 0x184AE4 skips the sltu, leaving a0 = 0) take the fraction gate directly.
    const bool live_gate = mode == 0 || mode >= 8 || live == 0x2DFC44u || live == 0x2DFC84u;
    const s32 row = ee::to_int(t); // cvt.w.s of t (single) or of modff's integer part (two)
    if (!live_gate || ee::compare(frac, kEps) < 0) {
        // Single row: only the quaternion reaches the caller, at frame+0x20; the matrix block
        // and axis live in the original's own stack (row_quat's local scratch).
        keyframe_row_decode(ram, source, kRowA, row, 9);
        u32 q[4];
        row_quat(ram, kRowA, q);
        for (u32 i = 0; i < 4; ++i)
            wr32(ram, frame + 0x20 + 4 * i, q[i]);
        return;
    }
    // Two rows: trunc(t) and trunc(t) + 1 (the branch delay slot at 0x184B34 reloads f0 with
    // modff's integer part before the two-row path converts it).
    keyframe_row_decode(ram, source, kRowA, row, 9);
    keyframe_row_decode(ram, source, kRowB, row + 1, 9);
    u32 qa[4], qb[4], q[4];
    row_quat(ram, kRowA, qa);
    row_quat(ram, kRowB, qb);
    quat_slerp_q(qa, qb, frac, q);
    for (u32 i = 0; i < 4; ++i)
        wr32(ram, frame + 0x20 + 4 * i, q[i]);
}

u32 reaction_yaw(std::span<u8> ram, u32 fighter, u32 source, u32 t, u32 frame) {
    const u32 mode = rd32(ram, fighter + 0x4C);
    if (mode != 0 && mode != 6)
        return kZero; // the original returns +0.0f
    // The original's jal 0x182820 (the jal delay slot loads a0 = fighter). speed_smooth is not
    // a query: it writes +0xDB4/+0xDB8 (and +0xDC0/+0xDBC on the blend paths), so the call is
    // required here, after the mode gate and before the blend (move_setup.md §fn @ 0x1A0D40).
    speed_smooth(ram, fighter);
    const u32 blend = ee::compare(t, kZero) <= 0 ? kZero : ee::sub(t, kOne);
    yaw_params(ram, source, frame, fighter, blend);
    return quat_yaw(ram, frame + 0x20);
}

void vec_basis_251da0(std::span<u8> ram, u32 out, u32 fwd, u32 ref, u32 frame) {
    for (u32 i = 0; i < 16; i++) ram[(out & ~15u) + i] = ram[(fwd & ~15u) + i]; // lq/sq
    const u32 d = vec::dot3(vec::load(ByteSpan(ram), ref), vec::load(ByteSpan(ram), out));
    sdk::quad_scale(ram, frame, out, d); // the jal 0x1D4DB8
    vec::sub4_to(ram, frame, ref, frame); // the jal 0x1D4D38
    vec::normalize3_to(ram, out + 0x20, frame); // the jal 0x1D4E90
    vec::cross_vu_to(ram, out + 0x10, out + 0x20, out); // the jal 0x1D4F58
}

void vec_basis_251d00(std::span<u8> ram, u32 out, u32 fwd, u32 ref, u32 frame) {
    vec::sub4_to(ram, frame, fwd, out + 0x30); // the jal 0x1D4D38
    vec::normalize3_to(ram, out, frame); // the jal 0x1D4E90
    const u32 d =
        vec::dot3(vec::load(ByteSpan(ram), ref), vec::load(ByteSpan(ram), out)); // 0x1D4F78
    sdk::quad_scale(ram, frame, out, d); // the jal 0x1D4DB8
    vec::sub4_to(ram, frame, ref, frame); // the jal 0x1D4D38
    vec::normalize3_to(ram, out + 0x20, frame); // the jal 0x1D4E90
    vec::cross_vu_to(ram, out + 0x10, out + 0x20, out); // the jal 0x1D4F58
}

void vec_basis_2519a0(std::span<u8> ram, u32 out, u32 in, u32 frame) {
    vec::normalize3_to(ram, out, in); // the jal 0x1D4E90
    const u32 d =
        vec::dot3(vec::load(ByteSpan(ram), in + 0x10), vec::load(ByteSpan(ram), out)); // 0x1D4F78
    sdk::quad_scale(ram, frame, out, d); // the jal 0x1D4DB8
    vec::sub4_to(ram, frame, in + 0x10, frame); // the jal 0x1D4D38
    vec::normalize3_to(ram, out + 0x10, frame); // the jal 0x1D4E90
    vec::cross_vu_to(ram, out + 0x20, out, out + 0x10); // the jal 0x1D4F58
    for (u32 i = 0; i < 16; i++) // lq/sq at +0x30, masked
        ram[((out + 0x30) & ~15u) + i] = ram[((in + 0x30) & ~15u) + i];
}

} // namespace t4r::fight
