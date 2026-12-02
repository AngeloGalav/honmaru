# Handoff

Current state of the Tekken 4 matching decomp. Update after every significant result; keep earlier entries.

## 2026-12-02 — environment ready, decompilation not started

- Toolchain image `tekken4-dd:local` (decompdecomp `v1.0.14-rr.1`) builds. `decomp setup` installed m2c,
  decomp-permuter, objdiff-cli and the MCP gateway into `data/home`. mupenRE (N64 only) fails to build,
  which doesn't matter for PS2.
- Server: `docker/serve.sh start` (127.0.0.1:6464). MCP from the host was verified end to end: initialize,
  tools/list and `project_info` work over curl, and opencode (`halogen-qwen3.8-flash-next`) called
  `project_info` successfully. A wrong token is rejected (`invalid API token`).
- Smoke-test project `demo-quest-64` (the N64 demo ROM bundled with the app) is imported, and the current
  `opencode.json` connection points to it. Replace it with `docker/mcp-connect.sh <tekken4-slug>` after import.
- The user's disc image is in `game/`: `SLUS-20328 (1.00).iso` (NTSC-U, v1.00), SHA-256 `b905a1f7f60e9f43fc2b845774298bd262976a798932aac7cbf85386d5510c65`. Mind the spaces and
  parentheses in the name and quote it.
- **Not done:** nothing is imported, the compiler is unknown, and no PS2
  compiler has been tested in this image.

## 2026-12-02 — plan written

- `docs/PLAN-2026-12-02.md`: verified facts on `SLUS_203.28` (stripped, no `.comment`, g++ 2.9x RTTI, SDK
  2.3.4–2.4.3, 18 VU overlays, 26.9 MiB `.bss`, assets in one 2.6 GB `DATA.BIN`), the hybrid
  decomp + recompilation strategy, milestones J0–J9, and decisions D1–D7, **all open**.
- Current milestone: **J0**.

## 2026-12-02 — direction decided: static recompilation, Linux x86 first

- Angelo: the goal is a **recompilation to C** (C-style C++ accepted) like today's recomp projects, **not a
  decompilation**. Hybrid (native overrides) yes. **Linux x86 first**, everything kept easy to bring to Vita.
  Recorded as D1, D2 and D8 in the plan's §7, and the plan was rewritten around PS2Recomp
  (`main` @ `ccc1655f4fe015b1615eb1a5d63e15acf6d69561`, GPL-3.0, emits C-style C++20).
- decompdecomp stays as a supporting tool (its skill was rewritten accordingly).
- Open: D3 licence (before J2), D4 reference emulator (before J3), D5, D7. Assumed x86-64 for "x86" (D2).
- Current milestone: **J0 — recomp tooling** (not started).

**Next step:** J0. Write `docker/recomp.Dockerfile` with PS2Recomp pinned to the commit above and build it in
Docker. Produce a function map for `SLUS_203.28`: Ghidra headless with PS2Recomp's `ExportPS2Functions.java`,
cross-checked against a decompdecomp import (skill §1). Then run a whole-ELF recompilation and list the
unhandled instructions.

## 2026-12-02 — direction changed: native reimplementation, exactly as GT3 Revisited

- Angelo: "Basiamoci esattamente su come hanno fatto loro" (GT3 Revisited, MIT). Recorded as **D1 (final)** and
  **D8** in the plan's §7. The plan, `AGENTS.md`, the skills and the docs were rewritten. PS2Recomp is dropped.
  decompdecomp stays as a reading aid. Its output is decompiler output and `data/` is now gitignored entirely.
- Copied from GT3 Revisited (commit `c4e696c`), listed in `THIRD-PARTY-NOTICES.md` with its MIT licence:
  - `tools/re/` (now reads the boot ELF from the ISO through `SYSTEM.CNF`);
  - `tools/check_program_code.py`;
  - `tools/diffharness/` (the interpreter; the loader `program.cpp` is new);
  - `src/base/bytes.h`, `src/base/ee_float.{h,cpp}`.
- New: `docker/dev.Dockerfile` + `docker/dev.sh` (image `tekken4-dev:local`: g++ 13, CMake, Ninja, rabbitizer),
  top-level `CMakeLists.txt`, the docs `REVERSE_ENGINEERING.md`, `ARCHITECTURE.md`, `FORMATS.md`,
  `dev/RE_TOOLKIT.md`, `dev/DIFF_HARNESS.md`, `specs/`, `behaviour/`, the skill `t4r-research`, `README.md`,
  `CONTRIBUTING.md`.
- **Verified:**
  - `docker/dev.sh python3 -I tools/re/analyze.py "/game/SLUS-20328 (1.00).iso" build/re`:
    - 4,753 functions (4,083 with FDEs), 44,772 refs, 1,525 strings;
    - gp `0x0035CB70`, bss `0x00357780–0x01E3E804`;
    - 18 RTTI types, of which only 5 are game classes (`HiFilm*Mode`).
  - `t4r_diffharness --selftest`: 34 passed, 0 failed.
  - `t4r_diffharness <iso> --probe build/re/functions.tsv`: the program loads from the ISO, and 1,614 of 1,911 leaf functions return.
  - `tools/check_program_code.py --self-test` passes. The repo scan against the ISO exits 0.
- Nothing is committed yet.
- Current milestone: **J0 — research tooling**. Done: the toolkit, the interpreter, the checker and the dev image.

**Next step:** finish J0.
1. Set up Ghidra headless in Docker with `ghidra-emotionengine-reloaded`, importing `SLUS_203.28` plus `build/re/symbols.txt`, with the project outside the repo.
2. ~~Pre-commit hook~~ done (see below).
3. Extend the SDK signatures to `libmpeg`/`libipu`/SDK 2.4.
4. Then J1: find the `DATA.BIN` reader from `sceCdRead` callers.

## 2026-12-02 — pre-commit hook added

- Angelo approved (D10). `.githooks/pre-commit` runs `tools/check_program_code.py` against the disc
  (`$T4R_DISC` or the first `game/*.iso`) and builds and runs `t4r_diffharness --selftest`, all through
  `docker/dev.sh`. It refuses the commit when there is no disc. Enabled here with `git config core.hooksPath .githooks`.
- **Verified:** running the hook by hand exits 0 (checker clean, 34 passed, 0 failed).

## 2026-12-02 — J0 done: Ghidra headless, CI, SDK labelling

- **Ghidra:**
  - `docker/ghidra.Dockerfile` (`tekken4-ghidra:local`): Ghidra 12.2 on Temurin JDK 25 (Ghidra 12.2 needs Java
    25), with ghidra-emotionengine-reloaded v2.1.39. Both downloads are pinned by SHA-256, and the Sleigh
    spec is compiled at build time.
  - `docker/ghidra.sh import|decompile|xrefs|info` with our scripts `tools/ghidra/scripts/T4*.java`.
  - **Verified:** import plus analysis takes about 30 s and gives 4,753 imported functions (4,782 after
    analysis). `decompile` takes about 3 s per call. `xrefs` works. Doc: `docs/dev/GHIDRA.md`.
- **SDK labelling** (`tools/re/t4re/sdk.py`, `analysis.py`):
  - New evidence: hardware register accesses (IPU / DMA / GS), libmpeg's messages, and the SDK block
    `0x0027FF80–0x002A1744` (no FDEs).
  - **Verified:** "game" went from 4,502 to 4,003 functions. Labels now: libmpeg 87, libgcc 94, sdk (library
    unknown) 304. At most 43 functions (1.1 %) may be library code counted as game.
- **Checks:**
  - `tools/check_tree.py` is a new disc-free guard. It rejects tracked or staged files under `game/`, `data/` or
    `build/`, disc and binary file types, files over 1 MiB, and decompiler fingerprints (Ghidra `FUN_`/`DAT_`,
    `undefinedN`, `param_N`, `uVarN`…, m2c markers).
    **Verified:** it catches a test file of Ghidra-style C (exit 3), and the current tree is clean.
  - The pre-commit hook now runs `check_tree.py`, then `check_program_code.py`, then the build and self-tests.
    **Verified:** exit 0.
  - `.github/workflows/ci.yml` runs the disc-free checks in the dev image. **Not yet run on GitHub**, because
    nothing is pushed.
- `AGENTS.md` has a new section, "Working autonomously": what the agent does without asking and what it
  still asks. The skill `t4r-research` uses Ghidra. New: `docs/dev/TESTING.md`.
- Current milestone: **J1 — disc and `DATA.BIN`**.

**Next step (J1):**
1. Find the `DATA.BIN` reader. Start from the `libcdvd` functions in `build/re/sdk_functions.tsv` (`sceCdRead`
   and its neighbours). Follow `docker/ghidra.sh xrefs` up to the game code that opens `DATA.BIN`. The string
   `TEKKEN/DATA.BIN` or `DATA.BIN` in `build/re/strings.tsv` is the other way in.
2. From the reader, write down how an entry is located (table of contents, offsets in sectors, sizes,
   compression) in `docs/formats/data_bin.md`, as facts with addresses.
3. Check it against the file itself (a scratch script in Docker, output to `build/`).
4. Implement `src/disc/` (ISO9660, disc id, `DATA.BIN` reader) and `t4tool info/ls/extract`. Add unit tests that
   read the disc from `T4R_DISC` and skip without it.

## 2026-12-02 — agent may commit and push

- Angelo: the agent may commit and push whenever it wants (D11). `AGENTS.md` "Working autonomously" updated:
  the hook must pass, and force-pushes, history rewrites, remote deletions and releases still need Angelo.
- Angelo: the agent signs its commits as **Qwen Flash Next** (D7): a `Co-Authored-By` trailer, and the
  author stays the repo's git identity. Format in `AGENTS.md`.
