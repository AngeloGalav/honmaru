# Handoff

Current state of the Tekken 4 matching decomp. Update after every significant result; keep earlier entries.

## 2026-12-24: the freeze as a fight starts, and the title's film

- **The first poses are sampled when they are read** (`first_pose`, `docs/specs/round_start.md`): the original samples them all in one frame, up to 3,805 in the states looked at. Each is only marked now; the mark holds the mode, and the pose hangs on nothing else but motion and frame.
  **Verified**: test `first_poses`, the whole table against the original, 0 of 1.4 million words off (practice_mode, story_battle, mid_fight, ko_match1). Four fights played both ways (`play --poses-now`, 2,216 to 2,562 frames compared): picture, sound and count of primitives the same in every frame;
  at the end only marked poses, the decoder's work area (0x2D96A0) and the stack differ. In the story's fight 3,473 of 3,805 were never read.
- **Materials read their texels tile by tile** (`Images::read`): 30 million instructions of that frame were divisions. 42 pictures of six stages are the same to the byte.
- That frame, ARM instructions counted: about 670 million, then 147, now 80. **Left** in it: the stage's meshes and materials, made at once. **Unknown**: the time on a real Vita.
- **A painter may take pictures in blocks** (`Painter::blocks`, `gs::Texture::blocks`, BC1), and `BackdropVideo::know` keeps one set for each stream: the title's film is 640 by 448 and was decoded in the game's thread, 33 of the title's 37 million instructions a frame; with the packer's blocks 1.5 in all.
  A little off the original, 37.6 to 37.9 dB. The PC's painter takes none and draws as before.
- The full suite on the reads beside the game (the entry below): 1,591 of 1,593 pass, the two that fail are the known ones.

## 2026-12-24: the game's reads can go on beside it

- `Platform::reader()` and `core/game/disc_loads.*` (`docs/specs/loader.md` §4.4): a port with a `Reader` reads the disc on another thread while the game goes on. The PC gives none and is as before.
- Why: on the character select each move of the cursor reads 1.35 to 1.6 MB, which stood in the way of the game thread (150 to 280 ms on the Vita, from its log); the VS screen loads through the same routine.
- `verify`'s sum over a loaded file looks at the bounds once instead of at every word.
- **Verified** (PC, honmaru-vita's `view` and `play` with `LOADS=n`, reads n polls late): the select with quick moves, the VS screen and the fight come up right with reads 5, 12 and 40 polls late;
  quick moves that take reads back never make the game wait for one. With reads over at once, eleven pictures are the same to the byte as without a `Reader`.
- **Unknown**: the gain on a real Vita, not tried yet.

## 2026-12-24: the cheaper exact maths of `speed/core` merged

- `speed/core` up to `8140b1d`: `core/base/{certain,memo}.h`, `core/fight/real.h`, floats for the picture only (`docs/dev/PICTURE_FLOATS.md`).
- **Verified** on the merged core: the full differential suite, 1,593 jobs, 1,591 pass; the two that fail are the known ones (`record_scan` and `mode4_challenger`, practice_mode).
  `t4r_picture_diff` on stages 0, 3 and 9, 1,000 frames each: no other memory word, the same sound. Pictures of six stages differ clearly in 16 pixels at most.
- The fight on stage 0 (`--kind 1 --files 9,65`) went from 22.2 to 12.4 million ARM instructions a frame (counted, not timed on a console).

## 2026-12-24: a painter may light, mirror and throw the parts itself

- `Painter::shades` (a part's `MeshShade`) and `Painter::silhouettes`: the parts it takes go to it as meshes, with `MeshPlace::lit`; the rest is placed here as before. The PC's painter takes none and draws as before.
- The game cuts a triangle near the eye first and mirrors at the corners the cut leaves: such a part stays here (`cut_before_shade`), or its reflection would be another one (**verified**, PC: the floors of stages 0 and 11).
- Moving meshes that are lit (62 triangles a frame) and looks 4, 5, 6, 8 and 9 are still placed here.

## 2026-12-24: things of two bones can go to a chip as meshes

- `Geometry::marked` offers a painter the lit things of two bones a corner (`Mesh::pairs` 1); their bones are in `MeshPlace::joints` and go to the GS's coordinates by themselves, so `clip` is the identity. Silhouettes (2) are still placed here.
  The PC's painter takes no meshes and draws as before.
- **For the game thread's speed**: the demo's fight on stage 0 (`--kind 1 --files 9,65`, frames 800 to 820) has 29 million ARM instructions a frame, `ee::v4::rows` 4.4 of them; the story's fight measured before has 16.

## 2026-12-24: timers for the models' way through the GS

- `T4R_PROBES` has four more parts: whole meshes, what is placed here, shapes, and the end's rest. On the Vita some 45 of the GS thread's 57 ms were in no part. Without `T4R_PROBES` nothing changes; eight pictures of two fights are the same (**verified**, PC).
- Another agent works on the game thread's speed on `speed/core` (`../tekken4-decomp-speed`).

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

## 2026-12-02 — first push; CI green

- J0 tooling and docs committed (`b2ea304..d5062d7`) and pushed to `origin main`.
- **Verified:** the first GitHub Actions run of `.github/workflows/ci.yml` passed (run 46902027580).
- `docker/dev.sh python3 -I tools/re/analyze.py "/game/SLUS-20328 (1.00).iso" build/re` re-run: same numbers
  as before (4,753 functions, 44,772 refs, 1,525 strings).

## 2026-12-02 — J1: DATA.BIN decoded (format doc + `src/disc/` + `t4tool`)

- **The archive has no internal index.** The index is 1,121 records of 16 bytes in the program at
  `0x00313390` (sentinel at `0x00313380`): `{u32 lba from DATA.BIN start, u32 size, u32 check, u16 id_lo,
  u16 id_hi}`. A file's first `min(size/4, 1024)` words are stored as `w' = (id_hi − 1) − w` (self-inverse;
  the game's loop at `0x00215008` writes `*p = ~*p + id_hi`); the rest is plain; `id_hi == 0xFFFF` means
  stored raw. `check` = 32-bit sum of the decoded whole words. Full doc: `docs/formats/data_bin.md`.
- **Verified** (scratch scripts in `build/`): `scratch_index.py` → 1,121 records, `id_lo == i+1` for all,
  663 non-empty / 458 empty / 346 raw, contiguous with no gaps or overlaps, ending at sector 1,316,180 =
  the file size. `scratch_checksum.py` → **ok=663 fail=0 empty=458** (every non-empty record decodes and
  passes its checksum). Reads go through SIF RPC cmd `0x200` (`fn_00223360`, client `0x1CCA440`) at absolute
  sectors 401+lba; the read thread is `fn_00214CB8`; the kind resolver is `fn_00196F98` + a 71-row table at
  `0x309760`. Videos (records 47–74, 2,104,741,888 B) are raw MPEG-2 (`00 00 01 B3`); records 276–278 are
  music streams; `TIM2` at 243–248; `CHRTK4` inside fighter records (e.g. rec 873 at +0x2190).
  Prior art that pointed here: quanalabs QL-0014 (CC BY 4.0), credited in the doc; all facts re-derived here.
- **Implemented:** `src/disc/` (`t4r_disc`: ISO9660, ELF mapper, DATA.BIN index/decode/checksum, `Disc`) and
  `t4tool info|ls|extract` (`tools/t4tool/`). Unit tests `tools/disc_tests/` read `$T4R_DISC` and skip
  without it.
- **Verified:** `T4R_DISC=… build/dev/t4r_disc_tests` → `checksum: 627 records verified, 0 bad`,
  `17 passed, 0 failed`; without `T4R_DISC` → `SKIP: T4R_DISC not set (4 synthetic checks passed)`.
  `t4tool info` prints the layout and `index: 1121 records, 663 non-empty, 346 raw; contiguous=yes ends at
  sector 1316180`. `t4tool ls` type guesses: 27 mpeg2, 33 tim2, 3 stream, 107 blocks, 493 data.
  `t4tool extract … 19` → `size=480392 sha256=71b0cbdc…` `checksum OK`.
- J1 criteria met: `ls` lists every entry with a type guess and size; `extract` round-trips with sizes and
  hashes in `build/`; tests skip without a disc.

**Next step:** J2 (engine skeleton on SDL3) per the plan; or start J3 format research from the decoded
records (TIM2 textures and `CHRTK4` chunks are the nearest). The kind→record resolver semantics at
`0x309760` and records 0 / 1120 are still open (listed in `docs/formats/data_bin.md`).

## 2026-12-02 — J2: engine skeleton on SDL3 (`t4r`, asset browser, `--shot`)

- **Dev image:** SDL3 built from source in `docker/dev.Dockerfile`, pinned `release-3.4.22`, static,
  X11/Wayland off with `SDL_UNIX_CONSOLE_BUILD=ON` (SDL's documented no-display switch); the dummy
  video/audio drivers make the engine run headless in Docker and CI. **Verified:** image builds;
  `find_package(SDL3)` works from `/usr/local`.
- **Implemented:** `t4r_engine` + `t4r` (`src/app/` SDL window, main loop, screen stack, 8×8-font
  framebuffer, zlib PNG writer; `src/vfs/` record VFS with `rec<N>.bin` mod shadowing; `src/input/`
  virtual DualShock 2 from keyboard + SDL gamepad; `src/audio/` SDL audio stream, silence until J5).
  The asset browser lists the 663 non-empty records with type guesses, scrolls, shows a hex+ASCII
  decoded head, and verifies the selected record's checksum (Start). Keys: arrows move, Enter checksum,
  Esc quit. `--shot out.png` renders one frame headless; `--frames N` smoke-tests the loop.
  `src/app/font8x8.h` is generated from public-domain font8x8 (notices added).
- **Verified:** `SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy t4r <iso> --shot build/shot.png` →
  `wrote build/shot.png (1280x720)`, a valid PNG showing the browser with 663 records and the decoded
  head of record 0; `--frames 5` exits cleanly (`LOOP-OK`). Full check suite green: tree guard 0 findings
  (87 files), code checker self-test, `t4r_disc_tests` 17 passed / 627 checksums, diffharness 34/34.
  CI gained a `t4r_disc_tests` step (skips without a disc).
- J2 criteria met: `t4r <iso> --screen browser` opens (dummy driver headless), `--shot` writes a PNG,
  builds in Docker from a clean checkout (CI).

**Next step:** J3 (assets) — start from the TIM2 textures (records 243–248) and the `CHRTK4` chunk
container (fighter records), each getting a format doc; J4 research (game tick entry, input buffer) can
run in parallel.

## 2026-12-02 — J3 start: the archive's compression is decoded (Namco LZ77)

- **Verified:** the game's routine `fn @ 0x00197CC8` is a flag-byte LZ77 (LSB chunks under a stop-sentinel
  bit; BE16 tokens: distance = low 11 bits (0→2048), count = high 5 bits (0→32), overlapping copies).
  Implemented in `src/disc/lz.cpp`; tests: decompresses the IOP driver image embedded in the ELF at
  `0x002E3B00` → 236,096 bytes consuming exactly `0x1C670`, and all **33 FF 'TIM2' texture archives
  (records 243–275) consume exactly to the record end** (rec 243: 52,028 → 77,225 B). `t4r_disc_tests`
  now 27 passed / 0 failed. `t4tool extract` decompresses FF 'TIM2' automatically (`.lz.bin`).
- **Verified:** FF 'TIM2' records are `{0xFF, "TIM2", 04 00 01, LZ stream}` — not standard TIM2 (`TIDP`
  appears nowhere in the game or the payload). Decompressed payload: identical 44-byte header across all
  33 (`00*9 a0 2d 2d 00 00 04 00 01 29 70 00 30 00 30 00 …`), then texture-like data (entropy ≈ 6.1).
- Open: a few matches near each stream's start read before the output start (≤ 7 matches, < 100 bytes,
  same pattern everywhere) — modeled as zeros; revisit with the container spec. The FF 'TIM2' container
  header and the block-directory container (`fn_00257D48`, 386 records) still need their loader specs.
- Note: commit `67fbb84`'s message got mangled by a heredoc quoting slip (content is fine; history was
  not rewritten).

**Next step:** find the game's FF 'TIM2' loader (who decompresses records 243–275 and parses the
decompressed header) and spec the texture container; then render one texture in the browser.

## 2026-12-02 — J3: block-directory container speced (386 records)

- **Verified** (`build/scratch_blockdir2.py`): the container used by 386 records is `u32 count` (1..64)
  then `count × {u32 offset, u32 size}` at bytes `8i+4 / 8i+8`, offsets from the record base (matches
  the game's accessor `fn @ 0x00257D48`). All 386 records: every block in-file, all contiguous.
- Implemented `block_dir_parse` in `src/disc/data_bin.{h,cpp}` (accepts a truncated head + record size),
  `t4tool blocks <iso> <rec>`, and tests (synthetic + all-386 disc pass): `t4r_disc_tests` now
  **34 passed / 0 failed** with the disc, 15 without. `t4tool ls` type guess now uses the real parser.
- Also learned: the kind-dispatch machine is `fn @ 0x00202D78` (switch on request kind at +2); kind 0x19
  (characters) decompresses its slot buffer with the LZ77 and parses a 0x1a0-byte header via
  `fn @ 0x0019FA08` (block refs via `fn_00257D48`, GS VRAM address fixups with 0x4000/0x8000 flag bits).
  Slot staging buffers: `0x0071E300 + slot * 0x21980` (`fn @ 0x00205FA0`).

**Next step:** spec the character container (0x1a0 header fields via `fn_0019FA08`) and the FF 'TIM2'
texture container; render one texture in the browser.

## 2026-12-02 — J3: TIM2 texture container decoded — textures render in the browser

- **Verified** (`docs/formats/tim2.md`, `src/disc/tim2.cpp`): the "TIM2" container is Tekken 4's own
  layout (not SDK TIM2 — `TIDP` appears nowhere): `"TIM2"` + version 4 + u16 count, then size-prefixed
  sections (the game's walk is `fn @ 0x001EE2D0`). Each section: `u32 size = 16+data+clut+32`,
  `u32 clut_size`, `u32 data_size = round16(w·h·bpp/8)`, u16 clut count, format bytes (psm 4 = 4bpp
  high-nibble-first, 5 = 8bpp), u16 w/h; then **linear** (unswizzled) indexed pixels, RGBA32 CLUT, 32B tail.
- **Verified:** the FF 'TIM2' records are LZ77 **from byte 0** — the first flag `0xFF` emits the 7-byte
  container header as literals — so decompressing from 0 yields a complete 1-image container. All 33
  decode and their image 0 renders (rec 243: 248×307 8bpp character face; rec 1 block 0: 360×671 4bpp
  font atlas; both visually checked). `t4r_disc_tests` now **43 passed / 0 failed**.
- Tools: `t4tool tex <iso> <rec> [image]` writes PNGs (handles blockdir records: block 0); the browser
  shows a scaled preview of image 0 for any record holding a TIM2 container (`--select <rec>` for
  headless shots). PNG writer moved to a `t4r_png` lib shared by engine and t4tool.
- Also verified: the character-header pointer fixup model (`target = buf + field + 0x1a0`) holds for all
  28 pointer fields on recs 281/285 (`build/scratch_char_hdr.py`).

**Next step:** spec the character container (`fn @ 0x0019FA08`: the 0x1a0 header, its sections, and the
`CHRTK4` chunks inside records 276–894); then the `d5`/kind-0x19 staging flow and GS VRAM model (J4).

## 2026-12-02 — J3: first look at the character container (records 276–894)

- **Verified** (`build/scratch_chrt2.py`, `build/scratch_chrt3.py`): 110 records contain `CHRTK4`
  (decoded). A fighter record is a **blockdir of 17 blocks** (rec 321: 975,424 B): blk0 = 186,880 B
  header block (`01 00 00 00 00 00 00 40 ee ee …`), blk3 = a **`CHRTK4` chunk container** (368 KB,
  header `"CHRTK4 \0" + "  0.003\0" + build date "Jul 24 00:34:08 2001"`, zeros to +0x60, then counts
  `0x6f`/`0x11` and float fields at +0x68), blk6 = 82,400 B, blk9 = a small `CHRTK4  0.002` (736 B),
  blk13–15 small tables, blk16 = 336 KB. Paired records share a build stamp (321/322 same character?).
- The d5 streams (279+) are **not** CHRTK4 — they are the kind-0x19 staging format (0x1a0 header, 28
  pointer fields fixed up as `buf + field + 0x1a0`, all verified in range on recs 281/285).
- Chunk-container spec (chunk table, geometry/texture chunks): open, next task.

**Next step:** parse the `CHRTK4` chunk table (blk3 of a fighter record) and identify the geometry,
bone and texture-reference chunks against the game's loaders; then a mesh dump in t4tool.

## 2026-12-02 — J3: CHRTK4 container structure decoded (vertex format still open)

- **Verified** (`docs/formats/chrtk4.md`): the container header (`"CHRTK4 \0"` + version `"  0.003"`
  + build date; counts at +0x64/+0x68; a **2×2×5 pointer table at +0x88** whose nonzero offsets are
  fixed up `+= base` by `fn @ 0x001FFEC8`). Each table entry is `{u32 count, u32 offset}` to a list
  of **16-byte nodes**; the walk is `fn @ 0x002006D8` (`type = u32@node+8 & 0xffffff`, `node+4 +=
  entry` when type > 1).
- Node types (rec 321 blk3 g0: 1×t4 + 9×t0 + 174×t1 + 27×t2): **type 1** = texture entry (GS TEXA
  qword + texture index → `texbuf + idx*0x40`); **type 0** = texture-list header patching the
  following type-1 run; **type 2** = mesh batch: 0x24 header, `count` × **0x2c float vertex
  entries**, `count` × 8 B s16 texture coords (`s → s*4+10`), terminator qword, batch table that
  patches GS CLUT pointers (`+= clut_base`) — the loader writes the computed GS packet size back to
  `node+0`. The 0x2c vertex format is the open question for the mesh dump.
- Fighter record blocks (rec 321): blk0 186,880 B header, blk3 CHRTK4 model, blk6 82,400 B, blk9
  small `CHRTK4 0.002`, blk13–15 tables, blk16 336,112 B — contents open (skeleton/motion?).

**Next step:** crack the 0x2c vertex entry (positions/UVs/weights) against a rendered batch; then
`t4tool model` (mesh + texture refs → glTF).

## 2026-12-02 — J3: browser browses all textures; bone-index finding

- The browser now lists **every TIM2 image across the selected record's blocks** (L1/R1 browse;
  `--select rec[:tex]` for headless shots; verified: rec 1 blk 1 = 96×187 solid font). The record is
  decompressed once per selection.
- CHRTK4 correction (`build/scratch_chrt9.py`): the s16 array after the vertex array holds small
  values (0–20) — **bone indices**, not texture coords (the `s*4+10` patch = matrix slots); the
  terminator is `{0, 0x1400, 0, 0x1400}` on disk (loader writes 0x58d into it); batch counts 9–16,
  skip 3. Vertex weights are likely inside the 0x2c entry. Spec updated.
- The batch region after the terminator interleaves **setup blocks** (`04 04 …` magic, GS TEXA/CLUT
  register qwords) and **16-byte vertex records** `{f32 u, f32 v, u32 vertex_index | 0x8000-last,
  u32 k}` (UVs 0..1, index < n; all batches in rec 321 use n = 144) — the display list carries UVs
  and indexes the 0x2c vertex array. The loader's own 32-B-entry fixup framing does not reconcile
  with this statically (would corrupt UV mantissas) — needs runtime evidence. Spec updated.

**Next step:** runtime evidence (PCSX2 trace or VU0 microcode) for the 0x2c vertex entry and the
fixup framing; then `t4tool model`.


## 2026-12-02 — J3: ran the real CHRTK4 loader in the diff harness — batch framing pinned

- `t4r_diffharness --call` gained `--load file@addr`, `--dump addr:len[@file]` (fixed a
  brace-init heap overflow on the way: `vector{n}` is a one-element list, not n bytes).
- **Verified** by running `fn @ 0x001FFEC8` on the real rec-321 blk3 container (211,611 instrs, no
  trap) and diffing before/after (`build/scratch_diff_blk3.py`, `scratch_patchmap.py`,
  `scratch_n22.py`): node `{f0,f1,f2,f3}` walk keys on `f2` (1 = texture, 2 = batch); texture nodes
  get `f1 → tex_base + texidx*0x40` and CLUT slot `4*texidx+0xa` in `f3`; batch nodes get
  `f1 → base+entry+f1` and **region size/16** into `f0`. Batch region = 0x24 header + n×0x2c
  vertex entries + n×8 B bone indices (`s*4+10`) + display-list segments; records are
  `{f32 u, f32 v, u32 idx, u32 2}` → loader rewrites `idx*4+0x5e`, `2 → 0x2a0`; terminator
  `{0,0x1400,0,0}` → constant `0x654`. Refuted: header+56 CLUT patch, 32-B entry framing,
  `idx|0x8000` flag. 0x2c entry = prebuilt GS vertex packets (3 xyz-like triples + 2 f32, some
  embed XYZF2 qwords) — exact layout open (J4 VU0 microcode). Spec rewritten.

**Next step:** `t4tool model` (batch → glTF preview: triple-0 positions + display-list UVs);
then blk0/6/16 contents.


## 2026-12-02 — J3: `t4tool model` exports glTF; fighter-block survey

- `src/disc/chrtk4` parses the node lists on the raw container (f2-keyed walk; batch regions tile
  between consecutive type-2 targets). `t4tool model <iso> <rec>` writes a glTF (embedded base64
  buffer): positions = vertex-entry triples 0/1, UVs = display-list records. rec 321 → 28 batches,
  3641 entries, 181 tex refs; glTF validates (count*12 == byteLength, aligned views).
- Disc test added: all **110 CHRTK4 containers parse**, rec-321 shape asserted; `t4r_disc_tests`
  now **45 passed / 0 failed**.
- Survey (`build/scratch_texmap3.py`, `scratch_blk016.py`, `scratch_clt.py`): fighter records hold
  **no TIM2** — textures live in the 33 FF-TIM2 records (243–275); `texidx` (max 127–140) indexes
  a TEX buffer filled elsewhere (code not found yet). Fighters carry `CLT\0`+`"TK4002"` containers
  (28/110, 16–25 KB), blk16 = `02 00 00 00` + pointer table (336 KB), blk0 = tagged records
  (tags 0x50–0x53…, high entropy). blk9 tag is `"CHO    \0"`. Spec open questions updated.

**Next step:** blk16 / `CLT` containers (skeleton? motions?) via their loaders; TEX-buffer filling
code; then stage assets. The 0x2c entry internals wait for the VU0 microcode (J4).


## 2026-12-02 — J3: browser shows the character mesh; TEX-buffer allocation found

- **Browser CHRTK4 preview** (`src/app/browser.cpp`): a record with no TIM2 but a `CHRTK4` container
  now previews as a slowly rotating point cloud (one colour per batch). Plotting **all three xyz
  triples** of each 0x2c entry gives a coherent standing humanoid (head, torso, outstretched arms,
  legs) on recs 321 and 351 (`build/shot_rec321.png`, `build/shot_351.png`) — so the 0x2c entry is
  **one triangle (3 xyz) + 2 attribute f32**, not one vertex. `t4r_disc_tests` still 45/0.
- **TEX-buffer allocation** (`fn @ 0x001FFBC8`, called from the loader `fn @ 0x001FFEC8` when path
  slot 0 loads): `nTex = hdr[0x64] + hdr[0x68]` (128 on rec 321) entries of 0x40 B at ctx+0x190, plus
  parallel arrays at ctx+0x18c (nTex·0x90), +0x194 (nTex·0x40), +0x1a0/+0x1a4 (nTex·0xc). The bump
  allocator is `fn @ 0x00213E70(pool,size,id,align)`; the managed-buffer table `fn @ 0x002142D0(n)`
  reads a u32 at vaddr `0x01b3d7a8 + 4n` and returns it `<< 5`. CLUT base = `fn @ 0x00214320(charIdx)`
  = buffer `charIdx+7`.
- **Descriptor table** at container+0xe0 (32 B entries `{i32 idx, 6 f32, u32 0xffffffff}`) filled into
  the TEX arrays by `fn @ 0x001FFD78`; the f32 are UV-transform matrices (values like `0x3fc90fda` =
  π/2). The setup-block TEX0 qwords get `+= clut_base` in their texture/CLUT pointer fields and a
  log2 TW field (from `fn @ 0x002006D8` case 2).
- **blk16** (336 KB) parsed: header `{2,0x20,…}`, count 0x1f at +0x20, then `{off,size}` pairs — a
  0x3a0 float table then **30 pages of 0x2100** (0x2000 sparse 4bpp pixels + 0x100). Likely the pixel
  source; the parser that uploads it to GS VRAM is not yet found (GS memory model = J4).
- The 33 FF-TIM2 records (243–275) are single large portraits (248×307 / 424×241, 8bpp) — face art,
  not body textures.

**Next step:** find the blk16→GS upload (the TEX0 qwords in the display-list setup blocks point at
it); decode one blk16 page to a PNG. Then stage assets. Skeleton/motions (blk0/CLT) and the 0x2c
trailing floats wait for the VU0 microcode (J4).


## 2026-12-02 — J3: CLT palette hunt — colour textures blocked on the GS model (J4)

- `t4tool model` now emits each 0x2c entry as **one triangle** (3641 triangles on rec 321); the
  invalid TEXCOORD_0 accessor (UV count ≠ POSITION count) is dropped (`fe53036`).
- blk16 pages decoded to PNG grayscale: rec 321 page 0 (128×128 4bpp at page+0x100) is a clean ring
  glyph (`build/blk16_p0_a100.png`) — the pixel layout is confirmed. Page size varies per texture
  (rec 345 pages are 0x14c0), so dimensions live in each page's GS setup header (J4).
- **CLT container** (rec 345 blk12, 16 KB): holds the palettes but **not** as linear RGBA8888 rows —
  rendering the whole container as 16-colour rows is mostly noise with a few structured bands
  (`build/clt_rows.png`), i.e. GS-swizzled/interleaved CLUT format. The header (`"CLT\0"` + id +
  `"TK4002\0"` + a section table with offsets like 0x1ec0/0x3db0) is not self-decoding without the
  loader. The CLUT base is a **managed buffer** (`fn @ 0x00214320(charIdx)` → table entry `charIdx+7`)
  filled by the async resource loader / DMA (arena set by `fn @ 0x00214340`), not a simple block copy.
- **Conclusion:** the CLUT→page pairing and the blk16→GS VRAM upload are the **GS memory model (J4)**,
  not a static-parse gap. **D4 (PCSX2) is now agreed** — a GS VRAM/CLUT capture at a known frame will
  crack the swizzle and the texidx→CLUT pairing directly, so this thread resumes with the first capture.

**Next step:** with PCSX2 available (Angelo, incoming), capture GS texture/CLUT memory for one fighter
and match it to blk16 pages + the CLT container to pin the CLUT format and pairing. In parallel, J4
VU0/VU1 microcode study (setup-block TEX0 semantics, 0x2c trailing floats, skinning).


## 2026-12-02 — J3: the 75 `d5` character records are LZ77 streams too

- **Verified** (`build/scratch_d5c.py`): all 75 records starting `D5 00 38 01` (279, 281, …) are the
  same Namco LZ77 **from offset 0**, ending 0–3 bytes before the record end (sector padding);
  decompressed entropy ≈ 3.8, header `00*8 14 00 00 00 …`. `t4r_disc_tests` now **36 passed / 0 failed**.
- `Disc::read_record_decompressed` and `t4tool extract` now handle both LZ containers (FF 'TIM2' @8,
  d5 @0); `Vfs::read_record` returns decompressed bytes, so engine code (and the browser hex pane)
  sees plain data. `t4tool ls` shows `tim2lz` / `d5lz` types.
- Kind dispatch machine noted: `fn @ 0x00202D78` switches on request kind; kind 0x19 (characters)
  decompresses the d5 stream and parses a 0x1a0-byte header (`fn @ 0x0019FA08`) referencing 5 blocks
  of a second record via `fn_00257D48`.

**Next step:** spec the character container (0x1a0 header fields via `fn_0019FA08`) and the FF 'TIM2'
texture container; render one texture in the browser.


## 2026-12-02 — J3: stage records mapped; MAPTK4 container found

- **Verified** (`build/scratch_survey.py`, `build/scratch_stage2.py`): stage asset sets are groups of
  four records (996–999, 1000–1003, …): small `03/07` meta record, `05` blocks record, the stage
  record (1.5–5.1 MB: `LIGHT`/`POS`/`MHO`/`UNDNEW` stamped containers + two `03` sub-blockdirs +
  small blocks), and a raw ~180 KB stream (inferred audio). Full survey in `docs/formats/stage.md`.
- The stage record holds a **MAPTK4** container (`"MAPTK4 \0"` + `"  0.015\0"` + build date) —
  CHRTK4's sibling for stage geometry — and a **tagged container** (`01 00 00 00` header + four
  `{tag,0,off,size/val}` entries 0x50–0x53, same family as char blk0 and the blk16 page headers).
  No TIM2 in stage records; no `MAPTK4`/`LIGHT`/`CLT` literal in the program (blocks addressed by
  index, not tag compare). Stage record table: 25 u32s at vaddr `0x0032d910`, read by
  `fn @ 0x0027D8B0` via the request system (`fn @ 0x0027FC10` → `fn @ 0x00236EB8`).
- The VU microcode study needs a live dump: no VU disassembler in the toolchain, no VU/GIF register
  refs in the CPU disassembly (SDK helpers use computed addresses), and the display-list constants
  (`idx*4+0x5e`, `0x2a0`, `0x654`) fit **VU1 data-memory quad addresses** (inferred). PCSX2's VU
  debugger + VU memory dump will settle this directly.
- **Verified** (`t4r_disc_tests`): whole-disc TIM2 sweep — **339 containers, 1982 images decode,
  0 bad** (every blockdir block or bare root starting `TIM2`, all sections). The 62 `TIM2`+`2DL`
  records are stamped `2DL` containers + multi-section TIM2 atlases (inferred UI art). `05` blocks
  are `{count=5, hdr 0x30, {size,end}×5}` sub-block dirs. Tests now **46 passed / 0 failed**.

**Next step:** with PCSX2 (Angelo, incoming): follow `docs/dev/PCSX2_CAPTURE.md` (save state in a
fight + screenshot) → dump VU0/VU1 memory + GS VRAM/CLUT at a known frame → pin the CLUT swizzle,
the texidx→CLUT pairing, and the display-list semantics. Static fallback: find the MAPTK4/tagged-
container loader via the request-kind switch (`fn @ 0x00202D78`).

## 2026-12-02 — D4: PCSX2 reference captures working (keyboard unblocked, GS dump parsed)

- **Keyboard works** after `set_input_focus` on the Tekken window (XTEST keycode send; the earlier
  "dead keyboard" was focus-only). `build/k.py Return K Down` sends keys; F1 savestate, F8 screenshot,
  Shift+F8 GS dump all fire. vpad Cross/Start also confirmed reaching the game (mode select reached).
- **Captured during the attract demo fight** (full 3D render): save state
  `~/.config/PCSX2/sstates/SLUS-20328 (833FE0A4).01.p2s` (19.4 MB), GS dump `snaps/*.gs.zst`,
  screenshots. Copies + extracts in `build/pcsx2_dump/` (gitignored).
- `tools/pcsx2_state/p2s.py` (list/blocks/raw) verified on the real state: `eeMemory.bin` 32 MB,
  `vu0/vu1Memory.bin`, `vu0/vu1MicroMem.bin`, `GS.bin` = 0x1FD register prefix + 4 MB VRAM,
  `Screenshot.png`. Python 3.14 `zipfile` reads the zstd (method 93) entries natively.
- `tools/pcsx2_state/gsdump.py` parses the .gs format (PCSX2 GSDump.cpp/h):
  `[0xFFFFFFFF][hdr][serial][RGBA screenshot][GS freeze][GSPrivRegSet 0x2000]` then records
  `0=transfer(path,size,data) 2=fifo 3=vsync(regs,field)`. Freeze prefix = GSState::Freeze order
  (PRIM…TRXREG, CTXT1/2 ×12 regs, m_v, m_tr) — `regs` command decodes live TEX0/TEX2/FRAME/ZBUF.
  This capture: TEX0_2 = **PSMT4 128×256 TBP0=0x2300 TBW=2 CBP=0x2340 CPSM=CT32 CLD=1**;
  TEX0_1 = PSMT8 128×1024; FRAME FBP=0 FBW=10 CT32; ZBUF PSMZ16S. 8545 PATH3 transfers, 4 vsyncs.
- `tools/pcsx2_state/vram.py`: GS swizzle addressor ported from PCSX2 GSTables.cpp tables
  (block/col tables for CT32/T8/T4), `byte = base + page*8192 + block*256 + col*bpp`.
- **Verified against the capture**: the game HOST-uploads **16-colour RGBA32 CLUTs verbatim from the
  disc** (five 8×2 CT32 uploads/frame; their 64-byte payloads found byte-identical in the ISO at
  0x2820250/0x28203e0/0x2821650/0x2821b40/0x2822270 — a CLUT cluster), and **PSMT4 texture pages
  verbatim** (a 64-byte probe from the 360×671 upload matches ISO 0x2604120). So blk16 pages and
  CLUTs need no transform between disc and GS — the texidx→CLUT slot rule (`4*texidx+0xa`,
  docs/formats/chrtk4.md) is the pairing, and the CLUT bytes are RGBA32.
- **Caveat (inferred)**: with the Vulkan hardware renderer the freeze's 4 MB VRAM block is NOT a
  faithful VRAM copy (framebuffer region all-zero; upload payloads not locatable at DBP×16 or
  ×256). The register prefix and transfer payloads are good; for a true VRAM capture switch PCSX2
  to the software renderer and re-dump. The GS.bin VRAM offset used: `GS.bin[0x1FD:]`.
- No disc pointer (abs or DATA.BIN-relative u32) references the CLUT cluster — pairing is by
  index/structure, consistent with the loader-rewritten CLUT slot.

**Next step:** disassemble `vu1MicroMem.bin` (VU1 microcode now in hand); find the 64-B TEX buffer
(ctx+0x190) entries in `eeMemory.bin` to see the runtime texidx→(page,CLUT) table; optionally
re-capture with the software renderer for exact VRAM. Then MAPTK4 payload decode and J4.

**Follow-up (same day):** CLUT slot rule tied to the capture: slot `4*texidx+0xa` → VRAM DBP
`0x3b6c+slot`, CLUTs are RGBA32 verbatim disc→RAM→VRAM (docs/formats/chrtk4.md §CLUT facts).
Runtime texture table found at EE `0x00124400` stride 0x150 (fields open).

## 2026-12-03 — GS memory model byte-exact (swizzle + save-state VRAM base verified)

- **Save-state `GS.bin` VRAM starts at file offset `0x1A9`**, not `0x1FD` (the block is version +
  register prefix + 4 MB VRAM + a 0x54-byte register suffix). `gsdump.gsbin_vram()` carves it.
  Proof: every upload reconstructs at `DBP*256` exactly from `0x1A9`; from `0x1FD` every CLUT sat at
  a constant −0x54.
- **`tools/pcsx2_state/vram.py` rewritten** as an exact port of PCSX2's `GSOffset`
  (`pixelAddressZeroXRaw` + `PAHelper`, GSTables.cpp tables): `pa4` (half-byte units, nibble = `pa&1`),
  `pa8`, `pa32` (word units). `bp` in 256-byte blocks for every PSM; pages-wide = `bw >> (psx−6)`;
  PSMT4/8 pick the row table by `y&7`. Page permutation sanity: 16384/16384 (T4), 2048/2048 (CT32).
- **Verified 100 %**: all 10 distinct-DBP uploads in `build/pcsx2_dump/paused.gs` (PSMT4 24×24,
  96×24, 96×96, 144×24, 360×671; CT32 8×2 ×5) reproduce byte-exactly in `paused.p2s` VRAM
  (9216/9216 etc.). Command: the snippet in this entry's commit, or rerun
  `python3 build/scratch_tex14.py` (scratch, gitignored). Upload payload pixel order: raster,
  **even pixel = low nibble** of each payload byte (so the game's RAM repacks TIM2's high-first data).
- The gs-dump freeze VRAM remains unfaithful under the Vulkan HW renderer; the **save state** is the
  VRAM ground truth (docs/dev/PCSX2_CAPTURE.md §Verified capture facts).
- **blk16 pages are NOT uploaded verbatim**: swizzling rec 321/322/327/328 page-1 pixels (both nibble
  orders) finds nothing in char-select VRAM, though the container pages sit verbatim in EE RAM
  (e.g. 0xa77510). The loader transforms pages between RAM and the GIF transfer. Character-select
  TEX0_1 (PSMT4 256×1024 @0x3260) renders as stale UI noise — the character textures were uploaded
  before the 4-frame dump window.
- Fixed `gsdump.print_freeze` to print TBP0/CBP byte addresses as ×256 (was ×16/×8).

**Next step:** capture a gs dump + save state *during a character/fight load* so the character
texture uploads land inside the dump window; match their payloads against EE RAM (blk16 pages,
transformed?) to pin the loader's page transform and the CLT→page CLUT pairing. Then MAPTK4 and J4.

## 2026-12-03 — blk16→VRAM upload: capture path exhausted (blocker), negative results logged

Tried to pin the blk16-page → GS-VRAM upload transform by capturing live fights (the upload
happens once at stage-load, not per frame). Captures: `fight3.p2s/.gs`, `fight4.p2s` (live two-
wrestler fights, characters rendered), plus 150+ gs dumps across attract/title/select transitions.

**What the dumps show (verified):**
- Per-frame uploads during a fight are **UI only** (the 11-kind set at DBP 0x2360/0x3b60 + the 5
  HUD CLUTs at 0x237a..0x23ca, which are all in rec 5). Character body textures are NOT re-uploaded.
- The load-time character upload is a sub-frame burst; the gs-dump ring (~4 frames) at our ~0.4 s
  dump cadence never caught it across ~250 dumps (attract reuses boot-loaded fighters).
- gs dumps record only direct HOST transfers, not FIFO primitive paths, so the in-frame character
  TEX0 values are not recoverable from the freeze (freeze TEX0 = last-drawn = UI font atlas).

**Which records are loaded (fight4, whole-record middle probe):** recs 300–614 (many characters
resident). The wrestlers are among the large records (416/422 0x33da2c, 472 0x182d20, 562 0x15a520…),
NOT only 321–430. Rec 321 is loaded too.

**Negative results (all against fight3/fight4 save-state VRAM, base 0x1A9, addressor = vram.py):**
for every loaded record's blk16 pages, NONE of these appear in VRAM:
- swizzled PSMT4 full page (DBW 1/2, both nibble orders) — and the **order/DBW-independent 256-byte
  block search** (a PSMT4 block is 32×16 px = 256 B contiguous) finds no page block anywhere;
- PSMT8 single-page nibble→byte expansion (both orders);
- page-pair (2i,2i+1) combined to 8bpp (both orders, both pairings);
- permutation-invariant 4bpp **nibble-histogram** sliding-window match;
- CLT-container 16-colour CLUTs swizzled as 8×2 CT32;
- body texture as CT32 RGBA32 (no framebuffer-colour cluster in VRAM beyond the framebuffer).
The attract GIF template at EE 0x8a74f0 (BITBLTBUF D=PSMT4 DBP=0x3b60 DBW=2, TRXREG 128×128) sits
right before a verbatim page copy at 0x8a75c0, yet that page's swizzle is absent from VRAM — so the
loader **transforms the index data** (palette remap) between the RAM buffer and the GIF transfer, or
the rendered body texture is not the blk16 pages at all.

**Blocker:** the blk16→VRAM transform is not resolvable by capture. Next tool: disassemble the EE
texture-upload routine (find the code that builds the BITBLTBUF/TRXREG GIF path — xref the reg-0x50
qword template / the GIF path builder) to read the exact page transform, and/or dump VU0 microcode
at a fight load. Deferred as a focused RE task.

**Pivot:** to MAPTK4 stage-geometry decode (independent of the texture blocker) while the upload
transform is parked.

## 2026-12-03 — blk16 upload: format facts from disasm + capture (still parked)

Follow-up disassembly/capture pass on the upload transform. New **verified** facts:

- **No direct GS-register writes anywhere** in the program (`lui $?,0x1200` count = 0). All GS
  access is via GIF DMA packets built in RAM. So the upload transform is in a RAM-packet builder.
- The game stores a GS command as an **array of 16-byte descriptors**: bytes 0–7 = the 64-bit
  register value, byte 8 = the GS register number. Example (attract, EE 0x8a74e0): a chain of
  reg 0x50 BITBLTBUF / 0x51 TRXPOS / 0x52 TRXREG / 0x53 TRXDIR descriptors, TRXREG=128×128,
  BITBLTBUF D BP=0x3b60 DBW=8 DPSM=CT32. The engine walks this array and emits the GIF packet.
- The descriptor's **pixel payload buffer is zeroed at save-state time** (EE 0x8a75c0+ all 0) and
  the destination VRAM (0x3b6000) is `0xdd`-filled (overwritten by UI). So the linear payload is
  **not recoverable from a save state** — only the builder disassembly can reveal the transform.
- **The wrestlers do NOT use the 0x2100 blk16 page format.** Rec 472/562 blk16 has count=2 with
  entries sized 0xd7c0/0x900 (rec 472), not 30×0x2100 pages. Rec 321 (a different fighter) uses
  30×0x2100 pages. So the character texture container is **per-character variable** and fully
  data-driven — there is no single page-size literal to anchor a disasm search (0x2100 appears
  exactly once, as a disc-read request size at 0x00222868, not an upload).
- **No TIM2 in character records** (recs 472/562/416: 0 TIM2 magics). blk16 entropy ~2.28 bits/B
  (consistent with 4bpp index data, not compressed).

**Conclusion:** the blk16→VRAM transform is a per-character, data-driven path through the request
system (submit API `fn_00281D98`, pool @0x1E39200, handler stubs `fn_00282060/2130/21C8/22B0`)
into a GIF-packet builder that emits the descriptor array above. Cracking it needs a focused
multi-hour trace of that builder (find the DMA send on the GIF channel, walk back to the page
transform). Parked as a deep-RE task; capture path is exhausted (payload cleared at save time).

## 2026-12-03 — (b) MAPTK4/MHO stage geometry: structure mapped, full decode = milestone task

Worked the MAPTK4 loader route. The request dispatcher `fn @ 0x00202D78` is a 3068-byte switch on
request kind (0x1C/0x1D/0x1/0x79…) — too large to trace statically this session, so mapped the
format empirically from rec 998 instead.

**Verified this session** (all in docs/formats/stage.md):
- MAPTK4 header fields; `+0x74` (0x336c00) resolves to the adjacent **MHO** container, not a trailer.
- MAPTK4 data region opens with a **207-instance stage-object array, stride 0xa0** (position + radius
  + 4×4 matrix + bbox/flags), matrix orthonormality 103/103.
- rec 998 container inventory (exact version stamps): `LIGHT`@0x2a0, `POS`×3 @0x740/0x890/0x1f30,
  `MAPTK4`@0x16d530, `MHO`@0x4a4140 (v0.005, 0x1c950 B), `UNDNEW`@0x4c0a90.
- **MHO is the mesh container**: header (the block earlier mis-logged as the MAPTK4 trailer); data
  opens with a **u16-pair group table** at +0x90 (pairs like (1,1),(1,21),(1,41)… step 20, then
  restart — inferred per-primitive-group descriptors), then **vec4 (x,y,z,w) vertex arrays at stride
  16** from ~+0x6090 (w=1.0 world-space positions, w=0 vec4s interleaved — inferred normals/attrs).

**Verified negative**: global `w=1` vec4 extraction (2361 hits) plots an incoherent scatter → vertices
are **per-mesh local**, no single global array; coherent extraction needs the per-mesh framing.

**Blocker for full mesh decode**: the per-mesh framing (group table → vertex-block binding), `w=0`
attribute meaning, UV/material refs, and MAPTK4-instance→MHO-mesh binding all need the MAPTK4/MHO
loader. Next tool: trace `fn @ 0x00202D78`'s MAPTK4 branch, or run the loader in the diffharness on a
loaded stage and dump the built mesh. Deferred as a milestone task (J3 stage geometry).

## 2026-12-03 — blk16 → VRAM "transform" solved: there is none (packets sent verbatim, DBP relocated)

Unblocks the parked blk16 upload task. Spec: **`docs/formats/texture_packets.md`**. Tool:
`tools/pcsx2_state/texpkt.py` (`index` / `state` / `gs` / `replay`).

- **Each blk16 page is already a complete GIF packet** (verified). It holds an A+D GIFtag,
  BITBLTBUF/TRXPOS/TRXREG/TRXDIR, an IMAGE tag, the 128×128 PSMT4 pixels at packet+0x60, then a second
  A+D block + IMAGE tag + the page's own 16-colour CT32 CLUT. The `{off,size}` table offsets are
  relative to container+0x20. The old notes put the pixels at +0x100 (0x80 too far) and said the CLUT
  was elsewhere; both are wrong and `chrtk4.md` is corrected.
- **The only change before the GIF is `BITBLTBUF.DBP += base`** for both halves of a packet (verified):
  - `texpkt.py gs` over 310 gs dumps: 34,926 texture packets received; 34,778 equal the disc except for
    DBP. 30,659 of 30,659 texture+CLUT packets use one additive base for both halves (0x3b60 in 81 %).
  - The 10 captured `{2,0x20}` 128×128 PSMT4 pages (recs 321/705/729) match the disc over all 0x2100
    bytes except the two DBP qwords.
  - `texpkt.py state fight4.p2s`: 615 of 617 EE-resident packets have a payload byte-identical to the
    disc. 613 differ only in DBP; the other 2 are a rec 16 copy whose DBW is also changed.
- **Why VRAM never showed the pages** (verified): character pages are streamed into a shared slot
  **DBP 0x3b60** (CLUT 0x3b80/0x3b70) just before each draw. Each goes as one VIF1 `REF` +
  `FLUSHE`/`DIRECTHL` transfer, preceded by a fixed TEXFLUSH packet at `0x002c7540`. The HUD reuses the
  slot last in every frame, so in all 8 save states it holds a UI glyph texture.
  - Per-character list of 0x40-byte entries {REF page, REF TEXFLUSH, ?, TEX0+pointer}, e.g. fight4 EE
    `0xb0c380` for rec 417.
- **VRAM byte-exact** (verified, `texpkt.py replay charsel.gs charsel.p2s`): 19 of 19 character-record
  transfers (recs 537/538/549) reproduce exactly on every surviving nibble. Among them is a PSMT8
  texture relocated into slot 0x3b60.
  - A 128×128 blk16 page **cannot** be checked in a save state (slot overwritten). It is verified on the
    GIF side and on the GS side separately. An end-to-end proof needs a gs dump + save state taken while
    a page is the slot's last writer (HUD off).
- Infra: `docker/dev.Dockerfile` now installs `zstandard==0.23.0`. `p2s.read_member()` reads zstd
  members with Python 3.12, so `.p2s` tools work in the dev image (before, they only worked on a host
  Python 3.14).
- **Open:**
  - the routine that adds the base, and where 0x3b60 comes from (no literal in `.text`);
  - how the 0x40 entries become the frame's VIF1 chain;
  - 4 run-time 64×64 PSMT4 payloads with no disc source;
  - the rec 1054 select-screen packets that also get TRXPOS/EOP patched.

**Next step:** a native renderer needs only the payload + CLUT per page (no swizzle, no transform). Use
this in J4 together with the CHRTK4 texidx → page/CLUT pairing. Optionally, locate the relocation routine
with the diffharness (watch writes to packet+0x14) to pin the base's source.

## 2026-12-03 — J3: stage geometry decoded (rec 998): MAPTK4 = render mesh, MHO = collision

Spec: [docs/formats/stage_geometry.md](formats/stage_geometry.md). It supersedes the "MHO = mesh" and
"207 instances" readings in stage.md, which another agent maintains and which was not edited here.

**Verified on rec 998** (disc image vs the fight4 EE copy; scratch scripts in `build/sg/`):

- **MAPTK4 render mesh:**
  - 780 instance records (stride 0xa0, count = header +0x7c), each with a 4×4 row-vector matrix and a
    parent index (+0x88 hi u16).
  - A 780-entry instance→model table (header +0x84) points at 743 models.
  - A model is a DMA REF chain of VIF batches. Each batch: a 6-qword GS state header (ALPHA, CLAMP,
    TEX0, TEST, strip GIFtag), V4-8 colours, then V3-32 (ST, normal, position) per vertex, then MSCAL.
  - **One batch = one triangle strip** (PRIM 0x5c/0x1c; NLOOP = vertex count, 15,072/15,072). There is
    no index buffer.
  - Binding proof: the world-space batch bounding spheres contain each instance's chained-world-matrix
    vertices for 743/768 instances. The 25 misses are all extra users of shared models.
  - Loader patches fully classified (every differing word). TEX0 TBP0/CBP += 0x2360, and 7,448/7,448
    batches then hit a resident stage texture upload with matching PSM/TBW plus a CT32 CLUT. MSCALF 0 →
    MSCAL to one of five VU1 entry points.
- **MHO is collision:**
  - A 20×20 grid (3000 units) with per-cell 1-based object lists.
  - 400 floor records (two planes + a 4-vertex strip; plane fit 400/400).
  - 59 wall objects / 74 quads (unit normals 74/74). The `w = 0` rows are plane normals.
- **Render check:** every instance transformed and drawn top-down gives a coherent hangar stage (floor
  with skylight lattice, aircraft, figures, side building), with the MHO wall outline along the edges
  (`build/sg/map998w_near.png`, not committed).

**Open:** VU1 microprogram selection and maths; a few header and flag words; the 88 run-time-texture
batches (TBP 0x3b60, PSMCT16); the up-axis sign; other stages (only rec 998 checked). Next step: put a
stage loader in the engine (`t4tool`/browser) from this spec, then check a second stage record.

## 2026-12-03 — textures → images and tools; upload lists decoded

- `texpkt.py png` (Python) and **`t4tool tex`** (C++, `src/disc/texpkt.{h,cpp}`) decode the GIF
  texture-packet containers to PNG: PSMT4 + 16-colour CLUT and PSMT8 + 256-colour CLUT, CLUT bytes
  CT32 little-endian `R,G,B,0`. Verified equal on recs 321/472 (31/32 textures; fire-effect pages,
  256×256 stone walls). Large PSMT8 atlases keep their CLUT non-adjacent — open.
- **Upload lists** (texture_packets.md §3.1): a container `{off,size}` entry can pack many
  texture+CLUT pairs (rec 417: `0xf780` = 12 × `0x14c0`); the container is copied to EE RAM with a
  `{count,{ptr,size}}` page table; the per-character `0x40`-entry list is **one entry per container
  page in container order** (rec 321 → 31 entries in 3 states, 417 → 29+1, 513 → 29, 537 → 30,
  393 → 24, 1054 → 32, shared rec-16 list → 201). It is the streaming mechanism, not the
  batch→page binding (rec 321: 27 batches vs 31 pages). The binding is in the batch setup qwords —
  open, being traced now (brief `build/chrtk4_binding_brief.md`).
- **`t4tool model` exports stages to glTF** (`src/disc/maptk4.{h,cpp}` from stage_geometry.md):
  rec 998 → 743 models / 780 instances / 37,535 triangles (exact spec match) and the exported file
  rasterises to the same top-down shape; all 17 stage records parse; multi-container records export
  one glTF per MAPTK4. Character path unchanged.

**Next step:** the character batch→page binding (smart agent); then a textured character render and
the browser screens.

## 2026-12-03 — J3: CHRTK4 batch → texture page/CLUT solved; textured characters render

Spec: [docs/formats/chrtk4.md](formats/chrtk4.md) §Batch VIF stream and §Texture binding.

**Verified:**

- **A CHRTK4 batch region is a VIF1 stream.** The vertex half does four UNPACKs with CL=4 WL=1, so a vertex
  owns 4 VU qwords at `0x5e + 4i`:
  - V3-32 position (model space, bind pose)
  - V4-32 unit normal
  - V4-32 four skinning weights (sum 1)
  - V4-16 four bone indices (`→ 4s+10`)

  This replaces the "0x24 header + n×0x2c triangle entry" reading, which was the position, normal and
  weight arrays seen as one array.
- **Each segment** is: a 5-qword GS state header (ALPHA, CLAMP, **TEX0**, TEST, same form as the stage
  batches), then one or more strips (strip GIFtag PRIM 0x1c/0x5c, then `{s, t, idx, 2}` records), then
  `MSCAL` (patched 0 → 0x654, the old "terminator").
  - One strip is one triangle strip with no index buffer.
  - Header +0x78 = total triangles (rec 321: 4,662; rec 417: 6,237), and +0x7c = 3× that.
- **Binding:** each segment's TEX0 (TBP0/CBP) points into the character record's **block-0** atlases
  and CLUTs, in the same DBP space as those packets on the disc.
  - Matched for 302/302 segments (rec 321) and 483/483 (rec 417).
  - In the loaded copy (`char2.p2s`/`paused.p2s`, EE 0x9a4f10), only TBP0 and CBP change, both by +0x3b60
    (302/302 segments).
- **Proof:** rendering every strip with its segment TEX0/CLAMP from a local GS memory built from block 0
  gives fully textured characters for rec 321 and rec 417 (`build/sg/chr321_front.png`,
  `chr417_front.png`, scratch `build/sg/crender.py`; not committed).

**Reinterpreted (inferred):** in the f2=1 texture node, `f3 = 0x6c04xxxx` is a VIF `UNPACK V4-32 ×4` to VU1
address `4·texidx + 0xa`. It uploads a per-texture TEX-buffer entry (the UV transform), and it is not the
CLUT/page binding.

**Open:**
- the VU1 programs (0, 0x58d, 0x654);
- the q0 word-3 parameter, whose low byte the loader turns into log2;
- the `2 → 0x2a0` patch;
- the V4-8 @0x29e colours;
- the few black patches: TBP0 = 0 segments that may draw a streamed blk16 page, and the blended
  segments;
- whether the window base (0x3b60) differs per player.

**Next step:** port the batch decode into `t4tool model` / the browser. That is the engine owner's area,
so it is not touched here. Then pose with the skeleton (blk0/blk6).

## 2026-12-03 — J3: character mesh + textures ported to the engine (C++)

- **`src/disc/gs_vram.{h,cpp}`**: GS VRAM swizzle addressor + 4 MB window (port of
  `tools/pcsx2_state/vram.py`, itself byte-exact vs PCSX2 captures). `upload()` writes packet
  payloads with the HOST→LOCAL swizzle; `sample()/sample_uv()` do PSMT4/PSMT8 + CT32 CLUT lookups
  with the GS CLUT layouts (16-col: 8×2; 256-col: 8-wide pairs) and the four CLAMP wrap modes.
  Verified: 4000 random (psm, bp, bw, x, y) cases identical to the Python addressor.
- **`src/disc/chrmesh.{h,cpp}`**: CHRTK4 batch VIF walk per chrtk4.md — four vertex UNPACKs
  (pos/norm/weights/bones), 5-quadword segment headers (q3 TEX0, q2 CLAMP — GIF quadwords are
  16 B), strips of `{s,t,idx,2}` records → bind-pose triangles. `Chrtk4::parse` now tiles batch
  regions globally (sorted node targets); the old per-entry tiling double-counted the last batch
  of each node list (4,762 vs the correct 4,662 on rec 321).
- **`t4tool model`** character path rewritten on these: glTF POSITION/NORMAL/TEXCOORD_0 + COLOR_0
  (texture sampled at each vertex UV via `gsvram_load_packets` of block 0). Rec 321 → **4,662
  triangles**, rec 417 → **6,237** — exact spec match (header +0x78); the exported file rasterises
  to the same fully textured character as the reference render. The browser's CHRTK4 preview now
  shows the same textured point cloud. `gltf_write` is shared with the stage path (fixed a JSON
  bug it introduced: stray `]` before `"byteLength"` — both paths re-validated).

**Next step:** skeleton/motions (blk0/blk6) for posing; the browser screens for browsing
records/textures/stages; the open items in chrtk4.md (VU1 programs, TBP0 = 0 streamed pages).

**Browser (same day, 443afc1):** records now preview their GIF texture packets (L1/R1 cycles every
decodable texture — rec 321 shows the fire-effect pages) and open on a rotating mesh item: textured
CHRTK4 character (4,662 tris) or MAPTK4 stage cloud (743 models / 37,535 tris on rec 998). Verified
with headless `--shot` runs. J3's "every character and stage viewable in the browser" is met;
skeleton/motion (blk0/blk6) remains.

## 2026-12-03 — J3: character skeleton + skinning decoded; motion banks framed (codec open)

Spec: [docs/formats/skeleton.md](formats/skeleton.md), with corrections in chrtk4.md §Node lists.

**Verified:**

- **The skeleton is the table at CHRTK4+0xe0** (the old "UV descriptor table"): 32 B per bone,
  `{i32 parent, f32 t[3], f32 euler[3] (rad), u32 tag}`. Bone count = header +0x64 (111 standard) +
  +0x68 (extras; 111–156 bones in total over all 110 containers).
  - Bind pose: `R = Rx·Ry·Rz`, row vectors. Rec 321 gives a T-pose matching the mesh (wrists ±842, ankles
    −1040, ground −1197 against a mesh minimum of −1199). This was the best of 12 conventions.
  - The standard parent array is identical across characters.
  - Parent < child, except some extra bones in 6 records. Those trees are still acyclic.
- **blk0 is texture packets, not a skeleton.** Its "tags 0x50–0x53" are the GS registers
  BITBLTBUF…TRXDIR.
- **f2 = 1 nodes upload bone matrices.** VIF `UNPACK ×4 → VU1 0xe + 4k` (k = the node's position in its
  group), source `matrix_buffer + 0x40·bone`. So local vertex bone *s* = `list[s−1]` (slot `4s+10`).
  Every influence on all 110 records maps.
- **The matrix buffer holds final skinning matrices** (inverse bind already folded in). With char2's live
  buffer (EE 0xb14fc0), the bones agree within a median 21.7 units per vertex.
  - Renders: the live pose is a coherent fighting stance, and bending bone 7 or 14 moves only that limb
    (`build/sg/crender_pose.py`; images `build/sg/chr321_live.png`, `chr321_bend*.png`, not committed).
- **Motion banks:**
  - Per-character bank = block 0 of the character's 5-block record (rec 320 for rec 321; rec 416 for
    fight4). The shared bank is rec 18.
  - Bank layout: `{u16 1, u16 n, 23, 23}`, n offsets, 23 channel sizes, and a channel → bone map
    0..22. Each motion starts with a u32 frame count.
  - The moveset (d5 record, e.g. 319) refers to motions as `bank<<14 | index` (1 = own, 2 = rec 18). In
    char2, all 1,049 resident pointers match.

**Open:**
- the motion payload codec, about 62 B/frame for 23 channels. Next: find its decoder via the
  channel-size table reads and run it in the diffharness; check against local rotations recovered from
  live matrices;
- how bones 23+ are driven;
- the extra-bone tag;
- blk6 (a second VIF mesh, inferred);
- the moveset record semantics.

The engine owner can port skeleton + skinning now (§1–3). Rest-pose posing works without motion.

**Stage texture binding (same day, 1b03439):** MAPTK4 batches carry TEX0/CLAMP in their state header;
the engine now samples them in the record's packet window at the **disc** DBPs (the +0x2360 shift is
load-time only). Verified on rec 998: 7,536/7,536 CBPs land inside CT32 CLUT packets starting exactly
at 0x1640 (right after the last texture page ends); every TBP0 base lies inside the six texture pages;
the most-used TEX0 regions decode to recognizable stage art (framed door, stone slabs, grating,
marble) in grayscale matching the fight4 frame. Nominal TW/TH often exceeds the uploaded page (atlas
+ CLAMP sub-rect, spec §1.5); 975 batches use CLAMP mask mode (open corner). A runtime-VRAM byte
comparison is impossible in fight4.p2s — per-frame UI uploads overwrite DBP 0x2360 (see above).

**Skeleton ported to the engine (same day, 46d817e):** `src/disc/skeleton.{h,cpp}` (bone table, bind
chain, M = inverse(bind)·pose, weighted skinning), chrtk4 now maps each batch to its run's f2=1 bone
list (an f2=0 header starts a run; the earlier per-entry lumping was wrong — rec 321 g0 has 9 runs),
chrmesh carries per-vertex weights + skeleton bone ids, and `t4tool model --bend 7:1.2,14:0.8` poses
the export. Verified: bind joints match the spec table to <1 unit, identity skin = identity (2e-4),
bend7 moves 1,218 verts all descending from bone 7, and the raster shows exactly one forearm raised
and one leg lifted. Disc tests now 54.

## 2026-12-03 — J3: motion decoder found and run in the harness; channel layout and limb mapping

Spec: [docs/formats/skeleton.md](formats/skeleton.md) §5.2, §5.5 and §5.6.

**Verified (diffharness, scratch `build/sg/mc12.py`–`mc19.py`, `decall.sh`):**

- **The decoder is the routine at 0x1856B8** `(dest, bank, motion index, f32 time)`. For a body bank it
  writes 23 × 16-byte records:
  - channels 0, 1 and 6 are translations: root travel, pelvis height (y = 1115 standing, 830 crouched),
    and a constant (−400, 0, 0);
  - the other 20 are unit quaternions (x, y, z, w);
  - quaternion → matrix is the routine at 0x252C28; the row-vector formula in §5.5 matches its output.
- **The bank's "channel sizes" are type codes:** 12 = translation, 8 = quaternion. 1–4 are axis or Euler
  rotations, used only by the face banks.
- **The frame count is a u16,** followed by an s16 of unknown meaning; the doc said u32.
- **Exact payload consumption:**
  - rec 320 motion 1: the decode depends on the last byte and nothing past it;
  - motion 5 and rec 18 #0x22: the same, with an unused tail of 2 bytes and 1 byte (motions are 4-aligned).
- **Time is in frames,** interpolated between neighbouring frames and clamped at the last.
- The hand banks (15 channels) and face banks (38 channels → bones 85–110 through the table at EE
  0x2DA4E0) use the same decoder.

**Inferred (strong):** channels 9–12 drive the right arm (bones 5–8), 13–16 the left arm (9–12), 17–19
the right leg (14–16) and 20–22 the left leg (18–20). The local rotation is the quaternion's matrix with
no bind factor. Of 51,982 decoded frames (all of rec 320 and rec 18), the best matches char2's live limb
locals within 8.7° mean (median 33°); with left and right swapped, the best is 46.7°.

**Open:**
- **No exact live match:** the brief's bar (b) is not met. A two-frame blend reaches 4.8°, which suggests a
  transition but proves nothing. Next: find char2's current-motion state and run the original pose
  builder on it.
- The order of trunk channels 2–5, 7 and 8.
- Slerp vs nlerp, and 30 vs 60 fps.
- The codec internals, needed for the reimplementation. Its differential test should use 0x1856B8.

**J3 close-out sweep (same day):** all 110 character records (bone_inventory.csv) + 17 stage
records (994–1058 step 4) previewed headless (`--shot`, mesh item) and exported via
`t4tool model`: **127/127 view, 144 glTFs, 930,209 triangles** (scripts `build/j3_sweep.sh`,
`build/j3_check.py`). Recs 879/880 are genuine 2-triangle placeholder models (1 batch, 4 verts —
the parser is fine). The sweep found and fixed one gap: multi-container stage records (1002/1006/…)
now get one mesh item per MAPTK4 container, biggest first (browser, this commit). **J3's criterion
is met**: every character and stage viewable in the browser, textures byte-compared with PCSX2
captures, models export to glTF. Remaining J3 work items: motion payload codec internals (open,
skeleton.md §5.6), fonts/text layout (proposed deferral to J6), VU1 microcode read (reference only).

**Motion bank framing ported to the engine (same day, ce2d3bb):** `src/disc/motion.{h,cpp}` parses the
verified bank layout (§5.2–5.3: header, aliasing offset table, 23 type codes + bone map, u16 frame
count + unknown s16, payload extent to the next distinct offset) and `t4tool motion <iso> <rec>`
lists every motion with its payload size. Verified against the harness table: rec 320 motion 1 at
0x3728, 85 frames, payload 0xcec ending exactly at the next motion; rec 18 #0x22 at 0x2ada8, 250
frames. Disc tests now **65**. Bank inventory QA (light agent CSV cross-check): the 110 character
records share **55 distinct banks** (costume pairs; recs 280/320/326 are byte-identical duplicates —
bank content repeats across characters with shared movesets), plus shared rec 18 and rec 21 (one
128-frame motion). B/frame varies 39–71 within one bank, so the open codec is not a fixed per-frame
record size — keyframe/skip compression inferred.

**Full save-state → harness workflow verified (same day):** `tools/pcsx2_state/p2s.py raw` now reads
new-format states (each block is a zip member; the old path needed vmstate.bin). Extracted
`eeMemory.bin` (32 MB) from `fight4.p2s`/`char2.p2s` and loaded it whole into the diffharness
(`--load build/fight4_mem.bin@0`): the motion decoder run against the **live resident bank**
(shared rec 18 at EE 0x39b400 in both captures) produced output **byte-identical** to decoding from
the disc copy — the J4 "run the original against real game state" workflow works today. Facts:
rec 320's bank is resident at 0x1739fb0 in char2.p2s (record base 0x1739f80 + 0x30, §5.3); the mode
word at 0x357d38 is **4 in char2.p2s and 8 in fight4.p2s** — no current capture sits in a fight
(mode 6/7), and fight4.p2s holds no character bank header (only shared rec 18 + small banks at
0x3189e8/0x318df0/0x318e10/0x319448/0x5cd970). **J4's frame-for-frame reference needs a capture
taken mid-fight — feeds the open D5 decision.**

## 2026-12-03 — J3: motion payload codec decoded (scratch decoder reproduces the original)

Spec: [docs/formats/skeleton.md](formats/skeleton.md) §5.7. §5.2, §5.4 and §5.6 are corrected.

**Verified:**

- **The format.** After the u16 frame count N:
  - a frame-0 block and a frame-N−1 block, each 3 × s16 per channel;
  - a table of 16-frame segments;
  - per segment, one word-aligned LSB-first sub-stream per value. Each starts with a 9-bit length
    (in words), then a 4-bit code per frame: 0 = unchanged, 1–6 = biased deltas of 2, 4 or 6 bits,
    7 = absolute 12-bit; codes ≥ 8 repeat the code for the next r + 1 frames. Deltas are shifted left
    by 4 (quaternions) or 2 (translations).
  - Frame f rebuilds from frame 0 through (f−1) & 15 + 1 steps of segment (f−1) >> 4.
  - Quaternions come from 3 angles (s16 · π/32768): the axis is the z axis tipped by x then y, and z is
    the angle.
  - The game's own sin/cos is a VU0 polynomial, and it matters: it gives sin = 0 for tiny angles.
  - The old "s16 after the frame count" is the first value of the frame-0 block, not a header field.
- **Reproduction.** `build/sg/mcodec.py` matches the harness output of 0x1856B8 on rec 320 #1 and #5
  and rec 18 #0x22, every frame and channel, worst difference 1.7e-5. Translations are bit-identical;
  quaternions are within a few ulps (the helpers' float operation order is left to the C++ port's
  differential test). Fractional times match too.
- **Structure.** In all 875 motions of rec 320 and rec 18, the sub-stream lengths chain exactly to each
  motion's end (0 or 2 bytes of alignment).
- **Interpolation** is slerp along the shortest arc (0x252D38 probed with crafted pairs), and linear for
  translations.

**Inferred:**
- channel 4 → pelvis (1) and 5 → hips (13);
- 7 → a spine bone and 8 → neck (weak);
- channel 2 is a whole-body yaw (only ±y, 93% identity) and channel 3 a whole-body tumble.

**Open:**
- locate the body pose builder (the routine that fills the skinning buffer from the channels) to pin
  the trunk mapping and translation channel 6;
- char2's live motion state (exact live match);
- the playback rate.

The engine owner can port the codec from §5.7 now. The differential test calls 0x1856B8.

## 2026-12-03 — J3: body pose pipeline located; live motion identified; trunk mapping verified

Spec: [docs/formats/skeleton.md](formats/skeleton.md) §5.6 and §5.8.

**Verified (harness on full char2 RAM):**

- **The pipeline:** player update 0x1833D0 → static body channel buffer at EE 0x2DBA50 →
  per-character pose update 0x183170 → 0x182D28, which writes node[table[c]] =
  quaternion→matrix(record c) for c = 3…22.
  - The channel→bone table is at EE 0x2DBA00:
    3 → 0 (root), 4 → 1, 5 → 13, 7 → 3, 8 → 4, 9–12 → 5–8, 13–16 → 9–12, 17–19 → 14–16, 20–22 → 18–20.
  - This confirms the inferred limb mapping and settles the trunk.
  - Node layout (stride 0x90): local at +0x00, world at +0x40, parent pointer at +0x80.
- **Live match:** char2's body buffer is rec 320 motion 27 at frame ≈54. The §5.7 decoder reproduces
  it to 1.5e-7. Root z is negated on the way in.
  - Player 0x2aa4d0 holds move 0x176 (its moveset record points at motion 27), u16 frame counters
    54/55 and f32 55.0.
  - The motion clock counts whole frames.

**Open:**
- the skinning buffer 0xb14fc0 is not consistent with the rebuilt pose, and its writer is not
  located; §5.6's 8.7° residual came from it, not from the codec;
- the use of channel 2 and translation channel 6;
- whether a game tick is 1/60 s.

## 2026-12-03 — J3: motion clock, root/yaw/spine channels, skinning buffer closed

Spec: [docs/formats/skeleton.md](formats/skeleton.md) §5.8.

**Verified (harness on char2 RAM; code reading):**

- **Motion clock:** player+0xAC is in 20.12 fixed-point frames, and 0x1A25A8 adds player+0xCC per
  call (0x1000 = 1 frame).
  - It sets player+0xA4 = clock·2⁻¹² and player+0x94 = ⌈clock/4096⌉.
  - The body is decoded at t = player+0xA4 − 1, which is 54 in char2 and matches the frame found.
- **Channels 0 and 1** are root motion. They are decoded into 0x2DBA30, summed into player+0x6C…0x74,
  and never reach the skeleton.
- **Channel 2** is body yaw. 0x1844D8 returns −yaw (checked at 30°, −45° and 90°), and player+0x20 =
  wrap(s16 player+0x7E·2π/65536 + that value).
- **Channel 6:** only x is read. It re-solves nodes 1 and 2 (the spine bone the table skips) from
  constants at 0x32A520. It is −400 in about 95% of frames. The exact geometry is left to the port's
  differential test.
- **Skinning buffer 0xb14fc0:**
  - It is a VU1 matrix palette uploaded via the DMA chain at 0x9fc070, indexed by draw-batch slot and
    holding camera-space matrices.
  - It is not an animation reference. Its writer and slot table move to J5.
  - 0x183170 writes locals only; the world matrices are composed elsewhere.

**Open:** player updates per vsync (main loop and VSync handler, or two captures N frames apart).

## 2026-12-03 — J3: browser plays motions; pose pipeline verified bone-by-bone

**Browser (engine):** the character preview now plays motions. The record before the model is parsed
as a `MotionBank` (costume pairs: also tried two back); L2/R2 cycle entries, the clock advances
1/60 s per frame, and `--motion N` / `--mtime T` select and freeze a frame for headless shots.
`Engine::run_shot` now honors `--frames N` (it used to draw exactly one frame). Bones are driven
through the §5.8 channel table: quaternion → local rotation (`quat_to_rot`), composed by the normal
world chain, skinned with `chr_skin_rot_matrices` (new, `src/disc/skeleton.cpp`). Rec 321 motion 27
frame 54 renders as a guard stance, matching the live capture that identified that motion.

**Verified (harness marker experiments on char2 RAM, `build/sg/markmap.py`):**

- Patching the body buffer 0x2DBA50 with distinct known quaternions and running 0x182D28 alone writes
  `local[table[c]] = quatmat(record c)` **exactly** (18 of 19 driven bones at 0.00°; node 1 is
  overwritten afterwards by the ch-6 spine solve, as §5.8 already said). The §5.8 channel→node table
  at 0x2DBA00 is confirmed from the capture itself.
- The game's euler→matrix routine 0x18D9E0 matches the port's `local_rot` (Rx·Ry·Rz, row-vector)
  to 5 decimals on a test triple — the bind euler convention is right.
- 0x183170 also copies 23 final local 4×4s from the anim struct's +0x1a8 array over the node locals
  (stride 0x40) and keeps pose eulers at +0x1a0; the body variant 0x18B5E8 and 0x187808 both run
  inside it. The node +0x40 "world" matrices are **stale** after this call: no composition convention
  (8 orderings tried) relates them to any locals, and the render palette at 0xb14fc0 fits neither
  them nor the rebuilt pose under any single view transform (5/48 entries) — it is the renderer's
  palette from an unknown frame, as §5.8 concluded. It is not an animation oracle; stop chasing it.
- The mesh's bone index space is the CHRTK4 bone order: each bone's max-weight vertex cloud sits at
  that bone's bind joint (posecheck: arms at the arm joints, feet at the feet).

**Open:** channel 6's spine solve (nodes 1–2) is still not ported — the browser leaves those two at
bind; the +0x1a0/+0x1a8 arrays' full layout is not mapped. Neither blocks J3.

**Next step (agreed with Angelo 2026-12-03):** J4 research, in this order:
1. The main loop and game tick: the order of the per-frame update and how many player updates run
   per vsync. This also closes skeleton.md §5.4 item 7.
2. The moveset record fields (stride 0x34; +0x10 = motion pointer, +0x2c = frame count), toward
   frame data.
3. A spec for porting the pose builder (0x182D28 plus world composition) with a differential test;
   the port itself is the engine owner's.

**Asked of Angelo:** a mid-fight save state (mode 6/7) for D5, ideally with a second one a known
number of frames later, which would measure the tick rate directly.

## 2026-12-03 — J3: codec bit-exact; J4: mode mechanism and the fight tick verified on real state

**Motion codec is bit-exact (bbdb6fb).** The last residuals were all in the quaternion construction
and blend: the SDK cosf (0x297988) and the sin(hi+lo) correction ported; `sdk_acos` fixed (divide by
the rational Q, add order `f1 + ((P/Q)·s + (z−f1²)/(s+f1))`); the axis products take the original's
operand order (the EE multiplier quirk is not commutative — sin/cos-ay on the left); negations the
original does as `0 − x` keep +0. Diff tests: `motion_codec` (rec 320 bank, integer and fractional
times) 27 600 samples **0 mismatches** with bit comparison; a full-bank sweep (192 motions,
1 377 884 floats) is 100 % bit-identical; `motion_libm`/`motion_axis` sweep the SDK and VU0 trig.
skeleton.md §5.7 rewritten with the verified facts. **J3 is fully closed.**

**Angelo's mid-fight save states received** (`saves/mid_fight`, `saves/mid_fight2` → 32 MB EE RAM in
`build/`, never committed). The screenshot is a live fight (throw in progress, round timer) — and
the mode word reads **4**, not 6/7. The old guess was wrong; the mechanism is now verified:

- `fn @ 0x00197888(mode, sub)` requests a transition (pending mode `0x357d3c`, pending sub
  `0x357d48`); the loop tail `fn @ 0x001978D0` applies it: prev/current swap, sentinels `0xe`
  (mode) and `0x1f` (sub) mean "no request". Getters `fn @ 0x001978A0/B0/C0/197A28/197A38`.
- **Mode 4 is the fight** (states read cur=4, prev=6; the mode 6 and 7 handlers request 4 at
  `0x001E4D18`/`0x001E6DC8` — they are the pre-fight phases). Mode 4's handler `fn @ 0x001DEB40`
  runs the staging gate `fn @ 0x001DE0E8` (polls the loader), then dispatches the **sub-mode**
  table at `0x0030d320`: `table[sub](0x2a8bf8)` for the current sub, then the previous. Live fight
  is **sub 13 → `fn @ 0x001DF968`** — the "no direct callers" function, reached only via the
  table: the per-frame fight tick.
- Capture values: mid_fight/mid_fight2 cur=4 pend=0xe prev=6, sub 13/0x1f/9; char2 cur=4 prev=0xb
  sub 7; fight4 cur=8 prev=5 sub 0.

**Harness MMIO stub (tools/diffharness):** the EE register window `0x10000000..0x100FFFFF` is now a
black hole (reset fills ones, so ready/wait loops fall through). With the mid-fight RAM loaded
whole, `--call 1DF968 i:0x2a8bf8` runs **1 127 582 instructions to a clean return** and dirties
~21 000 words — both fighter objects (0x2a94f0, 0x2aa2d0) and the effect tables. **J4's
frame-for-frame differential works today**: run the original's tick on the real state, dump RAM,
require the port to match word for word. D5 is now about what to replay, not about whether we can
capture a reference. Facts in [docs/specs/main_loop.md](specs/main_loop.md).

**Next:** J4 order as agreed — main loop/tick research (in progress above), then moveset records
(frame data), then the pose-builder spec → port.

## 2026-12-03 — J4: moveset record addressing verified (toward frame data)

From the mid-fight state, `--watch` on the fighter's current-record pointer (fighter+0xbc) showed
the pose updater (`fn @ 0x001833D0`) reading it and the move setup (`fn @ 0x001A16F8` /
`fn @ 0x001A25A8`) writing it. The id→record map is `fn @ 0x001A0250(fighter, id)`:

- **record = header+0x11c + id × 0x34**, header at fighter+0xb8 (current) / +0x54 (own), count at
  header+0x120; ids with bit 0x8000 go through the u32 indirection table at header+0x14
  (`fn @ 0x001A0360`); out-of-range ids fall back to the opponent's tables (fighter+0x60).
- **Record +0x00 = motion EE pointer, +0x1c = frame count byte** — equals the motion's u16 frame
  count in **474/474** patched records of the mid-fight shared array (1415 records, 474 patched;
  unpatched +0x00 hold raw references, unknown). This corrects §5.3's "+0x10/+0x1c/+0x2c": the old
  scan base was 0x10 too low — same records, shifted view.
- Fighter fields: +0xbc/+0xc0 current move record, +0x334 a second record (init uses indirection
  entry 0 — the idle move), +0xa8 the animation time float the pose updater samples.
- Harness `--watch` now reports **loads as well as stores** (direction `<`/`>` in the output).

**Next:** the hit/damage consumer only runs on active attack frames — use the multi-tick replay
(`--call 1DF968` with `--load`/`--dump` chaining, verified to advance the fight) plus `--watch` on
the sub-tables to catch it, then spec frame data. First semantics already decoded: record+0x04/+0x08
are move-flag bitfields copied at move start; record+0x18 is a per-bone attr table (scanned by
`fn @ 0x001A13A8` for attr key 0x107); record+0x24 looks like an event script (0x80xx opcodes).

## 2026-12-03 — J4: whole-frame replay with input; frame data spec; §5.4 item 7 closed

**Correction first.** The previous two entries named `fn @ 0x001DF968` as the sub-13 fight tick. It is
sub-mode table entry **12** (a round-start/outcome routine that resets the fighters); entry **13** is
`fn @ 0x001DFE80`, which calls the real per-frame fight update **`fn @ 0x0019AA48`**. The "fighters go
idle after the throw" observation was that reset. The mode-4 dispatcher runs the current sub, then the
*pending* one (not the previous). `docs/specs/main_loop.md` corrected.

**Harness (5bc4ad6):** one whole main-loop iteration now runs from a save state (EE RAM + scratchpad,
`--call 1969F8 --stop 196EEC --syscall-nop` plus a documented stub list for GS/IOP-bound calls), ~118 M
instructions in < 1 s, and chains frame by frame. New options `--stub addr=v0[,v1…]` (per-$a0, used for
per-player pads), `--stop`, `--hits`, `--budget`, `--syscall-nop`; `--watch` prints the call stack.
Recipe in `docs/dev/DIFF_HARNESS.md`. Scratch driver `build/fd/chain2.py` (not committed).

**Verified:**
- Input: raw pad word per port from `fn @ 0x00221540` (libpad bytes 2–3, buttons in the low byte),
  mapped by `fn @ 0x00197590` to `0x356040/48`. Injecting □/△/× makes P0 start LP/RP/LK.
- Pacing: each iteration waits for the VBLANK-start handler (`AddIntcHandler(2, 0x22A178)`); fighter clocks
  step exactly one frame per iteration. **skeleton.md §5.4 item 7 closed.**
- Frame data, on three attacks (LP/RP/LK from mid_fight2): the hit is detected when the attacker's frame
  equals **record+0x30** (8/10/12), active through **+0x31**; hitbox bones in **+0x2c**; **record+0x18 is the
  hit-condition list** `{requirements, damage, reaction}` (raw damage 5/10/18 = entry 0); applied damage
  4/8/14 (×80/100 by a slot flag), health at fighter+0x6bc (16.16, 165 → 161/157/151); the reaction block
  (0x50 bytes, 14 move ids by direction/crouch/counter/block) chosen by `0x1A21D0`, ids looked up in the
  attacker's moveset. Hurtboxes: 14 spheres at fighter+0x39c. Spec:
  **[docs/specs/frame_data.md](specs/frame_data.md)**. The old "+0x18 per-bone attr table" reading is
  retracted (skeleton.md §5.3 updated).

**Inferred / open** (listed in frame_data.md §Open): requirement ids (`0x1B5088`), the +0x0c cancel list
(needed for recovery and "hitstun until actionable"), why the 80 % flag was set, the rest of the sphere test
`0x1C0C38`, and a block/crouch test to confirm those reaction columns.

**Next:** (1) read `0x1B5088` and the +0x0c consumer with the same replay (inject block = hold back on P1,
crouch = hold down) to finish frame advantage; (2) a first diff test on a fight-update leaf (hit-condition
walk `0x1A4298` or damage `0x1A4858`) once the engine owner has the moveset types in `src/fight/`.

## 2026-12-03 — J4: six fight routines ported (moveset map → reactions)

The engine side of the frame-data spec. New library `t4r_fight` (`src/fight/`), each routine ported
operation-for-operation with a differential test that builds synthetic fighters/records in
emulated RAM (no game data) and compares the **whole RAM image** after the call:

- `moveset_record` / `moveset_indirect` (`fn @ 0x001A0250`/`0x1A0360`) — move id → record.
- `move_attr_entry` (`fn @ 0x001A13A8`) — first hit-condition entry with an empty requirement list.
- `move_hit_condition` (`fn @ 0x001A4298`) — the hit-condition walk; the unported requirement
  evaluator `0x1B5088` is injected as a callback (the test HLE-stubs it on both sides).
- `hit_apply_damage` (`fn @ 0x001A4858`) — slot flags 0x29/0x2a (zero/chip), 0x2d (d + d/2),
  0x2c (counter term, divisor `max(record+0x30, frame)` — the spec said "attacker's frame",
  it is the **defender's**), 0x2e (80/40 % scale, replay-mode branch), mode-7 combo global.
  EE `div`/`div1` quirks modelled. Two bugs caught by the test: the 0x2c/0x2d gating and the
  clamp direction.
- `reaction_class` + `reaction_pick` (`fn @ 0x001A0B68`/`0x1A0B28`/`0x1A21D0`) — the full reaction
  table of `frame_data.md`; the indirect helper `0x1B19B8` is a callback.

Harness learnings: HLE stubs fire for nested `jal`s (checked every `call()` loop iteration);
`--iters` is a scale factor (1000 × iters samples); a diff test's RAM window must cover every
address the original touches (globals at 0x2a8bf8..0x357d38 for the damage path) and exclude the
emulated stack at 0x1fff00. `bytes.h` gained `rd8/wr8/write_le/wr16/wr32`.

Suite: selftest 34, diff tests 9 (motion_libm/axis/codec bit-exact, moveset_record,
move_attr_entry, move_hit_condition, hit_apply_damage, reaction_class, reaction_pick), disc tests 65.

**Next (engine):** hitbox/hurtbox build (`0x1B4340` from record+0x2c bones, `0x1B4538` → 14
spheres at +0x39c) as RAM-image ports; then the move-setup clock step (`0x1A25A8`'s accumulator
block — needs its freeze/slowdown counters `+0x148/+0x14a` understood first); `0x1C0C38`'s
distance test is still unread (smart agent).

## 2026-12-03 (later) — J4: input pipeline, indirect reaction, facing

Nine fight routines now in `t4r_fight` (each with a whole-RAM-image diff test):

- Input pipeline (`src/fight/input.cpp`, spec `docs/specs/input.md`): `input_remap`
  (`fn @ 0x197590`, button table + opposite-direction cancel), `input_buttons`
  (`fn @ 0x197668`, demo-masked edge, sixteen hold counters pulsing every 4 frames after 20),
  `input_merge` (`fn @ 0x197770`), `input_frame` (`fn @ 0x197800` minus pad read and the
  demo/menu handlers, which the test HLE-stubs). Globals at `0x356020..0x35605C`, counters at
  `0x357D18`, tables at `0x2A8F70/0x2A8FB0`.
- `reaction_indirect` (`fn @ 0x1B19B8`): sidestep/dodge id from the six-entry table at
  `0x30A6B0`; `reaction_pick` now calls it directly (callback hole closed).
- `facing_update` (`fn @ 0x1A54A0`, spec frame_data.md "Facing"): the `+0x88` direction index
  (0..3) from the position delta via atan2 — the SDK atan2 chain `fn @ 0x297EA8` is NOT ported
  (wrapper → `0x2989F8` → polynomials), injected as a callback; the test stubs both sides.
  Constants `0x354D08..0x354D2C`. Port lesson: float operands for the bit-level `ee::` ops must be
  read with `rd32`, never `rdf` (host float) — caught by the diff test.

Suite: selftest 34, diff tests 14, disc tests 65.

**Next (engine):** the command recognizers are inside the big fighter state machines
(`fn @ 0x1AD968` 688 instr, `fn @ 0x1A9B60` 876, `fn @ 0x1AABD8` 756) — no clean leaf; needs the
state-machine approach (port a whole handler with its callees allowed). Small input accessors
(`fn @ 0x197A48/197A68/197BF0/197C08`) remain trivial ports. atan2 chain porting is a J3-scale task.

## 2026-12-03 (latest) — J4: SDK atan2 chain ported, facing callback closed

`t4r::sdk::atan2f` / `atanf` (`src/sdk/atan2.cpp`, spec `docs/specs/sdk_libm.md`): the libm
wrapper `fn @ 0x297EA8`, core `fn @ 0x2989F8` and atanf `fn @ 0x2976E0` (Sun-style reduction +
11-term series), all bit-exact — diff tests `sdk_atan2`/`sdk_atanf` with random bits and
specials. Surprises recorded in the spec: atan2(±0, ±0) returns +0.0 (the wrapper's error
handler's value, errno write not ported); atan2(−finite, +inf) returns the `0x353884` slot,
which holds 1.0f; `y = ±inf` with finite x returns ±π/2 (a branch Ghidra folds away).
`facing_update` now calls it directly — no callbacks remain in `t4r_fight`. Harness: `--call`
accepts `b:HEXBITS` raw float args.

Suite: selftest 34, diff tests 16, disc tests 65.

## 2026-12-03 (latest) — J4: pad accessors, hitbox A builder, hurtbox builder

- Pad accessors (`src/fight/input.cpp`): `pad_active`/`pad_active_p2` (`fn @ 0x197A48/0x197A68`),
  `global_357D58_set` (`fn @ 0x197BF0`), `pad_present_scan` (`fn @ 0x197C08`, returns 1 when a
  scanned word is non-zero — the original's `beqz`). Diff test `input_pad_accessors`.
- Hitbox A-point builder `hitbox_build` (`fn @ 0x1B4340`, `src/fight/hitbox.cpp`): both passes
  (move record via skeleton + `fn @ 0x1B4210` offset shift, node array via the `0x2B0AC8` map),
  with the quirks kept: ids ≥ 0x6f reuse the previous bone/source, the count reloads only after
  processed entries, skipped entries keep last frame's point. Facts in frame_data.md.
- Hurtbox builder `hurtbox_build` (`fn @ 0x1B4538`, `src/fight/hurtbox.cpp`): writes **both** box
  points (byte 0 of a list entry → B, byte 1 → A — complementary to `fn @ 0x1B4340`), the 14
  sphere centres (bone table `0x2AFD08`, y nudges on spheres 8/11) and the 8 radius sources
  (table `0x2AFC90`, raw floats). Gates on `fighter+0x4c`: 0 skeleton, 6 node, other <8 collapse
  to own position (radius slots then read `fighter+0x00` — quirk), ≥8 no-op. The two special
  bones (`+0x610/+0x620`, skeleton pass with `(s16)fighter+0x40 == 4`) come from a VU0 matrix
  multiply of the `skel+0x700` matrix by a translated identity (`0x30B1F0`/`0x30B200`); ported
  through the shared float model (`fn @ 0x1D59D8/0x1D5958/0x1D57C0`). Bone helpers moved to
  `src/fight/bones.*`. All facts in frame_data.md "Hit and hurt boxes".
- Port lesson (cost a long debug): the VU0 multiply's **operand order matters** — the interpreter
  multiplies (vector lane, broadcast scalar) and `ee::mul` is operand-order sensitive
  (`mul(1.0, x)` can be one ulp below `mul(x, 1.0)`), so ports must keep the original's order.
  The diff test's own bookkeeping bug (a doubled translate) made the harness look wrong for
  hours — the harness VU0 model was exact throughout.

Suite: selftest 34, diff tests 19, disc tests 65.

**Next (engine):** remaining hit-test pieces — `fn @ 0x1C0C38` segment/sphere test (its last
distance test unread, smart agent has the geometry), `fn @ 0x1C0FB0` hit loop; or the animation
clock step in `fn @ 0x1A25A8`.

## 2026-12-03 (latest) — J4: hit detection ported (segment/sphere test + hit loop)

`src/fight/hittest.cpp`: `seg_sphere` (`fn @ 0x1C0C38`) and `hit_test` (`fn @ 0x1C0FB0`), both
bit-exact (diff tests `seg_sphere` 2000 samples full-range ints, `hit_test` with synthetic
boxes/spheres plus the authored `'s'` table branch; 60/300 loop samples produced real hits, so
the slot fill is covered). The last unread piece of `0x1C0C38` is now read: after the axis
rejects and the y-slab clip it is an x-z point-to-segment squared-distance test against `r²`,
all int32 with truncating divisions (details in frame_data.md). The authored box table is
`0x1CDF6B8`/`0x1CDF6C0`, row = `(u16)attacker+0x3c × 0x188`. Port note: `INT_MIN / -1` is UB in
C++ but INT_MIN on the EE — guarded in the slab clip.

Suite: selftest 34, diff tests 21, disc tests 65.

**Next (engine):** the hit consumer `fn @ 0x1A5A48` (gates, slot → reaction call) now has all its
geometry ported; or the animation clock step in `fn @ 0x1A25A8`.

## 2026-12-03 (latest) — J4: hit consumer + demo recorder ported

`src/fight/hitconfirm.cpp` (`hit_confirm` = `fn @ 0x1A5A48`) and `src/fight/demo.cpp`
(`demo_active`/`demo_bit`/`demo_record`/`demo_hit_event` = `fn @ 0x1A5A48`'s callee cluster
`0x25C028/0x215E60/0x25CAA0/0x1B4040/0x263D20`), all bit-exact. Diff tests: `hit_confirm`
(random fighters/globals, 185+ hit-path samples, the stale-`$a1` bit path ~20×),
`hit_confirm_demo` (forced hit with the demo playing — the recorder call site) and
`demo_recorder` (the recorder loop and hit event directly, 1000 samples). Full facts in
frame_data.md "Hit and hurt boxes".

Two Ghidra lies caught by the diff test, both delay-slot effects at `0x1A5AF0`/`0x1A5AE0`:
the second `fn_215E60` call runs with `$a1 = 0` (the `addiu $a1, 1` is in that call's own delay
slot), and on the demo-inactive path the first call's `$a1` is the stale slot-scan value (0 for
slot 0, 2 for slot 1). Also `attacker+0x4c == 6` tails when `defender+0x4c == 0` and
`defender+0x170 == attacker+0x170` — a check Ghidra dropped. Lesson: when Ghidra shows a constant
argument for a gp-bit test, check the raw delay slots.

Suite: selftest 34, diff tests 24, disc tests 65.

**Next (engine):** the reaction trigger after a recorded hit (who reads defender+0x173/+0x254 →
`reaction_pick`), or the animation clock step in `fn @ 0x1A25A8`.

## 2026-12-03 (latest) — J4: reaction-application leaves

Four small originals around the reaction application ported with diff tests (`diff_leaves.cpp`):
`fighter_count`/`fighter_at` (`fn @ 0x1B9DF8/0x1B9E08`, roster `u32@0x3560E0` + list
`u32@0x2A9420+(i+2)·4`, stride 0xf20 — `src/fight/fighters.cpp`), `moveset_record_alt`
(`fn @ 0x1A0308`, own-header record lookup), `reaction_whiff` (`fn @ 0x1A18C8`, queues move
0x8019 at frame 1) and `demo_throw_link` (`fn @ 0x1B2B40` + `fn @ 0x25C0F0`, demo-fighter
redirect of the throw link `+0x68`).

Surveyed the next layer: `fn @ 0x1A6348` is the per-frame reaction application (calls
`facing_update`, `reaction_pick`, `reaction_whiff`, `demo_throw_link` — all ported — plus the
frame walker `fn @ 0x1A1BF8` (376 instrs) → `fn @ 0x1A04C0` (frame-chain walk with sentinels
−0x8000/−0x7ffd/−0x7ffc, needs the requirement evaluators `fn @ 0x19DD08/0x1B4F38/0x1A4460` —
the smart agent's open requirement-id item) and the pose evaluator `fn @ 0x1B2438` (444 instrs).
`fn @ 0x1A25A8` (1846 instrs, 23 callees) is the whole per-fighter update. Both are multi-session
targets gated on the requirement system.

Suite: selftest 34, diff tests 28, disc tests 65.

**Next (engine):** the requirement evaluators (`fn @ 0x19DD08` first — it gates the frame walk),
then `fn @ 0x1A04C0`, then `fn @ 0x1A1BF8`/`fn @ 0x1A6348`.

## 2026-12-04 — J4: requirement system, command matcher and transition list documented

New spec [docs/specs/requirements.md](specs/requirements.md) (facts only), linked from `FORMATS.md` and
`frame_data.md`:

- **Move record +0x0c is the transition list** (verified): 0x14-byte entries `{u16 dir, u16 btn, ptr reqs,
  u16 target id, u32 flags, u8 first, u8 last, u8 start, u8 no-input}`; sentinels `0x8000` end, `0x8003` call
  a shared sub-list (`u32(fighter+0x58)+0x10c`), `0x8004` return. Harness check on `mid_fight2`: P0's list
  walked by the original `fn @ 0x1A04C0` returns the end entry idle and the LP entry (`id 0x10A` → record
  `0x135E438`) with an LP press patched into the input words.
- **`fn @ 0x1B5088`, all 263 condition ids** (jump table `0x30B270`), the hit-direction class cache
  (ids 2..0x17), the bone groups of `fn @ 0x1B4C60`, the move-group lists of `fn @ 0x1B4EC0`, and the list
  helpers `0x1A4298/0x1A43A0/0x1A4460/0x1B4F38/0x1B4FC8/0x1B5058/0x1B4C50`. Ids with bit 15 are **effects**,
  executed by `fn @ 0x1C1240` when an entry fires.
- **`fn @ 0x19DD08`, the command matcher**, with the per-fighter input words it reads (`+0x6ca` buttons,
  `+0x6cc/+0x6ce` numpad one-hot direction held/new, 256-frame history rings `+0x6ea/+0x8ea/+0xaea`, writer
  `fn @ 0x19DA48`, history `fn @ 0x19D8D8`), dashes `0x8001/0x8002` and command sequences `≥ 0x8005`.
- **`fn @ 0x1A04C0`** walk order, globals `0x3577D8/0x3577DC`, and the siblings `0x1A06F0`/`0x1A0840`.

Raw-code checks that differ from Ghidra: ids `0xbd/0xbf/0xc0/0xc1` use **unsigned** `%` (`divu`); id `0xbb`
advances the runtime RNG (`fn @ 0x2A2538`); ids `0x5a..0x5c` write `A+0x179 = 1`; id `0x68` with p ≥ 2 reads
roster entry `count − 2` regardless of p. Correction: `fighter+0x20c` is the x–z **distance to the opponent**
(1332.6 in the save = position difference), not a height — `frame_data.md` facing note fixed.

**Claimed (analysis, docs only — I don't touch `src/`/`tools/`):** `fn @ 0x1C1240` (effect table) and the
remaining `frame_data.md` §Open items (80 % flag / `+0x261`, block and crouch replays).

**Next (engine):** port `0x1B5088` + helpers (pure reads except the RNG and `+0x179`), then `0x19DD08`
(needs the input words of `0x19DA48/0x19D8D8`), then `0x1A04C0` with `0x1A0448` stubbed to the effect
applier once it is specified.

## 2026-12-04 (later) — J4: 80 % damage, guard and block column measured

Whole-frame replays from `mid_fight2` with P1 switched to pad input (`fighter+0x19d` 1 → 0 in a scratch
copy; `+0x19d` = input source, 0 pad / 1 CPU). Facts in `frame_data.md` ("Slot classification", "Guard mask"):

- `fn @ 0x1A4738` classifies each hit slot (raw-read): +0x29 guarded, +0x2b clean hit, +0x2c counter
  (defender in its attack's startup, or `+0x2c8` flags, or KO), **+0x2e (×0.8) = defender `+0x261` or
  `+0xC8 & 0x400`** — the record's +0x1d/+0x1e window. That is why the first three test hits did 80 %:
  P1 was in its stance window. Measured: hit after the window closed → 5 → 5; inside → 18 → 14.
- Block measured: P1's rush (0x412) on idle P0 → slot+0x29, 0 damage, `+0x256 = 1`, reaction from column
  **+0x48** (key 0x17), P0 `+0xC8 → 0x1052`. Counter measured: 16 → 19 with slot+0x2c, column +0x38.
- Guard mask `+0x156 = +0xC8 & 0x18` (`0x1AF168`): back → 0x1052, down-back → 0x3029, zero while the window
  is open or the opponent is behind.
- Harness gotcha (documented in `DIFF_HARNESS.md`): `--stub` values are base-0 — `80` is decimal.

Still open: the second reaction column (`+0xC8` bit 1 clear) and a crouching defender actually hit (the rush
whiffed over P0's crouch); the effect table of `0x1C1240` (claimed).

## 2026-12-04 (later) — J4: effect table of `fn @ 0x1C1240`

`requirements.md` §5.1: requirement ids with bit 15 are effects run when a transition fires (`0x1A0448`
calls `0x1C1240` with phase 1, then 0). Phase 1 = presentation only (effects 0x0c..0x21: visual effects at a
bone point); phase 0 = ~150 state writes on the fighter or its opponent (counters `+0x2d6..+0x2e0`,
`+0x16a`, `+0x326` timers, `+0xc8`/`+0x154` overrides, turning, position snaps, a record-copy effect 0x6e that
**writes moveset data in RAM**, RNG-using 0x66..0x68). Head raw-verified, table read from Ghidra with the
pointer arithmetic converted — the port's diff test is the check. Claim released: the requirement system
is fully documented; the remaining open items are listed in `requirements.md` §7 and `frame_data.md` §Open.

## 2026-12-04 (latest) — J4: pose evaluator ported

`src/fight/pose.cpp` (new): `pose_eval` = `fn @ 0x1B2438` (the per-frame blend-pose walk: ring of recent
move ids, tbl13c/tbl15c/tbl164 blend lists, per-pose type gates via the character table, apply writes
`fighter+0x2d4/+0x140` and the per-move counters) and `pose_slot_apply` = `fn @ 0x1AAA60` (2×8 slot table
at `0x2AE944`, bank by `fighter+0x3e & 1`, timer decay floored at 0, registration with timer `0x78`).
Layouts, walk rules and the raw-code traps are in `frame_data.md` "Poses". Diff tests `pose_slot_apply`
and `pose_eval` (synthetic records, full-RAM compare, span `0x358000`): green at 1000 samples, pose_eval
also clean at 3000. Suite: selftest 34, diff 30, disc 65.

Ghidra traps found on the way (all recorded in `frame_data.md`): the delay-slot `movn` at `0x1B2788` makes
the blend result decide the `a0 ≥ u19` pass (only `a0 == 0` passes unconditionally); the mode-7 path of
`0x1AAA60` skips the `0x2AE63C` gate; the e0≥2 rescan path advances `s3` twice.

**Next (engine):** the transition chain `0x1A04C0 → 0x1A1BF8 → 0x1A6348` waits on the requirement-system
analysis (with the smart agent); meanwhile independent J4 routines remain, e.g. the caller of `pose_eval`
in the animation update and the character-table gate inputs (`fighter+0x42/+0x48` producers).

## 2026-12-04 (latest) — J4: move-setup leaves ported

`src/fight/setup.cpp` (new): the six callees owned by `fn @ 0x1A25A8` (the move-setup step) —
`reaction_frame_count` (`0x1A09B0`, frames-in-reaction counter `+0x2CC` with limit `+0x2CE`),
`reaction_exit_ok` (`0x1A0AD0`, leave window `record+0x30..+0x31` vs `+0x94`), `move_clock`
(`0x1A0C28`, `+0x286 + trunc2(+0x2C2)` capped 0x42, record frames → `+0x2C4`), `move_clock_blend`
(`0x1A0C88`, `+0x2C4` from b's record, clamps `+0x2C4` → [0, 0x12C] and `+0x2C2` → [0x22, 0x42]),
`pos_from_source` (`0x1A1350`, `+0x00/+0x08` ← `+0x14/+0x1C` for modes 0/6, `+0xE00/+0xE08` for
modes < 8, nothing else) and `reaction_block_apply` (`0x1A13D0`, reaction-block sub-record →
`+0x314/+0x2AE/+0x2B0/+0x2B2/+0x2B4/+0x2B8/+0x2E8`, facing `+0x0E/+0x7E` turned by the block s16
unless mode ∈ {1,4,5}). Facts in `frame_data.md` "Move-setup leaves". Diff tests of the same names
(synthetic fighters/records/blocks, span `0x20000`): green at 1000–2000 samples; full suite
selftest 34, diff 36 green.

Raw-disasm traps found on the way (all recorded in the spec): the `bnel` at `0x1A09D8` skips **both**
stores — a changed reaction class leaves `+0x2CC` alone; the `blezl` at `0x1A0CC0` jumps straight to
the store, so both sides of the frame compare store b's frame count; the `bne` at `0x1A0AD8` runs the
record checks for every state **except** 3; `pos_from_source` copies nothing for modes ≥ 8; anim ids
0x1C/0x1D/0x1E each read their own block fields (`+0x1E/+0x20/+0x22`, sub `+0x04/+0x08/+0x0C`).

**Next (engine):** port the remaining `0x1A25A8` callees per `docs/specs/move_setup.md` (libm
shared routines inject as callbacks; `0x182820` speed smoothing and `0x1B3108` opponent pick port),
then `0x1A25A8` itself (7376 bytes; the freeze/slowdown counters `+0x148/+0x14a` are specced in
`transitions.md` §7). The transition chain `0x1A04C0 → 0x1A1BF8 → 0x1A6348` is specced in
`transitions.md` and goes next.

## 2026-12-04 — J4: move-transition chain documented (`0x1A6348 → 0x1A1BF8 → 0x1A04C0`)

New `docs/specs/transitions.md` (raw code, every branch target computed; checked with whole-frame replays):
the drivers `0x1A67B0`/`0x1A6918` (snapshots `+0x96 = +0x94`, `+0x5c = +0xb8` for every fighter first, P0/P1
order alternating with the frame counter), the per-fighter step `0x1A6348` (reaction header, opponent
choice, the five `0x1A1BF8` call sites, throw link), `0x1A1BF8`'s three queue kinds with exact field writes
and order — **2** fired entry, **3** look-ahead (temporary turn by record `+0x12`, follow-up list walked at
frame 1, input buffered up to 5 frames before the end entry's window), **4** end of move — the pickup gate
and start-frame rules by class type in `0x1A25A8`, the clock counters `+0x14a` (direction) / `+0x148`
(hold on record `+0x1f`), the fighter setup `0x1A16F8`, and the four `pose_eval` call sites with arguments.

Correction: a transition entry's `+0x12` (→ `fighter+0x322`) is the frame of the **current** move at which the
queued move takes over, not the new move's start frame (`requirements.md` §1 fixed). Replays: LP buffered at
frame 22 waits until frame 26; a press at frame 20 is ignored; class type 0x400 continues at old frame + 1.

**Next (engine):** port `0x1A04C0` (+ `0x1B5088`, `0x19DD08`, `0x1C1240`) → `0x1A1BF8` → `0x1A6348`; the
chain's diff tests can reuse the replay stubs in `transitions.md` §10. Open items: `transitions.md` §11.

## 2026-12-04 — J4: opponent choice ported (`0x1B3D18` + pickers)

`src/fight/opponent.{h,cpp}`: `opponent_pending_swap` (the pending-opponent swap of the move-setup
step), `opponent_pick` (nearest-angle pick), `opponent_fallback_pick` (nearest `+0x20C` pick) and
`fighter_list_base` (`0x25C0C0`). Diff tests `opponent_pending_swap` / `opponent_pick` /
`opponent_fallback_pick` / `fighter_list_base` (synthetic fighter list, records and state object;
`+0x20C`/`+0xE04` biased into the gate bands so the 1000/1500/2000 boundaries are hit): green;
full suite selftest 34, diff 41, disc 65.

Three spec corrections in `move_setup.md`, all caught by the diff test against raw disasm (the
subagent spec was wrong on each): `0x1B3D18`'s record flag-word tests are **bit 19** live early-outs
(`lui 0x8` = `0x00080000`, not the "dead bit-31" read); the pickers' rise gate keeps a candidate
`u16 +0x2E4 < 60` with rise `≥ 1000.0` only when `float +0x20C ≥ 1500.0` (the `bc1tl` delay slot is
nullified when the test fails — branch-likely); and the angle metric minimises the **absolute**
s16 difference (`~` only for negative deltas, again `bltzl` nullification — negative counted
`|δ|−1`), not "angles below the reference". Also: the pick loop runs `count+1` times for `count ≥ 0`
(`count = 0` still tests the list head); the fallback's `count ≤ 0` path loops on the caller's `a1`
(unspecified — port returns the initial pointer). **Rule of thumb: a delay slot of a `*l`/`bc*tl`
branch runs only when taken.**

**Next (engine):** position-follow family `0x1A0DE0`/`0x1A1188` (+ shared `0x182820` speed
smoothing, `0x182CC8`, `0x1847D0`), yaw `0x1A0D40` (+ `0x184A98`/`0x1844D8`), then `0x1B1550`
(launch arc, needs the wall query `0x189D18`) and `0x1B9E50` (ground probe), then `0x1A25A8`
itself. The transition chain `0x1A04C0 → 0x1A1BF8 → 0x1A6348` is specced in `transitions.md` and
goes next.

## 2026-12-04 — J4: speed smoothing + the keyframe family ported

`speed_smooth` (`0x182820`): per-frame `+0xDB8` smoothing — game-state gate
(`0x357830` ∈ {4,5,6,8,9,0xE..0x10,0x12..0x14}), context blend `*(0x2A9420)` when
`s16 fighter+0x3C != 0` else `*(0x2A9424)` (the `movn` at `0x182808` — the spec line had it
inverted), move-id 0x562C/0x562E special case, 10-step lerp. Diff test green.

`src/fight/keyframe.{h,cpp}` + `src/sdk/modf.{h,cpp}`: `keyframe_scale` (`0x182CC8`),
`keyframe_row_decode` (`0x184508` — the compressed keyframe codec: linked 16-bit control words
(low 9 bits = next-word offset), 4-bit delta codes with second-nibble repeats, 12-bit absolute
code 7, per-element s1 scaling; diff-tested on random garbage bitstreams, green first run),
`keyframe_sample` (`0x1847D0`) and `sdk::modff` (`0x297A90` — **modff, not frexp** as the
subagent spec claimed). Two spec corrections: the sampler's gate blends rows int/int+1 whenever
`frac >= 1e-5` unless mode ∈ [1,7] with `0x2DFBBC` outside {0x2DFC44, 0x2DFC84} (which forces a
direct row); and the parameter vector has a hole at +0xC (elements at 0,4,8,0x10,0x14,0x18 —
the same offsets `0x182CC8` scales). Diff tests `speed_smooth`, `keyframe_scale`,
`keyframe_row_decode`, `keyframe_sample`, `sdk_modff`; full suite selftest 34, diff 46, disc 65.

**Next (engine):** SDK `cosf` (`0x297988`) + `sinf` (`0x297B30`) with their range reduction
(`0x298F30`) and polynomial kernels (`0x299448`/`0x299EF0`) — the critical path for the
position-follow family `0x1A0DE0`/`0x1A1188` (specs ready in `move_setup.md`). Then yaw
`0x1A0D40` (+ `0x184A98`/`0x1844D8`), `0x1B1550` (launch arc, needs wall query `0x189D18`),
`0x1B9E50` (ground probe), then `0x1A25A8` itself. The transition chain `0x1A04C0 → 0x1A1BF8 →
0x1A6348` is specced in `transitions.md` and goes next on the other agent's side.

## 2026-12-04 (later) - J4: trig family, position follow and opponent snap ported

SDK trig family (`src/sdk/trig.{h,cpp}`, commit `a17d3ac`): `cosf`/`sinf` (`0x297988`/
`0x297B30`), range reducer `rem_pio2f` (`0x298F30`) with the pi/2 word split, correction
levels and the ipio2 table (computed from pi, verified word-by-word against the ROM at
`0x353BB0`), both polynomial kernels (`0x299448`/`0x299EF0`). Bit-exact for `|x| <= 201.06`;
the Payne-Hanek band (`0x2995A0`) is documented unported (no fight-core caller reaches it).
Diff tests `sdk_cosf/sdk_sinf/sdk_kernel_cos/sdk_kernel_sin/sdk_rem_pio2f`, reducer green
at 6000 samples. Spec appended to `docs/specs/sdk_libm.md`.

`src/fight/follow.{h,cpp}`: `reaction_follow` (`0x1A0DE0`, commit `328965c`) - keyframe
position deltas at blends t and t-1 rotated by the fighter facing, blended onto the anchor;
mode-not-in-{0,6} fallback (mode < 8 copies +0xE00/+0xE08). `reaction_snap` (`0x1A1188`,
commit `42e6e72`) - frame-0 keyframe pair rotated by the other fighter facing placed at
+0x14/+0x1C, +0x30C/+0x310 seeded with 1/16 of the remaining offset, +0x2BC = 16. Both
green first run; ports take a caller-provided frame address (the original keeps its frame on
its stack). Suite: selftest 34, diff 53.

**Next (engine): the yaw family `0x1A0D40` via `0x184A98`/`0x1844D8` - this needs VU0.**
Transcribed `fn_00184A98` (170 instrs): modff(t); gate (mode in 1..7 with `0x2DFBBC` live
skips the frac gate, else `frac < [0x355AF0]` picks a single `keyframe_row_decode(src,
0x2D96A0, trunc(t), 9)`, else rows trunc(t)/trunc(t)+1 into `0x2D96A0`/`0x2D9CA0`); each
row feeds s16[+0xC..0x10] through `fn_1D68C0`/`fn_1D5C60`/`fn_252B88` (angles scaled by
s16 * `[0x355AF4 or AF8]` * 2^-15) and the two-row case blends via `fn_252D38(out+0x20,
sp+0x00, sp+0x10, frac)`. `fn_1844D8(m)` = `fn_252C28` (rows scaled by their first element
via `fn_1D4DB8`, then Euler-style float math) then `atan2f(-sp[8], sp[0])` - atan2f is
already ported. The VU0 pieces: `fn_1D4DB8`/`fn_1D4DD8` are trivial scalar quad multiplies
(dst[i] = src[i] * f12); `fn_1D68C0` (quaternion from angle) and `fn_1D5C60` (quaternion
compose, `vmulaz.xz`/`vmaddx.xz`) both call `fn_1D4C60` - the VU0 cos macro: transforms the
angle (x < 0: x + pi/2, else pi/2 - x, pi/2 float at `0x35515C`), evaluates the 4-term
polynomial with the **public Sony VU0 sinf coefficients** at `0x2B6330` (verified: 1/6,
1/120, 1/5040 Taylor values - no game-specific constants needed) plus a `vsqrt`/`vsubq`
sqrt(1-x^2) tail. PROBED (2026-12-04): `fn_1D4C60(x)` leaves `vf28 = (sin x, cos x, 0, 0)` -
with `a = x < 0 ? x + pi/2 : pi/2 - x`, `y = a + c3*a^3 + c2*a^5 + c1*a^7 + c0*a^9` accumulated
in that order (table at `0x2B6330` = (2.601887e-6, -1.980741e-4, 8.3330255e-3, -0.16666656)),
then `vf28.x = +/-vsqrt(1 - y*y)` (sign of x; ACC.y = 1 via `vaddaw`, `vmsuby`, `vsqrt`,
`vaddq`/`vsubq` on the x<0 flag). Interpreter facts: `qmtc2.ni` writes the GPR's 4 words
(x = value, yzw = 0); `vmr32.w` copies lane x to lane w. `fn_1D68C0(dst, A)` writes the 4x4
Y-rotation matrix rows +00 (1,0,0,0), +10 (0,c,s,0), +20 (0,-s,c,0), +30 (0,0,0,1);
`fn_1D5C60(dst, src, A)` composes a Y rotation onto src (per row
`(x,z) <- (c*x + s*z, c*z - s*x)` via ACC). The whole chain is now transcribed and specced:
**docs/specs/yaw_chain.md** (fn_1A0D40/184A98/1844D8/252C28/252B88/252D38 slerp + the VU0
helpers, with the port plan). `vsqrt` = single rounded `ee::sqrt` in the interpreter and
`ps2float` is an alias of `t4r::ee`, so the port needs no new float model - only `acosf`
(`0x297CA8`) as one more sdk routine. Then `0x1B1550` (launch arc, needs wall query `0x189D18`),
`0x1B9E50` (ground probe), then `0x1A25A8` itself. The transition chain `0x1A04C0 ->
0x1A1BF8 -> 0x1A6348` is specced in `transitions.md` and goes next on the other agent's side.

## 2026-12-04 (evening) - J4: acosf + sqrtf ported (yaw chain unblocked)

`acosf` (`0x297CA8` + kernel `0x298228`) and `sqrtf` (`0x299310`) ported as
`t4r::sdk::acosf/ieee754_acosf/ieee754_sqrtf` (`src/sdk/acos.cpp`, `src/sdk/sqrt.cpp`),
facts in `docs/specs/sdk_libm.md`. Two traps found and recorded: the wrapper's POSIX
domain-error path (errno + handler value) is unreachable from the fight core (slerp clamps
first) so it is not ported; and the kernel calls the **software** `sqrtf`, which differs from
the hardware `sqrt.s` model by 1 ulp - using `ee::sqrt` fails the diff test in the large
bands. The wrapper returns +0.0f for finite `|x| > 1` (probed), NaN for NaN/Inf. Suite:
selftest 34, diff 56, all green.

Next (this agent): the yaw chain per `docs/specs/yaw_chain.md`'s port plan (`sdk/vu0`
helpers -> `fight/yaw.cpp`), then `0x189D18` (wall query) + `0x1B1550` (launch arc), then
`0x1B9E50` (ground probe). The transition chain `0x1A04C0 -> 0x1A1BF8 -> 0x1A6348` is the
other agent's (started 2026-12-04).

## 2026-12-04 (evening) - J4: move-transition chain ported (`0x1A04C0 -> 0x1A1BF8 -> 0x1A6348` + drivers)

`src/fight/requirements.{h,cpp}` and `src/fight/transitions.{h,cpp}` (commits `39ae0e0`,
`8ebff62`, `b8f6e9d`, `8475655`; `requirements.*` first landed inside `f2636f5`):
- `command_match` (`0x19DD08`: single steps, dashes `0x8001/0x8002`, command sequences
  `>= 0x8005`), `req_list_has/positional/all`, `req_class_cache_clear` (`0x1B4FC8`,
  `0x1B4F38`, `0x1A4460`, `0x1B5058`);
- `transition_walk` (`0x1A04C0`) + `transition_effects` (`0x1A0448`);
- `transition_queue` (`0x1A1BF8`: kinds 2/3/4, the look-ahead turn and wraps) +
  `pose_ring_reset` (`0x1B2378`);
- `transition_step` (`0x1A6348`: hit taken, opponent choice, the demo pad/CPU walk paths,
  KO whiff, throw link);
- `transition_phase` / `transition_phase_roster` (`0x1A67B0` / `0x1A6918`).

The requirement evaluator `0x1B5088` and the effect table `0x1C1240` are **callbacks**
(`TransitionHooks`); the diff tests install the same stand-ins as HLE stubs on the original
side. Everything else runs the real ported callees (facing, pose_eval, moveset records,
reaction class/pick/whiff, demo link). Diff tests in `tools/diffharness/diff_requirements.cpp`:
`fight_command_match`, `fight_req_list_helpers`, `fight_transition_walk`,
`fight_transition_queue`, `fight_transition_step`, `fight_transition_phase`. All compare the
whole RAM image below `0x358000` (or the test window) and are green. Full suite: diff 62
passed. Every spec statement used was re-read against `build/re/disasm.s`. The spec held,
with small additions in `requirements.md` §5 (the 0x3fff skip looks for `0x8000` even inside a
sub-list, the mode-7 test reads the whole first word, the raw return values of `0x19DD08`, and
the bypass in sequences).

**Claimed by this agent (Angelo's assignment, 2026-12-04):** `0x189D18` (wall query) +
`0x1B1550` (launch arc), then `0x1B9E50` (ground probe), then the `0x1A25A8` dispatcher once its
callees are green. The yaw chain stays with the other agent.

**Next (engine), open:** port `0x1B5088` (263 condition ids, `requirements.md` §3) and
`0x1C1240` (effects, §5.1) to replace the two callbacks; both are large and independent.

## 2026-12-04 (evening) - J4: stage floor query and launch arc ported (`0x189D18`, `0x1B1550`)

- `stage_floor_height` (`0x189D18`, `src/fight/stage.cpp`, commit `88eb273`). It is a **floor** query,
  not the "wall query" of the earlier notes. It returns the highest plane height among the collision
  polygons whose x-z outline contains the point. New spec `docs/specs/stage_floor.md` (cell and polygon
  layouts, the fan-area inside test at 0.1 %, the plane height through `1/ny`). Diff test
  `fight_stage_floor_height` green (3000 synthetic scenes).
- `launch_arc` (`0x1B1550`, `src/fight/launch.cpp`, commit `e67f652`). Diff test `fight_launch_arc`
  green (3000 samples). Two corrections to `move_setup.md`, read on the raw code and confirmed by the
  test: the `(A−1)` factor is **7.0**, not 10; the word `460C0004` is `sqrt.s`, and its NaN fallback to
  the SDK `sqrtf` cannot trigger on the PS2 FPU.

**Next (this agent):** `0x1B9E50` (ground probe), then the `0x1A25A8` dispatcher.

## 2026-12-04 (late) - J4: fighter view probe ported (`0x1B9E50`); dispatcher prep

- `fighter_view_probe` (`0x1B9E50`) with `view_point_test` (`0x201130`) and `view_sphere_test`
  (`0x200F40`), `src/fight/view.cpp`, commit `5e646d9`. The "ground probe" of the earlier notes is a
  **camera view test**: a sphere around the fighter's body, transformed by the view matrix at
  `0x1CC9800` and tested against the mirrored view volume at `0x2C66A0`. A fighter in mode 1..7 that
  is out of view skips the move-setup step. New spec `docs/specs/view_probe.md`. The old
  `move_setup.md` section is marked superseded. It had four errors: the mode-6 early returns give 0,
  the `+0x19B` test is inverted, the radius is 1000 not 1008, and there is no stale-register path.
  Diff tests `fight_view_sphere_test` and `fight_view_probe` are green (4000 samples each).
- Dispatcher prep: the remaining small callees of `0x1A25A8` are ported in `setup.cpp`
  (`0x1A4C18`, `0x1B94B0`, `0x189798`, diff test `setup_clears`). `0x1BB590`/`0x197DC8` are global
  getters (`move_setup.md`).
- Note: the full diff suite now takes over 10 minutes. Run it in the background, or filter by prefix.

**Job 4 status (`0x1A25A8` itself): waiting on the yaw chain.** Every callee of `0x1A25A8` is in
`src/` now **except `0x1A0D40` (yaw, via `0x184A98`/`0x1844D8`)**, which is the other agent's
(`yaw_chain.md` port plan). Once `fight/yaw.cpp` lands, this agent ports the dispatcher (7376 bytes;
spec `move_setup.md` + `transitions.md` §6/§7, open item `transitions.md` §11.1). Then it diff-tests it
end to end against the interpreter, with `0x1B5088`/`0x1C1240` still callbacks if they are not ported.

## 2026-12-04 (night) - J4: yaw chain ported (`0x1A0D40` via `0x184A98`/`0x1844D8`)

- `src/sdk/vu0.{h,cpp}`: `vu0_sincos` (`0x1D4C60`), `rot_y_write` (`0x1D68C0`), `rot_y_compose`
  (`0x1D5C60`), `quad_scale`/`quad_scale3` (`0x1D4DB8`/`0x1D4DD8`). The VU0 sin polynomial needs one
  more `a2` multiply per successive term: `a + (c3·a)·a2 + (c2·a)·a2² + (c1·a)·a2³ + (c0·a)·a2⁴`;
  `rot_y_compose`'s `sqc2` stores whole quads, so y/w ride through unchanged. Diff tests
  `sdk_rot_y_write`, `sdk_rot_y_compose`, `sdk_quad_scale` green.
- `src/fight/yaw.{h,cpp}`: `quat_axis` (`0x252B88`), `quat_slerp` (`0x252D38`), `quat_matrix` +
  `quat_yaw` (`0x252C28`/`0x1844D8`), `yaw_params` (`0x184A98`), `reaction_yaw` (`0x1A0D40`). Diff
  tests `fight_quat_axis`, `fight_quat_slerp`, `fight_quat_matrix`, `fight_yaw_params`,
  `fight_reaction_yaw` green (f0, the quaternion at frame+0x20 and the row scratch compared).
- Corrections to `yaw_chain.md`, all re-read against the raw disassembly:
  - the two-row path decodes rows `trunc(t)` and `trunc(t)+1` - the `bc1f` delay slot at `0x184B34`
    reloads `f0` with `modff`'s integer part (an earlier note claiming "always rows 0/1" was wrong);
  - the live-pointer check applies to modes 1..7 only: with mode >= 8 the branch at `0x184AE4` skips
    the `sltu` at `0x184AEC` and the delay slot leaves `a0 = 0`, so mode >= 8 takes the fraction
    gate directly like mode 0;
  - `0x184A98` writes only the 4-word quaternion at `a1+0x20` (the caller's frame); the matrix block
    and intermediate quaternions live on its own stack. `0x252C28` reads `m[0..3]` only (the earlier
    "reads m[0..11]" note was wrong, and the diff test proves it with 12 random words at `m`);
  - verified ROM floats: pi `0x40490FDB` (`0x355AF4/AF8`), pi/2 `0x3FC90FDB` (`0x35515C`), 1e-5
    `0x3727C5AC` (`0x355AF0`/`0x355C00`), VU0 sin table `0x2B6330 = {0x362E9C14, 0xB94FB21F,
    0x3C08873E, 0xBE2AAAA4}` (the public Sony coefficients).
- `0x182820` (called by `0x1A0D40`, result discarded) is a pure query (`0x1BB590` reads one global)
  and is omitted in the port.

**Job 4 unblocked:** every callee of `0x1A25A8` is now in `src/`; the dispatcher itself is the other
agent's per the split (Angelo, 2026-12-04).

## 2026-12-04 (late) - J4: CPU AI cluster opened (`docs/specs/ai.md`, src/fight/ai.*)

- Chosen by Angelo as this agent's next cluster. Discovery: the CPU input path is
  `0x19F200` (jump table on `fighter+0x19D` at `0x30A000`) -> `0x1C3A08` -> `0x1C3940`, which
  sets the globals `0x35617C` (self fighter), `0x356178` (per-port AI block `0x361060 +
  0x480*port`) and `0x356180` (context fighter, `f+0x60` or `f+0x68` in a demo), runs the core
  `0x1C3E60`, and emits `state`/`edge` halfwords from the AI block's `+6`/`+8`.
- `docs/specs/ai.md`: entry chain, AI block map, the action queue at `0x365CE0` (12-byte
  entries), the d-pad table `0x30C4D0`, and the small leaves. The core `0x1C3E60` (1528 B, 28
  callees, `0x1C3E60..0x1D35C0` region ~30 KB) is being mapped - next reads: `0x1C3A28` (the
  per-frame AI timer tick, fully transcribed, not yet written up), then the core itself.
- Ported with diff tests (`fight_ai_*`, all green): `ai_round_gate` (`0x1C3E28`),
  `ai_self_334_nonzero` (`0x1C46C0`), `ai_update_buttons` (`0x1D0C38`), `ai_queue_scan`
  (`0x1CA168`, callback per pending entry), `ai_queue_nth_fired` (`0x1CB650`, parity-chosen
  scan direction - the `bne` at `0x1CB660` goes backward on !=), `ai_step_direction`
  (`0x1C46D0`, scripted direction sequence; the limit compares the NEW step, the entry offset
  the old one times 4).
- Decoded but not yet ported: `0x1CB720` (random fired-entry pick; needs `0x1CB650` done +
  `0x1C4548`/`0x1CB5B0`), `0x1D34C0` (needs `0x1CD1A8`), the twins `0x1D2860`/`0x1D2958`
  (probability-gated callbacks at `AI+0xAC`/`AI+0xB0`), `0x1C3A28`.

## 2026-12-05 - J4: CPU AI batch 3 - the fire cluster (all green, pushed)

- Ported with diff tests (`fight_ai_*`, 11 tests, 800 samples each): `ai_direction_entry_word`
  (the shared entry tail of `0x1C46D0`), `ai_install_direction` (`0x1C4458` - `limit == 1`
  applies the entry without keeping the sequence), `ai_set_timer_44` (`0x1C3458`),
  `ai_fire_action` (`0x1C4548`), `ai_action_notify` (`0x1CB5B0`) and `ai_queue_pick`
  (`0x1CB720`). Facts in `docs/specs/ai.md`.
- Two decoding traps found only by differential testing (the interpreter was right both times):
  the `lui 0xFFFB`/`ori 0xFFD8` table constant is `-0x40028` (header = `tablebase +
  8*(id-0x8005)`), and `0x1CB5B0`'s payload test is `lui 0x40` = bit `0x00400000`, not bit 30.
  The `bnel ..., +1` idiom (branch-likely with the OR in its delay slot) means the OR rides the
  tested bit.
- Harness note: `--dump addr:len` only prints rows for full 16-byte lines (len must be >= 16).
- Next in the AI cluster: the twins `0x1D2860`/`0x1D2958` and the per-frame tick `0x1C3A28`
  (both fully transcribed), then the core `0x1C3E60` and the behaviour leaves.

## 2026-12-05 - J4: CPU AI batch 4 - the twins and the per-frame tick (all green, pushed)

- Ported with diff tests (`fight_ai_*`, 13 tests): `ai_prob_callback` (the twins `0x1D2860` /
  `0x1D2958` as one function with the callback slot as argument) and `ai_frame_tick`
  (`0x1C3A28`, the per-frame tick: timer decrements, the `0x50`/`0xEC` flag pair, the two rand
  gates, the `0x27C` history shift, the tail halfword bumps). Facts in `docs/specs/ai.md`.
- Diff-test callbacks must be ROM functions (the interpreter traps outside `.text` and on text
  writes): `fn_00257D70` (`jr ra; lw v0,0(a0)`) hands the test full control of the result.
- The tick's tail is the nastiest scheduling yet: guard branches skip the register updates
  (`daddu a1, t1` etc.) while the always-run delay-slot stores re-store those registers, so the
  final halfwords are the bump or a stale `lh` neighbour depending on the guard. The
  `AI+0x50`-clear path probes `lbu(a1 + 0x254)` through the low half of `AI+0x320` itself.
  Both were found only by differential testing; the interpreter was right every time.
- Harness note: branch-likely nullifies its delay slot only when NOT taken; a taken likely
  branch executes it like any branch (that reading settled the `0x64` rearm and the `0x50`
  zeroing).
- Next in the AI cluster: the core `0x1C3E60` (needs `0x1CD1A8` for `0x1D34C0`) and the
  behaviour leaves (`0x1CBF50`...`0x1D35C0`).

## 2026-12-05 - J4: move-setup step ported (`0x1A25A8`), Job 4 done

- `t4r::fight::move_setup` (`src/fight/move_setup.cpp`) ports the whole dispatcher: the pickup gate,
  the clock step (and the `+0x148` hold), the pickup resets, the start frame per class type, the
  bit-27 height handover, the carried yaw and the 16 facing rules, the position step, the 60-entry
  reaction-kind table (`0x30A0C0`), the `+0x14C` chain counter and the tail.
  - Full spec: `docs/specs/move_setup_step.md`. It closes `transitions.md` §11.1 and corrects §6 on
    class 0x0400 and on the classes above 0x2000.
  - The ten callees with their own worlds are passed in as `MoveSetupHooks`. The defaults are the
    ports.
- Diff tests (`tools/diffharness/diff_move_setup.cpp`), both green:
  - `fight_move_setup`: 6000 samples. The heavy callees use identical logging stand-ins on both
    sides. All 16 class types and all 64 kinds are reached; the fewest samples per kind is 34.
  - `fight_move_setup_e2e`: 3000 samples. Every callee is real (view probe, facing, launch arc,
    speed, floor, follow and snap fallbacks). Modes 0 and 6 are left out, so the keyframe paths of
    yaw and follow are not exercised here; each has its own test.
  - A planted one-entry error in the kind table failed the first test at once.
- Still callbacks elsewhere: `0x1B5088` (requirement ids) and `0x1C1240` (effects), used by the
  transition chain. No requirement call is reachable from `0x1A25A8`.

**Next (this agent):** the pickup driver `0x1A6990` and the fighter setup `0x1A16F8` (both call
`0x1A25A8`; `transitions.md` §6, §8), then `0x1B5088`/`0x1C1240` to retire the callbacks.

## 2026-12-05 - J4: CPU AI batch 5 - queue-adjacent leaves (all green, pushed)

- Ported with diff tests (`fight_ai_*`, 17 tests): `ai_self88_arm` (`0x1CD1A8`),
  `ai_scan_1400_pick` (`0x1D3468`), `ai_countdown_268` (`0x1D34C0`) and `ai_scan_always_pick`
  (`0x1CD268`). Facts in `docs/specs/ai.md`.
- Two more branch-likely traps, both caught by the interpreter: a taken likely branch DOES
  execute its delay slot (so the `bltzl` clear at `0x1D3504` runs exactly when the count is
  negative), and a likely branch's target may be the instruction right after the slot - the
  `0x1CD268` scan gate jumps straight to the scan when `AI+0x18 >= 3`.
- Next in the AI cluster: the leaves `0x1D0C70`/`0x1CFEE0`/`0x1CBF50` need their callee layer
  first: `0x1C50B8`, `0x1C8FA8`, `0x1CD1F0`, `0x1CBA60`, `0x1CBB98`, `0x1CBD98`, `0x1C7130`
  (disassembly pulled into `build/ai_batch6.s`, scratch). Then the bigger leaves and the core
  `0x1C3E60`.

## 2026-12-05 - J4: CPU AI batch 6 - move-list collectors (all green, pushed)

- Ported with diff tests (`fight_ai_*`, now 22 tests): `ai_self88_arm_2` (`0x1CD1F0`),
  `ai_move_flag_test` (`0x1C9F58`), `ai_collect_12c` (`0x1CBA60`), `ai_collect_14c`
  (`0x1CBB98`) and `ai_collect_220` (`0x1CBD98`), plus the shared move-list walk. Facts in
  `docs/specs/ai.md`.
- **R5900 quirk, now recorded**: `mult` also writes `rd = LO` (the interpreter has modeled it
  all along, `ee.cpp` case 0x18). Three "compiler dead mults" in this batch were live because
  of it - always check the rd field of a `mult` before calling it dead.
- Three more misreads caught by the interpreter: `lui 0x10` is `0x00100000` (the collect bit
  is 20, not 16); a branch target off-by-one in `0x1CD1F0` (three magic ids return 0x8000);
  and the `0x1CBB98` `lbu rec+0x1D` gate only rejects when the byte is set, `lh self+0x40`
  is 0 and the entry rand `fp >= 0xD`.
- `0x1C50B8` ported the same day (`ai_state_id_in_set`, `fight_ai_state_id_in_set` sweeps all
  65536 state ids green). Remaining callees of the AI leaves: `0x1C8FA8` (~2 KB) and
  `0x1C7130` (~7.8 KB) - disassembly in `build/ai_callees.s` (scratch). Then the leaves
  `0x1D0C70`/`0x1CFEE0`/`0x1CBF50` and the core `0x1C3E60`.

## 2026-12-05 - Tasks for the other agent (post-Job-4, non-AI, no overlap)

- Own queue (from the Job 4 entry): pickup driver `0x1A6990`, fighter setup `0x1A16F8`,
  then `0x1B5088`/`0x1C1240` to retire the transition-chain callbacks.
- Round flow and timer: the game-flow state machine `0x198DD0` (~30 action states, called
  from the per-state handlers `0x19C1B0`/`0x1AB240`/`0x1BB6D0`...) is mapped as structure
  only in `main_loop.md`; no spec yet. J4 lists "rounds and timers" as unported.
- Juggle / wall / ring-out: no spec anywhere; find the routines from the reaction/hittest
  callers and spec them (the plan's J4 line names them).
- The J4 acceptance spine: the mode-4 fight handler `0x1DEB40`/`0x26BD88` per-frame
  subsystem sequence, then the stateful whole-frame comparison from the save-state captures
  (strategy already written in `main_loop.md` "Next (J4)").
- Input mapper `0x197590` (first candidate in `main_loop.md`).

## 2026-12-05 - J4 (Job 5): pickup driver and fighter setup ported (`0x1A6990`, `0x1A16F8`)

- `src/fight/pickup.{h,cpp}` (commit `19fd9f0`): `pickup_phase` (`0x1A6990`), `throw_pickup`
  (`0x1A1820`, the throw partner's reaction) and `fighter_setup` (`0x1A16F8`). The step
  (`0x1A25A8`), the queue (`0x1A1BF8`) and the requirement evaluator under the hit-condition walk
  are `PickupHooks`; the step defaults to `move_setup`.
- Diff tests (`tools/diffharness/diff_pickup.cpp`, 3000 samples each, whole RAM below `0x358000`):
  `fight_throw_pickup`, `fight_pickup_phase` (1428 throw pickups, skip flag and special mode
  covered), `fight_fighter_setup` (override ids and pair links covered). One planted bug per
  routine failed its test within a few samples.
- Spec: `transitions.md` §6.1 (throw pickup), §8 step 3 (the override: `c = u16@0x2AE610` in 2..7
  picks `0x8004, 0x1DC, 0x1FB, 0x220, 0x20A, 0x231`, table `0x30A310`) and the driver details (the
  second loop always starts at index 0, the count is read before the skip test). §11.3 closed.

**Next (this agent):** Job 6, `0x1B5088` (requirement ids) and `0x1C1240` (effects).

## 2026-12-05 - J4 (AI batch 7): queue fill `0x1C8FA8` ported (`ai_queue_fill`)

- `src/fight/ai.{h,cpp}`: `ai_queue_fill` (`0x1C8FA8`) fills the action queue at `0x365CE0`
  from the move list (`ai_move_list_walk`), per sub-entry: frame window `lh self+0x94` in
  `lbu sub+0x10..0x11`; gate value `(lhu sub+8 + lh(self+0x40)*0xC00 + 1) & 0xFFFF` picks a
  probability class - the original's binary-search switch has 126 special values in six
  classes (60 `rand&0xFFF < 0xCC`, 17 `< 0x199`, 9 `(rand&0xA0)==0`, 1 `(rand&0x70)!=0`,
  36 gated on `AI+0x3C4` with `< 0x400` drawn only when set, 3 never) and passes otherwise;
  a passing gate runs `0x1A4460` (the evaluator `0x1B5088` is a `ReqEval` parameter like the
  transitions hook); accepted entries write `moveset_record` to `queue+4` (even when the
  record's `+4 & 0x800000` then drops the entry), clear the fired halfword and store the sub
  pointer, aborting the whole walk at 180 accepted. Spec: `ai.md` "Queue fill".
- The switch table was extracted by walking the decision tree in the disassembly with a
  mini-executor and cross-checked against a full 65536-value behavioural probe in the
  interpreter (nine RNG setups per value) - the two agreed exactly. The committed test
  `fight_ai_queue_fill_gates` re-runs the full sweep (four probes per value separate all
  seven classes; return, RNG state and queue bytes compared). `fight_ai_queue_fill` runs the
  random move-list world with random requirement lists (0x1B5088 stubbed with the
  requirements tests' predicate). `fight_ai` suite now 25/25.

**Next (this agent):** the two big AI callees `0x1C7130` (~7.8 KB, caller `0x1CBF50`) and the
leaves `0x1D0C70`/`0x1CFEE0`/`0x1CBF50`, then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 8): leaves `0x1D0C70` / `0x1CFEE0` ported (`ai_fill_and_pick`, `ai_button_arm`)

- `src/fight/ai.{h,cpp}`: `ai_fill_and_pick` (`0x1D0C70`) - the state-`0x7402` leaf: arms the
  timers, points `AI+0x80` at `[self+0xC0]`, fills the queue, then two RNG gates around the
  queue scans (callbacks `0x1CAE88` = always 0 - dead branch - and `0x1CAE78` =
  `lw [entry+8]+0xC & 0x400`) with `ai_queue_pick` on a count. `ai_button_arm` (`0x1CFEE0`) -
  gates on `AI+0x94`/the core's context byte, then `ai_self88_arm` or the `self+0x17F` block
  (`ai_self88_arm_2` + a `lh AI+0x356`/`0x3A4` draw gate, or the `lhu AI+0x8 & 0xF000`
  direction copy). Spec: `ai.md` "Behaviour leaves".
- Trap for future readers: `0x1CFEE0`'s `bnel` at `0x1CFF20` has the `0x1CFF34` `beqz` as its
  target and reloads `v0 = lw AI+0x9C` in its delay slot, so the `b != 0` path also runs the
  `AI+0x9C` test - reading the tree without the delay slot says otherwise. The interpreter
  caught it (the diff test failed exactly where the naive reading diverges).
- Diff tests: `fight_ai_fill_and_pick` (random move-list world, req lists stubbed, context
  carrying the entry table at `+0xC`) and `fight_ai_button_arm` (random gate fields).
  `fight_ai` suite now 27/27.

**Next (this agent):** `0x1D0DD0` (357 lines, the other `0x1C8FA8` caller), then `0x1CBF50`
with its big callee `0x1C7130` (1951 lines), then the core `0x1C3E60`.

## 2026-12-05 - J4 (Job 6): requirement conditions and effects ported (`0x1B5088`, `0x1C1240`)

- Conditions (commit `e018dbd`): `src/fight/conditions.{h,cpp}`, `req_condition` (`0x1B5088`, raw v0)
  and `req_condition_pass`, with `bone_group_match` (`0x1B4C60`), `height_correction` (`0x1AF0F8`) and
  the layer query `stage_layer_min_height` (`0x18A750`). Diff tests `fight_req_condition` (every id
  at least 80 times, biased until only the constant ids are one-sided), `fight_bone_group`
  (exhaustive), `fight_height_correction`, `fight_stage_layer_min_height`. `requirements.md` §3 is
  verified, with the corrections the test found (raw return values, 0x31/0x32, 0x55, 0x6d, 0xd7).
- Effects: `src/fight/effects.{h,cpp}`, `req_effect` (`0x1C1240`) with `effect_once` (`0x1C1188`)
  and the small callees inlined (`0x1A1B90`, `0x18DE48`, `0x1AC530/48/60`, `0x186C28`). The callees
  outside the fight core (sound, particles, rumble, text, camera, scene graph, transform) are
  `EffectHooks`, no-ops by default; the pose evaluator defaults to the port. Diff test
  `fight_req_effect`: every id 0..0xc0 in both phases, 25 samples per id and phase (9650), whole RAM
  below `0x358000` plus the staging block at `0x361040`. Found by the test: `0x1A1B90` looks the
  record up on F, not on O. A mutation check caught three of three planted bugs (after biasing
  `F+0x644` to ±0 for id 0xab). `requirements.md` §5.1 is now verified and rewritten from the raw
  code (phase 1 in full; the turn helper; 0x5b, 0x69, 0x8b, 0xa5..0xa8, 0xab, 0xbf made exact).
- Real routines end to end: `fight_transition_walk_e2e` (`0x1A04C0` with its own `0x1B5088` and
  `0x1C1240` vs `transition_walk` with the ports; about a quarter of the walks fire an entry that has
  effects) and `move_hit_condition_e2e` (`0x1A4298` with the real `0x1B5088`). Only the facing
  routine, the layer query and the effects' outside callees are stand-ins there. A planted effect
  bug fails the walk e2e.
- Defaults: `transition_default_hooks()` = {`req_condition_pass`, `req_effect_default`};
  `pickup_default_hooks()` = {`pickup_default_step`, `pickup_default_queue` (the transition queue
  with those hooks), `req_condition_pass`}. The synthetic predicates stay in the older unit tests
  because they reach every list shape.
- Shared test fixtures: `tools/diffharness/condition_world.h` (the condition world),
  `effect_stubs.h` (the effect stand-ins, log at `0x10400`), `transition_world.h` (input,
  sequences, entries).

- Job 5.1 (the input mapper `0x197590`, last item of the 2026-12-05 task list) needs nothing: it was
  ported on 2026-12-03 as `input_remap` (`src/fight/input.cpp`, diff test `input_remap`); that list
  item was stale.

**Next (this agent):** Job 7, round flow and timer (`0x198DD0` and its handlers).

## 2026-12-05 - J4 (AI batch 9): req probe and frame decide ported (`ai_move_list_has_req`, `ai_frame_decide`)

- `src/sdk/rand.{h,cpp}`: `rand_pick` (`0x20E038`) - `r = rand_lcg()`, `state = 0x3569D8`,
  `0x3569D8 = state*5 + 3`, `p = n * ((r + state) & 0x7FFF)` (the `mult` writes `rd = LO`),
  `p = n >= 0 ? p : n + 0x7FFF` (the `movn` keys on `n`, unlike `0x1CB720`'s inline pick
  which keys on the product's sign), return `p >> 15`.
- `src/fight/ai.{h,cpp}`: `ai_move_list_has_req` (`0x1CD0A8`) - walks the entry table at
  `lw (lw self+0xC0)+0xC` probing `0x1B4FC8` per record; `count == 0` skips the entry, it
  does not abort the scan. `ai_frame_decide` (`0x1D0DD0`) - the frame leaf: opening gates,
  the `0x51` req branch, the queue fill, the gate ladder over `AI+0x32C/0x330/0x328` and the
  tail that picks through the mask table at `0x30C3B0` / jump table at `0x30C3E0`, the three
  scan callbacks (`0x1CA2F8/0x1CA478/0x1CA8F8`) and the post-scan tail. Spec: `ai.md`
  "Req-list probe" and "Frame decide leaf".
- Traps the interpreter caught (all four were naive-reading bugs in the first draft): the
  first gate block's mask is `0x200000` (`lui 0x20`) and with `lbu [core+0xC0]+0x30 == 0` it
  jumps straight to the `lh core+0x94 < lbu [core+0xC0]+0x31` test, skipping the `0x607`
  and `AI+0x328 & 0x10000` tests; the second block's `lw AI+0x32C & 0x100000` keeps the
  initial code `0x80` (return 0); `AI+0xA4`, `AI+0x98` and `AI+0x318` are stored on *every*
  path because their stores sit in **plain** (not likely) branch delay slots; the `sw
  AI+0x40 = 0` at `0x1D0E24` is unreachable. The scan callbacks' `$s0 = lw P+4` gates are
  live (an earlier reading mistook them for the scan's own queue pointer), and `0x1CA478`
  tests `w & 0x10000`, not `w & 1` - the wrong bit changed `AI+0xA8`, which changed whether
  the post-scan calls `0x1CB720` (which draws).
- Diff tests: `fight_ai_move_list_has_req` (random move-list world with req lists) and
  `fight_ai_frame_decide` (random gate fields, context bytes, RNG; the req evaluator is the
  usual HLE stub). `fight_ai` suite now 29/29.

**Next (this agent):** `0x1CBF50` (103 lines) with its big callee `0x1C7130` (1951 lines),
then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 10): second queue fill and collect leaf ported (`ai_queue_fill_2`, `ai_queue_cancel`, `ai_collect_and_fill`)

- `src/fight/ai.{h,cpp}`: `ai_queue_cancel` (`0x1CA218`) - the fired-flag cancel walk over
  `AI+0xA4` entries through the `AI+0xB4` code pointer, subtracting from `AI+0xA8`.
  `ai_queue_fill_2` (`0x1C7130`) - the second fill: `rand() & 7` skip-once rule against
  `lw AI+0x88`, the same frame window / gate classes / req list as `ai_queue_fill` (all four
  gate trees were walked and match the `ai_move_gate` table, so the port shares one helper),
  and the chained list: the table's `0x8000` terminator can hand off to
  `lw moveset_record(lhu term+8)+0xC` when it passes its own frame window and names a record
  other than `lw self+0xC0`, with `lbu sub+0x10 < 2` replacing the frame window there and
  the `self+0xB8`/`self+0x58` swap for ids with bit `0x8000` (restored at exit).
  `ai_collect_and_fill` (`0x1CBF50`) - the core's collect-and-fill leaf: collector choice
  `0x124` -> `0x144` -> (`0x78 != 0`: none) -> context byte `[self+0xC0]+0x30` / `ai_collect_220`,
  then the fill, then the scan tail gated on `lw AI+0x34 >= 0xDD` and `lw AI+0x430` in {3, 4}.
  Spec: `ai.md` "Second queue fill and leaf".
- Traps the interpreter caught: `AI+0x70` gets `lh self+0x94` in the fill call's delay slot
  (never the fill's return); `AI+0xA4 =` fill return lands through a **plain** `bnez` delay
  slot, so on every path - a likely-branch misread here starved the scan of entries and hid
  the `AI+0x430` in {3, 4} gate in the tail; the interpreter also refuses `jalr` targets
  outside `.text`, so the tests use the game's own constant-1 leaf `0x1CA2D0` as the
  `AI+0xB4` pointer instead of a RAM stub.
- Diff tests: `fight_ai_queue_fill_2` (move-list world plus a chained table at `0x5700` with
  a group entry, terminator swap sometimes via the `0x8000` indirection, cancel pointer half
  the time) and `fight_ai_collect_and_fill` (collector timers and context byte random, both
  `AI+0x34` sides, `AI+0x430` 0..5). `fight_ai` suite now 31/31.

**Next (this agent):** the AI core `0x1C3E60` (384 lines, disasm in `build/ai_core.s`).

## 2026-12-05 - J4 (AI batch 11a): behaviour leaf 0x1D0028 ported (`ai_behavior_1d0028`)

- `src/fight/ai.{h,cpp}`: `ai_behavior_1d0028` (`0x1D0028`) - the core's behaviour code `0x11`
  leaf: head gate on the context byte `[lw core+0xC0]+0x1D`, `lw AI+0x1C < 2` and a
  `rand & 0xFFF < lh AI+0x382` draw; the `0x6000` store rule on `lh self+0x82 < 0x4000` with
  `lw AI+0x2C < -10`; the `(lbu ctx+0x1E) - lh core+0x94 < 0x15` fall; the `>= 0x6001` block
  (`core+0x261` clear, the `0x4040/0x4020` parity pick, the `AI+0x8C = -2` failing-gate path);
  and the 0x1001 chain ending in `ai_set_timer_44(8)` plus the `self+0x40 == 7` /
  `ai_self88_arm` / rand-parity button stores. Spec: `ai.md` "Behaviour leaf fn @ 0x1D0028".
- Reading trap: the store at `0x1D0248` is `sh a0, 6(v1)` where the branch delay slot at
  `0x1D0240` reloads `v1` from the AI global - the listing's `lw` target is easy to misread as
  `a3`; the interpreter confirms the store lands on `AI+6` (a direct call with `v1 = 7` traps
  as an unaligned store at 13, so the game never runs that encoding with a stale `v1`).
- Diff test: `fight_ai_behavior_1d0028` (boundary table for `lh self+0x82`, both sides of every
  gate, plus deterministic seeds that walk the 0x1001 chain into the `self+0x40 == 7` store
  with the LCG started at 0). `fight_ai` suite now 32/32.

**Next (this agent):** the remaining core callees, small first: `0x1D35C0`, then `0x1C5F68`, `0x1D1F08`, `0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1D2CC8`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core itself. (`0x1D3468`, `0x1D34C0`, `0x1CD268` and `0x25C028` were already ported in earlier batches.)

## 2026-12-05 - J4 (AI batch 11b): behaviour leaf 0x1D35C0 ported (`ai_behavior_1d35c0`)

- `src/fight/ai.{h,cpp}`: `ai_behavior_1d35c0` (`0x1D35C0`) - gates on `lw AI+0xC4 < 0` and
  `lw AI+0xAC != 0`, draws one rand (`lh AI+0x374` gate), then calls the constant -1 leaf
  `0x1C2D58`; the result mapping therefore always returns 0 and the queue-pick / button-store
  arms behind it are dead code. Spec: `ai.md` "Behaviour leaf fn @ 0x1D35C0".
- Diff test: `fight_ai_behavior_1d35c0` (both gate sides, random LCG state; the RAM compare
  catches the rand state advance). `fight_ai` suite now 33/33.

**Next (this agent):** `0x1C5F68` (167 lines, jump tables + a 556-line helper `0x1C47E0`), then `0x1D1F08`, `0x1B9898`, and the rest of the core callees.

## 2026-12-05 - J4 (AI batch 11c): behaviour leaf 0x1D2CC8 ported (`ai_behavior_1d2cc8`)

- `src/fight/ai.{h,cpp}`: `ai_behavior_1d2cc8` (`0x1D2CC8`) - the core's behaviour code `0x15`
  queued-special leaf. Armed flag `lw AI+0x258`; frame window, gate and requirement gates on
  the entry at `lw AI+0x25C` (queue sub-entry layout); then the `lh self+0x82 < 0x2000`,
  `lbu rec+0x30` vs `lw AI+0x298` and `lh self+0x94 < lw AI+0x264` checks, the
  `ai_fire_action`/`ai_action_notify` fire with payload `lw AI+0x260`, and the `AI+0x258`
  clear rules (the frame-early `return 1` keeps the flag). Spec: `ai.md` "Behaviour leaf
  fn @ 0x1D2CC8".
- Key finding: the leaf's 490-line switch tree over `(lhu entry+8 + lh self+0x40 * 0xC00 + 1)
  & 0xFFFF` is **the same gate table as the queue fills** (`ai_move_gate`). Proved by a
  scratch mini-interpreter (`build/simtree.py`) that walks the tree's raw words for all
  65536 gate values - every class matches the `0x1C8FA8` table, so the port reuses
  `move_gate_pass`.
- Diff test: `fight_ai_behavior_1d2cc8` (7 deterministic gate-class iterations, forced fire
  and frame-early-return iterations, random seeds elsewhere; req evaluator HLE'd as in the
  queue-fill tests). `fight_ai` suite now 34/34.

**Next (this agent):** `0x1C5F68` (167 lines + helpers `0x1C54B8/0x1C5538/0x1C5588/0x1C55F0/0x1C5E68` and the big `0x1C47E0`), then `0x1D1F08`, `0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core itself. (`0x1D2CC8`'s closure is now fully ported.)

## 2026-12-05 - J4 (AI batch 12a): state-id predicates 0x1C54B8 / 0x1C5538 / 0x1C5588 / 0x1C55F0 ported

- `src/fight/ai.{h,cpp}`: four predicates on the context state id `x = lhu(lw core/self+0xC0
  + 0x14)`, the small leaves of the `0x1C5F68` subtree: `ai_state_set_1c54b8`,
  `ai_state_set_1c5538` (ROM table 0x30BFC0), `ai_state_window_1c5588` (window
  `lhu core+0x94 in [8,16]` + ROM table 0x30C0E0) and `ai_state_pick_1c55f0` (rand gate on
  `s16(AI+0x34A)/2` + ROM table 0x30C210, returns 0/1/2/5/10). Spec: `ai.md` "State-id
  predicates".
- Reading trap: all three jump tables send the out-of-range index to the return-**0** pad,
  and the `0x30C0E0` table has a second block of 1-entries at indices `0x36..0x48` - a
  truncated table dump hid it until the diff test caught it. Tables dumped with
  `build/dumpwords.py <lo> <hi>` (full extent: entries * 4).
- Diff tests: `fight_ai_state_set_1c54b8`, `fight_ai_state_set_1c5538`,
  `fight_ai_state_window_1c5588`, `fight_ai_state_pick_1c55f0` (boundary edge tables +
  random seeds). `fight_ai` suite now 38/38.

**Next (this agent):** the `0x1C5F68` subtree's big pieces: `0x1C56E0` (483 lines, stack-array filler used by `0x1C5E68`), `0x1C5E68`, `0x1C47E0` (555), then `0x1C5F68` itself; then `0x1D1F08`, `0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core.

## 2026-12-05 - J4 (AI batch 12b): candidate collector 0x1C56E0 ported

- `src/fight/ai.{h,cpp}`: `ai_move_candidates_1c56e0` - the `0x1C5E68` helper that walks the
  sub-entry list at `lw(lw self+0xC0 + 0xC)` (0x8000 end, 0x8003 groups of `lbu+0x12` records
  at `lw(lw self+0x58 + 0x10C) + lhu(+8)*0x14`), stores up to 6 gate-and-requirement-passing
  record pointers to `out` and returns the count. `move_gate_pass` was split so the class
  evaluation (`gate_class_pass`) is shared. Spec: `ai.md` "Candidate collector".
- Fact: the `0x1C56E0` gate tree (0x1C578C..0x1C5DE8) is the **same table** as the queue
  fills' - verified by walking all 65536 values through the original instructions with
  `build/simtree2.py`. Trap found on the way: the tree's merge tests `$a3` (register 7) and
  the default path **accepts** (a3=1 from the 0x1C5790 delay slot); an earlier scratch-sim
  register mix-up had made the default look like reject.
- Diff tests: `fight_ai_move_candidates_1c56e0` (seeded list + req stubs + gate-class pool)
  and `fight_ai_candidates_1c56e0_gates` (full 65536-value x 4-probe sweep pinning every
  class by pass/fail signature and RNG consumption). `fight_ai` suite now 40/40.

**Next (this agent):** `0x1C5E68` (decoded, needs this collector - ready to port), then `0x1C47E0` (555 lines), then `0x1C5F68` itself; then `0x1D1F08`, `0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core.

## 2026-12-05 - J4 (AI batch 12c): candidate pick 0x1C5E68 ported

- `src/fight/ai.{h,cpp}`: `ai_candidate_pick_1c5e68` - the consumer of the collector: two
  gates (`lw AI+0xF4 < s16(AI+0x346)-1`, rand `& 0xFFF < s16(AI+0x34C)`), then
  `ai_move_candidates_1c56e0` into a 6-word buffer; empty list clears AI+0x11C/0x120 and sets
  AI+0xF4 = -1, else AI+0xF4++ and a second LCG at global 0x3569D8 (`g*5+3`) picks
  `buf[((rand+g)&0x7FFF)*count >> 15]`; installs AI+0x100/0x11C/0x120. Spec: `ai.md`
  "Candidate pick".
- Diff test `fight_ai_candidate_pick_1c5e68` (seeded list + gates + second-LCG global; the
  original's buffer lives on its own stack above kRam, so the port's buffer region is
  restored before the ram compare - the choice is pinned via AI+0x120). `fight_ai` 41/41.

**Next (this agent):** `0x1C47E0` (555 lines; callees 0x1B4FC8/0x1C4458/0x20E038/0x2A2538 all ported), then `0x1C5F68` itself; then `0x1D1F08`, `0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core.

## 2026-12-05 - J4 (AI batch 12d): move select 0x1C47E0 ported

- `src/fight/ai.{h,cpp}`: `ai_move_select_1c47e0` - frame-window + gate + req(0x5C/5A/5B/5D)
  filter over the same sub-entry list, up to 16 candidates, `sdk::rand_pick` selects one and
  its req id decides the return (3/1/2/head/lhu(sel+2)&0xF/0x8005-with-ai_install_direction).
  Third copy of the queue-fill gate table (proved identical over all 65536 values with
  `build/simtree3.py`). Spec: `ai.md` "Move select".
- Diff test `fight_ai_move_select_1c47e0` (seeded list, req lists biased to {0x5D} and heads
  >= 0x8005 so the install path runs; buffer on the original's stack restored before the ram
  compare). `fight_ai` 42/42.

**Next (this agent):** `0x1C5F68` itself (167 lines, its subtree is now all ported); then `0x1D1F08`, `0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core.

## 2026-12-05 - J4 (AI batch 12e): move request 0x1C5F68 ported - subtree complete

- `src/fight/ai.{h,cpp}`: `ai_move_request_1c5f68` - the core's queued-move behaviour: mode
  `s16(self+0x14C)` selects between the candidate-pick/fire path (>0), the state-predicate
  paths (0x1C54B8/0x1C5538/0x1C5588/0x1C55F0, <=0), the rand/4 fire (5/1/2/6) and the
  collector+select path; fires via `ai_fire_action`, installs via the select. Completes the
  `0x1C5F68` subtree (predicates, collector, pick, select all ported in batch 12). Spec:
  `ai.md` "Move request".
- Reading trap: the `bnel` equality test is a likely branch - its `sh AI+6` delay slot runs
  only when not equal (Ghidra got this right, but it is easy to misread as a plain branch).
- Diff test `fight_ai_move_request_1c5f68` (modes -2..2, changed/unchanged, state ids in and
  out of the predicate sets, req bias, seeded pick/select inputs). `fight_ai` 43/43.

**Next (this agent):** `0x1D1F08` (subtree 746 lines, incl. `0x1CAFC0` 289); then `0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core `0x1C3E60` itself.

## 2026-12-05 - J4 (AI batch 13): direction/context leaves for the 0x1D1F08 subtree

- `src/fight/ai.{h,cpp}`: `ai_state_set_1c53c8`, `ai_state_set_1c5470` (context state-id
  sets), `ai_mode_gate_1d0da0` (AI+0x328/0x2A0 gate), `ai_context_count_1d3528` (counts the
  20 AI+0x2C0 slots equal to the current context, gated on demo/mode and context+0x30),
  `ai_direction_pick_1d2ae0` (side-flag decision + install of the 0x30C520 sequences).
  Spec: `ai.md` "Direction and context helpers".
- Reading traps: the 0x1D2AE0 distance path needs AI+0x40C **and** AI+0x410 both zero; the
  function returns -1 (v0 from the AI+0x64 store), and callers pass param only -1/0/1.
- Diff tests `fight_ai_state_set_1c53c8`/`_1c5470` (full 65536-id sweeps),
  `fight_ai_mode_gate_1d0da0`, `fight_ai_context_count_1d3528`,
  `fight_ai_direction_pick_1d2ae0`. `fight_ai` 48/48.

**Next (this agent):** `0x1CAFC0` (289 lines) then `0x1D1F08` itself; then `0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 14): queue behaviour 0x1CAFC0 + SDK fptoui 0x29F110

- `src/sdk/cvt.{h,cpp}`: `sdk::fptoui_sat` (0x29F110/0x29E780) - IEEE-bits -> u32
  saturating conversion (+Inf and exp >= 32 -> 0xFFFFFFFF; NaN/negative -> 0). Diff test
  `sdk_fptoui_sat` sweeps every exponent x mantissa corners x signs (5520 patterns).
- `src/fight/ai.{h,cpp}`: `ai_queue_behaviour_1cafc0` (the 0x1D1F08-subtree dispatcher for
  state 0x31F/0x10F/0x217/0x412/0x706 with the guard staging at AI+0x268/0x26C) and its
  three queue callbacks `ai_entry_test_1cac98/1cacc8/1cad48`. Spec: `ai.md` "Queue
  behaviour".
- Reading traps: the 0x10F staging only runs when lw AI+0x1C < 3 (>= 3 scans 0x1CAD48);
  the inline rand_pick sequences use the R5900 `mult rd` form = `sdk::rand_pick`.
- Diff test `fight_ai_queue_behaviour_1cafc0` (all states, forced rand_pick==0 and
  %50==0 draws, queue/sub seeding). `fight_ai` 49/49.

**Next (this agent):** `0x1D1F08` itself (167 lines; all callees now ported); then
`0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`,
`0x1C6200`; then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 15a): 0x1CAAA8 entry-test chain (0x1C9F58, 0x1A43A0, 0x1D1EE8)

- `src/fight/ai.{h,cpp}`: `ai_flag_hit_1c9f58`, `ai_req_chain_first_1a43a0` (req-node
  walk, ReqEval callback), `ai_entry_test_1caaa8` (queue-entry reject chain),
  `ai_queue_scan_1d1ee8` (plain scan + 0x1CAAA8 callback). Spec: `ai.md` "Queue entry
  test chain".
- Reading traps fixed: `lui $v0, 0x80` is 0x00800000 (bit 23), not bit 31 - the flags
  reject bit is bit 23; the first req node is `lw sub+0x18` itself (the entry branch
  skips the +0xC). Both were found with interpreter traces (temp register dump in the
  trace line, reverted).
- Diff tests: `fight_ai_flag_hit_1c9f58`, `fight_ai_req_chain_first_1a43a0`,
  `fight_ai_entry_test_1caaa8`, `fight_ai_queue_scan_1d1ee8` (HLE for 0x1B5088).
  `fight_ai` 53/53.

**Next (this agent):** `0x1D1F08` itself (167 lines; all callees now ported); then
`0x1B9898`, `0x1CDF00`, `0x1D05F0`, `0x1D2190`, `0x1CE380`, `0x1CEC80`, `0x1CF5C8`,
`0x1C6200`; then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 15b): 0x1D1F08 queue-side behaviour (+ 0x1B3F80, 0x1C5088)

- `src/fight/ai.{h,cpp}`: `ai_behavior_1d1f08` (the queue-side behaviour: demo gates,
  scripted-self gate, 0x1C53C8/0x1C5470 state gates, rand-gated scan+pick, the
  0x1D2034 tail with the 0x1C5088 decision and the rand path ending in 0x1D2AE0(-1) and
  `lw AI+0x8C -= 10`), plus leaves `ai_self_scripted_1b3f80` and `ai_context_gate_1c5088`
  (reads self from the global 0x35617C, no argument). Spec: `ai.md` "Queue-side
  behaviour".
- Reading traps fixed: `beqz lw AI+0x29C` jumps *to* the 0x1C53C8 call (the state gate is
  skipped only when 0x29C != 0 with 0x2B0 >= 0 and lw AI+0x1C < 4); `lui 0x40` at
  0x1D2130 is bit 22, not bit 6; the rand path returns 1 (the branch skips the `v0 = 0`
  delay slot); the 0x1B3F80 loop checks only index 0 of 0x3577F8.
- Diff tests: `fight_ai_self_scripted_1b3f80`, `fight_ai_context_gate_1c5088`,
  `fight_ai_behavior_1d1f08` (HLE for 0x1B5088). `fight_ai` 56/56.

**Next (this agent):** `0x1B9898` (886 lines); then `0x1CDF00`, `0x1D05F0`, `0x1D2190`,
`0x1CE380`, `0x1CEC80`, `0x1CF5C8`, `0x1C6200`; then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 15c): 0x1CE380 action-list select

- `src/fight/ai.{h,cpp}`: `ai_move_select_1ce380` - the action-list select: frame-window
  filter (`lbu entry+0x10 <= lh self+0x94 <= lbu entry+0x11`), the move-id gate
  (`id = lhu entry+8 + lh self+0x40 * 0xC00 + 1`; the switch classes are identical to the
  0x1C8FA8 gate, so the port reuses `ai_move_gate`/`gate_class_pass` - verified identical
  by a symbolic walk of the switch over all 65536 ids), the req-list collect
  (`0x1A4460`), the reset paths, the `lh AI+0x36A` rand gate, the `rand_pick` pick, the
  `lbu rec+0x30` checks and the fire+notify. Spec: `ai.md` "Action-list select".
- Reading traps fixed: the empty-collected-list branch (`blez` at 0x1CEB0C) lands *past*
  the `lh self+0x82` test and returns 0 (v0 zeroed before the return branch), so the
  0x82 test only runs on a non-empty list; the 0x36A gate-fail path returns **1** (the
  `bnez` delay slot at 0x1CEB58 loads v0 = 1); the pick uses a **fresh** draw (the
  gate-pass branch lands on a second `0x2A2538` call), i.e. exactly `sdk::rand_pick`;
  the `sw AI+0x124+1` at 0x1CEBE4 is a delay slot and survives into the fire path.
- Diff test: `fight_ai_move_select_1ce380` (HLE for 0x1B5088). `fight_ai` 57/57.

**Next (this agent):** `0x1CEC80`/`0x1CF5C8` (share helper 0x1CE298); then `0x1C6200`,
`0x1CDF00`, `0x1D2190`, `0x1D05F0`, `0x1B9898` (+ geometry cluster); then the core
`0x1C3E60`.

## 2026-12-05 - J4 (AI batch 15d): 0x1CEC80 / 0x1CF5C8 action-list siblings (+ 0x1CE298)

- `src/fight/ai.{h,cpp}`: `ai_move_select_1cec80` and `ai_move_select_1cf5c8` - siblings
  of 0x1CE380 on the AI+0x144/0x148/0x14C and AI+0x218/0x21C/0x220 lists (the move-id
  switch regions are byte-identical to 0x1CE380's, verified by normalized diff, so the
  port reuses `ai_move_gate`/`gate_class_pass`), plus the shared record gate
  `ai_rec_gate_1ce298`. Spec: `ai.md` "Action-list siblings".
- Reading traps fixed: likely-branch delay slots execute when taken - the 0x1CE298 tail
  is reached with `v1 = self` on every path (the taken delay slots carry the `lw self`),
  and the `bnel` at 0x1CE348 returns 1 for `lhu rec+4` not in {0x10F, 0x51F}; the four
  0x1CEC80 b30-failure paths all write `sh AI+6 = lhu AI+8 & 0xF000` (taken delay slots);
  the 0x1CF5C8 rand-gate fail returns 1 (plain `bnez` delay slot). All confirmed with
  interpreter traces.
- Diff tests: `fight_ai_rec_gate_1ce298`, `fight_ai_move_select_1cec80`,
  `fight_ai_move_select_1cf5c8` (HLE for 0x1B5088). `fight_ai` 60/60.

**Next (this agent):** `0x1C6200` (+ 0x1B4F08); then `0x1CDF00` (+ 0x1CB7E8, 0x1CD318),
`0x1D2190`, `0x1D05F0`, `0x1B9898` (+ geometry cluster); then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 16a): queue-scan helpers and entry tests

- `src/fight/ai.{h,cpp}`: `ai_set_target_1c3440`, `ai_pair_list_hit_1c2c38`,
  `ai_context_pair_hit_1c2d38`, `ai_rec_flags_1caf08`, `ai_rec_gate_1cae90`,
  `ai_entry_test_1cad30/1ca990/1ca958/1cab78`, `ai_queue_scan_1cb4f0`,
  `ai_queue_scan_1cb440`, `ai_queue_pick_1cb7e8`. `0x1CB648` is a side-effect-free
  `return 0` stub; the port omits its call sites. Spec: `ai.md` "Queue-scan helpers
  and entry tests".
- Reading traps fixed (all confirmed with interpreter traces on the failing RAM):
  the 0x1CAF08 `bnel` at 0x1CAF38 targets the `lbu rec+0x30` check (bit-19-set also
  demands `b30 != 0`); its `bnez` at 0x1CAF78 resets `v0` in the delay slot so bit 17
  returns 0, and the tail `bnez`/`bnez` delay slots set `v0 = 1` (flag hit or f4 bit 16
  return 1); the `0x1C9F58` call passes the stale `rec` as `a0`, not the AI block;
  `lui 0x40` is bit 22 of `lw rec+8`; the 0x1CAE90 `beq` delay slot resets `v0 = a2 = 0`
  so `lbu obj+0x11 == 0xFF` returns 0, not 0xFF; the 0x1CB440 `bnez` at 0x1CB458 sends
  mode < 2 to the rand gate (mode >= 2 returns 0 without drawing).
- Diff tests: `fight_ai_set_target_1c3440`, `fight_ai_pair_list_hit_1c2c38`,
  `fight_ai_context_pair_hit_1c2d38`, `fight_ai_rec_flags_1caf08`,
  `fight_ai_rec_gate_1cae90`, `fight_ai_entry_test_1cad30/1ca990/1ca958/1cab78`,
  `fight_ai_queue_scan_1cb4f0/1cb440`, `fight_ai_queue_pick_1cb7e8`. `fight_ai` 72/72.
- Note: ninja did not rebuild `ai.cpp` after a host-side edit (container timestamp
  skew) - `touch src/fight/ai.cpp` before rebuilding when a change looks ignored.

**Next (this agent):** batch 16b: `0x1CC0E8`, `0x1CD318`, `0x1CDF00`; then `0x1C6200`
(+ 0x1B4F08), `0x1D2190`, `0x1D05F0`, `0x1B9898` (+ geometry cluster); then the core
`0x1C3E60`.

## 2026-12-05 - J4 (AI batch 16b-1): 0x1CC0E8 move check

- `src/fight/ai.{h,cpp}`: `ai_move_check_1cc0e8` - "is this move performable now?"
  (called only from 0x1CD318). Scans the action list at `lw(lw self+0xC0+0xC)` with
  0x8003 table expansion, frame window, the queue-fill gate table, and the entry's
  requirement list; on list end may re-point self+0x58/0xB8 and rescan `lw(rec+0xC)`.
  Spec: `ai.md` "Move check".
- Key verification: both copies of the gate binary search (0x1CC1DC and 0x1CC9C4 trees)
  were walked for all 65536 values with a mini-emulator (`build/walk1cc0e8.py`) and match
  `ai_move_gate` exactly - the port reuses `gate_class_pass`.
- Reading traps fixed: the entry `0x8000` check jumps straight to the list-end check
  (0x1CC888, not the s7=1 path); H2 (second-half req pass) checks the current entry's
  marker without advancing s0 (the `b` at 0x1CD054 targets 0x1CD060); the second-half
  exits restore self+0xB8 via `fp` (loaded unconditionally in the K delay slot).
- Test-side notes: self+0xB8 doubles as the moveset header for moveset_record (point it
  at the seeded ho header and give it +0x10C); terminator ids must stay inside the seeded
  arrays (direct id < count, or 0x8000|idx<8 indirect) or the test's own record writes
  hit protected .text.
- Diff test: `fight_ai_move_check_1cc0e8` (HLE 0x1B5088). `fight_ai` 73/73.

**Next (this agent):** batch 16b-2: `0x1CD318` (its helpers 0x1CB4F0/0x1CB440/0x1C3440/
0x1C2D38/0x1CC0E8 are all ported now); then `0x1CDF00`; then `0x1C6200` (+ 0x1B4F08),
`0x1D2190`, `0x1D05F0`, `0x1B9898` (+ geometry cluster); then the core `0x1C3E60`.

## 2026-12-05 - J4 (job 7, part 1): round flow, the live round and the round timer

Angelo's numbered jobs (5, 6, 7, …) are sub-jobs of milestone J4, not milestones J5/J6. The two job-6
commits `e018dbd` and `a871d0d` carry a wrong `J6:` prefix (pushed, not rewritten); from here on
commits say `J4:`.

- Spec `docs/specs/round_flow.md`: the round state machine is **`0x1BE1D0`** (called every frame from
  `0x19A3E8`), state `0x357830` / pending `0x357834`, 31 states through the table `0x30B8F0`.
  `0x198DD0` is not per-frame: it is the game-flow *action* the handlers call at round transitions.
  The **round timer** is `0x356064`, counted down in state 5 (`0x1BCB08`); the round ends on a KO,
  a double KO or the timer reaching 0, giving the result flags (`0x1BBC70`), the score in fighter
  `+0x8E`/`+0x90` (`0x1BBE70`), the match result in `G+0x2C..0x2E` (`0x1BBB28`) and the health
  carried to the next round (`0x1973E8`).
- Port `src/fight/round.{h,cpp}`: the tick and states 3, 5, 6, 7 plus the round-end routines; the
  other state handlers, `0x198DD0` and the presentation calls go through `RoundHooks::call`
  (addr + integer args).
- Diff tests `fight_round_tick` (6000) and `fight_round_end` (14000): 0 mismatches. Mutations of the
  close-win threshold and the mode-1 frame limit are caught; the `0x833` boundary mutation is not
  observable (the table at `0x309CC8` has the same value at indexes 6 and 7).

- Part 2 (same day): the pre-round states 0–2 (`0x1BC2A8`, `0x1BC4A0`, `0x1BC660`), the intro
  state 4 (`0x1BC888`, 151 frames, then state 5) and the after-round state 8 (`0x1BCC38`) are ported
  and wired into the tick; diff test `fight_round_states` (10000, 0 mismatches). Outside calls that
  take a stack buffer get `kRoundStackBuffer` on both sides.

- Part 3: every remaining state handler (9–0x1E: replay, match end, between rounds, the 0x357468
  block mode, fade, continue screens) plus `0x1BB840`, `0x1988C8`, `0x19C890`, `0x19ABB0`,
  `0x19B260`, `0x25C068`; the round tick now has no state left behind a hook (only presentation and
  `0x198DD0`). Diff test `fight_round_later` (12000, through the real tick). The test stubs return
  values from a generated table, sign-extended like a real callee (a zero-extended stub hid a
  `bltz` branch in state 0x15 at first).

- Part 4: the game-flow actions `0x198DD0` with the fighter reset `0x199E08` and `0x199C78`
  (`src/fight/round_actions.cpp`, spec `round_flow.md` §7). Diff test `fight_round_action` (8000, every
  action 0..0x23 plus out-of-range ones); the round tests now run the ported actions instead of a
  stub. The call log in the tests holds 256 calls (an action makes about 80).
- **Job 7 is done.** The round flow (state machine, timer, round end, match end, replay, continue
  screens, game-flow actions) is ported; what stays outside are presentation, camera, sound and the
  per-fighter subsystems the actions call.

## 2026-12-05 - J4 (job 8, part 1): the fighter-stage module located; two stage queries ported

- Traced with a whole frame from `build/mid_fight_mem.bin` (`--watch` on P0+0xE00): the fighter's
  position is written only by `0x1833D0` (root-motion step), reached each frame through
  `0x19A460` → `0x197EE0`. Its `0x183170` evaluates the skeleton and ends in `0x187808`, the
  body-against-stage collision (7.9 KB). The `0x182000–0x18C000` module is fighter body and stage
  code, not a camera. Map in the new spec `docs/specs/juggle_walls.md` §1.
- Ported in `src/fight/stage.cpp`: `stage_layer_max_height` (`0x18A228`) and `stage_object_height`
  (`0x18AC68`, masked collision objects with flags). Diff tests `fight_stage_layer_max_height` (3000)
  and `fight_stage_object_height` (4000), both green; the layer test is now shared with
  `fight_stage_layer_min_height`.

- Part 2a: the bone step `0x1873B8` (`src/fight/body.cpp`, `juggle_walls.md` §3): per-bone floor and
  ceiling with held heights and near-floor/ceiling bit masks. Diff test `fight_body_bone_step`
  (6000) green. The stage queries now also take a point by value (`stage_*_at`, `StagePoint`).

- Part 2b: the two-bone IK `0x186D78` (`body_two_bone_ik`, `juggle_walls.md` §4): limb bend toward a
  target, per-character bone lengths at `0x2D8270`. Diff test `fight_body_two_bone_ik` (8000) green.
  Quirks kept: the cross product's w lane survives into the rotation's row 0, and the lower-bend
  clamp tests a stale stack word (dead in practice).

- Part 3a: walls located (`juggle_walls.md` §5). The wall push is `0x1B8798` (six body points against
  the wall world at `0x2C5600`, up to 100 passes), applied to the anchor by `0x1B8C88`. Ported the
  layer-5 height clamp `0x1B9398` (`body_layer_clamp`, diff test `fight_body_layer_clamp` green).

- Part 3b: the wall segment test `0x1B7BB0` (`wall_segment_push`, `juggle_walls.md` §5.2): one body
  point against one wall quad, with the wall-hit records (angle list, side flags, strength). Diff
  test `fight_wall_segment_push` (8000) green.

- Part 3c: `0x1B8450` (`wall_point_push`, §5.3): one body point against the wall world, pass after
  pass; the broad phase `0x1952B0` and the wall-hit reaction `0x1B7838` are hooks for now. Diff test
  `fight_wall_point_push` (6000) green.

- Part 3d: the solver `0x1B8798` (`body_wall_push`, §5.4): six skeleton points pushed out of the
  walls, every point following each push, up to 100 passes; result in `f+0x5B0` and `f+0x650`. Diff
  test `fight_body_wall_push` (3000) green.

- Part 3e: the push application `0x1B8C88` (`body_apply_wall_push`, §5.5): a fighter's own push, or
  the longer push for a linked pair (demo pairing included). Diff test `fight_body_apply_wall_push`
  (6000) green. The wall chain from the six points to the anchor is now ported except the broad
  phase `0x1952B0` and the wall-hit reaction `0x1B7838` (hooks).

- Part 4: juggles located by a trace (`build/air_mem.bin` = mid-fight image after `0x1B1550(P0)`). The air
  step is inside the per-frame movement routine `0x1AF168`: gravity 6.0 per frame on `+0x2F0`, height
  `+0x304`, landing at height 0 (`juggle_walls.md` §6). The broad phase is mapped (§5.6). No ring-out
  routine exists (inferred, §7). The body collision `0x187808` sets the anchor height `+0xE04`.
- Harness notes: `--call` integers are decimal (`i:2790832` for 0x2A95B0); only the last `--watch` is
  kept; `--dump 0:0x2000000@file` saves an image after a call.

- Part 5: the turning and tracking leaves of `0x1AF168` ported (`src/fight/tracking.cpp`:
  `0x1AECD8`, `0x1AED10`, `0x1AED68`, `0x1AEDD0`, `0x1AEE98`, `0x1AEF40`, `0x1AF090`). Diff tests
  `fight_turn_leaves` (60000 samples) and `fight_track_leaves` (8000) are green. Mutations: 12 of 13 real
  ones killed; the two clamp `<`→`<=` ones are equivalent (both sides equal at the tie). Spec in
  `juggle_walls.md` §6.1.
- Harness note: `--iters` is a scale factor (1 = the test's own count), not a sample count.

**Next (this agent):** job 9 (frame spine) was requested on 2026-12-05. Then, for job 8: `0x1AF168`
whole, the broad phase `0x1952B0`, and `0x187808`.

## 2026-12-05 - J4 (AI batch 16b-2): the 0x1CD318 queue-scan callbacks

- All eighteen predicate callbacks `0x1CD318` passes to `0x1CA168`/`0x1CA218` are ported and
  diff-tested: the bit tests `0x1CA2D8/0x1CAD60/0x1CA6B8/0x1CA8F8/0x1CAD88/0x1CADE0/0x1CAE30`,
  the id/bit mixes `0x1CA9C8/0x1CAA08/0x1CAA50/0x1CA3B8`, the `0x1CA2F8` family
  (`0x1CA2F8/0x1CA6F0/0x1CA788`) and the chain-gated `0x1CA4B0/0x1CA590/0x1CA830`, plus the
  move classifier `0x1C9FA8` (state word `AI+0x32C`, selectors 0/1 inlined by the compiler).
  Spec section "Queue-scan callback set for 0x1CD318" in `docs/specs/ai.md`.
- Gotcha found while verifying: branch targets must be recomputed in hex, not guessed -
  `0x1C9FB4 + 4 + 6*4 = 0x1C9FD0` (the sel-0 body), and a misread there produced a whole
  wrong reading of `0x1C9FA8`. The interpreter trace (`ee.trace`) against a seeded RAM is the
  arbiter; `build/re/disasm.s` matched the ROM bytes exactly.
- `fight_ai` suite: 91 tests, 0 mismatches (18 new `fight_ai_entry_test_*`/`fight_ai_move_state_class_1c9fa8`).

**Next (this agent):** batch 16b-3: `0x1CD318` itself (rand-gated cascade over `AI+0x350..0x382`,
the callbacks above, `0x1CC0E8` -> `0x1C4458`, inline `rand_pick` on `0x3569D8`); then `0x1CDF00`;
then `0x1C6200` (+ 0x1B4F08), `0x1D2190`, `0x1D05F0`, `0x1B9898` (+ geometry); then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 16b-3): the move request `0x1CD318`

- `0x1CD318` (the AI move-request decision, ~370 C lines, goto style like `ai_move_check_1cc0e8`) is
  ported as `t4r::fight::ai_move_request_1cd318(ram, entry, eval)` and diff-tested
  (`fight_ai_move_request_1cd318`, 500 samples, 0 mismatches, full-RAM compare - the rand state at
  `0x304B94+0x58` and the second LCG state at `0x3569D8` are inside the compared window). Also
  ported the last callback `0x1CACF8` (`ai_entry_test_1cacf8`). Spec section
  "Move request fn @ 0x1CD318(entry)" in `docs/specs/ai.md`.
- Facts: gp globals AI `0x356178` / self `0x35617C` / core `0x356180`, direction slot `0x3561A0`,
  second LCG at `0x3569D8` (`state*5+3`, value `((rand+state)&0x7FFF)<<shift` then
  `(s3<t ? t : t+0x7FFF)>>15`); the per-character direction table `0x30BDD0 + 0x10*s16(self+0x40)`;
  the scan callbacks are `lui 0x1D` + signed `addiu` (the `jal` at `0x1CD870` takes `0x1CAE30`, not
  `0x1CAD30`); the `bgtz` at `0x1CD3B8` returns 0 (delay slot zeroes `v0`); `jal rand` delay-slot
  stores write the pre-call value (`AI+0x144 = 1`, `AI+0x60 = 4`).
- `fight_ai` suite: 92 tests, 0 mismatches.

**Next (this agent):** `0x1CDF00` (230 lines, callees all ported; disasm in `build/f_001cdf00.s`),
then `0x1C6200` (helper `0x1B4F08` = `x<0x6F ? lhu(0x2B0AC8+2x) : 13`), `0x1D2190` (needs
`0x1D2A50`, `0x1D1360`, `0x1D2BB8`), `0x1D05F0` (needs `0x1D02E0`, `0x1CA0E0`), `0x1B9898` (+
geometry); then the core `0x1C3E60`.

## 2026-12-05 - J4 (AI batch 17): the behaviour leaf `0x1CDF00`

- `0x1CDF00` (the core's behaviour code 0x12 leaf, 230 instructions) is ported as
  `t4r::fight::ai_behavior_1cdf00(ram, eval)` and diff-tested (`fight_ai_behavior_1cdf00`,
  600 samples, 0 mismatches, full-RAM compare). Gate order and the three inline
  second-LCG picks are in the spec section "Behaviour leaf fn @ 0x1CDF00()".
- The leaf test exposed two bugs in the batch-16a port of `0x1CB7E8` (its own test never
  reached the no-fire sum branch): the sum's second `+0x11/+0x12` difference reads the
  action descriptor `a3 = lw e+8` (0x1CB94C/0x1CB960), not the queue-entry bytes; and the
  function's three draws are inline picks whose `movn` fixup keys on the **product's**
  sign (0x1CB848), unlike `0x20E038`/`sdk::rand_pick` which keys on `n` - a negative
  count (`lbu rec+0x11 - frame`) diverged. `ai_queue_pick_1cb7e8` now uses a local
  product-keyed `pick`; `fight_ai_queue_pick_1cb7e8` seeds a passing record gate and the
  no-fire window so the sum branch is covered there too.
- Test-teeth lesson: a first-run PASS with a vacuous seed is worthless - the leaf test
  initially never seeded the AI/self/core globals (`0x356178/7C/80`), and mutation checks
  (tail code, pick fixup) only bit after the seeds were biased to reach the request/pick
  paths (a `deep` mode that passes every gate, 60% of iterations).
- `fight_ai` suite: 93 tests, 0 mismatches.

**Next (this agent):** `0x1C6200` (helper `0x1B4F08` = `x<0x6F ? lhu(0x2B0AC8+2x) : 13`),
`0x1D2190` (needs `0x1D2A50`, `0x1D1360`, `0x1D2BB8`), `0x1D05F0` (needs `0x1D02E0`,
`0x1CA0E0`), `0x1B9898` (+ geometry); then the core `0x1C3E60`.

## 2026-12-05 - J4 (job 9, part 1): the fight frame spine ported and whole-frame verified

- `src/fight/frame.{h,cpp}`: the sub-mode 13 handler `0x1DFE80`, the frame `0x19AA48`, the head
  `0x19A3E8`, the movement phase `0x19A460`, the wrapper `0x19A790` and the hit phase `0x19A7B0`, as call
  sequences. Every callee goes through `FrameHooks` (with the calling spine routine). Spec:
  `docs/specs/frame_spine.md`.
- Whole-frame diff test `fight_frame_spine` (`tools/diffharness/diff_frame.cpp`): the original
  `0x1DFE80` runs against the port's spine (hooks call the originals), with whole RAM compared every
  frame. It needs `T4R_FIGHT_STATE` (an EE RAM image from the user's save state) and skips without it.
  **0 differing words over 5000 frames** on both mid-fight images, reaching the round end (`0x1E8B08`).
- Two things the comparison needs (both in the spec):
  - Each hooked call runs at the original's stack depth (new `Ee::stack_top`), because subsystems store
    stack addresses.
  - `0x269248`'s message has unwritten padding bytes that carry stale stack in the original, so the test
    zeroes that buffer in both runs.
- The paths play = 0, closing, demo and fade are not reached from these images (verified by reading
  only).


## 2026-12-06 - J4 (job 9, part 2): the ported subsystems verified inside the whole frame

- `fight_frame_spine` now swaps ports into the port run (`frame_spine.md` §6.1).
  - Spine level: demo, demo bit, pickup (whole move-setup chain), transition phase (requirements and
    effects) and round tick.
  - Leaves, through HLE wherever the original is called: 47 entries covering stage, body, facing, hitbox,
    tracking, round, libm, cvt…
  - Each port's outside calls run the originals at the original's stack depth. The effect port's 16
    outside calls are wired to the originals in the test; its defaults are no-ops, and the no-op scene
    transform loses state.
- **Result: 0 differing words over 5000 frames on each of the three images, with everything swapped in.**
  A planted early return in the pickup, transition, round tick or facing port fails every frame.
- Records with unwritten bytes (`frame_spine.md` §4.1): the round message and the effect records that
  `0x23C178`/`0x269180` copy into the round object's event log carry stale stack in the original. T4R
  writes zeros, and the test zeroes those routines' frames on entry in both runs.
- Pitfall found: `build/sync-mytree.sh` used `rsync -a`, which kept source mtimes, so ninja kept a stale
  mutant object of `tracking.cpp`. The script now copies without `-t`. Job 8's diff tests were all rerun on
  a clean build: green.
- Harness: `--watch` / `Ee::watch` now see accesses that overlap the word (64- and 128-bit too). New
  debugging aids: `T4R_FRAME_DUMP`, `T4R_FRAME_WATCH`.

**Next (this agent):** job 9 is at its acceptance point (the spine is ported, and the existing ports are
verified in whole frames). Open: save states covering the other paths (round transition, demo). Then
job 8's remaining routines (`0x1AF168` whole, the broad phase `0x1952B0`, `0x187808`), each joining the
whole-frame swaps.

## 2026-12-06 - J4 (AI batch 17): the frame state update `0x1C6200`

- `0x1C6200` (971 instructions, the per-frame AI bookkeeping the core calls before the
  behaviour chain) is ported as `t4r::fight::ai_frame_update_1c6200(ram)` and diff-tested
  (`fight_ai_frame_update_1c6200`, 600 samples, 0 mismatches, full-RAM compare). All facts
  are in the spec section "Frame state update fn @ 0x1C6200()", rewritten from the verified
  port.
- The decode needed `ee.watch` re-runs on the first differing word (the harness restores the
  seed image and re-calls with a word watch, printing pc/$ra) plus `ee.trace` of the block -
  several stale notes from the first pass were wrong, all around **likely and link branches**:
  - `bc1fl`/`bltzl`/`beql`/`bnel` skip their delay slot when not taken: the `AI+0x34` counter,
    the `AI+0x2A0`/`AI+0x2A4` counters (they *increment* when `lbu E+0x30 == 0` with bit 19 of
    `AI+0x32C` set, not store 1), the `AI+0xE8` draw (no rand drawn when `AI+0x7C < 0` or the
    code >= 2) and the `AI+0x268` zero store (only when `lbu SELF+0x173 != 0`) all key on it.
  - the stillness block's sixth test is `f CORE+0x6B8` with `v0 = CORE` (likely delay slot
    skipped), not `(lw AI+0x74)+0x6B8`; `AI+0x18 = 1` needs all six floats zero.
  - the 298 block's `Ef == 0` path leaves `AI+0xE8` alone (the `b` at 0x1C6A40 skips the zero
    store); `AI+0xB8` zeroes via the `beqz` landing on the store when `AI+0x29C == 0`.
  - the frame-counter `lui 0x8` word is the mask `0x00080000`, not a pointer (no dead-code
    `lbu 0x80173` quirk); base is `E` on every path.
  - anchor trap: when `lw CORE+0x4C == 0` the `lw CORE+0xF08` dereference runs before any
    check, so `CORE+0xF08` must be an aligned pointer there.
- The wobble block needs the `sinf` arg within `sdk::sinf`'s bit-exact range (|x| <= 201), so
  the test seeds `0x355124/0x355128` with +-0.001 floats.
- Test teeth: four planted mutations (2A0 bit, E8-draw code bound, stillness 6B8 test, 34
  counter) each failed the test; the E8 skip and the 2A0 increment were caught by the original
  run itself during debug. `fight_ai` suite: 94 tests; full suite 199 tests, 0 mismatches.

**Next (this agent):** `0x1D2190` (needs `0x1D2A50`, `0x1D1360`, `0x1D2BB8`), `0x1D05F0`
(needs `0x1D02E0`, `0x1CA0E0`), `0x1B9898` (+ geometry); then the core `0x1C3E60`.

## 2026-12-06 - J4 (AI batch 17b): the state pick `0x1D1360` and the fight dispatcher `0x1D2190`

- `0x1D1360` (the selector the dispatcher switches on) is ported as
  `t4r::fight::ai_state_pick_1d1360(ram)` and `0x1D2190` as
  `t4r::fight::ai_fight_dispatch_1d2190(ram, aiCallback)` (the `0x1B5088` queue fire runs
  through a callback; the test HLEs it). Both diff-tested (`fight_ai_state_pick_1d1360`,
  `fight_ai_fight_dispatch_1d2190`, 600 samples each, 0 mismatches, full-RAM compare).
  Specs: "State pick fn @ 0x1D1360()", "Fight dispatcher fn @ 0x1D2190()", "Helpers".
- Helpers ported with them: `0x1C53F8` (state-id set), `0x1CA0E0` (difficulty flag test),
  `0x1D2A50` (arm the idle timers), `0x1CAC38` (queue-scan callback).
- The first pass had three semantic bugs, all caught by the diff test and fixed:
  - `lui 0x40` is **bit 22** (`0x00400000`), not bit 30 - the `AI+0x328`/`AI+0x320` masks at
    `0x1D1718`, `0x1D1A84`, `0x1D1E50` and dispatcher case 4 all used the wrong bit.
  - `0x1CA0E0` returns 0 when `lw AI+0x29C == 0` (the `beqz` jumps over everything); the
    first port ran the flag test with a fallback record instead.
  - the demo gate at `0x1D136C`: both arms converge at `0x1D1398`, so the `s16 CORE+0x14C`
    check runs on every demo frame, not only the `AI+0x428 < 0x1C71` arm.
  - `0x1D14A0` draw skip: skipped only when `AI+0x330` is outside {0x607, 0x706}, bit 22...
    bit 21 of `AI+0x32C` is clear and the state id != 0x6DB9 (the first port had the bit
    polarity inverted).
  - `0x1D1E2C`: when `s16 SELF+0x82 >= 0x4000` the continue flag at `0x1D1E5C` is the
    leftover `a0 = lw AI+0x27C`, not the `AI+0x320 & 0x00400000` test.
- The 58-id binary-search tree (`0x1D1734..0x1D1A50`) was extracted by running every 16-bit
  id through the original in the interpreter; the port keeps a sorted array + binary search.
- Test teeth: planted mutations (tree-gate mask, case-4 mask) each failed the tests; the
  dispatcher seed needed a bias block (negative `AI+0xC8`, `AI+0xF0` in [3,8], `AI+0x2BC=0`)
  to reach the F0 machine at all, and a terminated req-chain list at the HLE'd sub+0x18 so
  the `0x1A43A0` walk inside the queue fire terminates.
- `fight_ai` suite: 96 tests; full suite 201 tests, 0 mismatches. Both guards clean.

## 2026-12-06 - J4 (AI batch 18): the reaction cluster `0x1D05F0` + `0x1D02E0` + `0x1D2BB8`

- `0x1D05F0` (the reaction update, called from the AI core) is ported as
  `t4r::fight::ai_reaction_update_1d05f0(ram, ai, self, core)`, with its callees
  `0x1D02E0` as `ai_reaction_delay_1d02e0(ram, ai)` (the reaction-code pick: two jump
  tables `0x30C340`/`0x30C360` on `lw AI+0x18`/`lw AI+0x1C`, rand gates at the
  `0x1D0558`/`0x1D0588` tails) and `0x1D2BB8` as `ai_side_flag_1d2bb8(ram, ai, self, core,
  param)` (the `AI+6` side flag). All three diff-tested (`fight_ai_reaction_update_1d05f0`,
  `fight_ai_reaction_delay_1d02e0`, `fight_ai_side_flag_1d2bb8`, 600/600/800 samples,
  0 mismatches, full-RAM compare). Specs: "Reaction delay pick", "Side flag", "Reaction
  update" in `docs/specs/ai.md`.
- The repeated second-LCG pattern (rand; `x=(r+g)&0x7FFF`; `g=g*5+3`; `x*m` with the `movn`
  fixup; `>>15`) is exactly `sdk::rand_pick(ram, m)`; `0x1D02E0`'s draw is `rand_pick(0x1000)`.
- Semantic traps found by the diff test, all fixed:
  - the `bnez` at `0x1D0804` has `daddu v0, zero` in its delay slot, so a non-zero
    `lw AI+0x74` leaves through it returning **0**, not the word;
  - `0x1D2BB8`'s halfword tests are live: the `b` at `0x1D2C28` runs the `slt` delay slot,
    so `lw AI+0x40C != 0` gives `a3 = !(lh 0x41C < lh 0x41E)` when they differ and
    `!(lh 0x424 < lh 0x426)` when equal (the first port called those tests dead);
  - the `0x1D0A7C` side path calls `0x1C3440` with `a1 = 3` (`0x1D0A94`), not 2;
  - in `0x1D02E0` the `0x1D0550 movn` keys on the `v0` each switch arm carried (0x332 for
    cases 0/1, 0x16F for case 2), and the `beqz` delay slots at `0x1D0410`/`0x1D0510` arm
    `s0 = 4` for every path but the first.
- Test teeth: four planted mutations (side-path `a1`, the `AI+0x74` return, the side-flag
  `lo < hi` edge, the `0x332` threshold) each failed their test; the side-flag seed needed
  equal `0x41C/0x41E` and `0x424/0x426` pairs biased in (40%) before the `lo == hi` edge was
  caught.
- `fight_ai` suite: 99 tests; full suite 204 tests, 0 mismatches. Both guards clean.

**Next (this agent):** `0x1B9898` (+ geometry); then the core `0x1C3E60`.

## 2026-12-06 - J4 (job 8, part 6): the wall broad phase and the per-frame movement ported

- **Broad phase `0x1952B0`** → `fight::scene_circle_query` (`src/fight/body.cpp`; `juggle_walls.md`
  §5.6): the grid query, cell test, object dispatch (groups, nested grids), de-duplicated list with its
  255 cap, and the loose objects.
  - `fight_scene_circle_query`: 3000 synthetic scenes, including lattice scenes for exact ties.
  - `fight_scene_circle_query_stage`: 1000 queries on each save state's real stage.
  - 0 mismatches. 17/20 mutants caught; the rest are equivalent or broken.
- **Movement `0x1AF168`** → `fight::fighter_movement` (`src/fight/movement.cpp`; §6, now fully
  specified): drift, push, knock-back, slide, yaw steps, drift table, the air/juggle step, the 47-way
  turning switch, root offset, counters, flags, the guard flags, and the outside calls through
  `MovementHooks`.
  - `fight_fighter_movement`: 4000 randomized real fighters per save state, outside calls
    stubbed and logged; 0 mismatches on all three images.
  - Mutants: 23 of 30 real ones caught; one weak spot noted in the spec.
- **Whole frame:** both run as frame-test leaves, 0 differences.
  - The movement alone over 5000 frames on each image (110 000–210 000 calls).
  - Everything swapped in over 300 frames.
  - New harness aid: `Ee::call_nested`, so an HLE port can call originals.

**Next (this agent):** `0x187808`, the body-against-stage collision (≈2000 instructions; skeleton
recompute, foot planting, six bone steps, four IKs). It needs VU helpers (`0x1D4F78`, `0x1D4E90`,
`0x1D4F58`, `0x1D4ED8`, `0x18DE08`, `0x18DD88`, `0x18DCC0`/`0x18D968`, `0x2518B0`), quaternion
routines (`0x252FE0`, `0x252F28`) and `asinf` (`0x297DA8`). The motion sample `0x253E28` stays an
outside call.

## 2026-12-06 - J4 (job 8, part 7): the body against the stage `0x187808`

- **`0x187808(f)`** → `fight::body_collision` (`src/fight/skeleton.cpp`; `juggle_walls.md` §7, now
  fully specified). It runs, in order:
  - skeleton recomposition;
  - the planted feet (motion sample, knee-to-foot pitch, blend into the bone steps);
  - the anchor height `f+0xE04`/`f+0xE44` (floor search, fall and ease, object and knee lifts);
  - the hip and spine tilts (quaternions);
  - the leg and arm bone steps with their two-bone IKs;
  - the toe and head pitches;
  - the near-floor and near-ceiling masks.

  New helpers ported with it: `0x18DCC0`/`0x18D968`, `0x252FE0`, `0x252F28`, `0x18DE08`,
  `0x18DD88` and asinf `0x297DA8`/`0x298658`. The vector helpers moved from `body.cpp` to
  `src/fight/vec4.h`, shared and unchanged.
- **Fact:** `0x1A8F70` is "paused" (either word of `0x3580A0`/`0x3580AC`); while paused the routine
  skips the feet and the floor and only applies the stored height.
- **Verified.** `fight_body_collision`: 3000 randomized iterations per save state, 0 mismatches.
  - Mutants: 30 of 46 caught, the rest equivalent or single-value boundaries.
  - One test gap is recorded in the spec: the four-bone floor-search limit, verified by reading.
  - Whole frame: 5000 frames per save state with the port as a leaf, and 300 with every port
    swapped in: 0 differing words.
- **Job 8 is done.** Ported: the wall push, the broad phase, the movement and the body collision.
  Not ported: the wall-hit reaction `0x1B7838` (an outside call of the wall push) and `0x18B5E8`
  (head/eye aim, presentation-side).
- **Job 9:** at its acceptance point. Still a gap: no save state covers the round transition or the
  demo, so those paths of the frame are verified by reading only. Closing it needs new captures.

**Next (this agent):** the wall-hit reaction `0x1B7838`, then `0x18B5E8`, or a new save state for the
round transition when Angelo can capture one.


## 2026-12-06 - J4 (AI batch 19): the AI wall scan `0x1B9898` + entry test `0x1B96E8`

- **`0x1B9898(self, ai)`** → `fight::ai_wall_scan` and **`0x1B96E8(pos, center, entry)`** →
  `fight::wall_entry_test` (`src/fight/body.cpp`; `ai.md`, two new sections). The AI core calls
  it at `0x1C3EE8`. It runs the broad phase as a 4000-circle at `SELF+0xE00`, then for two
  radii (1500/4000) and eight 45-degree directions from the facing walks the hit list: type 3
  and 9 records' entries (stride `0x50`) are tested from the direction point, the raw result
  stored at `AI+0x3CC + s7*0x20 + s5*4`, and the walk moves to the next record while the slot
  stays empty. Reuses the smart agent's `intersect`/`inside_quad`/`project` (`0x1B7678`/
  `0x1B74F8`/`0x1B73F8`, already ported) and `scene_circle_query`.
- **Traps found while decoding** (each verified by trace or probe):
  - `0x1B96E8` returns only 0/1: the gate-1 `bc1f` lands on `daddu v0, s4` (`s4 = 0`), and the
    gate-2 `bc1t` runs its delay slot `daddu v0, s4` before the epilogue - the rsqrt that
    `0x1D4E90` leaves in `v0` is overwritten.
  - the `AI+0x414` mark: the `beql` at `0x1B9B44` zeroes `v1` only when taken, so the store
    keeps base `AI` - it writes 1 to `AI+0x414`, not to absolute `0x414`.
  - both positions are raised to height 100.0 inside `0x1B96E8`, so the sight line is level.
  - the record walk continues to the next list entry while the current slot is empty (it does
    not stop after the first record).
- **Verified.** `fight_ai_wall_scan_1b9898` (400 iters, whole-RAM, 326 with a filled slot, 103
  with the `AI+0x414` mark) and `fight_ai_wall_entry_1b96e8` (600 iters, 67 non-zero) pass;
  6 planted mutants all caught (height raise, gate `le`→`lt`, mark to absolute `0x414`, rho
  swap, gate-2 return, tail break-after-first-record). fight_ai suite 101 tests; full suite
  210 pass. Test seeds keep noise normals non-degenerate (the atan2 errno write is not ported).
- **Next (this agent):** the AI core `0x1C3E60` and its unmapped leaves.

## 2026-12-06 - J4 (job 9): round-transition, KO, replay and attract captures

- Angelo captured ten save states in `saves/` (gitignored): two round intros, three KOs, a time-out, the
  replay, the "you win" screen, a pre-match loading screen and the attract fight. The EE RAM images
  are in `build/cap/` (`p2s.py raw … eeMemory.bin`).
- **Verified:** `fight_frame_spine` with every port swapped in, 3000 frames from each of the nine
  in-fight captures, gives 0 differing words. The three earlier images still pass (300 frames).
  `frame_spine.md` §6.2 lists the paths each one reaches.
  - Newly covered: the round intro `0x1BC888`, closing (replay), the KO, the time-out and the
    final-round ends.
- **Harness fix** (`diff_frame.cpp`, caught by the round-intro captures):
  - The round tick's outside calls now pass `$f12` as a float for `0x1EFD20`/`0x251848`.
  - The intro's text-buffer placeholder now maps to the intro's own stack frame.
  - The port was right; the test was feeding the originals wrong arguments.
- **Still not reached:**
  - play = 0;
  - demo playback (game mode 9). The attract fight is mode 1, not 9.
  - the round-end entries other than 0, which are keyed by game mode. Every match was mode 0.

  Covering these needs captures from other menu modes. Which mode sets which `C+0` is unknown.

**Job 9 closed (Angelo, 2026-12-06; plan §7 D13).** The unreached paths (play = 0, demo playback, the
round-end entries of other game modes) stay verified by reading only; no further captures are planned.
Next (this agent): the wall-hit reaction `0x1B7838`, then `0x18B5E8`.


## 2026-12-06 - J4 (AI batch 20): the AI core `0x1C3E60`

- **`0x1C3E60(context)`** → `fight::ai_core_1c3e60` (`src/fight/ai.cpp`; `ai.md`
  "AI core" section rewritten from the mapping-in-progress stub). The per-frame step: the
  `AI+0x3C`/`AI+0x04` state-id rule and the `+0x31C..0x330` snapshots (the `0x330` store rides
  the `jal 0x1B9898` delay slot, so it keeps the pre-call `lhu cctx+8`, not the scan's return);
  the `AI+0x40C` any-nonzero scan (second 8-word scan only when the first finds nothing); the
  counter chain (`0x418` for `0x3CC` + demo-gated `0x3E8`/`0x3D0`; `0x41A`..`0x426` per the
  spec table); the 24-handler behaviour dispatcher with its codes and the `0x1C46D0`
  step-direction override that stores 0; the always-run frame tick; and the `AI+0x430..0x484`
  state history shift (skipped when the state equals the head or is 9).
- **Traps found while decoding** (each verified by trace or watchpoint):
  - the counter chain had to be read from `build/re/disasm.s`: the annotated dump is wrong at
    `0x1C40B0` (`9482041E` = `0x41E`, shown as `41C`), which mis-assigns four counters.
  - the tick's `AI+0x50` refresh compares `lhu AI+0x320` against `0x1052`/`0x3029` on **both**
    paths (the `beqz` at `0x1C3B7C` lands on the second `beq` with `v0 = 0x1052` from the first
    delay slot); the `lbu self+0x254` probe belongs to the other test, not this one.
  - the tick's second rand draw (`0x1C3C8C`) is unconditional: both guard branches (`context
    +0x259`, `lw AI+0x18 < 2`) land on its `jal`.
  - the decide-path queue-scan callback `0x1CA2F8` returns 0 when `lbu P+0x1D` is set and
    `lw P+4 & 0x80000` is **clear** and `lw P+8 & 0x200000` is clear (the `bnel` at `0x1CA320`
    rides a *set* 0x80000 to the `0x8001` test); the first decide-path copy had the test
    inverted and also inverted the `0x400000`/`0x20000` results. The callback now delegates to
    the already-verified `ai_entry_test_1ca2f8` (same original function), as does the
    `0x1CA8F8` copy → `ai_entry_test_1ca8f8`.
- **Verified.** `fight_ai_core_1c3e60` (120 iters = 240 samples, whole-RAM, HLE for the
  `0x1B5088` req predicate and the `0x257D70` prob getters) passes; 12 planted mutants all
  caught (counter reassignment, demo gate, `0x330` return-value store, history shift bound,
  dispatcher code, step-direction gate, `0x324` lw-vs-lhu, missing `0x418` bump, both scan
  callbacks stubbed to 0, the `AI+0x50` `lbu` variant, pick-gate off). fight_ai suite 102
  tests pass (400 iters); full suite 211 pass at the default iterations, and at
  `--iters 200` the only failure of the 116 tests that ran before the run's time limit was
  the pre-existing `sdk_atan2` gap noted below. The core test also caught the `0x1CA2F8`
  inversion through a real divergence (state-4 path: fired queue entry, missing rand draw,
  `AI+0xC/0x10/0x84`).
- **Pre-existing failure found (not this batch):** `sdk_atan2` fails at `--iters 200`
  (200k samples) on clean `main` too - `atan2(-1.02e-7, +inf)` gives orig `0x80000000`
  (`-0.0`), ours `0x3F800000`. The port's `x = ±inf` finite-`y` case in `atan2_core`
  (`src/sdk/atan2.cpp`) returns the `0x353884` slot (`1.0f`) for `q == 1`; the original
  returns the sign-of-`y` zero there (the `1.0f` slot belongs to another quadrant). It
  passes at the default 1000 samples, so the gap is input-dependent and predates batch 20;
  left for the atan2 owner.
- **Next (this agent):** the remaining unmapped AI callees, or the next cluster Angelo picks.

## 2026-12-06 - J4 (AI batch 20b): the AI core joined the frame spine; three `0x1CD318` fixes
- **The AI core leaf.** `0x1C3E60` is now a leaf HLE in `fight_frame_spine` (`diff_frame.cpp`):
  the whole per-frame AI decision runs as the port inside the spine, twice a frame in the
  attract demo (both fighters CPU). Its data-driven pointer calls (prob slots `AI+0xAC/0xB0`,
  cancel slot `AI+0xB4`) run the originals through `Ee::call_nested` at `entry_sp - 0x150`
  (chain frames `0x1C3E60` 0x10 + `0x1CBF50` 0x20 + `0x1C7130` 0xB0 + `0x1CA218` 0x60 + slack);
  the port's callback signatures changed so the leaf can pass the loaded slot pointer
  (`prob_cb(ai, ptr)`, `cancel(entry, ptr)`). `T4R_AI_DIFF=1` runs original and port per call
  and prints the first differing words - that is how the bugs below were localised (rand-draw
  counting through the interpreter's `watch`).
- **Three port bugs in `ai_move_request_1cd318`,** all found by the spine (the synthetic test
  never reached them: `AI+0x5C/0x60` were never seeded negative, and the shared tails need a
  non-zero scan):
  - the `0x1CD410` block guard is `AI+0x5C < 0 && AI+0x60 < 0` (the `bgez`es skip when
    `>= 0`); the port had both comparisons inverted, so it skipped the `rand` draw the
    original took (attract call 32: every later rand shifted by one).
  - the `0x1CA590`, `0x1CA4B0` and `0x1CA3B8` cascade branches branch to the shared tail at
    `0x1CDEC0`: their scan **plus** the `0x1CA8F8` scan; the port returned their scan alone.
  - in the `0x1CD8F4` block the `beqz` at `0x1CD938` sends a draw *under* `s16(AI+0x35A)` to
    the `0x1CB4F0` return, at-or-above to the `0x1CD950` scan select; the port had the branch
    the other way, making the `0x1CB4F0` return dead on that path.
- **Test teeth.** `fight_ai_move_request_1cd318` and `fight_ai_behavior_1cdf00` now seed
  `AI+0x5C/0x60` negative (the guard's real domain); with the old port code the strengthened
  `1cd318` test fails on 4/500 samples, with the fixes it passes. The spine catches a planted
  `+1` in the AI core's tick on every attract frame.
- **Verified.** All nine fight captures: 0 differing words over 300 frames with the AI core
  leaf swapped in (attract_demo, ko_final_round_match2, ko_match1, ko_round1_match2,
  replay_match1, round1/round2_transition_match1, timeout_match3, you_win_screen_match1).
  fight_ai suite 102 pass; full suite 211 pass; `check_tree` and `check_program_code` clean.
- **Next (this agent):** J4 acceptance check with the AI core in the spine; `0x1B7838` and
  `0x18B5E8` belong to the other agent's batches.

## 2026-12-07 - J4 (AI batch 20c): queue-fill bit-23 fix; the spine's 5000-frame runs pass with the AI leaf
- **The regression.** With the batch 20b AI core leaf, `mid_fight2_mem` failed at 5000 frames
  (707 differing words, first bad frame 119); `mid_fight_mem` passed. Excluding the leaf passed,
  so the bug was inside the AI core port. `T4R_AI_DIFF` localised it to AI call 120: the port
  drew 22 rand, the original 23 - one extra draw in the queue fill (a gate class that draws),
  one missing in the notify (different payload: the queue entries were shifted by one).
- **Root cause.** `ai_queue_fill_2`'s accept tested `lw rec+4 & 0x80000000`; the original's
  `lui $v1, 0x80` at `0x1C8EF8` is **0x00800000 (bit 23)**, not bit 31 - the same trap the
  `0x1CAAA8` entry test already documents in ai.md. The live record `0x13EC15C` held
  `0x00A00842`: bit 23 set, so the original stored the record at `queue+4` and dropped the
  entry; the port counted it, shifting every later entry by one. The notify then fired a
  different payload (`0x13D9F14` vs `0x13D9B6C`, `lbu +0x30` 0 vs nonzero) and the rand streams
  diverged from there. Found with `T4R_AI_TRACE`/`T4R_AI_WATCH` (queue slot `0x365D38`, record
  word `0x13EC15C`) and a temporary interpreter probe on the `bnel` at `0x1C8F08`.
- **Fix.** `src/fight/ai.cpp` accept now tests `& 0x00800000u`; ai.h and ai.md corrected.
- **Test teeth.** `seed_move_list` now seeds bit `0x00800000` in the records' `+4` word (30% of
  samples) - the old seeding never set it, which is why the synthetic `fight_ai_queue_fill_2`
  test missed the bug. With the wrong mask the test now fails; with the fix, fight_ai 102 pass.
- **Verified.** `mid_fight2_mem` 5000 frames PASS; `mid_fight_mem` 5000 PASS; `air_mem` 400
  PASS; all nine fight captures 300 frames PASS; fight_ai suite 102 pass; full suite 211 pass;
  interpreter selftest 34 pass; `check_tree` and `check_program_code` clean.
- **Next (this agent):** J4 acceptance check with the AI core in the spine; `0x1B7838` and
  `0x18B5E8` belong to the other agent's batches.

## 2026-12-07 - J4 (wall batch 21): the wall-hit reaction `0x1B7838` ported; the wall tests run it for real
- **Ported** `0x1B7838(f, hook)` as `fight::wall_hit_reaction` (spec `juggle_walls.md` §5.7, with
  §5.7a `0x1B77B8` inlined and §5.7b `0x19AFA8` through the hooks); `point_push` now calls it in
  place of the `h.call`. Its outside calls (`0x226BE8` the wall sound, `0x19AFA8` the effect
  accumulator) go through `WallHooks`.
- **Reading traps the harness caught** (each was a first-draft port bug): the `movn` raising the
  strength to `u16 f+0x166` is the gate `beqz`'s delay slot, so the max is unconditional and
  `lbu f+0x192` only gates the reaction-struct reset; the `s == 0` return is 0, not the `0x186A0`
  marker (`lui $v0, 0x1` + `ori 0x86A0` - the `lq` reloads `$v0` with the block's low word); the
  angle block's branches **skip** the `lwc1 f2, 0x20(f)` at `0x1B79A0`, so with `u16 f+0x166 != 0`
  the angle `s16 f+0x2B4 · 2pi / 65535` lands in the reaction struct's `+4`; `bc1tl` branches when
  **true**, so the progress is `1.0 - clamp(f20, 0, 1)` with `f20 = (frame-10)/30` (angle path),
  `1.0` (insert/skip) or `+0.0` (sound subpath, the sound gate's delay-slot `lwc1 f20, 0($sp)`);
  and `s1' = fptoui_sat(f12 * prog)` is not always 0.
- **New test** `fight_wall_hit_reaction`: 4000 randomized samples, return + fighter/hook/react/
  record/log regions compared; all paths exercised (full 1301, sound 68, insert 122, listed 1955,
  zero 744). Teeth: 4 of 5 planted mutants caught, the fifth (`s1 >= 0` → `s1 > 0`) is equivalent.
- **Test rework.** `wall_install` no longer HLEs `0x1B7838`; it HLEs its outside calls instead, so
  `fight_wall_point_push` and `fight_body_wall_push` now run the real reaction on the original side
  and the port on ours (react struct, wall ids, frame windows and the sound gate seeded; the react
  struct, `0x3560D0` and the log compared).
- **Verified.** `fight_wall_hit_reaction` 4000 PASS; `fight_wall_point_push` 6000 PASS;
  `fight_body_wall_push` 3000 PASS; full suite 212 pass; `mid_fight2_mem` spine 300 frames PASS;
  `check_tree` and `check_program_code` clean.
- **Next (this agent):** `0x18B5E8` (head/eye aim, presentation-side - port vs verify-by-reading is
  an open scope question for Angelo), and the D5 exactness-gate decision.

## 2026-12-07 - J4 (close-out): D5 decided (bit-exact spine); `0x18B5E8` spec'd and deferred to J5
- **D5 decided (Angelo, 2026-12-07):** the fight-core exactness gate is **bit-exact whole-RAM
  state, no tolerance** - `fight_frame_spine` replays of the existing captures (mid_fight +
  mid_fight2 at 5000 frames, the nine attract/replay/transition captures at 300) must show 0
  differing words; every ported routine keeps its differential test with planted-mutant teeth;
  paths no capture reaches (play = 0, demo playback) stay verified by reading, as with D13.
  Recorded in plan §7; the D5 addendum (mid-fight save states) marked satisfied.
- **`0x18B5E8` decided (Angelo, 2026-12-07):** J5 presentation work - spec now, port with the rest
  of presentation. Outline facts spec `docs/specs/head_aim.md`: signature and caller (`0x183170`,
  return unused), the rig base `lw(lw f+0xF08 + 0x18C)`, the flow gate set, the demo/live target
  pick, the per-slot state block `0x357B28..0x357BA8` (countdowns, smoothed yaw/pitch pairs,
  latching direction codes) and the global override flag `0x357BA8` (setter `0x18CAF8`), the
  tuning constants (`0x355C0C..0x355C94`: ∓160° direction thresholds, ±40° pitch clamps, 5°/15°/
  −32.5° offsets), the per-character arm table `0x2D8270` (stride 20) and clamp pair `0x1D42760`,
  the callee map, and three reading traps (the EE `sqrt.s` encoding Rabbitizer prints as `c1`,
  two dead-store sequences).
- **J4 status:** every fight-logic routine in the plan's J4 scope is ported with a differential
  test; the wall spec's To-do is closed except the deferred `0x18B5E8`.
- **Next (this agent):** J4 acceptance write-up against the D5 gate (spine runs over all twelve
  captures with the full ported set in place), then hand the J5 presentation list to Angelo.

## 2026-12-07 - J4 DONE: the D5 gate passes on every capture
- **Acceptance run (D5 gate, bit-exact whole-RAM, no tolerance):** `fight_frame_spine` replays with
  the full ported set swapped in - `mid_fight_mem` 5000 frames PASS (0 differing words, 111 s),
  `mid_fight2_mem` 5000 frames PASS (116 s), and all nine attract/replay/transition captures
  (attract_demo, ko_final_round_match2, ko_match1, ko_round1_match2, replay_match1,
  round1/round2_transition_match1, timeout_match3, you_win_screen_match1) 300 frames PASS each.
- **J4 marked Done** in the plan's milestone table: both criteria met (212 diff tests with
  planted-mutant teeth; frame-for-frame reproduction per D5). Paths no capture reaches
  (play = 0, demo playback) stay verified by reading, as decided with D13.
- **Next (this agent):** J5 is presentation (renderer, cameras, HUD, sound) plus the deferred
  `0x18B5E8` (`head_aim.md` has the facts to start from); awaiting Angelo's go for the J5 order.

## 2026-12-07 - J5 camera facts: docs/specs/camera.md
- **Camera spec written** (`docs/specs/camera.md`), verified on `build/mid_fight_mem.bin` and the
  `fight4.p2s` save state: camera slots `0x1CC96B0 + slot·0x150` (getter `fn_00216640`; slot 1 = the
  fight view); slot layout (rotation rows, `C·M` translation row, +0xD0 position, +0xE0 target, +0x40/+0x54
  pixel focal lengths, +0x60.. constants); per-frame flow director `fn_00216928` (state `0x2CA540`) →
  pos/target at `0x1CC9660/70` → view builder `fn_00216BB8` → slot + view-volume block `0x2C66A0`
  (view matrix copy, frustum planes at +0x150.., `fx`/far/1-over-far at +0x1D0..).
- **Projection pinned numerically:** `fx = 320·a/c` and `fy = 224·a/c` from the frustum planes match the
  slot focal lengths exactly in both captures → pixel focal lengths for a 640×448 render; screen centre
  and y sign stay inferred until the GS comparison. VU1 gets `fx/fy/(2048,2048,−66.73625,1)` copied to
  VU1 data 0x20..0x4F each frame; the stage MSCAL programs transform by a model→clip matrix held in
  `vf04..07` (divide by w, `ftoi4` → XYZF2) and light with constants at VU1 data 0xB0..0x100.
- **Open (in the spec's To-do):** who loads `vf04..07` per frame; the 2048/−66.74 constants; the director
  state fields; GS depth formula. Also built a working GIFtag walker for the `.gs` dumps (multi-tag xfer
  payloads; NREG = REGS nibbles with trailing zeros trimmed) - the attract.gs dump's first frame holds
  only UI/fan packets, so the J5 renderer comparison will need fresh frame-matched GS+RAM captures.
- **Next (this agent):** J5 step 2 - fight scene renderer (stage + two skinned fighters) on SDL_GPU,
  compared headless against PCSX2 GS captures at the same frames.

## 2026-12-07 - J5 step 2: SDL_GPU stage renderer built; blocked on a live-fight capture
- **Renderer tool `t4r_fightshot`** (tools/t4r_fightshot): reads an EE RAM capture, parses the live
  MAPTK4 with `maptk4_parse_ee` (src/disc/maptk4: EE-patched copy - absolute table/tag offsets), projects
  the stage with the slot camera (camera.md §4) and renders vertex-colour triangles headless through
  SDL_GPU (lavapipe; `docker/dev.Dockerfile` now carries mesa-vulkan-drivers + glslang-tools, shaders in
  `tools/shaders/` → committed `fight_spv.h`). Verified end-to-end: clear→draw→readback→PNG; 37,535 stage
  triangles project, sane NDC bounds; the EE parse matches the ISO rec 998 parse vertex-for-vertex.
- **Camera facts closed:** fight4's director output `0x1CC9660/70` equals slot 0's `C`/`T` (the live
  camera); the frustum planes pin the projection to `sx = 320 + fx·x/z`, `sy = 224 + fy·y/z` with view
  **+y down** (camera.md §4 rewritten - the y sign is now verified, only cx/cy stay inferred).
- **Blocker (capture staleness, camera.md §2):** no existing save state shows a live fight frame -
  fight2/3/4's framebuffers hold intro-cinematic frames (their VU1 fx 686.24 is the cinematic's, stale
  vs the slot's 622.25), paused/attract/big-state frames are black fades, and the fighters' `+0xE00`
  positions sit 15,000+ units from the cinematic's view. **Need a fresh `.p2s` taken mid-fight with the
  HUD visible** to calibrate the renderer-vs-GS comparison (cx/cy, depth, then textures/lighting).
- **Next (this agent):** J5 step 3 - port the deferred `0x18B5E8` head/eye aim (`head_aim.md` §10) while
  the capture request is open.

## 2026-12-07 - J5: VU1 vertex pipelines decoded (stage + character skinning)
- **New tool `tools/vu/vu1.py`** (VU1 disassembler/interpreter + VIF1/GIF), documented in
  `docs/dev/RE_TOOLKIT.md`. It replays the EE DMA chains of the save states through VIF1/VU1, and its output
  matches the GS dump (attract: colours exact, fog exact on 814/820 strips, |dZ| ≤ 1 on 94%, XY within the
  camera-fit noise).
- **`docs/specs/stage_vertex_pipeline.md` (Brief A, verified):**
  - `vf04..07` = W·View·P per instance. It is built by `fn 0x00180EF0`, packed by `fn 0x001808E8` (21
    qwords at VU1 q0x0B) and loaded by `MSCAL 0x53`.
  - The exact first-pass maths: depth bias, fog, guard band, backface parity, ADC, the background and
    behind-camera quirks.
  - Pass-2 texgen and lighting/colour modes.
  - Programs 0x295, 0x65, 0x456, 0x3ED and 0x37D are reproduced bit-exactly by a model written from the
    spec, apart from the unobservable vertex-0/1 ADC. Three planted mutants were caught.
  - GS: `Z = K/w − 66.73625`, PSMZ16S, ZTST GEQUAL; XYOFFSET 1728/1824 → **cx = 320, cy = 224
    (verified)**.
- **`docs/specs/character_render.md` + chrtk4.md §Skinning (Brief B, partly verified):**
  - `fighter+0xF08` → rig. Bone 0's parent is the fighter's 4×4 at `+0xE10` (translation row =
    `+0xE00`); world = local · parent world. Corrected later the same day; see character_render.md §2.2.
  - The palette at rig+0x190 = `B_i⁻¹·W_i·View`, built by `fn 0x00182BB8`: 142/142 entries on P1. P0's
    palette in the same capture does not fit any single view (open).
  - The loader `fn 0x002006D8` patches the bone tags to the palette and sets the VU slots `0x0E+4k`.
  - `MSCAL 0x58D` skins (≤ 4 bones), projects with P (VU q2..5), fogs and lights in place.
  - `MSCAL 0x654` builds the strips: the replay reproduces the hardware's VU1 output buffers exactly.
  - Supersedes camera.md §5's "light-direction rows" and "stage constants at 0xB0": those were the
    character constants, and the directions are columns.
- **Open:**
  - the per-frame palette → packet copier (the drawn packet lags the palette by about one update);
  - the `xf+0xD0` colour-row filler;
  - VU programs 0x312/0x318, 0x3B9 (not "0x37B"), 0x588 and 0x780; all but 0x588 run every frame;
  - the specular and env-map passes, which are not exercised by the captures;
  - the writer of `0x2C66A0`.
- **Next (this agent):** feed these specs to `t4r_fightshot`: stage lighting and fog from §2, then the
  skinned fighters from the palette. It still needs a live mid-fight capture to compare frames.

## 2026-12-07 - J5: `0x18B5E8` head/eye aim + arm IK ported, bit-exact
- **`src/fight/headaim.cpp`** (with `headaim.h`, `vec4.h` helpers) reproduces the routine; the frame
  spine `--test fight_frame_spine` over `build/mid_fight_mem.bin` passes **30 frames, 0 mismatches**
  (whole RAM), and the per-call probe `T4R_HEADAIM_DIFF=1` (kept in `diff_frame.cpp`, env-gated)
  shows no RAM diff across the run.
- The last two diffs were both operand-order traps, now in `head_aim.md` §11:
  - `fp+0xD0` is `[fp+0x90]·bone(0x110)` (the rig's `[fp+0x110] = fp` self-pointer makes the quat
    chain recompute the FK chain from the *second* bone, not the root);
  - the track-off `vec_mat`s read the scratch matrix at `sp+0x40` whose fourth quad (`sp+0x70`)
    has been overwritten by the FK quad in a `jal` delay slot **before the callee loads it** -
    so the matrix's translation row is the eye point, not the bone's.
- Also corrected: the flag block runs on both paths (not demo-only); `sp+0x17C` is zeroed on every
  path (the `0x18B82C` store is dead); the track-off countdown store is always 0; `0x32A1A0/0x32A1C0`
  are the fixed quads `(0,1000,0,1)`/`(0,0,2000,1)`, not camera.
- **GS calibration finding (same day):** the rendered framebuffer is **not in the save-state VRAM** -
  brute force over CT32 FBP×FBW (and 16-pixel CT16/CT32 run searches over all 4 MB) finds no frame,
  and the GS.bin suffix u64 `0x0000000e11004000` has PSM 0xE, so it is not a DISPLAY1/DISPFB value.
  Under the hardware renderer PCSX2 keeps the framebuffer on the GPU and does not mirror it into the
  saved VRAM (uploads and textures are faithful there - verified 2026-12-03). **So the
  renderer-vs-GS calibration compares `t4r_fightshot` output against the `.p2s` embedded
  `Screenshot.png`** (640×480, the live fight frame; the ko_match1/timeout/you_win saves show it),
  with VRAM used for textures only. Probe: `tools/pcsx2_state/gs_fb_match.py`.
- **Next:** feed the VU1 specs to `t4r_fightshot` (stage lighting/fog, then skinned fighters) and
  calibrate against `Screenshot.png` from `saves/ko_match1`.

## 2026-12-08 - J5: skinned fighters rendered from `saves/ko_match1` (branch `chars`)
- **New:** the module `tools/t4r_fightshot/chars.h/.cpp` and the driver `tools/t4r_chars`.
  - The mesh comes from the disc (`chrmesh_parse`).
  - The pose comes from the RAM bone world matrices, skinned as `Σ w·v·B⁻¹·W` with ≤ 4 bones.
  - It projects with camera slot 0 and rasterises on the CPU into a 640×448 frame.
- **Output PNG:** `build/ko_match1_chars.png`; the silhouette mask is `build/ko_match1_chars_mask.png`.
  - Command: `t4r_chars <iso> build/ko_match1_ee.bin --rec 657,399 --drawn -o build/ko_match1_chars.png`.
  - Kazuya = record 657, King = record 399, both found by `--find`.
- **Verified against the screenshot** (an edge fit per quarter of each fighter's height):
  - Kazuya within 2–4 px, King within 12 px, with the screenshot's rows mapped `y·480/448` (the `.p2s`
    screenshot is the 448-line frame stretched to 480).
  - The plain RAM pose puts King 10–24 px off. The GS drew the pose copied into the DMA packet, one update
    older; `--drawn` uses it.
  - Details are in `character_render.md` §2.6, including the dated correction to §2.4.
- **Not done:**
  - `tools/t4r_fightshot/main.cpp` is untouched (another agent is editing it), so `chars.*` is not wired into the
    SDL_GPU renderer yet;
  - the colour is the sampled texture times a head light, not the VU1 lighting;
  - the char id → record table is unknown;
  - the second CHRTK4 copy at `rig+0x2B0` is unexplained for Kazuya.

## 2026-12-08 - J5: fightshot y-flip fixed; beach stage decoded; lighting + fog wired
- **Headless run:** `SDL_VIDEODRIVER=offscreen` (the dummy driver has no Vulkan in this SDL build,
  so `SDL_CreateGPUDevice` fails with it; offscreen does). Full command:
  `VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json SDL_VIDEODRIVER=offscreen
  ./build/dev/t4r_fightshot build/ko_match1_ee.bin out.png --slot 0 --stage 0xcef9f0 --stage 0xd410c0`.
- **y-flip (fixed):** SDL_GPU's NDC is **y-up** (+1 = top), not Vulkan's y-down. fightshot had
  `ndc_y = 2·sy/h − 1`, so every stage render was vertically mirrored (caught by projecting the
  sand grid: sy 289..448 landed at rows 0..160). `project()` now uses `ndc_y = 1 − 2·sy/h`.
- **Beach stage (`saves/ko_match1`) layout (verified by stamp scan + parse):** two adjacent MAPTK4
  containers - `0xcef9f0` (83 models: sand grid, boardwalk, palms near the fighters) and `0xd410c0`
  (287 models: distant scenery, palms, mountains) - then `MHO` at `0xe0b370` and `UNDNEW` at
  `0xe239f0` (a flat triangle soup at y=6930 - above the arena with +y up, so a cloud/sky plane, not the sea). `--stage` now repeats and merges.
  - **The sand is inst 13 of `0xcef9f0`**: a coarse flat grid at **y=400**, vertex colour
    (164,149,123), spanning the arena. World **+y is up**: the camera (1393) sits ~993 above the
    sand, and a fighter's `+0xE00` y (P0 1421) is chest height, not feet (P1 at 960 is airborne).
  - The wet-sand/foam/sea band between the sand grid and the horizon is **not** in the containers
    (no ground-level verts near the fighters in either; no floor-level vec3 runs anywhere in RAM) -
    runtime water-system geometry, still open.
- **Light rig read from RAM (stage_vertex_pipeline.md §1.1 globals):** directions at `0x2C67B0`,
  colours at `0x2C6770/80/90` (`.w` of the first two = fog slope/base), ambient at `0x2C67A0`.
  Fog `F = clamp(289.29 − 0.00571·w, 0, 255)` → clear within ~6005 units, fully fogged at 50645,
  so fog barely bites in this shot. FOGCOL is not saved in `.p2s` states; its format was confirmed
  from `fight2.gs` (indoor: 160,160,160). fightshot takes `--fogcol` (default 102,110,143, fitted
  to the far sea), `--nofog`, `--nolight`.
- **Batch-header decode (new in `maptk4`):** strips carry `mscal`, `grey128` (q3.w==0), `lit`
  (q2.w≠0), `colmode` (q5.w), `background` (q0.w≠0). The beach is essentially all prelit:
  0x295 ×1837 (403 background), 0x3ED ×96, 0x456 ×594 (542 background - the scrolling water/sky),
  only 4 lit strips (0x37D/0x780 shadows). No grey128 batches. fightshot applies the §2.3 colour
  path for lit strips and the fog blend for the rest.
- **Composite check:** stage + `t4r_chars` fighters now agree with the screenshot - Kazuya stands
  on the sand grid, King falls right, palm at the left edge, fence behind. Open: my fence band sits
  ~80 px below the screenshot's railing (per-instance data, not the camera); the sea band is
  missing; the sky is black (sky-dome batches project off-frame).
- **Next:** wire `chars.*` into the SDL_GPU renderer (one draw: stage + fighters + depth), then
  the fence/sky discrepancies and the runtime water mesh.


## 2026-12-08 - J5: the beach "sea band" is a backdrop wall; floor layers decoded (branch `water`)
- **New spec `docs/specs/water.md`.** It comes from a full replay of `saves/ko_match1`'s VIF1 chain (start
  `0x1000A0`, 1,546 tags) through `tools/vu/vu1.py`, with every kicked strip traced back to its DMA source.
  The replay matches the screenshot: the wall rows at x=560 are 173–254 against 173.6–254.8.
- **Correction to the previous entry.** The band between the dry sand and the horizon (rows ~165–255) is not
  sea, foam or wet sand, and it is not runtime geometry:
  - It is a **backdrop wall** in MAPTK4 `0xd410c0`: instances 191 and 192 (scaled ×13 / ×2.1 / ×13 at
    z = −32500, 0x295, tint (56,62,79)), plus instance 203's two panels at the left edge.
  - Its light top edge (the "foam line" / "railing") is the 2–4 px cap strip of instance 191.
  - `t4r_fightshot` dropped it because `--far` defaults to 20000 and the wall is ≈ 22,000 deep. With
    `--far 200000` it lands at rows 172–255. `main.cpp` was not touched; the fix belongs to its owner.
- **Floor:**
  - Container B instances 63..121 are three tiles (z ≈ −8293 / −18989 / −29272) × stacked layers at y = 400.
    The layers use 0x295, 0x3ED and 0x456 (vertex colour 0 / 38 / 128 / 51).
  - Their **animation is the UV scroll only.** `fn 0x00181108` adds the instance record's +0x94 / +0x98
    times `dt` (`0x2C6884`) to node +0x78 / +0x7C and wraps into [0,1] when flag 0x400 is set. Speeds are
    multiples of 1/8192 per tick; `t·8192` is a whole number in four match-1 saves.
  - Large flag-0x2 floor polygons are **clipped on the EE** against the wide plane set
    `0x2C66A0+0x190..+0x1C0`: new vertices lie on those planes, and ST is interpolated. They are emitted as
    inline fan/strip batches.
  - One 0x37D ground fan at y = 400 (`0x11E4C0`, inferred to be the shadow layer) is the frame's only other
    runtime polygon.
- **Ruled out (verified):** no generated or deformed mesh. All 3,405 strips come from container batches,
  characters, or clipped copies. MHO and UNDNEW are never drawn. Layer matrices equal the container's.
- **Open:** the EE clipper's address (candidates `0x0018D1D8`/`0x0018CEB8` under `0x001808E8`); instance 348
  (flags 0x290, 216 inline batches); record +0x5C/+0x60 = 25000/30000 on 0x602 layers.
- **Next:** fightshot (its owner): raise `--far`, draw the floor layers in chain order with their ALPHA and
  scroll, and use the clipped geometry or a near-plane clip of its own.

## 2026-12-08 (later) - J5: one-draw scene, texture replay tried, sky dome unclipped
- **One draw:** `t4r_fightshot --chars <iso> [--crec 657,399] [--drawn]` skins both fighters
  (chars.h) and appends their projected triangles to the stage vertex buffer - one SDL_GPU pass,
  depth resolves fighters against stage (ko_match1: 4644 + 4294 tris). Kazuya in front of the
  fence, palm behind him.
- **Sky dome (fixed):** the old `--far 20000` depth normaliser pushed the ±1e6 sky-dome triangles
  outside NDC depth [0,1], so the "black sky" was just the clear colour. Default `--far` is now
  2e6: dome, distant mountains and the sea band draw. The dome is grey128 (its texture is dynamic,
  see below) so the sky is flat grey vs the screenshot's blue gradient.
- **Texture replay (`--tex`, experimental, off by default):** replays the dump's texture packets
  into a `GsVram` window (same path as chars.cpp) and MODULATEs textured strips in `shade_vertex`
  (texel × vertex colour; pure-black texel → keep vertex colour, the upload is missing).
  Verified on ko_match1: the sand-grid texture (tbp0 `0x2360`, PSMT4 1024²) survives and samples
  correctly (clean tan plane with `--only 13 --tex`). But the ground around it is a mosaic of
  ~coplanar tiles (inst 130 at (-28000,400,-20000) scale 25, inst 169 at (2329,400,-18989),
  vertex (0,0,0,α=128) - the sea) whose textures are **re-uploaded every frame** (the 0x456
  UV-scroll batches), so the save's VRAM holds overwritten garbage there and they render dark.
  Conclusion: for a static capture, vertex colour is the faithful stage path; per-frame textures
  need the water system decoded (branch `water` task). Debug aids added: `--skip N` (repeatable),
  `--instcolor` (instance-id falsecolour map), UV/TEX0 columns in the `--only` strip dump.
- **Open:** fence band ~80 px below the screenshot railing (per-instance data); sky-dome texture
  (dynamic); sea/foam blend (water agent); FOGCOL still fitted, not read.

## 2026-12-08 (later) - J5: beach floor blend state; textures are resident, not per-frame (branch `water`)
- **water.md §8.** fightshot's merged instance 169 = container B inst 86 and 130 = B:47 (A has 83 instances).
  The "sea" tiles with vertex colour (0,0,0) are **destination-alpha mask writers**:
  - TEST ATST NEVER + AFAIL FB_ONLY, blend `(Cs−0)·As+Cd` with Cs = 0, so RGB is unchanged and the GS writes
    the scrolling mask texture's alpha (CLUT 0x381D = ramp, α 0..128) into the frame buffer;
  - the following layers blend with `Ad`: wet sand 0x2B47 `(Cs−Cd)·Ad+Cd`, reflection 0x3ED
    `(Cs−0)·Ad+Cd`, foam 0x28C7 `(Cs−0)·Ad+Cd`.
- **Per frame only the UV scroll changes** (§4.2). Headers and vertex colours are byte-identical across saves.
  0x3B9/0x780 do not run; 0x312/0x37B draw character data only.
- **No stage texture is re-uploaded per frame:** all 1,500+ image transfers in the frame target DBP ≥ 0x3B60.
  The layer textures are the resident packets `0xBFE7E0` (T4, 0x28C7..) and `0xC3B840` (T8, 0x2CC7..), with
  CLUTs at `0xCE2100..0xCEF580`. fightshot's dark tiles are MODULATE × (0,0,0), not missing uploads.
- **Next (renderer owner):** add an alpha channel and draw the layers in chain order (mask: alpha-only
  write; colour layers: `Ad` blends), with textures from the resident packets.
- **Open:** FRAME_1.FBMSK (must allow alpha writes), the EE clipper address, instance 348.

## 2026-12-08 (final) - J5: the ko_match1 frame calibration is DONE
- New spec `docs/specs/j5_fight_frame.md`: feature-by-feature comparison of the fightshot render
  against the save's `Screenshot.png`, with the reproduce command and the known-differences list
  (sky texture, dynamic water layers, HUD, shadows, motion blur, wall graffiti, fitted FOGCOL).
- The "fence band ~80 px low" note is **withdrawn**: `--instcolor` showed the band I compared was
  the water-tile mosaic, and the wall (inst 274 = water.md's inst 191) draws at the right rows
  (172–255 vs 173.6–254.8) and colour ((63,69,89) vs (75,80,106)) once `--far` covers it.
- Floor: the black mosaic was the coplanar water layers without their per-frame textures; they are
  now skipped by default (`--water` opts back in). Arena floor lands within ~25/255 of the
  screenshot. Depth stays LESS (LEQUAL made the fighters' inner surfaces win - tried and reverted).
- Merged state: `chars` = main + fighters + stage + calibration (all pushed). Merging `chars`→`main`
  remains Angelo's call; the `water` branch's spec (water.md) is referenced from j5_fight_frame.md
  and should ride along with the merge.

## 2026-12-08 (even later) - honmaru renamed; chars merged to main; city stage + alpha pass
- Project renamed **honmaru** (README/AGENTS; remote now `AngeloGalav/honmaru`). `chars` and `water`
  merged into `main`.
- **Alpha pass:** the batch header's GS ALPHA_1 (q1) / TEST_1 (q4) are parsed into `StageStrip`.
  Vertex alpha is the GS convention (0x80 = 1.0): fightshot draws α<0x80 strips in a second
  pipeline (SRC_ALPHA blend, no depth write) after the opaque pass. TEST_1 0x51809's alpha method
  is ALWAYS (bits 0-2 = 1) - nothing is discarded (the docs' "GEQUAL 0x80" reading does not hold
  for the glass, which is drawn with α 51 in-game).
- **Second stage (ko_round1_match2, city):** containers 0xcf16e0 + 0xcf6850, floor y=0, fighters
  657 + 729 auto-found; the glass panels between camera and arena now blend (j5_fight_frame.md §5).

## 2026-12-08 (shadows) - J5: fighter ground shadows approximated in fightshot
- `t4r_fightshot` now draws each fighter's ground shadow (on by default, `--noshadows` to skip):
  the skinned mesh projected along `normalise(L0.x, L0.y*6, L0.z)` onto `y = --ground + 2`, black
  at α 55/255. K and α are **fitted to the ko_match1 reference** (blob ~0.5x fighter height from
  the feet, sand darkened by ~55/255), not read: the 0x37D shadow-map matrix is VU1 data memory,
  not in the save. Method and checks in j5_fight_frame.md §5b.
- Coplanar self-overlap needed a depth prepass (no-op blend, depth write) + a re-draw with depth
  compare EQUAL: coplanar depth ties are an epsilon coin flip, and a plain blend pass stacked
  2-3 blends per pixel (measured 127->77->48). One blend per pixel now (127->100 uniform).
- Verified on both stages: ko_match1 blobs match the reference position/darkness within the fit;
  ko_round1_match2 shadows land on the y=0 pavement with `--ground 0`.
- Note: `build/ko_match1_shot.png` currently holds the reference `Screenshot.png`, not a render -
  don't diff against it. The sound track is on branch `sound` (smart agent).
## 2026-12-08 - J5: sound track opened (branch `sound`, `docs/specs/sound.md`)
- **Banks:** headerless raw PS-ADPCM DATA.BIN records (no VAG/Namco header). Their sample tables are in the
  program: 55 bank descriptors at `0x0031B190` `{table ptr, size, kind, first index, count}` (0 common = rec 2,
  1–30 stage/system slots, 31–54 characters), pointing to 8-byte entries `{u32 offset, u16 pitch, u8, u8}` at
  `0x0031B728`. Verified: every character bank's samples end on the end flag right before the next entry;
  King's sample 0 decodes to a clean 0.52 s, 16 kHz WAV (`tools/sound/t4snd.py wav`, output in build/ only).
- **SPU2 (ko_match1):** sound RAM at `SPU2.bin` + 0x10004; voice records 0x108 bytes at 0x210214 (core 0) /
  0x2121D4 (core 1). Banks 0, 6 (beach, rec 1011), 34 (King) and 46 (Kazuya) are loaded; every keyed-on SFX
  voice starts exactly on a table entry, at the table's pitch (`t4snd.py voices`).
- **Music:** records 276–278 are headerless stereo PS-ADPCM, 0x200-byte L/R blocks, played at pitch 0xEB2
  through two 0x400-byte rings. ko_match1 plays rec 278 at ≈0x2A19400 (≈876 s in). Track table and per-stage
  selection: **not found** (searched the ELF, EE and IOP RAM; ruled-out list in the spec).
- **EE driver:** SIF RPC client 0x01CCA440. Command 0x100 sends a per-frame byte-coded command stream (opcode
  table with operand sizes in the spec, meanings unknown); 0x200 = sector reads; 0x600/0x1100/0x2100/0x2200/
  0x3000–0x3300/0x8000 are listed, still unread.
- **Next:** read the 0x3000–0x3300 callers (`0x00227BD8`) for the music track selection; read the bank loader
  (`0x002241B4`) for the stage→slot mapping; decode the opcodes (IOP driver image, or log streams against
  known sounds); then the native mixer.

## 2026-12-08 (J5 close) - sound merged; music decodes; J5 marked done
- Merged branch `sound` (smart agent): `docs/specs/sound.md` + `tools/sound/t4snd.py`. Verified
  independently before merging: `banks`/`voices` reproduce the spec, King's sample 0 decodes to the
  claimed 0.52 s WAV (peak 32,560), guards pass on the branch.
- Added `t4snd.py streamwav`: decodes the music records (stereo, 0x200-byte L/R block interleave,
  ADPCM history across blocks). The ko_match1 ring position (record 278 @ 0x2A19400) yields 10 s of
  continuous stereo music (peak 27,179, per-second RMS 4.4k-6.5k); the beach ambient loop (bank 6
  sample 0, live on v24) decodes to exactly 10.00 s with loop flags set. sound.md §7b.
- **J5 marked done** in the plan's table: gate = the two calibrated fight frames vs the saves'
  screenshots (j5_fight_frame.md) + the sound decode (sound.md), differences listed as the gate
  requires. Deferred with notes: HUD (J6), native mixer port, MPEG-2 FMV, dynamic sky/sea textures,
  motion blur. If Angelo wants any of those inside J5, reopen from this entry.

## 2026-12-08 (J6 start) - fight renderer extracted to src/render/ (t4r_render)
- The SDL_GPU side of the calibrated renderer moved from `tools/t4r_fightshot/main.cpp` into
  `src/render/fight_renderer.{h,cpp}` (the `render/` module ARCHITECTURE.md planned): `FightVertex`
  (16-byte CPU-projected vertex) + `FightRenderer` owning targets, shaders and the four pipelines
  (opaque / shadow depth prepass / shadow EQUAL blend / transparent) and the readback. The caller
  projects and shades on the CPU and hands over `[opaque | shadow | transparent]`.
- CMake: new `src/render/render.cmake` builds `t4r_render` (SPIR-V generation moved there from the
  fightshot devtool); `t4r_engine` now links it. fightshot is now scene assembly only.
- Verified byte-identical: ko_match1 and ko_round1_match2 renders match the pre-refactor PNGs
  exactly (md5 `e6f3d6ee...` / `737d674a...`); engine `--shot` browser smoke passes
  (`SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy`); tree/code guards clean.
- Next (J6 trunk, this agent): a fight screen in the engine - scene assembly from the DISC
  (MAPTK4 instance transforms resolved statically, camera from the J4 `view.cpp` core, light rig
  source to find) instead of a RAM dump. Smart agent: menus/text/saves on branch `flow`.

## 2026-12-08 (stage-from-disc) - the beach MAPTK4 is disc-identical; loader stamps programs + tex bases
- Matched the `ko_match1` RAM containers to the disc: **rec 1014** (beach stage) holds both -
  `+0x1d85b0` = RAM `0xcef9f0` (83 inst / 83 models), `+0x229c80` = RAM `0xd410c0` (363 / 287).
  Scratch `build/stagecmp.cpp` (links t4r_disc) compares the parsed containers field by field.
- **Every parsed field is identical** (world matrices, all vertices/normals/UVs/colours, header flags)
  except the two loader patches stage_geometry.md §1.1 already classes: the MSCAL program stamp
  (disc 0 -> RAM 0x295 default, 0x456/0x3ED water, 0x37D shadow, 0x780 x3) and the texture base.
- The texture base is **per container** (A +0x2360, B +0x28c7), answering §3's open note; a disc-driven
  renderer sidesteps it by sampling the record's packet window at the disc DBPs (§1.5).
- So the engine can build the beach scene from rec 1014 + the packet block, no RAM needed; the only
  loader decision to reproduce is the per-batch program choice (still **unknown** rule; default 0x295
  renders everything except the water layers, which the renderer skips by default anyway).
- LIGHT pointer: rec 1014's `LIGHT` container (+0x79820) holds the main light dir (0.8418, 0.2578,
  -0.4743) + colour (0.8, 0.8, 0.8) = the RAM rig; framing/fog/ambient still open (stage.md §LIGHT).
## 2026-12-08 (J6 flow) - menus, text, modes and saves specced (branch `flow`)
- New specs on branch `flow`: `docs/specs/text.md`, `menus.md`, `modes.md`, `saves.md`. Each fact is marked
  verified (command or capture), inferred or unknown. New tool `tools/flow/t4flow.py` (fonts, text, strings,
  menu, options, chars, stages, slots, survey, layout, state) reproduces the disc facts and probes PCSX2 EE
  dumps.
- **Text (closes D12):** one printf-like printer `0x0022BAF8` with layout escapes (`%H %V %h %v %F %C %A %P`),
  a run queue at `0x01CD07A0` (verified against 5 saves: `GAME OVER`, `STAGE 2`, the timer, `INSERT COIN`,
  `CREDIT`), and 9 fonts (`0x0031F1D8`):
  - fonts 1–5 draw from the record-1 atlases (6×11 cells, 25 CLUT palettes for 2–5);
  - fonts 6–8 are 4bpp glyph sets inside the program, with Shift-JIS rows and `0xF0xx` pad icons;
  - text records 6–15 and 26–46 are block directories of strings ending `05 0D 0A`.
- **Menus:**
  - the front end is 2D TIM2 sprites plus program text; screens step `{condition, action}` descriptors;
  - main menu table at `0x0030D4C8` (11 entries → game kinds);
  - 15 options pages at `0x002B9DF0` editing the options block `0x0036C2B8` (byte map in menus.md §3.1);
  - the `2DL` sprite layout block is decoded;
  - the front-end slots 57–119 map to their records.
- **Modes:**
  - the mode word is at `0x00357D38` and the game kind at `0x002A8BF8`; movie m = record 47+m (MPEG);
  - character select table `0x002BA620` → file n → records 319+6n…; stage s → records 991+4s…;
  - arcade ladder: 8 fights, Heihachi last on stage 11, and stage candidates per slot (verified against
    `ko_match1` / `timeout_match3`); the 23 Story ladders are dumped too.
- **Correction for the J4 docs:** `fn 0x0025C028` (kind 9 and mode 4) means **TEKKEN FORCE active**, not
  "demo".
- **Saves:**
  - system data `BASLUS-20328Tekken-4`, 0xC400 bytes; combos `BASLUS-20328TechNN`;
  - replays `BASLUS-20328` + an 8-character base-91/92 key (date, stage, both fighters);
  - icons and icon.sys come from records 22–25.
- **Attract (bonus):** the attract fights are live CPU vs CPU fights (kind 1 / 10), not recorded input
  streams.
- Lead for `sound.md`'s missing track table (not edited here, it belongs to the sound track): the BGM name list
  at `0x00313030` (`{id, name*}`: 0 SELECT 1P … 14 HON-MARU … 18 STAFF ROLL, 40 PROLOGUE, 42 RESULTS); inferred
  stage s ↔ BGM s+3.
- Open / next on `flow`:
  - a capture taken on the character-select screen (the `charsel` dump was actually an attract fight);
  - the system-data serializer and its 0xC400 layout (a `.ps2` card image would settle it);
  - formats of records 103/238, 105/106 and 1120;
  - Team, Survival and Time Attack rules; mode 0xC;
  - then a front-end path in the engine (title → menu → arcade ladder).

## 2026-12-08 (engine fight screen) - `t4r --screen fight` renders the beach from the disc, no save
- New `src/scene/fight_scene.{h,cpp}` (in t4r_engine): MAPTK4 + camera + lights -> FightRenderer lists.
  Shading mirrors fightshot's calibrated path (grey128, texture MODULATE with black-texel fallback,
  one-light diffuse + colour modes, fog); water layers skipped by the same data rule.
- View convention settled (camera.md §1): row 1 is view-DOWN, built as right = up x forward,
  down = forward x right; screen y grows with view y (fightshot's ydown path). Verified against the
  ko_match1 slot-0 matrix: the game's matrix is exactly that construction from C/T/up=(0,-1,0).
- New `src/app/fight_screen.{h,cpp}`: owns a hidden-window SDL_GPU device (as fightshot), builds every
  MAPTK4 in the record (default 1014, `--stage N`), samples the record's packet window for textures
  (block +0x04 == 0x20, same recipe as t4tool model), renders 640x448 and blits to the framebuffer.
  Camera for 1014 is the capture's slot-0 C/T (a fact, not a save dependency); other stages get a
  bounds overview. `--shot` works headless (lavapipe).
- Result: beach frame with correct geometry/horizon vs the fightshot reference; sky/sea read grey -
  their textures are runtime-generated (the J5 deferral), not in the disc packet window.
## 2026-12-08 (J6 flow, captures) - system save decoded from a real card
- Angelo supplied new PCSX2 states (main_menu, options_menu, timeattack_fight, team_battle, survival,
  tekken_force, story_battle, story_intro_law) and a memory card `saves/Mcd001.ps2`.
- **System save decoded (saves.md §5):**
  - scramble: `c[i] = p[i] + 5·c[i−1] + 1` (mod 256), with a zero-sum checksum byte at +0 and a size field
    0xC400 at +1;
  - payload: options/progress `0x36C2B8` (0x88), four ranking tables `0x36C5F8` (0x2820), block C
    `0x36EE28` (0x164), block D `0x35B240` (0x3C00), `.data` table `0x2CF560` (0xC8);
  - verified: the card's file passes both load checks and equals RAM in every block
    (`t4flow.py sysdata build/flow/Mcd001.ps2 build/flow/story_intro_law_ee.bin`);
  - `t4flow.py card` reads PS2 card images.
- **Ladders against captures:**
  - Story uses the arcade arrays (Kazuya's 9-fight ladder matches story entry 15 exactly);
  - Tekken Force uses stages 12–15;
  - Time Attack looks like a fresh arcade ladder.
- **Menus:** on the options screen only the description is printer text; the items and title are pictures.
  Record 110 = name plates, 1096 = digit strip. The `2DL` field at +0x54 is a sprite id (main-menu ids
  100+i…).
- **Character select mapped (menus.md §8)** from the `character_select` capture:
  - it is mode 6, sub 2;
  - the 4×5 grid at `0x30F078` holds `{select slot, up/down/left/right neighbour}`; cell 8 = RANDOM;
  - per-player state is at `0x36C340`;
  - matches the screenshot cell by cell (`t4flow.py select`).
- `practice_mode` noted (kind 7).
- Angelo (2026-12-08): no ending, real main-menu or replay/combo captures are needed. Those items stay
  inferred/unknown in the specs.
- Next on `flow`:
  - which records and positions draw the select and menu pictures (2DL sprite id → picture);
  - then the front end in the engine.

## 2026-12-08 (fight screen fighters) - skinned fighters join the disc-built beach
- New `src/scene/fight_char.{h,cpp}`: CHRTK4 record -> mesh + packet-window colours + skeleton +
  motion bank (rec-1/rec-2 search), `set_motion` = the browser's verified path (motion_decode_time
  -> channel table -> chr_skin_rot_matrices). `build_char_scene` places it with the fighter's
  world matrix (fighter+0xE10, character_render.md) and fightshot's view-facing light.
- CHRTK4 model space settled empirically: y-down like the world, origin at the WAIST (head local
  -1150, feet +728) - the fighter matrix y is waist height (P0 1421 -> feet 2149 = sand).
- `chr_skin_point` is not alias-safe (it zeroes `out` first) - pass a temp, as the browser does.
  That aliasing was the blow-apart; the browser was always right.
- Motion entries do NOT align across characters: entry 27 = guard stance for Paul (321, J3) and
  King (399), but a roll for Kazuya (657); entry 0 is a special slot for both. `--idle N` selects
  the entry; the per-character idle/guard entry map is an open item that the J4 fight state will
  supply properly (the game picks the motion, we should not).
- Fighters' hand/face submeshes skin with the body bank and scatter (skeleton.md §5.5: separate
  15/38-channel banks) - open; the body itself is correct.
- `t4r --screen fight` now shows the beach + Kazuya + King from the ISO alone. King in his guard
  stance (build/fight_idle.png); Kazuya rolls until his entry is mapped.

## 2026-12-08 (J6 flow) - HUD spec written (docs/specs/hud.md)
- The J5 HUD deferral is specced: record **1096** = 19 HUD pictures (timer digits, bar frame/fills, timer box,
  pips, flashes, WIN(S)), record **1097** = 24 name plates; per-frame fill `0x1F1628` (from the round tick),
  three lists (sprites 0x49, quads 0x4B, plates 0x4A) flushed by `0x1F1EF0` in main-loop step 5; damage
  trail, pip animation, timer digits/∞, top-line text, and the announcement text slots `0x392730`
  (ROUND/READY?/FIGHT!/K.O./result) with positions, colours, fonts and timings.
- Verified on `ko_match1` with the new `t4flow.py hud` (timer 2830 → 47, P0 pip flash state matches).
- Not in arcade: combo/counter text (none). Open: plate-index mapping, the practice DAMAGE overlay.

## 2026-12-08 (J6 flow) - stance motion per character (docs/formats/motion_entries.md)
- The game never indexes a bank directly: the motion is the current move record's `+0x00`
  (`bank<<14 | index`, bank 2 = shared rec 18). The stance move is **indirect slot 1** of the moveset header
  (`header+0x18`); movesets are records 319+6f (LZ77), header pointers = file offset - 0x1A0.
- Verified on `round1_transition_match1` / `practice_mode`: Kazuya stance = **shared bank 415** (88 f),
  King = own 0 (60 f), Law = own 2 (98 f). Full per-file table via the new `t4flow.py stance`.
- This explains the fight-screen Kazuya roll: his stance is not in his own bank. Supersedes "entry 27 =
  guard". Next (engine): `fight_char` needs shared-bank sampling + the stance from slot 1; other slots
  (win/KO poses) are open.

## 2026-12-08 (HUD text) - the text printer renders; TIM2 header length corrected
- New `src/scene/text.{h,cpp}`: the CPU text printer of text.md. Fonts 1-5 from the record-1
  atlases (block 0 = 360x671 fonts 2-5, block 1 = 96x187 font 1, blocks 2-26 = the 25 CLUTs);
  fonts 6-8 from the program glyph sets (0x2BD100/30/60). GS MODULATE blend (texel*vertex/0x80),
  alpha = texel_a * alpha/128. Shift-JIS lead-byte pairing via the 0x30F9D0 table; lower folds to
  upper for the atlases. `--screen text` draws the text.md §3.1 capture strings for verification
  (build/text_demo.png): blue STAGE 2, silver GAME OVER, cyan timer all match the captures.
- **TIM2 format fix**: the image-section header is `hdr` bytes long (u16 at +0x0C, **48 on all 72
  disc sections**), pixels at +hdr, CLUT after pixels, no 32-byte tail. The old 16+tail model fit
  the size equation but read pixels 32 bytes early (atlases came out one cell rotated per row).
  Fixed `src/disc/tim2.{h,cpp}`, the synthetic test, and docs/formats/tim2.md. This had silently
  shifted every `tim2_decode` image (browser TIM2 preview, t4tool tex) - none were load-bearing.
- The fight screen overlays the HUD (hud.md positions): top-line timer, ROUND 1, name plates
  (KAZUYA/KING from the 0x31A5C8 short-name table). Fighters now take their **real stance** from
  motion_entries.md §4 (the flow agent's table): Kazuya = shared bank (rec 18) entry 415, King =
  own bank entry 0. `SceneCharacter` gained `set_shared_bank`/`set_motion(...,shared)`; rec 18 is
  the shared bank directly (1665 entries at offset 0). build/fight_stance.png: both stand in their
  fighting stances on the disc-built beach, no save file.
- Branch note: the flow agent finished both dispatched tasks (HUD spec c6694ef, stance map
  40e5a78) and left the checkout on `flow`; main fast-forwards to it. `--idle N` still probes an
  own-bank entry for both fighters.
- New `src/scene/hud.{h,cpp}`: the fight HUD sprite layer. Records 1096 (19 pictures) + 1097
  (24 plates) decode via the fixed tim2_decode; `draw_fight_hud` blits the arcade HUD at the
  hud.md §3 coordinates (timer box/digits, bar frames/backgrounds, health gradient cropped to
  length, round-win pips, name plates). The fight screen drives it with the ko_match1 facts
  (timer 47, P0 69% + 2 wins, P1 KO'd): build/fight_hud3.png shows the full HUD over the beach.
  The plate table is indexed by **char id** (Kazuya 14, King 3), not the name index (hud.md §3.4).
  Open: the 14 px bar slant, the damage trail, the pip flash/glow animation, the 0x1E2FF8 map.
- `TextPrinter::draw_centred`: nearest-neighbour glyph scaling with the advance scaled too
  (hud.md §6 announcement draw). `--announce TEXT` on the fight screen plays the §6 slot model
  (8-frame zoom-in from 1.25, hold 30, 8-frame zoom-out with alpha -1/8/frame): build/ann_3.png
  (zoom), ann_20.png (hold), ann_42.png (fade). The fight screen now shows the full arcade
  presentation from the ISO alone: stage + fighters + HUD + announcement.
- New `src/app/menu_screen.{h,cpp}` (`--screen menu`): the main menu (mode 2). The 11-entry mode
  list is read from the program table at 0x30D4C8 (menus.md §2) and drawn over the record-118
  background with the text printer; up/down move the cursor, Start on ARCADE pushes the fight
  screen (build/menu.png). The mode list/kinds are the game's; the layout is ours (2DL not decoded).
  This is the boot -> menu -> fight screen-flow seed. Next front-end pieces: the 2DL layout block,
  the character-select grid (menus.md §8, assets rec 110/111/117/239 verified to decode), and
  wiring the live J4 fight state to drive the fighters/camera/HUD instead of the capture facts.
- New `src/scene/fight_state.{h,cpp}`: the **live round flow**. An engine-owned EE RAM image (the
  ELF's file-backed segments + two synthetic fighters at 0x400000 stride 0xF20 + the round globals
  seeded from the ko_match1 facts) runs the ported, diff-tested `fight::round_tick` one frame at a
  time. Hooks stand in for sound/announcer/sub-modes: they queue the hud.md §6 announcement slots
  (0x1EFD20 + the result announcers 0x1BB7B0/0x1BB9F0, table 0x30B998), answer per-file lookups
  (0x1E2E80 name, 0x1E2FF8 char id, 0x1DDE30 timer table 0x2B8920) and the intro's sprintf
  (0x2A2A00, mini-printf), and answer the sub-mode handshake at 0x357D48 (0x16/0xC -> round_start +
  pending 1; 0x14 or state 0x1D/0x1E with the match over -> fight end). The engine feeds Start edges
  for the entrances and between-round waits (no move system yet: ram[0x1C]=0xFF keeps synthetic
  fighters' "moves" undone; state 0xA gets +0x272 after the result text). The fight screen is now
  live: ROUND 1/READY?/FIGHT! from the state machine, timer counting, top line STAGE n + elapsed,
  --ko N scripts a KO (PERFECT -> pip -> health reset -> ROUND 2: build/live_20/120/ko215/ko470.png).
  Start feeds the pad edge, Select quits. ElfImage gained segments(). T4R_FIGHT_DEBUG prints the
  state per frame. Open: victory/entrance motions per state, the fade states 0x1C-0x1E presentation,
  results screen after match_over.
- **Front-end: select + arcade ladder** (pushed with this entry). `src/app/select_screen.{h,cpp}`:
  the 20-cell grid (table 0x30F078), select table 0x2BA620 (slot -> costume files), per-file table
  0x30E100 — unlock state read from each file's unlock fn (+0x18: 0x1E2C88 = always), char ids from
  +0x00; faces rec 111 (`?` tile = block 24), portraits 117, plates 110, background 118 (all decode
  from the disc; layout ours). `src/app/arcade_screen.{h,cpp}`: the ladder (modes.md §5.2) — seven
  random unlocked slots (never the player's, no repeats), slot 7 = HEIHACHI (select 13, file 52) on
  stage 11, stages drawn per-slot from the candidate lists skipping used + stage 9. Win -> next
  fight, lose/end -> menu (ending movie + CONTINUE? open). The menu's ARCADE entry pushes it;
  FightScreen now takes file0/file1/stage from the options (stage s -> records 991+4s..994+4s),
  spawns with each file's stance motion, and reports the match result to the ladder after the fade
  states. Headless driving: `--pad "frame:button,..."` (run() and --shot), `--ko` takes a list,
  `pN` scripts P0's KO. Verified end to end (`build/arcade_*.png`, `build/select.png`,
  `build/menu_after_loss.png`): menu -> arcade -> select KAZUYA -> 8 fights (stages all distinct,
  final HEIHACHI on STAGE 11, YOU WIN + pips from the live round state) -> menu; the loss path
  returns to the menu. `t4tool pics` dumps every TIM2 block of a record. Open: the other menu kinds
  (VS/Story/Survival/Practice/Training/Team/Tekken Force/Options/Theater), the title/attract screen,
  victory/entrance poses, results screen, saves gating unlocks.
- **Front-end: every fighting mode + Options** (pushed with this entry). `src/app/arcade_screen` ->
  `src/app/mode_screen.{h,cpp}`: one select-then-fight screen for kinds 0/2/3/4/6/7/8 — Arcade (the
  ladder), Story (the chosen file's story index into the table at 0x2B8E60: fight count, fixed rivals
  {slot, select, costume mask}, fixed stages, excluded slots — KAZUYA's ladder verified: slot 6 JIN,
  7 HEIHACHI/1 on stage 9, 8 JIN/3 on stage 16), VS (two selects, one fight), Team Battle (three
  picks per player, winner stays, three losses end it), Survival (random fights until a loss),
  Practice/Training (one random opponent). `src/app/options_screen.{h,cpp}`: the 15 option pages at
  0x2B9DF0 with the real items and choice names (DIFFICULTY LEVEL MEDIUM -> VERY HARD headless);
  submenu items jump to page `default - 2` (verified), SETTINGS links step +2 (inferred); values live
  in an engine-owned 0x100-byte block standing in for the game's options/progress block at 0x36C2B8
  (saves.md §5 will read/write it). The menu pushes them (kinds 0/2/3/4/6/7/8/11); only TEKKEN FORCE
  (minigame) and THEATER (FMV) stay unwired. `--screen story|vs|team|survival|practice|training|options`.
- **Saves: system data import/export + unlock gating** (pushed with this entry). `src/save/sysdata.{h,cpp}`:
  the 0xC400 system-file codec (saves.md §5.1 — checksum byte, running scramble, size-field check).
  The Engine owns the 0x88-byte options/progress block (the game's 0x36C2B8): `--import-sys <file>`
  reads a system file's block at boot, `--export-sys <file>` writes one back on exit. OptionsScreen
  edits that block (item defaults applied only when nothing was imported); SelectScreen's unlock
  predicate now matches the game's (fn 0x1EC350, saves.md §5.2.1): progress files test
  `byte(block+0x60+char id) & (1<<costume)`. Verified headless: a synthetic all-unlocked file fills
  the outer select cells with faces (`build/select_unlocked.png`); the user's own card file (extracted
  with `t4flow.py card`, all-zero bits) keeps the `?` tiles; an option set to VERY HARD survives
  export → re-import and `t4flow.py sysdata` accepts the exported file (checksum ok, size 0xC400 ok).
  Open: setting unlock bits on arcade clears (the game's unlock rules are unresearched), reading
  `.ps2` card images directly (extract with `t4flow.py card` for now), rankings, CONTINUE?, the
  ending movie (FMV), the title/attract screen, victory/entrance poses.
- **Arcade-clear unlock chain** (pushed with this entry): `ModeScreen::on_clear` replays fn 0x1EC248
  (chain table 0x30F7E8 + slot lists 0x30F7A0, saves.md §5.2.2) after an Arcade/Story clear — KAZUYA
  clear → JIN unlocked, verified through export → import → the select grid (`build/select_jin.png`).
- **Rankings block** (pushed with this entry): `src/save/rankings.{h,cpp}` — defaults (verified vs the
  card) + the survival insert (fn 0x1EA330). The Engine imports/exports it at +0x8D of the system file;
  a Survival run records its win count (verified: 8 wins → `KAZ 56 8` above the default 7s). Also
  `--lose-fight N` scripts a ladder loss.
- **Card import + title screen** (pushed with this entry): `--import-sys` reads a whole `Mcd001.ps2`
  (src/save/cardfile, port of t4flow card_files; round-trip byte-identical to the t4flow extraction).
  `src/app/title_screen.{h,cpp}`: the mode-5 title (sky rec 242 b1 stretched, TEKKEN 4 logo rec 1098 b0
  added at (336,224), blinking PRESS P1 START); Start fades to the menu after 0xB4 frames, no input
  loops (attract demo unwired). The default `--screen` is now `title`, so a plain run is boot → title →
  menu. Verified: build/title.png, build/title_to_menu.png, all 12 screens smoke-tested.
- **Boot flow verified end to end** (pushed with this entry): a plain run is title → Start → menu →
  Cross (cursor starts on ARCADE) → select → Circle → arcade fight 1 (build/boot_fight.png). Added
  T4R_PAD_DEBUG (prints injected pad edges per frame). Note: the menu confirm is Cross, select is
  Circle/Start.
- **Memcard LOAD/SAVE in options** (pushed with this entry): page-6 items work through
  Engine::load_sys_file/write_sys_file (card-aware); banner LOADED/SAVED. Verified round-trip.
- **Fade + camera findings** (pushed with this entry): FightScreen presents the 0x1C fade (fn
  0x1BD968's ramp, tracked so a flow that skips 0x1C invents nothing). camera.md §6 records the
  per-stage shot table at *(block+0x1e1)+0x18c (0x90 entries, camera xyz at +0x70) - mapping it is
  the path to per-stage cameras. Open J6 items now: victory/entrance poses, the shot tables, and the
  blocked tracks (FMV ending/theater, Tekken Force, attract CPU demo).
- **Menu confirm + VS/Story verified** (pushed with this entry): the menu confirms on any face button
  or Start (fn 0x1E0AA0 & 0x8F0, menus.md §2) — Circle now works like Cross. VS (KAZUYA vs PAUL) and
  Story (JIN → HEIHACHI) verified end to end. Win-pose selection probed and recorded in
  motion_entries.md §5 (stays open); camera.md §6 has the runtime shot list structure.
- **Arcade boot-to-ending closed except the movie** (pushed with this entry): a cleared Arcade/Story
  ladder runs ENDING (placeholder) -> RESULTS (CHAMPION + name) -> menu, after the unlock chain;
  verified headless end to end (build/arcade_to_menu.png). The movies are MPEG-2 MP@ML 640x448
  interlaced (modes.md §3) and the decoder approach is **open decision D14** (plan §7): clean-room
  MPEG-2 decoder vs deferring FMV to its own milestone. Everything else J6 lacks is behind D14 (ending,
  Theater) or CPU AI (attract demo); Tekken Force is its own mode.
- **J6 CLOSED (D14 decided)**: Angelo (2026-12-08) — defer the FMV decoder; the placeholder ending
  closes J6 (plan §3 J6 row, §7 D14). The MPEG-2 MP@ML decoder is its own track (J6.5). Next per the
  plan: **J7 — Linux release** (packaging, settings, controller support, CI builds, known-differences
  list).
- **J7 started — Linux preview** (pushed with this entry): `docker/release.sh` builds the tarball
  (binary + README + KNOWN_DIFFERENCES), CI publishes it as an artifact on main; the dev image's
  SDL3 gained the X11 backend (build-time libX*-dev, runtime dlopen) so the release binary opens a
  window on the desktop — first interactive run started (title on display :0). Audio is optional at
  SDL_Init (silent start instead of no start). Remaining J7: settings file (vs flags), frame pacing
  check on real hardware, and the release checklist. The big playability gap is the pad→fighter
  command-recognition port (fn 0x1ABBD8 family reads the pad words; nothing ports them yet).
- **Pad→fighter chain mapped and the live pump wired** (2026-12-09, supersedes the correction note
  above): the command recognition does **not** need a port — it is original code that runs per frame
  inside the interpreter once the fight spine runs: `0x197E18 → 0x197DD0` dispatches on `+0x6D0`
  (0 = reacquire `0x19E700`, 1..2 = tick `0x19F200`, ≥3 = frozen) and `0x19DA48` writes
  `+0x6D4 = kMapped[port]` and matches the tables at `0x30A090` (input.md, all verified). The raw
  word layout is verified (bit 11 Start, high nibble the D-pad — four independent checks). Wired:
  `FightState::tick` now runs the ported `fight::input_frame` with the SDL pad (`pad_game_raw`,
  left stick → directions) every frame, and `fight::fight_frame` is called in the live state; the
  pump is proven live (`T4R_FIGHT_DEBUG` shows `mp=2000` on a scripted right hold, KO regression
  passes). **Blocker for playable fights:** the live engine stubs every original callee
  (`FightState::hook` default → 0), so the fighter tick never executes — the deferred J4 live
  wiring (run the spine's callees in the `Ee` interpreter over the engine image, and set the
  fighters up through the original's own init instead of the synthetic stand-ins) is the next
  playability step, bigger than an input port. The prompt's fn attributions (0x1ABBD8 family) were
  wrong: 0x1ABBD8 is the title/demo PRESS START handler; 0x19B24C/0x19FA08 are function ends.

## 2026-12-09 - visual fidelity pass 1: CLUT order, per-pixel textures in the fight renderer
- Angelo: "it doesn't look at all like the original ... looks like a fangame rather than a port".
  Reference frames: every `.p2s` in `saves/` carries the original's `Screenshot.png` (extract to
  `build/ref/`); they are the ground truth for this pass.
- **TIM2 CSM1 CLUT order (fixed, verified):** 8bpp CLUTs were read linearly; they are GS CSM1
  (docs/formats/tim2.md). Select faces, portraits and menu art lost their speckled false colours.
  `t4r_disc_tests` 65 passed (tim2 sweep 1982 images, 0 bad).
- **Fight renderer textures per pixel (new):** the renderer only had vertex colours (each vertex
  sampled one texel), which is why stages and fighters looked flat. Now:
  - `src/scene/tex_atlas.{h,cpp}`: textures stay indexed as on the GS - one R8_UINT index atlas
    (4096 wide) + one 256-wide CLUT image; keyed per window/TBP0/TBW/PSM/TW/TH and per CBP.
  - `FightVertex` grew w (perspective-correct UV like STQ), texel UV, atlas rect, CLUT row, fog,
    flags (wrap modes; CLAMP 2 = clamp in a sub-rect, 3 approximated as repeat). Old 7-value
    initialisers still mean "untextured, w = 1, no fog" (t4r_fightshot unchanged).
  - Fragment shader: 4 index taps -> CLUT -> bilinear, MODULATE `colour * texel / 128`, alpha
    test (texel alpha < 0x40 discarded; chrtk4.md TEST_1 is GEQUAL 0x80), fog after MODULATE
    (uniform fog colour), as the GS orders them.
  - CLUT alpha is now kept (GS scale x2); a CLUT with zero alpha throughout stays opaque.
  - Background strips (q0.w != 0: sky dome, far backdrop) keep the vertex-colour path: their
    textures are re-uploaded per frame (water.md) and the disc window holds other data there
    (verified: textured, they render as white blocks).
  - Result (`--screen fight`, beach): palm trunk and fronds textured with cut-outs, King's jaguar
    mask/tail spots, belt, hair strands; stage wall/floor textured.
- **Still wrong vs the captures (next):**
  - front end layouts are invented (menu, select, title: "layout ours", 2DL not decoded) - the
    `character_select` capture shows 3D panels, the sky backdrop, a "CHOOSE YOUR FIGHTER" banner and
    a countdown; the title shows PRESS START twice;
  - the fight frame is built once at init: fighters never animate (the vertex list must be rebuilt
    per frame from the fight state; `FightRenderer::set_vertices` now exists for that);
  - fighters spawn overlapping (ko_match1 mid-fight positions); Kazuya's pants lack the dragon
    print (texture not in the record's packet window); the sky is flat (dynamic texture);
  - stage numbering on the top line uses the stage id, not the ladder stage.
- **Beach round-start shot (later, same day, verified from a capture):** camera slot 0 C/T and both
  fighters' +0xE10 matrices read from `saves/fights/round2_transition_match1` (its screenshot is
  ROUND 2 / READY?; reader: fighter bases at u32 0x2A9420/24, camera slots 0x1CC96B0 + 0x150·n).
  `--screen fight` now frames like that screenshot: fighters ~1940 units apart facing each other,
  palms + graffiti trunk on the right, fence at the top. The old ko_match1 values were a
  mid-fight KO, which is why the fighters overlapped.
- **Fighter animation (blocked on research):** the frame is now rebuilt per frame when
  `T4R_ANIMATE=1`, but playing the stance entries over time turns both fighters upside down within
  ~40 frames - the stance map (motion_entries.md §4) or the motion decode past the first frames
  (skeleton.md §5.5) is wrong. Default stays the static t = 0.9 pose.
- **Still open from the round-start comparison:** the sea and wet sand (dynamic water layers,
  water.md) leave grey patches on the left; Kazuya's dragon print and some hand/tail textures are
  missing or take the wrong CLUT (textures not in the record's packet window, or the second
  texture bank); no fighter shadows in the engine screen; front-end screens are not the game's.

## 2026-12-09 - J8 (fidelity) planned: docs/PLAN-J8-fidelity.md
- Angelo asked for a plan "something like a J8" after the fangame-look report. Written:
  `docs/PLAN-J8-fidelity.md` - the gap table vs the captures (§1), the "no invented presentation"
  rule and same-state comparison method (§2), jobs J8.0 reference harness, J8.1 fighters move,
  J8.2 fighter look, J8.3 stage look, J8.4 fight presentation, J8.5 front end from the game's data,
  J8.6 effects, J8.7 sound in the app (§3), order and exit criterion (§4).
- Plan §5 has the J8 row; §7 has the open decisions **D15** (numbering: fidelity = J8, Windows/Vita/
  3DS -> J9-J11, J7 release waits for J8.1), **D16** (captures for screens with no reference),
  **D17** (tolerances), **D18** (how to make fighters live). None acted on.
- **Next step:** J8.0 (reference harness) needs no decision and can start; J8.1.1 (the motion flip)
  is research that needs none either.

## 2026-12-09 - J8.0 done: reference harness (D15-D18 decided)
- Angelo (2026-12-09): **yes to D15-D18** - fidelity is J8 (Windows J9, Vita J10, 3DS J11; the J7
  release waits for J8.1), new captures will come (D16), tolerances 3 px / 12/255 / 1e-3 (D17),
  port the fighter init (D18). Recorded in plan §7; CLAUDE.md says J0-J11.
- New: `tools/refframes/refframes.py` (exports each .p2s to `build/ref/<name>/`: screenshot, ee.bin,
  state.txt; `--inventory`), `t4r --from-state <dir>` (stage, files, camera slot 0, pose from the rig,
  HUD from RAM; writes `<shot>.regions` with the fighters' screen boxes), `tools/refframes/framecmp.py`
  (side-by-side + error map + whole/grid/region scores), `tools/refframes/run_all.sh` (the batch).
- **Verified:** all 18 mode-4 captures render and score; the slot-0 look-at equals the stored view
  matrix; poses match the screenshots' silhouettes. Inventory, baseline scores and the observed
  differences: PLAN-J8-fidelity.md §6.
- **Next:** J8.1 (motion over time: the stance flip) and J8.5 can start; quick wins seen in the
  side-by-sides: the HUD's black panel, the capture text queue for announcements, character CLUT
  pairing (Marduk).
- Correction (same day): `saves/old/mid_fight` and `mid_fight2` were not in the first export; added
  (20 fight captures now). The "missing captures" list was too long - the KO spark, YOU WIN and VS
  screens were already captured; only the title screen and stages outside 0-5/12 are uncovered
  (PLAN-J8-fidelity.md §6.1).
- Angelo replaced `saves/main_menu` (the old one had timed out into the attract VS screen: mode 4,
  kind 1). The new state is mode 2 from 5 (verified) and shows the real MODE SELECT screen; facts
  in PLAN-J8-fidelity.md §6.1. Requested captures: title, round starts on stages 6/7/8/11, two
  idle-stance states a second apart and one mid-move state (J8.1 ground truth).

## 2026-12-09 - J8.1 step 1: the "upside-down fighters" were a dangling bank span (fixed)
- New captures from Angelo (exported, verified by state): `stance_a`, `stance_b`, `mid_swing` (Practice,
  stage 6 LABORATORY, Kazuya file 57 vs file 33) and `title_press_start` (game mode 1, prev 2).
- Motion state read from them (scratch `build/j8/motion_state.py`): the move record is fighter+0xC0 and
  its **+0x00** word is the motion's EE address (not +0x10 as skeleton.md §5.8 had for char2); clock
  +0xA4 in frames, step +0xCC = 0x1000. stance_a: P0 Kazuya shared bank (0x39B400, rec 18) entry 415
  at clock 33; P1 own bank entry 9 at 85. stance_b: 18 / 34. mid_swing: P0 shared 544 at 23, P1 shared
  855 at 13. Stance entries agree with motion_entries.md §4.
- New dev tool `t4r_posecmp <refdir> <player> <bank addr> <entry> [t]`: decodes with the engine and
  diffs each driven bone's local rotation against the capture's node locals (rig+0x18C, +0x00).
  stance_a P0: **12 of 18 bones match exactly (0.00000)** with quat_to_rot as is (transposed: up to
  2.0 off) - decoder, channel->bone map, entry and t = clock-1 are right. Differences only on the
  spine chain (bones 0, 1, 3, 4: ch6 spine solve, skeleton.md §5.8) and the legs (14-16, 18-20: the
  game's leg/IK pass) - corrections, not flips.
- **Root cause of the flip:** `MotionBank` borrows its bytes (ByteSpan); `SceneCharacter::load` and
  `FightScreen::init` (and the browser) parsed banks from locals that died right after, so any decode
  after init read freed memory. Characters (and the browser) now own their bank bytes. Stance loops
  now play cleanly (build/j8/anim_strip.png, frames 1-80) and are **on by default** (T4R_STATIC=1
  freezes them).
- **Next (J8.1):** end-to-end pose check (world bone positions, ours vs capture) and the spine/leg
  passes; then the live fighters (D18: port the fighter init).

## 2026-12-09 - J8.1 step 2: the body writer 0x182D28 is ported; what is left of the pose
- **Pose error attributed (verified, harness + new `t4r_posecmp`).** The capture's own node locals
  composed with the engine's hierarchy reproduce its world matrices exactly, so every remaining pose
  difference is a local pass. Per bone group, with the per-pass table now in skeleton.md §5.8:
  - spine solve (in 0x182D28);
  - head aim 0x18B5E8 (nodes 0, 3, 4; already ported as `fight::head_aim`);
  - body collision 0x187808 (legs; already ported as `fight::body_collision`);
  - hands (15-channel banks, 0x184028/0x1842F8);
  - face;
  - extra bones.
- **Ported:** `fight::body_write` (0x182D28) and `fight::euler_matrix` (0x18D9E0). New diff tests
  `fight_body_write` (2000 randomized iterations on stance_a and on mid_swing, bit-exact) and
  `fight_euler_matrix` (20000 samples, bit-exact).
- **Wired into the renderer:** `SceneCharacter` keeps a small pose RAM image and runs the writer on every
  `set_motion`.
- **World error, mean per body bone (0-22), before → after:**

  | Capture | Fighter | Before | After |
  |---|---|---|---|
  | mid_swing | P0 | 27.0 | 10.0 |
  | mid_swing | P1 | 15.6 | 4.7 |
  | stance_a | P0 | 26.3 | 24.9 |
  | stance_a | P1 | 19.4 | 16.2 |

  With the capture's legs substituted, mid_swing goes to 0.6 and 0.0. The stances also need the head
  aim.
- **Next (J8.1):** run the existing ports `head_aim` and `body_collision` in the renderer. Both need a
  fuller fighter image (opponent, stage floor, per-slot state at 0x357B28), which is D18's fighter init.
  After that, the hand banks (find them on the disc and port 0x184028/0x1842F8).

## 2026-12-09 - J8.1: hand banks, first look (research open)
- Per hand side s (0/1), 0x184028(f, s) reads (verified, code):
  - the entry u16 f+0xECC+2s, whose bit 0x4000 picks the bank f+0xEC0 over f+0xEBC (two banks, like
    own/shared, not left/right);
  - the time f32 f+0xEC4+4s and the blend u16 f+0xED0+2s;
  - the cache of the last decode at 0x1D42AC0/AD0/AE0.
  It decodes 15 channels into 0x1D429D0 with the body codec 0x1856B8, slerps toward the previous pose
  by 1/blend (0x252D38) and stores the result at rig+0x1B4 + 0x10·(15s + k).
- 0x1842F8 writes side 0's 15 quaternions into nodes 55–69 and side 1's into nodes 70–84, mirrored:
  - nodes 0, 3, 6, 9, 12: rows 0..2 with q.y and the rows' y/z lanes negated (exact rules in the
    routine; to be specified before porting);
  - the other ten nodes: a second negation pattern.
- In stance_a / mid_swing (verified, RAM):
  - every hand plays entry 0 at t = 0–3 with blend 0;
  - both bank pointers hold the same single-entry (header {1, 1, 15, 15}), 32-frame motion.
- That motion's payload is found on the disc (scratch `build/j8/findhand.py`):
  - Kazuya: in records 20/21 and 280/282;
  - P1 (file 33): in 295/296/318/511.
  - Records 20 and 21 are not plain banks (rec 21 looks like a block container).
  - **Open:** how the loader builds the hand banks, and which moves set f+0xECC.

## 2026-12-09 - D18 started: fighter setup map; rig fill ported
- New spec `docs/specs/fighter_setup.md`. Fighters are built by the resource-slot handler
  `0x202D78(slot)`, one call per loaded slot, switching on the kind (slot+2). Side = s16 slot+6.
  - Kind 0x12 builds the rig from CHRTK4 (`0x200298` → `0x200530` → `0x1FFEC8` (allocate, relocate) +
    `0x1FFD78` (fill)).
  - Kinds 0x13–0x18 attach the other model blocks; kinds 9 and 0x19 set up the fighter object and the
    moveset.
  - The shared records 18/20/21 (body bank, hand motions) are kinds 31–33.
- **Ported:** `fight::rig_fill` (0x1FFD78) and `fight::rig_link_sample` (0x253F50). Diff test
  `fight_rig_fill`: save-state rigs with scrambled outputs and bone tables, bit-exact on stance_a,
  mid_swing and practice_mode.
- **Next (spec §3):**
  1. `0x1FFEC8` / `0x1FFBC8`: which rig field gets each heap block; port the heap `0x213E70` or hook it.
  2. The kinds 0x13–0x18 handlers.
  3. `0x19FA08` / `0x1BA088`.
  4. `FightState` on real fighters, and the renderer runs `head_aim` / `body_collision`.
- (same day) **The whole kind-0x12 rig chain is ported:** `rig_build` / `rig_load` / `record_block` /
  `rig_attach` / `rig_alloc` / `rig_fill`. Diff tests `fight_rig_build`, `fight_rig_attach` and
  `fight_rig_fill`, bit-exact on three captures (fighter_setup.md §2.1). Next: kinds 0x13–0x18, then
  0x19 / 9.
- (same day) **Moveset setup 0x19FA08 ported** (`fight::moveset_setup`, test `fight_moveset_setup`,
  bit-exact on three captures; fighter_setup.md §2.3).
  - Hand banks, partly answered: f+0xEBC is a section of the moveset record (header +0x17C).
    f+0xEC0 is block 1 of the record at `0x1B213C0[id+0x26]`.
  - Next: the kind-9 fighter object setup `0x1BA088`, then `FightState` building real fighters.
- (same day) **Kind-9 init 0x1BA088 / 0x259E00 ported** (`fight::fighter_objects` / `fighter_place`,
  test `fight_fighter_init`, bit-exact on three captures; fighter_setup.md §2.4). This completes the
  per-kind setup routines D18 needs: rig (0x12/0x13), moveset (0x19) and kind 9. Still open: kinds
  0x14–0x16 and the hair/cloth parts (0x243AA0, 0x244090).
  - Next: `FightState` loads the real records and builds its fighters through these ports.
- (same day) **Fighter records and the size of the live wiring.**
  - A fighter's moveset is record M−3 (compressed) and its banks are M−2 (block 1 = the hand bank),
    for model record M (fighter_setup.md §2.5). This answers the hand-bank question: f+0xEC0 = M−2
    block 1.
  - `t4flow.py slots` mis-resolves kind 25 (to be fixed).
  - Live wiring (J8.1.3): `FightState::hook` returns 0 for every frame-spine callee. The static call
    tree from `0x19AA48` reaches about 1750 routines (about 580 KB). A header scan finds about 200
    of them ported. It includes sound, effects and drawing, so the fight logic is a subset, but the
    wiring is a multi-session job.
  - **Next:**
    1. Load each fighter's M−3 / M−2 / M into `FightState` RAM, and build the moveset and rig through
       the ports (§2.1–2.4).
    2. Write a dispatcher from callee address to port for the spine.
    3. A coverage report of the fight-logic subset (excluding sound and drawing), to order the
       remaining ports.

## 2026-12-09 - J8.1.3 tooling: the port dispatcher, the queue, the checklist
Angelo asked for the live wiring to be made iterative, so that a smaller model can work through it.
- **The dispatcher** `src/fight/dispatch.{h,cpp}` with the table `src/fight/dispatch_table.cpp`:
  - The table lists the ported routines by original address (52 now: the former `kLeaves` of
    `diff_frame.cpp`), with register adapters.
  - `dispatch()` runs the port, or the "outside" for routines that are not ported. Hook adapters
    (`hook_call`, `hook_call_f`, `hook_call_from`) plug into the ports' hook structs.
  - `fight_frame_spine` now installs the whole table as its leaves: one list, verified in place.
    Results: PASS, 120–200 frames, on stance_a, mid_swing, mid_fight, ko_match1,
    round1_transition, replay.
  - The AI core's candidate arrays moved into its dispatcher frame (frame 0x350); it still passes.
  - New `fight_dispatch_table` checks the table's form.
  - `FightState` routes the spine's calls through the dispatcher with `T4R_LIVE_DISPATCH=1` (opt-in;
    not run here: the container has no GPU backend). Its RAM image is now the full 32 MiB, with the
    dispatcher's stack at 0x1FFFF00.
- **The queue** `tools/re/port_queue.py`, scoped by coverage:
  - The new `T4R_FRAME_COVERAGE` option of `fight_frame_spine` recorded which routines the original
    enters: 939 over 15 captures × 600 frames.
  - The static fighter-setup tree from 0x202D78 is added to that scope.
  - Status today: 34 dispatched, 175 ported but not in the table (task "table"), 1004 todo
    (553 ready). Presentation routines still have to be marked `stub` as they come up
    (`docs/dev/port_queue_notes.tsv`).
- **The checklist** `docs/dev/PORTING_CHECKLIST.md`: the procedure per task (table entry, new port,
  stub/hard triage, the spec, the test, the commit).
- **Found (failing before this change too):** `fight_frame_spine` fails on long runs.
  - Where: attract_demo from frame 69, mid_fight from 151, mid_fight2 and the round transitions from
    about 220.
  - The first differing word is 0x357B2C, the head-aim per-slot state (head_aim.md §3).
  - The 3000-frame result recorded earlier no longer holds, so a later change regressed it.
  - **Priority for the next strong-model session:** J8 needs the head aim. Start from
    `T4R_HEADAIM_DIFF=1` on attract_demo.

### Port queue log
- 2026-12-09: queue opened, 34 dispatched / 175 ported / 1004 todo (553 ready).
- 2026-12-09: 10 table entries dispatched: pad_active_p2 0x197A48, ai_set_timer_44 0x1C3458, char_clamp
  0x1A0378, sdk::quad_scale 0x1D4DB8, sdk::quad_scale3 0x1D4DD8, setup_clear_104 0x1A4C18, quat_yaw
  0x1844D8 (added to kFloatResults), sdk::rand_lcg 0x2A2538, req_list_has 0x1B4FC8, req_list_positional
  0x1B4F38 (takes the entry in a2). Table now 62 ports; all four spine captures PASS 200 frames, every
  entered entry verified in "leaf ports hit" (0x1C3458 only fires in the reserved head-aim captures).
  Counts: 44 dispatched / 165 ported / 0 stub / 0 hard / 1004 todo (543 ready).
- 2026-12-09: 10 more: req_list_all 0x1A4460, rig_build 0x200298, quat_axis 0x252B88, sdk::modff
  0x297A90 (fraction in f0, integer stored at a0; added to kFloatResults), rig_textures 0x2001F0,
  rig_create 0x2000F8, moveset_record 0x1A0250, reaction_class 0x1A0B68, ai_self_scripted_1b3f80
  0x1B3F80, fighter_place 0x259E00. Marked 0x1D4C60 `hard`: its result is the VU0 register vf28 and
  the dispatcher Ret carries only v0/f0. Table now 83 ports; four spine captures PASS 200 frames.
  Counts: 65 dispatched / 143 ported / 0 stub / 1 hard / 1004 todo (521 ready).
- 2026-12-09: 14 more: ai_queue_pick 0x1CB720, sdk::acosf 0x297CA8, move_hit_condition 0x1A4298,
  quat_matrix 0x252C28, sdk::ieee754_sqrtf 0x299310, transition_phase 0x1A67B0, hit_test 0x1C0FB0,
  pickup_phase 0x1A6990, quat_slerp 0x252D38, speed_smooth 0x182820, body_wall_push 0x1B8798 (needs
  the `wall_hook_call` adapter: the table's `circle_query` takes the original's query-struct pointer,
  the ports' broad-phase hook passes `{scene, cx, cz, rad}` inline), hit_apply_damage 0x1A4858 (never
  hit in the four captures, caller outside spine reach; the diff test covers it), sdk::atanf
  0x2976E0, keyframe_row_decode 0x184508. Marked 0x18D9E0 `hard`: it reads and writes VU0 register
  vf9 (callers 0x18DE68/0x18E1E0 are VU0 macro code). Dispatching 0x184508 exposed a port bug: the
  per-element delta-scale mask was 0xFF00FFBC where the original builds 0x00FFFFBC (lui 0xFF + ori
  0xFFBC); bits 0..15 agree so counts ≤ 47 passed, the spine's count-69 calls diverged from element
  48. Fixed in src/fight/keyframe.cpp and the diff test now covers rows up to 85 and count 69.
  Table now 97 ports; four spine captures PASS 200 frames.
  Counts: 79 dispatched / 128 ported / 0 stub / 2 hard / 1004 todo (506 ready).
- 2026-12-09: 99 more (commits 35–133 of the queue). Dispatched twelve already-ported routines
  (keyframe_sample, hit_confirm, sdk::rem_pio2f, round_fighter_reset, body_write, fighter_objects,
  hurtbox_build, moveset_setup, command_match, round_action, req_effect, move_setup). Then the
  long tail of leaves and accessors: leaf_zero, leaf_one (0x1CA2D0 and 0x2695A8 share it), leaf_noop
  (0x209170, 0x2106F8), leaf_minus_one (0x1D3DD8, 0x1D3DE0), leaf_identity, gate_zero, sext16,
  deref_u32, frame_counter; the flow getter/setter family (flow_mode, flow_set_submode,
  flow_submode, flow_set_play, global_357D58_set/get, flow_get_357d5c/357d68/357d6c,
  flow_rounds_to_win, flow_round_limit, flow_replay_mode, the 0x3580xx and 0x2AExxxx/0x2AFxxxx
  getters and setters, flow_set_look_ahead, flow_state_sync, flow_set_pending_state, flow_state,
  flow_result_flags, flow_get_3577xx/3578xx/356xxx/3579xx/357a10, flow_clear_356888/357384/357afc,
  flow_set_35688c/356c08, flow_get_36c2f1); round accessors (round_frames, round_human_lost,
  round_prompt_shown, round_set_357780, pickup_skip_set); address getters (options_block_ptr,
  ext_block_ptr, block_5cb000_ptr, block_5cd940_ptr, block_645240_ptr, block_1b21640_ptr); and
  circle_list_link 0x2065A0 and move_2f_in_1_to_3 0x206B40. Marked ported (inlined or omitted by
  existing ports): 0x182818, 0x197DC8, 0x19A330, 0x1C2D58, 0x1CB648, 0x1FF4C8. Lessons: the queue
  still wants a table entry for a routine marked `ported` when it is inlined — port those
  standalone instead (0x1BB580 → flow_state_sync); the table must stay address-sorted or the
  binary search misses entries; diff tests touching ≥ 0x358000 need a 0x359000 ram window; the
  interpreter sign-extends `lw`/`addiu` into the 64-bit registers, so tests compare `u32(v0.lo)`.
  Table now 185 ports; four spine captures PASS 200 frames.
  Counts: 169 dispatched / 121 ported / 0 stub / 2 hard / 921 todo (430 ready).
- 2026-12-09: **Angelo:** when the queue is done, squash all queue commits (everything after
  740ef28, the dispatcher + checklist commit) into a single commit — except the GitHub Actions
  removal (D19), which stays its own commit — and update with `git push --force-with-lease`.
- 2026-12-09: **Port queue log (commits 134–206):** 73 more commits, all table entries or dispatch
  of already-ported routines. The camera block (camera.md §2) gained its accessor family:
  flow_set_f_1cc969c/1cc96a0, flow_addr_1cc969c/1cc96a0, flow_set/get_1cc9620,
  flow_clear/get_1cc98fc, flow_clear/get_1cc9900, flow_set_1cc98fc_1, flow_set_1cc9900_5,
  flow_get_f_1cc98e0, flow_copy_1cc98c0/1cc98d0 (16-byte lq/sq copies), flow_f32_by_3c (float table
  indexed by s16 at obj+0x3C). The flow flag family kept going: flow_set_356c0c_1,
  flow_addr_356c18, flow_set_1cc9248/1cc9254, collision_off(_addr), scene_ptr,
  flow_test_3579e0/3579e4, flow_clear_3579f0_pair, flow_set_357278_1, flow_set_357330_pair,
  flow_clear_357338_pair, flow_set_357434_1, flow_clear_357460_pair, flow_addr_357598/3575a4,
  flow_clear_2b61ec_pair, flow_clear_3577fc_quad, flow_request_mode_sub, flow_get/clear_2e0750,
  flow_set_f_2dd7c4, flow_set_1cd58c3_1, flow_player_file, flow_event_word_set_if_zero,
  flow_u32_by_0, flow_set_1e34c70_pair, flow_set_1e34d10_pair. Block pointer getters:
  block_1b349d0/1b348d0/1b348e0/2c7a34/2c7a40/1e375e0_ptr, flow_get_1b33ae0. Text:
  text_builder_reset, text_builder_put_byte, text_font_desc_addr, text_record_str_addr,
  text_queue_rewind, text_queue_terminate. SDK: sdk::errno_location, sdk::rand_lcg_seed.
  Generic helpers: byte_at_plus8, store_v_v_0, store_u16_flag_u8, store_u16_u32_u16,
  record_block_size, range_count_16, cursor_add_words, ai_scan_1400_test, scene_node_mark,
  pad_active_set (and the dispatch of the already-ported getter pad_active 0x197BF0, marked
  `ported`). Lessons: a `real` table entry must also be added to kFloatResults in dispatch.cpp or
  the table check fails "result kind disagrees with returns_float"; a diff test must snapshot RAM
  *before* the original call whenever the port reads memory the original mutates
  (text_builder_put_byte, flow_event_word_set_if_zero, cursor_add_words); test store addresses must
  stay out of .text (the interpreter traps); notes entries use bare hex without `0x`.
  Counts: 242 dispatched / 121 ported / 0 stub / 2 hard / 848 todo (369 ready).

- 2026-12-09: **Port queue log (commits 207–392):** 186 more commits, one routine each, all diff-tested
  and spine-verified on the four captures. The camera block finished (camera.md §2: the rest of the
  `flow_*` accessors, the `camera_*` getters/setters, the 0x1CC9xxx record readers). The flow-flag
  family kept growing (`flow_get/set/clear/addr_357xxx`, `flow_dec_3577f4_if_3577f0_1_or_3`,
  `flow_clear_3579a8_pair_set_flags`). Fighter-frame ports: `fighter_store_slot_damage`,
  `fighter_push_list_104`, `fighter_in_list_104`, `fighter_reset_2d2_rand`,
  `fighter_copy_e00_630_pos_674`, `char_model_record/index`, `queued_in_window`. The VU0/vector
  helpers gained RAM forms in `src/fight/vec4.h` (`vec::add3/add4/sub3/sub4/mul3/mul4/dot3/len3/cross/
  div/lerp4_to/copy4_after_dead_sub/transpose_to/vec_mat_to/vec_mat3_to/copy_add_row3_to`). SDK:
  `sdk::sin_poly` (0x1D4450, the VU0 sine table as a plain-FPU polynomial), `atan2_turn_16`,
  `half_float_decode`, `glyph_index_310430`, `steps_to_one_halve_up`. Hit/damage helpers:
  `hit_apply_damage` neighbours, `obj_bbd_add10_48`, `add_scale64_mod_slot`, `pad_record_word_if_30`.
  Marked `hard` (576 bytes total): 0x1D4C60 and 0x18D9E0 (VU0 registers vf28/vf9 cross the boundary),
  0x291ED0 and 0x291F90 (they store full 128-bit GIF tags; the hook interface passes u32s only).
  Marked `stub`: 0x180470 (a hardware GIF-CSR spin-wait, touches no fight state) and 0x232CE0 (reads a
  GIF register, calls that stub). Lessons recorded along the way: `movz rd,rs,rt` moves when rt == 0
  (the gate is inverted); branch targets are `addr + 4 + off·4`; `bnel`/`beql`/`bltz` nullify their
  delay slot when not taken; callers sign-extend u32 args through `daddu`, so diff tests must pass
  `Arg::integer(s64(s32(v)))`; `sq` stores 8 bytes, not 16; the R5900 3-operand `mult rd,rs,rt` writes
  rd and leaves a1 dead; a diff-test RAM window must cover every table the routine reads.
  Added `tools/re/port_autopilot.py` + `tools/re/autopilot.sh` (D: none): `next` prints the queue task
  with its work packet, `done` runs every §4 check and commits and pushes only when all pass.
  Counts: 423 dispatched / 121 ported / 2 stub / 4 hard / 663 todo (278 ready).

- 2026-12-10: **Port queue log (commits 393–410):** 18 more commits, all run through the autopilot.
  Sound: `sound_cmd_emit_3` (0x222D48/0x222D90, the 0x40/0x50 command emitters of sound.md §6.2, one
  shared port) and `sound_channel_index` (0x223D48, the 36-entry channel table at 0x1CCA6B8). Rig:
  `rig_extra_param_init` (0x243D00, the 0x14-byte extra-bone parameter entry) and
  `obj_60_record_addr` (0x245428, dispatched again at its byte-identical duplicate 0x245470).
  Round flow: `round_clear_19b_pair_set_357780` (0x1DDDE8), `flow_set_3577c8_call_pair` (0x19BE08,
  the round-phase setter — its callees are not ported, so the diff test HLEs them and compares call
  logs), `mode7_state_flag` (0x1AC3F8, the f+0x1A1 gate). SDK: `sdk::cos_poly` (0x1D44E8) and
  `sdk::sin_poly_fold` (0x1D4498, the ±pi/2 fold wrappers around `sin_poly`; the pi/2 and pi
  constants at 0x355150–0x355158 were read from the disc). Misc: `vec::normalize3_to`,
  `obj_list_find_60_set_58`, `obj_store_0_call_218460_gate`, `add_scale64_mod_prev_slot` (0x2677B8,
  the modulo arithmetic now shared with `add_scale64_mod`), `obj_0c_records_3c_absolute` (0x206810,
  relative→absolute pointer fixup of stride-0xC records). Two new checklist traps recorded
  (§2.4 items 7–8): the snapshot-before-call rule, and the `ee.hle` + call-log pattern for
  unported callees. The table check caught a missing `kFloatResults` entry (sin_poly_fold) — the
  safety net works. Counts: 439 dispatched / 121 ported / 2 stub / 4 hard / 647 todo (274 ready).

- 2026-12-10: **Port queue log (commits 411–424):** 14 more commits, all through the autopilot.
  Flow/save: `flow_bump_36ee5c` (0x1EAA48) and `flow_bump_36ee5c_mod19` (0x1EAB28, the save-slot bump
  of saves.md — `div` + `mfhi` is the *remainder*, not the quotient), `rand_seed_from_counters`
  (0x20E090, seeds the SDK LCG from two reads of the frame counter plus the hardware word at
  0x10000000; the interpreter reads MMIO as all-ones, so that word is a port argument), and
  `flow_set_3569e8_gate_356c10` (0x20E9E8). Fighter/pose: `fighter_extra_pos_copy` (0x1BAE60) and
  `pose_slot_timers_clear` (0x1AA9F0, the 2×8 slot table at 0x2AE944). Object lists:
  `obj_0c_records_3c_absolute_once` (0x206860), `obj_list_0c_append` (0x20AFD8) and
  `obj_48_advance_wrap` (0x2674E0, cursor advance with wrap — out of space the `bnel` target is the
  `jr`, so nothing is stored and 0 comes back). Math: `ease_sin_lerp` (0x21CBC8) and `approach_clamp`
  (0x25B2E0, a rate limit built from two `c.lt.s`/`bc1tl` min–max pairs). Predicates:
  `flow_submode_13_or_1cc9620_lt4` (0x216830), `obj_adjacent_pair_14c` (0x218580) and
  `obj_flag_xor_eq_21d3d8` (0x21D3D8). The delay-slot rule cost the last of those: a *plain* branch
  runs its delay slot whether taken or not (only `l` variants nullify), which is what fixes the
  four-way value that routine returns; and a diff test must fill the register the routine actually
  reads — 0x21D3D8 takes its object in a1, so passing it in a0 traps on an unaligned `lh`.
  Counts: 453 dispatched / 121 ported / 2 stub / 4 hard / 633 todo (262 ready).

- 2026-12-10: **Port queue log (commits 425–437):** 13 more commits, all through the autopilot.
  Flow: `flow_3577f0_gate_call_250cd8` (0x1AA008), `flow_wall_gate_2ae618_2af140` (0x1AD788, the
  transition-override words of juggle_walls.md), `flow_find_30c950` (0x1D3DE8), `progress_ratio`
  (0x206AD8) and `flow_set_1e34cc0_pair_clear_52` (0x274DA8). Fighter/object:
  `fighter_record_31fc40` (0x23F530), `fighter_clear_edc_ee0_ee2` (0x1B1188),
  `obj_add_f32_14_pair` (0x249E28), `obj_list_130_fixup` (0x1FF368, offset→address fixup of a
  stride-0x130 list) and `sound_channel_index_10` (0x223CF0, `sound_channel_index` with id 10).
  VU0: `sdk::rot_y_transpose_write` (0x1D6918) is the first dispatched routine whose original runs
  VU0 macro code in the interpreter (`ee_vu0.cpp`) and matches bit for bit — the `src/sdk/vu0.*`
  exception in checklist §2.4 covers it. One `stub` (0x280620, five kernel syscall thunks) and one
  `hard` (0x21CB00: both vector callees get a0 = a1 = a2 = sp, so its value comes from the caller's
  stale stack and stale f0, not the fight state). The COP1 branch encoding is now recorded in the
  checklist (§2.4 item 9): in `cop1code` the low bit is "branch on true" and bit 1 is "likely", so
  `bc1fl` (0x45020000) jumps when the flag is *clear* — that inversion cost a round trip on
  `progress_ratio`. Counts: 464 dispatched / 121 ported / 3 stub / 5 hard / 620 todo (254 ready).
- 2026-12-10: **Port queue log (commits 438–447):** 10 more commits, all through the autopilot.
  Flow: `flow_set_1e375e0_pair` (0x27D830 and its twin 0x27DF50 — identical but for the
  `0x1CC9420` table word, so one port takes the word as a parameter), `flow_call_1ac228_pair`
  (0x1AC738, the round-end pair of `0x1AC228` calls gated on `u32@0x2A8BF8 == 7`) and
  `flow_dist_xz` (0x21CB58, the camera director's XZ distance — the first `real` entry whose
  value comes from the vec macros and the hardware `sqrt.s`, whose encoding `460C0004` rabbitizer
  prints as `c1 0xC0004`; its NaN path calls the SDK `sqrtf` error wrapper 0x298110, quiet while
  `u32@0x353D2C == −1`). Text: `text_char_advance` (0x22C228) with its callee `text_icon_width`
  (0x1DC5A0) — the icon size tables end at `0x30CF00`, not the `0x30BDF0` the spec table's
  arithmetic suggested, which cost one round trip. Object/display-list: `obj_flag_pack_11`
  (0x1EE6B0), `fighter_set_ef4_clear_ef8_f00_f04` (0x225658), `obj_align16_bump_count` (0x291CC0),
  `obj_init_floats_40` (0x1D5EE0, the first `real` port reading the SDK global float registers
  `f12..f19` and a stack float at `c.sp`; R5900 `msub.s` is accumulator-based — `fd = ACC − fs·ft`
  — and the `mula.s` ACC residue is not modelled, matching the ABI's caller-saved accumulator) and
  `obj_lerp_quad_w0` (0x206A78, a VU0 `vmulx`/`vadd` lerp whose `sqc2` masks `& ~15` but whose
  trailing `sw` of the cleared w does not). The dispatcher gained 64-bit returns (`Result::wide`,
  for 0x1EE6B0). `flow_call_1ac228_pair`'s diff test is the first to drive an unported callee
  through `nested_outside` from a standalone test: the nested frames save inherited callee-saved
  registers that `call_nested` cannot reproduce, so the test compares RAM below the interpreter
  stack. Counts: 474 dispatched / 121 ported / 3 stub / 5 hard / 610 todo (251 ready).
- 2026-12-10: **Port queue log (commits 448–461):** 14 more commits, all through the autopilot.
  Sound: `sound_cmd_emit_s16_2` (0x222E50, the five-byte `0x70 | n` command with two s16 operands
  into the per-frame stream) and `sound_70_gate_356efc` (0x222F80, that command behind the
  `u32@0x356EFC` gate, which the `bltzl` delay slot clears when `(s32)a < 0`). Half floats:
  `half_float_encode` (0x269E18) is the inverse of `half_float_decode` — truncating f32→1-5-10,
  flush to ±0 below exponent 0x70, the ±0x1F.3FF pattern at or above it (NaNs land there too) —
  and `half_float_decode4` (0x269F20) decodes four halves through the original's `jal`. Fighter:
  `fighter_extra_set_6d0` (0x199D28, the `+0x6D0` setter for the `u32@0x3560E0` extra fighters,
  stride 0xF20; input.md updated), `fighter_set_ec4_ed2_if_not_state3` (0x1A7180, the `+0xEC4`
  family with 2.0/1.0 when `flow_state() != 3`), `fighter_copy_140_to_144_if_demo` (0x1B3DE0) and
  `fighter_set_e6c_e70_e74` (0x253840, the first writer of the `+0xE6C/+0xE70/+0xE74` group;
  `slti $v1, 0x10` is 16, not 10, and that cost one round trip). The `0x1B3D7A8` high-RAM block
  got `flow_set_1b3d7a8_pages` (0x214340, five 8 KiB page numbers) and its init siblings:
  0x214428 and 0x2144C8 differ only in two constants, so they share `flow_init_1b3d7a8_3`, and
  `flow_init_1b3d7a8_e4` (0x214508) adds the `+0x3C` word. `flow_sin_lerp` (0x21CC70) is
  `y + (z − y) · 0.5 · (1 − sinf(x · k1 + k2))` from the two f32 globals at 0x35573C/0x355740 —
  the first dispatched port whose original calls the SDK `sinf`, which the interpreter runs from
  the ROM; the `0.5` multiply is the `jal` delay slot, so it uses the `0.5` loaded *before* the
  call, not the result. Object: `obj_list_set_5d_1d` (0x20AAC0). Harness note: `ee.r32` traps on
  an unaligned address and reports the *last interpreted* pc, which briefly hid a test that read
  `f + 0x26E` as a word. Counts: 488 dispatched / 121 ported / 3 stub / 5 hard / 596 todo
  (248 ready).
- 2026-12-10: **Port queue log (commits 462–476):** 15 more commits, all through the autopilot.
  Two originals turned out to be twins of ports already in the table: `0x2562B8` is byte-identical to
  `0x253840`, so it dispatches through `fighter_set_e6c_e70_e74`, and `0x198A00` is exactly
  `round_move_done(a) || round_move_done(b)` — new `round_move_done_any`. `fighter_reset_hit_slots`
  (0x1A59E0) came out of `round_actions.cpp`'s inline copy of the same code, so the round reset now
  calls it too. `flow_frames_to_time` (0x1E9C30) splits a frame count into the HUD's minutes, seconds
  and 30 Hz frames (hud.md), and `player_set_moveset` (0x20B160) gives a player's fighter its moveset
  pointer and the eight hand banks from the moveset header (fighter_setup.md). The `0x1B3D6C0`/
  `0x1B3D7A8` block grew `flow_copy_1b3d6c0_0_8` (0x213E08, a `flow_mode() − 4` switch whose jump
  table at 0x313150 routes only modes 4, 6, 7, 9, 11 and 13 to the copy) and `flow_init_1b3d7a8_c4`
  (0x214460). Sound: `sound_channel_find_free` (0x223C88, first free record of the 36-entry channel
  table) and `sound_cmd_kind` (0x2249E0, id → kind over four records, **4** when none matches).
  Numbers: `flow_rand_u16_pick` (0x2240B8) picks `table[(count · (rand_lcg() & 0xFF)) >> 8]`,
  `flow_dist_3d` (0x21CA58) is `sqrt(x² + y² + z²)` between two quads with the same SDK NaN path as
  `flow_dist_xz`, `obj_sign_pair_14c` (0x218518) is the sign cousin of `obj_adjacent_pair_14c`,
  `obj_list_copy_50` (0x20E100) copies a count-prefixed list of 0x50-byte records (the wall segments),
  `half_float_encode4` (0x269EB8) writes four halves through `half_float_encode`, and
  `flow_set_1e34c20_pair_clear_52` (0x273930) is the `0x1E34C20` sibling of the `0x1E34CC0` setter.
  Two new checklist traps, both found by a failing diff: a branch target is `pc + 4 + imm · 4`, so an
  exit branch that lands *past* a load returns the register's earlier value (0x2249E0's default 4);
  and a **branch-likely** that is not taken skips its delay slot, which is why 0x269EB8 always returns
  0. Counts: 503 dispatched / 121 ported / 3 stub / 5 hard / 581 todo (238 ready).
- 2026-12-10: **Marked `hard`: 0x21D938** (the third camera director of the `0x21D770` + distance
  family). Its callee `0x21CB00` is already `hard`, and for the same reason: the two vector macros it
  calls work on integer quads and never write `f0`, so the `f0` that `0x21D938` stores at `table+0x40`
  is whatever the caller had live — not a function of the arguments, and `Frame` gives a port no `f0`.
  Its two siblings are ported (`flow_set_38_dist_3d`, `flow_set_3c_dist_xz`). Also in this stretch:
  `bank_entry_u16` (0x185650, the bank directory lookup the animation code reads as a frame count),
  `obj_addr_sum_if_11_gt_i` (0x1EE460), `vec::rigid_inverse_to` (0x1D58F0) and its composition
  `vec::vec_mat_rigid_inverse_to` (0x2518B0), and two new checklist traps (branch-likely nullification
  and `Arg::integer` zero-extending a `u32` argument).
- 2026-12-10: **Port queue log (commits 477–486):** 10 more commits, all through the autopilot.
  The `0x1B3D6C0`/`0x1B3D7A8` block grew `flow_init_2dae30_pair` (0x257158). Body: `body_layer5_clamp`
  (0x1B8C18) came out of `body_layer_clamp`'s inlined copy and is now shared — the inline path calls it
  with a captureless stand-in for `0x1AC4F0`, the standalone port hooks that callee (juggle_walls.md
  §5.1). Object walks: `obj_addr_walk_if_6_gt_i` (0x1EE2D0) walks the `u8@+6 > i` object chain, and its
  taken-branch delay slot swaps the two alignment paths (`u8@+5 ≠ 0` gives `(o+0x8F) & ~0x7F`, else
  `(o+0x1F) & ~0xF`). Lists: `circle_list_add` (0x206618) returns **0** when the `0x2C5600` list is full
  (the `slti` overwrote v0) and `scene_add_if_5c_bit` (0x194FD8) adds a scene to that list when bit 0 of
  `+0x5C` is set (juggle_walls.md §5.5). Moveset: `flow_set_moveset_25_slot_1f` (0x20B1C8) gives fighter
  1 the buffer-0x25 moveset and slot 0x1F its `+0x40` halfword when `0x1B33A90` is set. Text:
  `text_dec_bcd` (0x22AFD0) is the printer's `%d` — decimal digits packed into nibbles via the divisor
  table at `0x31F030`, `0x99999999` for v ≥ 10⁸ (text.md §3). Flow: `flow_set_1d40e80_if_lt` (0x2510A8)
  is the setter of the `flow_get_1d40e80` trio, comparing against the **uncached** (`| 0x20000000`)
  forms of `0x1CF6E80`/`0x1D00E80`/`0x1D40E80` — the interpreter maps the mirror store back to physical
  RAM, so the port writes the physical address. Fighter: `fighter_clear_root_push` (0x255E08) resets the
  root-motion push block (juggle_walls.md §1.4) and `flow_set_1d84080_pair` (0x2694B0) records both
  fighters' `+0x2DE`/`+0xEDC`/`+0xEE0`/`+0xEE2` into the round-end pair at `0x1D84080`
  (round_flow.md §5.7). One new trap: a diff-test setup that writes a u32 at a halfword field (0x2DE)
  trips the interpreter's unaligned-store trap — stage fields at their real width.
  Counts: 519 dispatched / 121 ported / 3 stub / 6 hard / 564 todo (232 ready).
- 2026-12-10: **Port queue log (commits 487–496):** 10 more commits, all through the autopilot.
  Flow: `flow_gate_one` (0x1BB4A8) re-reads the pure
  `flow_state` up to 5× comparing 5/6/0x12/0xE and returns 1 on every path (precedent `leaf_one`).
  VU0: `sdk::rot_x_compose` (0x1D5BF0) and `sdk::rot_z_compose` (0x1D5CD0) are the (y,z) and (x,y)
  siblings of `rot_y_compose` — same shape, angle via `c.farg(0)` (yaw_chain.md). The record-list
  block opened: `flow_node_alloc_1cd7b60` (0x233620) pops the `0x1CD7C24` free list and appends to
  the `0x1CD7B60` tail list (node +0 prev, +4 next, +8 payload, count `0x35726C`);
  `flow_request_357a68` (0x233690) gates it on a mask bit at `0x357A68`; `flow_request_2409f0`
  (0x2433C0) is the frame-spine closing step (`(0x2409F0, 1)`); `flow_clear_flagged_records_1cdafa0`
  (0x23A708) zeroes `+0x38` of every record in each flagged group of the 39 headers at `0x1CDAFA0`.
  Rig: `rig_extra_param_find_or_add` (0x243D48) is the find-or-add over the `0x243D00` entries
  (s16 tag, signed compare). Damage: `damage_health_adjust` (0x1A46C0) is the per-frame health term
  of frame_data.md §Health — `g(f)` for state 2, `−g(f)` for state 3 with
  `g(x) = s16@x+0x28A` falling back to `s16@x+0x152` when zero, plus `g(opp)` when `s16@f+0x14C < 0`
  and the opponent's `+0x26C` is 1. One stub: `0x18D968` (VU0 macro, result in vf4/vf2 — already
  modeled in C++ as `vu_sincos`). Trap re-learned the hard way (trap 10): a branch-likely delay slot
  runs **only when the branch is taken** — the `0x233620` pop's `bnel` store sets `next->prev`, not
  a null write. Counts: 529 dispatched / 121 ported / 4 stub / 6 hard / 553 todo (226 ready).
- 2026-12-10: **Port queue log (commits 497–506):** 10 more commits, all through the autopilot.
  Fighter: `fighter_set_670_act` (0x1B2208) writes `f+0x670` from a table at `0x30A6C0` indexed by
  `s16 f+0x14C`, returning the dirty 0 the caller ignores; `fighter_root_mat_from_records` (0x26A198)
  fills the fighter root matrix at `f+0xDD0` from the round message's 0x14-byte record (frame_spine.md
  §4). Flow: `flow_result_flag_bit` (0x1BE4B0) is the bit `conditions.cpp` case 0xC8 evaluates.
  Object/misc: `obj_collect_type3_68` (0x20C958) collects the kind-3 payloads of the block list at
  `u32@(x+0x68)+0xC` up to a signed cap; `obj_flag_xor_eq_21d428` (0x21D428) tests two objects with
  `obj_flag_xor_eq_21d3d8`; `obj_set_50_8000_tail` (0x234130) sets bit 0x8000 of `+0x50` on records
  1..count−1 of a header (leftover v0 modelled). Matrix: `mat_from_halfquat_rec` (0x26A120) builds a
  0x40 matrix from a 20-byte record — identity, then the half-float quaternion via the new
  `quat_matrix_words` (the original's stack buffer becomes a local array), then the translation row.
  Queue: `obj_push_record16` (0x291D30) and `obj_push_record16_7000` (0x291E40) are the push side of
  `obj_align16_bump_count`'s 16-byte cursor — record `{a3|flag, 0, a1, a2}`, flag bit field 1 vs 7.
  New trap (checklist §2.4 #12): the R5900 `mult` also writes `rd` = LO — a `mult $v0, $v0, $v1`
  with no `mflo` is not dead code (0x26A198 indexes its 0x14-stride array that way; caught by the
  diff test after a wrong stride-1 guess). Counts: 539 dispatched / 121 ported / 4 stub / 6 hard /
  543 todo (219 ready).
- 2026-12-10: **Port queue log (commits 507–516):** 9 ports, all through the autopilot, plus this
  log entry. Math: `rot_z` (0x18DCC0) writes rows 0–2 of the z rotation from the VU0 sine polynomial
  at π/2 ∓ a, with π/2 read from `u32@0x355BBC` like the original's `lwc1` — it exposes the model
  `skeleton.cpp` already used for toes/head (public `rot_z` wrapper over the file-local rows
  builder). Stage: `stage_min_height_56` (0x218670) is the lower of the layer-5 and layer-6 minimum
  heights (layer 6 wins only when strictly less, `c.lt.s` NaN keeps layer 5); when `u32@0x356C08 = 1`
  it returns `f32@0x356C44` (+max float) without querying — a new float-result entry, and the table
  test caught the missing `kFloatResults` line. Flow: `ai_state_pair_hit` (0x1AD8F0) is a predicate
  on the two fighters' context state ids (0xCF5F/0xCF60 via the original's `+0x30A1` wrap trick plus
  six more ids, else a1's id 0x1C34/0x1C37, read only on that path); `flow_demo_health_reset`
  (0x1B4090) is the demo branch of the next round's health step — gates are demo active, `u32 f+0x4C`
  **zero** (the `bnez`, misread once) and `u8 f+0x19D = 1`, then `s16 f+0x40 = 0xE` writes the 16.16
  50.0 to `f+0x6BC/0x6C4/0x6C0` (the 0xE60000 branch is dead); `flow_advance_3579f0_pair` (0x2165A8)
  is the frame step of the cursor pair `flow_clear_3579f0_pair` clears — `(s8@cursor) << 6` into
  `0x1CC9694 + 4i`, cursor advanced when the round state record's `+0x20` is set, cleared on the
  −128 terminator; `flow_restore_1d84080_pair` (0x269520) is the exact inverse of
  `flow_set_1d84080_pair` (round_flow.md state 9). Object: `obj_lists130_fixup_all` (0x1FF3C0) runs
  `obj_list_130_fixup` over each of the packed lists at `hdr+0x38/0x3C`; `obj_push_record20`
  (0x269998) appends to a two-entry stride-20 list (count at `ctl+8`, two f32 args via `c.farg`);
  `vec::mat_mul_to` (0x1D57C0) is the VU0 4x4 row-major product dst = [m2] × [m1], all rows read
  before any write, reusing `vec4.h`'s host `mat_mul`. Two test-harness traps: the DIFF_TEST name
  filter is a substring match (`rot_z` also ran `sdk_rot_z_compose` — the new test is `fight_rot_z`),
  and a halfword field like `+0xEE2` is not 4-aligned — a `w32` prefill there traps unaligned.
  Counts: 548 dispatched / 121 ported / 4 stub / 6 hard / 534 todo (218 ready).
- 2026-12-10: **Port queue log (commits 517–524):** 8 more commits, all through the autopilot.
  Math/rig: `vec::mat_mul_row3_to` (0x18DD88) is `dst = [a] × [m]` with row 3 taken from `a`
  (read before the product, so aliasing is safe); `rig_compose_world_22` (0x182A28) is the bone 0–21
  world composition of character_render.md 2.2 — `bone+0x40 = [bone+0x0] × [u32@(bone+0x80)+0x40]`,
  W(i) = L(i) × W(parent) — and `rig_compose_extras_tail` (0x258D50) runs the same composition over
  the `u32@(sk+0x184)` stride-0x90 records at `u32@(sk+0x19C)`; the shared loop lives in a
  file-local `compose_world_records`. `flow_mat_mul_inv_copy` (0x20E6B8) computes
  `out = [p+0x10] × inv([t])` (the rigid inverse built in the original's stack frame) and then
  copies `[p+0x10] = [t]`. AI: `ai_speed_state` (0x254EB0) classifies `f32 f+0x100` for the AI
  decider — trap 10 re-learned the hard way: the `x² + z²` add sits in a `bc1t` **delay slot**, so
  it runs on every path, not only the taken one. Flow: `flow_set_1e346b0_pair_clear_52` (0x272908)
  and `flow_set_1e34db0_pair_clear_52` (0x277620) are the slot-gated (`slot_1c_eq3` 0x6B/0x69)
  siblings of the pair_clear_52 family — their diff windows must reach both the 0x1E34xxx globals
  and the slot table at 0x2C1148. Round reset: `fighter_reset_e00_copies` (0x199D88) is
  round_flow.md step 6 — the `lq`/`sq` truncate the low 4 address bits, so the port does too and
  the test uses a 4-aligned `f` to prove it.
  Counts: 556 dispatched / 121 ported / 4 stub / 6 hard / 526 todo (210 ready).
- 2026-12-10: **Port queue log (commits 525–532):** 8 more commits, all through the autopilot.
  Flow: `flow_get_357d60` (0x197AD8) is the tie-break winner getter; `flow_meter_tiebreak_draw`
  (0x1EAFE8) draws the post-tie-break meter — with snapshot `s = u32@0x357864` it returns 0 for
  s = 0, calls the unported drawer 0x1F2100(0x4E, 0x19C, s) when there is no winner (that branch
  skips the product), and with a winner uses width 4/3/2 for **signed** s ≥ 100 / ≥ 10 / else
  (`slti` is signed — a meter ≥ 2³¹ lands in the 2 class; re-learned via the diff test) through
  a `HudDrawHooks` hook. `flow_rand_u16_row` (0x224038) is the fixed-table sibling of
  `flow_rand_u16_pick`: `u16@(0x31B6D0 + row·12 + pick·2)` with
  row = a1 (signed < 7) else the 0x1CCA8D0 count and pick = `(rand_lcg() & 0xFF) >> 6`;
  `flow_eq_0_1_3` (0x225108) is 1 iff a0 ∈ {0,1,3} (the a0 = 0 path reads `flow_mode()` once or
  twice, pure); `flow_fill_1d83e90` (0x266908) maps the 97 u16 keys at 0x32CA80 through
  `obj_find_by_54` into u32@(0x1D83E90 + 4i) — the diff window must reach 0x1D83E90 + 0x184.
  Frame spine: `flow_reset_hit_slots_all` (0x1A6B90) and `flow_clear_hit_bytes_all` (0x1A6C18)
  are the same walk — the tracked pair u32@0x2A9420/24 then the `fighter_count()` fighters at
  `fighter_at(0) + k·0xF20` — calling `fighter_reset_hit_slots` / `fighter_clear_hit_bytes`;
  their test trap: the count global 0x3560E0 lies inside the randomised fighter region, so it
  must be written **after** the randomiser. Generic: `find_first_failing_record` (0x206790)
  scans count records calling a t0 predicate fn(record, ctx) and returns the first record whose
  call returns 0 — the first port whose callee is a function pointer, hooked via
  `RecordPredHooks`; the test hles a bit-test predicate at 0x350000 and compares call logs.
  Counts: 563 dispatched / 121 ported / 4 stub / 6 hard / 519 todo (204 ready).
- 2026-12-10: **Port queue log (commits 533–544):** 12 more commits, all through the autopilot.
  Frame spine: four more instances of the tracked-pair-plus-roster walk (the pair
  u32@0x2A9420/24, then the `fighter_count()` fighters at `fighter_at(0) + k·0xF20`):
  `flow_pos_delta_all` (0x1B0D68), `flow_diff_33c_348_all` (0x1B0DF0), `flow_copy_e00_538_all`
  (0x1BFB28), and the box builders `flow_hitbox_build_all` (0x1B4B40) / `flow_hurtbox_build_all`
  (0x1B4BC8) — the latter two need the big test span reaching the 0x1CE6600 offset table (as in
  the builders' own tests) and mode-0 fighters with in-struct box lists so the callee really
  writes. Port family: `flow_enable_port` (0x1DE450) enables a pending port — returns 0 when
  u32@(0x357870+4i) is 0 or the 120 resource slots (0x2C1148, menus.md §4) are not all ready
  (`slots_all_48_zero_1c_in_3_4` 0x201BA0: every slot has u32@+0x48 == 0 and state u32@+0x1C ∈
  {3,4} via `slot_48_zero_1c_in_3_4` 0x201B68) and force == 0; else clears u16@0x3578B4
  (`flow_clear_3578b4` 0x1E8870), `pad_active_set(i,1)`, clears the pending word
  (`flow_clear_357870_slot` 0x1DE1D0, which returns the base 0x357870 — the addu wrote a0) and
  returns 1; its trap: the bnez at 0x1DE48C joins at the jal 0x1E8870 (pc+4+3·4 = 0x1DE49C), so
  0x3578B4 is cleared on **every** enable, not only when forced. Circle lists (juggle_walls.md
  §4–5): `circle_list_add_word` (0x206688) is `circle_list_add`'s {value, word} sibling — same
  checks/bookkeeping plus word stored at entry+4 after the link; `scene_add_if_5c_bit_word`
  (0x1950F8) is the type-6 visitor calling it with the context word u32@(ctx+0x48). Test trap:
  a local named `ctx` in a DIFF_TEST shadows the harness context.
  Counts: 571 dispatched / 121 ported / 4 stub / 6 hard / 511 todo (197 ready).
- 2026-12-10: **Port queue log (commits 545–553):** 9 more commits, all through the autopilot.
  Object setup: `obj_resolve_self_rel_34_64` (0x20C6A8) resolves the seven self-relative
  pointers at +0x34..+0x64 in place and returns the resolved +0x64;
  `obj_set_byte_in_rig_slots` (0x20E3E8) stores a byte into each rig slot whose rig
  (u32@(entry+0xF0C)) has u16@+0x18 > 0 — the store base comes from a **second** array
  (arr+0x00, not arr+0x40); `obj_load_rig_list` (0x20E168, called as 0x20E168(0x2C7E08))
  copies block 0x1B348E0's rig list (count to dst+0x80, dst+0x84 = 0 always — blez delay
  slot) then calls the byte setter with u32@0x3569DC. Round flow: `round_replay_health`
  (0x19B2A0) copies the replay health pair from u32@0x3577C0 + 4·u16@(f+0x3E) into
  f+0x6BC/f+0x6C0; `round_next_health` (0x1988C8) is its caller. The blend pair:
  `blend_check` (0x1B23B0) is frame_data.md's blend gate — the tbl15c flag **inverts** the
  answer (flag set → nonzero when absent); the pose_eval (0x1B2438) blend walk was then
  rewritten as a faithful translation of 0x1B25F4..0x1B290C (the old abstract model was
  wrong): likely-branch nullification at 0x1B2674/0x1B27C8 (s3++ only on pass), the
  scan-hit vs terminator split, the mutually exclusive s3 undo in the two ring retries,
  and the `b` at 0x1B28A8 jumping past the 0x1B28B0 compare — pose_eval passes 1000
  samples. AI queue: `ai_queue_hit_8022_1c2c78` (0x1C2C78) scans lw(lw core+0xC0)+0x24
  for cmds 0x8022..0x8025 with the frame threshold on the marker halfword — trap: the
  lhu at 0x1C2C90/0x1C2CBC are **taken** delay slots, so the cmd gate tests the second
  halfword. Flow: `flow_set_357978_36_207550` (0x207550) sets the 0x357978 countdown to
  0x36 and writes the {cvt.s.w(lbu a1+0..2), dead 4th word} block at 0x1B217D0/+0x50 (the
  loop counter × 0x50, not lbu a1+1); `flow_init_1b3d7a8_14` (0x2143A0) is the fourth
  0x1B3D7A8 block sibling. Test traps: snapshot RAM **before** `ee.call` whenever the
  original writes memory; a diff test that compares a full window must size it to the
  widest write (0x1B217D0 + 0xFF·… style bounds) and zero the interpreter stack word the
  original reads as dead garbage (Ee::kStackTop − 4).
  Counts: 579 dispatched / 121 ported / 4 stub / 6 hard / 503 todo (190 ready).
- 2026-12-10: **Port queue log (commits 554–562):** 9 more commits, all through the autopilot:
  `flow_project_2215c0` (0x2215C0, camera slot 0 projection; checklist trap 13 — a trailing
  float op may be the f0 return value), `text_byte_len` (0x22B330, string measure; a NUL in a
  trail position does not end the walk), `flow_match_233da8` (0x233DA8, record matcher against
  the three query fields + the 0x8000 flag), `vec_basis_251da0` (0x251DA0, Gram-Schmidt basis
  from four dispatched vec callees), `half_float_record_fill` (0x26A9C0, three half floats
  each stored twice through the jal delay slots), `record_block_locate` (0x202CE8 — trap: the
  table word 0x39B248+4k is a block index T, −1 means "no block" and skips the store; the
  slot's +0x34 word is the block-directory pointer S; out = lw(data+8T+8), return
  lw(S+8T+4)+S), `view_record_build` (0x209178, view record from the 0x1B21770 pointer table,
  transpose in place), `text_copy_lead_run` (0x234A90 — trap: the entry branches straight to
  the byte_class check, so the first byte's class is tested before anything is copied; class 1
  consumes its byte), and `sdk::float_decompose` (0x29E780 — trap: `lui $v0, 0x10` is
  0x00100000, so the quiet-NaN test is mantissa bit 20, not bit 28; ai.md row added).
  `record_block_locate` and `view_record_build` needed windows to 0x39C000/0x1B22000 for their
  fixed tables. **0x195130 marked `hard`**: it jalrs through lw(0x2C5058+4·lw(obj+0x40)) into
  an unported handler cluster (0x194FA0/0x194FD8/0x195010/0x1950F8 add to the circle list;
  0x195048 recurses through a member ring; 0x1950C0 jalrs through a second table 0x2C5040 into
  0x1966A8/0x195DD8/0x1962A0/0x1958E0), and the frame it builds is only read by those
  handlers, so no entry is verifiable before the cluster is ported; body.cpp visit() already
  models the semantics for the engine.
  Counts: 588 dispatched / 130 ported / 4 stub / 7 hard / 493 todo.
- 2026-12-10: **Port queue log (commits 563–571):** 9 more commits, all through the autopilot:
  `obj_xform_record_build` (0x20E950 — trap: `vmaddw.xyz vf16, vf7, vf0w` adds `vf7·vf0.w`
  and **vf0.w is 1.0** in VU0, so the fourth matrix row is added in full — the affine
  image p.x·out[0]+p.y·out[1]+p.z·out[2]+out[3] stored at (out+0x50)&~15, checklist trap
  14), `text_copy_sjis` (0x22B1C0, the Shift-JIS string copy: a lead byte's trail rides
  along untested — even a NUL — so only a NUL outside a trail position ends the copy;
  text.md §1 row), `text_record_str_copy` (0x22C3A8, copy to the record string cursor
  u32@0x357A54 and advance it to the terminator), `record_key_resolve_list` (0x244F00 —
  entry key words (hi16 sign-extended vs rec+0x124, lo16 vs rec+0x128) replaced with the
  first matching 0x130-stride record or 0, failure flag returned) and its caller
  `rig_block9_bind_records` (0x243BE8, the kind-0x15 step over the block-9 records at
  u32@(rig+0x1D0); fighter_setup.md §2.2 note), `bone_halfquat_matrices` (0x269F80, 22
  bone rotation matrices from the half-float quaternions at table+0xB0·(s16 f+0x3C)+8,
  caller passes the static table 0x2DFEE8), `vec_basis_2519a0` (0x2519A0, Gram-Schmidt
  basis of the two vectors in a record + a 16-byte lq/sq payload copy; the caller's
  `sq $v0` of the lq result is dead so the entry is none) and `self_rel_lists_relocate`
  (0x25BEA8, relocate a self-relative pointer plus the two +0-linked lists reachable
  through it; returns delta, unused).
  Counts: 597 dispatched / 121 ported / 4 stub / 7 hard / 484 todo (181 ready).
- 2026-12-10: **Port queue log (commits 572–581):** 10 more commits, all through the autopilot:
  `self_rel_relocate_pair` (0x25BFD0, the two self_rel_relocate_walks on hdr+0xC and hdr+0x10)
  and `self_rel_pair_finalize` (0x25DAD8 — the record-pair finalizer whose `< 3` path returns
  **the slti result 1**, the integer cousin of checklist trap 13; the 1.0f path runs the pair
  walk with delta = base = hdr, making the stored self-relative pointers absolute),
  `obj_push_record16_3000` (0x291DA8, the six-argument record push {t1|a2|0x30000000,
  a1 & 0x9FFFFFFF, a3, t0}), `flow_counter_gate` (0x1AC2F8, the counter gate of the slot
  classification — frame_data.md row extended), `obj_list_60_collect_8` (0x20ACD0, collect the
  resolved stride-0x60 items as {item, u16 0} records at a cursor), `obj_list_items_collect_type3`
  (0x20AD70 — trap: on a **branch-likely the delay slot belongs to the taken path**, so its
  counter drops once per item on every path, checklist trap 15), `stage_max_height_floor_1_4`
  (0x2185D0, the max of the floor height and the layer-1/4 maxima, 0.0 when collision-off = 1;
  real + kFloatResults), `record_kind_slot_set` (0x220560, index into the kind-th slot of one or
  both of the tables at 0x1CC9A28/0x1CC9A38 keyed by u32@(0x31A1E8+16·index+8)),
  `flow_walk_link_236848` (0x236848, the widely-called two-chain walk that stamps list+0x10
  into each node and advances by (lw+4)<<4+0x30; the walks carry across iterations) and
  `flow_view_build_357330` (0x23E918, build the stride-0xC0 record view at 0x1CDE5A0 over the
  0x357330/0x357334 pair and clear each record's +0xA6 byte).
  Counts: 608 dispatched / 121 ported / 4 stub / 7 hard / 473 todo (176 ready).
- 2026-12-10: **Port queue log (commits 582–591):** 10 more commits, all through the
  autopilot: `rec40_init_from_355a30` (0x245100, stride-0x40 record init from the global
  float block at 0x355A30) and `rec40_array_claim` (0x2451A0 — find-or-init in a
  {count, records} array; the bgtz delay slot advances the cursor even on the last failing
  check, so a miss initializes the free slot just past the records),
  `vec_basis_251d00` (0x251D00 — the Gram-Schmidt cousin of vec_basis_251da0: out[0] =
  normalize3(*fwd − *(out+0x30)) and the projection removed is **out·dot(ref,out)**, not
  ref·d — the quad_scale source sits before the delay slot),
  `sdk::double_decompose` (0x29D350, the IEEE-754 double cousin of float_decompose: kind
  codes 1..4, NaN quiet bit = mant bit 51, normal significand (mant << 8) | 2^60 — the
  dsll32 corner that hid the implicit bit's place),
  `input_rings_clear` (0x19D838 — the fighter's input history: three 256-entry u16 rings
  and three 25-entry change logs; the original reuses the cursor register between the
  loops, so +0xAEA rides the 256 loop — input.md fixed), `input_reacquire` (0x19E700, the
  +0x6D0 == 0 reacquire: 0x20 into +0x6CC, kMapped[port & 1] into +0x6D4 through the jal
  delay slot, then the rings clear) and its thunk 0x197EC0,
  `unlock_entries_apply` + `flow_or_bit_u64_set_1cd58c3` (0x1EC100/0x1EC0B8, the saves.md
  §5.2.2 unlock chain: 3-byte entries {kind, b1, b2} → costume byte |= mask or bit b1 of
  the u64 at +0x58; the sllv sign-extends, so bit 31 sets the whole upper half),
  `self_rel_table_relocate` (0x209788 — stride-0x10 table entries {r0, n, rel8, relC}:
  rel8/relC and the n words at relC go 0 → 0, x → x + obj) and
  `self_rel_table_relocate_once` (0x209828 — the guard whose set-flag path returns the
  flag itself and stores nothing).
  Counts: 618 dispatched / 121 ported / 4 stub / 7 hard / 463 todo (171 ready).
- 2026-12-10: **Port queue log (commits 592–599):** 8 more commits, all through the
  autopilot: `dot10_f32` (0x21CDA8 — the 10-float dot product weighting the camera
  director block 0x2CA540), `text_tag_cmp` (0x22B120 — the SJIS-aware tag compare behind
  the CHRTK4 magic check: `lb` vs `lbu` means a lead byte in the pattern always returns
  −1, so the lead recheck path is unreachable), `block_2dcdd0_find4` (0x2623C8 — four
  `obj_find_by_54` lookups whose store rides the bnez delay slot, an all-hit flag at
  0x2DD6F8), `obj_record16_patch_last` (0x291EE8 — closes the last record16 push; the
  movn sits in the beq delay slot so flag 2 halves too and skips the division, and the
  beql break never fires), `options_unlock_char` (0x1EC1A0 — the saves.md §5.2.2 chain:
  char bit at options +0x40, first free slot of the u64 at +0x50, unlock list
  0x30F7A0 + 8·a1 — the bnel is branch-likely, so its a1++ delay slot is discarded and
  entry 0 is used when bit 0 is free), `obj_init_scan_201338` (0x201338 — 0x30-byte block
  init + a stride-0x30 chain walk over the ground-state table 0x2C0FB8, always returns
  −1), `obj_list_collect_mats_20ac28` (0x20AC28 — collect three kind-3 items and stage
  their matrices into the pool at u32@0x2C6EA0 + 64·cursor; the item's +0x9C records the
  pool slot — the store rides the jal delay slot, so it is the caller's v0) and
  `heap_alloc` (0x213E70 — the bump allocator: gated by flow_mode through the jump table
  at 0x313180 (allocate in modes 4,6,7,9,11,13), heap entry {?, limit, cursor} at
  0x1B3D6C0 + 12·heap — the mult is the R5900 rd form, so a0 itself becomes 12·heap
  (trap 12); the cursor drops by size, aligns down, is stored even on failure).
  Counts: 626 dispatched / 121 ported / 4 stub / 7 hard / 455 todo (173 ready).
- 2026-12-10: **Port queue log (commits 601–609):** 9 more commits, all through the
  autopilot: `arr20_alloc_clear_20cb60` (0x20CB60 — allocate 32·n from heap slot 2 via
  `heap_alloc` and clear through `arr20_clear_10`), `flow_alloc_1b348d0_3` (0x20E610 —
  one 0x8A0 allocation from heap slot 2 split into three 0x2E0 sub-buffers at
  0x1B348D0), `text_append_sjis` (0x22B078 — SJIS-aware append: after a lead byte the
  trail byte is copied unconditionally, even a 0), `block_2dcdd0_find1_demo` (0x262470 —
  the demo-only single-lookup sibling of `block_2dcdd0_find4`; the loop's blez tests the
  counter after its increment so it never re-loops), `flow_record_push_19bed0` +
  `flow_set_2af21c_1_1ac478` (0x19BED0/0x1AC478 — push a 4-byte record {u16, u8 1, u8}
  onto a capped 5940-entry list; at the cap the overflow path runs 0x19BE08(0, rounds
  played) and, in mode 7, the 0x2AF2xx mode-block setter), `flow_record_run_push_19bf80`
  (0x19BF80 — the run-length merge caller: same key + same +3 byte increments the run
  count, and at 0xFE a fresh record is pushed — the jal delay slot reloads ctl into a0
  before the callee runs, so it is not the stale table pointer), `flow_set_1e34d60_pair_clear_52`
  (0x276658 — the 0x1E34D60 sibling of the pair-clear-52 family, slot 0x67 gate, plus the
  tail stores and the block-address return), `block20_array_resize_234928` (0x234928 —
  resize a 0x20-stride record array, filling new slots with the `block20_init` template
  that lands on the stack) and `mem_copy` (0x2A2314 — the SDK lq/sq memcpy: 32-byte loop
  when n ≥ 0x20 and dst|src is 16-aligned, then ld/sd, then a do-while byte loop on
  n−1 down to −1, so n = 0 copies nothing; the port mirrors the block structure so
  overlapping copies match too). Counts: 635 dispatched / 121 ported / 4 stub / 7 hard /
  446 todo (168 ready).
- 2026-12-10: **Port queue log (commits 610–617):** 8 more commits, all through the
  autopilot: `flow_record_copy_by_0` (0x267608 — with p = `flow_u32_by_0(table, rec)` return 0
  when null, else copy the tagged record through `mem_copy` with the length at p+4 and return
  1), `flow_record_copy_by_0_thunk` (0x268FB8 — the same with the table in a1, first argument
  unused), `body_step_history_shift` (0x1896E0 — the bone-step history: each of the seven bone
  steps shifts its 16 bytes at +0x20 to +0x30 and takes a fresh block from the motion struct
  at m+0x970/+0xBB0/+0x4F0/+0x730/+0x220/+0x2B0/+0x70, plus the 0x1CE6C50 height copy),
  `text_record_build` (0x22C3D0 — the record builder over text_record_str_addr/copy and
  flow_357a54_diff_sh1, the +0xA byte store riding the jal delay slot), `vec::quat_mul_to`
  (0x252F28 — the quaternion product over the VU0 macros, wide return = the result quad's low
  8 bytes), `obj_tag_52_six_keys` (0x26B648 — six keys at 0x310938, each object found via
  obj_find_by_54 gets the u16 tag at +0x52; the 0x1E30000 return on the slot-gate failure),
  `fighter_reset_1b0_quats` (0x183AD0 — the speed-mode fields, the 38 {0,0,0,1.0} entries at
  motion+0x1B0 and the −2.0/−1 side globals at 0x357BB8..C8) and `obj_list_stage_items_20ae10`
  (0x20AE10 — collect type-3 total → heap_alloc(2, total<<6) as the matrix pool at 0x2C6EA0,
  then the {item, 1} records through the cursor; obj_list_collect_mats_20ac28 grew its real
  return and its entry became integer). Counts: 643 dispatched / 121 ported / 4 stub /
  7 hard / 438 todo (162 ready).
- 2026-12-10: **Port queue log (commits 618–626):** 9 more commits, all through the
  autopilot: `obj_xform_inverse_20e720` (0x20E720 — the matrix at o+0x10 copied to the frame,
  its row 3 overwritten by the sqc2 of the stale VU0 vf0, rigid_inverse'd and used as *out
  with rows 0..2 the identity and row 3 = ((o+0x40 quad) − p) · inverse, w = 1.0f; o+0x40
  then takes the quad at p and the return is that quad's low 8 bytes), `sound_announce_select`
  (0x222FE8 — the announcer sound selector over the 43-row table at 0x31ACA8; the bnez delay
  slot overwrites the divisor with 3, so the random offset is `seed % 3` and the word at
  e+0x10 only gates it, and a null b1 returns the leftover table base because the beqz delay
  slot is the ld ra), `fighter_stage_motion_bones` (0x2532F0 — the root-push field copy and
  zero set, then the 22 bone nodes at u32@(u32@(f+0xF08)+0x18C) + 0x90·i copied 64 bytes each
  into the sample array at 0x1D40EA0), `fighter_stage_bones_20_356088` (0x253400) and
  `fighters_stage_bones_20_356088` (0x2533A8 — both fighters through u32@0x2A9420/24),
  `flow_tag_entries_3180b` (0x236CD8 — the nested block list: N rounds from T+0x60, each entry
  object tagged through set_if_unset_14 with 0x0003180B, the next block found by walking the
  chain a0 = a0 + 16·lw(a0+4) + 0x30), `flow_set_2e0f60_pair_tag_54_7` (0x26F468 — the globals
  0x2E0F60/64, the +0x54 == 7 find, its arena tagged, slot_1c_eq3(0x6B) returned),
  `flow_recip_58_after_adds` (0x244F98 — zero the +0x58 float on the records, add the listed
  float to it twice per entry, then 0.5f / x) and `flow_round_close_2693f0` (0x2693F0 — the
  frame-spine closing, gated on the round object's state record, with the stack record, the
  add_scale64_mod_slot and the hooked jalr state handler before both fighters are filled).
  Counts: 652 dispatched / 121 ported / 4 stub / 7 hard / 429 todo (158 ready).
- 2026-12-10: **Port queue log (commits 627–634):** 8 more commits, all through the
  autopilot: `body_target_to_x_frame` (0x186CB8 — the juggle_walls target-to-X-frame: with
  t = T − X3 (the jal 0x1D4D38) out.k = t·Xk for k = 0..2 and out.w = 1.0f),
  `flow_reaction_start_frame` (0x1A0A10 — the reaction start frame: class `& 0x3C00` 0x400
  takes s16@+0x322, ≠ 0x800 gives 0, else the u16@+0x326 bits pick +lo/−lo/±(u16@+0x9C −
  u16@+0x94) + lo in bit order, each sum through the sll/sra pair) and its thunk 0x1A4278,
  `fighters_clear_25c_25e` (0x1A5720 — clear bytes +0x25C/E/D on both fighters, set +0x25E
  on the pair when s16@+0x14C is queued, then clear the three on every fighter in play),
  `text_run_width` (0x22C2B0 — sum text_char_advance over the Shift-JIS codes of a string,
  a lead byte consuming its trail even when it is zero), `flow_text_spacing_div` (0x235488 —
  store (total − text_run_width) / n and its remainder at r+8/r+0xC when n = s32@r+0x10 > 0),
  `text_builder_flush` (0x22B6D0 — terminate the builder string at its cursor, build the
  record at the text queue 0x1CD07A0 (the jal 0x22C3D0), grow the builder x by the string
  width and rewind the cursor) and the six flush wrappers 0x22B768/0x22B7A0/0x22B7F0/
  0x22B828/0x22B860/0x22B898 (flush then store b+7, the font +6 with the descriptor's
  advance>>1/line at +9/+0xA, u16 +4, the x +0/+0xC, the y +2/+0xE and b+8). Counts:
  665 dispatched / 121 ported / 4 stub / 7 hard / 416 todo (156 ready).
- 2026-12-10: **Port queue log (commits 635–644):** 10 more commits, all through the
  autopilot: `flow_record_place_by_0` (0x267548 — the flow record table place: hit on the
  `flow_u32_by_0` slot, copy the record when the u16 tags match, else `obj_48_advance_wrap`
  and back-patch the slot at `table + 4·tag + 4`) and its thunk 0x268FD8, `mem_set`
  (0x2A23C4 — the game memset: 32-byte sq chunks when 16-aligned and n ≥ 0x20, then sd,
  then the byte loop), `ai_frame_input` (0x1C3940 — the per-port AI input synthesis: the
  AI block 0x361060 + 0x480·port and self from 0x2A9420 + 4·port into the globals, the
  demo context pick, the hooked AI core call, then the edge `new & (new ^ prev)` and the
  prev/state stores) and its thunk 0x1C3A08 — this test also caught a latent `ai_core`
  bug: the xori at 0x1C6A70 tests the lw 0x4C($v1) value, so the anchor node path runs on
  CORE+0x4C == 6, not CORE+0xF08 == 6 (fixed; the old core test never hit the branch),
  `flow_cam_floor_by_side` (0x21D788 — the camera block's per-side floor height: bone-0
  floor query, round-close gate f+0x4, or the side block +0x4C, the −max sentinel to 0.0,
  spec added to camera.md §6), `flow_get_1b34d64` (0x2119B0 — the sign-extended s8),
  `flow_port_is_player` (0x220600 — the live-player gate: replay xor, pad_active, the
  mode-7 + 0x2AF248 == 10 path, gated on the fighter's +0x19B marker; the and -2 clears
  bit 1, so ports 0..3 continue), `flow_record_kind_for_players` (0x2206C8 — the record
  broadcast to the live ports), `flow_record_all_players` (0x220EF0 — the both-players
  thunk) and `flow_sound_request` (0x216538 — the requirements 0x01..0x04 sound callee:
  the 0x2C9EC8 table into 0x3579F0, clear 0x3579F4, broadcast i + 1). Counts:
  675 dispatched / 121 ported / 4 stub / 7 hard / 406 todo (156 ready).
- 2026-12-10: **Port queue log (commits 645–654):** 10 more commits, all through the
  autopilot: `fighter_reset_3a8_pairs` (0x1AEB38 — the round-flow step-9 pair fill: the 14
  slots take s16@(table+2k) and its square at f+0x3AC/0x3A8 + 20k, table from
  0x2AFD70 + 4·s16@(f+0x42), or the constants 0x3D090/500 when u32@(f+0x4C) is 1..7),
  `flow_fill_39b128_records` (0x1FECD0 — the 64-entry table at 0x39B128 from a record
  header, count min(n, 0x3F) at 0x39B228 riding the blez delay slot, the tail filled with
  u32@0x356984), `flow_reset_block_2186e8` (0x2186E8 — the 0xDC-byte flow block reset with
  +0x5C = −1234 and +0xD8 = 1, six sq of a mem_set-zeroed stack quad) and
  `flow_reset_block_group` (0x21E630 — three of those at +0xB0/0x190/0x270; the addiu in
  each jal delay slot sets a0, so the base block is NOT reset), `flow_record_1cca868`
  (0x224E28 — the pure-store setup record: [a1, a1+0x1F, a2, 0] at 0x1CCA868 + 16·a0 for
  a0 = 3/4, a0 = 0 lands past the a1+0x1F store so both words take a1, the fixed slot at
  0x1CCA888 for a0 = 2 with the 0x64/0x65/0x67 → 0x1B/0x1C/0x1D map, and the address-0
  fallback for other a0), `flow_record_sample_write` (0x26AA50 — the per-side sample ring:
  counter (old+1) % 0x12C at 0x2E0748 + 4·side, dest 0x1D840C0 + 0x57E40·side + 0x4B0·slot,
  12-byte records at stride 0x60), `flow_progress_357c34` (0x270518 — the loading progress
  with the packed decode (v < 0 → 2·cvt.s.w((v>>1)|(v&1))) stored at 0x357C34, returning
  slot_1c_eq3(0x6B)), `flow_push_record_3568fc` (0x1FA710 — the bounded 8-entry queue push
  at buffer_table_get(0x64) + 0x28·count), `flow_dist_point_line` (0x221938 — the distance
  of a point from a line: |cross(pa−pc, pb−pc)| / |pb−pa| over the vec helpers) and
  `fighter_reset_rig_matrices` (0x25B078 — the rig reset: identity at f+0xDD0 and the 0x12
  matrices at u32@(u32@(f+0xF0C)+0x20), the +0xE00/+0x14 float copies, f+0xDB0.. = 1.0).
  The 0x221938 entry also needed kFloatResults. Counts:
  685 dispatched / 121 ported / 4 stub / 7 hard / 396 todo (152 ready).
- 2026-12-10: **Port queue log (commits 655–664):** 10 more commits, all through the
  autopilot: `fighters_reset_rig_matrices` (0x25B280 — the all-fighter rig reset: base
  u32@0x2A9428, stride 0xF20 applied AFTER each call, count re-read each round),
  `flow_record_kinds_by_case` (0x220F38 — the six-case broadcast over
  flow_record_kind_for_players, table 0x31A1D0 mapping index → case),
  `flow_mat_euler_build` (0x1D6668 — rows = Rx(A)·Ry(B)·Rz(C) over three sdk::vu0_sincos,
  row 3 = the quad at trans with last word 1.0), `fighter_step_root_push` (0x253D50 — the
  root-push blend step on state f+0xE74: 1 rewinds p = f+0xE98 by step = |s32 f+0xCC|,
  2/3 seek toward f+0xE90, 0 zeroes f+0xE8C/90/94/98) and its byte-identical twin 0x256600
  (own table entry on the same C function, the diff test calls both), `flow_hud_kind`
  (0x1EB328 — the HUD top line: pad_active drives the rec+0x27/29/2C/2E byte checks → kind
  4/2/0 with the 0x2A9420 fighter +0x19D movn, else round_human_lost → 3/1, and
  flow_submode^0F == 0 forces return 2), `flow_bernstein9_to` (0x21CCD0 — the ten degree-9
  Bernstein basis values C(9,k)·(1−x)^(9−k)·x^k at a1, each term riding the original's
  exact mul.s chain, f16 = 126 and f17 = 84), `flow_record_1cca468` (0x224EF8 — the
  sound-id record fill at 0x1CCA468 + 0x10·a0 with the id read from
  0x356F00/0x31B620/0x31B560 per a0, and the same address-0 fallback),
  `flow_reset_node_alloc` (0x233548 — the round-start node-pool reset: head 0x1CD7B60 =
  [self,0,0,0], header 0x1CD7C20 = [0, u32@0x357264, 0, 0], the 0xC0-byte nodes threaded
  with the +4 = next store riding the loop body so the last pass still points forward and
  the tail block closing the list on the node past the last one, then the three tail
  callees), and `flow_clear_node_pool` (0x2332E8 — clears 0x357274/0x357264,
  flow_set_357330_pair(0, 0) with the 0x357268 clear in its delay slot, then
  flow_reset_node_alloc). Counts: 695 dispatched / 121 ported / 4 stub / 7 hard /
  386 todo (145 ready).
- 2026-12-10: **Port queue log (commits 665–674):** 10 more commits, all through the
  autopilot: `fighter_arm_root_push` (0x253650 — arms the root push when the fighter is cur and
  lbu f+0x178 == 3: the frame count a2 = min(the target's +0x1C − f+0x94, the target's +0x30 or
  the f+0x14C/−1 choice of 4/0x10, capped to 0x10) and a2 ≥ 2 sets f+0x26E/0xE74 = 1,
  f+0xE70 = a2 << 12, f+0xE6C = a2) and its byte-identical twin 0x2560C8,
  `fighter_reset_rig_quaternions` (0x25A080 — zeroes the three rig quads at f+0x30/34/38 and
  f+0xE7C/80/84, fighter_clear_root_push with s1 = u32 f+0xF0C in its delay slot, then the rig
  record at u32 f+0xF0C: f+0xDC0 = 0, +0x38/3C = 0, +0x40/44/5C = 0.0, +0x4C = 1.0 and 23
  stride-0x10 [0,0,0,1.0] records from +0x2C/+0x30), `namco_lz_decompress_ram` (0x197CC8 — the
  RAM-native entry point of the already-decoded Namco LZ format, returns the output byte count),
  `moveset_decompress` (0x205FD0 — the moveset staging decompress: staging_buffer_ptr in the jal
  delay slot, then namco_lz_decompress_ram into the header), `scene_loose_objects` (0x1951C8 —
  the broad phase's loose-object walk as its own entry: holder +0x3C/+0x40, 0x80-byte objects,
  bit 0 of +0x5C gates a circle_list_add when √(dx²+dz²) − f32 +0x6C − ρ ≤ 0),
  `flow_catmull_rom_weights` (0x2454B8 — the four Lagrange basis values of the nodes {−1,0,1,2}
  at t = 1 + (i+1)/n into the 16-byte records, k = f32@0x355A64 = 1/6) and its wrapper
  `flow_build_1ce0470_table` (0x245610 — stores [t0, a1, a2, a3] into rec and builds the fixed
  4-step table at 0x1CE0470; its 5th argument arrives in $t0, so `Frame` gained the caller's
  t0..t7 as `targ()`, filled by the spine's swap hook and null from `dispatch()`),
  `flow_curve_lookup` (0x21CE48 — the piecewise-linear camera curve: clamp at the ends, binary
  search on the x knots, exact knot returns its value, else the two-bracket interpolation; the
  first argument is dead), and `sound_channels_free` (0x224508 — clears the u16@+0 of every
  channel record at 0x1CCA6B8 with the given id and queues the [low, high] slot mask at
  0x1CCA8E4 while s32@0x1CCA8D8 < 12). Counts: 705 dispatched / 121 ported / 4 stub / 7 hard /
  376 todo (142 ready).
- 2026-12-10: **Port queue log (commits 675–684):** 10 more commits, all through the autopilot:
  `sound_channels_free_8_9` (0x224BA8 — sound_channels_free for ids 8 and 9, the two ids in the jal
  delay slots) and `sound_channels_free_batch` (0x224BD0 — the same for ids 2, 3 and 0xB..0x12),
  `flow_state_1d_body` (0x1BD900 — the first half of round state 0x1D: flow_set_357278_1,
  round_clear_19b_pair_set_357780, flow_clear_392730_heads,
  flow_set_1cc9060_58_clear_357afc_3568fc, flow_set_pending_state(0x1E) with a0 in the jal delay
  slot, then sound_channels_free_batch; its diff test seeds the two fighter pointers and the queue
  write pointer and memcmp-compares the whole 0x1CCB000 window),
  `flow_lookat_matrix` (0x1D5DF0 — the VU0 camera basis: f = dir/|dir|, c = (up × dir) normalized,
  g = c × (0 − f), stored as rows {c, g, f, 0} plus (−p·c, −p·g, −p·f, 1.0); the squared lengths
  ride the FPU mula/madda/madd and rsqrt, the crosses vopmula+vopmsub — each lane a mul then a
  msub, so the product clamps before the subtract — and the dots the three vmsub lanes),
  `sound_channels_queue_id` (0x2245F8 — for every channel record whose u16+2 is the id and whose
  u16+0 is in use, queues [index, (int)(f12·u16+6), (int)(f13·u16+8)] at u32@0x1CCA8E8 while
  s32@0x1CCA8DC < 12; four compares against 0.0 and 1.0 return untouched when a factor leaves
  [0, 1]), `sound_channels_queue_scaled` (0x2246E8 — the same with both factors scaled by
  (float)(int)u32@0x2CC79C · u32@0x2CC7AC · 0.03125), `sound_channels_queue_at` (0x2225F8 — that
  for a record's own id u16+4 at full scale), `sound_channels_fade_line_dist` (0x2224E8 — copies
  the camera slot 0 position onto its frame, takes flow_dist_point_line(rec+0x10, rec+0x20, it) as
  the distance and ramps it with the three floats at 0x3557D8: 1.0 up to lo, (hi−(d−lo))/hi while
  mid is farther, 0.0 beyond, then crossfades the two ids at rec+4/rec+6; the helper keeps its
  scratch one frame below, so the entry claims 0x80), `sort_records_by_48` (0x206310 — the
  insertion sort of the 8-byte {pointer, word} records of a list whose end pointer is u32@list,
  comparing s16@(*a+0x48) as fn 0x206468 does), and `obj_list_collect_sort_apply` (0x20AEC8 —
  empties the list at u32@0x1B33B18, collects the stride-0x60 items at u32@0x2C6E88+0x34/0x38 and
  the stride-0x80 ones at +0x3C/0x40, sorts and applies obj_list_set_5d_1d; its first jal's delay
  slot runs on the lui's v0, so the table block is the word 0x2C6E88 and fn 0x2062E0's address is
  captured before that call and never used). Counts: 715 dispatched / 121 ported / 4 stub / 7 hard
  / 366 todo (137 ready).
- 2026-12-10: **Port queue log (commits 685–694):** 10 more commits, all through the autopilot:
  `flow_fighter_distance` (0x1A4CE8 — the per-frame fighter distance: the two positions, the
  nested 0x298110 float wrapper through the dispatcher with its frame one below, and the SDK
  wrapper's NaN path kept for faithfulness though the model's sqrt never returns NaN),
  `flow_line_dist_quad` (0x1B1C78 — the stage-line distance query: slope·x0 − z0 with the query
  point, scaled by |·| through the 0x1D4DD8 quad_scale3 into the result quad),
  `flow_stage_lines_quad` (0x1B2118 — the sum of the three stage line quads at 0x3580F0, stride
  0x1060, slots whose first word is set; the result starts as (0, 0, 0, 1.0) and each active slot
  adds its quad lane by lane, the jal 0x1D4CF8), `ai_prob_callback` entries for both twins
  (0x1D2860 / 0x1D2958 — the routine was already ported for the AI core; the entries read AI and
  self from 0x356178/0x35617C and send the slot's pointer call out through dispatch(), and the
  twin test now runs the entry path for both slots),
  `round_message_record_fill` (0x26A8C8 — one fighter's 0x14-byte round message record: three
  half floats, the u32 at f+0xC0 and the halfwords from f+0x168/0x2DE/0x2C8; the original leaves
  +6..7 and +0x12..0x13 as stack garbage and T4R zeroes them, §4.1 — the spine caught this when
  the handler read the dirty gap bytes),
  `flow_round_message` (0x269248 — the spine's round message builder: gated on the round object
  state record being R+0x60, header record plus both fighter records in the frame, then the state
  handler through the dispatcher like the sibling 0x2693F0; the diff test compares the message
  bytes in the original zeroed stack frame),
  `flow_angle16_rot_matrix` (0x2162A8 — the 4x4 z-rotation matrix from a u16 angle: ≤ 0x7FFF
  converts directly, larger values take the sign-extended 16-bit value, each times its own scale
  global at 0x355510..0x35551C, then sdk sinf/cosf; the diff test keeps the seeded scales small so
  the argument stays inside the sinf bit-exact band, |x| ≤ 201.06 — beyond it the original uses
  Payne-Hanek and the port falls through, sdk/trig.h), the `round_live` entry (0x1BCB08 — state 5
  was already ported for the round tick and diff-tested in fight_round_end; the entry sends the
  result flags' outside calls through the dispatcher), and the stub of 0x2320E0 (it writes only
  the scratchpad block at 0x70000020 — pool splits of the 0x3FB0-byte region at 0x70000050, then
  the 0x232CE0 presentation-wait stub; the scratchpad is a separate 4 KiB window, not part of the
  RAM image a port works on). Counts: 724 dispatched / 121 ported / 5 stub / 7 hard / 356 todo
  (130 ready).
- 2026-12-11: **Port queue log (commits 695–704):** 10 more commits, all through the autopilot:
  `mem_move` (0x2A7004 — the SDK memmove: a backward byte loop when src < dst < src+n, else a
  forward copy), `flow_clear_30_records` (0x183F18 — zeroes the a0+0xEC4..0xED2 fields, writes
  (0, 0, 0, 1.0) over the 30 16-byte records at [[a0+0xF08]+0x1B4] with the pointer re-read per
  store, and writes −1.0/−1/−1 triples into the 0x1D42AC0 globals at the fighter's slot), the SDK
  float trio `sdk::float_recompose_rounded` (0x29E670 — the inverse of float_decompose, rounding
  half to even at bit 7: NaN kinds quiet their payload, kind 4 gives Inf, e ≥ 128 gives Inf and
  e < −126 shifts to a denormal), `sdk::float_recompose_rounded_regs` (0x29F1E0 — its register
  wrapper) and `sdk::double_to_float` (0x29DEC0 — the SDK double→float cast, decompose then
  recompose with the dropped bits folded into a sticky bit, round half to even), the queue tool's
  new `noentry` status (a port with no table entry by design — 0x29DEC0 is the first: the u32
  dispatcher ABI cannot carry the double and ported callers call the C++ function directly; it
  counts as done and generates no task), `sound_channel_query` (0x223D90 — resolves a channel
  through find_free, index_10 and index(id) in an order picked by the jump table at 0x31B0B0,
  read from ram like the original; ids 1, 2 and 10 try free first, the rest the channel record;
  ids 6 and 8 take the flag bit 0 first and an id outside 1..20 answers −1), `sound_voice_trigger`
  (0x224A48 — the hit-effect voice trigger: kind = sound_cmd_kind(byte 1), s1 must be 1..50,
  record 0 answers 4, kind ≠ 4 emits the 0x70 and 0x40 commands, then bit 1 << ((record + 0x14)
  & 31) of u32@0x1CCA8C4 is cleared or set by flags bit 0 and the collision-off flag, and
  u32@0x1CCA8EC becomes 1), and `fighter_set_e6c_e70_e74_window` (0x253728 — the sibling of
  fighter_set_e6c_e70_e74 driven by the reaction window: the E6C/E70 pair gets the window length
  or is cleared by the moveset record's 0x30/0x31 slots around flow_reaction_start_frame + 1;
  its byte-identical twin 0x2561A0 shares the port and the diff test calls both). Counts:
  732 dispatched / 121 ported / 1 noentry / 5 stub / 7 hard / 347 todo (125 ready).
- 2026-12-11: **Port queue log (commits 705–715):** 11 more commits, all through the autopilot:
  the SDK double pair `sdk::double_compare` (0x29DB00 — compares two `double_decompose` records:
  a NaN kind answers 1, Inf/Inf gives sign(b)−sign(a), kind 2 against a normal is decided by the
  other's sign, normals compare by sign/exponent/significand, flipped when both are negative) and
  its register wrapper `sdk::double_compare_regs` (0x29DC18, the second `noentry`: two 64-bit
  doubles ride in a0/a1), `sdk::libm_error_handler` (0x29A290 — reads the double at rec+8, a dead
  self-compare, answers 0; lives in rand.h next to errno_location), `obj_pack_blocks` (0x1EE708 —
  the 64-bit block descriptor: 0 when u8@(hdr+0x11) < 2, else a1|(a2<<20)|(a3<<40) with
  obj_size_blocks64(size>>i, block) ORed at bit 20i+14 for n = u8@0x11−(3t0+1) clamped ≤ 3; wide
  result + targ(0)), the record pair `flow_copy_two_field_records` (0x269760 — copies the
  +0xEB4..+0xEE2 field group of two source records into two 32-byte records at dst and dst+0x20,
  leaving +0..+7 alone) and `flow_apply_two_field_records` (0x269878 — its inverse, back into two
  fighters; the loop-exit branches are opcode 5, plain bnez/bne whose delay slots always run, so
  every field is written on every pass), `flow_classify_hit_slot` (0x1A4738 — the frame_data.md
  slot classification: not-attacking sets slot+0x2F, guarded hits set +0x29/+0x2A with the
  flow_get_357d6c value surviving into v0, clean hits set +0x2B and the counter +0x2C from the
  startup window, the 2C8 words, zero health or the counter gate, then +0x2E from def+0x261 or the
  0x400 bit), and the request chain around 0x1AC100: `flow_init_record_237090` (the 0x70-byte
  record init — the hardwired vf0 quad puts 1.0 at +0xC, −1 at +0x3C), `flow_init_record_237058`
  (+0x30/+0x34 from the table entry, then the init), `flow_request_24de80` (0x24E268 — pops a node
  (0x233620, payload = the handler 0x24DE80) and fills node+0x20 from the table 0x1CE60D0 + 60·idx,
  the 16 parameter bytes and val; +0x74..0x9F are the copied stack bytes, zeroed per
  frame_spine.md §4.1) and `flow_move_request` (0x1AC100 — gated on u32@0x2A8BF8 == 7 and
  u32@0x2AF20C ≠ 0, maps the u16 id at (u32 rec+0)+0x154 to a category (0x10F → 3, 0x31F → 2,
  0x412 → 0, 0x607/0x706 → 4, everything else → 1) and queues the request with the cvt.s.w floats
  of rec+4/+8/+0xC and the rec+0x29 flag). The three 0x237xxx/0x24E268 helpers sit outside the
  queue's reach (the gates never pass in the captures) but the engine needs their semantics, so
  they are ported with their own diff tests and no table entry. Counts: 739 dispatched / 121
  ported / 2 noentry / 5 stub / 7 hard / 339 todo (119 ready).
- 2026-12-11: **Port queue log (commits 716–725):** 10 more commits, all through the autopilot:
  `fighter_ec4_timer_tick` (0x1A7060), `fighter_pick_better_hit_slot` (0x1A4AA8 — the hit-slot
  competition: score = the weighted sum of the non-zero bytes +0x2F..+0x2E with weights 1..7, the
  second slot at +0x30 competes when +0x28 ≠ 0 and wins on a higher score or a tie with the bigger
  s16 at +0x26), the Lorenz pair `flow_lorenz_history_tick` (0x1B1B50 — the Lorenz oscillator step
  with the 0x400-entry float ring at p+0x5C, the ring index wrapping at 0x400 is the return) and
  `flow_tick_lorenz_records` (0x1B20B0 — the three 0x1060-byte records at 0x3580F0+0x1060·i, ticked
  when the first word ≠ 0; its bnel delay slot loads f3 = p+0x54 on the taken path, so the caller's
  f3 is never read — the earlier f3bits parameter in the history tick was dropped),
  `obj_swizzle_tail_offset` (0x1EF000 — the 45-format jump table at 0x30FC10, each path one rounding
  pass, the answer 32·t4·t3 minus the bit-interleave of 8−x and 4−y), `flow_text_count_stats`
  (0x235218 — the text class counter: a lead byte sets the skip flag through the taken bnel delay
  slot so the next byte is skipped, class 4 ends the scan, the answer 12·s3+8·s5+152·s4 via
  mult/mult1), `fighter_bone_code` (0x225530 — the bone flag word at 0x1CE6DA0 + 0x54·(s16 f+0x3C &
  1) + 12·bone, gated on the collision flag and f+0x44/0x4C/0xF08; the first set bit answers
  1/2/0/2/0/0/1/1/4/3, else 5 for bit 0x20000 and 7 — the chain's delay slots set a0 unconditionally
  and a0 = 7 after the chain), `grid_cell_test` (0x193F50 — the juggle_walls.md §3 cell test: the
  bc1fl not-taken path discards its h·h delay slot so the second test is dx ≤ h+ρ, and the corner
  test is √(dx²+dz²) ≤ ρ+√(2h²) through the SDK sqrtf wrapper — the two sqrt.s around the wrapper
  are dead), the `bone_adjust` table entry (0x1B4210 — the frame_data.md hitbox shift over the
  existing helper, jump table 0x30B1A0, with its own diff test now), and `flow_round_end_entry0`
  (0x1E8B08 — the sub-mode 13 entry-0 round-end handler, new round_flow.md §5.8; this exposed that
  0x1EAB28 uses a SIGNED div, so a negative char id takes a negative mod-19 row —
  `flow_bump_36ee5c_mod19` fixed and its test extended to negatives). Counts: 749 dispatched / 121
  ported / 2 noentry / 5 stub / 7 hard / 329 todo (111 ready).
- 2026-12-11: **Port queue log (commits 726–742):** 17 more commits, all through the autopilot:
  the double trio `sdk::double_recompose_rounded` (0x29D220 — splices a decomposed record back
  into a template: round-to-nearest-even on the 8 falling bits, subnormal/Inf/NaN cases, wide
  result), `sdk::double_recompose_rounded_regs` (0x29DE90, the third `noentry` after 0x29DC18 and
  0x29DEC0: the 64-bit a2/a3 cannot ride the u32 dispatcher ABI) and `sdk::float_to_double`
  (0x29F210, wide, f12 in); the object-pack family `obj_pack_descriptor` (0x1EE580 — the 64-bit
  descriptor word over the block sizes, with t0..t2 riding the O32 t-registers through `targ`),
  `obj_pack_all` (0x1DCC00 — packs all four descriptor words of an object; `obj_pair_set_if_11_ge2`
  now takes full 64-bit a1/a2), `flow_set_3579a0_pack` (0x20D850 — the walk-and-pack entry, the sw
  rides the jal delay slot), `obj_pack_descriptor_table` (0x1EF298 — the 25-entry table at
  0x392600, base ORed with (u32@0x3926C8+4i & 0x3FFF) << 37, wide return); `flow_announce_text`
  (0x1EFD20 — hud.md §6: the 16 × 0x74 announcement table at 0x392730, a copied length ≥ 0x40
  leaves the slot half-set and answers 0; the diff test snapshots before the call because slot
  states are input); the pair trio `flow_copy_pair_and_clamp_968` (0x21E040 — two 16-byte records
  from the table at 0x2CA540, the +968.0 clamp through c.lt.s/bc1f), `flow_midpoint_pair`
  (0x21E280 — the chopped midpoint, both records from one static helper) and `flow_lerp_pair_by_dist`
  (0x21E170 — blends the two records by d1/(d1+d2) through flow_dist_3d; the memset of the third
  record is dead in the original); `flow_reset_feet_set_gates` (0x1866D8 — juggle_walls.md §7
  planted-feet reset and the three IK gates at 0x357B08/10/18[side]); the round-result pair
  `flow_efc_pad_set` (0x225818 — the pad word at 0x356020 + 4·s16 f+0x3C, bits 0x4000/0x1000,
  drives f+0xEFC) and `flow_record_round_result` (0x225898 — the win bits at 0x357A10, replay
  restores them, the beql at 0x225920 means n ≥ 10 records nothing); `flow_demo_record_setup`
  (0x25B148 — the demo record setup; the bnel at 0x25B1B0 taken path scales f+0xDB0/4/8 by
  f32@0x355E00, the not-taken path stores 1.0); `flow_announce_result` (0x1BB9F0 — the round-result
  announcement at t = 0x82: one line at y = 194 when u32@0x356104 == 1, else 0x361000/0x361020 at
  y = 164/224, x = (640 − 52·len) >> 1, font 3, hold 120, scale 1.25); and `flow_record_chain_patch`
  (0x236EE8, a `noentry`: the caller 0x235850 calls it directly; each entry's e+0xC stores the
  obj_addr_walk_if_6_gt_i return, not the size — the sw runs after the callee). Counts: 763
  dispatched / 121 ported / 4 noentry / 5 stub / 7 hard / 313 todo (110 ready).
- 2026-12-11: **Port queue log (commits 743–752):** 10 more commits, all through the autopilot:
  `flow_record_block_patch` (0x235850, a `noentry`: its callers call it directly; adds a block to
  each table entry with the count at block+0x28 reloaded unsigned per pass);
  `body_plane_intersect` (0x1B7678 — the line-plane intersect reusing body.cpp's project/intersect
  helpers; it came with a fix to `vec::normalize3_to`: the original sums the length from plain
  lwc1 reads at src but scales and stores the quad at (src & ~15), so the port must not mask the
  length reads); the camera pair `flow_box_floor_test` (0x21CFD8) and `flow_box_test_xz` (0x21CF30,
  a `noentry` — camera.md §6: the box test gates the floor test, both behind the collision-off and
  ground-state flags); `flow_blend_dir_to_state` (0x207630 — blends a normalised direction into a
  state record, weight t·c scaled by progress_ratio(len, 1008.0, f32@0x3553DC); the length is the
  FPU mula/madda/madd sum and a sqrt.s that rabbitizer prints as `c1 0xC0304` — trust the opcode;
  its diff test must snapshot the record region BEFORE the call, the original writes it); and the
  0x1CE3220 per-fighter record family — `flow_track_rec_state` (0x247020 — per-frame update: state
  bit from u16@f+0x2DE with edge detection and a 0x1E timer that only decrements when the state is
  unchanged (the b at 0x24706C skips it), rec+0x08 from the core record flags/bytes at +0x28..0x30
  including a 0x70/0x71 scan at +0x2C..0x2F, and the rec+0x0C update is unconditional (the bne at
  0x24711C joins the common tail)), `flow_track_fighter_rec` (0x247F48) and `flow_track_rec_pair`
  (0x247ED8 — the hit-phase spine call), `flow_init_rec` (0x246ED8 — record init: gate on
  rec_is_42eq4_or_40eq120004, mode switch on s16@f+0x48, 3-word copy from 0x2DB2E8 + 0x30·slot to
  rec+0xF00, the 5-step catmull table rebuild, and rec+0 = rec+0xC = 1 always — the delay slot at
  0x246FEC sets v0 = 1 on both paths), `flow_init_fighter_rec` (0x247E70) and `flow_init_rec_pair`
  (0x247DE8). One trap hit: a new diff test named `flow_init_rec` is a substring of the existing
  `flow_init_record_*` tests, so the harness ran three and the autopilot's `done` wants exactly
  one — the test is `flow_init_rec_246ed8`. Counts: 772 dispatched / 121 ported / 5 noentry /
  5 stub / 7 hard / 303 todo (107 ready).
- 2026-12-11: **Port queue log (commits 753–767):** 15 more commits, all through the autopilot:
  the positional-transition trio `transition_walk_positional` (0x1A06F0), `transition_queue_positional`
  (0x1A1948, with the requirement-list gate `req_list_has_condition` 0x1B4F80) and
  `transition_phase_positional` (0x1A61F8), and `flow_rot_offset_xyz` (0x2163A8); the round state
  handlers 0x1BC2A8…0x1BE1D0 marked `fn @` and `round_tick` (0x1BE1D0) given its table entry; four
  presentation stubs — the GS TEX6 texture-register packer 0x1DD110, the TIM2 texture-table builder
  0x24F220 and its wrapper 0x1F7630, and the presentation-flag setter 0x1F7A70 — plus the text
  icon-bitmap builder 0x1DC3A8 (text.md §6: parses the icon TIM2 into the five stride-0x230 sprite-set
  records at 0x36B550; the engine draws its own icons); `flow_phase7_end_pose` (0x1AE4A0 — the
  movement phase-7 end pose, with `move_end_vectors_apply` 0x1AE420 and `flow_set_2c7a24` 0x20DD68
  ported without table entries: only the ported caller reaches them);
  `flow_record_fighter_flag_kinds` (0x220BA0 — the movement-tail flag→record-kind broadcast);
  `round_state9_match_end` (0x1BCEA8 — `round_state9` had already inlined it; extracted and marked so
  the queue sees it); and `round_extra_fighters_reset` (0x1BA508 — the replay-start extra-fighter
  reset: clears the 0x3560F0 gate, reloads the stage rig list, then per extra fighter the fighter
  reset (opponent = the first slot, action 4), the rig-matrix reset with the roster-entry kind, the
  demo record (kind 0) or the rig-list append (kind 1 — only that path reaches the 0x357D5C compare
  that stores f32@0x355068 at f+0xDB0/4/8), the input reacquire and the quaternion reset; the epilogue
  stores the return 1 back to 0x3560F0 — found with `ee.trace` after the first run missed it), with its
  `rig_list_append` (0x20E1E8). Counts: 779 dispatched / 127 ported / 5 noentry / 7 stub / 7 hard /
  284 todo (99 ready).
- 2026-12-11: **Port queue log (commits 768–777):** 10 more commits, all through the autopilot:
  `euler_matrix_zyx` (0x18DB50 — rows 0–2 of Rz·Ry·Rx from the bone quaternion, via `vu_sincos`;
  the last body_pose callee); the id-0x76 transition pair `transition_walk_76` (0x1A0840 — gates on
  `req_list_has_condition`(e, 0x76) before the window, then the window/0x19DD08/0x1A4460/effects
  chain; returns the first fired non-0x2400 entry) and `transition_queue_76` (0x1A1A90 — the third
  queue sibling: gate f+0x260, walks via `transition_walk_76`, returns 2 when a 0x2400 fired); and
  the seven-routine object-chain display-list family — `obj_chain_flush_records` (0x20C318 — walks
  the object chain, patches every record word's bits 32..45 and pushes `obj_push_record16_3000`
  records as the running count passes 0xffff; the loop re-enters at the prologue's `addiu -0x4000`,
  found with `ee.trace` after static reading went in circles, so the word mask is the constant
  0xffffc000ffffffff, and the patch is a beqz delay slot so it runs on every record),
  `obj_chain_flush_end` (0x20C488 — the walk plus the terminator push of the 0x2c7540 descriptor),
  `obj_chain_build` (0x20C4E0 — the ctl block on the original's stack: header push, walk, align and
  OR the record count less one into u32@buf), its arg-swapped twin `obj_chain_build_swap`
  (0x20C570, used by `rig_textures`), `obj_chain_build_pair` (0x209260 — builds the list twice, the
  0x180470 GIF spin between), its permuted wrapper `obj_chain_build_pair_to` (0x209300) and
  `flow_build_block_lists` (0x20E518 — one display list per data block of a record into the
  0x1B348D0 buffers, then the 0x3579B0 clear and the flow_mode != 9 flag). Counts: 789 dispatched /
  127 ported / 5 noentry / 7 stub / 7 hard / 274 todo (100 ready).
- 2026-12-11: **Port queue log (commits 778–789):** 12 more commits, all through the autopilot:
  the input pair `input_history_record` (0x19D8D8) and `input_sync_round_reset` (0x19B0D8);
  `rig_block9_update` (0x243728) and `block_2d6c18_setup` (0x2495B8 — both early-exit branches land
  past the u16@0x2D0052 store); `table_357bf8_sample` (0x259C88 — the keyframe/lerp sampler over the
  0x357BF8 directory with the 0x2DFBBC round-state gate); the 0x2C67F0 screen-normalize pair
  `table_310ab0_normalize` (0x200D58) and `block_2c67f0_normalize` (0x200ED8);
  `flow_build_1d42af0_table` (0x2569C0 — the 0x1D42AF0 table rebuild with the obj_chain_build
  chain pass); `quad_inside` (0x1B74F8 — the RAM form of the verified inside_quad helper); the
  camera director pair `flow_cam_record_write` (0x21D548 — bone-0 position, mode switch over
  f+0x40, the move-0x8001 gate and the 0x317C88/0x317CD8 table write) and `flow_cam_record_min_1008`
  (0x21D6C8 — the mode-4 clamp; its mode != 4 return is the residue 4 of the compare, and the
  clamp-off return the jal 0x21D850 residue idx << 2); and `obj_record_flush_build` (0x233968 —
  flush the chain into the out record and compose the 64-bit descriptor at out+0x30). Lessons:
  `dsra32`/`dsrl32` with sa = 0 are plain >> 32 shifts, not sext32 pairs (the ee.cpp cases are
  `rt >> (sh+32)` — the trace with register dumps settled it); a `bnel` delay slot that recomputes
  v0 makes both branch paths return the same value; and bc1f (rs=8, ft=0) is not a likely branch,
  so its delay slot always runs. Counts: 801 dispatched / 127 ported / 5 noentry / 7 stub /
  7 hard / 262 todo (91 ready).
- 2026-12-11: **Port queue log (commits 790–798):** 8 more ports through the autopilot plus one
  `hard`: `obj_record_list_build` (0x233CE0 — one obj_record_flush_build per list entry, the
  blez delay slot running on both paths); `block_645240_list_build` (0x23A2E0 — the main-loop
  handler 0 walk over block_645240_ptr with the a2 >= 0xCF gate); `block_list_relocate_build`
  (0x23A3E0 — relocate the 8-byte offset lists in place, then the build); the reset-or-tick
  siblings `block_2d3630_reset_tick` (0x2433E8 — the swl/swr pairs are two 4-byte stores, and
  the outer loop runs v1 = 0 then 1 because an addiu overwrites the caller s2) and
  `block_2d3c50_reset_tick` (0x243568); `keyframe_sample_rotate` (0x1A1570 — mode 0 and 6 share
  the speed_smooth jal because the beqz targets the jal itself, and the mode < 8 copy overwrites
  the rotation so only mode 0 keeps it); `speed_mode_countdown` (0x1B0EC0 — with gate bit 0x4000
  the bank index is gate & 0x3FFF because a b jumps straight to the jal so its delay-slot andi
  runs); and `flow_39ae40_fade_tick` (0x1FA858 — the five fade records at 0x39AE40, the cosf
  ramp, and the frame-300 gate on u32@0x35792C). **0x22B8D0 marked `hard`:** the printer's number
  formatter takes its width from the CALLER's v0 via a movz on the hex_digit_count jal's delay
  slot when the width byte >= 9 (delay-before-callee), a register the dispatch Ret/port never
  receives; probing settled that every put_byte writes its jal's delay-slot value (space / 0x2D /
  table char). Lesson recorded: a movz sitting in a jal's delay slot reads the PRE-call result
  register — probes placed on delay slots read stale values. Counts: 809 dispatched / 127 ported
  / 5 noentry / 7 stub / 8 hard / 253 todo (86 ready).
- 2026-12-11: **Port queue log (commits 799–801):** `flow_setup_1b33b20` (0x20CBE8 — the arr20
  record at 0x1B33B20 built from the block u32@0x1B33B18: header copies, the two early returns,
  the node-list search per source entry, and the (0x1869F, 0x30D3F] store gate; the not-found walk
  reads u32@0). **0x21B328 marked `hard`:** its mode 1/2 path stores f0 at rec+0x40 on the
  flow_f32_by_3c jal's delay slot, and no callee on the path writes f0, so that word is the
  caller's live f0 — not a function of the arguments, and the dispatch Frame gives ports no f0
  (the same shape as the existing 0x21D938 hard; a probe with a sentinel f0 settled that the
  stored value is not the callee's return). Also fixed an off-by-one in the flow_setup_1b33b20
  diff test (keys[] indexed with the inclusive r.range). Counts: 810 dispatched / 127 ported
  / 5 noentry / 7 stub / 9 hard / 251 todo (84 ready).
- 2026-12-15: **`head_aim_set_bone` (0x18B260) ported and dispatched**, the head-aim rig
  setter of head_aim.md §2: rot_z(pitch), rot_x(yaw) composed, quat_from_matrix of that and
  of the bone, slerp by s32@(0x357B28 + 4·slot) / 6.0, quat_matrix back into the bone.
  **Verified:** `t4r_diffharness <disc> head_aim_set_bone` passes 9000 samples / 0 mismatches
  on seeds 1, 2, 3 and 99. Lessons: v0 at return is not the state-table address the addiu at
  0x18B2C0 computes, it is what the last quad_scale inside quat_matrix moves through v0 (the
  mfc1 at 0x1D4DBC), i.e. the bits of the slerped quaternion's z; and the test inputs must stay
  in the game's domain (countdown 0..6, angles in [-pi, pi], matrix entries in [-1, 1])
  because quat_slerp is verified exact only for a blend in [0, 1]. **History note:** the whole
  J8.1 run (from 9f6de79, 2026-12-09, to this port) was squashed into one commit and
  force-pushed at Angelo's request (2026-12-15); its message lists every port and dispatch.
  Counts: 816 dispatched / 127 ported / 5 noentry / 7 stub / 9 hard / 245 todo (85 ready).
- 2026-12-15: **Review of the J8.1 work; the head-aim spine blocker fixed.** The open item
  "fight_frame_spine fails on long runs, first word 0x357B2C" (2026-12-09, above) was three
  misread branch-likely delay slots in `src/fight/headaim.cpp` (bltzl/bnel run their delay slot
  only when taken; the port treated them as unconditional):
  - the countdown 0x357B28+slot: unpaused it drops by 2, then the bltzl at 0x18B9C8 clamps only
    a negative value to 0 (the port always wrote 0);
  - the stage direction codes 0x357B40/0x357B58 (0x18C544) and the arm code 0x357B80
    (0x18BE58): a code of 3 or 4 is stored only while the stored code is below 3, as
    head_aim.md §3 already said (the port stored it always).
  Also fixed `sdk::rand_pick` (0x20E038): the three-operand mult overwrites $s0 (n) with the
  product, so the movn sign test and the +0x7FFF rounding act on the product, not on n (only
  negative n or products >= 2^31 differ). New `tools/diffharness/diff_round_leaves.cpp` gives
  diff tests to the ten table ports that had none (round_move_done, round_health_percent,
  round_result_code, round_tie_break, round_state3, round_match_over, round_time_totals,
  record_block, rig_list_append, sdk::rand_pick); it is what caught rand_pick.
  **Verified:** `fight_frame_spine` at 300 frames PASSES on all 19 fight captures in build/ref
  (before: 9 failed with 2–16 mismatched words). The 6 menu/loading captures trap, as expected:
  they are not fight frames. The branch-likely rule is already item 15 of
  `docs/dev/PORTING_CHECKLIST.md`; the head-aim port (J5, 2026-12-07) predates it.
- 2026-12-15: **`head_aim_set_bone2` (0x18B320) ported and dispatched** (the stage-2 setter, bone
  fp+0x240: rot_y_transpose_write(pitch), rot_z_compose by yaw and by pi/2, rot_y_compose by pi/2,
  then the same countdown blend as 0x18B260). **Verified:** `head_aim_set_bone2` 9000 samples /
  0 mismatches on seeds 1-3. Also: `fight_frame_spine` on mid_fight2 at 5000 frames PASSES.
- 2026-12-15: **Live run, first look (J8.1.3 criterion 3).** Headless command (Docker):
  `VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json SDL_VIDEODRIVER=offscreen
  SDL_AUDIODRIVER=dummy T4R_LIVE_DISPATCH=1 T4R_FIGHT_DEBUG=1 ./build/dev/t4r <iso> --screen fight
  --frames 420 --pad "200:right,...,400:right"`. The entrances run (states 0 -> 4); at frame 156
  (state 5, the spine goes live) the engine aborts with FormatError "read past end of buffer",
  thrown inside the port `transition_phase` (0x1A67B0) with a0 = 0: `FightState::init` builds
  stand-in fighters (null move record, no rig, no moveset), so the spine follows null pointers.
  **Blocker for criterion 3:** D18's real fighter init. The resource-slot handler 0x202D78
  (3068 bytes) is todo and waits on 22 todo callees; the setup tree holds 56 todo routines
  (~38 KB) in all (`port_queue.py`, entries 0). After it: `FightState` loads each fighter's
  records M-3 / M-2 / M (fighter_setup.md §2.5) and runs the setup through the ports.
- 2026-12-15: **Review, round 2: four more J8.1 port bugs, three weak tests; attract_demo
  passes 3000 frames.** `attract_demo` failed `fight_frame_spine` at frames 363, 425 and 1570.
  - 363: `flow_39ae40_fade_tick` (0x1FA858) passed t0 = 0x0FFF0FF0 to 0x1FA710; the original
    builds 0x0FFFFFF0 (lui 0x0FFF + ori 0xFFF0). Its test `diff_fade.cpp` compared one byte in
    four (a byte vector read at a 4-byte stride); the same in `diff_b20setup.cpp`. Both now
    compare words, and the fade test fails on the old constant.
  - 425: `ai_rand_1d1f08` (the 0x1D20EC tail of 0x1D1F08) returned 1 on AI+0x1C < 2; the bnez at
    0x1D2150 carries v0 = 0 in its delay slot, so it returns 0. The behaviour test never reached
    that tail; half its samples now lean to it (fails on the old code).
  - 1570: `ai_frame_decide` (0x1D0DD0): every gate exit also stores AI+0x40 = 0 (the delay slot
    of the b at 0x1D0E20, which the port called unreachable; ai.h already said so). The test
    never seeded AI+0x40; it does now (fails on the old code).
  - Found with the new `T4R_LEAF_DIFF` (docs/dev/DIFF_HARNESS.md) and a delta-debugging pass over
    `T4R_FRAME_LEAVES` (scratch script, build/ddmin.sh): the AI culprits sit under the table
    entry 0x1C3A08 but are called directly in C++, so excluding table entries alone does not
    isolate them.
  - **Verified:** all 955 diff tests PASS (parallel run, one process per test). `fight_frame_spine`
    at 3000 frames PASSES on 19 of the 20 fight captures. `tekken_force` traps at frame 308
    ("store into .text" at pc 0x1EC710, in fn 0x1EC6A8) **also with `T4R_FRAME_LEAVES=0`**, so
    it is the original running from that state under the harness stubs, not a port (open).

## 2026-12-09 — D19: GitHub Actions CI removed

- **Decision (Angelo, 2026-12-09):** the Actions budget is spent, so `.github/workflows/ci.yml` is
  deleted (D19 in the plan §7). Nothing else changes: the pre-commit hook still runs the code checker
  and the interpreter self-tests before every commit, and `docs/dev/TESTING.md` lists the disc-free
  commands to run by hand. `AGENTS.md`'s layout table drops the CI row.
- 2026-12-16: **The live engine from a capture; the live frontier; sound requests ported.**
  - New developer switches in `FightState` (src/scene/fight_state.cpp):
    - `T4R_FIGHT_SEED=<ee.bin>` starts the fight from a capture's whole EE RAM (the user's own save
      state, read at run time), a stand-in for D18's cold fighter init.
    - `T4R_OUTSIDE_LOG=1` prints, at exit, every routine the live frame called that has no port,
      with its call count.
    - Seeded and `T4R_LIVE_DISPATCH=1`, the engine runs the whole spine every frame, which ticks
      the round itself (0x19A3E8 → 0x1BE1D0). Before, the engine also called `round_tick`, so
      the round timer fell 2 per frame. The debug line reads the fighters through 0x2A9420.
  - **Verified:** `T4R_FIGHT_SEED=build/ref/mid_fight/ee.bin`, 300 frames headless: no abort, the
    timer falls 1 per frame. 29 routines reached no port, 6 of them ported but missing from the
    table: `reaction_yaw` 0x1A0D40, `reaction_follow` 0x1A0DE0, `speed_mode_schedule` 0x1B1048,
    `pose_eval` 0x1B2438, `req_condition` 0x1B5088, `fighter_view_probe` 0x1B9E50. They now have
    table entries (`fight_frame_spine` 600 frames PASS on mid_fight, attract_demo, stance_a).
  - The 23 left are the frontier, each hiding a todo subtree (sizes from build/subtree.py, a
    scratch script over port_queue.py). 0x224140 / 0x224758 / 0x2248A0 (sound requests) sit
    under most of them.
  - **Ported:** `sound_request_queue` 0x224140, `sound_request` 0x224758, `sound_play` 0x2248A0
    (sound.md §6.3). Diff tests `sound_request_queue`, `sound_request`, `sound_play`, each
    checked against deliberately broken ports (the type-3 search start, the divide's rounding).
    Spine 600 frames PASS on mid_fight, attract_demo, ko_match1, practice_mode.
- 2026-12-16: **The live input path is ported; movement waits on the root-motion step.**
  - **Ported:** the command matcher `input_command_match` 0x19DA48, the live tick
    `input_live_tick` 0x19F200, `input_fighter_tick` 0x197DD0 and `input_fighters_tick`
    0x197E18 (input.md, the three new sections). Each has a diff test, checked against
    deliberately broken ports. The live tick's test stubs its 26 callees on both sides with
    scripted results and compares the call log as well as RAM. Callees without a port go out
    through the dispatcher (`hook_call`). Spine 600 frames PASS on six captures.
  - The engine's `--pad` script takes holds: `A-B:button`.
  - **Verified:** seeded live run (mid_fight, right held): P1's input word `f+0x6D4` now follows
    the pad (`in=2000`).
  - The fighters still do not move. Found with the new spine switches `T4R_FRAME_STUB` /
    `T4R_FRAME_OWN` (DIFF_HARNESS.md): of the 24 routines the live frame calls without a port,
    only stubbing `0x197EE0` stops movement, and inside it only `0x1833D0`, the root-motion step
    (juggle_walls.md §1, the only writer of `f+0xE00`).
  - **Next:** port `0x1833D0` and its subtree: 18 todo routines, ~17 KB (`183170 183B88 184028
    1842F8 184D30 185168 1852E0 185320 1856B8 207B80 251940 251E30 253440 2538A0 2586A8 297FD0
    298CE0`).
- 2026-12-16: **The fighters move in the live engine (captured motion; input not yet wired to moves).**
  - **Ported** (root_motion.md §1–7, libm.md), each with a diff test checked against
    deliberately broken ports:
    - `fmodf` 0x297FD0 / 0x298CE0 and the ±π wrap 0x251940;
    - the re-level 0x185168 and the RAM-form frame decoder 0x185320;
    - the motion sampler 0x184D30 and its wrapper 0x1852E0;
    - the bank decoder 0x1856B8;
    - the root-motion step 0x1833D0 and both fighters' motion step 0x197EE0.
  - The last two are tested on the user's save states (T4R_FIGHT_STATE, skipped without it), with
    their unported callees run as the originals. All RAM below the stack is compared.
  - With `T4R_FRAME_STUB`, none of 0x1833D0's other callees (183170, 207B80, 251E30, 253440, …)
    changes the fighters' position over 60 frames of mid_fight. They write the pose and the
    skeleton, so they wait.
  - **Verified:** `build/live.sh mid_fight 120 "5-120:right"`, the seeded live engine with stand-ins
    for the outside. P1's x goes from −6086 to −6669 and z from −15560 to −16289 between frames 20
    and 100; P0 moves too. Before this, neither moved. Spine 600 frames PASS on six captures.
  - **But the pad is not driving it yet.** The same run with no input gives identical positions
    (`build/live.sh mid_fight 120 ""`). The fighters play out their captured moves; P1's input
    word follows the pad (`in=2000`), yet no new move is chosen from it. The move selection
    and transition path is among the remaining frontier routines. Find it with `T4R_FRAME_STUB`
    on a capture where P1 starts a move from input.
  - **Fixed:** the table read 5th+ arguments with `targ()`, which is 0 when a port calls a port.
    In the PS2 EABI, a4..a7 are t0..t3, so every entry now reads `arg(4 + i)`.
  - **Fixed:** the harness clears HLE hooks before each test. `input_live_tick` left hooks
    capturing its locals, and a later test crashed on them.
  - The harness filter takes comma-separated substrings.
  - **Next:** the remaining frontier of the live frame (28 routines). For hits: 1A4DE0, 1A6DC0,
    1C2B08. The AI decider 253FF0 (2400 calls). The pose/skeleton writers 183170, 182B08, 193800,
    207B80, so the fighters animate as well as move.
- 2026-12-16: **The pad drives the fighter: walk and attack from input in the live engine.**
  - The previous entry's "no new move is chosen" was the capture, not the port. In mid_fight both fighters
    sit in a long shared move (ids 0x419/0x418, frame 140+), which the original also does not leave on
    input. **Verified** with the new spine switches `T4R_FRAME_PAD` / `T4R_FRAME_TRACE`
    (DIFF_HARNESS.md): on mid_fight, square held for 30 frames changes nothing in the original either.
  - **Verified** on practice_mode (P0 standing, move 0x8001): in the original, square held queues move
    0x102 at frame 0 and plays it from frame 1, and right held queues 0x7E (walk forward). The port
    matches the original exactly (`T4R_FRAME_PAD=80` / `2000`, 20 frames, 0 mismatches).
  - **Verified** in the live engine with stand-ins for the remaining frontier:
    `build/live.sh practice_mode 60 "5-60:right"`: P0's x goes 6075 -> 4912 (walk). With
    `"5-60:square"`, P0 lunges to 5626 and settles. With no input, P0 stays at 6075.
  - **Next:** a hit that connects: a capture with the fighters in range, then the hit frontier
    (1A4DE0, 1A6DC0, 1C2B08).
- 2026-12-16: **A hit connects in the live engine, and the fighters on screen follow the fight core.**
  - **Ported:**
    - the contact phase's hit-test driver 0x1A6DC0 and damage driver 0x1A6CA0, the per-fighter damage
      step 0x1A5DA8 and its hit effects 0x1A4510 (contact.md);
    - the movement phase's fighter step 0x1B0C00 and the attachment triggers 0x1B94E8 (attachments.md);
    - the pose drivers 0x183170 (skeleton evaluation) and 0x182B08 (node world matrices)
      (pose_drivers.md).
  - Each has a diff test on the user's save states (diff_contact.cpp), checked against deliberately
    broken ports. `contact_hit_pairs` compares the driver's `hit_confirm` call log, because at a frame
    boundary there are no live hit/hurt boxes for a RAM comparison to see.
  - **Found** by bisecting the live stand-ins with `T4R_FRAME_OWN` + `T4R_FRAME_STUB` on the walk-in
    punch (`build/hitcheck.sh`, scratch):
    - the stand-in for 0x1B0C00 also skipped its ported child 0x1AF168 (the hitbox count and guard
      mask);
    - with the pose drivers stubbed, the bones never move, so the fist's hitbox never reaches P1.
  - **Fixed:** 0x24E268 (the move request record) hands on 0x2C stack bytes it never writes. It joins
    the frame test's stale-padding list (frame_spine.md §4.1).
  - **New spine switches:** `T4R_FRAME_PAD` (pad schedule `raw0[,raw1]@a-b;...`) and `T4R_FRAME_TRACE`
    (DIFF_HARNESS.md).
  - **Verified:**
    - Spine: 600 frames PASS on mid_fight, attract_demo, ko_match1, practice_mode, survival, stance_a,
      mid_fight2, mid_swing, and 300 frames of practice_mode with `T4R_FRAME_PAD="2000@0-35;80@36-39"`
      (the hit at frame 46).
    - Live: `build/live.sh practice_mode 80 '1-36:right,37-40:square'`. P1's health drops 10813440 →
      10485760 at frame 48, the original's damage, and P1 is knocked back.
  - **Renderer:** with `T4R_FIGHT_SEED` + `T4R_LIVE_DISPATCH`, the fight screen takes the seed's stage,
    character files and camera slot 0. It skins both fighters every frame from the live RAM's bones
    (`S_k = B_k^-1 · W_k`, character_render.md §2.1). **Verified** by screenshots of that run
    (`--shot`, frames 2 / 44 / 52): Kazuya walks in, punches, and Law reels back.
  - Still stand-ins (36 routines): the AI decider 253FF0, the camera, sound and effects (0x23C178
    family), the skeleton's 183B88 / 1842F8 / 2586A8 / 251E30 / 18D9E0 / 18E1E0, 1A57E0 (stubbing it
    alone changes the fighters' positions; **inferred** to be the body push between them), 1A4DE0, 1C2B08 and
    others.
  - **Next:** 1A57E0 (body push), then the skeleton callees, so poses match the original exactly; then the
    AI (253FF0) so the CPU fights back.
- 2026-12-16: **The body push is ported; the CPU already fights back live.**
  - **Ported:** the body push driver 0x1A57E0 and its sphere solver 0x1BF318 (body_push.md). The driver
    skips only when *both* fighters have `+0x25E` set (the first reading, "either", was caught by the
    diff test).
  - **Verified:** diff tests `body_push_solver` (400 random states) and `body_push` (300) on
    practice_mode. Seven deliberate breakages are caught, the quarter-turn boundary only after the
    randomiser aligned the roots. Spine: 600 frames PASS on the eight captures, and 300 on the
    practice_mode punch.
  - **Corrected:** 0x253FF0 is not the CPU opponent. It is controller type 2 (`f+0x19D == 2`), the
    roster's 20 extras (the stage's background characters, **inferred**), through
    `0x253FD0(port)`. P0/P1 are type 0 (pad) and 1 (CPU), and type 1 already runs the ported AI
    (0x1C3940, ai.md). **Verified** live: `build/live.sh survival 300 "1-2:right"`, no input after
    frame 2: P1 walks in and hits P0 at frame 41 (12111052 → 11652300).
  - The save-state runner of the diff tests moved to tools/diffharness/state_run.{h,cpp}.
- 2026-12-16: **The skeleton's node writers are ported; sinf/cosf now cover the whole float range.**
  - **Ported** (skeleton_steps.md):
    - the extra nodes 0x183B88;
    - the hands 0x1842F8 and their quaternion cache 0x184028;
    - the costume nodes 0x2586A8 (character 0x12's switch, the fade of character 4);
    - the limb solve 0x251E30;
    - euler_matrix 0x18D9E0, now in the table.
  - **New global: `fight::vu0_vf9()`.** It models the one VU0 register that euler_matrix reads before
    writing (§1). Only 0x18D9E0 and 0x1D57C0 write it among the pose routines. The diff tests seed it
    from the interpreter.
  - **acosf's error path** (0x297CA8, `sdk::acosf_errno`): for 1 < |x| it sets errno = 33 and returns
    +0. The limb solve's dot products do round past 1.
  - **Payne-Hanek** (0x2995A0, with scalbnf 0x29A3C8, floorf 0x29A2B8 and copysignf 0x29A528) is
    ported (sdk_libm.md "Large arguments"). The fight core does reach it:
    - on tekken_force with the blend on, the limb solve's acos sum saturates to 0x7FFFFFFF;
    - quat_axis halves that and calls sinf/cosf with 0x7F7FFFFF.
    Found by comparing a limb solve run step by step against the original (scratch probe). Its two
    tables are computed from pi and checked against the ROM.
  - **Harness:** a declining table entry now runs the original in the frame test
    (`Ee::hle_fall_through`). Before, it was a fatal trap. 0x18D9E0 declines scratchpad pointers:
    the unported 0x18E1E0 keeps its work block at 0x70000000.
  - **Verified:**
    - Diff tests extra_nodes, hand_quats, hands, costume_nodes, limb_solve, skeleton_eval and the new
      skeleton_eval_blend PASS on practice_mode, mid_fight2 and tekken_force.
    - sdk_rem_pio2f, sdk_sinf, sdk_cosf (with the new large-argument band), sdk_scalbnf, sdk_floorf,
      sdk_payne_hanek_tables and sdk_acosf_errno PASS.
    - Mutation checks:
      - 9 of the skeleton steps' mutants are caught (three only after the randomisers gained the
        59/60, epsilon and 0x44C boundaries);
      - 6 of the kernel's 10 are caught; the other 4 are equivalent on the EE (they round to 0 or
        cannot be reached).
    - Spine: 600 frames PASS on the eight captures, and 300 frames on the practice_mode punch.
    - Live (`build/live.sh survival 300 "1-2:right"`): 28 stand-ins remain, down from 33.
  - **Next:** 0x18E1E0 (7 KB, called from world_matrices; it works in a scratchpad block of 0x150 bytes from
    0x2320E0), 0x193800, 0x1B11E0, 0x1C2B08, the extras' controller 0x253FF0 / 0x255B38 / 0x253440,
    and the camera (0x2259D0, 0x226370, 0x207B80).
- 2026-12-16: **The secondary chains are ported** (chains.md).
  - **Ported:** 0x18E1E0, the step that world_matrices runs for each fighter's free-hanging nodes
    (swing with gravity, damping, stiffness and wind; the floor; sphere, segment and cylinder
    collision shapes; angle limits), and its helper 0x18DE68. Hair and cloth are **inferred**.
  - **Work block:** the original keeps it in the scratchpad (0x70000050, from the allocator 0x2320E0).
    Nothing outside the call reads it, so the port keeps it in its own frame. It still calls the
    allocator for the scratchpad header writes, which makes 0x2320E0 a live stand-in in place of
    0x18E1E0 (28 stand-ins either way).
  - **Verified:**
    - Diff tests `chain_limits` and `chains` PASS on practice_mode, mid_fight2 and tekken_force.
    - Mutations: 13 caught; 3 not distinguished, inferred equivalent (chains.md §7).
    - Spine PASS: 600 frames on the eight captures; 300 on the punch and on tekken_force.
    - Full suite: all 993 disc diff tests PASS (practice_mode state, one process per test; the
      runner is the scratch script build/suite_par.sh). The 34 interpreter self-tests PASS.
  - **Next:** 0x193800 (15.7 KB with 0x18FD30), 0x1B11E0, 0x1C2B08 and the effects chain, the extras'
    controller 0x253FF0 / 0x255B38 / 0x253440, and the camera (0x2259D0, 0x226370, 0x207B80).
- 2026-12-16: **J8.5 started: how the select screen draws is now known** (menus.md §9).
  - **Screenshots:** new shots of the live engine are in `build/shots/1216/` (fight, and the
    title, menu and select screens). Compared with the captures, the front end still uses our own
    layouts: no 3D panels, banner, countdown or MODE SELECT list.
  - **Menu frames run in the interpreter:** a whole select-screen frame runs from the
    `character_select` capture. It needs the DIFF_HARNESS.md whole-frame stubs plus `227568=0` (a wait
    on the CD/IOP reply word) and `28A910=0` (`sceGsSyncPath`).
  - **Verified:**
    - The screen code fills queues of finished screen-space quads; the `2DL` blocks are not read per
      frame.
    - The grid comes from the quad push 0x1F2B60: queue `buffer_table_get(0x86)`, count at 0x3568C8,
      at most 48 records; each texture entry points at a TIM2 picture header.
    - Drawing the capture's 40 queued quads from their TIM2 pictures reproduces the original's grid.
  - **Next:**
    - Map the other pushes (0x1F2430 and 0x1F2500, and their queues) and the renderer 0x250438.
    - Port the select driver 0x1F7288's tree with diff tests (the queue contents are the output to
      compare).
    - Give the engine a renderer for the queues.
    - Then do the same for the main menu (0x1E0AA0), the title (0x1E1208), options and VS/loading.
- 2026-12-16: **J8.1: the rig floor frame 0x193800 is ported.**
  - **Ported:** `0x193800` (src/fight/rig_frame.cpp, docs/specs/rig_frame.md): it stands an
    orthonormal frame on the stage floor from the three global points at 0x2D1A80/90/A0, hands the
    frame and its rigid inverse to the rig builder `0x18FD30` through its stack frame, and runs the
    bone copy table at `u32 s1+0x14`. The builder (15 KB, a leaf) stays an outside call through the
    hook — its own port is the follow-up (its listing is decoded in build/fn_18fd30.txt).
  - **Facts worth keeping:** the demo gate is bit 21+s0 of `u32@0x3579E0` (`lui $a0, 0x20` — not
    0x20000000); the MAC guard tests bit 6 of the VU0 MAC flags (the y lane's underflow flag of the
    last `vopmsub`, the cross product's y) and flips the frame with `vsub.xyz $vf0, $v` — that is
    0 − v, not a sign flip, so zero lanes keep their sign (the frame's −0 vs +0 is what proved it);
    `cfc2 $vi17` is the MAC register, not clip.
  - **Verified:** the diff tests `rig_frame` / `rig_frame_tail` compare the RAM below the stack and
    the 0x80-byte frame region — the builder feeds on the frame only through VU0 flags, so a
    RAM-only comparison is blind to the frame math (three mutants slipped through until the frame
    was compared). PASS on practice_mode, mid_fight2, survival, tekken_force, team_battle and
    ko_final_round_match2. Mutation runs: eleven mutants caught (neg3 sign flip, wrong demo mask,
    cross operand order, MAC guard removed and inverted, frame row swapped, a floor store dropped,
    len2 dropping a lane, the tail loop shortened, both tail-half swaps). `fight_frame_spine` 600
    frames on every capture; the full suite 1016/1016.
  - **Next:** port `0x18FD30` (the rig builder) with its own spec and diff test.
- 2026-12-16: **J8.5: the fight HUD and the select screen are drawn from the game's own lists.**
  - **Ported** (each with a save-state diff test):
    - The HUD fill 0x1F1628 and its children (hud.md §3.6).
    - The HUD driver 0x1EB758 and its whole text side (hud.md §5.1): the top line 0x1EB5A8, 0x1EB188,
      the kind selectors, the label, stage/time, credit, rank, WINS and score drawers, the time-out
      percentages 0x1EADD8, and the WINS counter sprites 0x1F2100 / 0x1F0940.
    - The formatted printer 0x22BAF8 and its number helpers (text.md §3).
    - The front end's pushes 0x1F2B60, 0x1F2500 and 0x1F2430 (menus.md §9.1).
  - **The harness:** `run_state` now also compares the return value (v0, or f0) of ports that
    return one. Before, it compared RAM only, so selectors that only return a code were untested.
    `run_state_f` passes float arguments.
  - **The app:**
    - In the live fight (`T4R_FIGHT_SEED` + `T4R_LIVE_DISPATCH`), `src/scene/hud_lists.cpp` draws the
      HUD lists 0x49 / 0x4B / 0x4A with the GS rules of hud.md §4.
    - The printer's text records are collected at 0x22B6A0 and drawn additively (text.md §5.1,
      **inferred** from the capture's pixels).
    - `--screen front` with `T4R_MENU_SEED=<ee.bin>` draws a capture's seven front-end lists.
    - The hand-built HUD (unseeded runs) shows the timer with two digits and draws the top line at
      x 21 as minutes:seconds:hundredths.
  - **Verified:**
    - Screenshots against survival and ko_match1: the HUD strip (WINS:0 / SURVIVAL, bars, timer box,
      plates, pips, `STAGE  1  00:27:38`) matches the original.
    - The character_select capture's lists reproduce the screenshot's banner, big portrait, grid, 1P
      marker, plate and floor.
    - Diff tests PASS on practice_mode, survival, ko_match1 and tekken_force (HUD); on
      character_select, main_menu and survival (pushes).
    - Mutation runs, against the port table actually in use: every printer, fill, HUD-text and
      front-push mutant is caught (35 on the text and front side), except the equivalent ones
      (`s < 0x21` against `0x20`, `pw < 9` against `8`, `w != 0 &&`, `rank < 0x15` against `0x14`).
      Three text mutants survived until the randomiser drove the gates they hide behind: u32 0x2AC868
      (read by 0x19AAA8) and bit 0 of u32 0x357838 (read by 0x1BE4B0(0)).
    - The full suite: 1016/1016 PASS (`build/suite_par.sh 10`, practice_mode).
  - **Still missing:** the practice `DAMAGE` line (not in the text queue: another draw path), the
    select screen's background and countdown (0x1EFBB0, drawn immediately), the attract pieces
    0x1FA858 / 0x1FA9E0, and the select driver 0x1F7288's tree. That tree is about 16 KB, so the
    lists are shown from a capture only for now.
  - **Next:** port 0x1F7288's children one by one, with diff tests on character_select (start with the
    grid 0x1F42C8 and its helpers 0x1E30B8 / 0x1F22B0), then run the select screen live in the app.
- 2026-12-16: **J8.5: the select driver's helpers are ported** (menus.md §9.2).
  - **Ported:** 0x1F2830 and 0x1F2360 (the list 0x83 / 0x7B pushes), 0x1F3AF0, 0x1F3BE8, 0x1F21B8,
    0x1F22A8, 0x1F22B0, 0x1E2FC0, 0x1E2F50, 0x1E2DA0 (it returns its callee's v0), 0x1E30B8,
    0x1E4FD8, 0x1E4FE8, the select record getters 0x1E50D0..0x1E5220, 0x1E50F0, 0x1E9EE8, 0x1F7A50,
    0x1FEA00/10/20, 0x24F0D8/F0/108/120/148, 0x250C78, and the VU0 matrix helpers 0x1D5A20,
    0x1D5D40, 0x1D5D90.
  - **Verified:** the diff tests front_quad83_push, front_sprite7b_push, select_portrait_quad,
    select_seen, select_tables, select_record, select_small_writes and select_matrices PASS on
    character_select and practice_mode. Mutation runs have not been done yet.
  - **Harness bug found, not yet fixed:** `run_state_f` (tools/diffharness/state_run.cpp:56) sets
    `ctx.iterations = min(ctx.iterations, iters)`. In a test with several run_state calls, every
    later call is then capped at the smallest earlier count (select_small_writes ran 10 iterations
    per routine). Fix: use a local count. Then rerun the full suite, because existing multi-call
    tests (hud_codes, hud_credit, ...) become stronger and may expose failures.
  - **Next:** fix the cap and run the suite, do the mutation runs on select_draw.cpp, then port the
    driver's big children: 0x1F42C8 (grid), 0x1F3C28, 0x1F4888, 0x1F5228 (with 0x1F4DA8), 0x1F57C8,
    0x1F5B30 (with 0x1F3170 and 0x1F3470), 0x1F6800 (with 0x1EFBB0), 0x1F6A40, 0x1F3970 (with
    0x1F2360), and the driver 0x1F7288.
- 2026-12-16: **J8.5: the select screen's grid, portrait panels and cursors are ported** (menus.md §9.3–9.5).
  - **Harness fix:** `run_state_f` no longer lowers `ctx.iterations` for the rest of a test; each call
    has its own cap. The full suite with the fix: 1023/1024 PASS (`docker/dev.sh sh -c
    'build/suite_par.sh 10'`). The one failure was `fight_dispatch_table`: 0x24F148 is a real-result
    port missing from `kFloatResults` (src/fight/dispatch.cpp). It is fixed, and the test PASSes on
    the current build (968 ports).
  - **Ported:**
    - 0x1F42C8, the 4×5 grid: the per-cell reveal / highlight / fade states, the frame tile and the
      portrait per cell.
    - 0x1F3C28, the two big portrait panels: the picture from the player's state, the slide-in, the
      swap cross-fade and the slide-out.
    - 0x1F4888, the cursors and their 1P / 2P / decided markers.
  - **Verified:**
    - The diff tests select_grid, select_panels and select_cursors PASS on character_select and
      practice_mode.
    - Mutations: grid 17 of 18 caught (the miss is equivalent: `state − 1` where the state is 4);
      panels 19 of 19; cursors 12 of 13 (the miss is equivalent: the marker's z and w go to
      stack scratch).
    - Several survivors were fixed by randomising the RAM tables the code reads: cell ids, unlock
      routines, picture numbers and colour bytes.
  - **Then the name plates (§9.6–9.7):**
    - 0x1F4DA8: one plate, six frame bands plus the name, the stripe and the shadow.
    - 0x1F5228: the plate states (shown, swap turn, fade-out).
    - 0x1F2E70: the list-0x80 quad push.
    - Diff tests select_name_plate, select_name_plates and front_quad80_push PASS on both captures.
    - Mutations: plate 16/16, driver 25/25, push 3/3.
    - Trap (my own mutation runner): `mut.py` replaces the first match. Two lines here also appear in
      earlier ports, so the first runs mutated the wrong function. Mutate with enough context to be unique.
  - **Then 0x1F57C8 (§9.8):** the three header sprites, which fade in on flag 1 and out on 0x200. The diff
    test select_headers PASSes on both captures; mutations 17/18 (the miss is equivalent: it multiplies
    by a `full` that is exactly 1.0 for k ≠ 0).
  - **Then the stage panel 0x1F5B30 (§9.10)** and its list-0x89 pushes 0x1F3170 / 0x1F3470 (§9.9):
    - Diff tests select_stage_panel (with a focused run on the wipe's start) and front_quad89_push PASS
      on both captures.
    - Mutations: panel 40/42 (both misses equivalent: `v > −1` against `v > 0`, and the `id < 0x11`
      clamp to 0x10); pushes 8/8.
    - Odd fact, kept as found: 0x1F3470 with flags & 0x10 divides `a`, not `c`, for the lower v.
  - **Then the select timer (§9.11):**
    - 0x1F6800: its states.
    - 0x1EFBB0: two seconds digits plus their dimmed reflections.
    - 0x1EF7F0: one glyph written as a 22-word GS packet.
    - The packet buffer pointer is an uncached mirror (0x21Cxxxxx), so the port writes through the
      address masked to 0x01FFFFFF.
    - The diff test select_timer PASSes on both captures; mutations 25/25.
  - **Then 0x1F6A40 and 0x1F3970 (§9.12):** the level fade and the bar that slides out. The diff test
    select_fades PASSes on both captures; mutations 16/16.
  - **Then the driver 0x1F7288 (§9.13).** The select screen's whole draw is now ported.
    - The diff test select_draw runs every child through the ports, on both captures: PASS.
    - Mutations 11/12. The miss is equivalent: it ORs 0x600 into F before or after `0x250C78`, and that
      call never touches F.
    - Full suite on the rebuilt build/dev: 1036/1036 PASS (`docker/dev.sh sh -c 'build/suite_par.sh 10'`).
    - **Next:** the select state's frame routine 0x1E4A68, the driver's only caller, still has about 35
      unported children:
      - the input / choice logic 0x1F6B88 (1792 B) and helpers 0x1F7410, 0x1F74D8, 0x1F7538, 0x1F7670;
      - the 0x1FE3C8..0x1FE668 group and 0x1E36B8, 0x1E4680, 0x1E47A0, 0x1E48A0;
      - camera and model routines (0x221DD0, 0x224B58, 0x224C60, 0x225348..0x225418, 0x26BD18) that
        overlap Qwen's camera work (branch `qwen/rig-camera`); check that branch before porting them.
      Only after those can the select screen run live from its own state.
  - **Then (same day):**
    - 0x1E2FA0's table entry resolved to the wrong `file_char_id` overload: it returned 0x1E2FF8's +4
      word instead of the s16 at +0. Fixed by renaming the other overload `file_entry_word4`.
      round.cpp's dispatched calls were affected too.
    - The unlock checks are ported (§9.14).
    - `--screen front` with `T4R_MENU_RUN=1` runs the ported select draw from a capture; frames go to
      `T4R_FRAME_DIR`. Output: build/shots/select_entrance.gif. Its last frame matches the capture's
      layout.
    - Missing against the original: the countdown (GS packets the renderer does not draw yet), the
      smoky backdrop and the glow.
    - Full suite after the fix: 1037/1037 PASS.
  - **2026-12-17:**
    - The select timer's digits now draw. They are direct GS packets, not list entries. The new drawer is
      src/scene/gs_sprites.*; the GS facts are in menus.md §9.11.
    - The static character_select view shows the original's "27" in place (build/shots/sel_static.png).
      The run counts down from 45 (build/shots/select_entrance.gif).
    - Still missing: the smoky backdrop and the glow. Lead for the backdrop (inferred, from the recomp
      project's notes): the select screen builds its 3D projection once per screen, at 0x1F706C.
    - external-tools/Tekken4NativeRecomp (gitignored; Angelo, 2026-12-17: use it from now on) is a static
      recompilation of the PAL build, Apache-2.0. Its repository holds no game code.
      - Useful as a source of facts: its notes name addresses that match ours, such as 0x1F2320, 0x1EF7F0's
        neighbours and 0x292BD0.
      - Its GS renderer IronGS (Apache-2.0, a submodule not checked out) is the reference for pixel-exact
        work.
      - The IronGS submodule cannot be fetched: its GitHub repository is gone or private. Its base, CoreGS
        (moesuito/coregs @ 7b9a763, Apache-2.0), is cloned in external-tools/coregs. CoreGS's CPU
        reference (src/cpuref, src/pixel) gives the GS integer rules that gs_sprites now follows.
        Against the original, the mean absolute difference in the digit box went from 11.29 to 11.10.
        The rest is the missing backdrop and glow.
      - Never copy generated code from it. Copying its own code needs a THIRD-PARTY-NOTICES row and
        Angelo's OK on the licence.
  - **2026-12-17, backdrop and glow (menus.md §9.15):**
    - The select screen's smoky backdrop and its glow are one thing: a looping 240×176 IPU video, file 0x8A
      in mode 6. The title screen (mode 1) has its own, file 0x77 at 640×448: it holds the whole TEKKEN 4 logo.
    - It is drawn by 0x1FEA70 from main-loop step 5 (0x250988), before the front lists: one opaque bilinear
      sprite scaled by G (0x2AA, ×2.664) and modulated by the level fade L.
    - The frames are intra-only MPEG-2 macroblocks that the IPU's IDEC decodes. That needs a small decoder,
      not the full MPEG-2 FMV decoder of D14 / J6.5, which stays open.
    - New code:
      - src/video/ipu_idec.*: IDEC written from ISO/IEC 13818-2.
      - src/scene/backdrop.*: the player and the draw.
      - gs_sprites: the shared GS sprite rules; it now also draws RGBA textures.
    - Verified: the diff test ipu_idec decodes the capture's current frame and compares it with the IPU's
      own output buffer in the same RAM. character_select and title_press_start (the title's video) both pass with worst channel
      difference 4; 43% and 47% of pixels are exact.
      - The colour conversion is BT.601 in /128 fixed point with the luma term saturated at 0 (inferred,
        chosen across both captures).
      - The rest is the IPU's own integer IDCT, which is not reproduced.
      - Mutants on the tables, scans, DC path, quantiser and Cb/Cr order are caught. Mismatch control and
        ±2/128 coefficients are below the IDCT noise.
    - Against the original's screenshot (build/shots/sel_static.png), the whole frame's mean absolute
      difference went from 47.54 to 7.89. build/shots/select_entrance.gif shows the run.
    - Full suite after these changes: 1038/1038 PASS (2026-12-17).
  - **2026-12-17, the main menu (docs/specs/layout2d.md):**
    - The menus' 2D layout engine is mapped and ported. The ported pieces:
      - camera and matrices: 0x235610, 0x2356F0;
      - the object draw 0x236018 for types 0..2 and ≥ 11, projections 0..2, with its register writes and
        picture upload;
      - the menu frame 0x24CC60, the panels 0x24CDE8, the main menu 0x27D310 and each entry's preview
        0x27C550;
      - the help text: the reveal 0x248758, 0x22B258 and the word-wrapping box 0x234710.
    - New code:
      - src/fight/layout2d.*: the ports. They emit a GS command stream through `layout_set_sink`.
      - src/scene/layout_raster.*: rasterizes that stream (textures, alpha test and blend, z test).
      - tools/diffharness/diff_layout2d.cpp: compares the port's register writes and sprites with probes in
        the original's GS setters, plus the RAM.
    - Verified:
      - layout_* pass on main_menu, options_menu and title_press_start;
      - every listed mutant is caught (spec §6);
      - the main menu test was first passing vacuously: its dispatch entry was out of order, so the
        original ran in the port's place. diff_dispatch's sort check catches that.
    - `--screen front` on the main_menu capture now draws the whole screen: frame, list, cursor bar, preview
      picture and help box (build/shots/front_main_menu.png). The mean absolute difference against the
      original is 9.74 (20.72 without the preview).
    - What is left:
      - glyph spacing inside a line ("Pl ay") comes from the host TextPrinter, not from the layout;
      - the other mode-2 routines: 0x27D8B0, 0x27D000, 0x2723C8 and the entry 0x27FDE8;
      - the options menu (mode 3, via 0x273788);
      - running the menu live with input.
    - Full suite on practice_mode: 1045/1045 PASS (2026-12-17). On a menu capture the fight tests trap, as
      before: they need fighters. hud_fill's setup divided by zero there (`range(1, 0)`), which killed the
      whole run. It is now guarded.
  - **Superseded list (kept):** 0x1F6800 (with 0x1EFBB0, the
    countdown), 0x1F6A40, 0x1F3970, then the driver 0x1F7288. After that, run the select screen live
    from its own state.
- 2026-12-16: **J8.1: the rig builder 0x18FD30 is ported** (branch `qwen/rig-camera`).
  - **Ported:** `0x18FD30` (src/fight/rig_builder.cpp, docs/specs/rig_builder.md): the 15.7 KB
    bone builder rig_frame 0x193800 calls through the dispatch table, now registered at
    `P(0x18FD30)`. Stage 1 loads the block's lists and the frame matrices into VU0 (vf4..15);
    the kind handlers kind0..3 (0x18FEFC/0x190380/0x1909EC/0x1910F8) pull each bone onto the
    segment between it and its offset (short/long plane-sphere cases, the `100·|d|²/|p|²` blend,
    the signed-zero blend start); stage 4 (0x1915EC) is the camera stage — the list-2 pull-out,
    the two pair lists, the clone handlers clone0..3 (0x191CB8/0x192144/0x1927B0/0x192EBC,
    instruction-for-instruction copies of kind0..3 with the renames of spec §6b), the pair loop
    0x193408 and the settle loop 0x193540; the tail (0x1935A4) runs the director chain and
    normalises the `+0x10` quads.
  - **The harness:** new diff test `rig_builder` (tools/diffharness/diff_rig_builder.cpp): it
    synthesises a frame matrix and its rigid inverse at RAM 0x1F00000, points the fighter rig
    blocks at them, randomises the skip flag, the fb floats, the global 0x3557F4 and the camera
    quad, and compares all RAM the builder writes.
  - **Bug the spine caught — worth remembering:** the kind0 short case's blend complement
    `f0 = f13 − sqrt(t)` (`sub.s` 0x1900F4 + `qmtc2` 0x1900FC) was missing from the port, so the
    blend reused the stale `vf1` broadcast (±0) and the bone landed at the segment end instead of
    the blended point. The capture diff tests never fire that branch (`100·|p·t|² < |closest|²`
    is false in the initial states); `fight_frame_spine` survival frame 14 caught it once the
    state had evolved. The spec now records the rule: every `vaddax`/`vmaddx` blend pair has its
    own `mfc1`+`qmtc2` immediately before it; `vf1` carries nothing across a blend pair.
  - **Verified:** the `rig_builder` diff test PASSes on practice_mode, survival and mid_fight2
    (30 samples, seeds 1/2/3/7) and on a mid-fight state dumped from survival frame 14 (the
    repro above, 5461 mismatching words before the fix). Mutation runs: 15/15 mutants killed
    (settle flag/offset/stores, clone0 threshold and sphere discriminant, the 0x191E9C `vmulx`,
    the dot operand pairing, the loop count, the moved-flag OR, the tail rsqrt and stride, the
    pair delay slot, and the blend-complement drop — the last one only on the frame-14 state).
    `fight_frame_spine` 600 frames PASS on all nine captures with the builder ported; the full
    suite 1017/1017 (`build/suite_par.sh 10`).
  - **Tooling note:** `docker/common.sh` now appends `$EXTRA_MOUNTS` to the container's arguments
    (empty by default). In a linked worktree, run the hook and the tree checks with
    `EXTRA_MOUNTS="-v <main-repo>/.git:<same path>:ro"` so `check_tree.py` sees the gitdir.
  - **Next:** the camera routines (0x2259D0, 0x226370, 0x207B80, the directors 0x21D770/0x21D938).
- 2026-12-17: **J8.1: the anim-cmd / reaction / end-pose trio is ported** (branch `qwen/rig-camera`).
  - **Ported** (src/fight/frame.cpp, docs/specs/anim_cmd.md), all registered in the dispatch table:
    - `0x2259D0` `anim_cmd_step(f, other, flag)` — the animation command processor of the hit-phase
      tail: gates A/B, the ≤3-command u16 stream through the `0x31CB10` jump table (cases 1–8), the
      reaction-record write in mode 9, the impact-sound block, the two tail rand blocks and the
      idle-sound/bone-count tail with the `f+0xF00` decrement.
    - `0x226370` `reaction_step(a0, a1)` — the mode-9 reaction processor: drains the `0x1CCA948`
      queue pairs, replays the queued ids over the impact-sound block, runs `0x2259D0(f, other, 1)`
      for state-6 fighters, clears the queues.
    - `0x207B80` `end_pose_apply(id, quad)` — the render-side end-pose apply: the rsqrt/div weight
      passes over the `A` records, the per-`fp` bone weighting and the two-quad blend (the second
      quad scales `bone + 0x10` — the `0x208148` delay slot), the `0x1B21870/0x1B21890/0x1B21850`
      overrides, then `0x207630(id, quad, 2)`.
    The unported callees `0x2256B0` (move queue) and `0x2254F8` run through the ports' `call` hook;
    every other callee is dispatched.
  - **The harness:** new diff tests `anim_cmd_step`, `reaction_step`, `end_pose_apply`
    (tools/diffharness/diff_anim_cmd.cpp): they randomise the fighter fields, the command stream,
    the reaction queues, the end-pose block and the mode on the capture state, run the original in
    the interpreter and the port side by side, and compare all RAM. The unported callees run as
    originals nested in the interpreter on both sides.
  - **Decoded along the way** (spec §1/§2/§5): `0x226DE0(i) = 0x31CC00 + 0x28·i`; the `0x225F70`
    delay slot zeroes the stream cursor, so the tail's `s5 = s3` handoffs are 0 unless a move was
    queued; the tail gate is `f+0x4C = 6` or `= 0` with `u32@(u32 f+0xF08 + 0x170) ≠ 0x63`, and the
    `0x35601C & 3` check is a global read only behind that gate; case 2 ends with `f+0xF00 =
    s16(r+0x14)` (no sound) and case 3 moves with `a2 = 2`; the end-pose `fp` counts are inline u16
    at `B+0x18/0x1A/0x1C` (the `0x207F1C` delay slot reloads `B+0x18`); the `f4 = 0` passes of both
    weight loops are only reachable with count ≤ 0 — the PS2 FPU saturates, so no `rsqrt` result is
    ever 0 (verified by fuzzing: the branch fires only with n = 0).
  - **Verified:**
    - `anim_cmd_step` PASS 2000 samples 0 mismatches; `reaction_step` PASS 2000 samples
      0 mismatches; `end_pose_apply` PASS 1810 samples 0 mismatches (89 iterations skipped, the
      original trapped on fuzzed states).
    - Mutation runs (build/mutate_cam2.py): 19/19 mutants killed. One mutant (the `1.0/float(n)`
      divisor of the `0x207CAC` zero pass) was dropped as provably equivalent — that pass only runs
      with `n ≤ 0`, where it writes nothing.
    - `fight_frame_spine` 600 frames PASS on all nine captures; the full suite 1022/1022
      (`build/suite_par.sh 10`); `check_tree` 0 findings and `check_program_code` clean.
    - Live: survival 300 frames `1-2:right` renders the fight (build/shots/qwen_task2_survival.png
      — timer 59→54, both fighters, HUD); `0x2256B0` fired once through the hook.
  - **Interpreter note:** R5900 LIKELY branches (op 0x14–0x17) run their delay slot only when taken
    (`Ee::branch(taken, off, likely)`); a nullified delay slot never appears in the trace. Several
    port bugs here came from transcribing a `bnel`/`beql` delay slot as unconditional.
  - **Next:** port `0x2256B0` (the move-queue insert) and `0x2254F8`, so the trio runs without the
    `call` hook, then wire `anim_cmd_step`/`reaction_step` into `frame_hits` and the end-pose apply
    into the render side.
- 2026-12-17: **Branches integrated into main.**
  - Merged `origin/water`, which brings water.md §8 (the floor layers' blend state). Its finding matters
    for the renderer: no stage texture is re-uploaded per frame. The dark floor tiles are destination-alpha
    mask writers (MODULATE × 0), and src/scene/fight_scene.cpp's comment saying otherwise is out of date.
  - Merged `qwen/rig-camera` (rig builder 0x18FD30, camera directors 0x21CB00 / 0x21D938, anim-cmd trio).
    Verified on the merge: Qwen's 12 tests on practice_mode and survival, `fight_frame_spine`, the dispatch
    table check, the layout tests, and both code checkers.
  - The rig builder is an instruction-level transliteration. Decision D20 (plan §7): keep it, and rewrite
    it from its spec.
  - Already contained in main, so left as they are: `chars`, `flow`, `sound`, the local `water`, and the
    two `backup/j8.1-*` branches. The trailer backup's tree equals main's 691e010.
  - Qwen's worktree (`qwen/rig-camera`) is now behind main. It should merge main before its next commit.
- 2026-12-17: **Stage rendering closer to the original (J8).**
  - The stage is drawn batch by batch in the game's order. Each run gets its own GS ALPHA_1 blend, its
    TEST_1 alpha test (with AFAIL) and its depth test, into a target with destination alpha
    (docs/specs/gs_blend.md). Stage triangles crossing the near plane are clipped. Committed in 9b8c65c.
  - Every container now samples its own texture slot, and the background batches have their textures:
    the skies and far scenery appear (stage_geometry.md §1.7, verified on recs 994 and 1014 against the
    captures).
  - Score, mean absolute difference from the original's screenshot (`build/cmpshot.py`); lower is better:
    | Capture | Before | Now |
    | --- | --- | --- |
    | practice_mode | 37.28 | 21.88 |
    | survival | 34.49 | 27.74 |
    | mid_fight | 40.88 | 30.90 |
  - Still different (by eye): the airport floor is too light and shows markings; there are white quads in
    the airport sky; the beach billboard is missing; and the 88 run-time-texture batches are not handled.
    The camera framing is Qwen's (camera directors).
  - Water note: `0x51809` is ATST EQUAL, not GEQUAL. Corrected in water.md.
  - Then: the texture atlas was overflowing, so late textures, the fighters' included, fell back to
    vertex colour. Also, fog was applied to batches whose PRIM has FGE clear, which is most of them
    (gs_blend.md §4). Fixing both gives practice_mode **18.68**, survival **24.44**, mid_fight **30.35**.
    The beach billboard, fences and buildings now appear. A run with the game's own VRAM
    (`T4R_ORACLE_VRAM`) confirmed the texture data itself is right.
  - Then: PRIM.ABE (blending off for the 0x1C batches), TEX0.TCC (vertex alpha only), and background
    batches at the far depth (gs_blend.md §4a). The airport runway is darker, and the tan polygons are
    gone from the beach sand. practice_mode **17.09**, survival **24.51**, mid_fight **30.27**.
  - Left on the airport: a railing (instance 694) and markings the original's frame does not show; white
    quads in the sky (background layers). **Open:** which instances the game draws for a given camera;
    the stage draw routine has not been read yet.
- 2026-12-17: **Stage object cull and fade ported (0x181108, J8).**
  - The game draws only the instances whose run-time object passes 0x181108: a sphere test against the
    view, plus up to six fades (facing, depth, occlusion by the fighters, near-fighter depth, distance).
    docs/specs/stage_fade.md has the facts, verified on practice_mode. 747 of 761 objects match a recomputed
    sphere test; the other 14 are fade-culled, the airport railing 693–698 among them.
  - Ported as `src/fight/stage_fade.cpp`, with dispatch entry 0x181108. `diff_stage_fade` passes 6,000
    synthetic samples, byte-exact over RAM; 8 of 14 mutants are killed and the 6 survivors are argued
    (spec §7).
  - Wired in: the fight screen finds each instance's run-time object in the capture's RAM, runs the port
    under the capture's view, skips result-0 instances and scales vertex alpha by the fade (inferred).
    The pass-1 test, 0x257C20, is not ported; the app treats it as visible. `T4R_NO_CULL` turns the cull
    off. On practice_mode 81 instances stay drawn, exactly the 81 models in the capture's draw chain. The
    airport railing is gone.
    Scores: practice_mode **15.78** (from 17.09), survival **23.30** (from 24.51), mid_fight **26.83**
    (from 30.27).
  - Left: white quads in the airport sky, the floor's light grid, a translucent quad mid-screen, and the
    fighters' shading (Kazuya's shirt too light and shiny).
- 2026-12-17: **Full suite on merged main: 1,051 passed, 0 failed** (practice_mode seed,
  `build/suite_merged.txt`).
- 2026-12-17: **Fighters lit with the game's light rig (J8).**
  - The mesh parser now reads each batch's material colours (V4-8 at VU1 0x29E) and each strip record's
    colour index (the record's fourth word), as chrtk4.md §MSCAL 0x654 describes.
  - With a capture, the fight screen reads the per-frame constant block (EE 0x100100: lights q6..8,
    colours q10..12, ambient q13, character_render.md §2.5). It turns the light directions into world
    space through the view at 0x2C66A0, and lights each corner as
    `min(ambient + Σ colour_k · max(L_k·n̂, 0) · material, 255)`. Without a capture the old stand-in
    shading is kept; `T4R_NO_CHAR_LIGHTS` forces it.
  - Kazuya's shirt is now dark navy and Law's outfit white. practice_mode **14.31**, survival **22.59**,
    mid_fight **24.69**.
  - Left on the fighters: the shoulders are brighter than the original's, the specular and env-map passes
    (character_render.md §4) are not drawn, there is a red piece at Kazuya's belt, and Law's back emblem
    differs.
- 2026-12-17: **Decision D21: keep the architecture portable to Vita and 3DS** (plan §7, docs/ARCHITECTURE.md
  §Portability). It applies to all new work and to Qwen's branches at integration. Existing code is
  refactored when touched, starting with the bounded atlas decode.

### Portability debt (D21), as of 2026-12-17

Code that still breaks the D21 rules. Fix each item when its code is touched anyway.

- **Core layers include GPU types.** `src/scene/fight_scene.h`, `fight_char.h` and `tex_atlas.h` include
  `render/fight_renderer.h`, which includes `<SDL3/SDL_gpu.h>`. The scene also builds vertices in SDL_GPU
  conventions (NDC y up, `fight_scene.cpp:56`), and the GS blend and test logic lives partly in the
  shader. Fix: a platform-free draw list (`src/render/draw_list.h`, vertices plus GS state per run) and a
  backend interface, with SDL_GPU as the first backend.
- **Direct file and environment access in core layers.**
  - `src/disc/iso9660.cpp` calls `fopen` directly; it should go through a platform file interface.
  - `src/scene/fight_state.cpp` opens `T4R_FIGHT_SEED` with `fopen`.
  - Diagnostics in `src/scene/fight_scene.cpp`, `fight_state.cpp` and `tex_atlas.cpp` call `getenv`.
    Move them to a debug-options struct filled by `app/`.
- **There is no `src/platform/` yet.** SDL is used directly in `src/app/`, `src/input/pad.*` and
  `src/audio/audio.*`.
- ~~Unbounded texture decode~~ **Bounded 2026-12-17** (see the entries below). The atlas now holds 4–6 MB
  for a fight scene. Its shelves are packed by the tallest texture, so some space is still wasted.
- **No asset cache with lifetimes.** Records are loaded ad hoc per screen.
- **Tick and draw are one call** (rule 5): the 59.94 Hz pacing in `Engine::run` stands in for a
  fixed-step loop.
- **Not measured yet:** the 64 MB fight-scene target (stage, two fighters, HUD).
- **FMV and audio interfaces:** check against rule 6 when Qwen's FMV branch is integrated.
- 2026-12-17: **Bounded atlas decode (D21, first item).**
  - The fight screen runs the stage build once in planning mode, and the fighters plan from their
    triangles. Each texture then decodes only the texels its UVs reach, plus a bilinear border, under its
    own CLAMP mode: repeat within one tile, clamp, or clamp to [min, max].
  - Users with the same pixels and the same CLAMP state share one decode.
  - Overflow is always logged, and the budget is configurable (`TexAtlas::set_budget`).
  - Verified: frames identical to before on the three captures (cmpshot difference 0.00 against the
    previous build).
  - Decoded against declared texels: practice_mode **4.3 M of 28.6 M** (atlas 18.1 MB), survival
    **14.4 M of 38.6 M** (26.1 MB), mid_fight **14.4 M of 37.9 M** (26.1 MB).
  - The fight screen prints this report at start (`fight: textures …`). It is the first measurement
    toward the 64 MB target; fighter meshes, audio and the HUD are not counted yet.
- 2026-12-17: **CLAMP region repeat done exactly: the white sky blocks and the floor grid are gone.**
  - Every mode-3 batch has FIX = 0 and MSK = 2^k − 1, which is a repeat with period 2^k. The old sampler
    repeated over the declared 1024-texel wrap and read neighbouring VRAM (gs_blend.md §4b).
  - practice_mode **12.33**, survival **21.45**, mid_fight **23.62**. The atlas holds 4.1 MB (airport)
    and 6.1 MB (beach); decoded texels are 0.9 M and 1.4 M.
  - Still different on the airport:
    - the dark cloud at the left edge is missing;
    - there is a translucent quad mid-screen;
    - the fighters cast no shadows;
    - the fighter details listed above.
- 2026-12-17: **The remaining "white sky blocks" and the mid-screen translucent quad were alpha, not
  colour.**
  - The fight frame kept the GS destination alpha in its alpha channel. PNG viewers showed low-alpha
    pixels as white, and the window blit blended them toward the black bars.
  - Fixed: the presented frame is opaque (fight_screen copy, and the window blit with blending off).
    Scores are unchanged (cmpshot reads RGB only), but every screenshot and the live window now show the
    sky and floor correctly.
  - The developer caption ("stage rec …") now shows only with `T4R_FIGHT_INFO`.
- 2026-12-17: **Controller and pacing for the Linux preview.**
  - Gamepad face buttons fixed: SDL's west and north were swapped (west → Triangle). West is now Square
    (Xbox X) and north Triangle (Xbox Y), so the punches are on the right buttons.
  - The first *gamepad* is opened, not the first joystick, and unplugging falls back to another pad.
  - The interactive loop is paced at 59.94 Hz. It was unpaced, so the fight ran as fast as the machine
    drew. Headless `--frames` runs are not paced, and `T4R_UNPACED` disables pacing.
  - Debt (D21 rule 5): the tick and the draw are still one call.
  - `docker/release.sh` adds `play-fight.sh`, which starts a live fight from a save-state `ee.bin`.
    README and KNOWN_DIFFERENCES are brought up to date (the pad drives P1, the CPU fights back).
- 2026-12-17: **The ported main menu runs live with the pad (J8.5).** Angelo asked for the new menus to
  work with the controller, then planned to clear the chat: this entry is the resume point.
  - **Ported:** the main menu's frame handler 0x1E0AA0, all ten sub-states (menus.md §2.1, facts first),
    as `src/fight/main_menu.cpp`, dispatch entry `P(0x1E0AA0, 0x60)`. Diff test `main_menu_handler`
    (tools/diffharness/diff_main_menu.cpp, run with `T4R_FIGHT_STATE=build/ref/main_menu/ee.bin`):
    400 samples PASS. 16 of 16 hand mutants are killed (cursor directions, the n − 2 wrap, the
    two-pad skip, ARCADE ↔ TIME ATTACK, the confirm masks, the timers, OPTIONS/THEATER modes, state 8's
    Start check).
  - **App:** `--screen front` with `T4R_MENU_SEED=<main_menu ee.bin>` now runs the menu live
    (src/app/text_screen.cpp, `FrontScreen`). Each frame it runs `input_frame` (the pad), the ported
    0x1E0AA0, a stand-in for the sub-state half of the loop tail 0x1978D0 (`swap_submode`; the routine
    itself, which also has mode-change side effects, is not ported), then the ported draw 0x27D310.
    - The outside turns 0x1DD7F8(kind) into the old `ModeScreen` (select then fight).
    - A pending mode 3 (OPTIONS) opens the old `OptionsScreen`.
    - 0x196F60 (idle → attract) keeps the menu.
    - When those screens close, the menu restarts from the capture.
    - `T4R_MENU_STATIC=1` gives the old one-frame view.
  - **Verified** headless (`--pad`): three presses of down go STORY → ARCADE → TEAM → SURVIVAL (VS BATTLE
    skipped with one pad); up from STORY wraps to OPTIONS; the preview slides; confirming PRACTICE opens
    select; confirming OPTIONS opens the options (build/shots/menu/).
  - **Also this round:**
    - `Engine::pump_events` now only polls. It used to wait up to 16 ms per frame, which on top of the
      59.94 Hz pacing would have slowed every screen.
    - `docker/release.sh` adds `play-menus.sh`.
  - **Next steps, in order:**
    1. The select screen live with the pad: port its mode-6 handler (the update that reads the pad and
       moves the cursors). The draw driver 0x1F7288 is already ported (menus.md §9.13), and
       `T4R_MENU_RUN` runs it from the character_select capture without input.
    2. From the main menu's launch, enter the new select instead of `ModeScreen`. That needs the select
       screen's own setup (or a character_select seed for the stopgap).
    3. Hand the selection to the live fight (`T4R_FIGHT_SEED` path) instead of the old fight.
    4. The options menu (mode 3, 0x273788) and the title (mode 1) live.
    5. Boot from the title without any capture. That needs the front end's resource loading, which
       ports the mode handlers' state 0 callees (0x250C38, 0x27D7B0, …).
  - Not ported and stubbed in the app (they print "front: no port for …" once): the step runner
    0x1E0690/0x1E0630, the menu's exit animations 0x27D888/0x27CF70, and the launch helpers 0x2024A0,
    0x2028B8 and others.
- 2026-12-18: **The ported character select runs live with the pad, chained from the main menu (J8.5).**
  - **Ported:** the select's handler 0x1E4A68 and its tree (menus.md §8.1–8.4, facts first), as
    `src/fight/select_input.cpp`. That covers:
    - the players' frame 0x1E4680 and step machine 0x1E4070 (all 16 states);
    - the cursor move, the decision with its costume rules, take-back, pick count and handicap;
    - the fighter-file stream, the preload rotation, the setup 0x1E47A0 and the finish 0x1E48A0;
    - the stage list and stage pick 0x1E3618 and 0x1E3140, and the small getters.

    Seven diff tests pass with 0 mismatches. 21 of 25 hand mutants are killed; the 4 survivors are
    argued in §8.4.
  - **App:** `--screen front` runs whichever handler matches the capture's mode (2 or 6).
    - A fight mode confirmed on the main menu loads the select capture (`T4R_SELECT_SEED`, by default
      `<menu capture>/../character_select/ee.bin`). It sets the kind and the playing ports as 0x1DD7F8
      would, and puts both players back to state 0.
    - When the select finishes (0x197888(4)), the picks and the stage go to
      `ModeScreen::init_preselected`: the old ladder, continue logic and fight screen.
    - The select's outside reports the fighter files ready, no-ops the ladder builders and stage unlock
      checks, and ticks the backdrop video.
  - **Verified** headless: menu → PRACTICE → cursor right, right, down → CHRISTIE → partner KAZUYA picked
    with P1's pad (state 10) → stage AIRPORT → `mode 7: fight 1 file 33 vs 57 stage 0`
    (build/shots/menu/sel3.png, pf3.png).
  - **Still stand-ins:**
    - the fight that follows (the older non-capture FightScreen, whose camera is far off);
    - the arcade/story ladders (ModeScreen's, not the game's 0x1E8950 family);
    - the options screen. Its hub facts are written (menus.md §3.2–3.4), and the port is in progress.
- 2026-12-18: **The options hub is ported and runs live (J8.5).**
  - **Ported:** menus.md §3.2–3.4, as `src/fight/options_menu.cpp`:
    - the mode-3 handler 0x1E1A20 (all subs);
    - the page navigator 0x1E17B0 with its slider, choice and defaults helpers;
    - the row bookkeeping 0x1E1468;
    - page 0's update 0x273998, draw 0x273C98, reset and entrance (0x2791B0 and its helpers);
    - the reset of all pages 0x279130.

    Four diff tests pass; 17 of 18 mutants are killed.
  - **App:** OPTIONS on the live main menu enters the options capture (`T4R_OPTIONS_SEED`, by default
    `options_menu/ee.bin` next to the menu capture's folder).
    - Page 0 runs live: cursor, sounds, help text.
    - EXIT goes back to the main menu.
    - The six sub-pages (GAME, SOUND, CONTROLLER, RECORDS, DISPLAY, MEMORY CARD) still open the older
      `OptionsScreen` at that page (`open_page`). Its EXIT returns to the ported page 0. Its values live
      in the engine's block, not the game RAM the ported page reads.
  - **Next:** port the sub-pages. Each has an update, a draw and an entrance helper, about 2,400 lines of
    original code in total, listed in menus.md §3.2's table:
    - 0x273FC8/0x274A68, 0x274E00/0x275518, 0x276708/0x2772C0;
    - 0x2786A8/0x278C20, 0x2759B0/0x275D28, 0x2776A0/0x277B80;
    - the entrance helpers 0x273E40, 0x274C10, 0x276080, 0x279048, 0x275760, 0x277488.
- 2026-12-18: **Plan to replace the old front-end screens** (asked by Angelo; his choice of first step is
  open). The ported screens start from captures, so they cannot be the default boot yet. In order:
  1. **The front end's loading:** each mode's sub 0/1 — the DATA.BIN file loader (0x201AD0 and its
     queue, 0x201A88 status), the 2D layout builders, and the screens' setups (0x250C38,
     0x27DCA0/0x27DCF0). This is the main blocker. After it, the title, main menu, select and options
     boot with no capture.
  2. **The title** (mode 1, 0x1E0728).
  3. **The six options sub-pages** (see the entry above).
  4. **The fight from the select's picks without a capture:** the fight setup, including the rig
     builder rewrite (D20).
  5. **The ladders and the screens around the fight:** versus/loading, continue, results.

  Each old screen is deleted once its ported one boots from the disc.

  Offered as a cheap interim step (not started): plain `./t4r <iso>` boots into the ported menus when
  the captures are found, else the old screens. Ask Angelo which to start with: (1) or the interim boot.
- 2026-12-18: **The resource loader is ported (J8.5, step 1 of the plan above, chosen by Angelo).**
  - **Spec:** `docs/specs/loader.md`. It covers:
    - the 120 resource slots at 0x2C1148 and their routines 0x2019A0–0x202130;
    - the boot init 0x203A50;
    - the record resolver 0x196F98 and the read cap 0x205C10;
    - the servicer 0x203E00 and the post-load hooks 0x202D78 / 0x203978 (kind table);
    - the read queue at 0x1CC8800 (0x214958, 0x214A70, 0x2152E0, 0x215358, 0x214B50, 0x214BA8) and its
      pump 0x214CB8, with the 4 KiB decode and the checksum.
  - **Port:** `src/fight/loader.{h,cpp}`, about 30 routines in the dispatcher. The post-load hook declines
    the fighter kinds (9, 0x12–0x19, 0x1E, 0x20); the original runs for those.
  - **Not ported, on purpose:** the IOP calls under the pump. These are the sector read 0x223360, its
    done poll 0x228E50, and 0x228E60, 0x280620, 0x228EA0, 0x2227F8 and 0x223400. The engine will answer
    0x223360 with the record's raw sectors and report the IOP done (loader.md §4.4). The ported pump then
    decodes and checks them like the original.
  - **Also ported (loader.md §5, `src/fight/front_setup.{h,cpp}`):**
    - the 2D layout record builder 0x248298 with its camera 0x2480C8, its relocation 0x235850 and its
      object build 0x236EE8;
    - options page 6's list builder 0x277F10;
    - the screens' requests 0x27D7B0, 0x27DCA0, 0x27DCF0 and the check 0x27DDB0;
    - the setters 0x27D800, 0x250C38 / 0x251690, 0x27CF70, 0x197550 and 0x22A980.
  - **Verified:**
    - the seven `loader_*` diff tests pass on the main_menu capture, and `loader_hooks` on five captures;
    - `front_layout_build` (layout records read from the disc) and `front_requests` pass on the main_menu
      and options_menu captures;
    - mutants: 12 of 12 killed for the loader (`build/scratch/mut_loader.py`) and 12 of 13 for the front
      setup (`build/scratch/mut_front.py`). The survivor cannot show with the game's records
      (loader.md §5);
    - the full suite with the loader ports gave 1070 of 1071. The one failure was `loader_hooks` on
      practice_mode, a test-setup problem, now fixed;
    - the 70 menu, options, select, layout, loader and front tests pass again with the front-setup ports;
    - `0x309760`'s read types and `0x39B248`'s block map were checked against the capture.
  - **Next (step 1 continued):** the app does not use the loader yet. To boot options from the main menu
    without the options capture, the next steps are:
    - run 0x203E00 and 0x214CB8 each frame in `FrontScreen`, with the disc behind 0x223360;
    - port the mode transition 0x205B48(new, old). For the front-end modes it calls 0x2048E0 (seven
      slot and buffer release calls, 0x2046F0 … 0x2048A8) and 0x2050C0 (0x204D08(0x77C0C0), which lays
      out the buffers, then 0x202B28). Without it, a mode switch keeps the old mode's slots. In the
      main_menu capture, options' slots 100–0x6A are already loaded, so options would enter without
      reading anything.
    - then enter options from the live menu by the mode switch rather than the options capture.

    After that: the boot inits 0x229B60 / 0x229B90, for a capture-free start. `tanf` (0x297C20 with
    its kernel 0x299FF8) is called once by 0x2480C8 when the cache flag is 0, and is not ported yet.
- 2026-12-19: **Options now loads from the disc through the game's own mode switch (J8.5, step 1 continued).**
  - **Spec:** loader.md §7 (the mode switch), menus.md §2.2 (the menu's setup and preloader) and the other
    pages' resets in §3.4.
  - **Port:**
    - `src/fight/mode_switch.{h,cpp}`: the loop tail 0x1978D0, 0x205B48 for the front-end modes (it
      declines the fight-side modes 4, 7, 8, 9, 0xB, 0xD), the way back 0x196F60, the slot releases, the
      allocator areas, the buffer tables and the film object's reset;
    - `src/fight/menu_setup.{h,cpp}`: the background preloader 0x1E0630 with its requests and checks, the
      menu's state-0 helpers, and the front end's fades;
    - `src/fight/options_menu.cpp`: the six other pages' resets, 0x1E2B30 and the matrix copy 0x2700C0.
  - **App:** in the main menu and options, `FrontScreen` runs the game's servicer 0x203E00, the mode's handler,
    0x1978D0 and the read pump 0x214CB8 each frame, with the disc behind 0x223360. OPTIONS and its EXIT are the
    game's own switch. The options capture and `T4R_OPTIONS_SEED` are gone. `T4R_MENU_RELOAD=1` empties the front
    layouts' slots and buffers first, so that they can only come from the disc.
  - **Still a stand-in:** the main_menu capture is still needed to start; the six options sub-pages open the
    older `OptionsScreen`; the select still enters from its own capture; title and THEATER are not reachable.
    Sound and memory-card calls are silent.
  - **Old bug found:** the port of 0x1EF298 masked the wrong bits, and its test never reached that code because
    it marked the wrong slot word as loaded. Both are fixed (loader.md §7.6).
  - **Verified:**
    - the full suite on practice_mode: 1080 of 1080 (`build/scratch/final.sh`);
    - `fight_frame_spine`, 200 frames each on stance_a, mid_swing, ko_match1 and timeout_match3: 0 mismatches;
    - the 66 front-end tests on the title, main_menu, options_menu and character_select captures: 262 of 264
      runs pass. `layout_draw` and `layout_small` crash on character_select (a division by zero in the
      harness). They are written for the menu capture; the likely cause (inferred, not debugged) is their
      random pick from a menu layout that the select does not have;
    - mutants: 53 of 54 killed (mode switch 23 of 23, menu setup 18 of 19, page resets 12 of 12). The survivor
      changes only an argument of 0x248750, which does nothing;
    - in the app (scripted pad, headless), the menu and the options page are byte-identical with and without
      `T4R_MENU_RELOAD=1`. Against a render from the options capture, the page differs only in the selected
      row's pulsing bar (y 94–101). EXIT returns to the main menu. Not tested by hand yet, nor in the
      packaged build.
  - **Next:** the boot inits 0x229B60 / 0x229B90, for a start without a capture; then the title (mode 1,
    0x1E0728), the six options sub-pages, and the select by the real mode switch.


## 2026-12-19 — J6.5: the FMVs play through FFmpeg

**Corrected 2026-12-22 (last entry):** the streams are not damaged and do carry the sound; the rate code is 4.

- **D14 revised (Angelo, 2026-12-17):** J6.5 plays the movies through **FFmpeg**, LGPL build
  (`--disable-gpl`), **dynamically linked**; the clean-room MPEG-2 decoder is not needed.
  Recorded in the plan §7.
- **Facts** (docs/formats/mpeg2_fmv.md, verified against the disc): movie `m` is raw DATA.BIN
  **record 47+m** (`m = 0..27`, `id_hi = 0xFFFF`), every non-empty one starts with `00 00 01 B3`;
  record 59 (movie 12) is empty. The streams are MPEG-2 MP@ML **640×448 4:3 29.97 fps,
  interlaced top-field-first**, no audio in the records. The movie parameter table at `0x31D690`
  is still **not decoded** — standalone playback does not need it.
- **New code:**
  - `Disc::read_record_range` (src/disc): decoded byte range of a record, flip-aware, so the
    18–179 MB movies stream instead of being slurped.
  - `src/video/fmv.{h,cpp}` — `FmvPlayer`: 512 KiB parser window fed from 64 KiB disc reads,
    `av_parser_parse2` → `avcodec_send_packet` → `avcodec_receive_frame` → `sws_scale` to RGBA8.
    AUs the decoder rejects are dropped and playback continues: the streams carry damaged data,
    and movie 1 has one AU (record offset 3668968) that `avcodec_send_packet` answers with
    `AVERROR_INVALIDDATA` although the bytes are exactly the disc's (mpeg2_fmv.md §3).
  - `src/app/movie_screen.{h,cpp}` + `--screen movie --movie N` (engine/main): one movie per
    run, Start quits, the stream end holds the last frame.
  - FFmpeg n7.1 built `--disable-gpl --enable-shared --disable-everything
    --enable-parser=mpegvideo --enable-decoder=mpeg2video` (+swscale) in `docker/dev.Dockerfile`;
    CMake finds it via pkg-config; THIRD-PARTY-NOTICES has the FFmpeg row. `docker/common.sh`
    learned `EXTRA_MOUNTS` (as on main) so linked worktrees can run the hook.
- **Verified:** movie 1 (record 48) decodes continuously — 300 frames in a row in the standalone
  player test, and headless `--screen movie --movie 1 --frames 240` writes 241 frame PNGs whose
  content changes (build/movie_out/f0200.png is real video, 417 KB; a black frame is 2.3 KB).
  check_tree, check_program_code and the interpreter self-tests pass on the FFmpeg image.
- **Open:** FMV audio (not in these records; location unknown), the `0x31D690` table, and wiring
  the player into the mode-8 ending flow (which movie, when) — that is the J6 ending integration,
  not J6.5's playback.


## 2026-12-17 — J8.1: the secondary animation tick 0x1B11E0 is ported

- **What:** `secondary_anim_step` (`src/fight/frame.cpp`) — the per-frame tick of the fighter's
  secondary motion layer (`u32 f+0xED4` bank, `f32 f+0xEDC` time, `u16 f+0xEE0` index,
  `u16 f+0xEE2` phase counter: the fields `skeleton_steps.md` §5.8 samples). It was the biggest
  live fallback (46 800 hits across the eight captures). Facts in `docs/specs/secondary_anim.md`.
- **Shape:** gates on `u32 f+0x4C == 0` and `flow_mode() ≠ 6`; decrements `f+0xEE2`; then a phase
  machine keyed on `s16 f+0x42` (4 and 9), the move record's frame window `u8 rec+0x1D/+0x1E`,
  the stance bit `0x400` of `u32 f+0xC8`, the mode-9 gate `0x204` of the same word, and
  `u32 rec+0x28 & 0x1000`. The blend is `f+0xEDC += float(0x35609C)·2⁻¹²` then
  `c.lt.s float(bank_entry_u16(bank, idx & 0x3FFF)), f+0xEDC` — the time zeroes only strictly past
  the entry's frame count. Callees `0x1A1558`/`0x1978A0`/`0x185650` were already ported.
- **Traps (spec §3):** several paths end by jumping onto the shared tail stores at
  `0x1B1524–0x1B152C`, whose branch delay slots carry the `f+0xEE0`/`f+0xEE2` stores; a **plain**
  branch's delay slot runs taken or not (so `p == 0` and `p > 3` both write `f+0xEE2 = 2` at
  `0x1B13B0`), while a `beql`/`bnel` slot runs only when taken — the first hand-trace mixed these
  up and the diff test caught all four resulting errors. `bc1tl` blocks zero `f+0xEDC` only when
  the compare is true; `ld $ra` delay slots jump past the tail's own `ld $ra`.
- **Verified:**
  - `secondary_anim_step` diff test (tools/diffharness/diff_secondary_anim.cpp): PASS 2000 fuzzed
    + 144 boundary samples (EDC exactly at the bank count ±1, speed 0) on all eight captures.
  - Mutation run (build/mut_sad.sh): 10/10 mutants killed (blend compare `<`→`≤`, no decrement,
    mode gate, `0x1000` bit flips, `EE0`/`EE2` store swaps, window bound, stance bit, mode-9
    phase bound).
  - `fight_frame_spine` 600 frames PASS on all nine captures; full suite 1045/1045
    (`build/suite_par.sh 10`); live mid_fight 300 frames — `0x1B11E0` no longer in the fallback
    census (top now `0x253FF0` 6000).
- **Next:** the fallback census in hit order: `0x253FF0` (30 000), `0x255B38`, `0x253440`,
  `0x297DA8` (SDK libm), `0x1C2B08`, `0x2320E0`, `0x22B6A0`, then the 2401-hit group (camera
  director `0x216928`, view builder `0x216BB8` among them).

## 2026-12-18 — J8.1: the CPU-AI decision tick 0x253FF0 is ported (with its solver cluster)

- **What:** `cpu_ai_tick` (`src/fight/cpu_ai.cpp`) — the per-frame decision of the CPU fighter:
  position seed (first two ticks copy `f+0..8`, later ticks the camera-cut matrix product
  `M2·M1` row 3 via VU0), the screen-projection clamps, the demo-gated camera distance `f20`,
  the solver parameter triple, three avoidance solvers, the state machine dispatch and the turn
  decision that writes `s16 ai+0x110`. The cluster `0x255000` (opponent avoidance), `0x255318`
  (roster avoidance) and `0x255570` (wall avoidance) is ported in the same file; `0x1952B0`
  (wall object list) and `0x2215C0` (screen projection) stay unported and run through
  `dispatch()`. Facts in `docs/specs/cpu_ai.md`. It was the biggest live fallback (30 000 hits).
- **Traps (spec §Quirks, all diff-caught):** the §6 gate's second pointer is **P1** — the `bnel`
  at `0x2543B0` nullifies its `a0 = sp` delay slot, so `lw v1, 4(a0)` reads `[0x2A9424]`, not a
  stack word (an earlier draft read `[sp+4]` and passed practice_mode only because its fuzz set
  P0+0x14C ≠ 0); solver 1's first loop advances `s0` by exactly one on **both** `bc1fl` paths
  (taken runs the delay `addiu`, not-taken runs `0x255100`), so both position slots are always
  written; the b1 turn inputs are `[P0] − [fp]` — the `(P0+P1)·0.5` midpoint is overwritten and
  dead; the b2 step clamp is a **maximum** (`movz` fires when `s2 ≥ 0x801`); `f20` is set to 1.0
  at the solver-1 entry (the caller's value is dead); the main frame is `0x120`. Two constants
  (`k2500`, `k3500`) were transcribed wrong in the first draft — the capture bytes are the truth.
- **Verified:**
  - `cpu_ai_tick` diff test (tools/diffharness/diff_cpu_ai.cpp): PASS 2000 fuzzed samples on
    practice_mode and mid_fight (gate fields, positions, radii, matrices, counters fuzzed).
  - Mutation run (build/mut_cpuai.sh): 9/9 mutants killed (gate P1→P0, b1 step polarity, b2
    clamp, solver-1 max-clamp→min, b1 f21/f22 swap, no doubling, k2500, demo `&&`→`||`,
    threshold flip).
  - Full suite 1046/1046 (`build/suite_par.sh 10`); `fight_frame_spine` 600 frames PASS on all
    nine captures; live 300-frame census — `0x253FF0` and `0x255B38` no longer in the fallback
    census (top now `0x253440` 4802).
- **Next:** the fallback census in hit order: `0x253440`, `0x297DA8` (SDK libm asinf),
  `0x1C2B08`, `0x2320E0`, `0x22B6A0` (text area — Claude's, skip), then the 2401-hit group
  (`0x1A4DE0`, `0x1A6270`, `0x1BA7A0`, camera director `0x216928`, view builder `0x216BB8`).

## 2026-12-18 — J8.1: the SDK libm asinf 0x297DA8 is ported

- **What:** `sdk::asinf_errno` / `ieee754_asinf` (`src/sdk/asin.cpp`) — the wrapper `0x297DA8`
  and its kernel `0x298658`. The head aim (`headaim.cpp`) calls it every frame for the pitch
  target; it was the second-biggest live fallback (4802 hits). Facts appended to
  `docs/specs/sdk_libm.md`.
- **Shape:** structurally the acosf chain — the same version-word/isnanf/`1.0 < fabsf` wrapper
  gates (EDOM 33, +0.0f on the error path; the `b` at `0x297E80` skips the kernel-result
  return, same as acosf), the **same A/B polynomial chains** as the acos kernel, and the libm
  `sqrtf` (`0x299310`, not `sqrt.s`) on the large band. Bands: `|x| == 1` → `x·pio2_hi +
  x·pio2_lo`; `|x| > 1` → `(x−x)/(x−x)`; `|x| ≤ 0.5` → `x + x·(z·A(z)/B(z))` (tiny `|x| ≤
  0x31FFFFFF` returns `x` — the FORCE_EVAL add/compare is provably true); `0.5 < |x| < 1` →
  `t = (1−|x|)·0.5`, `s = sqrtf(t)`, split at 0.975 (`0x3F799999`): `pio2_hi − (2(s+sr) −
  pio2_lo)` above, the π/4 split path with `s_hi = s & 0xFFFFF000` below; sign fixup by
  `bgtz` on the raw bits.
- **Verified:**
  - Diff tests `sdk_ieee754_asinf`, `sdk_asinf`, `sdk_asinf_errno` (band edges ±1/0.5/0.975/
    2^-28, subnormals, uniform per band, |x| > 1, Inf/NaN, errno word compared): PASS, 0
    mismatches, first try.
  - Mutation run (`build/mut_asin.sh`): 10/10 killed (sign flip, π/2 lo-term, tiny cutoff,
    0.975 split, s_hi mask, missing ×x, no halving, hardware-sqrt swap, fabsf drop, poly_a
    constant).
  - Full suite 1049/1049; `fight_frame_spine` 600 frames PASS on all nine captures; live
    300-frame census — `0x297DA8` no longer in the fallback census (top now `0x253440` 4802).
- **Next:** census in hit order: `0x253440` (fighter state helper, calls `0x1A8F70`/`0x2532F0`/
  `0x253650`), `0x1C2B08` (roster loop over `0x2A9420`, calls `0x1B9DF8`/`0x1B9E08`/`0x1C1150`),
  `0x2320E0` (writes VU space at `0x7000xxxx`), `0x22B6A0` (text area — Claude's, skip), then
  the 2401-hit group (`0x1A4DE0`, `0x1A6270`, `0x1BA7A0`, `0x216928`, `0x216BB8`, `0x25B330`).

## 2026-12-18 — J8.1: the fighter animation state machine 0x253440 is ported

- **What:** `fight::fighter_state_pump` / `fight::anim_apply` (`src/fight/fighter_state.cpp`) —
  the per-fighter animation pump the spine calls every frame (4802 live hits, the biggest
  fallback) and its sampler `0x2538A0`. The cluster's six small members were already ported in
  `frame.cpp` (`copy_30f_e60_c0_e78`, `fighter_stage_motion_bones`, `fighter_arm_root_push`,
  `fighter_set_e6c_e70_e74_window`, `fighter_set_e6c_e70_e74`, `fighter_step_root_push`) and are
  called directly. Facts in `docs/specs/fighter_state.md`; `quat_matrix_words_to` (yaw.h) is the
  word form of `quat_matrix` for callers whose matrix sits in the original's stack.
- **Shape:** the pump: `flow_paused` early-out; the `0x356088` **countdown** (the `sw` in the
  reset `jal`'s delay slot stores flag−1 *before* the callee runs — not the reset's v0, which is
  what the first port draft wrongly stored); the `a1`/`s1` likely-branch gate chain over
  `rec+0x28` bits 0/1, `rec+0x30/0x31` vs `s16@f+0x94`, `u8@f+0x173/0x330/0x257/0x261`,
  `s16@f+0x15A`; the state dispatch on `u32@f+0xE74` (1: `E98 ≤ 0` or `a1` ends the anim, 2/3:
  `E98 < E90` keeps it, `s1` ends it early); try-start → reaction → extend; tail apply (`0x2538A0`)
  vs advance (`0x253D50`) on `u8@f+0x26E`, then the snapshot. The apply: state blocks fill
  `E9C…EA8` (record pair + frame pair), then one-buffer (state 1) or two-buffer (2/3) motion
  sampling into the flat scratch `0x2D9020`/`0x2D9190`, root rotated by the node matrix / the
  first quaternion's matrix, root delta to `f+0xE7C`, `body_write` into the node scratch, and the
  22×4 `sub4_to` node-difference loop into `[[f+0xF08]+0x1AC]`.
- **Verified:**
  - Diff test `fighter_state_pump` (tools/diffharness/diff_fighter_state.cpp): PASS 2000 fuzzed
    samples on practice_mode and mid_fight (gates, state words, counters, record window bytes,
    root floats, the `keyframe_scale` factors `f+0x100/0xDB4/0xDB8`, and half the time a random
    real move record via `moveset_record` — the capture's stance has zero root motion, which
    made the root rotation blind in the first fuzz). Iterations where the fuzzed state traps the
    original are skipped.
  - Mutation run (`build/mut_fstate.sh`): 12/12 killed (reset countdown→0, `st≤0` route, `0x257`
    a1, `rec+0x31` gate, L5CC `s1` skip, EA4/E98 off-by-one, one-buffer root f4/f3 swap,
    two-buffer delta swap, EA8 −1, tail apply/advance swap, EA4 delay-slot zero).
  - Full suite 1050/1050; `fight_frame_spine` 600 frames PASS on all nine captures; live
    300-frame census — `0x253440` no longer in the fallback census (top now `0x1C2B08` 4800).
- **Next:** census in hit order: `0x1C2B08` (roster loop over `0x2A9420`, calls
  `0x1B9DF8`/`0x1B9E08`/`0x1C1150`), `0x2320E0` (writes VU space at `0x7000xxxx`), `0x22B6A0`
  (text area — Claude's, skip), then the 2401-hit group (`0x1A4DE0`, `0x1A6270`, `0x1BA7A0`,
  `0x216928`, `0x216BB8`, `0x25B330`).

## 2026-12-18 — J8.1: the record-scan pump 0x1C2B08 + worker 0x1C27E8 are ported (one diff iteration class open)

- **What:** `fight::record_scan_pump` / `fight::record_scan_worker` (`src/fight/record_scan.{h,cpp}`)
  — the per-frame move-record replay the spine calls twice per fight frame (4800 live hits, the
  biggest fallback after `0x253440`). Facts in `docs/specs/record_scan.md`. Dispatch entries
  `P(0x1C27E8, 0x90, …)` / `P(0x1C2B08, 0x60, …)`; the pump routes the worker **through the
  dispatcher** (as the original's `jal` does) so the worker's `0x90` frame is claimed and the
  `0x23C178` effect-pair parameter block lands at the original's absolute stack addresses.
- **Shape:** the pump: `fighter_count`, `fighter_at(0)` (the jal delay slot always zeroes `a0`),
  the `which == 0` fill of the two tracked objects (`[0x2A9420]`/`[0x2A9424]`), then the worker on
  each tracked object and on each fighter at `fighter_at(0) + k·0xF20`. The worker: the `flag == 0`
  clear of `f+0x320`; the kind-3/kind-4 `0x23C178` effect pair gated on `f+0x4C`/`f+0x2C8`/
  `f+0x2CA`/`0x35601C&1` (stage float triples `+0x22C0`/`+0x2B30`, `cvt.w.s`-truncated into the
  worker's frame); the `u8@f+0x19B` gate; then phase 1 (wide scan: `0x4000` from-frame, `0x2000`
  until-frame and exact-frame rows over the frame countdown `s16@f+0x94..0x98`) and phase 2 (the
  `0x8000` rows over `s16@f+0x9C..0x9E`), each pass feeding matching rows to `0x1C1240`
  (`req_effect`, ported) through the dispatcher.
- **Supporting fixes (kept):** `bytes.h` gains `phys()` — the EE segment aliasing (kseg0/kseg1 and
  the uncached mirrors) that a port must apply to pointers read from RAM, matching the
  interpreter's `host_ptr`; applied in `record_scan.cpp`, `effects.cpp` (`node_base`, `req_effect`
  case `0x91`) and `frame.cpp` (`scene_mark_via_1bc`, which now also **declines** when the `+0x1BC`
  node pointer is a scratchpad address — those writes live outside main RAM). The interpreter's
  `watch` debug aid now reports aliased addresses too (`ee.cpp` load/store + `load128`/`store128`).
- **Diff test:** `record_scan` (`tools/diffharness/diff_record_scan.cpp`) fuzzes the gates, frame
  windows and (half the time, via `moveset_record`) the record bank of the tracked objects and
  both fighter walks. The original's pump/worker/req_effect machine code preserved callee-saved
  registers (`f21`, the `s` registers, …) that the nested task chain reads back; the C++ ports do
  not maintain them, so the test snapshots the interpreter's whole register file (GPR/FPR/VU/
  fcr31/facc/hi/lo + scratchpad + VU0mem) at each task-queue entry `0x21E890` in the original run
  and restores it at the matching nested call in the port run (the req_effect call sequences are
  identical, so the k-th entry matches the k-th).
- **Verified:**
  - `record_scan` PASS on mid_fight: 266 samples, 0 mismatches (267 iterations skipped — the
    fuzzed state trapped the original).
  - Mutation run (`build/mut_recscan.sh`, each test capped at 240 s — the countdown mutant makes
    the port loop forever): **9/15 killed**. The six survivors are equivalent on this capture:
    until-frame off-by-one (no `0x2000` row sits on the boundary frame in mid_fight's banks);
    `0x320` clear on the wrong flag (`f+0x320` is already 0 in the capture — fuzzing it nonzero
    shifts the RNG stream and surfaces the blocker below); kind-4-alongside-kind-3 (the extra
    `0x23C178(4)` call is a no-op on this state); the `29C`-pair `which` gate (the tracked
    objects' `+0x29C` are already −1); the effect-pair truncation and base-order mutants (the
    stage triples are zero here, so both are value-identical).
  - `fight_frame_spine` 600 frames PASS on all nine captures; live 300-frame census — `0x1C2B08`
    no longer in the fallback census (top now `0x2320E0` 4502).
  - Full suite 1050/1051 — the one FAIL is `record_scan` on practice_mode (blocker below).
- **Blocker (open): the nested task chain runs `motion_decode` where the original does not.** On
  practice_mode the diff fails at iterations 125/278: the worker's `req_effect` nests a task
  chain (`0x21E890 → … → 0x21B4B8 → jal motion_decode 0x1856B8`); in the original run that call
  executes ~0 callee instructions and leaves the output slots at `[sp+0x10..]` zero, so the store
  at `0x21BAA8` (`swc1 $f5,0x74($s0)`) writes `7FFFFFFF`; in the port run the same call runs
  `motion_decode` fully and writes real floats to `0x2CA810..0x2CA834` (8 words). The interpreter
  state at the task entry is identical (all 64 GPR/FPR, hi/lo, fcr31/facc, VU regs, scratchpad,
  VU0mem — the snapshot/restore was verified firing with matching values), and the MD-in args and
  RAM dumps are identical, yet the original's callee body is absent from the executed-PC trace and
  the original's call stack at `0x21B4B8` is deeper (`0x1C27E8×4 0x1C1240 0x21E890` vs
  `0x1C27E8×2`): the original's task queue appears to re-enter the worker/`req_effect`
  recursively, the port's does not. The same divergence surfaces on mid_fight when the fuzz is
  perturbed (it 373, same 8-word signature), so it is capture-independent. A `t0/t1` argument
  channel added for `0x21E890` (the req_effect call site passes its 5th/6th args in `t0/t1`) was
  **removed again**: it broke the ko_match1 spine (the round-flow call sites pass `a4/a5`
  differently), and the register snapshot/restore already covers the `t` registers in the diff
  test. **Next step:** trace the original's chain from the `0x21E890` entry onward (not just the
  MD window) and diff the task-queue RAM (`0x2CA540` region) after each `req_effect` between the
  runs — the queue contents at the flush must differ.
- **Next:** census in hit order: `0x2320E0` (writes VU space at `0x7000xxxx`), `0x22B6A0` (text
  area — Claude's, skip), then the 2401-hit group (`0x1A4DE0`, `0x1A6270`, `0x1BA7A0`, `0x216928`,
  `0x216BB8`, `0x25B330`).

## 2026-12-18 — J8.1: the scratchpad allocator 0x2320E0 is ported

- **What:** `P(0x2320E0, 0, integer, "scratch_alloc", …)` — the EE-scratchpad block allocator the
  ported chains call (`kAlloc`, 4502 live hits). Facts in `docs/specs/scratch_alloc.md`. The
  original writes only the scratchpad control block (`+0x20..+0x2E`, outside main RAM — the engine
  models main RAM only), spin-waits on the VU0 hook word at `scratch+0x38` (never set in any flow
  the engine runs), and returns the constant block base `0x70000050`. Nothing outside the call
  reads the block (chains.md §0), so the port returns the base and writes nothing; the spec lists
  the known limit (a future flow that sets the hook word from ported code would need the original).
- **Verified:**
  - Diff test `scratch_alloc` (tools/diffharness/diff_scratch_alloc.cpp): PASS 4000 samples — for
    every mode (0–3 plus out-of-range) and size (0, tiny, 0x150, the `0x3FB0` boundary ±2, random
    up to 0x7FFFFFFF) the original leaves a noise-filled main-RAM window untouched and the port
    matches `v0`. No save state needed.
  - Mutation run (`build/mut_scratchalloc.sh`): 6/6 killed (return 0, base+1, the size, base+size,
    a main-RAM write, decline).
  - Full suite 1051/1052 — the one FAIL is still `record_scan` on practice_mode (blocker in the
    entry above); `fight_frame_spine` 600 frames PASS on all nine captures; live 300-frame census
    — `0x2320E0` no longer in the fallback census (top now `0x22B6A0` 3204, Claude's text area —
    skip — then the 2401-hit group).
- **Next:** census in hit order: `0x22B6A0` (text area — Claude's, skip), then the 2401-hit group
  (`0x1A4DE0`, `0x1A6270`, `0x1BA7A0`, `0x216928`, `0x216BB8`, `0x25B330`), then the 2400 group.

## 2026-12-19 — J8.1: the fighter distance pass 0x1A4DE0 is ported

- **What:** `P(0x1A4DE0, 0, none, "dist_update", …)` — the per-frame distance pass (2401 live
  hits): publishes the tracked pair's ground distance (`f32@0x356060`), keeps the arena midpoint
  (`0x358090`), snaps fighters more than 3712 from that midpoint back onto its ring (θ =
  wrap(−atan2), the `0x1D6918` Y-rotation matrix with row 3 patched to the midpoint, `r = C +
  3712·(c,0,−s)`), and fills every fighter's distance fields `+0x1C4..+0x210` (stance discount,
  FLT_MAX sentinel, demo/pad swap). Facts in `docs/specs/dist_update.md`; port in
  `src/fight/dist_update.cpp`. It declines when a fighter/opponent pointer resolves outside main
  RAM. Known limit: the original's sqrt-NaN path calls `sqrtf` (errno write) — not modeled; no
  engine flow produces NaN positions.
- **Verified:**
  - Diff test `dist_update` (tools/diffharness/diff_dist_update.cpp): PASS 1200 samples (mid_fight)
    — fuzzes positions, stance `+0x42`, input source `+0x19D`, opponent pointers, flow state (the
    {4,5,6,14,15,16} gate both ways), demo mode, the midpoint, and fighter count 1..15.
  - Mutation run (`build/mut_distupdate.sh`): 14/14 killed. The last to fall was "no demo 7424":
    the demo loop writes `q+0x1CC+4i` for i < count, which covers `q+0x20C` when count ≥ 16 — the
    7424.0 override is invisible at the capture's count 20. The fuzz now shrinks `u32@0x3560E0`
    and points the recorder base `0x357468` so the opponent is the demo fighter (spec §3).
  - Full suite 1052/1053 — the one FAIL is still `record_scan` on practice_mode (blocker above);
    `fight_frame_spine` 600 frames PASS on all nine captures; live 300-frame census — `0x1A4DE0`
    no longer in the fallback census (37 entries; top `0x22B6A0` 3204 — Claude's text area, skip).
- **Next:** census in hit order: the rest of the 2401 group (`0x1A6270` — spec and port drafted,
  pending verification — `0x1BA7A0`, `0x216928`, `0x216BB8`, `0x25B330`), then the 2400 group.

## 2026-12-19 — J8.1: the transition pump 0x1A6270 is ported (and reaction_yaw's speed_smooth)

- **What:** `P(0x1A6270, 0x70, none, "transition_pump_76", …)` — the per-frame transition pump
  (2401 live hits): per fighter it reads the transition state and drives move_setup, the
  record-scan worker 0, fighter movement and root_motion_step in the original's order. Facts in
  `docs/specs/transition_pump.md`; port `transition_pump_76` in `src/fight/transitions.{h,cpp}`.
  Two thunk entries join the table so the callee frames sit at the original absolute stack
  addresses: `P(0x1B0C90, 0x10, …, "fighter_movement_thunk")` and
  `P(0x1C2C18, 0x10, …, "record_scan_worker0_thunk")`.
- **Latent bug found and fixed:** the ported `reaction_yaw` (`src/fight/yaw.cpp`, 0x1A0D40) had
  omitted the original's `speed_smooth` call (the jal 0x1A0D7C) — an old comment claimed it was
  a pure state query, which is false: `speed_smooth` writes `f+0xDB4/DB8/DC0/DBC`. The call is
  now made after the mode gate, as in the original. `diff_yaw.cpp` forces the plain-lerp path
  (s16 `f+0x14C` = 0, so the blend paths' `f+0x64`/`f+0xC0` derefs stay out of the synthetic
  fighter), raises the window to 0x358000 (speed_smooth reads the flow global at 0x357830) and
  compares `f+0xDB0..0xDC4`.
- **Verified:**
  - Diff test `transition_pump` (tools/diffharness/diff_transition_pump.cpp): PASS 1200 samples
    — fuzzes the transition state, the demo mask 0x3579E0 bits 6/7 (forced set *and* clear),
    movement slots and root-motion fields.
  - `fight_reaction_yaw`: PASS 7200 samples after the fix.
  - Mutation run (`build/mut_transitionpump.sh`): 10/13 killed. The three survivors — "f+0x60
    not re-read for move_setup", "slot not re-read for movement", "slot not re-read for root
    motion" — are fields the fuzz cannot vary mid-call (they are constant across one call), so
    no sample can distinguish the mutant; documented, not fixed.
  - Full suite 254/255 — the one FAIL is still `record_scan` on practice_mode (blocker above);
    `fight_frame_spine` 600 frames PASS on all captures; live 300-frame census — `0x1A6270` no
    longer in the fallback census (top `0x22B6A0` 3204 — Claude's text area, skip — then the
    2401 group).
- **Next:** `0x1BA7A0` camera focus slots (spec `docs/specs/camera_focus.md`), then `0x216928`,
  `0x216BB8`, `0x25B330`, then the 2400 group.
- **2026-12-19: camera focus pass 0x1BA7A0 ported.**
  - Spec `docs/specs/camera_focus.md`: the per-frame focus assignment (2401 live hits) — four
    loops over the fighters (view probe, count focused, clear stale, assign new) with the
    normal/demo passes, the flow-8 raised probe (height 2000.0, `y + hbase` then `+200.0` in
    that order), the limit break whose store sits in the limit test's delay slot, the always-set
    view gate 0x3560F0 (delay slot of the count-0 return), and the `0x7FFFFFFF` variant
    (`0x1BA670`: equality shortcut, mode-6 gate, `lq f+0xE00` projection, no limit). Ghidra's
    dataflow was wrong twice (inverted `bc1f` sense on `slot+0x08`; the demo-gate return's
    delay-slot `ra` restore) — the raw disassembly rules.
  - Port `src/fight/camera_focus.{h,cpp}` (`camera_focus_update(ram, sp)`), dispatch entry
    `P(0x1BA7A0, 0xC0, …)`; the probe quad, projected point and view_point_test scratch live on
    the dispatcher's frame at sp+0x00/0x10/0x20, as on the original's stack.
  - **Verified:** diff test `camera_focus` PASS 1200 samples (mid_fight; fuzzes modes, slot
    flags, both limits, the gates, height bases, threshold, equality constant, flow word, demo
    mode; count shrunk to 0 sometimes). Mutants 11/13 killed; two equivalent survivors: loop
    2's `slot+0x04`/`slot+0x08` tests are interchangeable (loop 1 just made them equal) and
    loop 4's limit `break` is redundant behind the top-of-loop `c < limit` continue.
  - Full suite 1054/1055 (the one FAIL is still `record_scan` on practice_mode, blocker above);
    `fight_frame_spine` 600 frames PASS on all captures; live 300-frame census — `0x1BA7A0` no
    longer in the fallback census (top `0x22B6A0` 3204 — Claude's text area, skip — then the
    2401 group `0x216928`, `0x216BB8`, `0x25B330`).
- **Next:** `0x216928` (camera director), `0x216BB8` (view builder), `0x25B330`, then the 2400
  group.
- **2026-12-19: camera director 0x216928 ported (hooked-callee pattern).**
  - Spec `docs/specs/camera_director.md`: the per-frame director (2401 live hits, frame 0x90,
    callers `0x199A84`/`0x19A614`) — prologue (flow_cam_floor_by_side ×2, flow_cam_record_write
    ×2, the three distance setters, all ported callees called directly); shot selection only for
    `0 ≤ s3 ≤ 10` (`s3 = flow_mode()==6 ? 1 : s32@0x2A8BF8`; `s3 < 0` runs the tail, no trap —
    the `bltzl` delay slot is a plain `lw`), gated by `g = flow_get_1cc9620()`: `g ∈ {0,1,2}` →
    `0x216880`, `0x21F500(tbl,0)`, `flow_set_1cc9620(g+1)`, `0x2172E0(A,B,1)`, `0x21E678`;
    `g == 3` → `0x2172E0(A,B,0)` when pad-2 active, then `0x21E678`. The tail overwrites the
    camera position `0x1CC9660` through a flag nest on `w = u32@collision_off_addr()`, the table
    fields `m = u32@(tbl+0x270)`/`q = u32@(tbl+0x274)` and `F = flow_get_357d5c()` — ported
    literally (the nest does not reduce: the raw word at 0x216B2C is `bne`, and Ghidra-style
    text and two of my own reductions were wrong; the interpreter trace settled it).
  - Port `src/fight/camera_director.{h,cpp}` (`camera_director(ram, a, b, sp, call)`), dispatch
    entry `P(0x216928, 0x90, none, …)`; the four unported callees (`0x216880`, `0x2172E0` shot
    selector, `0x21E678`, `0x21DDA8`) go through the dispatcher `hook_call` — they are the new
    census entries.
  - **Verified:** diff test `camera_director` PASS 1200 samples on mid_fight **and**
    practice_mode — fuzzes the demo word (incl. negative), mode word, `0x1CC9620`, pad-2,
    collision-off, flow word and the table fields; the hook callees run as original code in the
    interpreter (`call_nested`). Mutants 13/14 killed; the survivor "m ≠ 7 write ignores F win"
    needs `F ∈ {12..15}` *and* a non-sentinel `0x21DDA8` getter result — the same flow word
    gates both, so no fuzz sample separates it; documented.
  - Full suite 1055/1056 (the one FAIL is still `record_scan` on practice_mode, blocker above);
    `fight_frame_spine` 600 frames PASS on all captures; live 300-frame census — `0x216928` no
    longer in the fallback census (top `0x22B6A0` 3204 — Claude's text area, skip — then
    `0x216BB8`, `0x25B330` 2401, the new hooks `0x2172E0/0x21DDA8/0x21E678` 2401, the 2400
    group).
- **Next:** `0x216BB8` (view builder), `0x25B330`, then the 2400 group (`0x19C1B0`, `0x1A9100`,
  `0x1A9ED0`, `0x1AEC50`); the shot-selector trio `0x2172E0`/`0x21E678`/`0x21DDA8` are now
  census entries in their own right.
- **2026-12-20: view builder 0x216BB8 ported (hooked-callee pattern).**
  - Spec `docs/specs/camera_view.md`: the per-frame view builder (2401 live hits, no arguments,
    frame 0xF0, works on the camera block `0x1CC9620`) — §1 staging (fov/eye/look copies, the
    up-quad copy from `0x317A60`, `0x216768`); §2 focal `320/tanf(fov·π/360)` → `s2+0x70`;
    §3.1 roll (gate `u32@s2+0x74`): `dist = sqrt(dx²+dz²)` (NaN → the `0x298110` wrapper),
    `dy` re-aimed through `tanf(atanf(dy/dist) + roll)` where the roll angle is the **u16** at
    `s2+0x74`, and the negative path is `float(v1 − 65536)` (lui 0xFFFF + addu — the first port
    had `v1 − 1`, which tan's π-period hid as a few-ulp diff; the interpreter settled it);
    §3.2 matrix rotation of the diff quad (`0x2161A8` + `vec_mat_to`, gate `u32@s2+0x78`);
    §3.3 the up vector: straight-down guard (`eye.x==dx && eye.z==dz` keeps the `0x317A60` copy),
    else rotate `(sin ang, up.z)` by `f21 = float(−(trunc(atan2(dx,dz)·10430.3779) & 0xFFFF))·
    2π/65536` — the ×10430.3779 before the trunc is **required** (the first port truncated the
    raw atan2); §4 obj-init `0x1D5EE0` (stack arg at `sp+0` from the delay slot), look-at
    `0x1D5DF0`, product `0x1D57C0`; §5 the `0x150`-byte backup copy gated by `u32@0x356C20`,
    then `0x18D3A0`, `0x200ED8`, and the mode≠6 tail `0x216640` → `0x180498` (its v0 returns).
  - Port `src/fight/camera_view.{h,cpp}` (`camera_view_build(ram, sp, call)`), dispatch entry
    `P(0x216BB8, 0xF0, integer, …)`; **all** callees go through the dispatcher hook so ported
    ones run as ports and the five unported ones (`0x297C20` SDK tanf — added to `kFloatResults`,
    `0x298110`, `0x2161A8`, `0x18D3A0`, `0x180498`) run as original code. gp constants are read
    from RAM, not literals.
  - **Verified:** diff test `camera_view` PASS 1200 samples on mid_fight **and** practice_mode
    (+ extra seeds) — fuzzes eye/look (incl. the straight-down and half-equal guard cases), the
    yaw/fov/roll/matrix words, the up source and the backup gate. Mutants 16/18 killed; two
    documented equivalent survivors: dropping the `sp+0` delay-slot store (the hook passes args
    in registers, so the callee's stack arg is unobservable through the hook) and passing
    `s2+0x140` instead of `u32@(s2+0x140)` to `0x18D3A0` (it zeroes its a0 at entry).
  - Full suite 1056/1057 (the one FAIL is still `record_scan` on practice_mode, blocker above);
    `fight_frame_spine` 600 frames PASS on all captures; live 300-frame census — `0x216BB8` no
    longer in the fallback census (top `0x22B6A0` 3204 — Claude's text area, skip — then the
    2401 group `0x2172E0`, `0x21DDA8`, `0x21E678`, `0x25B330`, the new hooks `0x297C20` 2423,
    `0x180498`/`0x18D3A0` 2401, the 2400 group).
- **Next:** `0x2172E0` (shot selector, 1113 insns), `0x21E678`, `0x21DDA8`, `0x25B330`, then the
  2400 group (`0x19C1B0`, `0x1A9100`, `0x1A9ED0`, `0x1AEC50`, `0x1BC090`, `0x220D00`, `0x222420`,
  `0x242040`); the view-builder hooks `0x2161A8`/`0x18D3A0`/`0x180498` join the queue when their
  gates fire in the live run.
- **2026-12-20: SDK tanf 0x297C20 ported** (the view builder's biggest hook, 2423 live hits).
  - Spec `docs/specs/sdk_libm.md` §tanf: wrapper `0x297C20` (direct kernel for `|x| ≤ 0x3F490FDA`,
    NaN for inf/NaN, else `rem_pio2f` + `kernel_tanf(r, c, ±1)` by quadrant parity) and fdlibm
    `__kernel_tanf 0x299FF8` (π/2 pole `1/|x|`, the π/4 fold with `pio4_hw = 0x3F490FDA` /
    `pio4lo_hw = 0x33222168`, the 13-coefficient table at `0x353CF8` in the original's exact
    Estrin order, the small-band hi/lo reciprocal for n = −1, the upper-band `(n−u)/(n+u)` form
    with the sign restore).
  - Port `t4r::sdk::tanf/kernel_tanf` (`src/sdk/trig.cpp`), dispatch entry `P(0x297C20, 0, real,
    "sdk::tanf", …)`; the reducer `0x298F30` was already ported for sinf/cosf.
  - **Verified:** diff tests `sdk_tanf` + `sdk_kernel_tan` PASS 1000 samples (the `trig_arg`
    bands, both `n = ±1`, ±0 pole, the wrapper/fold threshold edges added to `kEdge`). Mutants
    13/16 killed; three documented equivalent survivors: the wrapper threshold ±1 ulp
    (`rem_pio2f` is the identity below its own threshold, so the edge words take the same kernel
    path), dropping the inf/NaN guard (the kernel's own chain also lands on the default NaN),
    and the hi-split mask `0xFFFFF000 → 0xFFFFE000` (the extra bit is below the final rounding).
  - Full suite 1058/1059 (the one FAIL is still `record_scan` on practice_mode, blocker above).
- **Next:** the 2401 group `0x180498` (view record build), `0x18D3A0`, `0x2172E0` (shot selector,
  1113 insns), `0x21DDA8`, `0x21E678`, `0x25B330`, then the 2400 group (`0x19C1B0`, `0x1A9100`,
  `0x1A9ED0`, `0x1AEC50`, `0x1BC090`, `0x220D00`, `0x222420`, `0x242040`); `0x2161A8` joins when
  its gate fires in the live run.
- **2026-12-20: camera render record 0x18D3A0 ported.**
  - Spec `docs/specs/camera_render.md`: fills the record at `0x2DB530` (six constants/gp floats,
    a0 zeroed at entry) and calls `0x258DB0(focal, 320, 240, 2040, gp-0x6DD0, block+0x7C,
    block+0x80)` — the delay-slot subtlety: `daddu s0, v0, zero` runs *before* `0x216800`, so
    `f17` reads `block+0x7C` (the previous callee's pointer) while `f18` reads `block+0x80`.
  - Port `src/fight/camera_render.{h,cpp}` (`camera_render_setup`), dispatch entry
    `P(0x18D3A0, 0x30, none, …)`; the three small callees (`0x216688`, `0x2167E0`, `0x216800`)
    are ported and called directly; `0x258DB0` (224 insns) goes through the hook — the new
    census entry.
  - **Verified:** diff test `camera_render` PASS 1200 samples on mid_fight **and**
    practice_mode — fuzzes the four gp floats, the focal, block+0x7C/0x80 and the record words
    (the capture already holds the routine's own writes, so garbage there makes every store
    observable). Mutants 12/12 killed.
  - Full suite 1059/1060 (the one FAIL is still `record_scan` on practice_mode, blocker above).
- **Next:** `0x258DB0` (render-config consumer, 224 insns, the new hook), `0x180498` (view
  record build), `0x2172E0` (shot selector, 1113 insns), `0x21DDA8`, `0x21E678`, `0x25B330`,
  then the 2400 group (`0x19C1B0`, `0x1A9100`, `0x1A9ED0`, `0x1AEC50`, `0x1BC090`, `0x220D00`,
  `0x222420`, `0x242040`); `0x2161A8` joins when its gate fires in the live run.
- **2026-12-20: camera projection setup 0x258DB0 ported.**
  - Spec section in `docs/specs/camera_render.md`: fills four 0x40-byte records — two
    normalized column matrices at `0x2DB4F0`/`0x2DB4B0` (eight `vec::normalize3_to(sp, sp)`
    columns, plus the prologue's raw near at `0x2DB4A8`) and two projection matrices at
    `0x2DB610`/`0x2DB5D0` (`identity_to` then six stores each; the second scales the near
    plane by `gp−0x6DE0` = 1.01 only after the first block consumed the raw near). The
    `lui 0xC000` constant is **−2.0f**, not −1.0 — the `+0x38` term is `−2·(fa·n)/(fa−n)`.
  - Port `camera_projection` in `src/fight/camera_render.{h,cpp}`, dispatch entry
    `P(0x258DB0, 0xA0, none, …)`; both callees (`0x1D4E90`, `0x1D59D8`) were already ported,
    so no hook remains in this routine.
  - **Verified:** diff test `camera_projection` PASS 1200 samples on mid_fight **and**
    practice_mode — fuzzes the focal, near, far, both gp floats and the four records, with a
    10% far==near edge (divide-by-zero). Mutants 14/14 killed. `camera_render` and
    `camera_view` re-pass with the ported callee chain.
- **Next:** `0x180498` (view record build), `0x2172E0` (shot selector, 1113 insns),
  `0x21DDA8`, `0x21E678`, `0x25B330`, then the 2400 group (`0x19C1B0`, `0x1A9100`, `0x1A9ED0`,
  `0x1AEC50`, `0x1BC090`, `0x220D00`, `0x222420`, `0x242040`); `0x2161A8` joins when its gate
  fires in the live run.
- **2026-12-20: camera view record build 0x180498 ported.**
  - Spec `docs/specs/camera_record.md`. Record A (`0x2C66A0`) gets the input quads, the focal
    products, the view record and one demo fighter entry; the non-demo path fills record B
    (`0x2C6890`) with one 0x30-byte entry per demo-bit port and the max of the fighters'
    `+0x168` floats into `A+0x1D4`; the tail always returns `0x2E0000` and divides `1.0` by
    `A+0x1D4`. The demo path runs only when `demo_replay_gate` (new, `0x25C5A0`) is 0.
  - The VU0 shuffle is the **transpose** of the slot matrix's first three columns plus a
    fourth row of negated dot products with `m3.xyz`. Two spec drafts were wrong: the first
    mixed up `pextlw`/`pextuw` lanes, and `pcpyld d,S,T = (T.w0, T.w1, S.w0, S.w1)` /
    `pcpyud d,S,T = (S.w2, S.w3, T.w2, T.w3)` (verified against the interpreter,
    `ee_mmi.cpp`). `vf0` is 0: no EE code in the program ever writes it.
  - The flow word `0x357988`: the set-to-1 store at `0x18082C` is on the demo-bit-**fail**
    path only, and the clear at `0x180854` sits in a `bgtzl s3` **delay slot** — it runs only
    when `flow_test_3579e4(0x10) != 0` **and** at least one port passed (`s3 > 0`); the likely
    branch nullifies it otherwise. Found by probing the original instruction by instruction.
  - Ports: `camera_view_record_build` (`0x180498`, frame 0xE0), `demo_replay_gate`
    (`0x25C5A0`), `demo_pad_fighters` (`0x25C068`), `flow_test_1d83e28` (`0x2632B0`) — all
    four dispatch entries. `t4r_fight` now links `t4r_disc` (frame.cpp calls
    `namco_lz_decompress_ram`), which also fixed a latent link-order failure in `t4r_posecmp`.
  - **Verified:** diff test `camera_view_record` PASS 1600 samples on mid_fight **and**
    practice_mode (fuzzes mode/submode/recorder block/switch/mask/pair/flag words; 166
    iterations take the demo path). Mutants 20/20 killed.
  - Full suite 1061/1062 (the one FAIL is still `record_scan` on practice_mode, blocker
    above); spine PASS on all captures.
- **Next:** `0x2172E0` (shot selector, 1113 insns), `0x21DDA8`, `0x21E678`, `0x25B330`, then
  the 2400 group (`0x19C1B0`, `0x1A9100`, `0x1A9ED0`, `0x1AEC50`, `0x1BC090`, `0x220D00`,
  `0x222420`, `0x242040`); `0x2161A8` joins when its gate fires in the live run.
- **2026-12-20: camera height clamp family 0x21DDA8 (+ 0x21D118/0x21D2B8) ported.**
  - Spec `docs/specs/camera_height.md`. `0x21DDA8(tbl, quad)` keeps the camera quad's y inside
    the stage: it stores `ceiling − 200` when that is below y (`bc1tl` min), then **always**
    stores `floor + 200` when the floor is not the −max sentinel (the second `bc1f`-style
    branch keeps its store on both paths — verified by probing the interpreter). The first
    argument (the camera table `0x2CA540`) is dead everywhere.
  - `0x21D118` (floor) and `0x21D2B8` (ceiling) switch on the ground-state code `u32@0x357D5C`
    with 18-entry jump tables: raw stage heights (cases 1, 12–17 floor), clamped heights
    (`max(h,400)`, `+500`, `max(h,4100)`), fixed floats read from RAM, and two
    `flow_curve_lookup` curves. Traps found while porting: the ceiling's collision-off gate
    branches to the **+max load** (`0x21D3B8`, `lui v0,0x35` sits in the branch delay slot)
    while the `state >= 0x12` gate lands one instruction later on `mov.s f0, f20` → **0.0**;
    and rabbitizer prints those COP1 branches correctly (`bc1t` is rt=1, `bc1fl` rt=3 — a
    hand-decode nearly inverted them).
  - Port `camera_floor_height` / `camera_ceiling_height` / `camera_quad_clamp` in
    `src/fight/camera_height.{h,cpp}`; dispatch entry `P(0x21DDA8, 0x30, none, …)` — the
    director's existing hook now resolves to the port. All five callees were already ported.
  - **Verified:** diff test `camera_quad_clamp` PASS 900 samples on mid_fight **and**
    practice_mode (fuzzes the quad, collision flag, all 18 state codes, the gp floats, the
    curve pairs and the sentinels; y sometimes ±max). Mutants 20/20 killed.
  - Full suite 1062/1063 (the one FAIL is still `record_scan`, blocker above); spine PASS all.
- **Next:** `0x21E678` (133 insns), `0x2172E0` (shot selector, 1113 insns), `0x25B330`, then
  the 2400 group (`0x19C1B0`, `0x1A9100`, `0x1A9ED0`, `0x1AEC50`, `0x1BC090`, `0x220D00`,
  `0x222420`, `0x242040`); `0x2161A8` joins when its gate fires in the live run.
- **2026-12-20: camera shot record 0x21E678 ported.**
  - Spec `docs/specs/camera_shot_record.md`. `0x21E678(tbl, A, B)` (the director's post-shot
    call): early return unless pad 2; `flow_state() == 0xC` inits the `tbl + 0x270` sub-record
    via `0x21C6C8`; then the tail (three `0x2187B0` sub-record calls + `0x21F050` unless a
    `+0x1C` gate skips) or the mode switch (`1`: `0x21BD78`; `2`: `0x21BFF8`, args swapped at
    flow `0x15`); finally `u32@(tbl+4) = 0` when flow is 8.
  - Trap: the three `lui 0x2D` constants are `0x2CA540`/`0x2CA544`/`0x2CA7B0` (= tbl+0, tbl+4,
    tbl+0x270) — a hand-decode wrote `0x2AA5xx`/`0x2AA7xx` and the interpreter caught it only
    via register probes at the gate (`a1 = 0` where the decode demanded 1). Facts, not eyes.
  - Nested-state facts (new for this routine): the callees inherit registers (all zero below
    v0/v1/a0-a2 in the original) and some read **uninitialized stack** (`0x2186E8` copies 16 B
    of its frame into the record; `func_218888`/`func_21B4B8` read frame locals — FLT_MAX vs
    0.5 writes). The diff test's hook zeroes caller-saved regs before `call_nested`, starts
    callees at `kStackTop − 0x90`, and snapshots/restores RAM above the compare end.
  - Port `camera_shot_record` in `src/fight/camera_shot_record.{h,cpp}`, dispatch entry
    `P(0x21E678, 0x90, none, …)`. Five callees became new census entries: `0x21C6C8`,
    `0x21BD78`, `0x21BFF8`, `0x2187B0` (13-entry jump table at `0x317AF0`), `0x21F050`.
  - **Verified:** diff test `camera_shot_record` PASS 1200 samples on mid_fight **and**
    practice_mode (249 tail + 70 switch paths per capture). Mutants 20/20 killed (m10 needed
    the sub-record words fuzzed into real jump-table cases 2/10/11 — indices 0/1 are no-ops).
  - Full suite 1063/1064 (the one FAIL is still `record_scan`, blocker above); spine PASS all.
- **Next:** `0x25B330` (641 insns), `0x2172E0` (shot selector, 1113 insns), then
  the 2400 group (`0x19C1B0`, `0x1A9100`, `0x1A9ED0`, `0x1AEC50`, `0x1BC090`, `0x220D00`,
  `0x222420`, `0x242040`); `0x2161A8` joins when its gate fires in the live run.
- **2026-12-20: camera focus weight 0x25B330 ported.**
  - Spec `docs/specs/camera_focus_weight.md`. The per-frame task refreshing every fighter's view
    state `slot = u32 f+0xF0C`: the focus weight `f32 slot+0x4C`, the move short `u16 slot+0x16`
    (via the gate `0x25ABA0`) and the `slot+0x48`/`slot+0x10` clears. Entry: `s4 = flow_paused()`
    (its `daddu` is the next jal's delay slot), early return unless `357784` or `3579E0&0x800`;
    demo branch = two unrolled loops (submode `0x13`: 1000/500, else `f32@355E04`/1000); else
    block 3 (`357D5C == 8`: char-id jump table `0x32A5A0[id−2]`, case A angle-wrap/approach,
    case B the same weight at the 0.125 rate) or block 4 (stage-table height ramp:
    `f20 = 357818·0.25 + 357814·0.75`, `h = [[slot+0x28]+0x50C]`, approach or
    `max(0, 1−(h−f20)/(f22−f20))` clamped to 1).
  - Traps: the "stale registers" of an earlier decode were **plain-branch delay slots**, which
    always run — `s0 = slot+0x4C` (beqz delay, both jump-table cases), `s3 = slot+0x4C` (bc1f
    delay, every path), `a0 = 0` (bc1f delay, both approach calls). And the demo anchor vec is
    a **triple** dereference, `[[[0x2A9420]+0xF08]+0x18C]+0x7C0` — the missing deref showed up
    only as a `f21` mismatch in the diff test (orig 4078.7 vs port 0). The gate's
    `sh v0, 0x16(slot)` is the jal's delay slot: the PRE-call `v0` (move id), not the return.
  - Gate `0x25ABA0` (309 insns) hooked — reads only a0/a1 (verified: no register read before
    definition except a0/a1/sp/gp); it is a new census entry, as are its callees' paths. The
    approach helper `0x25B2E0` was already ported (`approach_clamp`, frame.cpp).
  - Port `camera_focus_weight` in `src/fight/camera_focus_weight.{h,cpp}`, dispatch entry
    `P(0x25B330, 0xD0, none, …)`.
  - **Verified:** diff test `camera_focus_weight` PASS 1200 samples on mid_fight, practice_mode,
    survival, ko_match1, mid_fight2 and 504 on attract_demo (fuzzes the flow words, the gp
    floats, the camera matrix (zero/identity/random), the demo anchor chain, the `slot+0x28`
    height table, char ids of both cases, and an explicit "s3 == 0" scenario so the approach
    rates are observable). Mutants 36/36 killed.
  - Full suite 1064/1065 (the one FAIL is still `record_scan`, blocker above); spine PASS all.
- **Next:** `0x2172E0` (shot selector, 1113 insns), then the 2400 group (`0x19C1B0`,
  `0x1A9100`, `0x1A9ED0`, `0x1AEC50`, `0x1BC090`, `0x220D00`, `0x222420`, `0x242040`);
  `0x2161A8` joins when its gate fires in the live run.
- **2026-12-20: camera shot helpers 0x215E88 / 0x21D9E0 / 0x21E310 ported.**
  - Spec `docs/specs/camera_shot_helpers.md`. The three internal helpers the shot selector
    `0x2172E0` runs below it (none is a census entry itself — they run only through callers):
    the FOV look-at builder `0x215E88(dst, eye, target, fov)` (half-angle `tanf` computed and
    **discarded**, up quad `0x317A60`, eye `lq` from `eye & ~15`, `flow_lookat_matrix`);
    the shot-pair blend and push-out `0x21D9E0(outA, outB, X, Y, Z, W, flag, f12, f13, w)`
    (`outA = X·w + Z·(1−w)`, return `f12·w + f13·(1−w)`; with flag, `outA` is placed at the
    blended `flow_dist_3d` distance from `outB` along the normalized difference — the final
    add bases on `outB`, not the just-written `outA`); the shot distance metric
    `0x21E310(M, P, obj1, obj2, fov)` (shot-table rows via `flow_copy16_by_3c`, each pushed
    500.0 **horizontally** (`v.y = 0` after the sub) from `P`; the look-at matrix lands at
    `sp+0x00` — its `daddu $a0, $sp` is the jal's delay slot — and **both** rows are projected
    by that matrix; `|Δint(q/16)|` grid diffs → `fx = |Δx|·4000/270 + 1120`, `fy = |Δy|·4000/100`,
    max, floor 4000, cap `f32@0x355780`).
  - Traps: an earlier decode called the `0x21E310` projection matrix "stale stack" — it is the
    look-at matrix itself (three delay-slot `daddu $a1/$a0, $sp`), and the first `quad_scale3`
    scales by 500.0, not the entry `f12` (the `mov.s $f12, $f20` at `0x21E3CC` is that jal's
    delay slot, which runs **before** the callee). Both were caught by the diff test, not the
    disassembly read.
  - Ports `camera_lookat_fov` / `camera_shot_blend` / `camera_shot_distance` in
    `src/fight/camera_shot_helpers.{h,cpp}`, dispatch entries `P(0x215E88, 0x70, none, …)`,
    `P(0x21D9E0, 0xA0, real, …)`, `P(0x21E310, 0x140, real, …)` (both `real` entries added to
    `kFloatResults`).
  - **Verified:** diff test `camera_shot_helpers` PASS 1100 samples on mid_fight, attract_demo,
    practice_mode, ko_match1, story_battle (fuzzes the shot table, row indices incl. negatives,
    the blend inputs and `w` incl. 0/1, the look-at eye unaligned by 4, the fov, the gp
    constants, the cap word). Mutants 25/25 killed; 3 provably **equivalent** mutants removed
    from the battery (π-address — feeds only the discarded `tanf`; dir-w — `flow_lookat_matrix`
    never reads `dir[3]`; copy16 row swap — the metric is symmetric under it).
  - Full suite 1065/1066 (the one FAIL is still `record_scan`, blocker above); spine PASS all.
- **Next:** `0x2172E0` (shot selector, 1113 insns — all 31 callees are now ported), then the
  2400 group (`0x19C1B0`, `0x1A9100`, `0x1A9ED0`, `0x1AEC50`, `0x1BC090`, `0x220D00`,
  `0x222420`, `0x242040`); `0x2161A8` joins when its gate fires in the live run.
- **2026-12-20: camera shot selector 0x2172E0 ported (J8.1 census).**
  - Spec `docs/specs/camera_shot_select.md`: the selector the director runs to place the camera
    around the two fighters (frame 0x1C0, 1113 insns) — entry gates (§1: `flow_copy16_by_3c`
    rows, atan2 yaw delta, demo/flow gates); simple path (§2) and full path (§3: normalize +
    dot pair, cos15 gates with the flip test, the move-19 reload riding **both** bc1 delay
    slots so the caller's `a3` is provably dead); §4 merge on `flag = sp+0xA8`; §5/§6 placement
    (`f21` initial distance from `TBL[0x38]`, two refinement passes through
    `flow_lerp_pair_by_dist` + `camera_shot_distance`, yaw placement via SDK sinf/cosf); §7
    common tail (floor via `stage_max_height_floor_1_4`, pitch `atan2f` capped at 0xAAA by the
    `movz` — a cap, not a floor; `flow_rot_offset_xyz`, ceiling/layer counters, rise terms
    f23/f24, yaw-diff energy, blend, final stores). Traps: the EE multiply is operand-order
    asymmetric (the gate-equality scenarios need `v = cos15 + 1ulp`); the G-block fields written
    are enumerated.
  - **Stale-stack contract found (§7.1).** The unported `fn_0021B4B8` (reached from the shot
    record's tail through `fn_002187B0`) reads the selector's frame bytes back as float
    inputs: `fn_002185D0`'s f21 prologue save (the floor callee, the jal 0x217D14) → `f15`,
    the blend's f24 save → `f13`, and the `fn_0021CA58` frame the blend's two jal leave at
    `[base−0x20]`. A missing save reads a stale 0 → divide-by-zero → NaN at 0x2CA818/0x2CA848/
    0x1CC9668. The ports reproduce all of them (the selector writes the save slots at the
    floor/blend call sites; `camera_shot_blend` reproduces the `fn_0021CA58` frame via
    `dist_jal`). General rule recorded in `docs/REVERSE_ENGINEERING.md`.
  - Port `camera_shot_select(ram, a, b, flag, sp, call)` in
    `src/fight/camera_shot_select.{h,cpp}`, dispatch entry `P(0x2172E0, 0x1C0, none, …)`; all
    callees ported.
  - **camera_director fixes (regression this port exposed):** the director port had dropped the
    spec §2 `0x21F500(tbl, 0)` clear — invisible while `tbl+0` was already 0, but tekken_force
    enters with 2 and the shot record's `mode == 0` tail gate depends on the clear (214
    mismatching iterations). The director diff test now restores the **full** RAM (zeroed
    stack included) between the two runs, so the port cannot inherit the original run's dirty
    stack — the §7.1 contract is enforced by the test, not by luck.
  - **Verified:** diff test `camera_shot_select` PASS 900 samples on all 17 fight captures
    (fuzzes the gate words, the shot table, the G counters, the flow words; boundary scen
    1–6); `camera_director` PASS 1200 samples on all 19 fight captures incl. tekken_force;
    `camera_shot_helpers` PASS 1100 and `camera_shot_record` PASS 1200 on the same sweep.
    Mutants 30/34 killed, 4 provably equivalent (m13, m29, m30, m33 — proofs in the spec; m33
    carries the director-chain caveat). Full suite 1066/1067 (the one FAIL is still
    `record_scan`, blocker above); `fight_frame_spine` 600 frames PASS on all captures and 300
    on the punch.
- Spec `docs/specs/replay_director.md` + port `0x19C1B0` (J8.1, 2400-group, done 2026-12-20):
  the replay/record director — §1 mode gate (1 = record: `*(*0x3577C0+0x1C)++`; 2 = replay over
  2 fighters stride 0xF20, stream at `f+0xD80` fields [0]=cnt [4]=idx [8]=count [0xC]=frame
  array); §2 frame loop — five store paths, every one stores `base+idx·4` at `0x3577D0+i·4`;
  §3 post-replay (state 2→3 countdown 8, kind-7 starter `19BE08(0,1)` clears the mode word);
  §4 apply block — the `AA060` gate then the delay-slot argument chain (`98DD0(0x19)`,
  `A9050(1)`, `AD730(f0/f1)`, `AEB38(f0/f1)`, `AA0D0(0)`; each callee sees the **post-delay-slot**
  `a0`) and then **returns** (the `b` at `0x19C400` skips the tail); §5 tail (`AABD8`, gates
  `s8@0x3564B8`/`u32@0x2AC868`/`0x356054&0x8F0`, `BB590` called ≤5× vs {1,2,0xB,0x17,0x1A},
  tick≥3 → `9AAE8(0)`,`DE050(0)`,`DFFD8(0)`,`DFFE0`,`DFFE8`→`97888(v0,v1)` — the DFFE8 jal's
  delay slot copies DFFE0's return). Port `replay_director(ram, call)` with dispatch entry
  `P(0x19C1B0, 0xA0, none, …)`; all callees go through the hook (10 already ported).
  - **Two real bugs found by the diff:** (a) the apply chain returns instead of falling into the
    tail (first version ran the tail — caught at `0x2AC868`/`0x357D3C`); (b) the pre-existing
    `scene_mark_via_1bc` port (`0x193A90`, reached via `round_action`) wrote at the `node+0x1C`
    slot instead of **through** the pointer stored there (the jal's delay slot `lw a0, 0x1C(v0)`)
    — its old test copied RAM *after* the original ran, so the byte checks were vacuous; test
    fixed to copy before. The `0x198DD0` dispatch entry now declares frame `0xA0` (the
    original's) so hook callees run below the right frame base.
  - **Verified:** diff test `replay_director` PASS on all 26 captures (fuzzes mode/flag/state/
    countdown/tail gates/tick/kind/getter globals/stream fields; full-RAM restore between runs).
    Mutants 19/20 killed; the survivor (drop tail `DFFD8`) is masked — `DE050(0)` also clears
    `0x3564B8` (`0x1E00AC`) in every tail-firing state, probe-verified; proof in the spec.
    Full suite 1067/1068 (only `record_scan` FAIL, blocker above); `fight_frame_spine` PASS
    600 frames on all captures + 300 on the punch.
- Spec `docs/specs/pause_control.md` + port `0x1A9100` (J8.1, 2400-group, done 2026-12-20):
  the pause control driver — the frame-spine head's step 1, the per-frame manager of the pause
  control block `0x3580A0`. §1 entry (`0x3580E0 = 0` delay slot); §2 the demo gate
  `u8@0x2A8BFC` (the replay-active byte, **not** `+8` — an early arithmetic slip, caught by the
  diff at the sound queue `0x1CCA040`), the per-player enable words `0x357D84/88` gating the
  pad bits `0x356028/2C & 0x800`, the per-state pause-allow table `0x30A288[state·4]`, reason
  select `s2 ? 4 : s5 ? 2 : s6 ? 1` with `s2 = 0x3580D0` read then cleared (delay slot);
  §3 the `0x3580A4` request cancel; §4 dispatch on `0x3580A8` vs `0x3580B0`; §5 unpause edge
  (sound `0x80`, clears, `0x2155E8(i,1)`×2, kind-8 → `0x2B61F4 = 1`); §6 pause edge (`B4 = 0xFF`
  delay slot, the three s2 paths with the `0x1AC8F8` nine-word clear and the `BC = 1` delay
  slot, the quiet gate kind ∈ {9} ∪ states {0x1C, 0xA, 0x18} ∪ (kind 7 && `0x2AF140`), then the
  sound — it plays **unless** kind 8 && `C8 != 0`, and always with id `0x20`: the `0x1A9348`
  delay slot overwrites `a0` on both paths (first port played id 1 on the kind-8 path — caught
  by the diff at the sound queue)); §7 tail (`B0 = AC = A8`, `AC` re-cleared when `0x35606C = 0`).
  Pure accessor callees inlined (spec table); the two sound routines go through the hook.
  - **Verified:** diff test `pause_control` PASS 1200 samples on all 26 captures (fuzzes the
    control block, demo byte, enables, pad bits, state table, kind, `0x35606C`, `0x2AF140`,
    the cleared words; full-RAM restore). Mutants 26/26 killed (`build/mut_pc.sh`). Full suite
    1068/1069 (only `record_scan` FAIL, blocker above); `fight_frame_spine` PASS 600 frames on
    all captures + 300 on the punch.
- Spec `docs/specs/replay_progress_pump.md` + port `0x1A9ED0` (J8.1, 2400-group, done 2026-12-20):
  the replay progress pump — the hit phase's closing-path call (`frame_spine.md` §5.4, arg `a0`
  ignored). Early return when `0x3580BC` (replay pause sub-state) or `0x3580C0` (pause-edge
  marker) is set; kind 7 → `0x26D640(0x10)` (pure slot poke) and **return**; else
  `0x270518(0x10)` (progress float → `0x357C34`) + `0x1A9450(0,0)` (the replay UI driver — not
  a census entry, stays behind the hook; its `a0=a1=0` body runs off `s32@0x3580D4` and the
  slot-107 state). Callees `0x26D640`/`0x270518`/`0x201A88` already ported.
  - **Verified:** diff test `replay_progress_pump` PASS 1200 samples on all 26 captures
    (fuzzes the gates, kind, the `0x270518` inputs, slot-107 state, `0x3580D4/DC`; full-RAM
    restore). Mutants 11/11 killed (`build/mut_rpp.sh`) — the `0x1A9450` call mutant survived
    until the fuzz learned `0x3580D4 > 0` (the capture value takes the `blez` epilogue jump).
    Full suite 1069/1070 (only `record_scan` FAIL, blocker above); `fight_frame_spine` PASS.
- Spec `docs/specs/fighter_sweep.md` + port `0x1AEC50` (J8.1, 2400-group, done 2026-12-20):
  the fighter sweep driver — hit phase §5.3.3's fifth call: `0x1AE5F8` over P0, P1 (pointers
  `0x2A9420/24`, P1 read in the jal delay slot after the P0 call) then the `u32@0x3560E0`
  extra fighters at `u32@0x2A9428 + i·0xF20` (the `blez` gate runs after the two fighter
  calls). `0x1AE5F8` (per-fighter hit-phase routine, single caller, not census) stays behind
  the hook; `0x1B9DF8`/`0x1B9E08` are the pure `fighter_count`/`fighter_at` getters.
  - **Verified:** diff test `fighter_sweep` PASS 1200 samples on all 26 captures (fuzzes the
    count/base, the fighter `+0x4C` gate and the `+0x4C0..` copy targets; full-RAM restore).
    Mutants 8/9 killed (`build/mut_fs.sh`); the survivor (P1 read order) is provably
    equivalent — watch probe: `0x2A9424` is read-only during the run. Full suite 1070/1071
    (only `record_scan` FAIL, blocker above); `fight_frame_spine` PASS.
- Spec `docs/specs/round_loss_pause.md` + port `0x1BC090` (J8.1, 2400-group, done 2026-12-20):
  the round-loss pause driver — called from `0x1BE1D0` (head step 4) when `round_human_lost`
  (`0x357828`) ≠ 0; returns when `0x35606C < 2 && flow_state == 4`; per player: `0x1E8878(s0,0)`
  countdown diff, `0x1DE450(s0,0)` gate (needs the slot word `0x357870+s0·4` ≠ 0 and an active
  UI slot via `0x201BA0`), sub-mode request `0x357D48 = 0x10`, `s1 = (u8@0x2A8BFE == 0) ?
  1<<s0 : 3` (movz delay slot), `0x1E4F68`/`0x1E4EE8` on the s2 sign, `0x1E4F68(s0^1)`,
  `0x1E4D70(s1)`, **pause master `0x3580A0 = 1`**, clear `u8@(0x2A8C0D+s0)`. Pure accessors
  `0x1BB6C8`/`0x1BB590`/`0x197A18`/`0x1A8FA0` inlined; the five helpers (not census) behind
  the hook.
  - **Verified:** diff test `round_loss_pause` PASS 1200 samples on all 26 captures (fuzzes
    all gates + the `0x1E4F68`/`0x1E4EE8` input bytes; full-RAM restore). Mutants 20/20
    killed (`build/mut_rlp.sh`) — the s2-path swap needed the `0x36C2EB/EC` fuzz (the capture
    holds 9/0xA there, the same constants `0x1E4EE8` writes — probe-verified via `ee.watch`
    on `0x36C340`). Full suite 1071/1072 (only `record_scan` FAIL, blocker above);
    `fight_frame_spine` PASS.
- Spec `docs/specs/status_flag_scan.md` + port `0x220D00` (J8.1, 2400-group, done 2026-12-20):
  the movement phase tail — the fight step driver's `0x19A67C` call: memset two local words,
  `local[1−i] = 0x220BA0(fighter i, i)` for i=0,1 (the store index `s2−i` is computed before
  `i++` — a cross), then only when `u32@0x2A8BF8 == 9` the extra-slot loop (`count =
  u32@0x3560E0`, **signed** slt, `0x220BA0(0x1B9E08(i), 2)` ORed into **both** locals), then
  per player `s1`: gated on `0x220600(s1)`, dispatch `local[s1]` bits through
  `0x2206C8(s1, flag)` with table `0x40→0x1B, 1→4, 2→5, 4→6, 8→8, 0x10→9, 0x20→7`. Every
  callee was already ported (`flow_record_fighter_flag_kinds`, `flow_port_is_player`,
  `flow_record_kind_for_players` in `frame.cpp`), so the port is pure C++, dispatch entry
  frame 0. The `0x40`/`0x20` arms are dead in the original (the mask only ever holds
  0x1|0x2|0x4|0x8|0x10 — `0x220BA0`'s only mask writes are ori with those five).
  - **Verified:** diff test `status_flag_scan` PASS 1200 samples on all 26 captures (fuzzes
    the mode gate, count incl. `0xFFFFFFFF`, extra-slot pointers, flag bytes, `+0x29A`,
    player marker, gate inputs incl. pad actives, and dirties the record slot states
    `0x31A1E8+16k+8` so every `record_kind_slot_set` write is visible; full-RAM restore).
    Mutants 23/23 killed (`build/mut_sfs.sh`); two removed as provably equivalent (local
    init value — overwritten before first read; step-4 port gate — re-checked inside
    `flow_record_kind_for_players`). Full suite 1072/1073 (only `record_scan` FAIL, blocker
    above); `fight_frame_spine` PASS.
- Spec `docs/specs/record_slot_pump.md` + port `0x222420` (J8.1, 2400-group, done 2026-12-20):
  the record slot pump — `fn_0019A3E8`'s call with `a0`/`a1` = P0/P1 records (delay slot):
  store `0x1CC9CC0/CC4`, zero `0x1CC9CB8` (jal delay slot), `0x2155C0` returns
  `collision_off_addr()` and the caller derefs it — `flow_set_f_2cc7ac(0.0f)` when
  `u32@0x356C08 == 1` else `1.0f`; then 8 slots at `0x1CC9D30+i·0x40`: `jalr u32@(rec+0x38)`
  with `a0 = rec` when non-zero, then **re-read** `s32 u32@(rec+0x30)` and decrement when
  `> 0` (signed); finally `jal 0x221700` (six 16-byte records at `0x1CC9CC8`, not census).
  Capture: slot fns `0x2225F8/0x2225B0/0x221A08/0x221A58` (slot 3 counter `0x106`), four
  empty. Pure callees inlined; the jalr targets and `0x221700` behind the hook (frame 0x30).
  - **Verified:** diff test `record_slot_pump` PASS 1200 samples on all 26 captures (fuzzes
    the collision word, slot fn ptrs/counters, the stored words, the six `0x221700` records,
    slot 8's counter; full-RAM restore). Mutants 22/22 killed (`build/mut_rsp.sh`) — the
    store mutants needed the fuzz to dirty the capture's already-equal words. Full suite
    1073/1074 (only `record_scan` FAIL, blocker above); `fight_frame_spine` PASS.
- Spec `docs/specs/juggle_wall_tick.md` + port `0x242040` (J8.1, 2400-group, done 2026-12-21):
  the juggle-wall per-frame processor — prologue counters (`0x357AB4/AB8/ABC`, the `0x35735C`
  phase sum with the `1.0` wrap), per-player loop (bone counter loop writing the height diff at
  `+0x68` of both blocks, demo gate, state loop with the arm630/record-builder arms, ceiling
  gained/lost loops, the big loop with the rand gate/lerps/atan2, the tail's `0x73` move-record
  call), epilogue `s32@0x35734C += 1` **returned in $v0** (the frame's caller reads it — the entry
  is `integer`, not `none`). Record loop at 0x242570 runs exactly once (the `bgtzl` after the call
  is always taken). Reset ticks `0x243568`/`0x2433E8` and `0x2436E8` now declare their real frames
  (0x70/0x70/0x10) in the table and are called **through the dispatcher** so nested machine code
  starts at the original's sp (the record builder copies uninitialized stack bytes).
  - **Verified:** diff test `juggle_wall_tick` PASS 2700 samples on all 26 captures (fuzzes the
    masks, gates, state, counters, entry fields, timers, skeleton quads, demo bit; arms the 630
    entries so the reset-tick chain runs; skips menu captures' null skeleton chains). The original
    carries live callee-saved registers into its nested calls (`$fp` = the side's object block,
    the reset ticks' loop residues) and the record builder `0x23BA70` saves them into the records
    — the test replays them: probes at the tick's hook-boundary jal sites snapshot `s0–s7/fp/f20–f31`
    in the original run, `nested_outside` pops them in call order. Mutants 11/12 killed
    (`build/mut_jwt.sh`; `cgained skip 2->1` live — gate not hit by the fuzz). Full suite
    1074/1075 (only `record_scan` FAIL, blocker above); `fight_frame_spine` PASS.
  - **Blocker (dispatcher register fidelity):** the tick reads its callers' stale `f0`/`s0` (the
    gate-miss store `swc1 f0, 0(s0)` at 0x2432D8) and leaves `f0`/`v1`/`LO` modified for its
    caller; the C++ frame chain carries no guest register context, so with the port enabled the
    spine diverges on captures where the tick runs (attract_demo frame 0: the caller's stale `f0`
    = 7000.0f leaks into the next routine). The spine therefore excludes `0x242040` from its leaf
    installs (runs as machine code there, like an unported routine) until the dispatcher can carry
    caller registers into ports; the port is verified by its own test meanwhile. Same root cause as
    the `$fp` record divergence the test's register replay works around.
- **Next:** census order continues: `0x19E7C8`, `0x1AD968`, `0x20DE20`, `0x1FA9E0`, `0x226BE8`,
  `0x253E28`, `0x23C178`, `0x1A16F8`, `0x1A7F58`, `0x2256B0`, `0x241AD8`, `0x182430`, then the
  1-hit entries.

## 2026-12-22 — Qwen's branches merged; the movies fixed (J6.5)

- **Merged:** `qwen/fmv` and `qwen/rig-camera` (30 commits, J8.1 ports: camera, CPU AI tick, frame drivers).
  No routine was ported twice. Open from the second branch: `record_scan` (see its entry of 2026-12-18), and
  `0x242040`, which the whole-frame replay leaves as the original code.
- **Movies, fixed facts** (mpeg2_fmv.md, rewritten): each record interleaves 39 sectors of video with 2 of
  stereo 44.1 kHz ADPCM. The "damaged data" was that sound read as video. The table at 0x31D690 is decoded.
- **Movie player rewritten:** sound, the original's first/end pictures and skip rule, 29.97 pictures per second
  (after the merge it would have shown one per 59.94 Hz tick, twice too fast), FFmpeg optional as D21 asks.
- **Verified:** `t4r_video_tests` passes on all 27 movies (120 pictures each) and on movies 1, 8, 13 and 14 from
  start to end, 0 decode errors. In the app, headless: picture and skip. **Not checked:** the sound by ear, and
  the audio/picture sync of movies 0 and 1, whose first 40 pictures are hidden.
- **Also fixed:** the engine read the rankings defaults from a freed copy of the boot ELF, and it queued 32 ms
  of silence every 16.7 ms tick, so queued audio grew without end.
- **Full suite on the merge** (13bef82, before the movie rewrite, which has its own tests above): 1387 runs on 13
  fight captures and 4 front-end captures, **1384 pass, 3 fail**, all three known before: `record_scan` on
  practice_mode, and `layout_draw` / `layout_small`, which crash on character_select
  (recorded with the mode switch). `fight_frame_spine`: 200 frames, 0 mismatches on all 13.
- **Reporting gap found:** 25 tests print "PASS … 0 samples". `fight_body_two_bone_ik` was read: it does compare
  its 8000 cases and only forgets to count them. The others were **not** read one by one.

## 2026-12-22 — J8.5: the front end starts from the disc, no capture needed

- **What:** the game's own start is ported (`src/fight/boot.*`, facts in [boot.md](specs/boot.md)): the resets, the
  option defaults, the resident resources' requests, and the static constructors, a list of routines at
  `0x2A8BB4` that nothing else calls. Also the load hooks that the menus need (`src/fight/front_hooks.*`,
  layout2d.md §7): help texts, and the common frame with the backdrop and the logo.
- **In the app:** plain `./t4r <iso>` now goes title (older stand-in) → **ported main menu** → **ported options
  page**, or → the older select and fight. `--screen front` without `T4R_MENU_SEED` starts at the ported menu.
- **Verified:** 8 new diff tests pass. The menu, the menu with another entry chosen, and the options page are
  pixel-identical to the same screens started from the main_menu capture. Mutants: 22 of 23 caught; the last
  changes a column that nothing reads.
- **Harness fixed:** `run_state` on an address without a port compared the original with itself and passed. It now fails.
- **Not done:** the first run's difficulty choice counts as already made, because its screen isn't drawn yet.
  Hooks without a port: `0x1DC3A8`/`0x1DC508` (pad icons in texts), `0x213890` (a fight layout), `0x249808`.
- **Next:** the select by the real mode switch (mode 6), then the title (mode 1), then logos and movies (modes 5, 8).

## 2026-12-22 — J8.5: the character select from the disc, through the game's own launch (verified)

- **Angelo's requirement (D22):** Story Battle, Tekken Force and the rest must work as in the actual game. The
  older `ModeScreen` ladders and fights do not count as done.
- Ported (menus.md §10): the launch `0x1DD7F8` for all kinds, the random ladder, the step script, the select's
  requests, pictures and draw state, the fighters' file pump. Code: `src/fight/mode_launch.{h,cpp}`. The app no
  longer needs the character_select capture: the menu enters mode 6 with the ported switch `0x1978D0`.
- **Verified:** tests `mode_launch`, `mode_select_setup`, `mode_select_stream`, `mode_fighter_pump` on main_menu and
  character_select, `mode_select_pictures` on character_select: 0 mismatches. In the app (`--screen front --frames
  420 --pad 200:down,230:cross`, with `T4R_FRONT_DUMP`), the RAM has the capture's sub-state, draw flags (0xF001F)
  and game block (0 of 26 words differ). The screen shows the same portrait, panels, grid and timer as the
  capture's screenshot (compared by eye). Picking a fighter loads both fighters' files and requests mode 4.
- Mutants: 33 of 35 caught. The two left cannot be told apart with this disc's data (character 9 is in no ladder
  pool; every palette has a multiple of 16 colours).
- The full suite on the commit before (9ad20f3): 1396 of 1399 pass; the 3 failures are the known ones (`record_scan`,
  `layout_draw`, `layout_small`).
- **Seen, not fixed:** the fight that follows is the older screen: in a headless run (`VK_DRIVER_FILES` lavapipe,
  `SDL_VIDEODRIVER=offscreen`) of ARCADE and STORY the stage is far away and no fighter is in view.
- **Next step:** mode 4 on the same live RAM instead of `ModeScreen`: the loader's per-kind hooks `0x202D78` for the
  fighter, stage and motion files, the set-up of `0x1DEB40`, the ladder builders (`0x1E8950` arcade, `0x1E9438` story,
  `0x1E9728`, `0x1E98E8`), then the after-fight flow. Then mode 7 (TEAM, VS), Tekken Force (captures `tekken_force`),
  Story's intros and endings (`story_battle`, `story_intro_law`).

## 2026-12-22 — J8.5: the game's ladders for Arcade, Story and Tekken Force (verified)

- `src/fight/ladders.{h,cpp}` ports the builders `0x1E8950`, `0x1E9438`, `0x1E9728` (modes.md §5.4). Test
  `ladder_builders`: 530 samples on main_menu and on story_battle, 0 mismatches, every file that has a story. 13 of 19
  mutants are caught; 4 of the others touch cases the disc's data does not have (a 0xFF costume mask, stage 11 in a
  pool), and 2 (inferred) need costumes or characters a save unlocks.
- The live select already calls them, so the game's own RAM now holds the right ladder after a pick. The older
  `ModeScreen` still builds its own and does not read it.
- **Size of the rest (measured from the call graph, direct calls only):** the 31 states of mode 4 (table `0x30D320`),
  the loader's hooks and the handlers of modes 1, 5, 7, 9, 0xB and 0xD reach about 800 unported routines, 60,000
  instructions. The live-fight state 13 alone is 307 routines, 28,000 instructions.
- **Next step:** mode 4's states 0 to 5 (set-up and loading) on the live RAM, with the loader's fighter and stage
  hooks; then 6 to 13 (intro, rounds), 14 to 24 (after the fight), 25 to 28 (`0x249940`..`0x249D10`; state 28 is the
  one the `story_intro_law` capture is in).

## 2026-12-22 — Mode 4's set-up states, read but not ported

- Full suite on 211164c (the select): 1421 of 1424 pass, the 3 failures are the known ones; pushed to `main`. The
  ladders commit (658e610) passed its own test and still needs a full suite run before it is pushed.
- Angelo asked to go on with the real fight and modes. Nothing of the states below is written yet.
- **Read in Ghidra (not tested).** `0x1DEB40` calls the current state's routine with G = `0x2A8BF8` and repeats with
  the pending state while the routine returns non-zero. A state requests the next one with `0x197A18`.

| State | Routine | Work | Next |
|---|---|---|---|
| 0 | `0x1DECA0` | `0x1BB6C0`(u8 G+5), `0x23A2E0`, `0x233328` | 1 |
| 1 | `0x1DED90` | the kind's ladder builder, u8 G+0xE = 1, the kind's current fight (`0x1E89C8` arcade and time attack, `0x1E9510` story, `0x1E8E18` VS, `0x1E9090` team, `0x1E98F0` survival, `0x1E9798` force), then each fighter's file (+0x48) and byte +0x4A | 2 |
| 2 | `0x1DEFE8` | `0x1DF0B0`, `0x1DE9E8` | 3 |
| 3 | `0x1DF1E8` | resets, picture memory by mode | what `0x1DEA00` returns |
| 4, 5 | `0x1DF248`, `0x1DF2B0` | the VS screen's files, then its set-up (skipped for kind 10) | 5, 6 |
| 6 | `0x1DF540` | asks for the fighters' files (`0x202608`), the stage's (`0x202930`) | 7 |
| 7 | `0x1DF620` | the VS screen `0x1DF300` until all is loaded and 0xB4 frames passed, or Start | 8 |
| 8, 9 | `0x1DF720`, `0x1DF7B8` | drop the VS screen; load and set up the fight's 2D | 9, 10 |
| 10, 11 | `0x1DF830`, `0x1DF920` | who is a CPU, the timer, the round's start | 11, 12 |
| 12 | `0x1DF968` | choose the intro by kind, fight number and characters | 13 |
| 13 | `0x1DFE80` | the fight `0x19AA48`; from result 0x1D on, the kind's after-fight step (`0x1E8B08`, `0x1E95D8`, `0x1E8E80`, `0x1E91B0`, `0x1E8C38`, `0x1E99E8`, `0x1E8DE8`, `0x1E8D70`, `0x1E9808`) | by kind |

- **Next step:** port states 0 to 3 with their 47 or so helpers (2,300 instructions), test them on the captures, then
  states 4 to 9 with the loader hooks. In the app, `FrontScreen::draw` should run `0x1DEB40` in mode 4 instead of
  opening `ModeScreen`.

### Mode 4's states 0 to 9 and 11, and the VS screen (J8.5, 2026-12-22)

- **Ported and verified** (docs/specs/fight_states.md): the handler `0x1DEB40`, the next fight of every game kind
  (`src/fight/match_setup.*`), the loading states (`src/fight/fight_load.*`) and the VS screen's animation
  (`src/fight/vs_draw.*`). Tests `match_next*`, `match_states`, `load_*`, `vs_screen*`, `vs_heading`: 0 mismatches on
  the captures tried (main_menu, story_battle, team_battle, tekken_force, loading_screen_before_match_match2; not every test
  on every one).
- **Not wired in the app yet.** After the character select the app still opens the old `ModeScreen`.
- **A trap for tests:** random progress bits make the original divide by zero or call address 0, because costumes always
  open in order. Set the bits in order and run `0x1E2CC0`, as `diff_match_setup.cpp` does.
- **Next:** the VS screen's drawer `0x1FA4E0` (about 1,300 instructions unported under it), state 10 `0x1DF830`
  (about 950), state 12 `0x1DF968` (about 500), then run `0x1DEB40` in the app in mode 4.

## 2026-12-22 — J8.5: the VS screen runs in the app, from the disc

- **Verified.** The full suite on the ladders commit (f471afa): 1422 of 1425 pass; the three failures are the known
  ones (`record_scan` on practice_mode, `layout_small` and `layout_draw` on character_select).
- **Verified** (diff tests `load_stage`, `fade_step`, `mode_switch`): the stage's file pump `0x202948`, the screen fade
  `0x250DA8`, and the mode switch's resources for every mode (loader.md §7.7).
- **Seen in the app** (`--screen front`): after the Arcade select, mode 4 runs on the live RAM through states 0 to 8: VS
  screen, loading, white fade; then the older fight starts with the game's own opponent and stage. VS Battle
  reaches loading as well.
- **Still stand-ins.** From state 10 on, the older `ModeScreen` fight. The stage's water (`0x23F980`) and the loader hooks of
  the fight's kinds aren't ported, so their files load without set-up.
- **Story's opening scenes (states 25 to 28)** are the game's own: pictures, subtitles, fades, Cross and Start, from the disc
  (fight_states.md §5). Without sound (J8.7) the voice counts as over at once, so a picture leaves 30 frames after its last row.
- **Text fixes that touch every screen**: fonts 6 to 8 used the width table of the font before them and were added to the picture
  instead of blended; both corrected (text.md §5.1). The pad-button icons are drawn (text.md §6).

## 2026-12-22 — J8.5: a fight's start (states 10, 12) and every file of a fight, from the disc

- States 10 and 12 are ported (`src/fight/round_begin.{h,cpp}`, `docs/specs/fight_states.md` §6): the rounds' set-up, the
  entrances, the score, the sounds. Tests `begin_*` (captures story_battle, practice_mode).
- The loader's post-load hook `0x202D78` has no declined kind left: the fighters' files are in `src/fight/rig_load.{h,cpp}`
  and the stages' in `src/fight/stage_load.{h,cpp}` (`docs/specs/loader.md` §8, §9).
- **Verified:** `hooks_rig` (28 files), `hooks_stage` (18) and `hooks_other` (48) replay RAM images taken just before each hook of an
  Arcade match: 0 mismatches. `hooks_stage` on all 24 stage numbers (8 kinds each): 0 mismatches. The images come
  from the disc by the app's own loading; they stay in `build/`.
- Two older ports were wrong and are fixed: `0x20AEC8` wrote its list into the stage's link file, and `0x2569C0` did not store the
  end of its chains (loader.md §9.5).
- The Arcade flow now runs from the title to state 13 in the game's own RAM. State 13 (`0x1DFE80`, the fight's frame) is still
  the old stand-in on screen: **the next step** is to run it, and the round-end states, on that RAM.

## 2026-12-22 — J8.5: the live fight (state 13) runs from the game's own RAM, and the app draws it

- **Ported:** everything the fight's frame reaches in the captures but the replay's slow motion and two mode-specific groups (below):
  `src/fight/round_start`, `fighter_pose`, `camera_shots`, `hit_sparks`, `fight_reset` (specs of the same names).
- **Verified** (`mode4_frames`: the handler `0x1DEB40` against the port from a RAM image, all RAM below 0x1F00000 after every frame):
  21 captures, 200 frames each, 0 mismatches: fights, KOs, transitions, replay, practice, survival, time attack, team battle, Tekken Force, the demo.
  `story_intro_law` can't run there: the original traps on an unaligned store at `0x1EC964` after 6 frames.
  Routines without a port run as the original in this test, and it names them.
- **Seen in the app** (`--screen front`, Arcade): select, VS, loading, the round's intro, then the fight, drawn by `src/app/live_fight.{h,cpp}`: stage,
  fighters, lights, camera and HUD all read from that RAM. It replaces the old `ModeScreen` fight in this flow.
- **Older ports fixed on the way:** `0x19D8D8` (a sign-extended word compared with a zero-extended one), the frame size of `0x1DEB40`.
- **Suite** (1,489 jobs): the known three fail (`record_scan` on practice_mode, `layout_small` and `layout_draw` on character_select). Ten
  more failed on the build it ran on; all ten pass on this one, rerun one by one. The full suite was not rerun on this build.
- **Without a port still, and reached by the captures:** the replay `0x198130` and `0x2692E8`; practice's `0x20DE20`, `0x1AD968`, `0x19E7C8`; Tekken
  Force's `0x260A20`, `0x2602C0`, `0x21BFF8`, `0x1C0870`, `0x1B90B8`, `0x1B4198`. In the app these do nothing.
- **Tools:** `T4R_MODE4_WATCH=<addr>` prints who changes a word and the ports' call chain; `T4R_MODE4_PROBE=<addr>` prints the original's calls.
- **Next:** the replay, then the states after a fight (14 to 24), then practice and Tekken Force.

## 2026-12-22 — J8.5: the replay's slow motion and the stage's debris

- **Ported** (`src/fight/replay`, [specs/replay_motion.md](specs/replay_motion.md)): `0x198130` and its bones, roots, rig and cloth; `0x2692E8`, the film's sounds,
  sparks and messages; `0x23F100` / `0x23EA40`, the debris.
- **Verified:** `mode4_frames` on the eight round-end and replay captures (200 frames, 0 mismatches), and three new tests for what they don't reach:
  `replay_motion` (200 random moments), `cloth_normals` (4 captures with a cloth), `stage_debris` (all captures; pieces appear in 6).
- **Not seen in the app yet.** No round has been played to its end there.
- **Next:** `0x1A8A78` (at a KO), the end of a match (`0x1DC508`, `0x2227F8`), practice (`0x20DE20`, `0x1AD968`, `0x19E7C8`), Tekken Force.

## 2026-12-22 — J8.5: Tekken Force's waves, in progress (branch `integrate/qwen`, not on `main`)

`0x2602C0` and its 35 callees (waves, event scripts, items, doors, notes) are written: `src/fight/force_waves.*`, test `force_waves` on
`tekken_force`. **The test still fails**: 1416 samples, 36 mismatches. The ones printed are all in iteration 8, where an event brings the partner
in (`0x19A248`, `0x182430`, `0x1833D0`, `0x182B08`): partner +0x78, +0x600, +0x608, +0xE04, carried into the next frames. Cause unknown.

- Next: `T4R_MODE4_WATCH=2AA548` with `force_waves` names the port that writes +0x78; fix; then write `docs/specs/tekken_force.md` §5 (the
  facts are only in the code so far); then the drawing `0x260A20`.
- Quirks found: an entering enemy looks for room only against the first other standing enemy of the list; the next item is read before the
  item's own routine runs.
- Full suite on 8bf0d82: **stopped early, not a result** (about 190 of 1507 jobs). `mode4_challenger` on `practice_mode` had failed with 0
  mismatches in 24 samples; not looked into. Run the suite again.

## 2026-12-22 — J8.5: results, the quick character select, Tekken Force's targets and camera

Ported and matched against the original, 0 mismatches:

- **Main mode 12, the results** of team battle, time attack and survival, with their drawing ([specs/results_screen.md](specs/results_screen.md),
  test `results_frames`, on the captures of the three modes).
- **Main mode 7, the quick character select** of VS and team battle ([specs/quick_select.md](specs/quick_select.md), test
  `quick_select_frames`). Its drawing was tested on a state the app made (spec §5), as no capture of it exists.
- **Tekken Force:** whom the player faces, the crowd's pushes, the camera ([specs/tekken_force.md](specs/tekken_force.md), test `force_targets`
  on `tekken_force`). The two-fighter push now shares its solver with the crowd's.

Seen in the app (`--screen front`): the menu's TEAM BATTLE goes to the game's own select, choices are made, and the fight starts.
**Not proven:** a whole team battle to its results from the menu. The full suite on this build is still to run.

**Without a port:** Tekken Force's waves `0x2602C0` and drawing `0x260A20`, so a Tekken Force fight is not playable; practice's routines; main
mode 13; the films' player in the app; `0x1DC508`, `0x2227F8`, `0x236018`, `0x1A6348`.

## 2026-12-22 — J8.5: the end of the game, the screens before the title and the records

Ported and matched against the original (specs `ending.md`, `opening.md`, `records_screen.md`):

- main mode 9, the champion's screen and the staff's names; modes 1 and 5, the logo and the notice (test `ending_frames`);
- main mode 11, the records' pages and the entry of a name, and the start of the save (test `records_frames`).

The app runs these modes on the live RAM (`src/app/text_screen.cpp`) and draws them. Seen in test images forced into those modes: the
champion's screen, the names, CONTINUE?, GAME OVER and a time attack page. **Not proven**: a whole arcade or story run from the menu to
the names, and the records' drawing against a capture (none exists).

The records' test found a bug in the camera's shots: at the end of its time, only type 9 starts again and only type 8 is cleared
(`0x21B4B8`); every other type was put back to frame 0. Fixed; the camera's tests, `mode4_*` and 200 whole frames pass again.

Full suite on the build before these ports: 1499 jobs, 1496 pass; the three known failures (`record_scan` on practice_mode,
`layout_small` and `layout_draw` on character_select). The new tests ran on their own.

Still without a port: the results (mode 12, in progress), modes 7, 8 (films' player in the app) and 13, the options' sub-pages, practice,
Tekken Force; `0x1DC508`, `0x2227F8`, `0x1A6348`, `0x24CCD0`. A mode without a port goes back to the main menu.

## 2026-12-22 — J8.5: whole matches play in the app; the states after a fight

- **A fight now plays in the app** (`--screen front`, Arcade): the two fighters move, hit and are hit, rounds end by KO or time, the replay cuts between its
  cameras, a won match goes on to the next opponent. Before this, nobody moved: the pass over the live parts (`0x2157D8`) never ran, because the app
  called only mode 4's handler and not the rest of the main loop.
- **Ported:**
  - `src/fight/main_loop`: the main loop's pass around the mode's handler ([specs/main_loop.md](specs/main_loop.md)). The app runs its head, the mode, its tail.
  - `src/fight/film_modes`, `src/fight/effect_nodes`: the replay film's five modes; what sparks, dust and the sun's flare do each frame.
  - `src/fight/stage_scene`: the stage's moving objects ([specs/stage_scene.md](specs/stage_scene.md)).
  - `src/fight/fight_moments`: the wall and balcony changes at a KO, throws, jumps, wall sparks, the continue scene ([specs/fight_moments.md](specs/fight_moments.md)).
  - `src/fight/fight_end`: states 14 to 24, 29 and 30, the end of a match in every mode, the record tables ([specs/fight_end.md](specs/fight_end.md)).
- **Verified** by differential tests, 0 mismatches: `main_loop_frames` (the whole pass, 60 a capture, all captures; it leaves out the kernel's timer words and
  the backdrop video's reader), `film_modes`, `effect_nodes`, `motion_file_frame`, `stage_scene`, `fight_moments`, `fight_end`.
- **Older ports fixed on the way:** the winner's camera read the winner (`0x2A8C24`) as a word where the original reads a byte, in two places of
  `src/fight/camera_shots.cpp`; the stack place of `0x19AA48`'s inner calls outside state 13.
- **Verified over whole frames** (`mode4_game_over`, `mode4_challenger`, `mode4_continue`): continue, game over and the challenger, 1,300 frames each from
  `ko_match1` and `survival`, 0 mismatches, up to the change of main mode.
- **`0x22B6A0` stays without a port on purpose:** the app and the tests catch it there to draw the text queue.
- **Known glitch:** the hangar's and the airport's background shows torn white patches in the app. Not looked into.
- **Without a port still:** Tekken Force's `0x260A20`, `0x2602C0`, `0x21BFF8`, `0x1C0870`, `0x1B90B8`, `0x1B4198`, `0x1B3D18`; practice's `0x20DE20`,
  `0x1AD968`, `0x19E7C8`; the results pages (main mode 12), the endings (9), the title and name entry (11).

## 2026-12-22 — Graphics first (J8.6), and the display list drawn as it is

Angelo (2026-12-22): before Tekken Force, make the picture as accurate as possible (effects, people, props,
water, clothes, textures, z-fighting) and fast; then sound; then the other modes and menus with the original's
flow. His list: missing effects and stage life; missing clothes and broken textures; flickering; a leftover
square between the character select and the fight; the previous slide showing in the prologue's fades; the story
loading screen stuck from the third fight; the opponent standing inside the player in the intros; no opening
film or demo when the menu times out; the story's interludes to confirm.

- **New: `src/gs`** draws the game's own VIF1 chain ([specs/gs_core.md](specs/gs_core.md)). With the developer
  VU1 interpreter it reproduces the original's frame on six save states (compared by eye with their
  screenshots). It replaces the rebuilt scene of `src/scene` and `src/render`.
- **Ported, `0x196940` and the fighters' passes:** `src/fight/draw_list`, `draw_fighters`, `draw_nodes`, `draw_scene`, `draw_effects`
  ([specs/draw_pass.md](specs/draw_pass.md) §4 to §7): stage, clipping, shadows, water, props, bystanders, sprites, fog, blur, trails, hit rings.
  **Verified** by `draw_builders` on eight captures: every packet and all RAM equal to the original's, 0 mismatches. Not reached by
  the captures: `0x209EE0`, `0x209E88`, `0x23E400`. Nothing of it is in the app yet.
- **Next:** the 2D's own emitters (`0x250988`, `0x22B6A0`, `0x27FDE8`; the layouts already write to the list), the engine's own versions of the VU1 programs, then connect all to the app and measure.
- The movie player works, but mode 8 (films) and mode 13 (the demo) are not in the app's flow yet, and mode 2
  cancels the timeout. That is why nothing plays.

## 2026-12-22 — J8.6: the fight's picture is the game's own; the films and the attract loop play

- **Priority (Angelo, 2026-12-22):** the picture and the speed first, then the sound, then the other modes and the menus with the
  original's flow. Tekken Force waits for that.
- **The picture.** `GamePicture` draws the live fight from the display list the ported draw pass (`0x215600`, draw_pass.md §8) builds in
  RAM, through `gs::Geometry` (VU1) and `gs::Gs`. Stages, people, water, sparks, clothes, shadows and lamps come from it; the old
  `LiveFight` renderer is gone. **Verified**: `draw_ready`, 8 captures, 0 mismatches; frames of 6 captures and of a whole story viewed.
  Consecutive frames of 3 captures show steady motion and no surface that comes and goes.
- **Speed**, a frame offscreen on this machine at a throttled clock: 7.6 to 10.8 ms (worst 15.1), from 18 to 23 before.
- **The front end** (`--screen front`, now the default) starts in main mode 5: notice, opening film, menu; idle, logo and demo fights;
  mode 8 plays the films. `T4R_BOOT_MODE=2` starts on the menu. **Verified by viewing**: a story from the prologue to the ending film
  (`T4R_QUICK_WINS=1`). Story has scenes only before the first fight and after the last (modes.md).
- **Fixed on the way:** the fade was stepped twice a frame; pictures were cached by address and never read again (old slides, old VS
  faces); the select's video was drawn once with the fight's scales; the fast `fmadd` lost the overflow rule (caught by 8 tests).
- **Pause:** the menu, the command list and the controller setup are ported and drawn. **Verified**: `paused_frames`, `pause_page`,
  `pause_page_keys`, `pause_page_plain`, `pause_page_draw`, `move_list_frames`, `fight_windows`, 0 mismatches; and viewed, with "return
  to mode select". `pause_menu_tick` chose the wrong menu with two human players (fixed). Practice's menu (`0x1BE5D0`, `0x26EB50`,
  `0x26D508`, `0x26F500`) and its recording (`0x1AD968`, `0x24A750`) are not ported.
- A crash after skipping a story's prologue: the scene's drawn flag (`0x2D6C40`) outlived the scene. The app now clears it every frame,
  as `0x249A68` does.
- The menu's entries were tried one by one: `docs/KNOWN_DIFFERENCES.md` has the list.

**Next step:** the sound (J8.7); then practice and training, the options' pages, the Theater, Tekken Force.

## 2026-12-22 — Handoff to the next session: start here

**Where the work is.** Branch `integrate/qwen`, worktree `/mnt/DATA2_LINUX/big_projects/tekken4-decomp-integrate`, pushed to `origin`. `main`
(the main checkout) is 14 commits behind it, so **its copy of this file is old**. `integrate/qwen` isn't merged because of the WIP commit
350a9a4: its test `force_waves` has a mismatch (Tekken Force). To publish once that is settled:
`git merge --ff-only integrate/qwen` in the main checkout, then push. Leave alone the worktrees `../tekken4-decomp-fmv` and
`../tekken4-decomp-qwen`, the stash on `main`, and the opencode and `flash_serve` processes.

**What Angelo asked for, in order** (2026-12-22): 1. his nine points on the picture and the flow; 2. the sound; 3. the other modes and the
menus, each with the original's whole flow (D22: a stand-in isn't done). Point 1 is done but for his own check. He has the preview
`build/release/t4r-linux-x86_64-20261222b` in the main checkout, and hasn't answered on it yet. Open in it:

- The opponent drawn inside the player in the intros was **not seen again**; its cause was never found on its own. He was asked to look.
- The preview was only run without a window. No real display or gamepad was tried.
- Speed: 59.9 frames a second in a fight on the idle machine, about 35 with 14 test jobs running.

**Tests.** Full suite on c2f4ef5: running when this was written; result in `build/scratch/v16.out`, one line a test in `v16.txt`. Known
failures: `record_scan` (practice_mode), `mode4_challenger` (practice_mode), `layout_small` and `layout_draw` (character_select, a division by
zero in the test when a list is empty). `pause_page_draw` (practice_mode) fails there too and is fixed since: practice loads another page.
The suite before it (v15) had only those four in 1,511.

**Next: the sound (J8.7).** `docs/specs/sound.md` has the banks, the streams and the RPC commands; `src/audio` opens the device, and the films
already play through it. The fight already makes its requests: `0x2248A0`, `0x224C60`, `0x224B78`, `0x224758`, `0x224EF0`, `0x222F80`. In
`src/app/text_screen.cpp`, `menu_outside` and `fight_outside` answer some of them with nothing. Not known yet: which bank goes to which slot
(`0x2241B4`, `0x224230`), what plays the music and when, and the meaning of several commands (sound.md §6, §7).

**Then:** practice (`0x1BE5D0`, `0x26EB50`, `0x26D508`, `0x26F500`, `0x1AD968`, `0x24A750`, `0x20DE20`, `0x19E7C8`, `0x1AC228`; drawn by `0x24DDD0`, `0x26F310`) and training (`0x24EF20`);
the options' pages (draws `0x274A68`, `0x275518`, `0x2772C0`, `0x278C20`, `0x275D28`, `0x277B80`); the Theater (`0x213518`); Tekken Force (tekken_force.md §5,
`0x262640`, `0x260A20`, `0x2602C0`; a black screen today); whole runs of arcade, time attack, survival and team; VS with two pads. Smaller:
the beach's wet sand is too dark (gs_core.md §5); plan §7 and the milestones don't have the new priority yet.

**Tools in the worktree's `build/scratch/`** (not in git). First, in every command: `. build/scratch/env.sh` (enters the worktree, sets the disc).
Run the rest with `docker/dev.sh sh build/scratch/<script>`:

- `bg.sh` with `T=<target>` builds. Never build two targets at once: they share libraries.
- `film.sh <name> <frames> <pads>` plays from the menu and writes PNGs to `film/<name>/`; `BOOT=5` starts at the notice. Story is
  `230:cross,500:right,560:cross`; the menu's other lines need `200:down` and so on first. `T4R_QUICK_WINS=1` wins rounds on time, `T4R_FRAME_STEP=20`
  keeps every 20th frame. `sfilm.sh <capture> <frames> <pads>` starts from a capture in `build/sv/`.
- `addports.py <file>` adds entries to `dispatch_table.cpp` (examples `e44.py` to `e47.py`; add the `#include` by hand). A port's frame size
  must be the original's, or nested routines read other leftover stack words.
- `verify.sh <harness copy> <out> <jobs>` runs the full suite, about an hour. `one.sh` and `pg.sh` show single tests side by side.
- `--frames` runs are not paced: measure real speed without it.

## 2026-12-22 — J8.7: the sound plays in the app

**State.** The game's own sound requests now reach a native version of its I/O processor driver and of the sound chip (sound.md §6.4, §8, §9). The
stand-ins for sound in `text_screen.cpp` are gone. Pieces: `src/audio/spu2`, `src/audio/sound_driver`, `src/fight/sound_frame`, `src/audio/sound_system` (threads, disc).

- **Verified**: `sound_driver_run` (the original driver's own code, sample by sample, six seeds), `sound_reverb_set` (every register), `sound_frame_steps`
  (590 samples), `main_loop_frames` with `0x222958` in it (20 frames each from practice, story and survival).
- **Verified** without a sound card (`T4R_SOUND_WAV`, `T4R_SOUND_DEBUG=1`): menus give their effects and no music; the select screen plays bank 0x31 track 0; a
  fight starts its stage's track, the announcer's and fighters' voice files, the interlude at a round's end and the fade after it; the story's narration
  files play in turn; the attract demo has music. In real time through SDL's disk driver: no gaps but the loads.
- **Not verified**: nobody has listened to it, no real sound card, no side by side with a recording of the console. The chip's own arithmetic (interpolation,
  reverb filter) is from public documentation: both sides of the test use the same chip model. Sound in practice, training and the options' pages: none, as
  those screens are stand-ins. The films' sound doesn't go through the driver.
- The two driver tests used to pass with 0 samples when `T4R_DISC` wasn't set. The harness now sets it from its argument.

**Tests.** v16 (c2f4ef5): 1,519 jobs, 1,514 pass; the 5 failures are `record_scan`, `mode4_challenger`, `pause_page_draw` (practice_mode; the last fixed since),
`layout_small`, `layout_draw` (character_select). v17, with the sound: running, `build/scratch/v17.out`.

**Next: Tekken Force** (Angelo, 2026-12-22: "1. audio 2. tekken force"): tekken_force.md §5.

## 2026-12-22 — J8.7: Tekken Force plays its four stages

- **Fixed:** only the first event of a stage's script was linked, so no enemy came (d76a872).
- **Ported and verified** (`force_draw`, `force_panel`, `force_setup`, `menu_modes`, `menu_notice`, `draw_builders` for `0x262640`; 0 mismatches): what the mode
  draws, its panel, the end of a stage, the names after the last one, the items' models each frame (tekken_force.md §5, §6), the menu's list of
  modes and its notice. The 2D object types 3 to 10 are drawn now (layout2d.md §2.7).
- **Seen in the app** (`T4R_FRAME_DIR`, no window): stage 1 for about 5,000 frames, with waves, labels, bars and reinforcements; the first 1,200 frames of
  stages 2, 3 and 4, reached by writing the stage's number (`T4R_FRONT_POKE=700-1000:2A8C28=<0..3>`, a new developer aid).
- **Not seen yet:** a stage's end page, the way from one stage to the next, the names. The black under the names is drawn by the app from the
  game's state (`0x2D8790`), untested.
- Ported after that: `0x1DC508` (button pictures), `0x221CF0`, `0x18CAF8`, `0x239520` (debris that flies); 0 mismatches.

**Tests.** v17 (before the Tekken Force work): 1,522 jobs, 1,518 pass, the 4 known failures. The full suite hasn't run since.

### 2026-12-22, build `20261222c` for Angelo; practice on hold

- **Angelo's word (2026-12-22):** hold practice for now; they want to try the new build, and its flow must be the original's, intro included.
- Build: `build/release/t4r-linux-x86_64-20261222c` in the main checkout, from the commit of this entry's Tekken Force item (made in a clean worktree, so without
  the practice drawing). Tried as packaged, offscreen, frames looked at: with no input the notice, the opening film (120 s), the logo, a demo
  fight, the records, a second demo, the logo again; with Start, the film skipped to the menu; STORY's prologue and first fight, ARCADE and
  SURVIVAL's first fights, TEAM's select, TRAINING's fight, TEKKEN FORCE's first waves, the pause pages, OPTIONS' first page.
  Each of these runs' sound was written to a file and isn't silent; nobody has listened to it on a real card.
- Fixed: the app never filled the pad driver's record of port 0 (input.md), so the game took player 1's pad for missing: the logo said INSERT
  COIN instead of PRESS P1 START BUTTON (checked against the `title_press_start` screenshot).
- Practice (J8.8): the page of settings and the recorded moves are in (`09d09b6`, `docs/specs/practice.md`). Its drawing
  (`src/fight/practice_page.*`, tests `practice_page`, `practice_lines`) came after the build (practice.md §3, §4).
- **Tekken Force plays to its end.** The bot runs had all stopped at the same place, a beaten last enemy: `0x263DE8` had no port. Ported with
  `0x263098`, `0x262F50`, `0x25C0B0`, and for the names `0x263338`, `0x25FE80` (tekken_force.md §6.3, §6.4). Tests on `tekken_force`:
  `force_clear_begin` 200 samples, `force_names_begin` 60, 0 mismatches. The packaged build with the bot (`T4R_FORCE_BOT`), frames looked at:
  stage 3's end, its bonuses, stage 4; stage 4's end, the four scores, the dedication, the names, Heihachi's scene, the records, the notice.
  The logs show stages 1 and 2 going on to 2 and 3 too. Not checked: a person playing it, losing, the pictures against the console.
- The full suite v18 (1,537 jobs, at `76cebab`): only the 4 known failures (`record_scan`, `mode4_challenger` on `practice_mode`; `layout_small`, `layout_draw` on
  `character_select`). 18 jobs that a pause of the container had timed out were run again and pass.

### 2026-12-23, Angelo tried `20261222c`

- "Most of the stuff worked without problems". **Order from here (Angelo, 2026-12-23):** the rest of the menus (Practice and Training, the pages
  under Options, Theater), then a proper Linux port with 3D acceleration instead of software rendering. Angelo plays through Tekken Force,
  Arcade, Time Attack and the other modes: no whole-mode run-throughs by the agent.
- **Practice and Training are in** (J8.8, practice.md §5, §6; `src/fight/practice_frame.*`, `training.*`, `move_list.cpp`): the frame `0x1AD968` with the recorder, the marked
  moves, the hits' figures, the dummy's 26 behaviours, the demonstrations, the saved moves' files; Training's `0x1D3F90`, its window of commands `0x24A750`, its table
  of times with the name's entry. Tests, all 0 mismatches: on `practice_mode`, `practice_frame` 706 samples, `practice_hits` 1,000, `dummy_buttons` 1,000, `practice_card`
  176, `practice_leaves`; on a RAM dump of our own training (`T4R_FRONT_DUMP_AT`, `build/sv/o_training`), `training_frame` 800, `training_name` 1,000, `training_leaves` 172,
  `training_draw` 120, `command_window` 500, `crowd` 120. In the app, frames looked at: the page of settings (lines, values, help), the dummy set to guard and guarding, the
  recorder's line, the notice about personal combos; Training's commands and clock, and, with the last step reached by `T4R_FRONT_POKE`, the table and a name written.
  Not checked: a take recorded and played back in the app, a personal combo kept (no memory card yet), anything against the console.
- **Options is in** (J8.8, menus.md §3.5, §3.6; `src/fight/options_pages.*`, `options_draw.*`, `records_page.*`): GAME, SOUND, CONTROLLER, RECORDS, DISPLAY and CARD, their entrances
  and draws. Tests on `options_menu`, all 0 mismatches: `options_pages` 1,900 samples, `options_entrances` 1,120, `options_pages_draw` 400, `records_page` 1,100, `records_page_draw` 160.
  Seen in the app: all six, with values changed. The stand-ins `src/app/options_screen.*` and `menu_screen.*` (`--screen options`, `--screen menu`) are gone.
  LOAD and SAVE DATA call `0x1E2C60` and `0x1E2C40`, the card's job, which has no port. Next: Theater, then the card with its files on the PC, then the GPU renderer.
- **Theater is in** (J8.8, `docs/specs/theater.md`, `src/fight/theater.*`): tests on a RAM of our own app in mode 13, 0 mismatches: `theater_parts` 3,020 samples, `theater_draw` 300
  (42,777 GS items). Seen in the app: the menu, the films' grid, the opening film, KAZUYA's prologue, a song played and stopped, EXIT. Its unlocked state was poked in
  (`T4R_FRONT_POKE`). Not checked: coming back from a film or a fight, the EMBU fights, the replays' list with replays (needs the card), anything against the console.
- **The memory card is in** (J8.8, saves.md §7; `src/fight/card.*`, `card_jobs.cpp`, `src/save/memory_card.*`): a folder on the PC, `T4R_SAVES` or the user's data folder.
  Tests, 0 mismatches: `card_driver` 600 samples, `card_states` 2,492, `card_sessions` 3,026 (whole saves, loads, listings and deletions; both sides' files are the same) on
  `o_theater`; `card_playback` 2,600 and `card_boot` 200 on `practice_mode`; `main_loop_frames` 20 on each of two captures. Seen in the app: a load without data, a save, a load, MONO kept
  across a restart, the first start's question of difficulty, a replay saved after an Arcade fight, listed, played to the same K.O. at 06, back in the list, and deleted.
  Theater's unlock and the short round were poked in. Not checked in the app: AUTO SAVE, personal combos kept, overwriting, a real card's files.
  **All menus are done. Next: the GPU renderer** (plan D8, SDL_GPU).
- **The game is drawn on the GPU** (J8.8, plan D8; `docs/specs/gs_gpu.md`, `src/render/gpu_painter.*`, `src/scene/canvas.*`, `src/gs/draw.h`): fights, scenes, menus and texts through
  SDL_GPU (Vulkan) at the window's size, two pixels each way for each one shown up to 1440 lines (`--supersample`). `--software` and a PC without Vulkan use the threads' rasteriser.
  Compared pixel by pixel with it at 640x448 on the menus, twelve maps of Arcade, a story fight and six other modes: gs_gpu.md §4 has the figures and what is not checked.
  Correction: the depth buffer is PSMZ16S, 16 bits. `layout_small` and `layout_draw` crashed on `character_select` because the test picked an object from an empty list: fixed, 0 mismatches.
  The dev image has `xvfb`, `xdotool` and `gdb`.
- **What the long runs still missed** (J8.8): the fog of map 6 and the mist of map 11 (`specks.md`; test `specks_build`), the same stage put back at its start for the next fight
  (loader.md §9.9; `stage_again`), map 8's skid (hit_sparks.md; `skid_effect`), a fighter put on a stage's mark and map 8's pad shake (fight_moments.md; `mark_place`). All 0 mismatches
  on both captures. `stage_again` also found a mistake in an older port, `0x209EE0`: the centre's fourth word, a radius, is kept. The GPU's blends over the picture are cut like the GS's
  (gs_gpu.md §2). The dispatch table checks its own order at the first call.
- The full suite v19 (1,579 jobs, at `e39c005`, before this item): 1,576 pass. `record_scan` and `mode4_challenger` on `practice_mode` are the known two; `flow_call_1ac228_pair` compared a
  leftover register that the only caller (`0x199BE4`) doesn't read: the test now compares the RAM alone, and passes.
- **Build `20261223b` for Angelo**, from `1a0910a`: `build/release/t4r-linux-x86_64-20261223b` in the main checkout, with the GPU renderer. Tried as packaged on the Radeon (no window, 1280x896), all exit 0,
  frames looked at: the notice, film skipped, menu, story's prologue; first fights of Arcade, Story, Training; Team's select; Tekken Force's first wave; Theater (unlocked by a poke). `main` is fast-forwarded to
  `integrate/qwen`. Stand-in left: the question about progressive scan (`0x1EDB78`). Open: a second pad for VS BATTLE; other graphics cards; Angelo's own play-through.
- The full suite v20 (1,583 jobs, at `1a0910a`, the build's commit): 1,581 pass; only the two known failures, `record_scan` and `mode4_challenger` on `practice_mode`.

### 2026-12-23, Angelo's order after `20261223b`

Angelo agreed to split the code in this repository: `core/` (the ported game, the PS2's formats and hardware models, the game loop; no SDL, Vulkan, FFmpeg, threads or direct
files), `ports/linux/` (window, renderer, sound output, pads, files, packaging), `tools/`. Then, for the Linux port at least:

1. No wavy text (INSERT COIN at the top, ROUND 1, the select's timer); Angelo thinks it comes from the original's interlacing (to be checked).
2. The memory card's pages become plain saves; a real display menu (resolution, filtering, what else there is).
3. A cheat menu with the unlocks.
4. An extras menu that plays the sound files and the like.
5. Widescreen.

Faults to fix in the core: 6. no way back from the character select to the menu (it was select + start); 7. wrong colours in the ROUND 1 / FIGHT text; 8. a prologue's first page has no
voice, the later ones do; 9. after leaving a story fight and starting another, the first page's picture is corrupted, the later ones are right.

After that a PS Vita port based on the Linux one, after Angelo's two other ports (read them, change nothing there): `~/projects/sh2-vita` (finished; `port/source/vita/` alone talks to the
console: vitaGL with Cg programs built through vitashark, 24 voices mixed in software into one port, `build.sh` with a pinned VitaSDK image and vitaGL commit; GPL-3; its notes say Vita3K
freezes at any vitaGL program's first frame, so the picture is checked on a console) and `/mnt/DATA2_LINUX/big_projects/Jet2` (`vita/`, in progress; its `HANDOFF.md` has the emulator fork's log and hang dumps).

Angelo (2026-12-23): use PCSX2's patches for widescreen and interlacing. Read for their facts only (github.com/PCSX2/pcsx2_patches has no licence): `SLUS-20328_833FE0A4` (nemesis2000) sets
the immediates at `0x216EA0` (the camera's horizontal factor) and `0x1F6BF8` (a width of the HUD) from 1 to 0.75, at `0x18D408` a 320 to 426, and multiplies by 0.75 at `0x200D84`
(both cull). The European `SCES-50878_F48F994A` (ElHecht; felixthecat1970) ends the interlacing by starting the game in its own progressive scan.

### 2026-12-23, the core and the Linux port are apart

- `core/` is the game, `ports/linux/` the PC (docs/ARCHITECTURE.md, rewritten). A port implements `core/platform/platform.h` and calls `Game::frame`. Paths in older entries here and in the plans
  still say `src/`: it is `core/` now, and `ports/linux/` for what was `src/app`, `src/render`, `src/input`.
- Taken out: the asset browser, the first fight, select, mode and title screens and their renderer (D22's stand-ins), `t4r_fightshot`, `t4r_chars`, `--screen`, `--shot`, `--mod`.
  `--import-sys` now puts the file among the saves, where the game loads it, and keeps the old one as `.before-import`.
- **Verified**, the build before against the build after, every 50th frame and the whole sound: the start with the film, Practice, Training, Tekken Force and Options by the processor, byte for byte;
  the start and a story fight by the Radeon at 1280 x 896, byte for byte (7 frames each); the sound of all seven runs. Arcade and Story by the processor differ in a few pixels by up to 6 of 255, as the old build
  did between two runs of itself: `geometry.cpp` rounds towards zero and the jobs its thread drew inherited it. Each job sets the usual rounding now: the same picture with one thread and with four.

### 2026-12-23, the letters' edges and colours

- `INSERT COIN`, `ROUND 1`, the select timer: not interlacing. `tim2` read 4-bit pictures' high nibble first, which swaps each pair of pixels. Low first now, as the GS has it.
- `ROUND 1`, `READY?`, `FIGHT!` and the timer were all drawn with palette 0: the table of the palettes' places `0x3926C8` was empty, so the 25 descriptors at `0x392600` were equal. Its writer
  `0x1EF140`, with `0x1EF390`, `0x1DCE98` and `0x1DCF38`, is ported (`fonts_in_memory`: 160 samples in each of three captures, 0 mismatches) and runs every frame as in the loop.

### 2026-12-23, leaving a mode, and the story's first picture

- **Start + Select.** The original takes Select pressed while Start is held (`0x1DDF80`), nothing else, and on the select screen Start alone picks a fighter. `Game::quit_chord` lets either
  come first. Checked on the select screen in both orders and from a fight: back to the menu. A change to the original's behaviour, on purpose.
- **No voice with the first picture.** The fighter's name, said on the select screen, plays on voice stream 1. The console loads the scene for longer than that; here the files are there at once, the
  name ends during the scene, and its "ended" mark (bit 13 of `0x1CCA8F0`) counts for the picture's voice. State 27 now waits for the stream, 240 frames at most. Checked: the first picture asks for its voice.
- **The first picture in blocks after a fight.** `mat_init_flip_yz` (`0x235810`) left 5 words of the matrix unwritten, so the camera had the stack's leftovers. Its test passed because the port's RAM
  was copied after the original's run, which hides any write a port forgets. **322 tests had that order and are corrected; all pass**, and the old routine now fails its own (5,000 mismatches).
  Write new tests with the copy before `ee.call`.

### 2026-12-23, the port's menus and the wide picture

- docs/PORT_MENUS.md (options hub, DISPLAY, SAVE DATA, CHEATS, EXTRAS) and docs/WIDESCREEN.md. Default: 16:9, twice the window's pixels, smoothed.
- **The commits from `73d9a8d` to `55a86b4` do not build**: `.gitignore`'s `game/` also hid new files of `core/game/`. The rules are now tied to the root; build from a clean checkout before a hand-over.
- **Verified**: everything unlocked, saved, the game restarted: 19 fighters on the select screen. Software pictures (232) and sound (7 runs) the same before and after the wide picture.
  GPU at 16:9 looked at: title, notices, menus, select, versus, fights, pause, story, film. Tekken Force and the Theater too. Not looked at: the staff roll and the records screen at 16:9.

### 2026-12-23, build `20261223d`: Angelo is trying it, the Vita port waits

- **Verified**: the full suite at `eb6f386`, 1,582 of 1,584; `record_scan` and `mode4_challenger` fail as before. Later commits (`1244923`, `f2252cb`) had only the tests of the camera, Tekken Force's
  labels and `0x2215C0` run again, which pass. The package starts, and reaches a story fight, the options and the VS select, without a visible window.
- Two pads: a second gamepad, or `--keyboard-player-2` (`--pad2` for tests). VS BATTLE seen up to the start of its fight. Angelo tests the matches: don't.
- EXTRAS gives sound (measured in the WAV, not listened to). Not checked: a real window's sizes, fullscreen and vsync; real gamepads; ROUND/FIGHT's colours against the console.
- Next, once Angelo has tried it: `ports/vita/`, after sh2-vita's model.

### 2026-12-23, what Angelo found in `20261223d`

- **The command list crashed the game**, and before that wrote over the options in memory: the clips' table `0x36C040` was never emptied (`0x1DCA28` is now `icons_empty`, text.md §6; 300 samples in three
  captures, 0 mismatches). **Verified** with the address checker: 1,000 frames of scrolling, clean; it stopped with an overflow before.
- **Stray digits, the cut light, the timer's line (also in its sign for no limit), life bars and movies at 4:3 or 16:9, the select's smoke from side to side**: docs/WIDESCREEN.md. Looked at in
  pictures of the GPU at 1280 by 720: the option pages, the Theater, pause, command list, a story fight, Tekken Force, the opening film.
- `0x20B0C0`, `0x20B110`, `0x20B6D0` ported (`loader_place_back`: 600 samples in three captures, 0 mismatches). SAVE DATA's title has a proper V.
- **Open: the box "Loading Tekken 4 System Data." that stayed on the screen.** Not reproduced. In Angelo's screenshot the box is as wide as its first line, so its second line was written over after it
  opened. Two faults that could do such things are gone: the command list's table, and the text queue, which was not emptied on the select screen (it lies right before the box, `0x1CD07A8` to
  `0x1CD58C0`). If it comes back: how long the select screen and the command list were open, and what was done in SAVE DATA.
- **Verified**: `--software`'s pictures and sound, seven runs, the same as before to the byte. The full suite: 1,588 of 1,590; `record_scan` and `mode4_challenger`
  fail as before.
- Build `20261223e` (`1305e34`), tried as a package without a visible window: boot to the select, story fight, options, VS select, command list, 16:9 bars and film.
- Angelo wants an entry of EXTRAS removed; which one is not known yet.

### 2026-12-23, what Angelo found in `20261223e`

- **Skirts** (Xiaoyu's, Miharu's): seven mistakes in the cloth of shape kinds 1 and 2 (`d9bd18f`). **Seams** between the parts of a fighter: the core dropped triangles smaller than a pixel, for
  the graphics card too (`1ddc553`). Looked at: Xiaoyu's three costumes and Miharu's, standing and kicking at the airport, everything unlocked through CHEATS.
- **The beach's water**: the wet sand's blend is (A - B) * Ad / 128 + D, the graphics card did it over 255 (`e56fabe`; gs_gpu.md, water.md §7). Closer to `--software` in six frames
  (difference 0.0229–0.0448 before, 0.0089–0.0162 after); the straight edge is gone.
- **Menus** (docs/PORT_MENUS.md): GAME OPTIONS is the port's page over the game's own values, with CHARACTER SELECT TIME (30 or NO LIMIT). DISPLAY has STORY PICTURES (4:3 or 16:9). EXTRAS lost
  MUSIC, and STOP MUSIC became STOP SOUND: measured in the WAV, the announcer and a long effect end at the press. The timer's sign for no limit is one shape (docs/WIDESCREEN.md).
- **Verified**: with NO LIMIT the select is still up after 2,900 frames; with 30 it had picked by itself. **Not seen**: NO LIMIT on the quick select (mode 7), which uses the same countdown.
- **Angelo tried `20261223f`: everything works**, with a real window, vsync, real gamepads, and the sound by ear. Two changes asked for, done: triangle and square go back in the options, and with
  NO LIMIT the select shows no countdown at all (docs/PORT_MENUS.md).
- **Verified**: the full suite at `01756c0`, 1,588 of 1,590 (`record_scan` and `mode4_challenger` fail as before); `--software`'s pictures and sound, seven runs, as before to the byte. After the
  two changes: the 38 tests of the select and the options pass, and every page was left with triangle and square in a run on the GPU. Build `20261223g`.
- Next: `ports/vita/`.

### 2026-12-23, what Angelo found in `20261223g`

- **The films' subtitles** were never ported: `0x229710` and what it calls (text.md §9), over the film's picture at 4:3, 16:9 and cut, and with `--software`. **The talks before a story's last
  fights** likewise (`0x1FEE60`, `0x1FEED8`: the "no port for 0x1FEED8" in the log). **Verified**: `film_captions`, `film_caption_light`, `talk_lines` in `story_battle` and `practice_mode`,
  0 mismatches. Looked at: the opening, Nina's and Xiaoyu's films in the Theater, Kazuya's talk with Heihachi before the last fight (the stage was poked). Films of the others not looked at.
- **CHEATS has LOCK EVERYTHING AGAIN** (docs/PORT_MENUS.md): asks first; looked at: the five lines, Mode Select without the Theater, the select of Story and Team Battle.
  With AUTO SAVE on, the lock is still there after a restart.
- **The Theater's stories had no paintings and no button prompts**: the port drew them in Story mode's state 28 only, while `0x249A68` goes by its own flag in any mode (theater.md). Looked at:
  Kazuya's prologue and epilogue, Xiaoyu's and Steve's prologues, 4:3 and 16:9, a second story after the first.
- Build `20261223i`. Next: `ports/vita/`, when Angelo says so.

### 2026-12-23, what Angelo found in `20261223i`

- **A small square of smoke for one frame before the select**: `0x1FEA70` draws the video only from `0x35697C` = 4 on, which `0x1FE668` sets with the first picture; the port drew it from the load, at
  its raw size. **Verified** frame by frame: of 1,460 frames in two runs only that one changed; the title's video is as before. Build `20261223j`.

### 2026-12-23, the PS Vita port begins, in a repository of its own

- **Decided (Angelo, 2026-12-23)**: the Vita port is a separate repository, `honmaru-vita` (this one is its submodule), and plays from repacked data, not from the disc's image. No QUIT GAME there.
- **The core is cheaper**, for a processor some ten times slower than a PC's: a fight frame went from 103 M x86 instructions to 43.6 M. The products' lost carry in closed form, a table for the
  dispatcher, textures and palettes known by their content, transfers noted instead of copied, short ways for the usual VIF and GIF packets.
- **The backdrop videos** keep the picture shown, not the whole loop (over 100 MB); the IPU's inverse transform leaves out zero coefficients.
- **Verified**: the full suite, 1,591 of 1,593 (`record_scan` and `mode4_challenger` fail as before), before the change to the videos; after it, `ipu_idec` in two captures, 0 mismatches, 3,000,000
  random blocks through the old and the new transform, no difference, and 1,500 frames with the same RAM, picture and sound sums. **Not done**: the Linux package was not built or tried since.

## 2026-12-24: every fighter's block is a mesh

- **Verified** (four fights counted): the blocks `bake` refused all had a depth of their own, -50 in the normal's fourth word: programs 0x58D and 0x654 divide
  the depth and the texture by w less that, the place by w. `MeshCorner::bias` has it now. 11 to 25 batches and 91 to 183 segments a frame went through VU1 for it; none now.
- **For a painter that takes meshes**: the side turned away must be left out, as VU1 does (`MeshPart::both_sides`, `MeshPlace::turned`). Without it the inside of
  a glove's cuff shows, since the skin is put 50 farther.
- **Verified** (ARM build, frames 1300 to 1320 of three fights): 18.8, 25.2 and 28.4 million instructions a frame before, 16.8, 23.6 and 25.2 now.
- Still through VU1: two bones and silhouettes (0x318, 0x3B9, 60 to 170 calls a frame), lit stage parts (0x65), reflections (0x3ED), thrown pictures (0x37D, 0x780).
- **Verified**: the full suite with the test program of `01028f2`: 1,591 of 1,593, the two known ones fail.

## 2026-12-24, 00:20: the select's film can be decoded beforehand

- The film behind the character select (75 pictures of 240 by 176) was decoded one a field on the game's thread. A port may now bring them:
  `BackdropVideo::know` (`core/scene/backdrop.h`); without them it decodes as before. The Vita port's packer makes them (`honmaru-backdrop`).
- **Verified** (PC): 700 frames through the select, RAM, picture and sound sums the same in 11 checkpoints; 9 pictures of the Vita port's drawing the
  same bytes. **Verified** (`tools/arm_cost.sh` there): 9.1 to 3.2 million ARM instructions a frame of the select.

## 2026-12-23 — J9: models drawn as meshes, the GS's state remembered (for the Vita)

- `core/gs/mesh.*`: a static display list block (programs 0x295, 0x456, and the fighters' 0x58D with 0x654) is turned once into corners and
  triangles, for a `Painter` that places, skins and lights them itself. Other programs still go by strips. Software and Linux painters
  don't take meshes: nothing changes for them.
- `Gs::remember`: a mesh part's registers, palette and texture are read once, and again only when the other registers, the buffers or
  the content of its texture's and palette's blocks differ. **Verified** on a PC in a story fight: about 1,530 to 1,840 parts a frame
  remembered, states made a frame from some 630 to 120–160.
- **Verified**: `play` gives the same RAM, picture and sound sums as before the change in 141 checkpoints (fight, other, demo). With
  meshes, honmaru-vita's `view` differs from its strips' picture in under 0.04 % of the pixels (over 6 % off) in three frames of a fight.
- The full original-against-port suite on a633e91: all pass but the known `record_scan` and `mode4_challenger`. Only `core/gs` and a line
  of timing text have changed since.
- `base/probe.h`: timers for a port that asks (`T4R_PROBES`), nothing otherwise.
- Not done: baking in the packer (meshes are made at first use), programs 0x65, 0x3ED, 0x37D, 0x780 as meshes.

## 2026-12-23 — J9: the GS on a thread of its own, the EE's vectors four at a time (for the Vita)

- **Target (Angelo, 2026-12-23): a stable 60 pictures a second on the Vita, always**, with what never changes converted offline. Not reached
  or measured yet.
- `gs::Later` and `Painter::later()`: a port may keep a picture's drawing and play it on another thread while the game does its next frame,
  as the console's DMA does. The frame's display lists are copied; what they refer to is read in the game's RAM, up to a frame late.
  **Verified**: painted a whole frame late, and on a thread beside the game, the sums of 141 checkpoints (fight, other, demo) are those of
  painting at once. **Not done**: a thread sanitizer's run (its build crashes before main). Linux paints at once, as before.
- `ee_vec.h`: additions, products and matrix rows in NEON, bit for bit the EE's. The multiplier's lost carry has a short form when the first
  number's low 16 bits are 0 (a power of two, say): 1,024 of 65,536 cases keep it. **Verified**: `tools/ee_vec_test`, all 65,536 values
  against the compressors' own sums, and 2,000,000 rounds in an ARM build under qemu, no difference.
- A fight frame's work, in x86 instructions with meshes, by tools/cost.sh of honmaru-vita: 22.9 M, 22.0 with the short carry. NEON doesn't show there.
- Read for ideas, no code taken: kh1-vita (MIT; the same three threads, measured on a console) and PS2RC-Vita (its own share-alike licence).
- `flow_known` / `flow_know`: a port may bring where the stages' water starts, worked out elsewhere. **Verified**: a fight's 21 checkpoints
  are the same with honmaru-vita's file as with the million steps run.

## 2026-12-23, 18:30 — handed over; the work is on the Vita port

- **Current work and next step: `docs/NEXT-AGENT.md` of honmaru-vita** (`/mnt/DATA2_LINUX/big_projects/honmaru-vita`,
  <https://github.com/AngeloGalav/honmaru-vita>). It has the state, what Angelo reported, the order of what to do and the rules. The Linux port is with
  Angelo, who tries the modes themselves.
- The full original-against-port suite on 28b952d, after the changes to `ee_float` and `ee_vec`: 1,591 of 1,593 jobs pass; `record_scan` and
  `mode4_challenger` fail, as before.
- `base/probe.h`: `Probe::on`, so that a port may time a frame now and then, and three more parts (finding a mesh, its kept states, making it).
  **Verified**: honmaru-vita's pictures of frames 1000 and 1100 are the same bytes as before. The suite was not run again after it: only
  timers in `core/gs`, which compile to nothing without `T4R_PROBES`.

## 2026-12-23, 22:00 — J9: fewer instructions on an ARM

- Counted on honmaru-vita's ARM build (its `tools/arm_cost.sh`, fight frames 1100 to 1120, with meshes, sound and GS): 25.76 million instructions a
  frame before, 18.33 after. A count, not a time; nothing of it has run on a console.
- `Spu2::run`: the voices and the reverb in runs of samples, up to the next tick or the block a voice is watched for; the reverb's filters in 32 bits.
  **Verified**: old and new side by side with random voices, reverbs, keys and watched blocks, output, positions and RAM: 0 differences (PC and ARM).
- `ee_float`: comparisons, divisions and roots without 64-bit divisions. **Verified** against the old ones: every mantissa for the root, some 570 million
  pairs for the rest, 0 differences. `ee_vec`'s `rows` takes the matrix apart once, and a last number of 0 or 1 goes a shorter way:
  `tools/ee_vec_test` tries both, 3,000,000 rounds on ARM, 0 differ.
- `Gs::settle` leaves out a transfer that a later one covers exactly: about half the bytes in a fight. `NearMap`: look-ups without a division.
- **Verified**: `play` gives the same RAM, picture and sound sums over 1,500 frames of a fight and 600 with made-up films; `view`'s pictures of
  frames 1000 and 1100 are the same bytes in all four ways of drawing the models.
- The full original-against-port suite on this code: 1,591 of 1,593 jobs pass; `record_scan` and
  `mode4_challenger` fail, as before.

## 2026-12-24 — D24: the picture without the PS2's drawing; the first stage models are native

- **Decision (Angelo):** the Vita waits. In the core, stages and then everything else become basic primitives, without simulated PS2 operations (plan D24, ARCHITECTURE.md).
- **Done:** stage models of plain and shifting-texture strips are read from the stage's file into meshes and drawn without packets, VU1 or the EE's clipper. Way, state and checks:
  `docs/specs/native_scene.md`.
- **Done, second step:** the lit and mirroring strips too.
- **Done, third step:** the floor under the fighters' shadows. In six fights no stage node goes through packets any more. The shadows' own picture is still drawn the old way.
- The recompilation (`external-tools/Tekken4NativeRecomp`) was looked at for this: it runs the VU1 programs compiled ahead of time and passes GS packets on, and has nothing on the stage format.

- **Done, fourth step:** the stage's materials and textures: images straight from the file's packets, decoded once, no GS memory (`core/gs/material.*`). The pictures are the same bytes as before.
- **Decision (Angelo, 2026-12-24):** do all of it: stages, the people in the background, the fighters.

- **Done, fifth step:** the fighters, their cloth and the people in the background, with their own textures, no packets, VU1 or GS memory. The game's RAM and sound are the same as before in three fights.

- **Done, sixth step:** the shadows' silhouettes without packets or VU1. They go into a mask that the floor reads directly, not through the GS's memory.
- **Done, seventh step:** effects and flat things (sprites, trails, shines, layouts in the scene) through `core/fight/draw_pen.*`.

- **Done, eighth step:** the sword's trail, which reads the picture behind it.
- The full original-against-port suite on `5b55cdc`'s program (fighters and people native, before the shadows): 1,591 of 1,593, the two known failures (`record_scan`, `mode4_challenger`).

- **All stages of a normal fight compared**, old way against new (0 to 11, 16). Found and fixed: triangles the game drops whole were cut and shown (stages 1 and 8); the old way's texture cache mixed up
  two small cut-outs (stage 4). The numbers are in `docs/specs/native_scene.md`.
- The full original-against-port suite on `c6d7569`'s program: 1,591 of 1,593, the two known failures.

- **Done, ninth step:** the low fog of stages 6 and 11 and the picture kept for the arena's screens (stages 9 and 11), without packets or VU1. What still draws by registers
  was counted on stages 0 to 11 and 16 (the last 200 pictures of 1,200 frames, one pair of fighters): the screen's clear and the state of the shadows' silhouettes, nothing else. Numbers in `docs/specs/native_scene.md`.

- **All fighters and all kinds of game compared**, old way against new: 23 demo fights with the 45 character files, and one game of every kind. One fault found and mended (a shadow sinking into the floor). Numbers in
  `docs/specs/native_scene.md`. The full suite on `874ddd4`'s program: 1,591 of 1,593, the two known failures.
- **From the select to the fight** (Angelo asked, 2026-12-24; measured on the PC): the select and the versus picture do not use the simulated GS at all; the select's cost is its moving backdrop, a film decoded on the fly (about
  23 KB of new texels a frame; **inferred** to be the slow part on the Vita, for which `backdrop.bin` was made). The story's painting before a fight is drawn natively, but its picture is still sent to the simulated memory in
  every frame, 276 KB each. The first frame of a fight takes far longer than the rest (87 ms on a busy PC, 7 on average): the stage's and fighters' meshes and textures are made in it.

- **Drawing on another thread** (2026-12-24): the thread checker (GCC's `-fsanitize=thread`) never ran on a program with `Gs` before: it stops at `shade`'s two versions, now left out for it. It then found the list's reader
  sharing memory with the next frame's writer in two places, both older than the native drawing: the frame's registers (the same values each time) and a shadow's strength. Mended; seven games of 1,100 frames without a report.
- The Vita port is being worked on again (Angelo, 2026-12-24).

## 2026-12-24 — J9: a lighter core (branch `speed/core`)

Instructions a frame on the ARM build, counted by qemu (`tools/arm_cost.sh` of the Vita repository, frames 800 to 820 of the demo's fight on stage 0; frames 1100 to 1120 of the story's first fight). They are not
times. Nothing was measured on the console.

| | demo: all | demo: the game's step | demo: lists | story: all | story: step | story: lists |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `b50b301` | 29.08 M | 11.78 M | 6.29 M | 16.07 M | 4.10 M | 6.16 M |
| `b2c3d59`, exact as before | 24.25 M | 8.85 M | 5.12 M | 13.76 M | 3.57 M | 4.74 M |
| the stage's nodes in floats | | 8.83 M | 3.06 M | | 3.56 M | 2.92 M |
| the skin's bones, the shadow's, the sword's trail in floats | | 8.83 M | 2.76 M | | 3.56 M | 2.38 M |
| the divider's ends, the last angles kept, exact | | 7.65 M | 2.68 M | | 3.02 M | 2.31 M |
| floors and distances by floats where they are sure, exact | | 6.97 M | 2.68 M | | 2.83 M | 2.31 M |

(The last lines have no total: they were counted with a newer Vita repository, and the merge of `a06a3fd` made the meshes' part cheaper too.)

- **Exact, cheaper:** the product, the divider and the root; the rig builder without the flags nobody reads; roots and sums left out whose outcome is certain; the bind pose's inverses kept. **Verified:** 1,591 of 1,593
  differential jobs (the two known failures, `record_scan` and `mode4_challenger`); the arithmetic against the slow version on ARM and x86, 8 runs of a million rounds; nine scripted runs of 1,500 frames with the same
  memory, picture and sound in every frame against `b50b301` (two of the nine, meant for stages 11 and 14, showed another stage).
- **In ordinary floats, for the picture alone:** the stage's nodes from their place to the sink, and `stage_object_update`. [dev/PICTURE_FLOATS.md](dev/PICTURE_FLOATS.md) has the callers of the exact arithmetic, sorted, and
  the places of the memory that may differ. New tool `t4r_picture_diff`: two games side by side, all memory, sound and picture after every frame. **Verified** on stages 0, 3, 6, 9 and 11, the story's fight and one with
  scripted moves, 1,500 frames each: no other byte of the memory and no sound differs. The picture (640 by 448, 286,720 pixels): 200 to 2,300 pixels a frame differ at all, 0.6 to 3.4 by more than 16 of 255, at most
  517 in one frame, speckles in the floor's texture; the two worst frames were looked at, nothing is torn or missing.
- **The second lot** (the bones for the skin and the shadow, the sword's trail): the same seven runs, again no other byte and no sound. 290 to 2,350 pixels a frame differ at all, 1 to 5.4 by more than 16.
- **The divider and the root, shorter:** which of its two possible results the unit ends on often shows from the last digits alone (`ee_float.cpp`, `Back`); about 43 of 100 quotients and 73 of 100 roots that needed the 25
  digits no longer do. **Verified** against the digit-by-digit version: all 16.7 M roots, 10 M quotients, on ARM and x86. **The last angles kept** (`core/base/memo.h`): of the calls of `sinf`, `cosf`, `atanf`, `acosf` and
  the two sines of VU0, 40 to 93 of 100 ask for one of the last 256. **Verified:** the differential tests of `sdk_`, `rig_builder`, `cpu_ai_tick` and the Euler matrices; nine runs of 1,500 frames with the picture exact:
  memory, picture and sound the same as `b50b301`'s in every frame.
- **Floats that only answer when it is not close** (`core/base/certain.h`): is a point in a cell's circle, in a floor polygon, is a bystander nearer. Where rounding could change the answer the exact way still decides (1 in
  200 of the polygons tried). **Verified:** 20 million polygons, half of the points on or next to an edge or a corner, and 10 million distances against the exact answers, on ARM and x86; the differential tests of the floor
  heights and `cpu_ai_tick`; the nine runs again, one of them now the real stage 11 (by the ladder).
- **The final code (`3571ac2`), verified:** the whole differential suite, 1,591 of 1,593, the two known failures (`record_scan`, `mode4_challenger`); eight runs with the picture exact, the same memory, picture and sound in
  every frame as `b50b301` on the PC (1,500 frames), and the same on the ARM build under qemu as on the PC (1,000 frames).
- **Stage 14, and 12, 13 and 15, verified** as what they are, Tekken Force's: the test had asked for them in an ordinary fight, where their crowd's moves have no room (player 1's are loaded over them; read from both
  layouts, not tried on the original). The core is unchanged; `t4r_picture_diff` now starts Tekken Force for them, with `--bot` to walk through. Each stage 3,900 frames with the bot and 1,500 with scripted moves: floats
  against exact, no other byte of the memory and no sound differs; with the picture exact, memory, picture and sound are `b50b301`'s in every frame (PC). The bot crosses all of stage 14 (60 beaten) up to KAZUYA; on 13 and
  15 it stops at a wall part of the way, and no stage's end page was reached. The picture: 510 to 3,600 pixels a frame differ at all, 0.9 to 5.8 by more than 16, at most 427 in one; the worst frame of each
  stage was looked at, nothing is torn or missing. Not run: the ARM build on these stages.
- **For whoever has `core/gs/`:** `Images::put_one` with `Vram::row` and `psm_info` is now the dearest thing in the lists: 0.81 M of 3.06 M instructions, for 92 images a frame that did not change.

### 2026-12-24, the game's sums by the processor (D25)

- **Angelo's word:** the fight may leave the PS2's last bit, "but let's also try to make them as correct as possible"; then, for now, "fast, but exact division and root".
- **The change:** `core/base/ee_float.h` has two builds, [dev/GAME_FLOATS.md](dev/GAME_FLOATS.md): the game's (sums and products by the processor, put right to the PS2's bits; quotients and roots by the exact divider) and the
  exact one (`T4R_EXACT`), which the harness, `t4r_picture_diff` and `t4r_posecmp` link. The processor chops while the game's code runs (`ee::Chopping`, `core/base/rounding.h`).
- **Instructions a frame** (ARM build under qemu, not times): the demo's fight 16.21 M to 14.77, its game step 6.97 to 5.55; the story's fight 9.64 to 9.16, step 2.83 to 2.38. Guessed quotients and roots would save about
  1.1 M more in the demo's fight, and 32 of the 35 fights below would stay the same.
- **Verified:** 78 million pairs, half on ARM: every sum, product, quotient and root the PS2's (`t4r_float_test`). 35 plays of 2,400 frames, every kind of game: all the same as the exact build's
  (`tools/fight_diff/compare.py`), no sum without an answer. The game's build with the picture's numbers exact and in floats, stages 0, 9 and 14: no other word of memory, no sound; looked at, nothing torn or missing.
  The exact build is `8140b1d` in 8,000 frames but for the picture's floats, which chop now. The harness's self-tests pass.
- **The whole differential suite** on the exact build of `06dedf4`: 1,591 of 1,593 pass; `record_scan` and `mode4_challenger` fail, as before.
- **Not verified:** the console: neither built for nor tried there, and moving numbers between its two sets of registers may cost more than the counts show. Replays from a real PS2 save. VS with two pads.
- **For the Vita repository:** nothing to set, the default is the game's build. Its packed waves may be made again with `honmaru-waves`, not needed.

### 2026-12-24, one branch for the core (`speed/core`)

- **Angelo's word:** the core's drawing, stages first, and the rest of the core are this branch's now, `core/gs/` too; the other agent does the Vita. What its renderer relies on: [dev/PAINTER_CONTRACT.md](dev/PAINTER_CONTRACT.md).
- `integrate/qwen` (`64530df`) is merged in. **Verified:** the 35 plays of `tools/fight_diff/compare.py` the same as the exact build's; `t4r_picture_diff`, stages 0 and 9, 900 frames: no other word of memory, no sound.
- **Instructions a frame** (ARM build under qemu, a stand-in painter that takes what the Vita's takes): the demo's fight 10.95 M: step 5.55, the lists 2.66, reading them back 1.34, sound 1.23; the story's 7.25: 2.46, 2.23, 1.05, 1.23.
  The totals of the entry above were counted with a painter that lit and mirrored nothing: `Gs::place` was 4.0 M of its 14.77 M, and is 0.23 here.
- **Textures that come to the same place again** (`Images::put_one`) keep the list of their tiles; nothing is looked at while nothing else came to their pages. The demo's fight 10.95 M to 10.52, the story's 7.25 to 6.99.
  **Verified:** memory, picture and sound sums of 8,000 frames in eight runs, the same.
- **Calls by address** without a barrier at each look-up (the count does not show what that costs), **matrices** without the products with nothing, **the images' sums** in 32 bits: 10.52 M to 10.34 (6.99 to 6.90).
  **Verified:** 4.5 M random matrices, on ARM and x86, both builds; the eight runs the same but for nine words before the demo's fight, where the new ones are the exact build's and the old ones were no numbers.
- **What a material is drawn with is kept from frame to frame** (`Gs::look_of`), a set for each arrangement of buffers and registers, and found by a place in the material; **the view is read once for a list of nodes**
  (`PlainView`): 10.34 M to 9.84 (6.90 to 6.50). A `DrawState` lives longer now, so a painter's `noted` holds longer too. **Verified:** the eight runs the same, every draw's state with them, by a painter that takes no meshes.
- **What the drawing hands over for a model** (`ModelAt`): the matrices for light and mirroring only when the model has such parts (`ModelSink::lit`), nothing cleared first, and a stage's model is compared with the RAM once a frame, not for each
  copy of it. The console's log of `5fe901e` had 20 to 24 ms a frame for the lists: most of it is likely waiting for memory (**inferred** from the simulated caches), so reads from main memory are counted here too. `draw_frame`, heavy fight: 23,570
  such reads to 21,680, 2.10 M instructions to 2.04, 6.18 M simulated cycles to 5.88 (whole frame 21.18 to 20.83). **Verified:** the eight runs the same; again, and 8,500 frames with meshes, with rubbish in all that is no longer filled;
  60 tests of the harness and the 35 plays pass. **Not verified:** the console.
- **Then**: a fighter's batch takes along the bones its mesh has, not twenty; of a texture that is sent again each frame a quarter of the sampled words is compared, by turns, and all of them when one differs (palettes whole, as before);
  and the walk over the stage's nodes asks for the next one ahead. Simulated reads from main memory in `draw_frame` 21,680 to 20,870, cycles 5.88 M to 5.77 (whole frame 20.71). Asking ahead does not show in the simulation: **its worth is
  unknown** until the console says. **Verified:** the eight runs the same; again, and 8,500 frames with meshes, with rubbish in the bones that are not there and everything let go after 20 frames; the harness's 60 tests, the 35 plays.
  What is left: 4,000 reads for 783 stage nodes, 2,600 for textures (mostly 78 palettes), 2,100 for the fighters' bones, 1,640 to see that models are still the same.
- **The stage can be prepared beside the rest of the drawing** (`Platform::helper`, `Beside` in `fight/draw_nodes.cpp`, `docs/dev/PAINTER_CONTRACT.md`). With a helper thread, the stage's own objects are tested and placed there while the
  game's thread draws the flocks, the shadows, what is seen through, the fighters and the rest; the list has one mark for each of the stage's three parts, and `draw_frame` waits before it closes the list. Without one, as before. The Linux port has one.
  The two threads share the stage's set of models and images, each use of it under a lock. The moving textures of all three parts now come before the first: no part was seen to draw with a later one's (ten stages, a ladder, 15,000 frames of
  demos). A model that needs packets would be drawn last in one frame, and the split then stays off: never seen.
  Heavy fight, simulated: `draw_frame` 5.39 M cycles without it; with it 3.32 on the game's thread and 1.84 on the helper's. **Not counted**: waking the thread, waiting for it, two cores at one memory.
  **Verified** against `7d22a5d`: 32 runs of 1,000 frames with no helper, one at once, one as late as can be, and a real thread; then 14,800 frames with the thread (nine runs, ten stages in all, demos): picture and sound the same in every frame. RAM: only
  the display list differs from the run without a helper (seven runs, every tenth frame from 400). The thread sanitizer finds no race (stages 0, 3, 9, 14, a ladder, demos). 60 tests, 35 fights, the full suite: 1,592 of 1,594, the two that fail are the known ones. (The lock was another one in the 32 runs, the RAM comparison, the counts, the tests and the suite; the nine runs
  and the sanitizer were repeated with this one.) **Not verified**: the console.
- **The console's times for `7d22a5d`** (the Vita's agent, its `docs/HANDOFF.md`; heavy fight, fields 800 to 1800): `Game::step` 21.8 ms, `draw_frame` 9.2, `chain` 16.0 on the GS's thread, sound 5.3, the picture thread 34.4 with 18.6 of waiting for the chip, the
  field 35.3. The simulation's cycles at 444 MHz say 24.5, 12.1 and 4.5 (without a painter's work): fair for the game's thread, of no use for `chain`. **Next: `Game::step`**, over 16.7 ms by itself.
- **Cloth goes through the floor no more** (a mistake in the port, not in the speed work). The interpreter had the four groups of VU0's MAC flags the wrong way round: bits 0-3 are zero, 4-7 sign, 8-11 underflow, 12-15 overflow (as in `tools/vu/vu1.py`, and as the
  Tekken Tag port at `external-tools/TekkenTagDecomp` has them: facts only, it is AGPL, nothing copied). So "is this point below the floor" (0x191A80, 0x191B5C) was read as "underflow", the floor part of the cloth (0x1919F4) hardly ever ran in either, and four more
  mistakes in it went unseen: the list's start not set, a skipped point counted twice, a missing square root (0x191AF0, which the disassembler prints as `c1 0x4`), the old height's test the wrong way round. `rig_frame` (0x193800): a floor normal that points down is
  turned up. **Verified**: `rig_builder` and `rig_frame` on practice_mode, mid_fight2 and survival, 60 tests, 35 fights against the original with the corrected interpreter. Old build against new, seven runs of 1,500 to 2,400 frames: four the same to the bit, in the
  other three only the fighters' cloth blocks differ. **Not verified**: a picture against a PS2 or PCSX2. The self-test `vu0_clamp_flags` had the old order written into it. The VU0 status flag was right all along.
- **After an undrawn frame the cloth goes on into the next step** (for the 30 fps lock; `Game::step`, `fight_frame`, `cloth_older_over`). The step waited for it at once; now in a live round (round state 5) only where the motion step comes to the fighters' last matrices, before the new cloth. The cloth takes its bone's matrix and the wind with it when it starts (`RigGiven`). In the round's other states, the other modes and for `Game::ram()` it is waited for as before: the change of a round sets the fighters anew.
  **So a port should not call `Game::ram()` between undrawn frames**: it waits for the cloth.
  **Counted** (ARM build under qemu, files 56 and 28): the cloth is 4.1 M simulated cycles on the helper; from its start the game has some 4 M of its own before the next step, and now more than half of a step on top (**inferred** from the parts).
- **Small things**: the texts' files are looked through for the memory card's names only when one has come in (0.154 to 0.005 M cycles a frame, `SaveWords`); an undrawn frame leaves out the trails' ribbons (its drawing 1.91 to 1.78).
  **Verified**, with the memory read only after drawn frames (a player that reads it every frame hides the overlap): 36 comparisons with `3a58837`, some 90,000 frames, one of two and one of three drawn, the cloth done as late as it can be, by a slow thread or a quick one: all 15 stages, the demo for 7,000 frames, stories for 5,000, training, kinds 7 and 9, the pause menu: RAM (without the display list) and sound the same. Pictures differ in single frames (1177 and the like), looked at: the unused blend field of a draw without blending. Thread sanitizer, 6 runs: 0 races. 141 of 142 touched tests (the known `record_scan`), 60 quick ones, 35 and 35 fights. **Not verified**: the console.
- **The game waits for the part it needs, not for all of the helper's work** (honmaru-vita's request 7; `Side::over`, `platform/side.h`). A helper holds a lock of the work it does a part of; the game looks at the busy bit 500 times, then sleeps on that lock. Nothing of a port changes.
  **Measured** on the PC, two threads: 1.5 ms of sprites with 5 ms of flocks behind them, waited for after 0.3 ms: 6.30 ms before, 1.27 now. **Verified**: 30,000 rounds of six works with two helpers, no part lost or done twice, thread sanitizer 0 races; five runs (beach, demo, story, stage 6, kind 7), 7,700 frames, with one helper, one that is late by chance, and two with every other frame undrawn, against none: picture, sound and RAM (without the display list) the same but for the one picture of an undrawn run (1177) whose unused blend field is known. Thread sanitizer in 3 runs: 0 races. **Not verified**: the console.
- **The fighters' drawing** (`Rigs`, `rig_blocks`, `fight/draw_fighters.cpp`; `Side::kRigs`, groups `ModelSink::kRigs`): their textures are looked at once a frame, not at each of the two passes, and each block is asked for once, not twice (if one needs packets, the list goes back to where the rig began). With a helper, both fighters and both passes are done from the frame's start, as groups of their own.
  **Counted** (ARM build under qemu, files 56 and 28 in the fight): 1.34 to 0.99 M simulated cycles, 0.93 of which can go to the helper; `Game::draw` without a helper 7.65 to 7.25. **Verified** against `7d07d09`: five runs (beach, demo, story, stage 6, Tekken Force's kind 7), 7,700 frames, four ways of helping: picture, sound, RAM (without the display list) the same. Thread sanitizer, 3 runs: 0 races.
- **The undrawn frame put right**: `7d07d09` left out two things the drawing writes, found by more runs: the cloth's texture words in its model (`draw_cloth`, one frame at a cloth's first drawing) and the pause menu's steps (its 2D routines now run, their output is dropped).
  **Verified** since: all 15 stages, kinds 7 and 9, the demo, a story fight and its pause menu, one frame of two and one of three drawn, against all drawn: RAM (without the display list) and sound the same after every frame. Of the drawn pictures a few differ in fields that show nothing: the blend and the texture coordinates of the clearing draw, which has neither. Thread sanitizer, 2 runs: 0 races.
  An undrawn frame of files 56 and 28 is 1.91 M cycles beside the step's 8.4.
- **Suite on `6defcd1`, `3a58837`, `7565853` and `db73ee2`**: 1,592 of 1,594 each, the two known ones.
- **2026-12-26, a model's place is brought to the window once, not for each of its parts** (`Gs::whole`): `Geometry::marked` 1.306 to 1.178 Mc in stage 0, 1.028 to 0.907 in stage 3. **Verified**: 61 pictures by the Vita's recorder on a PC, stages 0, 3, 6, 9, 11 and Tekken Force's 14, the same to the byte; 60 quick tests, 35 and 35 fights. **Not verified**: the console.
- **The stage's objects are begun as soon as the camera stands** (2026-12-27; `stage_ahead*` in `core/fight/draw_nodes.*`): the helper has them during `frame_hits` (2.13 M simulated cycles in the airport, 0.37 in the Jungle), so the drawing no longer shares them or waits for them.
  In the seven fights traced (stages 0, 3, 5, 6, 9, 11, 14) all they are made from is written by then. `draw_stage` takes what was begun only if the camera's block, the fighters' table, the lists and the touched objects are still the same; else, and when somebody asks for
  the RAM between step and drawing, everything is put back and done as before. An object that is shown or hidden goes through `stage_object_show`, which does that too. Images that come in between are looked at again (`ModelSink::look_again`).
  **Verified**: 8,400 ARM frames of eight fights against `e349950`, helper on time and never, 0 differ (late and held on the version before the last fixes); the same frames twice more with more than half of the starts refused by dice, 0 differ; half and all undrawn, stages 0, 3, 9, 900 frames each,
  0 differ; 61 pictures of stages 0, 3, 6, 9, 11, 14 the same; 60 tests, 35 and 35 fights, selftest. In the runs counted, every start was taken. **Measured on a PC**, all of the drawing's waits a frame, against `f2b664b`: airport 24.9 to 1.5 us, Jungle 21.9 to 9.5, stage 11 2.6 to 0.6.
  **The price**: 0.2 to 0.3 M simulated cycles a frame more in all (what an object had before is kept), nearly all on the helper. **Suite** on `37b8fd8` (with `9ef4332` and `e349950`): 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). **Not verified**: the console.
- **The thread sanitizer's runs were too short**: 420 frames, and the fight begins at about 440. So the "0 warnings" noted here for `65518b6` and `f2b664b` said nothing about the fight itself. With 620 frames (stages 0, 3, 9) it found one in code merged before (`5ff68ad`): the
  second fighter's motion read the reset countdown 0x356088 while the first one's wrote it. Harmless by reading (any value but 0 leaves it all to the game's thread, and it only counts down), and gone now: with the countdown on, that fighter is not begun beside. Now 0 warnings, also with the refusals.
- **Looked at and left** (airport's step 6.74 M simulated cycles, Jungle's 4.41; the difference is mainly `frame_hits` and its 20 bystanders): exact division and root, 0.82 M a frame, where bigger memories find little more; one pose for the crowd's several readers, at most some 0.25 M for delicate code.
  Small and open: `cpu_ai_tick` makes a whole matrix product and uses one row.
- **What limits each stage** (2026-12-27, core `37b8fd8`, files 56 and 29, the demo's fight; one fight and one moment a stage). Game and helper: M simulated cycles a frame, frames 1,000 to 1,020, not times (`late` helper: some of its share stays in the game's column). Draws: the Vita's recorder on a PC, eleven pictures from 800 to 1,200.
  Layers: pixels that pass the depth test, over 640 by 448, in the core's own picture. **Counted**:

  | Stage | step (of it hits) | drawing | helper | draws | layers: solid, tested, blended |
  | --- | --- | --- | --- | --- | --- |
  | 0, airport | 6.01 (2.11) | 2.00 | 3.60 | 1,326 | 2.7, 0.8, 1.9 |
  | 1 | 4.15 (0.67) | 1.96 | 2.74 | 685 | 3.3, 0.2, 4.1 |
  | 2 | 4.73 (0.79) | 2.01 | 2.25 | 953 | 3.8, 0.8, 1.9 |
  | 3, Jungle | 4.50 (0.43) | 2.21 | 3.55 | 1,134 | 2.8, 0.4, 5.8 |
  | 4, shopping street | 6.72 (2.70) | 2.28 | 3.97 | 1,086 | 3.8, 0.3, 2.7 |
  | 5, beach | 5.46 (1.51) | 1.88 | 4.37 | 480 | 2.3, 0.9, 5.4 |
  | 6, steam | 4.50 (0.65) | 2.94 | 1.95 | 472 | 2.9, 0.1, 8.7 |
  | 7 | 4.18 (0.89) | 2.02 | 2.80 | 662 | 2.9, 0.4, 1.4 |
  | 8, the crowd indoors | 7.87 (3.86) | 2.57 | 2.28 | 547 | 2.7, 0.5, 1.9 |
  | 9, the cage | 3.64 (0.44) | 1.78 | 4.57 | 1,158 | 3.3, 0.4, 7.1 |
  | 14, Tekken Force | 2.96 (0.50) | 2.15 | 1.10 | 265 | 1.6, 0.5, 0.6 |

  (Correction, 2026-12-28: that run did not set the ladder's place, so the row is probably another Force stage, and an easy moment of it. The entry on Tekken Force above has the numbers for 12 to 15.)

  The draws agree with the console's log (airport about 1,320, Jungle about 1,190). There (`run-84570c57`, core `5ff68ad`) the picture's thread takes 16.9 ms in the airport and 12.4 in the Jungle, some 11 to 13 us a draw, and the GS's 17.9 and 16.5: **draws are the airport's second limit**.
  **Found**: in stages 8, 4 and 0 the hits' cost is mainly `camera_focus_weight`, which poses the bystanders (`fighter_pose_frame`, 24, 12 and 4 calls a frame): 2.36, 1.57 and about 0.5 M. **Inferred**: stage 8 is the heaviest for the game's thread, then 4, then 0; stages 6 and 9 ask more of the chip than the Jungle. **Not verified**: any of it on the console but stages 0 and 3.
  `play --stage 10` and `11` give stage 2's numbers to the last digit, so where these notes say "stage 11" for runs of that kind, read stage 2.
- **A skirt costs a quarter** (2026-12-29, item 14 of honmaru-vita's `CORE-REQUESTS.md`, its first part). The cloth is for the picture alone, so `rig_builder` has a second way in ordinary floats (`Ctx::quick`, `Quick`), used unless `exact_picture`; the console's bits stay for the tests.
  - **What took the time** (two Xiaoyus, files 28,28, stage 3 frame 1100, simulated Mc for both skirts, 4.43 in all): the imitated divider and its roots 1.5; the 450 looks a skirt of a point at a body shape, twice each, done in full before finding that it is nowhere near; matrix products 0.7.
  - **Now**: the links, the wind, the normals and the settling have a point's numbers in one vector; quotients and roots are the processor's; before each shape's handler a quick look (`beside`) sends off the points that were and are beyond the same side. 4.43 to **1.09** Mc, all of a helper's work 7.34 to 4.01; stage 9 frame 1500 7.85 to 4.53. Counts, not times. **Unknown**: what it gives on the console.
  - **Only the picture**: four fights of 2,400 frames (28,28 on 3 and 9; 56,28 on 0; a story with 28), the whole memory looked at every ten frames: nothing differs but the cloths' points and their models. Whoever reads those: the cloth's own next step, its drawing, the replay's record of it.
  - **How far from the console's**: both ways from the same points, every third step. On a PC and on ARM a point is off by 0.02 to 0.10 on average (a fighter is over a thousand high); now and then one lands on another side of a shape, up to 25 off. The same with every shape made each of the four kinds.
    The console's own way does the same when only the last bit of its input is turned over: from about as often to a fourth as often. How much the points' speed changes from step to step is the same over 1,600 to 3,600 steps (mean 22.23 and 22.16, 19.58 and 19.56, 63.4 and 63.5, 35.9 and 35.8).
  - **The picture is not the same**: folds fall a little differently. 63 pictures of stages 0, 3 and 9: at most 4,602 of 522,240 pixels by more than 16, all in the skirts of those looked at; nine in a row looked at, the same motion with other creases.
  - A cloth whose numbers run away (none seen) is laid out anew in the next step.
  - **Verified**: `rig_builder`, `rig_frame`, `cloth_normals` on four states against the original (the exact way); no race in 640 frames with the skirts on a thread of their own (28,28 on stage 3, 56,28 on 9).
  - **A painter may ask for the skirts' meshes** (the item's third part): `Painter::moving()`, off by default, and `takes()` gets them (`Mesh::moving`). The core writes nothing to such a mesh once it is handed over and its id never comes again: it stays as it is for as long as the painter holds the `shared_ptr`, past the picture's end too. It has no `boxes`.
    **Counted**, stage 3 frame 1100, 28,28: placing the skirts' corners is 1.54 of the GS's thread's 3.04 Mc; with `moving()` none of it is left there. **Verified** on a PC with the Vita's painter asking for them: 63 pictures of stages 0, 3 and 9, at most 156 of 522,240 pixels by more than 16.
  - **A splash's pieces are moved by a helper** (`nodes_tick`, `NodesBeside` in `effect_nodes.cpp`, `Side::kNodes`): a flat falling piece that is under way changes only itself and its picture's list, which nothing reads before the sprites' work. The game's thread holds them in their order, and with them all else that goes on those lists;
    a helper moves and links them, at the latest at the start of the sprites' own work. Under 48 of them, without a helper, or in a frame that may not be drawn as a fight: as before.
    **Counted** (ARM build, simulated cache, no times; stage 5, 56,29, the helper late): frame 1140, a splash of 606 pieces: the step 5.90 to 5.48 Mc, `nodes_tick` 0.89 to 0.47, the helper's work 4.69 to 5.07. Frames 900 and 1800, no splash: the same as before. In the splash the sprites' job is 0.46 longer (1.10 to 1.56), so a port with one busy helper gets less.
    **Verified**: memory of every frame of five fights (7,200 frames, stages 5, 3, 0, 9 and a story fight) the same with the helper late and on a thread; 123 pictures of stages 5, 3 and 0 the same to the byte; no race in 1,200 frames of stages 5 and 3; 88 of 88 touched tests, `effect_nodes` and `main_loop_frames` on four states, 34 self-tests. The whole suite: not run on this. **Unknown**: the gain on the console.
  - **The beach's 20 bystanders think beside the two fighters** (`input_fighters_tick`, `Crowd` in `input.cpp`, `Side::kCrowd`): a bystander's tick (`cpu_ai_tick`) reads where the fighters stand and its own things, uses no random numbers and writes only its own. The helper does them in their order, on a stack of its own that is put where the original's is afterwards.
    One who has gone more than ten looks for walls through the scene's queries, which the fighters' own routines may use: from the first such one on they are left to the game (`cpu_ai_asks_walls`). Not begun when a fighter is played by the same routine, or in Tekken Force's states. `flow_project_2215c0` no longer puts the console's matrix in the RAM for a moment on a wide picture: it takes it as a value.
    **Counted**, as above, the two changes together, before and now: stage 5 frame 900 step 5.46 to 5.10 Mc, frame 1140 (the splash) 5.90 to 5.12, frame 1800 5.06 to 4.69; stage 3 4.29 to 4.31, it has no such people. The helper's work is 0.4 more. Of fifteen stages only the beach has them, with 56,29.
    **Verified**: memory of every frame of the same five fights (7,200 frames) the same, late and on a thread; with the stack, 1,200 frames of stage 5; no race in 1,200 frames of stages 5 and 3. No fight played ever needed the walls, so it was forced: left to the game from another bystander each frame, 953 times in 1,000, 1,500 frames the same, late and on a thread.
    88 of 88 touched tests, and `cpu_ai_tick`, `input_live_tick`, `input_fighters_tick`, `flow_project_2215c0`, `input_command_match`, `fight_frame_spine` on four states. The whole suite: not run on this. **Unknown**: the gain on the console.
  - **Suite** on `eaef5df`: 1,592 of 1,594, the two known ones fail.
- **What the drawing's unexplained time in stages 9 and 3 is** (honmaru-vita's item 15 c, 2026-12-29): no work of the core, but waiting while the port's GS thread is late with the picture before.
  From the console's `run-23e7925a`, pictures 1100 to 2200 of each fight, "own" being the drawing less all of `side.h`'s works (**verified**, a script over `frames.txt`):
  the more of the game's drawing the GS's thread still overlaps (its time for picture n-1, less the step of n), the longer the same drawing takes. Stage 9: 5.3 to 5.9 ms up to 6 ms of overlap, 8.4 at 6 to 8, 9.8 at 8 to 10. Stage 3: 5.6 to 5.9 up to 4 ms, 7.7, 9.2 and 11.0 after. The cloth on the helpers does the same: 7.4 to 14.0, and 6.0 to 14.1. That is why the two go together. In stage 5 the GS's thread is done before the drawing begins: 4.3 and 4.8 ms.
  **Counted** (ARM build, simulated cache): the drawing is less work in stage 9 (2.01 Mc) than in 5 (2.84), and two cloths are 1.7 in all three, some 3.9 ms, which is what they take in stage 5. Lines that go from one thread to another: some 4,000 a frame for each thread, about 0.5 ms, and fewer in stage 9 than in 5; so the core's threads don't hold each other up.
  **So a helper cannot take it**: there is nothing to take. **Unknown**: whether the GS's thread slows the others (memory) or all are slowed by one thing, the chip for one. To find out on the console: a run in which the game waits for the GS's thread before it draws; if "own" falls to 5 ms, it is that thread. Making that thread shorter (10.8 and 11.6 ms there, 7.3 in stage 5) is worth more than its own time then.
- **A stage's things are made once, not at each round's start** (honmaru-vita's item 15 a and b, 2026-12-29). Each round's start asks for the stage's textures anew, and everything made of them was thrown away: 159 models of stage 3 and 174 of stage 5 got their materials again in one picture, with new textures for the renderer. The screen that stood still was the picture before, waiting for that one. Also, what had not been seen for 1,800 frames went and was made again when next seen.
  Now an image that comes again is the same one if every byte is (`Images::again`), and a stage's images and models, and the people's models, stay until another stage's images come (`Images::settled`, `Stock::stage_since`). Then the old stage's images go at once.
  **Counted** (ARM build, simulated cache, 200 frames around the second round's start, two Xiaoyus, not times): the game's thread's drawing 118 Mc less in stage 3, 84 in stage 5. Models that get their materials at that start: 159 to 0, 174 to 5. **Timed on the PC** (least of three): that picture was 5.1, 4.5 and 3.7 ms in stages 3, 5 and 9 against 1.2 to 1.3 usually; now it is not among the five slowest.
  **Verified**: memory the same in 2,700 frames of stages 0, 3, 5, 9 and 1,200 of a story fight, late and on a thread; 50 pictures around the round's start in stages 3 and 5 the same to the byte; no race in 1,200 frames of either (that run does not reach the second round).
  **Inferred**: that the 33 and 36 ms pictures of stage 3 on the console (2212, 2215) were such models dropped after 30 s; the time fits, the fight itself was not repeated. **Not measured**: the memory it takes (a stage's images and models stay as they were at the fight's start), and the console.
  **From stage to stage** (2026-12-29): the demo, 16,000 frames, and a story fight, 9,000, before and after: the game's memory the same in every frame, the program's most memory 92.6 to 91.1 MB and 93.6 to 93.6.
  **Suite** on `340ac5a`: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). **Ready to merge.**
- **The game no longer waits for the stage at the start of its drawing** (2026-12-30; honmaru-vita's CORE-REQUESTS 17). On the console (build `53801009`, core `798f15f`) the game's thread did 2.9 ms of the stage itself in stage 9 and 1.6 in stage 3.
  - **Why** (**inferred** from the code and those times): each skirt is a part of the cloth, so both helpers are at one when the stage's pieces are put up, and `Beside::take` waited for all the pieces before it looked at whether they were still good; it did most of them itself, and the helpers had little to do later in the drawing.
  - **Now** `take` looks first and waits for nothing (`StageWalk::still`); the pieces are over in `draw_beside_over`, at the drawing's end, as the flocks' are. Where they are no good they are waited for and undone, as before. An object shown or hidden in the middle of the drawing waits for them too (`stage_ahead_drop`).
  - **Counted**: nothing less to do; it is a matter of who does it and when, which the counts don't show. **Unknown**: the console's gain; at most what the game's thread did of the stage.
  - **Verified**: memory the same in 22,800 frames (stages 1 to 6, 8, 9, a story fight), late and on a thread, and 5,100 each way with a state for each thread; no race in 700 frames of stages 5 and 9 and 1,200 of 3 and 6; 160 pictures of stages 0, 3, 5 and 9 the same to the byte, with the helpers' work done as late as can be and on threads; 11 touched tests on four states, 34 self-tests.
  - **Suite** on `61f1719`, which has the entry below too: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). `t4r --software` through Arcade, Story, Time Attack and the demo, 4,500 to 6,000 frames each, ended normally. **Merged into `main`** (2026-12-30).
  - **Left**: the crowd in stage 5 (0.7 ms, no helper ever took it): the game needs it right after the two fighters' input.
- **Tekken Force: beaten enemies leave in time** (2026-12-30; item 22 of honmaru-vita's `CORE-REQUESTS.md`). `fight::beaten_most` (`core/fight/force_draw.h`), frames; 0, the default and in every test, is the original's rule. A port sets 600 for ten seconds: then any beaten one leaves so many frames after it is beaten, also in the picture, never still, or first in the list. No port of this repository sets it.
  - **Verified** (PC, `view --kind 9 --walks 1`, 6,000 frames each of stages 12 to 15): without it the longest took 1,420, 1,981, 721 and 1,981 frames, and one of stage 15 still lay after 4,843; with it none longer than 600. Test `force_draw` on tekken_force: 2,161 samples, no mismatch.
- **The big letters lie over the picture** (2026-12-30; item 23 of honmaru-vita's `CORE-REQUESTS.md`). Fonts 2 to 5 were added to the picture, a guess of 2026-12-16; the original blends them over it, with the soft alpha of their colours, and does not hold an alpha above 0x80 (`docs/specs/text.md` §5.1). YOU ARE THE CHAMPION! is gold now, GAME OVER a see-through silver, STAGE n a solid blue.
  - **Verified**: the routine's packets by `select_timer` (370 samples on each of three states, no mismatch); looked at beside the captures `attract_demo` and `loading_screen_before_match_match2`. No capture of the champion's screen was at hand.
  - **Seen on the way**: `view --mode 9` stops after the champion's screen with a write outside the memory in `flow_build_block_lists`, called as a file comes in; the same before this change. **Unknown** whether it can happen after a real run, where a fight came before.
- **The street's crowd: a weight that could go by the last frame's bone** (2026-12-30; since `150198c`). How much of a bystander shows (pose +0x4C) goes by a bone of this frame's, and `camera_focus_weight` read it while the helper might still be placing it. It is worked out in `people_over` now (`people_after`), before anything reads it; Tekken Force's way through the routine is another one.
  - **Found** by the thread checker in stage 4. **Verified**: no race in 850 frames of stages 0, 3 and 4; `camera_focus_weight` on three states, 1,200 samples each, no mismatch.
- **A port chooses the second helper's works** (item 25, 2026-12-30; `Platform::second_takes`, `core/platform/side.h`). On the Vita the second helper has the picture's thread's core and goes first: that thread stood still for 7.2 to 7.6 ms in the heavy views of stages 2 and 4 (measured there by the other agent), 3 of them the cloth's.
  - A bit for each `Side::Work`; the default is all, and then nothing changes. Without the cloth (`~(1u << Side::kCloth)`) the first helper does that after all else there is, and the second takes it only if it still waits when the next step begins (`Side::hurry`); what nobody has taken when it is needed the game's thread does, as before.
  - **Verified** (PC): self-test `side_second_takes`; memory and sound the same with two helpers and the cloth kept from the second, 1,200 frames of stages 2 and 4 and a story fight; no race in 850 frames of stages 2 and 4. **Not verified**: any time, which only the console can tell.
- **Suite** on `4ea563c` (2026-12-30): 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). **Merged into `main`.** `4280a11` (the second helper's works) came after it and has had the self-tests, memory, sound and race checks only.
- **The full suite on `16f839e`** (2026-12-30; items 24, 25 and 26): 1,592 of 1,594 jobs pass, the two that fail are the known ones (`record_scan`, `mode4_challenger`).
- **The full suite on `c5593a7`** (2026-12-31): 1,592 of 1,594 jobs pass, the two that fail are the known ones (`record_scan`, `mode4_challenger`).
- **The Mishima fortress (stage 15) as the first enemies come: counted, not solved** (2026-12-31; `--kind 9 --stage 15 --walks 1`, the player walking by itself; on a PC and an ARM build under qemu, no times of a Vita; nothing changed). The four Force stages side by side:
  - **The processor is not the likely reason**: 8.3 M simulated cycles a frame at 670 to 700, 13.0 at the most (740 to 750), where stage 13 has 12.2 and the Mall's heavy views 17.6. No single picture of 450 to 1,100 is long on a PC but the first (565, alike in all four). Hardly a new texture comes with the enemies (9,000 texels at the most in one picture).
  - **Pixels**: 8.5 screens at frame 680, 7.1 at 720. 2.9 and 3.2 of them are solid and leave depth, which a chip that sorts by tiles mostly does not paint twice (**inferred**). The rest at 680: see-through pieces 1.4, solid ones without depth 1.9, flat ones by the mask 0.9, the sparks' added light 0.7.
  - **Draws**: 190 a picture at 680, 771 at 732, as the enemies come in, while the pixels are still at 7. Stage 13 has up to 1,631 with 4.7 screens at most.
  - **Seen on the way, the Vita renderer's own**: the sparks (one draw of 260 sprites) are painted small in some pictures (0.15 screens) and in full size in others (0.7), from 580 to 750; its rule is an estimate of 1.6 screens for a run. **Unknown** which is faster there.
- **J9, 2026-12-31: a broken phone booth costs the game's thread less** (item 33 of honmaru-vita's `docs/CORE-REQUESTS.md`, its first part). What grew in `draw` after a break
  (**counted**, ARM build with simulated caches; not times): the splinters' looks, looked up twice each (at full strength, then at their own: 17 strengths in turn, and only the last
  look was known), and the pieces, some 80, each placed and handed over on the game's thread.
  - `Models::flats_`: the looks of late in a table, by texture and strength; let go of after 60 pictures without a flat thing.
  - `BrokenBeside` (`draw_nodes.cpp`), `Side::kBroken`, `ModelSink::kBroken`: the pieces go to a helper as one group, begun once the stage is, as the flocks do.
  - `debris_step`: the turns without the memory between them, and without the products of what is nothing. The same bits; note that the console's product by one is **not** always
    the number itself (1 x size, in that order, may be one less in its last place: seen in stage 15, whose pieces have other sizes than one).
  - The game's thread, stage 4 A, two Xiaoyus, `--breaks 600/100` (Mc a picture): before the break 11.49 (picture 620). After: 645 13.05 -> 12.05, 670 13.87 -> 12.78, 745 13.99 -> 12.93.
    `draw_frame` grew by 1.19 at 670, now by 0.26. The helpers have 0.5 more.
  - **The pieces cannot go in rows** (`gs/runs.h`): they never lie still. Each turns by the same angle in every picture and falls, through the floor in the end, until its time is over
    (**verified**, 33,676 steps logged). The whole booths of street C do stand still: still to be done.
  - **Verified**: memory, sound and 49 pictures of the booth fight the same as before (1,400 frames; helper late and on a thread); stage 15 with the enemies, 1,500 frames, the same memory
    and sound; `stage_debris` and ten more tests; 41 self-tests; no race with one helper or two. With the first two parts alone, 37 pictures each of stages 0 to 9 and the memory of
    12 to 14 were the same but for one pixel. **Not yet**: the full suite, and the Vita.
- **Christie's chains** (honmaru-vita's `docs/CORE-REQUESTS.md`, item 35): `chains` (0x18E1E0) swings 90 links of hers, 16 to 22 of another fighter's. It works outside the RAM now, reading the work block once and writing it once, and makes
  only the rows that change; and the first fighter's go to a helper (`first_pose`, `Side::kChains`, new between `kPose` and `kCloth`) while the second one's whole pose is at one: nothing reads those joints before `draw_rigs_start`, where the
  game waits for them. With no helper, or while one fighter is not moved, the game does them itself.
  **Counted** (ARM build, simulated cycles, not times; two Christies, file 33, stage 9, picture 1,000): `chains` 1.35 Mc to 1.14; the game's thread 7.34 to 5.99, the helpers 5.31 to 6.37.
  **Verified:** self-tests 41 of 41; `chains`, `chain_limits` and `world_matrices` pass on every save state with a fight (the menus' states fail them as they did before, with the same numbers); memory and sound of five fights
  (files 33,33 32,28 34,33 56,32 28,33; stages 9, 0, 3, 5, 11; 1,500 frames, helper late and on a thread) and of the four Force stages, 0 frames differ; 132 pictures of three of those fights, 0 differ; five runs with the thread
  sanitizer, one and two helpers, no race. The full suite on `43c1173`: 1,593 of 1,595, the two known ones fail (`record_scan`, `mode4_challenger`). **Not yet:** the Vita. Its `kSides` has to follow `Side::kWorks`.
- **The Mall's B: joining more does not pay, tried to the end** (item 33, 2027-01-01; nothing of it kept). Its heavy pictures are the round's opening camera (pictures 580 to 760: 702 draws on average, 901 at most); the fight after it has 201 on average, 288 at most. Counted with `view --stage 2 --place 1 --kind 1 --files 28,28`, every 20th picture:
  - Rows made ahead of up to 48, 96 or 200 models in place of 24: no fewer draws (702 to 705). The models with a gloss end the stretches before that.
  - Those models let in as well, rows of up to 200 and the eye's boxes at 11,000: 676 on average, 810 at most; the fight 193. The street's C gets heavier in the fight (277 to 288).
  - **The gloss "wrong in 78 of 96 pictures" was measured against pictures with rows, which are not exact themselves**: beside one without any rows (picture 606, pixels that differ at all) today's has 2,923 and the one with the gloss 407. At picture 580 a shop's window is really wrong with it (14,000 pixels off by more than 40); the row with the pane of 4 corners does it, **why is unknown** (not the lamps, not the view, not `ModelAt::cut`).
  - **Today's rows beside no rows**: picture 580 has 167,000 pixels that differ, nearly all by 10 of 255 or less, on the ceiling. Not seen by anybody, **cause unknown** (the sheets' texels are a guess).
  - In picture 606, 572 of the 858 draws change the program. Whether an order with fewer changes would save time on the Vita is **unknown**.
- **Droplets are made by the helpers** (item 37, 2027-01-01). A falling piece's first frame (`node_fall`, 0x237D48) works out its place, way and turn: four exact divisions, four exact roots, seven random numbers. Only pieces under way were the helpers'; new ones, 110 to 230 a picture in a hard fall, were made on the game's thread.
  Now the game's thread only moves the random numbers on by the seven a piece always takes (`sdk::rand_skip`, `nodes_born`), so what comes after gets the same ones; `fall_born` makes the piece from where they stood. `Side::kNodes` has up to four parts of about the same weight, and whoever is done last puts the pieces on their pictures' lists, in the old order. No new work in the list: the port needs no change.
  A piece is cheaper too: its random numbers and cosines are called as they are, and a division by 2^31 is a step of the exponent (the same bits).
  **Counted** (ARM build in qemu, simulated cycles, two Xiaoyus in the Jungle): a new droplet on the game's thread 9,600 before (120 in one picture, 1.15 Mc), 210 now (221 in one picture, 0.05 Mc); at a helper 6,800. The helpers' 1.5 Mc for 221 are spread over whoever is free, the game among them if it gets there first. **Unknown**: the time on a Vita.
  **Verified**: memory and sound of four fights (stages 3, 5, 3, 1), 1,900 fields, helper late, on a thread and two of them: 0 differ; 84 pictures of two fights with splashes: 0 differ; two runs with the thread sanitizer: no race; the tests of the effects and the random numbers. The full suite on `31eebe3`: 1,593 of 1,595, the two that always fail (`record_scan`, `mode4_challenger`). **Not yet**: the console.
- **Nobody waits for the second fighter's chains any more** (item 35, 2027-01-01). On the console the game waited 2.32 ms a picture for the helper's `pose` with two Christies, 0.35 with two Xiaoyus: the second one's chains were swung inside her pose, only the first's were a work of their own.
  Now both are noted while the poses are made and start together when the second pose is over (`second_pose_over`, `Side::kChains` with two parts); `chains_over` (was `first_chains_over`) is waited for where the first's was, and once more as the motion step begins. The list of works is the same, so the port needs no change.
  What the original leaves in `vf9` after the chains is no longer put there; only the sign of a nothing hangs on it, and the helpers' own copy was never the original's either.
  **Counted** (ARM build in qemu, million simulated cycles, two Christies, stage 9): `Game::step` with what it waits for 4.84 and 5.12, now 3.66 and 3.91 (pictures 1000, 1200); all together as before, 12.3.
  **Verified**: memory (but for the chains' dead work block on the stack, blanked in both) and sound of five fights with her, 1,500 fields, helper late and on a thread: 0 differ; 78 pictures of three fights: 0 differ; five runs with the thread sanitizer, one and two helpers: no race. The full suite on `31eebe3`: 1,593 of 1,595, the two that always fail (`record_scan`, `mode4_challenger`). **Not yet**: the console.
- **Release 1.0.0, Linux and Windows** (2027-01-01; Angelo asked for it; D29). `VERSION=1.0.0 docker/release.sh` and `docker/release-windows.sh`; the archives are called `honmaru-…` now and carry the licences, the GitHub release FFmpeg's source beside them. His list of what comes next is `TODO.md`.
  - **Found by trying the packages**: with no graphics card (`--software`, or a PC without Vulkan) the program crashed at the first fight, since the rows of a stage's things: `Gs::joins` and `leaves_out` asked a painter that isn't there. Fixed. Neither the suite nor the fight comparisons draw with the processor: **try `--software` before a release**.
  - **Verified**, unpacked from the archives: Linux in a bare Ubuntu 24.04, `--software`, Arcade and the demo, 2,700 frames each; on this PC's Radeon 2,700 frames and the usual start with the film; Windows in Wine, `--software` 2,700 frames, 9 pictures the same to the byte as Linux's, through Vulkan 1,600, the usual start.
    The suite ran on `6a9b683`; since then the core differs by those two checks for no painter alone. **Not verified**: a real Windows, and sound and gamepads of these very packages.
- **The full suite on `6a9b683`** (2027-01-01; the chains in parts, `stage` and `rigs` cheaper): 1,593 of 1,595 jobs pass, the two that fail are the known ones (`record_scan`, `mode4_challenger`).
- **A fighter's chains in up to four parts** (honmaru-vita's `docs/CORE-REQUESTS.md`, item 35; 2027-01-01). The Vita's times of `e223634`, by its agent: a hard fall's step is 8 to 10 ms (12 to 17 before), so item 37 is done; nobody waits for `pose` any more; `chains` is
  waited for 0.27 ms on average, over 2 ms in one picture of twenty, 4.8 at most. The game takes what is left of a work itself and waits only for a part in progress, and a part was all the links of a fighter. Christie has 45, in chains of two and three that share nothing but the
  bone they hang on, so `chains_split` cuts where no link hangs on one of the other side: parts of 9 to 12 links, others' 16 to 22 in one or two.
  **Counted** (ARM build, simulated cycles, not times; two Christies, stage 9, picture 1000): 8 parts, 2.41 Mc together, so some 0.3 each, a quarter of a fighter's; finding the cuts 0.015 for both.
  **Verified**: memory and sound of four fights with Christie (stages 0, 4, 5, 9; 1,000 frames; helper late, on a thread, two) 0 frames differ; the thread sanitizer with one helper and two, 700 frames each, no race; 43 self-tests. **Not yet**: the full suite; the Vita.
- **The helpers' `stage` and `rigs` made cheaper** (honmaru-vita's `docs/CORE-REQUESTS.md`, item 38; 2027-01-01). Less is done again each picture though nothing changed; nothing was moved to another thread:
  - The entries of a stage's list stay from one time to the next (`gs::Geometry::ModelList`): a model that comes to its old place takes no mesh and no look and nothing has to be let go of for it. What did not come again goes at the next start, and all of it after nine
    empty starts. `what`, `row`, the mesh and the looks stand together now, as does what every picture asks a known model about.
  - A model's headers are read again every 32nd picture in a row, not every 8th (`kLooked`), and a fighter's block goes by its first header until then. A known model is found by a table of 1,024 places before the map.
  - A fighter's bind pose is only compared when a round's start wrote it (`binds_anew`), and a sixteenth of it each picture. A palette is summed four words at a time.
  - What an undo needs of an object is 52 bytes, not 80; an object's matrix is only read by the update where a fade asks for it.
  - **Counted** (ARM build, simulated cycles, not times; Mc, before and after; all that the helpers do / `stage` / `rigs`):

    | Picture | all | `stage` | `rigs` |
    | --- | --- | --- | --- |
    | Mall B, files 64,9, 1100 | 4.65, 3.69 | 2.03, 1.58 | 1.23, 0.89 |
    | the same, 1300 | 4.60, 3.60 | 2.00, 1.54 | 1.24, 0.86 |
    | Street C, two Christies, 800 | 4.92, 4.28 | 0.89, 0.73 | 1.46, 1.04 |
    | the same, 1000 | 5.95, 5.08 | 1.80, 1.47 | 1.46, 1.07 |

  - **Verified**: memory and sound of seven fights (stages 0, 2, 4, 5; 900 or 1,300 frames; helper late, on a thread, two) 0 frames differ; 66 pictures (stages 2, 3, 4) 0 differ; the thread sanitizer, two helpers, 700 frames asked for in stages 2 and 4, no race;
    43 self-tests. A build with `T4R_CHECK_KEPT` makes every check that is skipped and says where it would have found something: 0 in 21 runs over all 15 stages (18,204 lines; six of the first 15 ended after 184 frames, and those stages were run again with other files). **Not yet**: the full suite; the Vita.
  - **Heavy fights of Mall B for a PC** (`view --stage 2 --place 1`): files 64,9 stays at 700 to 780 draws from 800 to 1520, 33,20 and 56,32 come close; 28,28 falls to 200 after the opening. Joining further was tried again on the first two: 739 to 730 and 655 to 646 draws on average, so
    it still does not pay.
- **Fewer draws in the street and the Mall: three ways tried, none kept** (the rest of item 33; counted on a PC with honmaru-vita's `view`, files 28,28, places as `--place`; no code changed):
  - *Alike parts that stand apart on the screen, as one* (the four phone booths and everything else drawn alike). What could join at best, over 150 pictures of each: street 11 to 16 draws in the mean and 49 at most (A 15.6, B 12.8, C 11.3); Mall 34, 19 and 16 in the mean. It would need a new kind of row and a look at every pair in each picture.
  - *Models with a gloss in the rows made ahead* (`Runs::kind` gives them none unless the gloss lies on the model's own solid triangles; about half of what the Mall draws by itself, and the booths' last part). Let in as they are, they save 2 to 3 % in the Mall and nothing in the street, and 78 of 96 pictures differ, up to 84,080 pixels by more than 8 of 255: the shine is wrong. Why is **unknown**.
  - *Rows for a wider place* (`DrawPrepare::eyes`, 9,000 round each place). In the Mall's B the round's opening shot (picture 604 of the item) stands some 900 outside, and 285 of its 629 parts drawn alone are in a row that may not be used there. With 11,000 the most goes from 900 to 827 draws, the fight there stays at 187; the street's fights get heavier (A 462 to 468, C 289 to 298), and more so with 14,000 and 20,000.
  - In the broken-booth runs timed on the console the game's thread was over, not the GS's or the picture's, so fewer draws would not have brought those under 16.7 ms (**inferred**).
- **A hit's pictures no longer go through the simulated memory** (item 36). It was not the sparks, which were materials already, but the ribbon behind a hitting arm or leg (`trail_quick`), twice over.
  Its texture reaches to 0.87500006 of 64, its picture has 56 columns: a 57th was asked for and the material refused (`Images::material`, now with 1/64 of a texel to spare). And its texture's register is still in the list, which loads a palette into the simulated GS:
  another in each field, so all the pictures that wait (some 40) were copied for sixteen colours. Now they are read out of the transfer that waits (`Gs::noted_palette`).
  **Counted** (PC, callgrind, the item's own script and tools, 30 fields; millions): the GS's thread with a hit and without, Xiaoyu 77.6 and 48.1, now 55.6 and 48.1; Christie 62.5 and 39.0, now 45.9 and 39.0; `copy_image` 18.3 and 12.8, now none. `Game::frame` is as before.
  **Verified**: self-test `noted_palettes` (3,000 random overlaps against every transfer done at once; it fails when the newest is not looked for first); 205 pictures of five fights with hits, 0 differ; those fights for 1,500 frames: the same sound, and in 80 dumps of two of them no word differs but in the display list (0x100000 on).
  **Unknown**: the time on a real Vita; the item expects 0.3 ms of the GS's thread at most, which is not the slowest there. The full suite on `a39f600`, with the fountain's rule in it: 1,593 of 1,595, the two known ones fail (`record_scan`, `mode4_challenger`).
- **The black holes in the Mall's fountain** (item 34): no part of the core's lists. The Vita's renderer draws "a shape cut out of its texture" in one draw instead of two (`look.cuts`), and what is faint leaves its depth then.
  The disc round the floor is a 64 by 64 texture (18 % clear, 11 % soft, 70 % solid) with a line of 3 to 12 of 128 all round its square; stretched over the floor the line is a wide strip nobody sees, and the water drawn after it fails the depth test there.
  **The rule** (`gs::Texture::cut_out(kinds, w, h)`): a mostly solid texture with more than one texel in forty that is faint and has nothing solid within three texels is no shape cut out. Two textures of the 16 stages (500 frames each): this one and one of stage 4.
  The core uses it for joined textures (`gs/sheet.cpp`); the renderer's `Recorder` counts by itself (`k.cut = clear * 4 >= all || ...`) and must call it too: **until then the holes stay**.
  **Verified** (PC, `view --stage 2 --place 0 --kind 1 --files 28,28 --at 90`, the renderer changed in a scratch copy): black pixels round the floor at pictures 900, 1000, 1100 and 1300 were 3,853, 3,364, 2,918 and 7,201, now none; one draw more (451 to 452).
  Six pictures each of stages 3 to 7: none differs. Self-test `cut_out`. **Unknown**: the look on a real Vita.
- **A long row of the stage's things is laid bit by bit** (J9, 2026-12-31; from the Vita agent's times of `d5c41ae`, 25 late pictures in stage 15). Many of the late ones came a picture after one in which the GS's thread had 20 to 30 ms in place of 5 (13 such from picture 8333 to 8654, 16 to 55 apart).
  - **Not the check of the headers**: by the picture's number modulo 8 the game's thread has 13.4 to 13.8 ms, none stands out; and it's another thread's time.
  - **Cause** (on a PC, the same play through; inferred for the console): walking through the fortress, a row (`gs::Runs`) gets one or two more models, at most every 16 pictures, and all of its 40 to 54 were laid anew at once: which faces lie on which. 0.2 to 0.45 ms on a PC, where all the rest of that thread's lists takes 0.2.
  - **Changed**: `Runs::Laying` goes on after each picture until it has looked at `kLaid` (600) faces; the row as it was is drawn until the new one is whole, whose last step has a picture of its own and no longer goes through all parts for every model. It counts and doesn't time, so a fight always gives the same.
  - **Measured** (PC, stages 12 to 15 played through, the time after one picture): 95 of 100 under 242 us before and 1,528 at most; now under 50, and 129 at most. As many draws as before (stages 0, 6, 9, 12, 14, 15: the means within 1 %).
  - **Verified**: self-tests; races clean on stages 0, 2, 9 and 15; memory and sound the same. **Pictures are not all the same to the pixel**, as rows are whole some pictures later and grow in other steps: at most 80 pixels by more than 16 of 255 in ten stages, 42 in Tekken Force, and once 502 in stage 15: two walls in the same place, between which the exact painter flickers too.
  - **Not found**: three steps of 30 ms (pictures 8663, 8664 and 8668 of that run). In ten other fights of stage 15 on a PC, some 25,000 pictures, no picture's own processor time is 2.5 times its neighbours', no file but the music's is read in between, and the music is read on another thread. The console has to say which part of the step it is.
  - **The full suite** on `4b6a62d`: 1,593 of 1,595; the two that fail are the known `record_scan` and `mode4_challenger`. **Not yet**: the Vita.
- **Tekken Force played through: no enemy goes through the PS2's programs any more** (J9, 2026-12-31; item 32 of honmaru-vita's `CORE-REQUESTS.md`; Angelo: 22 fps in the fortress after stages 12 to 14). The Vita agent found the cause: an enemy's mesh was known by its address and eight words of its block, and another stage has the same mesh at the same address with other headers.
  - **Changed**: a mesh keeps where in its block or file its parts' headers are (`Mesh::heads`), and `gs::heads_sum` is compared as well. All of them where the mesh was not in the last picture or the stage's textures are new, and in every eighth picture; in the others the first one's texture alone. The same for the stage's models (`has`), a fighter's batches (`posed`; `add_rig` now goes by the mesh's id) and the blocks of the display list (`Geometry::block`).
  - **Verified**, stages 12 to 15 one after the other (the item's command, 14,101 frames, a picture in 6 and in 3): 0 triangles by the strip in every stage; the core before, 2,805 in stage 15. The eight words were the same for another mesh 15 times in that run: all five kinds of enemy, at each change of stage. **The stage's models and the fighters could miss it the same way, but did not in this run.** Headers were found in all 170 blocks and 2,034 models; none is made anew over and over (four times at one address at most).
  - **Pictures**: 594 of the ten stages and of Tekken Force begun in each stage the same to the pixel. Of 46 of the run through all four, 2 differ, both in stage 15: at most 318 pixels by more than 16 of 255, the meshes in place of the packets.
  - New self-test `mesh_heads`: it fails with the search broken on purpose. The thread sanitizer clean on stages 0, 2, 9 and 15.
  - **It costs** about 0.1 Mc a picture of the game's thread (stage 15 from 728: 9.2 to 9.3; stage 12 from 2,400: 7.1 to 7.2; counted, no times).
  - **The full suite** on `d5c41ae`: 1,593 of 1,595; the two that fail are the known `record_scan` and `mode4_challenger`.
  - **On the Vita** (the Vita agent's run `run-d68ab73b`, 12 to 15 played through): 59.7 to 59.8 fields a second in all four; stage 15 had 51.3. 25 late pictures are left in 15, which are being looked at.
- **The fortress's burst: less for the game's thread** (J9, 2026-12-31; Angelo: go on). On the Vita that thread had 14.2 ms at picture 732 of stage 15 (`6454e36`). Counted, not timed: the ARM build with simulated caches, what the helpers can take left out (`HELPER=late`), a picture's mean over ten.
  Stage 15 from 728: 10.4 Mc to 9.2; stage 12 from 1,190: 7.5 to 7.1, from 2,400: 7.6 to 7.1; stage 14 from 1,190: 7.3 to 6.8, from 2,100: 7.9 to 7.4.
  - **The panel's list of commands** (`LayoutGsCmd`) began empty in each picture and was copied as it grew, 300 bytes a command for a shape hardly any has: 0.4 to 0.5 Mc. It keeps its memory now, and a command is about 120 bytes.
  - **A gloss the painter doesn't shade itself** (`MeshShade::look` 4, 22 parts and 210 triangles a picture at the burst): each triangle's three corners were shaded, also of those that face away. Now each corner once, and only where one shows.
  - **The burst's 248 curling pieces** (0x237708) go to the helper with the falling ones (`nodes_move`), once they are under way: then they use no random number and change only themselves and their picture's list.
  - **Verified**: 594 pictures of the ten stages and Tekken Force the same to the pixel for the first two, 224 of Tekken Force for the third; memory and sound the same as `b8fa049` in 2,000 frames of each Force stage, with the helper late and on a thread of its own; the thread sanitizer clean on stages 0, 2, 9 and 15; tests `effect_nodes`, `main_loop_frames`, `extra_nodes` and the layouts'. The full suite on `ae32a4f`: 1,593 of 1,595 pass, the two that fail are the known ones. **Not yet**: the Vita.
  - **For the Vita's renderer**: if it shaded look 4 too, 0.46 Mc less at the burst. It is look 2's turn of the normal, but added to the corner's own place: s + x / 4, t + y / 4 (`shade` in `core/gs/mesh.cpp`).
  - **Left as they are**: the enemies' poses, which the helper already halves; the wall checks of their AI (exact, 0.5 Mc at the burst for four).
- **`6454e36` timed on the Vita** (J9, 2026-12-31; the Vita agent's report, 14 runs, no crash; not measured here). Item 27: the two long steps in stage 4 from 31 and 32 ms to 22 and 23, still a small hitch; the Vita side looks at its own threads first. 28: the VS screen from 11.1 to 5.9 s in stage 2, 9.2 to 6.0 in stage 4. 29: the wait for the cloth from 1.02 to 0.14 ms in stage 4; the new order stays.
  - 31, the fortress, pictures 600 to 800: none late. Picture 680 (most pixels): game 7.5 ms, GS 5.1, picture 3.0; picture 732 (most draws): 14.2, 13.0, 14.7. Later in the run, at 1,500 draws and more, the picture's thread takes 28 ms and 26 of 37 pictures are late. Nearly all of those draws are the enemies' parts (on a PC 1,199 of 1,395 in one picture of stage 12).
    So it is the draws, not the pixels. `50c85f9` (the entry below) joins those parts, 7 to 9 draws for an enemy that shows whole; **not timed on the Vita yet**.
  - Sparks at full or small size made no real difference there (picture's thread 5.6 to 6.0 ms).
- **Tekken Force in far fewer draws** (J9, 2026-12-31; item 31, the Mishima Fortress; Angelo: fix it, without waiting for the Vita's times). Draws a picture as honmaru-vita's `view --cover` counts them, the mean of 16 pictures from 600 to 2,400 of a scripted walk, and the most:
  stage 12 from 1,522 to 448 (2,720 to 918), 13 from 740 to 411 (2,019 to 962), 14 from 980 to 476 (2,024 to 927), the fortress (15) from 598 to 451, and at its first enemies (picture 720) from 1,229 to 771.
  - **An enemy was 58 to 109 draws**: its strips take turns with some eight textures. `join_pairs` (`core/gs/join.h`) puts those of one look together, 7 to 9 draws, what hides all behind it first and without a blend. For one that shows whole; one that fades keeps its order and its draws (74 in the fortress).
  - **The painted walls' gloss kept their models out of the rows** (`core/gs/runs.h`), and cut the rows of the others. A gloss that lies on its own model's solid triangles goes along now, after all that is solid of the row; its normals and the matrices of its shade are taken to the row's space.
  - **The rows made ahead held for the fight's places alone**, and in Tekken Force the camera leaves them: in stage 13 three quarters of the questions were from outside. `StillModels::walks`: each row is also for the eyes near itself.
  - A row made in the fight keeps the order of faces that lie on each other (`lies_on`), and one that would come out as it is isn't made again: that happened up to 25 times to one row.
  - **Tried and left out**: an enemy's textures on one sheet. Too many colours; packed they blur, by up to 136 of 255.
  - **Verified**: memory and sound the same as before in 1,300 frames of each Force stage. Stages 2, 4 and 9 (900 frames each) and a story fight (1,200) the same too, with and without a helper thread. No race found by the thread sanitizer in stages 0, 2, 9 and the fortress, 850 frames each. Self-tests. The full suite on `50c85f9`: 1,593 of 1,595 pass, the two that fail are the known ones (`record_scan`, `mode4_challenger`).
  - **Pictures**, 224 of the Force stages and 370 of the ten others: at most 350 pixels of one differ by more than 4 of 255, but for two places. Fortress, picture 704: 2,656, where two wooden walls lie on the same spot; the software painter shows both, speckled. Stage 9: up to 19,761, as the renderer's `small_mists` now takes all of the arena's light
    (4.65 pictures of pixels instead of 5.88 in picture 640); without it, in the four pictures looked at, at most 2,454 differ by more than 4 and 11 by more than 16.
  - **Not less**: the core's own work at that spawn, 13.1 Mc a picture as before (5.2 the step, 7.9 the drawing; ARM build with simulated caches, no times), nor the pixels, 8.5 pictures at frame 680. **Unknown**: the times on the Vita. Some 15 us a draw were measured there once (stage 3), which would make it about 7 ms at the spawn: inferred.
  - Making a row takes up to 0.4 ms on the PC instead of 0.1, only while others come into the picture.
  - **Seen, older**: in picture 704 the painted wall's lower frame is brown with the hardware painter and black with the software one; two things on the same spot again.
- **J9, item 30: no trail and no blade for a fighter that isn't shown** (2026-12-31, `draw_frame`). Yoshimitsu's sword hung in the other fighter's intro. **A mistake of the port's, not of the original**: `0x196B6C` asks `0x215E60(0x40, i)` and `0x215600(i)` before `0x246DC8` and `0x247F80`, as it does before the fighters' textures; the port asked nothing. So it is no option.
  - **Why no test saw it**: `draw_builders` checks each routine by itself, and nothing checked which of them a frame calls. New test `draw_order`: the original's calls from `0x196A78` to `0x196BC8` against `draw_frame`'s, 64 cases of what is there and shown. It fails without the fix and passes with it in four states.
  - **Verified** (PC): 220 pictures of five fights against the version before: only those of the second intro in the two fights with Yoshimitsu differ (he as either player, stages 0 and 4), and there the blade is gone; in his own intro and in the fight it is as it was. The item's own command with `--software` too.
  - **Found on the way**: `draw_builders` on the capture `ko_match1` has 3 mismatches, all the word `0x2DAF04` (0x1F, the port 0x26); older builds have them too, and the suite does not run that state. **Unknown** why.
- **The full suite on `ebb9c27`** (2026-12-31; items 27, 28 and 29): 1,592 of 1,594 jobs pass, the two that fail are the known ones (`record_scan`, `mode4_challenger`). Item 30's fix came after it and has had `draw_order`, `draw_builders`, `draw_ready` and the pictures.
- **J9, item 29: the cloth goes before the picture's works** (2026-12-31; `Platform::cloth_first`, `core/platform/side.h`). Where the second helper leaves the cloth alone, the first one took it after all else there was, and went to the rigs and the stage between the two skirts. Now it does both skirts first, and the second does more of the rigs and the stage meanwhile: in `run-e212bca0` some 1.1 ms a picture (**inferred**), on the core of the picture's thread. A port that says no has the old order.
  It cannot begin before the motions' tick is over: the bones it hangs on come from there.
  - **The cloth's mesh is read for a third less** (`read_model`, `core/gs/mesh.cpp`): 0.65 to 0.46 M simulated cycles a frame for two skirts, the cloth's whole job 1.77 to 1.57 (stage 4, frames 840 to 860). Not times.
  - **Verified** (PC): 7,694 models read in eleven fights, the same to the byte as by the old reader; `side_second_takes` tries both orders; memory and sound the same with one helper and with two in stages 2, 3, 4, 9 (1,500 frames) and a story fight (1,200); no races in five runs of 850 frames; `rig_frame` and `rig_frame_tail` 0 mismatches; 370 pictures the same to the byte.
  - **Unknown**: the times on a Vita, above all whether the picture's thread is late more often with the new order.
- **J9, item 28: a stage's preparation on the VS screen takes about half** (2026-12-31; `DrawPrepare`, `core/gs/{solid,sheet,join,hides}.cpp`). M simulated cycles for all of it: **stage 2 3,889 to 1,769, stage 4 3,041 to 1,776, stage 3 3,764 to 1,342, stage 1 1,521 to 1,201**. Not times; **inferred** from the Vita's 8.6 s in stage 2: some 4 s there and in stage 4.
  - The same answers, asked for once or many at a time: whether a texture is soft only at its edges (`thin_edges`, 32 texels at a time, kept for each texture with its colours); the nearest colour of a sheet (`SheetColours`, 16 at a time); 24 textures' masks kept in place of 8; what a part has to come before in a joined mesh is first asked of a box round several.
  - **Verified**: all 10,071 joined meshes of 11 stages with their textures are the same to the byte as before; new self-tests `sheet_colours` and `thin_edges` against the plain way, on the PC and on an ARM build under qemu; 370 pictures of ten stages the same to the byte.
  - **Left**: all of it is still the first helper's. The second one could make the rows (**not tried**).
- **J9, item 27: the round's resets take less** (2026-12-31; `round_action`'s acts 2, 3 and 4, at the fight's first picture, its 149th and its 298th). M simulated cycles, everything on one thread, stage 2, the 149th: the picture **25.4 to 23.2**, of it `round_action` 11.3 to 9.4; its neighbours take some 10.5. Not times, and **not spread over several pictures**: the fight reads what a reset sets at once.
  - What it was: the two skeletons are set up twice in one reset, once before and once after the fighters are moved. The first one's world matrices and cloth, and the second one's cloth, are read by nobody (**verified** by spoiling them: only those words differed). They are left out (`SkeletonStarts`, `core/fight/round_start.h`), in the game's own calls only (`RoundHooks::game`); the tests' go the original's way.
  - A rig's rest pose is kept from one reset to the next and compared by its content (`Rest`); 8 or 9 of a fight's 12 are found so. With a helper the second fighter's world matrices are worked out beside the first one's (`skeletons_start_beside`).
  - **Verified** (PC): 39 pairs of fighters over the stages, 760 pictures each, old against new: memory and picture the same in every one; at the end of 101 resets no word differs outside the stack, where a few dead ones do. `fight_round_action`, `fight_round_states`, `round_state3`, `first_poses`, `skeleton_eval`, `world_matrices`, `fight_frame_spine`: 0 mismatches.
  - **Unknown**: the time on a Vita. **Inferred** from the counts: some 4 to 5 ms less, which is not enough for one field. **Left** in it: the motions' tick 3.3 M, the crowd's reset 1.1, the skeletons 2.2.
- **J9: less in the step and the drawing of the heavy views** (2026-12-31, for item 24's last part). M simulated cycles a frame, everything on one thread, frames 840 to 860 of two Xiaoyus' fight, an ARM build counted under qemu with a guess at the waits for memory: **stage 2 18.47 to 17.61, stage 4 15.50 to 14.87**. Not times.
  - **Poses that nobody reads are not sampled any more** (`first_poses_some`, `core/fight/round_start.cpp`; replaces the rule of 2026-12-27). It took 0.73 M of the step's 5.9 M on the game's thread through the entrances, when the Mall's fountain and the street's shops are in view: 8 poses a frame, all of the table in turn.
    Only the crowd reads them, and in the runs counted half to all of what was made ahead was never read. Now at most 4 a frame, those read first included, and only of motions that somebody has begun, on from the pose read last. Counted over 2,700 frames: the round samples at most 3 in a frame itself in stages 0, 2, 4, 5 and a story fight,
    in stage 8 up to 7 (over 3 in 54 of 1,551); stage 5, without a crowd, none at all in place of 1,939.
  - **The stage's objects cost a fifth less** (`GamePicture::Models`, the helper beside the picture's thread: 2.14 to 1.71 M in stage 2, 1.39 to 1.12 in stage 4). Of a known model only the mesh and looks that are drawn are copied, not all eight pointers. A model that was in the last picture too has its words read again in every eighth one, its header each time; in some 4 million cases (eleven stages, a story, the demos) that never missed a change.
  - `Images::still` is over at once when no image came; a row of objects touches only the parts it draws (`Runs::stretch`, `Found::parts`).
  - **Verified**: 370 pictures of ten stages the same to the byte as before; memory and sound the same in seven fights, one helper and two (with the new rule for poses on both sides, since what is left unread differs); no races in five runs; `first_poses` in four states, `fight_frame_spine` in six, `motion_sample`, `pose_eval`, `stage_fade`: 0 mismatches; 38 self-tests.
    **Unknown**: the times on a Vita.
- **J9, item 26: a row of objects grows only between two pictures** (2026-12-30, `Runs::learn`, `Runs::frame`). It grew in the middle of one, after its places had been looked up, so that picture could show other objects than it should, or miss some. `learn` now only notes that a row is due; `frame()` makes it.
  **Verified**: new self-test `runs_grow` (20,000 pictures of repeated models with a view that jumps, each visible one to be drawn once and in its place): 6 wrong before, 0 now; memory and sound the same in four fights, 5,700 frames, played two ways; no races (stages 2 and 4).
  **Not reproduced**: the item's own picture (stage 9, `--draw 8` and `--draw 3`): in some 520 pictures of the fight (`--draw 8` to frame 2,600, `--draw 3` from 600 to 1,200) the Vita side's old viewer drew what its fixed one did.
- **J9, item 24: rows of a stage's objects are made before the fight** (2026-12-30, `Runs::Still`, `core/gs/runs.*`; `join_row`, `core/gs/join.*`; `core/gs/hides.*`; `DrawPrepare::eyes`). The stage's own list is known on the VS screen, with where each object stands. Neighbours
  (at most 24, whatever they are drawn with) become one mesh there, and their parts are joined as those of one model are. Many see-through parts can only change places while the eye is where neither hides the other, so a row is made for boxes of eyes and **used only while the
  eye is in one of them**; elsewhere the objects are drawn as before. The boxes: 9,000 to each side of the middle of the fighters' marks, 500 below to 3,500 above, for each of the stage's places to fight in (the game rolls the place later). `Painter::rows()` turns it off; it needs `joins()` and `leaves_out()`.
  In each picture a row made ahead and one learned in the fight compete by the draws they save; the choice is kept from picture to picture and looked for anew every 16.
  **Verified**: draws a picture on a PC (the Vita's recorder, frames 740-960 of one fight each, before -> after, average (most)): stage 4 522 (866) -> 402 (769), 2 641 (901) -> 608 (895), 0 595 (689) -> 580 (606), 3 601 -> 574, 7 366 (567) -> 336 (509), 5 230 -> 217, 9 678 -> 667, 6 and 8 2 to 4 fewer; **stage 1 is worse, 271 -> 279**.
  Pictures every 50 frames: at most 265 of 522,240 pixels differ by more than 16 (stage 2). Memory and sound the same in eight fights, 11,400 frames, one helper and two; no races in five runs under the thread checker; self-test `hides` (4,000 pairs of triangles against drawn lines).
  Making them took 16 to 76 ms in all on a PC, the longest step 4 to 23 ms (mostly packing textures), on the helper while the VS screen is up. Sheets grow: stage 4 1,481 -> 2,299 K texels, stage 2 1,309 -> 1,647 K. The picture thread's own work: about 0.03 ms a picture more on a PC in stages 2 and 4, near the noise.
  **Unknown**: every time on a Vita, the VS screen's included.
- **Joined parts of models that fade, and shared textures in full colour** (J9, 2026-12-30; `core/gs/pack.*`, `join.*`, `sheet.*`).
  - **Fading**: a model with an alpha of its own was drawn part by part. Those whose place tells them to fade with the distance (`node_fades`, flags 0x208) have a third joined mesh for it, in the game's order, neighbours only. Its sheets may cost 8,192 texels for a draw saved, others 16,384.
  - **Full colour**: where 256 colours do not do, a sheet is packed as BC3, a byte a texel, with its smaller levels, for a painter that answers yes to `packs()`. The default is no: then nothing of this is made. Not for a texture of which more than a twentieth would be off by more than 16 of 255 (`packs_well`), and only textures that are all cut out or all not (`Texture::cut_out`): in stage 5 a palm's leaves covered each other wrongly without that.
  - **Draws a picture, frames 740 to 1,200, average (most)**, counted by the Vita's recorder on a PC with a scratch copy that takes them, before and after both: stage 3 583 (756) to 520 (644), 5 222 (356) to 210 (308), 2 420 (911) to 415 (901), 1 248 (364) to 243 (364), 7 363 (593) to 362 (566), 4 the same. Without `packs()` only the fading helps: stage 3 582 (755), 7 362 (566).
  - **Textures**: stage 3 80 to 260 K texels of sheets, 2 1,073 to 1,309, 4 1,437 to 1,481, 1 365 to 429. For the fading alone stage 4 has some 440 K more than before (994 to 1,437) and gains nothing.
  - **Pictures**, 11 a stage, of 522,240 pixels: by more than 16 at most 197 in one (stage 5), 129 in stage 1, 38 in stage 2, 2 in stage 3, none in 4 and 7.
  - **Verified** (PC): memory and sound the same in 1,200 frames of stages 0, 2, 3, 4, 5 and a story fight, helper late and as a thread; no race in 850 frames of stages 0, 3 and 4; self-test `pack_block`; making it all takes no longer on the VS screen than before (56 ms in stage 3 on a PC). **Not verified**: the console, whose renderer does not take `packed` yet.
- **Why stage 2 has so many draws** (2026-12-30): in its busiest picture (frame 740, 910 draws) the stage is 683. Of 755 parts drawn 22 frames later 338 have four triangles or fewer, 999 of 27,679 triangles in all: signs, glass, lamps and goods, most seen through, at 135 places; what is seen through keeps its order.
- **Parts that differ only in their texture in one draw** (J9, 2026-12-30; `core/gs/sheet.*`, `join_parts`). A stage's model has many small parts that are drawn alike but for their texture. What they show of theirs goes side by side on one texture, a sheet, and they are joined as parts of one look are.
  - A piece is what the parts use of a texture, also past its edges where it repeats, with 4 texels round it for the filter. A sheet is at most 256 by 256, of 256 colours; where there are more, colours of the same alpha become one, up to 3 of 255 off in a channel. It may cost 16,384 texels for each draw it saves, or it is not made. The same pieces are one sheet in all models.
  - Not for what is lit, mirrors or scrolls, for models that fade, or for layers of other textures on one place. `Painter::sheets` answering no brings the parts back; the default is yes.
  - **Counted** by the Vita's recorder on a PC, all draws of a picture, frames 740 to 1,200, two Xiaoyus, on average (and at most), after the entry below: stage 0 543 to 535 (696 to 689), 1 251 to 248 (389 to 364), 2 463 to 419 (1,023 to 910), 3 590 to 583 (773 to 756), 4 498 to 465 (974 to 864), 5 222 both, 6 266 to 255 (372 to 354), 7 393 to 362 (606 to 593), 8 348 to 346, 9 none.
    Tekken Force from frame 0: stage 11 386 to 372, 14 none.
  - **Little in the jungle**: its textures have some 250 colours each, so no two fit on a sheet. With sheets of full colour up to some 200 of its 480 stage and fighter draws could go (counted on dumps, not built); that is four times the memory a texel, or a compressed format made for it.
  - **Memory**: the sheets of a stage are 989 KB at most (stage 4), 921 in stage 2, 409 or less in the others, a byte a texel, without the smaller levels. The textures they replace are kept.
  - **Time on a PC**, `join_parts` for all models: 6 to 59 ms a stage (1 to 23 before), the longest model 5.5 ms; all on the VS screen, none in the fights looked at.
  - **Pictures**, 11 a stage, of 522,240 pixels: at most 125,790 differ in one (stage 4), nearly all by 1 to 3 from the colours; by more than 16 at most 28.
  - **Verified** (PC): memory and sound the same as `bab35f6` in 1,200 frames of stages 0, 1, 2, 4, 7 and a story fight, helper late and as a thread; no race in 850 frames of stages 0, 1 and 4; 34 self-tests. **Suite** on `0a3c80b`, which has the entry below too: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). **Merged into `main`** (2026-12-30). **Not verified**: the console. Its smaller levels are not made on a PC: far away a sheet's pieces could show a little of each other from the fourth level on.
- **Neighbouring models of a stage in one draw** (J9, 2026-12-30; `core/gs/runs.*`). `join_parts` joins within a model; this joins models that follow each other in a list and stand still to each other: all of one look (nothing changes its place in the order), or all solid (a draw for each look, for the depth sorts them).
  - Such rows are found in the fight: the same neighbours in four frames, placed the same to each other to a few hundredths of a pixel, and at least two draws to gain. The row's mesh is made then, one in four frames at the most, and grows when others of it come into the picture. At most 128 rows, of 256 models and 16,384 corners.
    A model that starts to move leaves its row by itself: every frame looks at where each one is. Only for painters that answer yes to `joins` and `leaves_out`.
  - The solid triangles taken out of a part now have the same look in all meshes (`Material::plain`; each mesh had its own before), or they could not be told to be alike.
  - **Counted** by the Vita's recorder on a PC, all draws of a picture, frames 740 to 1,200, two Xiaoyus, on average: stage 0 612 to 543, 1 282 to 251, 2 472 to 463, 3 595 to 590, 4 515 to 498, 5 240 to 222, 6 266 both, 7 443 to 393, 8 351 to 348, 9 641 to 624. The most in one picture hardly falls in stage 0 (701 to 696: the rows are not made yet).
    Tekken Force from frame 0: stage 11 390 to 386, 14 111 to 102.
  - **Little to gain in stages 3 and 4**: their neighbours are blended and of other looks, and their order shows.
  - **Timed on a PC** (sampled, 21 frames from 840 to 1,040, three runs): `GamePicture::send` 0.71 to 0.66 ms in stage 0, the same in 1 and 3, 0.51 to 0.55 in 4.
  - **Pictures**, 11 a stage, of 522,240 pixels: nearly all that differ do by 1, at most 5,215 in one picture (12,436 in one of stage 5); by more than 16 at most 91, single pixels along far edges.
  - **Verified** (PC): memory and sound the same as `bab35f6` in 1,200 frames of stages 0, 1, 3, 4, 9 and a story fight, helper late and as a thread; no race under the thread checker in 850 frames of stages 0, 1 and 4; 34 self-tests. **Not verified**: the console.
- **The VS screen without stops** (J9, 2026-12-30; item 21 of honmaru-vita's `CORE-REQUESTS.md`). `GamePicture::prepare` made at least 8 models a picture, however long they took: on the console 29 long pictures in stage 2, the longest 167 ms.
  - **Now** a helper makes them (`Side::kPrepare`), all the VS screen's pictures long. The game's thread lists what there is to make (`DrawPrepare::list`), which the game may change, and tells the painter of the new textures, eight a picture at the most. If no helper has come to it by the next picture, or there is none, it makes some itself: as many as begin within 4 ms, one at the least.
  - **The VS screen stays until all is made and told** (`fight::vs_held`, read by `fight_state_vs` as if a file were not in yet; false in every test), for 600 pictures at the most. After that the rest is made at the fight's first picture, as before.
  - What takes the RAM away waits for the helper first: another mode, a state before 6, a new start, the change of the sums (`prepare_none`, `prepare_pause`).
  - **Timed on a PC** (`view`, two Xiaoyus, stages 2 and 4, single runs), `prepare` on the game's thread: with a helper 45 to 54 ms in all, 5.2 at most in a picture, before; 4 to 5 in all, 0.9 at most, now. Without a helper it is about as before (50 to 58 in all; 4.5 and 6.6 at most).
  - **Verified** (PC): with 3 ms added to each model the VS screen stays until its 451st picture and nothing is left for the fight; with 15 ms the limit of 600 ends it. Memory and sound the same as `75d3575` in 3,000 frames (stages 2 and 4, a story fight; helper late and as a thread); 210 pictures of the ten stages the same to the byte.
    No race under the thread checker: into the fight with one helper and with two, and out of the VS screen by Start and Select in the middle of the making.
  - **Not verified**: the console. A big model still takes as long, but on the helper; where the helper shares its core with the picture's thread, that one may be held up.
  - **Suite** on `bab35f6`: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). **Merged into `main`** (2026-12-30).
  - **The two long steps seen there are something else, not changed**: when the stage's last file is in, one step goes through all of it for its sum (`req_pump`, 19.8 M simulated cycles, nearly all waiting for memory) and the next one unpacks and places 16 pieces (`res_service`, 18.3 M). The step before the fight is the round's own beginning.
- **Joining by where the camera can be: measured, not built** (J9, 2026-12-30). `join_parts` keeps two parts in their order if any eye at all could see one before the other. Tried in a scratch copy with a box round the places the camera had, for each model, in the very fight that was then counted: the best it could give, no real box is as small.
  - **Counted** by the Vita's recorder on a PC, all draws of a picture, frames 600 to 1,200, every 20th, on average and at most: stage 2 447 to 420, 1,032 to 934; stage 4 531 to 500, 981 to 887; stage 3 527 to 510, 781 to 737; stage 0 525 to 521, 698 to 693; stage 7 400 to 397, the most the same; stage 9 none. Letting it look at 20 times as many pairs without the box gives nothing (stages 2, 3, 4).
  - **Pictures**, 11 a stage, the most pixels of 522,240 that differ (by more than 16): stage 4 184 (91), 0 38 (3), 3 24 (4), 2 6 (3).
  - It would need a check of the camera in each picture and a second model for when it is elsewhere. Worth it only if the draws at the start of stages 2 and 4 still make pictures late on the console; those times are to come.
- `18059fd` is in honmaru-vita (`1520d56`); the other agent's count on a PC, stage 2, frames 480 to 1,100: 1,165 to 1,024 draws at most, 500 to 470 on average; at most 465 pixels differ, none by more than 16.
- **The Building's hidden sky: a trial for the Vita's renderer** (J9, 2026-12-30; Angelo: stages 1 and 4 could use some work). No code changed in the core.
  - **What fills them** (**counted** on a PC, the Vita's recorder of `31041cb`, two Xiaoyus): stage 1 has 351 draws at most, but 7 to 8.4 screens of pixels in the first half of the fight, as many as stage 9. Its sky and far houses come first, blended and without depth, some 3 screens; then the building hides nearly all of it.
    Stage 4 is at some 500 draws, 981 for a moment at a camera's cut (frame 740), and 4 to 6 screens; 1.4 of them are such a sky. It is the game's thread that had the most to do there on 2026-12-27 (the bystanders). **Unknown**: what limits either on the console now; both were never timed with a recent core.
  - **The trial**: the depth of the big solid parts alone, before all else on the picture; then everything as it was. What they hide fails its depth test and is not painted. A part is taken if it is a stage's mesh, not blended, tested or thrown, tests "as near or nearer", leaves its depth and covers 4 % of the picture or more.
    Not one that meets, on the screen (40 by 24 places), an earlier see-through part that leaves its depth: such a one would lose what is seen through it. Without that rule some 200 pixels in a picture are wrong, at the shiny windows.
  - **Counted**, screens of pixels, frames 600 to 1,020: stage 1 7.9 to 6.3 on average, for 11 to 24 more draws; from frame 1,080 on 2 more draws. Stage 4 0.1 less, once 0.7. Stages 0, 3, 6 and 9: nothing, or a little more, as the depth is counted too. So it is for stage 1 alone.
  - **Pictures**: stage 1, 52 pictures, the same to the byte; 6 to 8 pictures each of stages 0, 3, 4, 6 and 9 too.
  - **Unknown**: what it gives on the console. Its chip leaves out hidden solid pixels by itself, but not blended ones, which is what this is about. The trial's code is `build/scratch/first.h` (not in git), for `tools/view.cpp` after `recorder.end`.
- **The Mall's fountain in one draw** (J9, 2026-12-30; stage 2). On the console 34 of that stage's 35 late pictures are in the first 230 of the fight, with up to 1,159 draws a picture. Some 200 of those were the fountain's drops: small sprites, all alike but for the strength in the blend's register, so each was a draw by itself.
  - **Now** what is only added to the picture has that strength in its corners' colours (`GamePicture::Models::add_flat`, `more_flat`), and the drops are one list. Where the colour would be more than a corner can have, the rest comes in the same shape once more. Where the texture's light is cut off at one before the strength counts (some hit sparks), it stays as it was.
  - **Counted** by the Vita's recorder on a PC (`31041cb`, two Xiaoyus, 1,300 frames, every 20th looked at), all draws of a picture: stage 2 at most 1,158 to 1,032, its flat ones 270 to 47 at most; the other nine stages the same. ARM build under qemu, frames 780 to 786 of stage 2, all threads and the recorder: 11.42 to 10.09 M instructions a frame (not times). **Unknown**: the console's gain.
  - **Pictures**, the Vita's painter on a PC, mists on: stage 2, 55 pictures, at most 417 of 522,240 pixels differ, nearly all by 1 and none by more than 16; stages 0, 1, 3, 5, 6 and 9, 12 to 35 pictures each, the same to the byte.
  - **Verified**: memory and sound the same in 6,600 frames (stages 0, 2, 3, a story fight), late and on a thread; no race in 850 frames of stages 2 and 6; 34 self-tests. The harness has the same code and data as the one that passed the whole suite (1,592 of 1,594, the two known ones fail), so that result holds. **Ready to merge.**
  - **Left** in stage 2 (one busy picture): some 670 stage draws, and 71 blended layers drawn twice, as they leave their depth only where they are whole. Models of many parts and few looks (46 with 12, 25 with 5) can't be joined: some eye, wherever it may be, would see one part before another. Asking only for the places the camera can be in might join more; **not tried**.
- **The console's gain of `bdac5bc` and `0ce75b0`** (the other agent's run `63c159a4`, two Xiaoyus): the wait before all of the drawing, stage 3: late pictures 45 and 44 without it, 17 and 16 with it; it is on now. The joining: stage 0's GS thread 9.29 to 8.85 ms, late 25 to 10 and 7; stage 9 8.94 to 8.51, late 6 to 4; stage 3 fewer draws (838 to 775 at most) but no gain (against a single old run). Time lost to slow frames on the VS screen: stage 3 0.70 to 0.88 s, stage 9 0.58 to 0.51, stage 0 1.10 to 0.96.
- **The pictures' numbers of the two entries below are too low** (2026-12-30; the Vita agent found up to 749 differing pixels in stage 9 where 27 stood here). Three mistakes: the script gave the count of the picture with the most *strong* differences, not the greatest count; the second entry was compared with the airport's change, not with `0ce75b0`; the painter was an old copy of the Vita's, with its small mists off.
  - **Counted again**, `0ce75b0` against `bdac5bc`, the Vita's painter of `31041cb` on a PC, mists off, 20 pictures a stage, the most pixels of 522,240 in one (the most by more than 16 of 255 among the six pictures that differ most): stage 0 12 (5), 1 47 (25), 3 47 (7), 4 35 (14), 7 29 (3), 8 4 (0), 9 39 (7); 2, 5 and 6 the same to the byte. Stage 9, 80 pictures: 102 (18).
  - **The 749**: 576 of them are off by one. Frame 1475 of stage 9 has 282 with the mists on and 54 without; the other 258 (some pixels differ only without) lie in one patch of mist on the floor and are off by at most 2. **Inferred**: the mist is drawn a quarter as wide and high against a small copy of the depth, and a seam's changed pixel spreads over the mist there. The picture with 749 itself was not looked at.
  - **All of a picture's draws**, by the Vita agent, on average and at most: stage 0 522 to 477, 814 to 704; 3 471 to 460, 842 to 786; 7 364 to 347, 688 to 654; 9 468 to 443, 766 to 732; 2 496 and 1,161 as before. The counts below are the stage's draws alone. **Unknown**: the console's times.
- **Fewer draws in the other stages** (J9, 2026-12-30; Angelo: the same for all the stages). Three things kept `join_parts` from joining:
  - A part neither blended nor tested is opaque whatever its alpha (`opaque`); its texture's alpha was asked for though nothing reads it. Stages 7 and 9.
  - A model that is turned never came joined. The parts are now put together a second time for the other sides; where that gives the same, the joined model serves both (`Solid::turned`), without another mesh. Stage 9's arena.
  - `cut_out`: leaves and railings, there or not but for a soft edge of one texel. What hides all behind it may come before them. Two of them keep their order: letting them change saved 17 more draws in stage 3, but moved dark hairlines along the leaves, up to 355 pixels.
  - **Counted**, stage draws a picture with `leaves_out`, 2,600 frames, two Xiaoyus, on average and at most: stage 9 522 to 484, 730 to 664; stage 3 413 to 388, 671 to 625; stage 7 244 to 231, 503 to 482. Stages 0, 1, 2, 4, 5, 6 and 8 as they were, within 3. **Unknown**: the console's gain.
  - **The joining's time**, on the VS screen, measured on a PC, all models of a stage, before the airport's change and now: stage 0 5.5 to 5.7 ms, stage 2 4.2 to 13.7 (the longest model 0.4 to 1.9), stage 3 0.4 to 3.7, stage 9 0.9 to 3.2. The console's is **unknown**.
  - **Why these stages**: in the console's run `run-b3c854bc` late pictures were 26 in stage 0, 47 in stage 3, 8 in stage 9, none in stage 5; the late ones had 762, 553 and 647 draws on average and 15 to 16 ms of the GS thread, against 9 to 10 of all.
  - **Left**: stage 2, the most draws of all (549 on average, 802 at most) and never timed on the console. Its layers are half seen through and lie before each other: which is first shows, so they cannot be joined this way.
  - **Pictures** through the Vita's painter on a PC, 30 a stage: stage 3 at most 62 of 522,240 pixels differ, leaves' edges; stage 9 27, stage 0 2; stages 1 and 5 the same to the byte. Stages 2, 4, 6 and 7, 20 each, with two cut-outs changing places too: at most 4.
  - **Verified**: memory and sound the same in 6,800 drawn frames (stages 0, 3, 7, 9, story), late and on a thread; no race in 1,200 frames of stages 3 and 6; `t4r --software` through Arcade, Story, Time Attack and the demo, 4,500 to 6,000 frames each, ended normally.
  - **Suite** on the airport's change: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). The harness of this one has the same code and data. **Ready to merge.**
- **The airport's plane in fewer draws** (J9, 2026-12-30; Angelo: the planes drop frames). On the console every late frame of that stage had 600 draws or more, some 15 us of the GS thread each. The plane's models are a base and a dark layer in turns, 17 to 55 parts with 6 to 17 looks; `join_parts` kept the turns, as the layer fails its test in places.
  - **Now** a layer on an opaque part's own triangles may move whether or not it leaves its depth (`Flat::on`), and faces that lie nearer than 1/64 of the model's size keep their order (1/256 before). This is what was "tried and wrong" on 2026-12-29: with 1/256 a strip of the jet bridge changes, 254 pixels in one picture; with 1/64 it does not. **Why** is still **not known**.
    Parts whose boxes are apart no longer count towards the 150,000 pairs.
  - **Counted**, stage draws a picture with `leaves_out`, 3,400 frames, two Xiaoyus: airport 469 to 416 on average, 777 to 669 at most; stage 1 450 to 439 at most, stage 7 512 to 503; the others the same but for one draw. **Unknown**: the console's gain.
  - **Pictures** through the Vita's painter on a PC: airport, 116 pictures, at most 33 of 522,240 pixels differ (17 by more than 16): seams one pixel wide where far surfaces cross. Stages 1 and 7, 30 each: at most 24. Stages 2, 3, 5 and 9, 20 each: the same to the byte; stage 4 at most 6, stage 8 at most 2.
  - **Verified**: memory and sound the same in 7,200 drawn frames (stages 0, 1, 7, 8, story), late and on a thread; no race in 1,200 frames of stages 3 and 6. The harness has the same code and data as `0ce75b0`'s, whose suite result holds.
- **The wait is before all of the drawing now** (J9, 2026-12-30; CORE-REQUESTS 20): `Platform::before_draw()` comes in `Game::frame` between the step and the drawing, as trial 12 had it. After the helpers' starts it was too late: on the console (`run-b3c854bc`, stage 3, one fight each) 2.4 ms of drawing ran before it, and 48 pictures were late to 27 without.
  The same run: **item 18 on the console**, stage 3's GS thread 10.59 -> 9.90 ms, late 40 -> 27; stage 5 0.1 ms, stage 9 nothing.
  **Verified**: 7,200 drawn frames (stages 3, 5, 6, 9, story) the same in memory, sound and the drawing's sum as `df57eef`, with an empty call and with 3 ms of sleep there and two real helper threads; 34 self-tests, 11 touched tests in 4 states. **Unknown**: what it gives on the console here.
- **The fighters' cards in a wide picture** (Angelo, 2026-12-30; `docs/WIDESCREEN.md`): they stood at the sides before their turn on the VS screen, and were gone while still to be seen when the select ended. Now they come from and go beyond the wide picture's sides; the VS screen's bars no longer jump to its width.
  Only the drawing changed. **Verified** on the Windows build in Wine, through Vulkan, an Arcade fight's way in: 16:9 and 16:10 looked at, 4:3 the same to the byte as before in 730 pictures. **Not looked at**: Team Battle, Tekken Force, two players.
- **A place to wait before the drawing** (J9, 2026-12-30; CORE-REQUESTS 19): `Platform::before_draw()`, empty unless a port has its own; for the graphics thread to finish the picture before. It came in `fight::draw_frame` (moved since, see above) just after the fighters' models and the sprites are handed to the helpers,
  not before the drawing as in trial 12: so the helpers have these too meanwhile, beside the cloth, the stage's pieces and the see-through things, which they have from the step. Not called for a frame not drawn, nor in the menus. Its time is `Game::Spent::held`, and in none of the others.
  **Verified**: 8,400 drawn frames (stages 3, 5, 6, 9, story) the same in memory, sound and the drawing's sum as the core of before items 18 and 19, with an empty call and with 3 ms of sleep there and two real helper threads; 34 self-tests, 11 touched tests in 4 states; the Linux and Windows builds.
  **Unknown**: what it gives on the console. **Verified** too: the whole suite on `6af6624`: 1,592 of 1,594, only the known `record_scan` and `mode4_challenger` fail; the Linux game through Arcade, Story, Time Attack and the demo.
- **Flat things straight to the painter** (J9, 2026-12-30; CORE-REQUESTS 18): `Painter::takes_flats()` and `flats()` (`core/gs/draw.h`). A painter that says yes gets the `FlatCorner`s of a droplet, spark or cloud of dust as the scene has them, those outside the scissor too;
  without it nothing changes. Counted (qemu with a simulated cache, not times; 28 28, 30 pictures), `Gs::flat` with what it calls: stage 3 0.42 -> 0.06 Mc for 341 shapes, stage 5 0.43 -> 0.08 for 321. What the renderer then does with them is not in it, nor is what `paint()` no longer reads.
  **Verified**: memory, sound and the drawing's sum the same in 17,700 frames (stages 0, 1, 3, 5, 6, 9, story), with the call and without; 34 self-tests, 11 touched tests in 4 states. **Verified** too: the whole suite on `8eb5736`: 1,592 of 1,594, only the known `record_scan` and `mode4_challenger` fail; the Linux game through Arcade, Story, Time Attack and the demo. **Not done**: the console's time, the Vita renderer's side.
- **A first Windows build** (J9, 2026-12-30; D28; `docs/dev/WINDOWS.md`): `docker/release-windows.sh` makes the zip with MinGW, on Linux. **Verified** in Wine: two runs of 2,700 frames, 18 pictures the same to the byte as Linux's; Vulkan, the film, odd folder names, the log. **Unknown**: a real Windows, sound, pads, speed.
  In the core only `M_PI` (now `std::numbers::pi`) and the condition of `shade`'s AVX2 version changed.
- **Issue templates** (2026-12-30): something broke, not like the original, an idea, it doesn't build (`.github/ISSUE_TEMPLATE/`). They ask for no game data.
- **The console's gain of `3e7abf2`** (the other agent's run `46b7f423` against `6445450f`, ms a picture, stages 9, 3, 5): late pictures 15 to 13, 63 to 52, 0 and 0; the stage's work on the game's thread 2.8 to 1.5, 1.6 to 0.1, 0.1 to 0.0; the drawing 5.7 to 5.1, 6.5 to 6.0, 3.6 to 3.4; nobody waits longer for the stage or the cloth.
  - The drawing gains less than the stage does, for the game's thread now does more of the rigs (0.0 to 0.7 in stage 9, 0.1 to 0.3 in 3) and in stage 3 of the flocks (0.1 to 0.6), `late` and the sprites (0.2 more each). **Inferred**: the helpers are full while it draws. So what is next is less work (the cloth reads the most), or work begun in the second helper's free 6 ms at the field's start.
  - In stage 3 the game's thread is over 16.7 ms in 20 % of the pictures, the GS's in 12 %.
- **The console's gain of `798f15f`** (the other agent's run `53801009`): the game's drawing 8.4 to 5.9 ms (stage 9), 8.3 to 6.7 (3), 4.8 to 3.5 (5); late pictures 84 to 34, 144 to 107, 3 to 0.
- **A helper empties the lists of a picture that is done** (2026-12-30). The game's thread let go of some 240 models of an older picture as each drawing began (`GamePicture::draw`), and their counts come from the memory. They are put aside now (`let_go`) and a helper empties them after the drawing (`Side::kTidy`, a new work, the last: `frames.txt` needs its column).
  - **Counted** (ARM build, simulated cache, not times; two Xiaoyus, frames 1300 to 1340), the game's thread's drawing: stage 3 1.45 to 1.33 Mc, stage 9 1.21 to 1.11; the helpers' work 0.19 and 0.15 more.
  - **Verified**: memory the same in 9,300 frames (stages 3, 5, 9, a story fight), late and on a thread, and 5,100 each way with a state for each thread; no race in 700 frames of stages 5 and 9; 160 pictures the same to the byte; 11 touched tests on four states, 34 self-tests. The whole suite: see the entry above. **Unknown**: the console.
- **Why the drawing is slow on the console** (2026-12-30; the runs `9d9dad65` and `24a53daa`, both on core `57d0aa8`; the threads' times put together from `frames.txt`, so when each began is worked out, not measured):
  - **Verified** from those: with the GS's thread at work all through the first 5 ms of the drawing, the drawing's own part takes 8 to 10 ms, without it 5 to 6; the cloth on the fourth core goes the same way, 11 to 13 and 6.5 to 7.5. The step hardly minds (0.0 to 0.2 ms for each ms of that thread, the drawing 0.65 to 0.8). The picture's thread makes no difference.
  - **Inferred**: they are in each other's way at the memory or the second cache. In the simulation 70 % of the drawing's cost is waiting for either, of the step's 50 %, of the GS's thread's 35 %.
  - A shorter GS thread meets the drawing less often (stage 3: 758 to 397 pictures all through those 5 ms), but where it does, the drawing is as slow as before or slower. Why is **unknown**. So what helps for certain is a drawing that asks the memory less, or a GS thread that is over before it.
- **What is seen through is prepared ahead, by a helper** (2026-12-30; the Jungle's leaves above all). `sort_seen_through` looked at every object of the late list (0x1B34900; 108 in stage 3) and `draw_seen_through` made each one's model on the game's thread. Both are a work of their own now (`Beside::work_late`, `Side::kLate`), begun with the stage's right after the step and good under the same conditions; if they don't hold, it is undone and all goes as before.
  The game's thread still puts them in their order among the fighters, bystanders and sprites, and marks each one (`ModelSink::add_one_of`, a model of the last of the stage's groups).
  - **Counted** (ARM build, simulated cache, not times; two Xiaoyus, frames 1300 to 1340), the game's thread's drawing: stage 3 1.80 to 1.45 Mc, stage 5 2.02 to 1.83; the helpers' work 0.43 and 0.27 more. With the entry below: 2.62 to 1.45 and 2.84 to 1.83.
  - **Verified**: memory the same in 22,800 frames (stages 1, 2, 3, 4, 5, 6, 8, 9 and a story fight), late and on a thread, and 5,100 with a state for each thread; 160 pictures of stages 0, 3, 5 and 9 the same to the byte; no race in 700 frames of stages 5 and 9 and 1,200 of 3 and 6; 11 touched tests on four states, 34 self-tests. **Unknown**: the console.
  - **Suite** on `7218da1`, which has the entry below too: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). `t4r --software` through Arcade, Story, Time Attack and the demo, 4,500 to 6,000 frames each, ended normally. **Merged into `main`** (Angelo, 2026-12-30).
  - **Tried and dropped**: the stage's quick look (`StageWalk`) for that list, on the game's thread: right in 25,500 frames, but only 0.02 to 0.04 Mc, for most of them are in view.
- **Less drawing for the game's thread** (2026-12-30). From the console's `run-38a38f75` (core `0056766`; **verified**, a script over `frames.txt`): of the pictures that came late, the game's or the GS's thread was over 16.7 ms in 121 of 147 in stage 3 and 74 of 93 in stage 9; in stage 6 the chip alone in 421 of 550. So the threads are still the limit in 3 and 9.
  - **The limbs' trails** (`draw_trail`) are worked out in ordinary floats and go to the painter in one go for each trail, not a quad at a time. Its state in the memory stays exact. `exact_picture` has the old way.
  - **The fighters' bones for the picture** (`bones_ready`, rig +0x190), which only their drawing reads, are made by the helper that draws them; on the game's thread when nobody else does it. **The skirt's second copy** is made by the helper that made the first.
  - **Counted** (ARM build, simulated cache, not times; two Xiaoyus, frames 1300 to 1340), Mc a frame of the game's thread's drawing, before, with the trails, with all: stage 3 2.62, 2.31, 1.79; stage 5 2.84, 2.53, 2.02; stage 9 2.04, 1.70, 1.22. The step is some 0.08 more, the helpers' work 0.4 more, the GS's thread the same.
  - **Verified**: memory the same in 12,000 frames (stages 0, 3, 5, 9 and a story fight, late and on a thread) but for the trails' places on the screen (0x1CE05B0, 0x100 bytes), left out of the comparison; with a state for each thread 5,100 frames more, each way; no race in 700 frames of stages 5 and 9;
    160 pictures of stages 0, 3, 5, 9: 142 the same, 2 pixels in all off by more than 16; 10 touched tests on four states, 34 self-tests. **Not verified**: the whole suite, and what it gives on the console.
- **The Linux game ended itself as a fight began** (found 2026-12-29 while taking pictures; `main` at `0056766` has it): "write past end of buffer @4294951520". The jobs of the second fighter's motion and pose found their stack through variables that are one a thread, and the helper's own were empty. With `T4R_ONE_GAME`, as the Vita's port and all the test players are built, there is one for all: **the Vita does not have it**, and no check here could see it.
  They go by what the job is handed now (`s_mine`, `s_chains`). The other jobs were looked through: none does the same.
  **Verified**: `play` built without `T4R_ONE_GAME`, four fights of 1,200 to 1,300 frames, late and on a thread: memory the same in every frame as before the helpers' newest work; no race in 700 frames of stages 5 and 9; `t4r --software` through Arcade, Story, Time Attack and the demo, 4,500 to 6,000 frames each, where it ended after some 800.
  **For next time**: a change to `platform/side.h`'s jobs is to be tried in both builds (`-DPER_THREAD=ON` in the scratch copy of the port's CMakeLists).
  - **Suite** on `de2a601`: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). Ready to merge.
  - **Two parts of one skirt** (the item's second part): not done, one skirt is now some 0.5 Mc. Two skirts still go to two helpers.
- **Stage 9's copy of the picture is left out where its screen is far from the view** (2026-12-29). `draw_glow` keeps the whole picture at 0x15B at the end of nearly every frame, for the arena's screen (`draw_ground_light`, one flat strip) to show in the next. For a painter that
  `leaves_out`, and only while a round is fought (state 5), it is not made when the screen's four corners lie wholly beside a view 2.5 times as wide and high (`screen_near`). Other painters get it always.
  - **Counted**, three fights of some 2,190 frames (files 57,64; 56,29; 9,65): copies 1,663 to 919, 2,159 to 1,406, 2,159 to 966. The screen is drawn from the copy in 347, 1,179 and 601 frames; never after a copy that was left out. Each saves one draw of the whole picture and a change of target. **Unknown**: what it gives on the console.
  - **Verified** with `LEAVE=1`: 128 pictures of stage 9 through the Vita's painter on a PC the same to the byte, among them frames 586 to 596 and 1340 to 1379 of 9,65 one by one. The memory of 3,400 frames the same, helper late and on a thread. 88 of 88 touched tests, 34 self-tests.
  - **Tried and dropped**: also in the round's other states. There the camera jumps, and frame 589 of 9,65 would have shown an old picture; making the copy at that frame's start instead costs the Vita its way straight to the screen, so the whole frame came out softer.
  - **Suite** on `2742b48`: 1,592 of 1,594, the two known ones fail.
  - A fast turn of the camera into the screen within one frame of a round would show the copy before; none was seen in the three fights.
- **For the Vita's agent: what stage 9 draws elsewhere than in the picture** (frames 800, 960, 1120, the same order in each; its request of 2026-12-29).
  1. The picture (page 0, with depth): 547 to 715 draws. 2. The shadow's image (0x1DB): a flat clearing and 1 or 2 silhouettes. 3. The picture: one thrown shadow, reading 0x1DB. 4. 0x1DB again: clearing, one silhouette. 5. The picture: the other shadow and the fighters. 6. 0x15B (512 wide, no depth): one draw that reads the finished picture.
  7. The screen: 10 to 35 flat draws, reading page 0.
  Both passes of 0x1DB can come before the picture, if each has a target of its own (`shadows_first` does so). 0x15B cannot: it copies the finished picture. Stages 3 and 5 have the same two shadow passes, stage 6 one; none but 9 has 0x15B.
- **The Jungle's leaves** (same request). `solids()` splits the opaque triangles off already. At frame 960 what is still tested or blended covers 4.69 screens, 0.48 of them wholly clear, against 0.91 opaque: 84 % of the area. Cutting finer wins little (triangles that are clear all over: 0.01 screens; in quarters: 0.06).
  - Neighbours there cannot be joined because they differ in their texture, and only in that. **Counted**, with one image for each model and the order kept: stage 3 638 to 339 draws, 2 738 to 592, 5 281 to 217, 6 174 to 128, 0 699 to 650, 1 222 to 191, 9 570 to 548, 8 85 to 81.
    The price: the textures have palettes of their own, so a shared image would be 32-bit, four times the memory a texel, with bleeding in the smaller sizes. **Not built.** A cheap way to know first: a trial on the console that gives all the Jungle's leaves one texture, so that they join by themselves. The picture is wrong, the time is not.
- **The arena in 30 % fewer stage draws** (2026-12-29). Its models have a base and a light on the very same triangles, in turns; `join_parts` kept the turns, as a blended part might show what is behind it. A part that lies on an opaque one's own triangles, and all of whose texels pass its test and leave their depth, shows nothing
  else, so all the bases go first now and then all the lights (`Flat::on`, `leaves_all`).
  - **Counted**, stage draws of frame 960 with `leaves_out`, the same triangles: stage 9 810 to 570, stage 0 727 to 699; 1, 2, 3, 5, 6, 7 and 8 as before. **Unknown**: what it gives on the console.
  - **Verified**, 27 pictures a stage through the Vita's painter on a PC: stage 1 the same. Stage 9 differs by at most 32 of 522,240 pixels, stage 0 by 14. That is the painter's own step of depth (`Recorder::step_of`: a quarter for each blended part before it in the model, now fewer): with the same step for all, stage 0 is the same to the byte and stage 9 differs by at most 2.
  - **Tried and wrong**: the same for lights that fail their test in places (stage 0's dark layers, 727 to 591): up to 281 pixels, a dark strip gone from a pillar. Why is **not known**; those keep their turns.
  - **Suite** on `b8c0b3a`: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`).
  - Also seen: 110 of the arena's opaque draws come as blended, but the Vita's painter takes the blend off itself (`Recorder::ready`), so there is nothing to win.
- **A field of small objects: only those near the picture are gone through** (2026-12-29; the Jungle and the beach have some hundreds each, of which 1 to 53 were drawn in the frames looked at). Each is moved as before, but where its place, with the farthest any of them reaches, is surely out of view (`OutOfView`, the
  stage's own test, `stage_walk.h`), its matrix, middle and view are left as they were; it is brought up to date when it comes near. On the Vita the game's thread waited 1.6 ms a field for this work in stage 5 (mean of the fight's seconds, `418fd146`).
  - **Counted** (simulated Mc, not times), the helper's share before and after: beach frames 1100, 1140 and 1800 4.00 to 3.68, 4.94 to 4.70, 3.42 to 2.74; Jungle frame 2064 4.00 to 3.86. The game's own share is the same. **Unknown**: what it gives on the console.
  - **Verified**: 27 pictures each of stages 5 and 3 the same to the byte; the sound of 3,000 frames the same; memory differs in 1,059 of 1,500 frames of each, and in six of them looked at word by word only in the fields' objects and the two ends of their list: those that are drawn are the same ones in the same order, every word alike.
    Stages 0, 9 and a story fight: every frame's memory the same. No race in 640 frames of stages 3, 5 and 9. 88 of 88 touched tests, 34 self-tests.
  - Of stage 5's 18 seconds that could be compared, the game's thread took 14.95 ms with core `43c7c8e`'s forerunner and 14.93 with `b0306f3`: the splashes got cheaper, the calm seconds did not.
- **No freeze when a fighter first appears** (2026-12-29, item 13 of honmaru-vita's `CORE-REQUESTS.md`: 180 and 204 ms in stage 4, some 3 and 6 seconds into the fight). The fighters' joined meshes are made while the VS screen is up, some a frame; where that screen ends too soon, the rest was dropped and made as each fighter was first drawn.
  Stage 4 has the most to prepare of those timed. What is left is now made at once before the fight's first picture (`GamePicture::prepare`, `all`), so the VS screen stands a little longer there (Angelo: its length does not matter; how much on a Vita is **unknown**).
  - **Verified** on a PC with the preparation held back to the VS screen's last 7 frames: stage 4 made a fighter's meshes in the fight's 157th picture before, and all of them before the first now; stage 9 was ready either way. Memory and sound of 700 frames are the same; 267 pictures of stages 0, 4, 6, 8, 9, 12 to 15 are the same to the byte; no race in stages 4 and 14; the touched tests pass in two states.
    **Verified**: the full suite on `f61301d`, 1,592 of 1,594 (`record_scan` and `mode4_challenger` fail as before). That the console's freezes were this is **inferred**, from the time they came and the memory that grew in those seconds.
- **The full suite on `b0306f3`** (2026-12-28): 1,592 of 1,594 pass; `record_scan` and `mode4_challenger` fail as before. It covers the entries below: ready to merge.
- **The longest steps, and stage 9's drawing** (2026-12-28, item 11 of honmaru-vita's `CORE-REQUESTS.md`).
  - **Tekken Force: about half the poses on the helper** (`poses_beside_start`, `core/fight/second_motion.cpp`; from `camera_focus_weight`). Some 13 fighters were posed one after the other on the game's thread. A pose goes by no other's but the player's place, so the last ones' motion, floor, head and bones in the world
    are worked out beside the first ones'. What starts a blend, the light and the walls (whose search has a list all share) stay on the game's thread. A fighter in a motion whose first poses are kept is not given away, and then nobody is. Over 1,400 frames of a bot's fights it was in use in 96 % (stages 12 and 14, some 3 fighters) and 90 % (15, 1.8); in stage 13 never.
  - **The airport (stage 8)**: the list of people to draw beside the game had 32 places, and some 42 are drawn; the others were done on the game's thread. It has 80 now.
  - **Stage 9 (the arena)**: models whose pictures change each frame were split and joined anew every frame, with nothing coming of it (`Models::look`, only tries that worked were counted). Each set of looks is kept with what came of it, up to 8 a model.
  - **Counted** (simulated Mc a frame, ARM build under qemu, 10 frames each, before and after). Step: Force's busiest moment (stage 14, frame 2200) 7.22 to 6.26, others of Force 5.42 to 5.11, 4.82 to 4.47, 4.94 to 4.58, 4.09 to 4.00, with 0.3 to 1.2 more for the helper; stage 8, frame 800, 7.40 to 7.09, frame 1400 6.49 to 6.40.
    Stage 9: the helper's part of the drawing 4.30 to 3.65, 4.01 to 3.37, 4.76 to 4.09. **Unknown**: the times on a Vita.
  - **Verified** (2026-12-29): stages 8, 9, 12 to 15 and a story fight, 15,500 frames, the helper late, on a thread and none, against the version before: 0 differ in sound or memory. (Left out of the memory: the top 4 KB, the stack. In Force some words there, below every frame in use, are left by another fighter's pose than before; 8 to 55 in the three frames looked at.)
    **What this entry said on 2026-12-28 was not so**: that comparison had run the old program twice (the build had passed the copied files over by their times). Run properly, `b0306f3` had 20 frames in stage 14 with 2 or 3 other words at `0x2D9020`, where a blend's start works: when two fighters begin one in the same frame, another's leftovers stayed there. Nothing read them (the sound and all other memory were the same), and since the commit after `8b67505` they are as before.
    240 pictures of stages 0, 6, 8, 9, 12 to 15 through the port's recorder: all the same to the byte. No race found in stages 8, 12 to 15. The touched tests pass in two states (88 of 88); they don't go through the helper's path, which the runs above do.
- **The beach's water: no one draw for it** (2026-12-28, item 10). Two kinds of pairs lie over each other.
  - **(A)** 19 pairs on the very same corners and texture: some of the texture added, then the picture times the texture's alpha. One draw can do both, and it was made and tried: 16 fewer draws there (4 in stage 2), at most 7 pixels a picture off by more than 16, but only 0.01 to 0.03 of the 6.6 to 11.1 screens of pixels in a frame saved (the port's `view --cover`). **Not kept.**
  - **(B)** The water itself, 39 draws: a layer that writes its mask into the picture's alpha, then foam or sand that goes by it. One draw would need both textures at once, which is the renderer's to decide; the pairs' boxes are the same, their triangles only partly. The masks can be no more than the 1.17 screens of 7.42 that "mesh adds" has in frame 960.
- **Droplets: the beach's and the Jungle's splashes** (2026-12-28, item 12 of honmaru-vita's `CORE-REQUESTS.md`; Angelo asked for the Jungle too). A splash is some 480 to 590 drops at once (demo, files 56 and 29: stage 5 from frame 1140, stage 3 from 2064).
  - **Images are held, not written, for a painter** (`Gs::hold_noted`): on the beach the splash's pictures take turns in the same places, and each frame wrote 12 of them into the simulated video memory (1.9 Mc) that nothing read. The last of each place is kept, and written when somebody does read.
  - **Where a drop is on the screen, in ordinary floats** (`sprite_seen_fast`, `core/fight/draw_scene.cpp`). One thing of it reaches the game's memory, whether it is out of sight (its life): any number within four pixels or more of its limit goes the exact way as before.
  - **A wide drop is one piece**, not 4 to 16 strips (a habit of the PS2's; the exact picture still has them). `Gs::emit` writes a piece once, not copied three times over.
  - **The list of drops** (`nodes_tick`) calls `node_fall` directly, and has the next drop fetched while one moves. The fetching is **not measured**: the simulated cache does not know it. What is left of a drop in the step is mostly waiting for the memory.
  - **Counted** (simulated Mc a frame, ARM build under qemu, 14 frames of a splash, before and after): beach step 6.16 to 6.01, `Game::draw` 4.05 to 2.18 (the images; with a painter that records they are the GS thread's), helper 5.88 to 4.90, chain 1.95 to 1.85;
    Jungle step 5.66 to 5.46, draw 2.42 to 2.32, helper 4.91 to 3.99, chain 2.39 to 2.00. Calm frames: the same but for the helper on the beach, 4.23 to 3.96. **Unknown**: the times on a Vita.
  - **Verified**: `t4r_picture_diff`, stage 5 1,200 and stage 3 2,110 frames, against the exact picture: no other word of memory, the same sound, at most 183 and 121 pixels off by more than 16 in a frame. Before and after, helper late, on a thread and none: 0 of 3,310 frames differ in memory or sound; no race found.
    186 pictures of stages 0, 3, 5, 6, 9, 14 and a story fight on the beach through the port's recorder, before and after: at most 33 pixels off by more than 16. The touched tests pass in two states.
- **The full suite on `2f18566`** (2026-12-28): 1,592 of 1,594 pass; `record_scan` and `mode4_challenger` fail as before. It covers the entry below.
- **A stage's parts that lie wholly beside the picture can be left out** (2026-12-28; Angelo's yes the same day, for exactly this: nothing of a fighter, a silhouette or a mesh of one frame). `Painter::leaves_out`, **off unless the painter
  asks for it**: a port that does not know it draws as before. `make_boxes` puts a box round each part of a stage's mesh and one round them all; `PartSight` (`core/gs/mesh.h`) leaves a part out when its whole box is beyond one edge of
  the picture, with 16 pixels to spare, or behind the eye. The 3D is always drawn in the game's own 640 columns, so 4:3 and wide pictures need no other test.
  - **Draws of a whole frame, all and then with it** (counted, ARM build under qemu, three frames a stage, wide picture): stage 0: 765 to 732, 755 to 695, 756 to 700; 1: 280 to 196, 378 to 297, 322 to 242; 2: 959 to 809, 292 to 123, 632 to 456;
    3: 591 to 430, 741 to 566, 893 to 657; 4: 838 to 729, 820 to 711, 275 to 111; 5: 84 to 56, 254 to 213, 348 to 305; 6: 264 to 186, 162 to 125, 264 to 169; 7: 550 to 508, 290 to 245, 379 to 345; 8: 179 to 118, 128 to 75, 148 to 114;
    9: 974 to 876, 905 to 794, 949 to 851 (counted with the first form of the code; the test is the same one).
  - **It costs the drawing chain** 0.03 to 0.12 simulated Mc a frame (stages 0, 1, 3, 4, 6, 9; stage 2: 0.04 less), before what the port's recorder and the chip save, which is **not measured**: the counting painter does next to nothing for a part.
    The game's step is the same. **Unknown**: any time on a Vita.
  - **The port has to count what is left out.** Its recorder lifts what is blended by how many layers it has seen in the same place; without the parts left out later ones get another lift, and up to 318 pixels of a picture change
    clearly (stage 6), 325 in stage 9. `Painter::left_out` tells them in their place, and with that counted the pictures are the same. The recorder's half-size mists (`small_mists`) also choose by a budget that goes in the order of the draws: with them on, stages 6
    and 9 still change (318 and 325 pixels in the worst picture). That is the port's to look at.
  - **Verified** (PC, the port's own recorder with a scratch `left_out` and the texture key below mended, `small_mists` off): 435 pictures of 14 stages and a story run, wide, and 4:3 for stages 0, 3, 6 and 9: 433 the same to the byte, two with 2 and 8
    pixels off (one of them by more than 16). Memory and sound of 5,700 frames in stages 0, 9, 12, 14 and 15 are those of `d319fff`, with the helper on a thread and without; no race found in stages 9 and 15; the 34 self-tests pass.
  - **Found on the way: two textures under one key, in the port.** Stage 9's crowd showed a wrong picture for a frame now and then (PC, 5 odd pictures in 45 runs that draw everything, one with the skipping). The port's `Recorder::texture` keys a texture by
    `mix(t.id, the palette's address)`, and `mix` starts with an exclusive or: a small number and an address meet (textures 186 and 1178 with palettes 0x420 apart), and the older texture is drawn. It goes by where the memory lies, so it differs from run to run.
    **Verified**: 7 of 48 runs had such a pair, each of the 4 odd pictures within two frames of one; with `mix(mix(1, t.id), address)` no pair and no odd picture in 48 runs. The file is the Vita agent's: **not changed there**. **Unknown** whether it happened on a console.
  - The core's own keys (`core/gs/material.cpp`: where an image lies, a material's first two words) had small numbers over each other's bits too. Each has bits of its own now. No picture changed (435 the same to the byte), and no clash of them was ever seen.
- **Fewer stage draws and fewer clear pixels: two tries, neither kept** (2026-12-28, no code changed). Counted on a PC with a painter that places every triangle as the console's 640 by 448 picture, stages 0 to 9, files 56 and
  29, frames 800 to 1,400. Counts, not times.
  - *From the intro to the fight* (frames 600 and 1,000): draws 245 to 880 in the airport, 335 to 844 in the Jungle; the fighters are some 50 to 75 of them. Layers that are blended or tested, seen, a pixel: about 2 to 3 in
    most stages, nearly 5 in stage 3, 6 to 8 in 5, 9 to 11 in 6 (the fog), 7 to 8 in 9 (the lights).
  - *Like parts of a model joined for each view* (side by side in the order, one draw where nothing drawn between them meets them on the picture): stage 2 959 to 861 and 632 to 564, the Jungle 741 to 724 and 893 to 855,
    stage 0 755 to 753, stage 9 none. It cost 0.3 M simulated cycles a frame on the drawing side in stages 0 and 3. The parts' real corners in place of boxes: the Jungle 709 at best. Most like parts do meet on the picture.
  - *Wholly clear triangles left out* (`split_solid`): no gain; the clear pixels (0.03 to 1.0 of a screen) lie in triangles that also show something, and it would take 16 to 64 times the triangles to cut most of them off.
  - **Open, Angelo's to decide** (culling was refused before; the Vita's notes say it broke pictures): stage draws that show nothing. By a box round each part, surely outside a wide picture or behind the eye, on average 6 %
    of the stage's draws in stage 0, 19 in 1, 26 in 2, 19 in 3, 19 in 4, 13 in 5, 21 in 6, 8 in 7, 26 in 8, 11 in 9. In 80 pictures none of them had a triangle on the picture. Not built then; Angelo said yes on 2026-12-28 (the entry above).
- **The full suite on `d319fff`** (2026-12-28): 1,592 of 1,594 pass; `record_scan` and `mode4_challenger` fail as before. It covers the two entries below.
- **Materials are made again only when their own tiles change** (2026-12-28, `Images::Under`, `core/gs/material.h`, `core/game/picture.*`). In stages 9 and 15 two small effect pictures take turns in one place in each
  frame. Whatever had a tile in the same 32 was thought changed, so nearly every stage model's materials were worked out again, to the same result (35,803 of 37,420 times in stage 15, 21,930 of 26,811 in stage 9). Now
  each keeps which tiles it uses and what lay in them. The painter's side does not change.
  - **Counted** as below, the helper's work: stage 15 3.92 to 1.94 (frame 1,000), 6.93 to 3.11 (1,300), 6.17 to 2.41 (2,100); stage 9 4.67 to 4.23; stages 0 and 14 as before. The step does not change.
  - **Verified**: a build that works the materials out anyway and compares: 14 stages, none wrong among the stage and fighter models (some 2.7 million) and the flat effects (some 21,000). Memory, sound and picture the same as
    before in 1,300 frames of stages 12, 14 and 15 and 900 of 0 and 9, helper on a thread and late. ThreadSanitizer: nothing in stages 9 and 15. Self-tests pass.
  - **Not covered**: a moving model whose materials are held (`has_moving`) did not come up in these fights. Not timed on the Vita.
- **Tekken Force's enemies and the wall scan** (2026-12-28):
  - *The last poses are kept* (`Kept`, `motion.cpp`). An enemy's pose is unpacked from its motion in every frame, and most have been unpacked shortly before. Up to 1,024 are kept, by motion, frame and mode; the motion's
    bytes are summed again at each use, so a motion written over is unpacked anew. Only for enemies (kind 6), not in a replay, and not in the tests' exact build. About half a megabyte, taken when the first enemy is there.
  - *Their bones on the screen are the helper's* (`fighter_pose.cpp`, `camera_focus_weight.cpp`), as the bystanders' are, in ordinary floats. Their bones in the world stay the game's, exact. Mind: the pushes of the same
    frame move an enemy's root while the helper works, so each job has its own copy (`Person::root`); without it stages 12 to 15 differed from run to run (caught by ThreadSanitizer and the helper modes).
  - *The computer players' wall scan* (`same_side`, `in_wall`, `body.cpp`): ordinary floats answer where it is not close, the console's way the rest. Used in every stage.
  - **Counted** (ARM build under qemu with a simulated cache, millions of cycles a frame, not times; 20 frames), the game's step, before and after:

    | Stage | 1000 | 2100 | 2600 |
    | --- | --- | --- | --- |
    | 12 | 4.77 to 4.21 | 3.65 to 3.55 | 6.35 to 5.01 |
    | 13 | 6.80 to 5.21 | 4.81 to 4.11 | 4.89 to 4.23 |
    | 14 | 6.55 to 5.34 | 9.13 to 6.87 | 5.12 to 4.63 |
    | 15 | 5.61 to 5.15 | about 4.5 to 3.86 | about 4.5 to 3.86 |

    The helper's work grows by 0.05 to 0.25.
  - **Verified**: `t4r_picture_diff`, stages 12 to 15 with the bot, 2,700 frames each: no other memory word, the same sound, at most 194 of 286,720 pixels off by more than 16; stages 0, 4 and 8, 750 frames, the same way.
    A build that does both and compares: some 9.4 million wall questions in 24 fights and 87,839 kept poses, none wrong. The helper on a thread, late or absent: the same in 1,500 frames of stages 12 to 15.
    ThreadSanitizer: nothing in 1,100 frames of each. Against the version before: stages 0, 4 and 8 the same in 1,100 frames; in stages 12 to 15 the sound is the same in 2,200, and memory differs, in six dumps of stages 12
    and 14, only in the enemies' bones on the screen and what is left on the stack. The touched tests and the self-tests pass.
  - **Not done**: a time on the Vita.
- **The full suite on `b257bd1`** (2026-12-27): 1,592 of 1,594 pass; `record_scan` and `mode4_challenger` fail as before. It covers the two entries below.
- **Small savings in the computer players and hurtboxes** (2026-12-27), exact: the 20 to 40 who avoid each other look up the others' places in one table (`Standing`, `cpu_ai.cpp`), one row in place of a matrix product,
  three conversions in place of 42. **Counted** as below: airport 5.55 to 5.49, stage 4 5.57 to 5.54, stage 8 6.16 to 6.14. **Verified**: memory, sound and picture the same as before in 1,100 frames of stages 0, 1, 4, 5, 8, 9 and 14; ten tests.
  Mind: what the others read of a computer player (pose +0x1040) is its own `ai + 0x30`, so each one's tick moves it for those after it. A table filled once a round is wrong (caught by the frames' comparison, in one frame of 1,100).
- **The people behind the fight, beside it** (2026-12-27, `150198c`):
  - `fighter_pose_frame` is in two parts. The motion, the blend, the root, the lights and bone 11's place (the camera's weights read it) are the game's, to the bit. The turns of the
    other bones, the head and the bones on the screen are `person_drawn`: ordinary floats, and done by a helper while the hits are worked out (`people_may`, `people_start`,
    `people_over` in `frame_hits`; `Side::kPeople`). A row that shares its leader's bones (stage 8) is one part, in order. Without a helper it is done at once, in the original's order.
  - **Counted** (ARM build under qemu with a simulated cache, millions of cycles a frame, not times; frames 1,000 to 1,020), the game's step: airport 5.82 to 5.55, stage 4 6.16 to 5.56, stage 8 6.95 to 6.16.
    The helper's work grows by 0.14, 0.29 and 0.46.
  - **Verified**: `t4r_picture_diff` on stages 3, 4, 6, 8 and 14, 700 to 800 frames: no other memory word, the same sound, at most 89 of 286,720 pixels off by more than 16. The helper beside, late or absent: memory, sound and
    picture the same in 900 frames of stages 0, 4, 8 and 14. ThreadSanitizer: nothing in 560 frames of stages 4 and 8. Eleven touched tests and the self-tests pass.
  - **Not done**: a time on the Vita.
- **The full suite on `aacf69b`** (2026-12-27): 1,592 of 1,594 pass; `record_scan` and `mode4_challenger` fail as before. It covers the crowd, the joined fighters and the joined stage models below.
- **Fewer draws for the stages' models** (2026-12-27, `join_parts` in `core/gs/join.cpp`). Parts drawn alike become one where the parts between them may change places with them: each triangle is looked at against the other part's, and it is done only if from no eye the one that is seen through can be before the other, and
  they do not lie on each other. **Counted**, all draws in frame 1,000, files 56 and 29: airport 1,019 to 833 (1,162 before the fighters were joined), stage 4 1,020 to 933; stages 3 and 9 next to nothing: theirs are layers that are seen through. The picture's thread in the core, airport: 1.53 to 1.45 M simulated cycles.
  Up to 150,000 pairs of triangles a model are looked at, on the VS screen (some 1 to 6 ms a stage in all on a PC, by models of that day's test with a greater limit).
  **Verified**: pictures joined and not, 11 stages, 6 to 10 each: the software drawing at most 12 of 286,720 pixels by more than 16, stages 3, 5, 6, 7, 9 and 14 the same; the Vita's recorder at most 80 of 522,240, looked at in stages 0 and 4: edges in the far background moved by two or three pixels. RAM and sound the same, 900 frames
  of two fights, helper on a thread, late, never. `t4r_picture_diff`, four fights: no other memory, sound the same. Thread sanitizer: 0. 60 tests, 35 and 35 fights. **Not verified**: the console.
- **The fighters in a quarter of the draws** (2026-12-27, `core/gs/join.h`, `docs/dev/PAINTER_CONTRACT.md`). The two fighters were some 180 to 360 draws a frame in every stage, most of them solid pieces with the same few textures, batch after batch. `join_skins` makes one part of all that
  are drawn alike, as far as 20 bones a mesh go; `DrawPrepare` has it done on the VS screen. **Counted**, fighters' draws in one frame: files 56 and 29 183 to 50; 9 and 65 193 to 53; 14 and 41 359 to 66. M simulated cycles a frame, airport: helper 3.60 to 3.40, the picture's thread in the core 1.68 to 1.53; what the Vita saves for
  130 to 290 fewer draws is **not measured**. The joining takes 1.2 to 2.7 ms a pass on a PC, on the VS screen; the batches' own meshes stay in memory beside the joined ones. A fighter's triangles are all opaque in the three pairs counted.
  **Verified**: pictures joined and not, the software drawing, every file from 0 to 69 but 27, 42, 43, 46 and 47 (`play` and `view` crash with those, joined or not: not looked into), 4 pictures each: at most 11 of 286,720 pixels a frame by more than 16, where two surfaces are as deep; six pairs with 11 pictures each,
  also by the Vita's recorder: 18, and 42 of 522,240 with the recorder, there nearer to the software drawing than before. (A first version lost the glow in file 14's or 41's eyes, a second solid layer on the same triangles: hence the levels.) RAM and sound the same in 900 frames of two fights, helper on a thread, late, never.
  `t4r_picture_diff`, four fights, 1,000 to 1,300 frames: no other memory, sound the same. Thread sanitizer 640 frames, two stages: 0. 60 tests, 35 and 35 fights. **Not run**: the full suite. **Not verified**: the console.
- **The crowd costs less** (2026-12-27). **Their bones on the screen in ordinary floats** (`bones_on_screen` in `fighter_pose.cpp`, `docs/dev/PICTURE_FLOATS.md`): what the fight reads of them stays exact. **Their motions' first poses during the entrances** (`first_poses_some`): `fight_frame` samples up to 8 a frame, those read
  for the first time included, until the round is on; in stages 0, 4 and 5 and a story's fight none is left then, in stage 8 some 70 of 5,001.
  **Counted**, M simulated cycles a frame, frames 1,000 to 1,020, `Game::step`: stage 8 7.87 to 6.96, stage 4 6.72 to 6.17, the airport 6.01 to 5.82. The entrances pay for it, up to 0.9 M a frame, where stage 5 needed nearly none of its poses before.
  **Verified**: a check build works out every person's bones both ways, 41,000 in eleven stages: "in the picture" and bone 11 never differ, 72 were done the exact way, places on the screen off by 0.04 pixels at most. `t4r_picture_diff`, stages 0, 1, 2, 4, 5, 7, 8, 9, 14 and a story's fight, 1,000 to 1,600 frames each:
  the sound is the same; other memory differs only in what the motions' decoder and the stack are left with, and poses not read yet; pixels off by more than 16: at most 2.9 a frame. Helper on a thread, late and never, stages 0, 4, 8, 14: 1,100 frames each, 0 differ. Thread sanitizer, stages 4 and 8, 620 frames: 0 warnings.
  60 tests, 35 and 35 fights; `camera_focus_weight`, `first_poses`, `fight_frame_spine`. **Not run**: the full suite. **Not verified**: the console.
- **2026-12-26, the sound for well under half** (`core/audio/spu2.cpp`). On the Vita the sound's thread goes before the GS's on the same processor: 2.6 ms of that one's 17.7 to 18.4 ms a frame were the sound's (`run-84570c57`, stages 0 and 3).
  Both cores' reverbs were worked out for every sample, though core 0's hears nothing in any fight looked at (stages 0, 3, 5, 6, 9, 11), and stages 0, 3, 5 and 9 have none at all (every gain 0). One whose work area and filters hold zeros only, and that hears nothing, now only moves its cursor on (`Spu2::rests`); whoever writes sound RAM says where (`Spu2::ram(at, size)`). On ARM a voice goes by four samples, and a block's nibbles are taken apart at once.
  `SoundDriver::render`, simulated: 1.165 to 0.438 Mc a frame in stage 0, 1.089 to 0.391 in stage 3 (893 and 831 thousand instructions to 305 and 267).
  **Verified**: the old chip and the new one side by side with random voices, presets, uploads and watches, ARM and PC (address and undefined-behaviour checks on), 21.7 million samples: output, positions, voices and all of the RAM the same. 8,400 ARM frames of eight fights with a real helper and with none against `f2b664b`: RAM, sound and picture the same. The 32 sound tests of the harness. **Not verified**: the console. In stages 6 and 11 core 1's reverb is heard and still costs what it did.
- **2026-12-26, no standing still while other drawing is left** (`Side::other` in `core/platform/side.h`): while a helper is in the middle of a drawing part the game's thread needs, it takes parts of the picture's other work (sprites, fighters, stage, flocks; not the cloth, for which a helper has time later). The two fighters' models are a part each, with a sink each. On the console the wait for them was 0.15 to 0.5 ms a field (`run-84570c57`).
  **Verified** as the entry below, the same 8,400 frames and the same threads against `a58a424`: no difference; ThreadSanitizer on stages 0, 3 and 5: no warning; 60 quick tests, 35 and 35 fights. All the drawing's waits on a PC, us a frame, `a58a424`, `65518b6` and now: airport 32.5, 24.9, 23.8; Jungle 23.3, 22.6, 22.1; stage 11 3.9, 3.1, 3.2. The whole suite on `f2b664b`: 1,592 of 1,594, the two known ones fail (`record_scan`, `mode4_challenger`). **Not verified**: the console, where these waits are longer.
- **2026-12-26, the stage's objects prepared in pieces, by the helper and the game's thread together** (`Beside` in `core/fight/draw_nodes.cpp`, `ModelSink::kPieces`). The console's log of the airport (stage 0, `run-84570c57` of the Vita port): the game's thread is what limits it, 19.8 ms of a 20 ms frame, and 3.7 of them it stood waiting for the helper, whose stage was one part of 3.8 ms; in the Jungle about 1 ms.
  Now up to twelve pieces, each with its own list, taken by whoever is free; the chain of the seen objects is put together at the end as it was. The model store's lock is no longer held while a model's words are read, and is tried 200 times before the thread sleeps.
  **Verified**: 8,400 ARM frames of eight fights (stages 0, 3, 5, 6, 9, 11, Tekken Force and a story fight), helper on a real thread and never coming, against `a58a424`: RAM, sound and picture the same; 1,100 frames each of stages 0 and 3 with half of them undrawn, the same; ThreadSanitizer, 420 frames each of stages 0 and 3 with a real thread: no warning; 60 quick tests, 35 and 35 fights.
  On a PC the wait in the airport goes from 42 to 28 us, the game's thread taking 3 of the pieces. The work itself is 0.05 to 0.09 M simulated cycles more, of 1.5 and 1.8. **Not verified**: the console.
- **2026-12-26, tried and left out** (Jungle, by the recorder's draws on a PC):
  - Clear corners of leaves and lights trimmed off by eight sides: 8.71 to 8.47 screens for 2,900 triangles more, and a fault of some 770 pixels in stage 0.
  - Layers whose depth is written already, in one pass: provable for 29 to 50 in 100 of one small kind only (some 0.15 screens).
  - Shared textures: nearly none repeats, but the console keeps them as indices with a palette, and neighbours' colours don't fit into one.
- **2026-12-26, the solid triangles of the blended models drawn once and plain** (`core/gs/solid.*`; the rule for painters is in `docs/dev/PAINTER_CONTRACT.md`). Only for a painter that says so (`Painter::solids()`): **the Vita's has to switch it on**.
  The demo fight, by the console's recorder on a PC, frames 840 and 1500: 1,393 and 1,581 triangles, 0.82 and 1.00 screens (without what hides them), were blended and tested in two passes and are now plain and drawn once; 1,160 and 1,207 draws, 14 and 16 more. The step's count is the same (4.37 M simulated cycles).
  **Verified**: the exact picture, old against new, stages 0, 3, 6, 9, 11 (21 frames each of a computer fight) and 14 (Tekken Force, 6): the same, but for 10 pixels in 3 frames of stage 6, by at most 5 of 255. The console's drawing on a PC, with the mark: stages 6, 9 and 14 the same or nearly, 0, 3 and 11 at most 436 of 522,240 pixels, nearly all by 1 or 2. RAM, sound and picture of 9,300 ARM frames the same; 60 quick tests, 35 and 35 fights. The test of a triangle, by rows of a mask of a bit a texel, against one texel by texel: 123,246 triangles, none judged otherwise.
  The whole suite on `a58a424`, FIGHT ACCURACY in it: 1,592 of 1,594; `record_scan` and `mode4_challenger` fail as they did in the last full run.
  **Not verified**: the console, its time above all; what the splitting adds to the VS screen there (9 to 15 ms in all for a fight on the PC, 3 at most for one model). Not done: 28 to 35 pieces that only brighten what is under them are still two passes each.
- **2026-12-26, FIGHT ACCURACY: PS2 or FAST MATH** (Angelo; D26), in GAME OPTIONS, PS2 by default: `docs/dev/GAME_FLOATS.md`. A port has to keep it: `Platform::fast_math()` and `set_fast_math()`, as `endless_select`; the Linux port does, **the Vita's does not yet**, and until it does the row there changes nothing.
  `Game::step` of the console's demo fight: 4.37 M simulated cycles, 3.28 with it on (25% less). **Verified**: off, 9,200 frames of 7 runs against `017296d`, RAM, sound and picture the same; 60 quick tests, self-tests, 35 and 35 fights. On: 12 fights without a wild number, the same with the helper late, never coming and after a random wait (4 fights); the replay's mark by setting it in memory; the page looked at. **Not verified**: the console; a replay saved with it and played from the card.
- **2026-12-26, what the demo fight's draws are** (the console's own recorder on a PC, frames 840 and 1500; 1,146 and 1,191 draws). The step is no longer what limits the picture: one picture is 43 ms of the console's, 13.5 of them to hand over some 1,200 draws (the Vita agent's figures).
  - **None can be joined as they are**: no two neighbours are alike. Some 370 differ from the one before in the texture alone, so shared textures would leave about 780 and 805.
  - **Most of what is blended twice is solid**: 43 and 48 pieces are drawn in two passes, with blending and an alpha test, for their soft edges; 74 and 72 in 100 of their triangles touch solid texels alone. Those cover about 0.8 and 1.0 screens in each pass (counted without what hides them). As one plain draw they would need neither blending nor test nor the second pass. Built since: the entry above.
- **2026-12-26, the matrix products where they lie** (`vec::mat_mul_to`). A product copied both matrices to the stack and the result back, some 230 instructions beside the sums, 240 times a frame. Where no row is written before it is read, `ee::v4::rows` now works in the game's memory itself; an overlap goes the old way. The skeleton, the head's aim and the chains use it too. Nothing depends on the helper.
  **Counted** (`Game::step` of the console's demo fight, simulated mega-cycles, drawn and undrawn): helper busy 4.50 and 4.34 before, 4.35 and 4.19 after; never coming 4.58 and 4.43, then 4.44 and 4.28; 2,072 to 1,993 thousand instructions. Counts, not times.
  **Verified**: ARM build (qemu), 9 million products beside the same through copies, half of them overlapping, odd addresses and edge values among them, and 3 million on the PC: 0 differ; against `5ff68ad`, 29,600 frames of 13 runs, the helper late, never coming and after a random wait: RAM, sound and picture the same in all; the touched tests, 60 quick tests, the self-tests, 35 and 35 fights pass. **Not verified**: the console; the whole suite has not been run on it.
  Looked at and left: the exact divider. 43 in 100 random quotients and 35 in 100 roots need the console's 25 digits one by one; no exact way round was found.
  Tried and taken out: a short list of the ground's cells and objects near a fighter, made once for each collision step. `Game::step` 4.35 before, 4.41 with it, the same instructions: the cost is in the pieces that do lie under the points.
- **2026-12-26, `5ff68ad` on the console** (the Vita agent's report; demo fight, no fps lock): a step 8.36 ms, 9.17 with `db73ee2` (8.8% less). The helper was free for the second fighter's motion in all 1,777 calls and is idle for the first 0.88 ms of a step, 5.88 before; the game waits about 0.07 ms a field for it, 2.0 at most.
- **The test player's memory dumps**: qemu left 30 (1.4 GB) in honmaru-vita's folder, from fights with costumes that are not there (see below); deleted. A script that runs qemu there needs `ulimit -c 0`: a dump holds game data.
- **2026-12-26, a correction: which fight "the demo fight" was.** The two entries below took `play --mode 1 --stage 3 --files 56,29` for the console's timing fight. Without `--kind 1` the test player leaves stage and fighters as they are: it was the game's own demo, characters 0 and 7 on stage 2, with five onlookers and debris. The console's fight (`fight.txt` = `1 3 56 29`) is `--mode 1 --kind 1 --stage 3 --files 56,29`.
  **Counted again** (`Game::step`, simulated mega-cycles, frames 1500 to 1520, a drawn frame and an undrawn one): `db73ee2` 4.49 and 4.33; `a73bc74` 4.46 and 4.30; `5ff68ad` with the helper in time about 4.14 and 4.00, busy 4.50 and 4.34, looking free but never coming 4.58 and 4.43. So `a73bc74` gave this fight next to nothing; its 8.52 to 7.85 is the other fight's.
  **Verified again** with fights that are different ones: `5ff68ad` against `a73bc74`, six computer fights of 1,700 frames, the helper never coming and after a random wait, 20,400 frames, 0 differ; the trace in 22 different fights, the same one word shared.
  The port's log of `44f05b4a` (core `db73ee2`): the helper idle for the first 5.3 to 6.2 ms of a step of 9 to 10.5, next to nothing left over from before. So it is free when the second fighter's motion begins (inferred: `5ff68ad` has not been on the console).
  Files such as 6, 18 and 26 are costumes the game marks as not there (0x30E100, +0x14 = -1); forced on it with `--files` they crash it, in older versions too. A fault of the test's, not of the game.
- **2026-12-26, the second fighter's motion beside the first's** (`fight/second_motion.*`, `Side::kMotion`). `root_motion_step` (`0x1833D0`) of the second fighter, up to its head's aim (`0x18B5E8`, which looks at the first one's head), is worked out by the helper while the game does the first fighter's.
  What both write there: the work areas (now a parameter, `fight/motion_work.h`), the stack, and the pose tables an animation is begun with (`0x1D40EA0`, `0x1D41B00`, `0x2D9020`). The helper has copies of the first two, put where the original leaves them at the end; when the state pump (`0x253440`) needs the tables, or is in its reset countdown, the helper stops there and the game does the rest. Not begun when no helper is free (`Side::idle`), in Tekken Force, or when a bank has more channels than the copies hold.
  Simulated mega-cycles of `Game::step` on the game's thread, before, and after with the helper in time (the whole less the helper's part, worked out from the profile): the game's own demo 7.85, about 7.5; beach 5.94, about 5.6; 56/28 6.32, about 6.0. With the helper busy: 7.94, 5.95, 6.38 (the same instructions; the difference is where the code lies). A helper that looks free and never comes costs 0.08 to 0.16 more than before. Counts, not times.
  **Verified**: the reads and writes of both parts traced in 7 fights (ARM build; 22 runs, but 16 of them were one fight; see above): one word shared, the reset countdown `0x356088`, which gives the same result whoever comes first; RAM, sound and picture against `a73bc74` in 15,200 frames with the helper late, 11,300 with it at once, 11,300 with a thread of its own that begins after a random wait: 0 differ; 30 touched tests, 60 quick tests, the self-tests, 35 and 35 fights; the whole suite on `5ff68ad`, 1,592 of 1,594 pass, `record_scan` and `mode4_challenger` fail as before. **Not verified**: the console, and how often the helper is free there at that point.
- **2026-12-25, the demo fight's own costs.** (**The fight here is the game's own demo, not the console's: see the correction above.**) The console's timing now comes from one fight, the computer against itself, files 56 and 29 on stage 3 (`--mode 1 --stage 3`). Its step was a third dearer than the one of 56 and 28 I had tuned by. Three things, same operations in the same order:
  falling pieces (`node_show_solid`) worked out two whole matrix products for one number, the depth: now only its column; the computer player's look at the walls (`ai_wall_scan`) worked out each wall's normal, frame and corners again for each of 16 centres: now once a scan;
  the divider's slow way (43% of the quotients and 35% of the roots of random numbers fall into it) carries only the remainder on, not the digits, and begins at its second digit. `effect_nodes.cpp` has its sums inline; `body.cpp` was tried and is better out of line.
  **Counted** (ARM build under qemu, simulated cycles, not times), against `db73ee2`: `Game::step` of the demo fight 8.52 to 7.85 M, the beach 6.07 to 5.94, 56 and 28 6.36 to 6.32; a cloth 3.72 to 3.67.
  **Verified** against `db73ee2`: 305 M quotients and roots, every mantissa of a root among them (PC), 0 differ; ten runs on the ARM build, 15,200 frames, RAM, sound and picture the same; 42 tests of the touched routines, the 60 quick ones, 35 + 35 fights. **Not verified**: the whole suite, the console.
- **2026-12-25, a steady 30 is what Angelo wants of the lock** (an option, off by default): two steps for each picture, always, at the game's normal speed; no more pictures left out when it is late. The pace is the port's (honmaru-vita, `vita/source/pace.h`).
  **Item 8's answer from the port** (its log of `3a58837`, 56 and 28 at 40 fps): the memory is there; the only place for a drawing thread is core 1, beside 14.7 ms of picture work a frame. So a drawing of 11 ms fits beside it at 30 pictures a second, not at 60. **Not built.**
- **2026-12-25, the game's memory without a look at its end, on the console only.** Every read and write of the ports compared its address with the end of the 32 MB: a seventh of the step, mostly for the code to fetch. The fight's and the SDK's code on a
  32-bit ARM goes without now (`T4R_TRUST_ADDRESSES`, `core/base/bytes.h`; `-DT4R_CHECK_ADDRESSES=ON` brings it back). The PC's builds, the exact ones, and whatever reads files keep it. **So a wrong address that threw "read past end of buffer" on the
  console before is now a crash there, or goes unseen; a PC still tells.** Also: the search for the nearest of forty others (`solver2_255318`) and the circle test before a floor's polygons (`in_circle`) keep what stays the same ready.
  - **Counted** as in the next entry: `Game::step` without the cloth 7.40 to **6.36 Mc** (7.91 in `7565853`: a fifth less), on the beach 7.06 to **6.07** (7.58); the cloth 4.06 to 3.74.
  - **Verified** against `7565853`: the ARM builds, 9,200 frames of seven runs, RAM, sound and picture the same in all; 60 quick tests; the 35 fights the same to the end. The whole suite on `db73ee2`: 1,592 of 1,594, the two known ones. **Not verified**: the console.
- **2026-12-25, can a fight be drawn beside the next step?** (item 8 of honmaru-vita's `CORE-REQUESTS.md`.) Counted from the ARM build's own reads and writes, 60 frames each, lines of 32 bytes, KB a frame:

  | | 56/28 story | 57/64 beach | 9/65 stage 0 | demo |
  | --- | --- | --- | --- | --- |
  | the step writes | 150 | 123 | 150 | 68 |
  | `Game::draw` reads | 245 | 393 | 317 | 197 |
  | **of that, written by the step just before** | **26** | **47** | **34** | **19** |
  | `Game::draw` writes | 46 | 119 | 70 | 43 |

  So what would have to be copied is small: the two rigs' bones, the cloths, the splashes, and single words of some 60 other places. The drawing also leaves 2 to 9 KB that the next step reads: `Game::pass` (1.58 Mc) does that part already for an undrawn frame.
  **Inferred**: a drawing on a RAM of its own (32 MB more), given those places after each step, on one more thread; the game's thread then has the step, the copy and `pass`. **Unknown**: whether the console has the memory and a core for it; the picture would come one frame later.
- **2026-12-25, the step's own work: less code to fetch, `euler_matrix`, the dispatcher.** On `speed/core`, after `7565853` (the version to merge, whose suite has passed). **The whole suite has not been run on this one.**
  - **Counted** (the ARM build under qemu with the modelled Cortex-A9 caches; Mc, not times; frames 1500 to 1520 of 56/28 in story, 1100 to 1120 of 57/64 on the beach): `Game::step` without the cloth **7.91 to 7.40 Mc**, on the beach **7.58 to 7.06**. The counts are now
  made without the stack checks and the position-independent code Ubuntu's compiler adds and the Vita's doesn't, so they are some 4 % lower than in the entries below.
  - A quarter of the step was code being fetched: a sum written out is some 60 bytes, and `head_aim` had 22 KB of them for two runs a frame. On a 32-bit ARM the fight's files now call one copy of the sum and the product (`T4R_EE_FAR`, `core/CMakeLists.txt`), but for the busy ones listed there. A routine that is
  busy in such a file uses `ee::fast::near_add` / `near_mul`. `-Os` and `-O2` for those files were tried: worse, and no better.
  - `euler_matrix`: most of its products were by nothing; 14 are left of 60. **Verified**: the same bits as the old one for 6 million random and edge angles and rows each on ARM, on a PC and in the exact build; `fight_euler_matrix` 20,000 samples.
  - The dispatcher's usual call reads one place in memory instead of two.
  - **Verified**: the ARM builds before and after, 9,200 frames of seven runs: RAM, sound and picture the same in all; 60 quick tests; 35 and 35 fights the same to the end.
  - The compiler given the branch counts of four other fights (the Vita side's profile-guided build, tried on the ARM build here): 5.5 % of the step less on these counts, on top of `7565853`.
- **The undrawn frame is an option** (Angelo, 2026-12-24): off by default, in the port's display menu; the goal stays 60 fps with every frame drawn.
- **A frame that is not drawn** (item 6 of honmaru-vita's `CORE-REQUESTS.md`): `Game::frame(pad, second, false)`. In a fight and its entrances it steps the game, runs the drawing's routines for what they leave in the RAM (the stage's objects and flocks, the environment, the sprites' lives and links, the trails, the 2D's counters) and gives nothing to the painter;
  `Shown::unseen` says so, and the picture before it stays. Everywhere else it draws as always: films, menus, the VS screen, story scenes, a change of mode, the frame in which the stage's textures come. The cloth may stay with the helper until the next step or `Game::ram()`.
  What the drawing writes was measured routine by routine (three fights, a frame of 23): the fighters', the cloth's, the grid's, the glow's and the 2D's drawing write nothing but the display list.
  **Verified**: beach, demo, a story fight, stage 4 (6,700 frames), with one frame of two drawn and one of three, against all drawn: the RAM (all but the display list, `0x100000` to `0x17FFFF`) and the sound the same after every frame, and the pictures that are drawn too. One of them has another value in a blend field of a draw that does not blend. Thread sanitizer, 3 runs: 0 races.
  **Counted** (ARM build under qemu, all of it on the game's thread): 4.60 M simulated cycles on the beach in a splash, 3.6 of which can go to the helper; 1.87 for files 56 and 28 in the fight, 0.5 of which can. A step is 8.1 and 8.4. **Not verified**: the console.
- **What drifts on a stage, on the helper** (`Ring`, `Field`, `FlocksBeside`, `fight/draw_nodes.cpp`; `Side::kFlocks`): `flock_ring`/`flock_field` begin in their turn on the game's thread, because they ask for random numbers; their loop and the drawing of their nodes go to a helper, as a fourth group of the frame's models (`ModelSink::kFlocks`), like the stage's own objects.
  **Counted** (as below): `draw_main` 2.71 to 1.11 M simulated cycles on the game's thread; without a helper `Game::draw` 10.51 to 10.34. Of `Game::draw`'s 10.0 on the beach, 1.9 (sprites) and 2.5 (stage, flocks) can go to the helper, and 2.1 (`Vif1::chain`) goes to the painter's thread where there is one: some 3.5 stay, 7.8 at `8a71fcf`.
  Files 56 and 28 on stage 0 gain nothing by this: no flocks, few sprites, and the helper is at the cloth.
  **Verified** against `469b989`: five runs (beach, demo, story, stages 9 and 11), 8,800 frames, four ways of helping: picture and sound the same; memory the same, but for the draw list with a helper (one mark in place of many; looked at in eight dumps). Thread sanitizer, 3 runs: 0 races. 31 drawing tests, the quick tests, 35 + 35 fights pass.
  **Not verified**: the console; the flocks have no differential test of their own.
- **The sprites worked out on the helper** (`Sprites`, `Shapes`, `fight/draw_scene.cpp`; `Side::kSprites`): from the frame's start a helper works out where they are and which corners they have; `draw_sprites` (`0x23A778`) then only draws the lists in their turn, so the order, the textures and the way by packets stay as they were. Those of one look go to the sink at once (`pen_more`).
  It holds because nothing they are made of changes in between: **verified** on all 15 stages, the demo and a story fight (1,200 to 2,800 frames each; the only word that changes is `+4`, a link nobody reads there).
  **Counted** (ARM build under qemu, files 57 and 64, stage 5, ten splash frames from 1100): `draw_sprites` 2.40 M simulated cycles, 1.90 of which can go to the helper (3.07 for all of it at `8a71fcf`). Without a helper `Game::draw` 10.65 to 10.49; files 56 and 28 the same as before.
  **Verified** against `0a49624`: five runs (beach, demo, story, stages 0 and 4), 8,800 frames, four ways of helping: picture, sound and memory the same. Thread sanitizer, 3 runs: 0 races. 30 drawing tests, the quick tests, 35 + 35 fights pass. **Not verified**: the whole suite, the console.
- **`8a71fcf` on the console** (the Vita agent's measures, its HANDOFF): files 56 and 28 39.5 fps, routines 14.1 ms and drawing 10.9; the beach 40.1 fps, 13.3 and 11.4, in splash seconds 13 to 15.7 of drawing. The game's thread is the limit. A second helper is not worth it there.
- **A sprite's matrix only where it is new** (`SpritePlace`, `fight/draw_scene.cpp`): sprites of one splash follow each other with the same turn (about 65% on the beach, 96% in the demo) and mostly the same place; the rows of the product are each their own, so only the new ones are worked out. The same bits by construction.
  **Counted** (ARM build under qemu, files 57 and 64, stage 5, ten splash frames from 1100): `draw_sprites` 3.07 to 2.73 M simulated cycles, `Game::draw` 10.87 to 10.56.
  **Verified** against `8a71fcf` with a helper: six runs (beach, demo, a story fight, stages 3, 11, 14), 12,800 frames: picture, sound and memory the same. The quick tests and 35 + 35 fights pass. **Not verified**: the whole suite, the console.
- **The second fighter's matrices beside the first's** (`fight/second_pose.*`): `world_matrices` of one fighter needs nothing of the other's, so the helper works out the second's while the game does the first's and its floor frame. The helper stays out of the dispatcher (a table of its own of what the routine calls), with a stack
  16 KB below and a `vf9` of its own (`Vf9Lane`); both are put back where the original leaves them. **Counted** (ARM build under qemu, files 56 and 28 in the fight): 0.53 M simulated cycles of `Game::step`'s 8.4 can go to the helper.
  **Verified** against `1dcc047`: five runs (two story fights through a replay, the demo, kinds 7 and 9), 12,800 frames, five ways of helping: picture, sound and memory the same. Thread sanitizer, 3 runs: 0 races.
- **`root_motion_step` (3.3 M for both) stays on the game's thread.** It is not split: the second fighter needs the first's head as this frame has it, both use the same work areas (`0x2DBA30`, `0x2D96A0`, `0x2C5600`, `0x2C5DF8`), and it calls widely through the dispatcher, whose state is one for the program in a `T4R_ONE_GAME` build.
  To split it, those routines would need their work areas handed to them. At most some 1.6 M would be won.
- **Suite on `437f7a2` and on `8a71fcf`** (the sprites and the second fighter's matrices with it): 1,592 of 1,594 each, the two known ones.
- **Flat things of one look, one after the other, are one** (honmaru-vita's request 5, the beach's splashes). As long as the draw list ends with the last ones' mark, `pen_draw_as` adds the corners to them (`ModelSink::more_flat`); the last look's material is kept while no image comes to its places; a sprite's packet is made only when it is
  sent. **Counted** (stage 5, files 57 and 64, frames 1,100 to 1,110, all of a frame, both threads' work, ARM build under qemu): 23.6 to 20.3 M simulated cycles, 11.5 to 9.4 M instructions. The painter's calls in frame 1,100: 1,073 to 570, for the same 13,524 shapes.
  **Verified** against `437f7a2`: 12 runs (stages 0, 5, 9, 11, the demo, six kinds of game), 24,800 frames, every picture and sound the same; the memory at the end differs in the draw list alone, which is shorter. Thread sanitizer, 3 runs: 0 races. The whole suite (on `8a71fcf`). **Not verified**: the console.
- **In a story or arcade fight the helper had never been given the cloth.** There the game records each frame for the replay after a knockout, and `fighters_motion_tick` then worked the cloth out at once, on the game's thread (since `cbea67c`; only entrances, practice and the attract fight were helped). That is why the console's routines
  went from 16 ms in the second entrance to 19 to 24 in the fight, wherever the helper was. The recorder's sample of the cloth (`0x26AA50`) is now copied by the helper after the cloth (`cloth_record`); the ring's counter stays with the game's thread. The helper also reads the cloth's model (`gs::MovingModel`), its second side takes the
  first one's corners, and its materials are looked up again only when its headers or images changed. **Counted** (ARM build under qemu, files 56 and 28 on stage 0 in the fight, simulated cycles a frame): `Game::step` on the game's thread 11.8 to 8.4 M; the cloth's drawing 1.03 to some 0.2; the helper's work 4.1. Without a helper the drawing 1.03 to 0.56.
  **Verified** against `65e1aaa`, five ways of helping as below: nine runs, 25,900 frames, three of them through a knockout and its replay with cloth (looked for with a probe: the other runs end before one): picture, sound and memory the same. Thread sanitizer, 6 runs, two through a replay: 0 races. Quick tests clean. **Not verified**: the console.
- **Suite on `65e1aaa`**: 1,592 of 1,594, the two known ones.
- **The game waits for the cloth at the end of the drawing, and there may be two helpers** (honmaru-vita's request 4). Before, `fight_frame` waited at its end. Now `draw_cloth` keeps the cloth's place in the draw list (`ModelSink::add_later`, `came`) and `draw_cloth_over` fills it as the last thing of `draw_frame`; a round's end, `rig_frame_step`,
  `Game::ram()` and the next step wait too (`Game::settle`). `Platform::second_helper()` is new, null where there is none. All side work is on one board (`platform/side.h`): a helper takes the oldest first, and one that is done with the cloth goes on to the stage; what nobody has begun the game does itself. The port's code need not change.
  **Counted** (ARM build under qemu, files 56 and 28 on stage 0 in the fight, simulated cycles a frame): the cloth 3.8 M of `Game::step`'s 11.8; the game's own work between the cloth's start and the wait some 2.4 M before, some 6.8 now (**inferred** from the parts). So nothing should be left to wait for, with a helper that has its core to itself.
  **Verified** against `65e1aaa` without a helper and with one: files 56 and 28, 57 and 30 (story), 28 and 30 (stage 5), the demo, 5,800 frames, five ways (no helper, one that comes last, one and two that are held up, two threads): picture and sound the same in all, the memory the same as with that core's helper. Thread sanitizer, 4 runs with one and two: 0 races.
  **Not verified**: the console. A cloth whose model needs packets (none seen) is drawn out of its order in one frame, and from then on the drawing waits as before.
- **`65e1aaa` on the console** (the Vita agent): the first frame's game thread 171 to 75 ms; the VS screen's preparation 7 ms on average in the 53 frames that do any, 30 at worst.
- **More of a fight is made in the VS screen, and faster.** On the console 112 of some 250 textures were told before it ended (the Vita agent, core `c4d2e9f`). `kPreparedAFrame` is 8 now, and more while 3 ms are not over. New among what is made: the objects seen through (list `0x1B34900`), the flocks'
  (`0x357990`), the people around the fight (meshes: the first words of the rows at `0x1D42AF0`; images: the chains from `0x1D42C70`). The fighters' texture places are put back in the VS screen, not in the first picture.
  **Verified**: model textures told before the first picture, ladder 136 of 137, practice 97 of 98, demo 65 of 65, stage 14 115 of 116, stage 11 53 of 59; the same with reads late by 5 and 10; eight a frame without the 3 ms: the same with 5, and 68 of 137 with 10. The first frame, ARM build under qemu with
  the Vita's `waves.bin`: 64.2 to 53.9 M simulated cycles, `draw_frame` 23.3 to 13.5. The VS screen's frames: 0.6 to 2 M of 7 to 8, the dearest 3.7 of 11.4. 32,800 pictures of 15 runs against `17c0930`: one differs, the known one; helper orders, sanitizer, quick tests clean. **Not verified**: the console.
- **A fault of `1a02475` mended**: the models were made there without the PS2's rounding (`ee::Chopping`), which could turn a lit corner's colour by one step of 255. Seen once see-through things were made so too: five pictures of 1,400.
- **What is left of the first frame** (simulated): `Game::step` 25.7 M, the round's own beginning (skeletons 3.9, the extra fighters' reset 3.6, motion 3.5, the water's last ring 3.1, the frame itself 6.3), which has to happen there; drawing 27.0, of it 8.7 on the picture's thread, 5.3 the fighters' looks looked up
  once more, 4.0 the panels' pictures. **For the simulation**: without `--waves` this frame has 180 M more, for the sea (`flow_place`), which the console has from its file.
- **Suite on `1a02475`**: 1,592 of 1,594, the two known ones.
- **The helper on the console** (the Vita agent, core `17c0930`, one run a fight, honmaru-vita's `docs/HANDOFF.md`): on core 1 above the picture thread a heavy fight's field goes from 30.36 to 26.60 ms, `Game::step` 19.89 to 17.35, `draw_frame` 8.10 to 6.36; it begins after 0.04 ms, the game waits 0.36 ms a
  field. Below the picture thread there is no gain. The fourth core works with a plugin, for a second helper. **So a helper does start at once, and the next job is `world_matrices` and `root_motion_step` for both fighters at once** (0.5 and 0.7 to 1.0 M cycles, inferred; the cloth's 1.05 M gave 2.5 ms).
- **Why the second entrance costs more** (item 3 of honmaru-vita's `CORE-REQUESTS.md`): only one fighter is moved in an entrance, and its cloth is worked out if it has any. ARM build under qemu, simulated cycles a frame, the player's file 9 and six opponents, frames 1040 to 1060 and 1240 to 1260: `64530df` 15.3 M in the first
  entrance and 15.6 to 19.9 in the second, by the opponent; `1a02475` 11.1 and 11.6 to 14.3. The most is file 22: +3.3 M, 1.43 of it cloth (`rig_frame_step`), which a helper takes now, 0.33 motion and 0.97 drawing. **Verified** as counts. **It explains a third more, not the doubling** of 13 to 28 ms seen
  on the console; the rest is **unknown**, and that log does not say who fought.
- **A fight's models and textures are made during the VS screen** (`core/fight/draw_prepare.*`, `GamePicture::prepare`; item 2 of honmaru-vita's `CORE-REQUESTS.md`), and told to the renderer by `Painter::prepare` (`docs/dev/PAINTER_CONTRACT.md`). It reads the RAM and never writes it.
  **Verified**: models made in the first picture, before and after: ladder 158 and 3, stage 11 159 and 3, stage 14 98 and 5, practice 123 and 9, demo 133 and 12; its model textures that were told before: 83 of 84, 53 of 59, 115 of 116, 72 of 98, 55 of 65. On the PC that picture took 8 to 25 ms before
  and 2 to 4 after (single runs, noisy). ARM build under qemu: 0.35 M of a VS frame's 6.6 M simulated cycles. 9,400 pictures of six runs: one differs, the first of a fight, where one object's texture was still empty before and is there now. RAM and sound the same; four orders of the helper
  the same; thread sanitizer 0 races. The kinds of game 0 and 2 to 9 (Tekken Force is 9), 2,600 pictures each: none differs. **Not verified**: the console, and how the old first picture looked on a PS2. **Left**: the flat things' textures and the cloth's are still met as they are drawn.
- **Suite on `17c0930`**: 1,592 of 1,594, the two known ones (`record_scan`, `mode4_challenger`).
- **Not a fault of the game (inferred)**: the ladder with stage 12, 13, 14 or 15 forced by the test player's `--stage` ends with a read past the RAM in `moveset_setup`, also before this change. Those are Tekken Force's stages, and neither the arcade's nor the story's ladder has them (`docs/specs/modes.md` §5.2, §5.3).
- **The game takes back what the helper has not begun** (`core/platform/side.h`, for the cloth and the stage's objects). On the Vita the helper is to sit on core 1 below the picture thread (the Vita agent, 2026-12-24: that thread now needs about 16 ms a frame, the game's 33 to 36 on core
  `64530df`), so it can be held up for as long as that one works. **Verified**: the queue alone, 400,000 rounds, a million parts, 0 wrong, also under the thread sanitizer; eight runs of 1,000 frames in four orders (no helper, one that never begins, one that wakes up to 1.5 ms late,
  one on time): picture and sound the same in all 32; sanitizer, on time and late, stages 0 and 14, the demos and the ladder: 0 races. **Suite with the corrected MAC flags** (`b7c595f`, before the helper's cloth): 1,592 of 1,594, the two known ones fail. **Not verified**: the console.
  Simulated, heavy fight: the helper's two jobs are 1.08 and 1.84 M cycles a frame. **Still open**: `world_matrices` and `root_motion_step` for both fighters at once (0.5 and 0.7 to 1.0 M cycles, inferred); they need a helper that starts at once, so measure on the console first.
- **The cloth is worked out beside the hits** (`cloth_*` in `fight/rig_frame.h`): with a helper (`Platform::helper`), both fighters' `rig_builder` and copy table (0x193800's second half) run on it from the motion step to the end of `fight_frame`, which waits.
  The frame it stands on is copied, as the original's lies on the stack. Not at the entrances (the round actions call the motion step too, and nobody waits there: the first version did that, and the thread sanitizer showed it). Heavy fight, simulated: about 1.05 M cycles a frame
  leave the game's thread, `Game::step` 9.6 M to about 8.6 there. **Verified**: six runs of 1,300 to 2,400 frames, the job done as late as it can be: no word of the RAM differs outside the display list; eight runs of 1,000 frames in four orders (none, now, late, a thread): picture and
  sound the same in all 32; thread sanitizer: 0 races on stages 0 and 14 and the demos. **Not verified**: the console, and what waiting costs there.
- **The cloth's own loops in plain code** (`stage4` in `rig_builder.cpp`; the shapes' handlers and the tail are as they were). Heavy fight, simulated: `rig_builder` 1.25 M cycles a frame to 1.04, `Game::step` 9.68 M cycles and 4.44 M instructions, the frame 18.91 and 8.19.
  Most of what is left there is exact roots and divisions. **Verified**: `rig_builder` with three seeds on three captures, also with junk in every register the loops used to leave behind; RAM, picture and sound the same as the fixed cloth's in eight runs of 1,000 frames.
  **Suite**: 1,592 of 1,594 on `9994136` (`record_scan` and `mode4_challenger` as before). **Not yet run**: the suite with the corrected MAC flags. **Not verified**: the console.
- **`Game::step`, first cuts** (nothing in its results changes). Small routines called by a fixed address in the skeleton's, the poses', the printer's and the effects' code go straight to the port (`fight/direct.h`), unless a test hands in calls of its own
  or a developer aid is on. The divider's digit by digit way (a third of the exact divisions and a quarter of the roots still need it) takes its digits from a table. Heavy fight, simulated: 9.19 M instructions a frame to 8.72, 20.31 M cycles to 19.93.
  **Verified**: every root and 1.5 billion quotients against the old code, 0 differ; RAM, picture and sound the same in eight runs of 1,000 frames; 60 tests, 35 fights. **Not yet run**: the full suite. **Not verified**: the console.
- **Matrix rows on a 32-bit ARM** (`ee::v4::rows`, `T4R_EE_ROWS`; Angelo's yes, 2026-12-24): the vector unit tells where the PS2's adder and multiplier differ, the scalar unit does the sums. Heavy fight, simulated: 8.72 M instructions a frame to 8.33, 19.93 M
  cycles to 19.15; `Game::step` is now 4.59 M and 9.84 (5.41 and 10.89 before these cuts). **Verified** on the ARM build (qemu): 6 M matrices and 11.2 M vectors against the plain sums, the exact build a further 1.5 and 2.8 M, 0 differ; RAM, picture and
  sound the same in eight runs of 1,000 frames. Nothing changes on a PC. **Unknown**: its worth on the console, where going between the two units has a price the simulation doesn't know.
- **Can the two fighters be worked out side by side?** (`fighters_motion_tick`, 6.3 of `Game::step`'s 10.9 M simulated cycles; nothing is changed yet.) In a test build, each frame, the second fighter's part was also run from the RAM as it was before
  the first one's, the two merged and compared with the real result; two fights of 863 frames and 1,646 frames of the demos.
  `world_matrices` (`0x182B08`, 1.27 M for both): in the two fights the same but for 8 and 5 words at `0x1FFFBC0`..`0x1FFFD43`, the stack (inferred: left over). `rig_frame_step` (`0x193800`, 1.47 M, nearly all of it for one fighter a frame): the same, in the two fights.
  `root_motion_step` (`0x1833D0`, 3.53 M): **not the same** in 567 of 863 frames, and in 251 of them the second fighter's bones differ too. Both write the shared work areas `0x2DBA30`..`0x2DBBBF`, `0x2D96A0`..`0x2D9783`, `0x2C5600`, `0x2C5DF8`; what
  carries over: in 132 frames looked at (every sixth that differed), the first fighter's writes were taken away until the second one's result changed. Left each time: three words in a row, a place among the first one's bones; in 13 frames also a
  word of the stack, in one three of `0x1D40ED0`. The reader (inferred from the source): `head_aim` (`0x18B5E8`) takes the opponent's head point, bones `+0x220`. So the second fighter's part up to `head_aim` (0.72 M cycles of its 1.77) can run
  beside the first one's, with work areas of its own; from there it waits for the first one's head. What writes that point last, and so how long it waits, is **unknown**: 0.7 to 1.0 M cycles to gain there (inferred), some 0.7 in the other two.
- The full suite on `37081ef` (before the list of the stage's objects): 1,592 of 1,594 pass; `record_scan` and `mode4_challenger` fail as before.
- The list of touched objects in `stage_walk.cpp` was one for all threads in `69fcf34`; it is now one a thread, as the ports' other state, and the exact build doesn't keep it. 60 tests and 35 fights are the same; for the eight runs see the next entry. The full
  suite on it (`a1e4694`): 1,592 of 1,594 pass, the two that fail are the known ones.
- **The stage's objects out of view are no longer touched** (`fight/stage_walk.h`): their middles and sizes stand in a list of their own, four are tested at a time, and what is surely out of view is skipped. The rest goes the game's way, as do
  objects that scroll, and those the game has moved, shown or hidden since the stage was loaded (`stage_object_touched` where they are written; 16 a frame are compared as well). Birds and debris have lists of their own and stay as they
  were. A skipped object keeps its old place in the view (+0x40, +0x60), which nothing reads then: the RAM differs from before by these words. `draw_frame`, heavy fight, simulated: 5.77 M cycles to 5.36, 2.04 M instructions to 1.85, 20,870
  reads from main memory to 18,850. **Verified:** in a test build every skipped object is also done the game's way: 7.8 M skips (stages 0 to 9, 1,500 frames each; the demos, 15,000), all out of view, no other byte of theirs changed, and no
  object written behind its back. The eight runs (1,000 frames each) against `37081ef`: picture and sound the same in every frame. The RAM is not, as said: compared whole every fifth frame from 400 on (120 a run, 1.1 M differing
  words), every differing word is +0x40..4F or +0x60..6F of a stage object that is out of view. (An earlier note here said the runs were the same; that was the test build, which does the game's way too and cannot show this.) Stage numbers 10 to 15 of `play --stage` gave the same counts as 2 and say nothing. `-O2` and `-Os` were tried for fewer reads of code: no gain. **Not verified:** the console.
- **Memory no longer only grows** (honmaru-vita's `docs/CORE-REQUESTS.md`, item 1: it crashed the Vita as films started). `Geometry::known_`, `GamePicture::Models::Set::known` and the caches of `Images` kept every mesh, image and material by its
  address for good. Now what was not drawn for `gs::kKeptFrames` (1,800 frames of the 3D picture, half a minute) goes, a cache at a time every 256 frames; what comes back is made again with a new id. The fault is older than `64530df`.
  **Verified** on the PC with that file's run (the demos by themselves, `--meshes`, 60,000 frames): 142 MB at the end before, 68 now, at most 75 at any of the 60 points; its sums the same at all 60 points. With things let go after 20 frames, to try it hard: the
  eight runs the same in all 8,000 frames, and 8,000 more with meshes. **Not verified:** the console.
- **The sound chip works in runs** (`Spu2::run_reverb`): the reverb's filters take a run at once, four samples at a time on ARM, its taps are placed once a run, and a block's end is worked out rather than walked to. Sound 1.23 M to
  0.84, the whole frame 9.84 M to 9.46 (6.50 to 6.12). **Verified:** against the chip as it was, 3.2 M samples of random voices and presets on x86 and 1.0 M on ARM, the sound RAM too, 0 differences; the eight runs the same;
  the 27 sound tests of the harness and the 35 plays pass. The whole suite below has the build before this one. Counts are instructions under qemu, not times.
- **Both:** 60 tests of the harness on matrices, rigs, poses and nodes pass; the 35 plays are the same as the exact build's. **The whole suite** on the build of `48f3a40` (merged core, before the sound): 1,592 of 1,594 pass; `record_scan` and `mode4_challenger` fail as before. **Not verified:** the console.

**Next step:** what the last lines name: do not send the painting again, make the fight's meshes and textures while loading; Practice's 1,202 pieces; then the other registers and textures nothing reads.
