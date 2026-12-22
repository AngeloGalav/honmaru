#pragma once

// The end of the game (J8.5): main mode 9, the champion's screen and the staff's names. Facts in docs/specs/ending.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

void ending_frame(std::span<u8> ram, StepCall call, u32 sp); // 0x1EB908, main mode 9

// The staff's names, scrolling up.
void credits_frame(std::span<u8> ram, StepCall call);                 // 0x2653F8: opening card, names, fade
void credits_setup(std::span<u8> ram, StepCall call);                 // 0x265140
void credits_card(std::span<u8> ram, StepCall call);                  // 0x2651C0
void credits_next(std::span<u8> ram, StepCall call, u32 state);       // 0x2652D8: the next line, when there is room
s32 credits_place(std::span<u8> ram, StepCall call, u32 align, u32 text, u32 font); // 0x265250

// The lines on screen: 64 places in two lists.
void lines_setup(std::span<u8> ram);                                                                // 0x264C30
void lines_draw(std::span<u8> ram, StepCall call);                                                  // 0x264EC0: draws and scrolls
void lines_add(std::span<u8> ram, StepCall call, u32 text, s32 x, s32 y, u32 font, u32 color, s32 gap); // 0x265048
u32 line_take(std::span<u8> ram);                                                                   // 0x264CD0
void line_drop(std::span<u8> ram, u32 line);                                                        // 0x264D48
void line_glow(std::span<u8> ram, StepCall call, u32 font, s32 x, u32 y, u32 color, u32 text, s32 alpha); // 0x264DB8

// The pictures a screen shows this frame: up to 8 in a list the drawing reads.
void ending_picture(std::span<u8> ram, StepCall call, const u32* v, u32 scale); // 0x1FE0A8
void ending_picture_show(std::span<u8> ram, StepCall call);                           // 0x1FE178
void ending_picture_ready(std::span<u8> ram, StepCall call);                          // 0x1FE280
void ending_files(std::span<u8> ram, StepCall call);                                  // 0x205898

} // namespace t4r::fight
