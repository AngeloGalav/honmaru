#pragma once

// The quick character select (J8.5): main mode 7, of the modes without the full select's screen.
// Facts in docs/specs/quick_select.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

void quick_select_frame(std::span<u8> ram, StepCall call); // 0x1E6BA0, main mode 7

// `sel` is the common record (0x1E4FE8), `p` a player's (0x1E4FD8, 0x68 bytes each).
void quick_start(std::span<u8> ram, StepCall call, u32 sel, u32 players);                  // 0x1E68D8
void quick_random_step(std::span<u8> ram, StepCall call, u32 sel, u32 players, bool now);  // 0x1E5808
bool quick_players_step(std::span<u8> ram, StepCall call, u32 sel, u32 players);           // 0x1E67B8
u32 quick_player_step(std::span<u8> ram, StepCall call, u32 sel, u32 p, u32 rival);        // 0x1E61A8
void quick_cursor(std::span<u8> ram, StepCall call, u32 sel, u32 p, u32 pad);              // 0x1E5A78
bool quick_choose(std::span<u8> ram, StepCall call, u32 sel, u32 p, u32 pad, u32 rival, u32 sp); // 0x1E5DF8
void quick_team_size(std::span<u8> ram, StepCall call, u32 p, u32 pad);                    // 0x1E5B78
void quick_team_start(std::span<u8> ram, u32 p, u32 side);                                 // 0x1E59F0
void quick_take(std::span<u8> ram, StepCall call, u32 p, u32 who);                         // 0x1E5C98
bool quick_take_back(std::span<u8> ram, StepCall call, u32 p);                             // 0x1E5CF8: true if none was taken
void quick_handicap(std::span<u8> ram, StepCall call, u32 p, u32 pressed, u32 repeat);     // 0x1E5C00
void quick_stages(std::span<u8> ram, StepCall call, u32 sel);                              // 0x1E5768
bool quick_stage_step(std::span<u8> ram, StepCall call, u32 sel, u32 p, u32 side);         // 0x1E52A8
bool quick_debug_step(std::span<u8> ram, StepCall call, u32 sel, u32 pad);                 // 0x1E54B0
void quick_look(std::span<u8> ram, u32 p);                                                 // 0x1E5DB8
void quick_files(std::span<u8> ram, StepCall call, u32 p, u32 side);                       // 0x1E5660
void quick_files_of(std::span<u8> ram, StepCall call, u32 side, u32 who);                  // 0x1E5608
void quick_leave(std::span<u8> ram, StepCall call, u32 players);                           // 0x1E69D8
void quick_credits(std::span<u8> ram, StepCall call);                                      // 0x1E5248

// The drawing (quick_select_draw.cpp). `base` is the menus' block 0x27FBB0; its +0x14 the layout's nodes.
void quick_select_draw(std::span<u8> ram, StepCall call);                                     // 0x27F9A8, modes 7 and 13
void quick_draw_grid(std::span<u8> ram, StepCall call, u32 list, u32 sp);                     // 0x27E520
void quick_draw_players(std::span<u8> ram, StepCall call, u32 base, u32 players);             // 0x27E900
void quick_draw_cursors(std::span<u8> ram, StepCall call, u32 list, u32 sp);                  // 0x27EFC0
void quick_draw_help(std::span<u8> ram, StepCall call, u32 base, u32 players);                // 0x27F3F8
void quick_draw_stage(std::span<u8> ram, StepCall call, u32 base, u32 players);               // 0x27F788
void quick_draw_handicap(std::span<u8> ram, StepCall call, u32 players);                      // 0x27E0C8
void quick_draw_team_size(std::span<u8> ram, StepCall call, u32 base, u32 players, u32 sp);   // 0x27E340
void quick_draw_number(std::span<u8> ram, StepCall call, u32 list, s32 value, u32 first, u32 digits, bool lead, s32 many); // 0x27FC98
bool quick_unlocked(std::span<u8> ram, StepCall call, u32 character, u32 k);                  // 0x20F988
bool quick_all_unlocked(std::span<u8> ram, StepCall call, u32 character);                     // 0x20FA60

} // namespace t4r::fight
