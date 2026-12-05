#pragma once

// The fight frame spine (J4, job 9): the sub-mode 13 handler and the per-frame fight update, as the
// sequence of subsystem calls the original makes. Facts in docs/specs/frame_spine.md. Every callee goes
// through FrameHooks, so a caller can run a port or the original for each one; the spine itself only
// orders the calls, picks their arguments and keeps the few words it writes. Works on a byte image of EE
// RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// A call out of the spine: addr is the original's entry point, args its integer arguments, from the
// spine routine making the call (its original address: 0x1DFE80, 0x19AA48, 0x19A3E8, 0x19A460,
// 0x19A790, 0x19A7B0).
struct FrameHooks {
    u32 (*call)(std::span<u8> ram, u32 from, u32 addr, const u32* args, u32 n);
};

// 0x1DFE80(ctx): sub-mode 13, the live fight. Runs the frame update; when its game-flow state is 0x1D
// or more, dispatches on u32 ctx+0 to the round-end handler. Returns 0.
u32 fight_tick(std::span<u8> ram, u32 ctx, const FrameHooks& h);
// 0x19AA48(): one fight frame. Returns the game-flow state (0x1BB590) as s16.
s32 fight_frame(std::span<u8> ram, const FrameHooks& h);
// 0x19A3E8(): the frame head (pads, round bookkeeping). Returns 1 when 0x1A8F70 says the round
// object is idle (the "play" flag the two phases take).
u32 frame_head(std::span<u8> ram, const FrameHooks& h);
// 0x19A460(play): the movement phase.
void frame_movement(std::span<u8> ram, u32 play, const FrameHooks& h);
// 0x19A7B0(play): the hit phase.
void frame_hits(std::span<u8> ram, u32 play, const FrameHooks& h);

} // namespace t4r::fight
