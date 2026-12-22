# Known differences from the original

What the release build does differently from the PS2 original, and why. Everything marked
**port pending** is on the plan; nothing here is a silent approximation.

## Playable now

Title screen, main menu, character select (with the unlock grid), options pages, memory-card
LOAD/SAVE, and the Arcade / Story Battle / VS / Team / Survival / Practice / Training ladders —
including CONTINUE?, the arcade-clear unlock chain, the ending and results screens, and PS2 save
import (`--import-sys Mcd001.ps2`). The fight itself renders the stage, fighters, HUD, round flow
and timer from the ported, diff-tested fight core.

## Fights

- **Live fights start only from a save-state RAM image** (`play-fight.sh`, README). There, the pad
  drives player 1 through the ported fight core, hits connect, and the CPU fights back. A fight
  entered from the menus still shows the earlier, non-live fight (fighters stand until time out):
  the original's fighter setup from the menus is not ported yet.
- About 36 routines in the live fight are still stand-ins (sound, effects, parts of the skeleton
  and the camera), so some poses and the camera can differ from the original.
- **Win/entrance poses are not presented** — fighters hold their stance; the win-motion selection
  lives in the per-fighter action machine and is unmapped (`docs/formats/motion_entries.md` §5).
- **Cameras**: the beach stage uses the calibrated fight camera; every other stage gets an
  overview of its bounds. The per-stage shot tables are built at runtime by the director and are
  not mapped yet (`docs/specs/camera.md` §6).
- **No sound yet in the app.** The decode path (PS-ADPCM banks, music streams) is done and
  verified (J5), but the interactive screens do not mix it yet.

## Front end

- The default boot (`./t4r <iso>`) runs the ported main menu, options page and character select from the disc
  alone, joined by the game's own mode switch. The title before them is still the older stand-in; the logos and
  the opening movie are skipped, and so is the first run's difficulty choice.
- TEAM BATTLE and VS BATTLE use a second select in the original (mode 7), as does the QUICK SELECT option. It is
  not ported: they show the older select.
- After the select, the ladders (arcade, story) and the fight are still the older screens, not the game's rules.
  The fight view has no capture there: its camera is far off and the fighters can be out of view.
- The options sub-pages are the older screens, and their settings are kept apart from the ported page.
- TEKKEN FORCE and THEATER return to the menu. Idling does not start the attract demo.

## Presentation

- **Text uses a stand-in 8×8 bitmap font**, not the game's font: its text-layout format is
  undecoded (decision D12).
- **FMV movies are not in the game flow yet**: `--screen movie --movie N` plays any of them with sound
  (J6.5), but the endings, intros and Theater still show placeholders.
- Stage lighting and fog are calibrated for the beach capture; other stages approximate. With a
  save-state RAM image, the fighters use the game's own light rig and the stage draws only the
  objects the game's cull keeps. Without one, the fighters use a stand-in shading and every stage
  object is drawn.

## Modes not wired

- **TEKKEN FORCE** and **THEATER** menu rows exist but return to the menu (Tekken Force is its own
  mode; Theater needs the FMV track).
- **No attract/demo loop** (needs the CPU AI wired to the attract flow) and no replay/online —
  never planned for this milestone.

## Platform

- The game renders at the original's 640×448 and is scaled, letterboxed, to the window
  (`--width/--height`, `--fullscreen`). True widescreen rendering is later J7 work.
- One PS2 pad is emulated (port 0): keyboard or any SDL-standard gamepad.
