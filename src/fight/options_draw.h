#pragma once

// The drawing of the options' pages (docs/specs/menus.md §3.5, §3.6).

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// 0x273C98, 0x274A68, 0x275518, 0x2772C0, 0x275D28, 0x277B80: a page's layout under the panels. `k` the page's block, `file` its layout's file,
// `title` the number of the layout's title object (its frame is title + 2), `lower` how far the frame hangs lower.
void options_page_draw(std::span<u8> ram, StepCall call, u32 k, u32 file, u32 title, float lower, u32 sp);

void records_draw(std::span<u8> ram, StepCall call, u32 sp);                                        // 0x278C20: the page of records
void records_heads(std::span<u8> ram, StepCall call, u32 page, u32 own, u32 all, u32 sp);           // 0x27B350: what stands still
void records_rows(std::span<u8> ram, StepCall call, u32 page, u32 own, u32 all, s32 scroll, u32 sp); // 0x27B630: the rows in sight
void records_object(std::span<u8> ram, StepCall call, u32 aside, u32 id, u32 list, u32 sp);         // 0x27B2B0: one, moved to its page's place
void layout_object_depth(std::span<u8> ram, u32 depth, u32 o);                                      // 0x236A50: +0x2C of every piece

} // namespace t4r::fight
