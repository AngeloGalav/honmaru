# Body push: P0 and P1 do not walk through each other (J8.1)

The movement phase's body push. Facts are read from the program's listing (SLUS_203.28). Where
nothing else is said, they are **verified** by the diff tests named in §3.

Fields used (fighter `F`, stride 0xF20):

| Field | Type | Meaning |
| --- | --- | --- |
| `F+0x00..0x08` | 3 × f32 | position |
| `F+0x0E` | s16 | facing angle, 0x10000 = one turn (inferred) |
| `F+0xC0` | u32 | current move record; `rec+0x30` (u8) non-zero = the move takes part in the push |
| `F+0x14C` | s16 | non-zero rearms the push blend counter (meaning **unknown**) |
| `F+0x25C` | u8 | set to 1 when a push was applied this frame |
| `F+0x25E` | u8 | non-zero on both fighters: no push this frame |
| `F+0x4B4..0x533` | 8 × {f32 x, y, z, r} | body spheres; r = 0 means unused |
| `F+0x538..0x540` | 3 × f32 | a reference point (the body centre, **inferred**) |
| `F+0x6B0..0x6B8` | 3 × f32 | the push vector this frame |
| `F+0xE00..0xE08` | 3 × f32 | the root position (the one the push moves along with `F+0`) |

Constants: `K1 = f32@0x355078`, `K2 = f32@0x35507C`, `K3 = f32@0x355080`, `K4 = f32@0x355084`, read from
RAM. The blend counter is `s32@0x35784C`.

`q(h)` below is `h / 16` with C's truncation for an s16 `h` (so `(h < 0 ? h + 15 : h) >> 4`).
All float steps are single precision, in the order written.

## 1. 0x1A57E0, the driver (frame 0x30)

1. Store P0, P1 (`u32@0x2A9420/24`) at sp+0x10/0x14 and at sp+0/4.
2. If `demo_active` (0x25C028): call `0x1C0870()` and return.
3. If `f32@0x354D30 < f32@0x356060`: return.
4. If `P0+0x25E` and `P1+0x25E` are both non-zero: return.
5. If `demo_bit(0x40, 0)` (0x215E60) or `demo_bit(0x40, 1)` is zero: return.
6. Call the solver `0x1BF318(P0, P1)`.
7. For P0, then P1: if the push `F+0x6B0..0x6B8` is not all zero (+0 and −0 count as zero), set
   `F+0x25C = 1`, then `F+i += push_i` for x, y, z, then `F+0xE00+i += push_i` for x, y, z.

## 2. 0x1BF318(a, b), the solver (frame 0x1A0)

1. Zero `a+0x6B0..0x6B8`, then `b+0x6B0..0x6B8`. `pen = 0`, `flag = 0` (sp+0x80). Copy b's 8 spheres
   (0x80 bytes) to sp+0. sp+0x84 and sp+0x98 hold `a+0x534`, sp+0x88 holds `b+0x534`.
2. **Sphere overlap.** For each of a's spheres `A` with `A.r != 0`, for each of b's spheres `B` with
   `B.r != 0`:
   - `dx = B.x − A.x`, `dy = B.y − A.y`, `dz = B.z − A.z`, `s = A.r + B.r`;
   - if `|dx| < s` and `|dy| < s` and `|dz| < s`: `d = sqrt((dx·dx + dy·dy) + dz·dz)`; if
     `pen < s − d`, `pen = s − d`.
   - The listing falls back to `0x298110` when `sqrt.s` gives a NaN. The EE has no NaN, so `c.eq.s x, x`
     is always true there, and the fallback is never taken. The port leaves it out (same for steps 4).
3. **Facing guard.** Only if `a.rec+0x30` and `b.rec+0x30` are both non-zero, and either `0 < pen` or
   `|a.E04 − b.E04| < 300`:
   - `fa = (from_int(0x400 − q(a+0xE)) · K1) · 2^-12`; `xa = a.E00 + cos(fa)·200`, `za = a.E08 + sin(fa)·200`;
   - the same for b: `xb`, `zb`;
   - `ex = xb − xa`, `ez = zb − za`; if `|ex| < 500` and `|ez| < 500`, and
     `(b.x − a.x)·ex + (b.z − a.z)·ez < 0`: `flag = 1`, and `pen = 400` if `pen < 400`.
4. If not `0 < pen`: return (the pushes stay zero).
5. **Directions.**
   - `da = sqrt(((a.E00 − a.538)² + (a.E04 − a.53C)²) + (a.E08 − a.540)²)`, and `db` the same for b.
   - `sa = 0x400 − q(a+0xE)`, `sb = 0x400 − q(b+0xE)` (ints).
   - `t = to_int(atan2f(b.E00 − a.E00, b.E08 − a.E08) · K2) & 0xFFFF`; `u = 0x400 − (t >> 4)`.
   - `e = (sa − u) & 0xFFF`, folded to `0x1000 − e` when `e ≥ 0x800`; if `e > 0x400`, `sa += 0x800`.
   - `e = (sb − (u + 0x800)) & 0xFFF`, folded the same; if `e > 0x400`, `sb += 0x800`.
   - `ga = from_int(sa) · K3`, `gb = from_int(sb) · K3`; sines and cosines of both (0x297B30 / 0x297988).
6. **Targets.** `X_a = a.E00 + cos(gb)·db`, `Z_a = a.E08 + sin(gb)·db`, `X_b = b.E00 + cos(ga)·da`,
   `Z_b = b.E08 + sin(ga)·da` (products first, then the four sums in this order).
7. **Weights.** `wa = da`, `wb = db`; if both are zero, `wa = wb = 1`. `w = wa + wb`; if `w == 0`, `w = 1`.
   `pb = (pen·wb) / w`, `pa = (pen·wa) / w`. Then `Z_a −= sin(ga)·pa`, `X_a −= cos(ga)·pa`,
   `X_b −= cos(gb)·pb`, `Z_b −= sin(gb)·pb`.
8. **Output.**
   - If `flag`: `a.push = (X_a − a.E00, a.E04 − a.E04, Z_a − a.E08)`, `b.push` the same with b. The counter
     is left alone.
   - Else: if `a+0x14C` or `b+0x14C` (s16) is non-zero, the counter is set to 0x10. If the counter is
     non-zero: `k = w·K4`, `ma = (wa + k) / w` and `mb = (wb + k) / w`, with `mb` computed first. Else
     `ma = mb = 0.5`. Then `a.push = ((X_a − a.E00)·ma, (a.E04 − a.E04)·ma, (Z_a − a.E08)·ma)` and `b.push`
     the same with `mb`. Finally, if the counter is > 0, it is decremented.

The angles in steps 3 and 5 use 4096 units per turn after `q` (**inferred**: K1·2^-12 and K3 convert them
to radians).

## 3. Verification

- `body_push_solver` and `body_push` (tools/diffharness/diff_push.cpp) run the original and the port on
  save states with randomised spheres, facings, positions, move flags and counter, and compare all RAM
  below the stack.
- Whole frames: `fight_frame_spine` with 0x1A57E0 and 0x1BF318 in the table (HANDOFF entry of
  2026-12-16).
