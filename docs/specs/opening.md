# The screens before the title: main modes 1 and 5 (J8.5)

Read from the program 2026-12-22. **Verified** by the differential test `ending_frames` (every state of both). `0x356008` counts
frames in both.

## Mode 1, the logo `0x1E0728`

| State | What it does |
| --- | --- |
| 0 | Loads the pictures (`0x1F0258`) and the backdrop video (`0x1FE3C8`); full fade, black after the title mode 2 and white otherwise; state 1 |
| 1 | White until both are loaded; then `0x1F02C0`, `0x1FE520`, the fade in over 0x78; state 2 |
| 2 | Frame count 0, then state 3 in the same frame |
| 3 | The video, the logo and copyright pictures (`0x1E06C8`); after 0x169 frames the fade out, state 4 |
| 4 | The same for 60 frames, then the demo: `0x1DD7F8(1, 0)` |

Each frame ends with the prompt `0x1E9DA8`: shown when bit 4 or 5 of `0x1E9E20()` is set, by which pads are connected.

## Mode 5, the notice `0x1E1208`

States 0 and 1 load the same picture files behind black. State 2 shows picture 0 for 60 frames. State 3 goes on from 180 frames, once
the script at `0x3564C0` is over and the memory card's work, if any, is done. State 4 fades out for 60 frames, then plays the opening
film: `0x228580(1, 0, 1, 0, 2, 0)`.

The picture list is the title's (menus.md §9.16): `0x1F0198(picture, how, x, y, z)` appends an entry.
