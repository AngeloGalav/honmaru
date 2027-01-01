#pragma once

// The secondary chains (J8.1): the free-hanging nodes world_matrices moves after the skeleton:
// swing, floor, collision shapes and angle limits. Facts: docs/specs/chains.md. What it asks of
// others goes through the hook by address (dispatch.h's hook_call_f); its own steps are called as they are.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"
#include "fight/vec4.h"

namespace t4r::fight {

// fn @ 0x18DE68(N, W, L, flags): the link's two angles from W's direction, limited, then N's
// matrices rebuilt (chains.md §6). W is the 0x150-byte work block.
void chain_limits(std::span<u8> ram, u32 n, u32 w, u32 l, u32 flags);

// fn @ 0x18E1E0(N0, skel, count, V): every link of the chain (chains.md §1). sp is the port's
// frame: the original's 0x190 bytes, then the 0x150-byte work block at sp + kChainWork.
inline constexpr u32 kChainWork = 0x190, kChainFrame = 0x190 + 0x150;
void chains(std::span<u8> ram, u32 n0, u32 skel, u32 count, u32 v, u32 sp, StepCall call);

// The same in two halves: what the links are swung with, then the swinging, which a helper may do (second_pose.h). The first is false when there
// is nothing to do; with `later` null it does it all.
struct Swing {
    u32 n0, skel, count, dyn, floor; // dyn: there is a last frame to swing from
    bool shown; // the links of kind 1000: else they are nothing
    vec::V4 wind;
    u32 from = 0; // the first of them to do; `count` is where to stop
};
// The same in parts of some `least` links or more, that need nothing of each other: a link hangs on one before it, or on a bone. Gives how many, `most` at most.
u32 chains_split(ByteSpan ram, const Swing& it, u32 least, Swing* to, u32 most);
bool chains_begin(std::span<u8> ram, u32 n0, u32 skel, u32 count, u32 v, u32 sp, StepCall call, Swing* later);
void chains_swing(std::span<u8> ram, const Swing& it); // without the work block and the vf9 the original leaves

} // namespace t4r::fight
