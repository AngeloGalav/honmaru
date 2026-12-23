// The fighter sweep driver, ported from the facts in docs/specs/fighter_sweep.md (the
// original's 0x1AEC50). 0x1AE5F8 is not ported: it runs as original code through the hook.

#include "fight/fighter_sweep.h"

namespace t4r::fight {

void fighter_sweep(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 count = rd32(ram, 0x3560E0); // 0x1B9DF8: the extra-fighter count
    const u32 base = rd32(ram, 0x2A9428);  // 0x1B9E08(0): the extra-fighter array base
    const u32 p0 = rd32(ram, 0x2A9420);
    call(ram, 0x001AE5F8, &p0, 1);
    const u32 p1 = rd32(ram, 0x2A9424); // the jal delay slot: read after the P0 call
    call(ram, 0x001AE5F8, &p1, 1);
    for (u32 i = 0; i < count; i++) {
        const u32 f = base + i * 0xF20;
        call(ram, 0x001AE5F8, &f, 1);
    }
}

} // namespace t4r::fight
