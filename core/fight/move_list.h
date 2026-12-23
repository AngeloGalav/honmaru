#pragma once

// The paused fight's list of moves (docs/specs/pause_control.md, "The list of moves").

#include <vector>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x1AAFA0(fighter, out): the moves the list shows, as addresses; returns their count.
u32 move_list_gather(std::span<u8> ram, u32 fighter, u32 out, StepCall call);
// fn @ 0x1AB240(fighter, other): a player's frame in the list. Frame 0x3B0.
void move_list_frame(std::span<u8> ram, u32 fighter, u32 other, u32 sp, StepCall call);
// fn @ 0x24BAA8(fighter, both sides, moves, picked, count): scrolls the window and prints its rows. Frame 0x120.
void move_list_window(std::span<u8> ram, u32 fighter, u32 two, u32 moves, s32 picked, s32 count, u32 sp, StepCall call);
// fn @ 0x24A750(fighter, moves, count, lit): the commands of the moves to do, with the part being done lit. Frame 0xC00: the
// lines the original keeps in the scratchpad are on the stack.
void command_window(std::span<u8> ram, u32 fighter, u32 moves, s32 count, u32 lit, u32 sp, StepCall call);
// fn @ 0x24A718(fighter): how far the window still has to scroll.
s32 move_list_moving(std::span<u8> ram, u32 fighter);
// fn @ 0x251300(x, width, y, height): clips what is drawn from here on; text is queued, so the app's text layer reads text_clips.
void clip_rows(std::span<u8> ram, u32 x, u32 w, u32 y, u32 h, StepCall call);
// fn @ 0x1DC660(register, value): the same for the button icons' five packets.
void icon_register(std::span<u8> ram, u64 reg, u64 value);
void icons_empty(std::span<u8> ram); // 0x1DCA28's end: the five sets start again once they are drawn (text.md §6)

struct TextClip {
    u32 from; // the text queue's write pointer when it was set
    int y0, y1;
};
extern std::vector<TextClip> text_clips; // the app empties it with the queue

} // namespace t4r::fight
