# Secondary animation tick `0x1B11E0` (J8.1)

The per-frame tick of the fighter's **secondary animation layer** — the motion bank at `f+0xED4`
with time `f32 f+0xEDC`, index `u16 f+0xEE0` and phase counter `u16 f+0xEE2` (the fields the
render-side sampler reads: `skeleton.md` §5.8 / `skeleton_steps.md` — `anim = (u16 f+0xEE0 & 0x4000)
? u32 f+0xED8 : u32 f+0xED4`, sampled at `f32 f+0xEDC` with weight `u16 f+0xEE2`).
Called once per fighter per frame from `fighter_movement` `0x1AF168` (at `0x1B0A78`, right after
`0x1B0EC0`); the caller does not read `v0`. Ported as `secondary_anim_step` (`core/fight/frame.cpp`).
All facts read from the raw disassembly of `build/re/disasm.s` (2026-12-17); Ghidra used as a
reading aid only.

## 1. Fields (verified by use)

| Field | Meaning |
|---|---|
| `u32 f+0x4C` | fighter state; the tick runs only when it is 0 |
| `s16 f+0x42` | animation mode; the tick acts only on 4 and 9 (other values: only §2.2 runs) |
| `s16 f+0x94` | current move frame |
| `u32 f+0xC0` | current move record; `u8 rec+0x1D`/`u8 rec+0x1E` the active frame window, `u32 rec+0x28 & 0x1000` a flag |
| `u32 f+0xC8` | fighter flags; bit `0x400` (the stance window, `frame_data.md` "Slot classification") and bits `0x204` |
| `u32 f+0xED4` | secondary motion bank |
| `f32 f+0xEDC` | secondary motion time, in frames |
| `u16 f+0xEE0` | secondary motion index (low 14 bits; bit `0x4000` selects `+0xED8` at the sampler — never set here) |
| `u16 f+0xEE2` | phase counter, decremented once per frame |

Callees (all ported): `0x1A1558` `move_speed_scale_f()` — the motion clock speed
`float(s32@0x35609C) · 2⁻¹²`; `0x1978A0` `flow_mode()`; `0x185650` `bank_entry_u16(bank, idx)` —
the frame count of the bank's entry `idx`.

## 2. Order of operations (verified, raw disasm)

1. `speed = move_speed_scale_f()` (the `mov.s $f20, $f0` is the delay slot of the `+0x4C` gate, so
   it runs on every path). **Return** when `u32 f+0x4C ≠ 0`, or when `flow_mode() == 6` (the
   `ld $ra` of that branch's delay slot is what returns — the target skips the tail's own `ld $ra`).
2. When `u16 f+0xEE2 ≠ 0`: `f+0xEE2 -= 1` (the `beqz` jumps *to* the store, so a zero counter
   re-stores 0).
3. `a1 = s16 f+0x42`. Values other than 4 and 9 return here.

### 2a. `f+0x42 == 4`

4. Window test: `frame = s16 f+0x94`, `rec = u32 f+0xC0`.
   - `frame < u8 rec+0x1D` → check bit `0x400` of `u32 f+0xC8`;
   - else `u8 rec+0x1E < frame` → check the same bit;
   - else (inside the window) → step 6.
5. Bit test: bit `0x400` set → step 6; clear → **§2c** (the `beql` delay slot loads
   `a0 = u16 f+0xEE0`, so §2c keys on the index, not on `f+0x42`).
6. `p = u16 f+0xEE0` (the phase). Several paths end by jumping onto the shared tail stores at
   `0x1B1524–0x1B152C` (`sh $s1, f+0xEE0`; `sh $v0, f+0xEE2`; `sw $zero, f+0xEDC`) or at
   `0x1B152C` alone (`f+0xEDC = 0`); the branch delay slots below are part of those jumps.
   - `p == 3`: blend (§B with idx 3). When `float(bank_entry_u16(f+0xED4, 3)) < f+0xEDC` →
     `f+0xEDC = 0`. When `u32 rec+0x28 & 0x1000 == 0` → return; else `f+0xEE2 = 0xF`, and the
     `b` at `0x1B12DC` (delay slot `sh $v1` → `f+0xEE0 = 2`) lands on `0x1B152C` →
     `f+0xEDC = 0`, return.
   - `p == 2`: blend (§B with idx `p & 0x3FFF`). Same zero-when-past rule. When the `0x1000` bit
     is set → return; else `f+0xEE2 = 2`, and the `b` at `0x1B133C` (delay slot `sh $s2` →
     `f+0xEE0 = 3`) lands on `0x1B152C` → `f+0xEDC = 0`, return.
   - `p == 1`: blend (§B). When `float(bank_entry_u16(…)) ≥ f+0xEDC` (i.e. not less) → return.
     Else `f+0xEE0 = 2` when `rec+0x28 & 0x1000` is set, else 3; `f+0xEDC = 0`; `f+0xEE2 = 2`;
     return.
   - `p == 0` or `p > 3` (the `bnez` at `0x1B13AC`): `f+0xEE0 = 1`, `f+0xEE2 = 2` (the `sh $s1`
     at `0x1B13B0` is the `bnez`'s delay slot — a plain branch's delay slot runs taken or not),
     `f+0xEDC = 0`, return.

### 2b. `f+0x42 == 9`

4'. Gate `(u32 f+0xC8 & 0x204)`: when it is **not** 4, the `bnel` at `0x1B1464` (delay slot
   `v0 = u16 f+0xEE0`) goes straight to the block at `0x1B14D0`. When it is 4, the same window
   test as step 4 runs, and the outcomes route:
   - inside the window, or outside with bit `0x400` set → the block at `0x1B14D0`;
   - outside with bit `0x400` clear → the block at `0x1B14A4`.
5'. Block `0x1B14A4` (`p = u16 f+0xEE0`): `p == 0` → `f+0xEE0 = 2`, `f+0xEE2 = 2`, `f+0xEDC = 0`;
   `p == 1` → `f+0xEE2 = 0`, `f+0xEDC = 0`; `p > 1` → blend (§B), and as in the `p > 1` case of
   the block below.
6'. Block `0x1B14D0`: `p ≤ 1` → `f+0xEE2 = 0`, `f+0xEDC = 0`; `p > 1` → blend (§B) — when
   `float(bank_entry_u16(…)) ≥ f+0xEDC` return; else `f+0xEE0 = 1`, `f+0xEE2 = 2`,
   `f+0xEDC = 0`, return.

### 2c. outside the window with bit `0x400` clear (from step 5)

With `p = u16 f+0xEE0` (loaded in the delay slot) and `m = s16 f+0x42` (4 on this path):
- `p == 0`: `f+0xEDC = 0`, `f+0xEE2 = 0`, return.
- `p == 1`: `f+0xEE0 = 0`, `f+0xEE2 = 5`, `f+0xEDC = 0`, return.
- `p == 2 || p == 3`: `f+0xEE0 = m` (the `sh $a1` — 4 here), `f+0xEE2 = 2`, `f+0xEDC = 0`, return.
- `p ≥ 4`: when `p ≠ m` return unchanged; when `p == m` blend (§B) — if
  `float(bank_entry_u16(…)) ≥ f+0xEDC` return; else `f+0xEE0 = 0`, `f+0xEE2 = 2`, `f+0xEDC = 0`.

### §B the blend

`f+0xEDC = f+0xEDC + speed` (`add.s`, the original's operand order: time first); then
`n = bank_entry_u16(u32 f+0xED4, idx & 0x3FFF)`; the comparison is `c.lt.s float(n), f+0xEDC` —
the zeroing of `f+0xEDC` happens only when `float(n) < f+0xEDC` (strictly past the last frame).
The blend at `p == 3` passes idx 3 literally; every other blend passes `u16 f+0xEE0 & 0x3FFF`
after the time store.

## 3. Delay-slot traps (verified)

- `0x1B1208` `mov.s $f20, $f0` — the speed scale is captured even on the early-return paths.
- `0x1B121C` `ld $ra` in the `mode == 6` branch's delay slot; the target `0x1B1534` is the tail
  *after* its own `ld $ra`. Same shape at `0x1B1334`/`0x1B1380`/`0x1B140C`.
- `0x1B1224` `beqz` targets the store itself — the decrement-if-nonzero is one store.
- `0x1B1274` `lhu $a0, 0xEE0` in the `beql` delay slot: §2c keys on the phase, not on `f+0x42`.
- The `bnel`/`beql` at `0x1B1250`/`0x1B1260`/`0x1B1270` run their delay slots only when taken
  (branch-likely).

## 4. Diff test

`secondary_anim_step` (tools/diffharness/diff_secondary_anim.cpp): randomises `f+0x42`, `f+0x4C`,
`f+0x94`, `f+0xC8`, the record's `+0x1D/+0x1E/+0x28`, `f+0xED4` (capture banks and synthetic
banks), `f+0xEDC`, `f+0xEE0`, `f+0xEE2` and the speed word `0x35609C` on the capture state, runs
the original in the interpreter and the port side by side, and compares all RAM.
