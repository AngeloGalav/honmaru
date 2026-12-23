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
   `0x1833D0(fighter)`. Its countdown `u16@0x357978` is set to `0x36` by `0x207550(a0, a1)`
   (ported: `flow_set_357978_36_207550`), which also copies 16 bytes from `a0` to `0x1B21920`
   and stores `{cvt.s.w(lbu a1+0..2), stack garbage}` at `0x1B217D0` and `0x1B21820`
   (verified by diff test; the 4th word is dead data).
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

The push block is reset by `fn @ 0x255E08(f)` (ported: `fighter_clear_root_push`): `f+0x30`/`f+0x38`
zeroed, the `0x255DE0` copy, then `f+0x26E`, `f+0xE74` and `f+0xE7C..0xE98` zeroed.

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

Walks the collision objects of the list at `u32@0x3579D8` (getter `0x213F80`, ported:
`flow_get_3579d8`, diff test `flow_get_3579d8`): `+0x30` s32 count,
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
`t4r::fight::body_bone_step` (`core/fight/body.cpp`); diff test `fight_body_bone_step` (6000 synthetic
stages and states, return value, P, A, B and the whole state area `0x1CE6600..0x1CE6F00` compared,
0 mismatches, 2026-12-05; seven mutations caught).

**State.** S = `0x1CE6630 + 0x310·side + 0x70·bone` (a push vector at S+0x00, a second at S+0x10, the
held point x/z at S+0x40/+0x48, the held floor heights S+0x44 (under A) and S+0x4C (under B), the held
ceiling reference S+0x60, an offset at S+0x50). R = `0x1CE6DA0 + 0x54·side + 0xC·bone` (the side
block address comes from `fn 0x186C68(side)`, which masks the side with 1 — ported:
`flow_addr_1ce6da0`, diff test `flow_addr_1ce6da0`) = {flags of the
object found, floor height, ceiling height}. The near-floor mask `u32@(0x1CE6D60 + 16·side)` (getter `fn 0x186BE8(side)`, which masks the side
with 1 — ported: `near_floor_mask`, diff test `near_floor_mask`; the +8 "gained" word has getter
`fn 0x186BC8(side)` — ported: `near_floor_gained`, diff test `near_floor_gained`) and the
near-ceiling masks `u32@(0x1CE6D80 + 16·side)` (+4: the previous frame's; getter
`fn 0x186C28(side)` — ported: `near_ceiling_mask`, diff test `near_ceiling_mask`; the +8
"gained" word has getter `fn 0x186C08(side)` — ported: `near_ceiling_gained`, diff test
`near_ceiling_gained`; the +C "lost" word has getter `fn 0x186C48(side)` — ported:
`near_ceiling_lost`, diff test `near_ceiling_lost`) have one bit per bone. The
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
   Ported as `body_layer5_clamp` (diff test `body_layer5_clamp`, 4000, the fighter block and
   `0x2AF5A8` compared, 0 mismatches, 2026-12-10); `body_layer_clamp` calls it with `0x1AC4F0`
   inlined, and the standalone port takes a hook for it.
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
  w = 0. The scale is also left in `v0` (`mfc1`), and callers read it (`0x1B9824`). Ported as
  `t4r::fight::vec::normalize3_to` (it returns the scale), diff test `vec_normalize3_to`; the
  routine reads all of xyz before it writes, so `dst` may alias `src`.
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

Port `t4r::fight::wall_point_push`, with `0x1B7B58` inlined. The broad phase `0x1952B0` goes through
`WallHooks`, and so do the wall-hit reaction's own outside calls (§5.7). Diff test
`fight_wall_point_push`: 6000 synthetic wall
worlds of 0–4 objects (types 3, 9 and others, 0–3 quads each), the broad phase stubbed and the real
wall-hit reaction running on both sides, the outside calls stubbed and logged on both sides; `out`,
the fighter, the log, the reaction struct and the list end compared; 0 mismatches, 2026-12-07. Nine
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
     `object+0x54` = its slot (ported: `circle_list_add`, diff test `circle_list_add`; it returns
     1 when already listed, 0 when full, else the new count). The per-object step is `0x194FD8`
     (bit 0 of `+0x5C`, then the add to `0x2C5600`; ported: `scene_add_if_5c_bit`, diff test
     `scene_add_if_5c_bit`).

   Ported separately (§5.6, `scene_circle_query`); the wall push still calls it through `WallHooks`.
3. Up to 100 passes; a pass that moves nothing ends the loop. Each pass walks the list from
   `0x2C5600` to the end pointer, 8 bytes per entry, taking the first word as the object. Of the
   object's type `+0x40` (jump table `0x30B690`), only types 3 and 9 hold walls:
   - type 3: list = `+0x44`, s32 count at list+0x10, quads from list+0x20;
   - type 9: count at list+0, quads from list+0x10.

   Each quad (0x50 bytes) goes through `0x1B7BB0(f, quad, out, i)`. When any quad of the object pushed,
   the object's `+0x58` hook is non-zero and `hook+0x6C ≠ 0`, the step runs the wall-hit reaction
   (§5.7) and then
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
   as they were. `0x1AD788()` is (`u32@0x2AE618 ≠ 0` and `u32@0x2AE61C == 0`) or `u32@0x2AF140 ≠ 0`
   (the `0x2AF140` getter `0x1AD4B0` is ported: `flow_get_2af140`, diff test `flow_get_2af140`).
   `0x1AD788` itself is ported too: `flow_wall_gate_2ae618_2af140`, diff test of the same name.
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

### 5.6 The broad phase `fn @ 0x1952B0(scene, q)` (verified, ported: `scene_circle_query`)

The list it builds decides **which** quads §5.3 tests and **in which order**. Pushes are applied one
after another, so the order matters for exactness. All five callers pass a query of type 2
(`q+0x70`), a circle in x-z: centre = q's translation `q+0x30` (a 16-byte vector), radius ρ = `q+0x40`.

1. Scene s is the 12-byte entry `0x2C6E88 + 12s`: `+0` the loose-object holder (getter `fn 0x209E58(s)`
   — ported: `scene_holder_object`, diff test `scene_holder_object`), `+8` the root object
   (a 4x4 matrix with the grid pointer at `+0x44`; getter `fn 0x209E38(s)` — ported:
   `scene_root_object`, diff test `scene_root_object`).
2. The list is emptied: count `u32@0x2C5E14` = 0, end `u32@0x2C5DF8` = `0x2C5600`. The centre
   (all 16 bytes) is stored at `0x2C5E00`.
3. The grid query `0x1962A0(grid, owner)` (handler 2 of `0x2C5040`), with the root's matrix as owner:
   - Grid header: s32 columns `+0`, s32 rows `+4`, cell side `+8`; cells of 0x1C bytes from `+0xC`,
     row-major (index = row · columns + column).
   - The centre goes into the grid's frame: p = centre times the inverse of the owner's matrix
     (`0x1D58F0`: the 3x3 part transposed, w = 0; the translation row = −t·R accumulated from 0, its w
     kept; then `0x1D5750`). `0x1D58F0` is ported as `vec::rigid_inverse` and dispatched as
     `vec::rigid_inverse_to` (diff test `vec_rigid_inverse_to`).
   - Origin: x0 = −(columns · side·0.5), z0 = −(rows · side·0.5).
   - The cell range: for each of p.x − ρ, p.z − ρ, p.x + ρ, p.z + ρ, d = value − origin. The index is 0
     when d < 0, n − 1 when n·side ≤ d, else the truncated d / side.
   - Cells are walked row by row (z outer, x inner), both ends inclusive. The cell centre starts at
     (x0 + side·0.5) + side·column and (z0 + side·0.5) + side·row, and advances by adding side.
   - **Cell test `0x193F50`:** dx = |p.x − cx|, dz = |p.z − cz|, h = side·0.5.
     - When dx ≤ h, the cell is kept if dz ≤ h + ρ.
     - Otherwise, when dz ≤ h, it is kept if dx ≤ h + ρ.
     - Otherwise it is kept if √(dx² + dz²) ≤ ρ + √(h² + h²).
   - A kept cell's objects form a ring of 8-byte nodes {object, next}, from `cell+4` back to the cell.
     The walk has no empty-ring check: an empty cell visits the object at the cell's own first word.
4. **Visiting an object `0x195130`:** nothing when `obj+0x44` = 0. Otherwise its type `+0x40` (table
   `0x2C5058`) decides; types without a handler (0, 1, 7, 8, 10, 11) do nothing.
   - Types 2, 3 and 9 add the object when bit 0 (value 1) of `u8 obj+0x5C` is set.
   - Type 6 does the same, and also stores the context's word in the entry's second word. From the
     grid query that word is always 0.
   - Type 4 is a group: a ring of members from `(obj+0x44)+4` back to `obj+0x44`, each visited.
   - Type 5 is a nested grid `obj+0x44`, queried under the object's own matrix.
5. **Adding `0x206618`/`0x206688`:** nothing when the object is already listed or 255 entries are
   full. Otherwise entry = {object, word}, `obj+0x54` = the entry's address, count + 1, and
   end = `0x2C5600` + 8·count. The two stores are `fn 0x2065A0(entry, object)`: `*entry = object`,
   `object+0x54 = entry` (ported: `circle_list_link`, diff test `circle_list_link`).
6. **The loose objects `0x1951C8`:** the holder's `+0x3C` count and `+0x40` array of 0x80-byte
   objects. An object with bit 0 of `+0x5C` is added when d − `+0x6C` − ρ ≤ 0, with
   d = √(dx·dx + dz·dz) (multiply-accumulate) and dx, dz = object `+0x60`/`+0x68` − the centre.

The three save states hold grids of 20 x 16 and 20 x 22 cells of side 7000, with types 6, 9 and 3 only
and no loose objects.

**Verified.**
- `fight_scene_circle_query` (`tools/diffharness/diff_scene_query.cpp`): 3000 synthetic scenes, 0
  mismatches. Each scene has groups, nested grids, empty cells, shared objects, loose objects and the
  255 cap. 30% of the scenes are lattice scenes (identity root, power-of-two cells, centres on quarter
  and sixteenth cells) so that the comparisons meet their ties.
- `fight_scene_circle_query_stage`: 1000 queries on the save state's real stage, all RAM compared.
- 17 of 20 mutations were caught. The three that survive cannot change the result: the w of the
  inverse matrix, which is never read; `<` against `≤` at index 0; a broken mutant.
- In the whole frame (`frame_spine.md` §6.1) the leaf ran 1300 times in 100 frames, 0 differences.

### 5.7 `fn @ 0x1B7838(f, hook)`: the wall-hit reaction (verified, ported: `wall_hit_reaction`)

The wall-push step (§5.3) calls this with the fighter and the wall object's `+0x58` hook when a quad
pushed and `lw hook+0x6C != 0`. `lw hook+0x60` is the wall's id; `lw hook+0x6C` points at a 0x14-byte
reaction struct. The fighter fields: `f32 f+0x20` (copied into the reaction struct), `s16 f+0x94`
(the frame), `lw f+0xC0` (the move record), `lw f+0xE8` + `lw f+0xEC..` (a wall-id list, max 4),
`f+0x110` (a 4-entry record table, §5.7a), `s16 f+0x152` and `u16 f+0x166` (the hit strengths),
`lbu f+0x192` (the max gate), `f32 f+0x208` (the push amount), `u16 f+0x290` (the wall angle),
`s16 f+0x2B4`. Globals: `u32@0x3560D4` (the sound gate). Outside calls: `0x226BE8(f, 1, 0x700D)`
(the wall sound) and `0x19AFA8` (§5.7b). Steps, in the original's order:

1. `s = cvt.w.s(s16 f+0x152 * 1.5f)` (chop), then `s = max(s, u16 f+0x166)` (signed `slt` against
   the zero-extended u16) - the `movn` is the delay slot of the gate `beqz`, so the max is
   unconditional. Same shape as `0x1B7B58` (§5.3).
2. `lbu f+0x192 == 0` skips step 3 entirely: the `beqz` at `0x1B7890` jumps over the whole store
   block.
3. With `p = lw hook+0x6C`: `p+0x10 = 0x186A0`, then the 16 bytes at `p+0` =
   `{u32 0, f32 f+0x20, u32 0, f32 1.0}` (the original builds them on its stack and moves them with
   `lq`/`sq`).
4. `s == 0` → return (v0 = 0 when step 3 ran - the `lq` at `0x1B78D8` reloads `$v0` with the block's
   low word, 0; otherwise the `slt` result: 1 when the max raised `s`, else 0).
5. Dedup: with `n = lw f+0xE8`, when `n > 0` and any of the `n` words at `f+0xEC` equals
   `lw hook+0x60` → return (v0 = the last address the scan computed). `n == 0` does not return: the
   scan is skipped and the full path continues.
   The original XORs each word against the id and keeps `t2 = 0` once any match is seen (`movz`).
6. `s1 = sdk::fptoui_sat(cvt.s.w(s) * 4.0f * f32 f+0x208)` (multiply by 4.0 first, then by `f+0x208`).
7. The path splits on `u16 f+0x166` (`s4`); both paths build the stack block `sp+0..0xF` =
   `{0, w1, 0, 1.0}` at `0x1B79C4..0x1B79D8` (the `swc1 f20, 0xC($sp)` is the `jal`'s delay slot)
   and a progress `f20` that step 8 clamps.
   - `s4 != 0` (the angle path): `rem = s16 f+0x2B4 % 65535` - the remainder is the identity
     (`|a0| < 65535`), so `w1 = angle = rem * 2.0f * pi / 65535.0f` (`pi`, `65535.0`, `2pi`, `-pi`
     at `0x354FBC..0x354FCC`), wrapped by `-2pi` over `pi` and `+2pi` under `-pi` (never fires:
     `|angle| < pi`). `f20 = (s16 f+0x94 - 10) / 30.0f`.
   - `s4 == 0` (the record path): `w1 = f32 f+0x20` (the `lwc1 f2, 0x20(f)` at `0x1B79A0` - the
     angle path's branches skip it). With `rec = lw f+0xC0` and `frame = s16 f+0x94`:
     `lbu rec+0x31 < frame` → skip, `f20 = 1.0`; `frame < lbu rec+0x30` → insert the record
     (§5.7a), `f20 = 1.0`; otherwise (the frame inside the record's window) → the sound gate's
     delay-slot `lwc1 f20, 0x0($sp)` reads the block's zero word, `f20 = +0.0`, and when
     `u32@0x3560D4 != 0`: call `0x226BE8(f, 1, 0x700D)` and clear `0x3560D4`.
8. The progress: `f20 = 1.0 - clamp(f20, 0.0, 1.0)`. The `bc1tl` at `0x1B7A84` branches when
   `f20 < 0` and its delay-slot `mov.s` zeroes it (so `f20 < 0` → `1.0 - 0`); the `1.0 < f20` test
   caps it at `1.0`; the `bltz` delay-slot `sub.s` runs on every path. Then
   `f12 = cvt.s.w(s1)` when `s1 >= 0` (signed) and `2.0f * cvt.s.w((s1 >> 1) | (s1 & 1))`
   otherwise; `s1' = fptoui_sat(f12 * f20)`.
9. Tail: `f+0xEC[n] = lw hook+0x60`; `lw f+0xE8 = n + 1`; `p+0x10 = s1'`; the 16 bytes at `p+0`
   again the stack block `{0, w1, 0, 1.0}` (`lq`/`sq`); call `0x19AFA8(hook, s1')`; when
   `lw f+0xE8 >= 4` → `lw f+0xE8 = 3` and return v0 = 3, else return v0 = 1.

§5.7a `fn @ 0x1B77B8(f, s16 v, hook)`: the record table at `f+0x110`, four 0xC-byte entries
`{u16 wall angle, s16 value, s32 hook, s32 record}`. Pass 1 scans the four entries and returns when a
non-empty one (`entry+8 != 0`) already names this hook (`entry+4 == hook`). Pass 2 then writes
`entry+0 = u16 f+0x290`, `entry+2 = v`, `entry+4 = hook`, `entry+8 = lw f+0xC0` into **every** empty
entry (`entry+8 == 0`) of the table, not just the first (the store block runs on each empty slot).

§5.7b `fn @ 0x19AFA8(hook, v)`: with `m = 0x20CAB8(2)`: when `m != 0` and `u32@0x3577C8 == 1`, for
each of `lw m+0x50` entries (stride 8) at `lw(u32@0x3577C0) + 0x6C`: when `entry+0 == lw hook+0x60`,
`entry+4 += v`. An effect accumulator keyed by wall id; ported through the hooks.

Diff test `fight_wall_hit_reaction`: 4000 randomized fighters, hooks, move-record windows and sound
gates; return and the fighter, hook, reaction struct, record and log regions compared; 0 mismatches,
2026-12-07 (full path 1301, sound 68, insert 122, already listed 1955, zero strength 744). Four of
five planted mutants caught (the fifth, `s1 >= 0` → `s1 > 0`, is equivalent: both give `f12 = 0` at
`s1 == 0`). `0x19AFA8` and `0x226BE8` stay outside calls through `WallHooks`.

## 6. The per-frame movement `fn @ 0x1AF168(f)` (verified, ported: `core/fight/movement.cpp`)

`0x1AF168` runs for each fighter from `0x1B0C00` in the movement phase `0x19A460`, and from
`0x1B0C90`. It holds the juggle air step; traced with `build/air_mem.bin`, it is the only writer of
the air fields in a frame, and the root-motion step `0x1833D0` takes the anchor height from them.
frame_data.md's label "active-hitbox count" covers only one of its parts.

**Notation.**
- rec = `f+0xC0` (the move record) and frame = `s16 f+0x94`.
- "angle(a)" turns a u16 angle into radians: a·k, or (a − 0x10000)·k above 0x7FFF, with
  k = 2π/65536 (`0x38C90FDB`, the value of every factor `f32@0x354ED4..0x354F44`).
- "wrap(x)" is x − 2π when π < x, x + 2π when x < −π, otherwise x.
- "Δrad(d)" = wrap(r·2 · π / 65535) with r = s16(d mod 65535) (remainder signed like the dividend).
- The rate R = `f32@0x356060`, a global.
- Positions: E = (`+0xE00`, `+0xE08`), P = (`+0x0`, `+0x8`). "Move by (dx, dz)" means both get dx and dz
  added.
- Integer divisions are the EE's (`tracking.md`-style: truncating, n < 0 ? 1 : −1 for a zero divisor).

In order:

1. **Entry.**
   - The yaw `s16 f+0x7E` is kept.
   - The other fighter o = `f+0x68` in a demo (`0x25C028`), otherwise `f+0x60`.
   - `u8 f+0x262`, `+0x263` and `+0x267` = 0.
   - E and P are kept (for step 13).
   - Then the facing update `0x1A54A0(f, o)`.
2. **Move-state drift `u8 f+0x172`.** rec2 = `f+0xBC`.
   - State 1, once frame ≥ `u8 rec2+0x1D`:
     - The state becomes 2. n = `u8 rec2+0x1E` − frame, or 1 when that is 0.
     - c = 0xC00 when 3072 < R, else int(R). s = float((c − 500) / n).
     - `s32 f+0xD0` = int(s·sinf(angle(`f+0x7C`))) and `f+0xD4` = int(s·cosf(·)).
     - `u8 f+0x181` = 2.
   - State 2:
     - P += (float(`f+0xD0`), float(`f+0xD4`)).
     - Once frame ≥ `u8 rec2+0x1E`: P = E, the state becomes 0, and `+0xD0` = `+0xD4` = 0.
3. **The move's push.** When `s16 rec+0x16` ≠ 0 and `u8 rec+0x1D` ≠ 0 and
   `rec+0x1D` − 1 ≤ frame ≤ `rec+0x1E`: with p = float(push) and a = angle(`f+0xE`),
   P −= (p·sinf(a)·(1/256), p·cosf(a)·(1/256)).
4. **Knock-back `f+0xFC`** (when ≠ 0):
   - s = `+0xFC`·(1/256). The angle is `u16 f+0x162` when `u8 f+0x18D` ≠ 0, otherwise
     u16(`s16 f+0xE` + `s16 f+0x162`).
   - (dx, dz) = (s·sinf, s·cosf). E and P each −= (dx, dz).
5. **Slide.**
   - When `u16 f+0x2BC` ≠ 0: E and P += (`+0x30C`, `+0x310`), and `+0x2BC` − 1.
   - Otherwise, in a demo with `s16 f+0x14C` > 0 and the partner p = `f+0x68` having
     `s16 p+0x14C` ≠ 0: P moves halfway to p's P (x += (p.x − x)·0.5, likewise z).
6. **Yaw steps.**
   - When `s16 f+0x2BE` ≠ 0: it counts down by 1, and `f+0x7E` += `f+0x2C0`. When `s16 f+0x14C` = 1,
     `f+0xE` = `f+0x7E` too.
   - When `u16 f+0x16C` ≠ 0: it counts down by 1, and y = `f+0x7E` + `u16 f+0x16E` goes to `f+0xE`,
     then `f+0x7E`. The float angle `f+0x20` = wrap(`+0x20` + Δrad(s16 `+0x16E`)).
7. **Drift table.**
   - s = 0. When `s16 f+0x2AE` > 0: it counts down, and s = `+0x2E8` + 0.
   - When `s16 f+0x2B0` > 0: it counts down, s += float(the s16 at `u32 f+0x2B8`), and the pointer
     advances by 2. With n = `s16 f+0x2CC` > 0, s += float(50n − 10(n − 1)).
   - When s ≠ 0, E and P move by (s·sinf(a), s·cosf(a)) with a = angle(`f+0x2B2`).
8. **Air**, when `u8 f+0x26F` ≠ 0:
   - When `u8 f+0x270` ≠ 0 (the launch arc's ballistic mode):
     - `f+0x2F0` −= 6.0. h = `f+0x304` + `f+0x2F0` is stored as `f+0x304`, or 0 when h < 0.
     - `f+0x308` = 0 and `f+0x4` = `f+0x304` + 0.
   - Otherwise: `f+0x2EC` += 6.0 and `f+0x4` −= (−`f+0x2F0` + `f+0x2EC`).
   - Landing: when `f+0x4` ≤ 0, then `f+0x4` = 0, `f+0x26F` = 0 and `f+0x270` = 0.

   The launch arc (`move_setup.md`) starts the air step: `+0x2F0` = `+0x2F4` = the launch speed (78.0
   in the trace), `+0x2F8` = 3.0, `+0x304` = the anchor height, and `+0x26F` = `+0x270` = 1.
9. **The turning switch on `u8 f+0x182`** (table `0x30A5C0`; 47 and up do nothing). "left" =
   s16(`rec+0x30` + 1 − frame), or 1 when ≤ 0. "deg(k)" = s16(k·65535 / 360). "apply(s, lim2)" means:
   - s becomes the overshoot (§6.1) of (s, `s16 f+0x8C`, lim2) when that is ≠ 0, and then the state
     becomes 7.
   - `f+0x8C` += s and `f+0x7E` += s.
   - The state becomes 7 when frame ≥ `rec+0x30`.

   The states:

   - **0:** `f+0x7E` = `f+0xE`.
   - **1:** s = clamp(s16(s16(`+0x8A` − `+0x7E`) / left), 0x1555). Then apply(s, 0x7FFF), with
     `f+0xE` also set to the new `+0x7E`.
   - **2, 3, 5, 6.** In 5 and 6 the target `+0x7C` is turned round (− 0x8000).
     - When `s16 o+0x2C6` ≠ 0, `u8 f+0x17D` ≠ 0 and `s16 f+0x9A` < 9, the tracking start of §6.1
       runs inline (with that target) and the state becomes 0xD.
     - Otherwise lim = deg(1) when `u8 f+0x261` ≠ 0, else deg(3) when `+0x9A` < 8, else deg(14). It is
       halved (arithmetic shift) in states 3 and 6.
     - Then apply(clamp(s16(s16(target − `+0x7E`) / left), lim), 0x5555).
   - **4.** Nothing when `s16 f+0x2BE` ≠ 0, or when `s16 o+0x2C6` ≠ 0 and `+0x17D` ≠ 0.
     - Otherwise lim = deg(1), deg(2) when `+0x9A` < 8, else deg(3).
     - Then apply(clamp(s16(s16(`+0x7C` − `+0x7E`) / left), lim), 0xE38).
   - **7.** When `s16 f+0x152` ≠ 0, `rec+0x1D` ≠ 0, `+0x261` = 0 and frame ≥ `rec+0x31`:
     `+0x2BE` = `+0x2C0` = 0.
     - Otherwise, only when `rec+0x30` < frame, (frame − `rec+0x30`) mod 5 = 0 and `s16 f+0x82` < 0x5556.
     - `+0x2BE` = 5 when `rec+0x1C` − frame < 6, else `rec+0x1C` − frame.
     - When `s16 +0x2BE` < 0 it becomes 0. Otherwise `+0x2C0` = s16(`+0x8A` − `+0x7E`) / `+0x2BE`,
       then clamp(·, 0x222).
   - **8.** end = `rec+0x1E`, or `rec+0x1C` when 0. Nothing when end < frame.
     - Otherwise `+0x7E` += clamp(s16(s16(`+0x8A` − `+0x7E`)·frame / max(end, 1)), 0x38E).
   - **9.** lim = 0x71C.
     - In a demo with `u32 f+0x4C` = 0 and `u8 f+0x19D` = 0, lim = deg(10) when `0x1B2DE8(f)` ≠ 0,
       else deg(5).
     - w = `s16 +0x9A`, or 8 when ≥ 9. `+0x7E` += clamp(s16(s16(`+0x8A` − `+0x7E`)·w / 8), lim).
   - **10.** Nothing when R < 1200.
     - a = s16(int(atan2f(float(`s32 +0xE0` − int(E.x)), float(`s32 +0xE4` − int(E.z))) · 65536/2π)).
     - d = s16(`+0xE` − a), folded to s16(0xFFFF − d) when negative. When u16(d) ≥ 0x4000, a turns round
       (s16(a − 0x8000)).
     - v = clamp(s16(s16(a − `+0xE`)·frame / `rec+0x1C`), 0x5B0).
     - `u8 +0x198` = 1, and `+0x7E` = `+0xE` = `+0xE` + v.
   - **11.** Nothing when `rec+0x1C` < frame.
     - t = 0x11C7, or −0x71C when `s16 +0x42` = 7 and `s16 +0x88` = 2. It is negated when the side
       s16(int(atan2f(`+0x6C`, `+0x74`)·65536/2π)) < 0.
     - t = s16(t·frame / `rec+0x1C`). `+0xE` = `+0x8A` − t.
     - `+0x7E` = turn_toward(`+0xE`, `+0x7E`, 5), and `+0x198` = 1.
   - **14–18:** turn_toward(`+0x7C`, `+0xE`, 40/30/20/10/5).
   - **19:** the same with the divisor s16(50000 / (fptoui(R) + 5000)) (unsigned).
   - **20–25:** the same as 14–19 with the back angle `0x1AED68(f)` as the target.

     States 14–25 store the result in `+0xE` and `+0x7E`, and `+0x198` = 1 unless `u8 +0x25F` ≠ 0.
   - **26–30, 36–40:** the tracking start `0x1AEE98(f, o)`; when it does not start, a tracking step
     (as in 31–35 and 41–45).
   - **31–35, 41–45:** the tracking step `0x1AEF40(f, lim, lim2, flag)`.
     - lim = 0x222, 0x2D8, 0x4FA, 0x9F4, then 0x105A, with lim2 = 0x5555 (0x7FFF with 0x105A).
     - flag = 0 for 26–35 and 1 for 36–45.
   - **46:** a = s16(int(atan2f(float(int(−E.x)), float(int(−E.z)))·65536/2π)).
     `+0xE` = `+0x7E` = turn_toward(a, `+0xE`, 5).
   - **12, 13:** nothing.
10. **Root offset**, when `s16 f+0x160` ≠ −1 and `u8 f+0x25F` = 0:
    - The entry e = `((f+0xF08)+0x18C)` + 0x90·`+0x160` and d = (e+0x70 − E.x, 0, e+0x78 − E.z, 1).
    - The offset is d rotated about y by Δrad(s16(the kept yaw − `+0x7E`)), minus d (`0x1D6918`,
      `0x1D5750`, `0x1D4D38`).
    - It is added to P, E and (`+0x14`, `+0x1C`).
11. **Counters.**
    - `+0x2D0` counts down, not below 0.
    - `+0x2C6` and `+0x2AC` count down when positive.
    - `+0x2D6` and `+0x2E0` count up, saturating at 0xFFFF. `+0x2D8` and `+0x2DA` count down,
      saturating at 0. `+0x2E4` counts up, wrapping.
12. **Flags.**
    - `u8 +0x26B` = 0 outside frames `rec+0x30..rec+0x31`, inside them 2 when `rec+0x2E` ≠ 0, else 1.
    - `u8 +0x261` = 1 when `s16 +0x15A` ≠ 0; otherwise 1 inside frames `rec+0x1D..rec+0x1E`, else 0.
    - At frame = `rec+0x1E`, with `s16 +0x148` = −1, frame ≠ 1 and `u8 +0x181` ≠ 2:
      - `+0x262` = 1 when `u8 +0x173` = 0 or `s16 +0x158` = 5;
      - otherwise `+0x263` = 1 when `u8 +0x171` = 14 or bit 2 of `+0xC8` is set;
      - otherwise `+0x262` = 1.
    - `+0x2C4`: when ≠ 0 it counts down (not below 0), and becomes 0 when `u8 +0x257` ≠ 0. When it is
      then < 0x1F, `+0x2C2` counts down when ≠ 0, not below 0.
    - `+0x267` = 1 when `s16 +0x152` ≠ 0 and max(`rec+0x30` − 3, or 1 when negative) ≤ frame ≤
      `rec+0x30`. It is also 1 when `u8 +0x18A` ≠ 0.
    - **Guard flags `+0xC8` / `+0x156`, by `u8 +0x17F`:**
      - 3: `+0xC8` = 0x1052 when `u8 o+0x170` is 2 or 3, else 0x2821.
      - Other non-zero values look at the input `u16 +0x6CC`:
        - bit 0x10: 0x4072;
        - else bit 2: 0x5029 when `o+0x170` = 1, else 0x4832;
        - else bits 0xC: 0x5822;
        - else `+0xC8` = s16 `rec+0x4`, with bits 0x18 cleared (and `+0x156` = 0) when bit 0x100 is
          set and `u8 +0x1A1` = 0.
      - 0: only when bit 3 of `rec+0x28` is set:
        - with `+0x1A1` ≠ 0: 0x1052 on input bits 0x30, else 0x3029 on bits 6;
        - with `+0x1A1` = 0: 0x1052 on bit 0x10, else 0x3029 on bit 2;
        - otherwise unchanged.
      - Finally `+0x156` = 0 when `+0x261` ≠ 0 or `s16 +0x82` ≥ 0x4000, else `u16 +0xC8` & 0x18.
    - Then `0x1AF090(f)` (§6.1).
13. **Outside calls and the rest.**
    - When `u8 +0x257` ≠ 0: `0x1A7200(f, 10)`.
    - Otherwise, when `u8 +0x185` = 0:
      - when `+0x25F` ≠ 0, `+0x152` = 0 and `u8 +0x176` = 0: `0x1A7200(f, 10)` if `s16 +0x14C` < 0,
        else `0x1A7180(f, 10)`. `0x1BB4A8()` is tested here, but it returns 1 on every path.
      - When `+0x152` ≠ 0 and `rec+0x30` − frame ≥ 9, `0x1A71E0(f, 8)` runs when `0x2001C8(rec+0x2C)`
        = 2. That routine reads the s8 at `0x2C0989` + 2n below 0x6F, else 4.
    - Then `0x1A7060(f)`, `0x1B0EC0(f)` and `0x1B11E0(f)`.
    - `+0x2C8` = 0 when f's or o's `+0x257` ≠ 0. Otherwise, when ≠ 0, it counts down (not below 0),
      clearing bits 0x18 of `+0x156`.
    - `+0x2CA` counts down when ≠ 0, not below 0. `+0x2CE` = 0 when `+0x261` ≠ 0; it counts down when
      positive, else becomes 0. When it is 0, `+0x2CC` = 0.
    - When the demo bit `0x215E60(0x40, s16 +0x3C)` is set and `+0x263` ≠ 0: `0x241AD8(+0x3C,
      f+0xE00)` and `0x216538(0)`.
    - When `u32 +0x4C` = 0: `0x1B2118(f+0x660, +0x14, +0x18, +0x1C)`, then `f+0x660` scaled by
      `+0x670` (`0x1D4DD8`).
    - When `+0x4C` is 1, 4 or 5, E and P are restored to their values at entry.

**Verified** (2026-12-06).
- `fight_fighter_movement` (`tools/diffharness/diff_movement.cpp`): 4000 iterations per save state.
  Each starts from a real fighter of the user's save state, with the routine's fields, the move
  record, the opponent, R and the demo mode randomized; every switch state appears about 80 times.
  The ten outside calls are stubbed and logged on both sides; all RAM and the logs are compared;
  0 mismatches. A third of the iterations put the frame on one of the record's boundary frames.
- Mutations: 30 real mutants run, 23 caught. The rest change nothing (the inverse's w, an add of 0,
  `<`/`≤` at 3072, at h = 0, at π, and w capped at 8 against 9), except one: the fold constant in
  state 10 (0xFFFF − d against 0x10000 − d), which matters only at exactly 0x4000.
- In the whole frame (`frame_spine.md` §6.1) the port runs as a leaf, with its outside calls nested
  into the originals at the original's depth: 0 differences over 5000 frames on each image.

### 6.1 The turning and tracking leaves (verified, ported: `core/fight/tracking.cpp`)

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

## 7. The body against the stage `fn @ 0x187808(f)` (verified, ported: `core/fight/skeleton.cpp`)

Read from the raw disassembly (`0x187808..0x1896DC`, every branch target from its address). The
fighter's skeleton is `s = u32@(u32@(f+0xF08)+0x18C)`: bones of 0x90 bytes, bone `i` at `s+0x90i`
with its local matrix at +0, its world matrix at +0x40 and its parent bone at +0x80. Below, `L(i)`,
`W(i)` and `T(i)` (= `W(i)+0x30`, the world translation row) name them; "recompose `i`" is
`W(i) = L(i) × W(parent)` (`0x1D57C0`). `side = s16 f+0x3C`, `o` the other side.

**Per-side tables.**

| Address | Size | What |
|---|---|---|
| `0x1CE6C50 + 0x14·side` | f32 ×5 | `A`: +0 height, +4 fall speed, +8 hip tilt, +0xC spine tilt, +0x10 (read for the other side, below) |
| `0x1CE6C80 + 0x70·side` | | planted feet: +0/+0x10 offsets, +0x20/+0x30 planted points, +0x40/+0x50 pitched points, +0x60 f32 frame, +0x64/+0x65 active, +0x66/+0x67 bone step |
| `0x1CE6630 + 0x310·side` | 0x70 a step | the bone steps of §3; +0x50 is the step's offset vector |
| `0x1CE6D60`, `0x1CE6D80` + 16·side | u32 ×4 | near-floor and near-ceiling bits: now, last frame, gained, lost |
| `0x1CE6DA0 + 0x54·side` | | `R`: +0x48 surface flags, +0x4C object height, +0x50 ceiling |
| `0x1CE6E50 + 16·side` | vector | the head's look point (bone 4's frame) |
| `0x357B00`, `0x357B08`, `0x357B10`, `0x357B18`, `0x357B20` | f32[2] | head pitch (written), base height, gate, sink factor, head reach |
| `0x2D8270 + 0x14·side` | f32 ×4 | leg lengths (+0, +4), arm lengths (+8, +0xC) for the IKs |
| `0x2D8260` | u16[5] | bones 16, 20, 8, 12, 3 (the lowest finds the floor) |

Constants (`0x355B48..0x355B94`): decay 0.9; pitch clamp ±π/6; 1e-5 (three places); fall step
−6.5333 (twice); blend 0.2/0.8; 0.7071 (the hips' flatness gate); tilt blend 0.8/0.2 and fade 0.8;
0.99999 (the upright gate, twice); head clamp 0.866; head blend 0.7/0.3 and fade 0.7.

**Order of operations.**

1. Mode flag: with `m = u32@0x357830`, `sink = (m ≠ 9)` unless m is 4, 5, 6, 8, 0xE, 0xF, 0x10,
   0x12, 0x13 or 0x14 (then 0). `f32@0x357404 = 10`, `f32@0x357408 = 100` (the bone steps' hold
   tolerance and distance²); this side's near-floor and near-ceiling "now" words = 0. `paused =
   0x1A8F70()`: `u32@0x3580AC ≠ 0 or u32@0x3580A0 ≠ 0` (the pause words of `round.cpp`).
2. Recompose bones 0–16 and 18–20 in that order. `W(2)` is copied to the frame (not used later).
3. Unless paused: the seven step offsets (+0x50) × 0.9 (last first), then **the feet**. With the move
   record `r = u32@(f+0xC0)`: `r+0x30 = 0` → both feet off. Otherwise, while `s16 f+0x9C < 2`, the
   motion is sampled at frame `byte r+0x31 − 1` (`0x253E28`, into the bones at `0x1D40EA0`;
   `fn 0x253F38(i)` returns the i-th sample's bone address, `0x1D40EA0 + 0x90·i` — ported:
   `motion_sample_ptr`, diff test `motion_sample_ptr`) and
   `lift = floor(sample bone 0's translation)`; for each foot k (bone `b = byte r+0x2C+2k`): on, but
   off unless b is 8, 12, 16 or 20 (knees 6, 10, 14, 18; steps 2, 3, 0, 1) and `u16 f+0x154` is
   0x706, 0x412 (below 0x707) or 0x800 (above). The sampled foot D and knee C get `y += lift`; +0x60
   = `f+0xA4`; the planted point = D; E = D − C, its length kept, E normalised; the pitch
   `atan2f((base[side] + lift) − (base[o] + A[o].height), 1200)` clamped to ±π/6 turns E about
   `E × (0,1,0)` (`0x252B88`, `0x252C28` on an identity); the pitched point P = C + E·length; offset =
   P − D; the step index stored. After the loop the blend runs only when `(u16 f+0x15E & 0x3C00) =
   0x400`; with `f+0x9C ≥ 2` it always runs. **Blend** for each active foot, now = `f32 f+0xA4`, end =
   `byte r+0x30`: now < end → with that 0x400 pattern the step offset is zeroed and t = now/end,
   otherwise t = (now − frame)/(end − frame) when end − frame > 1e-5 (else copy); offset' =
   offset·t + old·(1 − t) (`0x1D4ED8`). now ≥ end: now < `byte r+0x31` → copy the foot's offset;
   otherwise shrink the step offset by 1 toward zero when its length² > 1, else zero it.
4. **Height.** If the record's `+0x28` has bit 0x08000000 (an object to stand on): `A.height =
   R+0x4C = 0x18AC68(R+0x48, (f+0x14, ?, f+0x1C), 1)`, and `R+0x50 = 0x18A228(same, 1)` when
   `R+0x48 & 0x400`; go to 5. Paused: skip to the anchor update below. Otherwise:
   - sink: unless `s16 f+0x40 = 0xD` and `u16 r+0x14 = 0xA010` (`0x1A0398`), `x = 2·min(W(20).y0,
     W(16).y0) + 1` (y0 = row 0's y), and when negative `x = sinkf[side] · −x`; it is added to the
     floor below when `sink` is set or (`u32@0x357784 ≠ 0` and m = 9).
   - floor: `byte f+0x18F` → `A[o]+0x10`; else `byte f+0x261`, `byte f+0x18E`, or (`s16 f+0x14C ≠ 0`
     and `gate[side] < f32 f+0x34`) → the floor under `(f+0x14, f+0x1C)`; else the five low bones
     sorted by y (selection sort, strict) and the lowest floor under the first and the following ones
     while their y is within 150 of the first's (at most the first four). A negative floor is
     replaced by the floor under `T(16)`, then `T(20)`, then 0.
   - follow: `h = A.height + f+0x4`. `u32@0x357784` or `u32@0x357400` set → height = floor and
     `0x357400 = 0`. Else floor < h → fall speed += −6.5333, but not past the floor (speed = floor −
     h), height = h + speed; else height = h·0.2 + floor·0.8 (h·0.5 + floor·0.5 in the demo,
     `0x25C028`) and speed = 0.
   - lift: `R+0x4C = 0x18AC68(R+0x48, f+0xE40, 1)`; candidates `(object − f+0xE44) + 140` and, when
     `|W(13).y0| < 0.7071` and `f+0xC8 = 0`, `(floor(T(b)) − T(b).y) + 130` for b = 15, 19; a
     candidate wins when above the current one (start `f32@0x357414`) and above the height. A positive
     lift sets the height and the fall speed (−6.5333), near-floor bit 0x40, and tilts: the lower of
     the floors under `T(16)`/`T(20)` with that foot, then bone 3 with the floor under it, each giving
     `asinf((surface − y) / |(f+0xE40, surface, f+0xE48) − (foot x, y, z)|)` clamped to [−1, 1] and
     blended into the hip (+8) and spine (+0xC) tilts by 0.8/0.2; without a lift both tilts × 0.8.
     Then height −= `f+0x4`.
   - anchor: `f+0xE04 += height`, `f+0xE44 += height`; with `R+0x48 & 0x400`, `R+0x50 =
     0x18A228(f+0xE40, 1)` and near-ceiling bit 0x40 when `f+0xE44 < R+0x50 + 140`.
5. **Tilts.** `I = W(0)⁻¹` (rigid). Hip tilt magnitude > 1e-5: the axis is `W(13).row0 × (0,1,0)`
   (row 2 when `|W(13).y0| ≥ 0.99999`); the quaternion of `W(13)` (`0x252FE0`) times the axis-angle
   quaternion (`0x252F28`) becomes `L(13)`'s rotation, then `L(13) = L(13) × I` with its translation
   kept (`0x18DD88`). Spine tilt the same on bone 1. Recompose 0, 13, 14, 15, 16, 18, 19, 20, 17, 21,
   23, 25, 24, 26.
6. **Legs** (left then right; foot 16/20, IK bones 14–15/18–19, toe 17/21, tip 24/26, heel 23/25,
   step 0/1): the bone step (§3) of `T(foot)` with `T(tip)`, `T(heel)`, r = 0, the paused flag. When
   it moves: IK (§4) from `W(13)` with the leg lengths and flag 1, recompose the two IK bones, the
   foot's local rows 0–2 = its world rows × `W(lower)⁻¹` (`0x18DE08`), and `T(toe)`, `T(tip)` move
   with the foot.
7. **Toes** (left, right): `T(tip).y += T(foot).y − its y before the step`; the point (120, 0, ±60, 1)
   in the tip's frame; when it is below the floor: y = floor, near-floor bit 1/2, back into the tip's
   frame, and the toe's local rows 0–2 = (rotation about z by `atan2f(y / −W(foot).y0, √(x² + z²))`)
   × its rows (`0x18DCC0`, `0x18DE08`).
8. **Pelvis**: recompose 1–4; bone step 4 of `T(3)` (r = 120). When it moves, `L(2)` is re-aimed:
   row 0 = normalised `(T(3) − T(2))` in bone 1's frame, row 2 = normalised (row 2 minus its row-0
   part), row 1 = row 2 × row 0; recompose 2–4. Then recompose 5, 9, 6, 10, 7, 11, 8, 12.
9. **Head**: V = the look point × `W(4)`. Not paused: bone step 5 of V (flag 0, r = head reach);
   when it moves, `pitch = pitch·0.7 + asinf(±min(|Δy|/|look|, 0.866))·0.3` (sign: minus when
   `W(2)` row 1's y < 0), else `pitch × 0.7`. `L(3) = L(3) × rotZ(pitch)` with its translation kept.
10. **Arms** (bone 12 then 8; shoulder 9/5, IK bones 10–11/6–7, steps 3/2): bone step with r =
    `|W(12).y0|·100 + 50`; when it moves, IK with the arm lengths and flag 0, recompose, the hand's
    rows from `W(lower)⁻¹` as for the feet.
11. Near words, both tables: lost = (now ⊕ last) ∧ last, gained = (now ⊕ last) ∧ now, last = now.

**Helpers** (all VU0 macro or FPU code): `0x18DCC0`/`0x18D968` build rows 0–2 of a z rotation from
the Sony sine polynomial at π/2 ∓ a and `±√(1 − c²)` (one multiply, one subtraction, VU `vsqrt`);
`0x18DB50(dst, e)` (ported: `euler_matrix_zyx`, diff test `euler_matrix_zyx`) writes rows 0–2 of
`Rz(e[2]) Ry(e[1]) Rx(e[0])` (row vectors) with the same macro per angle — the caller's own π/2 ∓ a
shift (constants `f32@0x355BB0/BB4/BB8`, all π/2) plus `0x18D968` is exactly `vu_sincos`; the z step
builds rows 0–1 only (row 2 is `(0,0,1,0)`), the y step multiplies them and contributes its own third
row `(s,0,c,0)` as the product's row 2, and the x step's first row is the implicit `(1,0,0,0)` — its
`vmaddaw.x` adds `B.x·1.0` to lane x only. `sqc2` writes rows 0–2 at `dst`, `dst+0x10`, `dst+0x20`;
row 3 is untouched. `0x252FE0` takes the quaternion's largest squared component (x, y or z by strict
comparisons, else z) and signs the others by the off-diagonal sums/differences; `0x252F28` is the
quaternion product `(a × b + b·a.w + a·b.w, a.w·b.w − a·b)`; `0x297DA8` is asinf (kernel `0x298658`:
the acosf polynomials, |x| < 0.5 direct, above via the libm `sqrtf` with the split at 0.975). The EE
multiplier is not symmetric, so the port keeps every product's operand order.

**Stale stack (fact).** The head's rotation matrix shares the frame slot `sp+0x10` with the IK
inverses and the toe rotations, and only rows 0–2 are written; `0x18DD88` reads row 3 too. Row 3 is
then what the last leg IK left there (or older stack contents); with the usual w = 0 in `L(3)`'s rows
it only reaches the result through signed zeros. The port takes the original's frame address and
keeps that slot in RAM to match.

**Verification.**
- `fight_body_collision` (`tools/diffharness/diff_skeleton.cpp`): 3000 randomized iterations per
  save state on the two players (`u32@0x2A9420`, `0x2A9424`). It randomizes:
  - the modes and the pause, snap and demo words;
  - the move record and `f+0x9C/0xA4/0x154/0x15E/0x40/…`;
  - the pose: the root turned about y, sometimes tilted, squashed flat, made upright with bone 13
    or 1 standing, moved up or down or across the stage;
  - all per-side tables of both sides.

  The motion sample is stubbed and logged on both sides. The original's in-domain asinf runs the
  original kernel; the error path is stubbed on both sides. The whole RAM below 0x1FF0000 is
  compared: 0 mismatches on all three images, 2026-12-06.
- Mutations: 46 run, 1 no-op.
  - Caught: 30 (28 in the first run; M31 and M33 after the pose randomization was widened).
  - Equivalent or single-value boundaries: 14 (`<` against `≤` at one float value, signed-zero
    forms, commuted adds, a condition rewritten the same).
  - Exact ties only: 2.
  - Test gap, one: the floor search's limit of four bones survives. With the squashed poses all
    five low bones are within 150, but the floors under them are equal, so the limit is
    **verified by reading only** (a `slti 4` in the loop test).
- Whole frame (`frame_spine.md` §6.1): the port as a leaf for 5000 frames on each save state (10 002
  calls each), and with every port swapped in for 300 frames: 0 differing words.

## 8. Ring-out

No out-of-bounds or ring-out routine was found. The only positional limits on the fighters are the
wall push (§5), the floor and ceiling (§§1–3, 5.1) and the pair push. Tekken 4's stages are enclosed,
so the absence of ring-outs is **inferred**, not proven.

## 9. To do

- `0x18B5E8` (5.4 KB, head/eye aim and arm IK; presentation-side) — deferred to J5 with an
  outline spec (`head_aim.md`), Angelo 2026-12-07; the spine keeps running the original.
