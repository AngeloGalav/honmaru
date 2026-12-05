# Juggles, walls and ring-out (J4, job 8)

How a fighter's body meets the stage: the root-motion step, the body-against-stage collision (floor,
walls, ceilings), and the airborne (juggle) handling. Facts read from the raw disassembly
(`build/re/disasm.s`) with every branch target computed; each section says what is **verified** (diff
test or a traced run) and what is **inferred**.

## 1. Where it runs (verified, traced)

Traced with a whole game frame from a mid-fight memory image (`--load build/mid_fight_mem.bin@0 --call
1969F8 … --watch <P0+0xE00>`, `docs/dev/DIFF_HARNESS.md`): the only writes to P0's position word
`+0xE00` in a frame come from `fn @ 0x1833D0`, with the call stack

`0x1DEB40` (mode 4) → `0x1DFE80` → `0x19AA48` (fight frame) → `0x19A460` (movement phase) →
`0x197EE0` → `0x1833D0(fighter)`.

`fn @ 0x197EE0(flag)` (the movement phase's last fighter step, also called by `0x198DD0` with 1):

1. `0x2075F8()`. For P0 then P1: when the flag is set or `0x215E60(0x40, side)` is non-zero,
   `0x1833D0(fighter)`.
2. Replay hooks on `0x2DFBB8` (only when `u32@0x2DFBBC == 0x2DFC18`), `0x1A6270()` unless
   `0x1A8F70()`, `0x1B8C88(P0, P1)` unless `0x1A8F70()`, `0x1B9398(P0, P1)`, more replay hooks.
3. For P0 then P1 (same gate): `0x182B08(f)`, `0x193800(f+0xF08, f+0x660)`.

**`fn @ 0x1833D0(f)`, the root-motion step** (inferred roles, verified order):

1. Samples the current motion (`0x207B80`, `0x182820`, `0x1847D0` into `0x2DBA30`, `0x182CC8`), copies
   the root translation to `f+0x24..0x38` and `f+0x6C..0x74`, the root yaw through `0x1852E0`,
   `0x1844D8`, `0x251940` to `f+0x20`. `f+0xDC0` counts down to 0 unless `0x1A8F70()`.
2. When `f+0x198` is set, a second sample for the turn (`f+0xCC` scaled by `0x3980_0000`).
3. The new position: `f+0x0/+0x8` from `f+0xE00/+0xE08` minus the rotated root offset, then
   `f+0xE00 = f+0x0`, `f+0xE04 = f+0x4`, `f+0xE08 = f+0x8` (through `f+0xDD0+0x30..0x38`), plus the
   motion's per-frame delta rotated by the facing `f+0xE`/`f+0x7E`; `f+0x181 == 2` adds the vertical
   delta.
4. `f+0xE74` and `f+0xE90 > 0`: a scaled push `f+0xE7C..E84 · (f+0xE98 / f+0xE90)` (flag `0x8000000`
   in the move record's `+0x28` clears it); with that flag, `f+0xE64 = f+0x4 − floor(f+0x0)`.
5. `0x183170(f)`.

**`fn @ 0x183170(f)`**: evaluates the skeleton (22 bones of 0x90 bytes at `skel+0x18C`, `0x182D28`,
`0x18D9E0`, `0x183B88`, `0x1842F8`, `0x2586A8`, the `f+0xE74` blend with `0x1D4DD8`…), then
`0x1D5990` per bone unless `0x1A8F70()`, then `0x18B5E8(f)`, `0x1B8798(f)` unless `0x1A8F70()`,
and **`0x187808(f)`, the body-against-stage collision** (7.9 KB; it calls the floor query 13 times,
`0x18A228` and `0x18AC68` twice each, `0x1873B8` six times, `0x186D78` four times). Then replay and
`0x251E30(side, skeleton)`.

The `0x182000–0x18C000` code is therefore the fighter body and stage module, not a camera.

## 2. Stage queries used by the collision

The floor query `0x189D18` and the layer query `0x18A750` are in `stage_floor.md`.

### 2.1 `fn @ 0x18A228(point, layer)`: highest surface of a layer (verified)

The walk of `0x18A750` (the cells of layer `n` from `0x213F98(n)`, the circle gates, count 1 / ≥ 2,
the 0.1 % fan-area test and the plane height), keeping the **highest** height.

- Start value: `f32@0x356BEC` (−max float), read on every call before the collision test.
- Collision off (`u32@0x356C08 ≠ 0`): return 0.0.
- Tolerance `f32@0x3554DC` = 0.001.

Port `t4r::fight::stage_layer_max_height`; diff test `fight_stage_layer_max_height` (3000 synthetic
layers, 0 mismatches, 2026-12-05).

### 2.2 `fn @ 0x18AC68(out, point, mask)`: highest or lowest surface of the masked objects (verified)

Walks the collision objects of the list at `u32@0x3579D8` (getter `0x213F80`): `+0x30` s32 count,
`+0x34` the first object. An object is laid out like a floor cell except that `+0x10` holds its
**flags** and `+0x18` its **byte size** (the next object is `object + size`).

1. `high = f32@0x356BF8` (−max), `low = f32@0x356BF4` (+max), both flag words 0.
2. Collision off: `u32@out = 0` when `out ≠ 0`; then `mask & 0x1B001` → return 0.0; `mask & 0x4002` →
   return `low`; otherwise the walk below runs anyway.
3. For each object whose `flags & mask ≠ 0` and whose circle contains the point: count 1 → the polygon
   at `+0x20` without its own circle; count ≥ 2 → each polygon with its own circle; count ≤ 0 →
   nothing. For each polygon that contains the point, with height h: `h > high` → `high = h`, high
   flags = the object's flags; then (independently) `h < low` → `low = h`, low flags = the object's
   flags.
4. `mask & 0x1B001` → `u32@out = high flags` (when `out ≠ 0`), return `high`; else `u32@out = low
   flags`, return `low`.

The flag bits the setup sorts objects by (`0x213FB0`): `0x1`, `0x1000`, `0x2000`, `0x8000`, `0x10000`,
`0x2`, `0x4000` (seven layer lists at `0x1B3D770`). Their meanings (floor, wall, ceiling…) are
**unknown** yet.

Port `t4r::fight::stage_object_height`; diff test `fight_stage_object_height` (4000 synthetic object
lists, height and `out` checked, 0 mismatches, 2026-12-05; the mask constants and the flag bookkeeping
were mutation-checked).

## 3. The bone step `fn @ 0x1873B8(P, A, B, side, bone, flag, f12 = r)` (verified)

One bone's floor and ceiling handling inside the body collision. P, A and B are 16-byte vectors (B may
be 0; the callers pass bone points), `side` 0/1, `bone` 0..6, r a height offset. Port
`t4r::fight::body_bone_step` (`src/fight/body.cpp`); diff test `fight_body_bone_step` (6000 synthetic
stages and states, return value, P, A, B and the whole state area `0x1CE6600..0x1CE6F00` compared,
0 mismatches, 2026-12-05; seven mutations caught).

**State.** S = `0x1CE6630 + 0x310·side + 0x70·bone` (a push vector at S+0x00, a second at S+0x10, the
held point x/z at S+0x40/+0x48, the held floor heights S+0x44 (under A) and S+0x4C (under B), the held
ceiling reference S+0x60, an offset at S+0x50). R = `0x1CE6DA0 + 0x54·side + 0xC·bone` = {flags of the
object found, floor height, ceiling height}. The near-floor mask `u32@(0x1CE6D60 + 16·side)` and the
near-ceiling masks `u32@(0x1CE6D80 + 16·side)` (+4: the previous frame's) have one bit per bone. The
hold distance² `f32@0x357408` and the hold tolerance `f32@0x357404` are set by `0x187808`.

Vector helpers (VU0 macro, each lane rounded like the FPU): `0x1D4CF8` add xyzw, `0x1D4D18` add xyz
(w from the first operand), `0x1D4D38` sub xyzw, `0x1D4DB8` scale xyzw, `0x1D4F78` dot xyz
(x·x', then multiply-adds).

1. Q = P with xyz + S+0x50; Q0 = Q; Q = Q + S (xyzw). A' = A + S, B' = B + S (when B ≠ 0).
2. flag == 0: S+0x10 = S · (−0.3), S = S + S+0x10.
3. Floor under A': h = `0x18AC68(R, A', 1)` (R+0 = the object's flags), R+4 = h, f = h + r.
   With D = Q − S+0x40 and `D.x² + D.z² < hold distance²` (two products, one add) the bone is
   **held**: when `|f − S+0x44| > tolerance`, f = S+0x44 and nothing is stored. Otherwise S+0x40 = Q.x,
   S+0x48 = Q.z, S+0x44 = f.
4. `A'.y < f + 28` → near-floor bit. `A'.y < f`: d = f − A'.y; Q.y += d; B'.y += d (B ≠ 0); A'.y += d;
   S+0x14 = 0; S = (Q − Q0) · 0.4.
5. B ≠ 0: g = floor(B') + r (`0x189D18`). Held and `|g − S+0x44| > tolerance` (S+0x44, not S+0x4C) →
   g = S+0x4C; else S+0x4C = g. `B'.y < g + 28` → near-floor bit. `B'.y < g`: d = g − B'.y,
   S+0x14 = 0, A'.y += d, Q.y += d, S = (Q − Q0) · 0.4.
6. R+0 has 0x400 (the object is a ceiling-checked one): unless held with `|P.y − S+0x60| ≤ tolerance`,
   S+0x60 = P.y, c = `0x18A228(A', 1)`, R+8 = c, `A'.y < c + r` → near-ceiling bit. Held within the
   tolerance: the near-ceiling bit is copied from the previous frame's mask (word +4).
7. When `|P − Q|² < 1.0` return 0; else P = Q (16 bytes) and return 1.

## 4. Two-bone IK `fn @ 0x186D78(X, M, N, T, flag, f12 = a, f13 = b)` (verified)

Bends a two-bone limb so the end reaches T. X, M and N are 4×4 row matrices (rows 0..2 the axes,
row 3 the origin): the parent, the upper and the lower bone. a and b are the bone lengths. The four
callers in `0x187808`/`0x18BF5C` read them from the per-character table `0x2D8270` (0x14 bytes per
character: legs at +0/+4, arms at +8/+0xC). `flag` picks the bend side (1 for the legs' first pair of
calls, 0 for the second). There is no return value. Port `t4r::fight::body_two_bone_ik`; diff test
`fight_body_two_bone_ik` (8000 random frames and targets, X/M/N/T compared, 0 mismatches, 2026-12-05).
Eight mutations were run and five caught. The three that survived are equivalent on reachable inputs,
as noted below.

Matrix helpers: `0x1D59D8` sets identity. `0x1D57C0(dst, B, A)` gives `dst row i = Σk A[i][k] · B row k`;
each product is rounded, then accumulated with multiply-adds, and all eight rows are read before any is
written. `0x186CB8(out, X, T)` puts the target in X's frame: t = T − X3,
`out.k = (t.x·Xk.x + t.y·Xk.y) + t.z·Xk.z`, `out.w = 1`. The ε is `f32@0x355B34`/`0x355B38` = 1e-5.

1. L = `0x186CB8(X, T)`. θ = `atan2f(−N[0].y, N[0].x)`. Δ = a² − b².
   W = M1 · (b·sin θ) and V = M0 · (b·cos θ + a) − W, all four lanes (cosf is called first).
2. The start frame R (identity first):
   - when V·V < ε: flag ? (R0 = M1, R1 = −M0) : (R0 = −M1, R1 = M0);
   - otherwise R0 = V with xyz · (1/√(V·V)) (w kept), and R1.xyz = M2 × R0 (w 0).
   - R2 = M2. R3 = (0,0,0,1).
3. D = L − M3, d² = D·D.
   - **d² < ε:** M rows 0..2 = R0..R2, N rows 0..2 = R0..R2, dist = 0.
   - **Otherwise** dist = √d². Dn = D·(1/dist). C = R0 × Dn: xyz from the products, **w = W.w** (the slot
     still holds W).
     - C·C < ε: M rows 0..2 = R0..R2.
     - Otherwise: s = √(C·C), c = R0·Dn, Cn = C·(1/s) (all four lanes), E = Cn·(1 − c). The axis-angle
       matrix Rot has rows:
       - row 0: (Cx·Ex + c, Cx·Ey + Cz·s, Cz·Ex − Cy·s, **Cn.w**);
       - row 1: (Cx·Ey − Cz·s, Cy·Ey + c, Cy·Ez + Cx·s, 0);
       - row 2: (Cz·Ex + Cy·s, Cy·Ez − Cx·s, Cz·Ez + c, 0);
       - row 3: M3.

       Row 0's w comes from `0x1D4D98`, which multiplies only x, y and z of a stored copy of Cn. Then
       M = R · Rot (all four rows).
     - Both branches: N rows 0..2 = identity (row 3 is kept).
4. a + b ≤ dist: done. dist ≤ |a − b|: N rows 0 and 1 are negated (all four lanes); done.
5. Upper bend: cα = (d² + Δ) / (2dist · a).
   - cα > 1: (1, 0).
   - cα < −1: (−1, 0).
   - Otherwise sα = √(1 − cα²).

   flag negates sα. M = Zα · M, with Zα = rows (cα, sα, 0, 0), (−sα, cα, 0, 0), then identity.
6. Lower bend: cβ = (d² − Δ) / (2dist · b).
   - cβ > 1: (1, 0).
   - Otherwise, **when the stack word left by step 3 is < −1** (that word is c, or C.y when C·C < ε):
     (−1, 0). The original tests that stale word, not cβ. Past step 4 neither value can be below −1,
     so this branch is dead in practice, and the mutation that tests cβ instead is not detected
     (inferred equivalent).
   - Otherwise sβ = √(1 − cβ²) (√ of |x|).

   flag negates sβ. With s' = sα·cβ + cα·sβ and c' = cα·cβ − sα·sβ, N = Zβ · N, where Zβ = rows
   (c', −s', 0, 0), (s', c', 0, 0), then identity.

## 5. Walls: where the push comes from (verified map, port in progress)

The body collision of §1 handles floors and ceilings per bone. **Walls** are a separate system:

- `fn @ 0x1B8798(f)`, called from `0x183170` after the skeleton, is the **wall push solver**. It takes six
  body points: the bones `{0, 0x14, 0x10, 0xC, 8, 3}` from `u32[6]@0x2AFD40`, each at `node + 0x70` of the
  0x90-byte bone nodes. Their radii are `f32[6]@0x2AFD58` = 150 (225 for the last).
  `0x1B8450(f, p, out, i, radius)` pushes each point out of the wall objects, and every point is moved by
  each push. This repeats until no point is pushed, at most 100 times. The final points are stored at
  `f+0x5B0 + 16·i`, and the push of point 0 at `f+0x650` (y and w zeroed). When a push happened,
  `f+0x14C ≠ 0` and `f+0x9C ≠ 1` set `f+0x168 = 1`. With stage mode `u32@0x2A8BF8 == 7` and `0x1AD788()`
  non-zero, the whole step is skipped.
- `0x1B8450` walks the wall world at `0x2C5600`: object pointers from `0x2C5600` up to `u32@0x2C5DF8`.
  Each object's `+0x40` is its type, from the 11-entry jump table `0x30B690`, and only types 3 and 9
  have walls; the segment list is at `+0x44`, in 0x50-byte records. Each record goes through
  `0x1B7BB0(f, record, out, i)`, with the hit hooks `0x1B7838`/`0x1B7B58` and the candidate filter
  `0x1952B0`. The step also updates `f+0x290` from `f+0x294/+0x296` when `f+0x292 ≥ 2`.
- `fn @ 0x1B8C88(P0, P1)` (in `0x197EE0`) applies `f+0x650` to the fighter's anchor `+0xE00/+0xE08` and
  position `+0x0/+0x8`, sharing it between linked fighters.

### 5.1 `fn @ 0x1B9398(P0, P1)`: the layer-5 height clamp (verified)

Runs in `0x197EE0` after `0x1B8C88`. Port `t4r::fight::body_layer_clamp`; diff test
`fight_body_layer_clamp` (4000, both fighters and `0x2AF5A8` compared, 0 mismatches, 2026-12-05).

1. linked = (`P0+0x14C ≠ 0` or `P1+0x14C ≠ 0`) and `P0+0x188 ≠ 0` and `P1+0x188 ≠ 0` (s16, u8, u8).
2. For P0 then P1, `0x1B8C18(f)`: c = `0x18A750(f+0xE00, 5)` (the lowest layer-5 surface). When
   `c < f+0xE04`: `0x1AC4F0(f)`, which sets `u32@0x2AF5A8 = 120` when `f+0x4C == 0`, `f+0x19D == 1` and
   `u32@0x2A8BF8 == 7`; then `f+0x654 = c − f+0xE04`. Otherwise `f+0x654` keeps its old value.
3. linked: m = the smaller `+0x654` (P1's on a tie), and both `+0xE04 += m`; otherwise each
   `+0xE04 += its own +0x654`.

### 5.2 `fn @ 0x1B7BB0(f, wall, out, i)`: one body point against one wall quad (verified)

`wall` is a 0x50-byte record: four corners (16 bytes each) and a normal n at +0x40. `out` holds body
point i (16 bytes). Last frame's point is `f+0x5B0+16i`, and the radius is r = `f32[i]@0x2AFD58`. It
returns 1 when the point was pushed, else 0. Port `t4r::fight::wall_segment_push`; diff test
`fight_wall_segment_push` (8000 random vertical quads, with the fighter's yaw and the wall-hit lists
aimed at the boundaries; `out`, the whole fighter and the return value compared; 0 mismatches,
2026-12-05). Fifteen mutations were run: thirteen caught, two equivalent.

Helpers:

- `0x1D4E90` normalises xyz: the FPU accumulator sum x·x + y·y + z·z, then `rsqrt(1, ·)`, xyz times it,
  w = 0.
- `0x1B73F8(out, n, k, p)` projects p onto the plane (n, k) along n. With
  t = (−n·p) − (−n·k), each written as a negated first product minus the other two, and
  nn = (nx² + ny²) + nz², it gives `out = t·n/nn + p` and w = 1.
- `0x1B7678(out, n, k, q, p)` intersects a line with the plane. D = q − p. **n is normalised in
  place**, then D is normalised. With nd = n·D: when nd = 0 it falls back to the projection of q;
  otherwise t = −(n·q + (−n·k)) / nd and `out = t·D + q` (w = 1).
- `0x1D6918(dst, a)` builds the Y rotation (0+c, 0, 0−s, 0), (0, 1, 0, 0), (0+s, 0, 0+c, 0), (0, 0, 0, 1),
  with (s, c) = `0x1D4C60(a)`.
- `0x1D5750(dst, m, v)` is v times m (multiply-adds).
- `0x1B74F8(E, n, x)` is the inside test. a = atan2f(n.z, n.x) − π/2, wrapped once by 2π into
  [−π, π]. The four corners E and the point x are rotated by `0x1D6918(a)`. For each edge (k, k+1 mod 4):
  `(Ek.x − Ek1.x)·(x.y − Ek1.y) − (Ek.y − Ek1.y)·(x.x − Ek1.x) < 0` → outside (0). Otherwise inside (1).
- "Units" turn an angle into 1/65535ths of a turn: wrap once by 2π into [−π, π], add 2π when negative,
  then `trunc(a · 65535 / 2π)`.

Steps:

1. P = *out and Q = last frame's point, both with y = 100. N = normalise(−n.x, 0, −n.z). The corners
   are moved by o = N·(−r), with w = 0: K0..K3.
2. d1 = N·(K0 − P) and d2 = N·(K0 − Q), both with y = 0. Unless d1·d2 ≤ 0 and d1 ≤ 0, return 0.
3. M = normalise(Q − P). X = N·M = 0 ? project(N, K0, P) : intersect(N, K0, Q, P), the latter
   renormalising N.
4. The x-z box of the original corners starts from `f32@0x3560D8` (+max) and `f32@0x3560DC` (−max);
   its centre c = (max + min)·0.5. Then Ek = Kk + r·normalise(corner_k.x − c.x, 0, corner_k.z − c.z).
   Unless inside(E, N, X), return 0.
5. X = project(N, K0, P) − N, i.e. N's xyz is negated and added, so it now holds the wall's facing
   normal n̂.
6. Angles:
   - yaw = units(`f+0x20`) and wall = units(atan2f(n̂.z, n̂.x)).
   - side = (−s16(yaw) − s16(wall) − 0x2000) mod 0xFFFF (`0x29C040`, the 64-bit modulo), plus 0xFFFF
     when negative.
   - A = s16(units(atan2f(−n̂.z, n̂.x)) + 0x4000), the wall's angle.
   - The facing reference is ref = `u16 f+0x2B4` − 0x8000 when `f+0x152 == 0`, `f+0x14C ≠ 0` or
     `u8 f+0x170 == 10`; otherwise ref = units(`f+0x20`) − 0x8000.
   - facing = s16(ref − A), with ~facing when negative (taken as u16).
7. Unless the anchor moved by the same push, `f+0xE00 + (X − P)` with w = 1, is inside(E, n̂ with x and z
   negated back, ·), facing = 0xFFFF.
8. **Wall hit** when facing < 0x2390:
   - The angle list `f+0x294` (s16) with count `s16 f+0x292`: if no entry equals A, append it and add
     one to the count; a count that reaches 2 or more is set back to 1.
   - The side flags OR'd into `u8 f+0x280+i`. Each test treats side − k as an unsigned 64-bit value:
     - 1: (side − 0x4390) > 0xB8DF;
     - 2: (side − 0x3C71) < 0x471F;
     - 4: (side − 0x7C71) < 0x471F;
     - 8: (side − 0x390) > 0xB8E0.
   - The strength w = 1 − facing/9104 + 0.3, capped at 1. `f+0x208` = max(`f+0x208`, w), the old value
     kept on a tie. When the result equals w, `f+0x290 = A`.
9. `*out = X`; return 1.

### 5.3 `fn @ 0x1B8450(f, p, out, i, f12 = r)`: one body point against the wall world (verified)

Port `t4r::fight::wall_point_push`, with `0x1B7B58` inlined. The broad phase `0x1952B0` and the wall-hit
reaction `0x1B7838` go through `WallHooks`. Diff test `fight_wall_point_push`: 6000 synthetic wall
worlds of 0–4 objects (types 3, 9 and others, 0–3 quads each), both outside calls stubbed and logged on
both sides; `out`, the fighter, the log and the list end compared; 0 mismatches, 2026-12-05. Nine
mutations caught.

1. `*out = *p`. With prev = `f+0x5B0+16i` and v = prev − p: dist = √(v.x² + v.z²), and the query
   radius is ρ = dist + r·0.5, or r when that is smaller.
2. The broad phase `0x1952B0(0, q)`, where q is a matrix whose translation is the midpoint
   ((prev.x + p.x)·0.5, 0, (prev.z + p.z)·0.5) and with `q+0x40` = ρ and `q+0x70` = 2:
   - It empties the list at `0x2C5600`: count `u32@0x2C5E14` = 0, end `u32@0x2C5DF8` = `0x2C5600`, and
     stores the midpoint at `0x2C5E00`.
   - It calls handler 2 of the table at `0x2C5040` (`0x1962A0`, a grid query over the scene of
     `0x2C6E88`).
   - `0x1951C8` then walks the scene's objects (`+0x3C` count, `+0x40` array, 0x80 bytes each). It adds
     each object with bit 1 of `+0x5C` whose x-z circle (`+0x60`/`+0x68`, radius `+0x6C`) meets the
     query circle: `√(dx² + dz²) − radius − ρ ≤ 0`.
   - Adding is done by `0x206618`: no duplicates, at most 255 entries, 8 bytes per entry,
     `object+0x54` = its slot.

   This part is **not ported yet**.
3. Up to 100 passes; a pass that moves nothing ends the loop. Each pass walks the list from
   `0x2C5600` to the end pointer, 8 bytes per entry, taking the first word as the object. Of the
   object's type `+0x40` (jump table `0x30B690`), only types 3 and 9 hold walls:
   - type 3: list = `+0x44`, s32 count at list+0x10, quads from list+0x20;
   - type 9: count at list+0, quads from list+0x10.

   Each quad (0x50 bytes) goes through `0x1B7BB0(f, quad, out, i)`. When any quad of the object pushed,
   the object's `+0x58` hook is non-zero and `hook+0x6C ≠ 0`, the step calls `0x1B7838(f, hook)` and then
   `0x1B7B58(f)`. `0x1B7B58` computes s = max(trunc(s16 `f+0x152` · 1.5), u16 `f+0x166`) (signed);
   when s ≠ 0, `f+0x277 = 1` if `f+0x194` was 0, and then `f+0x194 = 1`.
4. The wall angle `f+0x290`:
   - `s16 f+0x292 < 2`: it is `f+0x294`.
   - Otherwise, with a = `f+0x294`, b = `f+0x296`, ab = u16(a − b) and ba = u16(b − a): ab < ba → a − ab/2,
     else b − ba/2 (u16, so a tie goes to b).
5. It returns 1 when any pass moved the point.

### 5.4 `fn @ 0x1B8798(f)`: the body's wall push (verified)

Port `t4r::fight::body_wall_push`, with `0x1B9478` and `0x1AD788` inlined. Diff test `fight_body_wall_push`:
3000 synthetic skeletons and wall worlds, outside calls stubbed as in §5.3, the fighter and the call log
compared, 0 mismatches, 2026-12-05. Five mutations caught.

1. `0x1B9478(f)` clears this frame's wall-hit fields: `f+0x292` (u16), `f+0x208` (f32), the six bytes
   `f+0x280..0x285`, and `f+0x277`.
2. The six points: bone k = `u32@(0x2AFD40 + 4k)`, point = the quad at `skel + 0x90·bone + 0x70` with
   `skel = *(*(f+0xF08) + 0x18C)`. A copy of the starting points is kept.
3. Stage mode `u32@0x2A8BF8 == 7` with `0x1AD788()` true ends here: `f+0x5B0` and `f+0x650` are left
   as they were. `0x1AD788()` is (`u32@0x2AE618 ≠ 0` and `u32@0x2AE61C == 0`) or `u32@0x2AF140 ≠ 0`.
4. Up to 100 passes, each over the points k = 0..5:
   - out = `0x1B8450(f, point k, ·, k, f32@(0x2AFD58 + 4k))`;
   - d = out − point k, with y = w = 0;
   - **all six points** += d, the pushed one included.

   A pass where no call returned 1 ends the loop.
5. When any call returned 1: `f+0x168 = 1` if `s16 f+0x14C ≠ 0` and `s16 f+0x9C ≠ 1`; the push is
   point 0 − its start. Otherwise the push is 0.
6. `f+0x5B0 + 16k` = the six points. `f+0x650` = the push with y = w = 0; that is the x-z wall push that
   `0x1B8C88` applies.

### 5.5 `fn @ 0x1B8C88(P0, P1)`: applying the wall push (verified)

Runs in `0x197EE0` before the layer clamp (§5.1). Port `t4r::fight::body_apply_wall_push`; diff test
`fight_body_apply_wall_push`: 6000 cases with three fighter slots, demo on and off, equal-length pushes
and −0 heights; fighters and the low page compared; 0 mismatches, 2026-12-05. Eight mutations caught.

- **linked(a, b)** = ((`a+0x14C ≠ 0` or `b+0x14C ≠ 0`) and `a+0x188 ≠ 0` and `b+0x188 ≠ 0`) or
  `a+0x193 ≠ 0` or `b+0x193 ≠ 0`.
- **Move f by v** adds v to the anchor `f+0xE00` (all four lanes) and to the position (`f+0x0..0x8`,
  w 0), storing only the position's x and z.
- **Own push of f**: v = `f+0x650` with w = 0; move f by v, then put `f+0xE04` back as it was.

1. The list is (P0, P1, 0) with count 2, and l = linked(P0, P1).
2. In a demo (`0x25C028`, i.e. mode 9 with sub-state 4) where P0 or P1 has `+0x19D == 0`, the first
   such fighter a pairs with its opponent pointer, partner = `a+0x68`; o is the other main fighter.
   Then l = linked(a, partner). When l holds, the list is (a, partner, o). Either way the count is 1
   when partner ≠ o, else 2.
3. Not linked: own push of list[0], then of list[1]. Done.
4. Linked:
   - Both pushes are taken with y = w = 0, and their x-z lengths √(x² + z²) compared. The longer one
     moves the first *count* fighters of the list (list[1]'s push on a tie), without restoring the
     height.
   - Then, if `0x25C028()` is still true, own push of list[2]. That slot is 0 when the demo did not
     rewrite the list, and the original then reads and writes the fighter fields at address 0.

### 5.6 The broad phase `fn @ 0x1952B0(0, q)` (map, verified by reading; not ported)

The list it builds decides **which** quads §5.3 tests and **in which order**. Pushes are applied one
after another, so the order matters for exactness.

- It empties the list at `0x2C5600` (sets the end and the count) and saves q's translation at
  `0x2C5E00`.
- Scene 0 = `*(0x2C6E88 + 8)`. It copies the scene's matrix, appends q, and calls the grid handler
  `0x2C5040[q+0x70]`, which the wall step sets to 2: `0x1962A0(scene+0x44 object, ·)`.
- **`0x1962A0`, the grid query:**
  - It moves the query into the grid's frame with the inverse `0x1D58F0` and `0x1D5750`.
  - Grid header: `+0` columns, `+4` rows, `+8` cell size.
  - It turns the query box (centre ± radius) into a cell range clamped to the grid. For each cell it
    runs `0x193F50` (cell square against circle) and walks the cell's linked object list
    (0x1C-byte cells from `grid + 0xC`), calling `0x195130(object, q)` for each.
- **`0x195130`** dispatches on the object's type `+0x40` through the table `0x2C5058`:
  - types 2, 3 and 9 (`0x194FA0`, `0x195010`, `0x194FD8`) add the object when bit 1 of `+0x5C` is set;
  - type 4 (`0x195048`) walks a child list recursively;
  - type 5 (`0x1950C0`) is a nested grid, dispatched through `0x2C5040` again;
  - type 6 (`0x1950F8`) adds with `0x206688`.
- **`0x206618`** appends without duplicates, up to 255 entries. Each entry is 8 bytes, and
  `object+0x54` = its slot.
- **`0x1951C8`** then walks scene 0's own objects (`+0x3C` count, `+0x40` array, 0x80 bytes each).
  It adds those with bit 1 of `+0x5C` set whose x-z circle (`+0x60`/`+0x68`, radius `+0x6C`) meets
  the query circle: `√(dx² + dz²) − radius − ρ ≤ 0`.

The mid-fight memory image holds a real stage scene (12 entries in the list). A diff test of a future
port can therefore run the original on real data, read from the user's disc at test time.

## 6. Juggles: the air step (verified by a traced frame; not ported)

Traced with `build/air_mem.bin`, the mid-fight image after the launch arc `0x1B1550(P0)`, followed by
one whole frame with `--watch` on each air field. The only writes come from the per-frame movement
routine `fn @ 0x1AF168(f)` at `0x1AF8C0..0x1AF950`, and the root-motion step `0x1833D0` then takes the
anchor height from them. `0x1AF168` runs for each fighter from `0x1B0C00` in the movement phase
`0x19A460`, and from `0x1B0C90`. frame_data.md's label "active-hitbox count" covers only one of its
parts.

In order, inside `0x1AF168` (6.8 KB; the parts before are the move-state bookkeeping):

1. **Drift.**
   - A step s comes from the s16 table at `u32 f+0x2B8`, which advances by 2 each frame; with
     n = `s16 f+0x2CC` > 0, s += 50n − 10(n − 1).
   - When s ≠ 0, the direction is the u16 angle `f+0x2B2`. As a float it is the angle itself, or
     angle − 0x10000 when it exceeds 0x7FFF, times the factor `f32@0x354F3C`/`0x354F44`.
   - dx = s·sinf(·) and dz = s·cosf(·) are added to `f+0xE00`/`f+0x0` and `f+0xE08`/`f+0x8`.
2. **Air**, when `u8 f+0x26F ≠ 0`:
   - `u8 f+0x270 ≠ 0` (the launch arc's ballistic mode): `f+0x2F0 −= 6.0`, then
     h = `f+0x304` + `f+0x2F0`, stored as `f+0x304`, or 0 when h < 0. `f+0x308 = 0`, and
     `f+0x4 = f+0x304 + 0`.
   - Otherwise: `f+0x2EC += 6.0` and `f+0x4 −= (−f+0x2F0 + f+0x2EC)`.
   - Landing: when `f+0x4 ≤ 0`, then `f+0x4 = 0`, `f+0x26F = 0` and `f+0x270 = 0`.

   The launch arc (`move_setup.md`) starts this with `+0x2F0 = +0x2F4` = the launch speed (78.0 in the
   trace), `+0x2F8` = 3.0, `+0x304` = the anchor height, and `+0x26F = +0x270 = 1`.
3. Then a 47-way switch on `u8 f+0x182` (table `0x30A5C0`): per-state turning and tracking, using the
   helpers `0x1AECD8..0x1AEF40`.

The height correction `0x1AF0F8` (requirements.md §3.6) reads the same fields. Other writers of the air
fields are the effects `0x1C1240`, the fighter reset `0x199E08`, the round action `0x1AC5B0`, and
`0x1AC928`/`0x1ACFF0` (throws, via `0x1AD968`).

### 6.1 The turning and tracking leaves (verified, ported: `src/fight/tracking.cpp`)

Angles are 16-bit (65536 units to the turn). The callers sign-extend the limits (`lh`/`sra`); the
leaves compare whole 64-bit registers, so a diff test passes the limits sign-extended. "s16(x)" means the
low 16 bits read as signed. The integer divisions are the EE's `div`: they truncate toward zero; a zero
divisor gives `n < 0 ? 1 : −1`.

- **`0x1AECD8(a, lim)` clamp:** x = s16(a). For x ≥ 0 the result is `lim < x ? lim : x`; otherwise
  `x < −lim ? −lim : x`. Returned as s16.
- **`0x1AED10(a, b, lim)` overshoot:** x = s16(a), y = |s16(b)|.
  - When `lim < y + |x|`, it returns s16(lim − y), negated when x < 0.
  - Otherwise it returns 0.
- **`0x1AED68(f)` back angle:**
  - v = s16(int(atan2f(f+0x6C, f+0x74) · f32@0x354ECC)); the constant is 65536/2π.
  - Result: `u16 f+0x7C − (v ≥ 0 ? 0x71C : −0x71C)`, as s16.
- **`0x1AEDD0(a, b, d)` turn toward:** from = s16(b), to = s16(a).
  - fwd = to − from and back = from − to, each plus 0x10000 when negative.
  - The arc is `fwd < back ? fwd : −back`.
  - Result: s16(from + arc / s16(d)).
- **`0x1AEE98(f, o)` tracking start:** returns 0 unless `s16 o+0x2C6 ≠ 0` and `u8 f+0x17D ≠ 0`.
  Otherwise:
  1. `f+0x2BE` = u8 rec+0x30 − u16 f+0x94, where rec = `f+0xC0`; it becomes 1 when ≤ 0 as s16.
  2. `f+0x2C0` = clamp(s16(f+0x7C − f+0x7E) / s16 f+0x2BE, 0x9F4).
  3. `f+0x182` = 0xD; returns 1.
- **`0x1AEF40(f, lim, lim2, flag)` tracking step:**
  1. left = s16(rec+0x30 + 1 − f+0x94), and 1 when ≤ 0.
  2. The limit t is lim. It becomes 0xB6 when `u8 f+0x261 ≠ 0`; otherwise it is halved (truncating)
     when `s16 f+0x9A ≥ 9`.
  3. step = clamp(s16(f+0x7C − f+0x7E) / left, t).
  4. When overshoot(step, s16 f+0x8C, lim2) ≠ 0, step takes that value and `f+0x182` = 7.
  5. `f+0x8C += step` and `f+0x7E += step` (u16). When flag ≠ 0 and `u8 f+0x25F = 0`, also
     `f+0xE = f+0x7E` and `u8 f+0x198 = 1`.
  6. Finally, `f+0x182` = 0xD unless `s16 f+0x94 < rec+0x30 + 3`.
- **`0x1AF090(f)`:** a 20-entry jump table on `u8 f+0x171 − 1`, where only state 14 does anything. In
  state 14, when `u8 rec+0x1D ≠ 0` and `s16 f+0x94 ≥ rec+0x1D`, it sets bit 2 (value 4) of `f+0xC8`.

Diff tests: `fight_turn_leaves` and `fight_track_leaves` (`tools/diffharness/diff_tracking.cpp`).

## 7. Ring-out

No out-of-bounds or ring-out routine was found. The only positional limits on the fighters are the
wall push (§5), the floor and ceiling (§§1–3, 5.1) and the pair push. Tekken 4's stages are enclosed,
so the absence of ring-outs is **inferred**, not proven.

## 8. To do

- Port `0x1AF168` (the per-frame movement, with the air step of §6); diff test it whole. Its leaves are
  ported (§6.1); the rest is the drift, the air step and the 47-way state switch.
- The broad phase `0x1952B0` (§5.6), tested against the mid-fight image's real scene; the wall-hit
  reaction `0x1B7838`.
- `0x187808` (the per-bone body collision). The trace shows it sets the anchor height `f+0xE04` (at
  `0x188AE8`) after the root-motion step, so it matters for gameplay, not only presentation.
- `0x18B5E8` (5.4 KB, head/eye aim and arm IK; presentation-side).
