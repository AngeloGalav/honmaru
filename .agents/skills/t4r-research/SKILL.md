---
name: t4r-research
description: The research-to-implementation loop for T4R, the Tekken 4 native reimplementation (GT3 Revisited's method). Use when investigating a Tekken 4 system or file format, writing a spec, porting a routine to the engine, or adding a differential test against the original program.
---

# T4R research loop

Read `AGENTS.md` first: its ground rules win over this file. The two that shape everything here: **no original
code in the repo** (no disassembly, no decompiler output), and **every ported routine is verified against the
original** with the differential harness.

## 0. Pre-flight

```sh
cat docs/HANDOFF.md                     # state, current milestone, next step
ls build/re/summary.txt || docker/dev.sh python3 -I tools/re/analyze.py "/game/SLUS-20328 (1.00).iso" build/re
ls build/dev/t4r_diffharness || docker/dev.sh sh -c 'cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/dev'
```

## 1. Find the code

- Start from the toolkit's reports in `build/re/`: `functions.tsv` (bounds, callers, calls), `strings.tsv` +
  `string_xrefs.txt` (debug strings and file names lead into systems), `sdk_functions.tsv` (library calls are
  landmarks: `sceCdRead` → file loading, `scePadRead` → input, `sceGs*`/DMA → rendering), `callgraph.tsv`.
- Read functions in Ghidra: `docker/ghidra.sh import` once (re-run it after the toolkit changes), then
  `docker/ghidra.sh decompile <addr|name>...` and `docker/ghidra.sh xrefs <addr|name>...`
  (`docs/dev/GHIDRA.md`). Also `build/re/disasm.s`, and decompdecomp's m2c drafts (skill `tekken4-decomp`).
  All of it is decompiler output: it stays in your head and in `build/`, never in the tree
  (`tools/check_tree.py` rejects Ghidra names such as `FUN_…`, `param_1`, `undefined4`).
- Run a candidate function to see what it does:
  `docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" --call <addr> i:… f:… --trace`.

## 2. Write the facts down

- Formats go in `docs/FORMATS.md` / `docs/formats/<name>.md`: offsets, types, counts, magic values, with the
  loader's address.
- Behaviour goes in `docs/specs/<system>.md`: inputs, outputs, the algorithm in prose or pseudo-math, constants,
  **order of operations** (it matters for float exactness), the addresses of the routines and globals.
- Mark each statement **verified** (how) or **inferred**, and list the unknowns.
- Never paste disassembly, decompiled C or dumped data. Paraphrase the algorithm. Numbers and layouts are facts.

## 3. Implement from the facts

- Engine code goes in `core/<module>/` (`docs/ARCHITECTURE.md`). C++20, plain structs, no PS2 code.
- Game logic keeps the original's order of operations. Use `core/base/ee_float.h` (`t4r::ee::add/mul/div/...`)
  wherever the original computes in single precision and exactness matters (fight core, camera, anything
  replayed).
- Assets are read through the disc/VFS layer from the user's image. Nothing is extracted at runtime.

## 4. Verify against the original

- Add a `DIFF_TEST` in `tools/diffharness/diff_<system>.cpp`: generate inputs with `ctx.rng`, call the original
  at its address in the interpreter, call ours, then `expect_eq` / `expect_near`. Only addresses, argument
  layouts and generators go in the test, never expected values from the original.
- Run it: `docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" <filter> [--iters 10]`.
- 0 mismatches is the bar for the fight core. Elsewhere, document the tolerance and why.
- Visual work (rendering, HUD, menus) is checked against captures at the same game state (plan D4), with the
  differences listed in the docs.

## 5. Finish

```sh
docker/dev.sh python3 -I tools/check_tree.py .                                          # must exit 0
docker/dev.sh python3 -I tools/check_program_code.py . "/game/SLUS-20328 (1.00).iso"   # must exit 0
docker/dev.sh ./build/dev/t4r_diffharness --selftest
```

Update `docs/HANDOFF.md` (what was found or ported, harness results as printed, next step) and the plan's
milestone status if a criterion is met.
