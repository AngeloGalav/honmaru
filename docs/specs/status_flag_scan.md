# Fighter status flag scan — `fn_00220D00` (J8.1)

Called from `fn_0019A460` (the fight step driver) at `0x19A67C`. Per player it computes a
status bitmask from the fighter record (`0x220BA0`), ORs in the extra slots' masks, and
raises the flagged status events (`0x2206C8`). Census 2400 hits. Frame `0x50`, 83 insns.
Decoded from the raw words in `build/re/disasm.s`.

## Flow (verified against the interpreter)

1. `0x2A23C4(sp, 0, 8)` — memset of the two local words `local[0..1]` (guest stack, above
   the compare end: invisible). `s2 = 1` (the jal's delay slot).
2. For `i = 0, 1`: `local[1 − i] = 0x220BA0(u32@(0x2A9420 + i·4), i)` — the store address
   `sp + (s2 − i)·4` is computed **before** `i++` (the `bnez` delay slot stores the return).
   So `local[0]` gets player 1's mask, `local[1]` player 0's (the original's cross).
3. When `u32@0x2A8BF8 == 9` (else jump straight to step 4): for `i = 0 .. count−1`
   (`count = u32@0x3560E0`, the `slt` is **signed**), `r = 0x220BA0(0x1B9E08(i), 2)` and
   `r` is ORed into **both** locals. The loop enters at the condition with `s1 = 0`; the
   `bnez` delay slot feeds `a0 = s1` to `0x1B9E08` (the `jal`'s own delay slot bumps `s1`
   after the arg copy, so the first call sees `a0 = 0`).
4. For `s1 = 0, 1`: `0x220600(s1) == 0` → next iteration (the `beqz` lands on the `s1++`).
   Else test `local[s1]`'s bits, each set bit calling `0x2206C8(s1, flag)`:

   | bit    | flag |
   | ------ | ---- |
   | `0x40` | `0x1B` |
   | `0x01` | `4`  |
   | `0x02` | `5`  |
   | `0x04` | `6`  |
   | `0x08` | `8`  |
   | `0x10` | `9`  |
   | `0x20` | `7`  |

   (`local[s1]` is re-loaded before every test; nothing between writes it, so the value is
   constant per iteration.)

## Callees

Pure, inlined by the port: `0x1B9DF8` (getter `u32@0x3560E0`), `0x1B9E08(i)` (getter
`u32@(0x2A9420 + (i+2)·4)`), the `0x2A23C4` memset (locals only). The three side-effecting
callees are **already ported** in `core/fight/frame.cpp` — `0x220BA0`
(`flow_record_fighter_flag_kinds`, builds the mask from the fighter record
`+0x255/256/25A/25B`, `+0x29A`…, raising events itself), `0x220600` (`flow_port_is_player`,
reads `0x2A8BF8`, `0x2AC868`, `0x1B34D64`, the pad actives, `0x2AF248`) and `0x2206C8`
(`flow_record_kind_for_players`, raises one status event, itself gated by `0x220600`) —
so the port calls them directly as C++ and no machine code runs below the frame.

## Traps

- The `local[1−i]` cross in step 2 (store index computed from `s2 − i` before `i++`).
- Step 3 runs only when `u32@0x2A8BF8 == 9`; its `slt` is signed, and the OR hits both locals.
- Step 4's `0x220600(s1)` gate call happens per player even when it returns 0 (side effects).
- The `beqz` at `0x220DD8` jumps to the `s1++` at `0x220E8C`, skipping the bit dispatch but
  keeping the loop; its delay slot `sll v0, s1, 2` always runs.
- The loop-back `bnez` delay slot reloads `$ra` from the frame — harmless.

## Port and verification

`t4r::fight::status_flag_scan(ram)` in `core/fight/status_flag_scan.{h,cpp}`, dispatch entry
`P(0x220D00, 0, none, …)` (frame 0: every callee is already ported — `flow_record_fighter_flag_kinds`
(0x220BA0), `flow_port_is_player` (0x220600), `flow_record_kind_for_players` (0x2206C8),
`record_kind_slot_set` (0x220560), all in `core/fight/frame.cpp` — so the ported run is pure
C++ and no machine code runs below the frame). Diff test `status_flag_scan`
(`tools/diffharness/diff_status_flag_scan.cpp`): the game mode `0x2A8BF8`, the extra count
`0x3560E0` (incl. `0xFFFFFFFF` for the signed `slt`), the extra-slot pointers `0x2A9428/2C`,
the fighter flag bytes `+0x255/256/25A/25B`, `+0x29A`, the player marker `+0x19B`, the gate
inputs (replay flag `0x2AC868`, `s8@0x1B34D64`, `0x2AF248`, pad actives `0x357D84/88`) and
the record slot states `0x31A1E8 + 16·kind + 8` (the capture holds 1; dirtying them to
{0,2,5} makes every `record_kind_slot_set` write visible at `0x1CC9A28/38`) are randomized;
full-RAM restore between runs.

Mutants 23/23 killed (`build/mut_sfs.sh`); two mutants removed as provably equivalent:
the `local[2]` init value (both words are unconditionally assigned by step 2 before the
first read — the memset value is dead in the original) and dropping the step-4
`flow_port_is_player` gate (`flow_record_kind_for_players` re-checks the same pure gate
itself, `frame.cpp:1721`). The `{0x40, 0x1B}` and `{0x20, 7}` dispatch arms are dead in the
original (the mask only ever holds 0x1|0x2|0x4|0x8|0x10) and are not mutated.
