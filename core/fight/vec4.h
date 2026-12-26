#pragma once

// Small vector and matrix helpers of the fight ports (J4): 16-byte vectors and 4x4 row matrices of
// PS2 float bits, with the VU0 macro routines they stand for. Every float step goes through t4r::ee
// so results match the interpreter bit for bit. Internal to core/fight.

#include "base/bytes.h"
#include "base/ee_float.h"
#include "base/ee_vec.h"

#include <array>

// A file with T4R_EE_FAR has these for itself: they are not the ones the other files get.
#if defined(T4R_EE_FAR)
#define T4R_VEC [[maybe_unused]] static inline
#else
#define T4R_VEC inline
#endif

namespace t4r::fight::vec {

// The EE's arithmetic without its flags (the same results as ee::mul ... ee::msub).
T4R_VEC u32 fmul(u32 a, u32 b) { return ee::fast::mul(a, b); }
T4R_VEC u32 fadd(u32 a, u32 b) { return ee::fast::add(a, b); }
T4R_VEC u32 fsub(u32 a, u32 b) { return ee::fast::add(a, ee::neg(b)); }
T4R_VEC u32 fmadd(u32 acc, u32 a, u32 b) { return ee::madd(ee::F::raw(acc), ee::F::raw(a), ee::F::raw(b)).bits; }
T4R_VEC u32 fmsub(u32 acc, u32 a, u32 b) { return ee::msub(ee::F::raw(acc), ee::F::raw(a), ee::F::raw(b)).bits; }

struct V4 {
    u32 v[4];
};
using Mat = std::array<V4, 4>;

T4R_VEC V4 load(ByteSpan ram, u32 a) { return read_le<V4>(ram, a); }
T4R_VEC void store(std::span<u8> ram, u32 a, const V4& x) {
    write_le<V4>(ram, a, x);
}
T4R_VEC V4 add4(const V4& a, const V4& b) { // 0x1D4CF8
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = fadd(a.v[i], b.v[i]);
    return r;
}
// The RAM form of the 0x1D4CF8 macro: *dst = *pa + *pb (dispatched at the original's entry).
// lqc2/sqc2 ignore the low 4 address bits, so the ports mask like the interpreter does.
T4R_VEC void add4_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb) {
    const V4 a = load(ByteSpan(ram), pa & ~15u), b = load(ByteSpan(ram), pb & ~15u);
    store(ram, dst & ~15u, add4(a, b));
}
T4R_VEC V4 add3(const V4& a, const V4& b) { // 0x1D4D18: w from a
    V4 r = a;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = fadd(a.v[i], b.v[i]);
    return r;
}
// The RAM form of the 0x1D4D18 macro: *dst = *pa + *pb (xyz; w from pa).
T4R_VEC void add3_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb) {
    const V4 a = load(ByteSpan(ram), pa & ~15u), b = load(ByteSpan(ram), pb & ~15u);
    store(ram, dst & ~15u, add3(a, b));
}
T4R_VEC V4 sub4(const V4& a, const V4& b) { // 0x1D4D38
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = fsub(a.v[i], b.v[i]);
    return r;
}
// The RAM form of the 0x1D4D38 macro: *dst = *pa − *pb.
T4R_VEC void sub4_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb) {
    const V4 a = load(ByteSpan(ram), pa & ~15u), b = load(ByteSpan(ram), pb & ~15u);
    store(ram, dst & ~15u, sub4(a, b));
}
T4R_VEC V4 sub3(const V4& a, const V4& b) { // 0x1D4D58: w from a
    V4 r = a;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = fsub(a.v[i], b.v[i]);
    return r;
}
// The RAM form of the 0x1D4D58 macro: *dst = *pa − *pb (xyz; w from pa).
T4R_VEC void sub3_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb) {
    const V4 a = load(ByteSpan(ram), pa & ~15u), b = load(ByteSpan(ram), pb & ~15u);
    store(ram, dst & ~15u, sub3(a, b));
}
T4R_VEC V4 mul4(const V4& a, const V4& b) { // 0x1D4D78
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = fmul(a.v[i], b.v[i]);
    return r;
}
// The RAM form of the 0x1D4D78 macro: *dst = *pa * *pb.
T4R_VEC void mul4_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb) {
    const V4 a = load(ByteSpan(ram), pa & ~15u), b = load(ByteSpan(ram), pb & ~15u);
    store(ram, dst & ~15u, mul4(a, b));
}
T4R_VEC V4 mul3(const V4& a, const V4& b) { // 0x1D4D98: w from a
    V4 r = a;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = fmul(a.v[i], b.v[i]);
    return r;
}
// The RAM form of the 0x1D4D98 macro: *dst = *pa * *pb (xyz; w from pa).
T4R_VEC void mul3_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb) {
    const V4 a = load(ByteSpan(ram), pa & ~15u), b = load(ByteSpan(ram), pb & ~15u);
    store(ram, dst & ~15u, mul3(a, b));
}
// fn @ 0x1D4690(p): the length of the vector at p — sqrt(x² + y² + z²) (mula/madda/madd, then
// sqrt.s; the trailing compare's condition code is unused by the callers).
T4R_VEC u32 len3(ByteSpan ram, u32 p) {
    const u32 x = rd32(ram, p), y = rd32(ram, p + 4), z = rd32(ram, p + 8);
    return ee::sqrt(fmadd(fmadd(fmul(x, x), y, y), z, z));
}
T4R_VEC V4 scale4(const V4& a, u32 f) { // 0x1D4DB8
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = fmul(a.v[i], f);
    return r;
}
// 0x1D4DD8: xyz scaled, w kept.
T4R_VEC V4 scale3(const V4& a, u32 f) { return {{fmul(a.v[0], f), fmul(a.v[1], f), fmul(a.v[2], f), a.v[3]}}; }
T4R_VEC u32 dot3(const V4& a, const V4& b) { // 0x1D4F78
    return fmadd(fmadd(fmul(a.v[0], b.v[0]), a.v[1], b.v[1]), a.v[2], b.v[2]);
}
T4R_VEC bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
T4R_VEC bool le(u32 a, u32 b) { return ee::compare(a, b) <= 0; }

T4R_VEC Mat load_m(ByteSpan ram, u32 a) { return {load(ram, a), load(ram, a + 0x10), load(ram, a + 0x20), load(ram, a + 0x30)}; }
T4R_VEC void store_m(std::span<u8> ram, u32 a, const Mat& m) {
    for (u32 i = 0; i < 4; i++)
        store(ram, a + 0x10 * i, m[i]);
}
T4R_VEC void store_rows(std::span<u8> ram, u32 a, const Mat& m, u32 rows) {
    for (u32 i = 0; i < rows; i++)
        store(ram, a + 0x10 * i, m[i]);
}
// The RAM form of the 0x1D5990 helper: copies the 64-byte matrix at src to dst — four lq/sq
// pairs, so row k is read from (src + 0x10k) & ~15 and written to (dst + 0x10k) & ~15.
T4R_VEC void copy_m(std::span<u8> ram, u32 dst, u32 src) {
    for (u32 k = 0; k < 4; k++)
        store(ram, (dst + 0x10 * k) & ~15u, load(ByteSpan(ram), (src + 0x10 * k) & ~15u));
}
// The RAM form of the 0x20E670 macro: the original computes *dst − *src into its own stack frame
// (through 0x1D4D38, discarded) and then copies the first quad: *dst = *src. lq/sq mask & ~15.
T4R_VEC void copy4_after_dead_sub(std::span<u8> ram, u32 dst, u32 src) {
    store(ram, dst & ~15u, load(ByteSpan(ram), src & ~15u));
}
// The RAM form of the 0x1D59D8 helper: zeroes rows 0–2 (three sq of $zero, masked with & ~15),
// stores vf0 = (0, 0, 0, 1.0) to row 3 (the VU0 zero register has w = 1), then writes 1.0f to
// the raw offsets +0x00, +0x14 and +0x28 — the identity matrix (frame_data.md).
T4R_VEC void identity_to(std::span<u8> ram, u32 dst) {
    for (u32 k = 0; k < 3; k++)
        for (u32 i = 0; i < 4; i++)
            wr32(ram, ((dst + 0x10 * k) & ~15u) + 4 * i, 0);
    const u32 r3 = (dst + 0x30) & ~15u;
    wr32(ram, r3, 0);
    wr32(ram, r3 + 4, 0);
    wr32(ram, r3 + 8, 0);
    wr32(ram, r3 + 12, 0x3F800000);  // vf0.w
    wr32(ram, dst + 0x28, 0x3F800000);
    wr32(ram, dst + 0x00, 0x3F800000);
    wr32(ram, dst + 0x14, 0x3F800000);
}
T4R_VEC Mat identity() { // 0x1D59D8
    Mat m{};
    m[0].v[0] = m[1].v[1] = m[2].v[2] = m[3].v[3] = 0x3F800000;
    return m;
}
// 0x1D57C0(dst, b, a): row i of dst = a[i] (as a row vector) times b, the four rows read first.
T4R_VEC Mat mat_mul(const Mat& a, const Mat& b) {
    Mat r;
#if T4R_EE_ROWS
    ee::v4::rows(b[0].v, a[0].v, r[0].v, 4);
    return r;
#endif
    for (u32 i = 0; i < 4; i++) {
        const bool turn = !(a[i].v[3] << 1); // a direction's row: its last product is nothing, which only a sum of nothing can tell (its sign)
        for (u32 l = 0; l < 4; l++) {
            const u32 three = fmadd(fmadd(fmul(b[0].v[l], a[i].v[0]), b[1].v[l], a[i].v[1]), b[2].v[l], a[i].v[2]);
            r[i].v[l] = turn && (three << 1) ? three : fmadd(three, b[3].v[l], a[i].v[3]);
        }
    }
    return r;
}
// The RAM form of 0x1D57C0(dst, m1, m2): *dst = [m2] × [m1] — row i of dst = m2's row i (as a
// row vector) times m1, all four rows read before any is written. lqc2/sqc2 ignore the low 4
// address bits, so the ports mask like the interpreter does.
T4R_VEC void mat_mul_to(std::span<u8> ram, u32 dst, u32 m1, u32 m2) {
#if T4R_EE_ROWS
    // Where they lie, when no row is written before it is read: rows() reads m1 whole first but for a lost carry, and m2 a row at a time.
    const u32 to = dst & ~15u, m = m1 & ~15u, v = m2 & ~15u;
#if defined(T4R_TRUST_ADDRESSES)
    const auto within = [](u32) { return true; };
#else
    const auto within = [&](u32 at) { return at <= ram.size() && ram.size() - at >= 0x40; };
#endif
    if ((to - m + 0x3F) > 0x7E && (to - v - 1) > 0x3E && within(to) && within(m) && within(v)) {
        const auto words = [&](u32 at) { return reinterpret_cast<u32*>(ram.data() + at); };
        ee::v4::rows(words(m), words(v), words(to), 4);
        return;
    }
#endif
    Mat a, b;
    for (u32 k = 0; k < 4; k++) {
        a[k] = load(ByteSpan(ram), (m2 + 0x10 * k) & ~15u);
        b[k] = load(ByteSpan(ram), (m1 + 0x10 * k) & ~15u);
    }
    const Mat r = mat_mul(a, b);
    for (u32 k = 0; k < 4; k++)
        store(ram, (dst + 0x10 * k) & ~15u, r[k]);
}
// The RAM form of 0x18DD88(dst, m, a): *dst = [a] × [m] (0x1D57C0), then row 3 of dst is a's
// row 3 — the original reads a's row 3 into a stack slot before the product and stores it back
// after, so the product's row 3 is discarded.
T4R_VEC void mat_mul_row3_to(std::span<u8> ram, u32 dst, u32 m, u32 a) {
    const V4 row3 = load(ByteSpan(ram), (a + 0x30) & ~15u);  // the lq before the jal
    mat_mul_to(ram, dst, m, a);
    store(ram, (dst + 0x30) & ~15u, row3);
}
// The x, y, z of a x b as the original's six products and three differences.
T4R_VEC V4 cross(const V4& a, const V4& b, u32 w) {
    return {{fsub(fmul(a.v[1], b.v[2]), fmul(a.v[2], b.v[1])),
             fsub(fmul(a.v[2], b.v[0]), fmul(a.v[0], b.v[2])),
             fsub(fmul(a.v[0], b.v[1]), fmul(a.v[1], b.v[0])), w}};
}
// 0x1D4E90(dst, src): xyz / sqrt(x*x + y*y + z*z) (the FPU accumulator, then rsqrt), w = 0.
T4R_VEC V4 normalize3(const V4& a) {
    const u32 l2 = fmadd(fmadd(fmul(a.v[0], a.v[0]), a.v[1], a.v[1]), a.v[2], a.v[2]);
    const u32 inv = ee::rsqrt(0x3F800000, l2);
    return {{fmul(a.v[0], inv), fmul(a.v[1], inv), fmul(a.v[2], inv), 0}};
}
// The RAM form of the 0x1D4E90 macro: *dst = *src with xyz scaled to unit length and w = 0
// (lqc2/sqc2 mask & ~15). Returns the scale, which the original leaves in v0 with mfc1. The
// length sum comes from plain lwc1 reads at src, so an unaligned src squares the words at
// src..src+8 but scales and stores the quad at (src & ~15).
T4R_VEC u32 normalize3_to(std::span<u8> ram, u32 dst, u32 src) {
    const u32 x = rd32(ram, src), y = rd32(ram, src + 4), z = rd32(ram, src + 8);
    const u32 l2 = fmadd(fmadd(fmul(x, x), y, y), z, z);
    const u32 inv = ee::rsqrt(0x3F800000u, l2);
    const V4 a = load(ByteSpan(ram), src & ~15u);
    store(ram, dst & ~15u,
          V4{{fmul(a.v[0], inv), fmul(a.v[1], inv), fmul(a.v[2], inv), 0}});
    return inv;
}
// 0x1D5750(dst, m, v): v (row) times m.
T4R_VEC V4 vec_mat(const Mat& m, const V4& v) {
    V4 r;
#if T4R_EE_ROWS
    ee::v4::rows(m[0].v, v.v, r.v, 1);
    return r;
#endif
    for (u32 l = 0; l < 4; l++)
        r.v[l] = fmadd(fmadd(fmadd(fmul(m[0].v[l], v.v[0]), m[1].v[l], v.v[1]), m[2].v[l], v.v[2]),
                          m[3].v[l], v.v[3]);
    return r;
}
// The RAM form of the 0x1D5750 macro: *dst = *pv · *pm (v as a row vector, the matrix rows
// are the basis vectors). lqc2/sqc2 ignore the low 4 address bits, so the ports mask.
T4R_VEC void vec_mat_to(std::span<u8> ram, u32 dst, u32 pm, u32 pv) {
    store(ram, dst & ~15u,
          vec_mat(load_m(ByteSpan(ram), pm & ~15u), load(ByteSpan(ram), pv & ~15u)));
}
// The RAM form of the 0x18DE08 macro: for each of the three vectors at *pv (+0x10 apart),
// *dst+i = v.xyz · *pm using only the matrix's first three rows (no w term) — the
// local-matrix-from-world helper (head_aim.md, juggle_walls.md). Ports mask like the interpreter.
T4R_VEC void vec_mat3_to(std::span<u8> ram, u32 dst, u32 pm, u32 pv) {
    Mat m = load_m(ByteSpan(ram), pm & ~15u);
#if T4R_EE_ROWS
    const u32 v0 = pv & ~15u, to = dst & ~15u;
    if (to <= v0 || v0 + 0x30 <= to) { // no vector is written before it is read
        V4 v[3], r[3];
        for (u32 i = 0; i < 3; i++)
            v[i] = load(ByteSpan(ram), v0 + 0x10 * i), v[i].v[3] = 0;
        m[3] = {{0x80000000, 0x80000000, 0x80000000, 0x80000000}}; // by 0 it is -0, which changes nothing it is added to
        ee::v4::rows(m[0].v, v[0].v, r[0].v, 3);
        for (u32 i = 0; i < 3; i++)
            store(ram, to + 0x10 * i, r[i]);
        return;
    }
#endif
    for (u32 i = 0; i < 3; i++) {
        const V4 v = load(ByteSpan(ram), (pv + 0x10 * i) & ~15u);
        V4 r;
        for (u32 l = 0; l < 4; l++)
            r.v[l] = fmadd(fmadd(fmul(m[0].v[l], v.v[0]), m[1].v[l], v.v[1]), m[2].v[l],
                                    v.v[2]);
        store(ram, (dst + 0x10 * i) & ~15u, r);
    }
}
// The RAM form of the 0x1D4ED8 macro: *dst = *pa·t + *pb·(1 − t) per lane (the foot
// interpolation of juggle_walls.md; the 1 − t is an FPU sub.s). Ports mask like the interpreter.
T4R_VEC void lerp4_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb, u32 t) {
    const V4 a = load(ByteSpan(ram), pa & ~15u), b = load(ByteSpan(ram), pb & ~15u);
    const u32 u = fsub(0x3F800000u, t);
    V4 r;
    for (u32 l = 0; l < 4; l++)
        r.v[l] = fmadd(fmul(a.v[l], t), b.v[l], u);
    store(ram, dst & ~15u, r);
}
// The RAM form of the 0x1D5958 macro: *dst = *psrc with the xyz of *pv added to row 3's xyz
// (w copied). The VU0 add takes (vec, row) — the shared float model is operand-order
// sensitive. lq/sq/lqc2/sqc2 ignore the low 4 address bits, so the ports mask.
T4R_VEC void copy_add_row3_to(std::span<u8> ram, u32 dst, u32 src, u32 pv) {
    const V4 vec = load(ByteSpan(ram), pv & ~15u);
    Mat m = load_m(ByteSpan(ram), src & ~15u);
    for (u32 i = 0; i < 3; i++)
        m[3].v[i] = fadd(vec.v[i], m[3].v[i]);
    store_m(ram, dst & ~15u, m);
}
// 0x1D4F58(dst, a, b): a x b through the VU0 outer product (vopmula then vopmsub); w = a.w.
T4R_VEC V4 cross_vu(const V4& a, const V4& b) {
    return {{fmsub(fmul(a.v[1], b.v[2]), b.v[1], a.v[2]), fmsub(fmul(a.v[2], b.v[0]), b.v[2], a.v[0]),
             fmsub(fmul(a.v[0], b.v[1]), b.v[0], a.v[1]), a.v[3]}};
}
// The RAM form of the 0x1D4F58 macro: *dst = *pa x *pb (w from pa).
T4R_VEC void cross_vu_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb) {
    const V4 a = load(ByteSpan(ram), pa & ~15u), b = load(ByteSpan(ram), pb & ~15u);
    store(ram, dst & ~15u, cross_vu(a, b));
}
// The RAM form of the 0x1D4DF8 macro: *dst = *pa · (1 / w) with w = f12 — the perspective
// divide: vdiv $Q = vf0.w / w, then vmulq.xyzw; lqc2/sqc2 mask the addresses with & ~15.
T4R_VEC void div_w_to(std::span<u8> ram, u32 dst, u32 src, u32 w) {
    const V4 a = load(ByteSpan(ram), src & ~15u);
    store(ram, dst & ~15u, scale4(a, ee::div(0x3F800000u, w)));
}
// 0x1D58A8(dst, m): the full 4x4 transpose.
T4R_VEC Mat transpose(const Mat& m) {
    Mat r;
    for (u32 i = 0; i < 4; i++)
        for (u32 j = 0; j < 4; j++)
            r[i].v[j] = m[j].v[i];
    return r;
}
// The RAM form of the 0x1D58A8 macro: *dst = the 4x4 transpose of *src (pextl/pextu/pcpy shuffle).
T4R_VEC void transpose_to(std::span<u8> ram, u32 dst, u32 src) {
    store_m(ram, dst & ~15u, transpose(load_m(ByteSpan(ram), src & ~15u)));
}
// 0x252FE0(out, m): the unit quaternion of the rotation m (rows 0..2), from the largest of the
// squared components, each sign then fixed by the matching off-diagonal sums.
T4R_VEC V4 mat_quat(const Mat& m) {
    const u32 m00 = m[0].v[0], m01 = m[0].v[1], m02 = m[0].v[2], m10 = m[1].v[0], m11 = m[1].v[1], m12 = m[1].v[2],
              m20 = m[2].v[0], m21 = m[2].v[1], m22 = m[2].v[2];
    constexpr u32 kOne = 0x3F800000, kQuarter = 0x3E800000;
    const u32 xx = fmul(fsub(fsub(fadd(m00, kOne), m11), m22), kQuarter);
    const u32 yy = fmul(fsub(fadd(fsub(kOne, m00), m11), m22), kQuarter);
    const u32 zz = fmul(fadd(fsub(fsub(kOne, m00), m11), m22), kQuarter);
    const u32 wz = fmul(fsub(m10, m01), kQuarter), wy = fmul(fsub(m02, m20), kQuarter),
              wx = fmul(fsub(m21, m12), kQuarter);
    const u32 xy = fmul(fadd(m01, m10), kQuarter), yz = fmul(fadd(m12, m21), kQuarter),
              zx = fmul(fadd(m20, m02), kQuarter);
    u32 x = ee::sqrt(xx), y = ee::sqrt(yy), z = ee::sqrt(zz);
    u32 w = ee::sqrt(fsub(fsub(fsub(kOne, xx), yy), zz));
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
T4R_VEC V4 quat_mul(const V4& a, const V4& b) {
    V4 r = add4(add4(cross_vu(a, b), scale4(b, a.v[3])), scale4(a, b.v[3]));
    r.v[3] = fsub(fmul(a.v[3], b.v[3]), dot3(a, b));
    return r;
}
// The RAM form of the 0x252F28 routine: *dst = quat_mul(*pa, *pb). The original runs it as VU0
// macros over two stack scratch quads and returns the result's low 8 bytes in v0 (the final lq).
T4R_VEC void quat_mul_to(std::span<u8> ram, u32 dst, u32 pa, u32 pb) {
    store(ram, dst, quat_mul(load(ram, pa), load(ram, pb)));
}
// 0x1D58F0: the inverse of a rigid transform (rows 0..2 transposed with w = 0; row 3 = -t times
// them, accumulated from zero, w kept).
T4R_VEC Mat rigid_inverse(const Mat& m) {
    Mat r;
    for (u32 i = 0; i < 3; i++)
        r[i] = {{m[0].v[i], m[1].v[i], m[2].v[i], 0}};
    r[3] = m[3];
    for (u32 l = 0; l < 3; l++)
        r[3].v[l] = fmsub(fmsub(fmsub(0, r[0].v[l], m[3].v[0]), r[1].v[l], m[3].v[1]), r[2].v[l], m[3].v[2]);
    return r;
}

// The RAM form of the 0x1D58F0 macro: *dst = the inverse of the rigid transform *src — the three
// rows transposed with w = 0 (the pextl/pextu/pcpy shuffle, with the VU0 zero register for the w
// lane) and row 3 = −t times them through the accumulator, its w kept. lq/sq mask & ~15.
T4R_VEC void rigid_inverse_to(std::span<u8> ram, u32 dst, u32 src) {
    store_m(ram, dst & ~15u, rigid_inverse(load_m(ByteSpan(ram), src & ~15u)));
}

// The RAM form of 0x2518B0(dst, pm, pv): the two macros above in one go — the original builds the
// inverse in its stack frame and then does *dst = *pv · inverse(*pm).
T4R_VEC void vec_mat_rigid_inverse_to(std::span<u8> ram, u32 dst, u32 pm, u32 pv) {
    store(ram, dst & ~15u,
          vec_mat(rigid_inverse(load_m(ByteSpan(ram), pm & ~15u)),
                  load(ByteSpan(ram), pv & ~15u)));
}

// sqrt(x² + z²) of a − b: the same squares as dist_3d, summed without the y lane — the arithmetic of
// the 0x21CB58 macro.
T4R_VEC u32 dist_xz(const V4& a, const V4& b) {
    const V4 d = sub4(a, b);
    const V4 sq = mul4(d, d);
    return ee::sqrt(fadd(sq.v[0], sq.v[2]));
}
// sqrt(x² + y² + z²) of a − b: the two vec macros' squares summed by two add.s, then the hardware
// sqrt.s — the arithmetic of the 0x21CA58 macro, shared by its ports.
T4R_VEC u32 dist_3d(const V4& a, const V4& b) {
    const V4 d = sub4(a, b);
    const V4 sq = mul4(d, d);
    return ee::sqrt(fadd(fadd(sq.v[0], sq.v[1]), sq.v[2]));
}
// sqrt(y²) of a − b: the same sub/mul macros, but only the y lane's square reaches the sqrt.s
// (the lwc1 0x4($sp) of the 0x21CB00 macro) — |a.y − b.y| up to the two roundings.
T4R_VEC u32 dist_dy(const V4& a, const V4& b) {
    const V4 d = sub4(a, b);
    const V4 sq = mul4(d, d);
    return ee::sqrt(sq.v[1]);
}

} // namespace t4r::fight::vec
