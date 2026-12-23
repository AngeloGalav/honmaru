#pragma once

// The work of the options' page of records (docs/specs/menus.md §3.6).

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

u32 record_rows(std::span<u8> ram, StepCall call, u32 kind, u32 sp);                       // 0x1FDBD0: a kind's rows, the best first
u32 open_characters(std::span<u8> ram, StepCall call);                                     // 0x1FE048: how many characters are open
void records_page_frame(std::span<u8> ram, StepCall call, u32 sp);                         // 0x2786A8
void records_page_show(std::span<u8> ram, u32 page, u32 on);                               // 0x278180
void records_page_fill(std::span<u8> ram, StepCall call, u32 page, u32 own, u32 all, u32 sp); // 0x27AC90
void records_time_row(std::span<u8> ram, StepCall call, u32 first, u32 row, u32 character, s32 time, u32 name, u32 own, u32 all); // 0x279D60, 0x27A098
void records_wins_row(std::span<u8> ram, StepCall call, u32 row, u32 character, s32 wins, u32 name, u32 own, u32 all);  // 0x279A40
void records_score_row(std::span<u8> ram, StepCall call, u32 row, u32 character, s32 score, u32 name, u32 own, u32 all); // 0x27A400
void records_use_row(std::span<u8> ram, StepCall call, u32 row, u32 character, s32 share, u32 own, u32 all);            // 0x27A798
void records_letter(std::span<u8> ram, StepCall call, u32 row, s32 letter, u32 id, u32 own, u32 all);                   // 0x279848
u32 records_character(std::span<u8> ram, StepCall call, u32 character, u32 table, u32 stride, u32 closed, u32 open);    // 0x279910, 0x279978, 0x27AC28

} // namespace t4r::fight
