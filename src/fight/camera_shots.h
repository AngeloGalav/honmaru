#pragma once

// The camera's special shots (J8.5): the three records that take the fight camera away from the
// director for a throw, a wall hit, a fall, the close-ups and the end of a round. Facts in
// docs/specs/camera_shots.md. `sp` is the port's frame, for the vectors handed to other routines.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// fn @ 0x2187B0(rec, A, B): one frame of a record, by its type (0 = free, 2..12).
void shot_tick(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b);
void shot_recorded(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp);  // 0x218A58, type 2
void shot_side(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp);      // 0x219858, type 3
void shot_approach(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp);  // 0x21A190, type 4
void shot_wall(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b);              // 0x21AA88, type 5
void shot_stage_side(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp); // 0x21AE20, type 6
void shot_curve(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp);     // 0x21F858, type 7
void shot_motion(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp);    // 0x21B4B8, types 8 and 9
void shot_fixed(std::span<u8> ram, StepCall call, u32 rec);                           // 0x21C6F8, type 10
void shot_shaking(std::span<u8> ram, StepCall call, u32 rec, u32 sp);                 // 0x21C7A8, type 11
void shot_orbit(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp);     // 0x21C8F0, type 12

// fn @ 0x21F050(tbl, A, B): picks a shot from what the two fighters do.
void shot_choose(std::span<u8> ram, StepCall call, u32 tbl, u32 a, u32 b);
// fn @ 0x21ED88(tbl, A, B): the shot of A's act, by chance among those the act and stage allow.
u32 shot_of_act(std::span<u8> ram, StepCall call, u32 tbl, u32 a, u32 b, u32 sp);
// fn @ 0x21E890(tbl, type, A, B, p, q): starts a shot in the last record; the older ones move up.
void shot_start(std::span<u8> ram, StepCall call, u32 tbl, u32 type, u32 a, u32 b, u32 p, u32 q);
void shot_recorded_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 p, u32 q); // 0x218978
void shot_side_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 p, u32 q);     // 0x2191D8
void shot_side_place(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp);           // 0x219270
void shot_approach_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 p);        // 0x219E48
void shot_wall_start(std::span<u8> ram, StepCall call, u32 rec, u32 act);                        // 0x21A9F8
void shot_stage_side_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b);             // 0x21AD90
void shot_curve_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 why);         // 0x21F548
void shot_motion_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 p, u32 q);   // 0x21B328
void shot_replayed_start(std::span<u8> ram, StepCall call, u32 rec, u32 p, u32 bank);            // 0x21BD00
void shot_fixed_start(std::span<u8> ram, StepCall call, u32 rec);                                // 0x21C6C8
void shot_orbit_start(std::span<u8> ram, StepCall call, u32 rec, u32 f);                         // 0x21C898

// fn @ 0x218888(rec, eye, at, roll, f12 = fov, f13 = weight): the shot mixed into the camera.
void shot_show(std::span<u8> ram, StepCall call, u32 rec, u32 eye, u32 at, u32 roll, u32 fov, u32 weight, u32 sp);
// fn @ 0x21DE60(tbl, eye, at): both ends kept between the floor and the ceiling.
void shot_heights_clamp(std::span<u8> ram, StepCall call, u32 tbl, u32 eye, u32 at);
// fn @ 0x21DF70(tbl, eye, f12 = top): the eye below `top` as well.
void shot_height_clamp_top(std::span<u8> ram, StepCall call, u32 tbl, u32 eye, u32 top);
// fn @ 0x21E5C0(tbl, A, B): the 16-bit turn from A's place to B's.
u32 shot_line_turn(std::span<u8> ram, StepCall call, u32 tbl, u32 a, u32 b, u32 sp);
// fn @ 0x218448(stage): the stage's 8 bytes of shot flags.
inline u32 shot_stage_flags(u32 stage) { return 0x318470 + 8 * stage; }

} // namespace t4r::fight
