#pragma once

// The per-fighter pose drivers (J8.1): skeleton evaluation and world matrices.
// Facts: docs/specs/pose_drivers.md. Callees go through the hook by address (dispatch.h's hook_call_f).

#include "base/bytes.h"
#include "fight/motion_work.h"

namespace t4r::fight {

using PoseCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

// fn @ 0x183170(f): evaluate the skeleton (pose_drivers.md §1). sp is the original's 0x110-byte frame.
void skeleton_eval(std::span<u8> ram, u32 f, u32 sp, PoseCall call);
// Its two parts: the pose as it is recorded, and from the head's aim (0x18B5E8), which looks at the other fighter, on.
void skeleton_pose(std::span<u8> ram, u32 f, u32 sp, PoseCall call, const MotionWork& work = kMotionWork);
void skeleton_solve(std::span<u8> ram, u32 f, PoseCall call);

// fn @ 0x182B08(f): the root and node world matrices (pose_drivers.md §2).
void world_matrices(std::span<u8> ram, u32 f, PoseCall call);

} // namespace t4r::fight
