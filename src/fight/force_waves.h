// Tekken Force's waves, items and doors, frame by frame (J8.5). docs/specs/tekken_force.md §5.
#pragma once

#include <span>

#include "base/bytes.h"
#include "base/ee_float.h"
#include "fight/round_start.h"

namespace t4r::fight {

void force_frame(std::span<u8> ram, StepCall call, u32 player, u32 sp);                   // 0x2602C0
void force_enemy_frame(std::span<u8> ram, StepCall call, u32 enemy);                      // 0x25CC60
void force_enemy_enter(std::span<u8> ram, StepCall call, u32 enemy, u32 player, u32 sp);  // 0x25E7A8
void force_event(std::span<u8> ram, StepCall call, u32 event, u32 sp);                    // 0x25ECC0
void force_item_frame(std::span<u8> ram, StepCall call, u32 item, u32 player);            // 0x25D050
u32 force_item_wall(std::span<u8> ram, StepCall call, u32 at, u32 last, u32 speed, u32 sp, ee::F radius); // 0x2614D8
void force_notes_frame(std::span<u8> ram, StepCall call);                                 // 0x25C6C8
void force_note_time(std::span<u8> ram, StepCall call, u32 seconds, u32 sp);              // 0x25EBB8
void force_beaten(std::span<u8> ram, StepCall call, u32 name, u32 move, u32 kind);        // 0x262E48
void force_last_move(std::span<u8> ram, StepCall call, u32 move);                         // 0x262FF8
void fighter_stand_at(std::span<u8> ram, StepCall call, u32 who, u32 at);                 // 0x259EC0
void fighter_first_move(std::span<u8> ram, StepCall call, u32 who, u32 rival, u32 at, u32 move); // 0x19A248
void cpu_level_set(std::span<u8> ram, StepCall call, u32 who, s32 level);                 // 0x1D3948
u32 sound_play_grouped(std::span<u8> ram, StepCall call, u32 id, u32 a, u32 b);           // 0x2248D0
u32 stage_part_find(ByteSpan ram, u32 list, u32 id);                                      // 0x206408
u32 stage_parts(ByteSpan ram);                                                            // 0x2062F0
u32 binary_search(std::span<u8> ram, StepCall call, u32 key, u32 first, u32 count, u32 size, u32 compare); // 0x2A1790
void line_plane_drop(std::span<u8> ram, u32 out, u32 normal, u32 on, u32 from);           // 0x1B73F8

// The conditions of an event: each clears the word at `flag` when it doesn't hold, and gives it back.
u32 force_if_wave(std::span<u8> ram, u32 test, u32 flag);                  // 0x25E208
u32 force_if_beaten(std::span<u8> ram, u32 test, u32 flag);                // 0x25E240
u32 force_if_enemy(std::span<u8> ram, u32 test, u32 flag);                 // 0x25E328
u32 force_if_time(std::span<u8> ram, u32 test, u32 flag);                  // 0x25E490
u32 force_if_door(std::span<u8> ram, StepCall call, u32 test, u32 flag);   // 0x25E548
u32 force_if_counter(std::span<u8> ram, u32 test, u32 flag);               // 0x25E5B8
u32 force_if_partner(std::span<u8> ram, u32 test, u32 flag);               // 0x25E678

// The lists: enemies out and waiting, items out and free, barrels out and free, notes shown and free.
void force_enemy_leave(std::span<u8> ram, u32 enemy); // 0x25CB48
u32 force_enemy_take(std::span<u8> ram, u32 enemy);   // 0x25CBD0
u32 force_item_take(std::span<u8> ram, u32 item);     // 0x25CFE0
void force_item_free(std::span<u8> ram, u32 item);    // 0x25CF78
u32 force_barrel_take(std::span<u8> ram, u32 barrel); // 0x25D670
void force_barrel_free(std::span<u8> ram, u32 barrel); // 0x25D608
u32 force_note_take(std::span<u8> ram, u32 note);     // 0x25C668
void force_note_free(std::span<u8> ram, u32 note);    // 0x25C610

} // namespace t4r::fight
