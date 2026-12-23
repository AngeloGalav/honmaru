# The move-setup step — `fn @ 0x1A25A8(F, O)` (J4)

The per-fighter step that either **takes the queued move** (`F+0x334`) or, when it is not due yet,
**advances the move clock**. It is called by the pickup driver `fn @ 0x1A6990` and by the fighter
setup `fn @ 0x1A16F8` (`transitions.md` §6, §8). `O` is the other fighter of the pair.

Read from the raw disassembly (`0x1A25A8..0x1A4278`, with the 60-entry jump table at `0x30A0C0`),
every branch target and delay slot checked. This spec replaces the summary in `transitions.md` §6/§7
where they differ, and closes its open item §11.1. Port: `t4r::fight::move_setup`
(`core/fight/move_setup.cpp`).

**Verified** (2026-12-05) by two diff tests in `tools/diffharness/diff_move_setup.cpp`:

- `fight_move_setup`: 6000 samples, 0 mismatches. The ten callees with their own worlds use identical
  logging stand-ins on both sides. Every class type and every reaction kind (0..63) is reached.
- `fight_move_setup_e2e`: 3000 samples, 0 mismatches. Every callee is real. The modes exclude 0 and 6,
  so this test skips the keyframe paths of the yaw and follow routines; those have their own tests.

A planted one-entry error in the kind table made the first test fail at once.

All halfword fields are 16-bit; "s16" marks a signed read. `len(r)` is the u8 at `r+0x1C` (frames of
record `r`). `q` is the queued record (`F+0x334`), `old` the current record (`F+0xC0`). Angles: the
u16 turn (65536 per circle) and radian floats. `wrap(x)` is one step into `[−π, π]`: if `π < x` then
`x − 2π`, else if `x < −π` then `x + 2π`. `turn(x)` = `wrap(x)`, plus 2π if negative, then
`to_int(x · 65535 / 2π)`.

## 1. Gate

1. If mode `F+0x4C` is 1..7 and the view probe `fn @ 0x1B9E50(F)` (`view_probe.md`) returns non-zero,
   return.
2. `take` is false when `q == 0`. Otherwise, with `H = s16 F+0x14A` and `f = s16 F+0x94`:
   - `H > 0`: `f ≥ s16 F+0x322` or `f ≥ len(old)`;
   - `H == 0`: true;
   - `H < 0`: `f ≤ s16 F+0x322` or `f ≤ 0`.
3. Not taken: the clock step (§2), then return. Taken: §3 onwards.

## 2. Clock step (no pickup)

`v = s32 F+0xCC` (the speed, 0x1000 = one frame per frame). `fx(x)` = `x >> 12` rounded toward zero.

1. `F+0xB4 += v`, `F+0xB0 += v` (32-bit). `F+0x9E` = the old `F+0x9C`. `F+0x9A = fx(F+0xB0)`,
   `F+0x9C = fx(F+0xB4)`. `F+0xA2 += 1`. `F+0x25F = F+0x260 = 0`.
2. **Hold**: when `s16 F+0x148 > 0` and the frame `f` (the `F+0x94` read in §1) equals the u8
   `old+0x1F`, then `F+0x98 = f`, `F+0x148 −= 1`, and return. The clock does not move.
3. `F+0x98 = f`. Direction: if `H > 0` and `v ≤ 0`, `v = F+0xCC = 1`. If `H ≤ 0` and `v == 0`,
   `v = F+0xCC = −1`.
4. `F+0xAC += v`. `F+0x94 = fx(F+0xAC)`. The float `F+0xA4 = float(F+0xAC) · 2⁻¹²`. If `s16 F+0x94 ≤ 0`,
   it becomes 1. If it is above `len(old)`, it becomes `len(old)`.
5. If `float(len(old)) < F+0xA4`, then `F+0xA4 = float(len(old))`. `F+0xA8 = F+0xA4`. `F+0xA0` = the
   new frame. `F+0x266` = 1 if the new frame differs from `F+0x98`, else 0.

## 3. Pickup: resets

In order:

- `F+0x322 = 1` if `F+0x178 == 3`.
- `F+0x31A` = the old `F+0x15C`; `F+0x318 = f`; `F+0x31C = F+0x333`.
- `F+0x181`, `F+0x172` and `F+0x182` are zeroed. `F+0x148 = −1`. `F+0xE0 = to_int(O+0xE00)`,
  `F+0xE4 = to_int(O+0xE08)`. `F+0x14A = 1`. `F+0x8C = 0`. `F+0x17F`, `F+0x179`, `F+0x185` and
  `F+0x183` are zeroed. `F+0xCC = 0x1000`.
- `fn @ 0x1A4C18`: zero the three words at `F+0x104`.
- `F+0x160 = −1`. `F+0x188 = 1`. `F+0xFC = 0`. Zeroed: the halfwords `F+0x162`, `F+0x164`, `F+0x168`,
  `F+0x16A`; the bytes `F+0x189..0x190`. `F+0x17B = F+0x17A = 1`. `F+0xE8 = F+0xC4 = 0`.
- `F+0x191` = bit 10 of `q+0x28`. `F+0x192 = F+0x193 = 0`.
- Mode 0 or 6: `fn @ 0x1B94B0`, which zeroes the first word of the four 12-byte rows at `F+0x118`.
- `F+0x14E = F+0x14C`. Zeroed: `F+0x16C`, `F+0x16E`, the words `F+0x100` and `F+0x140`, the bytes
  `F+0x194`, `F+0x196`, `F+0x197`, and `F+0x2AC`.
- **Damage word** `F+0x152`:
  - If `s16 F+0x288 ≠ 0`, it is `F+0x288`.
  - Otherwise, take `e` = the first entry of `q`'s attribute table (`fn @ 0x1A13A8`, `move_attr_entry`).
    With `w = u16 e+4`: `F+0x152 = w & 0x3FFF` and `F+0x180 = w >> 14`. If `F+0x180 == 1`, `F+0x152 = 0`.
- **Record flags**:
  - `F+0xC8 = q+0x04` (word). `F+0x171 = (flags >> 11) & 0x1F`. `F+0x170` = the high byte of
    `u16 q+0x08`. `F+0x156 = flags & 0x18`. `F+0x154 = u16 q+0x08`.
  - If `flags & 0x100` and `F+0x1A1 == 0`: `F+0x156 = 0`, and `F+0xC8` loses bits 3 and 4.
  - For mode 1..7 other than 6, `F+0xC8` loses bits 5..7.
- `F+0x195 = 0` unless `F+0x170 == 10`. `F+0x175 = (F+0x256 ≠ 0)`. If `F+0x254 == 0`, then
  `F+0x173 = 0`, `F+0x15A = 0` and `F+0x166 = 0`. If `F+0x258 == 0`, `F+0x174 = 0`.
- **Chain counter** `F+0x150`. It counts up when any of these holds:
  - `F+0x257 ≠ 0`;
  - bit `0x20` of `+0x28` is set in both `old` and `q`;
  - `s16 F+0x14C < 0` and `q`'s bit `0x20` is set;
  - otherwise, when `F+0x176 ≠ 0` or `s16 F+0x14C < 0`, the class type `F+0x324 & 0x3C00` is `0x1C00`.

  In every other case it is reset to 0. Then `F+0x176 = F+0x257`, and `F+0x177 = (F+0x257 ≠ 0 or F+0x27A ≠ 0)`.
- `F+0x25F = 1` when `F+0x178` is 3 or 1, or when the first words of `q` and `old` differ; otherwise it is
  not written. `F+0x260 = 1`.
- **Half turn** when `F+0x331 ≠ 0`: `F+0x331 = 0`, `F+0x7E −= 0x8000`, `F+0x0E −= 0x8000`,
  `F+0x20 = wrap(F+0x20 + π)`.
- **Turn back** when `F+0x199 ≠ 0` and the class type is not `0x1C00`. With `d = s16 old+0x12`:
  `F+0x7E −= d`, `F+0x20 = wrap(F+0x20 − wrap(2d · π / 65535))` (`d + d`, then `· π`, then `/ 65535`),
  `F+0x0E = F+0x7E`.
- In a demo (`fn @ 0x25C028`), for mode 0 with `F+0x19D == 0`: the pending opponent swap
  `fn @ 0x1B3D18(F)`.
- The facing update `fn @ 0x1A54A0(F, O)`, then the pose walk `fn @ 0x1B2438(F, q)`.
- If `F+0x32A ≠ 0`, then `F+0xB8 = F+0x54`.

## 4. Start frame, by class type `c = F+0x324 & 0x3C00`

Each row also sets `F+0xBC = q` (except "other"). "Start `n`" means `F+0xA0 = F+0x94 = n`.

| `c` | Effect |
|---|---|
| 0x0000 | start 1; `F+0x14C = 0` |
| 0x0400 | if `fn @ 0x1A0AD0(F)` (exit allowed): `F+0x94 += 1`, `F+0xA0 += 1`; else start 1. Then if `s16 F+0x94 > len(q)`, start `len(q)`. `F+0x14C = 0` |
| 0x0800 | `s = F+0x326`, `lo = s & 0xFF`: bit 0x1000 → `F+0x94 + lo`; 0x2000 → `F+0x94 − lo`; 0x4000 → `F+0x9C + lo`; 0x8000 → `F+0x9C − lo`; none → `s`. Stored to `F+0x94`. If above `len(q)`, the R5900 signed remainder by `len(q)`. `F+0xA0` = the result; `F+0x14C = 0` |
| 0x0C00 | start `len(q)`; `F+0x14A = −1`; `F+0x14C = 0` |
| 0x1000 | `F+0x94 −= 1`, at least 1; `F+0xA0 = F+0x94`; `F+0x14A = −1`; `F+0x14C = 0` |
| 0x1400 | `F+0x94 += 1`, `F+0xA0 += 1`; if above `len(q)`, start `len(q)`; `F+0x17F = 1` |
| 0x1800 | start 1 |
| 0x1C00 | when `s16 F+0x14C ≥ 0`: `F+0x186 = 1` if (`old+0x18 ≠ 0` and `s16 F+0x94 < u8 old+0x30`) or `s16 O+0x2C8 ≠ 0`, else 0. Start 1 |
| 0x2000 | `F+0x14C = 0`; `F+0x181 = 1`; `F+0x15A += 1`; `F+0x2C2 = fn @ 0x1A0C28(F)` (move clock); start 1; the launch arc `fn @ 0x1B1550(F)` |
| other | nothing |

## 5. Height (record flag bit 27 of `+0x28`)

- `q` has bit 27: `F+0x04 = F+0xE04`. Then `fn @ 0x189798(F)`, which zeroes `+0x04` of row `s16 F+0x3C`
  of the table at `0x1CE6C50`. Then `F+0xE80 = 0`.
- `old` has it and `q` does not: in mode 0 or 6, `F+0x04 = 0`. Otherwise `y = F+0x04`,
  `g = fn @ 0x189D18(F+0xE00)` (stage floor), `F+0x04 = g`, and `F+0xE04 += g − y`.

## 6. Facing

**Carried yaw.** This applies unless one of these holds: the facing rule `F+0x324 & 0x3C0` is `0x240` or
`0x2C0`, `F+0x199 ≠ 0`, or `q+0x28` has bit `0x200`.

1. `a = fn @ 0x1A0D40(F, *old, float(u16 F+0x318))`.
2. `b = fn @ 0x1A0D40(F, *q, float(s16 F+0x94) − 1)`.
3. `F+0x7E += turn(a − b)`.

**The facing rule** `F+0x324 & 0x3C0`. "Both" sets `F+0x0E` and `F+0x7E`.

| Rule | Effect |
|---|---|
| 0x000 | nothing |
| 0x040 | `F+0x0E = F+0x7E` |
| 0x080 | both = `F+0x7C` |
| 0x0C0 | `F+0x0E = F+0x7C` |
| 0x100 | `F+0x0E = F+0x7C` if `s16 F+0x82 < 0x4FA4`, else `F+0x8A` |
| 0x140 | both = `F+0x8A` |
| 0x180 | `F+0x0E = F+0x8A` |
| 0x1C0 | both = `turn(F+0x78)` |
| 0x200 | `F+0x0E = turn(F+0x78)` |
| 0x240 | `s16 F+0x14C == 0`: `F+0x7E = F+0x7C`, minus 0x4000 / 0x8000 / plus 0x4000 when `s16 O+0x88` is 1 / 2 / 3; `F+0x0E = F+0x7E`; then both = `O+0x0E` if `q+0x28` has bit 0x80. `F+0x14C < 0`: both = `O+0x0E`. `> 0`: both = `O+0x0E` if `q+0x28` has bit 0x40 |
| 0x280 | both = `F+0x290` |
| 0x2C0 | `F+0x14C == 0` or `O+0x14C == 0`: half turn (`F+0x7E −= 0x8000`, `F+0x20 = wrap(F+0x20 + π)`), then both = `turn(F+0x20)`. `F+0x14C > 0`: half turn, `F+0x0E = F+0x7E`. `F+0x14C < 0`: the turn back of §3 with `old`, if `q+0x28` has bit 0x40 |
| 0x300 | `F+0x0E = F+0x8A`, minus `u16 (F+0x338)+0x1C` when `old+0x28` has bit 4 |
| 0x340..0x3C0 | nothing |

## 7. Position (skipped when `F+0x332 ≠ 0`)

"Follow" is `fn @ 0x1A0DE0(F, *q, F+0x333, float(s16 F+0x94) − 1)`.

| `c` | Effect |
|---|---|
| 0x0000, 0x0800, 0x2000 | follow |
| 0x0400 | `F+0x198 = 1` unless `F+0x178 == 3`; follow |
| 0x0C00, 0x1000 | `F+0x198 = 1`; follow |
| 0x1800 | when `s16 F+0x14C ≤ 0`, or `q+0x28` has bit 0x40: `fn @ 0x1A1188(F, O, q+0x28 & 0x80)` (snap) |
| 0x1C00 | `F+0x14C ≥ 0` or `O+0x14C == 0`: `F+0x2BC = 0`, then `fn @ 0x1A1350(F)` (position from source). Otherwise the same call without the `F+0x2BC` store, if `q+0x28` has bit 0x40 or `old+0x28` has bit 0x100 |
| others | nothing |

## 8. Reaction kind `k = F+0x324 & 0x3F` (jump table `0x30A0C0`, 60 entries; ≥ 60 nothing)

"S" is the state byte `F+0x182`. "Clear" means `F+0x2BE = F+0x2C0 = 0`. "Low" means `s16 F+0x82 < 0x4FA4`
(for kinds 5..7, `F+0x86`).

| `k` | Effect |
|---|---|
| 0 | nothing |
| 1 | S = 0xC |
| 2, 3, 4 | S = low ? 4 / 3 / 2 : 7; clear |
| 5, 6, 7 | the same with `F+0x86` |
| 8..13 | S = 4, 3, 2, 1, 6, 5; clear |
| 14 | S = 0xC. `n = u8 q+0x30 − 1`, stored to `F+0x2BE`; if `n ≤ 0`, `n = F+0x2BE = 1`. `F+0x172 = 1`, `F+0xD0 = F+0xD4 = 0`, `F+0x2C0 = s16(F+0x7C − F+0x7E) / n` (truncating) |
| 15 | S = 9 |
| 16 | S = 0xB; `F+0x2D0 = 0x18`; clear |
| 17 | S = 0xB; clear |
| 18 | S = 0xA |
| 19 | `n = u8 q+0x30 − 1` if that byte is non-zero, else `min(len(old), 16)`; stored to `F+0x2BE`; if `s16 n ≤ 0`, `n = F+0x2BE = 1`. `F+0x8A = F+0x7C` when `u16 F+0x82 < 0x4000`, else `F+0x7C − 0x8000`. S = 0xC. `F+0x2C0 = s16(F+0x8A − F+0x7E) / n` |
| 20, 21 | if `s16 F+0x14C == 0`: `F+0x2BE = 16`, `F+0x2C0 = s16(O+0x7E − F+0x7E) / 16`. Then as 22 |
| 22 | `F+0x2AE = 0`, `F+0x2E8 = 0`, `F+0x2B0 = 0` |
| 23 | sub-block 0x18, turn at 0x1C (below); S = 8; clear; if mode ∉ {1, 4, 5}: `F+0x0E = F+0x7E = F+0x7E − u16 blk+0x28` |
| 24 | `F+0x2C2` = move clock; S = 0xC; clear |
| 25 | `F+0x2C2` = move clock; sub-block 0x14, turn at 0x26; S = 0xC; `F+0x2C2 = 0`; clear; if mode ∉ {1, 4, 5}: both −= `u16 blk+0x32` |
| 26 | `F+0x2C2` = move clock; sub-block 0x10, turn at 0x1C; S = 0xC; clear; if mode ∉ {1, 4, 5}: both −= `u16 blk+0x30` |
| 27..30 | `F+0x2C2` = move clock; `fn @ 0x1A13D0(F, s16 F+0x324)` (reaction block); `fn @ 0x1A09B0(F)` (frame count); S = 0xC; clear |
| 31 | `F+0x2C2` = move clock; sub-block 0x00, turn at 0x1C; frame count; S = 0xC; clear; if mode ∉ {1, 4, 5}: both −= `u16 blk+0x28` |
| 32..43 | S = 0xE .. 0x19 (`k − 18`) |
| 44 | S = 0x1A; clear |
| 45, 46, 47 | S = low ? 0x1B / 0x1C / 0x1D : 0x1A; clear |
| 48, 49 | S = 0x1E / 0x1F; clear |
| 50, 51, 52 | S = low ? 0x20 / 0x21 / 0x22 : 0x1F; clear |
| 53, 54 | S = 0x23 / 0x24; clear |
| 55, 56, 57 | S = low ? 0x25 / 0x26 / 0x27 : 0x24; clear |
| 58, 59 | S = 0x28 / 0x2E; clear |

`blk = F+0x338`. "Sub-block `s`, turn at `t`" applies `sub = *(blk+s)` as follows:

- `F+0x314 = sub`
- `F+0x2B8 = sub+0x08` (word)
- `F+0x2AE = u16 sub+0`
- `F+0x2E8 = float(s16 sub+2)`
- `F+0x2B0 = u16 sub+4`
- `F+0x2B4 = F+0x2B2 = F+0x7C − (u16 blk+t − 0x8000)`

## 9. Chain counter `F+0x14C`, flag `F+0x187`

- Class 0x1800: `F+0x14C` = 1 if it was negative, else `+1`.
- Class 0x1C00: `F+0x14C` = −1 if it was positive, else `−1` more. Then the clock blend
  `fn @ 0x1A0C88(F, O)`.
- `F+0x187 = 1` when `F+0xC8` has a bit of 0x204, does not have bit 0x400, and `F+0x14C == 0`; else 0.

## 10. Tail

1. `F+0xC0 = q`. `F+0x15C = F+0x328`. `F+0x334 = 0`. `F+0x328 = 0`.
2. `F+0x17D` is 0 when `u8 q+0x30 == 0`. Otherwise it is 2 if `q+0x2E ≠ 0`, else 1 if `q+0x2C ≠ 0`,
   else 0.
3. `F+0x9A = 1` if `F+0x25F ≠ 0`, else `F+0x94`. `F+0xA2 = 1`. `F+0x15E` = the final `F+0x324`.
   `F+0x9C = 1`.
4. Zeroed: `F+0x324`, the bytes `F+0x330..0x333` and `F+0x199`, and `F+0x32A`. `F+0x322 = 0x100` if
   `s16 F+0x14A > 0`, else 0.
5. `fn @ 0x1B1048(F)` (speed-mode scheduler).
6. The clock restarts at the start frame:
   - `F+0x19C = (F+0x14C ≠ 0)`. `F+0xAC = s16 F+0x94 << 12`.
   - `F+0xA4 = F+0xA8 = float(F+0xAC) · 2⁻¹²`. `F+0x98 = F+0x94`.
   - `F+0xB0 = s16 F+0x9A << 12`. `F+0xB4 = (F+0x9C << 16) >> 4` (arithmetic). `F+0x9E = F+0x9C`.
   - `F+0xCC = s16 F+0x14A · s32@0x35609C` (low 32 bits). `F+0x266 = 1`. The setter
     `fn 0x1A14F8(v)` stores `v` at `0x35609C`, or 1 when `v` is 0 (ported:
     `move_speed_scale_set`, diff test `move_speed_scale_set`; its return value is undefined
     and unused; the game passes 0x1000 and 0x1333). `fn 0x1A1530()` resets it to 0x1000
     (ported: `move_speed_scale_reset`, diff test `move_speed_scale_reset`). `fn 0x1A1558()` returns
     `float(s32@0x35609C) · 2⁻¹²` in `f0` (ported: `move_speed_scale_f`, diff test
     `move_speed_scale_f`).
7. When `u32@0x35778C ≠ 0` (`fn @ 0x197DC8`), mode is 0 and `F+0x14C == 0`, and the game-flow state
   `u32@0x357830` (`fn @ 0x1BB590`) is 4, 5, 6 or 8: `F+0x100 = 1.0`.

## Corrections to earlier notes

- `transitions.md` §6 gives class 0x0400 as "`f + 1`". `F+0xA0` is incremented too, and the cap applies to
  both fields.
- `transitions.md` §6 left the class types above 0x2000 untraced: they set no start frame (`F+0x94`,
  `F+0xA0` and `F+0xBC` keep their values) and run §5–§10 like the others.
