#pragma once

// The root-motion step's routines (J8.1, D18 / criterion 3): how a fighter's motion sample becomes
// its position and facing each frame. The facts are in docs/specs/juggle_walls.md §1 and
// docs/specs/root_motion.md. Callees the ports reach by address go through the hook (dispatch.h's
// hook_call_f: integer arguments a0.., float arguments f12..; the result is f0 for float callees).

#include "base/bytes.h"

namespace t4r::fight {

using MotionCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

// fn @ 0x185168(obj, mode) -> 0/1: re-level the three rotations at obj+0x30 / +0x40 / +0x50
// (quaternions) around the yaw of obj+0x20 (root_motion.md §1). sp is the original's 0x150-byte
// frame (scratch matrices at sp+0, +0x40, +0x80, the axis at +0xC0).
u32 motion_relevel(std::span<u8> ram, u32 obj, u32 mode, u32 sp, MotionCall call);

} // namespace t4r::fight
