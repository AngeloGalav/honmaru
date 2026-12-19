#pragma once
// The options screen (mode 3): the handler 0x1E1A20, the page navigator and page 0 (OPTIONS) with its
// update, draw and entrance, ported from the facts in docs/specs/menus.md §3.2-3.4. Every call to another
// routine goes out through `call`, so the dispatch picks a port when there is one.

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void options_frame(std::span<u8> ram, StepCall call);                         // 0x1E1A20
void options_navigate(std::span<u8> ram, StepCall call, u32 page, u32 e, u32 p); // 0x1E17B0
u32 options_slider(std::span<u8> ram, StepCall call, u32 item, s32 d);         // 0x1E1680
u32 options_choice(std::span<u8> ram, StepCall call, u32 item, s32 d);         // 0x1E1710
void options_defaults(std::span<u8> ram, StepCall call, u32 page);             // 0x1E15D0
void options_rows(std::span<u8> ram, StepCall call, u32 page);                 // 0x1E1468
void options_page0_update(std::span<u8> ram, StepCall call, u32 sp);           // 0x273998 (sp: its frame)
void options_page0_draw(std::span<u8> ram, StepCall call);                     // 0x273C98
void options_page0_reset(std::span<u8> ram, StepCall call);                    // 0x273858
u32 options_entrance(std::span<u8> ram, StepCall call, u32 K);                 // 0x2791B0
void options_reset_pages(std::span<u8> ram, StepCall call);                    // 0x279130
// The other pages' resets (§3.5), each when its layout slot is loaded.
void options_page_reset(std::span<u8> ram, StepCall call, u32 slot, u32 K); // 0x273EE0 / 0x274CD8 / 0x277550
void options_page3_reset(std::span<u8> ram, StepCall call);                 // 0x276418
void options_page4_reset(std::span<u8> ram, StepCall call);                 // 0x2756B8
void options_page6_reset(std::span<u8> ram, StepCall call);                 // 0x277D98
void options_pads_reset(std::span<u8> ram, StepCall call);                  // 0x1E2B30
// 0x2700C0: the six matrices at R from the page's objects a and b and the panel's objects 6, 3, 4, 2.
void options_take_matrices(std::span<u8> ram, StepCall call, u32 K, u32 a, u32 b, u32 R);
void options_panel_matrix(std::span<u8> ram, StepCall call, u32 id, u32 to); // 0x24CF90 and its three siblings
// The entrance helpers (§3.4); a and b are float bits.
void options_slide(std::span<u8> ram, StepCall call, u32 a, u32 b, u32 lo, u32 hi, u32 t, u32 id, u32 L, u32 R);
void options_grow(std::span<u8> ram, StepCall call, u32 a, u32 lo, u32 hi, u32 t, u32 id, u32 L, u32 R);
void options_reveal(std::span<u8> ram, StepCall call, u32 lo, u32 hi, u32 t);
// 0x24CD40: one panel object drawn with its record (a is float bits).
void options_panel(std::span<u8> ram, StepCall call, u32 a, u32 R, u32 i);
// The "current row" setters 0x2738F0 / 0x273F70 / 0x274D68 / 0x2775E0, on block B.
void options_set_row(std::span<u8> ram, u32 B, u32 row);
// 0x278118: s16 +0x52 = v on each object of the records layout.
void options_show_records(std::span<u8> ram, u32 v);

} // namespace t4r::fight
