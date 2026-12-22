#pragma once

// Practice's page of settings while the fight is held, ported from docs/specs/practice.md §1.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void practice_menu(std::span<u8> ram, StepCall call, u32 opened); // 0x1BE5D0, each frame of the page; `opened`: its first
void practice_dummy_acts(std::span<u8> ram, StepCall call, u32 who, u32 what); // 0x1AC228
void moves_keep(std::span<u8> ram, u32 to);   // 0x19B710: the first set of recorded moves into set `to`
void moves_bring(std::span<u8> ram, u32 from); // 0x19BAC8: and back

// The recorded moves of both sides (docs/specs/practice.md §2).
void practice_moves_point(std::span<u8> ram, StepCall call); // 0x1AD570
void practice_lines_clear(std::span<u8> ram, StepCall call); // 0x1AC7E8
u32 practice_moves_marked(ByteSpan ram);                     // 0x1AD3E0
u32 practice_move_any(std::span<u8> ram, StepCall call, u32 sp); // 0x1AD368: one of the marked, at random
void practice_chain_count(std::span<u8> ram, StepCall call, u32 by, u32 on); // 0x1ACFF0: the hits in a row
bool practice_card_ask(std::span<u8> ram, StepCall call);    // 0x1AD7E0
bool practice_fade_in(std::span<u8> ram, StepCall call);     // 0x1AA060
void command_from(std::span<u8> ram, StepCall call, u32 who, u32 state, s32 k); // 0x1AA440: the command to play back
bool command_rest_empty(ByteSpan ram, u32 who);              // 0x19D398
void fighter_moves_use(std::span<u8> ram, u32 who, u32 moves); // 0x19A2E0: another file of moves
void practice_page_row(std::span<u8> ram, u8 row);             // 0x26D610

} // namespace t4r::fight
