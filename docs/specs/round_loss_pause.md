# Round-loss pause driver — `fn_001BC090` (J8.1)

Called from `0x1BE1D0` (the frame-spine head's step 4, `frame_spine.md` §3) at `0x1BE454`.
Runs when the human lost the round (`round_human_lost` `u32@0x357828` ≠ 0): per player it
computes a countdown, requests sub-mode `0x10`, and **sets the pause master word**
`0x3580A0 = 1`. Census 2400 hits. Frame `0x70`, 66 insns. Decoded from the raw words in
`build/re/disasm.s`.

## Flow (verified against the interpreter)

1. `0x1BB6C8()` (ported getter `round_human_lost`, `u32@0x357828`) `== 0` → return.
2. When `u32@0x35606C < 2`: `0x1BB590()` (ported `flow_state`, `u32@0x357830`) `== 4` → return.
3. For `s0 = 0, 1` (the loop-back target is the first jal; its delay slot supplies `a0`):
   1. `s2 = 0x1E8878(s0, 0)` — reads `u32@(0x356028 + s0·4) & 0xF0` and the s16 countdown
      `0x3578B4`; with `a1 = 0` it stores nothing and returns the tick difference (not
      ported: hook).
   2. `0x1DE450(s0, 0)` (not ported: hook) `== 0` → next iteration (the `beql` delay slot
      bumps `s0`).
   3. `0x197A18(0x10)` — pure setter `u32@0x357D48 = 0x10` (the sub-mode request,
      `round_flow.md`).
   4. `s1 = 3`; the `beqz s2` delay slot `movz`: when `u8@0x2A8BFE == 0`, `s1 = 1 << s0`.
   5. `s2 != 0` → `0x1E4F68(s0)`; else `0x1E4EE8(s0)` (both not ported: hook).
   6. `0x1E4F68(s0 ^ 1)`; `0x1E4D70(s1)` (hook).
   7. `0x1A8FA0(1)` — pure setter `u32@0x3580A0 = 1` (the pause master word).
   8. `u8@(0x2A8C0D + s0) = 0`.

## Callees

Pure, inlined by the port: `0x1BB6C8` (getter `0x357828`), `0x1BB590` (`flow_state`),
`0x197A18` (setter `0x357D48`), `0x1A8FA0` (setter `0x3580A0`). Side-effecting, **not**
ported (single-digit-size helpers with their own callee trees, none a census entry) —
through the dispatcher hook: `0x1E8878`, `0x1DE450`, `0x1E4F68`, `0x1E4EE8`, `0x1E4D70`.

## Traps

- Both early returns land on the epilogue; the `0x1BC0B8` delay slot (load `0x35606C`) and
  the `0x1BC0D8` one (`lui`) are harmless.
- The `s1 = 3` is the `0x197A18` jal's delay slot — always runs; the `movz` is the `beqz s2`
  delay slot — always runs, so `s1 = 1 << s0` whenever `u8@0x2A8BFE == 0`, on both s2 paths.
- The loop-back `bnel` delay slot loads `a0 = s0` for the next `0x1E8878`; `a1 = 0` is the
  jal's own delay slot (every iteration).
- `0x3580A0 = 1` and the `0x2A8C0D + s0` clear run per player, after that player's helpers.

## Port and verification

`t4r::fight::round_loss_pause(ram, call)` in `core/fight/round_loss_pause.{h,cpp}`, dispatch
entry `P(0x1BC090, 0x70, none, …)`. Diff test `round_loss_pause`
(`tools/diffharness/diff_round_loss_pause.cpp`): `0x357828`, `0x35606C`, the flow state,
`u8@0x2A8BFE`, the `0x2A8C0D/0E` bytes, the countdown `0x3578B4`, the pad words
`0x356028/2C`, the `0x1DE450` gate words `0x357870/74`, `0x357D48` and `0x3580A0` are
randomized, plus the `0x1E4F68`/`0x1E4EE8` inputs — the store value `u8@(0x36C2EB + s0)`
(the capture holds 9/0xA there, the same constants `0x1E4EE8` writes, which masked the
s2-path swap until dirtied) and the write gate `u8@0x36C2BC`; full-RAM restore between runs.
Mutants 20/20 killed (`build/mut_rlp.sh`).
