#pragma once

// With T4R_EXACT, four of the EE's additions or products at a time, bit for bit those of ee_float.h, where the processor has integers in vectors
// with a count of leading zeros (ARM's NEON); T4R_EE_VEC tells. tools/ee_vec_test/ee_vec_test.cpp compares them.

#include "base/ee_float.h"

#if defined(__ARM_NEON) && defined(T4R_EXACT) && !defined(T4R_NO_EE_VEC)
#define T4R_EE_VEC 1
#include <arm_neon.h>

namespace t4r::ee::v4 {

using Q = uint32x4_t;
T4R_EE_INLINE Q load(const u32* p) { return vld1q_u32(p); }
T4R_EE_INLINE void store(u32* p, Q q) { vst1q_u32(p, q); }
T4R_EE_INLINE Q all(u32 x) { return vdupq_n_u32(x); }
T4R_EE_INLINE Q exponent(Q a) { return vandq_u32(vshrq_n_u32(a, 23), all(0xFF)); }
T4R_EE_INLINE Q mantissa(Q a) { return vorrq_u32(vandq_u32(a, all(0x7FFFFF)), all(0x800000)); }
// Sign, exponent (as it came out, signed) and the 23 bits: nothing below the smallest, the largest above it.
T4R_EE_INLINE Q pack(Q sign, int32x4_t e, Q m) {
    const Q r = vbslq_u32(all(0x7FFFFF), m, vshlq_n_u32(vreinterpretq_u32_s32(e), 23));
    const Q big = vcgtq_s32(e, vdupq_n_s32(255)), some = vcgtq_s32(e, vdupq_n_s32(0));
    return vorrq_u32(vandq_u32(vandq_u32(vorrq_u32(r, big), all(0x7FFFFFFF)), some), sign);
}

T4R_EE_INLINE Q add(Q a, Q b) {
    const Q top = all(0x80000000u), ma = vbicq_u32(a, top), mb = vbicq_u32(b, top);
    const Q swap = vcgtq_u32(mb, ma), x = vbslq_u32(swap, b, a), y = vbslq_u32(swap, a, b); // |x| >= |y|
    const Q ex = exponent(x), ey = exponent(y);
    const Q big = vshlq_n_u32(mantissa(x), 1);
    const Q small = vshlq_u32(vshlq_n_u32(mantissa(y), 1), vreinterpretq_s32_u32(vsubq_u32(ey, ex))); // a shift by the low byte: 0 past 25
    const Q apart = vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_u32(veorq_u32(x, y)), 31));
    const Q far = vcgtq_u32(vsubq_u32(ex, ey), all(31)); // beyond what a shift tells
    const Q s = vbicq_u32(small, far);
    const Q sum = vaddq_u32(big, vsubq_u32(veorq_u32(s, apart), apart));
    const Q lead = vclzq_u32(sum);
    const Q m = vshrq_n_u32(vshlq_u32(sum, vreinterpretq_s32_u32(lead)), 8);
    const Q sign = vandq_u32(x, top);
    Q r = pack(sign, vreinterpretq_s32_u32(vsubq_u32(vaddq_u32(ex, all(7)), lead)), m);
    r = vandq_u32(r, vtstq_u32(sum, sum));
    // The smaller one is nothing: the larger, or a zero with both signs.
    const Q none = vceqq_u32(ey, all(0)), zero = vceqq_u32(ex, all(0));
    return vbslq_u32(none, vbslq_u32(zero, vandq_u32(vandq_u32(a, b), top), x), r);
}

T4R_EE_INLINE Q mul(Q a, Q b) {
    const Q ea = exponent(a), eb = exponent(b), ma = mantissa(a), mb = mantissa(b);
    const Q some = vandq_u32(vtstq_u32(ea, ea), vtstq_u32(eb, eb));
    // The product without its low 16 bits: 31 or 32 bits.
    Q h = vcombine_u32(vshrn_n_u64(vmull_u32(vget_low_u32(ma), vget_low_u32(mb)), 16), vshrn_n_u64(vmull_u32(vget_high_u32(ma), vget_high_u32(mb)), 16));
    // Where the multiplier's lost carry can tell (ee_float.h): nothing between the last place and those 16 bits.
    const Q rest = vandq_u32(h, vorrq_u32(vandq_u32(vshrq_n_u32(h, 24), all(0x80)), all(0x7F)));
    const Q may = vandq_u32(vandq_u32(vceqq_u32(rest, all(0)), some), vtstq_u32(b, all(0xFFFF)));
    const uint32x2_t any = vorr_u32(vget_low_u32(may), vget_high_u32(may));
    if (__builtin_expect(vget_lane_u64(vreinterpret_u64_u32(any), 0) != 0, 0)) {
        u32 on[4], x[4], y[4], p[4];
        store(on, may), store(x, ma), store(y, mb), store(p, h);
        for (u32 k = 0; k < 4; k++)
            p[k] -= on[k] && lost_carry(x[k], y[k]);
        h = load(p);
    }
    const Q hi = vshrq_n_u32(h, 31);
    const Q m = vshrq_n_u32(vshlq_u32(h, vreinterpretq_s32_u32(veorq_u32(hi, all(1)))), 8);
    const int32x4_t e = vreinterpretq_s32_u32(vsubq_u32(vaddq_u32(vaddq_u32(ea, eb), hi), all(127)));
    const Q sign = vandq_u32(veorq_u32(a, b), all(0x80000000u));
    return vbslq_u32(some, pack(sign, e, m), sign);
}

// A product that came out the largest there is may have gone over it, and is then the result (ee::madd's way).
T4R_EE_INLINE Q madd(Q acc, Q b, Q c) {
    const Q p = mul(b, c), over = vceqq_u32(vbicq_u32(p, all(0x80000000u)), all(0x7FFFFFFF));
    if (__builtin_expect(vget_lane_u64(vreinterpret_u64_u32(vorr_u32(vget_low_u32(over), vget_high_u32(over))), 0) != 0, 0)) {
        u32 r[4], x[4], y[4];
        store(r, acc), store(x, b), store(y, c);
        for (u32 k = 0; k < 4; k++)
            r[k] = ee::madd(r[k], x[k], y[k]);
        return load(r);
    }
    return add(acc, p);
}

// Rows m[0..3] (16 bytes each) by v's numbers, added in that order.
T4R_EE_INLINE Q rows(const Q m[4], Q v) {
    const uint32x2_t lo = vget_low_u32(v), hi = vget_high_u32(v);
    return madd(madd(madd(mul(m[0], vdupq_lane_u32(lo, 0)), m[1], vdupq_lane_u32(lo, 1)), m[2], vdupq_lane_u32(hi, 0)), m[3], vdupq_lane_u32(hi, 1));
}
void rows(const u32* m, const u32* v, u32* to, u32 n); // n vectors of four
void quat_rows(const u32 q[4], u32 to[12]);             // the turn of a quaternion (fight/yaw.cpp has it one by one): three rows, the fourth numbers 0

} // namespace t4r::ee::v4
#define T4R_EE_ROWS 1
#endif

// The game's own floats on a 32-bit ARM: its vectors never chop, so they only tell where the adder's guard bit and the multiplier's lost
// carry count (ee_float.h's rules), and the sums and products are the scalar unit's, which chops. Nothing leaves the float registers.
#if defined(__arm__) && defined(__ARM_NEON) && !defined(T4R_EXACT) && !defined(T4R_NO_EE_VEC)
#define T4R_EE_ROWS 1
namespace t4r::ee::v4 {
void rows(const u32* m, const u32* v, u32* to, u32 n); // as above
}
#endif
