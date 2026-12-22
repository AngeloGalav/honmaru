#pragma once
// The mode switch of the loop tail (docs/specs/loader.md §7): the pending mode and sub-state become current,
// and on a mode change the old mode's resource slots are flagged for release, the buffer table is laid out
// for the new mode and a few presentation blocks are reset. The front-end modes (0-3, 5, 6, 8, 10, 12, 14) are
// handled; the others' arms stay outside. Every call to another routine goes out through `call`, so the
// dispatch picks a port when there is one.

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// The loop tail's switch, and the per-mode resource transition. mode_resources returns false (and does
// nothing) for a new mode whose arm is not ported (§7.2).
void mode_switch(std::span<u8> ram, StepCall call);                         // 0x1978D0
void request_mode(std::span<u8> ram, StepCall call, u32 mode);              // 0x196F60
void mode_resources(std::span<u8> ram, StepCall call, u32 now, u32 before); // 0x205B48
// The buffers of the modes that fight, from the mode before (loader.md §7.8).
void fight_resources(std::span<u8> ram, StepCall call, u32 before);        // 0x205540, modes 4 and 9
void quick_select_resources(std::span<u8> ram, StepCall call, u32 before); // 0x205630, mode 7
void movie_resources(std::span<u8> ram, StepCall call, u32 before);        // 0x205688, mode 8
void movie_buffers(std::span<u8> ram, StepCall call, u32 before);          // 0x205408
void ranking_resources(std::span<u8> ram, StepCall call, u32 before);      // 0x2056F0, mode 0xB
void ranking_buffers(std::span<u8> ram, u32 base);                         // 0x204C48
void theater_resources(std::span<u8> ram, StepCall call, u32 before);      // 0x205788, mode 0xD
void fight_buffers(std::span<u8> ram, StepCall call, u32 fighters);        // 0x205320
void fight_buffers_common(std::span<u8> ram, StepCall call, u32 fighters); // 0x2050E8
void fight_buffers_practice(std::span<u8> ram, StepCall call, u32 fighters); // 0x2051A0
void fight_buffers_force(std::span<u8> ram, StepCall call, u32 fighters);  // 0x205268
void replay_buffers(std::span<u8> ram, StepCall call);                     // 0x19AC20

// Release (§7.3).
void buffers_clear(std::span<u8> ram, u32 keep);                  // 0x2046F0
void release_fighters(std::span<u8> ram, StepCall call, u32 sp);  // 0x204738
void release_partners(std::span<u8> ram, StepCall call, u32 sp);  // 0x2047A8
void release_stage(std::span<u8> ram, StepCall call, u32 sp);     // 0x204818
void release_slot_6e(std::span<u8> ram, StepCall call);           // 0x2047F8
void release_area3(std::span<u8> ram, StepCall call, u32 sp);     // 0x204868
void release_area5(std::span<u8> ram, StepCall call, u32 sp);     // 0x2048A8
void release_front(std::span<u8> ram, StepCall call);             // 0x2048E0
void release_keep_fighters(std::span<u8> ram, StepCall call);     // 0x204930
void flag_fighter_slots(std::span<u8> ram, StepCall call, u32 i); // 0x2024A0
void flag_partner_slots(std::span<u8> ram, StepCall call);        // 0x202400
void flag_stage_slots(std::span<u8> ram, StepCall call);          // 0x2028B8
void flag_fighter_extras(std::span<u8> ram, StepCall call);       // 0x202B28

// The allocator areas by mode and game kind (§7.4): each returns the start and writes the end at `out`.
void area_set(std::span<u8> ram, u32 area, u32 start, u32 end);          // 0x213F60
u32 area_fighter(std::span<u8> ram, u32 out, u32 i, u32 kind);           // 0x204388
u32 area_partner(std::span<u8> ram, u32 out, u32 kind);                  // 0x204480
u32 area_stage(std::span<u8> ram, u32 out, u32 kind);                    // 0x204510
u32 area_3(std::span<u8> ram, u32 out, u32 kind);                        // 0x2045F0
u32 area_5(std::span<u8> ram, u32 out);                                  // 0x204698

// The buffer table by mode (§7.5).
void buffers_front(std::span<u8> ram, u32 base);      // 0x204D08
void buffers_front_enter(std::span<u8> ram, StepCall call); // 0x2050C0
void buffers_select(std::span<u8> ram, u32 base);     // 0x204E28
void buffers_select_enter(std::span<u8> ram);         // 0x205390

// The presentation blocks a switch resets (§7.6): the film object (HiFilmStopMode, the replay's stopped
// mode), its track list and tracks, and the picture memory by mode.
void film_track_set(std::span<u8> ram, u32 track, u32 start, u32 size);  // 0x268D30
void film_track_clear(std::span<u8> ram, u32 track);                     // 0x268CD8
void film_track_rewind(std::span<u8> ram, u32 track);                    // 0x268D08
void film_track_init(std::span<u8> ram, StepCall call, u32 track, u32 start, u32 size); // 0x2674B0
void film_clear_marks(std::span<u8> ram, u32 film);                      // 0x268C80
void film_init(std::span<u8> ram, StepCall call, u32 film, u32 tracks, s32 n, u32 start, s32 size); // 0x267690
void film_object_clear_marks(std::span<u8> ram, u32 obj);                // 0x268C20
void film_stop_enter(std::span<u8> ram, StepCall call, u32 mode, u32 obj); // 0x267988
void film_object_stop(std::span<u8> ram, StepCall call, u32 obj);        // 0x2686A0
void film_object_init(std::span<u8> ram, StepCall call, u32 obj, u32 film); // 0x268400
void picture_memory_layout(std::span<u8> ram, StepCall call, u32 layout); // 0x214548
void picture_memory_by_mode(std::span<u8> ram, StepCall call, u32 mode);  // 0x214610

} // namespace t4r::fight
