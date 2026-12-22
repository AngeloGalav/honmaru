# The results: main mode 12 (J8.5)

Read from the program 2026-12-22. **Verified** by the differential test `results_frames` on the captures `team_battle`,
`timeattack_fight` and `survival` (whole pages, their drawing up to each object's draw call) and, for the codes, on any capture.
How the pages look on a PS2 was not compared: no capture of this mode exists.

## 1. The mode `0x26C178`

Waits for file 0x6C (its layout is by mode, loader.md). `0x357604` first frame: sound `0x222EF0(0x2A)`, `0x1FBE70` (name entry's
reset), `0x1E340F8` = 0x708, `0x357608` (fill the page) = 1. Then by the game mode `0x2A8BF8`; when the page is over, `0x1FDAC8` goes
to the records (records_screen.md). `0x357BFC` = 4 · word `0x357610` (a blink's length), set once.

Files' nodes: `0x26D3B0` after the load. Team battle: 97 nodes, ids u16 at `0x32CA80`, to `0x1D83E90`. Time attack and survival: the
file to `0x1E3410C`; a node is drawn when its half +0x52 is 1. `0x1E34111` = 1 lets the page draw this frame.

## 2. Team battle (4): `0x265820`

Page `0x1D83E58`: +0 step, +4 frames, +8 the row's descent (0..0x30), +0xC the fight, +0x10 draws, +0x14/+0x18 beaten of each team,
+0x1C/+0x20 wins, +0x24/+0x28 left, +0x2C rows scrolled, +0x30 pixels to go, +0x34 the short list's move.

| Step | What it does |
| --- | --- |
| 0, 1 | Fade in, 10 frames |
| 2 | A row comes down, 28 frames |
| 3 | 20 frames in which the two come in; then the fight's result (`0x2A8C40`, u16: 1, 2, 3 a draw) is counted; the next fight or 4 |
| 4 | Up and down scroll by 0x48, a third of what is left each frame (4 rows and more); Start 5; 0x100 shows it all again |
| 5, 6 | Fade out, 10 frames; over |

`0x2656B8` prints WINNER and LOSER, or DRAW, from step 4.

## 3. Time attack (5): `0x266D38`

Page `0x1D84018`: +0 step, +4 frames, +8 rows, +0xC frames before the next one, +0x14 the total shows, +0x18 frames. Steps: 0, 1 fade in
(30); 2 waits 31 frames; 3 opens a row, a column each 8 frames (three rounds and their sum); after eight rows 4, 5: the total runs for
60 frames; 6 waits for Start; 7, 8 fade out (30); 9 over.

Fights at `0x1E33D40`, 0x68 bytes: +1 rounds, +0xC a round was lost (its first line is red), +0x14 the rival, +0x24+0x10·r time in
1/100 s. The last round's time is what is left of the whole, `(game +0x40)·100/60`, without the others (`0x26BFA0`).
`0x26AE10` shows an open column's digits times a random part for 30 frames, then the true ones. `0x26B770(fight, round, time, file,
how)` writes digits: node ids at `0x310578` (+0x48 a fight, +0x18 a round), `0x310878` (a fight), `0x310938` (all), pictures at
`0x3104D8`, `0x310500`.

## 4. Survival (6): `0x2671A8`

Page `0x1D84038`: +0 step, +4 frames, +8 kinds of beaten characters, +0xC who (bytes), +0x24 at, +0x2C pause, +0x30 sum, +0x34 times.
It counts a character's defeats, 4 frames each; pause 30; Start; fade out (10). The place of a new record: `0x26CB48`, with ST, ND, RD
or TH; the first place's mark blinks four times. Wins `0x26C8F0` (at most 999), WIN for one (`0x26C078`), time `0x3575D8` in frames.

### The code of a new record

`0x20BD18` (time), `0x20BE98` (wins) pack 48 bits, first bit highest: 0+5 noise, 5+2 kind (0 time, 1 wins), 7+5 character (`0x312550`),
0xC+1 zero, 0xD+5, 0x12+5, 0x19+5, 0x1E+5 the value's bits 15.., 10.., 5.., 0.., 0x17+2 kind, 0x23+5 noise, 0x28+5 bits 15..,
0x2D+3 the low 3 bits. `0x200B20(to, 0x30, from, 8, 8)`: byte 0 = minus the sum; each next byte = (last·3 + 5 + it) & 0xFF, starting
from that byte. `0x200CB0`: 12 letters of 5 bits from `0x310A90`. `0x248B48` shows it while `0x3090` is held and pressed (a toggle).

## 5. The drawing `0x26D430`

- Time attack `0x26C758`, survival `0x26D1F0`: black over the picture with alpha 76 (`0x24CB90`, ten strips of 64 pixels), the menu's
  frame `0x24CC60`, its panels `0x24CCD0`, then each shown node 448 lower than the file has it.
- Team battle `0x266988`: panels, frame, then with the camera 448 lower the title, both teams (`0x266620`), the scores (`0x2667B0`) and
  the fights (`0x2661A8`) inside a window of the lines 0x58..0x127. Row k is at `(now − k)·0x48` plus the page's moves; the row in
  progress brings its two in from 0xF9 pixels aside. A winner's frame (result 4) is stretched into the next row: its corners 2 and 3 go
  up by height · y/64 (72/64 when whole).
- Colours: 16-byte entries at `0x32CB50`. A character's face `0x27E000` and name `0x27E048` are pictures of the main menu's file
  (`0x32DAC8`, 8 bytes a character); name 0x10E ("random") is 0x104, 0x105 in mode 13.
