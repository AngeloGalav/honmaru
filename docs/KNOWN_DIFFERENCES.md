# Known differences from the original

What the build does differently from the PS2 original, as of 2026-12-22 (tried one menu entry at a time).

## Modes

| Entry | State |
| --- | --- |
| STORY BATTLE | Played through: prologue, eight fights, epilogue, ending film |
| ARCADE, TIME ATTACK, SURVIVAL | From the select to the fights; whole runs not checked yet |
| TEAM BATTLE | Its select works; a whole match from the menu isn't checked yet |
| VS BATTLE | Needs a second pad, as in the original; not checked yet |
| PRACTICE, TRAINING | The fight starts, but without the mode's menus, windows and commands |
| TEKKEN FORCE | **Not playable**: a black screen (Start + Select, or Esc to quit) |
| OPTIONS | The first page is the game's; the pages under it are older stand-ins |
| THEATER | Not there yet |

## In a fight

- **The pause menu isn't drawn.** Start pauses and Start goes on, but its lines (command list, restart, quit) are invisible, and
  up, down and the buttons still move and choose among them.
- **No sound** outside the films.

## The picture

The fight is drawn from the display list the ported code builds, by a software version of the console's graphics chip at the console's
resolution (640 by 448), scaled to the window. What is known to differ: the wet sand of the beach.

## Platform

- The game renders at the original's 640×448 and is scaled, letterboxed, to the window
  (`--width/--height`, `--fullscreen`). True widescreen rendering is later J7 work.
- One PS2 pad is emulated (port 0): keyboard or any SDL-standard gamepad.
