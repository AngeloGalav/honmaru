# Record slot pump — `fn_00222420` (J8.1)

Called from `fn_0019A3E8` (a fight step driver) at `0x19A434`, with `a0 = u32@0x2A9420`
(P0 record) and `a1 = u32@0x2A9424` (P1 record) — `a0` is set in the jal's delay slot.
Census 2400 hits. Frame `0x30`, 46 insns. Decoded from the raw words in `build/re/disasm.s`.

The record block lives at `0x1CC9CB0`: `+0x08` a scratch word, `+0x10`/`+0x14` the two
fighter pointers, then six 16-byte records at `0x1CC9CC8` (driven by `0x221700`) and eight
64-byte slots at `0x1CC9D30` (driven here). In the practice_mode capture the eight slots
hold fn `0x2225F8`/`0x2225B0`/`0x221A08`/`0x221A58` (slot 3 with counter `0x106`) and four
empty slots.

## Flow (verified against the interpreter)

1. `u32@0x1CC9CC0 = a0`, `u32@0x1CC9CC4 = a1`, then `jal 0x2155C0` with delay slot
   `u32@0x1CC9CB8 = 0` (the store runs before the callee).
2. `0x2155C0` is the pure getter `collision_off_addr()` = `0x356C08`; the return is
   dereferenced: `v1 = u32@0x356C08`. If `v1 == 1` call `0x2251D8(0.0f)`, else
   `0x2251D8(1.0f)` (the `bne` takes the 1.0f path; `0x2251D8` is the pure setter
   `flow_set_f_2cc7ac`, f32 → `0x2CC7AC`). Both jal delay slots set `s1 = 0`.
3. For `s1 = 0..7`, `rec = 0x1CC9D30 + s1·0x40`:
   - `fn = u32@(rec+0x38)`; if `fn != 0` (the `beql` at `0x22248C`, delay slot reloads
     `v0 = u32@(rec+0x30)`) call `jalr fn` with `a0 = rec` (delay slot).
   - Reload `v0 = s32 u32@(rec+0x30)` **after** the call (the callee may write it; on the
     `fn == 0` path this is the delay-slot load). If `v0 > 0` (signed `blez`) store
     `v0 − 1` back — a countdown tick.
   - `s1++`; the loop-back delay slot always runs `rec += 0x40` (harmless on the last pass).
4. `jal 0x221700` (no args; iterates the six 16-byte records at `0x1CC9CC8`, calling
   `0x224758` for the live ones and decrementing their counters). Return value unused.

## Callees

Pure, inlined by the port: `0x2155C0` (`collision_off_addr`), `0x2251D8`
(`flow_set_f_2cc7ac`). Not ported (none is a census entry) — through the dispatcher hook:
the eight indirect `jalr` targets (`rec+0x38`: `0x2225F8`, `0x2225B0`, `0x221A08`,
`0x221A58` in the capture) and `0x221700`.

## Traps

- The `jal 0x2155C0` delay slot zeroes `0x1CC9CB8` *before* the callee runs (order is
  irrelevant only because the callee is pure).
- The counter is re-read after the indirect call — a callee that writes `rec+0x30` changes
  what gets decremented.
- The `blez` is signed: counter `0xFFFFFFFF` (−1) does **not** decrement.
- `fn == 0` skips the call but still runs the countdown.

## Port and verification

`t4r::fight::record_slot_pump(ram, a0, a1, call)` in `core/fight/record_slot_pump.{h,cpp}`,
dispatch entry `P(0x222420, 0x30, none, …)` (frame 0x30 so the hook runs callees below the
right frame base). Diff test `record_slot_pump`
(`tools/diffharness/diff_record_slot_pump.cpp`): the collision word `0x356C08`, the eight
slot fn pointers (0 or the capture value), the counters (incl. `0xFFFFFFFF` for the signed
`blez`), the stored words `0x1CC9CB8/CC0/CC4` (dirtied — the capture already holds the
pointers), the six `0x221700` records (`word0 ∈ {0, 1, −1}`, id, floats) and slot 8's
counter (proves the loop stops at 8) are randomized; full-RAM restore between runs.
PASS 1200 samples on all 26 captures. Mutants 22/22 killed (`build/mut_rsp.sh`) — the
store/countdown mutants only died once the fuzz dirtied the capture's already-equal values.
