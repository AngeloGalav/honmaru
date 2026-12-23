#pragma once

// What practice shows (docs/specs/practice.md §3, §4): its page of settings and the lines over the fight.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void practice_page_open(std::span<u8> ram, StepCall call);           // 0x26D508
u32 practice_page_slide(std::span<u8> ram, StepCall call);           // 0x26F500: 0 once it is in place
void practice_page_set(std::span<u8> ram, StepCall call);            // 0x26EB50: every object by the settings
void practice_page_draw(std::span<u8> ram, StepCall call);           // 0x26F310
void practice_page_title(std::span<u8> ram, StepCall call);          // 0x26E318
void practice_page_help(std::span<u8> ram, StepCall call, u32 sp);   // 0x26E650
void practice_page_values(std::span<u8> ram, StepCall call);         // 0x26D988: what the first options are set to
void practice_page_switches(std::span<u8> ram, StepCall call);       // 0x26DFD8: and the switches
void practice_page_arrow(std::span<u8> ram, StepCall call);          // 0x26D6E8
void practice_page_bar(std::span<u8> ram, StepCall call);            // 0x26D878: the bar under the line
u32 practice_page_line(ByteSpan ram);                                // 0x26D660: the line's object
void practice_page_slide_title(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 now);  // 0x26F748
void practice_page_slide_frame(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 now);  // 0x26FC68
void practice_page_slide_lines(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 now);  // 0x26F880
void page_answers(std::span<u8> ram, StepCall call, u32 list, u32 yes, u32 question);         // 0x27C460
void practice_note(std::span<u8> ram, StepCall call, u32 text, u32 sp); // 0x26FD60
u32 practice_card_text(std::span<u8> ram, StepCall call, u32 other, u32 sp); // 0x26FDC0

void practice_lines_set(std::span<u8> ram, StepCall call, u32 set); // 0x24D630: damage, hits, the recorder
void practice_lines_draw(std::span<u8> ram, StepCall call);         // 0x24DDD0
void layout_list_draw(std::span<u8> ram, StepCall call, u32 list);  // 0x2359E8: draws a list's objects and turns them off

} // namespace t4r::fight
