#pragma once

// Ordinary floats, for what reaches nothing but the picture (docs/dev/PICTURE_FLOATS.md says what that is, and how it was shown). The game's
// own numbers never go through here. What the console's floats have and these have not: a division by nothing gives the largest number,
// there is no infinity, and the smallest numbers are nothing.

#include <cfloat>
#include <cmath>
#include <cstring>

#include "base/bytes.h"
#include "base/ee_float.h"

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace t4r::fight {

// The picture's numbers as the console has them, bit for bit: for the tests against the original, and to compare. Set before the game starts.
inline bool exact_picture = false;

struct Real {
    float v = 0;
    static Real raw(u32 bits) { return {ee::to_host(bits)}; }
    u32 bits() const { return ee::fast::bits(v); }
    float host() const { return v; }
};
inline Real operator+(Real a, Real b) { return {a.v + b.v}; }
inline Real operator-(Real a, Real b) { return {a.v - b.v}; }
inline Real operator-(Real a) { return {-a.v}; }
inline Real operator*(Real a, Real b) { return {a.v * b.v}; }
inline Real operator/(Real a, Real b) {
    const float r = a.v / b.v;
    return {std::fabs(r) <= FLT_MAX ? r : std::signbit(a.v) != std::signbit(b.v) ? -FLT_MAX : FLT_MAX};
}
inline bool operator<(Real a, Real b) { return a.v < b.v; }
inline bool operator<=(Real a, Real b) { return a.v <= b.v; }
inline bool operator==(Real a, Real b) { return a.v == b.v; }
inline Real madd(Real sum, Real a, Real b) { return {sum.v + a.v * b.v}; }
// To an integer with so many bits below the point, as the console does it: what is over goes to the end.
inline s32 fixed(Real a, float one) {
    const float x = a.v * one;
    return x >= 2147483648.0f ? 0x7FFFFFFF : x < -2147483648.0f ? s32(0x80000000) : s32(x);
}
inline Real sqrt(Real a) { return {std::sqrt(std::fabs(a.v))}; }

// Four of them.
#if defined(__ARM_NEON)
struct Real4 {
    float32x4_t v;
    static Real4 at(const float* p) { return {vld1q_f32(p)}; }
    static Real4 ram(const u8* p) { // the console's numbers
        const uint32x4_t u = vreinterpretq_u32_u8(vld1q_u8(p)), top = vdupq_n_u32(0x7F800000);
        return {vreinterpretq_f32_u32(vbslq_u32(vceqq_u32(vandq_u32(u, top), top), vorrq_u32(vandq_u32(u, vdupq_n_u32(0x80000000)), vdupq_n_u32(0x7F7FFFFF)), u))};
    }
    void to(float* p) const { vst1q_f32(p, v); }
    void to(u8* p) const { vst1q_u8(p, vreinterpretq_u8_f32(v)); }
};
inline Real4 operator+(Real4 a, Real4 b) { return {vaddq_f32(a.v, b.v)}; }
inline Real4 operator-(Real4 a, Real4 b) { return {vsubq_f32(a.v, b.v)}; }
inline Real4 operator*(Real4 a, Real4 b) { return {vmulq_f32(a.v, b.v)}; }
inline Real4 operator*(Real4 a, float b) { return {vmulq_n_f32(a.v, b)}; }
// The rows m0, m1, m2 by x's first three.
inline Real4 turned(const Real4* m, Real4 x) {
    const float32x2_t lo = vget_low_f32(x.v), hi = vget_high_f32(x.v);
    return {vaddq_f32(vaddq_f32(vmulq_lane_f32(m[0].v, lo, 0), vmulq_lane_f32(m[1].v, lo, 1)), vmulq_lane_f32(m[2].v, hi, 0))};
}
inline Real4 moved(const Real4* m, Real4 x) { return {vaddq_f32(turned(m, x).v, vmulq_lane_f32(m[3].v, vget_high_f32(x.v), 1))}; } // and the fourth
#else
struct Real4 {
    float v[4];
    static Real4 at(const float* p) { return {{p[0], p[1], p[2], p[3]}}; }
    static Real4 ram(const u8* p) {
        Real4 r;
        u32 u[4];
        std::memcpy(u, p, 16);
        for (int k = 0; k < 4; k++)
            r.v[k] = ee::to_host(u[k]);
        return r;
    }
    void to(float* p) const { std::memcpy(p, v, 16); }
    void to(u8* p) const { std::memcpy(p, v, 16); }
};
inline Real4 operator+(Real4 a, Real4 b) { return {{a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2], a.v[3] + b.v[3]}}; }
inline Real4 operator-(Real4 a, Real4 b) { return {{a.v[0] - b.v[0], a.v[1] - b.v[1], a.v[2] - b.v[2], a.v[3] - b.v[3]}}; }
inline Real4 operator*(Real4 a, Real4 b) { return {{a.v[0] * b.v[0], a.v[1] * b.v[1], a.v[2] * b.v[2], a.v[3] * b.v[3]}}; }
inline Real4 operator*(Real4 a, float b) { return {{a.v[0] * b, a.v[1] * b, a.v[2] * b, a.v[3] * b}}; }
inline Real4 turned(const Real4* m, Real4 x) { return m[0] * x.v[0] + m[1] * x.v[1] + m[2] * x.v[2]; }
inline Real4 moved(const Real4* m, Real4 x) { return turned(m, x) + m[3] * x.v[3]; }
#endif

struct Rows4 {
    Real4 r[4];
    static Rows4 ram(ByteSpan ram, u32 at) {
        const u8* p = ram.subspan(at, 64).data();
        return {{Real4::ram(p), Real4::ram(p + 16), Real4::ram(p + 32), Real4::ram(p + 48)}};
    }
    template <class M> static Rows4 of(const M& exact) { // of the console's numbers, 64 bytes
        static_assert(sizeof(M) == 64);
        u8 p[64];
        std::memcpy(p, &exact, 64);
        return {{Real4::ram(p), Real4::ram(p + 16), Real4::ram(p + 32), Real4::ram(p + 48)}};
    }
};

} // namespace t4r::fight
