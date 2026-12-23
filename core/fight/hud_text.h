#pragma once

// The fight HUD's driver and its text side (J8.5): the per-frame driver 0x1EB758, the top line
// 0x1EB5A8 with its per-kind code selectors and the 15-case drawer 0x1EB188, the label / stage-time /
// credit / rank / WINS / score drawers, the time-out percentages 0x1EADD8, and the WINS counter
// sprites 0x1F2100 / 0x1F0940. Facts: docs/specs/hud.md §5. Callees go through the hook by address
// (dispatch.h's hook_call_f); text goes out through the printer 0x22BAF8 (text.md §3).
// Ports that build strings or pass stack arguments do it in the original's frame at `sp`.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x1EB758(): the HUD driver: the sprite fill (or the attract pieces), the top line, the
// time-out percentages.
void hud_driver(std::span<u8> ram, StepCall call);
// fn @ 0x1EB5A8(rec): the top line for both sides (rec is the game record 0x2A8BF8).
void hud_top_line(std::span<u8> ram, u32 rec, StepCall call);
// fn @ 0x1EB188(rec, side, code, x): one side's top-line piece.
void hud_top_case(std::span<u8> ram, u32 rec, u32 side, u32 code, u32 x, StepCall call);
// The per-kind code selectors 0x1EB400 / 0x1EB498 / 0x1EB4D8 / 0x1EB560 / 0x1EB578 / 0x1EB590
// (rec, side), and 0x1DFFF0().
u32 hud_code_kind4(std::span<u8> ram, u32 rec, u32 side, StepCall call);
u32 hud_code_kind5(std::span<u8> ram, u32 rec, u32 side, StepCall call);
u32 hud_code_kind6(std::span<u8> ram, u32 rec, u32 side, StepCall call);
u32 hud_code_kind9(std::span<u8> ram, u32 rec, u32 side);
u32 hud_code_kind8(std::span<u8> ram, u32 rec, u32 side);
u32 hud_code_kind2(std::span<u8> ram, u32 rec, u32 side);
u32 hud_story_flag(std::span<u8> ram);
// fn @ 0x1EAEA0(str, colour, x, y): a label starting 7 px per byte left of x.
void hud_label(std::span<u8> ram, u32 str, u32 colour, u32 x, u32 y, StepCall call);
// fn @ 0x1EAF10(rec, x, y, colour): `STAGE %2d` / ` FINAL  ` and the elapsed time.
void hud_stage_time(std::span<u8> ram, u32 rec, u32 x, u32 y, u32 colour, u32 sp, StepCall call);
// fn @ 0x1E9B80(side, x, y, colour): the credit line (free play / credits, or the coin prompt).
void hud_credit(std::span<u8> ram, u32 side, u32 x, u32 y, u32 colour, StepCall call);
// fn @ 0x1E9AE0(side, free, x, y, colour): ` FREE PLAY` / ` CREDIT %1x`.
void hud_credit_line(std::span<u8> ram, u32 side, u32 free, u32 x, u32 y, u32 colour, u32 sp,
                     StepCall call);
// fn @ 0x1E9D18(side, x, y, colour): the coin prompt.
void hud_coin_prompt(std::span<u8> ram, u32 side, u32 x, u32 y, u32 colour, StepCall call);
// fn @ 0x1E9C98(index, table, x, y, colour): entry `index` of an {u32 string, u16 width} table.
void hud_table_line(std::span<u8> ram, u32 index, u32 table, u32 x, u32 y, u32 colour, u32 sp,
                    StepCall call);
// fn @ 0x1EB130(rank, x, y): ` 1ST` / ` 2ND` / ...
void hud_rank(std::span<u8> ram, u32 rank, u32 x, u32 y, StepCall call);
// fn @ 0x1EB068(wins, x, y): `WINS:%n`.
void hud_wins(std::span<u8> ram, u32 wins, u32 x, u32 y, u32 sp, StepCall call);
// fn @ 0x1EADD8(): the time-out percentages.
void hud_timeout_pct(std::span<u8> ram, u32 sp, StepCall call);
// fn @ 0x1F2100(x, y, n): the WIN / WINS picture and the counter digits; returns 0x1F0940's v0.
u32 hud_win_counter(std::span<u8> ram, u32 x, u32 y, u32 n, StepCall call);
// fn @ 0x1F0940(x, y, z, n): up to three digit cells of picture 12 on list 0x49. Returns the last
// record's address, or 0 when the list was full before a digit.
u32 hud_digits(std::span<u8> ram, u32 x, u32 y, u32 z, u32 n, StepCall call);

} // namespace t4r::fight
