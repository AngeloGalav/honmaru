#pragma once

// The Theater (docs/specs/theater.md): the films, the music and the replays.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

inline constexpr u32 kTheater = 0x1B34A90, kTheaterFilms = kTheater + 0x10, kTheaterMusic = kTheater + 0xC0, kTheaterReplays = kTheater + 0x210;

void theater_frame(std::span<u8> ram, StepCall call);                               // 0x213518
void theater_draw(std::span<u8> ram, StepCall call, u32 layouts, u32 sp);           // 0x213930
u32 theater_leave(std::span<u8> ram, StepCall call);                                // 0x1DDEA8: L2 + R2 + start, by a pad in use

// The lists that scroll (0x2C bytes).
void scroll_begin(std::span<u8> ram, u32 list, u32 count, u32 x, u32 y, u32 window);        // 0x212E68
void scroll_size(std::span<u8> ram, u32 list, u32 count, u32 window);                       // 0x212E48
void scroll_top(std::span<u8> ram, u32 list);                                               // 0x212E38
void scroll_move(std::span<u8> ram, StepCall call, u32 list, u32 pressed, u32 repeats);     // 0x213CA0
void scroll_menu(std::span<u8> ram, StepCall call, u32 list);                               // 0x212ED0

void theater_menu(std::span<u8> ram, StepCall call, u32 t);                         // 0x213468
u32 theater_menu_pick(std::span<u8> ram, StepCall call, u32 t);                     // 0x213058
u32 theater_menu_bits(std::span<u8> ram, u32 bits, u32 port, u32 keep);             // 0x213008
void theater_enter(std::span<u8> ram, StepCall call, u32 t);                        // 0x213150
void theater_exit(std::span<u8> ram, StepCall call, u32 t);                         // 0x2134B0
void theater_menu_draw(std::span<u8> ram, StepCall call, u32 t);                    // 0x213200
void theater_fader_begin(std::span<u8> ram, u32 at);                                // 0x212CE8
void theater_fader_step(std::span<u8> ram, u32 at);                                 // 0x212D40
void theater_title(std::span<u8> ram, StepCall call, u32 at, u32 mode);             // 0x212DC0

void films_open(std::span<u8> ram, StepCall call, u32 m);                           // 0x210228
void films_mask(std::span<u8> ram, u32 m);                                          // 0x210120
void films_begin(std::span<u8> ram, StepCall call, u32 m);                          // 0x210298
void films_show(std::span<u8> ram, u32 m, u32 on);                                  // 0x210198
void films_frame(std::span<u8> ram, StepCall call, u32 m);                          // 0x210460
void films_move(std::span<u8> ram, StepCall call, u32 m);                           // 0x210340
void films_step(std::span<u8> ram, StepCall call, u32 m);                           // 0x210000
void films_draw(std::span<u8> ram, StepCall call, u32 m);                           // 0x20FB50

void music_show(std::span<u8> ram, u32 u, u32 on);                                  // 0x210700
void music_begin(std::span<u8> ram, StepCall call, u32 u);                          // 0x210DE8
u32 music_bits(u32 bits);                                                           // 0x210E60
void music_frame(std::span<u8> ram, StepCall call, u32 u);                          // 0x210EA8
u32 music_keys(std::span<u8> ram, StepCall call, u32 u, u32 bits);                  // 0x210CB0
void music_stop(std::span<u8> ram, StepCall call, u32 u);                           // 0x210C20
void music_end(std::span<u8> ram, StepCall call, u32 u);                            // 0x210F18
void music_reel(std::span<u8> ram, StepCall call, u32 turn, u32 o, u32 matrix, u32 from, u32 sp); // 0x210838
void music_draw(std::span<u8> ram, StepCall call, u32 u, u32 sp);                   // 0x2108C0
void theater_mark(std::span<u8> ram, StepCall call, u32 y, u32 exit, u32 on, u32 lit, u32 moved); // 0x210740

s32 replays_newer(std::span<u8> ram, u32 a, u32 b);                                 // 0x210F60
s32 replays_order(std::span<u8> ram, StepCall call, u32 kind, u32 a, u32 b);        // 0x210FD8, 0x211030, 0x211060, 0x2110B8 (kinds 1 to 4)
void replays_size(std::span<u8> ram, StepCall call, u32 p, u32 count);              // 0x211FC8
void replays_show(std::span<u8> ram, u32 p, u32 on);                                // 0x211220
void replays_search(std::span<u8> ram, StepCall call, u32 p);                       // 0x212048
void replays_found(std::span<u8> ram, StepCall call, u32 p);                        // 0x2120C8
void replays_frame(std::span<u8> ram, StepCall call, u32 p);                        // 0x212410
u32 replays_repeat(std::span<u8> ram, u32 held, u32 pressed, u32 port);             // 0x212328
u32 replays_bits(std::span<u8> ram, u32 bits, u32 port, u32 keep);                  // 0x2122C8
u32 replays_keys(std::span<u8> ram, StepCall call, u32 p, u32 bits);                // 0x211DC0
void replays_load(std::span<u8> ram, StepCall call, u32 p);                         // 0x2119C0
void replays_deleted(std::span<u8> ram, StepCall call, u32 p);                      // 0x211AF0
void replays_end(std::span<u8> ram, StepCall call, u32 p);                          // 0x212510
void replays_draw(std::span<u8> ram, StepCall call, u32 p, u32 layouts);            // 0x2115F0
void replays_rows(std::span<u8> ram, StepCall call, u32 p, u32 layouts, u32 sp);    // 0x211268

} // namespace t4r::fight
