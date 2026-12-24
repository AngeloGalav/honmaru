#pragma once

#include "base/bytes.h"

namespace t4r::divider {

// The divider's recurrence, digit by digit, in 64 bits and with no tricks (ee_float.cpp tells how it was measured): a remainder in sum and
// carry form with `point` fraction bits, a digit of -1, 0 or 1 from the top of both, and what the digit adds.
inline int digit(u64 vs, u64 vc, int point) {
    const u32 top = u32((vs >> (point - 2)) + (vc >> (point - 2))) & 7, low = u32((vs | vc) >> (point - 3)) & 1;
    return top == 7 || (top == 0 && !low) ? 0 : top >= 4 ? -1 : 1;
}
inline u32 quotient(u32 x, u32 y) {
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
inline u32 root(u32 x, bool odd) {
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

} // namespace t4r::divider
