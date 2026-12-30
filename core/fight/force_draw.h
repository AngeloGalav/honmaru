#pragma once

// Tekken Force's drawing (J8.7): the panel with the bars, what stands over the enemies and the items, the end of a
// stage and the names after the last one. Facts in docs/specs/tekken_force.md §6.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// fn @ 0x260A20(): each frame in the stage: the beaten enemies leave, the labels, the items, the notes, the ends.
void force_draw(std::span<u8> ram, StepCall call, u32 sp);
// The port's: a beaten enemy leaves so many frames after it is beaten, wherever it lies; 0, on the console and in every test: only by the original's rule.
inline u32 beaten_most = 0;
u32 force_label(std::span<u8> ram, StepCall call, u32 at, u32 text, u32 font, s32 alpha, u32 side, const u32* shift, u32 sp); // 0x261250
u32 force_near(std::span<u8> ram, StepCall call, u32 at, u32 sp);                                                           // 0x260968
void force_name(std::span<u8> ram, StepCall call, u32 at, u32 name, s32 count, u32 alpha, u32 sp);                          // 0x261D60
void force_item_draw(std::span<u8> ram, StepCall call, u32 item, u32 sp);                                                   // 0x25D3D8
u32 force_on_screen(std::span<u8> ram, StepCall call, u32 x, u32 y, u32 at, u32 sp);                                        // 0x2611A0
void force_notes_draw(std::span<u8> ram, StepCall call, u32 sp);                                                            // 0x25C810
void force_shadow(std::span<u8> ram, StepCall call, u32 f, u32 sp);                                                         // 0x261460

// fn @ 0x262640(): the panel over the picture: score, time, the bars and the number of hits.
void force_panel_draw(std::span<u8> ram, StepCall call, u32 sp);
void force_panel_shift(std::span<u8> ram, StepCall call, u32 x, u32 y, u32 sp);                                              // 0x262518
void force_bar(std::span<u8> ram, StepCall call, u32 value, u32 whole, u32 least, u32 alpha, u32 part, u32 bar, u32 sp);     // 0x261BF0
void force_bar_edge(std::span<u8> ram, u32 x, u32 s, u32 corner, u32 from);                                                  // 0x261B88
void force_bars_over(std::span<u8> ram, StepCall call);                                                                      // 0x260F88
void force_bar_over(std::span<u8> ram, StepCall call, u32 alpha, u32 at, u32 f, u32 sp);                                     // 0x261E88
void force_bar_lost(std::span<u8> ram, u32 who, u32 before);                                                                 // 0x2620B0

// fn @ 0x263DE8(): the last enemy of a stage is down: what there is to count, and the names kept for the end.
void force_clear_begin(std::span<u8> ram, StepCall call);
void force_names_keep(std::span<u8> ram, StepCall call);                                    // 0x263098
void force_boss_keep(std::span<u8> ram, StepCall call, u32 name, u32 title, u32 kind);      // 0x262F50
u32 force_last_enemy(ByteSpan ram);                                                         // 0x25C0B0
// fn @ 0x263EE8(): a stage cleared: the bonuses counted, after the last one the four scores and the code.
void force_clear(std::span<u8> ram, StepCall call, u32 sp);
void force_code(std::span<u8> ram, StepCall call, u32 to, u32 who, u32 score); // 0x20C018
u32 force_rank(ByteSpan ram, u32 score);                                        // 0x1EA728
void force_all_away(std::span<u8> ram, StepCall call);                          // 0x25CED8
// fn @ 0x263490(): the names of all the enemies beaten, after the last stage.
void force_names(std::span<u8> ram, StepCall call);
void force_names_begin(std::span<u8> ram, StepCall call); // 0x263338
void force_names_cast(std::span<u8> ram, StepCall call);  // 0x25FE80: who stands in the picture behind them
s32 force_names_x(std::span<u8> ram, StepCall call, u32 kind, u32 text, u32 font); // 0x263408
void force_names_words(std::span<u8> ram, StepCall call);                          // 0x263378
void force_dark(std::span<u8> ram, StepCall call);                                 // 0x2516C0
void force_dark_draw(std::span<u8> ram, StepCall call, u32 alpha, u32 sp);         // 0x2515D8
void force_dark_hold(std::span<u8> ram, u32 alpha, u32 r, u32 g, u32 b);           // 0x251848
void force_dark_out(std::span<u8> ram, s32 frames, u32 r, u32 g, u32 b);           // 0x251780

} // namespace t4r::fight
