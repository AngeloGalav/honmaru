# Replay progress pump — `fn_001A9ED0` (J8.1)

The hit phase's closing-path call (`docs/specs/frame_spine.md` §5.4, `0x1A9ED0(P0)` when
`u8@0x2A8C08 = 0`; the argument `a0` is **ignored** — the routine never reads it). Census
2400 hits. Frame `0x10`, 26 insns. Decoded from the raw words in `build/re/disasm.s`.

## Flow (verified against the interpreter)

1. `u32@0x3580BC != 0` (replay pause sub-state active, `pause_control.md`) → return.
2. `u32@0x3580C0 != 0` (pause-edge marker, `pause_control.md`) → return.
3. `u32@0x2A8BF8 == 7` (replay playback kind) → `0x26D640(0x10)` and return. `0x26D640`
   (ported: `slot_107_eq3`) discards its argument and calls `0x201A88(0x6B)` (ported:
   `slot_1c_eq3`).
4. Otherwise: `0x270518(0x10)` (ported: `flow_progress_357c34` — computes
   `f32@0x357C34 = f32@0x1E346F8 · (f(16) − g(u32@0x1E346FC)) / f(16)`, where
   `g(x) = (float)x` when `x ≥ 0` and `2·(float)(x&1 | x>>1)` when negative — the same
   `bltz`/halve-or-double conversion the argument `16` itself goes through — then
   `0x201A88(0x6B)`), then `0x1A9450(0, 0)`.

`0x1A9450` (1804 bytes, 18 callees — the replay UI driver, also called from the play=0
sibling `0x1A9B60` at `0x1A9E38`) is **not** a census entry and is not ported here: the port
calls it through the dispatcher hook, where it runs as original code in both diff runs.

## Traps

- The `0x1A9EE4`/`0x1A9EF0` early returns both land on the epilogue `jr $ra` (`0x1A9F30`);
  their delay slots (`ld $ra`, `lui`) are harmless.
- The kind-7 path **returns** — `0x270518`/`0x1A9450` do not run in replay playback.
- `0x26D640`'s incoming `a0 = 0x10` is dead: the `0x26D648` delay slot overwrites it with
  `0x6B` before `0x201A88` runs.

## Port and verification

`t4r::fight::replay_progress_pump(ram, call)` in `core/fight/replay_progress_pump.{h,cpp}`,
dispatch entry `P(0x1A9ED0, 0x10, none, …)`. Diff test `replay_progress_pump`
(`tools/diffharness/diff_replay_progress_pump.cpp`): the two gate words, the kind word, the
`0x270518` inputs (`f32@0x1E346F8`, `u32@0x1E346FC`), the slot-107 state word and
`0x3580D4`/`0x3580DC` (so `0x1A9450`'s `a0=a1=0` body actually runs — the capture value takes
its `blez` epilogue jump) are randomized; full-RAM restore between runs.
