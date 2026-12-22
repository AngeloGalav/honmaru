# The end of the game: main mode 9 (J8.5)

Read from the program 2026-12-22. **Verified** by the differential test `ending_frames` (each state of the mode in six game
modes, then the staff's names frame by frame). `g` is `0x2A8BF8`.

## The mode `0x1EB908` (stack frame 0xD0)

Words: `0x3578BC` frames shown, `0x3578C0` frames left, `0x3578C4` the voice was sent off.

| State | What it does |
| --- | --- |
| 0 | Clears the fight, `0x205898` (the mode's files), the names' setup `0x265140`; arcade (`g` = 0): loads the picture `0x1FE228`, state 1; others: 60 frames left, state 3 |
| 1 | File 0x59 read (`0x1FE260`): pictures ready `0x1FE280`, 420 frames left, state 2 |
| 2 | The champion's screen, below. At 60 left the fade out `0x250C78(0x3E)`; at 0, state 4 |
| 3 | Only counts down |
| 4 | Story (`g` = 2): starts the names (`0x265190`), state 5; others: state 7. Runs state 5's step in the same frame |
| 5 | A names' frame `0x2653F8`; START of either pad (`0x1DE518`) or the names' step 9: state 7 |
| 6 | Waits for the scene, then state 7 |
| 7 | Drops the files 0x1D, 0x2A, 0x1E, 0x2B and the picture; `0x1DE768`, `0x1FDAC8` (records or title) |

The voice stops (`0x223C28(0x1A)`) once, when 60 frames or fewer are left.

### The champion's screen

Each line starts at its frame `n` and is printed twice: a white copy whose alpha is `255 - 4 (frame - n)`, at least 1, then the
line in its colour. Lines are centred on 0x140 with a fixed letter width.

| Line | n | y | Letter width | Font | White / colour | Alpha |
| --- | --- | --- | --- | --- | --- | --- |
| YOU ARE | 19 (counted before the frame's increment) | 0x40 | 0x34 | 3 | 0x18 / 0x12 | 0xFF |
| THE | 40 | 0x86 | 0x34 | 3 | 0x18 / 0x12 | 0xFF |
| CHAMPION! | 60 | 0xCC | 0x34 | 3 | 0x18 / 0x12 | 0xFF |
| the time, `g+0x40` · 100 / 60 as min, s, 1/100 | 80 | 0x154 | 0x34 | 3 | 0x10 / 0x10 | 0xC0 |
| RESULT | 80 | 0x122 | 0x1B | 2 | 5 / 5 | 0x7F |

The time's hundredths are the printer's ninth argument, passed on the caller's stack. `0x1FDB90(character)` tells whether the
time is a new record; the mode ignores its answer.

### The picture list

u32 `0x356978` entries (at most 8) of 0x28 bytes in file 0x94; pictures in file 0x93, uploaded from 0x92. An entry: picture (0..2),
how, x, y, z, width, height, scale (float). Same layout as the title's list (menus.md §9.16). Drawn by `0x1FE308` from `0x250988`.

## The staff's names

State block `0x1D83E48`: +0 step, +4 frames left, +8 frames, +0xC the next name (from `0x32BF50`).

| Step | Lasts | What it does |
| --- | --- | --- |
| 1 | 1 | Fade in `0x250CD8(0x3D)` |
| 2, 3, 4 | 60, 180, 60 | The opening card `0x2651C0`: two centred lines at y 0xC0 and 0xD0 in font 8; fade out at the end of 3 |
| 5 | 55 | Nothing |
| 6 | until the last name | One more line when there is room (`0x2652D8`) |
| 7 | 541 | The last line stays |
| 8 | 60 | Fading out |
| 9 | | Over |

Button 0x800 of the player's pad (`0x356028`, or `0x35602C` for the second side) skips from steps 6 and 7 to 8.

An entry is 8 bytes: text, then a word. Its low nibble (signed) is the place, 5 for the last entry; the next nibble (signed) indexes
the gaps at `0x32ADD8`; byte 5 is the font. Places (`0x265250`): 0 → 0x48, 1 → 0x20, 2 → 0x140, 3 → right-aligned on 0x136,
4 → centred, others 0. An entry with place 1 brings the following entry on the same line.

Lines on screen: `0x2DE0B0`, 64 nodes of 0x18 bytes (+0 previous, +4 next, +8 x, +0xC y, +0x10 colour, +0x12 font, +0x14 text) in a
used list (+0x600) and a free list (+0x604); +0x608 speed (1.5), +0x60C the gap left before the next line, +0x610 the last line is in.
A line enters at y 0x1D8 and is dropped under y −24. After the last one, lines move only while the gap runs. Font 8's lines fade at
both ends: alpha 4 · y below y 224, else 4 · (0x1B0 − y), clamped to 0..0x80; under 0x80 they are printed two more times,
2 pixels to each side.
