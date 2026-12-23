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
  (`0x30F7E8`), the stages' bits 10 and 16 (`0x1EC0B8`), the Theater (`0x1EC450`) and the stories' ends (`+0x48`). They only unlock, and are saved like anything earned.
- **EXTRAS** plays the Theater's list of songs (`0x313030`, `0x222EF0`), the common bank's sounds (`0x2248A0`) and the fighters' names (`0x224A48`, `0x1E2C90`).
