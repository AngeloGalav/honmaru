// The rig builder, ported from docs/specs/rig_builder.md (0x18FD30). The routine is VU0 macro code
// with FPU scalar glue: the Vu below mirrors the interpreter's VU0 (tools/diffharness/ee_vu0.cpp)
// lane for lane, including the MAC flags the two cfc2 reads test, and every float step goes through
// the PS2 model. The builder's own stack slots (sp+0x00..0x4F) are the scr quads: nothing outside
// the routine reads them, so they need no RAM.

#include "fight/rig_builder.h"

#include <array>
#include <cstring>

#include "base/ee_float.h"
#include "fight/vec4.h"

namespace t4r::fight {

namespace {

using V = std::array<u32, 4>;

constexpr u32 kOne = 0x3F800000u;
constexpr u32 kHalf = 0x3F000000u;
constexpr V kZeros = {0u, 0u, 0u, 0u}; // what `por $rt, $zero, $zero` puts in a quad

// ---------------------------------------------------------------- the VU0 register file
// The same model as the interpreter's: dest-masked lane arithmetic that sets the MAC flags from the
// lanes it wrote, the 24-bit VCLIPw history, and the ACC. Only the forms the routine uses.

struct Vu {
    V vf[32]{};
    V acc{};
    u32 mac = 0;
    u32 clip = 0;
    Vu() { vf[0][3] = 0x3F800000u; } // the interpreter's reset: vf0.w is 1.0, the clip threshold
};

enum K { kAdd, kSub, kMul, kMadd, kMsub, kMax, kMini };

V bc(const V& t, int lane) { return {t[lane], t[lane], t[lane], t[lane]}; }

// The interpreter's arith(): every masked lane first, then the MAC flags, then the write-back. Two places read a flag, and only what comes
// just before them needs this one; the rest goes by ar(), the same numbers without the flags.
void ar_flags(Vu& u, K k, u32 d, const V& s, const V& t, bool to_acc, u32 fd) {
    V res{};
    u32 mac = 0;
    for (int i = 0; i < 4; i++) {
        if (!((d >> (3 - i)) & 1))
            continue;
        ee::Flags f;
        u32 r = 0;
        switch (k) {
        case kAdd: r = ee::add(s[i], t[i], ee::Round::Chop, &f); break;
        case kSub: r = ee::sub(s[i], t[i], ee::Round::Chop, &f); break;
        case kMul: r = ee::mul(s[i], t[i], &f); break;
        case kMadd: r = ee::madd(u.acc[i], s[i], t[i], &f); break;
        case kMsub: r = ee::msub(u.acc[i], s[i], t[i], &f); break;
        case kMax: r = ee::max(s[i], t[i]); break;
        case kMini: r = ee::min(s[i], t[i]); break;
        }
        res[i] = r;
        const int bit = 3 - i;
        if (f.overflow) mac |= 1u << bit;
        if (f.underflow) mac |= 1u << (4 + bit);
        if (r & 0x80000000u) mac |= 1u << (8 + bit);
        if ((r & 0x7FFFFFFFu) == 0) mac |= 1u << (12 + bit);
    }
    if (k != kMax && k != kMini)
        u.mac = mac;
    for (int i = 0; i < 4; i++) {
        if (!((d >> (3 - i)) & 1))
            continue;
        if (to_acc)
            u.acc[i] = res[i];
        else if (fd)
            u.vf[fd][i] = res[i];
    }
}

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

// vmulax.xyzw/vmadday.xyzw/vmaddaz.xyzw/vmaddw.xyzw: the row-major product of the matrix in
// vf[m..m+3] with the point in vf[p], into vf[fd].
void xform(Vu& u, u32 m, u32 p, u32 fd) { // nothing reads the ACC it would leave: every sum starts its own
    static_assert(sizeof(V) == sizeof(vec::V4));
    vec::Mat rows;
    vec::V4 at;
    std::memcpy(&rows, &u.vf[m], sizeof rows);
    std::memcpy(&at, &u.vf[p], sizeof at);
    const vec::V4 r = vec::vec_mat(rows, at);
    std::memcpy(&u.vf[fd], &r, sizeof r);
}
void xform_flags(Vu& u, u32 m, u32 p, u32 fd) {
    ar(u, kMul, 0xF, u.vf[m], bc(u.vf[p], 0), true, 0);
    ar(u, kMadd, 0xF, u.vf[m + 1], bc(u.vf[p], 1), true, 0);
    ar(u, kMadd, 0xF, u.vf[m + 2], bc(u.vf[p], 2), true, 0);
    ar_flags(u, kMadd, 0xF, u.vf[m + 3], bc(u.vf[p], 3), false, fd);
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
    u32 frame = 0; // u32 block+0x34: the matrix at +0x00, its rigid inverse at +0x40
    u32 cam = 0;   // the builder's a1: the camera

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
    c.facc = ee::mul(a0, b0);
    c.facc = ee::madd(c.facc, a1, b1);
    return ee::madd(c.facc, a2, b2);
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
        c.f[6] = ee::div(c.f[7], c.f[6]);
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
    c.f[1] = ee::div(c.f[6], c.f[2]);
    if (ee::compare(c.f[7], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[9]); // -0: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[9]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[1] = ee::sqrt(c.f[1]);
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
    c.f[8] = ee::rsqrt(c.f[0], c.f[6]);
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
    c.f[0] = ee::sqrt(c.f[8]); // 0x1901D0
    ok = 0;                    // 0x1901E0, the bc1t's delay slot
    if (ee::compare(c.f[8], c.f[9]) <= 0)
        goto L190344; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[7] = ee::neg(c.f[7]);
    c.vu.vf[16] = c.scr[0];
    c.scr[4] = c.vu.vf[17];
    c.f[7] = ee::sub(c.f[7], c.f[0]);
    c.f[7] = ee::div(c.f[7], c.f[6]);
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
    c.f[6] = ee::div(c.f[7], c.f[6]);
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
    c.f[7] = ee::div(c.f[6], c.f[0]);
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.f[6] = ee::sqrt(c.f[7]); // 0x1902F0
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
    c.f[5] = ee::div(c.f[5], c.f[4]);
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
    c.f[3] = ee::div(c.f[4], c.f[2]); // 0x1904C0, both paths
    c.stf(0x34, c.f[6]); // 0x1904D0, the bc1f's delay slot, always runs
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[4] = ee::sqrt(c.f[3]); // 0x1904DC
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
    c.f[6] = ee::div(c.f[4], c.f[8]); // 0x1905A0, both paths
    if (ee::compare(c.f[9], c.f[3]) < 0) {
        c.f[0] = ee::neg(c.f[9]);
        c.f[3] = ee::mul(c.f[5], c.f[0]);
        a0 = 0;
    } else {
        c.f[3] = ee::mul(c.f[5], c.f[9]);
        a0 = 1;
    }
    c.f[6] = ee::sqrt(c.f[6]); // 0x1905C8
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
        c.f[4] = ee::div(c.f[3], c.f[4]);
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
    c.f[6] = ee::div(c.f[4], c.f[1]); // 0x190720, both paths
    if (ee::compare(c.f[3], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[9]); // -0: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[9]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[6] = ee::sqrt(c.f[6]); // 0x190754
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
    c.f[6] = ee::rsqrt(c.f[2], c.f[4]);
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
    c.f[2] = ee::sqrt(c.f[6]); // 0x19084C
    ok = 0; // 0x19085C, the bc1tl's delay slot
    if (ee::compare(c.f[6], c.f[0]) <= 0)
        goto L1909B0; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[3] = ee::neg(c.f[3]);
    c.vu.vf[16] = lq(0x00);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    c.f[3] = ee::sub(c.f[3], c.f[2]);
    c.f[3] = ee::div(c.f[3], c.f[4]);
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
    c.f[4] = ee::div(c.f[3], c.f[4]);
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
    c.f[3] = ee::div(c.f[4], c.f[2]); // 0x190944, both paths
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[4] = ee::sqrt(c.f[3]); // 0x19095C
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
        c.f[5] = ee::sqrt(c.f[5]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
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
            c.f[2] = ee::div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x00);
            c.f[0] = c.sf(0x20);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = ee::div(c.f[3], c.f[0]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
        c.stf(0x30, c.f[6]); // 0x190E30, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = ee::sqrt(c.f[5]); // 0x190E3C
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
            c.f[2] = ee::div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x04);
            c.f[0] = c.sf(0x24);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = ee::div(c.f[3], c.f[0]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
        c.stf(0x34, c.f[6]); // 0x190F3C, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = ee::sqrt(c.f[5]); // 0x190F48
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
            c.f[2] = ee::div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x08);
            c.f[0] = c.sf(0x28);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = ee::div(c.f[3], c.f[0]);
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
        c.f[5] = ee::div(c.f[4], c.f[1]);
        c.stf(0x38, c.f[6]); // 0x191048, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[1]) < 0) {
            c.f[4] = ee::sqrt(c.f[5]); // 0x191054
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
        c.f[6] = ee::div(c.f[7], c.f[6]);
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
    c.f[1] = ee::div(c.f[6], c.f[2]);
    if (ee::compare(c.f[7], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[9]); // -0: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[9]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[1] = ee::sqrt(c.f[1]); // 0x19131C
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
    c.f[8] = ee::rsqrt(c.f[0], c.f[6]);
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
    c.f[0] = ee::sqrt(c.f[8]); // 0x191418
    ok = 0; // 0x191428, the bc1tl's delay slot
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L19159C; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[7] = ee::neg(c.f[7]);
    c.vu.vf[16] = lq(0x00);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    c.f[7] = ee::sub(c.f[7], c.f[0]);
    c.f[7] = ee::div(c.f[7], c.f[6]);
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
    c.f[6] = ee::div(c.f[7], c.f[6]);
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
    c.f[7] = ee::div(c.f[6], c.f[0]); // 0x191530, both paths
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.f[6] = ee::sqrt(c.f[7]); // 0x191548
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
void stage4(Ctx& c, u32 t4) {
    u32 v0 = 0, v1 = 0, a0 = 0, a1 = 0, a2 = 0, a3 = 0, t0 = 0, t1 = 0, t2 = 0, t3 = 0, t5 = 0;
    u32 fb = 0;
    // 0x1915EC: every list-2 bone is pulled out to [bone+0x54] of its own length.
    fb = rd32(c.ram, t4 + 0x04);
    a2 = rd32(c.ram, t4 + 0x1C);
    c.f[3] = rd32(c.ram, fb + 0x14);
    if (s32(a2) <= 0)
        goto L19168C;
    a0 = rd32(c.ram, t4 + 0x24);
L191600:
    v1 = rd32(c.ram, a0 + 0x50);
    c.stq(a0 + 0x30, c.ldq(a0));
    c.vu.vf[16] = c.ldq(v1);
    c.vu.vf[31] = c.ldq(a0);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.scr[0] = c.vu.vf[16];
    c.f[1] = c.sf(0x00);
    c.f[2] = c.sf(0x04);
    c.f[0] = c.sf(0x08);
    c.f[1] = dot3(c, c.f[1], c.f[1], c.f[2], c.f[2], c.f[0], c.f[0]);
    c.f[1] = ee::sqrt(c.f[1]); // 0x191634
    c.f[0] = rd32(c.ram, a0 + 0x54);
    if (ee::compare(c.f[0], c.f[1]) < 0) {
        c.f[0] = ee::sub(c.f[1], c.f[0]);
        c.f[0] = ee::div(c.f[0], c.f[1]);
        c.f[0] = ee::mul(c.f[0], c.f[3]);
        c.vu.vf[16] = c.ldq(a0);
        c.qmtc2(c.f[0]);
        c.vu.vf[31] = c.scr[0];
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(a0, c.vu.vf[16]);
    }
    a2 -= 1;
    if (s32(a2) > 0) {
        a0 += 0x60;
        goto L191600;
    }
L19168C:
    // 0x19168C: scr[0] = the camera position · float[block+0x38], and every +0x40 starts at zero.
    fb = rd32(c.ram, t4 + 0x04);
    c.f[0] = rd32(c.ram, fb + 0x38);
    c.vu.vf[16] = c.ldq(c.cam);
    c.qmtc2(c.f[0]);
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.scr[0] = c.vu.vf[16];
    a2 = rd32(c.ram, t4 + 0x1C);
    if (s32(a2) > 0) {
        a1 = rd32(c.ram, t4 + 0x24);
    L1916B0:
        a2 -= 1;
        c.stq(a1 + 0x40, V{0, 0, 0, 0});
        a1 += 0x60;
        if (s32(a2) > 0)
            goto L1916B0;
    }
L1916CC:
    // 0x1916CC: the pair list. Each pair's two +0x40 quads move apart along their own difference.
    fb = rd32(c.ram, t4 + 0x04);
    a2 = rd32(c.ram, t4 + 0x28);
    t3 = rd32(c.ram, t4 + 0x2C);
    c.f[9] = rd32(c.ram, fb + 0x08);
    c.f[10] = rd32(c.ram, fb + 0x0C); // 0x1916E0, the branch's delay slot
    if (s32(a2) <= 0)
        goto L1918D8;
L1916E4:
    a3 = 0x10; // scr[1]
    t1 = rd32(c.ram, t3 + 0x00);
    t2 = rd32(c.ram, t3 + 0x04);
    c.vu.vf[16] = c.ldq(t2);
    c.vu.vf[31] = c.ldq(t1);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.scr[1] = c.vu.vf[16];
    c.f[7] = c.sf(0x10);
    c.f[6] = c.sf(0x14);
    c.f[5] = c.sf(0x18);
    c.f[4] = dot3(c, c.f[7], c.f[7], c.f[6], c.f[6], c.f[5], c.f[5]); // |d|²
    c.f[8] = 0;
    if (ee::compare(c.f[8], c.f[4]) < 0) {
        a0 = t2 + 0x10;
        c.f[2] = rd32(c.ram, t2 + 0x10);
        c.f[1] = rd32(c.ram, a0 + 0x04);
        c.f[0] = rd32(c.ram, a0 + 0x08);
        c.f[2] = dot3(c, c.f[2], c.f[7], c.f[1], c.f[6], c.f[0], c.f[5]);
        v1 = t1 + 0x10;
        c.f[1] = rd32(c.ram, t1 + 0x10);
        c.f[3] = rd32(c.ram, v1 + 0x04);
        c.f[0] = rd32(c.ram, v1 + 0x08);
        c.f[1] = dot3(c, c.f[1], c.f[7], c.f[3], c.f[6], c.f[0], c.f[5]);
        c.f[2] = ee::add(c.f[2], c.f[1]);
        t0 = t1 + 0x40;
        c.f[2] = ee::mul(c.f[2], c.f[10]);
        c.f[2] = ee::div(c.f[2], c.f[4]);
        c.vu.vf[16] = c.ldq(t0);
        c.qmtc2(c.f[2]);
        c.vu.vf[31] = c.ldq(v1);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(t0, c.vu.vf[16]);
        a1 = t2 + 0x40;
        c.vu.vf[16] = c.ldq(a1);
        c.qmtc2(c.f[2]);
        c.vu.vf[31] = c.ldq(a0);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(a1, c.vu.vf[16]);
        c.f[0] = rd32(c.ram, t3 + 0x08);
        c.f[4] = ee::rsqrt(c.f[0], c.f[4]);
        c.f[0] = kOne;
        if (ee::compare(c.f[0], c.f[4]) < 0) {
            // 0x1917D8's bc1fl not taken: subtract from the global and test the sign.
            c.f[0] = rd32(c.ram, 0x3557F4); // the gp-relative global
            c.f[4] = ee::sub(c.f[0], c.f[4]);
            if (ee::compare(c.f[8], c.f[4]) <= 0) { // 0x1917F0's bc1tl skips the push
                a2 -= 1; // 0x1917F4, the bc1tl's delay slot
                goto L1918CC;
            }
        } else {
            c.f[4] = ee::sub(c.f[0], c.f[4]); // 0x1917DC, the bc1fl's delay slot
        }
        { // 0x1917F8: the push.
            c.f[0] = kHalf;
            a0 = rd32(c.ram, t2 + 0x5C);
            c.f[0] = ee::mul(c.f[9], c.f[0]);
            c.f[4] = ee::mul(c.f[4], c.f[0]); // 0x19180C, the beqz's delay slot
            v0 = rd32(c.ram, t1 + 0x5C);
            if (a0 == 0 && v0 != 0)
                goto L19185C; // only the second bone of the pair moves
            if (a0 != 0 && v0 == 0)
                goto L19181C; // only the first one moves
            // 0x191888: both or neither flagged, half the push on each.
            c.vu.vf[16] = c.ldq(t0);
            c.qmtc2(c.f[4]);
            c.vu.vf[31] = c.scr[1];
            ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
            ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
            c.stq(t0, c.vu.vf[16]);
            c.vu.vf[16] = c.ldq(a1);
            c.qmtc2(c.f[4]);
            c.vu.vf[31] = c.scr[1];
            ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
            ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
            c.stq(a1, c.vu.vf[16]);
            goto L1918C8;
        L19181C:
            // 0x19181C: the whole push onto the first bone.
            c.f[0] = ee::add(c.f[4], c.f[4]);
            c.vu.vf[16] = c.ldq(t0);
            c.qmtc2(c.f[0]);
            c.vu.vf[31] = c.scr[1];
            ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
            ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
            c.stq(t0, c.vu.vf[16]);
            goto L1918C8;
        L19185C:
            // 0x19185C: the whole push onto the second bone.
            c.f[0] = ee::add(c.f[4], c.f[4]);
            c.vu.vf[16] = c.ldq(a1);
            c.qmtc2(c.f[0]);
            c.vu.vf[31] = c.scr[1];
            ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
            ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
            c.stq(a1, c.vu.vf[16]);
            goto L1918C8;
        }
    }
L1918C8:
    a2 -= 1;
L1918CC:
    if (s32(a2) > 0) {
        t3 += 0x10;
        goto L1916E4;
    }
L1918D4:
    fb = rd32(c.ram, t4 + 0x04);
L1918D8:
    // 0x1918D8: the +0x10 vector scales the +0x20 and +0x40 quads and folds into +0x40.
    c.f[0] = rd32(c.ram, fb + 0x04);
    a2 = rd32(c.ram, t4 + 0x1C);
    c.f[10] = ee::add(c.f[0], c.f[0]);
    c.f[7] = rd32(c.ram, fb + 0x00);
    a1 = rd32(c.ram, t4 + 0x24);
    c.f[9] = rd32(c.ram, fb + 0x10); // 0x1918F0, the branch's delay slot
    if (s32(a2) > 0) {
        a3 = 0x10;
    L1918F8:
        v0 = a1 + 0x10; // 0x1918F8, the loop head: the +0x10 vector is re-read per bone
        v1 = a3;
    L191900:
        c.f[6] = rd32(c.ram, v0 + 0x04);
        c.f[5] = rd32(c.ram, v0 + 0x08);
        c.f[4] = rd32(c.ram, a1 + 0x10);
        c.f[3] = dot3(c, c.f[4], c.f[4], c.f[6], c.f[6], c.f[5], c.f[5]);
        c.f[0] = 0;
        if (ee::compare(c.f[3], c.f[0]) != 0) {
            c.f[1] = c.sf(0x00); // 0x191928, the bc1f's delay slot
            c.f[2] = c.sf(0x04);
            c.f[0] = c.sf(0x08);
            c.f[1] = dot3(c, c.f[1], c.f[4], c.f[2], c.f[6], c.f[0], c.f[5]);
            c.f[3] = ee::div(c.f[1], c.f[3]);
            c.vu.vf[16] = c.ldq(v0);
            c.qmtc2(c.f[3]);
            ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
            c.scr[1] = c.vu.vf[16];
        } else {
            c.scr[1] = c.scr[0]; // 0x19192C: the copy through the GPR pair
        }
        v0 = a1 + 0x20;
        c.vu.vf[16] = c.scr[1];
        c.qmtc2(c.f[9]);
        c.vu.vf[31] = c.ldq(v0);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(v0, c.vu.vf[16]);
        a0 = a1 + 0x40;
        c.vu.vf[16] = c.ldq(v0);
        c.qmtc2(c.f[10]);
        c.vu.vf[31] = c.ldq(a0);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(v0, c.vu.vf[16]); // 0x1919A0 stores into +0x20, not +0x40
        c.f[0] = rd32(c.ram, a1 + 0x24);
        c.f[0] = ee::add(c.f[0], c.f[7]);
        wr32(c.ram, a1 + 0x24, c.f[0]);
        c.vu.vf[16] = c.ldq(a1);
        c.vu.vf[31] = c.ldq(v0);
        ar(c.vu, kAdd, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
        c.stq(a0, c.vu.vf[16]);
        a2 -= 1;
        if (s32(a2) > 0) {
            a1 += 0x60;
            goto L1918F8;
        }
    }
L1919CC:
    // 0x1919CC: list 1 copies +0x00 onto +0x40.
    a2 = rd32(c.ram, t4 + 0x0C);
    if (s32(a2) > 0) {
        a1 = rd32(c.ram, t4 + 0x18);
    L1919D8:
        c.stq(a1 + 0x40, c.ldq(a1));
        a2 -= 1;
        a1 += 0x60;
        if (s32(a2) > 0)
            goto L1919D8;
    }
L1919F4:
    // 0x1919F4: the frame matrix at [block+0x34] and its rigid inverse at +0x40 (§7 of the spec).
    v1 = rd32(c.ram, t4 + 0x24);
    v0 = c.frame;
    for (int i = 0; i < 4; i++)
        c.vu.vf[4 + i] = c.ldq(v0 + 0x10 * u32(i));
    v0 += 0x40;
    for (int i = 0; i < 4; i++)
        c.vu.vf[12 + i] = c.ldq(v0 + 0x10 * u32(i));
    v0 = rd32(c.ram, t4 + 0x1C);
    a2 = v0;
    if (s32(v0) <= 0)
        goto L191BD0;
    a3 = 0x10;
L191A38:
fb = rd32(c.ram, t4 + 0x04);
    t0 = a1 + 0x40;
    v0 = a1 + 0x30;
    c.f[6] = rd32(c.ram, fb + 0x1C);
    c.f[0] = rd32(c.ram, fb + 0x18);
    c.vu.vf[17] = c.ldq(a1 + 0x30);
    c.vu.vf[18] = c.ldq(a1 + 0x40);
    xform(c.vu, 12, 17, 17);
    xform_flags(c.vu, 12, 18, 18);
    c.scr[1] = c.vu.vf[17];
    c.scr[0] = c.vu.vf[18];
    if ((((c.vu.mac >> 6) & 1) ^ 1) != 0) { // 0x191A80: cfc2 vi17, bit 6
        a2 -= 1;
        goto L191BC4;
    }
    v1 = 0x20;
    c.vu.vf[16] = c.scr[0];
    c.vu.vf[31] = c.scr[1];
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.scr[2] = c.vu.vf[16];
    c.f[5] = c.sf(0x24);
    c.f[4] = c.sf(0x20);
    c.f[1] = ee::mul(c.f[5], c.f[5]);
    c.facc = ee::mul(c.f[4], c.f[4]);
    c.f[2] = c.sf(0x28);
    c.f[3] = ee::madd(c.facc, c.f[2], c.f[2]); // x² + z²
    c.f[1] = ee::mul(c.f[1], c.f[0]);          // y² · float[block+0x18]
    c.stf(0x3C, 0);
    c.f[0] = ee::mul(c.f[5], c.f[6]);
    c.stf(0x34, c.f[0]); // 0x191AE0, the bc1f's delay slot
    if (ee::compare(c.f[1], c.f[3]) < 0) {
        c.f[0] = ee::div(c.f[1], c.f[3]);
        c.f[1] = kOne;
        c.f[1] = ee::sub(c.f[1], c.f[0]);
        c.f[2] = ee::mul(c.f[2], c.f[1]);
        c.f[0] = ee::mul(c.f[4], c.f[1]);
        c.stf(0x38, c.f[2]);
        c.stf(0x30, c.f[0]); // 0x191B10, the b's delay slot
    } else {
        c.stf(0x38, 0);
        c.stf(0x30, 0);
    }
    c.f[0] = c.sf(0x14);
    c.f[1] = 0;
    if (ee::compare(c.f[0], c.f[1]) > 0) {
        // 0x191B34: scr[1].y is positive, the flattened scr[3] is added on.
        c.f[0] = c.sf(0x34);
        if (ee::compare(c.f[0], c.f[1]) < 0) {
            c.f[0] = ee::neg(c.f[0]);
            c.stf(0x34, c.f[0]);
        }
        c.vu.vf[16] = c.scr[1];
        c.vu.vf[31] = c.scr[3];
        ar_flags(c.vu, kAdd, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
        c.scr[0] = c.vu.vf[16];
        if ((c.vu.mac & 0x40) == 0)
            goto L191BAC; // 0x191B64: the ACC kept scr[1].y, nothing to undo
        c.stf(0x04, c.f[1]);
        c.vu.vf[16] = c.scr[0];
        c.vu.vf[31] = c.scr[3];
        c.qmtc2(c.f[1]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    } else {
        // 0x191B78: scr[1].y is not positive, scr[3] goes back down to scr[2].
        v0 = 0x30;
        c.vu.vf[16] = c.scr[3];
        c.vu.vf[31] = c.scr[2];
        ar(c.vu, kSub, 0xE, c.vu.vf[16], c.vu.vf[31], false, 16);
        c.f[0] = c.sf(0x04);
        c.f[1] = ee::div(c.f[0], c.f[5]);
        c.scr[3] = c.vu.vf[16];
        c.vu.vf[16] = c.scr[0];
        c.vu.vf[31] = c.scr[3];
        c.qmtc2(c.f[1]);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
    }
L191BAC:
    xform(c.vu, 4, 16, 16);
    c.stq(t0, c.vu.vf[16]);
L191BC4:
    a2 -= 1;
    if (s32(a2) > 0) {
        a1 += 0x60;
        goto L191A38;
    }
L191BD0:
    // 0x191BD0: every list-2 flag word starts over.
    v1 = rd32(c.ram, t4 + 0x24); // 0x191BCC
    v0 = rd32(c.ram, t4 + 0x1C);
    if (s32(v0) > 0) {
    L191BE0:
        wr32(c.ram, v1 + 0x5C, 0);
        v0 -= 1;
        v1 += 0x60;
        if (s32(v0) > 0)
            goto L191BE0;
    }
    // 0x191BFC: the big list again, with the clone handlers.
    v0 = rd32(c.ram, t4 + 0x30);
    fb = rd32(c.ram, t4 + 0x04);
    a1 = rd32(c.ram, v0 + 0x00);
    a3 = v0 + 0x04;
    c.f[10] = rd32(c.ram, fb + 0x1C);
    if (s32(a1) <= 0)
        goto L1933B0;
    c.f[11] = rd32(c.ram, fb + 0x18); // 0x191C14, the branch's delay slot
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
    // 0x1933B0: the +0x20 quads start over, then the pair list pushes them apart.
    a2 = rd32(c.ram, t4 + 0x1C);
    if (s32(a2) > 0) {
        a1 = rd32(c.ram, t4 + 0x24);
    L1933C0:
        a2 -= 1;
        c.stq(a1 + 0x20, V{0, 0, 0, 0});
        a1 += 0x60;
        if (s32(a2) > 0)
            goto L1933C0;
    }
    fb = rd32(c.ram, t4 + 0x04);
    a2 = rd32(c.ram, t4 + 0x28);
    c.f[3] = rd32(c.ram, fb + 0x08);
    if (s32(a2) <= 0)
        goto L193534;
    a3 = rd32(c.ram, t4 + 0x2C);
    c.f[6] = 0;
    c.f[5] = kOne;
    c.f[4] = kHalf;
L193408:
    a1 = rd32(c.ram, a3 + 0x00);
    a0 = rd32(c.ram, a3 + 0x04);
    v1 = a1 + 0x40;
    v0 = a0 + 0x40;
    c.vu.vf[16] = c.ldq(v0);
    c.vu.vf[31] = c.ldq(v1);
    ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
    c.scr[0] = c.vu.vf[16];
    c.f[2] = c.sf(0x00);
    c.f[1] = c.sf(0x04);
    c.f[0] = c.sf(0x08);
    c.f[1] = dot3(c, c.f[2], c.f[2], c.f[1], c.f[1], c.f[0], c.f[0]);
    if (ee::compare(c.f[6], c.f[1]) < 0) {
        c.f[0] = rd32(c.ram, a3 + 0x08);
        c.f[0] = ee::rsqrt(c.f[0], c.f[1]);
        c.f[0] = ee::sub(c.f[5], c.f[0]);
        v1 = rd32(c.ram, a0 + 0x5C);
        c.f[0] = ee::mul(c.f[3], c.f[0]);
        c.f[1] = ee::mul(c.f[0], c.f[4]); // 0x193470, the beqz's delay slot
        if (v1 == 0)
            goto L1934AC; // 0x19346C
        v0 = rd32(c.ram, a1 + 0x5C);
        if (v0 != 0)
            goto L1934B8; // 0x193478, both flagged: v1 stays the flag word
        // 0x193480: the whole push onto the first bone.
        c.f[0] = ee::add(c.f[1], c.f[1]);
        v1 = a1 + 0x20;
        c.vu.vf[16] = c.ldq(v1);
        c.qmtc2(c.f[0]);
        c.vu.vf[31] = c.scr[0];
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(v1, c.vu.vf[16]);
        a2 -= 1; // 0x1934A8, the b's delay slot
        goto L19352C;
    L1934AC:
        v0 = rd32(c.ram, a1 + 0x5C);
        if (v0 == 0) {
            v1 = a1 + 0x20; // 0x1934B4, the beql's delay slot
            goto L1934EC; // neither flagged: half the push on each bone
        }
    L1934B8:
        if (v1 != 0) {
            v1 = a1 + 0x20; // 0x1934BC, the bnez's delay slot
            goto L1934EC;   // both flagged: half the push on each bone
        }
        // 0x1934C0: the whole push onto the second bone.
        c.f[0] = ee::add(c.f[1], c.f[1]);
        v1 = a0 + 0x20;
        c.vu.vf[16] = c.ldq(v1);
        c.qmtc2(c.f[0]);
        c.vu.vf[31] = c.scr[0];
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(v1, c.vu.vf[16]);
        a2 -= 1; // 0x1934E8, the b's delay slot
        goto L19352C;
    L1934EC:
        // 0x1934EC: half the push onto [v1], the opposite half onto the second bone's +0x20.
        c.vu.vf[16] = c.ldq(v1);
        c.qmtc2(c.f[1]);
        c.vu.vf[31] = c.scr[0];
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(v1, c.vu.vf[16]);
        a0 += 0x20; // 0x193508
        c.vu.vf[16] = c.ldq(a0);
        c.qmtc2(c.f[1]);
        c.vu.vf[31] = c.scr[0];
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMsub, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.stq(a0, c.vu.vf[16]);
        a2 -= 1; // 0x193528
        goto L19352C;
    }
    a2 -= 1; // 0x193448's bc1fl delay slot
L19352C:
    if (s32(a2) > 0) {
        a3 += 0x10;
        goto L193408;
    }
L193534:
    // 0x193534: every list-2 bone settles: a flagged bone takes +0x40 as it stands and clears +0x20,
    // the unflagged ones fold +0x20 into +0x00 and keep the difference for the next frame.
    a2 = rd32(c.ram, t4 + 0x1C);
    if (s32(a2) > 0) {
        a1 = rd32(c.ram, t4 + 0x24);
    L193540:
        if (rd32(c.ram, a1 + 0x5C) != 0) {
            c.stq(a1 + 0x20, V{0, 0, 0, 0});
            c.stq(a1 + 0x00, c.ldq(a1 + 0x40));
            goto L193598;
        }
        c.f[0] = rd32(c.ram, a1 + 0x58);
        c.vu.vf[16] = c.ldq(a1 + 0x40);
        c.qmtc2(c.f[0]);
        c.vu.vf[31] = c.ldq(a1 + 0x20);
        ar(c.vu, kAdd, 0xE, c.vu.vf[16], bc(c.vu.vf[0], 0), true, 0);
        ar(c.vu, kMadd, 0xE, c.vu.vf[31], bc(c.vu.vf[1], 0), false, 16);
        c.scr[0] = c.vu.vf[16];
        c.vu.vf[16] = c.scr[0];
        c.vu.vf[31] = c.ldq(a1);
        ar(c.vu, kSub, 0xF, c.vu.vf[16], c.vu.vf[31], false, 16);
        c.stq(a1 + 0x20, c.vu.vf[16]);
        c.stq(a1 + 0x00, c.scr[0]);
    L193598:
        a2 -= 1;
        if (s32(a2) > 0) {
            a1 += 0x60;
            goto L193540;
        }
    }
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
        c.f[6] = ee::div(c.f[7], c.f[6]);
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
    c.f[1] = ee::div(c.f[6], c.f[2]);
    if (ee::compare(c.f[7], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[10]); // 0x191E7C
        c.qmtc2(c.f[0]);
        ok = 1; // 0x191E8C, the b's delay slot
    } else {
        c.qmtc2(c.f[10]); // 0x191E90, the mfc1 and the qmtc2
        ok = 0;           // 0x191E98
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16); // 0x191E9C
    c.f[1] = ee::sqrt(c.f[1]); // 0x191EA0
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
    c.f[8] = ee::rsqrt(c.f[0], c.f[6]);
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
    c.f[0] = ee::sqrt(c.f[8]); // 0x191F94
    ok = 0;                    // 0x191FA4, the bc1t's delay slot
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L192108; // 0x191FA0: the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17); // 0x191FA8
    c.f[7] = ee::neg(c.f[7]);
    c.vu.vf[16] = c.scr[0];
    a0 = 0x40;
    c.scr[4] = c.vu.vf[17];
    c.f[7] = ee::sub(c.f[7], c.f[0]);
    c.f[7] = ee::div(c.f[7], c.f[6]);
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
    c.f[6] = ee::div(c.f[7], c.f[6]);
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
    c.f[7] = ee::div(c.f[6], c.f[0]);
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.f[6] = ee::sqrt(c.f[7]); // 0x1920B4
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
    c.f[5] = ee::div(c.f[5], c.f[4]);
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
    c.f[3] = ee::div(c.f[4], c.f[2]); // 0x1904C0, both paths
    c.stf(0x34, c.f[6]); // 0x1904D0, the bc1f's delay slot, always runs
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[4] = ee::sqrt(c.f[3]); // 0x1904DC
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
    c.f[6] = ee::div(c.f[4], c.f[8]); // 0x1905A0, both paths
    if (ee::compare(c.f[12], c.f[3]) < 0) {
        c.f[0] = ee::neg(c.f[10]);
        c.f[3] = ee::mul(c.f[5], c.f[0]);
        a0 = 0;
    } else {
        c.f[3] = ee::mul(c.f[5], c.f[10]);
        a0 = 1;
    }
    c.f[6] = ee::sqrt(c.f[6]); // 0x1905C8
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
        c.f[4] = ee::div(c.f[3], c.f[4]);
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
    c.f[6] = ee::div(c.f[4], c.f[1]); // 0x190720, both paths
    if (ee::compare(c.f[3], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[10]); // −f10: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[10]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[6] = ee::sqrt(c.f[6]); // 0x190754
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
    c.f[6] = ee::rsqrt(c.f[2], c.f[4]);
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
    c.f[2] = ee::sqrt(c.f[6]); // 0x19084C
    ok = 0; // 0x19085C, the bc1tl's delay slot
    if (ee::compare(c.f[6], c.f[0]) <= 0)
        goto L192774; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[3] = ee::neg(c.f[3]);
    c.vu.vf[16] = lq(0x00);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    c.f[3] = ee::sub(c.f[3], c.f[2]);
    c.f[3] = ee::div(c.f[3], c.f[4]);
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
    c.f[4] = ee::div(c.f[3], c.f[4]);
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
    c.f[3] = ee::div(c.f[4], c.f[2]); // 0x190944, both paths
    if (ee::compare(c.f[4], c.f[2]) < 0) {
        c.f[4] = ee::sqrt(c.f[3]); // 0x19095C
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
        c.f[5] = ee::sqrt(c.f[5]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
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
            c.f[2] = ee::div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x00);
            c.f[0] = c.sf(0x20);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = ee::div(c.f[3], c.f[0]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
        c.stf(0x30, c.f[6]); // 0x190E30, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = ee::sqrt(c.f[5]); // 0x190E3C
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
            c.f[2] = ee::div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x04);
            c.f[0] = c.sf(0x24);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = ee::div(c.f[3], c.f[0]);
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
        c.f[5] = ee::div(c.f[4], c.f[3]);
        c.stf(0x34, c.f[6]); // 0x190F3C, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[3]) < 0) {
            c.f[4] = ee::sqrt(c.f[5]); // 0x190F48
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
            c.f[2] = ee::div(c.f[2], c.f[0]);
        } else {
            c.f[3] = c.sf(0x08);
            c.f[0] = c.sf(0x28);
            c.f[3] = ee::add(c.f[3], c.f[6]);
            c.f[2] = ee::div(c.f[3], c.f[0]);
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
        c.f[5] = ee::div(c.f[4], c.f[1]);
        c.stf(0x38, c.f[6]); // 0x191048, the bc1f's delay slot, always runs
        if (ee::compare(c.f[4], c.f[1]) < 0) {
            c.f[4] = ee::sqrt(c.f[5]); // 0x191054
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
        c.f[6] = ee::div(c.f[7], c.f[6]);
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
    c.f[1] = ee::div(c.f[6], c.f[2]);
    if (ee::compare(c.f[7], c.f[12]) < 0) {
        c.f[0] = ee::neg(c.f[10]); // −f10: the sign the blend starts from
        c.qmtc2(c.f[0]);
        ok = 1;
    } else {
        c.qmtc2(c.f[10]);
        ok = 0;
    }
    ar(c.vu, kMul, 0xE, c.vu.vf[16], bc(c.vu.vf[1], 0), false, 16);
    c.f[1] = ee::sqrt(c.f[1]); // 0x19131C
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
    c.f[8] = ee::rsqrt(c.f[0], c.f[6]);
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
    c.f[0] = ee::sqrt(c.f[8]); // 0x191418
    ok = 0; // 0x191428, the bc1tl's delay slot
    if (ee::compare(c.f[8], c.f[1]) <= 0)
        goto L193360; // the plane does not cut the sphere
    ar(c.vu, kMul, 0xF, c.vu.vf[17], c.vu.vf[21], false, 17);
    c.f[7] = ee::neg(c.f[7]);
    c.vu.vf[16] = lq(0x00);
    a0 = 0x40;
    sq(0x40, c.vu.vf[17]); // scr[4] = scr[2]·vf21
    c.f[7] = ee::sub(c.f[7], c.f[0]);
    c.f[7] = ee::div(c.f[7], c.f[6]);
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
    c.f[6] = ee::div(c.f[7], c.f[6]);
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
    c.f[7] = ee::div(c.f[6], c.f[0]); // 0x191530, both paths
    if (ee::compare(c.f[6], c.f[0]) < 0) {
        c.f[6] = ee::sqrt(c.f[7]); // 0x191548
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

    // 0x19379C: the second source list into the first list's +0x10.
    {
        u32 a1 = rd32(c.ram, t4 + 0x18), v1 = rd32(c.ram, t4 + 0x14);
        const u32 m = rd32(c.ram, t4 + 0x08);
        for (u32 i = 0; i < 4; i++)
            c.vu.vf[4 + i] = c.ldq(m + 0x10 * i);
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
    u32 m = rd32(c.ram, t4 + 0x08);
    for (int i = 0; i < 4; i++)
        c.vu.vf[4 + i] = c.ldq(m + 0x10 * u32(i));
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
        m = rd32(c.ram, t4 + 0x08);
        for (int i = 0; i < 4; i++)
            c.vu.vf[4 + i] = c.ldq(m + 0x10 * u32(i));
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
    Ctx c{ram, {}, {}, 0, {}, rd32(ram, block + 0x34), a1};
    rig_builder_body(c, block);
}

} // namespace t4r::fight
