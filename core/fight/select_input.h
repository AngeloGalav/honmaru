#pragma once
// The character select screen's input and flow (mode 6): the handler 0x1E4A68, the players' step
// machine and their helpers, ported from the facts in docs/specs/menus.md §8.1-8.4. Every call to
// another routine goes out through `call`, so the dispatch picks a port when there is one.

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// The handler (§8.1).
void select_mode_frame(std::span<u8> ram, StepCall call);
// The players' frame (§8.2); returns 1 when both have decided.
u32 select_players_frame(std::span<u8> ram, StepCall call, u32 S, u32 P);
// One player's step (§8.3).
u32 select_player_step(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 O);
// The decision (§8.4).
u32 select_decide(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 e, u32 O);
// The stage list and the stage pick (§8.4).
void select_stage_list(std::span<u8> ram, StepCall call, u32 S);
u32 select_stage_step(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 c);

// The helpers of §8.2-8.3.
void select_move_cursor(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 e);
void select_pick_count(std::span<u8> ram, StepCall call, u32 Q, u32 p);
void select_handicap(std::span<u8> ram, StepCall call, u32 Q, u32 e, u32 p);
u32 select_take_back(std::span<u8> ram, StepCall call, u32 Q);
void select_record_pick(std::span<u8> ram, StepCall call, u32 Q, u32 f);
void select_state_bytes(std::span<u8> ram, u32 Q);
void select_stream(std::span<u8> ram, StepCall call, u32 S, u32 Q, u32 c);
void select_set_fighter(std::span<u8> ram, StepCall call, u32 c, u32 f);
void select_preload(std::span<u8> ram, StepCall call, u32 S, u32 P, u32 force);
void select_setup_players(std::span<u8> ram, StepCall call, u32 S, u32 P);
void select_finish(std::span<u8> ram, StepCall call, u32 S, u32 P);
u32 select_next_costume(std::span<u8> ram, StepCall call, u32 slot, u32 i, u32 step);
u32 select_ladder_pair(std::span<u8> ram, StepCall call, u32 f, u32 j);

} // namespace t4r::fight
