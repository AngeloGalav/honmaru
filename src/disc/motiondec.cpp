#include "disc/motiondec.h"

#include <cmath>
#include <cstring>

#include "base/ee_float.h"

namespace t4r {
namespace {

float bits_f(u32 b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
u32 f_bits(float f) {
    u32 b;
    std::memcpy(&b, &f, 4);
    return b;
}

// LSB-first bit reader over little-endian u16 words (§5.7). Bits accumulate in `buf`; a refill
// adds one word above the live bits, so consumption order is unchanged and refilling early is safe.
struct BitReader {
    ByteSpan d; // the motion's bytes
    size_t word = 0; // next word to consume, in units of 2 bytes from d.data()
    u64 buf = 0;
    int nb = 0;

    void refill() {
        if (nb < 16 && word * 2 + 2 <= d.size()) {
            buf |= u64(rd16(d, word * 2)) << nb;
            word++;
            nb += 16;
        }
    }
    u32 read(int n) {
        u32 v = u32(buf & ((1u << n) - 1));
        buf >>= n;
        nb -= n;
        return v;
    }
};

// Delta codes 1-6: value += (u + base) << shift (§5.7 table).
struct Delta {
    int base, bits;
};
constexpr Delta kDelta[7] = {{0, 0}, {-84, 6}, {-20, 4}, {-4, 2}, {1, 2}, {5, 4}, {21, 6}};

s16 wrap16(s32 v) {
    return s16(v & 0xFFFF);
}

// Rebuild the 3-per-channel s16 values of `frame` (verified 1 <= frame <= N-2 here).
void frame_values(const MotionBank& bank, size_t mo, u32 frame, std::vector<s16>& vals) {
    const u32 nch = kMotionChannels;
    const size_t block_a = mo + 2, block_b = mo + 2 + 6 * size_t(nch), segtab = mo + 2 + 12 * size_t(nch);
    vals.assign(nch * 3, 0);
    for (u32 c = 0; c < nch * 3; c++)
        vals[c] = s16(rd16(bank.bank, block_a + 2 * size_t(c)));
    u32 k = frame - 1;
    // Segment table entries are word offsets from the motion start — the same origin the
    // sub-stream chaining below uses (words relative to `motion`).
    size_t seg_word = size_t(rd16(bank.bank, segtab + 2 * size_t(k >> 4)));
    u32 steps = (k & 15) + 1;
    ByteSpan motion = bank.bank.subspan(mo);
    // The repeat code persists across sub-streams (the original keeps one state); the repeat
    // *count* resets at every sub-stream start (§5.7).
    int rcode = 0, base = 0, bits = 0;
    size_t stream_word = seg_word;
    for (u32 c = 0; c < nch * 3; c++) {
        int shift = bank.types[c / 3] >= 5 && bank.types[c / 3] <= 8 ? 4 : 2;
        BitReader br{motion, stream_word, 0, 0};
        br.refill();
        u32 length = br.read(9);
        s32 a = vals[c];
        int rep = 0;
        for (u32 s = 0; s < steps; s++) {
            br.refill();
            int code;
            if (rep) {
                rep--;
                code = rcode;
            } else {
                code = int(br.read(4));
                if (code >= 8) {
                    rep = int(br.read(4)) + 1;
                    code -= 8;
                }
                rcode = code;
            }
            if (code == 0)
                continue;
            if (code == 7) {
                br.refill();
                br.refill(); // ensure >= 12 live bits
                s32 v = s32(br.read(12));
                if (v & 0x800)
                    v -= 0x1000;
                a = wrap16(v << shift);
                continue;
            }
            base = kDelta[code].base;
            bits = kDelta[code].bits;
            a = wrap16(a + (s32(br.read(bits) + u32(base)) << shift));
        }
        vals[c] = s16(a);
        stream_word += length;
    }
}

// The game's sin/cos constants (§5.7).
constexpr float kHalfPi = 1.5707963705062866f;
constexpr float kPi = 3.14159274f;
constexpr float kC3 = -0.16666656732559204f, kC5 = 0.008333025500178337f;
constexpr float kC7 = -0.00019807413627859205f, kC9 = 2.601886990305502e-06f;

// P(y) = y + C3*y^3 + C5*y^5 + C7*y^7 + C9*y^9 in PS2 float, the game's polynomial (§5.7):
// sin(a) = P(a), cos(a) = P(pi/2 - |a|). Terms added from C3 up, each product ((C*y)*y^2)*y^2...
u32 ee_poly(u32 y) {
    using namespace ee;
    const u32 c[4] = {f_bits(kC9), f_bits(kC7), f_bits(kC5), f_bits(kC3)};
    u32 y2 = mul(y, y);
    u32 t[4];
    for (int i = 0; i < 4; i++)
        t[i] = mul(c[i], y);
    for (int i = 0; i < 4; i++)
        t[i] = mul(t[i], y2); // C * y^3
    t[0] = mul(t[0], y2);
    t[1] = mul(t[1], y2);
    t[2] = mul(t[2], y2);
    u32 acc = add(y, t[3]);
    t[0] = mul(t[0], y2);
    t[1] = mul(t[1], y2);
    acc = add(acc, t[2]);
    t[0] = mul(t[0], y2);
    acc = add(acc, t[1]);
    acc = add(acc, t[0]);
    return acc;
}

} // namespace

u32 ee_cos(u32 a) {
    using namespace ee;
    u32 y = compare(a, 0) < 0 ? add(a, f_bits(kHalfPi)) : sub(f_bits(kHalfPi), a);
    return ee_poly(y);
}

std::pair<u32, u32> ee_sincos_axis(u32 a) {
    using namespace ee;
    u32 cosv = ee_cos(a);
    u32 sn = sqrt(msub(f_bits(1.0f), cosv, cosv));
    // The original negates with vsubq (0 - Q), not vneg: 0 - +0 stays +0.
    return {compare(a, 0) < 0 ? sub(f_bits(0.0f), sn) : sn, cosv};
}

namespace {

// s16 angle -> PS2 float radians: (x * pi) * 2^-15, two chopped multiplies (§5.7: the original
// scales by the gp constant pi at 0x355ca0 and then by 3.0517578e-05).
u32 angle_rad(s16 x) {
    u32 v = ee::mul(ee::from_int(x), f_bits(kPi));
    return ee::mul(v, f_bits(1.0f / 32768.0f));
}

void channel_record(u16 type, const s16* v, float* out) {
    if (type < 5 || type > 8) {
        out[0] = float(v[0]);
        out[1] = float(v[1]);
        out[2] = float(v[2]);
        out[3] = 1.0f;
        return;
    }
    auto [sx, cx] = ee_sincos_axis(angle_rad(v[0]));
    auto [sy, cy] = ee_sincos_axis(angle_rad(v[1]));
    // The half angle goes through the SDK libm (0x252B88 calls sinf/cosf), not the game polynomial.
    u32 half = ee::mul(angle_rad(v[2]), f_bits(0.5f));
    u32 s = sdk_sin(half), c = sdk_cos(half);
    // axis = (sin ay * cos ax, -sin ax, cos ay * cos ax); q = (axis * sin(az/2), cos(az/2)).
    // Operand order matters: the EE multiplier quirk is not commutative (the original's VU0 code
    // multiplies the sin-ay/cos-ay pair on the left: vmulaz ACC = vf28 * quad.z).
    out[0] = bits_f(ee::mul(ee::mul(sy, cx), s));
    out[1] = bits_f(ee::mul(ee::sub(f_bits(0.0f), sx), s)); // 0 - sin ax (a sub, not a neg: keeps +0)
    out[2] = bits_f(ee::mul(ee::mul(cy, cx), s));
    out[3] = bits_f(c);
}

} // namespace

// The original's slerp (0x252D38), operation for operation: dot in EE float left to right, clamped
// to [-1, 1]; theta = acosf(|dot|); the b coefficient is negated when dot <= 0; theta < 1e-5 copies
// a; otherwise out = (a * sin(theta*(1-t)) + b * sin(theta*t)) * (1 / sin(theta)).
void slerp_short(const float* a, const float* b, float t, float* out) {
    using namespace ee;
    u32 d = mul(f_bits(a[0]), f_bits(b[0]));
    for (int i = 1; i < 4; i++)
        d = add(d, mul(f_bits(a[i]), f_bits(b[i])));
    d = min(d, f_bits(1.0f));
    d = max(d, f_bits(-1.0f));
    u32 ft = f_bits(t), omf = sub(f_bits(1.0f), ft);
    u32 th, s2;
    if (compare(d, 0) > 0) {
        th = sdk_acos(d);
        s2 = sdk_sin(mul(th, ft));
    } else {
        th = sdk_acos(neg(d));
        s2 = neg(sdk_sin(mul(th, ft)));
    }
    u32 s1 = sdk_sin(mul(th, omf));
    if (compare(abs(th), f_bits(1e-5f)) < 0) { // theta tiny: keep frame a
        for (int i = 0; i < 4; i++)
            out[i] = a[i];
        return;
    }
    u32 inv = div(f_bits(1.0f), sdk_sin(th));
    for (int i = 0; i < 4; i++)
        out[i] = bits_f(mul(add(mul(f_bits(a[i]), s1), mul(f_bits(b[i]), s2)), inv));
}

// The SDK libm routines the slerp calls (facts from 0x297B30 sinf, 0x298228 acosf, 0x299310
// sqrt, 0x299EF0 / 0x299448 polynomials; §5.7). All arithmetic is EE float, in the original's
// order of operations.

// 0x299310: bit-by-bit square root of a positive float, rounded up when inexact.
u32 sdk_sqrt(u32 x) {
    if ((x & 0x7FFFFFFFu) == 0)
        return x;
    int e = s32(x) >> 23;
    if (e == 0) { // denormal: renormalize
        int s = 0;
        while (!(x & 0x800000)) {
            x <<= 1;
            s++;
        }
        e = 1 - s;
    }
    s32 rem = s32((x & 0x7FFFFFu) | 0x800000u) << ((e - 0x7F) & 1);
    rem <<= 1;
    s32 acc = 0;
    u32 out = 0, bit = 0x1000000;
    do {
        s32 trial = acc + s32(bit);
        if (trial <= rem) {
            rem -= trial;
            acc = trial + s32(bit);
            out += bit;
        }
        bit >>= 1;
        rem <<= 1;
    } while (bit);
    if (rem)
        out += out & 1;
    return (out >> 1) + 0x3F000000u + u32((e - 0x7F) >> 1) * 0x800000u;
}

// 0x299EF0(x, 0, 0): sin(x) for small |x|, Horner in x^2 from the x^11 term down.
u32 sin_poly(u32 x) {
    using namespace ee;
    if (abs(x) == 0)
        return x;
    u32 f2 = mul(x, x), f3 = mul(f2, x);
    u32 f1 = add(mul(f2, f_bits(1.589691e-10f)), f_bits(-2.505076e-08f));
    f1 = add(mul(f2, f1), f_bits(2.7557314e-06f));
    f1 = add(mul(f2, f1), f_bits(-0.0001984127f));
    f1 = add(mul(f2, f1), f_bits(0.008333334f));
    return add(x, mul(f3, add(mul(f2, f1), f_bits(-0.16666667f))));
}

// 0x299448: cos(hi + lo) with the argument split into two floats (Kahan compensation).
u32 cos_poly(u32 hi, u32 lo) {
    using namespace ee;
    u32 ahi = abs(hi);
    if (ahi < 0x32000000u && hi == 0)
        return f_bits(1.0f);
    u32 f3 = mul(hi, hi);
    u32 f2 = add(mul(f3, f_bits(-1.1359648e-11f)), f_bits(2.0875723e-09f));
    f2 = add(mul(f3, f2), f_bits(-2.7557314e-07f));
    f2 = add(mul(f3, f2), f_bits(2.4801588e-05f));
    f2 = add(mul(f3, f2), f_bits(-0.0013888889f));
    f2 = add(mul(f3, f2), f_bits(0.041666668f));
    u32 corr = sub(mul(f3, mul(f3, f2)), mul(hi, lo)); // hi^4 * P - hi * lo (two hi^2 muls, as traced)
    if (ahi < 0x3E99999Au)
        return sub(f_bits(1.0f), sub(mul(f3, f_bits(0.5f)), corr));
    u32 f1 = ahi < 0x3F480001u ? ahi - 0x01000000u : f_bits(0.28125f);
    return sub(sub(f_bits(1.0f), f1), sub(sub(mul(f3, f_bits(0.5f)), f1), corr));
}

// 0x297B30: sin(x) for |x| < 3*pi/4 — the small polynomial, or a pi/2 reduction (hi + lo) into
// the cos polynomial with the sign of the quadrant.
u32 sdk_sin(u32 x) {
    using namespace ee;
    u32 ax = abs(x);
    if (ax < 0x3F490FD9u)
        return sin_poly(x);
    bool special = (x & 0x7FFFFFF0u) == 0x3FC90FD0u; // the split near +-pi/2 uses a finer lo
    if (x & 0x80000000u) {
        u32 r = add(x, f_bits(1.5707855f));
        u32 c = special ? f_bits(6.0771e-11f) : f_bits(1.0804334e-05f);
        if (special)
            r = add(r, f_bits(1.0804273e-05f));
        u32 hi = add(r, c);
        return neg(cos_poly(hi, add(sub(r, hi), c)));
    }
    u32 r = sub(x, f_bits(1.5707855f));
    u32 c = special ? f_bits(6.0771e-11f) : f_bits(1.0804334e-05f);
    if (special)
        r = sub(r, f_bits(1.0804273e-05f));
    u32 hi = sub(r, c);
    return cos_poly(hi, sub(sub(r, hi), c));
}

// 0x299EF0(x, lo, 1): sin(x + lo) with the first-order correction lo * cos(x) (the reduced
// argument arrives as a hi + lo pair).
u32 sin_corr(u32 x, u32 lo) {
    using namespace ee;
    u32 f2 = mul(x, x), f3 = mul(f2, x);
    u32 f1 = add(mul(f2, f_bits(1.589691e-10f)), f_bits(-2.505076e-08f));
    f1 = add(mul(f2, f1), f_bits(2.7557314e-06f));
    f1 = add(mul(f2, f1), f_bits(-0.0001984127f));
    f1 = add(mul(f2, f1), f_bits(0.008333334f));
    u32 t = sub(mul(f2, sub(mul(lo, f_bits(0.5f)), mul(f3, f1))), lo);
    return sub(x, sub(t, mul(f3, f_bits(-0.16666667f))));
}

// 0x297988: cos(x) — what the codec's half angle calls (0x252B88). Valid for |x| < 3*pi/4, the
// range the codec uses; below pi/4 it is the cos polynomial with lo = 0, above it the same pi/2
// reduction as sdk_sin, dispatched by quadrant: +-sin_corr(hi, lo).
u32 sdk_cos(u32 x) {
    using namespace ee;
    u32 ax = abs(x);
    if (ax < 0x3F490FD9u)
        return cos_poly(x, 0);
    bool special = (x & 0x7FFFFFF0u) == 0x3FC90FD0u;
    u32 c = special ? f_bits(6.0771e-11f) : f_bits(1.0804334e-05f);
    if (x & 0x80000000u) { // quadrant 3: cos = +sin_corr
        u32 r = add(x, f_bits(1.5707855f));
        if (special)
            r = add(r, f_bits(1.0804273e-05f));
        u32 hi = add(r, c);
        return sin_corr(hi, add(sub(r, hi), c));
    }
    u32 r = sub(x, f_bits(1.5707855f)); // quadrant 1: cos = -sin_corr
    if (special)
        r = sub(r, f_bits(1.0804273e-05f));
    u32 hi = sub(r, c);
    return neg(sin_corr(hi, sub(sub(r, hi), c)));
}

// The acos rational P (six multiplies) and Q (four) of 0x298228, evaluated on x^2 or z.
u32 acos_p(u32 v) {
    using namespace ee;
    u32 p = add(mul(v, f_bits(3.479331e-05f)), f_bits(0.000791535f));
    p = add(mul(v, p), f_bits(-0.040055536f));
    p = add(mul(v, p), f_bits(0.20121253f));
    p = add(mul(v, p), f_bits(-0.32556581f));
    p = add(mul(v, p), f_bits(0.16666667f));
    return mul(v, p);
}
u32 acos_q(u32 v) {
    using namespace ee;
    u32 q = add(mul(v, f_bits(0.077038154f)), f_bits(-0.688284f));
    q = add(mul(v, q), f_bits(2.0209458f));
    q = add(mul(v, q), f_bits(-2.403395f));
    return add(mul(v, q), f_bits(1.0f));
}

// 0x298228: acos(x) on [-1, 1]. |x| < 0.5 is pi/2 - asin; the halves use the sqrt(z) identities
// with z = (1 -+ x)/2 (the negative side also carries the Q rational).
u32 sdk_acos(u32 x) {
    using namespace ee;
    u32 ax = abs(x);
    if (ax == f_bits(1.0f))
        return (x & 0x80000000u) ? f_bits(3.1415927f) : 0u;
    if (ax >= 0x3F800001u)
        return 0; // |x| > 1: the original yields a NaN pattern; never reached from the slerp
    if (ax < 0x3F000000u) {
        if (ax < 0x23000001u)
            return f_bits(1.5707964f);
        u32 x2 = mul(x, x);
        return sub(f_bits(1.5707963f), sub(x, sub(f_bits(7.5497894e-08f), mul(x, div(acos_p(x2), acos_q(x2))))));
    }
    if (x & 0x80000000u) {
        u32 z = mul(add(x, f_bits(1.0f)), f_bits(0.5f));
        u32 s = sdk_sqrt(z);
        u32 v = add(s, sub(mul(div(acos_p(z), acos_q(z)), s), f_bits(7.5497894e-08f)));
        return sub(f_bits(3.1415925f), add(v, v));
    }
    u32 z = mul(sub(f_bits(1.0f), x), f_bits(0.5f));
    u32 s = sdk_sqrt(z);
    u32 f1 = s & 0xFFFFF000u; // sqrt truncated to a 12-bit mantissa
    u32 v = add(f1, add(mul(div(acos_p(z), acos_q(z)), s), div(sub(z, mul(f1, f1)), add(s, f1))));
    return add(v, v);
}

// One channel's 16-byte record from its s16 triple (§5.7 "Values -> records").
void motion_decode_frame(const MotionBank& bank, u32 entry, u32 frame, std::vector<float>& out) {
    size_t mo = bank.motion_offset(entry);
    u32 n = bank.frame_count(entry);
    out.assign(kMotionChannels * 4, 0.f);
    std::vector<s16> vals;
    if (frame + 1 >= n) { // the frame N-1 block
        for (u32 c = 0; c < kMotionChannels * 3; c++)
            vals.push_back(s16(rd16(bank.bank, mo + 2 + 6 * size_t(kMotionChannels) + 2 * size_t(c))));
    } else if (frame == 0) { // the frame 0 block
        for (u32 c = 0; c < kMotionChannels * 3; c++)
            vals.push_back(s16(rd16(bank.bank, mo + 2 + 2 * size_t(c))));
    } else {
        frame_values(bank, mo, frame, vals);
    }
    for (u32 c = 0; c < kMotionChannels; c++)
        channel_record(bank.types[c], vals.data() + 3 * c, out.data() + 4 * c);
}

void motion_decode_time(const MotionBank& bank, u32 entry, float t, std::vector<float>& out) {
    u32 f = u32(std::floor(t));
    u32 fr = ee::sub(f_bits(t), f_bits(float(f))); // the original's t - trunc(t)
    motion_decode_frame(bank, entry, f, out);
    if (ee::compare(fr, f_bits(1e-5f)) >= 0) {
        std::vector<float> nxt;
        motion_decode_frame(bank, entry, f + 1, nxt);
        u32 omf = ee::sub(f_bits(1.0f), fr);
        for (u32 c = 0; c < kMotionChannels; c++) {
            float* a = out.data() + 4 * c;
            const float* b = nxt.data() + 4 * c;
            if (bank.types[c] >= 5 && bank.types[c] <= 8)
                slerp_short(a, b, bits_f(fr), a);
            else { // A * (1 - f) + B * f, the original's blend of the two frames' values
                for (int i = 0; i < 3; i++)
                    a[i] = bits_f(ee::add(ee::mul(f_bits(a[i]), omf), ee::mul(f_bits(b[i]), fr)));
                a[3] = 1.0f;
            }
        }
    }
}

} // namespace t4r
