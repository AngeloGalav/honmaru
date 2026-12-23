# The practice mode (mode kind 7)

Facts for the port `core/fight/practice_menu.{h,cpp}`. The block of settings is `0x2AEF78` (`0x1AC2C8`).

## 1. The page of settings, `0x1BE5D0(opened)`

Status: **verified** (`practice_menu`: every page, line and button at random).

`opened` is 1 on the page's first frame: answer and questions closed, line kept. Nothing else until the page's file (slot 0x6B) is in.
The player's pad: `0x356028` pressed, `0x356030` with repeats. Block +0x280 the page, +0x288 the line, +0x28C the answer (1 yes).

| Line | Page 0, recorded moves | Page 1, the dummy's stance | Page 2, the computer |
| --- | --- | --- | --- |
| 0 | the page, left and right | same | same |
| 1 | on with the fight (`0x1A8FF0(2)`) | same | same |
| 2 | the player's list of moves | same | the opponent's |
| 3 | +0x2D0 which move, 0 to 10 | +0x2D8, 0 to 4 (`0x1AC228`) | +0x2C8, 0 to 2 |
| 4 | +0x29C | +0x294, 0 to 2 | +0x29C |
| 5 | +0x2A0 (`0x19BE08(0, 1)`, +0x2B0 = 0) | +0x298 | +0x294 |
| 6 | +0x294 | question 1 | +0x298 |
| 7 | +0x298 | question 2 | question 1 |
| 8, 9 | questions 1, 2 | – | question 2 |

Which text each option shows is **not known yet**. Question 1 calls `0x1DD7F8(7, 1 << side)` (inferred: main mode 7, the quick select), question 2 leaves (`0x1DDE98`); a
button opens one (`0x356160`, `0x356164`), left is yes, right is no, a button answers. +0x294 other than 1 calls `0x1AA9F0` every frame on its line.
Changing the page keeps page 0's move in +0x2D4 and its recordings in set 9 (`0x19B710(10)`), and brings them back; page 1 sets +0x2D0 = 11, page 2 +0x2D0 = 13 and
+0x2B4 = 1. Opened on the last line, it starts from the first.

## 2. Recorded moves

Status: **verified** (`practice_moves`, `practice_chain`).

- Ten sets: the buttons at `[0x3577BC]`, 0xB9A0 a set, 0x5CD0 a side; records at `[0x3577C0]`, 0x70 a set, +0x50 + 0x10 · side the length, +0x54 the buttons; marks at
  `[0x3577C4]`, 0x400 a set. Keeping a set copies set 9's marks, not set 0's. Sets 1 to 3 are side 0's saved moves, 4 to 6 side 1's.
- Block +0xA8 · side + 0x38 · k: the line of saved move k, +0xC seven times its name, +0x28 −1 when empty. Names of 0x18 bytes at `0x2AF150`.
- `0x2AF0C8` + 0x3C · side + 0x14 · k: a move's command; `0x1AA440` gives a command to a fighter's +0xD80 through `0x2AE5F8`, from there or from the character's list
  (`[f+0x54]` +0x13C, +0x144).
- `0x1ACFF0(by, on)`: hits in a row, `0x2AF26C`, at most 99.
- `0x1AD7E0`: once, without a saved file, asks for one (texts 0x11 and `0x26FDC0`) until Start.

## 3. Drawing the page

Status: **verified** (`practice_page`: 1,924 samples, RAM, results and GS traffic). State at `0x2E0F60`: +4 the layout, +9 drawn this frame, +0xD changed, +0xE the
line, +0xF the line before, +0x10 the help text, +0x30 opening. `0x357640` = the settings.

- `0x26D508` opens it; `0x26F500` slides it in over 17 steps (`0x35763C`) and answers 0 once in place: the title from the left (`0x26F748`, steps 0 to 8, 136 wide to
  −68), the frame (`0x26FC68`, 0 to 8), the lines one by one (`0x26F880`, 6 to 16, orders at `0x32D0E8`..`0x32D1A0`).
- `0x26EB50` sets every object by the settings: a line's two objects at `0x2E0E80`/`A8`/`C8` and `0x2E0EF0`/`F18`/`F38` by page; the title's three pictures by page
  (`0x26E318`); the values (`0x26D988`, `0x26DFD8`), green for a default and another colour otherwise; the arrow (`0x26D6E8`); the bar (`0x26D878`).
- `0x26E650`, the help text: page 0 0xA1 + line, 0xA4 + move, on/off pairs 0xAF/0xD3, 0xB0/0xD4, 0xB4/0xD5, 0xB1 + (+0x294); page 1 0xB7 + line, 0xBA + act, 0xBF + ...,
  0xC2/0xD6; page 2 0xC5 + line, 0xC8 + level, 0xCB/0xD7, 0xCC + ..., 0xCF/0xD8; open questions 0xDB, 0xDD, one more for yes. A new line starts its text over.
- `0x26F310` draws it; `0x27C460(layout, yes, question)` the two answers of a question.
- `0x26FD60(text)` a note in the help box; `0x26FDC0(k)` text 0x11 or 0x12 in two boxes, the last line beside a button.

## 4. The lines over the fight

Status: **verified** (`practice_lines`). `0x24D630(who, settings)` turns objects on, `0x24DDD0` draws the two lists (`[0x357AEC]`, `0x1CE6240`) when `0x3573F4` is set, and
turns them off again (`0x2359E8`).

- With +0x294 ≠ 0: hits +0x2E8 and damage +0x2F0 while +0x2EC > 0; with 2 also +0x318 and +0x31C (five digits); +0x308 and +0x314 when +0x308 ≥ 0; three marks by +0x300,
  +0x304, +0x630. Digit pictures at `0x1CE62A8`, `0x1CE62D0`.
- The recorder: playing, waiting, recording (blinks with frame bits 4 and 5), at `0x1CE6300` above or `0x1CE6310` below, by +0x2B0, +0x2B2, +0x2A4, +0x2A8.

## 5. Practice in each frame, `0x1AD968`

Status: **verified** (`practice_frame`, `practice_hits`, `dummy_buttons`, `practice_card`, `practice_leaves`; port `core/fight/practice_frame.{h,cpp}`). `0x1AC5B0` resets
it all. In this order:

1. `0x1AD7E0`'s notice; if it is open, only `0x18CAF8(1)`.
2. Paused with the list's request (`0x1A90B0`, +0x650), not for character 0x12: `0x24BA98`, then `0x19D068` until the saved moves are in; three frames after +0x64C the
   list opens (`0x1A9050(1)`, `0x2A8BFC` = 1).
3. While the fight runs: what the hits did `0x1AC928(player, dummy)`, the chain `0x1ACFF0(dummy, player)`, the lines `0x24D630`.
4. A fighter that isn't in a string of hits (+0x2F4 the player, +0x2DC the dummy, `0x1AD8F0`), or whose life went below 1, gets all its life back.
5. +0x62C counts down from 10 when one of the dummy's six timers at +0x280 is on in a move with flag 0x20; +0x630 counts down.
6. With +0x2A0 on, the recorder: +0x2B0 is 0 still, 1 recording, 2 playing; Select (0x100) stops; Select with a button records (0x20), plays once (0x40) or plays over and
   over (0x80, +0x2A8); each needs both held and one new. A take counts once those buttons are up (+0x2AC, `0x1AC3A8`). +0x2B2 counts down first and beeps at 0xBF, 0xA1, 0x83. `0x19BE08(what, who)` says who presses the buttons.
7. With +0x2B4 on, the marked moves of the list (`0x2AF2A0`, `0x1AD368`), one after the other: `0x1AA440` gives a move with one of its +0x2A buttons at random (the first for
   types 2 and 4 at +0x34). A move ends when it hits (+0x258), when the dummy leaves its stance (+0xC8 bit 4 with a move other than 0x8004 to 0x800E), or after 60 frames
   (+0x2CC) back in 0x8001; then 60 frames, 120 or none (+0x2C8) before the next (+0x2C0). Select turns it on and off.
8. `0x1ABBD8`: the move picked in the list. Black (`0x1AA008`) → both fighters placed, `0x1AA440`, `0x198DD0(0xF)`; for a slot to record, distance 1800, `0x198DD0(0x21)`.
   While it is shown, its commands `0x24A750`. A recording ends with Select or after 0x708 frames, is saved by `0x19C580`, and its row is marked when the card answers.

**The hits, `0x1AC928`.** +0x308 the damage, +0x30C before scaling, +0x314 the percentage (+0x310 · 100, or damage · 100 / unscaled when +0x310 is 0), +0x318 + 4 · side the
sum, 0 to 99,999. The string of hits +0x2DC (≤ 99) and its damage +0x2E0 (≤ 999) are copied to +0x2E8 and +0x2F0 with +0x2EC = 180 frames once there are two, or an
advantage without flag 0x2000000. A string ends (+0x320 = 0) when the dummy is in 0x8001, 0x8002, 0x8004 or 0x8009 (0x8007 or 0x800A for moves with flag 0x100000).
A counter (+0x25A) lights +0x300 for 120 frames, a wall (+0x32E) +0x304, with the unscaled damage taken as two thirds.

**The dummy's buttons, `0x19E7C8(fighter, kind, held, pressed)`.** +0x196 asks for back (1), up (2), down-back (3) or nothing at all (4). The distance is +0x20C.

| Kind | It |
| --- | --- |
| 2, 3 | guards standing, guards low |
| 4 | stands |
| 5, 6, 7 | guards when a blow is about to land (+0x94 against the move's +0x30, +0x31; two frames sooner for 0x250B, 0x2565, 0x61CC): the high ones, all of them, low for the high ones |
| 8, 9 | as 4 and 6, and turns round when its back is turned (+0x82 ≥ 0x2AAA) |
| 10 to 12, 14 to 16 | as 2, 3, 4, 5, 6, 7 and comes nearer from 2000 units; 13 from 4000 |
| 17 | comes to 1800 units and throws, left or right at random |
| 18 to 21 | when lying: rolls with 0x80 or 0x40, holds on or back |
| 22 to 26 | presses 1+2-like pairs at the move's frame (`0x1AA2E8`) |
| 27 | the computer: a button at random, one frame in four when hit back is allowed, one in 32 near, walks on one in 16 when far (`0x354BB4`, `B8`, `BC`) |

**Saved moves.** `0x1AAB780`: three of 0x1C50 bytes: the name (24 bytes, the day and the hour or "no title"), six halfwords of positions and frames at +0x18, the number of
frames +0x26, the buttons from +0x2C. Read (`0x232018`, card work 0x49) and written (`0x231FA8`, 0x4F) under the character's name.

**The file of the lines, `0x24D1E8`.** Objects 0xF0 + 10k to 0xF2 + 10k are the five threes shown larger (`0x329E50`); 0x122.. and 0x12C.. the digits; 1000 the frame; 0xD2,
0xDC to 0xE1, 0xE6 to 0xEA and 0x136 the recorder's marks.

## 6. Training, `0x1D3F90`

Status: **verified** (`training_frame`, `training_leaves`, `training_name`, `training_draw`, `command_window`, on a RAM dump of the port's own training with the C
library's print state from an original capture; ports `core/fight/training.{h,cpp}`, `move_list.cpp`). Not compared with the console.

- `0x2B61E0`: the course, +4 the step, +8 the final frames, +0xC the clock (it starts at 150, stops at 359,993), +0x14 a restart, +0x18 the code. A character's file has
  its courses at +0x16C (4 bytes each: the first step, …), +0x170 how many; the steps are move numbers in +0x13C, 0 at the end.
- A step is done when the fighter's +0x2D4 is its move; the word is cleared at the end of the move's active frames. Both fighters always have full life.
- After the last: minutes, seconds, hundredths (`0x1E9C30`), the code (`0x20C198`: 48 bits, two marks of 3, the character, the time in fives and five random bits; `0x20BCD0`
  as letters), and the table `0x24E618`.
- The table: four times a character at `0x36E998`, 12 bytes each (three letters, the frames at +8). `0x1EA4C0` puts a new one in its place. `0x24EC90` is its frame: 12 frames
  sliding in, then the name (`0x1FBE98`: left and right the letter, a button takes it, `<` goes back, `>` or the end of 60 seconds closes). `0x24EF20` draws it; the time and the
  code take turns with a button (`0x248B48`).
- `0x24A750(fighter, moves, count, lit)`: the window of commands at `0x1CE5DC0`, laid out like the list of moves. With `lit`, the buttons done (+0x276) and the one to
  press (+0x273) are in other colours: before 1, lit 0, after 3, between brackets 2 (`0x1DC638`).
- `0x24DE80`: a mark that grows, turns and fades in three phases (frames 0, 2 and 40).
- `0x221B58`, `0x221C70`: the crowd gets louder (`0x221650`) when a move of 22 frames or more hits or meets a wall, and at the round's end.
