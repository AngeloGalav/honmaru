#pragma once

// The secondary chains (J8.1): the free-hanging nodes world_matrices moves after the skeleton:
// swing, floor, collision shapes and angle limits. Facts: docs/specs/chains.md. Callees go through
// the hook by address (dispatch.h's hook_call_f), so ported ones run as their ports.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x18DE68(N, W, L, flags): the link's two angles from W's direction, limited, then N's
// matrices rebuilt (chains.md §6). W is the 0x150-byte work block.
void chain_limits(std::span<u8> ram, u32 n, u32 w, u32 l, u32 flags, StepCall call);

// fn @ 0x18E1E0(N0, skel, count, V): every link of the chain (chains.md §1). sp is the port's
// frame: the original's 0x190 bytes, then the 0x150-byte work block at sp + kChainWork.
inline constexpr u32 kChainWork = 0x190, kChainFrame = 0x190 + 0x150;
void chains(std::span<u8> ram, u32 n0, u32 skel, u32 count, u32 v, u32 sp, StepCall call);

} // namespace t4r::fight
