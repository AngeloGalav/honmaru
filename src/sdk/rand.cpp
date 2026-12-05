#include "sdk/rand.h"

namespace t4r::sdk {

u32 rand_lcg(std::span<u8> ram) {
    const u32 block = rd32(ram, 0x304B94);
    const u32 next = u32(u64(rd32(ram, block + 0x58)) * 0x41C64E6Dull + 0x3039u);
    wr32(ram, block + 0x58, next);
    return next & 0x7FFFFFFF;
}

s32 rand_pick(std::span<u8> ram, s32 n) {
    const u32 r = rand_lcg(ram);
    const u32 state = rd32(ram, 0x3569D8);
    wr32(ram, 0x3569D8, state * 5 + 3);
    const s32 prod = s32(u32(n) * ((r + state) & 0x7FFFu)); // the mult writes rd = low
    const s32 p = n >= 0 ? prod : n + 0x7FFF; // the movn keys on n, not on the product
    return p >> 15; // arithmetic
}

} // namespace t4r::sdk
