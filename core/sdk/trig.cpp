// The SDK libm sinf/cosf family, ported routine by routine from the facts in
// docs/specs/sdk_libm.md. Every float step goes through t4r::ee so the port matches the
// interpreter bit for bit; integer steps mirror the original's integer arithmetic exactly
// (including the exponent-field tricks).

#include "sdk/trig.h"

#include <bit>

#include "base/ee_float.h"
#include "base/memo.h"

namespace t4r::sdk {

namespace {

// The multi-word pi/2 split (constants inline in the original; they sum to pi/2 to ~46 bits).
constexpr u32 kPiO2_1 = 0x3FC90F80u; // 1.5707855
constexpr u32 kPiO2_1t = 0x37354443u; // 1.0804e-05
constexpr u32 kPiO2_2t = 0x37354400u; // 1.0804e-05
constexpr u32 kPiO2_3t = 0x2E85A308u; // 6.077e-11
constexpr u32 kPiO2_3tP = 0x2E85A300u; // 6.077e-11 (level-3 variant)
constexpr u32 kPiO2_4t = 0x248D3132u; // 6.123e-17

// The original's table at 0x353BB0: float(n * pi/2) with the low byte cleared, n = 1..31
// (verified against the ROM). Computed here from pi rather than copied.
u32 ipio2_top(int n) {
    const float v = float(n * 1.57079632679489661923195840395);
    return std::bit_cast<u32>(v) & 0xFFFFFF00u;
}

} // namespace

namespace {

// The Payne-Hanek tables (sdk_libm.md "Large arguments"), computed from pi offline and
// checked word by word against the ROM by the diff test sdk_payne_hanek_tables.
// 2/pi in 8-bit chunks: byte i = floor(2/pi * 2^(8(i+1))) mod 256 (the ROM's 0x353898).
constexpr char kTwoOverPiHex[] =
    "a2f9836e4e441529fc2757d1f534ddc0db6295993c439041fe5163abdebbc561b7246e3a424dd2e006492eea09d1"
    "921cfe1deb1cb129a73ee88235f52ebb4484e99c7026b45f7e413991d639835339f49c845f8bbdf9283b1ff897ff"
    "de05980fef2f118b5a0a6d1f6d367ecf27cb09b74f463f669e5fea2d7527bac7ebe5f17b3d0739f78a5292ea6bfb"
    "5fb11f8d5d0856033046fc7b6babf0cfbc209af4361da9e391615ee61b086599855f14a068408dffd8804d732731"
    "06061556ca73a8c960e27bc08c6b";
// pi/2 in pieces: piece 0 = pi/2 chopped to 7 fraction bits, piece k the next 8 bits (0x353C90).
constexpr u32 kPiO2Pieces[kPiO2PieceCount] = {0x3FC90000u, 0x39F00000u, 0x37DA0000u, 0x33A20000u,
                                              0x2E840000u, 0x2B500000u, 0x27C20000u, 0x22D00000u,
                                              0x1FC40000u, 0x1BC60000u, 0x17440000u};

constexpr u32 kHuge = 0x7149F2CAu;  // 1e30
constexpr u32 kTiny = 0x0DA24260u;  // 1e-30
constexpr u32 kTwo25 = 0x4C000000u; // 2^25
constexpr u32 kTwoM25 = 0x33000000u;
constexpr u32 kTwo8 = 0x43800000u;  // 256
constexpr u32 kTwoM8 = 0x3B800000u; // 1/256
constexpr u32 kOneF = 0x3F800000u;
constexpr u32 kZeroF = 0u;

u32 hexnib(char c) { return u32(c <= '9' ? c - '0' : c - 'a' + 10); }

// copysignf (the original's 0x29A528): |x| with y's sign, integer bit operations.
u32 copysignf(u32 x, u32 y) { return (x & 0x7FFFFFFFu) | (y & 0x80000000u); }

} // namespace

u32 two_over_pi(u32 i) {
    return hexnib(kTwoOverPiHex[2 * i]) << 4 | hexnib(kTwoOverPiHex[2 * i + 1]);
}

u32 pio2_piece(u32 k) { return kPiO2Pieces[k]; }

// scalbnf (the original's 0x29A3C8).
u32 scalbnf(u32 x, s32 n) {
    u32 ix = x;
    s32 k = s32((ix & 0x7F800000u) >> 23);
    if (k == 0) {
        if ((ix & 0x7FFFFFFFu) == 0)
            return x;
        x = ee::mul(x, kTwo25);
        ix = x;
        k = s32((ix & 0x7F800000u) >> 23) - 25;
        if (n < -50000)
            return ee::mul(x, kTiny);
    }
    if (k == 0xFF)
        return ee::add(x, x);
    k += n;
    if (!(k < 0xFF))
        return ee::mul(copysignf(kHuge, x), kHuge);
    if (k > 0)
        return (ix & 0x807FFFFFu) | (u32(k) << 23);
    if (k < -24) {
        const u32 h = 50000 < n ? kHuge : kTiny;
        return ee::mul(copysignf(h, x), h);
    }
    return ee::mul((ix & 0x807FFFFFu) | (u32(k + 25) << 23), kTwoM25);
}

// floorf (the original's 0x29A2B8).
u32 floorf(u32 x) {
    u32 i0 = x;
    const s32 j0 = s32((i0 >> 23) & 0xFFu) - 0x7F;
    if (j0 < 23) {
        if (j0 < 0) {
            if (ee::compare(kZeroF, ee::add(x, kHuge)) < 0) {
                if (s32(i0) >= 0)
                    i0 = 0;
                else if ((i0 & 0x7FFFFFFFu) != 0)
                    i0 = 0xBF800000u;
            }
            return i0;
        }
        const u32 i = 0x007FFFFFu >> j0;
        if ((i0 & i) == 0)
            return x;
        if (ee::compare(kZeroF, ee::add(x, kHuge)) < 0) {
            if (s32(i0) < 0)
                i0 += 0x00800000u >> j0;
            i0 &= ~i;
        }
        return i0;
    }
    if (j0 == 0x80)
        return ee::add(x, x);
    return x;
}

namespace {

// __kernel_rem_pio2f (the original's 0x2995A0) for prec = 2 (jk = jp = 9, the ROM's
// init_jk[2]): x[0..nx-1] are 8-bit chunks of |x| scaled by 2^-e0. Writes y[0] + y[1] and
// returns n & 7. Order of operations as sdk_libm.md describes.
s32 kernel_rem_pio2f(const u32* x, u32* y, s32 e0, s32 nx) {
    constexpr s32 jk = 9, jp = 9;
    s32 iq[20] = {};
    u32 f[20] = {}, q[20] = {}, fq[20] = {};
    const s32 jx = nx - 1;
    s32 jv = (e0 - 3 > -1 ? e0 - 3 : e0 + 4) >> 3;
    if (jv < 0)
        jv = 0;
    s32 q0 = e0 - 8 * (jv + 1);

    for (s32 i = 0, j = jv - jx; i <= jx + jk; ++i, ++j)
        f[i] = j < 0 ? kZeroF : ee::from_int(s32(two_over_pi(u32(j))));
    for (s32 i = 0; i <= jk; ++i) {
        u32 fw = kZeroF;
        for (s32 j = 0; j <= jx; ++j)
            fw = ee::add(fw, ee::mul(x[j], f[jx + i - j]));
        q[i] = fw;
    }

    s32 jz = jk, n = 0, ih = 0;
    u32 z = 0;
    for (;;) { // recompute
        z = q[jz];
        for (s32 i = 0, j = jz; j > 0; ++i, --j) {
            const u32 fw = ee::from_int(ee::to_int(ee::mul(z, kTwoM8)));
            iq[i] = ee::to_int(ee::sub(z, ee::mul(fw, kTwo8)));
            z = ee::add(q[j - 1], fw);
        }
        z = scalbnf(z, q0);
        z = ee::sub(z, ee::mul(floorf(ee::mul(z, 0x3E000000u)), 0x41000000u)); // 0.125, 8
        n = ee::to_int(z);
        z = ee::sub(z, ee::from_int(n));
        ih = 0;
        if (q0 > 0) {
            const s32 i = iq[jz - 1] >> (8 - q0);
            n += i;
            iq[jz - 1] -= i << (8 - q0);
            ih = iq[jz - 1] >> (7 - q0);
        } else if (q0 == 0) {
            ih = iq[jz - 1] >> 8;
        } else if (ee::compare(0x3F000000u, z) <= 0) {
            ih = 2;
        }
        if (ih > 0) {
            n += 1;
            s32 carry = 0;
            for (s32 i = 0; i < jz; ++i) {
                const s32 j = iq[i];
                if (carry == 0) {
                    if (j != 0) {
                        carry = 1;
                        iq[i] = 0x100 - j;
                    }
                } else {
                    iq[i] = 0xFF - j;
                }
            }
            if (q0 == 1)
                iq[jz - 1] &= 0x7F;
            else if (q0 == 2)
                iq[jz - 1] &= 0x3F;
            if (ih == 2) {
                z = ee::sub(kOneF, z);
                if (carry != 0)
                    z = ee::sub(z, scalbnf(kOneF, q0));
            }
        }
        if (ee::compare(z, kZeroF) == 0) {
            s32 j = 0;
            for (s32 i = jz - 1; i >= jk; --i)
                j |= iq[i];
            if (j == 0) { // more terms needed
                s32 k = 1;
                while (iq[jk - k] == 0)
                    ++k;
                for (s32 i = jz + 1; i <= jz + k; ++i) {
                    f[jx + i] = ee::from_int(s32(two_over_pi(u32(jv + i))));
                    u32 fw = kZeroF;
                    for (s32 jj = 0; jj <= jx; ++jj)
                        fw = ee::add(fw, ee::mul(x[jj], f[jx + i - jj]));
                    q[i] = fw;
                }
                jz += k;
                continue;
            }
        }
        break;
    }

    // Chop off zero terms.
    if (ee::compare(z, kZeroF) == 0) {
        jz -= 1;
        q0 -= 8;
        while (iq[jz] == 0) {
            jz--;
            q0 -= 8;
        }
    } else {
        z = scalbnf(z, -q0);
        if (ee::compare(kTwo8, z) <= 0) {
            const u32 fw = ee::from_int(ee::to_int(ee::mul(z, kTwoM8)));
            iq[jz] = ee::to_int(ee::sub(z, ee::mul(fw, kTwo8)));
            jz += 1;
            q0 += 8;
            iq[jz] = ee::to_int(fw);
        } else {
            iq[jz] = ee::to_int(z);
        }
    }

    u32 fw = scalbnf(kOneF, q0);
    for (s32 i = jz; i >= 0; --i) {
        q[i] = ee::mul(fw, ee::from_int(iq[i]));
        fw = ee::mul(fw, kTwoM8);
    }
    for (s32 i = jz; i >= 0; --i) {
        u32 acc = kZeroF;
        for (s32 k = 0; k <= jp && k <= jz - i; ++k)
            acc = ee::add(acc, ee::mul(kPiO2Pieces[k], q[i + k]));
        fq[jz - i] = acc;
    }

    u32 acc = kZeroF;
    for (s32 i = jz; i >= 0; --i)
        acc = ee::add(acc, fq[i]);
    y[0] = ih == 0 ? acc : ee::neg(acc);
    acc = ee::sub(fq[0], acc);
    for (s32 i = 1; i <= jz; ++i)
        acc = ee::add(acc, fq[i]);
    y[1] = ih == 0 ? acc : ee::neg(acc);
    return n & 7;
}

} // namespace

u32 kernel_cosf(u32 x, u32 y) {
    const u32 ax = x & 0x7FFFFFFFu;
    // |x| <= 0x31FFFFFF (~2.35e-9): (int)x == 0 (cvt.w.s truncates) -> exactly 1.0f.
    if (!(0x31FFFFFFu < ax) && ee::to_int(x) == 0)
        return 0x3F800000u;

    const u32 z = ee::mul(x, x);
    u32 p = ee::mul(z, 0xAD47D74Eu);
    p = ee::add(p, 0x310F74F6u);
    p = ee::mul(z, p);
    p = ee::add(p, 0xB493F27Cu);
    p = ee::mul(z, p);
    p = ee::add(p, 0x37D00D01u);
    p = ee::mul(z, p);
    p = ee::add(p, 0xBAB60B61u);
    p = ee::mul(z, p);
    p = ee::add(p, 0x3D2AAAABu); // + 1/24
    const u32 zp = ee::mul(z, p); // the original's f1, set in a delay slot on both paths

    if (0x3E999999u < ax) {
        // |x| > 0.3: split 1 - (z/2 - (z^2*p - x*y)) around a pivot f4 so the intermediates
        // stay near 1. f4 = 0.28125f for |x| > 0.78125, else the bits of |x|/2 (exponent - 1).
        const u32 f4 = (0x3F480000u < ax) ? 0x3E900000u : (ax - 0x01000000u);
        u32 f2 = ee::sub(ee::mul(z, zp), ee::mul(x, y));
        u32 f0 = ee::sub(ee::mul(z, 0x3F000000u), f4);
        const u32 f1 = ee::sub(0x3F800000u, f4);
        f0 = ee::sub(f0, f2);
        return ee::sub(f1, f0);
    }
    u32 f1 = ee::sub(ee::mul(z, zp), ee::mul(x, y));
    const u32 f0 = ee::sub(ee::mul(z, 0x3F000000u), f1);
    return ee::sub(0x3F800000u, f0);
}

u32 kernel_sinf(u32 x, u32 y, bool reduced) {
    const u32 ax = x & 0x7FFFFFFFu;
    if (!(0x31FFFFFFu < ax) && ee::to_int(x) == 0)
        return x;

    const u32 z = ee::mul(x, x);
    const u32 x3 = ee::mul(z, x);
    u32 p = ee::mul(z, 0x2F2EC9D3u);
    p = ee::add(p, 0xB2D72F34u);
    p = ee::mul(z, p);
    p = ee::add(p, 0x3638EF1Bu);
    p = ee::mul(z, p);
    p = ee::add(p, 0xB9500D01u);
    p = ee::mul(z, p);
    p = ee::add(p, 0x3C088889u); // + 1/120

    if (!reduced) {
        u32 f0 = ee::add(ee::mul(z, p), 0xBE2AAAABu); // - 1/6
        return ee::add(x, ee::mul(x3, f0));
    }
    u32 f0 = ee::sub(ee::mul(y, 0x3F000000u), ee::mul(x3, p));
    f0 = ee::mul(z, f0);
    f0 = ee::sub(ee::sub(f0, y), ee::mul(x3, 0xBE2AAAABu));
    return ee::sub(x, f0);
}

RemPio2 rem_pio2f(u32 x) {
    const u32 s0 = x & 0x7FFFFFFFu; // |x| bits
    const bool pos = s0 == x;       // the original branches on the raw bits (blez)

    // |x| <= pi/4: no reduction.
    if (!(0x3F490FD8u < s0))
        return {0, x, 0u};

    // pi/4 < |x| <= 3pi/4: n = +-1, subtract pi/2 in two or three words. The original adds
    // signed copies of the split words (x - pi/2 for x > 0, x + pi/2 for x < 0).
    if (!(0x4016CBE3u < s0)) {
        const u32 sgn = pos ? 0x80000000u : 0u; // flip the constants for x > 0
        u32 f12 = ee::add(x, kPiO2_1 ^ sgn);
        u32 c = kPiO2_1t ^ sgn;
        if ((s0 & 0xFFFFFFF0u) == 0x3FC90FD0u) {
            // |x| within 16 ulps of pi/2: three-word split.
            f12 = ee::add(f12, kPiO2_2t ^ sgn);
            c = kPiO2_3t ^ sgn;
        }
        const u32 r = ee::add(f12, c);
        const u32 e = ee::add(ee::sub(f12, r), c);
        return {pos ? 1 : -1, r, e};
    }

    // inf/NaN: the original stores x - x and returns 0.
    if (0x7F7FFFFFu < s0) {
        const u32 nan = ee::sub(x, x);
        return {0, nan, nan};
    }

    // Finite |x| > 201.060546875: Payne-Hanek. |x| is split into three 8-bit chunks scaled by
    // 2^-e0, trailing zero chunks dropped, and handed to the kernel.
    if (0x43490F80u < s0) {
        const s32 e0 = s32(s0 >> 23) - 134;
        u32 z = s0 - (u32(e0) << 23);
        u32 tx[3];
        for (int i = 0; i < 2; ++i) {
            tx[i] = ee::from_int(ee::to_int(z));
            z = ee::mul(ee::sub(z, tx[i]), kTwo8);
        }
        tx[2] = z;
        s32 nx = 3;
        while (ee::compare(tx[nx - 1], kZeroF) == 0)
            --nx;
        u32 y[2];
        const s32 n = kernel_rem_pio2f(tx, y, e0, nx);
        if (pos)
            return {n, y[0], y[1]};
        return {-n, ee::neg(y[0]), ee::neg(y[1])};
    }

    // 3pi/4 < |x| <= 201.060546875: n = trunc(|x| * 2/pi + 0.5), then the correction chain.
    const u32 fn = ee::from_int(ee::to_int(ee::add(ee::mul(s0, 0x3F22F984u), 0x3F000000u)));
    u32 f3 = ee::mul(fn, kPiO2_1t);
    u32 f4 = ee::sub(s0, ee::mul(fn, kPiO2_1));
    u32 r = ee::sub(f4, f3);
    const s32 n = ee::to_int(fn);

    if (n < 32 && (s0 & 0xFFFFFF00u) != ipio2_top(n)) {
        // |x|'s top 24 bits differ from n*pi/2's: no cancellation, the two-word split is
        // enough. (A table MATCH means cancellation and falls through to the levels, as does
        // every n >= 32.)
        u32 e = ee::sub(f4, r);
        e = ee::sub(e, f3);
        return pos ? RemPio2{n, r, e} : RemPio2{-n, ee::neg(r), ee::neg(e)};
    }

    // Level 2: add the pi/2 second-word correction when r lost >= 9 leading bits.
    const s32 exp_x = s0 >> 23;
    u32 f1 = r;
    if (exp_x - s32((r >> 23) & 0xFF) >= 9) {
        const u32 f5 = f4;
        const u32 g3 = ee::mul(fn, kPiO2_2t);
        f1 = ee::mul(fn, kPiO2_3t);
        f4 = ee::sub(f4, g3);
        u32 f0 = ee::sub(ee::sub(f5, f4), g3);
        f3 = ee::sub(f1, f0);
        r = ee::sub(f4, f3);
        // Level 3: add the third-word corrections when r lost >= 26 leading bits.
        if (exp_x - s32((r >> 23) & 0xFF) >= 0x1A) {
            const u32 f5b = f4;
            const u32 g3 = ee::mul(fn, kPiO2_3tP);
            u32 g2 = ee::mul(fn, kPiO2_4t);
            f4 = ee::sub(f4, g3);
            u32 f0 = ee::sub(ee::sub(f5b, f4), g3);
            f3 = ee::sub(g2, f0);
            r = ee::sub(f4, f3);
        }
    }
    u32 e = ee::sub(f4, r);
    e = ee::sub(e, f3);
    if (pos)
        return {n, r, e};
    return {-n, ee::neg(r), ee::neg(e)};
}

static u32 cosf_of(u32 x) {
    const u32 ax = x & 0x7FFFFFFFu;
    if (!(0x3F490FD8u < ax))
        return kernel_cosf(x, 0u);
    if (0x7F7FFFFFu < ax)
        return ee::sub(x, x);
    const RemPio2 q = rem_pio2f(x);
    switch (u32(q.n) & 3u) {
    case 0: return kernel_cosf(q.r, q.c);
    case 1: return ee::neg(kernel_sinf(q.r, q.c, true));
    case 2: return ee::neg(kernel_cosf(q.r, q.c));
    default: return kernel_sinf(q.r, q.c, true);
    }
    return 0; // unreachable
}
u32 cosf(u32 x) {
    static constinit Memo32<> s_last;
    u32 r[1];
    s_last.get(x, r, [x](u32* to) { *to = cosf_of(x); });
    return r[0];
}

static u32 sinf_of(u32 x) {
    const u32 ax = x & 0x7FFFFFFFu;
    if (!(0x3F490FD8u < ax))
        return kernel_sinf(x, 0u, false);
    if (0x7F7FFFFFu < ax)
        return ee::sub(x, x);
    const RemPio2 q = rem_pio2f(x);
    switch (u32(q.n) & 3u) {
    case 0: return kernel_sinf(q.r, q.c, true);
    case 1: return kernel_cosf(q.r, q.c);
    case 2: return ee::neg(kernel_sinf(q.r, q.c, true));
    default: return ee::neg(kernel_cosf(q.r, q.c));
    }
    return 0; // unreachable
}
u32 sinf(u32 x) {
    static constinit Memo32<> s_last;
    u32 r[1];
    s_last.get(x, r, [x](u32* to) { *to = sinf_of(x); });
    return r[0];
}

u32 kernel_tanf(u32 x, u32 y, s32 n) {
    const u32 ix = x & 0x7FFFFFFFu;
    // Tiny band (|x| <= 0x317FFFFF bits, trunc(x) == 0): x == ±0 in an odd quadrant is the
    // π/2 pole (1/|x| = +inf); otherwise tan is x itself (n = 1) or the reciprocal −1/x.
    if (!(0x317FFFFFu < ix) && ee::to_int(x) == 0) {
        if ((ix | u32(n + 1)) == 0u)
            return ee::div(0x3F800000u, fabsf(x));
        if (n == 1)
            return x;
        return ee::div(0xBF800000u, x);
    }
    // Upper band (0x3F2CA13F < ix): fold |x| down to π/4. The small band keeps x's sign (the
    // polynomial is odd); the upper band negates first and restores the sign at the end.
    u32 xx = x, yy = y;
    if (0x3F2CA13Fu < ix) {
        if (s32(x) < 0)
            xx = ee::neg(xx), yy = ee::neg(yy);
        const u32 d = ee::sub(0x3F490FDAu, xx);
        yy = ee::sub(0x33222168u, yy);
        xx = ee::add(d, yy);
        yy = 0u;
    }
    // The 13-term table at 0x353CF8 (verified against the disc), in the original's order.
    const u32 z = ee::mul(xx, xx);
    const u32 r = ee::mul(z, z);
    const u32 x3 = ee::mul(z, xx);
    u32 f4 = ee::mul(r, 0x37D95384u);
    u32 f5 = ee::mul(r, 0xB79BAE5Fu);
    const u32 f9 = ee::mul(0x3EAAAAABu, x3);
    u32 f6 = ee::add(0x3895C07Au, f4);
    u32 f2 = ee::add(0x38A3F445u, f5);
    f6 = ee::mul(r, f6);
    f2 = ee::mul(r, f2);
    u32 f3 = ee::add(0x398137B9u, f6);
    u32 f0 = ee::add(0x3A1A26C8u, f2);
    f3 = ee::mul(r, f3);
    f0 = ee::mul(r, f0);
    u32 f7 = ee::add(0x3ABEDE48u, f3);
    u32 f1 = ee::add(0x3B6B6916u, f0);
    f7 = ee::mul(r, f7);
    f1 = ee::mul(r, f1);
    f4 = ee::add(0x3C11371Fu, f7);
    f5 = ee::add(0x3CB327A4u, f1);
    f4 = ee::mul(r, f4);
    f5 = ee::mul(r, f5);
    const u32 f8 = ee::add(0x3D5D0DD1u, f4);
    f3 = ee::add(0x3E088889u, f5);
    f4 = ee::mul(z, f8);
    f0 = ee::add(f3, f4);
    f0 = ee::mul(x3, f0);
    f0 = ee::add(f0, yy);
    f0 = ee::mul(z, f0);
    f3 = ee::add(yy, f0);
    f3 = ee::add(f3, f9);
    const u32 u = ee::add(xx, f3); // the merge delay slot: f11 = x + poly on both paths
    if (!(0x3F2CA13Fu < ix)) {     // small band
        if (n == 1)
            return u;
        // n == −1: hi/lo split of r = −1/u for the corrected reciprocal.
        const u32 hi_u = u & 0xFFFFF000u;
        const u32 rv = ee::div(0xBF800000u, u);
        const u32 hi_r = rv & 0xFFFFF000u;
        u32 t = ee::add(0x3F800000u, ee::mul(hi_r, hi_u));
        t = ee::add(t, ee::mul(hi_r, ee::sub(f3, ee::sub(hi_u, x))));
        return ee::add(hi_r, ee::mul(rv, t));
    }
    // Upper band: n − 2·(u − u²/(u + n)), negated back for the original x's sign.
    const u32 nf = ee::from_int(n);
    u32 f = ee::div(ee::mul(u, u), ee::add(u, nf));
    f = ee::sub(f, f3);
    f = ee::sub(xx, f);
    f = ee::add(f, f);
    f = ee::sub(nf, f);
    return ee::mul(s32(x) < 0 ? 0xBF800000u : 0x3F800000u, f);
}

u32 tanf(u32 x) {
    const u32 ix = x & 0x7FFFFFFFu;
    if (!(0x3F490FDAu < ix))
        return kernel_tanf(x, 0u, 1);
    if (0x7F7FFFFFu < ix)
        return ee::sub(x, x);
    const RemPio2 q = rem_pio2f(x);
    return kernel_tanf(q.r, q.c, (u32(q.n) & 1u) ? -1 : 1);
}

u32 sin_poly(u32 x) {
    using namespace ee;
    // The table at 0x2B6330 (verified against the disc): the public Sony VU0 sinf
    // coefficients, the same four the VU0 form at 0x1D4C60 loads.
    constexpr u32 kC0 = 0x362E9C14u, kC1 = 0xB94FB21Fu, kC2 = 0x3C08873Eu,
                kC3 = 0xBE2AAAA4u;
    const u32 x2 = mul(x, x);
    const u32 x3 = mul(x2, x);
    u32 acc = add(0u, x);  // adda.s with f3 = 0
    const u32 x5 = mul(x3, x2);
    acc = madd(acc, x3, kC3);
    const u32 x7 = mul(x5, x2);
    acc = madd(acc, x5, kC2);
    const u32 x9 = mul(x7, x2);
    acc = madd(acc, x7, kC1);
    return madd(acc, x9, kC0);
}

u32 cos_poly(u32 x) {
    constexpr u32 kPio2 = 0x3FC90FDBu;  // the float at 0x355158
    const u32 a = ee::compare(x, 0u) < 0 ? ee::add(x, kPio2) : ee::sub(kPio2, x);
    return sin_poly(a);
}

u32 sin_poly_fold(u32 x) {
    constexpr u32 kPio2 = 0x3FC90FDBu;  // the float at 0x355150
    constexpr u32 kPi = 0x40490FDBu;    // the float at 0x355154
    if (ee::compare(kPio2, x) < 0)
        x = ee::sub(kPi, x);
    else if (ee::compare(x, kPio2 ^ 0x80000000u) < 0)
        x = ee::sub(kPi ^ 0x80000000u, x);
    return sin_poly(x);
}

} // namespace t4r::sdk
