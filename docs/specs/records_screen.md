# The records: main mode 11 (J8.5)

Read from the program 2026-12-22. **Verified** by the differential test `records_frames` (every state, each kind of page frame by
frame, the entry of a name). The drawing (last section) is **inferred** from the listings; no capture of this mode was compared.

## The mode `0x1FD6F0`

`0x357934` the page's kind, `0x356924` its place in the list at `0x3103B8` (0, 1, 2, 5, 4, 0xFF), `0x357938` a new record is being
entered, `0x35793C` the page's rows. Kinds: 0 time attack, 1 survival, 2 how often each character was used, 4 Tekken Force,
5 back to the third entry, 0xFF the end. `0x1FDAC8` enters the mode and picks the first page.

| State | What it does |
| --- | --- |
| 0 | A stage behind the pages: random of 11 if none is set; after Tekken Force stage 3 or 6 by the low bits of `0x2A8C28`. Loads files 0x57, 0x4F, 0x54; without a new record starts the pending save (`0x231B00`); state 1 |
| 1 | Save done and everything loaded: pictures, the page's rows, the camera shot from file 0xB; fade in; state 2 |
| 2 | Camera and page for 60 frames, state 3 |
| 3 | The page until its step is 10 or more; then the next one, or the fade out and state 4 |
| 4 | 60 frames, state 5 |
| 5 | Drops the files; then the logo (`0x196F60(5)`) and the demo (`0x1DD7F8(10, 0)`) in turn (`0x356974`) |

## The rows `0x1FD218(kind)`

Records `0x36C5F8`: 20 entries of 12 bytes (name[3], 0, character u16, value) per character at +0xF0·c (times) and +0x11D0+0xF0·c
(wins), and one table at +0x2730 (Tekken Force). A page shows each open character's first entry; during an entry, that character's 20.
Sorted by `0x22B5D0` (times up, the rest down). Rows at `0x39AF38`, 0x18 bytes: +0 place (shared by equal neighbours), +4 character,
+8 the entry's character id, +0xC use in per mille, +0x10 value, +0x14 name.

Use: `0x1EACE0` adds words +0, +8, +0xC of 16-byte records at `0x36EE28`+0x34, one per character. `0x1EA9D0(a, b)`: a ≥ b → 1000,
else both halved until b < 0x400000, then a·1000/b.

## A page `0x1FC420`

State `0x39AEA8`: +0 step, +4 frames left, +0xC scroll in 1/16 pixels, +0x10 the same as a float, +0x14 from, +0x18 way, +0x1C phase.
Rows are 0x4B0 (75 pixels) apart, seven are drawn.

| Step | What it does |
| --- | --- |
| 0 | Waits for the mode's state 3; then `rows · 0x4B0` left |
| 1 | Rolls up 0x28 a frame, from the last row to the first; 300 frames left |
| 2 | Waits; the use page goes to 11, the others to 3 |
| 3 | Fades out by a cosine over 60 frames; 9 |
| 4, 5 | To the new record's row, by a cosine over 60 frames; 3600 left |
| 6 | The name's entry until it is done |
| 7, 8 | The name glows for 60 frames, then the save is started and waited for; 3 |
| 9 | After an entry: starts again from the first page (Tekken Force's goes on) |
| 10, 11 | Over |

### The entry of a name `0x1FC108`

`0x39AEC8`: +4 pad, +8 character, +0xC row, +0x10 cursor, +0x18 a letter was chosen, +0x19 done, +0x1A letters. Alphabet of 0x36 at
`0x310430`; its last two are "back" and "end". Left and right (repeat) turn the letter, the four buttons take it; on the third the
name is done, as when the time runs out. A name never touched, or one of the six at `0x2BF888`, becomes the character's own.

## The drawing `0x1FB780`

Lists of 0x28-byte sprites (menus.md §9.16's layout): `0x356908` file 0x8E and `0x35690C` file 0x8F (pictures 0x8D), `0x356914`
file 0x86 (faces, 0x85, tinted), `0x356910` file 0x4A (names, 0x48). Between the first and the second, `0x1FB300` writes the highest Z
over the first 0x4E lines, so the rows' sprites roll under the heading. Bars: `0x356918` entries of 0xA0 bytes in file 0x90, drawn by
`0x1FB478` as added Gouraud strips: corners +0x10 (16 bytes each), colour +0x90, alpha +0x94 · 64, corners that are white +0x98.
