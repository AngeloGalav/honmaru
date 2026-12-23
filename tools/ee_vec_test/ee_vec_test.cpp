// The EE's arithmetic in its quick forms against the slow ones it was measured with: the multiplier's lost carry in short, and four
// numbers at a time (core/base/ee_vec.h), which only an ARM build has. No disc needed.
//   ee_vec_test [millions of rounds, default 4]

#include <cstdio>
#include <cstdlib>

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
} // namespace

int main(int argc, char** argv) {
    const u32 rounds = u32((argc > 1 ? std::atof(argv[1]) : 4) * 1e6);
    u64 bad = 0, tried = 0;
    for (u32 y = 0; y < 0x10000; y++)
        for (const u32 x : {0x800000u, 0xFF0000u, 0xA50000u, 0x800000u | (any() & 0x7F0000), 0x800000u | (any() & 0x7FFFFF), 0x800000u | (any() & 0x7FFFFF)})
            bad += ee::lost_carry(x, 0x800000 | y) != carry(x, 0x800000 | y), tried++;
    std::printf("the lost carry: %llu tried, %llu differ\n", (unsigned long long)tried, (unsigned long long)bad);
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
    std::printf("four at a time, %u rounds: add %llu, mul %llu, madd %llu, rows %llu differ\n", rounds, (unsigned long long)wrong[0], (unsigned long long)wrong[1],
                (unsigned long long)wrong[2], (unsigned long long)wrong[3]);
    bad += wrong[0] + wrong[1] + wrong[2] + wrong[3];
#else
    std::printf("four at a time: not in this build (%u rounds left out)\n", rounds);
#endif
    return bad != 0;
}
