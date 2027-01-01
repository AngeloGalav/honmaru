#pragma once

// The second fighter's matrices beside the first's (platform/side.h): world_matrices (0x182B08) of one fighter reads and writes nothing of the
// other's. The helper has no part in the dispatcher's state: it calls what the routine needs by itself, with a stack and a vf9 of its own, and
// the vf9 is put where the original leaves it when it is over, as the last matrix before the chains left it.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// Begins with `fighter`'s; false when nobody helps, or the calls are not the table's. `sp` is the caller's frame.
bool second_pose_start(std::span<u8> ram, u32 fighter, u32 sp, StepCall call);
void second_pose_over(std::span<u8> ram);

// The first fighter's meanwhile. The chains (chains.h) of both, up to 90 links each that nothing reads before the drawing, are left to the helpers once
// the second one's pose is over, and nobody waits for them: chains_over() before their joints are read or anything of the fighters is set anew.
void first_pose(std::span<u8> ram, u32 fighter);
void chains_over();

} // namespace t4r::fight
