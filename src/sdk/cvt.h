#pragma once

// SDK float conversion helpers (J4). The original treats the bit pattern as plain IEEE-754
// binary32 here, not with the EE FPU's rules. Facts in docs/specs/ai.md.

#include "base/bytes.h"

namespace t4r::sdk {

// The original's 0x29F110 (with its decomposer 0x29E780): convert IEEE-754 bits to u32,
// truncating toward zero. Zero, subnormals, NaN and any negative give 0; +Inf and finite
// values with unbiased exponent >= 32 give 0xFFFFFFFF.
u32 fptoui_sat(u32 x);

// fn @ 0x29E780(x, out): decompose the IEEE-754 bits at u32@x into a 16-byte record at
// out and return the kind. out+4 = the sign bit always. exp = (x >> 23) & 0xFF,
// mant = x & 0x7FFFFF: exp 0 (zero/subnormal) → out+0 = 2, return 2; exp 0xFF with
// mant 0 (+Inf) → out+0 = 4, return 4; exp 0xFF with mant ≠ 0 (NaN) → out+0 = 1 for a
// quiet NaN (mant bit 20) else 0, out+0xC = mant, return 1; else (normal) → out+0 = 3,
// out+8 = exp − 127, out+0xC = (mant << 7) | 0x40000000 (the 24-bit significand scaled
// by 2^30), return 3.
u32 float_decompose(std::span<u8> ram, u32 x, u32 out);

// fn @ 0x29E670(rec) -> f0 bits: rebuilds a float from a float_decompose record, rounding
// the significand at bit 7 (round half to even). With kind = rec+0, sign = rec+4,
// e = s32(rec+8) and a1 = rec+0xC: kind 0/1 (NaN) → exponent 0xFF, mantissa a1 | 0x100000
// (quieted); kind 4 (±Inf) → ±Inf; kind 2 (zero) or a1 = 0 → ±0; else with e < −126:
// a1 >>= (−126 − e) when that shift is < 26 else a1 = 0, exponent 0; with −126 ≤ e < 128:
// exponent e + 127 and a1 += 0x3F unless (a1 & 0x7F) = 0x40, where instead a1 += 0x40 if
// bit 7 is set (the half case rounds to even); a negative a1 after that (bit 31) shifts one
// more and adds 1 to the exponent; then a1 >>= 7. With e ≥ 128 → ±Inf. The result is
// (sign & 1) << 31 | (exponent & 0xFF) << 23 | (a1 & 0x7FFFFF). Meaning of the bit-7 round
// unknown (callers pre-scale the significand).
u32 float_recompose_rounded(std::span<u8> ram, u32 rec);

// fn @ 0x29F1E0(kind, sign, e, significand) -> f0 bits: the register-argument wrapper of
// float_recompose_rounded — it builds the 16-byte record on its stack frame and calls
// 0x29E670, so the result is that of float_recompose_rounded on the four arguments.
u32 float_recompose_rounded_regs(u32 kind, u32 sign, s32 e, u32 sig);

// fn @ 0x29DEC0(x) -> f0 bits: the SDK's double-to-float cast, round to nearest even: it
// decomposes the double (double_decompose) and recomposes through the register wrapper
// (float_recompose_rounded_regs) with significand (significand >> 30) | sticky, where the
// significand is the scaled 53-bit one for kind 3 (so the round point is the float's 23-bit
// fraction and the sticky covers the 29 bits that fall off) and the raw mantissa for the NaN
// kinds; kinds 2 and 4 ignore it (±0 and ±Inf). The u32 dispatcher ABI cannot carry the
// 64-bit a0, so this has no table entry; callers call it directly.
u32 double_to_float(u64 x);

// fn @ 0x29D350(x, out): the double-precision cousin of float_decompose: decompose the
// IEEE-754 double loaded (64-bit) at x into a 0x18-byte record at out and return the kind.
// out+4 = the sign bit always. exp = (x >> 52) & 0x7FF, mant = x & 0xFFFFFFFFFFFFF:
// exp 0 (zero/subnormal) → out+0 = 2, return 2; exp 0x7FF with mant 0 (±Inf) → out+0 = 4,
// return 4; exp 0x7FF with mant ≠ 0 (NaN) → out+0 = 1 for a quiet NaN (mant bit 51) else 0,
// out+0x10 = mant (64-bit), return 1; else (normal) → out+0 = 3, out+8 = exp − 1023,
// out+0x10 = (mant << 8) | 2^60 (the 53-bit significand scaled by 2^60), return 3.
u32 double_decompose(std::span<u8> ram, u32 x, u32 out);

// fn @ 0x29D220(rec, -, a2) -> u64: recompose a double_decompose record (0x18 bytes at rec)
// into a double, rounding to nearest even, and splice it into the template a2: the answer
// keeps a2's bits 48..51 (ORed in), takes the significand into bits 0..51, the exponent
// (a3 & 0x7FF) into bits 52..62 and the record's sign into bit 63. Kind < 2 (NaN) quiets the
// significand (bit 51) and takes exponent 0x7FF; kind 4 (Inf) and kind 2 (zero) take a zero
// significand, 0x7FF and 0 respectively; kind 3 with a zero significand answers ±0. A normal
// with exponent e: e < −1022 truncates the significand right by −1022 − e (0 when that is
// ≥ 57) with exponent 0; −1022 ≤ e < 1024 takes e + 1023 and rounds the 8 low bits to
// nearest even, bumping the exponent when the rounding carries out of the 53-bit significand;
// e ≥ 1024 answers Inf. The second argument is unused.
u64 double_recompose_rounded(ByteSpan ram, u32 rec, u64 a2);

// fn @ 0x29DE90(kind, sign, a2, a3): the register-argument wrapper of double_recompose_rounded
// — it builds the record on its stack frame (+0 kind, +4 sign, +8 the low 32 of a2, +0x10 the
// 64-bit a3) and calls 0x29D220 with a2 as the template. The 64-bit a2 and a3 cannot ride the
// u32 dispatcher ABI, so this has no table entry; callers call it directly.
u64 double_recompose_rounded_regs(u32 kind, u32 sign, u64 a2, u64 mant);

// fn @ 0x29F210(x) -> u64: the SDK's float-to-double cast: decompose the float bits
// (float_decompose) and recompose as a double through the register wrapper
// (double_recompose_rounded_regs), passing the significand as the sign-extended rec+0xC
// shifted left 32 then right 2 (sig << 30, the 2^60 scale) and the sign-extended exponent
// also serving as the template.
u64 float_to_double(u32 x);

// fn @ 0x29DB00(a, b): compares two double_decompose records (0x18 bytes each) and answers
// −1, 0 or 1 when a is below, equal to or above b. A kind of 0 or 1 (a NaN) on either side
// answers 1 (meaning unknown). Otherwise, with the sign at +4, the exponent at +8 and the
// significand at +0x10: Inf vs Inf answers sign(b) − sign(a); Inf vs a finite kind answers
// the Inf's sign (positive 1, negative −1); kind 2 (zero or subnormal, whose mantissa the
// decomposer drops, so subnormals compare equal to zero) vs kind 2 answers 0 and vs a normal
// answers the other side's sign (negative 1, positive −1); two normals with different signs
// answer a's sign, and with equal signs the larger exponent wins, then the larger
// significand, the answer flipped when both are negative.
s32 double_compare(std::span<u8> ram, u32 a, u32 b);

// fn @ 0x29DC18(x, y): the register-argument wrapper of double_compare — it stores both
// doubles on its stack frame, decomposes each (double_decompose) into a record there and
// answers double_compare on the two records. The doubles arrive in the 64-bit a0 and a1,
// which the u32 dispatcher ABI cannot carry, so this has no table entry; callers call it
// directly.
s32 double_compare_regs(u64 x, u64 y);

} // namespace t4r::sdk
