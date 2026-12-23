# The camera's special shots (J8.5)

The three records of `0x2CA540` (+0xB0, +0x190, +0x270; 0xE0 bytes each) that take the camera from the director: throws, knock-downs, wall hits,
close-ups, the end of a round. Who calls them: camera_shot_record.md. Facts from Ghidra and the listing. **Verified** by
`mode4_frames` for the types seen to run in the captures (`T4R_MODE4_PROBE`, 200 frames): 4 (mid_fight), 7 (ko_match1,
round1_transition_match1) and 8 (ko_match1). Types 2, 3, 5, 6 and 9 to 12 are ported, but no run is known to reach them: **not yet tested**.
Port: `core/fight/camera_shots.{h,cpp}`.

## 1. A record

+0 type (0 = free), +4 sub-type, +8 time, +0xC end, +0x10 whom to follow, +0x14 motion bank, +0x18 fully shown, +0x1C frames of ending, +0x20 cut or hold,
+0x24 wait, +0x28 flags, +0x30 fighter, +0x34 their act, +0x38 and +0x3C which fighter is hit, +0x40 base, +0x50 turn, +0x60 eye, +0x70 target, +0x80 field of view,
+0x84 roll, +0x88 weight; the previous frame's from +0x90; +0xC0, +0xD0 and +0xD4 what the ending keeps.

`0x218888` mixes a record into the camera by its weight and counts its time. A sum of a turned offset is taken before the
base is added, except in type 2 and in the character's motions, where the terms are added one by one.

## 2. The types (`0x2187B0`)

| Type | Frame, start | The shot |
| --- | --- | --- |
| 2 | `0x218A58`, `0x218978` | a recorded camera (bank `0x205F90`) around the loser, scaled by 2.5, mirrored by flags 0x100 and 0x200; 60 frames of ending |
| 3 | `0x219858`, `0x2191D8` | from the side: waits up to 16 frames, picks a place by chance (`0x219270`), then keeps its line; 45 frames in, 50 out |
| 4 | `0x21A190`, `0x219E48` | nearer on the camera's own line; seven reasons (sub-type), each with its times (`0x318430`, `0x318450`) and its end |
| 5 | `0x21AA88`, `0x21A9F8` | a wall hit: frames 3 to `end`, at 4,000, field of view 35 |
| 6 | `0x21AE20`, `0x21AD90` | the stage's side, stages 1 and those of `0x21CFD8` |
| 7 | `0x21F858`, `0x21F548` | along a ten-point curve (`0x319F48` on), for entrances and the winner |
| 8, 9 | `0x21B4B8`, `0x21B328`, `0x21BD00` | a character's own motion; its first two frames are the scale and the origin; 8 ends, 9 repeats |
| 10, 11, 12 | `0x21C6F8`, `0x21C7A8`, `0x21C8F0` | fixed; shaking; turning around a fighter by 0x40 per frame |

Type 2 cuts instead of easing when the weight jumps between nothing and all (`0x3555F8`, `0x3555FC`, `0x355600`).

## 3. The choice

`0x21F050(tbl, A, B)`, in order: a wall act (4 to 9 with byte +0x174) → type 5; acts 10 to 13 → type 4, sub 6; nobody hit → type 4 by distance (under 350, or
450 with one down; or the camera beyond 2,000); the hit fighter's act otherwise: 0 → type 4, sub 0 or 1; above 3 or 1 → `0x21ED88`.
`0x21ED88` weighs the act's list (`0x317D80`: pointer, count; entries flags, weight, shot, shot when mirrored) and falls back on the first
when the stage forbids the pick (bit 0x10 with stage bit 0; bit 0x20 under a ceiling). Shots below 30 are type 3, the others type 2.
`0x21E890` starts a shot in the last record after moving the older two up; types 2, 3 and 5 need word +4 of the table.
`0x21F548` turns the round's moment into type 7's sub-type; three entrance shots take turns (`0x356CD8`).
