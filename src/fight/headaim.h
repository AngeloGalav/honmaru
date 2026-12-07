#pragma once

// The head and eye aim and the arm pose (J5): the original's 0x18B5E8(f), run each frame after the
// body collision. It aims the eyes and the two aim bones (fp+0x1B0 and fp+0x240) at the opponent's
// head, blends the yaw and pitch with the per-slot state at 0x357B28, twists the root by the arm
// spin, and runs the two arm IKs. Facts in docs/specs/head_aim.md. Works on a byte image of EE RAM
// indexed by EE address; float values are PS2 float bits.

#include "base/bytes.h"

namespace t4r::fight {

// The calls the routine makes outside the ported code, by the original's entry point: integer
// arguments then the f12/f13 float bits; the result is v0, except for the float callees (0x251940,
// 0x297DA8) whose result comes back as the f0 bits.
struct HeadAimHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf);
};

// The original's 0x18B5E8(f). S is 0x270 bytes of RAM the port uses as the original's stack frame:
// its temporaries sit at the same offsets as the original's sp+0x00..0x1B0, so what the original
// carries in stale stack - the track flag at sp+0x178 outside the pause path - is the same memory.
void head_aim(std::span<u8> ram, u32 f, u32 S, const HeadAimHooks& h);

} // namespace t4r::fight
