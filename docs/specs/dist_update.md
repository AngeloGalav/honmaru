# Fighter distance update — fn @ 0x1A4DE0

The per-frame distance pass: it publishes the tracked pair's ground distance, keeps the arena
midpoint, snaps fighters that strayed too far from that midpoint, and fills every fighter's
distance fields. No arguments, no return value used. Called from the contact phase
(`0x19A7B0`'s list, frame_spine.md §5) and from the round-action tail (`0x198DD0`, act ≥ 2).
2401 live fallback hits. Facts from the raw disassembly and interpreter runs (read 2026-12-18).

## 1. Globals and fields

| name | meaning |
| --- | --- |
| `u32@0x2A9420` / `0x2A9424` | the two tracked fighters `p0` / `p1` (`kP0`/`kP1`) |
| `f32@0x356060` | the pair's ground distance (ai.md's distance global; `0x1A4CD0` resets it) |
| `0x358090` (4 × f32) | the arena midpoint `C` = (x, 0, z, 1) |
| `f32@0x3560A4` | `0x7F7FFFFF` = FLT_MAX — the "no distance" sentinel |
| `f32@0x354CE4` | `5487.7841796875` — the "far apart" threshold |
| `f32@0x354CE8..0x354D04` | π, 2π, −π, 2π twice — the angle-wrap constants (both fighters) |
| `u32@0x357830` | `flow_state()` |
| `0x2A8BF8 == 9 && 0x357D38 == 4` | `demo_active()` |
| `f+0x00 / +0x08` | the position x/z (juggle_walls.md) |
| `f+0xE00 / +0xE08` | the root/anchor position x/z (body_push.md); all distances use these |
| `s16 f+0x42` | stance word; `== 0xB` marks a fighter for the −40.0 distance discount |
| `u32 f+0x68` | the opponent pointer |
| `u8 f+0x19D` | input source (0 = pad, 1 = CPU, transitions.md) |
| `f+0x1C4 / +0x1C8` | the adjusted distance vs `p0` / vs `p1` |
| `f+0x20C / +0x210` | the distance vs `p0` / vs `p1` |
| `f+0x1CC + 4i` | the demo fighter's distance vs fighter `i` |

Fighter `i` = `fighter_at(0) + 0xF20·i`, `i < fighter_count()` (the stride loop).

`dist(a, b)` below always means the PS2-float ground distance
`sqrt((a.x−b.x)² + (a.z−b.z)²)` at the `+0xE00/+0xE08` positions, in the original's order:
two `sub.s`, two `mul.s`, one `add.s`, one `sqrt.s` (`ee::sqrt`).

## 2. The original's order of operations

1. `n = fighter_count()`; `fighter_at(0)` is called and discarded; `s = flow_state()`.
2. `d01 = dist(p0, p1)`; store `f32@0x356060 = d01` (it is a branch delay-slot store — always).
3. When `s ∈ {4, 5, 6, 14, 15, 16}` (the `(s−4) <u 3` test plus `== 0xE/0xF/0x10`):
   - if `5487.784 < d01` **and** `!demo_active()`, snap each of `p0`, `p1` (in that order):
     when `3712.0 < dist(f, C)` — with `C` read live from `0x358090` —
     1. `θ = −atan2f(f.z − C.z, f.x − C.x)` (the `0x297EA8` wrapper);
     2. wrap: if `π < θ` then `θ −= 2π`, else if `θ < −π` then `θ += 2π`;
     3. build the `0x1D6918` Y-rotation matrix (rows `(c,0,−s,0)`, `(0,1,0,0)`, `(s,0,c,0)`,
        `(0,0,0,1)` with `(s, c) = vu0_sincos(θ)`) on the stack, then overwrite its fourth row's
        first three floats with `C` (the `0x1D5000` 12-byte copy into matrix row 3);
     4. `r = (3712.0, 0, 0, 1) · M` (the `0x1D5750` macro) — i.e. `r = C + 3712·(c, 0, −s)`;
     5. `Δ = r − f.pos` (the `0x1D4D38` quad subtract, read at `(pos & ~15)`);
     6. `f+0xE00 += Δ.x`, `f+0xE08 += Δ.z`, `f+0x00 += Δ.x`, `f+0x08 += Δ.z`.
     Then go to step 4 **without** updating the midpoint.
   - otherwise update the midpoint: `C = ((p0.x+p1.x)·0.5, 0, (p0.z+p1.z)·0.5, 1)`.
4. `adj = max(d01 − 40.0 · #{f ∈ {p0, p1} : s16 f+0x42 == 0xB}, 0)`;
   `p0+0x20C = p1+0x20C = d01`; `p0+0x1C4 = p0+0x1C8 = p1+0x1C4 = p1+0x1C8 = adj`.
5. When `demo_active()`: `q = p0`, but `p1` when `u8 p0+0x19D != 0`; `o = u32 q+0x68`;
   `q+0x20C = dist(q, o)`; when `demo_fighter(o)` (the `0x25C0F0` getter) it becomes `7424.0`.
   Then for every `i < n`: `q+0x1CC + 4i = dist(q, fighter i)`.
6. For every `i < n` (`g` = fighter `i`): `g+0x20C = g+0x1C4 = dist(p0, g)`;
   `g+0x210 = dist(p1, g)`; `g+0x1C8 = FLT_MAX`. Then, when `demo_active()` **and**
   `u8 p1+0x19D == 0`: with `u = g+0x210`, `g+0x1C4 = FLT_MAX`, `g+0x210 = g+0x20C`,
   `g+0x1C8 = u`, `g+0x20C = u` (the pad fighter reads the `p1` distances instead).

## 3. Details and limits

- The `sqrt.s` sites follow the NaN guard `c.eq.s f0, f0` + `jal 0x298110` (`sqrtf`, which also
  writes errno): only reachable when a position is NaN. The port computes `ee::sqrt` directly;
  the errno side effect of that path is not modeled (no engine flow produces NaN positions).
- The demo loop writes `q+0x1CC .. q+0x1CC+4n`; when `n ≥ 16` that range covers `+0x20C`, so the
  7424.0 override only survives when the fighter count is ≤ 15 (the diff test shrinks the count
  to cover that branch).
- The stack matrix scratch (`$sp+0x00..0x5F`) is invisible: the port builds the matrix and `Δ`
  in local values with the same `ee::` ops (`ee::add(kZero, c)` / `ee::sub(kZero, s)` rows, the
  `vec::vec_mat` madd chain, `ee::sub` lanes).
- Callees, all ported: `0x1B9DF8` fighter_count, `0x1B9E08` fighter_at, `0x1BB590` flow_state,
  `0x25C028` demo_active, `0x25C0F0` demo_fighter, `0x297EA8` atan2f, `0x1D6918`
  rot_y_transpose_write, `0x1D5000` 12-byte copy, `0x1D5750` vec_mat, `0x1D4D38` sub4.
- Port: `t4r::fight::dist_update(std::span<u8>)` (`core/fight/dist_update.cpp`), dispatch entry
  `P(0x1A4DE0, 0, none, "dist_update", …)`. It returns false — the entry declines — when a
  fighter/opponent pointer resolves outside main RAM (the original would trap there too).
