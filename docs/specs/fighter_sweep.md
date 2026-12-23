# Fighter sweep driver — `fn_001AEC50` (J8.1)

The hit phase's fifth §5.3.3 call (`docs/specs/frame_spine.md`: `0x1A4DE0`, `0x1C2B08(1)`,
`0x1B0D68`, `0x1B4BC8`, `0x1AEC50`). Census 2400 hits. Frame `0x50`, 33 insns. Decoded from
the raw words in `build/re/disasm.s`.

## Flow (verified against the interpreter)

1. `count = 0x1B9DF8()` — pure getter `u32@0x3560E0` (`fighter_count`, `frame_data.md`).
2. `base = 0x1B9E08(0)` — pure getter `u32@0x2A9428` (`fighter_at(0)`, `frame_data.md`).
3. `0x1AE5F8(P0)` then `0x1AE5F8(P1)` (`P0`/`P1` = `u32@0x2A9420`/`u32@0x2A9424`).
4. When `count > 0` (`blez` gate): `0x1AE5F8(base + i·0xF20)` for `i = 0..count−1` — the
   extra-fighter structs, stride `0xF20` (the fighter size). The `0x1AECB4` delay slot adds
   the stride on the falling-through iteration too; the counter `s2` is bumped in the jal's
   delay slot.

`0x1AE5F8` (1344 bytes, 3 callees — `0x1AA0E0`/`0x1AA100` pure getters `0x2AE618`/`0x2AE61C`,
plus `0x1AA360`) is the per-fighter hit-phase routine: **not** a census entry, single caller
(this one), not ported here — the port calls it through the dispatcher hook, where it runs as
original code in both diff runs.

## Traps

- The two fighter calls run **before** the `count <= 0` gate — P0/P1 are always processed.
- `P1` is loaded in the `0x1AE5F8(P0)` jal's delay slot — **after** that call runs; the port
  reads `0x2A9424` at the same point.
- The loop passes struct addresses `base + i·0xF20`, not pointer-table entries (unlike P0/P1,
  which are pointers read from `0x2A9420/24`).
- `0x1B9E08(0)` is `u32@0x2A9428` (`(0+2)·4` index into the `0x2A9420` table).

## Port and verification

`t4r::fight::fighter_sweep(ram, call)` in `core/fight/fighter_sweep.{h,cpp}`, dispatch entry
`P(0x1AEC50, 0x50, none, …)`. Diff test `fighter_sweep`
(`tools/diffharness/diff_fighter_sweep.cpp`): the count `u32@0x3560E0` ∈ {0,1,2} and the base
`u32@0x2A9428` ∈ {P0, P1} are fuzzed so the extra-fighter loop runs on real fighter structs
(the captures all have count 0); the fighter `+0x4C` gate and the `+0x4C0..0x4D4` copy targets
are dirtied so the P0/P1 calls' bodies are observable (with the capture values they are
idempotent and the drop-P0/drop-P1 mutants survive). Full-RAM restore between runs.
Mutants 8/9 killed (`build/mut_fs.sh`); the survivor (reading `P1` before the `P0` call
instead of in its delay slot) is **equivalent**: a watch probe over the fuzzed run shows
`0x2A9424` is only ever read (395× at the `0x1AEC94` delay slot), never written, so the read
order cannot be observed.
