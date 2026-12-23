# The practice mode (mode kind 7)

Facts for the port `src/fight/practice_menu.{h,cpp}`. The block of settings is `0x2AEF78` (`0x1AC2C8`).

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
