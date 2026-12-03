#pragma once

// Bone helpers shared by the hitbox and hurtbox builders (the originals' 0x1B4F08 and 0x1B4210).
// The facts are in docs/specs/frame_data.md "Hit and hurt boxes".

#include "base/bytes.h"

namespace t4r::fight {

// The original's fn_001B4F08: bone id -> node index in the pass-B node array (the id >= 0x6f
// answer, 0xd, is unreachable from the builders, which handle those ids themselves).
u32 node_index(ByteSpan ram, u32 id);

// The original's fn_001B4210: shift the scratch point (px, pz) by the offset-table entry for
// (fighter+0x3e, kind(id)); subtract when the entry's y is above zero, add otherwise. Ids that
// are not 3, 4, 8, 0xc, 0x10 or 0x14 leave the point alone.
void bone_adjust(ByteSpan ram, u32 fighter, u32 id, u32& px, u32& pz);

} // namespace t4r::fight
