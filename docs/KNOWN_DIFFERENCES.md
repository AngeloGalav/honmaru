# Known differences from the original

What the build does differently from the PS2 original, as of version 1.0.0 (2027-01-01; the menu entries were tried one at a time on 2026-12-23).

## Modes

| Entry | State |
| --- | --- |
| STORY BATTLE | Played through: prologue, eight fights, epilogue, ending film |
| ARCADE, TIME ATTACK, SURVIVAL | From the select to the fights; whole runs not checked yet |
| TEAM BATTLE | Its select works; a whole match from the menu isn't checked yet |
| VS BATTLE | Needs a second pad, as in the original: a second gamepad, or `--keyboard-player-2`. Seen from the select to the start of the fight; whole matches not checked |
| PRACTICE | The page of settings, the lines over the fight, the recorder, the dummy's behaviours and the list's demonstrations are the game's |
| TRAINING | The commands against the clock and the table of times, with the name's entry |
| TEKKEN FORCE | The four stages, the page after each one, the way to the next, the names after the last. Run through by an automatic player, stage by stage; nobody has played it by hand yet |
| OPTIONS | The hub is the port's, in the game's lettering, with DISPLAY (in place of ADJUST DISPLAY), CHEATS, EXTRAS and QUIT GAME added; GAME OPTIONS is redrawn with one row more, CHARACTER SELECT TIME; the other pages are the game's own. MEMORY CARD is called SAVE DATA and its messages speak of a save folder (`T4R_SAVES`, or `t4r/memcard` in the user's data folder) |
| Start | The memory card's system data is loaded before the notice, as on the console. The question about progressive scan (triangle and cross held at the start) is left out |
| THEATER | The game's own (it shows once unlocked, as on the console). Replays are saved, listed, played and deleted by the game's own code |

## In a fight

- The pause menu, its command list and its controller setup are the game's own.
- The sound (hits, voices, announcer, menus, stages, music) is the game's own requests on a native version of its driver and sound chip. It
  hasn't been compared by ear with the console yet.

## The picture

The fight is drawn from the display list the ported code builds, on the graphics card (Vulkan) at the window's size, with smoothed edges (`docs/specs/gs_gpu.md`).
`--software` draws it with the processor at the console's size (640 by 448), as does a PC without Vulkan. Next to that, a few edges and blends differ slightly (`gs_gpu.md` §4).

## Platform

- **Windows**: tried in Wine only. A real Windows PC, its graphics drivers, sound and gamepads are not checked yet.
- **Wide picture** (16:9 by default, 16:10, or the console's 4:3): the stages show more at the sides, the menus and bars keep their shape in the middle, the logos and the story's
  paintings stay 4:3. DISPLAY has the life bars and the films at 4:3 or 16:9. The fight is the same whatever the shape (docs/WIDESCREEN.md). The staff roll and the records screen haven't been looked at in 16:9.
- The line in the middle of the timer, and in its sign for no limit (its left half drawn as the mirror of the right), is closed on the graphics card (docs/WIDESCREEN.md).
- Before 2026-12-23 the picture had square pixels (640 by 448); it is now 4:3 or wider, as on a television, so fighters are 7 % slimmer.
- Start and Select leave a mode whichever is pressed first; the console wanted Start first.
- The first picture of a story waits for the announcer to end the fighter's name, as the console's slower loading did.
- Two PS2 pads: the first two gamepads SDL knows. The keyboard is player one's as well, or player two's with `--keyboard-player-2`.
