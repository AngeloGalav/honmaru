# Reverse-engineering workflow

Method and rules adapted from GT3 Revisited's (`THIRD-PARTY-NOTICES.md`).

## Ground rules

Tekken 4 Reimplementation (T4R) is an independent reimplementation written from documented behaviour (file
formats and behavioural specifications) and verified against the original's observable behaviour. It contains
no original code, data or assets. Game content is read from the player's own disc at runtime.

1. **Never commit original code** in any form: no disassembly, no decompiler output (Ghidra, m2c,
   decompdecomp), and no code transcribed from either. `tools/check_program_code.py` flags instruction words of
   the program found in the tree. The pre-commit hook runs it ([dev/TESTING.md](dev/TESTING.md)).
2. Record *what* the game does (formats, algorithms, constants, behaviour) in `docs/` or an issue, then
   implement from that description.
3. Facts are fine to record: file layouts, constants, table values, observed behaviour and the original
   program's addresses.
4. Never commit game files or extracted assets, including test fixtures. Tests that need real data load them
   from the user's disc at test time and skip when no disc is configured (`T4R_DISC=/path/to/image.iso`).

## Reference program (verified, `docs/PLAN-2026-12-02.md` §1)

NTSC-U `SLUS-20328`, version 1.00. Disc SHA-256
`b905a1f7f60e9f43fc2b845774298bd262976a798932aac7cbf85386d5510c65`, boot ELF `SLUS_203.28`, SHA-256
`b63a0683c83dfd48dabc899372d5eb0207726296bc6620a99b41c14bf3509ea3`. Addresses in docs and specs are this
program's unless marked.

## Specifications

Behavioural specifications written from this process (facts only) live in `docs/specs/`, one per system
(fight core, motion, collision/hits, input, AI, camera, rendering/presentation, sound, menus, modes, saves).
They cite the original program's addresses. Player-facing summaries live in `docs/behaviour/`.
Implementations follow the specs and note any deviation.

## Analysis toolkit

`tools/re/` analyses the program straight from the disc image. It finds function bounds (with `.eh_frame`),
the GCC 2.9x RTTI class hierarchy and vtables, SDK library labels, string cross-references, and produces an
annotated disassembly and a symbol file. Run it in Docker; output goes to `build/` (gitignored), never into the
tree. See [dev/RE_TOOLKIT.md](dev/RE_TOOLKIT.md).

## Getting the program into Ghidra

Ghidra 12.2 runs headless in Docker with the `ghidra-emotionengine-reloaded` extension (language
`r5900:LE:32:default`): `docker/ghidra.sh import`, then `docker/ghidra.sh decompile|xrefs <addr|name>`. The
import applies the toolkit's functions and library labels. See [dev/GHIDRA.md](dev/GHIDRA.md).

Useful first steps (verified with the toolkit on 2026-12-02):

- **RTTI:** only 18 types. 13 are the g++ runtime's own. The game's are the 5 `HiFilm*Mode` classes (replay
  modes, 8–17 virtual slots). **The game code is essentially C.** Expect structs and function tables, not class
  hierarchies.
- **Library code:** the Sony SDK (`libkernl 2430`, `libgraph 2347`, `libdma 2400`, `libpkt 2400`,
  `libpad 2410`, `libcdvd 2420`, `libmc 2430`, `libmpeg 2420`, `libipu 2400`, `libscf 2400`). The toolkit labels
  750 functions as library or runtime: the SDK block `0x0027FF80–0x002A1744` (no FDEs), then the runtime
  region. `libmpeg`/`libipu` are recognised from IPU register accesses ([dev/RE_TOOLKIT.md](dev/RE_TOOLKIT.md)).
- **File loads:** all assets are in `TEKKEN/DATA.BIN` (2.6 GB, one archive). Find its reader through `libcdvd`
  callers (`sceCdRead`), then its table of contents. That is the fastest way into the formats.

## Ghidra, decompdecomp and m2c

Ghidra's C (`docker/ghidra.sh decompile`) is decompiler output under rule 1, like m2c's. The decompdecomp server (`docker/serve.sh`, skill `tekken4-decomp`) is an **analysis aid**: m2c drafts,
callers, struct guesses. Its C output is decompiler output (rule 1). Read it, write the facts down, and never
copy it into `src/` or `docs/`. Its project folder (`data/`) is gitignored entirely.

## Asset research loop

1. List and extract (to `build/`) the `DATA.BIN` entries of interest with the disc tool (`t4tool`, plan J1).
2. Compare entries of the same kind to separate headers, counts, offsets and data.
3. Confirm with the loader in Ghidra.
4. Implement a decoder in `src/formats/`, expose it in the asset browser, and document the layout in
   `docs/FORMATS.md`.

## Behavioural verification

`tools/diffharness` runs single original functions, up to whole game ticks, in a minimal R5900 interpreter from
the user's own `SLUS_203.28`, and compares their outputs with the reimplementation
([dev/DIFF_HARNESS.md](dev/DIFF_HARNESS.md)). It is a developer tool, not part of the shipped game, and needs the
user's disc to run. Tests contain only addresses, argument layouts and input generators, never original code or
data.

**The stale-stack contract.** A port must reproduce the guest-frame side effects its machine-code original
left behind, not just the return values and the arguments' memory. Unported callees below a ported routine
read stale stack slots as inputs — typically a prologue register save that a later callee loads back as a
float (`swc1 f21, 0x28(sp)` … `lwc1 f15, 0xB8(sp)`). If the port skips the save, the consumer reads whatever
the test harness left there (often 0) and diverges — a divide-by-zero NaN deep in the camera chain was the
symptom in `0x216928`'s family, see `docs/specs/camera_shot_select.md` §7.1). Two consequences: a diff test
must restore the **full** RAM (stack included, zeroed) between the original and the port run, or the port
silently inherits the original run's dirty stack; and a "stale stack" note in a spec is a contract to
reproduce, not noise to ignore.
