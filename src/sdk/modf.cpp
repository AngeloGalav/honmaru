#include "sdk/modf.h"

#include "base/ee_float.h"

namespace t4r::sdk {

std::pair<u32, u32> modff(u32 x) {
    const s32 exp = s32((x >> 23) & 0xFF) - 0x7F;
    if (exp >= 23) // |x| >= 2^23 (and Inf/NaN): the whole value is the integer part.
        return {x & 0x80000000u, x};
    if (exp < 0) // |x| < 1: the whole value is the fraction.
        return {x, x & 0x80000000u};
    // Split the mantissa at the binary point; the fraction is x - integer (exact on the EE).
    const u32 mask = 0x007FFFFFu >> u32(exp);
    if ((x & mask) == 0)
        return {x & 0x80000000u, x};
    const u32 ip = x & ~mask;
    return {ee::sub(x, ip), ip};
}

} // namespace t4r::sdk
