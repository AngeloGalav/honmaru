#pragma once

// Small vector and matrix helpers of the fight ports (J4): 16-byte vectors and 4x4 row matrices of
// PS2 float bits, with the VU0 macro routines they stand for. Every float step goes through t4r::ee
// so results match the interpreter bit for bit. Internal to src/fight.

#include "base/bytes.h"
#include "base/ee_float.h"

#include <array>

namespace t4r::fight::vec {

struct V4 {
    u32 v[4];
};
using Mat = std::array<V4, 4>;

inline V4 load(ByteSpan ram, u32 a) { return {{rd32(ram, a), rd32(ram, a + 4), rd32(ram, a + 8), rd32(ram, a + 12)}}; }
inline void store(std::span<u8> ram, u32 a, const V4& x) {
    for (u32 i = 0; i < 4; i++)
        wr32(ram, a + 4 * i, x.v[i]);
}
inline V4 add4(const V4& a, const V4& b) { // 0x1D4CF8
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::add(a.v[i], b.v[i]);
    return r;
}
inline V4 add3(const V4& a, const V4& b) { // 0x1D4D18: w from a
    V4 r = a;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = ee::add(a.v[i], b.v[i]);
    return r;
}
inline V4 sub4(const V4& a, const V4& b) { // 0x1D4D38
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::sub(a.v[i], b.v[i]);
    return r;
}
inline V4 sub3(const V4& a, const V4& b) { // 0x1D4D58: w from a
    V4 r = a;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = ee::sub(a.v[i], b.v[i]);
    return r;
}
inline V4 scale4(const V4& a, u32 f) { // 0x1D4DB8
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::mul(a.v[i], f);
    return r;
}
// 0x1D4DD8: xyz scaled, w kept.
inline V4 scale3(const V4& a, u32 f) { return {{ee::mul(a.v[0], f), ee::mul(a.v[1], f), ee::mul(a.v[2], f), a.v[3]}}; }
inline u32 dot3(const V4& a, const V4& b) { // 0x1D4F78
    return ee::madd(ee::madd(ee::mul(a.v[0], b.v[0]), a.v[1], b.v[1]), a.v[2], b.v[2]);
}
inline bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
inline bool le(u32 a, u32 b) { return ee::compare(a, b) <= 0; }

inline Mat load_m(ByteSpan ram, u32 a) { return {load(ram, a), load(ram, a + 0x10), load(ram, a + 0x20), load(ram, a + 0x30)}; }
inline void store_m(std::span<u8> ram, u32 a, const Mat& m) {
    for (u32 i = 0; i < 4; i++)
        store(ram, a + 0x10 * i, m[i]);
}
inline void store_rows(std::span<u8> ram, u32 a, const Mat& m, u32 rows) {
    for (u32 i = 0; i < rows; i++)
        store(ram, a + 0x10 * i, m[i]);
}
inline Mat identity() { // 0x1D59D8
    Mat m{};
    m[0].v[0] = m[1].v[1] = m[2].v[2] = m[3].v[3] = 0x3F800000;
    return m;
}
// 0x1D57C0(dst, b, a): row i of dst = a[i] (as a row vector) times b, the four rows read first.
inline Mat mat_mul(const Mat& a, const Mat& b) {
    Mat r;
    for (u32 i = 0; i < 4; i++)
        for (u32 l = 0; l < 4; l++)
            r[i].v[l] = ee::madd(ee::madd(ee::madd(ee::mul(b[0].v[l], a[i].v[0]), b[1].v[l], a[i].v[1]), b[2].v[l],
                                          a[i].v[2]),
                                 b[3].v[l], a[i].v[3]);
    return r;
}
// The x, y, z of a x b as the original's six products and three differences.
inline V4 cross(const V4& a, const V4& b, u32 w) {
    return {{ee::sub(ee::mul(a.v[1], b.v[2]), ee::mul(a.v[2], b.v[1])),
             ee::sub(ee::mul(a.v[2], b.v[0]), ee::mul(a.v[0], b.v[2])),
             ee::sub(ee::mul(a.v[0], b.v[1]), ee::mul(a.v[1], b.v[0])), w}};
}
// 0x1D4E90(dst, src): xyz / sqrt(x*x + y*y + z*z) (the FPU accumulator, then rsqrt), w = 0.
inline V4 normalize3(const V4& a) {
    const u32 l2 = ee::madd(ee::madd(ee::mul(a.v[0], a.v[0]), a.v[1], a.v[1]), a.v[2], a.v[2]);
    const u32 inv = ee::rsqrt(0x3F800000, l2);
    return {{ee::mul(a.v[0], inv), ee::mul(a.v[1], inv), ee::mul(a.v[2], inv), 0}};
}
// 0x1D5750(dst, m, v): v (row) times m.
inline V4 vec_mat(const Mat& m, const V4& v) {
    V4 r;
    for (u32 l = 0; l < 4; l++)
        r.v[l] = ee::madd(ee::madd(ee::madd(ee::mul(m[0].v[l], v.v[0]), m[1].v[l], v.v[1]), m[2].v[l], v.v[2]),
                          m[3].v[l], v.v[3]);
    return r;
}
// 0x1D4F58(dst, a, b): a x b through the VU0 outer product (vopmula then vopmsub); w = a.w.
inline V4 cross_vu(const V4& a, const V4& b) {
    return {{ee::msub(ee::mul(a.v[1], b.v[2]), b.v[1], a.v[2]), ee::msub(ee::mul(a.v[2], b.v[0]), b.v[2], a.v[0]),
             ee::msub(ee::mul(a.v[0], b.v[1]), b.v[0], a.v[1]), a.v[3]}};
}
// 0x1D58A8(dst, m): the full 4x4 transpose.
inline Mat transpose(const Mat& m) {
    Mat r;
    for (u32 i = 0; i < 4; i++)
        for (u32 j = 0; j < 4; j++)
            r[i].v[j] = m[j].v[i];
    return r;
}
// 0x252FE0(out, m): the unit quaternion of the rotation m (rows 0..2), from the largest of the
// squared components, each sign then fixed by the matching off-diagonal sums.
inline V4 mat_quat(const Mat& m) {
    const u32 m00 = m[0].v[0], m01 = m[0].v[1], m02 = m[0].v[2], m10 = m[1].v[0], m11 = m[1].v[1], m12 = m[1].v[2],
              m20 = m[2].v[0], m21 = m[2].v[1], m22 = m[2].v[2];
    constexpr u32 kOne = 0x3F800000, kQuarter = 0x3E800000;
    const u32 xx = ee::mul(ee::sub(ee::sub(ee::add(m00, kOne), m11), m22), kQuarter);
    const u32 yy = ee::mul(ee::sub(ee::add(ee::sub(kOne, m00), m11), m22), kQuarter);
    const u32 zz = ee::mul(ee::add(ee::sub(ee::sub(kOne, m00), m11), m22), kQuarter);
    const u32 wz = ee::mul(ee::sub(m10, m01), kQuarter), wy = ee::mul(ee::sub(m02, m20), kQuarter),
              wx = ee::mul(ee::sub(m21, m12), kQuarter);
    const u32 xy = ee::mul(ee::add(m01, m10), kQuarter), yz = ee::mul(ee::add(m12, m21), kQuarter),
              zx = ee::mul(ee::add(m20, m02), kQuarter);
    u32 x = ee::sqrt(xx), y = ee::sqrt(yy), z = ee::sqrt(zz);
    u32 w = ee::sqrt(ee::sub(ee::sub(ee::sub(kOne, xx), yy), zz));
    auto fix = [](u32& v, u32 by) {
        if (lt(by, 0))
            v = ee::neg(v);
    };
    if (lt(yy, xx) && lt(zz, xx)) { // x largest
        fix(y, xy), fix(z, zx), fix(w, wx);
    } else if (!lt(yy, xx) && lt(zz, yy)) { // y largest
        fix(z, yz), fix(x, xy), fix(w, wy);
    } else { // z largest
        fix(x, zx), fix(y, yz), fix(w, wz);
    }
    return {{x, y, z, w}};
}
// 0x252F28(dst, a, b): the quaternion product: xyz = (a x b + b*a.w) + a*b.w, w = a.w*b.w - a.b.
inline V4 quat_mul(const V4& a, const V4& b) {
    V4 r = add4(add4(cross_vu(a, b), scale4(b, a.v[3])), scale4(a, b.v[3]));
    r.v[3] = ee::sub(ee::mul(a.v[3], b.v[3]), dot3(a, b));
    return r;
}
// 0x1D58F0: the inverse of a rigid transform (rows 0..2 transposed with w = 0; row 3 = -t times
// them, accumulated from zero, w kept).
inline Mat rigid_inverse(const Mat& m) {
    Mat r;
    for (u32 i = 0; i < 3; i++)
        r[i] = {{m[0].v[i], m[1].v[i], m[2].v[i], 0}};
    r[3] = m[3];
    for (u32 l = 0; l < 3; l++)
        r[3].v[l] = ee::msub(ee::msub(ee::msub(0, r[0].v[l], m[3].v[0]), r[1].v[l], m[3].v[1]), r[2].v[l], m[3].v[2]);
    return r;
}

} // namespace t4r::fight::vec
