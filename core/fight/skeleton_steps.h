#pragma once

// The pose step's per-character node writers (J8.1), called by the skeleton evaluation 0x183170
// after the body: the extra nodes 0x55..0x6E and their channel animation, the hands, the costume
// nodes, and the limb solve. Facts: docs/specs/skeleton_steps.md. Callees go through the hook by
// address (dispatch.h's hook_call_f), so ported ones run as their ports.

#include "base/bytes.h"
#include "fight/motion_work.h"

namespace t4r::fight {

using StepCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

// fn @ 0x183B88(f): nodes 0x55..0x6E from their rest records, then the 38-channel animation
// (skeleton_steps.md §2).
void extra_nodes(std::span<u8> ram, u32 f, StepCall call, const MotionWork& work = kMotionWork);

// fn @ 0x184028(f, hand): one hand's 15 finger quaternions into the buffer 0x1D429D0, cached per
// side (skeleton_steps.md §3.1).
void hand_quats(std::span<u8> ram, u32 f, u32 hand, StepCall call, const MotionWork& work = kMotionWork);

// fn @ 0x1842F8(f): both hands' finger nodes; the right hand mirrored (skeleton_steps.md §3.2).
// sp is the original's 0xE0-byte frame (a matrix at sp+0).
void hands(std::span<u8> ram, u32 f, u32 sp, StepCall call, const MotionWork& work = kMotionWork);

// fn @ 0x2586A8(f): the costume nodes (skeleton_steps.md §4). sp is the original's 0x110-byte
// frame (a matrix at sp+0).
void costume_nodes(std::span<u8> ram, u32 f, u32 sp, StepCall call, const MotionWork& work = kMotionWork);

// fn @ 0x251E30(side, B): the limb solve on the bone block B (skeleton_steps.md §5). sp is the
// original's 0x230-byte frame.
void limb_solve(std::span<u8> ram, u32 B, u32 sp, StepCall call);

} // namespace t4r::fight
