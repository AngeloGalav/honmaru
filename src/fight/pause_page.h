#pragma once

// The pause menu's page and the page of the buttons it opens (docs/specs/pause_control.md, "The page").

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x2702B0(): the page starts sliding in.
void pause_page_open(std::span<u8> ram, StepCall call);
// fn @ 0x2729B0(): a frame of the slide; 1 until it is over.
u32 pause_page_slide(std::span<u8> ram, StepCall call);
// fn @ 0x2707C0(): the page's colours for the kind of game.
void pause_page_colours(std::span<u8> ram);
// fn @ 0x2708A0(): the lines, the marker and the help. Frame 0x480.
void pause_page_lines(std::span<u8> ram, u32 sp, StepCall call);
// fn @ 0x2705E0(): the open page's frame, or the buttons' one.
void pause_page_frame(std::span<u8> ram, StepCall call);
// fn @ 0x2723C8(): draws the page. Frame 0x120.
void pause_page_draw(std::span<u8> ram, u32 sp, StepCall call);
void force_page_text(std::span<u8> ram, u32 sp, StepCall call);
// fn @ 0x27C358(x, y; list, which): yes and no. Frame 0xD0.
void pause_yes_no(std::span<u8> ram, u32 x, u32 y, u32 list, u32 which, u32 sp, StepCall call);
// The slide's pieces: 0x2712B0(player, on, list), 0x272138, 0x2730B8 and 0x273468 (from, to, now).
void pause_keys_show(std::span<u8> ram, u32 p, u32 on, u32 list, StepCall call);
void pause_keys_in(std::span<u8> ram, u32 from, u32 to, u32 now, StepCall call);
void pause_lines_in(std::span<u8> ram, u32 from, u32 to, u32 now, u32 sp, StepCall call);
void pause_text_in(std::span<u8> ram, u32 from, u32 to, u32 now, StepCall call);

// fn @ 0x270648(player): the buttons as the settings have them.
void pause_keys_read(std::span<u8> ram, u32 p, StepCall call);
// fn @ 0x271AA0(), 0x271508(player) (frame 0x490), 0x271348(player, button, slot): the page of the buttons.
void pause_keys_frame(std::span<u8> ram, StepCall call);
void pause_keys_player(std::span<u8> ram, u32 p, u32 sp, StepCall call);
void pause_key_change(std::span<u8> ram, u32 p, u32 bit, u32 slot, StepCall call);
// fn @ 0x26FF98(player, line): follows the line picked, past the ones a pad can't have.
void pause_keys_line(std::span<u8> ram, u32 p, u32 line, StepCall call);
// fn @ 0x1E2A98(), 0x1E2970(), 0x1E2688(menu, its other half, pressed, repeated, held): both players' answers; 0 to leave.
u32 pause_keys_step(std::span<u8> ram, StepCall call);
u32 pause_keys_answers(std::span<u8> ram, StepCall call);
u32 pause_keys_answer(std::span<u8> ram, u32 menu, u32 other, u32 pressed, u32 repeated, u32 held, StepCall call);
u32 pad_slot(u32 pad);

} // namespace t4r::fight
