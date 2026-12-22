#pragma once

// The movement phase's body push (J8.1): P0 and P1's body spheres keep them apart.
// Facts: docs/specs/body_push.md. Callees go through the hook by address (dispatch.h's hook_call_f).

#include "base/bytes.h"

namespace t4r::fight {

using PushCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

// fn @ 0x1A57E0(): the guards, the solver, then the push into F+0 and F+0xE00 (body_push.md §1).
// sp is the original's 0x30-byte frame.
void body_push(std::span<u8> ram, u32 sp, PushCall call);

// fn @ 0x1BF318(a, b): the push vectors a+0x6B0 / b+0x6B0 (body_push.md §2).
// sp is the original's 0x1A0-byte frame (b's spheres are copied to sp+0).
void body_push_solve(std::span<u8> ram, u32 a, u32 b, u32 sp);

// Tekken Force: everyone against everyone (docs/specs/tekken_force.md §3).
void crowd_push(std::span<u8> ram, u32 sp, PushCall call);             // 0x1C0870, frame 0x240
bool crowd_push_pair(std::span<u8> ram, PushCall call, u32 a, u32 b);  // 0x1C0348
bool crowd_push_bodies(std::span<u8> ram, u32 a, u32 b, u32 sp);       // 0x1BFBB0, frame 0x1A0

} // namespace t4r::fight
