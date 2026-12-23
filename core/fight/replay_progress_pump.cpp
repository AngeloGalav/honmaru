// The replay progress pump, ported from the facts in docs/specs/replay_progress_pump.md (the
// original's 0x1A9ED0). The callees go through the hook; the gate reads are the pure getters.

#include "fight/replay_progress_pump.h"

namespace t4r::fight {

void replay_progress_pump(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    if (rd32(ram, 0x3580BC) != 0) // replay pause sub-state active
        return;
    if (rd32(ram, 0x3580C0) != 0) // pause-edge marker
        return;
    const u32 a0[1] = {0x10};
    if (rd32(ram, 0x2A8BF8) == 7) { // replay playback: only poke slot 0x6B
        call(ram, 0x0026D640, a0, 1);
        return;
    }
    call(ram, 0x00270518, a0, 1); // the progress float -> 0x357C34, then poke slot 0x6B
    const u32 z2[2] = {0, 0};
    call(ram, 0x001A9450, z2, 2); // the replay UI driver (not ported: runs as original code)
}

} // namespace t4r::fight
