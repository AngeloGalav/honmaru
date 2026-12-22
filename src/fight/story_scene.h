// Story mode's scenes before a fight (J8.5): mode 4's states 25-28, four pictures with voices and subtitles.
// Ported from docs/specs/fight_states.md §5.

#pragma once

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

u32 scene_state_begin(std::span<u8> ram, StepCall call, u32 g); // 0x249B50, state 25
u32 scene_state_load(std::span<u8> ram, StepCall call);         // 0x249C50, state 26
u32 scene_state_wait(std::span<u8> ram, StepCall call);         // 0x249D10, state 27
u32 scene_state_play(std::span<u8> ram, StepCall call);         // 0x249940, state 28
void scene_draw(std::span<u8> ram, StepCall call, u32 sp);      // 0x249A68

void scene_step(std::span<u8> ram, StepCall call, u32 o);       // 0x249480
bool scene_fade(std::span<u8> ram, StepCall call, u32 o);       // 0x249260: a fade begins or runs
void scene_picture(std::span<u8> ram, StepCall call, u32 o);    // 0x2490A8: the next picture
void scene_picture_run(std::span<u8> ram, StepCall call, u32 o); // 0x249150
void scene_ending(std::span<u8> ram, StepCall call, u32 o);     // 0x2493B0
void scene_end(std::span<u8> ram, StepCall call, u32 o);        // 0x2493F8
void scene_voice(std::span<u8> ram, StepCall call, u32 o);      // 0x248CD0
void scene_start(std::span<u8> ram, StepCall call, u32 o);      // 0x248EC0
void scene_time_lines(std::span<u8> ram, StepCall call, u32 o); // 0x248F20: when each subtitle line shows
void scene_subtitles(std::span<u8> ram, StepCall call, u32 o);  // 0x248DE0
void scene_text_build(std::span<u8> ram, StepCall call, u32 data);                       // 0x249808
void scene_text_page(std::span<u8> ram, StepCall call, u32 i, u32 text, u32 places, u32 sp); // 0x249730
void text_pages_build(std::span<u8> ram, StepCall call, u32 to, u32 text, u32 places, u32 color, u32 lines, u32 rows,
                      u32 sp);                                  // 0x235008
u32 text_page_build(std::span<u8> ram, StepCall call, u32 page, u32 text, u32 place, u32 font, u32 rows_at); // 0x234CA8
u32 text_row_build(std::span<u8> ram, StepCall call, u32 row, u32 text, u32 font, s32 width, u32 sp);      // 0x234B20
u32 text_is_blank(std::span<u8> ram, StepCall call, u32 row);   // 0x234A28
void voices_stop(std::span<u8> ram, u32 only_waiting);          // 0x224C60

} // namespace t4r::fight
