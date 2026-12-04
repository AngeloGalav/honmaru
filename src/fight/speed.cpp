#include "fight/speed.h"

#include "base/ee_float.h"
#include "sdk/rand.h"

namespace t4r::fight {

void speed_mode_schedule(std::span<u8> ram, u32 fighter) {
    if (rd32(ram, fighter + 0x4C) != 0)
        return;
    const u32 rec = rd32(ram, fighter + 0xC0);
    const u32 flags = rd32(ram, rec + 0x28);
    const ee::F mode = ee::F::raw(rd32(ram, fighter + 0xEB4));

    if (flags & 0x20) {
        if (rd16(ram, fighter + 0xEB8) != 0 || mode != ee::F::raw(0x40400000)) {
            wr16(ram, fighter + 0xEBA, 4);
            wr32(ram, fighter + 0xEB4, 0x40400000); // 3.0
            wr16(ram, fighter + 0xEB8, 0);
        }
        return;
    }
    // The bit-0x4 test is on move-record word +0x4 (the lw runs in the beql delay slot), not
    // on the flags word; flag bit 0x20000000 forces the third branch instead.
    if ((rd32(ram, rec + 0x04) & 0x04) && (flags & 0x20000000) == 0) {
        if (rd16(ram, fighter + 0xEB8) != 0 || mode != ee::F::raw(0x40800000)) {
            wr16(ram, fighter + 0xEBA, 4);
            wr32(ram, fighter + 0xEB4, 0x40800000); // 4.0
            wr16(ram, fighter + 0xEB8, 0);
        }
        return;
    }
    if (rd16(ram, fighter + 0xEB8) == 0 &&
        (mode == ee::F::raw(0x3F800000) || mode == ee::F::raw(0x40000000))) // 1.0 or 2.0
        return;
    wr16(ram, fighter + 0xEB8, 0);
    wr32(ram, fighter + 0xEB4, 0x3F800000); // 1.0
    wr16(ram, fighter + 0xEBA, 4);
    // The original draws after the three stores (the +0xEBA store is the jal delay slot) and
    // takes the signed remainder; the draw is never negative.
    wr16(ram, fighter + 0x2D2, u16(sdk::rand_lcg(ram) % 60));
}

} // namespace t4r::fight
