#pragma once

// The fighter animation state machine's pump and sampler (J8.1): fn @ 0x253440 and its apply
// 0x2538A0. The cluster's six small members were ported earlier under other names (frame.h: the
// snapshot copy_30f_e60_c0_e78, the reset fighter_stage_motion_bones, the state writers
// fighter_arm_root_push / fighter_set_e6c_e70_e74_window / fighter_set_e6c_e70_e74 and the clock
// fighter_step_root_push); the pump calls them directly. The facts are in
// docs/specs/fighter_state.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x2538A0(f): write the running animation — state 1 samples one motion record, states 2/3
// sample a pair and rotate the second's root by the first's quaternion matrix — then write the
// root delta, the body and the node difference.
void anim_apply(std::span<u8> ram, u32 f);

// fn @ 0x253440(f): the per-frame pump the spine calls once per fighter: the reset request, the
// state dispatch, the state writers (try start / reaction / extend) and the apply-or-advance tail
// followed by the snapshot.
void fighter_state_pump(std::span<u8> ram, u32 f);
constexpr u32 kFighterReset = 0x356088; // gp - 0x6AE8: not zero while the pump is to set a fighter anew, which counts it down
// What it does last: write the animation, or go on with the one that runs.
void fighter_state_apply(std::span<u8> ram, u32 f);
// The pump beside the other fighter's: up to the first thing that needs the pose tables both share; what is left is the caller's.
enum class PumpLeft { kNone, kApply, kAll }; // nothing; fighter_state_apply; fighter_state_pump, nothing was done
PumpLeft fighter_state_pump_beside(std::span<u8> ram, u32 f);

} // namespace t4r::fight
