#include "sdk/atan2.h"

#include "base/ee_float.h"
#include "base/memo.h"

namespace t4r::sdk {

namespace {

// The tables the originals load from .data (docs/specs/sdk_libm.md "Constants").
constexpr u32 kAtanhi[4] = {0x3eed6338u, 0x3f490fda, 0x3f7b985e, 0x3fc90fda};
constexpr u32 kAtanlo[4] = {0x31ac3769u, 0x33222168, 0x33140fb4, 0x33a22168};
constexpr u32 kSeries[11] = {0x3eaaaaabu, 0xbe4ccccdu, 0x3e124925u, 0xbde38e38u, 0x3dba2e6eu,
                             0xbd9d8795u, 0x3d886b35u, 0xbd6ef16bu, 0x3d4bda59u, 0xbd15a221u,
                             0x3c8569d7u};
constexpr u32 kPi = 0x40490fda;
constexpr u32 kPi2 = 0x3fc90fdb;
constexpr u32 kPi4 = 0x3f490fdb;
constexpr u32 kPi4Lo = 0x34222168;

// The shared polynomial tail of atanf (0x297898..0x297928): with z = x*x and p = z*z, two
// interleaved Horner chains over the 11 coefficients, r = x * (z * S_hi + S_lo).
u32 poly(u32 x, u32 z) {
    const u32* c = kSeries;
    u32 p = ee::mul(z, z);
    u32 hi = ee::mul(p, c[10]);
    u32 lo = ee::mul(p, c[9]);
    hi = ee::mul(p, ee::add(c[8], hi));
    lo = ee::mul(p, ee::add(c[7], lo));
    hi = ee::mul(p, ee::add(c[6], hi));
    lo = ee::mul(p, ee::add(c[5], lo));
    hi = ee::mul(p, ee::add(c[4], hi));
    lo = ee::mul(p, ee::add(c[3], lo));
    hi = ee::mul(p, ee::add(c[2], hi));
    lo = ee::mul(p, ee::add(c[1], lo));
    hi = ee::add(c[0], hi);
    return ee::mul(x, ee::add(ee::mul(z, hi), lo));
}

// The atan2 core (the original's 0x2989F8), wrapper side effects excluded.
u32 atan2_core(u32 y, u32 x) {
    const u32 ax = ee::abs(x), ay = ee::abs(y);
    if (0x7f800000u < ax || 0x7f800000u < ay) return ee::add(x, y); // NaN in → x + y
    if (x == 0x3f800000u) return atanf(y);                          // x == 1.0f fast path
    const int q = (s32(y) < 0 ? 1 : 0) | (s32(x) < 0 ? 2 : 0);
    if (ay == 0) { // y = ±0
        if (q == 2) return kPi;
        if (q == 3) return ee::neg(kPi);
        return y; // over +x: ±0
    }
    if (ax == 0) return s32(y) >= 0 ? kPi2 : ee::neg(kPi2); // x = ±0: ±pi/2
    if (ax == 0x7f800000u) {                                // x = ±inf
        if (ay == 0x7f800000u)                              // both infinite: ±pi/4, ±3pi/4
            return q == 1 ? ee::neg(kPi4)
                          : q == 0 ? kPi4
                          : q == 2 ? 0x4016cbe4u
                                   : ee::neg(0x4016cbe4u);
        // finite y: +0, the 0x353884 slot (1.0f!), ±pi
        return q == 1 ? 0x3f800000u : q == 0 ? 0u : q == 2 ? kPi : ee::neg(kPi);
    }
    if (ay == 0x7f800000u) return s32(y) >= 0 ? kPi2 : ee::neg(kPi2); // y = ±inf, x finite
    const s32 d = s32(ay - ax) >> 23; // the exponent-gap test of 0x298BE4..0x298C10
    u32 v;
    if (d >= 61)
        v = 0x3fc90fdcu; // |y| >> |x|: one ulp above pi/2
    else if (s32(x) < 0 && d < -60)
        v = 0; // x < 0, |x| >> |y|: the divide would underflow
    else
        v = atanf(ee::abs(ee::div(y, x)));
    if (q == 1) return ee::neg(v);
    if (q == 0) return v;
    const u32 t = ee::sub(v, kPi4Lo);
    return q == 2 ? ee::sub(kPi, t) : ee::sub(t, kPi);
}

} // namespace

static u32 atanf_of(u32 x) {
    const u32 ax = ee::abs(x);
    if (0x507fffffu < ax) { // infinity or NaN
        if (0x7f800000u < ax) return ee::add(x, x);
        return s32(x) > 0 ? ee::add(kAtanhi[3], kAtanlo[3])
                          : ee::sub(ee::neg(kAtanhi[3]), kAtanlo[3]);
    }
    if (0x3edfffffu < ax) { // |x| > 0.4375: reduce to atanhi[a0] + atan(xr)
        int a0;
        u32 xr;
        if (0x3f97ffffu < ax) { // |x| > 1.1875
            if (0x401bffffu < ax) { // |x| > 2.4375: atan(|x|) = pi/2 + atan(-1/|x|)
                a0 = 3;
                xr = ee::div(0xbf800000u, ax);
            } else { // atan(1.5) reduction
                a0 = 2;
                xr = ee::div(ee::sub(ax, 0x3fc00000u), ee::add(ee::mul(ax, 0x3fc00000u), 0x3f800000u));
            }
        } else if (0x3f2fffffu < ax) { // 0.6875 < |x|: atan(1) reduction
            a0 = 1;
            xr = ee::div(ee::sub(ax, 0x3f800000u), ee::add(ax, 0x3f800000u));
        } else { // 0.4375 < |x|: atan(0.5) reduction
            a0 = 0;
            xr = ee::div(ee::sub(ee::add(ax, ax), 0x3f800000u), ee::add(ax, 0x40000000u));
        }
        const u32 r = poly(xr, ee::mul(xr, xr));
        u32 res = ee::sub(kAtanhi[a0], ee::sub(ee::sub(r, kAtanlo[a0]), xr));
        return s32(x) < 0 ? ee::neg(res) : res;
    }
    if (!(0x30ffffffu < ax)) return x; // |x| tiny enough that atan(x) == x
    const u32 r = poly(x, ee::mul(x, x));
    return ee::sub(x, r);
}
u32 atanf(u32 x) {
    static constinit Memo32<> s_last;
    u32 r[1];
    s_last.get(x, r, [x](u32* to) { *to = atanf_of(x); });
    return r[0];
}

u32 atan2f(u32 y, u32 x) {
    // The wrapper's domain-error path (both zero, any signs) returns the error handler's +0.0;
    // its errno write is a side effect the port does not reproduce (docs/specs/sdk_libm.md).
    if (ee::abs(y) == 0 && ee::abs(x) == 0) return 0;
    return atan2_core(y, x);
}

} // namespace t4r::sdk
