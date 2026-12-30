# Architecture

The repository has two halves (Angelo, 2026-12-23), so that another machine needs a port and not a copy of the game:

| Folder | What it is |
| --- | --- |
| `core/` | The game. Platform-free C++20: `tools/check_core.py` finds platform headers, threads, files and the environment in it, and the pre-commit hook runs it. |
| `ports/common/` | The parts of the interface that the C++ library is enough for: the disc's image and the saves as files, the threads, PNG. For the PC ports and the tools. |
| `ports/linux/` | SDL3's window, events, pads and sound; the picture through SDL_GPU (Vulkan); the films through FFmpeg; the developer aids; the program `t4r`. Windows uses it too (`docs/dev/WINDOWS.md`). |
| `tools/` | The differential harness and the other developer tools. They need the core and `ports/common`, not a port. |

`cmake -DT4R_PORT=none` builds the core and the tools without SDL or FFmpeg.

## The interface

`core/platform/platform.h` is all a port implements:

| What | For |
| --- | --- |
| `ByteSource` | the disc's image: bytes at a place, from any thread |
| `Platform::painter` (`gs::Painter`, `core/gs/draw.h`) | draws the GS's primitives, with the state of each, at any size; without one the core draws 640 × 448 pixels itself |
| `Platform::workers` | jobs on threads, for the core's own rasteriser |
| `Platform::saves` (`SaveStore`) | folders and files for the game's saves |
| `Platform::film` (`FilmDecoder`), `film_sound` | the films' pictures, and where their sound goes |

The port opens a `Disc`, makes a `Game` (`core/game/game.h`), and once a field (59.94 a second) calls `Game::frame` with the pad's word. What it gets back says whether the painter
has the picture or pixels are given, and the fade over it. The sound is pulled the other way: the port's audio thread calls `GameSound::render` for 48 kHz stereo, and something calls
`GameSound::serve_disc` for the reads its streams wait for.

## The core

| Module | Holds |
| --- | --- |
| `base/` | bytes, the PS2's floats (`ee_float.h`) |
| `platform/` | the interface |
| `disc/` | ISO9660, the program, `DATA.BIN` and its formats |
| `sdk/` | the console's math library |
| `fight/` | the game's own code, ported routine by routine: fights, modes, menus, loader, drawing, all on the 32 MB RAM image through the dispatch table |
| `gs/` | the Graphics Synthesizer and the VU programs' geometry |
| `scene/` | the 2D layers: lists, layouts, texts, the backdrop video |
| `audio/` | the sound chip and the I/O processor's sound driver |
| `video/` | the backdrop videos' decoder, the films' stream |
| `save/` | the memory card's library on a `SaveStore`; the console's save files |
| `game/` | `Game`: the frame, what the ported code calls outside itself (`outside.cpp`), the picture, the films, the sound |

The first prototypes (the asset browser, the first fight, select and title screens, their renderer, `--mod`) were taken out with the split; they are in the history before it.

## Principles (from GT3 Revisited)

- **No game data in the repo, none written to disk.** Everything is read from the user's image on demand. Only the developer tools extract, and only to `build/` when asked.
- **The game sees a DualShock 2.** It reads the pad's word as the original does. Remapping lives in the port.
- **Draw from the files, not through a model of the hardware (decision D24, Angelo 2026-12-24).** What is drawn becomes plain corners, triangles and materials read from the
  game's files, with no display list, VU1 or GS registers in between; stages first (docs/specs/native_scene.md). What has no such way yet still goes through the hardware
  models, which stay as the reference each replacement is compared with.
- **The fight core is exact in its build for the tests, and very close in the game** (Angelo, 2026-12-24; docs/dev/GAME_FLOATS.md). The game's code reproduces the original's order of operations,
  checked with the differential harness on the build with PS2 single-precision rounding. A port's build does sums and products by the processor, with the PS2's bits but for the very largest
  numbers. It is deterministic; a replay or a demo recorded on a PS2 should play out the same, which is no longer promised.

## Portability (decision D21, Angelo 2026-12-17)

The targets after Linux are PS Vita and later 3DS, so:

1. **The core is platform-free**, as above.
2. **A port says how, the core says what.** The painter gets what the GS would do, never how a shader does it. Every GS feature a backend can't do exactly has a documented
   fallback, so a fixed-function backend (3DS texture combiners) can approximate it (`docs/specs/gs_blend.md`).
3. **A memory budget.** Texture decoding is bounded to the area the UVs use, and decoded textures are shared. Stretch target: a fight in 64 MB of assets (the old 3DS), measured.
4. **Asset loading** goes through one cache with explicit lifetimes (per screen, per fight), so a port can
   stream or evict. An optional one-time conversion of the user's disc data into a platform-native cache (under
   `build/` or the user's data directory, never committed) must be possible without engine changes.
5. **Fixed timestep.** Game logic runs at the original's 60 Hz tick, independent of the render rate; rendering
   tolerates dropped frames.
6. **Audio and video behind interfaces.** The mixer and the FMV player hand decoded PCM and RGBA frames to the
   platform layer. FFmpeg stays an optional backend (D14); a lighter pre-converted format must stay possible.
