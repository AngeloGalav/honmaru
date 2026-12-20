// The round-loss pause driver, ported from the facts in docs/specs/round_loss_pause.md (the
// original's 0x1BC090). The pure accessors are inlined; the five loss helpers go through the hook.

#include "fight/round_loss_pause.h"

namespace t4r::fight {

void round_loss_pause(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    if (rd32(ram, 0x357828) == 0) // 0x1BB6C8: round_human_lost
        return;
    if (rd32(ram, 0x35606C) < 2 && rd32(ram, 0x357830) == 4) // 0x1BB590: flow_state
        return;
    for (u32 s0 = 0; s0 < 2; s0++) {
        const u32 a2[2] = {s0, 0};
        const u32 s2 = call(ram, 0x001E8878, a2, 2);
        if (call(ram, 0x001DE450, a2, 2) == 0)
            continue;
        wr32(ram, 0x357D48, 0x10); // 0x197A18: the sub-mode request
        const u32 s1 = rd8(ram, 0x2A8BFE) == 0 ? (1u << s0) : 3u; // the movz delay slot
        if (s2 != 0)
            call(ram, 0x001E4F68, &s0, 1);
        else
            call(ram, 0x001E4EE8, &s0, 1);
        const u32 x1 = s0 ^ 1;
        call(ram, 0x001E4F68, &x1, 1);
        call(ram, 0x001E4D70, &s1, 1);
        wr32(ram, 0x3580A0, 1); // 0x1A8FA0: the pause master word
        wr8(ram, 0x2A8C0D + s0, 0);
    }
}

} // namespace t4r::fight
