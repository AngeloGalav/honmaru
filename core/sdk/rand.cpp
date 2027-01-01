#include "sdk/rand.h"

#include "base/ee_float.h"
#include "sdk/cvt.h"

namespace t4r::sdk {

u32 rand_lcg(std::span<u8> ram) {
    const u32 block = rd32(ram, 0x304B94);
    const u32 next = rand_next(rd32(ram, block + 0x58));
    wr32(ram, block + 0x58, next);
    return next & 0x7FFFFFFF;
}

u32 rand_skip(std::span<u8> ram, u32 n) {
    const u32 at = rd32(ram, 0x304B94) + 0x58, was = rd32(ram, at);
    u32 now = was;
    for (u32 k = 0; k < n; k++)
        now = rand_next(now);
    wr32(ram, at, now);
    return was;
}

u32 rand_unit(u32 r) { // r / 2^31: nothing to round but what the conversion chops
    const u32 v = ee::from_int(s32(r));
    return v ? v - (31u << 23) : 0;
}

void rand_lcg_seed(std::span<u8> ram, u32 v) { wr32(ram, rd32(ram, 0x304B94) + 0x58, v); }

u32 rand_float_0_to_1(std::span<u8> ram) {
    return rand_unit(rand_lcg(ram));
}

s32 rand_pick(std::span<u8> ram, s32 n) {
    const u32 r = rand_lcg(ram);
    const u32 state = rd32(ram, 0x3569D8);
    wr32(ram, 0x3569D8, state * 5 + 3);
    const s32 prod = s32(u32(n) * ((r + state) & 0x7FFFu)); // the mult writes rd = low
    // The three-operand mult writes the product over n's register ($s0), so the movn's sign
    // test and the +0x7FFF rounding both act on the product.
    const s32 p = prod >= 0 ? prod : s32(u32(prod) + 0x7FFFu);
    return p >> 15; // arithmetic
}

u32 errno_location(ByteSpan ram) { return rd32(ram, 0x304B94); }

u32 libm_error_handler(std::span<u8> ram, u32 rec) {
    const u64 x = rd64(ram, rec + 8);
    (void)double_compare_regs(x, x);  // the dead self-compare the original keeps
    return 0;
}

} // namespace t4r::sdk
