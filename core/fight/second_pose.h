#pragma once

// The second fighter's matrices beside the first's (platform/side.h): world_matrices (0x182B08) of one fighter reads and writes nothing of the
// other's. The helper has no part in the dispatcher's state: it calls what the routine needs by itself, with a stack and a vf9 of its own, and
// both are put where the original leaves them when it is over.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// Begins with `fighter`'s; false when nobody helps, or the calls are not the table's. `sp` is the caller's frame.
bool second_pose_start(std::span<u8> ram, u32 fighter, u32 sp, StepCall call);
void second_pose_over(std::span<u8> ram);

// The first fighter's meanwhile, all but its chains (chains.h), up to 90 links that nothing reads before the drawing: they go to a helper as
// well. Only while the second one's is at a helper, whose vf9 is then the one that stays. first_chains_over(): before their joints are read or
// anything of the fighter is set anew.
void first_pose(std::span<u8> ram, u32 fighter, u32 sp);
void first_chains_over();

} // namespace t4r::fight
