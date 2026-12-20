# Camera height clamp family — `0x21D118`, `0x21D2B8`, `0x21DDA8`

The camera director (`0x216928`, `docs/specs/camera_director.md`) calls `0x21DDA8(0x2CA540, sp)`
after copying the camera slot quad to `sp`: it clamps the quad's **y** (`[quad+4]`) between the
stage floor and ceiling. The shot selector `0x2172E0` and `0x21AE20`/`0x21B4B8`/`0x21F858` call
it the same way. Facts from the interpreter and the raw disassembly
(`build/dis_21DDA8.txt`), 2026-12-20.

Shared arguments: `tbl = a0` (the camera table `0x2CA540`; it is **dead** — every callee that
receives it overwrites it before use), `quad = a1` (x at `+0`, y at `+4`, z at `+8`).

Shared gate: `collision_off_addr()` = `0x356C08` (`0x2155C0`); the ground-state code
`flow_get_357d5c()` = `u32@0x357D5C` (`0x197A98`). Both callees below switch on it with an
18-entry jump table (`0x317BF0` / `0x317C40`); `v >= 0x12` takes the default.

## 1. `0x21D118(tbl, quad) -> f0` — the floor height

```
if u32@0x356C08 == 1: return 0.0            // beq on the flag word itself
v = u32@0x357D5C
if v >= 0x12: return 0.0
switch v (table 0x317BF0):
  0:  f32@0x355754   (4481.0)
  1:  stage_max_height_floor_1_4(quad)      // raw height, no clamp
  2:  max(stage_max_height_floor_1_4(quad), 400.0)      // c.lt.s + bc1tl mov
  3:  max(stage_max_height_floor_1_4(quad), 400.0) + 500.0
  4:  f32@0x355758   (471.0)
  5:  f32@0x35575C   (487.0)
  6:  flow_curve_lookup(0x318540, 0x318558, 5, f32@[quad+0])
        x = [-4810, -3500, -2000, 2000, 4810] → y = [1375, 1075, 500, 500, 1375]
  7:  max(stage_max_height_floor_1_4(quad), 4100.0)     // f1 = f32@0x355760
  8:  232.0          (lui 0x4368)
  9:  178.0          (lui 0x4332)
 10:  flow_curve_lookup(0x356C88, 0x356C90, 2, f32@[quad+8])
        x = [6000, 16720] → y = [700, 0]               (gp − 0x5EE8 / − 0x5EE0)
 11:  177.5          (lui 0x4331)
 12..17: stage_max_height_floor_1_4(quad)               // raw height
```
The `max` is the `c.lt.s`/`bc1tl` form: NaN keeps the queried height. The gp floats are read
from RAM at run time, not baked.

## 2. `0x21D2B8(tbl, quad) -> f0` — the ceiling height

```
if u32@0x356C08 == 1: return f32@0x356C54   (+max: the beq lands on the lwc1 at 0x21D3B8)
v = u32@0x357D5C
if v >= 0x12: return 0.0                     (the beqz lands on mov.s f0, f20 at 0x21D3BC)
switch v (table 0x317C40):
  0:  f32@0x355764   (8549.0)
  2:  if 0x21D118(tbl, quad) < 784.0: f32@0x355768 (4500.0)   // c.lt.s f0,f1; bc1f else
      else stage_min_height_56(quad)
  3, 5:  stage_min_height_56(quad)
  4:  f32@0x35576C   (4481.0)
  6:  f32@0x355770   (5375.0)
  7:  f32@0x355774   (7085.0)
  8:  f32@0x355778   (2958.0)
 10:  flow_curve_lookup(0x356C78, 0x356C80, 2, f32@[quad+8])
        x = [4750, 12000] → y = [6200, 5500]          (gp − 0x5EF8 / − 0x5EF0)
  1, 9, 11..17, default: f32@0x356C54   (+max)
```

## 3. `0x21DDA8(tbl, quad)` — the clamp (frame 0x30)

```
x = 0x21D2B8(tbl, quad)
if f32@(0x356C5C) != x:                      // c.eq.s + bc1t: +max sentinel skips
    y = x − 200.0                            // lui 0x4348 = 200.0
    if y < f32@[quad+4]: f32@[quad+4] = y    // c.lt.s y,[quad+4]; bc1tl swc1
z = 0x21D118(tbl, quad)
if f32@(0x356C60) != z:                      // −max sentinel skips
    w = z + 200.0
    if f32@[quad+4] < w: f32@[quad+4] = w    // [quad+4] re-read after the first clamp
```
So the camera y stays within `[floor + 200, ceiling − 200]`. The sentinels are read from RAM
(`0x356C5C` = +max, `0x356C60` = −max in the shipped data). No return value is used.

## Callees (all already ported)

| Addr | Port | Role |
| --- | --- | --- |
| `0x2155C0` | `collision_off_addr()` | the flag address `0x356C08` |
| `0x197A98` | `flow_get_357d5c()` | ground-state code `u32@0x357D5C` |
| `0x2185D0` | `stage_max_height_floor_1_4(quad)` | floor height at the quad |
| `0x218670` | `stage_min_height_56(quad)` | ceiling height at the quad |
| `0x21CE48` | `flow_curve_lookup(A, B, n, x)` | piecewise-linear curve |
