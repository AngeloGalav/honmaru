#include "sdk/rand.h"

namespace t4r::sdk {

u32 rand_lcg(std::span<u8> ram) {
    const u32 block = rd32(ram, 0x304B94);
    const u32 next = u32(u64(rd32(ram, block + 0x58)) * 0x41C64E6Dull + 0x3039u);
    wr32(ram, block + 0x58, next);
    return next & 0x7FFFFFFF;
}

} // namespace t4r::sdk
