# Known differences from the original

What the build does differently from the PS2 original, as of 2026-12-22 (tried one menu entry at a time).

## Modes

| Entry | State |
| --- | --- |
| STORY BATTLE | Played through: prologue, eight fights, epilogue, ending film |
| ARCADE, TIME ATTACK, SURVIVAL | From the select to the fights; whole runs not checked yet |
| TEAM BATTLE | Its select works; a whole match from the menu isn't checked yet |
| VS BATTLE | Needs a second pad, as in the original; not checked yet |
| PRACTICE | The page of settings, the lines over the fight, the recorder, the dummy's behaviours and the list's demonstrations are the game's |
| TRAINING | The commands against the clock and the table of times, with the name's entry |
| TEKKEN FORCE | The four stages, the page after each one, the way to the next, the names after the last. Run through by an automatic player, stage by stage; nobody has played it by hand yet |
| OPTIONS | The game's own, with LOAD DATA, SAVE DATA and AUTO SAVE. The memory card in slot 1 is a folder on the PC (`T4R_SAVES`, or `t4r/memcard` in the user's data folder); it is always there, formatted and with room |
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

- The picture keeps the original's 640:448 in any window, with black around it (`--width/--height`, `--fullscreen`, F11). `--supersample N` sets how many
  pixels are drawn for each one shown, each way (two up to 1440 lines, else one). Films and the texts' letters keep the original's resolution. True widescreen rendering is later J7 work.
- One PS2 pad is emulated (port 0): keyboard or any SDL-standard gamepad.
