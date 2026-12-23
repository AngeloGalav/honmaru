# The replay's slow motion, and the stage's debris

What the frame does with the film (`0x2DFBB8`: +0 the film, +4 its present state; `0x2DFC44` and `0x2DFC84` are the replaying ones) once the
round is over. The film itself and its recorder: [replay_director.md](replay_director.md), [camera_record.md](camera_record.md).

**Verified** on images of the original by `mode4_frames` (replay_match1, 200 frames at full speed, where only the whole-frame path runs) and by
`replay_motion` (200 random moments between two frames: blends, held moves, bones turned over), `cloth_normals` (4 captures with a cloth) and
`stage_debris` (all 30 kinds on each capture's stage, three on top of each other; pieces come out in 6 of the captures). Meanings are **inferred**.

## 1. The frame, `0x198130(force)`

The film is a ring of word +0 slots of 0x50 bytes at word +8 (+4 how many are filled, +0xC the present slot, +0x14 the last); each slot
lists records by kind. Kind 2 is the two fighters' poses (at +8, 0xB0 each: 22 quaternions of half floats), kind 3 their roots (0x14 each: a
quaternion, three floats). The present moment is copied to `0x2DFEE8`, `0x2E0050` and `0x2DFE78` (the hands, for `0x269878`).

- `t` = float +0x18 of the state, how far to the next slot. The pose is taken whole when `t` is not above `f32[0x354B80]` or the film is at its
  last slot (`0x269F80`); else the next slot is read (`0x267770`) and blended (`0x26A1F8`). The roots do the same with `f32[0x354B84]` (`0x26A598`).
- A fighter in move 0x3875 is held on every other frame of the film: word `0x356068` against the slot's parity says whether the blend runs from now to the slot
  after next, at `t / 2`, or from the one before to the next, at `t / 2 + 1/2`. In the film's last two slots it is taken whole. The word turns over each frame that
  `0x197A48` allows.
- Then each fighter's rig (`0x1839E0`: lights, extra bones, hands, costume, world matrices, limbs), skin and cloth. `force` = 0 leaves out the fighters
  that `0x215E60(0x40, i)` hides.

**Bones** (`0x26A1F8`): bone 0 is the first frame's; the others a spherical blend. Bones 5 and 9 can turn over between two frames (row 1 of the two matrices
points apart, dot below 0): then their child (6, 10) is blended in the parent's space and taken back with the inverse of the blended parent.
**Root** (`0x26A598`): the same test on row 0 of pose times root; turned over, the body stays at the first and bones 1 and 13 take the difference. The place is a plain
mix.

**World matrices** (`0x1897D0`): 21 bones (not 17) by their parents, then seven floor heights at `0x1CE6DA0 + 0x54·i`. The fourth writes over
the second's height (+0x10) and leaves its own (+0x28) alone: an original mistake, kept.

## 2. The cloth, `0x26AC20`

Only when word `0x2E0750` is negative. `0x26AB18` puts the filmed points (`0x1D840C0 + 0x57E40·i`, 300 frames of 0x4B0 bytes, 12 a point) in the loose nodes
(0x60 each: place, normal +0x10, speed +0x20, last place +0x30). `0x193AB8` moves the fixed nodes with their bone, sums each strip's triangle normals on
the nodes, makes them unit, gives the fixed nodes their own normals and copies the nodes that other parts follow.

## 3. What happens again, `0x2692E8`

Each frame of the film also lists its sounds (0x14 each: id, two words, two floats → `0x224758`), its sparks (0x28 each: 0 → `0x23C178`, 1 → `0x23BFF8`, 2 →
`0x23F100`) and one message (`0x20D420`).

## 4. Debris, `0x23F100(kind, {x, y, z, ·, direction (3 s16)})`

Kinds 0 to 29 have a record of 0x40 bytes at `0x321240 + 0x780·stage`: word 0 the node list, s16 +8 the model (searched in the table at `0x357990`, `0x357994`
entries of 0x140 sorted by +0x134), s8 +0xB bit 4 a node flag, s16 +0xC.. place spread, +0x1A how long, +0x1C how many of each piece, bytes +0x20.. colour, spin,
speed, bounce, weight, u8 +0x31 the sound (not in a replay, where the film has it). `0x23EA40` turns the model to the direction and gives a node
(`0x233620`) and a copy of the piece (0xC0 bytes, from the free list `0x1CDE5A0`: +4 how many, +0xC used, then the pointers at +0x10) to every
piece, `count` times. `0x2336E8` first asks the old nodes to end when too few are free. `0x23E9B8` gives a piece back.

**Each frame of a piece** (verified, `stage_debris`, `force_draw`). The node: +0x18 flags (0x10000 = over), +0x1C 0 on its first frame, +0x20 place, +0x30 size,
+0x40 angles, +0x50 offset, +0x60 speed, +0x70 turn a frame, +0x78 spread, +0x7C and +0x96 how long, +0x80 / +0x84 light and its step,
+0x88 / +0x8C size and its step, +0x90 weight, +0x94 frames so far, +0x9A bounces left, +0x9C the floor, +0xA0 what a bounce leaves, +0xA4 the piece.

- `0x239520`, a piece that flies. First frame: the offset is scattered (flags bit 31: around a ball of 10; else each axis by ±5), sized, turned (z, y, x) and put at
  its place; the speed is drawn in a cone and turned with it; a random extra goes to its length. Then, while the film's slot moves: angles (back by a whole turn past
  half a turn), place, bounce, weight, light (0 to 2), size.
- `0x23A118`, one that stays: only light and size.
- Both write the piece's matrix, +0x50 its middle in the world, +0x74 its light, and put it in front of the list `0x1CDF63C` (`0x23E9E8`), linked by +0x8C.

Port: `core/fight/replay.{h,cpp}`.

## 5. The film's modes

The film `0x2DFBB8` ({tape, mode}) is in one of five modes: stop `0x2DFBC0`, pause `0x2DFBEC`, record `0x2DFC18`, play `0x2DFC44`, restore `0x2DFC84`. **Verified** by
`film_modes` (every routine of the five tables, 0 mismatches over 26 captures). Port: `core/fight/film_modes.{h,cpp}`. A mode: +0 tape, +4 slot, +0xC frame, +0x10 the last
one, +0x14 the moment (float), +0x18 its fraction, +0x1C speed, +0x20 the frame changed, +0x24 at an end, +0x28 table. The tape: +0 slots, +4 frames held, +8 slots of
0x50 bytes, +0xC, +0x10, +0x14 the present, first and last slot. A slot is 0 empty, 1 filled, 2 being filled, 3 the first of a take.

- Table, 8 bytes an entry: 1 start, 2 take up again, 3 the frame begins, 4 the frame ends, 5 give the slot up, 6 cut, 7 may it become mode n (7 yes, 5 and 3 partly, 0 no),
  8 the next frame.
- Record: each pass fills the next slot, the oldest is written over; cutting (`0x267848`) looks forward from the present for the slot marked 3.
- Play: `moment += speed`; past the end from the start again, before the start from the end (only with `0x3575A0`). In the last 120 frames plus 30 a unit of speed it
  takes the speed `0x355F24`. At an end it stops, unless `0x357598` and `0x3575A0` are both set.
- Restore: shows the last slot for a pass, then goes on recording (both words set) or stops.
