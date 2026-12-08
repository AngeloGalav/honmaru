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

- **Player input does not drive the fighters yet** (port pending). The command-recognition family
  (the consumers of the pad words, `fn 0x1ABBD8` and friends) is not ported, so fighters stand
  until a round times out. The CPU side is seeded inactive, matching the captures the fight core
  was verified against. This is the next big porting track.
- **Win/entrance poses are not presented** — fighters hold their stance; the win-motion selection
  lives in the per-fighter action machine and is unmapped (`docs/formats/motion_entries.md` §5).
- **Cameras**: the beach stage uses the calibrated fight camera; every other stage gets an
  overview of its bounds. The per-stage shot tables are built at runtime by the director and are
  not mapped yet (`docs/specs/camera.md` §6).
- **No sound yet in the app.** The decode path (PS-ADPCM banks, music streams) is done and
  verified (J5), but the interactive screens do not mix it yet.

## Presentation

- **Text uses a stand-in 8×8 bitmap font**, not the game's font: its text-layout format is
  undecoded (decision D12).
- **FMV movies are placeholders** (decision D14): the arcade/story ending, intros and Theater are
  MPEG-2 MP@ML streams (records 47–74); the decoder is its own milestone (J6.5).
- Lighting and fog are calibrated for the beach capture; other stages approximate.

## Modes not wired

- **TEKKEN FORCE** and **THEATER** menu rows exist but return to the menu (Tekken Force is its own
  mode; Theater needs the FMV track).
- **No attract/demo loop** (needs the CPU AI wired to the attract flow) and no replay/online —
  never planned for this milestone.

## Platform

- The game renders at the original's 640×448 and is scaled, letterboxed, to the window
  (`--width/--height`, `--fullscreen`). True widescreen rendering is later J7 work.
- One PS2 pad is emulated (port 0): keyboard or any SDL-standard gamepad.
