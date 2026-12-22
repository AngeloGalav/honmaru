#pragma once

// The results pages (J8.5): main mode 12, after a time attack, a team battle and a survival, with the code a new record gives.
// Facts in docs/specs/results_screen.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

void results_frame(std::span<u8> ram, StepCall call, u32 sp); // 0x26C178, main mode 12

void team_results_step(std::span<u8> ram, StepCall call);   // 0x265820
void team_results_winner(std::span<u8> ram, StepCall call); // 0x2656B8

void time_results_step(std::span<u8> ram, StepCall call);                                 // 0x266D38
void time_results_rows(std::span<u8> ram, StepCall call, u32 game, s32 rows, s32 part, u32 sp); // 0x266AC8
void time_results_total(std::span<u8> ram, StepCall call, u32 game);                      // 0x266C38
void time_results_faces(std::span<u8> ram, StepCall call, u32 pack);                      // 0x26BFA0
void time_results_row(std::span<u8> ram, StepCall call, u32 fight, u32 on, s32 frames);   // 0x26B138
bool time_results_length(std::span<u8> ram, u32 to, s32 row);                                  // 0x266AA0
void time_results_roll(std::span<u8> ram, StepCall call, s32 fight, s32 column);              // 0x26AE10: the digits
s32 time_of_fight(std::span<u8> ram, StepCall call, u32 fight);                           // 0x26BC28
s32 time_of_fights(std::span<u8> ram, StepCall call);                                     // 0x26BCA8

void survival_results_step(std::span<u8> ram, StepCall call);                      // 0x2671A8
void survival_results_beaten(std::span<u8> ram, StepCall call, u32 game, s32 many); // 0x2670D0
void survival_wins_shape(std::span<u8> ram, StepCall call, s32 wins, u32 pack);    // 0x26C078
void survival_place(std::span<u8> ram, StepCall call, u32 place);                  // 0x26CB48

void results_time(std::span<u8> ram, StepCall call, s32 fight, s32 round, s32 time, u32 pack, s32 how); // 0x26B770: digits
void results_prompt(std::span<u8> ram, StepCall call, u32 on);                                          // 0x26ACE0

// The code: a record packed into 60 bits, twelve letters.
s32 bits_read(std::span<u8> ram, u32 from, s32 at, s32 count, u32 error);        // 0x1FF218
void bits_write(std::span<u8> ram, u32 to, s32 value, s32 at, s32 count);        // 0x1FF2E0
void code_pack(std::span<u8> ram, StepCall call, u32 to, u32 who, u32 value, bool wins); // 0x20BD18 (a time), 0x20BE98 (wins)
u32 code_noise(std::span<u8> ram, StepCall call, u32 bits);                      // 0x20BC48
void code_scramble(std::span<u8> ram, StepCall call, u32 to, s32 count, u32 from, s32 head, s32 step, u32 sp); // 0x200B20
void code_letters(std::span<u8> ram, StepCall call, u32 to, s32 count, u32 from, u32 sp);                      // 0x200CB0

// The line at the foot: EXIT, or the code while it is asked for.
void code_line_start(std::span<u8> ram, StepCall call, u32 pad, u32 code); // 0x248AB8
bool code_line(std::span<u8> ram, StepCall call, u32 sp);                  // 0x248B48
void code_line_print(std::span<u8> ram, StepCall call, u32 code, u32 color, s32 x, u32 y); // 0x248998

// The drawing (results_draw.cpp).
void results_draw(std::span<u8> ram, StepCall call);                                   // 0x26D430, main mode 12's in 0x27FDE8
void time_results_draw(std::span<u8> ram, StepCall call, u32 sp);                      // 0x26C758
void survival_results_draw(std::span<u8> ram, StepCall call, u32 sp);                  // 0x26D1F0
void survival_wins(std::span<u8> ram, StepCall call, u32 wins);                        // 0x26C8F0
void team_results_draw(std::span<u8> ram, StepCall call, u32 sp);                      // 0x266988
void team_node(std::span<u8> ram, StepCall call, u32 node, u32 matrix, u32 color);     // 0x265BF8
void team_members(std::span<u8> ram, StepCall call, u32 team, s32 beaten, u32 second); // 0x266620
void team_scores(std::span<u8> ram, StepCall call);                                    // 0x2667B0
void team_rows(std::span<u8> ram, StepCall call, u32 teams, s32 now, u32 sp);          // 0x2661A8
void team_row_name(std::span<u8> ram, StepCall call, s32 x, s32 y, u32 who, u32 result, u32 before, u32 second, u32 sp); // 0x265FB0
void team_row_face(std::span<u8> ram, StepCall call, s32 x, s32 y, u32 who, u32 result, u32 second, u32 whole, u32 sp);  // 0x265D28
void page_darken(std::span<u8> ram, StepCall call, u32 level);                         // 0x24CB90

} // namespace t4r::fight
