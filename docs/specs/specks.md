# The fog of map 6 and the mist of map 11

The low fog that covers the laboratory's floor (map 6), and the much fainter mist of map 11: a few hundred large soft puffs that drift through a box and fade in and out
(looked at in the running game, with and without them). Built once by
`0x23F980` (`core/fight/fight_load.cpp`, `stage_specks_build`), drawn each frame with the packet's own VU program (entry `0x4D5`, `core/gs/geometry.cpp`).
**Verified**: test `specks_build` (RAM and calls), 0 mismatches.

## 1. The shape

Two records of `0x70` bytes, one per kind, at `0x2D31E8` (map 6) or `0x2D32C8` (map 11). Signed words
(the layout is verified; what the names of words 5 to 9 and 0x16 to 0x1B say is inferred from the VU program):

| Word | What |
| --- | --- |
| 0 | groups of eight puffs |
| 1 | the period in frames, a power of two |
| 2-4 | colour |
| 5, 6, 7 | the alpha's height, the frames it lasts, the frames it fades |
| 8, 9 | two values copied to each puff |
| 10-12, 13-15 | the speed, and how far from it it may be, x y z |
| 0x10-0x15 | the box: x from, to; y; z |
| 0x16-0x18 | three factors for the VU |
| 0x19 | the steps of the movement |
| 0x1A, 0x1B | a factor and a divisor of word 5 |

## 2. The packet

One DMA block: the first kind's header with the GS registers (TEX0 of picture `0x357A9C`, page `0x357AA0`), UNPACKs of words, `BASE` and
`OFFSET` (`0x03000040`, `0x02000220`), then the groups; the second kind's shorter header (UNPACKs to VU addresses 4, 8 and 0x10) and its groups. A group is an UNPACK of signed halves
(32 quadwords, relative to the buffer) and a call: `0x140004D5` for the first of a kind, `0x17000000` (go on) for the others. The end is filled with zeros to 16 bytes.
The box's half sides are the sides times `0x355938` (first kind) or `0x355940`; the steps' factor is `0x355934` or `0x35593C` over word 0x19.

A puff is 16 halves: the frames at rest (period - word 6 - word 7), word 7, its start (random within the period), word 6; the place (x and z about the middle, y between
its ends); the speed; word 5 × 16 / word 6; words 8 and 9; 0; 800. The random numbers are drawn in this order: x, y, z, the speed's three, the start.

Places kept for the frame's update: `0x357A80` the block, `A84` its registers, `A88` and `A8C` the alphas' rows, `A90` and `A94` the times', `A98` the matrix, `A7C` the size in
quadwords, `A78` the frame = 0; `0x35733C` = 1.
