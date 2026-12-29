// The rig builder, ported from docs/specs/rig_builder.md (0x18FD30). The routine is VU0 macro code
// with FPU scalar glue: the Vu below mirrors the interpreter's VU0 (tools/diffharness/ee_vu0.cpp)
// lane for lane, including the MAC flags the two cfc2 reads test, and every float step goes through
// the PS2 model. The builder's own stack slots (sp+0x00..0x4F) are the scr quads: nothing outside
// the routine reads them, so they need no RAM.

#include "fight/rig_builder.h"

#include <array>
#include <cstring>

#include "base/ee_float.h"
#include "fight/real.h"
#include "fight/vec4.h"

namespace t4r::fight {

namespace {

using V = std::array<u32, 4>;

constexpr u32 kOne = 0x3F800000u;
constexpr u32 kHalf = 0x3F000000u;
constexpr V kZeros = {0u, 0u, 0u, 0u}; // what `por $rt, $zero, $zero` puts in a quad

// ---------------------------------------------------------------- the VU0 register file
// The same model as the interpreter's, without the MAC flags: dest-masked lane arithmetic,
// the 24-bit VCLIPw history, and the ACC. Only the forms the routine uses.

struct Vu {
    V vf[32]{};
    V acc{};
    u32 clip = 0;
    bool quick = false; // Ctx::quick, for xform
    Vu() { vf[0][3] = 0x3F800000u; } // the interpreter's reset: vf0.w is 1.0, the clip threshold
};

enum K { kAdd, kSub, kMul, kMadd, kMsub, kMax, kMini };

V bc(const V& t, int lane) { return {t[lane], t[lane], t[lane], t[lane]}; }

// Dest-masked lane arithmetic. The MAC flags are read in one place only, and only y's sign, which the number itself has.
template <K k>
[[gnu::noinline]] void ar_of(Vu& u, u32 d, const V& s, const V& t, V& to) {
    V res;
#if T4R_EE_VEC
    namespace v4 = ee::v4;
    if constexpr (k != kMax && k != kMini) {
        const v4::Q a = v4::load(s.data()), b = v4::load(t.data());
        if constexpr (k == kAdd || k == kSub)
            v4::store(res.data(), v4::add(a, k == kAdd ? b : veorq_u32(b, v4::all(0x80000000u))));
        else if constexpr (k == kMul)
            v4::store(res.data(), v4::mul(a, b));
        else if constexpr (k == kMadd)
            v4::store(res.data(), v4::madd(v4::load(u.acc.data()), a, b));
        else
            for (u32 i = 0; i < 4; i++)
                res[i] = (d >> (3 - i)) & 1 ? ee::msub(u.acc[i], s[i], t[i]) : 0;
    } else
#endif
        for (u32 i = 0; i < 4; i++) {
            if (!((d >> (3 - i)) & 1))
                continue;
            if constexpr (k == kAdd) res[i] = ee::add(s[i], t[i]);
            else if constexpr (k == kSub) res[i] = ee::sub(s[i], t[i]);
            else if constexpr (k == kMul) res[i] = ee::mul(s[i], t[i]);
            else if constexpr (k == kMadd) res[i] = ee::madd(u.acc[i], s[i], t[i]);
            else if constexpr (k == kMsub) res[i] = ee::msub(u.acc[i], s[i], t[i]);
            else if constexpr (k == kMax) res[i] = ee::max(s[i], t[i]);
            else res[i] = ee::min(s[i], t[i]);
        }
    for (u32 i = 0; i < 4; i++)
        if ((d >> (3 - i)) & 1)
            to[i] = res[i];
}
inline void ar(Vu& u, K k, u32 d, const V& s, const V& t, bool to_acc, u32 fd) {
    V none;
    V& to = to_acc ? u.acc : fd ? u.vf[fd] : none;
    switch (k) {
    case kAdd: return ar_of<kAdd>(u, d, s, t, to);
    case kSub: return ar_of<kSub>(u, d, s, t, to);
    case kMul: return ar_of<kMul>(u, d, s, t, to);
    case kMadd: return ar_of<kMadd>(u, d, s, t, to);
    case kMsub: return ar_of<kMsub>(u, d, s, t, to);
    case kMax: return ar_of<kMax>(u, d, s, t, to);
    case kMini: return ar_of<kMini>(u, d, s, t, to);
    }
}

// Three numbers of four, for the quick way.
#if defined(__ARM_NEON)
T4R_EE_INLINE Real4 load4(const u8* p) { return {vreinterpretq_f32_u8(vld1q_u8(p))}; }
T4R_EE_INLINE float dot(Real4 a, Real4 b) {
    const float32x4_t p = vmulq_f32(a.v, b.v);
    const float32x2_t lo = vget_low_f32(p);
    return vget_lane_f32(vadd_f32(vpadd_f32(lo, lo), vget_high_f32(p)), 0);
}
T4R_EE_INLINE Real4 with_w(Real4 a, Real4 w) { return {vsetq_lane_f32(vgetq_lane_f32(w.v, 3), a.v, 3)}; }
T4R_EE_INLINE Real4 crossed(Real4 a, Real4 b) { // w is of no use
    const auto turn = [](float32x4_t x) { // y z x
        const float32x2_t lo = vget_low_f32(x), hi = vget_high_f32(x);
        return vcombine_f32(vext_f32(lo, hi, 1), lo);
    };
    return {turn(vsubq_f32(vmulq_f32(a.v, turn(b.v)), vmulq_f32(turn(a.v), b.v)))};
}
// Whether both lie beyond the same side of the box from -1 to 1; or, for `low`, both under 0.
T4R_EE_INLINE bool both_beside(Real4 a, Real4 b, bool low) {
    const float32x4_t one = vdupq_n_f32(1), less = vmaxq_f32(a.v, b.v), more = vminq_f32(a.v, b.v);
    const uint32x4_t out = vorrq_u32(vcgtq_f32(more, one), vcltq_f32(less, vnegq_f32(one)));
    const uint32x2_t any = vorr_u32(vget_low_u32(out), vset_lane_u32(0, vget_high_u32(out), 1));
    return (vget_lane_u64(vreinterpret_u64_u32(any), 0) != 0) || (low && vgetq_lane_f32(less, 1) < 0);
}
#else
T4R_EE_INLINE Real4 load4(const u8* p) {
    Real4 r;
    std::memcpy(r.v, p, 16);
    return r;
}
T4R_EE_INLINE float dot(Real4 a, Real4 b) { return a.v[0] * b.v[0] + a.v[1] * b.v[1] + a.v[2] * b.v[2]; }
T4R_EE_INLINE Real4 with_w(Real4 a, Real4 w) {
    a.v[3] = w.v[3];
    return a;
}
T4R_EE_INLINE Real4 crossed(Real4 a, Real4 b) {
    return {{a.v[1] * b.v[2] - a.v[2] * b.v[1], a.v[2] * b.v[0] - a.v[0] * b.v[2], a.v[0] * b.v[1] - a.v[1] * b.v[0], 0}};
}
T4R_EE_INLINE bool both_beside(Real4 a, Real4 b, bool low) {
    for (u32 i = 0; i < 3; i++)
        if ((a.v[i] > 1 && b.v[i] > 1) || (a.v[i] < -1 && b.v[i] < -1))
            return true;
    return low && a.v[1] < 0 && b.v[1] < 0;
}
#endif

// vmulax.xyzw/vmadday.xyzw/vmaddaz.xyzw/vmaddw.xyzw: the row-major product of the matrix in
// vf[m..m+3] with the point in vf[p], into vf[fd].
void xform(Vu& u, u32 m, u32 p, u32 fd) { // nothing reads the ACC it would leave: every sum starts its own
    if (u.quick) {
        const auto four = [&](u32 k) { return load4(reinterpret_cast<const u8*>(u.vf[k].data())); };
        const Real4 rows[4] = {four(m), four(m + 1), four(m + 2), four(m + 3)};
        return moved(rows, four(p)).to(reinterpret_cast<u8*>(u.vf[fd].data()));
    }
    static_assert(sizeof(V) == sizeof(vec::V4));
    vec::Mat rows;
    vec::V4 at;
    std::memcpy(&rows, &u.vf[m], sizeof rows);
    std::memcpy(&at, &u.vf[p], sizeof at);
    const vec::V4 r = vec::vec_mat(rows, at);
    std::memcpy(&u.vf[fd], &r, sizeof r);
}
// vclipw.xyz $fs, $ftw: the two out-of-range bits per lane, pushed into the 24-bit history.
void clipw(Vu& u, const V& s, const V& t) {
    const u32 w = ee::abs(t[3]), nw = ee::neg(w);
    u32 bits = 0;
    for (int i = 0; i < 3; i++) {
        if (ee::compare(s[i], w) > 0) bits |= 1u << (2 * i);
        if (ee::compare(s[i], nw) < 0) bits |= 2u << (2 * i);
    }
    u.clip = ((u.clip << 6) | bits) & 0xFFFFFFu;
}

// vopmula.xyz $ACC, $fs, $ft: ACC.xyz = fs.yzx * ft.zxy (the cross product's first half).
void opmula(Vu& u, u32 fs, u32 ft) {
    const V s = u.vf[fs], t = u.vf[ft];
    ar(u, kMul, 0xE, V{s[1], s[2], s[0], 0}, V{t[2], t[0], t[1], 0}, true, 0);
}

// vopmsub.xyz $fd, $fs, $ft: fd.xyz = ACC - fs.yzx * ft.zxy (the second half, and the MAC guard).
void opmsub(Vu& u, u32 fs, u32 ft, u32 fd) {
    const V s = u.vf[fs], t = u.vf[ft];
    ar(u, kMsub, 0xE, V{s[1], s[2], s[0], 0}, V{t[2], t[0], t[1], 0}, false, fd);
}

// ---------------------------------------------------------------- the routine's state
struct Ctx {
    std::span<u8> ram;
    Vu vu;
    u32 f[32]{}; // the FPU registers, as bits
    u32 facc = 0;
    V scr[5]{}; // sp+0x00, +0x10, +0x20, +0x30, +0x40
    RigGiven given{};
    // For the picture alone, as all of the cloth is (docs/dev/PICTURE_FLOATS.md): ordinary floats, four at a time where that goes, and the processor's
    // own quotients and roots. Else the console's bits.
    bool quick = false;
    u32 div(u32 a, u32 b) const { return quick ? (Real::raw(a) / Real::raw(b)).bits() : ee::div(a, b); }
    u32 sqrt(u32 a) const { return quick ? t4r::fight::sqrt(Real::raw(a)).bits() : ee::sqrt(a); }
    u32 rsqrt(u32 a, u32 b) const { return div(a, sqrt(b)); }

    u32 sf(int off) const { return scr[off >> 4][(off >> 2) & 3]; } // lwc1 $fX, off($sp)
    void stf(int off, u32 v) { scr[off >> 4][(off >> 2) & 3] = v; } // swc1 $fX, off($sp)

    V ldq(u32 a) const {
        a &= ~15u;
        return {rd32(ram, a), rd32(ram, a + 4), rd32(ram, a + 8), rd32(ram, a + 12)};
    }
    void stq(u32 a, const V& v) {
        a &= ~15u;
        wr32(ram, a, v[0]);
        wr32(ram, a + 4, v[1]);
        wr32(ram, a + 8, v[2]);
        wr32(ram, a + 12, v[3]);
    }
    // qmtc2.ni $v0, $vf1: the 32-bit value in lane x, its sign extension in the rest. Only $vf1x
    // is ever read back, but the whole quad is what the instruction writes.
    void qmtc2(u32 v) { qmtc2v(1, v); }
    void qmtc2v(u32 fd, u32 v) {
        const u32 hi = (v & 0x80000000u) ? 0xFFFFFFFFu : 0u;
        vu.vf[fd] = {v, hi, hi, hi};
    }
    // The clip test both kind handlers run after the two VCLIPw's: the same lane out of range in
    // the two most recent results.
    bool clipped() const { return ((vu.clip >> 6) & vu.clip) & 0x3F; }
};

// mula.s / madda.s / madd.s: facc = a0*b0, facc += a1*b1, fd = a2*b2 + facc.
u32 dot3(Ctx& c, u32 a0, u32 b0, u32 a1, u32 b1, u32 a2, u32 b2) {
    if (c.quick) { // (nobody reads the sum it would leave)
        const auto f = [](u32 v) { return ee::fast::host(v); };
        return ee::fast::bits(f(a0) * f(b0) + f(a1) * f(b1) + f(a2) * f(b2));
    }
    c.facc = ee::mul(a0, b0);
    c.facc = ee::madd(c.facc, a1, b1);
    return ee::madd(c.facc, a2, b2);
}

// The first thing each shape's handler looks at, told quickly: a point that was and is beyond the same side of the shape has nothing to do with it.
bool beside(const Ctx& c, u32 now, u32 before, bool low = false) {
    const u8* const m = reinterpret_cast<const u8*>(&c.vu.vf[8]);
    const auto put = [&](u32 row, u32 at) {
        const Real4 rows[4] = {load4(m + row), load4(m + row + 16), load4(m + row + 32), load4(m + row + 48)};
        return moved(rows, load4(c.ram.data() + (at & ~15u)));
    };
    return both_beside(put(0, now), put(64, before), low);
}

// The 0x60-stride list transform of §2 and §3: dst[i]+0x00 = M × src[i], dst[i]+0x20 all zeros,
// and the written quad copied back to +0x30 and +0x40.
void list_transform(Ctx& c, u32 m_rows, u32 src, u32 dst, s32 n) {
    for (; n > 0; n--, src += 0x10, dst += 0x60) {
        c.vu.vf[16] = c.ldq(src);
        xform(c.vu, m_rows, 16, 16);
        c.stq(dst, c.vu.vf[16]);
        const V q = c.ldq(dst);
        c.stq(dst + 0x20, kZeros);
        c.stq(dst + 0x40, q);
        c.stq(dst + 0x30, q);
    }
}

// ---------------------------------------------------------------- kind 0 (0x18FEFC)
// The ball-and-socket list: each bone of each sublist is pulled onto the segment the object's two
// matrices give it and re-projected (§4). The labels are the original's addresses.
void kind0(Ctx& c, u32 a3, u32 a2, u32 t0in, u32& t3, u32& t5) {
    u32 t0 = t0in, v0 = 0, v1 = 0, t1 = 0, t2 = 0, ok = 0;
    v1 = rd32(c.ram, a3 + 0x04); // the sublist count
    if (s32(v1) <= 0) {
        t5 = a2 - 1;
        t3 = t0 + 4;
        return;
    }
    v0 = a3 + 0x08; // the sublist pointer array
    t5 = a2 - 1;
    t3 = t0 + 4;
L18FF10:
    t0 = rd32(c.ram, v0); // this sublist's bone count
    if (s32(t0) <= 0)
        goto L190364;
    a2 = rd32(c.ram, v0 + 0x04); // the bone array
    t2 = v1 - 1;
    t1 = v0 + 8;
    c.f[9] = 0;
L18FF34:
    if (c.quick && beside(c, a2, a2 + 0x30)) {
        ok = 0;
        goto L190344;
    }
    c.vu.vf[17] = c.ldq(a2);
    c.vu.vf[18] = c.ldq(a2 + 0x30);
    xform(c.vu, 8, 17, 17);  // the bone position through the object's second matrix
    xform(c.vu, 12, 18, 18); // and its offset vector through the third
    clipw(c.vu, c.vu.vf[17], c.vu.vf[0]);
    c.scr[0] = c.vu.vf[17];
    clipw(c.vu, c.vu.vf[18], c.vu.vf[0]);
    c.scr[1] = c.vu.vf[18];
    c.vu.vf[16] = c.scr[0];
    c.vu.vf[31] = c.scr[1];
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16); // the difference of the two
    ok = 0;                                                   // 0x18FF90, the branch's delay slot
    if (c.clipped())
        goto L190344;
    c.f[2] = c.sf(0x10);
    c.f[1] = c.sf(0x14);
    c.f[0] = c.sf(0x18);
    c.f[8] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |offset|²
    c.scr[2] = c.vu.vf[16];
    c.f[10] = kOne;
    c.f[2] = c.sf(0x10); // 0x18FFC8, the bc1f's delay slot
    if (ee::compare(c.f[8], c.f[10]) >= 0)
        goto L190188;
    // The short case (0x18FFC8): the closest point of the segment bone → bone + offset·vf20.
    c.vu.vf[16] = c.scr[1];
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[17] = c.scr[2];
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.scr[3] = c.vu.vf[16];
    c.f[2] = c.sf(0x30);
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.scr[4] = c.vu.vf[17];
    c.f[5] = c.sf(0x40); // 0x190010, the bc1f's delay slot
    if (ee::compare(c.f[6], c.f[9]) != 0) {
        // 0x19002C: t = -dot(d, p) / |p|², the point d + t·p.
        c.f[4] = c.sf(0x44);
        c.f[3] = c.sf(0x48);
        c.f[2] = c.sf(0x30);
        c.f[1] = c.sf(0x34);
        c.f[0] = c.sf(0x38);
        c.f[7] = dot3(c, c.f[5], c.f[2], c.f[4], c.f[1], c.f[3], c.f[0]);
        c.f[6] = ee::neg(c.f[6]);
        c.f[6] = c.div(c.f[7], c.f[6]);
        c.qmtc2(c.f[6]);
        ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
        c.scr[3] = c.vu.vf[16];
        c.vu.vf[31] = c.scr[4];
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    } else {
        // 0x190014: a zero segment, the closest point is the origin.
        c.vu.vf[31] = c.scr[3];
        c.scr[3] = c.vu.vf[17];
        c.f[7] = 0;
        ar(c.vu, kSub, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    }
    c.f[2] = c.sf(0x30);
L190070:
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.scr[4] = c.vu.vf[16];
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[0] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[6] = ee::mul(c.f[6], c.f[11]); // 100 · |d|²
    c.f[2] = c.f[0];
    c.vu.vf[16] = c.scr[3];
    c.f[1] = c.div(c.f[6], c.f[2]);
    if (ee::compare(c.f[7], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[9]); // -0: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[9]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[1] = c.sqrt(c.f[1]);
    if (ee::compare(c.f[6], c.f[2]) < 0) {
        c.vu.vf[31] = c.scr[4];
        c.f[0] = ee::sub(c.f[13], c.f[1]); // 0x1900F4: the blend complement 1 − sqrt(t)
        c.qmtc2(c.f[0]);                    // 0x1900FC
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[31] = c.scr[1];
    ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.scr[0] = c.vu.vf[16];
    c.f[2] = c.sf(0x00);
    c.f[1] = c.sf(0x04);
    c.f[0] = c.sf(0x08);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[7] = 0;
    c.f[0] = kOne;
    c.f[8] = c.rsqrt(c.f[0], c.f[6]);
    if (ee::compare(c.f[6], c.f[7]) == 0) {
        ok = 0; // 0x19014C, the bc1tl's delay slot
        goto L190344;
    }
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.qmtc2(c.f[8]);
        ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
        ok = 1;
    }
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    goto L190344;
L190188:
    // The long case: the bone is pulled to the plane through the segment's far end, normal to the
    // offset, and the two roots of the sphere equation pick where on it it lands.
    c.f[1] = c.sf(0x14);
    c.f[0] = c.sf(0x18);
    c.f[5] = c.sf(0x20);
    c.f[4] = c.sf(0x24);
    c.f[3] = c.sf(0x28);
    c.f[7] = dot3(c, c.f[2], c.f[5], c.f[1], c.f[4], c.f[0], c.f[3]); // dot(offset, difference)
    c.f[8] = ee::sub(c.f[8], c.f[10]); // 0x1901B4, the bc1t's delay slot
    if (ee::compare(c.f[9], c.f[7]) <= 0)
        goto L190344; // 0x1901B0: the bone already looks away from the segment
    c.f[6] = dot3(c, c.f[5], c.f[5], c.f[4], c.f[4], c.f[3], c.f[3]); // |difference|²
    c.facc = ee::mul(c.f[7], c.f[7]);
    c.f[8] = ee::msub(c.facc, c.f[6], c.f[8]);
    c.vu.vf[17] = c.scr[2];
    c.f[0] = c.sqrt(c.f[8]); // 0x1901D0
    ok = 0;                    // 0x1901E0, the bc1t's delay slot
    if (ee::compare(c.f[8], c.f[9]) <= 0)
        goto L190344; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[7] = ee::neg(c.f[7]);
    c.vu.vf[16] = c.scr[0];
    c.scr[4] = c.vu.vf[17];
    c.f[7] = ee::sub(c.f[7], c.f[0]);
    c.f[7] = c.div(c.f[7], c.f[6]);
    c.f[8] = ee::sub(c.f[10], c.f[7]);
    if (ee::compare(c.f[8], c.f[9]) <= 0)
        goto L190344; // 0x190214: the root is behind the bone
    c.qmtc2(c.f[8]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    c.vu.vf[31] = c.scr[2];
    ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    c.scr[1] = c.vu.vf[16];
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.scr[3] = c.vu.vf[16];
    c.f[4] = c.sf(0x30);
    c.f[3] = c.sf(0x34);
    c.f[1] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[4], c.f[4], c.f[3], c.f[3], c.f[1], c.f[1]);
    c.f[5] = c.sf(0x40);
    c.f[2] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[7] = dot3(c, c.f[5], c.f[4], c.f[2], c.f[3], c.f[0], c.f[1]);
    c.f[6] = ee::neg(c.f[6]);
    c.f[6] = c.div(c.f[7], c.f[6]);
    c.f[9] = ee::neg(c.f[9]);
    c.qmtc2(c.f[6]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.vu.vf[31] = c.scr[4];
    c.qmtc2(c.f[9]); // 0x190288..0x19028C
    c.scr[3] = c.vu.vf[16];
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.f[2] = c.sf(0x30);
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.scr[4] = c.vu.vf[16];
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[0] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[6] = ee::mul(c.f[6], c.f[11]);
    c.vu.vf[16] = c.scr[3];
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[7] = c.div(c.f[6], c.f[0]);
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.f[6] = c.sqrt(c.f[7]); // 0x1902F0
        c.vu.vf[31] = c.scr[4];
        c.f[0] = ee::sub(c.f[10], c.f[6]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    c.qmtc2(c.f[8]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.scr[3] = c.vu.vf[16];
    c.vu.vf[16] = c.scr[1];
    c.vu.vf[31] = c.scr[3];
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    ok = 1;
L190344:
    t0 -= 1;
    wr32(c.ram, a2 + 0x5C, rd32(c.ram, a2 + 0x5C) | ok);
    if (s32(t0) > 0) {
        a2 += 0x60;
        goto L18FF34;
    }
    v1 = t2; // 0x19035C's delay slot
    goto L190370;
L190364:
    t2 = v1 - 1;
    t1 = v0 + 8;
    v1 = t2;
L190370:
    if (s32(v1) > 0) {
        v0 = t1;
        goto L18FF10;
    }
    a2 = t5; // 0x190378's delay slot: the entry loop's counters are already saved
}

// ---------------------------------------------------------------- kind 1 (0x190380)
// The limb list: the bone is pulled onto the segment from its position to its position plus the
// offset vector, but measured in the x/z plane against the camera-facing direction scr[1]. Three
// shapes: the position is inside the near/far planes (short, tall or wide case) or outside them,
// where it is first pushed along the difference until its w reaches the plane. The labels are the
// original's addresses; scr slots stand for the builder's stack slots, v1/a0 hold scr slot offsets
// where the original held stack addresses.
void kind1(Ctx& c, u32 a3, u32 a2, u32 t0in, u32& t3, u32& t5) {
    u32 t0 = t0in, v0 = 0, v1 = 0, t1 = 0, t2 = 0, a0 = 0, ok = 0, clip = 0;
    auto sq = [&](u32 off, const V& v) { c.scr[off >> 4] = v; };
    auto lq = [&](u32 off) -> V { return c.scr[off >> 4]; };
    v1 = rd32(c.ram, a3 + 0x04); // the sublist count
    if (s32(v1) <= 0) {
        t5 = a2 - 1;
        t3 = t0 + 4;
        return;
    }
    v0 = a3 + 0x08; // the sublist pointer array
    t5 = a2 - 1;
    t3 = t0 + 4;
L190398:
    t0 = rd32(c.ram, v0); // this sublist's bone count
    a2 = rd32(c.ram, v0 + 0x04); // the bone array (0x1903A0, the blez's delay slot)
    if (s32(t0) <= 0)
        goto L1909D0;
    t2 = v1 - 1;
    t1 = v0 + 8;
    a3 = 0x10; // the scratch the transformed offset lives in
L1903B0:
    if (c.quick && beside(c, a2, a2 + 0x30)) {
        ok = 0;
        goto L1909B0;
    }
    v0 = a2 + 0x30; // the bone's offset vector
    v1 = a3;
    c.f[9] = 0;
    c.vu.vf[17] = c.ldq(a2); // the bone position
    c.vu.vf[18] = c.ldq(v0); // and its offset vector
    xform(c.vu, 8, 17, 17); // the position through the object's second matrix
    xform(c.vu, 12, 18, 18); // and the offset through the third
    clipw(c.vu, c.vu.vf[17], c.vu.vf[0]);
    sq(0x00, c.vu.vf[17]);
    c.vu.vf[16] = lq(0x00);
    clipw(c.vu, c.vu.vf[18], c.vu.vf[0]);
    sq(v1, c.vu.vf[18]);
    c.vu.vf[31] = lq(v1);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16); // the difference of the two
    ok = 0; // 0x190418, the bnel's delay slot
    if (c.clipped())
        goto L1909B0;
    clip = c.vu.clip;
    if ((clip & 0xC) == 0) {
        v0 = clip & 4; // 0x190424, the beqz's delay slot
        goto L190530;
    }
    // 0x190424: the transformed position is outside the near/far planes. Push the bone along the
    // difference until its w reaches the plane, then treat it like the short case.
    c.f[0] = c.sf(0x04); // the transformed y, read either way
    c.f[5] = (clip & 4) == 0 ? ee::add(c.f[0], c.f[13]) : ee::sub(c.f[0], c.f[13]);
    v1 = 0x20; // t6
    sq(0x20, c.vu.vf[16]);
    c.f[4] = c.sf(0x24);
    c.f[5] = c.div(c.f[5], c.f[4]);
    c.vu.vf[16] = lq(0x00);
    c.vu.vf[31] = lq(0x20);
    c.vu.vf[17] = lq(0x20);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.qmtc2(c.f[5]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // scr[0] − f5·difference
    v0 = 0x30;
    sq(0x30, c.vu.vf[17]);
    c.f[4] = c.sf(0x34);
    sq(0x10, c.vu.vf[16]); // scr[1] = the pushed difference
    c.f[2] = c.sf(0x10);
    c.facc = ee::mul(c.f[2], c.f[2]);
    c.f[0] = c.sf(0x18);
    c.f[6] = ee::madd(c.facc, c.f[0], c.f[0]); // |vf16.xz|²
    c.f[7] = kOne;
    c.f[4] = ee::mul(c.f[4], c.f[4]); // 0x1904A0, the bc1f's delay slot: runs on both paths
    if (ee::compare(c.f[6], c.f[7]) > 0)
        goto L19080C; // the long case
    // 0x1904A4: the short case. Shrink scr[3] toward its y axis by sqrt(f11·y²/|xz|²).
    c.f[1] = c.sf(0x30);
    c.facc = ee::mul(c.f[1], c.f[1]);
    c.f[5] = c.sf(0x38);
    c.f[2] = ee::madd(c.facc, c.f[5], c.f[5]); // |scr[3].xz|²
    c.f[0] = c.sf(0x34);
    c.f[4] = ee::mul(c.f[4], c.f[11]);
    c.f[6] = ee::mul(c.f[0], c.f[9]); // 0, with the sign of scr[3].y
    c.f[3] = c.div(c.f[4], c.f[2]); // 0x1904C0, both paths
    c.stf(0x34, c.f[6]); // 0x1904D0, the bc1f's delay slot, always runs
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[4] = c.sqrt(c.f[3]); // 0x1904DC
        c.f[4] = ee::sub(c.f[7], c.f[4]);
        c.f[0] = ee::mul(c.f[5], c.f[4]);
        c.f[1] = ee::mul(c.f[1], c.f[4]);
        c.stf(0x38, c.f[0]);
        c.stf(0x30, c.f[1]); // 0x1904F4, the b's delay slot
    } else {
        c.stf(0x38, 0);
        c.stf(0x30, 0);
    }
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    sq(0x30, c.vu.vf[16]);
    c.vu.vf[16] = lq(0x10);
    c.vu.vf[31] = lq(0x30);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds f5
    xform(c.vu, 4, 16, 16);
    goto L1909A8;
L190530:
    // 0x190530: the position is inside both planes. The bone is pulled onto the segment
    // scr[2] = position − offset, measured against scr[1] = the transformed offset.
    c.f[0] = c.sf(0x10);
    c.facc = ee::mul(c.f[0], c.f[0]);
    c.f[1] = c.sf(0x18);
    c.f[6] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[1].xz|²
    v1 = 0x20;
    sq(0x20, c.vu.vf[16]);
    if (ee::compare(c.f[6], c.f[13]) >= 0)
        goto L1907FC; // the long case
    c.f[3] = c.sf(0x14); // 0x190554, the bc1f's delay slot
    c.f[3] = ee::mul(c.f[3], c.f[3]); // scr[1].y²
    c.vu.vf[17] = lq(0x20);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    if (ee::compare(c.f[6], c.f[3]) >= 0)
        goto L190660; // nearer the side than the ends
    // 0x190570: the wide case. scr[3] = scr[2]·vf21 is flattened toward its y axis, then the y
    // itself is set to a signed zero and the result is clamped past ±1 on the side it leans to.
    v1 = 0x30; // 0x190570, the bc1f's delay slot (the tall case sets it too)
    sq(0x30, c.vu.vf[17]);
    c.f[5] = c.sf(0x34);
    c.f[1] = c.sf(0x30);
    c.f[4] = ee::mul(c.f[5], c.f[5]);
    c.facc = ee::mul(c.f[1], c.f[1]);
    c.f[7] = c.sf(0x38);
    c.f[2] = ee::madd(c.facc, c.f[7], c.f[7]); // |scr[3].xz|²
    c.f[8] = c.f[2];
    c.f[4] = ee::mul(c.f[4], c.f[11]);
    c.f[2] = c.sf(0x14); // scr[1].y
    c.f[3] = ee::mul(c.f[2], c.f[5]);
    c.f[6] = c.div(c.f[4], c.f[8]); // 0x1905A0, both paths
    if (ee::compare(c.f[9], c.f[3]) < 0) {
        c.f[0] = ee::neg(c.f[9]);
        c.f[3] = ee::mul(c.f[5], c.f[0]);
        a0 = 0;
    } else {
        c.f[3] = ee::mul(c.f[5], c.f[9]);
        a0 = 1;
    }
    c.f[6] = c.sqrt(c.f[6]); // 0x1905C8
    c.f[0] = kOne;
    c.qmtc2v(30, c.f[0]); // vf30 = +1.0
    c.stf(0x34, c.f[3]); // scr[3].y = the signed zero
    if (ee::compare(c.f[4], c.f[8]) >= 0) {
        c.stf(0x38, 0); // 0x1905EC, the bc1fl's delay slot
        c.stf(0x30, 0); // 0x190608
    } else {
        c.f[4] = ee::sub(c.f[0], c.f[6]);
        c.f[0] = ee::mul(c.f[7], c.f[4]);
        c.f[1] = ee::mul(c.f[1], c.f[4]);
        c.stf(0x38, c.f[0]);
        c.stf(0x30, c.f[1]); // 0x190604, the b's delay slot
    }
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[31] = lq(0x10);
    c.f[4] = 0xBF800000u; // -1.0
    ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.qmtc2v(31, c.f[4]); // vf31 = -1.0
    if (ee::compare(c.f[2], c.f[12]) < 0)
        ar(c.vu, kMini, 0x4, c.vu.vf[16], bc(c.vu.vf[31], 0), false, 16); // y = min(y, -1)
    else
        ar(c.vu, kMax, 0x4, c.vu.vf[16], bc(c.vu.vf[30], 0), false, 16); // y = max(y, +1)
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    ok = a0; // 0x19065C, the b's delay slot
    goto L1909B0;
L190660:
    // 0x190660: the tall case. The bone is pulled along scr[3] = scr[1]·vf20 to the plane through
    // scr[4] = scr[2]·vf21 normal to it, then the result is pulled back onto the x/z unit circle.
    c.vu.vf[16] = lq(0x10);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    v1 = 0x30;
    sq(0x30, c.vu.vf[16]); // scr[3] = scr[1]·vf20
    c.f[1] = c.sf(0x30);
    c.facc = ee::mul(c.f[1], c.f[1]);
    c.f[2] = c.sf(0x38);
    c.f[4] = ee::madd(c.facc, c.f[2], c.f[2]); // |scr[3].xz|²
    c.stf(0x34, c.f[9]); // 0x190694, the bc1f's delay slot: runs either way
    if (ee::compare(c.f[4], c.f[9]) != 0) {
        // t = -dot(scr[4], scr[3]) / |scr[3].xz|², the point scr[4] + t·scr[3]
        c.f[0] = c.sf(0x40);
        c.facc = ee::mul(c.f[0], c.f[1]);
        c.f[1] = c.sf(0x48);
        c.f[3] = ee::madd(c.facc, c.f[1], c.f[2]);
        c.f[4] = ee::neg(c.f[4]);
        c.f[4] = c.div(c.f[3], c.f[4]);
    } else {
        sq(0x30, c.vu.vf[17]);
        c.stf(0x34, c.f[9]);
        c.vu.vf[16] = lq(0x40);
        c.vu.vf[31] = lq(0x30);
        ar(c.vu, kSub, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16); // zero
        c.f[3] = c.f[9]; // 0x1906B0, the b's delay slot
        goto L1906E8;
    }
    c.vu.vf[16] = lq(0x30);
    c.vu.vf[31] = lq(0x40);
    c.qmtc2(c.f[4]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    sq(0x30, c.vu.vf[16]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
L1906E8:
    c.f[0] = c.sf(0x30);
    c.facc = ee::mul(c.f[0], c.f[0]);
    c.f[1] = c.sf(0x38);
    c.f[4] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].xz|²
    sq(0x40, c.vu.vf[16]);
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[2] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |scr[4]|²
    c.f[4] = ee::mul(c.f[4], c.f[11]);
    c.f[1] = c.f[2];
    c.vu.vf[16] = lq(0x30);
    c.f[6] = c.div(c.f[4], c.f[1]); // 0x190720, both paths
    if (ee::compare(c.f[3], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[9]); // -0: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[9]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[6] = c.sqrt(c.f[6]); // 0x190754
    if (ee::compare(c.f[4], c.f[1]) < 0) {
        c.vu.vf[31] = lq(0x40);
        c.f[0] = ee::sub(c.f[13], c.f[6]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[31] = lq(0x10);
    ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    sq(0x00, c.vu.vf[16]);
    c.f[1] = c.sf(0x00);
    c.facc = ee::mul(c.f[1], c.f[1]);
    c.f[0] = c.sf(0x08);
    c.f[4] = ee::madd(c.facc, c.f[0], c.f[0]); // |scr[0].xz|²
    c.f[3] = 0;
    c.f[2] = kOne;
    c.f[6] = c.rsqrt(c.f[2], c.f[4]);
    if (ee::compare(c.f[4], c.f[3]) == 0) {
        ok = 0; // 0x1907B8, the bc1tl's delay slot
        goto L1909B0;
    }
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[0] = ee::mul(c.f[0], c.f[6]);
        c.f[1] = ee::mul(c.f[1], c.f[6]);
        c.stf(0x08, c.f[0]);
        c.stf(0x00, c.f[1]);
        c.vu.vf[16] = lq(0x00);
        ok = 1;
    }
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    goto L1909B0;
L1907FC:
    // 0x1907FC: the long case, first entry. The bone is pulled to the plane through scr[2]'s far
    // end normal to scr[1], and the roots of the sphere equation pick where on it it lands.
    c.f[5] = kOne;
    c.f[2] = c.sf(0x10);
    c.f[0] = c.sf(0x18);
L19080C:
    c.f[4] = c.sf(0x20);
    c.facc = ee::mul(c.f[2], c.f[4]);
    c.f[1] = c.sf(0x28);
    c.f[3] = ee::madd(c.facc, c.f[0], c.f[1]); // dot(scr[1].xz, scr[2].xz)
    c.f[0] = 0;
    c.f[7] = kOne;
    c.f[6] = ee::sub(c.f[6], c.f[7]); // 0x190834, the bc1t's delay slot, always runs
    if (ee::compare(c.f[0], c.f[3]) <= 0) {
        ok = 0; // 0x190894
        goto L1909B0; // the bone already leans away from scr[1]
    }
    c.facc = ee::mul(c.f[4], c.f[4]);
    c.f[4] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[2].xz|²
    c.facc = ee::mul(c.f[3], c.f[3]);
    c.f[6] = ee::msub(c.facc, c.f[4], c.f[6]); // dot² − |scr[2].xz|²·(|scr[1].xz|²−1)
    c.vu.vf[17] = lq(v1); // scr[2]
    c.f[2] = c.sqrt(c.f[6]); // 0x19084C
    ok = 0; // 0x19085C, the bc1tl's delay slot
    if (ee::compare(c.f[6], c.f[0]) <= 0)
        goto L1909B0; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[3] = ee::neg(c.f[3]);
    c.vu.vf[16] = lq(0x00);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    c.f[3] = ee::sub(c.f[3], c.f[2]);
    c.f[3] = c.div(c.f[3], c.f[4]);
    c.vu.vf[31] = lq(v1);
    c.f[6] = ee::sub(c.f[5], c.f[3]);
    if (ee::compare(c.f[6], c.f[0]) <= 0) {
        ok = 0; // 0x190894
        goto L1909B0; // the root is behind the bone
    }
    c.qmtc2(c.f[6]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // scr[0] − f6·scr[2]
    sq(0x10, c.vu.vf[16]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    v1 = 0x30;
    sq(0x30, c.vu.vf[16]);
    c.stf(0x34, c.f[0]); // scr[3].y = 0
    c.f[2] = c.sf(0x30);
    c.facc = ee::mul(c.f[2], c.f[2]);
    c.f[3] = c.sf(0x38);
    c.f[4] = ee::madd(c.facc, c.f[3], c.f[3]); // |scr[3].xz|²
    c.f[0] = c.sf(0x40);
    c.facc = ee::mul(c.f[0], c.f[2]);
    c.f[1] = c.sf(0x48);
    c.f[3] = ee::madd(c.facc, c.f[1], c.f[3]); // dot(scr[4].xz, scr[3].xz)
    c.f[4] = ee::neg(c.f[4]);
    c.f[4] = c.div(c.f[3], c.f[4]);
    c.vu.vf[16] = lq(0x30);
    c.f[9] = ee::neg(c.f[9]); // -0
    c.qmtc2(c.f[4]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.vu.vf[31] = lq(0x40);
    c.qmtc2(c.f[9]);
    sq(0x30, c.vu.vf[16]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.f[0] = c.sf(0x30);
    c.facc = ee::mul(c.f[0], c.f[0]);
    c.f[1] = c.sf(0x38);
    c.f[4] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].xz|²
    sq(0x40, c.vu.vf[16]);
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[2] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |scr[4]|²
    c.f[4] = ee::mul(c.f[4], c.f[11]);
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds -0
    c.f[3] = c.div(c.f[4], c.f[2]); // 0x190944, both paths
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[4] = c.sqrt(c.f[3]); // 0x19095C
        c.vu.vf[31] = lq(0x40);
        c.f[0] = ee::sub(c.f[7], c.f[4]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    c.qmtc2(c.f[6]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    sq(0x30, c.vu.vf[16]);
    c.vu.vf[16] = lq(0x10);
    c.vu.vf[31] = lq(0x30);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    xform(c.vu, 4, 16, 16);
L1909A8:
    c.stq(a2, c.vu.vf[16]); // the bone's new position
    ok = 1;
L1909B0:
    v0 = rd32(c.ram, a2 + 0x5C);
    t0 -= 1;
    v0 |= ok;
    wr32(c.ram, a2 + 0x5C, v0);
    if (s32(t0) > 0) {
        a2 += 0x60;
        goto L1903B0;
    }
    v1 = t2; // 0x1909CC's delay slot
    goto L1909DC;
L1909D0:
    t2 = v1 - 1;
    t1 = v0 + 8;
    v1 = t2;
L1909DC:
    if (s32(v1) > 0) {
        v0 = t1;
        goto L190398;
    }
    a2 = t5; // 0x1909E8's delay slot: the entry loop's counters are already saved
}

// ---------------------------------------------------------------- kind 2 (0x1909EC)
// The axis list: like kind 1's wide case but for the dominant axis of the transformed offset.
// Unclipped bones get scr[3] = scr[2]·vf21 flattened toward that axis and pushed past ±1 on the
// side it leans to. A bone whose position or offset is clipped instead gets scr[0] pushed along
// scr[2] to the clipped plane first, and the flattening follows the plane that was hit. The flag
// word records a0 (the sign of the axis product) or 1 for the pushed bones.
void kind2(Ctx& c, u32 a3, u32 a2, u32 t0in, u32& t3, u32& t5) {
    u32 t1 = 0, v0 = 0, v1 = 0, t2 = 0, t7 = 0, a0 = 0, t0 = 0, ok = 0;
    auto sq = [&](u32 off, const V& v) { c.scr[off >> 4] = v; };
    auto lq = [&](u32 off) -> V { return c.scr[off >> 4]; };
    // The flatten of scr[3] toward axis (lane, off, off2, off3): the axis component becomes a
    // signed zero, the other two shrink by 1 − sqrt(f11·axis²/|other two|²). f4 = f11·axis²,
    // f3 = the other two's squares, f5 = f4/f3, f6 = axis·±0, f13 = 1.0.
    auto flatten = [&](u32 lane, int off, int off2, int off3) {
        c.f[5] = c.sqrt(c.f[5]);
        c.f[0] = kOne;
        c.stf(off, c.f[6]);
        c.qmtc2v(30, c.f[0]); // vf30 = +1.0
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = ee::sub(c.f[0], c.f[5]);
            c.f[0] = ee::mul(c.f[7], c.f[4]);
            c.f[1] = ee::mul(c.f[1], c.f[4]);
            c.stf(off2, c.f[0]);
            c.stf(off3, c.f[1]);
        } else {
            c.stf(off2, 0);
            c.stf(off3, 0);
        }
        c.vu.vf[16] = lq(0x30);
        ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
        c.vu.vf[31] = lq(0x10);
        c.f[4] = 0xBF800000u; // -1.0
        ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
        c.qmtc2v(31, c.f[4]); // vf31 = -1.0
        if (ee::compare(c.f[8], c.f[12]) < 0)
            ar(c.vu, kMini, lane, c.vu.vf[16], bc(c.vu.vf[31], 0), false, 16);
        else
            ar(c.vu, kMax, lane, c.vu.vf[16], bc(c.vu.vf[30], 0), false, 16);
    };
    v1 = rd32(c.ram, a3 + 0x04); // the sublist count
    if (s32(v1) <= 0) {
        t5 = a2 - 1;
        t3 = t0in + 4;
        return;
    }
    v0 = a3 + 0x08;
    t5 = a2 - 1;
    t3 = t0in + 4;
L190A00:
    t1 = rd32(c.ram, v0); // this sublist's bone count
    a2 = rd32(c.ram, v0 + 0x04); // the bone array
    if (s32(t1) <= 0)
        goto L1910DC;
    t7 = v1 - 1;
    t2 = v0 + 8;
    a3 = 0x10;
L190A18:
    if (c.quick && beside(c, a2, a2 + 0x30)) {
        ok = 0;
        goto L1910BC;
    }
    v0 = a2 + 0x30;
    v1 = a3;
    c.vu.vf[17] = c.ldq(a2); // the bone position
    c.vu.vf[18] = c.ldq(v0); // and its offset vector
    xform(c.vu, 8, 17, 17);
    xform(c.vu, 12, 18, 18);
    clipw(c.vu, c.vu.vf[17], c.vu.vf[0]);
    sq(0x00, c.vu.vf[17]);
    c.vu.vf[16] = lq(0x00);
    clipw(c.vu, c.vu.vf[18], c.vu.vf[0]);
    sq(v1, c.vu.vf[18]);
    c.vu.vf[31] = lq(v1);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16); // the difference of the two
    a0 = c.vu.clip;
    ok = 0; // 0x190A7C, the bnel's delay slot
    if (((a0 >> 6) & a0) & 0x3F)
        goto L1910BC;
    v1 = 0x20; // 0x190A88, the bnez's delay slot
    if (a0 & 0x3F)
        goto L190D6C; // the position or the offset is clipped
    // The unclipped path: the dominant axis of scr[1] decides which axis scr[3] flattens to.
    sq(0x20, c.vu.vf[16]);
    c.vu.vf[17] = lq(0x20);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[0] = c.sf(0x10);
    c.f[4] = ee::abs(c.f[0]); // |scr[1].x|
    c.f[1] = c.sf(0x14);
    c.f[3] = ee::abs(c.f[1]);
    c.f[1] = c.f[3]; // |scr[1].y|
    c.f[0] = c.sf(0x18);
    c.f[2] = ee::abs(c.f[0]);
    c.f[0] = c.f[2]; // |scr[1].z|
    v1 = 0x30;
    sq(0x30, c.vu.vf[17]);
    if (ee::compare(c.f[1], c.f[4]) <= 0 && ee::compare(c.f[2], c.f[4]) <= 0) {
        // 0x190AD8: x is dominant. f8 = scr[1].x decides the side the result is pushed to.
        c.f[6] = c.sf(0x30);
        c.f[1] = c.sf(0x34);
        c.f[4] = ee::mul(c.f[6], c.f[6]);
        c.facc = ee::mul(c.f[1], c.f[1]);
        c.f[7] = c.sf(0x38);
        c.f[3] = ee::madd(c.facc, c.f[7], c.f[7]); // |scr[3].yz|²
        c.f[2] = c.sf(0x10);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        c.f[8] = c.f[2];
        c.f[2] = ee::mul(c.f[8], c.f[6]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        if (ee::compare(c.f[12], c.f[2]) < 0) {
            c.f[0] = ee::neg(c.f[14]);
            c.f[6] = ee::mul(c.f[6], c.f[0]);
            a0 = 0;
        } else {
            c.f[6] = ee::mul(c.f[6], c.f[14]);
            a0 = 1;
        }
        flatten(0x8, 0x30, 0x38, 0x34); // scr[3].x = ±0, then the x clamp
    } else if (ee::compare(c.f[0], c.f[1]) <= 0) {
        // 0x190BB4: z is dominant. f8 = scr[1].y.
        c.f[6] = c.sf(0x34);
        c.f[1] = c.sf(0x30);
        c.f[4] = ee::mul(c.f[6], c.f[6]);
        c.facc = ee::mul(c.f[1], c.f[1]);
        c.f[7] = c.sf(0x38);
        c.f[3] = ee::madd(c.facc, c.f[7], c.f[7]); // |scr[3].xz|²
        c.f[2] = c.sf(0x14);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        c.f[8] = c.f[2];
        c.f[2] = ee::mul(c.f[8], c.f[6]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        if (ee::compare(c.f[12], c.f[2]) < 0) {
            c.f[0] = ee::neg(c.f[14]);
            c.f[6] = ee::mul(c.f[6], c.f[0]);
            a0 = 0;
        } else {
            c.f[6] = ee::mul(c.f[6], c.f[14]);
            a0 = 1;
        }
        flatten(0x4, 0x34, 0x38, 0x30); // scr[3].y = ±0, then the y clamp
    } else {
        // 0x190C84: y is dominant. f8 = scr[1].z.
        c.f[6] = c.sf(0x38);
        c.f[1] = c.sf(0x30);
        c.f[4] = ee::mul(c.f[6], c.f[6]);
        c.facc = ee::mul(c.f[1], c.f[1]);
        c.f[7] = c.sf(0x34);
        c.f[3] = ee::madd(c.facc, c.f[7], c.f[7]); // |scr[3].xy|²
        c.f[0] = c.sf(0x18);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        c.f[8] = c.f[0];
        c.f[2] = ee::mul(c.f[8], c.f[6]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        if (ee::compare(c.f[12], c.f[2]) < 0) {
            c.f[0] = ee::neg(c.f[14]);
            c.f[6] = ee::mul(c.f[6], c.f[0]);
            a0 = 0;
        } else {
            c.f[6] = ee::mul(c.f[6], c.f[14]);
            a0 = 1;
        }
        flatten(0x2, 0x38, 0x34, 0x30); // scr[3].z = ±0, then the z clamp
    }
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    ok = a0; // 0x190D68, the b's delay slot
    goto L1910BC;
L190D6C:
    // 0x190D6C: the bone is clipped. scr[0] is pushed along scr[2] to the plane that was hit,
    // and scr[3] flattens toward that plane's axis. vf1 keeps the push parameter for the blend.
    t0 = v1; // 0x20
    sq(0x20, c.vu.vf[16]);
    c.vu.vf[17] = lq(t0);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    v1 = 0x30;
    c.f[6] = kOne;
    sq(0x30, c.vu.vf[17]);
    if (a0 & 0x03) {
        // the x planes: push scr[0].x to ∓1 along scr[2].x
        if (a0 & 0x1) {
            c.f[2] = c.sf(0x00);
            c.f[0] = c.sf(0x20);
            c.f[2] = ee::sub(c.f[2], c.f[6]);
            c.f[2] = c.div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x00);
            c.f[0] = c.sf(0x20);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = c.div(c.f[3], c.f[0]);
        }
        c.vu.vf[16] = lq(0x00);
        c.vu.vf[31] = lq(t0);
        c.f[0] = c.sf(0x34);
        c.facc = ee::mul(c.f[0], c.f[0]);
        c.f[1] = c.sf(0x38);
        c.f[3] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].yz|²
        c.qmtc2(c.f[2]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.f[4] = c.sf(0x30);
        c.f[4] = ee::mul(c.f[4], c.f[4]);
        clipw(c.vu, c.vu.vf[16], c.vu.vf[0]);
        sq(0x10, c.vu.vf[16]);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        if ((c.vu.clip & 0x3C) != 0)
            goto L190E9C; // another plane was crossed: the next axis takes over
        c.f[0] = c.sf(0x30);
        c.f[6] = ee::mul(c.f[0], c.f[14]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        c.stf(0x30, c.f[6]); // 0x190E30, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = c.sqrt(c.f[5]); // 0x190E3C
            c.f[4] = ee::sub(c.f[13], c.f[4]);
            c.f[1] = c.sf(0x34);
            c.f[0] = c.sf(0x38);
            c.f[1] = ee::mul(c.f[1], c.f[4]);
            c.f[0] = ee::mul(c.f[0], c.f[4]);
            c.stf(0x34, c.f[1]);
            c.stf(0x38, c.f[0]); // 0x190E5C, the b's delay slot
        } else {
            c.stf(0x38, 0);
            c.stf(0x34, 0);
        }
        goto L190E68;
    }
L190E9C:
    if ((a0 & 0x0C) == 0)
        goto L190FA4;
    {
        // the y planes: push scr[0].y to ∓1 along scr[2].y
        if (a0 & 0x4) {
            c.f[2] = c.sf(0x04);
            c.f[0] = c.sf(0x24);
            c.f[2] = ee::sub(c.f[2], c.f[6]);
            c.f[2] = c.div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x04);
            c.f[0] = c.sf(0x24);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = c.div(c.f[3], c.f[0]);
        }
        c.vu.vf[16] = lq(0x00);
        c.vu.vf[31] = lq(t0);
        c.f[0] = c.sf(0x30);
        c.facc = ee::mul(c.f[0], c.f[0]);
        c.f[1] = c.sf(0x38);
        c.f[3] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].xz|²
        c.qmtc2(c.f[2]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.f[4] = c.sf(0x34);
        c.f[4] = ee::mul(c.f[4], c.f[4]);
        clipw(c.vu, c.vu.vf[16], c.vu.vf[0]);
        sq(0x10, c.vu.vf[16]);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        if ((c.vu.clip & 0x33) != 0)
            goto L190FA8; // another plane was crossed
        c.f[0] = c.sf(0x34);
        c.f[6] = ee::mul(c.f[0], c.f[14]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        c.stf(0x34, c.f[6]); // 0x190F3C, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = c.sqrt(c.f[5]); // 0x190F48
            c.f[4] = ee::sub(c.f[13], c.f[4]);
            c.f[1] = c.sf(0x30);
            c.f[0] = c.sf(0x38);
            c.f[1] = ee::mul(c.f[1], c.f[4]);
            c.f[0] = ee::mul(c.f[0], c.f[4]);
            c.stf(0x30, c.f[1]);
            c.stf(0x38, c.f[0]); // 0x190F68, the b's delay slot
        } else {
            c.stf(0x38, 0);
            c.stf(0x30, 0);
        }
        goto L190E68;
    }
L190FA4:
L190FA8:
    if ((a0 & 0x30) == 0) {
        ok = 0; // 0x1910B8
        goto L1910BC;
    }
    {
        // the z planes: push scr[0].z to ∓1 along scr[2].z
        if (a0 & 0x10) {
            c.f[2] = c.sf(0x08);
            c.f[0] = c.sf(0x28);
            c.f[2] = ee::sub(c.f[2], c.f[6]);
            c.f[2] = c.div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x08);
            c.f[0] = c.sf(0x28);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = c.div(c.f[3], c.f[0]);
        }
        c.vu.vf[16] = lq(0x00);
        c.vu.vf[31] = lq(t0);
        c.f[0] = c.sf(0x30);
        c.facc = ee::mul(c.f[0], c.f[0]);
        c.f[1] = c.sf(0x34);
        c.f[1] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].xy|², into f1
        c.qmtc2(c.f[2]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.f[4] = c.sf(0x38);
        c.f[4] = ee::mul(c.f[4], c.f[4]);
        clipw(c.vu, c.vu.vf[16], c.vu.vf[0]);
        sq(0x10, c.vu.vf[16]);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        if ((c.vu.clip & 0xF) != 0) {
            ok = 0; // 0x19102C, the bnel's delay slot
            goto L1910BC;
        }
        c.f[0] = c.sf(0x38);
        c.f[6] = ee::mul(c.f[0], c.f[14]);
        c.f[5] = c.div(c.f[4], c.f[1]);
        c.stf(0x38, c.f[6]); // 0x191048, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[1]) < 0) {
            c.f[4] = c.sqrt(c.f[5]); // 0x191054
            c.f[4] = ee::sub(c.f[13], c.f[4]);
            c.f[1] = c.sf(0x30);
            c.f[0] = c.sf(0x34);
            c.f[1] = ee::mul(c.f[1], c.f[4]);
            c.f[0] = ee::mul(c.f[0], c.f[4]);
            c.stf(0x30, c.f[1]);
            c.stf(0x34, c.f[0]); // 0x191074, the b's delay slot
        } else {
            c.stf(0x34, 0);
            c.stf(0x30, 0);
        }
    }
L190E68:
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    sq(0x30, c.vu.vf[16]);
    c.vu.vf[16] = lq(0x10);
    c.vu.vf[31] = lq(0x30);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds the push parameter
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    ok = 1; // 0x1910B4
L1910BC:
    v0 = rd32(c.ram, a2 + 0x5C);
    t1 -= 1;
    v0 |= ok;
    wr32(c.ram, a2 + 0x5C, v0);
    if (s32(t1) > 0) {
        a2 += 0x60;
        goto L190A18;
    }
    v1 = t7; // 0x1910D8's delay slot
    goto L1910E8;
L1910DC:
    t7 = v1 - 1;
    t2 = v0 + 8;
    v1 = t7;
L1910E8:
    if (s32(v1) > 0) {
        v0 = t2;
        goto L190A00;
    }
    a2 = t5; // 0x1910F4's delay slot
}
// ---------------------------------------------------------------- kind 3 (0x1910F8)
// The ground list: like kind 0's pull onto the segment, but only for bones whose position has
// w ≥ 0 or whose offset points up (scr[1].y ≥ 0), and |scr[1]| ≥ 1 takes the long case: the bone
// is pushed to the plane through scr[2]'s far end normal to scr[1] and the roots of the sphere
// pick the landing point. The labels are the original's addresses.
void kind3(Ctx& c, u32 a3, u32 a2, u32 t0in, u32& t3, u32& t5) {
    u32 t0 = t0in, v0 = 0, v1 = 0, t1 = 0, t2 = 0, a0 = 0, ok = 0;
    auto sq = [&](u32 off, const V& v) { c.scr[off >> 4] = v; };
    auto lq = [&](u32 off) -> V { return c.scr[off >> 4]; };
    v1 = rd32(c.ram, a3 + 0x04); // the sublist count
    if (s32(v1) <= 0) {
        t5 = a2 - 1;
        t3 = t0 + 4;
        return;
    }
    v0 = a3 + 0x08;
    t5 = a2 - 1;
    t3 = t0 + 4;
L191110:
    t0 = rd32(c.ram, v0); // this sublist's bone count
    a2 = rd32(c.ram, v0 + 0x04); // the bone array (0x191118, the blez's delay slot)
    if (s32(t0) <= 0)
        goto L1915BC;
    t2 = v1 - 1;
    t1 = v0 + 8;
    a3 = 0x10;
L191128:
    if (c.quick && beside(c, a2, a2 + 0x30, true)) {
        ok = 0;
        goto L19159C;
    }
    v0 = a2 + 0x30;
    v1 = a3;
    c.f[9] = 0;
    c.vu.vf[17] = c.ldq(a2); // the bone position
    c.vu.vf[18] = c.ldq(v0); // and its offset vector
    xform(c.vu, 8, 17, 17);
    xform(c.vu, 12, 18, 18);
    clipw(c.vu, c.vu.vf[17], c.vu.vf[0]);
    sq(0x00, c.vu.vf[17]);
    c.vu.vf[16] = lq(0x00);
    clipw(c.vu, c.vu.vf[18], c.vu.vf[0]);
    sq(v1, c.vu.vf[18]);
    c.vu.vf[31] = lq(v1);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16); // the difference of the two
    ok = 0; // 0x191190, the bnel's delay slot
    if (c.clipped())
        goto L19159C;
    c.f[2] = c.sf(0x14); // 0x1911A4, the bc1f's delay slot
    if (ee::compare(c.sf(0x04), c.f[9]) < 0 && ee::compare(c.f[2], c.f[9]) < 0) {
        ok = 0; // 0x1911BC
        goto L19159C; // behind the camera with the offset pointing up
    }
    c.f[1] = c.sf(0x10); // 0x1911B4/0x1911C0, both paths load it
    c.f[0] = c.sf(0x18);
    c.f[8] = dot3(c, c.f[1], c.f[1], c.f[2], c.f[2], c.f[0], c.f[0]); // |scr[1]|²
    v1 = 0x20;
    c.f[6] = c.f[8];
    v0 = v1;
    sq(0x20, c.vu.vf[16]);
    if (ee::compare(c.f[6], c.f[13]) >= 0)
        goto L1913C4; // the long case
    c.f[3] = 0; // 0x1911F4
    if (ee::compare(c.f[3], c.f[2]) > 0)
        goto L1913C8; // the long case, second entry
    // 0x191208: the short case, the same pull onto the segment as kind 0.
    c.vu.vf[16] = lq(0x10);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[17] = lq(0x20);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    v1 = 0x30;
    sq(0x30, c.vu.vf[16]);
    c.f[2] = c.sf(0x30);
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]);
    c.f[5] = c.sf(0x40); // 0x19124C, the bc1f's delay slot
    if (ee::compare(c.f[6], c.f[3]) != 0) {
        // t = -dot(d, p) / |p|², the point d + t·p
        c.f[4] = c.sf(0x44);
        c.f[3] = c.sf(0x48);
        c.f[2] = c.sf(0x30);
        c.f[1] = c.sf(0x34);
        c.f[0] = c.sf(0x38);
        c.f[7] = dot3(c, c.f[5], c.f[2], c.f[4], c.f[1], c.f[3], c.f[0]);
        c.f[6] = ee::neg(c.f[6]);
        c.f[6] = c.div(c.f[7], c.f[6]);
        c.qmtc2(c.f[6]);
        ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
        sq(0x30, c.vu.vf[16]);
        c.vu.vf[31] = lq(0x40);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    } else {
        // 0x191250: a zero segment, the closest point is the origin.
        c.vu.vf[31] = lq(0x30);
        sq(0x30, c.vu.vf[17]);
        c.f[7] = c.f[3]; // 0x191258: the zero the short case set at 0x1911F4
        ar(c.vu, kSub, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    }
    c.f[2] = c.sf(0x30); // 0x191264, the b's delay slot
L1912AC:
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    sq(0x40, c.vu.vf[16]);
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[0] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[6] = ee::mul(c.f[6], c.f[11]); // 100 · |d|²
    c.f[2] = c.f[0];
    c.vu.vf[16] = lq(0x30);
    c.f[1] = c.div(c.f[6], c.f[2]);
    if (ee::compare(c.f[7], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[9]); // -0: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[9]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[1] = c.sqrt(c.f[1]); // 0x19131C
    if (ee::compare(c.f[6], c.f[2]) < 0) {
        c.vu.vf[31] = lq(0x40);
        c.f[0] = ee::sub(c.f[13], c.f[1]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[31] = lq(0x10);
    ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    sq(0x00, c.vu.vf[16]);
    c.f[2] = c.sf(0x00);
    c.f[1] = c.sf(0x04);
    c.f[0] = c.sf(0x08);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[7] = 0;
    c.f[0] = kOne;
    c.f[8] = c.rsqrt(c.f[0], c.f[6]);
    if (ee::compare(c.f[6], c.f[7]) == 0) {
        ok = 0; // 0x191388, the bc1tl's delay slot
        goto L19159C;
    }
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.qmtc2(c.f[8]);
        ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
        ok = 1;
    }
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    v0 = rd32(c.ram, a2 + 0x5C); // 0x1913C0, the b's delay slot loads the flag word
    goto L1915A0; // 0x1913BC, whose delay slot loaded the flag word
L1913C4:
    // 0x1913C4: the long case. The bone is pushed to the plane through scr[2]'s far end normal to
    // scr[1], and the roots of the sphere equation pick where on it it lands.
    c.f[1] = c.sf(0x10);
L1913C8:
    c.f[0] = c.sf(0x18);
    c.f[5] = c.sf(0x20);
    c.f[4] = c.sf(0x24);
    c.f[3] = c.sf(0x28);
    c.f[7] = dot3(c, c.f[1], c.f[5], c.f[2], c.f[4], c.f[0], c.f[3]); // dot(scr[1], scr[2])
    c.f[1] = 0;
    c.f[10] = kOne;
    c.f[8] = ee::sub(c.f[6], c.f[10]); // 0x1913FC, the bc1t's delay slot, always runs
    if (ee::compare(c.f[1], c.f[7]) <= 0) {
        ok = 0; // 0x1911BC
        goto L19159C; // the bone already leans away from scr[1]
    }
    c.f[6] = dot3(c, c.f[5], c.f[5], c.f[4], c.f[4], c.f[3], c.f[3]); // |scr[2]|²
    c.facc = ee::mul(c.f[7], c.f[7]);
    c.f[8] = ee::msub(c.facc, c.f[6], c.f[8]); // dot² − |scr[2]|²·|scr[1]|²
    c.vu.vf[17] = lq(v0); // scr[2]
    c.f[0] = c.sqrt(c.f[8]); // 0x191418
    ok = 0; // 0x191428, the bc1tl's delay slot
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L19159C; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[7] = ee::neg(c.f[7]);
    c.vu.vf[16] = lq(0x00);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    c.f[7] = ee::sub(c.f[7], c.f[0]);
    c.f[7] = c.div(c.f[7], c.f[6]);
    c.vu.vf[31] = lq(v1); // scr[2]
    c.f[8] = ee::sub(c.f[10], c.f[7]);
    ok = 0; // 0x19145C, the bc1t's delay slot, always runs
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L19159C; // the root is behind the bone
    c.qmtc2(c.f[8]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // scr[0] − f8·scr[2]
    sq(0x10, c.vu.vf[16]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    if (ee::compare(c.sf(0x14), c.f[1]) < 0) {
        ok = 0; // 0x19145C already zeroed v1, so the taken path ORs 0
        v0 = rd32(c.ram, a2 + 0x5C); // 0x191488, the bc1tl's delay slot
        goto L1915A0; // 0x191484, whose delay slot loaded the flag word
    }
    v1 = 0x30;
    sq(0x30, c.vu.vf[16]);
    c.f[4] = c.sf(0x30);
    c.f[3] = c.sf(0x34);
    c.f[1] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[4], c.f[4], c.f[3], c.f[3], c.f[1], c.f[1]); // |scr[3]|²
    c.f[5] = c.sf(0x40);
    c.f[2] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[7] = dot3(c, c.f[5], c.f[4], c.f[2], c.f[3], c.f[0], c.f[1]); // dot(scr[4], scr[3])
    c.f[6] = ee::neg(c.f[6]);
    c.f[6] = c.div(c.f[7], c.f[6]);
    c.f[9] = ee::neg(c.f[9]); // -0
    c.qmtc2(c.f[6]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.vu.vf[31] = lq(0x40);
    c.qmtc2(c.f[9]);
    sq(0x30, c.vu.vf[16]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.f[2] = c.sf(0x30);
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |scr[3]|²
    sq(0x40, c.vu.vf[16]);
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[0] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |scr[4]|²
    c.f[6] = ee::mul(c.f[6], c.f[11]);
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds -0
    c.f[7] = c.div(c.f[6], c.f[0]); // 0x191530, both paths
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.f[6] = c.sqrt(c.f[7]); // 0x191548
        c.vu.vf[31] = lq(0x40);
        c.f[0] = ee::sub(c.f[10], c.f[6]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    c.qmtc2(c.f[8]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    sq(0x30, c.vu.vf[16]);
    c.vu.vf[16] = lq(0x10);
    c.vu.vf[31] = lq(0x30);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    ok = 1;
L19159C:
    v0 = rd32(c.ram, a2 + 0x5C);
L1915A0:
    t0 -= 1;
    v0 |= ok;
    wr32(c.ram, a2 + 0x5C, v0);
    if (s32(t0) > 0) {
        a2 += 0x60;
        goto L191128;
    }
    v1 = t2; // 0x1915B8's delay slot
    goto L1915C8;
L1915BC:
    t2 = v1 - 1;
    t1 = v0 + 8;
    v1 = t2;
L1915C8:
    if (s32(v1) > 0) {
        v0 = t1;
        goto L191110;
    }
    a2 = t5; // 0x1915D4's delay slot
}


// The tail is below.
void tail(Ctx& c, u32 t4);

// The clone handlers (§6) run after the stage-4 loops, below.
void clone0(Ctx& c, u32 a2, u32 a1, u32 a3, u32& t3, u32& t5);
void clone1(Ctx& c, u32 a2, u32 a1, u32 a3, u32& t3, u32& t5);
void clone2(Ctx& c, u32 a2, u32 a1, u32 a3, u32& t3, u32& t5);
void clone3(Ctx& c, u32 a2, u32 a1, u32 a3, u32& t3, u32& t5);

// ---------------------------------------------------------------- stage 4 (0x1915EC)
// The camera stage. Every list bone gets the camera-relative push into +0x40, the pair list blends
// that push between the two bones it joins, the frame matrix and its rigid inverse are applied, and
// then the big list runs again with the clone handlers. The labels are the original's addresses.
// Plain sums for its own loops: nothing they leave in the registers is read later (the handlers set their own), only the numbers count.
using vec::V4;
T4R_EE_INLINE V4 quad(const Ctx& c, u32 a) { return vec::load(ByteSpan(c.ram), a & ~15u); }
T4R_EE_INLINE void put(Ctx& c, u32 a, const V4& x) { vec::store(c.ram, a & ~15u, x); }
T4R_EE_INLINE u32 plus_zero(u32 a) { return a & 0x7F800000u ? a : 0; } // a + 0
T4R_EE_INLINE V4 along(const V4& at, const V4& x, u32 k) {             // at + x k, w kept
    return {{vec::fmadd(plus_zero(at.v[0]), x.v[0], k), vec::fmadd(plus_zero(at.v[1]), x.v[1], k), vec::fmadd(plus_zero(at.v[2]), x.v[2], k), at.v[3]}};
}
T4R_EE_INLINE V4 against(const V4& at, const V4& x, u32 k) { // at - x k, w kept
    return {{vec::fmsub(plus_zero(at.v[0]), x.v[0], k), vec::fmsub(plus_zero(at.v[1]), x.v[1], k), vec::fmsub(plus_zero(at.v[2]), x.v[2], k), at.v[3]}};
}
// Whether sqrt(len2) is certainly not over rest, told without the root: it is at most one step above the true one.
T4R_EE_INLINE bool surely_within(u32 len2, u32 rest) {
    const float r = ee::fast::host(rest), most = r * r;
    return r > 0 && most > 1e-30f && most < 1e30f && ee::fast::host(len2) < most * (1 - 0x1p-18f);
}
// Two bones pushed apart by p along d; one that is held (+0x5C) leaves all of it to the other.
void push_apart(Ctx& c, u32 a, u32 b, u32 field, const V4& d, u32 p) {
    const bool held_a = rd32(c.ram, a + 0x5C) != 0, held_b = rd32(c.ram, b + 0x5C) != 0;
    if (held_a != held_b)
        p = vec::fadd(p, p);
    if (held_a == held_b || held_b)
        put(c, a + field, along(quad(c, a + field), d, p));
    if (held_a == held_b || held_a)
        put(c, b + field, against(quad(c, b + field), d, p));
}

// 0x191A38: a point below the floor (the frame's y) goes back onto it; `from` is where it was.
V4 off_the_floor(const Ctx& c, const V4& from, const V4& to, u32 grip, u32 bounce) {
    const V4 d = vec::sub4(to, from);
    const u32 dx = d.v[0], dy = d.v[1], dz = d.v[2];
    const u32 side = vec::fmadd(vec::fmul(dx, dx), dz, dz), hold = vec::fmul(vec::fmul(dy, dy), grip);
    V4 next{{0, vec::fmul(dy, bounce), 0, 0}};
    if (vec::lt(hold, side)) {
        const u32 slip = vec::fsub(kOne, c.sqrt(c.div(hold, side)));
        next.v[2] = vec::fmul(dz, slip);
        next.v[0] = vec::fmul(dx, slip);
    }
    if (vec::le(from.v[1], 0)) { // 0x191B34: it was not above the floor before either: up, and not below the floor
        if (vec::lt(next.v[1], 0))
            next.v[1] = ee::neg(next.v[1]);
        V4 at = vec::add3(from, next);
        if (at.v[1] >> 31)
            at.v[1] = 0;
        return at;
    }
    return along(to, vec::sub3(next, d), c.div(to.v[1], dy)); // 0x191B78: back to where it met the floor, and on by `next`
}

// The same as stage4's own loops, one after another, in ordinary floats. Each bone: +0x00 its place, +0x10 its normal, +0x20 its speed, +0x30 where it was,
// +0x40 where it is to go, +0x50 the one it hangs on, +0x54 how far at most, +0x58 how much of the pairs' push it takes, +0x5C whether a shape holds it.
struct Quick {
    u8* const all;
    const u32 set, bones, pairs;
    const s32 count, pair_count;
    Quick(Ctx& c, u32 t4)
        : all(c.ram.data()), set(word(t4 + 0x04)), bones(word(t4 + 0x24)), pairs(word(t4 + 0x2C)), count(s32(word(t4 + 0x1C))), pair_count(s32(word(t4 + 0x28))) {}
    u32 word(u32 a) const {
        u32 v;
        std::memcpy(&v, all + a, 4);
        return v;
    }
    float number(u32 a) const {
        float v;
        std::memcpy(&v, all + a, 4);
        return v;
    }
    Real4 four(u32 a) const { return load4(all + (a & ~15u)); }
    void put(u32 a, Real4 v) const { v.to(all + (a & ~15u)); }
    template <class F> void each(F&& f) const {
        u32 b = bones;
        for (s32 n = count; n > 0; n--, b += 0x60)
            f(b);
    }
    static float part(float a, float b) { return (Real{a} / Real{b}).v; }

    void push(u32 a, u32 b, u32 field, Real4 d, float p) const {
        const bool held_a = word(a + 0x5C) != 0, held_b = word(b + 0x5C) != 0;
        if (held_a != held_b)
            p += p;
        const Real4 by = d * p;
        if (held_a == held_b || held_b) {
            const Real4 at = four(a + field);
            put(a + field, with_w(at + by, at));
        }
        if (held_a == held_b || held_a) {
            const Real4 at = four(b + field);
            put(b + field, with_w(at - by, at));
        }
    }
    // Up to the floor: 0x1915EC to 0x1919CC.
    void go(const Ctx& c, u32 t4) const {
        const float pull = number(set + 0x14);
        const Real4 none{};
        each([&](u32 b) {
            const Real4 at = four(b);
            put(b + 0x30, at);
            put(b + 0x40, none);
            const Real4 d = four(word(b + 0x50)) - at;
            const float len2 = dot(d, d), rest = number(b + 0x54);
            if (rest > 0 && len2 <= rest * rest)
                return;
            const float len = std::sqrt(len2);
            if (rest < len)
                put(b, with_w(at + d * (part(len - rest, len) * pull), at));
        });
        const float stiff = number(set + 0x08), level = number(set + 0x0C), slack = number(0x3557F4);
        u32 pair = pairs;
        for (s32 n = pair_count; n > 0; n--, pair += 0x10) {
            const u32 a = word(pair), b = word(pair + 0x04);
            const Real4 d = four(b) - four(a);
            const float len2 = dot(d, d);
            if (!(len2 > 0))
                continue;
            const Real4 na = four(a + 0x10), nb = four(b + 0x10), ga = four(a + 0x40), gb = four(b + 0x40);
            const float over = part(1, len2), k = (dot(nb, d) + dot(na, d)) * level * over;
            put(a + 0x40, with_w(ga + na * k, ga));
            put(b + 0x40, with_w(gb - nb * k, gb));
            float r = number(pair + 0x08) * std::sqrt(over);
            if (r > 1) {
                r = slack - r;
                if (r >= 0)
                    continue;
            } else {
                r = 1 - r;
            }
            push(a, b, 0x40, d, r * (stiff * 0.5f));
        }
        const Real4 wind = load4(reinterpret_cast<const u8*>(c.given.wind.v)) * number(set + 0x38);
        const float share = 2 * number(set + 0x04), weight = number(set + 0x00), kept = number(set + 0x10);
        float down[4] = {0, weight, 0, 0};
        const Real4 fall = Real4::at(down);
        each([&](u32 b) {
            const Real4 n = four(b + 0x10);
            const float n2 = dot(n, n);
            const Real4 blown = n2 != 0 ? with_w(n * part(dot(wind, n), n2), n) : with_w(wind, load4(reinterpret_cast<const u8*>(c.given.wind.v)));
            const Real4 go = with_w(blown + four(b + 0x20) * kept + four(b + 0x40) * share + fall, blown);
            put(b + 0x20, go);
            put(b + 0x40, four(b) + go);
        });
    }
    // What is under the floor goes the long way.
    template <class F> void floor(const Ctx& c, F&& under) const {
        const Rows4 inverse = Rows4::of(c.given.inverse);
        each([&](u32 b) {
            float at[4];
            moved(inverse.r, four(b + 0x40)).to(at);
            if (at[1] < 0)
                under(b);
        });
    }
    // 0x1933B0 to 0x1935A4.
    void settle(u32 t4) const {
        const Real4 none{};
        bool lost = false;
        each([&](u32 b) { put(b + 0x20, none); });
        const float stiff = number(set + 0x08);
        u32 pair = pairs;
        for (s32 n = pair_count; n > 0; n--, pair += 0x10) {
            const u32 a = word(pair), b = word(pair + 0x04);
            const Real4 d = four(b + 0x40) - four(a + 0x40);
            const float len2 = dot(d, d);
            if (len2 > 0)
                push(a, b, 0x20, d, stiff * (1 - part(number(pair + 0x08), std::sqrt(len2))) * 0.5f);
        }
        each([&](u32 b) {
            const Real4 to = four(b + 0x40);
            if (word(b + 0x5C) != 0) {
                put(b + 0x20, none);
                put(b, to);
                return;
            }
            const Real4 at = with_w(to + four(b + 0x20) * number(b + 0x58), to);
            put(b + 0x20, at - four(b));
            put(b, at);
            const float size = dot(at, at);
            lost |= !(size < 1e30f);
        });
        if (lost) // no number any more, which the console does not have: it is laid out anew in the next step
            all[t4] = 1;
    }
    // The tail, up to 0x19379C: each corner's normal is the sum of its triangles', made one long.
    void normals(u32 t4) const {
        const Real4 none{};
        const struct { u32 first; s32 n; } lists[2] = {{word(t4 + 0x18), s32(word(t4 + 0x0C))}, {bones, count}};
        for (const auto& l : lists)
            for (s32 k = 0; k < l.n; k++)
                put(l.first + 0x60 * u32(k) + 0x10, none);
        for (u32 at = word(t4 + 0x38);;) {
            const bool last = all[at + 3] != 0;
            bool turned = all[at + 2] == 0;
            const u32 p = word(at + 0x08), q = word(at + 0x04);
            Real4 x = four(turned ? q : p), y = four(turned ? p : q); // the original's vf30 and vf31
            Real4 one = four(q + 0x10), two = four(p + 0x10), to_one = y - x, to_two = x - y; // vf21, vf20
            s16 corners;
            std::memcpy(&corners, all + at, 2);
            at += 0xC;
            for (s32 n = corners - 2; n > 0; n--, at += 4) {
                const u32 v = word(at);
                if (turned)
                    x = four(v), to_one = y - x;
                else
                    y = four(v), to_two = x - y;
                turned = !turned;
                const Real4 across = crossed(to_two, to_one), three = four(v + 0x10);
                put(word(at - 0x08) + 0x10, one + across);
                one = two + across;
                two = three + across;
            }
            put(word(at - 0x08) + 0x10, one);
            put(word(at - 0x04) + 0x10, two);
            if (last)
                break;
        }
        for (const auto& l : lists)
            for (s32 k = 0; k < l.n; k++) {
                const u32 a = l.first + 0x60 * u32(k) + 0x10;
                const Real4 n = four(a);
                const float n2 = dot(n, n);
                put(a, with_w(n2 > 0 ? n * part(1, std::sqrt(n2)) : none, none));
            }
    }
};

void stage4(Ctx& c, u32 t4) {
    const std::span<u8> ram = c.ram;
    const u32 set = rd32(ram, t4 + 0x04), bones = rd32(ram, t4 + 0x24), pairs = rd32(ram, t4 + 0x2C);
    const s32 count = s32(rd32(ram, t4 + 0x1C)), pair_count = s32(rd32(ram, t4 + 0x28));
    const auto each = [&](auto&& f) {
        u32 b = bones;
        for (s32 n = count; n > 0; n--, b += 0x60)
            f(b);
    };
    const Quick quick(c, t4);
    u32 pair = pairs;
    const u32 stiff = rd32(ram, set + 0x08);
    if (c.quick) {
        quick.go(c, t4);
    } else {
        // 0x1915EC: every list-2 bone is pulled in to [bone+0x54] from the one it hangs on.
        const u32 pull = rd32(ram, set + 0x14);
        each([&](u32 b) {
            const V4 at = quad(c, b);
            put(c, b + 0x30, at);
            const V4 d = vec::sub4(quad(c, rd32(ram, b + 0x50)), at);
            const u32 len2 = vec::dot3(d, d), rest = rd32(ram, b + 0x54);
            if (surely_within(len2, rest))
                return;
            const u32 len = c.sqrt(len2); // 0x191634
            if (vec::lt(rest, len))
                put(c, b, along(at, d, vec::fmul(c.div(vec::fsub(len, rest), len), pull)));
        });
        // 0x19168C: the wind (the builder's second argument) by [set+0x38], and every +0x40 starts at nothing.
        const V4 wind = vec::scale3(c.given.wind, rd32(ram, set + 0x38));
        each([&](u32 b) { put(c, b + 0x40, V4{}); });
        // 0x1916CC: the pairs. What the two do along the line between them is levelled out, and those too near or too far are pushed.
        const u32 level = rd32(ram, set + 0x0C);
        for (s32 n = pair_count; n > 0; n--, pair += 0x10) {
            const u32 a = rd32(ram, pair), b = rd32(ram, pair + 0x04);
            const V4 d = vec::sub4(quad(c, b), quad(c, a));
            const u32 len2 = vec::dot3(d, d);
            if (!vec::lt(0, len2))
                continue;
            const V4 na = quad(c, a + 0x10), nb = quad(c, b + 0x10);
            const u32 k = c.div(vec::fmul(vec::fadd(vec::dot3(nb, d), vec::dot3(na, d)), level), len2);
            put(c, a + 0x40, along(quad(c, a + 0x40), na, k));
            put(c, b + 0x40, against(quad(c, b + 0x40), nb, k));
            u32 r = c.rsqrt(rd32(ram, pair + 0x08), len2);
            if (vec::lt(kOne, r)) {
                r = vec::fsub(rd32(ram, 0x3557F4), r);
                if (vec::le(0, r))
                    continue;
            } else {
                r = vec::fsub(kOne, r);
            }
            push_apart(c, a, b, 0x40, d, vec::fmul(r, vec::fmul(stiff, kHalf)));
        }
        // 0x1918D8: each bone's own speed: the wind's part along its +0x10, what it kept, the pairs' share and its weight.
        const u32 share = vec::fadd(rd32(ram, set + 0x04), rd32(ram, set + 0x04)), weight = rd32(ram, set + 0x00), kept = rd32(ram, set + 0x10);
        each([&](u32 b) {
            const V4 n = quad(c, b + 0x10);
            const u32 n2 = vec::dot3(n, n);
            const V4 blown = ee::compare(n2, 0) != 0 ? vec::scale3(n, c.div(vec::dot3(wind, n), n2)) : wind;
            V4 go = along(blown, quad(c, b + 0x20), kept);
            go = along(go, quad(c, b + 0x40), share);
            go.v[1] = vec::fadd(go.v[1], weight);
            put(c, b + 0x20, go);
            put(c, b + 0x40, vec::add4(quad(c, b), go));
        });
    }
    // 0x1919CC: list 1 copies +0x00 onto +0x40.
    u32 first = rd32(ram, t4 + 0x18);
    for (s32 n = s32(rd32(ram, t4 + 0x0C)); n > 0; n--, first += 0x60)
        put(c, first + 0x40, quad(c, first));
    // 0x1919F4: nothing goes through the floor: the frame at [block+0x34], y up, and its inverse at +0x40 (§7 of the spec).
    const vec::Mat &frame = c.given.frame, &inverse = c.given.inverse;
    const u32 grip = rd32(ram, set + 0x18), bounce = rd32(ram, set + 0x1C);
    const auto over = [&](u32 b) {
        const V4 to = vec::vec_mat(inverse, quad(c, b + 0x40));
        if (to.v[1] >> 31) // 0x191A80: cfc2 vi17, y's sign
            put(c, b + 0x40, vec::vec_mat(frame, off_the_floor(c, vec::vec_mat(inverse, quad(c, b + 0x30)), to, grip, bounce)));
    };
    if (c.quick)
        quick.floor(c, over);
    else
        each(over);
    // 0x191BD0: every list-2 flag word starts over.
    each([&](u32 b) { wr32(ram, b + 0x5C, 0); });
    // 0x191BFC: the big list again, with the clone handlers.
    const u32 list = rd32(ram, t4 + 0x30);
    u32 a1 = rd32(ram, list), a2 = 0, a3 = list + 0x04, a0 = 0, v1 = 0, t3 = 0, t5 = 0;
    c.f[10] = bounce;
    if (s32(a1) <= 0)
        goto L1933B0;
    c.f[11] = grip; // 0x191C14, the branch's delay slot
L191C18:
    c.f[12] = 0;
    c.f[13] = kOne;
    a2 = rd32(c.ram, a3);      // this entry
    a0 = rd32(c.ram, a2 + 0x00); // and its object
    if (a0 == 0) {
        t5 = a1 - 1;
        t3 = a3 + 4;
        goto L1933A4;
    }
    for (int i = 0; i < 4; i++)
        c.vu.vf[4 + i] = c.ldq(a0 + 0x20 + 0x10 * u32(i));
    for (int i = 0; i < 4; i++)
        c.vu.vf[8 + i] = c.ldq(a0 + 0x60 + 0x10 * u32(i));
    for (int i = 0; i < 4; i++)
        c.vu.vf[12 + i] = c.ldq(a0 + 0x60 + 0x10 * u32(i)); // the same matrix twice over
    c.vu.vf[20] = c.ldq(a0 + 0x10);
    c.vu.vf[21] = c.ldq(a0 + 0x00);
    v1 = rd32(c.ram, a0 + 0x124); // the kind
    if (v1 == 1)
        clone1(c, a2, a1, a3, t3, t5);
    else if (v1 >= 2) {
        if (v1 == 2)
            clone2(c, a2, a1, a3, t3, t5);
        else if (v1 == 3)
            clone3(c, a2, a1, a3, t3, t5);
        else {
            t5 = a1 - 1;
            t3 = a3 + 4;
        }
    } else if (v1 == 0)
        clone0(c, a2, a1, a3, t3, t5);
    else {
        t5 = a1 - 1;
        t3 = a3 + 4;
    }
L1933A4:
    a1 = t5;
    a3 = t3;
    if (s32(a1) > 0)
        goto L191C18;
L1933B0:
    if (c.quick) {
        quick.settle(t4);
        tail(c, t4);
        return;
    }
    // 0x1933B0: the +0x20 quads start over, then the pairs push each other to their length.
    each([&](u32 b) { put(c, b + 0x20, V4{}); });
    pair = pairs;
    for (s32 n = pair_count; n > 0; n--, pair += 0x10) {
        const u32 a = rd32(ram, pair), b = rd32(ram, pair + 0x04);
        const V4 d = vec::sub4(quad(c, b + 0x40), quad(c, a + 0x40));
        const u32 len2 = vec::dot3(d, d);
        if (!vec::lt(0, len2))
            continue;
        const u32 off = vec::fsub(kOne, c.rsqrt(rd32(ram, pair + 0x08), len2));
        push_apart(c, a, b, 0x20, d, vec::fmul(vec::fmul(stiff, off), kHalf));
    }
    // 0x193534: every list-2 bone settles: a flagged bone takes +0x40 as it stands and clears +0x20, the others fold +0x20 into +0x00
    // and keep the difference for the next frame.
    each([&](u32 b) {
        if (rd32(ram, b + 0x5C) != 0) {
            put(c, b + 0x20, V4{});
            put(c, b, quad(c, b + 0x40));
            return;
        }
        const V4 to = along(quad(c, b + 0x40), quad(c, b + 0x20), rd32(ram, b + 0x58));
        put(c, b + 0x20, vec::sub4(to, quad(c, b)));
        put(c, b, to);
    });
    tail(c, t4); // 0x1935A4
}

// ---------------------------------------------------------------- clone 0 (0x191CB8)
// The big list's kind 0: the same pull onto the segment as kind 0, but the bone position is at
// +0x40 and the long case pushes the bone to the plane through the segment's far end. The flag word
// at +0x5C records whether the bone moved. The labels are the original's addresses.
void clone0(Ctx& c, u32 a2, u32 a1, u32 a3, u32& t3out, u32& t5out) {
    u32 v0 = 0, v1 = 0, t0 = 0, t1 = 0, t2 = 0, t3 = 0, t5 = 0, a0 = 0, ok = 0;
    v1 = rd32(c.ram, a2 + 0x04); // the sublist count
    if (s32(v1) <= 0) {
        t5out = a1 - 1;
        t3out = a3 + 4;
        return;
    }
    v0 = a2 + 0x08;
    t5 = a1 - 1;
    t3 = a3 + 4;
L191CD0:
    t0 = rd32(c.ram, v0 + 0x00); // this sublist's bone count
    a1 = rd32(c.ram, v0 + 0x04); // the bone array
    if (s32(t0) <= 0)
        goto L192128;
    t2 = v1 - 1;
    t1 = v0 + 8;
    a3 = 0x10;
L191CE8:
    if (c.quick && beside(c, a1 + 0x40, a1 + 0x30)) {
        ok = 0;
        goto L192108;
    }
    v0 = a1 + 0x30;
    v1 = a3;
    a2 = a1 + 0x40; // the bone position
    c.vu.vf[17] = c.ldq(a2);
    c.vu.vf[18] = c.ldq(v0); // and its offset vector
    xform(c.vu, 8, 17, 17);
    xform(c.vu, 12, 18, 18);
    clipw(c.vu, c.vu.vf[17], c.vu.vf[0]);
    c.scr[0] = c.vu.vf[17];
    clipw(c.vu, c.vu.vf[18], c.vu.vf[0]);
    c.scr[1] = c.vu.vf[18];
    c.vu.vf[16] = c.scr[0];
    c.vu.vf[31] = c.scr[1];
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    ok = 0; // 0x191D50, the bnez's delay slot
    if (c.clipped())
        goto L192108; // 0x191D4C: a clipped bone skips to the flag OR
    c.f[2] = c.sf(0x10);
    c.f[1] = c.sf(0x14);
    c.f[0] = c.sf(0x18);
    c.f[8] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |offset|²
    v0 = 0x20;
    c.scr[2] = c.vu.vf[16];
    c.f[9] = kOne;
    if (ee::compare(c.f[8], c.f[9]) >= 0)
        goto L191F48; // the long case
    // 0x191D8C: the short case, the closest point of the segment.
    c.vu.vf[16] = c.scr[1];
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[17] = c.scr[2];
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    v1 = 0x30;
    c.scr[3] = c.vu.vf[16];
    c.f[2] = c.sf(0x30);
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    a0 = 0x40;
    c.scr[4] = c.vu.vf[17];
    c.f[5] = c.sf(0x40); // 0x191DD0, the bc1f's delay slot
    if (ee::compare(c.f[6], c.f[12]) != 0) {
        c.f[4] = c.sf(0x44);
        c.f[3] = c.sf(0x48);
        c.f[2] = c.sf(0x30);
        c.f[1] = c.sf(0x34);
        c.f[0] = c.sf(0x38);
        c.f[7] = dot3(c, c.f[5], c.f[2], c.f[4], c.f[1], c.f[3], c.f[0]);
        c.f[6] = ee::neg(c.f[6]);
        c.f[6] = c.div(c.f[7], c.f[6]);
        c.qmtc2(c.f[6]);
        ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
        c.vu.vf[31] = c.scr[4];
        c.scr[3] = c.vu.vf[16];
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    } else {
        // 0x191DD4: a zero segment, the closest point is the origin.
        c.vu.vf[31] = c.scr[3];
        c.scr[3] = c.vu.vf[17];
        c.f[7] = 0;
        ar(c.vu, kSub, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    }
    c.f[2] = c.sf(0x30); // 0x191DE8, the b's delay slot
L191E30:
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.scr[4] = c.vu.vf[16];
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[0] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[6] = ee::mul(c.f[6], c.f[11]);
    c.f[2] = c.f[0];
    c.vu.vf[16] = c.scr[3];
    c.f[1] = c.div(c.f[6], c.f[2]);
    if (ee::compare(c.f[7], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[10]); // 0x191E7C
        c.qmtc2(c.f[0]);
        ok = 1; // 0x191E8C, the b's delay slot
    } else {
        c.qmtc2(c.f[10]); // 0x191E90, the mfc1 and the qmtc2
        ok = 0;           // 0x191E98
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16); // 0x191E9C
    c.f[1] = c.sqrt(c.f[1]); // 0x191EA0
    if (ee::compare(c.f[6], c.f[2]) < 0) {
        c.vu.vf[31] = c.scr[4];
        c.f[0] = ee::sub(c.f[13], c.f[1]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[31] = c.scr[1];
    ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.scr[0] = c.vu.vf[16];
    c.f[2] = c.sf(0x00);
    c.f[1] = c.sf(0x04);
    c.f[0] = c.sf(0x08);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[7] = 0;
    c.f[0] = kOne;
    c.f[8] = c.rsqrt(c.f[0], c.f[6]);
    if (ee::compare(c.f[6], c.f[7]) == 0) {
        ok = 0; // 0x191F0C, the bc1tl's delay slot
        goto L192108; // 0x191F08
    }
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.qmtc2(c.f[8]);
        ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
        ok = 1; // 0x191F28
    }
    xform(c.vu, 4, 16, 16); // 0x191F2C..0x191F38
    c.stq(a2, c.vu.vf[16]); // 0x191F3C
    goto L192108;           // 0x191F40, whose delay slot is the same +0x5C read at 0x192108
L191F48:
    c.f[0] = c.sf(0x18);
    c.f[5] = c.sf(0x20);
    c.f[4] = c.sf(0x24);
    c.f[3] = c.sf(0x28);
    c.f[7] = dot3(c, c.f[2], c.f[5], c.f[1], c.f[4], c.f[0], c.f[3]); // dot(d, p)
    c.f[1] = 0;
    c.f[8] = ee::sub(c.f[8], c.f[9]); // 0x191F78, the bc1t's delay slot, always runs
    if (ee::compare(c.f[1], c.f[7]) <= 0)
        goto L192108; // the bone already leans away from the offset
    c.f[6] = dot3(c, c.f[5], c.f[5], c.f[4], c.f[4], c.f[3], c.f[3]); // |p|²
    c.facc = ee::mul(c.f[7], c.f[7]);
    c.f[8] = ee::msub(c.facc, c.f[6], c.f[8]); // dot² − |p|²·(|offset|² − 1)
    c.vu.vf[17] = c.scr[2];
    c.f[0] = c.sqrt(c.f[8]); // 0x191F94
    ok = 0;                    // 0x191FA4, the bc1t's delay slot
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L192108; // 0x191FA0: the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17); // 0x191FA8
    c.f[7] = ee::neg(c.f[7]);
    c.vu.vf[16] = c.scr[0];
    a0 = 0x40;
    c.scr[4] = c.vu.vf[17];
    c.f[7] = ee::sub(c.f[7], c.f[0]);
    c.f[7] = c.div(c.f[7], c.f[6]);
    c.vu.vf[31] = c.scr[2];
    c.f[8] = ee::sub(c.f[9], c.f[7]);
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L192108; // the root is behind the bone
    c.qmtc2(c.f[8]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    c.scr[1] = c.vu.vf[16];
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    v1 = 0x30;
    c.scr[3] = c.vu.vf[16];
    c.f[4] = c.sf(0x30);
    c.f[3] = c.sf(0x34);
    c.f[1] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[4], c.f[4], c.f[3], c.f[3], c.f[1], c.f[1]);
    c.f[5] = c.sf(0x40);
    c.f[2] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[7] = dot3(c, c.f[5], c.f[4], c.f[2], c.f[3], c.f[0], c.f[1]);
    c.f[6] = ee::neg(c.f[6]);
    c.f[6] = c.div(c.f[7], c.f[6]);
    c.f[0] = ee::neg(c.f[10]);
    c.qmtc2(c.f[6]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.vu.vf[31] = c.scr[4];
    c.qmtc2(c.f[0]);
    c.scr[3] = c.vu.vf[16];
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.f[2] = c.sf(0x30);
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.scr[4] = c.vu.vf[16];
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[0] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[6] = ee::mul(c.f[6], c.f[11]);
    c.vu.vf[16] = c.scr[3];
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds −1.0
    c.f[7] = c.div(c.f[6], c.f[0]);
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.f[6] = c.sqrt(c.f[7]); // 0x1920B4
        c.vu.vf[31] = c.scr[4];
        c.f[0] = ee::sub(c.f[9], c.f[6]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    c.qmtc2(c.f[8]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.scr[3] = c.vu.vf[16];
    c.vu.vf[16] = c.scr[1];
    c.vu.vf[31] = c.scr[3];
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    ok = 1; // 0x192104
L192108:
    v0 = rd32(c.ram, a1 + 0x5C); // 0x192108
L19210C:
    t0 -= 1;
    v0 |= ok;
    wr32(c.ram, a1 + 0x5C, v0);
    if (s32(t0) > 0) {
        a1 += 0x60;
        goto L191CE8;
    }
    v1 = t2; // 0x192124's delay slot
    goto L192134;
L192128:
    t2 = v1 - 1;
    t1 = v0 + 8;
    v1 = t2;
L192134:
    if (s32(v1) > 0) {
        v0 = t1;
        goto L191CD0;
    }
    t5out = t5;
    t3out = t3;
}

// ---------------------------------------------------------------- clone 1 (0x192144)
// The stage-4 copy of kind 1 (0x190380), instruction for instruction: the entry loop hands the
// entry in a2, the count in a1 and the entry pointer in a3, the bone position and the write-back
// sit at bone+0x40 instead of bone+0x00, and where kind 1 used its f9 = 0.0 the copy uses
// f10 = float[block+0x1C] (the sites marked with a clone address; the inline comments otherwise
// cite the kind-1 addresses, the copy is identical between them).
void clone1(Ctx& c, u32 a2, u32 a1, u32 a3, u32& t3, u32& t5) {
    u32 t0 = 0, v0 = 0, v1 = 0, t1 = 0, t2 = 0, a0 = 0, ok = 0, clip = 0;
    auto sq = [&](u32 off, const V& v) { c.scr[off >> 4] = v; };
    auto lq = [&](u32 off) -> V { return c.scr[off >> 4]; };
    v1 = rd32(c.ram, a2 + 0x04); // the sublist count
    if (s32(v1) <= 0) {
        t5 = a1 - 1;
        t3 = a3 + 4;
        return;
    }
    v0 = a2 + 0x08; // the sublist pointer array
    t5 = a1 - 1;
    t3 = a3 + 4;
L192158:
    t0 = rd32(c.ram, v0); // this sublist's bone count
    a1 = rd32(c.ram, v0 + 0x04); // the bone array (0x192160, the blez's delay slot)
    if (s32(t0) <= 0)
        goto L192794;
    t2 = v1 - 1;
    t1 = v0 + 8;
    a3 = 0x10; // the scratch the transformed offset lives in
L192170:
    if (c.quick && beside(c, a1 + 0x40, a1 + 0x30)) {
        ok = 0;
        goto L192774;
    }
    v0 = a1 + 0x30; // the bone's offset vector
    v1 = a3;
    a2 = a1 + 0x40; // the position and the write-back live at bone+0x40
    c.vu.vf[17] = c.ldq(a2); // the bone position, bone+0x40
    c.vu.vf[18] = c.ldq(v0); // and its offset vector
    xform(c.vu, 8, 17, 17); // the position through the object's second matrix
    xform(c.vu, 12, 18, 18); // and the offset through the third
    clipw(c.vu, c.vu.vf[17], c.vu.vf[0]);
    sq(0x00, c.vu.vf[17]);
    c.vu.vf[16] = lq(0x00);
    clipw(c.vu, c.vu.vf[18], c.vu.vf[0]);
    sq(v1, c.vu.vf[18]);
    c.vu.vf[31] = lq(v1);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16); // the difference of the two
    ok = 0; // 0x190418, the bnel's delay slot
    if (c.clipped())
        goto L192774;
    clip = c.vu.clip;
    if ((clip & 0xC) == 0) {
        v0 = clip & 4; // 0x190424, the beqz's delay slot
        goto L1922F0;
    }
    // 0x190424: the transformed position is outside the near/far planes. Push the bone along the
    // difference until its w reaches the plane, then treat it like the short case.
    c.f[0] = c.sf(0x04); // the transformed y, read either way
    c.f[5] = (clip & 4) == 0 ? ee::add(c.f[0], c.f[13]) : ee::sub(c.f[0], c.f[13]);
    v1 = 0x20; // t6
    sq(0x20, c.vu.vf[16]);
    c.f[4] = c.sf(0x24);
    c.f[5] = c.div(c.f[5], c.f[4]);
    c.vu.vf[16] = lq(0x00);
    c.vu.vf[31] = lq(0x20);
    c.vu.vf[17] = lq(0x20);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.qmtc2(c.f[5]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // scr[0] − f5·difference
    v0 = 0x30;
    sq(0x30, c.vu.vf[17]);
    c.f[4] = c.sf(0x34);
    sq(0x10, c.vu.vf[16]); // scr[1] = the pushed difference
    c.f[2] = c.sf(0x10);
    c.facc = ee::mul(c.f[2], c.f[2]);
    c.f[0] = c.sf(0x18);
    c.f[6] = ee::madd(c.facc, c.f[0], c.f[0]); // |vf16.xz|²
    c.f[7] = kOne;
    c.f[4] = ee::mul(c.f[4], c.f[4]); // 0x1904A0, the bc1f's delay slot: runs on both paths
    if (ee::compare(c.f[6], c.f[7]) > 0)
        goto L1925D0; // the long case
    // 0x1904A4: the short case. Shrink scr[3] toward its y axis by sqrt(f11·y²/|xz|²).
    c.f[1] = c.sf(0x30);
    c.facc = ee::mul(c.f[1], c.f[1]);
    c.f[5] = c.sf(0x38);
    c.f[2] = ee::madd(c.facc, c.f[5], c.f[5]); // |scr[3].xz|²
    c.f[0] = c.sf(0x34);
    c.f[4] = ee::mul(c.f[4], c.f[11]);
    c.f[6] = ee::mul(c.f[0], c.f[10]); // f10, with the sign of scr[3].y
    c.f[3] = c.div(c.f[4], c.f[2]); // 0x1904C0, both paths
    c.stf(0x34, c.f[6]); // 0x1904D0, the bc1f's delay slot, always runs
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[4] = c.sqrt(c.f[3]); // 0x1904DC
        c.f[4] = ee::sub(c.f[7], c.f[4]);
        c.f[0] = ee::mul(c.f[5], c.f[4]);
        c.f[1] = ee::mul(c.f[1], c.f[4]);
        c.stf(0x38, c.f[0]);
        c.stf(0x30, c.f[1]); // 0x1904F4, the b's delay slot
    } else {
        c.stf(0x38, 0);
        c.stf(0x30, 0);
    }
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    sq(0x30, c.vu.vf[16]);
    c.vu.vf[16] = lq(0x10);
    c.vu.vf[31] = lq(0x30);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds f5
    xform(c.vu, 4, 16, 16);
    goto L19276C;
L1922F0:
    // 0x190530: the position is inside both planes. The bone is pulled onto the segment
    // scr[2] = position − offset, measured against scr[1] = the transformed offset.
    c.f[0] = c.sf(0x10);
    c.facc = ee::mul(c.f[0], c.f[0]);
    c.f[1] = c.sf(0x18);
    c.f[6] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[1].xz|²
    v1 = 0x20;
    sq(0x20, c.vu.vf[16]);
    if (ee::compare(c.f[6], c.f[13]) >= 0)
        goto L1925C0; // the long case
    c.f[3] = c.sf(0x14); // 0x190554, the bc1f's delay slot
    c.f[3] = ee::mul(c.f[3], c.f[3]); // scr[1].y²
    c.vu.vf[17] = lq(0x20);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    if (ee::compare(c.f[6], c.f[3]) >= 0)
        goto L192420; // nearer the side than the ends
    // 0x190570: the wide case. scr[3] = scr[2]·vf21 is flattened toward its y axis, then the y
    // itself is set to a signed zero and the result is clamped past ±1 on the side it leans to.
    v1 = 0x30; // 0x190570, the bc1f's delay slot (the tall case sets it too)
    sq(0x30, c.vu.vf[17]);
    c.f[5] = c.sf(0x34);
    c.f[1] = c.sf(0x30);
    c.f[4] = ee::mul(c.f[5], c.f[5]);
    c.facc = ee::mul(c.f[1], c.f[1]);
    c.f[7] = c.sf(0x38);
    c.f[2] = ee::madd(c.facc, c.f[7], c.f[7]); // |scr[3].xz|²
    c.f[8] = c.f[2];
    c.f[4] = ee::mul(c.f[4], c.f[11]);
    c.f[2] = c.sf(0x14); // scr[1].y
    c.f[3] = ee::mul(c.f[2], c.f[5]);
    c.f[6] = c.div(c.f[4], c.f[8]); // 0x1905A0, both paths
    if (ee::compare(c.f[12], c.f[3]) < 0) {
        c.f[0] = ee::neg(c.f[10]);
        c.f[3] = ee::mul(c.f[5], c.f[0]);
        a0 = 0;
    } else {
        c.f[3] = ee::mul(c.f[5], c.f[10]);
        a0 = 1;
    }
    c.f[6] = c.sqrt(c.f[6]); // 0x1905C8
    c.f[0] = kOne;
    c.qmtc2v(30, c.f[0]); // vf30 = +1.0
    c.stf(0x34, c.f[3]); // scr[3].y = the signed zero
    if (ee::compare(c.f[4], c.f[8]) >= 0) {
        c.stf(0x38, 0); // 0x1905EC, the bc1fl's delay slot
        c.stf(0x30, 0); // 0x190608
    } else {
        c.f[4] = ee::sub(c.f[0], c.f[6]);
        c.f[0] = ee::mul(c.f[7], c.f[4]);
        c.f[1] = ee::mul(c.f[1], c.f[4]);
        c.stf(0x38, c.f[0]);
        c.stf(0x30, c.f[1]); // 0x190604, the b's delay slot
    }
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[31] = lq(0x10);
    c.f[4] = 0xBF800000u; // -1.0
    ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.qmtc2v(31, c.f[4]); // vf31 = -1.0
    if (ee::compare(c.f[2], c.f[12]) < 0)
        ar(c.vu, kMini, 0x4, c.vu.vf[16], bc(c.vu.vf[31], 0), false, 16); // y = min(y, -1)
    else
        ar(c.vu, kMax, 0x4, c.vu.vf[16], bc(c.vu.vf[30], 0), false, 16); // y = max(y, +1)
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    ok = a0; // 0x19065C, the b's delay slot
    goto L192774;
L192420:
    // 0x190660: the tall case. The bone is pulled along scr[3] = scr[1]·vf20 to the plane through
    // scr[4] = scr[2]·vf21 normal to it, then the result is pulled back onto the x/z unit circle.
    c.vu.vf[16] = lq(0x10);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    v1 = 0x30;
    sq(0x30, c.vu.vf[16]); // scr[3] = scr[1]·vf20
    c.f[1] = c.sf(0x30);
    c.facc = ee::mul(c.f[1], c.f[1]);
    c.f[2] = c.sf(0x38);
    c.f[4] = ee::madd(c.facc, c.f[2], c.f[2]); // |scr[3].xz|²
    c.stf(0x34, 0); // 0x192448: scr[3].y = 0
    c.f[0] = c.sf(0x34); // 0x19244C: and read back as f0
    if (ee::compare(c.f[4], c.f[0]) != 0) {
        // t = -dot(scr[4], scr[3]) / |scr[3].xz|², the point scr[4] + t·scr[3]
        c.f[0] = c.sf(0x40);
        c.facc = ee::mul(c.f[0], c.f[1]);
        c.f[1] = c.sf(0x48);
        c.f[3] = ee::madd(c.facc, c.f[1], c.f[2]);
        c.f[4] = ee::neg(c.f[4]);
        c.f[4] = c.div(c.f[3], c.f[4]);
    } else {
        sq(0x30, c.vu.vf[17]);
        c.stf(0x34, c.f[0]);
        c.vu.vf[16] = lq(0x40);
        c.vu.vf[31] = lq(0x30);
        ar(c.vu, kSub, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16); // zero
        c.f[3] = c.f[0]; // 0x192478, the b's delay slot
        goto L1924AC;
    }
    c.vu.vf[16] = lq(0x30);
    c.vu.vf[31] = lq(0x40);
    c.qmtc2(c.f[4]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    sq(0x30, c.vu.vf[16]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
L1924AC:
    c.f[0] = c.sf(0x30);
    c.facc = ee::mul(c.f[0], c.f[0]);
    c.f[1] = c.sf(0x38);
    c.f[4] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].xz|²
    sq(0x40, c.vu.vf[16]);
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[2] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |scr[4]|²
    c.f[4] = ee::mul(c.f[4], c.f[11]);
    c.f[1] = c.f[2];
    c.vu.vf[16] = lq(0x30);
    c.f[6] = c.div(c.f[4], c.f[1]); // 0x190720, both paths
    if (ee::compare(c.f[3], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[10]); // −f10: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[10]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[6] = c.sqrt(c.f[6]); // 0x190754
    if (ee::compare(c.f[4], c.f[1]) < 0) {
        c.vu.vf[31] = lq(0x40);
        c.f[0] = ee::sub(c.f[13], c.f[6]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[31] = lq(0x10);
    ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    sq(0x00, c.vu.vf[16]);
    c.f[1] = c.sf(0x00);
    c.facc = ee::mul(c.f[1], c.f[1]);
    c.f[0] = c.sf(0x08);
    c.f[4] = ee::madd(c.facc, c.f[0], c.f[0]); // |scr[0].xz|²
    c.f[3] = 0;
    c.f[2] = kOne;
    c.f[6] = c.rsqrt(c.f[2], c.f[4]);
    if (ee::compare(c.f[4], c.f[3]) == 0) {
        ok = 0; // 0x1907B8, the bc1tl's delay slot
        goto L192774;
    }
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[0] = ee::mul(c.f[0], c.f[6]);
        c.f[1] = ee::mul(c.f[1], c.f[6]);
        c.stf(0x08, c.f[0]);
        c.stf(0x00, c.f[1]);
        c.vu.vf[16] = lq(0x00);
        ok = 1;
    }
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    goto L192774;
L1925C0:
    // 0x1907FC: the long case, first entry. The bone is pulled to the plane through scr[2]'s far
    // end normal to scr[1], and the roots of the sphere equation pick where on it it lands.
    c.f[5] = kOne;
    c.f[2] = c.sf(0x10);
    c.f[0] = c.sf(0x18);
L1925D0:
    c.f[4] = c.sf(0x20);
    c.facc = ee::mul(c.f[2], c.f[4]);
    c.f[1] = c.sf(0x28);
    c.f[3] = ee::madd(c.facc, c.f[0], c.f[1]); // dot(scr[1].xz, scr[2].xz)
    c.f[0] = 0;
    c.f[7] = kOne;
    c.f[6] = ee::sub(c.f[6], c.f[7]); // 0x190834, the bc1t's delay slot, always runs
    if (ee::compare(c.f[0], c.f[3]) <= 0) {
        ok = 0; // 0x190894
        goto L192774; // the bone already leans away from scr[1]
    }
    c.facc = ee::mul(c.f[4], c.f[4]);
    c.f[4] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[2].xz|²
    c.facc = ee::mul(c.f[3], c.f[3]);
    c.f[6] = ee::msub(c.facc, c.f[4], c.f[6]); // dot² − |scr[2].xz|²·(|scr[1].xz|²−1)
    c.vu.vf[17] = lq(v1); // scr[2]
    c.f[2] = c.sqrt(c.f[6]); // 0x19084C
    ok = 0; // 0x19085C, the bc1tl's delay slot
    if (ee::compare(c.f[6], c.f[0]) <= 0)
        goto L192774; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[3] = ee::neg(c.f[3]);
    c.vu.vf[16] = lq(0x00);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    c.f[3] = ee::sub(c.f[3], c.f[2]);
    c.f[3] = c.div(c.f[3], c.f[4]);
    c.vu.vf[31] = lq(v1);
    c.f[6] = ee::sub(c.f[5], c.f[3]);
    if (ee::compare(c.f[6], c.f[0]) <= 0) {
        ok = 0; // 0x190894
        goto L192774; // the root is behind the bone
    }
    c.qmtc2(c.f[6]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // scr[0] − f6·scr[2]
    sq(0x10, c.vu.vf[16]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    v1 = 0x30;
    sq(0x30, c.vu.vf[16]);
    c.stf(0x34, c.f[0]); // scr[3].y = 0
    c.f[2] = c.sf(0x30);
    c.facc = ee::mul(c.f[2], c.f[2]);
    c.f[3] = c.sf(0x38);
    c.f[4] = ee::madd(c.facc, c.f[3], c.f[3]); // |scr[3].xz|²
    c.f[0] = c.sf(0x40);
    c.facc = ee::mul(c.f[0], c.f[2]);
    c.f[1] = c.sf(0x48);
    c.f[3] = ee::madd(c.facc, c.f[1], c.f[3]); // dot(scr[4].xz, scr[3].xz)
    c.f[4] = ee::neg(c.f[4]);
    c.f[4] = c.div(c.f[3], c.f[4]);
    c.vu.vf[16] = lq(0x30);
    c.f[0] = ee::neg(c.f[10]); // −f10
    c.qmtc2(c.f[4]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.vu.vf[31] = lq(0x40);
    c.qmtc2(c.f[0]);
    sq(0x30, c.vu.vf[16]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.f[0] = c.sf(0x30);
    c.facc = ee::mul(c.f[0], c.f[0]);
    c.f[1] = c.sf(0x38);
    c.f[4] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].xz|²
    sq(0x40, c.vu.vf[16]);
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[2] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |scr[4]|²
    c.f[4] = ee::mul(c.f[4], c.f[11]);
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds -0
    c.f[3] = c.div(c.f[4], c.f[2]); // 0x190944, both paths
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[4] = c.sqrt(c.f[3]); // 0x19095C
        c.vu.vf[31] = lq(0x40);
        c.f[0] = ee::sub(c.f[7], c.f[4]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    c.qmtc2(c.f[6]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    sq(0x30, c.vu.vf[16]);
    c.vu.vf[16] = lq(0x10);
    c.vu.vf[31] = lq(0x30);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    xform(c.vu, 4, 16, 16);
L19276C:
    c.stq(a2, c.vu.vf[16]); // the bone's new position
    ok = 1;
L192774:
    v0 = rd32(c.ram, a1 + 0x5C);
    t0 -= 1;
    v0 |= ok;
    wr32(c.ram, a1 + 0x5C, v0);
    if (s32(t0) > 0) {
        a1 += 0x60;
        goto L192170;
    }
    v1 = t2; // 0x1909CC's delay slot
    goto L1927A0;
L192794:
    t2 = v1 - 1;
    t1 = v0 + 8;
    v1 = t2;
L1927A0:
    if (s32(v1) > 0) {
        v0 = t1;
        goto L192158;
    }
    a1 = t5; // 0x1927AC's delay slot: the entry loop's counters are already saved
}
// ---------------------------------------------------------------- clone 2 (0x1927B0)
// The stage-4 copy of kind 2 (0x1909EC): the entry loop hands the entry in a2, the count in a1
// and the entry pointer in a3; the bone position and the write-back sit at bone+0x40 (t0);
// the blend's signed zero and its factor use
// f10 = float[block+0x1C] where kind 2 used f14 = 0.0; and the scratch that kind 2 kept in t0
// after the first write-back lives in a1 here. The inline comments otherwise cite the kind-2
// addresses: between the marked sites the copy is instruction for instruction identical.
void clone2(Ctx& c, u32 a2, u32 a1, u32 a3, u32& t3, u32& t5) {
    u32 t1 = 0, v0 = 0, v1 = 0, t2 = 0, t7 = 0, a0 = 0, t0 = 0, ok = 0;
    auto sq = [&](u32 off, const V& v) { c.scr[off >> 4] = v; };
    auto lq = [&](u32 off) -> V { return c.scr[off >> 4]; };
    // The flatten of scr[3] toward axis (lane, off, off2, off3): the axis component becomes a
    // signed zero, the other two shrink by 1 − sqrt(f11·axis²/|other two|²). f4 = f11·axis²,
    // f3 = the other two's squares, f5 = f4/f3, f6 = axis·±0, f13 = 1.0.
    auto flatten = [&](u32 lane, int off, int off2, int off3) {
        c.f[5] = c.sqrt(c.f[5]);
        c.f[0] = kOne;
        c.stf(off, c.f[6]);
        c.qmtc2v(30, c.f[0]); // vf30 = +1.0
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = ee::sub(c.f[0], c.f[5]);
            c.f[0] = ee::mul(c.f[7], c.f[4]);
            c.f[1] = ee::mul(c.f[1], c.f[4]);
            c.stf(off2, c.f[0]);
            c.stf(off3, c.f[1]);
        } else {
            c.stf(off2, 0);
            c.stf(off3, 0);
        }
        c.vu.vf[16] = lq(0x30);
        ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
        c.vu.vf[31] = lq(0x10);
        c.f[4] = 0xBF800000u; // -1.0
        ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
        c.qmtc2v(31, c.f[4]); // vf31 = -1.0
        if (ee::compare(c.f[8], c.f[12]) < 0)
            ar(c.vu, kMini, lane, c.vu.vf[16], bc(c.vu.vf[31], 0), false, 16);
        else
            ar(c.vu, kMax, lane, c.vu.vf[16], bc(c.vu.vf[30], 0), false, 16);
    };
    v1 = rd32(c.ram, a2 + 0x04); // the sublist count
    if (s32(v1) <= 0) {
        t5 = a1 - 1;
        t3 = a3 + 4;
        return;
    }
    v0 = a2 + 0x08;
    t5 = a1 - 1;
    t3 = a3 + 4;
L1927C8:
    t1 = rd32(c.ram, v0); // this sublist's bone count
    a2 = rd32(c.ram, v0 + 0x04); // the bone array
    if (s32(t1) <= 0)
        goto L192EA0;
    t7 = v1 - 1;
    t2 = v0 + 8;
    a3 = 0x10;
L1927E0:
    if (c.quick && beside(c, a2 + 0x40, a2 + 0x30)) {
        ok = 0;
        goto L192E80;
    }
    v0 = a2 + 0x30; // the bone's offset vector
    v1 = a3;
    t0 = a2 + 0x40; // the position and the write-back live at bone+0x40
    c.vu.vf[17] = c.ldq(t0); // the bone position
    c.vu.vf[18] = c.ldq(v0); // and its offset vector
    xform(c.vu, 8, 17, 17);
    xform(c.vu, 12, 18, 18);
    clipw(c.vu, c.vu.vf[17], c.vu.vf[0]);
    sq(0x00, c.vu.vf[17]);
    c.vu.vf[16] = lq(0x00);
    clipw(c.vu, c.vu.vf[18], c.vu.vf[0]);
    sq(v1, c.vu.vf[18]);
    c.vu.vf[31] = lq(v1);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16); // the difference of the two
    a0 = c.vu.clip;
    ok = 0; // 0x190A7C, the bnel's delay slot
    if (((a0 >> 6) & a0) & 0x3F)
        goto L192E80;
    v1 = 0x20; // 0x190A88, the bnez's delay slot
    if (a0 & 0x3F)
        goto L192B30; // the position or the offset is clipped
    // The unclipped path: the dominant axis of scr[1] decides which axis scr[3] flattens to.
    sq(0x20, c.vu.vf[16]);
    c.vu.vf[17] = lq(0x20);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[0] = c.sf(0x10);
    c.f[4] = ee::abs(c.f[0]); // |scr[1].x|
    c.f[1] = c.sf(0x14);
    c.f[3] = ee::abs(c.f[1]);
    c.f[1] = c.f[3]; // |scr[1].y|
    c.f[0] = c.sf(0x18);
    c.f[2] = ee::abs(c.f[0]);
    c.f[0] = c.f[2]; // |scr[1].z|
    v1 = 0x30;
    sq(0x30, c.vu.vf[17]);
    if (ee::compare(c.f[1], c.f[4]) <= 0 && ee::compare(c.f[2], c.f[4]) <= 0) {
        // 0x190AD8: x is dominant. f8 = scr[1].x decides the side the result is pushed to.
        c.f[6] = c.sf(0x30);
        c.f[1] = c.sf(0x34);
        c.f[4] = ee::mul(c.f[6], c.f[6]);
        c.facc = ee::mul(c.f[1], c.f[1]);
        c.f[7] = c.sf(0x38);
        c.f[3] = ee::madd(c.facc, c.f[7], c.f[7]); // |scr[3].yz|²
        c.f[8] = c.sf(0x10);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        c.f[2] = ee::mul(c.f[8], c.f[6]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        if (ee::compare(c.f[12], c.f[2]) < 0) {
            c.f[0] = ee::neg(c.f[10]);
            c.f[6] = ee::mul(c.f[6], c.f[0]);
            a0 = 0;
        } else {
            c.f[6] = ee::mul(c.f[6], c.f[10]);
            a0 = 1;
        }
        flatten(0x8, 0x30, 0x38, 0x34); // scr[3].x = ±0, then the x clamp
    } else if (ee::compare(c.f[0], c.f[1]) <= 0) {
        // 0x190BB4: z is dominant. f8 = scr[1].y.
        c.f[6] = c.sf(0x34);
        c.f[1] = c.sf(0x30);
        c.f[4] = ee::mul(c.f[6], c.f[6]);
        c.facc = ee::mul(c.f[1], c.f[1]);
        c.f[7] = c.sf(0x38);
        c.f[3] = ee::madd(c.facc, c.f[7], c.f[7]); // |scr[3].xz|²
        c.f[8] = c.sf(0x14);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        c.f[2] = ee::mul(c.f[8], c.f[6]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        if (ee::compare(c.f[12], c.f[2]) < 0) {
            c.f[0] = ee::neg(c.f[10]);
            c.f[6] = ee::mul(c.f[6], c.f[0]);
            a0 = 0;
        } else {
            c.f[6] = ee::mul(c.f[6], c.f[10]);
            a0 = 1;
        }
        flatten(0x4, 0x34, 0x38, 0x30); // scr[3].y = ±0, then the y clamp
    } else {
        // 0x190C84: y is dominant. f8 = scr[1].z.
        c.f[6] = c.sf(0x38);
        c.f[1] = c.sf(0x30);
        c.f[4] = ee::mul(c.f[6], c.f[6]);
        c.facc = ee::mul(c.f[1], c.f[1]);
        c.f[7] = c.sf(0x34);
        c.f[3] = ee::madd(c.facc, c.f[7], c.f[7]); // |scr[3].xy|²
        c.f[8] = c.sf(0x18);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        c.f[2] = ee::mul(c.f[8], c.f[6]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        if (ee::compare(c.f[12], c.f[2]) < 0) {
            c.f[0] = ee::neg(c.f[10]);
            c.f[6] = ee::mul(c.f[6], c.f[0]);
            a0 = 0;
        } else {
            c.f[6] = ee::mul(c.f[6], c.f[10]);
            a0 = 1;
        }
        flatten(0x2, 0x38, 0x34, 0x30); // scr[3].z = ±0, then the z clamp
    }
    xform(c.vu, 4, 16, 16);
    c.stq(t0, c.vu.vf[16]);
    ok = a0; // 0x192B2C, the b's delay slot
    goto L192E80;
L192B30:
    // 0x190D6C: the bone is clipped. scr[0] is pushed along scr[2] to the plane that was hit,
    // and scr[3] flattens toward that plane's axis. vf1 keeps the push parameter for the blend.
    a1 = v1; // 0x20
    sq(0x20, c.vu.vf[16]);
    c.vu.vf[17] = lq(a1);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    v1 = 0x30;
    c.f[6] = kOne;
    sq(0x30, c.vu.vf[17]);
    if (a0 & 0x03) {
        // the x planes: push scr[0].x to ∓1 along scr[2].x
        if (a0 & 0x1) {
            c.f[2] = c.sf(0x00);
            c.f[0] = c.sf(0x20);
            c.f[2] = ee::sub(c.f[2], c.f[6]);
            c.f[2] = c.div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x00);
            c.f[0] = c.sf(0x20);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = c.div(c.f[3], c.f[0]);
        }
        c.vu.vf[16] = lq(0x00);
        c.vu.vf[31] = lq(a1);
        c.f[0] = c.sf(0x34);
        c.facc = ee::mul(c.f[0], c.f[0]);
        c.f[1] = c.sf(0x38);
        c.f[3] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].yz|²
        c.qmtc2(c.f[2]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.f[4] = c.sf(0x30);
        c.f[4] = ee::mul(c.f[4], c.f[4]);
        clipw(c.vu, c.vu.vf[16], c.vu.vf[0]);
        sq(0x10, c.vu.vf[16]);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        if ((c.vu.clip & 0x3C) != 0)
            goto L192C60; // another plane was crossed: the next axis takes over
        c.f[0] = c.sf(0x30);
        c.f[6] = ee::mul(c.f[0], c.f[10]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        c.stf(0x30, c.f[6]); // 0x190E30, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = c.sqrt(c.f[5]); // 0x190E3C
            c.f[4] = ee::sub(c.f[13], c.f[4]);
            c.f[1] = c.sf(0x34);
            c.f[0] = c.sf(0x38);
            c.f[1] = ee::mul(c.f[1], c.f[4]);
            c.f[0] = ee::mul(c.f[0], c.f[4]);
            c.stf(0x34, c.f[1]);
            c.stf(0x38, c.f[0]); // 0x190E5C, the b's delay slot
        } else {
            c.stf(0x38, 0);
            c.stf(0x34, 0);
        }
        goto L192C2C;
    }
L192C60:
    if ((a0 & 0x0C) == 0)
        goto L192D68;
    {
        // the y planes: push scr[0].y to ∓1 along scr[2].y
        if (a0 & 0x4) {
            c.f[2] = c.sf(0x04);
            c.f[0] = c.sf(0x24);
            c.f[2] = ee::sub(c.f[2], c.f[6]);
            c.f[2] = c.div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x04);
            c.f[0] = c.sf(0x24);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = c.div(c.f[3], c.f[0]);
        }
        c.vu.vf[16] = lq(0x00);
        c.vu.vf[31] = lq(a1);
        c.f[0] = c.sf(0x30);
        c.facc = ee::mul(c.f[0], c.f[0]);
        c.f[1] = c.sf(0x38);
        c.f[3] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].xz|²
        c.qmtc2(c.f[2]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.f[4] = c.sf(0x34);
        c.f[4] = ee::mul(c.f[4], c.f[4]);
        clipw(c.vu, c.vu.vf[16], c.vu.vf[0]);
        sq(0x10, c.vu.vf[16]);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        if ((c.vu.clip & 0x33) != 0)
            goto L192D6C; // another plane was crossed
        c.f[0] = c.sf(0x34);
        c.f[6] = ee::mul(c.f[0], c.f[10]);
        c.f[5] = c.div(c.f[4], c.f[3]);
        c.stf(0x34, c.f[6]); // 0x190F3C, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = c.sqrt(c.f[5]); // 0x190F48
            c.f[4] = ee::sub(c.f[13], c.f[4]);
            c.f[1] = c.sf(0x30);
            c.f[0] = c.sf(0x38);
            c.f[1] = ee::mul(c.f[1], c.f[4]);
            c.f[0] = ee::mul(c.f[0], c.f[4]);
            c.stf(0x30, c.f[1]);
            c.stf(0x38, c.f[0]); // 0x190F68, the b's delay slot
        } else {
            c.stf(0x38, 0);
            c.stf(0x30, 0);
        }
        goto L192C2C;
    }
L192D68:
L192D6C:
    if ((a0 & 0x30) == 0) {
        ok = 0; // 0x1910B8
        goto L192E80;
    }
    {
        // the z planes: push scr[0].z to ∓1 along scr[2].z
        if (a0 & 0x10) {
            c.f[2] = c.sf(0x08);
            c.f[0] = c.sf(0x28);
            c.f[2] = ee::sub(c.f[2], c.f[6]);
            c.f[2] = c.div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x08);
            c.f[0] = c.sf(0x28);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = c.div(c.f[3], c.f[0]);
        }
        c.vu.vf[16] = lq(0x00);
        c.vu.vf[31] = lq(a1);
        c.f[0] = c.sf(0x30);
        c.facc = ee::mul(c.f[0], c.f[0]);
        c.f[1] = c.sf(0x34);
        c.f[1] = ee::madd(c.facc, c.f[1], c.f[1]); // |scr[3].xy|², into f1
        c.qmtc2(c.f[2]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.f[4] = c.sf(0x38);
        c.f[4] = ee::mul(c.f[4], c.f[4]);
        clipw(c.vu, c.vu.vf[16], c.vu.vf[0]);
        sq(0x10, c.vu.vf[16]);
        c.f[4] = ee::mul(c.f[4], c.f[11]);
        if ((c.vu.clip & 0xF) != 0) {
            ok = 0; // 0x19102C, the bnel's delay slot
            goto L192E80;
        }
        c.f[0] = c.sf(0x38);
        c.f[6] = ee::mul(c.f[0], c.f[10]);
        c.f[5] = c.div(c.f[4], c.f[1]);
        c.stf(0x38, c.f[6]); // 0x191048, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[1]) < 0) {
            c.f[4] = c.sqrt(c.f[5]); // 0x191054
            c.f[4] = ee::sub(c.f[13], c.f[4]);
            c.f[1] = c.sf(0x30);
            c.f[0] = c.sf(0x34);
            c.f[1] = ee::mul(c.f[1], c.f[4]);
            c.f[0] = ee::mul(c.f[0], c.f[4]);
            c.stf(0x30, c.f[1]);
            c.stf(0x34, c.f[0]); // 0x191074, the b's delay slot
        } else {
            c.stf(0x34, 0);
            c.stf(0x30, 0);
        }
    }
L192C2C:
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    sq(0x30, c.vu.vf[16]);
    c.vu.vf[16] = lq(0x10);
    c.vu.vf[31] = lq(0x30);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds the push parameter
    xform(c.vu, 4, 16, 16);
    c.stq(t0, c.vu.vf[16]);
    ok = 1; // 0x1910B4
L192E80:
    v0 = rd32(c.ram, a2 + 0x5C);
    t1 -= 1;
    v0 |= ok;
    wr32(c.ram, a2 + 0x5C, v0);
    if (s32(t1) > 0) {
        a2 += 0x60;
        goto L1927E0;
    }
    v1 = t7; // 0x192E9C's delay slot
    goto L192EAC;
L192EA0:
    t7 = v1 - 1;
    t2 = v0 + 8;
    v1 = t7;
L192EAC:
    if (s32(v1) > 0) {
        v0 = t2;
        goto L1927C8;
    }
    a1 = t5; // 0x192EB8's delay slot
}
// ---------------------------------------------------------------- clone 3 (0x192EBC)
// The stage-4 copy of kind 3 (0x1910F8): the entry loop hands the entry in a2, the count in a1
// and the entry pointer in a3; the bone position and the write-back sit at bone+0x40 (a2); where
// kind 3 kept 0.0 in f9 the copy loads 0.0 into f1 per bone and uses f10 = float[block+0x1C] for
// the blend's signed zero and factor, and the 1.0 constant that kind 3 kept in f10 lives in f9
// here. The inline comments otherwise cite the kind-3 addresses: between the marked sites the
// copy is instruction for instruction identical.
void clone3(Ctx& c, u32 a2, u32 a1, u32 a3, u32& t3, u32& t5) {
    u32 t0 = 0, v0 = 0, v1 = 0, t1 = 0, t2 = 0, a0 = 0, ok = 0;
    auto sq = [&](u32 off, const V& v) { c.scr[off >> 4] = v; };
    auto lq = [&](u32 off) -> V { return c.scr[off >> 4]; };
    v1 = rd32(c.ram, a2 + 0x04); // the sublist count
    if (s32(v1) <= 0) {
        t5 = a1 - 1;
        t3 = a3 + 4;
        return;
    }
    v0 = a2 + 0x08;
    t5 = a1 - 1;
    t3 = a3 + 4;
L192ED0:
    t0 = rd32(c.ram, v0); // this sublist's bone count
    a1 = rd32(c.ram, v0 + 0x04); // the bone array (0x192ED8, the blez's delay slot)
    if (s32(t0) <= 0)
        goto L193380;
    t2 = v1 - 1;
    t1 = v0 + 8;
    a3 = 0x10;
L192EE8:
    if (c.quick && beside(c, a1 + 0x40, a1 + 0x30, true)) {
        ok = 0;
        goto L193360;
    }
    v0 = a1 + 0x30;
    v1 = a3;
    a2 = a1 + 0x40; // the position and the write-back live at bone+0x40
    c.vu.vf[17] = c.ldq(a2); // the bone position
    c.vu.vf[18] = c.ldq(v0); // and its offset vector
    xform(c.vu, 8, 17, 17);
    xform(c.vu, 12, 18, 18);
    clipw(c.vu, c.vu.vf[17], c.vu.vf[0]);
    sq(0x00, c.vu.vf[17]);
    c.vu.vf[16] = lq(0x00);
    clipw(c.vu, c.vu.vf[18], c.vu.vf[0]);
    sq(v1, c.vu.vf[18]);
    c.vu.vf[31] = lq(v1);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16); // the difference of the two
    ok = 0; // 0x191190, the bnel's delay slot
    if (c.clipped())
        goto L193360;
    c.f[2] = c.sf(0x14); // 0x1911A4, the bc1f's delay slot
    c.f[1] = 0; // 0x192F58: the zero the two tests use
    if (ee::compare(c.sf(0x04), c.f[1]) < 0 && ee::compare(c.f[2], c.f[1]) < 0) {
        ok = 0; // 0x1911BC
        goto L193360; // behind the camera with the offset pointing up
    }
    c.f[1] = c.sf(0x10); // 0x1911B4/0x1911C0, both paths load it
    c.f[0] = c.sf(0x18);
    c.f[8] = dot3(c, c.f[1], c.f[1], c.f[2], c.f[2], c.f[0], c.f[0]); // |scr[1]|²
    v1 = 0x20;
    c.f[6] = c.f[8];
    v0 = v1;
    sq(0x20, c.vu.vf[16]);
    if (ee::compare(c.f[6], c.f[13]) >= 0)
        goto L193188; // the long case
    c.f[3] = 0; // 0x1911F4
    if (ee::compare(c.f[3], c.f[2]) > 0)
        goto L19318C; // the long case, second entry
    // 0x191208: the short case, the same pull onto the segment as kind 0.
    c.vu.vf[16] = lq(0x10);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[17] = lq(0x20);
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    v1 = 0x30;
    sq(0x30, c.vu.vf[16]);
    c.f[2] = c.sf(0x30);
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]);
    c.f[5] = c.sf(0x40); // 0x19124C, the bc1f's delay slot
    if (ee::compare(c.f[6], c.f[3]) != 0) {
        // t = -dot(d, p) / |p|², the point d + t·p
        c.f[4] = c.sf(0x44);
        c.f[3] = c.sf(0x48);
        c.f[2] = c.sf(0x30);
        c.f[1] = c.sf(0x34);
        c.f[0] = c.sf(0x38);
        c.f[7] = dot3(c, c.f[5], c.f[2], c.f[4], c.f[1], c.f[3], c.f[0]);
        c.f[6] = ee::neg(c.f[6]);
        c.f[6] = c.div(c.f[7], c.f[6]);
        c.qmtc2(c.f[6]);
        ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
        sq(0x30, c.vu.vf[16]);
        c.vu.vf[31] = lq(0x40);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    } else {
        // 0x191250: a zero segment, the closest point is the origin.
        c.vu.vf[31] = lq(0x30);
        sq(0x30, c.vu.vf[17]);
        c.f[7] = c.f[3]; // 0x191258: the zero the short case set at 0x1911F4
        ar(c.vu, kSub, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    }
    c.f[2] = c.sf(0x30); // 0x191264, the b's delay slot
L193070:
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    sq(0x40, c.vu.vf[16]);
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[0] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[6] = ee::mul(c.f[6], c.f[11]); // 100 · |d|²
    c.f[2] = c.f[0];
    c.vu.vf[16] = lq(0x30);
    c.f[1] = c.div(c.f[6], c.f[2]);
    if (ee::compare(c.f[7], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[10]); // −f10: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[10]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[1] = c.sqrt(c.f[1]); // 0x19131C
    if (ee::compare(c.f[6], c.f[2]) < 0) {
        c.vu.vf[31] = lq(0x40);
        c.f[0] = ee::sub(c.f[13], c.f[1]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    c.vu.vf[31] = lq(0x10);
    ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    sq(0x00, c.vu.vf[16]);
    c.f[2] = c.sf(0x00);
    c.f[1] = c.sf(0x04);
    c.f[0] = c.sf(0x08);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    c.f[7] = 0;
    c.f[0] = kOne;
    c.f[8] = c.rsqrt(c.f[0], c.f[6]);
    if (ee::compare(c.f[6], c.f[7]) == 0) {
        ok = 0; // 0x191388, the bc1tl's delay slot
        goto L193360;
    }
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.qmtc2(c.f[8]);
        ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
        ok = 1;
    }
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    v0 = rd32(c.ram, a1 + 0x5C); // 0x193184, the b's delay slot loads the flag word
    goto L193364; // 0x1913BC, whose delay slot loaded the flag word
L193188:
    // 0x1913C4: the long case. The bone is pushed to the plane through scr[2]'s far end normal to
    // scr[1], and the roots of the sphere equation pick where on it it lands.
    c.f[1] = c.sf(0x10);
L19318C:
    c.f[0] = c.sf(0x18);
    c.f[5] = c.sf(0x20);
    c.f[4] = c.sf(0x24);
    c.f[3] = c.sf(0x28);
    c.f[7] = dot3(c, c.f[1], c.f[5], c.f[2], c.f[4], c.f[0], c.f[3]); // dot(scr[1], scr[2])
    c.f[1] = 0;
    c.f[9] = kOne;
    c.f[8] = ee::sub(c.f[6], c.f[9]); // 0x1931C0, the bc1t's delay slot, always runs
    if (ee::compare(c.f[1], c.f[7]) <= 0) {
        ok = 0; // 0x1911BC
        goto L193360; // the bone already leans away from scr[1]
    }
    c.f[6] = dot3(c, c.f[5], c.f[5], c.f[4], c.f[4], c.f[3], c.f[3]); // |scr[2]|²
    c.facc = ee::mul(c.f[7], c.f[7]);
    c.f[8] = ee::msub(c.facc, c.f[6], c.f[8]); // dot² − |scr[2]|²·|scr[1]|²
    c.vu.vf[17] = lq(v0); // scr[2]
    c.f[0] = c.sqrt(c.f[8]); // 0x191418
    ok = 0; // 0x191428, the bc1tl's delay slot
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L193360; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[7] = ee::neg(c.f[7]);
    c.vu.vf[16] = lq(0x00);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    c.f[7] = ee::sub(c.f[7], c.f[0]);
    c.f[7] = c.div(c.f[7], c.f[6]);
    c.vu.vf[31] = lq(v1); // scr[2]
    c.f[8] = ee::sub(c.f[9], c.f[7]);
    ok = 0; // 0x19145C, the bc1t's delay slot, always runs
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L193360; // the root is behind the bone
    c.qmtc2(c.f[8]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16); // scr[0] − f8·scr[2]
    sq(0x10, c.vu.vf[16]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    if (ee::compare(c.sf(0x14), c.f[1]) < 0) {
        ok = 0; // 0x19145C already zeroed v1, so the taken path ORs 0
        v0 = rd32(c.ram, a1 + 0x5C); // 0x19324C, the bc1tl's delay slot
        goto L193364; // 0x191484, whose delay slot loaded the flag word
    }
    v1 = 0x30;
    sq(0x30, c.vu.vf[16]);
    c.f[4] = c.sf(0x30);
    c.f[3] = c.sf(0x34);
    c.f[1] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[4], c.f[4], c.f[3], c.f[3], c.f[1], c.f[1]); // |scr[3]|²
    c.f[5] = c.sf(0x40);
    c.f[2] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[7] = dot3(c, c.f[5], c.f[4], c.f[2], c.f[3], c.f[0], c.f[1]); // dot(scr[4], scr[3])
    c.f[6] = ee::neg(c.f[6]);
    c.f[6] = c.div(c.f[7], c.f[6]);
    c.f[0] = ee::neg(c.f[10]); // −f10
    c.qmtc2(c.f[6]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.vu.vf[31] = lq(0x40);
    c.qmtc2(c.f[0]);
    sq(0x30, c.vu.vf[16]);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.f[2] = c.sf(0x30);
    c.f[1] = c.sf(0x34);
    c.f[0] = c.sf(0x38);
    c.f[6] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |scr[3]|²
    sq(0x40, c.vu.vf[16]);
    c.f[2] = c.sf(0x40);
    c.f[1] = c.sf(0x44);
    c.f[0] = c.sf(0x48);
    c.f[0] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]); // |scr[4]|²
    c.f[6] = ee::mul(c.f[6], c.f[11]);
    c.vu.vf[16] = lq(0x30);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16); // vf1 still holds -0
    c.f[7] = c.div(c.f[6], c.f[0]); // 0x191530, both paths
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.f[6] = c.sqrt(c.f[7]); // 0x191548
        c.vu.vf[31] = lq(0x40);
        c.f[0] = ee::sub(c.f[9], c.f[6]);
        c.qmtc2(c.f[0]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
    c.qmtc2(c.f[8]);
    ar(c.vu, kMul, 0xF, c.vu.vf[16], c.vu.vf[20], false, 16);
    sq(0x30, c.vu.vf[16]);
    c.vu.vf[16] = lq(0x10);
    c.vu.vf[31] = lq(0x30);
    ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
    ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    xform(c.vu, 4, 16, 16);
    c.stq(a2, c.vu.vf[16]);
    ok = 1;
L193360:
    v0 = rd32(c.ram, a1 + 0x5C);
L193364:
    t0 -= 1;
    v0 |= ok;
    wr32(c.ram, a1 + 0x5C, v0);
    if (s32(t0) > 0) {
        a1 += 0x60;
        goto L192EE8;
    }
    v1 = t2; // 0x1915B8's delay slot
    goto L19338C;
L193380:
    t2 = v1 - 1;
    t1 = v0 + 8;
    v1 = t2;
L19338C:
    if (s32(v1) > 0) {
        v0 = t1;
        goto L192ED0;
    }
    a1 = t5; // 0x1915D4's delay slot
}

// ---------------------------------------------------------------- the tail (0x1935A4)
// Both lists' +0x10 quads go to zero, the director chain fills them, every +0x10 vector is
// normalised, and the second source list is transformed into the first list's +0x10 (§7).
void tail(Ctx& c, u32 t4) {
    if (c.quick) {
        Quick(c, t4).normals(t4);
    } else {
        for (s32 n = s32(rd32(c.ram, t4 + 0x0C)), a0 = rd32(c.ram, t4 + 0x18); n > 0; n--, a0 += 0x60)
            c.stq(a0 + 0x10, kZeros);
        for (s32 n = s32(rd32(c.ram, t4 + 0x1C)), a0 = rd32(c.ram, t4 + 0x24); n > 0; n--, a0 += 0x60)
            c.stq(a0 + 0x10, kZeros);

        u32 a0 = rd32(c.ram, t4 + 0x38); // the director chain
        u32 v0 = 0, v1 = 0, a1 = 0;
        u32 a2 = 0;
        for (;;) {
            const u32 b2 = rd8(c.ram, a0 + 2); // lb, sign extended: sltiu < 1 is true only for zero
            a1 = (b2 < 1) ? 1u : 0u;           // sltiu $a1, $v0, 1
            a2 = rd8(c.ram, a0 + 3);           // lb $a2, 0x3($a0)
            u32 p = 0, q = 0;
            {
                p = rd32(c.ram, a0 + 0x08); q = rd32(c.ram, a0 + 0x04);
                if (a1 == 0) {
                    // 0x193638
                    c.vu.vf[30] = c.ldq(p);
                    c.vu.vf[31] = c.ldq(q);
                    c.vu.vf[1] = c.ldq(q + 0x10);
                    c.vu.vf[2] = c.ldq(p + 0x10);
                    ar(c.vu, kSub, 0xF, c.vu.vf[31], c.vu.vf[30], false, 21);
                } else {
                    // 0x19360C
                    c.vu.vf[31] = c.ldq(p);
                    c.vu.vf[30] = c.ldq(q);
                    c.vu.vf[1] = c.ldq(q + 0x10);
                    c.vu.vf[2] = c.ldq(p + 0x10);
                    ar(c.vu, kSub, 0xF, c.vu.vf[30], c.vu.vf[31], false, 20);
                }
            }
            v1 = s32(s16(rd16(c.ram, a0))) - 2;
            a0 += 0xC; // 0x193668, the blez's delay slot
            if (v1 > 0) {
            L193670:
                v0 = rd32(c.ram, a0);
                if (a1 == 0) {
                    c.vu.vf[31] = c.ldq(v0);
                    a1 = 1;
                    ar(c.vu, kSub, 0xF, c.vu.vf[30], c.vu.vf[31], false, 20);
                } else {
                    c.vu.vf[30] = c.ldq(v0);
                    a1 = 0;
                    ar(c.vu, kSub, 0xF, c.vu.vf[31], c.vu.vf[30], false, 21);
                }
                c.vu.vf[3] = c.ldq(v0 + 0x10);
                opmula(c.vu, 20, 21);
                opmsub(c.vu, 21, 20, 16);
                ar(c.vu, kAdd, 0xF, c.vu.vf[1], c.vu.vf[16], false, 17);
                ar(c.vu, kAdd, 0xF, c.vu.vf[2], c.vu.vf[16], false, 1);
                ar(c.vu, kAdd, 0xF, c.vu.vf[3], c.vu.vf[16], false, 2);
                c.stq(rd32(c.ram, a0 - 0x08) + 0x10, c.vu.vf[17]);
                v1 -= 1;
                a0 += 4; // 0x1936C8, the bgtz's delay slot: runs either way
                if (v1 > 0)
                    goto L193670;
            }
        L1936CC:
            c.stq(rd32(c.ram, a0 - 0x08) + 0x10, c.vu.vf[1]);
            c.stq(rd32(c.ram, a0 - 0x04) + 0x10, c.vu.vf[2]);
            if (a2 != 0)
                break; // 0x1936E4's beql: the chain ends on a non-zero third byte
        }

        // 0x1936EC and 0x193744: the +0x10 vector of every entry of both lists, normalised.
        for (int which = 0; which < 2; which++) {
            const s32 n = s32(rd32(c.ram, t4 + (which ? 0x1C : 0x0C)));
            u32 a = rd32(c.ram, t4 + (which ? 0x24 : 0x18));
            for (s32 i = 0; i < n; i++, a += 0x60) {
                c.f[3] = kOne;
                c.f[2] = rd32(c.ram, a + 0x10);
                c.f[1] = rd32(c.ram, a + 0x14);
                c.f[0] = rd32(c.ram, a + 0x18);
                c.f[2] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
                c.f[2] = ee::rsqrt(c.f[3], c.f[2]);
                c.vu.vf[16] = c.ldq(a + 0x10);
                ar(c.vu, kSub, 0x1, c.vu.vf[0], c.vu.vf[0], false, 16); // vsub.w: zero the w lane
                c.qmtc2(c.f[2]);
                ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
                c.stq(a + 0x10, c.vu.vf[16]);
            }
        }

    }

    // 0x19379C: the second source list into the first list's +0x10.
    {
        u32 a1 = rd32(c.ram, t4 + 0x18), v1 = rd32(c.ram, t4 + 0x14);
        for (u32 i = 0; i < 4; i++)
            c.vu.vf[4 + i] = std::to_array(c.given.bone[u32(i)].v);
        for (s32 n = s32(rd32(c.ram, t4 + 0x0C)); n > 0; n--, a1 += 0x60, v1 += 0x10) {
            c.vu.vf[16] = c.ldq(v1);
            xform(c.vu, 4, 16, 16);
            c.stq(a1 + 0x10, c.vu.vf[16]);
        }
    }
}

// ---------------------------------------------------------------- the routine (0x18FD30)
// The entry, the two list transforms, the big-list dispatch and stage 4. The labels are the
// original's addresses; t4 is the block, and the scr quads stand for the routine's own stack frame.
void rig_builder_body(Ctx& c, u32 t4) {
    u32 v0 = 0, v1 = 0, a0 = 0, a1 = 0, a2 = 0, a3 = 0, t0 = 0, t3 = 0, t5 = 0;
    // 0x18FD38: the first source list through the block's matrix.
    v1 = rd32(c.ram, t4 + 0x18);
    a2 = rd32(c.ram, t4 + 0x10);
    for (int i = 0; i < 4; i++)
        c.vu.vf[4 + i] = std::to_array(c.given.bone[u32(i)].v);
    a0 = rd32(c.ram, t4 + 0x0C);
    if (s32(a0) > 0) {
    L18FD60:
        c.vu.vf[16] = c.ldq(a2);
        xform(c.vu, 4, 16, 16);
        c.stq(v1, c.vu.vf[16]);
        const V q = c.ldq(v1);
        c.stq(v1 + 0x20, kZeros);
        a0 -= 1;
        c.stq(v1 + 0x40, q);
        a2 += 0x10;
        c.stq(v1 + 0x30, q);
        if (s32(a0) > 0) {
            v1 += 0x60;
            goto L18FD60;
        }
    }
    v0 = rd8(c.ram, t4); // 0x18FD9C: the block's skip flag
    if (v0 != 0) {
        // 0x18FDA8: the second source list, and nothing else: the tail still runs.
        v1 = rd32(c.ram, t4 + 0x24);
        a1 = rd32(c.ram, t4 + 0x20);
        for (int i = 0; i < 4; i++)
            c.vu.vf[4 + i] = std::to_array(c.given.bone[u32(i)].v);
        a0 = rd32(c.ram, t4 + 0x1C);
        if (s32(a0) > 0) {
        L18FDD0:
            c.vu.vf[16] = c.ldq(a1);
            xform(c.vu, 4, 16, 16);
            c.stq(v1, c.vu.vf[16]);
            const V q = c.ldq(v1);
            c.stq(v1 + 0x20, kZeros);
            a0 -= 1;
            c.stq(v1 + 0x40, q);
            a1 += 0x10;
            c.stq(v1 + 0x30, q);
            if (s32(a0) > 0) {
                v1 += 0x60;
                goto L18FDD0;
            }
        }
        wr8(c.ram, t4, 0); // 0x18FE10, the branch's delay slot
        tail(c, t4);
        return;
    }
    // 0x18FE14: every list-2 bone copies +0x00 onto +0x30 and starts with a clear flag.
    a0 = rd32(c.ram, t4 + 0x1C);
    if (s32(a0) > 0) {
        v1 = rd32(c.ram, t4 + 0x24);
    L18FE20:
        c.stq(v1 + 0x30, c.ldq(v1));
        a0 -= 1;
        wr32(c.ram, v1 + 0x5C, 0);
        v1 += 0x60;
        if (s32(a0) > 0)
            goto L18FE20;
    }
    // 0x18FE3C: the big list, one kind handler per entry.
    v0 = rd32(c.ram, t4 + 0x30);
    c.f[11] = 0x42C80000u; // 100.0
    a2 = rd32(c.ram, v0 + 0x00);
    c.f[14] = 0;
    if (s32(a2) <= 0)
        goto L1915EC;
    t0 = v0 + 0x04;
    c.f[13] = kOne;
    c.f[12] = 0;
L18FE68:
    a3 = rd32(c.ram, t0);        // this entry
    a0 = rd32(c.ram, a3 + 0x00); // and its object
    if (a0 == 0) {
        t5 = a2 - 1;
        t3 = t0 + 4;
        goto L1915E0;
    }
    for (int i = 0; i < 4; i++)
        c.vu.vf[4 + i] = c.ldq(a0 + 0x20 + 0x10 * u32(i));
    for (int i = 0; i < 4; i++)
        c.vu.vf[8 + i] = c.ldq(a0 + 0x60 + 0x10 * u32(i));
    for (int i = 0; i < 4; i++)
        c.vu.vf[12 + i] = c.ldq(a0 + 0xA0 + 0x10 * u32(i));
    c.vu.vf[20] = c.ldq(a0 + 0x10);
    c.vu.vf[21] = c.ldq(a0 + 0x00);
    v1 = rd32(c.ram, a0 + 0x124); // the kind
    if (v1 == 1)
        kind1(c, a3, a2, t0, t3, t5);
    else if (v1 >= 2) {
        if (v1 == 2)
            kind2(c, a3, a2, t0, t3, t5);
        else if (v1 == 3)
            kind3(c, a3, a2, t0, t3, t5);
        else {
            t5 = a2 - 1;
            t3 = t0 + 4;
        }
    } else if (v1 == 0)
        kind0(c, a3, a2, t0, t3, t5);
    else {
        t5 = a2 - 1;
        t3 = t0 + 4;
    }
L1915E0:
    a2 = t5;
    t0 = t3;
    if (s32(a2) > 0)
        goto L18FE68;
L1915EC:
    stage4(c, t4);
}

} // namespace

void rig_builder(std::span<u8> ram, u32 block, u32 a1) {
    const u32 at = rd32(ram, block + 0x34) & ~15u;
    rig_builder(ram, block, RigGiven::of(ram, block, a1, vec::load_m(ByteSpan(ram), at), vec::load_m(ByteSpan(ram), at + 0x40)));
}
void rig_builder(std::span<u8> ram, u32 block, const RigGiven& given) {
    Ctx c{ram, {}, {}, 0, {}, given, !exact_picture};
    c.vu.quick = c.quick;
    rig_builder_body(c, block);
}

} // namespace t4r::fight
