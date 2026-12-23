#pragma once

// The memory card (docs/specs/saves.md §4, §7): the driver that does the card's work a step a frame, the
// jobs with their questions, and what starts them. Sony's card library stays outside.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

inline constexpr u32 kCardDriver = 0x1CD53A0, kCardRequest = 0x1CD5850, kCardJob = 0x1CD58C0;

// The library's calls (libmc): these reach the outside handler.
inline constexpr u32 kMcOpen = 0x2947E0, kMcMkdir = 0x294918, kMcClose = 0x294950, kMcRead = 0x294B70, kMcWrite = 0x294C90, kMcSync = 0x294E80,
                     kMcGetInfo = 0x294FB8, kMcGetDir = 0x2951B0, kMcChdir = 0x295390, kMcFormat = 0x2954E0, kMcDelete = 0x2955A8, kMcUnformat = 0x295AC8,
                     kMcInit = 0x294440;
inline constexpr u32 kLocalClock = 0x296380; // the console's clock (JST) made local time

void card_driver_reset(std::span<u8> ram, StepCall call);                           // 0x22ED20
void card_driver_step(std::span<u8> ram, StepCall call, u32 sp);                    // 0x22E040
s32 card_wait(std::span<u8> ram, StepCall call, u32 d);                             // 0x22DE50
u32 card_kind(std::span<u8> ram, u32 d);                                            // 0x22DFB0
void card_status_make(std::span<u8> ram, u32 d);                                    // 0x22DA40
u32 card_command(std::span<u8> ram, StepCall call, u32 fn, const u32* a);           // 0x22DAB8 to 0x22DDD8
u32 card_request_save(std::span<u8> ram, StepCall call, const u32* a);              // 0x22CDA8
u32 card_request_read(std::span<u8> ram, const u32* a);                             // 0x22CEA0
u32 card_ask(std::span<u8> ram, u32 state);                                         // 0x22CF20
u32 card_status(std::span<u8> ram);                                                 // 0x22D050
u32 card_blocks(std::span<u8> ram, const u32* a, u32 stack);                        // 0x22CD28
void card_scramble(std::span<u8> ram, StepCall call, u32 p);                        // 0x22D108
u32 card_unscramble(std::span<u8> ram, StepCall call, u32 p);                       // 0x22D5C0
u32 text_join(std::span<u8> ram, StepCall call, u32 to, std::span<const u32> parts); // 0x22B3C0

void card_jobs_step(std::span<u8> ram, StepCall call);                              // 0x2315F8
u32 card_job_state(std::span<u8> ram, StepCall call, u32 j, u32 state);             // the table 0x31F768
u32 card_job_status(u32 raw);                                                       // 0x231590
u32 card_bad_file(u32 status);                                                      // 0x22EEC8
u32 card_bad_replay(u32 status, u32 pressed);                                       // 0x22EF20
u32 card_bad_any(u32 status);                                                       // 0x22EF78
u32 card_bad_load(u32 status);                                                      // 0x22EFC8
u32 card_bad_list(u32 status);                                                      // 0x22F020

void card_for_replay(std::span<u8> ram, StepCall call, const u32* a);               // 0x231970
u32 card_replay_title(std::span<u8> ram, StepCall call, u32 to, u32 header);        // 0x2317A8
u32 card_system_start(std::span<u8> ram, StepCall call, u32 state, u32 y);          // 0x231C18, 0x231B70, 0x231C68, 0x231CB8
u32 card_replay_start(std::span<u8> ram, StepCall call, const u32* a, u32 state);   // 0x231DE0, 0x231E48
u32 card_replay_save(std::span<u8> ram, StepCall call, const u32* a);               // 0x231D08
u32 card_replay_list(std::span<u8> ram, StepCall call, const u32* a);               // 0x231EB0

// The card's message box (at the job + 0x190).
void notice_text(std::span<u8> ram, StepCall call, u32 box, u32 id);                // 0x22EE00
void notice_lines(std::span<u8> ram, StepCall call, u32 box, u32 file, u32 id, u32 sp); // 0x1ECFE0
u32 notice_line(std::span<u8> ram, StepCall call, u32 to, u32 from, u32 last, u32 sp);  // 0x1ECE90
void notice_size(std::span<u8> ram, StepCall call, u32 box, u32 colour);            // 0x1ED058
void notice_goes_to(std::span<u8> ram, u32 frame, const u32* a);                    // 0x1ECD38
void notice_frame_draw(std::span<u8> ram, StepCall call, u32 frame);                // 0x1ECD78
void notice_panel(std::span<u8> ram, StepCall call, const u32* a);                  // 0x1ECBF8
void notice_draw(std::span<u8> ram, StepCall call, u32 box, u32 sp);                // 0x1ED160
u32 notice_answer(std::span<u8> ram, StepCall call, u32 box, u32 pressed, u32 held); // 0x1ED558
u32 notice_answer_of_three(std::span<u8> ram, StepCall call, u32 box, u32 pressed); // 0x1ED608

// The replays' names (saves.md §2).
void replay_stamp(std::span<u8> ram, StepCall call, u32 header, u32 prefix, u32 sp); // 0x1EDE28
void replay_key_write(std::span<u8> ram, u32 to, u64 key);                          // 0x1EDC78
u64 replay_key_read(std::span<u8> ram, u32 from);                                   // 0x1EDD18
u32 replay_key_digit(std::span<u8> ram, u32 c);                                     // 0x1EDC38
u32 replay_mode_index(std::span<u8> ram, u32 mode);                                 // 0x1EDDD0
u32 replay_entry_read(std::span<u8> ram, StepCall call, u32 entry, u32 prefix);     // 0x1EE0A0
u32 replay_entries_keep(std::span<u8> ram, StepCall call, u32 n, u32 entries, u32 prefix); // 0x1EE1C0
u32 bcd_value(u32 v);                                                               // 0x22B040

// A replay in the card's buffer (resource 0x71).
void replay_unpack(std::span<u8> ram, StepCall call);                               // 0x19CD20
u32 replay_load(std::span<u8> ram, StepCall call, u32 name, u32 port);              // 0x19D3E0
u32 replay_save(std::span<u8> ram, StepCall call, u32 sp);                          // 0x19C900
void replay_round(std::span<u8> ram, u32 round);                                    // 0x19B908
void replay_seed(std::span<u8> ram, StepCall call);              // 0x19BC88
void replay_round_begin(std::span<u8> ram, StepCall call);       // 0x19BCA8
u32 replay_input(std::span<u8> ram, StepCall call, u32 fighter); // 0x19C028
void replay_ring_next(std::span<u8> ram, StepCall call);         // 0x19B068
void replay_go(std::span<u8> ram, StepCall call);                                   // 0x19D750

} // namespace t4r::fight
