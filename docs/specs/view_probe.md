# Fighter view probe (J4)

`fn @ 0x1B9E50(fighter)` is the gate at the head of the move-setup step `fn @ 0x1A25A8`: for a fighter
in mode `+0x4C` 1..7, a non-zero result skips the step (`transitions.md` §6). Earlier notes called it a
"ground probe". It is a **camera view test**: a sphere around the fighter's body, transformed by the view
matrix and tested against the view volume. A fighter outside the view is not stepped.

Read from the raw disassembly (`0x1B9E50..0x1BA050`, `0x201130..0x201190`, `0x200F40..0x201038`) with
every branch target and delay slot checked. **Verified** by the diff tests `fight_view_sphere_test` and
`fight_view_probe` (`tools/diffharness/diff_view.cpp`, 4000 samples each, 0 mismatches, 2026-12-04). Port:
`core/fight/view.cpp`.

## `fn @ 0x200F40(p, r)`: sphere against the view volume

The view volume is the block at `0x2C66A0`: `+0x1D0` a near limit (float), `+0x150` and `+0x180` two
side planes `(a, b, c)` (floats).

1. If `near > p.z + r`, return 0.
2. `x = p.x`, `y = p.y`, `z = p.z` (from a quadword copy). If `x > 0`, negate it; the same for `y`.
   The volume is symmetric, so one plane pair serves all four sides.
3. `A = a·x + b·y + c·z` for the plane at `+0x150`, `B` the same for `+0x180` (first product rounded,
   then two multiply-adds, in x, y, z order).
4. Both `A ≥ r` and `B ≥ r`: return 1 (fully inside). Else, if `A < −r` or `B < −r`, return 0
   (outside). Else return 2 (crossing a side).

## `fn @ 0x201130(p, M)`: transform, then test

`v = (p.x, p.y, p.z, 1.0)` times the 4×4 matrix `M` (rows of four floats at `+0x00/+0x10/+0x20/+0x30`):
`v'[i] = M0[i]·x + M1[i]·y + M2[i]·z + M3[i]·1` through the VU0 accumulator (one product, then three
multiply-adds). Returns `0x200F40(v', p.w)`: the point's fourth float is the radius.

## `fn @ 0x1B9E50(F)`: the probe

`S = *(F+0xF0C)` is a state object: `S+0x00` the state word, `S+0x14` a u16, `S+0x58` a float. The matrix
is `0x1CC9800` (`fn @ 0x216640(1)`: slot 1 of the 0x150-byte array at `0x1CC96B0`).

1. Mode 6 (`F+0x4C == 6`):
   - `s32 F+0x6BC > 0`: `S.state = 0`, return 0.
   - `u16 F+0x15C ≠ u16 (F+0xC0)+0x10`: `S.state = 0`, return 0.
   - `F+0x19B == 0`: `S.state = 3`, return 1.
   - Otherwise continue.
2. If `u32@0x3560F0 == 0` (setter `0x1B9E48`, ported: `flow_set_3560f0`) or `u32@0x357784 ≠ 0`
   (`fn @ 0x197DB8`): `S.state = 0`, return 0.
3. The sphere: `(F+0x00, F+0x04 + 1150.0, F+0x08)` with radius 1000.0. When `u32@0x357D5C == 8`
   (`fn @ 0x197A98`) and `F+0x50 == 0xF`, it is `F+0x04 + 1150.0 + 200.0` with radius 2000.0. In a demo
   (`fn @ 0x25C028`), `S+0x58` is added to y. 1150.0 is the float at `0x355048` and `0x35504C`.
4. `S.state = 0`.
5. `F+0x191 ≠ 0`:
   - `t = 0x201130(sphere, M)`. If `t == 0`, `S.state = 2`.
   - Mode 5: if `(u16 F+0x3E − 20) % 5 ≠ 0` (signed remainder), `S.state |= 1`.
   - Other modes: `S.state |= (S.state ≠ 0)`.
   - Return `S.state & 1`.
6. `F+0x191 == 0`:
   - If `u16 S+0x14 == 1`, return `S.state & 1` (0, just cleared).
   - Else `t = 0x201130(sphere, M)`. If `t == 0`, `S.state = 2`. Return `S.state & 1` (always 0 here).

So only fighters with `F+0x191` set (and, in mode 5, outside every fifth slot from 20) can be skipped
for being out of view. A mode-6 fighter with `+0x19B` clear is always skipped.

## Corrections to the earlier notes (`move_setup.md`)

The earlier description of `0x1B9E50` had these wrong. Each is confirmed by the diff test:

- Mode 6 with positive `+0x6BC`, or a move id mismatch, returns **0** with the state cleared. It does not
  return `+0x6BC`, and it does not call the view test.
- The `+0x19B` test is the other way round: **`== 0`** gives state 3 and returns 1.
- The radius is 1000.0 (`0x447A0000`), not 1008.0.
- There is no stale-register path: every branch that returns `S.state & 1` reloads `S` in its delay slot.
