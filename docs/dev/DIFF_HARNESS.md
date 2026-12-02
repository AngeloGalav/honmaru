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
