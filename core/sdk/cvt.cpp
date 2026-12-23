#include "sdk/cvt.h"

#include <array>
#include <span>

namespace t4r::sdk {

u32 fptoui_sat(u32 x) {
    const u32 mant = x & 0x7FFFFFu;
    const u32 exp = (x >> 23) & 0xFFu;
    if (exp == 0) // zero or subnormal: the decomposer reports kind 2
        return 0;
    if (x >> 31) // the sign is tested before the infinity kind
        return 0;
    if (exp == 0xFF)
        return mant == 0 ? 0xFFFFFFFFu : 0u; // +Inf saturates; NaN returns 0
    const u32 m = (mant << 7) | 0x40000000u; // 24-bit significand with the implicit bit
    const s32 e = s32(exp) - 127;
    if (e < 0)
        return 0;
    if (e >= 32)
        return 0xFFFFFFFFu;
    if (e < 31)
        return m >> (30 - e);
    return m << 1;
}

u32 float_decompose(std::span<u8> ram, u32 x, u32 out) {
    const u32 v = rd32(ram, x);
    const u32 exp = (v >> 23) & 0xFFu, mant = v & 0x7FFFFFu;
    wr32(ram, out + 4, v >> 31);
    if (exp == 0) {
        wr32(ram, out, 2);
        return 2;
    }
    if (exp == 0xFF) {
        if (mant == 0) {
            wr32(ram, out, 4);
            return 4;
        }
        wr32(ram, out, (mant & 0x100000u) ? 1u : 0u); // quiet NaN (bit 20) → 1
        wr32(ram, out + 0xC, mant);
        return 1;
    }
    wr32(ram, out + 8, exp - 127);
    wr32(ram, out + 0xC, (mant << 7) | 0x40000000u);
    wr32(ram, out, 3);
    return 3;
}

u32 float_recompose_rounded(std::span<u8> ram, u32 rec) {
    return float_recompose_rounded_regs(rd32(ram, rec), rd32(ram, rec + 4),
                                        s32(rd32(ram, rec + 8)), rd32(ram, rec + 0xC));
}

u32 float_recompose_rounded_regs(u32 kind, u32 sign, s32 e, u32 a1) {
    u32 exp = 0;
    if (kind < 2) {  // the NaN kinds: quiet the payload, keep the exponent all ones
        a1 |= 0x100000;
        exp = 0xFF;
    } else if (kind == 4) {  // ±Inf
        a1 = 0;
        exp = 0xFF;
    } else if (kind == 2) {  // the zero kind: ±0 whatever the record holds at +0xC
        a1 = 0;
    } else if (a1 != 0) {  // kind 3 (and any other kind) with a zero significand give ±0
        if (e < -126) {
            const u32 s = u32(-126) - u32(e);  // ≥ 1, wraps for e = INT_MIN as the subu does
            a1 = s < 26 ? a1 >> s : 0u;
            a1 >>= 7;  // exp stays 0: a denormal or zero
        } else if (e < 128) {
            exp = u32(e) + 127;
            if ((a1 & 0x7F) != 0x40)
                a1 += 0x3F;  // round to nearest, ties excluded
            else if (a1 & 0x80)
                a1 += 0x40;  // exact half: round up to even
            if (s32(a1) < 0) {  // the bgezl not taken discards its srl delay slot
                a1 >>= 1;
                exp += 1;
            }
            a1 >>= 7;
        } else {  // the significand cannot hold it: ±Inf
            a1 = 0;
            exp = 0xFF;
        }
    }
    return (sign << 31) | ((exp & 0xFF) << 23) | (a1 & 0x7FFFFF);
}

u32 double_decompose(std::span<u8> ram, u32 x, u32 out) {
    const u64 v = rd64(ByteSpan(ram), x);
    const u32 exp = u32((v >> 52) & 0x7FFu);
    const u64 mant = v & 0xFFFFFFFFFFFFFull;
    wr32(ram, out + 4, u32(v >> 63));
    if (exp == 0) {
        wr32(ram, out, 2);
        return 2;
    }
    if (exp == 0x7FF) {
        if (mant == 0) {
            wr32(ram, out, 4);
            return 4;
        }
        wr32(ram, out, (mant & (1ull << 51)) ? 1u : 0u); // quiet NaN (bit 51) → 1
        wr64(ram, out + 0x10, mant);
        return 1;
    }
    wr64(ram, out + 0x10, (mant << 8) | (1ull << 60));
    wr32(ram, out + 8, exp - 0x3FF);
    wr32(ram, out, 3);
    return 3;
}

u64 double_recompose_rounded(ByteSpan ram, u32 rec, u64 a2) {
    const s32 kind = s32(rd32(ram, rec + 0x0));
    const u32 sign = rd32(ram, rec + 0x4);
    u64 a1 = rd64(ram, rec + 0x10);  // the ld delay slot runs on every path
    u32 a3 = 0;
    if (u32(kind) < 2) {  // NaN: quiet it, Inf exponent
        a1 |= 1ull << 51;
        a3 = 0x7FF;
    } else if (kind == 4) {  // Inf: zero significand
        a1 = 0;
        a3 = 0x7FF;
    } else if (kind == 2) {  // zero or subnormal input: zero significand, exponent 0
        a1 = 0;
    } else if (a1 != 0) {  // normal with a significand
        const s32 e = s32(rd32(ram, rec + 0x8));
        if (e < -1022) {  // subnormal result: truncate, no rounding
            const u32 sh = u32(-1022) - u32(e);
            a1 = sh < 57 ? a1 >> sh : 0ull;
            a1 >>= 8;
        } else if (e < 1024) {
            a3 = u32(e) + 1023;
            // round to nearest even on the 8 bits that fall off: add 0x7F unless the low
            // byte is exactly 0x80, where the tie goes up only when bit 8 (odd) is set
            if ((a1 & 0xFF) != 0x80)
                a1 += 0x7F;
            else if (a1 & 0x100)
                a1 += 0x80;
            if (a1 > 0x1FFFFFFFFFFFFFFFull) {  // the rounding carried out of the 53 bits
                a1 >>= 9;
                a3 += 1;
            } else {
                a1 >>= 8;
            }
        } else {  // overflow: Inf
            a1 = 0;
            a3 = 0x7FF;
        }
    }
    u64 v = (a2 & 0xFFF0000000000000ull) | (a1 & 0x000FFFFFFFFFFFFFull);
    v &= 0x000FFFFFFFFFFFFFull;  // the exponent field and the sign are rewritten
    v |= u64(a3 & 0x7FF) << 52;
    return v | (u64(sign & 1) << 63);
}

u64 double_recompose_rounded_regs(u32 kind, u32 sign, u64 a2, u64 mant) {
    std::array<u8, 0x18> rec{};  // the wrapper's stack frame (+0xC is never read)
    std::span<u8> r(rec);
    wr32(r, 0x0, kind);
    wr32(r, 0x4, sign);
    wr32(r, 0x8, u32(a2));
    wr64(r, 0x10, mant);
    return double_recompose_rounded(ByteSpan(r), 0, a2);
}

u64 float_to_double(u32 x) {
    std::array<u8, 0x24> buf{};  // the wrapper's frame: record at +0, the float at +0x10
    std::span<u8> r(buf);
    wr32(r, 0x20, x);  // the swc1 f12, 0x10(sp)
    const u32 kind = float_decompose(r, 0x20, 0x00);  // the jal 0x29E780
    const u64 a2 = u64(s64(s32(rd32(r, 0x8))));  // the exponent, lw sign-extended
    const u64 a3 = (u64(s64(s32(rd32(r, 0xC)))) << 32) >> 2;  // the dsll32 / dsrl pair
    return double_recompose_rounded_regs(kind, rd32(r, 0x4), a2, a3);
}

u32 double_to_float(u64 x) {
    const u32 exp = u32((x >> 52) & 0x7FFu), sign = u32(x >> 63);
    const u64 mant = x & 0xFFFFFFFFFFFFFull;
    u32 kind;
    u64 rec10 = 0;  // the record's +0x10 slot; kinds 2 and 4 leave it unset and the
                    // recompose zeroes the significand for them anyway
    s32 e = 0;
    if (exp == 0) {
        kind = 2;
    } else if (exp == 0x7FFu) {
        kind = mant == 0 ? 4u : ((mant & (1ull << 51)) ? 1u : 0u);
        rec10 = mant;
    } else {
        kind = 3;
        e = s32(exp) - 1023;
        rec10 = (mant << 8) | (1ull << 60);
    }
    u32 a3 = u32(rec10 >> 30);  // the dsll 2 + dsra32: the bits from 30 up
    if (rec10 & 0x3FFFFFFFull)
        a3 |= 1;  // the movn's sticky for the bits that fall off
    return float_recompose_rounded_regs(kind, sign, e, a3);
}

s32 double_compare(std::span<u8> ram, u32 a, u32 b) {
    const u32 ka = rd32(ram, a), kb = rd32(ram, b);
    if (ka < 2 || kb < 2) return 1;  // a NaN on either side
    const u32 sa = rd32(ram, a + 4), sb = rd32(ram, b + 4);
    if (ka == 4) return kb == 4 ? s32(sb - sa) : (sa == 0 ? 1 : -1);
    if (kb == 4) return sb == 0 ? -1 : 1;
    if (ka == 2) return kb == 2 ? 0 : (sb != 0 ? 1 : -1);
    if (kb == 2) return sa == 0 ? 1 : -1;
    if (sa != sb) return sa == 0 ? 1 : -1;
    const s32 ea = s32(rd32(ram, a + 8)), eb = s32(rd32(ram, b + 8));
    if (eb < ea) return sa == 0 ? 1 : -1;
    if (ea < eb) return sa == 0 ? -1 : 1;
    const u64 ma = rd64(ram, a + 0x10), mb = rd64(ram, b + 0x10);
    if (mb < ma) return sa == 0 ? 1 : -1;
    if (ma < mb) return sa == 0 ? -1 : 1;
    return 0;
}

s32 double_compare_regs(u64 x, u64 y) {
    u8 frame[0x50] = {};  // the original's frame: doubles at +0x40/+0x48, records at +0x00
                          // and +0x20; the bytes decompose leaves unset never reach the
                          // compare, so zeroing them is faithful
    const std::span<u8> ram(frame);
    wr64(ram, 0x40, x);
    wr64(ram, 0x48, y);
    double_decompose(ram, 0x40, 0x00);
    double_decompose(ram, 0x48, 0x20);
    return double_compare(ram, 0x00, 0x20);
}

} // namespace t4r::sdk
