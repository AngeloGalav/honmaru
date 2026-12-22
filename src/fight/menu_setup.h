#pragma once
// What the main menu's handler (menus.md §2.1) calls to set itself up: its entry list, the background
// preloader (a list of check / request pairs), the panels' start values, and the title's and the video's
// requests that the preloader ends with. Facts in docs/specs/menus.md §2.2. Every call to another routine
// goes out through `call`, so the dispatch picks a port when there is one.

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// The preloader.
void preload_start(std::span<u8> ram, u32 list);                        // 0x1E0688
u32 preload_advance(std::span<u8> ram, StepCall call, u32 list);        // 0x1E0630
void preload_frame(std::span<u8> ram, StepCall call);                   // 0x1E0690

// The requests and checks it runs (the options' are in front_setup.h).
void menu_request_sounds(std::span<u8> ram, StepCall call);             // 0x213C30
u32 menu_sounds_loaded(std::span<u8> ram, StepCall call);               // 0x213C58
void menu_release_sounds(std::span<u8> ram, StepCall call);             // 0x213C78
void force_request_layout(std::span<u8> ram, StepCall call);            // 0x27DC28
u32 force_layout_loaded(std::span<u8> ram, StepCall call);              // 0x27DC68
void title_request(std::span<u8> ram, StepCall call);                   // 0x1F0258
void front_release_layouts(std::span<u8> ram, StepCall call);           // 0x1F0340
void video_request(std::span<u8> ram, StepCall call);                   // 0x1FE3C8
u32 video_loaded(std::span<u8> ram, StepCall call);                     // 0x1FE498

// The menu's state.
u32 menu_build_entries(std::span<u8> ram, StepCall call, u32 to);       // 0x1E0968
void menu_panels_init(std::span<u8> ram, StepCall call, u32 sp);        // 0x27CD50
void menu_timers_init(std::span<u8> ram);                               // 0x27CE18
void menu_show_first_boot(std::span<u8> ram, StepCall call);            // 0x27CE88
void menu_show_list(std::span<u8> ram, StepCall call, u32 sp);          // 0x27CEC8
void menu_show_notice(std::span<u8> ram, StepCall call);                // 0x27CF38
void menu_notice_open(std::span<u8> ram);                               // 0x27CF78
void menu_notice_close(std::span<u8> ram);                              // 0x27CFE0
void first_boot_choose(std::span<u8> ram, StepCall call, u32 choice);   // 0x1E2138

// What it resets for the fight.
void pose_timers_reset(std::span<u8> ram, StepCall call);               // 0x1AAA40
void fight_2af20c_reset(std::span<u8> ram);                             // 0x1AC580
void players_names_reset(std::span<u8> ram, StepCall call, u32 force);  // 0x1AAED0
void player_name_reset(std::span<u8> ram, StepCall call, u32 i, u32 full); // 0x24A690

// The screen fade: a held colour, and the fade from it (0x250C78 is in select_draw.h).
void front_fade_step(std::span<u8> ram, StepCall call);                  // 0x250DA8, once a frame
void front_fade_hold(std::span<u8> ram, u32 level, u32 r, u32 g, u32 b); // 0x250D40
void front_fade_in(std::span<u8> ram, u32 n, u32 r, u32 g, u32 b);       // 0x250CD8

} // namespace t4r::fight
