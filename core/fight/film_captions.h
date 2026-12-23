#pragma once

// The words at the bottom of the films, and those of the talks before a story's last fights. Facts in docs/specs/text.md §9.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

u32 film_text(std::span<const u8> ram, s32 n);                                                                 // 0x1FED98
u32 caption_light(u32 from, u32 to, u32 flags, u32 now, u32 first);                                            // 0x229330
void film_captions(std::span<u8> ram, StepCall call, s32 picture);                                             // 0x229710
void film_caption(std::span<u8> ram, StepCall call, s32 text, u32 light, u32 place, u32 sp);                   // 0x2293B0
void captions_page(std::span<u8> ram, StepCall call, u32 on);                                                  // 0x22AAA8
void text_box_print_lit(std::span<u8> ram, StepCall call, u32 box, u32 text, u32 font, u32 colour, u32 light, u32 sp); // 0x2347A8
void talk_line(std::span<u8> ram, StepCall call, u32 font, u32 colour, u32 y, u64 id, u32 sp);                 // 0x1FEED8; 0x1FEE60: id 0xE5

} // namespace t4r::fight
