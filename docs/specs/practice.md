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
