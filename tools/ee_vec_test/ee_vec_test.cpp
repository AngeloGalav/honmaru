// The EE's arithmetic in its quick forms against the slow ones it was measured with: the multiplier's lost carry in short, and four
// numbers at a time (core/base/ee_vec.h), which only an ARM build has. No disc needed.
//   ee_vec_test [millions of rounds, default 4] [seed]

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "base/certain.h"
#include "base/ee_vec.h"

using namespace t4r;

namespace {
u64 state = 0x9E3779B97F4A7C15ull;
u32 any() {
    state ^= state << 13, state ^= state >> 7, state ^= state << 17;
    return u32(state >> 20);
}
// Numbers as the game has them, and the odd ones: round ones, close ones, nothing, the smallest and the largest.
u32 number() {
    const u32 r = any(), k = r & 15;
    u32 m = any() & 0x7FFFFF;
    if (k < 3)
        m = 0;
    else if (k < 5)
        m &= 0x7F0000 | (0xFFFFu << (r >> 8 & 15) & 0xFFFF);
    else if (k == 5)
        m = r & 0x100 ? 0x7FFFFF : 1;
    u32 e = 100 + (any() % 56);
    switch (r >> 4 & 31) {
    case 0: e = 0; break;
    case 1: e = any() & 255; break;
    case 2: e = 255 - (any() & 3); break;
    case 3: e = any() & 3; break;
    case 4: case 5: case 6: e = 127; break;
    }
    return (any() & 0x80000000u) | e << 23 | m;
}
// Nothing far from one, so that sums cancel and no product is out of bounds; zeros and round numbers among them.
u32 tame() {
    const u32 r = any(), k = r & 15;
    if (k < 2)
        return r & 0x80000000u;
    const u32 m = k < 5 ? any() & 0x7F0000 : k < 6 ? any() & 0x7FFFFF & (0xFFFFFFu << (r >> 8 & 15)) : any() & 0x7FFFFF;
    return (any() & 0x80000000u) | (r >> 16 & 7 ? 122 + any() % 10 : 90 + any() % 70) << 23 | m;
}
// The rows of the multiplier's low 16 columns, added as its compressors do (docs of ee_float.cpp).
void full(u32 a, u32 b, u32 c, u32& s, u32& k) { s = a ^ b ^ c, k = ((a & b) | (a & c) | (b & c)) << 1; }
void four(u32 a, u32 b, u32 c, u32 d, u32& s, u32& k) {
    u32 s1, c1;
    full(b, c, d, s1, c1), full(s1, a, c1, s, k);
}
bool carry(u32 x, u32 y) {
    u32 r[9], plus = 0;
    for (int i = 0; i < 8; i++) {
        const u32 d = y << 1 >> (2 * i) & 7, neg = d >= 4 && d != 7;
        const u32 m = d == 0 || d == 7 ? 0 : d == 3 || d == 4 ? 2 * x : x;
        r[i] = ((neg ? ~m : m) << (2 * i)) | plus, plus = neg << (2 * i);
    }
    u32 a, b, c, d, e, f, s, k;
    four(r[0], r[1], r[2], r[3], a, b), four(r[4], r[5], r[6], r[7], c, d), four(a, b, c, d, e, f), four(e, f, plus, 0, s, k);
    return ((s & 0xFFFF) + (k & 0xFFFF)) >> 16;
}
// The divider's recurrence, digit by digit, in 64 bits and with no tricks (ee_float.cpp tells how it was measured): a remainder in sum and
// carry form with `point` fraction bits, a digit of -1, 0 or 1 from the top of both, and what the digit adds.
int digit(u64 vs, u64 vc, int point) {
    const u32 top = u32((vs >> (point - 2)) + (vc >> (point - 2))) & 7, low = u32((vs | vc) >> (point - 3)) & 1;
    return top == 7 || (top == 0 && !low) ? 0 : top >= 4 ? -1 : 1;
}
u32 quotient(u32 x, u32 y) {
    const u64 all = 0xFFFFFFFF, d = u64(y) << 1;
    u64 s = x, c = 0, vs = s, vc = 0;
    s64 q = 0;
    for (int j = 0; j < 25; j++) {
        const int k = digit(vs, vc, 25);
        const u64 s2 = s << 1 & all, c2 = c << 1 & all, m = k == 0 ? 0 : k > 0 ? ~d & all : d;
        s = s2 ^ c2 ^ m, c = (((s2 & c2) | (s2 & m) | (c2 & m)) << 1 | (k > 0)) & all;
        vs = k ? s : s2, vc = k ? c : c2, q = 2 * q + k;
    }
    return u32(q >> (q >> 24 ? 1 : 0)) & 0xFFFFFF;
}
u32 root(u32 x, bool odd) {
    const u64 all = 0xFFFFFFFF;
    u64 s = u64(x) << int(odd), c = 0, vs = s, vc = 0;
    s64 r = 0;
    for (int j = 0; j < 25; j++) {
        const int k = digit(vs, vc, 26);
        const s64 step = s64(1) << (24 - j);
        const u64 s2 = s << 1 & all, c2 = c << 1 & all, m = (k == 0 ? 0 : k > 0 ? ~u64(r + step) : u64(r - step)) & (all ^ 1);
        s = s2 ^ c2 ^ m, c = (((s2 & c2) | (s2 & m) | (c2 & m)) << 1 | (k > 0 ? 2 : 0)) & all;
        vs = k ? s : s2, vc = k ? c : c2, r += 2 * step * k;
    }
    return u32(r >> 2) & 0xFFFFFF;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 2)
        state += u64(std::atoi(argv[2])) * 0x2545F4914F6CDD1Dull; // another run of numbers
    const u32 rounds = u32((argc > 1 ? std::atof(argv[1]) : 4) * 1e6);
    u64 bad = 0, tried = 0;
    for (u32 y = 0; y < 0x10000; y++)
        for (const u32 x : {0x800000u, 0xFF0000u, 0xA50000u, 0x800000u | (any() & 0x7F0000), 0x800000u | (any() & 0x7FFFFF), 0x800000u | (any() & 0x7FFFFF)})
            bad += ee::lost_carry(x, 0x800000 | y) != carry(x, 0x800000 | y), tried++;
    std::printf("the lost carry: %llu tried, %llu differ\n", (unsigned long long)tried, (unsigned long long)bad);
    u64 quick[4] = {};
    for (u32 n = 0; n < rounds; n++) { // one at a time, against the slow ones
        const u32 a = n & 1 ? number() : tame(), b = n % 8 == 0 ? (a ^ 0x80000000u) + (any() & 7) : n & 2 ? number() : tame();
        quick[0] += ee::fast::add(a, b) != ee::add(a, b, ee::Round::Chop);
        quick[1] += ee::fast::mul(a, b) != ee::mul(a, b, nullptr);
        for (const int bits : {0, 4, 12, 15}) {
            const double v = std::trunc(std::ldexp(ee::to_double(a), bits));
            quick[2] += ee::to_fixed(a, bits) != (v >= 2147483647.0 ? 0x7FFFFFFF : v <= -2147483648.0 ? s32(0x80000000u) : s32(v));
        }
        quick[3] += double(ee::to_host(a)) != ee::to_double(a) && (a >> 23 & 255) != 255;
    }
    std::printf("one at a time: add %llu, mul %llu, to_fixed %llu, to_host %llu differ\n", (unsigned long long)quick[0], (unsigned long long)quick[1],
                (unsigned long long)quick[2], (unsigned long long)quick[3]);
    bad += quick[0] + quick[1] + quick[2] + quick[3];
    u64 slow[2] = {};
    for (u32 n = 0; n < rounds; n++) {
        const u32 x = 0x800000 | (n & 3 ? any() & 0x7FFFFF : any() & 0x7F0000), y = 0x800000 | (n & 12 ? any() & 0x7FFFFF : any() & 0x7F0000);
        slow[0] += (ee::div(0x3F800000 | (x & 0x7FFFFF), 0x3F800000 | (y & 0x7FFFFF)) & 0x7FFFFF) != (quotient(x, y) & 0x7FFFFF);
        slow[1] += (ee::sqrt((n & 1 ? 0x3F800000 : 0x40000000) | (x & 0x7FFFFF)) & 0x7FFFFF) != (root(x, !(n & 1)) & 0x7FFFFF);
    }
    std::printf("against the divider digit by digit: %llu quotients, %llu roots differ\n", (unsigned long long)slow[0], (unsigned long long)slow[1]);
    u64 all = 0;
    const u32 part = argc > 2 ? u32(std::atoi(argv[2])) & 7 : 0; // every root there is, an eighth by the seed
    for (u32 k = part; k < 1u << 24; k += 8)
        all += (ee::sqrt(k + 0x3F800000) & 0x7FFFFF) != (root(0x800000 | (k & 0x7FFFFF), k >> 23 & 1) & 0x7FFFFF);
    std::printf("every eighth root from %u: %llu differ\n", part, (unsigned long long)all);
    bad += slow[0] + slow[1] + all;
    u64 sides[3] = {}, wrongs = 0; // what floats say of a distance where they are sure
    for (u32 n = 0; n < rounds; n++) {
        const auto place = [&] { return n % 4 == 3 ? number() : (any() & 0x80000000u) | (127 + any() % 14) << 23 | (any() & 0x7FFFFF); };
        const u32 ax = place(), az = place(), bx = n & 4 ? ax + any() % 4096 : place(), bz = n & 8 ? az + any() % 4096 : place(), dx = ee::sub(ax, bx), dz = ee::sub(az, bz);
        const u32 square = ee::madd(ee::mul(dx, dx, nullptr), dz, dz, nullptr);
        const u32 limit = n % 5 == 0 ? number() : square + any() % 8192 - 4096; // often a hair away
        const auto side = ee::square_distance(ax, az, bx, bz, limit);
        const int is = ee::compare(square, limit);
        sides[int(side)]++, wrongs += side == ee::Side::within ? is >= 0 : side == ee::Side::beyond && is <= 0;
    }
    std::printf("distances: %llu wrong\n", (unsigned long long)wrongs);
    if (!sides[1] || !sides[2])
        wrongs++;
    bad += wrongs;
#if T4R_EE_VEC
    u64 wrong[4] = {};
    for (u32 n = 0; n < rounds; n++) {
        u32 a[4], b[4], c[4], r[3][4];
        for (u32 k = 0; k < 4; k++) {
            a[k] = number(), b[k] = number(), c[k] = number();
            if (n % 8 == 0) // close to each other, for what is left of a difference
                b[k] = (a[k] ^ 0x80000000u) + (any() & 7);
        }
        ee::v4::store(r[0], ee::v4::add(ee::v4::load(a), ee::v4::load(b)));
        ee::v4::store(r[1], ee::v4::mul(ee::v4::load(a), ee::v4::load(b)));
        ee::v4::store(r[2], ee::v4::madd(ee::v4::load(c), ee::v4::load(a), ee::v4::load(b)));
        for (u32 k = 0; k < 4; k++) {
            const u32 s[3] = {ee::add(a[k], b[k], ee::Round::Chop), ee::mul(a[k], b[k], nullptr), ee::madd(c[k], a[k], b[k], nullptr)};
            for (u32 j = 0; j < 3; j++)
                if (r[j][k] != s[j] && wrong[j]++ < 3)
                    std::printf("%s %08X %08X (%08X): %08X, not %08X\n", j == 0 ? "add" : j == 1 ? "mul" : "madd", a[k], b[k], c[k], r[j][k], s[j]);
        }
    }
    u32 m[16], v[16], to[16];
    for (u32 n = 0; n < rounds / 2; n++) {
        for (u32 k = 0; k < 16; k++)
            m[k] = n % 4 ? tame() : number(), v[k] = n % 4 ? tame() : number();
        if (n % 4 == 1) // two products alike but for their sign, or nearly
            for (u32 k = 0; k < 4; k++)
                m[4 + k] = (m[k] ^ 0x80000000u) + (n & 8 ? any() & 3 : 0), v[4 * k + 1] = v[4 * k];
        if (n & 16) // places and directions, as nearly all are; and nothing but signs to add up
            for (u32 k = 0; k < 4; k++) {
                const u32 what = any();
                v[4 * k + 3] = what & 1 ? 0x3F800000 : (what >> 1 & 1) << 31;
                if ((what >> 2 & 7) == 0)
                    for (u32 j = 0; j < 3; j++)
                        v[4 * k + j] = any() & 0x80000000u;
            }
        ee::v4::rows(m, v, to, 4);
        for (u32 k = 0; k < 16; k++) {
            const u32* w = v + (k & ~3u);
            u32 x = ee::mul(m[k & 3], w[0], nullptr);
            for (u32 j = 1; j < 4; j++)
                x = ee::madd(x, m[4 * j + (k & 3)], w[j], nullptr);
            wrong[3] += to[k] != x;
        }
    }
    u64 turns = 0, thirds = 0;
    for (u32 n = 0; n < rounds / 4; n++) {
        u32 q[4], r[12];
        for (u32& x : q)
            x = n % 4 == 3 ? number() : n % 4 == 2 ? tame() : any() % 9 == 0 ? any() & 0x80000000u : (any() & 0x80000000u) | (118 + any() % 9) << 23 | (any() & 0x7FFFFF);
        ee::v4::quat_rows(q, r);
        const auto two = [](u32 x) { return ee::add(x, x); };
        const auto less = [](u32 x) { return ee::sub(ee::sub(0x3F800000, x), x); };
        const auto by = [&](u32 a, u32 b) { return ee::mul(q[a], q[b], nullptr); };
        const u32 w[12] = {less(ee::add(by(1, 1), by(2, 2))), two(ee::sub(by(1, 0), by(3, 2))), two(ee::add(by(2, 0), by(3, 1))), 0,
                           two(ee::add(by(1, 0), by(3, 2))), less(ee::add(by(0, 0), by(2, 2))), two(ee::sub(by(2, 1), by(3, 0))), 0,
                           two(ee::sub(by(2, 0), by(3, 1))), two(ee::add(by(2, 1), by(3, 0))), less(ee::add(by(0, 0), by(1, 1))), 0};
        for (u32 k = 0; k < 12; k++)
            turns += r[k] != w[k];
        for (u32 k = 0; k < 16; k++) // three rows only: the fourth is -0 by 0
            m[k] = k > 11 ? 0x80000000u : n % 4 ? tame() : number(), v[k] = k % 4 == 3 ? 0 : n % 4 ? tame() : number();
        ee::v4::rows(m, v, to, 3);
        for (u32 k = 0; k < 12; k++) {
            const u32* x = v + (k & ~3u);
            thirds += to[k] != ee::madd(ee::madd(ee::mul(m[k & 3], x[0], nullptr), m[4 + (k & 3)], x[1], nullptr), m[8 + (k & 3)], x[2], nullptr);
        }
    }
    std::printf("quaternions' turns: %llu, three rows: %llu differ\n", (unsigned long long)turns, (unsigned long long)thirds);
    bad += turns + thirds;
    std::printf("four at a time, %u rounds: add %llu, mul %llu, madd %llu, rows %llu differ\n", rounds, (unsigned long long)wrong[0], (unsigned long long)wrong[1],
                (unsigned long long)wrong[2], (unsigned long long)wrong[3]);
    bad += wrong[0] + wrong[1] + wrong[2] + wrong[3];
#else
    std::printf("four at a time: not in this build (%u rounds left out)\n", rounds);
#endif
    return bad != 0;
}
