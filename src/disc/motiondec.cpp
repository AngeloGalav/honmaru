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

u32 ee_sin_poly(u32 a) {
    return ee_poly(a);
}

std::pair<u32, u32> ee_sincos_axis(u32 a) {
    using namespace ee;
    u32 cosv = ee_cos(a);
    u32 sn = sqrt(msub(f_bits(1.0f), cosv, cosv));
    return {compare(a, 0) < 0 ? neg(sn) : sn, cosv};
}

namespace {

// s16 angle -> PS2 float radians: x * pi * 2^-15 (§5.7).
u32 angle_rad(s16 x) {
    u32 v = ee::from_int(x);
    return ee::mul(v, f_bits(3.14159274f * (1.0f / 32768.0f)));
}

// One channel's 16-byte record from its s16 triple (§5.7 "Values -> records").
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
    u32 half = ee::mul(angle_rad(v[2]), f_bits(0.5f));
    u32 s = ee_sin_poly(half), c = ee_cos(half);
    // axis = (cos ax * sin ay, -sin ax, cos ax * cos ay); q = (axis * sin(az/2), cos(az/2)).
    out[0] = bits_f(ee::mul(ee::mul(cx, sy), s));
    out[1] = bits_f(ee::mul(ee::neg(sx), s));
    out[2] = bits_f(ee::mul(ee::mul(cx, cy), s));
    out[3] = bits_f(c);
}

// Shortest-arc slerp (§5.7, the routine at 0x252D38 negates b when a.b < 0).
void slerp_short(const float* a, const float* b, float t, float* out) {
    double d = double(a[0]) * b[0] + double(a[1]) * b[1] + double(a[2]) * b[2] + double(a[3]) * b[3];
    float nb[4];
    if (d < 0) {
        for (int i = 0; i < 4; i++)
            nb[i] = -b[i];
        d = -d;
    } else {
        for (int i = 0; i < 4; i++)
            nb[i] = b[i];
    }
    if (d > 0.9999995) {
        for (int i = 0; i < 4; i++)
            out[i] = float(a[i]) + (double(nb[i]) - a[i]) * t;
        return;
    }
    double th = std::acos(d > 1.0 ? 1.0 : d), s = std::sin(th);
    for (int i = 0; i < 4; i++)
        out[i] = float((std::sin((1.0 - t) * th) * a[i] + std::sin(t * th) * nb[i]) / s);
}

} // namespace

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
    float fr = t - float(f);
    motion_decode_frame(bank, entry, f, out);
    if (fr < 1e-5f)
        return;
    std::vector<float> nxt;
    motion_decode_frame(bank, entry, f + 1, nxt);
    for (u32 c = 0; c < kMotionChannels; c++) {
        float* a = out.data() + 4 * c;
        const float* b = nxt.data() + 4 * c;
        if (bank.types[c] >= 5 && bank.types[c] <= 8)
            slerp_short(a, b, fr, a);
        else {
            for (int i = 0; i < 3; i++)
                a[i] = float(double(a[i]) + (double(b[i]) - a[i]) * fr);
            a[3] = 1.0f;
        }
    }
}

} // namespace t4r
