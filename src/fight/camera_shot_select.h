#pragma once

// The camera shot selector (J8.1): the original's 0x2172E0, the routine the camera director
// (0x216928) runs as (A, B, flag) to place the camera around the two fighters. Facts in
// docs/specs/camera_shot_select.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x2172E0(A, B, flag): builds the shot rows of A and B, picks the camera yaw (simple path
// from the slot-0 shot, or the full path from the camera block), rate-limits it toward the stored
// yaw, places the camera at the metric distance from the blended record, keeps the camera-block
// counters (0x1CC98C0 family) and stores the final position/target pair to the camera block and
// 0x1CC9660. The caller's a3 is dead: every read of it is preceded by a reload (spec §3). `sp` is
// the port's frame (0x1C0 bytes); `call` runs the flow_lerp_pair_by_dist / camera_shot_blend
// sqrt error wrappers. No return.
void camera_shot_select(std::span<u8> ram, u32 a, u32 b, u32 flag, u32 sp,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
