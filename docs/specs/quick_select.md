# The quick character select: main mode 7 (J8.5)

Read from the program 2026-12-22. **Verified** by the differential test `quick_select_frames`: each state and whole runs with random
pads, for every game mode, on any capture; the drawing (up to each object's draw call) on a state of the select itself (§5).
VS and team battle use it; the other modes go through the full select (mode 6), which shares the player's steps `0x1E61A8`.

## 1. The mode `0x1E6BA0`

| State | What it does |
| --- | --- |
| 0 | Waits for the files (`0x201BA0`) and the sound, asks for file 0x6C (`0x27DE30`), sets the players up |
| 1 | File 0x6C loaded: fade in 10, first step, the draw's reset (`0x27DEF8`), music |
| 2 | The players' steps (`0x1E67B8`) until both are ready and their files loaded |
| 3 | 45 frames |
| 4 | Leaves (`0x1E69D8`): what was chosen to the game's block; main mode 4 |

`0x1E5808`: every third frame, what "random" stands for moves on: each player's +4 among the open characters, the stage +0x10.

## 2. The records

Common, `0x36C410`: +4 ports, +8 time (0x708 at first; under 60 the choice is made by itself), +0xC wait, +0x10 shown random stage,
+0x14 list of stages (0x1A = random, last), +0x80 where in it, +0x84 which of the stage's pictures, +0x88 how many, +0x90 the grid is
turned, +0x94 the stage shows (2 chosen), +0x98 who chooses it, +0xA4 line of the debug page.

A player's, `0x36C340` + 0x68·k: +0 cell, +4 random's character, +8 character, +0xC last, +0x10 its file id (character and costume),
+0x14 asked, +0x18 loading, +0x1C loader's step, +0x20 state, +0x21 next state, +0x22 ready, +0x23 side, +0x24 bits of the characters
still free, +0x28 three words by state (`0x30F0F0`), +0x34 team size, +0x38 taken, +0x40 eight members (−1 none), +0x60 handicap
(1..150), +0x64 its bar goes the other way.

Grid `0x30F248`: 20 cells of 6 bytes: character u16 (0x15 random), neighbours up, down, left, right. Cell 8 is random.

## 3. A player's state `0x1E61A8`

| State | What it does |
| --- | --- |
| 0 | Clears; the next by the game's mode: VS 3; team 1, or 12 for the machine; 5, 6, 9 3 or 13; 7, 8 3 or 9; 0, 1, 2, 10 by `0x1E5030` |
| 1 | Team size, left and right (1..8); a button: 2 |
| 2, 3 | Cursor (`0x1E5A78`); in 2 Start ends the choice and 0x100 takes the last one back (none: 1). The choice `0x1E5DF8` |
| 4 | Handicap: 1 a press, 4 while held |
| 5, 6 | List of the open stages; 5 only for the one of `0x197AF8`, the other goes to 14 |
| 7 | The stage: left, right; up and down its pictures |
| 8 | Debug: fight number, level, rounds |
| 9, 10 | Practice: waits for the player, who then chooses the machine's (0x100 goes back) |
| 11, 12 | Waits for someone to join (`0x1DE450`); 12 copies the rival's team size |
| 13, 14, 15 | Ready |

After the choice, unless `0x2A8C06`: arcade and time attack `0x1E8950`, story `0x1E9438`, survival `0x1E98E8`, Tekken Force `0x1E9728`;
the first three also load the first rival's files (`0x1E7AF8`). Then: team 13; VS 4; 0, 2, 5, 9 5; the rest 14.

The choice's costume: by button from three rows of 4 at `0x30F120` (up to 2, 3 and 4 costumes; 0x80, 0x10, 0x40, 0x20), at random when
the time is up. It moves on while it isn't open or a rival's member wears the same.

Files `0x1E5660`: 0 asks for the character's when it changes, 1 loads (a change drops it: 2), 2 waits for the drop.

## 4. The drawing `0x27F9A8`

Block `0x27FBB0`: +0xC hidden, +0x14 the layout. Mode 13 draws its grid, player and cursor with the same routines.

- Frame, title (id 5, time attack 9) and panels; ids 100..119.
- Grid `0x27E520`: each character's face; 0x96 (closed) or 0x97 in its place; colour `0x32DB90` + 16 · (0 dark, 1 plain, 2 under a
  cursor), or a pulse of 60 frames for one just opened. Cells at `0x1E374F0`, 12 bytes.
- Players `0x27E900`: frame 0xC8/0xCA, face 0xC9/0xCB, name 0x104/0x105; a team's frames from 0xD3/0xDD, faces from 0xE7/0xF1. The
  dark colour of the first player's face stays for the second.
- Cursors `0x27EFC0`: cells are 56 × 57 apart; the square (80) turns and its corners go in and out by up to 8 pixels.
- Help `0x27F3F8` (0x12C, 0x12D; the second player's 20 further), stage `0x27F788` (from 0x190/0x1A4), handicap `0x27E0C8`,
  team size `0x27E340`.
- `0x27FC98` prints a number: digit pictures from a base; 0 is the node's own.

## 5. How to get a state for the drawing's test

No capture of the select exists. `T4R_FRONT_DUMP` writes the app's RAM: `--screen front --frames 660 --pad
200:down,212:down,250:cross,620:cross` stops inside the team battle's select. Give that file as `T4R_FIGHT_STATE`.
