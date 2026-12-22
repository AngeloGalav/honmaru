// The record slot pump, ported from the facts in docs/specs/record_slot_pump.md (the
// original's 0x222420).

#include "fight/record_slot_pump.h"

#include "fight/frame.h"

namespace t4r::fight {

void record_slot_pump(std::span<u8> ram, u32 a0, u32 a1,
                      u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    wr32(ram, 0x1CC9CC0, a0); // the two stores before the jal
    wr32(ram, 0x1CC9CC4, a1);
    wr32(ram, 0x1CC9CB8, 0);  // the jal 0x2155C0 delay slot (the callee is pure)
    // 0x2155C0 returns collision_off_addr() and the caller dereferences it; 0x2251D8 is
    // flow_set_f_2cc7ac. f12 = 0.0f when the word is 1, else 1.0f (the bne path).
    flow_set_f_2cc7ac(ram, rd32(ram, collision_off_addr()) == 1 ? 0x00000000u : 0x3F800000u);
    for (u32 s1 = 0; s1 < 8; s1++) {
        const u32 rec = 0x1CC9D30 + s1 * 0x40;
        const u32 fn = rd32(ram, rec + 0x38);
        if (fn != 0) { // the beql lands on the reload at 0x22249C
            const u32 a[1] = {rec}; // the jalr delay slot: a0 = rec
            call(ram, fn, a, 1);
        }
        const s32 c = s32(rd32(ram, rec + 0x30)); // re-read after the call; signed blez
        if (c > 0)
            wr32(ram, rec + 0x30, u32(c - 1));
    }
    call(ram, 0x221700, nullptr, 0); // the six-record pass; return unused
}

} // namespace t4r::fight
