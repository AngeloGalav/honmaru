# Mode 4's states (J8.5)

What the game does from the end of the character select to the end of a match: mode 4's handler and its states.
G = `0x2A8BF8`, the game block (menus.md §10, modes.md). All facts here come from Ghidra and the listing;
"verified" names the differential test that compares the port with the original on captured RAM.

## 1. The handler (`0x1DEB40`)

While the staging gate `0x1DE0E8` returns non-zero, nothing runs. Otherwise the routine of the current state
(`0x197A28`), from the table at `0x30D320` (one address per state), is called with G. A routine that returns
non-zero lets the state it asked for (`0x197A18(state)`, read back by `0x197A38`) run in the same frame.

## 2. States 0 to 3: the next fight (verified: `match_next`, `match_states`)

**State 1, `0x1DED90`.** The ladder (once), the fight to play now, then the two fighters' files.

1. `0x1A8F30`; the player's file is `0x1E5070(G+0x29)`.
2. The ladder of the game kind, called every time; the builder itself does nothing when `G+0xE` is set:
   0 and 5 `0x1E8950`, 1 `0x1E6FE0`, 2 `0x1E9438`, 4 `0x1E8F80`, 6 `0x1E98E8`, 9 `0x1E9728`, 10 `0x1E71E0`.
   Then `G+0xE` = 1, and outside a replay (`0x19AAA8` = 0) `0x1DECD8(G)`.
3. The kind's current fight: 0 and 5 `0x1E89C8`, 2 `0x1E9510`, 3 `0x1E8E18`, 4 `0x1E9090`, 6 `0x1E98F0`,
   9 `0x1E9798`; the others have none.
4. Each fighter's file (`+0x48`) and alternate flag (`+0x4A`) come from `0x1E5070(p)` and `0x1E5088(p)`. In
   Story the player's file then goes through `0x1E95A0(G)` (another costume for this fight). In a replay the files are
   the halfwords `+0x1C0` and `+0x1C2` of the block `0x19AAC8()`, and the stage its halfword `+0x1C8`.
5. State 2 is asked for; returns 1.

**State 2** sets up both characters (`0x1DF0B0`): when one player plays kinds 0, 2 or 5, at the eighth
fight (`G+0x30` = 7) against character slot 13, the player's files `0x3C` and `0x3D` become `0x3E` and `0x3F`. Then
`0x1DF020(fighter, file)`: `+0x48` the file, `+0x42` the character (`0x1E2DE8`), `+0x40` the move set
(`0x1E2E08`; for character `0x12`, who copies others, `0x1E3020(fighter, flag)`, the flag set in kind 9 for the side
other than byte `0x2A8C21`; untouched in a replay), `+0x44` the voice set (`0x1E2E40`). Fighter byte `+0x19B` is cleared.

**State 3, `0x1DF1E8`,** reads the next (code, value) byte pair of the mode's script (pointer `0x356270`,
menus.md §10.2) into `0x357880` and `0x357881`, calls `0x197DA8(0)`, `0x22A980(0)`, `0x224C38`,
`0x214610(mode)`, and asks for the state named by the code.

### 2.1 The fight of each kind

- **Arcade, Time Attack (`0x1E89C8`)**, one player only: the opponent from the ladder, the stage
  `0x1E7B78(fight)` through `0x197AA8`.
- **Story (`0x1E9510`)**: outside a replay first `0x1DE990(G, file, fight)`; then as Arcade.
- **Tekken Force (`0x1E9798`)**: as Arcade, but the stage goes through `0x197A88`.
- The ladder's opponent: slot and costume at `0x36C5A0 + 8*fight`; if that is the player's own file, the next
  open costume (`0x1E4D98(slot, costume, 1)`).
- **Story costume (`0x1E7C98`)**: the byte `0x36C5E8 + fight` is a mask of allowed costumes. If the player's is not
  in it: with four or more costumes, the paired one first (0 with 2, 1 with 3), then the next ones in turn.
- **Team Battle (`0x1E9090`)**: a side is 13 bytes at `G+0x69`: eight files, `+8` the member on stage, `+9` the
  next member, `+0xA` how many were picked, `+0xC` the size. When the next member differs from the one on
  stage it takes its place. Stage: §2.2. The CPU level (`G+0x44`, one player only) is the option's level
  (`0x197B18`) + 2 + random 0 to 3, +1 for the last but one member, +3 for the last, at most 7.
- **Survival (`0x1E98F0`)**: the rank the current wins (`G+0x50`) would have in the player's character's table
  goes to `G+0x4C` (`0x36D7D0 + 0xF0*slot`, 20 entries of 12 bytes, wins first; 0 = none), then the opponent, then
  the stage (§2.2).
- **Attract (`0x1E6FE0`)**: two characters and a stage drawn from lists of what is left to show (`0x36C520`,
  21 slots without 19 and 20; `0x36C4B8`, 26 stages), refilled when empty.

### 2.2 Random picks that avoid repeats

A history is a ring place, the last four picks, then a use count per id. Candidates are the ids not among the last four,
sorted by use (`0x22B5D0`); one is drawn among those at most `spread` above the least used.

| Pick | History | Candidates | Spread |
| --- | --- | --- | --- |
| Team stage `0x1E86D8` | `G+0xD8` | stages 0–5 in the first four fights, then 0–9 | 1 |
| Survival stage `0x1E8558` | `G+0xBC` | the same | 2 |
| Survival opponent `0x1E8368` | `G+0x54` | slot mask `0x341DB` in the first eight fights, then `0x7FFFF` | 0 under 20 wins, then 4 |

A Survival opponent's costume is random, moved on while it is the player's own or one of the three barred
{slot, mask} pairs at `0x3566C8`.

**A CPU team (`0x1E8F80`, `0x1E7E80`)** is as big as the other side. Characters already picked are left out. A human
side of three or more that is filled for the player gets one of the player's two least used characters
(`0x1EAC90`: words `+0`, `+8`, `+0xC` of the 0x10-byte record at `0x1EAB50() + 0x34`). The rest are drawn among the least used
in teams (`0x2A8C7C`, one word per slot), in random order, each with a costume that the other side does not wear.

## 3. States 4 to 9 and 11: loading (tests `load_*`)

Kind 10 skips the VS screen and the 2D.

| State | Routine | Work | Next |
| --- | --- | --- | --- |
| 4 | `0x1DF248` | `0x224C60(1)`, `0x233328`, `0x1F1EA0`, `0x1FAB38`; the VS screen's buffers `0x205928` and files `0x1FA028` | 5, same frame |
| 5 | `0x1DF2B0` | waits for them (`0x1FA1D0`); pictures `0x1FA280`; drawing set-up `0x1F8048` | 6 |
| 6 | `0x1DF540` | asks for the motions `0x20B238`, voices `0x20B740`, stage `0x202930`, models `0x202608(p)`; in Practice its own files; clears the timer `0x357884` and the skip flag `0x357888` | 7 |
| 7 | `0x1DF620` | draws the VS screen; a joining player ends it (`0x1BC198`); a live pad's Start (`0x800` in `0x356028 + 4p`) sets the skip flag; when all is loaded (`0x202850`, `0x202510(p)`), the screen has been shown, and 180 frames passed or skip is set: fade out over 16 frames, timer 15 | 8, same frame |
| 8 | `0x1DF720` | draws until the timer ends; frees the VS screen (`0x1FA478`); asks for the fight's 2D (`0x1F1C10`; the demo's `0x1FAA80`) | 9 |
| 9 | `0x1DF7B8` | waits for it (`0x1F1D28`, demo `0x1FAAB8`); pictures `0x1F1DF8` or `0x1FAAD8` | 10, same frame |
| 11 | `0x1DF920` | kind 10 waits for the count `G+0x20` | 12, same frame |

- **The VS heading (`0x1DF300`)** prints with the text printer `0x22BAF8`: the fight's number (the last fight
  has its own text) in kinds 0, 2 and 5 with one player, the match number in VS, the round in Team, wins + 1 (at most
  999) in Survival, fixed texts in Practice and kind 8. Numbers are centred by their digit count (`0x27FC40`).
- **VS files.** Slot `0x56` the common part. Kind 9: `0x5A` = `0x1C` + (level & 3), `0x5B` = `0x20`. Others: `0x5A` and
  `0x5B` the portraits of the two characters (`0x24F0F0(0x1E2FF8(file))`; on the right `0xE`, `0x12` and `0xC` become `0x18`,
  `0x19` and `0x1A`), `0x5C` the coloured glass over the portraits, `0x54` the small faces of the teams. The portraits are packed and are unpacked with `0x197CC8`.
- **Sharing.** Motions (`0x1B33A90`, by move set) and voices (`0x1B33AE0`, by voice set) each have two
  places that remember the set they hold. A set still held is not read again; two equal new sets are read once and the block's
  first word is set.
- **Buffers.** `0x205E58(which)` and `0x205D00(a, b)` give the fighter buffers per game mode (4, 6, 7) and kind.
- **A second player (`0x1BC198`)**: when `0x357828` is set and a port has asked to join (`0x357870 + 4p`), the select
  asks again for both sides, all files are released and state `0x17` follows. The count `0x3578B4` falls by 1 per frame, or
  by 110 while a face button is held and it is under `0x302`; with sound on, each of the last eight seconds plays
  `0x10C4 - n`.

### 3.1 The stage's files (`0x202948`, every frame; verified: `load_stage`)

The word `0x3569A8` is the step; `0x202930` sets it to 1. Above 5, or 0: nothing.

- 1 and 2: `0x39B238` = 0, the five lists `0x311900`, `0x311910`, `0x3569B0`, `0x311948`, `0x3569B8` are marked empty
  (`0x202000(list, 0)`), and the step goes on to 4 at once. 3 goes to 4.
- 4: nothing while `0x2027D0()` is non-zero (the files are there). Otherwise the first four lists are requested
  (`0x202130(list, 0, stage, n)`) and slot `0x11` with (stage, shared, `0x224DB0(2, 1)`); step 5. n is the stage, except in
  the third list and slot `0x11`, where it is the shared one: stage 11 uses 9, 13 to 15 use 12.
- 5: once `0x2027D0()` is non-zero: `0x240168()`, `0x233338()`, step 0.

`0x240168` runs once (`0x357338`). Stages 6 and 11 only: `0x357A9C` = 13, `0x357AA0` = 0, `0x357AA4` = the shape (`0x2D31E8` /
`0x2D32C8`), a block of area 2 sized by `0x23F678` = ((word 0 + word `0x70`) * `0x108` + `0x2C8`) rounded up to 16, built by `0x23F980`
(the fog, `docs/specs/specks.md`). Others: `0x35733C` = 0.

`0x233338` runs once (`0x357274`): flag `0x20` in byte 11 of the 17 pictures named at `0x2D3100`, then the effects' pool. Wanted: 4,096
points of `0xC0` bytes and `0x400` rows of `0xC0`. Both counts are scaled by min(1, (room in area 2 - 16) / wanted), as unsigned
conversions. `0x357268` = points, `0x357264` = the pool (0 when points < 2), `0x23E908(rows' address, rows)`.

## 4. The VS screen (`0x1F9DE8`; verified: `vs_screen*`, `vs_heading`)

One step per frame shown: the word `0x357920` is set by the step and cleared by the drawer (`0x1FA4E0`); while it is set
the step only counts it up. Nothing moves while the game is paused (`0x1A8F70`) or a player joins (state `0x17`). Returns
non-zero once flag `0x80` is up, which lets state 7 end.

**Time line.** The frame count is `0x357928`; each start raises a flag in `0x357924`:

| Frame | Flag | Starts |
| --- | --- | --- |
| 0 | `0x10000` | the two backdrops (parts 0, 1) |
| 1 | `0x20000` | the four bars (4, 5, 2, 3), the teams (11, 12) |
| 31 | `0x40000` | the portraits |
| 61 | `0x180000` | the letters V and S (8, 9) and the caption (7) |
| 70 | `0x200000` | the emblem (10) |
| 81 | | fade to white, 5 frames |
| 86 | `0x400000` | fade back, 20 frames, and the flash (6) |

**A part** is 0x30 bytes at `0x39A920 + 0x30*i`: picture, blend, x, y, z, scale x, scale y, alpha (float), halfword
state (`+0x28`), halfword count (`+0x2A`), float phase (`+0x2C`). State 0 places it, 1 waits for its flag, 2 moves: the
value is (cos(phase) + 1) / 2, the phase grows by a constant each frame, and the count ends the state. The
constants are the floats at `0x3552DC` to `0x355398`. The emblem goes on in state 3: alpha = cos/4 + 3/4. In Team
Battle the bars 5 and 3 never leave state 0, so they stay away.

**A portrait panel** is 0x100 bytes at `0x39AC40 + 0x100*i`: two matrices, the turn (`+0x80`), the position (`+0x90`), four
corners (`+0xA0`), state (`+0xF0`), counts (`+0xF2`, `+0xF4`), phases (`+0xF8`, `+0xFC`). It slides in from ±700, then swings
forward and turns while it fades in. Tekken Force has one panel (`0x1F8980`) that slides from 1000 and glows
(`0x357918`) in the end. The fade of the first panel carries over to the second while that one has not begun.

**Lists.** Length word, file number of the storage, most entries, size: flat `0x3568E8`, `0x67`, 12, 0x28; deep `0x3568EC`,
`0x68`, 12, 0x28; panels `0x3568F0`, `0x6D`, 8, 0xA0; tinted `0x3568F4`, `0x86`, 32, 0x28 (colour at `+0x20`). An entry whose
picture is outside the table is dropped. A panel entry: picture, flags (8 mirrors, 0x10 turns over), four corners at `+0x10`, their
texture coordinates at `+0x70` (half a texel in; the size from TEX0), colour at `+0x90`, alpha at `+0x94`. The drawer
`0x1FA4E0` goes through deep, panels, flat, tinted, and empties them.

**Teams (`0x1F9A50`).** Four members to a row; a frame (`0x1A`) and the member's face. Beaten ones (the count of results at
`0x2A8C40` won by the other side, or 3) are dark; places not picked yet show picture `0x18`.

**Draw order.** The heading's text goes into the picture before the lists; the lists cover it where they overlap.

**The fade (`0x250DA8`; verified: `fade_step`)** runs after everything else and covers the whole picture. `0x250AC0` draws
it as one flat rectangle with the colour at `0x1CE6624` and the alpha at `0x1CE6614`.

## 5. The scenes of Story mode, states 25 to 28 (verified: `scene_states`, `scene_play`, `scene_parts`, `scene_text`)

Up to four pictures with a voice and subtitles. The same routines serve the Theater (mode 0xD), which keeps its own step at
`0x1B34A90 + 4` (`0x212598`) in place of the state.

**The table** at `0x329708`, 16 bytes per story (`0x1DEA28`: byte `0x357881`): the number of pictures, the first voice id, the
music, the overlay file + 0x1B. **The object** is at `0x2D6C18`:

| Off | Field |
| --- | --- |
| +4 | the layout |
| +8, +0x18 | 4 texts in the file; the 4 laid out |
| +0x28 | draw the pictures this frame |
| +0x2C, +0x30 | rows of subtitles; per row 8 bytes: the row, s16 first and last frame |
| +0xB0 | the entry of the table |
| +0xB4, +0xB8 | buttons held, pressed |
| +0xC0 (copy +0xBC) | step: 0 next picture, 1 showing, 2 ending, 3 over |
| +0xC4, +0xC8 | the picture, the next one |
| +0xCC | voice: 0 none, 1 to start, 2, 3 started |
| +0xD0, +0xD4 | frame of the picture, frames its rows take |
| +0xD8, +0xDC, +0xE0 | fade: frames left, kind (0 out, 1 in, 2 black at once, 3 none), next kind |
| +0xE4 | frames to stay at the end |
| +0xE8 | dark |
| +0xEC, +0xF0, +0xF4 | the object that glows (id 0xB), its alpha (0.25 to 1), the step per frame |

- **25 (`0x249B50`).** `0x224C60(1)` stops the voices. When the scene was seen (byte G + 0x1A) and its music is 0x28: state 3 at once.
  Else the picture memory is set up (`0x214548(3)`, `0x2021F0(3)`, `0x213E08(3)`), slot 0x60, the list `0x3296F8` (0x61, 0x62), the
  overlay 0x77 and the stage lists are released, G + 0x1A = 1, state 26.
- **26 (`0x249C50`).** Requests slot 0x60 (when the first voice id is not negative), the list and the overlay; state 27.
- **27 (`0x249D10`).** Waits for them, then `0x248EC0` resets the object and starts the music; state 28.
- **28 (`0x249940`).** Reads the buttons of who plays, `0x249480`, the glow, and the subtitles unless it is dark.

**A step (`0x249480`).** The fade first (`0x249260`); while it runs the scene waits. Fades take 90 frames. When the rows are over and
the voice too (bit 13 of `0x1CCA8F0`), +0xE4 counts down. Start (0x800) goes to step 3 with a black screen. A picture ends when Cross
(0x20) is pressed after the last row, or the count is under 1: 30 frames with a voice (120 for the second picture of the scene
with voice `0x1E00`), 300 without. While rows are left, Cross held adds 20 frames instead of 1. The voice starts in the
first 20 frames. The end goes to state 3 (Theater: step 0xB).

**The rows (`0x248F20`).** One row takes 150 frames, the first blank one after text 75, further blank ones none. A row appears by
`[0x355A90]` alpha per frame up to 0x80 (`0x248DE0`), and stays.

**The texts (`0x249808`, the hook of kind 0x3E).** The file is a directory: the texts, then one table of boxes per text. A text is pages
of blocks of rows. The end of a word, row, block and page are bytes sorted by `0x2349D8` into 1, 2, 3 and 4. A box is 8 words: x, y,
width, height, across, down, gap. `0x234B20` fills a row with words until the next one does not fit. `0x234CA8` places a
block (test `scene_text_places`):

| | across (+0x10) | down (+0x14) |
| --- | --- | --- |
| 0 | left | spread over the height, the rest halved |
| 1 | centred | top, with the gap |
| 2 | right | centred, with the gap |
| 3 | centred by the longest row, the others stretched to it | bottom |

**The draw (`0x249A68`).** The layout's camera at 200 (as layout2d.md), the object whose id is the picture (hidden from the list), then
the whole list, and the text's place for "SKIP". Compared with the story_intro_law screenshot: mean difference 6.9 of 255.


## 6. The start of a fight: states 10 and 12 (verified: `begin_*` tests on story_battle)

**10 (`0x1DF830`).** The replay film's buffers (`0x268FF8`: 300 entries at 0x71E300, 0x57800 bytes at 0x7240C0), G + 0x2C = 0, the
computer takes the sides nobody plays, the HUD's counters (kinds 1 and 10: `0x1FA7E0`; others `0x1F0DD8`), then `0x198B48`; state 11.

**The fight (`0x198B48`).** In order: the stage's reverb (`0x223C28`: a 6-byte sound command 0xD0 from `0x31CFC0 + 0x14 * stage`), the
rounds to win (G + 0x2B, at most 5; most rounds = 2n - 1), both fighters' health and rounds won, who the computer plays (+0x19D: 0 a
person, 1 the computer; Tekken Force's others 2, 3 or 4), the distance `0x225898`, music, waves, the replay's header.

- Health (`0x1971D8`): a base by game kind at `0x309C38` (VS: times the handicap / 100, at least 1) times the character's percent at
  `0x309C50`.
- Music (`0x2226F0`): by stage at `0x31ABF0`; 0x2C means one of 19 at random; side 0 or 1 gives 0x27 or 0x26. The exhibition swaps sides.
- Stage sounds (`0x221E08`): up to 6 records of 0x40 at `0x1CC9D30` with ids, place and an update routine. Stages 0-6, 8, 9 and 13 have some.
  Stage 13's (`0x221CF0`, verified by `stage_sound_waver`): loudness 0.7 + 0.15 · sin of the angle `0x356D80`, which grows by 0x69 a frame of
  0x10000; 1 in state 17; nothing while Tekken Force's zone in play has an id (+0x4C) from 3 to 6.
- Waves (`0x1B1FE0`): three of 0x1060 at `0x3580F0`; the stage's list is at `0x30A710 + 8 * stage`. Each starts after 1024 steps, each
  repeated until `0x1B1B50` returns 0.
- Replay header at `0x357DC0`: when a replay plays, the match's settings come from it; else they are saved into it.

**12 (`0x1DF968`).** Chooses the round action `0x198DD0` is asked for, the first that applies:

| Action | When |
| --- | --- |
| 0x10 | `[0x2AC864]` is set (then cleared) |
| 0x16, 0x18 | kind 8, kind 7 |
| 0x11, 0x12 | the demo camera is active: stage 13, others |
| 5 | `[0x356078]` is set |
| 0x1B, 0x1E | kind 2, stage 6, a person plays character 14, 9 |
| 0x1C, 0x1F | kind 2, stage 7, a person plays 14, 13; once (G + 0x18, G + 0x19) |
| 9 | stage 7, the computer plays 13, G + 0x17 clear; the ladder's first stage 11 becomes 9 |
| 0x1A | kind 10 and a fighter with record 9 |
| 3 | the computer on side 0 against a person, G + 0x16 clear; or not both computers and G + 0x15 set |
| 2 | otherwise |

Then the fade in (once, 16 frames), the score's records (not for kinds 1 and 10), state 13.
