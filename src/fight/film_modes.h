#pragma once

// The film's modes (stop, record, play, restore, pause: 0x2DFBC0, 0x2DFC18, 0x2DFC44, 0x2DFC84, 0x2DFBEC), the routines
// their tables point at (J8.5). Facts in docs/specs/replay_motion.md section 5.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// Starting a mode (+8), taking it up again (+0x10), a pass of the loop (+0x18, +0x20), which moves are allowed (+0x38).
u32 film_record_start(std::span<u8> ram, StepCall call, u32 mode, u32 film);
u32 film_play_start(std::span<u8> ram, StepCall call, u32 mode, u32 film);
u32 film_restore_start(std::span<u8> ram, StepCall call, u32 mode, u32 film);
u32 film_pause_start(std::span<u8> ram, StepCall call, u32 mode, u32 film);
void film_resume(std::span<u8> ram, StepCall call, u32 mode, u32 film, bool record);
void film_again(std::span<u8> ram, StepCall call, u32 mode, u32 film);
void film_record_slot(std::span<u8> ram, StepCall call, u32 mode);
void film_record_step(std::span<u8> ram, StepCall call, u32 mode);
void film_record_drop(std::span<u8> ram, StepCall call, u32 mode);
void film_record_next(std::span<u8> ram, StepCall call, u32 mode);
void film_play_step(std::span<u8> ram, StepCall call, u32 mode, u32 film);
void film_play_next(std::span<u8> ram, StepCall call, u32 mode);
void film_restore_step(std::span<u8> ram, StepCall call, u32 film);
u32 film_allows(ByteSpan ram, u32 which, u32 mode, u32 to); // `which`: the address of the original's routine
u32 film_cut(std::span<u8> ram, StepCall call, u32 film, s32 frames); // 0x267848
u32 film_move(std::span<u8> ram, StepCall call, u32 film, s32 by);    // 0x267800

void film_marks(std::span<u8> ram, u32 film, u32 write, u32 read);    // 0x268BB0, 0x268BE8: the film's hooks

} // namespace t4r::fight
