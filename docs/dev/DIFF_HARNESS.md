# Differential test harness (`tools/diffharness/`)

A developer-only tool, adapted from GT3 Revisited (`THIRD-PARTY-NOTICES.md`). It runs individual functions of
the original program (`SLUS_203.28` from **your own disc**) in a small R5900 interpreter and compares their
results with our reimplementation over many generated inputs. It turns "does it behave like Tekken 4?" into
numbers: mismatch counts, maximum absolute/relative error, and the concrete inputs that differ.

- Built as `t4r_diffharness` (CMake option `T4R_BUILD_DIFFHARNESS`, on by default). The top-level
  `CMakeLists.txt` includes every `tools/<name>/devtool.cmake`. It will link `t4r_engine` once that exists, and
  it is **never linked into the game**.
- The harness *executes* the user's disc at run time and reads the boot ELF straight from the ISO
  (`program.cpp`). Nothing it reads is committed: no code, no expected values, no captured outputs. Tests
  contain only addresses, argument layouts and generators. Expected values come from our own code.

## Running (in Docker)

```sh
docker/dev.sh sh -c 'cmake -S . -B build/dev -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/dev'
docker/dev.sh ./build/dev/t4r_diffharness --selftest                    # interpreter unit tests, no disc
docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso"   # all differential tests
docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" --call 1A2B30 i:5 f:1.5 --trace
docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" --probe build/re/functions.tsv
```

`--call` arguments are `i:N` (integer), `f:X` (float) and `s:TEXT` (a string allocated in guest memory).

Options for running stateful code from a save state (all with `--call`):

| Option | Effect |
| --- | --- |
| `--load file@addr` / `--dump addr:len[@file]` | Load RAM (or scratchpad at `70000000`) before; dump after (also after a trap). |
| `--watch addr` | Print every load (`>`) and store (`<`) of that word, with pc, `$ra` and the call stack. |
| `--stub addr[=v0[,v1,…]]` | The function at `addr` returns `v0` without running; a list picks the value by `$a0` (per-player pads). |
| `--stop addr` | End the call cleanly when execution reaches `addr` (e.g. the main loop's back-edge). |
| `--hits addr` | Print pc, `$ra`, `$a0`, `$a1` each time execution reaches `addr`. |
| `--budget N` | Instruction limit (default 10 000 000). |
| `--syscall-nop` | Kernel syscalls return 0 instead of trapping. |

Interpreter behaviour for whole-frame runs: EE registers `0x10000000..0x100FFFFF` read back the last value
written (reset: all ones), except DMA channel `CHCR.STR`, which reads clear (transfers complete at once);
`BC0F`/`BC0T` see CPCOND0 true. On a trap the shadow call stack (jal/jalr not yet returned) is printed.

**Running one whole game frame** from a PCSX2 save (`tools/pcsx2_state/p2s.py raw <state> eeMemory.bin|
Scratchpad.bin <out>`): call the main loop `1969F8` with `--syscall-nop`, stop at its back-edge `196EEC`, and
stub its two pre-loop inits (`29A660`, `229B60`), the vblank-flag wait `22A140`, and the GS/IOP-bound calls
`22A578 181EF0 182040 1823E0 220B00 232A60 287C00 1FF888` (display lists, rumble, GS kick, host printf,
CD streaming; none of them touches fighter state). Pad input: `--stub 221540=<p0>,<p1>` (raw pad words, see
`docs/specs/main_loop.md`; values are parsed with base 0, so write `0x80` — a bare `80` is decimal). The
whole-frame diff test `fight_frame_spine` reads such an image from `T4R_FIGHT_STATE` (frames:
`T4R_FIGHT_FRAMES`). Swapped-in ports: `T4R_FRAME_SWAPS` and `T4R_FRAME_LEAVES` (`all`, `none`/`0`, or a
comma list of hex addresses; `docs/specs/frame_spine.md` §6.1). The leaves are the whole port table
`core/fight/dispatch_table.cpp` (`fight/dispatch.h`), each entry run in place of its original, so the
test verifies the table the engine uses. `T4R_FRAME_COVERAGE=<file>` writes, per routine start in
`build/re/functions.tsv`, how often the original entered it (input to `tools/re/port_queue.py`).
Debugging aids: `T4R_FRAME_WATCH=<hex>`
traces a word in both runs and lists the differing words, and `T4R_FRAME_DUMP=<n>` writes the state before
frame n to `build/frame_state.bin`, which can be fed back as `T4R_FIGHT_STATE`. `T4R_LEAF_DIFF=<hex>` runs every call of
that table leaf twice on the same snapshot: the original with no port below it (all table leaves
unhooked for the call), then the port, and prints the differing words (`leafdiff <name> call <n>
@addr orig= ours=`, stack excluded unless `T4R_LEAF_DIFF_STACK=1`); the run continues with the port's
result. It finds the first call where a ported subtree leaves the original, even when the culprit
is a port the subtree calls directly in C++ rather than through the table. `T4R_FRAME_STUB=<hex,...>` turns those
routines into no-ops returning 0 (the engine's stand-ins), and `T4R_FRAME_OWN=1` starts each frame
from the port's result instead of the original's. Together they show which missing port a live
behaviour depends on: with `T4R_FRAME_DUMP`, compare a field of `build/frame_state.bin` with and
without a stub. `T4R_FRAME_PAD=<raw0>[,<raw1>]` (hex, the game's raw pad layout of `input.md`: square
`80`, right `2000`) runs the ported pad pump on the state before every frame, for both runs, so a capture can be
replayed with a button held. `T4R_FRAME_TRACE=1` prints, per frame and run, each fighter's current record
(`+0xC0`), move frame, move id (`+0x15C`), queue (`+0x328`/`+0x334`), input word (`+0x6D4`) and x. `--watch` and
`Ee::watch` report every access that overlaps the word, 64- and 128-bit ones included. A table entry
that declines its input (`kDecline`) sets `Ee::hle_fall_through`, and the original's code runs from
its entry in place of the port. An HLE stub that ports a
routine can still run originals for its outside calls with `Ee::call_nested(addr, args, sp)`, which
saves and restores the whole CPU state around the call. `Ee::stack_top` sets `$sp` for `call()`, so a test
can run a callee at the original's stack depth (some subsystems store stack addresses). A
fighter reads the pad only when its `+0x19d` is 0 (1 = CPU; `docs/specs/requirements.md` §4.1). One frame is ~118 M interpreted instructions, under a second.

## State on 2026-12-02 (verified)

- `--selftest`: **34 passed, 0 failed** (integer core, COP1 with PS2 float semantics, MMI, VU0 macro mode).
- Program loaded from the ISO: load `00180080`, entry `00180088`, text_end `002A85B8`, bss
  `00357780-01E3E804`, gp `0035CB70` (the same as tools/re).
- `--probe` over the toolkit's 1,911 leaf functions with dummy arguments: **1,614 return**. The rest end on
  dummy-argument effects (168 bad address, 68 syscall, 44 budget, 11 call not allowed, 1 break, 1 write to
  `.text`). Unimplemented: 3 COP0 ops (kernel code) and 1 `VCALLMS` (a VU0 micro program, out of scope as in
  GT3 Revisited).
- No differential test exists yet. The first ones come with the first reimplemented functions.

## Writing a test

See the header comment in `harness.h`. `DIFF_TEST(id, "description")` gets a `DiffContext& ctx` with the
interpreter (`ctx.ee`), a seeded generator (`ctx.rng`) and `expect_eq` / `expect_near`. Call the original with
`ctx.ee.call(addr, {Arg::integer(...), Arg::flt(...), Arg::ptr(...)})`. Bind the C runtime with
`ctx.ee.hle_libc(memcpy, memmove, memset, strlen)` once their addresses are confirmed. Calls out of the function
under test trap unless allowed (`ctx.ee.allow_calls({...})`) or HLE-bound.
