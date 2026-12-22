#pragma once

// The SDK libm sinf/cosf/tanf family (J4): the originals' 0x297B30 (sinf), 0x297988 (cosf),
// 0x297C20 (tanf), their range reducer 0x298F30 and the polynomial kernels 0x299EF0 / 0x299448
// / 0x299FF8. Facts in
// docs/specs/sdk_libm.md. Raw IEEE-754 single-precision bits in and out, every arithmetic step
// through the shared PS2 float model (t4r::ee), so the port and the interpreter agree bit for
// bit over the whole float range: finite |x| > 201.060546875 goes through the Payne-Hanek
// kernel 0x2995A0, which the fight core does reach (the limb solve's angles can saturate).

#include "base/bytes.h"

namespace t4r::sdk {

// cosf (the original's 0x297988).
u32 cosf(u32 x);

// fabsf (the original's 0x297A70): the absolute value by integer AND of the sign bit
// (sdk_libm.md), so NaN payloads pass through unchanged like the original.
inline u32 fabsf(u32 x) { return x & 0x7FFFFFFFu; }

// isnanf (the original's 0x29A3A0, sdk_libm.md): 1 for NaN only —
// (0x7F800000 − (bits & 0x7FFFFFFF)) >> 31. Named is_nanf because isnanf is a glibc macro.
inline u32 is_nanf(u32 x) { return (0x7F800000u - (x & 0x7FFFFFFFu)) >> 31; }

// sinf (the original's 0x297B30).
u32 sinf(u32 x);

// tanf (the original's 0x297C20).
u32 tanf(u32 x);

// __kernel_tanf (the original's 0x299FF8): tan of x (+ correction y) already reduced to
// |x| <= ~0.6744, or folded to π/4 by the negating upper band; n is the ±1 quadrant sign.
u32 kernel_tanf(u32 x, u32 y, s32 n);

// __kernel_cosf (the original's 0x299448): cos of a value already reduced to |x| <= pi/4,
// with y the reduction's correction term. The original's third argument is ignored (it
// re-derives everything from |x|).
u32 kernel_cosf(u32 x, u32 y);

// __kernel_sinf (the original's 0x299EF0). reduced selects the original's a1 != 0 form, the
// one used after range reduction (the direct form folds y = 0 differently).
u32 kernel_sinf(u32 x, u32 y, bool reduced);

// __ieee754_rem_pio2f (the original's 0x298F30): reduces x into r + c (r + c ~= x - n*pi/2,
// |r + c| <= pi/4) and returns the quadrant n (negative when x is). For finite
// |x| > 201.060546875 n is the Payne-Hanek kernel's n & 7, with x's sign.
struct RemPio2 {
    s32 n;
    u32 r, c;
};
RemPio2 rem_pio2f(u32 x);

// scalbnf (the original's 0x29A3C8) and floorf (0x29A2B8), the Payne-Hanek kernel's helpers.
u32 scalbnf(u32 x, s32 n);
u32 floorf(u32 x);

// The Payne-Hanek tables, for the ROM check: 2/pi byte i (0x353898, 198 words) and pi/2
// piece k (0x353C90, 11 words).
inline constexpr u32 kTwoOverPiCount = 198, kPiO2PieceCount = 11;
u32 two_over_pi(u32 i);
u32 pio2_piece(u32 k);

// The game's own sine polynomial (the original's 0x1D4450), the FPU form of the VU0 one at
// 0x1D4C60: same table at 0x2B6330, same sum, evaluated in the FPU accumulator as
// x² = x·x, x³ = x²·x, then one more ·x² per power, and the accumulator built as
// acc = 0 + x, acc += x³·c3, acc += x⁵·c2, acc += x⁷·c1, f0 = x⁹·c0 + acc. Callers reduce
// the angle into +-pi/2 first (0x1D4498, 0x1D44E8).
u32 sin_poly(u32 x);

// fn @ 0x1D44E8(f12 = x): cos(x) through the same polynomial — with c = pi/2 at 0x355158,
// `a = (x < 0) ? x + c : c - x` and the result sin_poly(a). Accurate for |x| up to about pi.
// Not the SDK libm cosf (0x297988) and not t4r::disc::cos_poly.
u32 cos_poly(u32 x);

// fn @ 0x1D4498(f12 = x): sin(x) through the same polynomial, folding x into +-pi/2 first —
// pi/2 at 0x355150 and pi at 0x355154: x' = pi - x when x > pi/2, -pi - x when x < -pi/2,
// else x, and the result sin_poly(x'). Accurate for |x| up to about 3*pi/2.
u32 sin_poly_fold(u32 x);

} // namespace t4r::sdk
