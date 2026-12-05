#include "sdk/cvt.h"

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

} // namespace t4r::sdk
