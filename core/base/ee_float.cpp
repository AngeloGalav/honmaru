// PS2 single-precision arithmetic; see ee_float.h.

#include "base/ee_float.h"

#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstring>

namespace t4r::ee {

namespace {
inline u64 dbits(double d) {
    u64 b;
    std::memcpy(&b, &d, 8);
    return b;
}
inline double from_dbits(u64 b) {
    double d;
    std::memcpy(&d, &b, 8);
    return d;
}
} // namespace

// Bit manipulation, not libm: these run once or twice per emulated FPU operation.
double to_double(u32 bits) {
    u32 e = (bits >> 23) & 0xFF;
    u64 sign = u64(bits & 0x80000000u) << 32;
    if (e == 0) return from_dbits(sign);
    return from_dbits(sign | (u64(e + (1023 - 127)) << 52) | (u64(bits & 0x7FFFFF) << 29));
}

u32 from_double(double v, Round r, Flags* f) {
    u64 b = dbits(v);
    u32 sign = u32(b >> 32) & 0x80000000u;
    int de = int((b >> 52) & 0x7FF);
    if (de == 0x7FF) {
        if (b & 0xFFFFFFFFFFFFFull) { // NaN
            if (f) f->invalid = true;
            return kMaxPos;
        }
        if (f) f->overflow = true;
        return sign | 0x7FFFFFFFu;
    }
    if (de == 0) { // zero, or a double denormal: far below the smallest PS2 normal
        if ((b << 1) && f) f->underflow = true;
        return sign;
    }
    u64 m = b & 0xFFFFFFFFFFFFFull;
    u32 top = u32(m >> 29);
    if (r == Round::Nearest) { // ties to even
        u64 rest = m & ((1ull << 29) - 1), half = 1ull << 28;
        if (rest > half || (rest == half && (top & 1))) {
            if (++top == 0x800000u) {
                top = 0;
                ++de;
            }
        }
    }
    int field = de - 1023 + 127;
    if (field <= 0) {
        if (f) f->underflow = true;
        return sign;
    }
    if (field > 255) {
        if (f) f->overflow = true;
        return sign | 0x7FFFFFFFu;
    }
    return sign | (u32(field) << 23) | top;
}

u32 from_host(float v) {
    u32 b;
    std::memcpy(&b, &v, 4);
    u32 e = (b >> 23) & 0xFF;
    if (e == 0) return b & 0x80000000u;
    if (e == 255) return (b & 0x7FFFFF) ? kMaxPos : (b & 0x80000000u) | 0x7FFFFFFFu;
    return b;
}

// Drops the low bits of the smaller operand like the PS2 adder's alignment
// (one guard bit, no sticky bit). Operands with exponent 0 are already zero.
static void align_operands(u32& a, u32& b) {
    int ea = int((a >> 23) & 0xFF), eb = int((b >> 23) & 0xFF);
    int d = ea - eb;
    if (d >= 25) b &= 0x80000000u;
    else if (d > 1) b &= 0xFFFFFFFFu << (d - 1);
    else if (d <= -25) a &= 0x80000000u;
    else if (d < -1) a &= 0xFFFFFFFFu << (-d - 1);
}

static u32 zero_if_denormal(u32 a) { return ((a >> 23) & 0xFF) ? a : (a & 0x80000000u); }

u32 add(u32 a, u32 b, Round r, Flags* f) {
    a = zero_if_denormal(a);
    b = zero_if_denormal(b);
    align_operands(a, b);
    double s = to_double(a) + to_double(b); // exact after alignment
    if (s == 0.0) {
        // IEEE: x + (-x) = +0 (round toward zero too); -0 + -0 = -0.
        bool neg = (a & b & 0x80000000u) != 0;
        return neg ? 0x80000000u : 0;
    }
    return from_double(s, r, f);
}

u32 sub(u32 a, u32 b, Round r, Flags* f) { return add(a, neg(b), r, f); }

namespace {
inline void full_add(u32 a, u32 b, u32 c, u32& s, u32& k) {
    const u32 t = a ^ b;
    s = t ^ c, k = ((a & b) | (t & c)) << 1;
}
inline void compress42(u32 a, u32 b, u32 c, u32 d, u32& s, u32& k) {
    u32 s1, c1;
    full_add(b, c, d, s1, c1);
    full_add(s1, a, c1, s, k);
}
} // namespace

constexpr u64 kKept = 0x33CCCCCC33333333ull; // by y's bits 10 to 15, its bits 1, 3, 5, 7 and 9 being 0

// The EE's multiplier as measured: radix-4 Booth rows of a's mantissa by b's (a digit of -0 is a zero row; a negative row is
// the one's complement, its +1 placed in the next row at the row's own column), four 4:2 compressors and a 3:2 in three
// levels (rows 0-3, 4-7, 8-11 and 12 alone), then a carry-propagate add of the two vectors above column 16 only: the carry
// out of the low 16 columns is lost, so a product is now and then one below the chopped exact one.
// Only that carry is worked out, from the low 16 columns, where rows 8 to 12 have nothing but row 7's +1.
bool lost_carry(u32 x, u32 y) {
    // A power of two, a small whole number and the like: with nothing in x's low 16 bits only y's count, and the carry stays for
    // 1,024 of their values. tools/ee_vec_test goes through all of them.
    if (!(x & 0xFFFF))
        return (y & 0x2AA) || !(kKept >> (y >> 10 & 63) & 1);
    const u32 digits = y << 1;
    u32 r[9], plus = 0;
    for (int i = 0; i < 8; ++i) {
        const u32 d = digits >> (2 * i) & 7, neg = (d >> 2) & u32(d != 7); // -2, 1, 1 for its bits
        const u32 m = d == 0 || d == 7 ? 0 : d == 3 || d == 4 ? x << 1 : x;
        r[i] = ((neg ? ~m : m) << (2 * i)) | plus;
        plus = neg << (2 * i);
    }
    r[8] = plus;
    u32 s0, c0, s1, c1, s3, c3, s, c;
    compress42(r[0], r[1], r[2], r[3], s0, c0);
    compress42(r[4], r[5], r[6], r[7], s1, c1);
    compress42(s0, c0, s1, c1, s3, c3);
    compress42(s3, c3, r[8], 0, s, c);
    return ((s & 0xFFFF) + (c & 0xFFFF)) >> 16;
}

u32 carry(u32 a, u32 b, u32 r) {
    if (loose()) return r;
    if (!(r << 1)) return r;
    const u32 x = (a & 0x7FFFFFu) | 0x800000u, y = (b & 0x7FFFFFu) | 0x800000u;
    // The bit at 23 counts too where the product has 48 bits: then the result's exponent is one more than the two make.
    if (((r >> 23) - (a >> 23) - (b >> 23) + 127 & 0xFF) && (x * y & 0x800000u)) return r;
    return r - lost_carry(x, y);
}

u32 mul(u32 a, u32 b, Flags* f) {
    const u32 sign = (a ^ b) & 0x80000000u;
    const u32 ea = (a >> 23) & 0xFF, eb = (b >> 23) & 0xFF;
    if (!ea || !eb) return sign;
    const u64 x = (a & 0x7FFFFFu) | 0x800000u, y = (b & 0x7FFFFFu) | 0x800000u;
    u64 p = x * y;
    const u32 hi = u32(p >> 47) & 1;
    // The lost carry is one unit of column 16: it can only move the result when the bits below the result's last place are
    // under 2^16, so only then does it need working out.
    if ((p & ((u64(1) << (23 + hi)) - 1)) < (u64(1) << 16) && (y & 0xFFFF) && lost_carry(u32(x), u32(y))) p -= u64(1) << 16;
    const u32 top = u32(p >> 47) & 1;
    const s32 e = s32(ea + eb) - 127 + s32(top);
    if (e <= 0) {
        if (f) f->underflow = true;
        return sign;
    }
    if (e > 255) {
        if (f) f->overflow = true;
        return sign | 0x7FFFFFFFu;
    }
    return sign | (u32(e) << 23) | (u32(p >> (23 + top)) & 0x7FFFFFu);
}

namespace {
// The EE's divider as measured: radix-2 SRT on a carry-save remainder of 25 fraction bits (the divisor's mantissa d in
// [1/2, 1), the dividend's x / 2 to start); the digit from the top three bits of the sum and carry vectors added in a 3-bit
// adder, D, and the OR of their fourth bits: 0 when D = -1/2, or D = 0 and the OR is 0, else 1 with D's sign. After a 0
// digit the selection sees the remainder only shifted while the register takes it through the adder with 0. 25 digits
// (weights 2^0 .. 2^-24), never corrected: the top 24 bits are the result, so a quotient is the chopped one or one above.
// In software the digit comes from a table by the four bits of each vector, and what goes into the adder from a table by the digit (no
// branches: the digits are random). No register mask either: bits only move up, and the selection reads fixed places, so 32 bits do.
struct Digits {
    s8 of[256];
    constexpr Digits() : of{} {
        for (u32 k = 0; k < 256; k++) {
            const u32 s = k >> 4, c = k & 15, top = ((s >> 1) + (c >> 1)) & 7, low = (s | c) & 1;
            of[k] = top == 7 || (top == 0 && low == 0) ? 0 : top & 4 ? -1 : 1;
        }
    }
};
constexpr Digits kDigits;
// Which of the two it ends on, by the recurrence itself: the digits are the chopped result's or add up to one more, and then what is left at
// the end is under nothing. So only the remainder is carried on, and the first digit is 1 whatever the numbers.
struct Picks {
    u8 of[256];
    constexpr Picks() : of{} {
        for (u32 k = 0; k < 256; k++) of[k] = u8(kDigits.of[k] + 1);
    }
};
constexpr Picks kPicks;
u32 quotient_above(u32 x, u32 y) {
    const u32 d = y << 1, in[3] = {d, 0, ~d};
    u32 s = (x << 1) ^ ~d, c = ((x << 1) & ~d) << 1 | 1, vs = s, vc = c;
    for (int j = 24; j; --j) {
        const u32 pick = kPicks.of[(vs >> 22 & 15) << 4 | (vc >> 22 & 15)], m = in[pick];
        const u32 s2 = s << 1, c2 = c << 1, x2 = s2 ^ c2, a2 = s2 & c2;
        s = x2 ^ m, c = (a2 | (x2 & m)) << 1 | m >> 31;
        vs = pick == 1 ? s2 : s, vc = pick == 1 ? c2 : c;
    }
    return (s + c) >> 31;
}

// The same unit's square root: the root s built from 0 by 25 digits (weights 2^-1 .. 2^-25) of the same selection, the
// remainder (x' - s^2) 2^j / 2 with x' = X / 4 (X the mantissa in [1, 2), doubled for an odd power) in a register of 26
// fraction bits; the root multiple s + q 2^-(j+2) enters the adder at 25 fraction bits (complemented there, its carry-in at
// that last place). Uncorrected; the top 24 bits of s are the result.
u32 root_above(u32 x, bool odd) {
    constexpr u32 kAdder = ~1u;
    const u32 x1 = x << int(odd) << 1, m1 = ~(1u << 24) & kAdder;
    u32 s = x1 ^ m1, c = (x1 & m1) << 1 | 2, vs = s, vc = c, root = 1u << 25;
    for (u32 step = 1u << 23; step; step >>= 1) {
        const s32 digit = kDigits.of[(vs >> 23 & 15) << 4 | (vc >> 23 & 15)];
        const u32 s2 = s << 1, c2 = c << 1, x2 = s2 ^ c2, a2 = s2 & c2;
        const u32 m = (digit < 0 ? root - step : digit ? ~(root + step) : 0) & kAdder;
        s = x2 ^ m, c = (a2 | (x2 & m)) << 1 | (m >> 31) << 1;
        vs = digit ? s : s2, vc = digit ? c : c2;
        root += u32(digit) * 2 * step;
    }
    return (s + c) >> 31;
}

// Which of the two the recurrence ends on, the chopped result or one above, often shows without its 25 digits. Its remainder is the chopped
// result's own (`v` is that, doubled: what the next digit is chosen by) or that less the divisor, and the digit's rule is certain but for two
// bands: from 1/2 up it is 1, under -1/2 it is -1, from 0 to 1/4 it is 0. So go back from the last digit: where both remainders lead to the
// same one of the two, what came before does not matter. tools/ee_vec_test compares with the whole recurrence.
enum : int { kChopped = 0, kAbove = 1, kUnsettled = -1 };
struct Back {
    int low = kChopped, high = kAbove; // where the chopped remainder leads from here, and where the other
    // One digit back: the chopped result's bit, v, and how far the other lies below; `half` is 1/2. True: settled, or it never will be.
    bool step(u32 bit, u32 v, u32 apart, u32 half) {
        if (bit)
            high = apart - v > half ? low : kUnsettled;
        else if (v >= half)
            low = high;
        else if (v >= half / 2)
            low = kUnsettled;
        return low == high;
    }
};
int quotient_ends(u32 q, u32 rem, u32 y) { // q of 25 digits, rem what is left of x 2^24
    Back back;
    const u32 d = 2 * y;
    for (u32 j = 0, v = 2 * rem; j < 25; ++j, q >>= 1) {
        v += d & (0 - (q & 1));
        if (back.step(q & 1, v, 2 * d, 1u << 24)) return back.low;
        v >>= 1;
    }
    return back.low; // the first remainder is the dividend itself
}
int root_ends(u32 g, u32 rem) { // g the root of 25 digits, rem what is left
    Back back;
    for (u32 j = 25, v = rem; j > 0; --j) {
        const u32 bit = g & 1;
        g >>= 1;
        const u32 s = g << (27 - j);
        v += (s + (1u << (25 - j))) & (0 - bit);
        if (back.step(bit, v, 2 * s + (1u << (27 - j)), 1u << 25)) return back.low;
        v >>= 1;
    }
    return back.low;
}
} // namespace

namespace {
// The last quotients and roots by mantissa: a race step divides the same pairs again and again (about 60% of its divisions
// and square roots repeat one of the last thousand). Direct-mapped, an entry in one word read and written whole (relaxed
// atomics: other threads share it safely), like the sine memo (ee_math.cpp). A quotient's entry holds x's high 13 bits, y's 23
// and the result's 23 (x's low 10 bits are the slot's, given y); a root's the 24-bit key and the result. Bit 63 marks it used.
class Memo {
public:
    bool find(u32 slot, u64 key, u32& r) const {
        const u64 e = e_[slot].load(std::memory_order_relaxed);
        r = u32(e) & 0x7FFFFFu;
        return (e >> 23) == key;
    }
    void put(u32 slot, u64 key, u32 r) { e_[slot].store(key << 23 | (r & 0x7FFFFFu), std::memory_order_relaxed); }

private:
    alignas(64) std::atomic<u64> e_[1024] = {};
};
constinit Memo g_quotients, g_roots;

u32 quotient(u32 x, u32 y) { // (24-bit mantissas)
    const u32 x23 = x & 0x7FFFFFu, y23 = y & 0x7FFFFFu, slot = (x23 ^ (y23 * 0x9E3779B1u >> 22)) & 1023;
    const u64 key = u64(1) << 40 | u64(x23 >> 10) << 23 | y23;
    u32 r;
    if (g_quotients.find(slot, key, r)) return r | 0x800000u;
    // The recurrence is the chopped quotient where it cannot end above it: an exact one, and for x >= y one whose dropped
    // half (the 25th digit, a guard) is under 1/2 (its remainder stays under d, so the 25 digits are within one of q).
    const bool big = x >= y;
    // In doubles, which a processor without a division of whole numbers has: x 2^23 or 2^24 is exact, and the quotient, under 2^25, lies
    // 2^-24 or more from a whole number it isn't, so rounding never takes it to one. The remainder fits 32 bits.
    const u32 up = big ? 23 : 24, chop = u32(double(x) * double(1u << up) / double(y)), rem = (x << up) - chop * y;
    if (rem == 0 || (big && 2 * rem < y)) {
        r = chop;
    } else {
        const int end = big ? quotient_ends(2 * chop + 1, 2 * rem - y, y) : quotient_ends(chop, rem, y);
        r = chop + (end == kUnsettled ? quotient_above(x, y) : u32(end));
    }
    g_quotients.put(slot, key, r);
    return r;
}
u32 root(u32 x, bool odd) {
    const u32 k = (x & 0x7FFFFFu) | u32(odd) << 23, slot = (k * 0x9E3779B1u) >> 22;
    const u64 key = u64(1) << 40 | k;
    u32 r;
    if (g_roots.find(slot, key, r)) return r | 0x800000u;
    // Likewise the chopped root wherever the exact root's 25th bit (the guard) is 0 (checked on every mantissa and parity).
    // n = X 2^48, whose root is sqrt(X) 2^24, exact as a double. A root under 2^25 that is no whole number lies 2^-26 or more from one, so
    // rounding never takes it there and the whole part is right; what is left of n is under 2^26, and its low half tells it.
    const u32 g = u32(std::sqrt(double(x) * (odd ? 0x1p26 : 0x1p25)));
    if ((g & 1) == 0) {
        r = g >> 1;
    } else {
        const int end = root_ends(g, (x << (odd ? 26 : 25)) - g * g);
        r = (g + (end == kUnsettled ? root_above(x, odd) : u32(end))) >> 1;
    }
    g_roots.put(slot, key, r);
    return r;
}
} // namespace

u32 div(u32 a, u32 b, Flags* f) {
    const u32 sign = (a ^ b) & 0x80000000u;
    const u32 ea = (a >> 23) & 0xFF, eb = (b >> 23) & 0xFF;
    if (!eb) {
        if (f) (ea ? f->divzero : f->invalid) = true;
        return sign | kLargest;
    }
    if (!ea) return sign;
    if (loose() && !f) return fast::bits(fast::host(a) / fast::host(b)); // (it chops: one too large is the largest)
    const u32 x = (a & 0x7FFFFFu) | 0x800000u, y = (b & 0x7FFFFFu) | 0x800000u;
    const s32 e = s32(ea) - s32(eb) + 126 + s32(x >= y);
    if (e <= 0) {
        if (f) f->underflow = true;
        return sign;
    }
    if (e > s32(kLargest >> 23)) {
        if (f) f->overflow = true;
        return sign | kLargest;
    }
    return sign | (u32(e) << 23) | (quotient(x, y) & 0x7FFFFFu);
}

u32 sqrt(u32 a, Flags* f) {
    const u32 e = (a >> 23) & 0xFF;
    if (!e) return 0;
    if ((a & 0x80000000u) && f) f->invalid = true;
    if (loose()) return fast::bits(std::sqrt(fast::host(a & 0x7FFFFFFFu)));
    return ((e + 127) >> 1) << 23 | (root((a & 0x7FFFFFu) | 0x800000u, !(e & 1)) & 0x7FFFFFu);
}

// The square root first, then the division (the same unit twice).
u32 rsqrt(u32 a, u32 b, Flags* f) { return div(a, sqrt(b, f), f); }

u32 from_int(s32 v, Round r) { return from_double(double(v), r); }

s32 to_fixed(u32 a, int frac_bits) { // the point moved, then as to_int
    const s32 e = s32((a >> 23) & 0xFF);
    return e ? fast::to_int_of(a, e + frac_bits) : 0;
}

u32 from_fixed(s32 v, int frac_bits) { return from_double(std::ldexp(double(v), -frac_bits), Round::Chop); }

#if !defined(T4R_EXACT)
namespace fast {
u32 far_add(u32 a, u32 b) { return near_add(a, b); }
u32 far_mul(u32 a, u32 b) { return near_mul(a, b); }
} // namespace fast
#endif

} // namespace t4r::ee
