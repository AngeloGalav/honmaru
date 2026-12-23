# Stage objects: view cull and occlusion fade (J8)

Which stage instances the game draws in a frame, and how transparent. Read from the disassembly of
`fn @ 0x181108` (`0x181108..0x181E04`), its callers `0x181E08` and `0x182128`, and the helper `0x1D4988`,
with every branch and delay slot checked. Port: `core/fight/stage_fade.cpp`; diff test `stage_fade`
(`tools/diffharness/diff_stage_fade.cpp`). Found because the airport's railing (rec 994 instance 694)
is in the stage data but not in the frame the game drew (§6).

## 1. The run-time object (0xC0 bytes, one per instance)

The stage loader gives every MAPTK4 instance a run-time object. Most of the fields below are
**verified** against the practice_mode capture (779 objects, one per instance with a model). The
fields read by 0x181108:

| Off | Type | Meaning |
|---|---|---|
| +0x00..+0x3F | 4 × f32×4 | the instance's matrix rows (row 2 = the facing direction `dir`, row 3 = the position `pos`, w = 1) |
| +0x40 | f32×4 | written: `pos` in view space (`V · pos`, §2) |
| +0x50 | f32×4 | the instance's sphere centre in world space (instance +0x00 moved by the instance's world matrix; w = 1) |
| +0x60 | f32×4 | written: the centre in view space |
| +0x70 | f32 | the sphere radius (instance +0x0C) |
| +0x74 | f32 | the **fade**, 0..1 (kept between frames, §4) |
| +0x78, +0x7C | f32 | UV scroll offsets (§5) |
| +0x84 | u32 | the instance record (stage_geometry.md §1.2) |
| +0x88 | u32 | written by the callers: next object in this frame's visible list |
| +0x8C | u32 | next object in the stage's object list |
| +0x98 | u32 | must be non-zero for the object to be considered |
| +0xA4 | u8 | written: the result, 0 = not drawn, 1 = inside the view, 2 = crossing a side (the EE clips it) |
| +0xA5 | s8 | the pass the object belongs to |
| +0xA6 | s8 | 0 = disabled |

The instance record supplies the flags at +0x50 and the fade parameters at +0x54..+0x84 (§3, §4). On
the disc these are the "unknown" instance fields of stage_geometry.md §1.2.

## 2. `fn @ 0x181108(obj, pass)`

Let `I` be the instance record (`obj+0x84`) and `F` its flags (`I+0x50`). All arithmetic is PS2 single
precision. A 4×4 product `M · v` is computed per lane as
`((M0·v.x + M1·v.y) + M2·v.z) + M3·v.w` (one multiply, then three multiply-adds), where `M0..M3` are the
matrix's rows. `V` is the view matrix copy at `0x2C66A0`, and `P` is the matrix at `0x2C66E0` (view times
projection: its product's x / w is a screen x).

1. If `obj+0xA5 ≠ pass`, or `obj+0xA6 = 0`, or the word `obj+0x98 = 0`: result 0, return.
2. If `F & 0x400`: the UV scroll (§5).
3. `obj+0x60 = V · obj+0x50`, then `obj+0x40 = V · obj+0x30`.
4. **Sphere test** with `c = obj+0x60` and `r = obj+0x70`, against the block at `0x2C66A0`
   (camera.md §2):
   - If `near(+0x1D0) ≤ c.z + r` fails: 0.
   - `x = −|c.x|`, `y = −|c.y|` (a value > 0 is negated). `A = Pl1 · (x, y, c.z)` and
     `B = Pl2 · (x, y, c.z)`, each as `((a·x + b·y) + c·z)` (one multiply, then two multiply-adds), with
     `Pl1 = +0x150` and `Pl2 = +0x180`.
   - `r ≤ A` and `r ≤ B`: 1. Otherwise `A < −r`: 0. Otherwise `B < −r`: 0. Otherwise 2.
   - On 2: if `F & 2` is clear, the result is 1. If set, the test is redone in full (near check included)
     with the wide planes `+0x190` and `+0x1C0`, and its result is kept.
5. **Pass 1:** if `pass = 1`, the result becomes 0 when `fn 0x257C20(obj+0x50, f12 = obj+0x70)` returns
   non-zero. Store the result and return: pass 1 never touches the fade.
6. Result 0: store and return. The fade keeps its old value.
7. `t = 1.0`, then each of the following that applies; each step after (a) runs only while `t = 1.0`.
   `C` is the camera position (`0x1CC9780`, slot 1 +0xD0) and `T` its target (`0x1CC9790`, slot 1 +0xE0).
   - **(a) facing, `F & 0x100`:** `u = cosxz(C − T, dir)`, where `cosxz(a, b) = (a.x·b.x + a.z·b.z) /
     sqrt((a.x² + a.z²) · (b.x² + b.z²))`. The products are formed as `a.x·a.x + a.z·a.z` (one multiply,
     one multiply-add), the same for `b`, then the product of the two, its square root, the dot
     `a.x·b.x + a.z·b.z`, and the division. With `lo = I+0x58` and `hi = I+0x54`: if `hi ≤ lo`, negate `u`,
     `hi` and `lo`. Then `span = hi − lo` and `u = u − lo`; `t = u / span` if `u ≤ span`, else 1.0.
   - If the word at `0x357988` is non-zero, go straight to (f).
   - **(b) depth, `F & 0x40`:** the points `(∓h, 0, 0, 1)` with `h = I+0x84`, through `V · obj-matrix`
     (each row of the object's matrix multiplied by `V`, then the point by that product). `m` = the
     smaller of their view z's (the second, `+h`, unless the first is strictly smaller). With
     `d = I+0x7C − I+0x80`: if `d < 0`, `d = −d` and `u = −(m − I+0x80)`; else `u = m − I+0x80`.
     `t = u / d` if `u ≤ d`, else 1.0.
   - **(c) occlusion, `F & 0x20`** (replaces `t`; it does not need `t = 1.0`): see §3.
   - If `t ≠ 1.0`, go to the clamp (g).
   - **(d) near a fighter on screen, `F & 0x10`:** `pv` = row 3 of `V · obj-matrix` (the position in view
     space) and `pp` = row 3 of `P · obj-matrix`. If `pv.z < 0`, *near* is true. Otherwise, for each
     fighter entry `e` (§3): *near* is true when `|pp.x / pp.w − float(e.sx)| < I+0x70 · (near / pv.z)`.
   - **(e) depth fade:** runs when (d) found *near*, or else when `F & 8`. `z = obj+0x48 − I+0x68`. If
     `z < far` (`0x2C6874`): `u = z − I+0x64`; `u < 0` gives 0, otherwise
     `t = (u · (1 / (far − I+0x64))) · I+0x6C`, with a negative result becoming 0. If `z ≥ far`: 1.0.
   - **(f) distance, `F & 0x200`** (only while `t = 1.0`): mark *no easing*.
     `dist = sqrt(dx·dx + dy·dy + dz·dz)` for `C − pos`, accumulated in x, y, z order. With
     `lo = I+0x60`: `d = I+0x5C − lo`; if `d < 0`, `d = −d` and `u = −(dist − lo)`; else `u = dist − lo`.
     `t = u / d` if `u ≤ d`, else 1.0.
   - **(g) clamp:** `t < [0x355440]` (0.00392) gives 0; `t > 1.0` gives 1.0.
8. **Easing** (§4) writes `obj+0x74`. If the new fade is 0.0, the result becomes 0. Store the result.

## 3. The occlusion fade (`F & 0x20`)

The fighter table runs from `0x2C6890` up to the pointer at `0x2C68F0`, in 0x30-byte entries: +0x00 the
fighter's world position (w = 1), +0x10 its view-space position (+0x18 = view z), +0x20 an `s32` screen x.
In the capture it holds both fighters.

- `w = I+0x74` (half-width), `tmin = I+0x78`, `t = 1.0`.
- `cam = (C − pos)·dir` in XZ (`x·dir.x + z·dir.z`, one multiply, one multiply-add): `side = cam < 0`.
- `a` and `b` = the points `(−w, 0, 0, 1)` and `(w, 0, 0, 1)` through `P · obj-matrix`. Each one's x, y
  and z are then multiplied by `1 / its w` (w itself is kept).
- For each entry `e`, when `((e.pos − pos)·dir < 0) ≠ side` (the object stands between the camera and
  the fighter), with `ex = float(e.sx)`:
  - The object's screen span `[lo, hi]`: if `a.w ≤ 0`, `[b.x, 4096]` when `b.x < ex`, else `[0, b.x]`.
    Otherwise, if `b.w ≤ 0`, `[a.x, 4096]` when `a.x < ex`, else `[0, a.x]`. Otherwise
    `[min(a.x, b.x), max(a.x, b.x)]` (if `a.x < b.x`, then `[a.x, b.x]`, else `[b.x, a.x]`).
  - `band = (near / e.z) · 500.0`. If `lo < ex < hi`: `t1 = (band − (ex − lo)) / band` when
    `ex − lo > 0`, otherwise 1.0; `t2 = (band − (hi − ex)) / band` when `hi − ex > 0`, otherwise 1.0. Then
    `t = min(t, t1)` and `t = min(t, t2)`, each replacing only when strictly smaller.
- Finally `t = max(t, tmin)` (`tmin` replaces when `t < tmin`).

So a railing or wall between the camera and a fighter fades the closer the fighter's screen x is to the
middle of the object's screen span. 500.0 is a screen-x band scaled by `near / depth`.

## 4. The fade: easing and use

Unless *no easing* is marked by (f), or by the word at `0x2C6880` being non-zero (0 in the captures):
with `old = obj+0x74`, `step = [0x355444]` (0.1) and `low = [0x355448]` (−0.1), `diff = old − t`:
- if `step < diff`: `old − step`;
- else if `diff < low`: `old + step`;
- else `t`.

So the fade moves toward its target at 0.1 a frame. With no easing, it is `t` itself. A fade of 0.0
culls the object.

**Inferred** from stage_vertex_pipeline.md §1 (the alpha scale in the colour rows' ambient `.w`, "from
ctx+0x74"): the fade scales every vertex alpha of the instance's batches.

## 5. UV scroll (`F & 0x400`)

`k = [0x2C6884]` (1.0 in the captures). `obj+0x78 += I+0x94 · k`. If the result is < 0, add 1.0.
`obj+0x7C += I+0x98 · k`. If the result is < 0, add 1.0. Then, if `obj+0x78 > 1.0`, subtract 1.0, and if
`obj+0x7C > 1.0`, subtract 1.0. (The comparisons use the stored values; the second's `< 0` branch
reloads `+0x78`.) This is the scroll water.md §4.2 describes.

## 6. Callers and the draw list (verified on practice_mode)

- `0x181E08(root, pass, …)` walks the list `root+0x8C → obj+0x8C`, calls 0x181108 on each object, and
  appends every object with a non-zero result to the visible list (`+0x88`). Then, for each visible
  object, it calls `0x180EF0` and `0x1808E8`, which emit that instance's DMA (stage_geometry.md §1.4: REF
  tags into the model's batches for result 1; the EE-clipped strips for result 2).
- `0x182128(root, …)` does the same with pass 0, and then links the fighters (callback `0x1FF738`) and
  other objects into the same list before `0x22CA30`.
- The frame's stage chain in the capture (0x10BE70 to an END tag, 1,378 tags) holds **81 of 590 models,
  1,062 batches**. Every instance drawn by REF has result 1, and every batch of such an instance is
  referenced. The 8 result-2 instances are all flag-2 floors.
- Recomputing step 4 from the disc's instance sphere and the capture's camera gives the game's result
  byte for 747 of 761 pass-0 objects. The other 14 are fade-culled (fade 0.0): flags 0x100, 0x208 and
  0x220. Among them, instances 693–698 (the railing, `F = 0x220`, `I+0x74 = 4000`, `I+0x78 = 0.2`) lie
  between the camera and the fighters.

## 7. Port and differential test (verified)

`core/fight/stage_fade.cpp` (`stage_object_update`) implements §1–§5. The pass-1 test (0x257C20) is a hook.
The dispatch table routes 0x181108 to the port.

`diff_stage_fade` builds a synthetic camera, view block, fighter table and object, runs the original at
0x181108 and the port, and compares every byte of RAM below 0x358000 plus the result byte. For pass 1 it
replays the original's 0x257C20 result to the port. Run with
`docker/dev.sh ./build/dev/t4r_diffharness "/game/SLUS-20328 (1.00).iso" stage_fade`.

- **PASS**: 6,000 samples, 0 mismatches. Results 0/1/2 = 3,242/2,404/354; 1,140 fade-to-0; 2,912 partial
  fades; 925 pass-1 runs.
- **Mutants**: 14 hand mutants, 8 killed: the plane side, the 500 band, the screen-edge 4096, the min of
  the two depths, the wide planes, the skip-fades global, the clamp at 1.0, and `le(hi, lo)`.
  - Five survivors only swap `<` and `<=` on exact float equality. That is the near-fighter limit, the ease
    step, the ramp end, `t1 < t` (equivalent: it assigns an equal value) and the floor clamp. Random
    samples almost never reach those boundaries.
  - One survivor drops the `t < 0` clamp in (e). That clamp only fires when `I+0x6C < 0`, and then (g)
    clamps t below the floor to 0 anyway.
