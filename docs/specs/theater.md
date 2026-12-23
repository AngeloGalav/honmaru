# The Theater (main mode 13)

Handler `0x213518`, draw `0x213930` (with 1 the layouts, from `0x27FDE8`; with 0 the replays' texts, from the loop's tail). Port: `core/fight/theater.*`.
**Verified** by `theater_parts` and `theater_draw` (`t4r_diffharness`, on a RAM of our own app in mode 13): the parts named there; the loading states and the
card's calls are only run in the app.

## Data

| Address | What |
| --- | --- |
| `0x1B34A90` | +0 state, +4 next state, +8 menu active, +0xC may leave (L2 + R2 + Start), +0x274 drawn, +0x278 fader, +0x2A8 menu list, +0x2D4 port of the last button |
| `0x1B34AA0` | films: +0 the saved place (`0x36C340`), +4 where the cursor goes, +0xC active, +0xA4 film chosen, +0xA8 its steps |
| `0x1B34B50` | music: +0x8C active, +0x90 list, +0xBC playing, +0x140 the song |
| `0x1B34CA0` | replays: +0x18 found, +0x1C card busy, +0x20 shown, +0x24 look again, +0x28 list, +0x44 count with EXIT, +0x54 file name, +0x58 delete, +0x5C order, +0x5D order chosen |
| `0x1B34EC0` | the replays, 0x40 bytes each: +2..+6 date (seconds to year), +0x10 mark, +0x12 stage, +0x13/+0x14 characters, +0x20 file name; `0x1B3CEC0` pointers in order |
| `0x3569FC`, `0x3579C8`, `0x3579CC` | coming back from a film or a fight, the state it left from, the state to enter |

A list (0x2C bytes): +0 count, +4 cursor, +8 cursor before, +0xC/+0x10 place, +0x14 row in the window, +0x18/+0x20 window, +0x1C count, +0x24/+0x28 first and last row seen.

Tables: `0x3129F0` the menu's rows (state, what shows behind), `0x312A30` the films' grid (character, neighbours up, down, right, left), `0x312AC0` the films (0x34 a
character: four of file, kind, steps, flag), `0x313030` the songs (id, name), `0x2C87B0` the replays' orders, `0x2C8748` the stages' names.

## States

0 reset, 1 ask for the files, 2 wait and set up, 3–4 enter, 5–6 the menu, 7–9 the films' grid, 0xA–0xB a film's steps, 0xC back, 0xD–0xF music, 0x10 back, 0x11 look for
replays, 0x12 wait for the card, 0x13 the list, 0x14 load or delete, 0x15 wait for the deletion, 0x16 back, 0x17–0x1A a story scene (`0x2A8BF8`'s own steps), 0x1B leave.

- Film kinds: 0 and 1 a prologue or an ending, played when open (`0x1E2DA0`, `0x1EC520`); 2 a film; 3 a fight to look at (kind 10); 6 EXIT. Steps are four bytes, {what, –, s16 id}:
  0/1 a scene, 2 a film, 3 a fight, 7 the end.
- A story's painting and its button prompts are not in `0x213930`: the main loop's list has them (`0x249A68`, called in every mode, draws when `0x2D6C1C` and the flag `0x2D6C40` are set and clears the flag).
- In a list a held button stops at the ends; a new press goes round.
- Replays' buttons repeat after 20 frames every fourth, after 110 every other.
- Orders: date (newest first), first character, mark, second character, stage name; each then by date.
- The name of the song playing starts 0x37 characters to the right, moves one a frame and then stays.
