# Stage floor query (J4)

`fn @ 0x189D18(point)` returns the height of the stage floor under a world point. It is used by the
launch arc (`fn @ 0x1B1550`, `move_setup.md`), the requirement ids 0xd7..0xde and 0xe5/0xe6
(`requirements.md` §3.2, §3.6) and effect 0x8a (§5.1). Earlier notes called it a "wall query". It is a
floor query: the result is a plane height (y) at the point's x–z position.

Read from the raw disassembly (`build/re/disasm.s`, `0x189D18..0x18A224`) with every branch target
computed. **Verified** by the diff test `fight_stage_floor_height` (`tools/diffharness/diff_stage.cpp`):
3000 synthetic scenes, 0 mismatches, 2026-12-04. Port: `t4r::fight::stage_floor_height`
(`core/fight/stage.cpp`).

## Inputs and globals

| Address | What |
|---|---|
| `point` | a vector `{x, y, z, w}`. The circle and inside tests load it as a quadword, so they use the 16-byte aligned address. The final plane step reads `x` (+0) and `z` (+8) through the pointer as given. Only x and z matter. |
| `u32@0x356C08` | collision off: when non-zero the routine returns 0.0 at once (`fn @ 0x2155D0` tests it, ported: `collision_off`, diff test `collision_off`; `fn @ 0x2155E0` writes it; the writer is ported: `flow_set_356c08`, diff test `flow_set_356c08`; `fn @ 0x2155C0` returns the word's address, ported: `collision_off_addr`, diff test `collision_off_addr`) |
| `0x1B3D710` | the stage collision object (`fn @ 0x213F88` returns its address; ported: `scene_ptr`, diff test `scene_ptr`). `+0x1C` = first cell |
| `0x356BE8` | the starting height, `0xFF7FFFFF` (−max float). Nothing in the program writes it |
| `0x3554D8` | `0x3A83126F` (0.001), the inside tolerance |

## Layouts

**Cell** (linked list):

| Offset | What |
|---|---|
| +0x00, +0x08 | circle centre x, z (float) |
| +0x0C | squared radius (float) |
| +0x14 | s32 polygon count |
| +0x1C | next cell (0 ends the list) |
| +0x20 | the first polygon |

**Polygon**:

| Offset | What |
|---|---|
| +0x00, +0x08, +0x0C | its own circle: centre x, z and squared radius |
| +0x10, +0x14, +0x18 | plane normal (nx, ny, nz) |
| +0x1C | u32 vertex count `n` |
| +0x20 | `n` vertices, 16 bytes each, `{x, y, z, _}` |

In a cell with several polygons, the next polygon starts right after the vertices: `poly + 0x20 + 16·n`.

## Algorithm

All arithmetic is PS2 single precision (chopped add/sub/mul, the EE divider, and multiply-add with the
product rounded first), in the order below.

1. If collision is off, return 0.0.
2. `best = −max`. For each cell of the list:
   - **Circle gate**: `dx = px − cx`, `dz = pz − cz` (subtraction in VU0, same rounding),
     `d² = dx·dx + dz·dz` (the second product through the multiply-add). Skip the cell unless
     `d² ≤ r²`.
   - Count 1: the polygon at `cell+0x20` is tested **without its own circle** (the cell's is the only
     gate).
   - Count ≤ 0: nothing. Count ≥ 2: for each of the `count` polygons, its own circle gate (same
     formula), then the polygon test.
3. **Polygon test**. With `cross(a, b, c) = |(bx − ax)·(cz − az) − (bz − az)·(cx − ax)|` (first product
   rounded, then the multiply-subtract):
   - `area = Σ cross(v[i], v[i+1], v[n−1])` for `i = 0 .. n−3`, summed in that order: a fan from the
     **last** vertex.
   - `fan = Σ cross(v[i], v[i+1], p)` for `i = 0 .. n−2`, then `+ cross(v[k], v[0], p)` with `k = n−1`
     (or `k = 0` when `n ≤ 1`).
   - Inside when `|area − fan| ≤ |area · 0.001|`. For a convex outline that means the point is inside
     or on it.
4. **Height** of an inside polygon: `d = nx·v0x + ny·v0y + nz·v0z` (one product, then two
   multiply-adds), `inv = 1 / ny`, `y = ((d − nx·px) − nz·pz) · inv`.
5. If `best < y`, then `best = y`. Return `best` once all cells are done. That is −max when no polygon
   contains the point.

## Notes

- Degenerate polygons are handled as the arithmetic falls: `n ≤ 2` gives `area = 0`, which counts as
  inside only when the fan is also 0. `ny = 0` gives an infinite reciprocal under the PS2 divider. The
  diff test covers both.
- The launch arc truncates the result to an int (`move_setup.md` step 4).

## Layer query — `fn @ 0x18A750(point, layer)` (verified)

The same cell and polygon test, over one collision layer, keeping the **lowest** height. Read from the raw
code (`0x18A750..0x18AC60`); **verified** by the diff test `fight_stage_layer_min_height` (3000 synthetic
scenes, 0 mismatches, 2026-12-05). Port: `t4r::fight::stage_layer_min_height`. Its callers are the
requirement id 0xde (layer 5), `fn @ 0x1B8C18` and `fn @ 0x218670`.

- Collision off (`u32@0x356C08 ≠ 0`): return the start value at once.
- Start value `f32@0x356BF0` = `0x7F7FFFFF` (+max float; only read in the program).
- Layer table: `fn @ 0x213F98(layer)` returns `0x1B3D770 + 8·layer`, a `{s32 count, u32 cells}` pair;
  `cells` is an array of `count` cell pointers (not the floor's linked list). `count ≤ 0`: no cells.
- Each cell: the circle gate, then count 1 / count ≥ 2 exactly as in the floor query; count ≤ 0 skips.
- Inside tolerance `f32@0x3554E0` = 0.001 (the same value as the floor's).
- Height as in the floor query; keep it when `y < best`.
