#pragma once
// The VS screen between the character select and a fight: its moving parts, its two portrait panels and the lists its
// drawer reads (docs/specs/fight_states.md §4).

#include <initializer_list>
#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

u32 vs_step(std::span<u8> ram, StepCall call);                     // 0x1F9DE8
void vs_backdrops(std::span<u8> ram, StepCall call);               // 0x1F8DC8, parts 0 and 1
void vs_emblem(std::span<u8> ram, StepCall call);                  // 0x1F93A8, part 10
void vs_flash(std::span<u8> ram, StepCall call);                   // 0x1F9558, part 6
void vs_letters(std::span<u8> ram, StepCall call);                   // 0x1F96C8, parts 8 and 9
void vs_bars(std::span<u8> ram, StepCall call);                    // 0x1F9028, parts 4, 5, 2 and 3
void vs_caption(std::span<u8> ram, StepCall call);                 // 0x1F98F0, part 7
void vs_teams(std::span<u8> ram, StepCall call);                   // 0x1F9A50, parts 11 and 12
void vs_portraits(std::span<u8> ram, StepCall call, u32 sp);       // 0x1F82F8
void vs_force_picture(std::span<u8> ram, StepCall call, u32 sp);   // 0x1F8980

// Adds a picture to a list: 0x1F7B78 (file 0x67), 0x1F7C48 (0x68), 0x1F7A98 (0x86, with a colour).
// v = picture, blend, x, y, z, scale x, scale y, alpha, colour.
void vs_list_add(std::span<u8> ram, StepCall call, u32 count, u32 most, u32 pictures, u32 file, std::initializer_list<u32> v);
// Adds a four-corner panel: 0x1F7D18.
void vs_panel_add(std::span<u8> ram, StepCall call, u32 picture, u32 flags, u32 corners, u32 colour, u32 w, u32 h, u32 alpha);

} // namespace t4r::fight
