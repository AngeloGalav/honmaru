# Architecture

The engine follows GT3 Revisited's architecture (`THIRD-PARTY-NOTICES.md`, `docs/PLAN-2026-12-02.md` §3).
`src/base/`, `src/disc/`, `src/vfs/`, `src/input/`, `src/audio/` and the `app/` skeleton exist (J1–J2); the
rest is the target, updated as modules land.

```
            ┌──────────────────────────── app/ ─────────────────────────────┐
            │ SDL3 callback main · screen stack · asset browser · settings  │
            │ game menus · fight · modes · practice · tools                 │
            └───────┬───────────────┬───────────────┬───────────────┬───────┘
                    │               │               │               │
              input/            audio/          formats/          vfs/
     virtual DualShock 2,    SDL audio streams, textures (GS     mods over
     bindings, devices       SPU2-style mixer   memory model),   DATA.BIN
                                                models, motion,     │
                                                sound banks       disc/
                                                                ISO9660, disc id,
                                                                SLUS_203.28, DATA.BIN
                                                                    │
                                                                 base/
                                       logging, files, INI, bytes, PS2 float semantics
```

## Principles (from GT3 Revisited)

- **No game data in the repo, none written to disk.** Assets are read from the user's image on demand.
  Only the developer tools extract, and only to `build/` when asked.
- **Everything through the VFS.** Engine code asks for an asset by name or id, never "the disc", so mods can
  override anything.
- **The game sees a DualShock 2.** Engine logic reads pad state exactly as the original reads the pad.
  Remapping and modern features live in `input/`.
- **Decode through hardware models where the data depends on them.** PS2 textures only make sense through GS
  memory (CLUT layouts, swizzles). VU-generated geometry is modelled the same way where needed.
- **SDL3 is the only platform layer.** Windowing, input, audio, files. Rendering goes through SDL_GPU (Vulkan,
  Metal), with an **OpenGL ES 3.0** path. The GLES path is also the PS Vita route (vitaGL) for later targets.
- **The fight core is exact.** The game tick (moves, hits, damage, juggles, AI) reproduces the original's order
  of operations and PS2 single-precision rounding (`src/base/ee_float.h`), checked step by step with the
  differential harness. It is deterministic, so replays and the attract demos play out as on the PS2.

## Modules

| Module | Responsibility | Status |
|---|---|---|
| `base/` | bytes, logging, files, INI, PS2 float helpers (`ee_float.h`) | exists (J0) |
| `disc/` | ISO9660, disc identification, `SLUS_203.28`, `DATA.BIN` | exists (J1) |
| `vfs/` | mods layered over `DATA.BIN` | exists (J2, record-level) |
| `formats/` | decoders: textures, models, skeletons, motion, stages, sound banks, text, FMV | J3 |
| `input/` | virtual DualShock 2, bindings, devices | exists (J2, keyboard + SDL gamepad) |
| `audio/` | SDL audio, SPU2-style voice mixer, sequencer | device open (J2); mixer J5 |
| `video/` | MPEG-2 decoder and movie player | J5 |
| `render/`, `scene/` | SDL_GPU device, shaders, character and stage rendering, effects | J3/J5 |
| `fight/` | the exact game tick: characters, moves, hits, rounds, AI | J4 |
| `menu/`, `game/` | menus, game modes, saves | J6 |
| `app/` | screens, main menu, asset browser, developer tools | skeleton (J2): window, loop, screen stack, browser, `--shot` |
