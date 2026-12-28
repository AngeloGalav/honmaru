#pragma once

// The second fighter's motion step (root_motion_step, 0x1833D0) beside the first's (platform/side.h), up to its head's aim (0x18B5E8), which
// looks at where the first fighter's head is by then. Up to there the two share only where they work (motion_work.h), the stack, and the pose
// tables an animation is begun with: the helper has the first two for itself, and leaves the rest of the part to the game when it comes to the
// last. What it left where it worked is put where the original leaves it when it is over.

#include "base/bytes.h"
#include "fight/motion.h"

namespace t4r::fight {

// Begins with `fighter`'s; false when no helper is free, the calls are not the table's, or this step is not of the usual kind. `sp` is the caller's
// frame.
bool second_motion_start(std::span<u8> ram, u32 fighter, u32 sp, MotionCall call);
// After the first fighter's: the whole step is done when it is back.
void second_motion_over(std::span<u8> ram);

// The poses (pose_middle) of some of Tekken Force's fighters beside the others', after the motion step. Not with the player's among them, which is to
// be done before. `sp` is camera_focus_weight's frame.
struct PosesBeside {
    static constexpr u32 kMost = 32;
    u32 f[kMost], n = 0, still = 0;
};
void poses_beside_start(std::span<u8> ram, const PosesBeside& of, u32 sp);
void poses_beside_over(std::span<u8> ram);

} // namespace t4r::fight
