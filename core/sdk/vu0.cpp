// The VU0 macro-mode helpers of the yaw chain, ported from the facts in docs/specs/yaw_chain.md
// (the originals' 0x1D4C60, 0x1D68C0, 0x1D5C60, 0x1D4DB8, 0x1D4DD8). The lane masks of each VU0
// op are folded into straight float ops; the zero-comparisons and the 0 +/- q forms are kept
// exactly so signed zeros match the interpreter.

#include "sdk/vu0.h"

#include <tuple>

#include "base/ee_float.h"
#include "base/memo.h"

namespace t4r::sdk {

namespace {

constexpr u32 kOne = 0x3F800000u;
constexpr u32 kZero = 0x00000000u;

// ROM constants (verified against the disc): the pi/2 float at 0x35515C and the sine table at
// 0x2B6330 - the public Sony VU0 sinf coefficients (c0..c3 lane order of the loaded quad).
constexpr u32 kPio2 = 0x3FC90FDBu;
constexpr u32 kSinC0 = 0x362E9C14u, kSinC1 = 0xB94FB21Fu, kSinC2 = 0x3C08873Eu,
            kSinC3 = 0xBE2AAAA4u;

} // namespace

static std::pair<u32, u32> sincos_of(u32 x) {
    const bool neg = ee::compare(x, kZero) < 0; // c.lt.s against +0.0f
    const u32 a = neg ? ee::add(x, kPio2) : ee::sub(kPio2, x);
    const u32 a2 = ee::mul(a, a);
    // The polynomial in the original's accumulation order: a + (c3*a)*a2 + (c2*a)*a2*a2 +
    // (c1*a)*a2*a2*a2 + (c0*a)*a2*a2*a2*a2 - each successive lane takes one more multiply
    // by a2 (the vmulw/vmulx/vaddw/vaddz/vaddy/vaddx chain).
    u32 y = a;
    y = ee::add(y, ee::mul(ee::mul(kSinC3, a), a2));
    y = ee::add(y, ee::mul(ee::mul(ee::mul(kSinC2, a), a2), a2));
    y = ee::add(y, ee::mul(ee::mul(ee::mul(ee::mul(kSinC1, a), a2), a2), a2));
    y = ee::add(y, ee::mul(ee::mul(ee::mul(ee::mul(ee::mul(kSinC0, a), a2), a2), a2), a2));
    // vaddaw.y puts vf0.y + vf0.w = 1.0 in ACC.y; vmsuby.y gives 1 - y*y; vsqrt is one
    // rounded sqrt; vsubq/vaddq apply the sign of x through 0 - q / 0 + q.
    const u32 q = ee::sqrt(ee::msub(kOne, y, y));
    const u32 s = neg ? ee::sub(kZero, q) : ee::add(kZero, q);
    return {s, y};
}
std::pair<u32, u32> vu0_sincos(u32 x) {
    static constinit Memo32<2> s_last;
    u32 r[2];
    s_last.get(x, r, [x](u32* to) { std::tie(to[0], to[1]) = sincos_of(x); });
    return {r[0], r[1]};
}

void rot_y_write(std::span<u8> ram, u32 dst, u32 A) {
    const auto [s, c] = vu0_sincos(A);
    // The rows as the original builds them from vf0 = (0,0,0,1): vsub/vadd against zero keep
    // the signed-zero behaviour of each lane.
    const u32 rows[4][4] = {
        {ee::add(kZero, kOne), ee::sub(kZero, kZero), kZero, kZero},
        {kZero, ee::add(kZero, c), ee::add(kZero, s), kZero},
        {kZero, ee::sub(kZero, s), ee::add(kZero, c), kZero},
        {kZero, kZero, kZero, kOne},
    };
    for (int r = 0; r < 4; ++r)
        for (int i = 0; i < 4; ++i)
            wr32(ram, dst + 0x10 * u32(r) + 4 * u32(i), rows[r][i]);
}

void rot_y_transpose_write(std::span<u8> ram, u32 dst, u32 A) {
    const auto [s, c] = vu0_sincos(A);
    // vf4 = (0+c, 0, 0−s, 0), vf5 = (0, 0+1, 0, 0), vf6 = (0+s, 0, 0+c, 0) and vf0 = (0,0,0,1),
    // stored by sqc2 at dst+0x00, 0x10, 0x20 and 0x30. Each partial VU0 op zeroes the other
    // lanes, so only the last write to a lane survives.
    const u32 rows[4][4] = {
        {ee::add(kZero, c), kZero, ee::sub(kZero, s), kZero},
        {kZero, ee::add(kZero, kOne), kZero, kZero},
        {ee::add(kZero, s), kZero, ee::add(kZero, c), kZero},
        {kZero, kZero, kZero, kOne},
    };
    for (int r = 0; r < 4; ++r)
        for (int i = 0; i < 4; ++i)
            wr32(ram, dst + 0x10 * u32(r) + 4 * u32(i), rows[r][i]);
}

void rot_y_compose(std::span<u8> ram, u32 dst, u32 src, u32 A) {    const auto [s, c] = vu0_sincos(A);
    const u32 cz = ee::add(kZero, c); // vaddy.z vf28.z
    const u32 ns = ee::sub(kZero, s); // vsubx.z vf29.z
    for (u32 row = 0; row < 4; ++row) {
        const u32 off = dst + 0x10 * row, soff = src + 0x10 * row;
        const u32 vx = rd32(ram, soff + 0x0), vy = rd32(ram, soff + 0x4), vz = rd32(ram, soff + 0x8),
                vw = rd32(ram, soff + 0xC);
        // vmulaz.xz then vmaddx.xz: acc = (s*vz, c*vz); x' = c*x + acc.x, z' = -s*x + acc.z.
        const u32 nx = ee::madd(ee::mul(s, vz), c, vx);
        const u32 nz = ee::madd(ee::mul(cz, vz), ns, vx);
        // sqc2 stores the whole quad: y and w ride through unchanged.
        wr32(ram, off + 0x0, nx);
        wr32(ram, off + 0x4, vy);
        wr32(ram, off + 0x8, nz);
        wr32(ram, off + 0xC, vw);
    }
}

void rot_x_compose(std::span<u8> ram, u32 dst, u32 src, u32 A) {
    const auto [s, c] = vu0_sincos(A);
    const u32 sz = ee::add(kZero, s); // vaddx.z vf28.z
    const u32 ns = ee::sub(kZero, s); // vsubx.y vf29.y
    const u32 cz = ee::add(kZero, c); // vaddy.z vf29.z
    for (u32 row = 0; row < 4; ++row) {
        const u32 off = dst + 0x10 * row, soff = src + 0x10 * row;
        const u32 vx = rd32(ram, soff + 0x0), vy = rd32(ram, soff + 0x4), vz = rd32(ram, soff + 0x8),
                vw = rd32(ram, soff + 0xC);
        // vmulay.yz then vmaddz.yz: acc = (c*vy, s*vy); y' = c*y - s*z, z' = s*y + c*z.
        const u32 ny = ee::madd(ee::mul(c, vy), ns, vz);
        const u32 nz = ee::madd(ee::mul(sz, vy), cz, vz);
        // sqc2 stores the whole quad: x and w ride through unchanged.
        wr32(ram, off + 0x0, vx);
        wr32(ram, off + 0x4, ny);
        wr32(ram, off + 0x8, nz);
        wr32(ram, off + 0xC, vw);
    }
}

void rot_z_compose(std::span<u8> ram, u32 dst, u32 src, u32 A) {
    const auto [s, c] = vu0_sincos(A);
    const u32 cy = ee::add(kZero, c); // vaddx.y vf29.y
    const u32 sx = ee::add(kZero, s); // vaddy.x vf29.x
    const u32 ns = ee::sub(kZero, s); // vsubx.x vf28.x
    for (u32 row = 0; row < 4; ++row) {
        const u32 off = dst + 0x10 * row, soff = src + 0x10 * row;
        const u32 vx = rd32(ram, soff + 0x0), vy = rd32(ram, soff + 0x4), vz = rd32(ram, soff + 0x8),
                vw = rd32(ram, soff + 0xC);
        // vmulax.xy then vmaddy.xy: acc = (c*vx, s*vx); x' = c*x - s*y, y' = s*x + c*y.
        const u32 nx = ee::madd(ee::mul(c, vx), ns, vy);
        const u32 ny = ee::madd(ee::mul(sx, vx), cy, vy);
        // sqc2 stores the whole quad: z and w ride through unchanged.
        wr32(ram, off + 0x0, nx);
        wr32(ram, off + 0x4, ny);
        wr32(ram, off + 0x8, vz);
        wr32(ram, off + 0xC, vw);
    }
}

void quad_scale(std::span<u8> ram, u32 dst, u32 src, u32 f) {
    for (u32 i = 0; i < 4; ++i)
        wr32(ram, dst + 4 * i, ee::mul(rd32(ram, src + 4 * i), f));
}

void quad_scale3(std::span<u8> ram, u32 dst, u32 src, u32 f) {
    for (u32 i = 0; i < 3; ++i)
        wr32(ram, dst + 4 * i, ee::mul(rd32(ram, src + 4 * i), f));
    wr32(ram, dst + 0xC, rd32(ram, src + 0xC));
}

} // namespace t4r::sdk
