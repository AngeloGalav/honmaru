#include "base/ee_vec.h"

#if T4R_EE_VEC
namespace t4r::ee::v4 {

namespace {
T4R_EE_INLINE bool any(Q a) { return vget_lane_u64(vreinterpret_u64_u32(vorr_u32(vget_low_u32(a), vget_high_u32(a))), 0) != 0; }

struct Factor { // four numbers taken apart
    Q raw, some, e, m; // some: all ones where it is not nothing; e: the exponent, less 127 for the second one
};
T4R_EE_INLINE Factor apart(Q a, u32 less) {
    const Q e = exponent(a);
    return {a, vtstq_u32(e, e), vsubq_u32(e, all(less)), mantissa(a)};
}
// Exponents out of 1 to 254 are left to the careful way: `odd` marks them.
T4R_EE_INLINE Q outside(Q e) { return vcgeq_u32(vsubq_u32(e, all(1)), all(254)); }

// The product as mul() has it where neither `odd` nor `may` is marked: those are its rare cases.
template <int kLane>
T4R_EE_INLINE Q product(const Factor& a, const Factor& b, Q short_b, Q& odd, Q& may) {
    const uint32x2_t mb = kLane < 2 ? vget_low_u32(b.m) : vget_high_u32(b.m), eb = kLane < 2 ? vget_low_u32(b.e) : vget_high_u32(b.e),
                     rb = kLane < 2 ? vget_low_u32(b.raw) : vget_high_u32(b.raw), sb = kLane < 2 ? vget_low_u32(b.some) : vget_high_u32(b.some),
                     lb = kLane < 2 ? vget_low_u32(short_b) : vget_high_u32(short_b);
    constexpr int k = kLane & 1;
    const Q h = vcombine_u32(vshrn_n_u64(vmull_lane_u32(vget_low_u32(a.m), mb, k), 16), vshrn_n_u64(vmull_lane_u32(vget_high_u32(a.m), mb, k), 16));
    const Q hi = vshrq_n_u32(h, 31), w = vshlq_u32(h, vreinterpretq_s32_u32(veorq_u32(hi, all(1))));
    const Q some = vandq_u32(a.some, vdupq_lane_u32(sb, k)), e = vaddq_u32(vaddq_u32(a.e, vdupq_lane_u32(eb, k)), hi);
    odd = vorrq_u32(odd, vandq_u32(outside(e), some));
    may = vorrq_u32(may, vandq_u32(vbicq_u32(vdupq_lane_u32(lb, k), vtstq_u32(w, all(0xFF))), some));
    const Q size = vandq_u32(vsliq_n_u32(vshrq_n_u32(w, 8), e, 23), some);
    return vbslq_u32(all(0x80000000u), veorq_u32(a.raw, vdupq_lane_u32(rb, k)), size);
}

// add() of two that have no denormals, but for what `odd` marks.
T4R_EE_INLINE Q sum(Q a, Q b, Q& odd) {
    const Q top = all(0x80000000u), ma = vbicq_u32(a, top), mb = vbicq_u32(b, top);
    const Q x = vmaxq_u32(ma, mb), y = vminq_u32(ma, mb), ex = vshrq_n_u32(x, 23), ey = vshrq_n_u32(y, 23);
    const Q signs = vbslq_u32(vcgtq_u32(mb, ma), b, a); // the larger's, in the top bit
    const Q big = vshlq_n_u32(mantissa(x), 1);
    const int32x4_t by = vmaxq_s32(vreinterpretq_s32_u32(vsubq_u32(vaddq_u32(ey, all(1)), ex)), vdupq_n_s32(-31));
    const Q small = vandq_u32(vshlq_u32(mantissa(y), by), vtstq_u32(y, y));
    const Q against = vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_u32(veorq_u32(a, b)), 31));
    const Q s = vaddq_u32(big, vsubq_u32(veorq_u32(small, against), against));
    const Q lead = vclzq_u32(s), e = vsubq_u32(vaddq_u32(ex, all(7)), lead);
    const Q there = vandq_u32(vtstq_u32(s, s), vtstq_u32(x, x)); // not nothing
    odd = vorrq_u32(odd, vandq_u32(outside(e), there));
    const Q size = vsliq_n_u32(vshrq_n_u32(vshlq_u32(s, vreinterpretq_s32_u32(lead)), 8), e, 23);
    const Q both = vbicq_u32(vandq_u32(vandq_u32(a, b), top), vtstq_u32(x, x)); // two zeros: a sign when both have it
    return vorrq_u32(vandq_u32(vbslq_u32(top, signs, size), there), both);
}
} // namespace

// The same as rows() of the header for each v: the matrix is taken apart once, and nothing is put together that is taken apart again;
// what this can't tell goes the careful way.
void rows(const u32* m, const u32* v, u32* to, u32 n) {
    const Q r[4] = {load(m), load(m + 4), load(m + 8), load(m + 12)};
    const Factor f[4] = {apart(r[0], 0), apart(r[1], 0), apart(r[2], 0), apart(r[3], 0)};
    // Nearly always the last number is 1 (a place) or 0 (a direction): the fourth row by 1 is itself, less its denormals.
    const Q top = all(0x80000000u), itself = vandq_u32(r[3], vorrq_u32(f[3].some, top)), itself_odd = vandq_u32(outside(f[3].e), f[3].some);
    for (u32 k = 0; k < n; k++) {
        const u32 last = v[4 * k + 3];
        const Q x = load(v + 4 * k), short_x = vtstq_u32(x, all(0xFFFF));
        const Factor g = apart(x, 127);
        Q odd = all(0), may = all(0);
        Q p0 = product<0>(f[0], g, short_x, odd, may), p1 = product<1>(f[1], g, short_x, odd, may), p2 = product<2>(f[2], g, short_x, odd, may), p3;
        if (last == 0x3F800000)
            p3 = itself, odd = vorrq_u32(odd, itself_odd);
        else if (last << 1 == 0)
            p3 = all(0); // not looked at
        else
            p3 = product<3>(f[3], g, short_x, odd, may);
        if (__builtin_expect(any(may), 0)) {
            const uint32x2_t lo = vget_low_u32(x), hi = vget_high_u32(x);
            p0 = mul(r[0], vdupq_lane_u32(lo, 0)), p1 = mul(r[1], vdupq_lane_u32(lo, 1)), p2 = mul(r[2], vdupq_lane_u32(hi, 0)), p3 = mul(r[3], vdupq_lane_u32(hi, 1)); // the same as above where it was no product
        }
        const Q all3 = sum(sum(p0, p1, odd), p2, odd);
        Q all4;
        if (last << 1 == 0) { // only signs to add, which tell where there is nothing
            const Q sign = vandq_u32(veorq_u32(r[3], vdupq_lane_u32(vget_high_u32(x), 1)), top);
            all4 = vbslq_u32(vtstq_u32(all3, all(0x7FFFFFFF)), all3, vandq_u32(all3, sign));
        } else {
            all4 = sum(all3, p3, odd);
        }
        store(to + 4 * k, __builtin_expect(any(odd), 0) ? rows(r, x) : all4);
    }
}

void quat_rows(const u32 q[4], u32 to[12]) {
    const u32 a[4] = {q[0], q[1], q[2], 0}, b[4] = {q[1], q[2], q[2], 0}, c[4] = {q[0], q[0], q[1], 0}, d[4] = {q[3], q[3], q[3], 0}, e[4] = {q[2], q[1], q[0], 0};
    const Q own = load(a), one = all(0x3F800000), top = all(0x80000000u);
    const Q square = mul(own, own), cross = mul(load(b), load(c)), turn = mul(load(d), load(e)); // 00 11 22, 10 20 21, 32 31 30
    // 11 + 22, 00 + 22, 00 + 11: 00 11 22 taken as 11 00 00 and 22 22 11.
    u32 s[4];
    store(s, square);
    const u32 s1[4] = {s[1], s[0], s[0], 0}, s2[4] = {s[2], s[2], s[1], 0};
    const Q less = veorq_u32(add(load(s1), load(s2)), top), plus = add(cross, turn), minus = add(cross, veorq_u32(turn, top));
    u32 o[4], p[4], m[4];
    store(o, add(add(one, less), less)), store(p, add(plus, plus)), store(m, add(minus, minus));
    to[0] = o[0], to[1] = m[0], to[2] = p[1], to[3] = 0;
    to[4] = p[0], to[5] = o[1], to[6] = m[2], to[7] = 0;
    to[8] = m[1], to[9] = p[2], to[10] = o[2], to[11] = 0;
}

} // namespace t4r::ee::v4
#endif

#if T4R_EE_ROWS && !T4R_EE_VEC
#include <arm_neon.h>

namespace t4r::ee::v4 {
namespace {
using Q = uint32x4_t;
T4R_EE_INLINE bool any(Q a) { return vget_lane_u64(vreinterpret_u64_u32(vorr_u32(vget_low_u32(a), vget_high_u32(a))), 0) != 0; }

// The scalar unit's work on four numbers where they are: s0 to s3 are q0, and so on. (The compiler takes them through memory.)
template <int kLane>
T4R_EE_INLINE Q each_by(Q a, uint32x2_t b) {
    register Q x __asm__("q0") = a;
    register uint32x2_t y __asm__("d2") = b;
    if constexpr (kLane == 0)
        __asm__("vmul.f32 s0, s0, s4\n\tvmul.f32 s1, s1, s4\n\tvmul.f32 s2, s2, s4\n\tvmul.f32 s3, s3, s4" : "+w"(x) : "w"(y));
    else
        __asm__("vmul.f32 s0, s0, s5\n\tvmul.f32 s1, s1, s5\n\tvmul.f32 s2, s2, s5\n\tvmul.f32 s3, s3, s5" : "+w"(x) : "w"(y));
    return x;
}
T4R_EE_INLINE Q each_and(Q a, Q b) {
    register Q x __asm__("q0") = a;
    register Q y __asm__("q1") = b;
    __asm__("vadd.f32 s0, s0, s4\n\tvadd.f32 s1, s1, s5\n\tvadd.f32 s2, s2, s6\n\tvadd.f32 s3, s3, s7" : "+w"(x) : "w"(y));
    return x;
}

struct Product {
    Q r, may; // may: where the lost carry may count, which only something that is not nothing can have lost
};
template <int kLane>
T4R_EE_INLINE Product product(Q a, uint32x2_t b, uint32x2_t short_b) { // a by b's number
    const Q r = each_by<kLane>(a, b);
    const Q clear = vtstq_u32(vmulq_lane_u32(a, b, kLane), vdupq_n_u32(0x7F0000));
    return {r, vandq_u32(vbicq_u32(vdupq_lane_u32(short_b, kLane), clear), vtstq_u32(r, vdupq_n_u32(0x7FFFFFFF)))};
}
[[gnu::noinline]] Q put_right(Product p, const u32* a, u32 b) {
    u32 r[4], may[4];
    vst1q_u32(r, p.r), vst1q_u32(may, p.may);
    for (u32 l = 0; l < 4; l++)
        if (may[l])
            r[l] = ee::carry(a[l], b, r[l]);
    return vld1q_u32(r);
}

T4R_EE_INLINE Q sum(Q a, Q b) {
    // Where the signs differ, the smaller one loses its bits below the larger's guard bit (fast::add).
    const int32x4_t d = vsubq_s32(vreinterpretq_s32_u32(vshrq_n_u32(vshlq_n_u32(a, 1), 24)), vreinterpretq_s32_u32(vshrq_n_u32(vshlq_n_u32(b, 1), 24)));
    const Q by = vqsubq_u32(vreinterpretq_u32_s32(vabsq_s32(d)), vdupq_n_u32(1));
    const Q shift = vbslq_u32(vcgtq_u32(by, vdupq_n_u32(23)), vdupq_n_u32(31), by);
    const Q kept = vorrq_u32(vshlq_u32(vdupq_n_u32(~0u), vreinterpretq_s32_u32(shift)), vcgeq_s32(vreinterpretq_s32_u32(veorq_u32(a, b)), vdupq_n_s32(0)));
    const Q less = vreinterpretq_u32_s32(vshrq_n_s32(d, 31)); // a is the smaller
    return each_and(vandq_u32(a, vornq_u32(kept, less)), vandq_u32(b, vorrq_u32(kept, less)));
}
} // namespace

void rows(const u32* m, const u32* v, u32* to, u32 n) {
    const Q r0 = vld1q_u32(m), r1 = vld1q_u32(m + 4), r2 = vld1q_u32(m + 8), r3 = vld1q_u32(m + 12);
    if (loose()) { // four at a time, to the nearest
        const auto f = [](Q a) { return vreinterpretq_f32_u32(a); };
        for (; n; n--, v += 4, to += 4) {
            const float32x4_t x = f(vld1q_u32(v));
            float32x4_t all = vmulq_lane_f32(f(r0), vget_low_f32(x), 0);
            all = vmlaq_lane_f32(all, f(r1), vget_low_f32(x), 1);
            all = vmlaq_lane_f32(all, f(r2), vget_high_f32(x), 0);
            if (v[3] << 1) // (a matrix of leftover memory has numbers here that no nothing takes away)
                all = vmlaq_lane_f32(all, f(r3), vget_high_f32(x), 1);
            vst1q_u32(to, vreinterpretq_u32_f32(all));
        }
        return;
    }
    for (; n; n--, v += 4, to += 4) {
        const Q x = vld1q_u32(v), short_x = vtstq_u32(x, vdupq_n_u32(0xFFFF));
        const uint32x2_t lo = vget_low_u32(x), hi = vget_high_u32(x), slo = vget_low_u32(short_x), shi = vget_high_u32(short_x);
        Product p0 = product<0>(r0, lo, slo), p1 = product<1>(r1, lo, slo), p2 = product<0>(r2, hi, shi);
        if (__builtin_expect(any(vorrq_u32(vorrq_u32(p0.may, p1.may), p2.may)), 0)) {
            if (any(p0.may))
                p0.r = put_right(p0, m, v[0]);
            if (any(p1.may))
                p1.r = put_right(p1, m + 4, v[1]);
            if (any(p2.may))
                p2.r = put_right(p2, m + 8, v[2]);
        }
        Q all = sum(sum(p0.r, p1.r), p2.r);
        // A direction's last product is nothing, which only a sum of nothing can tell (its sign).
        if (v[3] << 1 || any(vceqq_u32(vshlq_n_u32(all, 1), vdupq_n_u32(0)))) {
            Product p3 = product<1>(r3, hi, shi);
            if (__builtin_expect(any(p3.may), 0))
                p3.r = put_right(p3, m + 12, v[3]);
            all = sum(all, p3.r);
        }
        vst1q_u32(to, all);
    }
}
} // namespace t4r::ee::v4
#endif
