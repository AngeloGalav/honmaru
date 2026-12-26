# The port's own menus

Not the console's: what the port puts in the options. Code: `core/game/port_menu.*`, `core/scene/menu_letters.*`, `core/game/save_words.*`; a port answers
`Platform::display`, `set_display`, `shape`, `can_quit` and `quit`.

- **The hub.** While mode 3 is in sub-state 2, `PortMenu` takes the frame in place of the handler `0x1E1A20`. Its rows either set the sub-state of one of the game's pages
  (3, 4, 5, 6, 8: these run and are drawn as before) or open a page of ours. It is drawn with the hub's own objects (the line 100, the square 400, the bar `0x6E`, the help's box 7,
  the arrow of page 1), moved row by row.
- **The lettering** is cut at run time out of the pictures the pages have on the disc: bright pixels that touch are a letter, the shadow goes with the nearest. What a style lacks is
  taken from another at its height; W is an M turned round; `. : - '` are drawn by the program; there is no Z. If a picture is not as expected, the console's hub is shown.
- **DISPLAY** replaces ADJUST DISPLAY (the console moved its picture on the television). The lines are the port's, kept in `settings.txt` beside the saves' folder.
- **SAVE DATA** is the game's own page of the memory card, renamed. The texts of slots `0x40`–`0x49` are reworded in RAM when they are in: no card, no slot, no "do not turn power off".
- **CHEATS** use the game's own tables and routines (saves.md §5.2): the nine lists of the ladders' rewards (`0x1EC100` on `0x30F7A0`, bits 0–8 of `+0x50`), the characters' own costumes
  (`0x30F7E8`), the stages' bits 10 and 16 (`0x1EC0B8`), the Theater (`0x1EC450`) and the stories' ends (`+0x48`). They are saved like anything earned. LOCK EVERYTHING AGAIN asks first, then clears
  `+0x40..+0x75` and the Theater's news (`+0x38`), as in a new game's block, and counts the fighters anew (`0x1E2CC0`): what the player won is locked too and can be won again; options, records and replays stay.
- **EXTRAS** plays the common bank's sounds (`0x2248A0`) and the fighters' names (`0x224A48`, `0x1E2C90`). STOP SOUND ends the effects' voices (`0x224C60`) and the voice streams (`0x224B58`,
  `0x224B78`). The songs were here too; Angelo had them removed (2026-12-23): the Theater plays them.
- **GAME OPTIONS** is drawn by the port in place of the console's page (sub-state 3), for one row more. The six rows of the game are its own bytes (`0x36C2B8`), changed by its own routine
  (`0x1E1710`), set back by its own (`0x1E15D0`), and explained by its own texts. **CHARACTER SELECT TIME** (30 or NO LIMIT) is the port's, kept in `settings.txt`: `Game` holds the countdown of
  both selects (`0x36C418`, modes 6 and 7) at 30 seconds, and the digits and their shadow are not drawn. Off by default.
  **FIGHT ACCURACY** (PS2 or FAST MATH, Angelo 2026-12-26) is the port's too: `Platform::fast_math` and `set_fast_math`, which a port has to keep; docs/dev/GAME_FLOATS.md. PS2 by default.
- **Triangle and square** go back from every page, and from the options to the mode select; when DEFAULT asks, they answer no. The console's navigator (`0x1E17B0`) takes them like the
  cross, but for RECORDS, which they leave. On CONTROLLER SETUP's line of the buttons only a tap leaves: a button held there is the one to be set.
