# The secondary chains: 0x18E1E0 and 0x18DE68 (J8.1)

`world_matrices` (0x182B08, pose_drivers.md §2 step 4) calls `0x18E1E0(u32 skel+0x198, skel,
u32 skel+0x180, F+0x660)` after the 111 node world matrices. It moves a fighter's free-hanging nodes:
it swings each one after its parent, keeps it above the floor and out of the collision shapes, then
rebuilds its matrices. Hair and cloth are **inferred** (nothing names them). Facts are from the
program's listing (SLUS_203.28). Where nothing else is said, they are **verified** by the diff tests of §7.

## 0. Notation

- `N`: a node (0x90 bytes: local matrix at +0, world matrix at +0x40, parent pointer `u32 N+0x80`).
  `PW` = the parent's world matrix, `(u32 N+0x80) + 0x40`. `N.r0` .. `N.r3` are the local rows and
  `N.w0` .. `N.w3` the world rows (+0x40 .. +0x70).
- `L`: a link record (0x60 bytes). Floats: `L.20` gravity, `L.24` damping, `L.28` stiffness,
  `L.2C` length, `L.30`/`L.34` and `L.38`/`L.3C` the two angle limits (upper/lower), `L.40`/`L.44`
  stretch gains, `L.48` the wind gain. `L+0x10` is the previous tip (16 bytes). `u32 L+0x4C` points to
  a collision list, `u32 L+0x50` to a parameter record `P`. `s16 P+0` is a kind and `u8 P+0x13`
  holds the flags.
- `W`: the work block, 0x150 bytes from `0x2320E0(1, 0x150)`. That allocator always returns
  0x70000050 (the scratchpad) and only writes the scratchpad's header (+0x20..+0x2E), then calls
  the hook at `u32 0x70000038` when non-null. Nothing outside the call reads the block. The port
  calls the allocator for its effects and keeps W in its own frame. Slots: `W+0` the local matrix
  (row 3 forced to (0,0,0,1)), `W+0x40` the transpose of `W+0x80`, `W+0x80` a rotation matrix,
  `W+0xC0` the direction, `W+0xD0` the euler angles (x = 0, y, z), `W+0xE0` the local
  translation, `W+0xF0` the tip, `W+0x100` the root, `W+0x110` the parent-space root,
  `W+0x120` the wind direction, `W+0x130` the wind vector, `W+0x140` its length.
- Vector operations go lane by lane through the PS2 float model:
  - `vm(M, v)` is vec_mat: v as a row vector times M, the VU0 ACC chain
    `((M0·v.x + M1·v.y) + M2·v.z) + M3·v.w`.
  - `mm(A, B)` is the matrix product of vec4.h's `mat_mul(A, B)` (row i = vm(B, A_i)). The inline
    copies load B's rows into vf8..vf11, so each leaves **vf9 = B's row 1** (skeleton_steps.md §1).
  - `axpy(v, w, f)` is `ACC = v + 0` (vaddax with vf0.x), then `ACC + w·f`. The suffix `.xyz` means
    w is kept from v.
  - `lerp(a, b, k)` is `a·k`, then `+ b·(1 − k)`, with `1 − k` an FPU sub.
  - `acc3(a, b)` is the FPU accumulator `a.x·b.x + a.y·b.y + a.z·b.z` (mula, madda, madd), and
    `|a|²` is `acc3(a, a)`. `xz2(a)` is `a.x·a.x + a.z·a.z` (mula, madd).
  - `norm(v)` is v.xyz times `rsqrt(1, |v|²)`, with w = 0.
  - `atan2` is the libm atan2f (sdk_libm.md) and `euler(dst, e)` is 0x18D9E0.

## 1. 0x18E1E0(N0, skel, count, V) — frame 0x190

`side = u32 skel+0x174`.
1. If `count == 0`: return. If `pad_active_p2()` (0x197A48) is 0 and `u32@(0x357AD0 + 4·side)` is 0: return.
2. `dyn = u32@(0x357AC8 + 4·side)`. W = the allocator. `FL = flow_addr_1ce6da0(side)` (0x186C68);
   the floor height is `f32 FL+0x4C`.
3. `W+0xD0 = 0`. `W+0x130` = V with xyz times `f32@0x355A0C` (w kept). `W+0x140 = sqrt(|W+0x130|²)`.
4. For each link `i < count`, with `N` from N0 (step 0x90) and `L` from `u32 skel+0x1C8` (step 0x60):
   `P = u32 L+0x50`, `flags = u8 P+0x13`.
   - **Kind 0x3E8** (`s16 P+0 == 0x3E8`): if the word `u32 F+0x40` of `F = u32@(0x2A9420 + 4·side)`
     is not 0x00120004, zero N's local rows 0..2. Then `N.w = mm(N, PW)`, and on to the next link.
   - **Otherwise**, §2..§5 in order.
5. After the loop: `u32@(0x357AC8 + 4·side) = 1`, `u32@(0x357AD0 + 4·side) = 0`.

## 2. The swing

1. `W+0xE0 = N.r3`. `W+0..0x30 = N.r0..N.r3`, then `W+0x30 = (0, 0, 0, 1)`.
   `W+0x80 = mm(W, PW)`, and `W+0x40` is its transpose.
2. If `dyn == 0`:
   - `W+0x100 = vm(PW, axpy(N.r3, N.r0, L.2C))`, `W+0x110 = vm(PW, W+0xE0)`.
   - `W+0xF0 = W+0x110`, then `W+0xF4 −= L.20`.
   - `W+0xC0 = vm(PW, axpy(N.r3, N.r0, 1000))`; `W+0xF0 = lerp(W+0xC0, W+0xF0, L.28)`.
   - `W+0xC0 = W+0xF0 − W+0x110`; `W+0xC0 = norm(vm(W+0x40, W+0xC0))`.
3. Else:
   - `W+0x100 = axpy(N.w3, N.w0, L.2C)`; `W+0xF0 = axpy(N.w3, N.w0, 1000)`.
   - `W+0xC0 = W+0xF0 − L+0x10`; `L+0x10 = W+0xF0`; `W+0xF0 = axpy(W+0xF0, W+0xC0, L.24)`;
     `W+0xF4 −= L.20`.
   - `W+0xC0 = vm(PW, axpy(N.r3, N.r0, 1000))`; `W+0xF0 = lerp(W+0xC0, W+0xF0, L.28)`.
   - `W+0x110 = vm(PW, W+0xE0)`. `W+0xC0 = norm(vm(W+0x40, W+0xF0 − W+0x110))`.
   - `g = W.140 · L.48`. `W+0x120 = vm(W+0x40, W+0x130)`. `W+0xC0 = lerp(W+0x120, W+0xC0, g)`.
4. `0x18DE68(N, W, L, flags)` (§6).

## 3. The floor

If `flags & 8 == 0` and `W.F4 < FL.4C`:
1. `W+0xC0 = W+0xF0 − W+0x110`; `W.C4 = 0`; `W+0xC0 = norm(W+0xC0)`.
2. `h = FL.4C − W.114`; `r = sqrt(L.2C·L.2C − h·h)` (mula, then msub); `W+0xC0.xyz ·= r`; `W.C4 = h`.
3. `W+0xC0 = vm(W+0x40, W+0xC0)`. `W.D4 = atan2(−W.C8, sqrt(W.C0² + W.C4²))`;
   `W.D8 = atan2(W.C4, W.C0)`. `euler(W+0x80, W+0xD0)`.
4. `N.r0..r3 = mm(W+0x80, W)`; `N.r3 = W+0xE0`; `N.w = mm(N, PW)`.
5. `L+0x10 = axpy(N.w3, N.w0, 1000)`; `W+0xF0 = axpy(N.w3, N.w0, L.2C)`.

## 4. The collision list

`C = u32 L+0x4C`. If C is non-zero: `hit = 0`; for each of the `s32 C+4` entries `E = u32 (C+8+4k)`:
- Matrices: `M1 = E+0x20`; `M2 = E+0x60`; `M3 = E+0xA0` when dyn != 0, else `M3 = M2`.
  Scales: `S = E+0x10` and `T = E+0` (lane products). Loading M2 leaves vf9 = `E+0x70`.
- `type = u32 E+0x124`: 1 is the cylinder (§4.3); 0 and 3 the sphere (§4.1, type 3 with a floor
  cut); any other type is skipped.
- Each test sets `hit |= r` (r = 0 or 1), except where §4.1 says otherwise.

Points: `A = vm(M2, W+0xF0)`, `B = vm(M3, W+0x100)`, `C0 = vm(M2, W+0x110)`. They are kept
in frame slots `sp+0`, `sp+0x10`, `sp+0x20` (the tests overwrite and re-read the slots, and the port
keeps them in the same places). "Outside a face" is the VU0 clip test with |w| = 1: for some axis,
all the points named are above +1, or all below −1.

### 4.1 Sphere (types 0 and 3; K = `f32@0x355A10`, K' = `f32@0x355A14`)

1. If A, B and C0 are outside a face: r = 0.
2. `D = A − B` (sp+0x30), `Ec = C0 − B` (sp+0x50), `n = cross_vu(D, Ec)` (sp+0x40). `n2 = |n|²`;
   if `n2 == 0`: segment test (§4.2).
3. `d = acc3(n, C0)`; `sp+0x40.xyz = n · (d / n2)`. If `1 <= rsqrt(|d|, n2)`: r = 0.
4. Products: `bb = |B|²`, `aa = |A|²`, `cc = |C0|²`, `ba = acc3(B, A)`, `bc = acc3(B, C0)`,
   `ac = acc3(A, C0)`.
   - `p = (bb + aa) − (ba + ba)`; if `p == 0`: §4.2.
   - `q2 = bc + bc`; if `(bb + cc) − q2 == 0`: §4.2.
   - If `cc <= 1` or `bb < 1`: §4.2.
5. The FPU instructions in order:
   `t0 = bb·cc`; `e = bc − ac`; `g = cc − 1`; `t0 −= bb`; `e2 = e·e`; `qa = g·p`; `b2 = bc·bc`;
   `t0 −= cc`; `h = ba − bb`; `m = bc − 1`; `qa −= e2`; `g = g·h`; `m = m·e`; `t0 −= b2`;
   `qb = g + m`; `qc = t0 + q2`.
   - If `qa == 0`: when `qb == 0`, the entry ends with hit unchanged; else `s = −qc / (qb + qb)`.
   - Else `disc = qb·qb − qa·qc`. If `disc <= 0`: §4.2. Else `s = (−qb − sqrt(disc)) / qa`.
6. If `1 <= s`: r = 0. `B' = axpy(B, D, s).xyz` (into sp+0x10). `Q = B' − C0` (.xyz, sp+0x40).
   `u = acc3(C0, Q)`; if `0 <= u`: r = 0. If `|Q|² < 0`: §4.2. If `s < 0`: r = 0.
7. `Sx = axpy(C0, Q, −u / |Q|²).xyz` (sp+0x40). Type 3: if `Sx.y < 0`: r = 0.
8. `Sx = Sx · S` (sp+0x40); `Dt = D · T` (sp+0x50).
   - If `|Sx|² == 0`: `sp+0x40 = Dt`. Else `sp+0x40.xyz = Sx · (acc3(Dt, Sx) / |Sx|²)`.
   - `sp+0x50 −= sp+0x40` (xyzw). `a = K · |sp+0x40|²`, `b = |sp+0x50|²`; `sp+0x40.xyz ·= K'`.
   - If `a < b`: `sp+0x40 = axpy(sp+0x40, sp+0x50, 1 − sqrt(a / b)).xyz`.
   - `sp+0x40 = sp+0x40 · S`. `sp+0 = axpy(B', sp+0x40, 1 − s).xyz`.
9. `W+0xF0 = vm(M1, sp+0)`; r = 1.

### 4.2 Segment test (from §4.1; K'' = `f32@0x355A18`)

1. Type 3: if `f32 sp+0x14 < 0` (whatever the slot holds by then): r = 0.
2. `A2 = vm(M2, W+0xF0)` (sp+0x60), `B2 = vm(M3, W+0x100)` (sp+0x70). If both are outside a face:
   r = 0. `D2 = A2 − B2` (sp+0x80).
3. **B2 inside** (`|B2|² < 1`): `H = B2 · S` (sp+0x90), `Dt = D2 · T` (sp+0xA0).
   - If `|H|² == 0`: `sp+0x90 = Dt`, `v = 0`, and the vector is `H − H` (.xyz).
   - Else `v = acc3(Dt, H)`; `sp+0x90 = H.xyz · (v / −|H|²)`, and the vector is that plus Dt (.xyz).
   - `sp+0xA0` = that vector. `a = |sp+0x90|² · K`, `b = |sp+0xA0|²`, `f = sqrt(a / b)`.
     `X = sp+0x90.xyz · (v < 0 ? −K'' : K'')`, and `r0 = (v < 0)`. If `a < b`:
     `X = axpy(X, sp+0xA0, 1 − f).xyz`.
   - `sp+0x60 = X · S + B2` (xyzw). If `|sp+0x60|² == 0`: r = 0. If it is below 1:
     `X.xyz ·= rsqrt(1, |sp+0x60|²)`, and r0 = 1. `W+0xF0 = vm(M1, X)`; r = r0.
     (X here is the register value: the sum `X · S + B2`, then possibly scaled.)
4. **B2 outside**: `v = acc3(B2, D2)`. If `0 <= v`: r = 0.
   - `k = |B2|² − 1`; `w2 = |D2|²`; `disc = v·v − w2·k` (mula, msub). If `disc <= 0`: r = 0.
   - `Dt = D2 · T` (sp+0xA0); `t = (−v − sqrt(disc)) / w2`; `u = 1 − t`. If `u <= 0`: r = 0.
   - `Hc = A2 − D2·u` (.xyz; ACC = A2 + 0, then msub) (sp+0x70). `H = Hc · S` (sp+0x90).
   - `sp+0x90 = H.xyz · (acc3(Dt, H) / −|H|²)`; the vector is that plus Dt (.xyz) (sp+0xA0).
   - `a = |sp+0x90|² · K`, `b = |sp+0xA0|²`; `X = sp+0x90.xyz · (−K'')`. If `a < b`:
     `X = axpy(X, sp+0xA0, 1 − sqrt(a / b)).xyz`.
   - `X = X · S` (sp+0x90). `W+0xF0 = vm(M1, axpy(Hc, X, u).xyz)`; r = 1.

### 4.3 Cylinder (type 1; K = `f32@0x355A1C`, K' = `f32@0x355A20`)

1. A, B, C0 as above (their clip results are not used).
2. If `xz2(A) <= 1`: r = 0. `b = xz2(B)`; if `1 < b`: B.x and B.z (the slot) times `rsqrt(1, b)`,
   and `k = 0`. Else `k = b − 1`.
3. `D = A − B` (sp+0x30); `dd = xz2(D)`. If `dd == 0`: r = 0.
   `v = B.x·D.x + B.z·D.z` (mula, madd); `t = (−v + sqrt(v·v − dd·k)) / dd`. If `1 <= t`: r = 0.
4. `B' = axpy(B, D, t).xyz` (sp+0x10); `sp+0x40 = B' · S`; `sp+0x50 = B' − C0`.
   If `f32 sp+0x54 == 0`: `sp+0x40.xyz = (0, 1, 0)`. Else
   `f32 sp+0x44 = (sp.40·sp.50 + sp.48·sp.58) / sp.54` (mula, madd, div).
5. `sp+0x50 = D · T`. Then as §4.1 step 8 with K and K'. Then `sp+0 = axpy(B', sp+0x40, 1 − t).xyz`.
6. If `1 < xz2(sp+0)`: `sp.8` and `sp.0` times `rsqrt(1, xz2(sp+0))`. `W+0xF0 = vm(M1, sp+0)`; r = 1.

## 5. After the list

If hit: `W+0xC0 = norm(vm(W+0x40, W+0xF0 − W+0x110))`. Then
`W.D4 = atan2(−W.C8, sqrt(W.C0² + W.C4²))`, `W.D8 = atan2(W.C4, W.C0)`, `euler(W+0x80, W+0xD0)`.
Then `N.r0..r3 = mm(W+0x80, W)`, `N.r3 = W+0xE0`, `N.w = mm(N, PW)`, and
`W+0xF0 = axpy(N.w3, N.w0, L.2C)`.

Then `0x18DE68(N, W, L, flags)` again. If `dyn == 0`: `L+0x10 = axpy(N.w3, N.w0, 1000)`.

## 6. 0x18DE68(N, W, L, flags) — frame 0x70

1. `y = atan2(−W.C8, sqrt(W.C0² + W.C4²))`, `z = atan2(W.C4, W.C0)`.
2. If `flags & 1` (the ellipse limit):
   - `a = y − L.34`, `b = z − L.3C`, `q = (a·L.30)² + (b·L.38)²` (each product a mul.s, then mula, madd).
   - If `1 < q`: `r = rsqrt(1, q)`, `W.D4 = a·r + L.34`, `W.D8 = b·r + L.3C`.
   - Else `W.D4 = y`, `W.D8 = z`.
3. Else:
   - `W.D4` = y, clamped by `flags & 0x20`: L.34 when `y < L.34`, else L.30 when `L.30 < y`.
   - `W.D8` = z, clamped by `flags & 0x40`: L.3C when `z < L.3C`, else L.38 when `L.38 < z`.
4. `euler(W+0x80, W+0xD0)`. `N.r0..r3 = mm(W+0x80, W)`; `N.r3 = W+0xE0`; `N.w = mm(N, PW)`.
5. If `flags & 0x80` (stretch): `s = f32 N+0x44`; `k = (0 < s) ? L.40 : L.44`;
   `N.r0.xyz ·= s·k + 1` (mul.s, then add.s); `N.w = mm(N, PW)`.
6. `W+0xF0 = axpy(N.w3, N.w0, L.2C)`.

## 7. Verification

- Diff tests `chain_limits` (0x18DE68, 60 random states) and `chains` (0x18E1E0, 150) PASS on
  practice_mode, mid_fight2 and tekken_force. The randomiser varies:
  - dyn and the gate words;
  - the flags of every link (bits 1, 8, 0x20, 0x40, 0x80) and kind 0x3E8;
  - the limits, gains and physics floats, and the previous tip;
  - the floor height near the chain;
  - the collision types (0..3), on the only lists the captures hold (tekken_force P1, character
    0x12). Shapes are built around the links so the deep paths run.
- Mutation checks, one change at a time:
  - Caught: the gravity sign, the floor height, the sphere's root choice, the segment test's
    `±K''` and `Hc`, the cylinder's root, its (0, 1, 0) fallback, the bounce compare, the
    0x00120004 test, the ellipse compare, the stretch gain choice, the wind gain, and both type-3
    cuts (the sphere one only in a 1000-state run).
  - Not distinguished in 1000 states on tekken_force:
    - vf9 = −(E+0x70) instead of E+0x70. **Inferred** equivalent: vf9 only reaches zero signs
      (skeleton_steps.md §1).
    - `rsqrt(d, n2)` instead of `rsqrt(|d|, n2)`. **Inferred**: when d is negative and the plane
      is that far away, the later tests reject the entry anyway.
    - the `qa == 0` branch (degenerate quadratics; random floats do not reach it).
- Spine: 600 frames PASS on the eight captures, 300 on the practice_mode punch, and 300 on
  tekken_force (the chains with collision lists).
