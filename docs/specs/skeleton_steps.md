# The pose step's node writers (J8.1)

The skeleton evaluation `0x183170` (pose_drivers.md §1) calls these after the body writer: the extra
nodes `0x183B88`, the hands `0x1842F8`, the costume nodes `0x2586A8` and, at the end, the limb solve
`0x251E30`. Facts are read from the program's listing (SLUS_203.28). Where nothing else is said, they
are **verified** by the diff tests in §6.

Notation: `F` is the fighter, `rig = u32 F+0xF08`, `nodes = u32 rig+0x18C` (0x90 bytes per node, the
local 4×4 matrix first). `side = s16 F+0x3C`. Helpers named by address are ported and run through
the dispatch table: `euler(dst, e)` 0x18D9E0, `decode(out, bank, entry, t)` 0x1856B8,
`slerp(dst, qa, qb, t)` 0x252D38, `lerp(dst, a, b, t)` 0x1D4ED8, `scale(dst, src, k)` 0x1D4DB8,
`quat_matrix(dst, q)` 0x252C28. `inv(n)` is `1.0 / from_int(n)` (cvt.s.w, div.s).

## 1. The VU0 register vf9

`euler` (0x18D9E0) reads vf9 before it writes it, in its y step. A lane read this way is multiplied
by +0, so only the sign of a zero in the result can depend on it. That happens when an angle is
exactly 0. Among the routines the pose step runs, only two write vf9 (code read of all their callees,
`jal` closure):
- `euler` itself, which leaves its z step's first row;
- `0x1D57C0` (the matrix product), which leaves row 1 of its first matrix (`lqc2 $vf9, 0x10($a1)`,
  read before the product is stored).

The port keeps one copy of vf9 (`vu0_vf9()`), written by those two table entries and by the body
writer, and read by `euler`. The diff tests seed it from the interpreter's vf9 at the call.

## 2. 0x183B88(F): extra nodes 0x55..0x6E (frame 0xB0)

1. `anim = (u16 F+0xEB8 & 0x4000) ? u32 F+0xEB0 : u32 F+0xEAC`.
2. For `k = 0x55 .. 0x6E`: `euler(nodes + 0x90k, u32 rig+0x1A0 + 0xCk)`, then the node's +0x30..0x38 =
   the three floats at `u32 rig+0x1A4 + 0xCk`.
3. Return if `anim == 0` or `u16 anim+4 != 0x26`.
4. `buf = 0x1D42770`. Return if `decode(buf, anim, u16 F+0xEB8 & 0x3FFF, f32 F+0xEB4) != 0`.
5. `kinds = anim + 8 + 4·u16 anim+2` (u16 per channel). `prev = u32 rig+0x1B0`.
6. If `w = u16 F+0xEBA` is non-zero: for `i = 0x25` down to 0, with `b = buf + 16i`, `p = prev + 16i`:
   `slerp(b, p, b, inv(w))` when `5 <= kind_i < 9`, else `lerp(b, b, p, inv(w))`.
7. For `i = 0x25` down to 0: `prev + 16i ← buf + 16i` (16 bytes).
8. `u32@(0x357BB8 + 4·side) = F+0xEB4` (float bits), `u32@(0x357BC0 + 4·side) = u16 F+0xEB8`,
   `u32@(0x357BC8 + 4·side) = u16 F+0xEBA`.
9. For `i = 0 .. 0x25`: `node = nodes + 0x90·u16@(0x2DA4E0 + 2i)`, `v = buf + 16i`, then the channel
   writer of §2.1 with `k_row = f32@0x355CB8`, `k_rows = f32@0x355CBC`, `k_all = f32@0x355CC0`,
   `k_trans = f32@0x355CC4`.

### 2.1 The channel writer (jump table 0x32A1F0; 0x2586A8 uses the same at 0x32A350)

On `kind` (other values: nothing):
- 1: `scale(node, node, k_row · v.x)`;
- 2: `scale(node+0x10, node+0x10, v.y · k_rows)`; 3: the same on row 2 with `v.z`;
- 4: rows 0, 1, 2 scaled by `v.x · k_all`, `v.y · k_all`, `v.z · k_all`;
- 5..8: `quat_matrix(node, v)`;
- 9..12 and 17..20: `scale(node+0x30, v, 1.0 · k_trans)`, then `node+0x3C = 1.0`;
- 13..16: nothing.

## 3. The hands

### 3.1 0x184028(F, h): one hand's 15 quaternions (frame 0xE0)

`buf = 0x1D429D0`, `ent = u16 F+0xECC+2h`, `bank = (ent & 0x4000) ? u32 F+0xEC0 : u32 F+0xEBC`,
`t = f32 F+0xEC4+4h`, `slot = 4h + 8·side`, `prev_i = u32 rig+0x1B4 + 16(15h + i)`. Caches:
`T = f32@0x1D42AC0`, `N = u32@0x1D42AE0`, `E = u32@0x1D42AD0`, each indexed by `slot`.
1. If `|T − t| < f32@0x355CC8` and `N == u16 F+0xED0+2h` and `E == ent`: for `i = 14` down to 0,
   `buf + 16i ← prev_i`; return.
2. Return if `decode(buf, bank, ent & 0x3FFF, t) != 0`.
3. If `n = u16 F+0xED0+2h` is non-zero: for `i = 14` down to 0, `slerp(buf_i, prev_i, buf_i, inv(n))`.
4. For `i = 14` down to 0: `prev_i ← buf_i`. Then `T = t`, `N = u16 F+0xED0+2h`, `E = ent`.

### 3.2 0x1842F8(F): the finger nodes (frame 0xE0, a matrix S at sp+0)

1. Identity at S (0x1D59D8). `0x184028(F, 0)`; for `i = 0..14`: `quat_matrix(nodes + 0x1EF0 + 0x90i, buf_i)`.
2. `0x184028(F, 1)`; for `i = 0..14`, `node = nodes + 0x2760 + 0x90i`: `quat_matrix(S, buf_i)`, then on the
   jump table 0x32A240 (entry B for `i` = 0, 3, 6, 9, 12, entry A otherwise):
   - A: negate S's floats at +4, +8, +0x14, +0x24, +0x18, +0x28; `node row 0 ← S row 0`;
     `scale(node+0x10, S+0x10, −1.0)`; `scale(node+0x20, S+0x20, −1.0)`.
   - B: negate S's floats at +4, +0x14, +0x24; `node row 0 ← S row 0`; `scale(node+0x10, S+0x10, −1.0)`;
     `node row 2 ← S row 2`.

## 4. 0x2586A8(F): the costume nodes (frame 0x110, a matrix R at sp+0)

`anim = (u16 F+0xEE0 & 0x4000) ? u32 F+0xED8 : u32 F+0xED4`. `paused = 0x1A8F70()`.
`fade = &f32@(0x357BE0 + 4·side)`. `count = &u32@(0x357BD8 + 4·side)`.
1. If not paused and `s16 F+0x40 == 4`: when `u8 F+0x271 != 0`, `fade = fade − 1.0`, and 0 if that is
   below 0; else `fade = fade + 1.0`, and 1.0 if that is above 1.0.
2. **Character 0x12** (`s16 F+0x42 == 0x12`):
   - `a = (f32 F+0xEDC · f32@0x355D80) / 60.0`; `R = 0x1D68C0(R, 0x251940(a))` (a y rotation).
   - `rec = u32 (rig + 0x204 + 0xB0·u32 rig+0x1EC) + 0xDE0 + 32·u32 rig+0x180`; `k = u32 rig+0x180 + 0x6F`;
     `node = u32 rig+0x19C`. While `i < s32 rig+0x184` (re-read each time): `euler(node, rig.1A0 + 0xCk)`;
     `node+0x30..0x38` = the floats at `rig.1A4 + 0xCk`; then on `kind = s32 rec+0x1C`, with `mode = s16
     F+0x40` and "zero" = `scale(node + r, node, 0)` for `r` = 0, 0x10, 0x20, 0x30:
     - 0x3E9: zero unless `mode == 4`;
     - 0x3E8: `scale(node, node, fade)` when `mode == 4`, else zero;
     - 0x3EA: zero when `mode == 4`;
     - any other kind below 0x44C (signed): `0x18DE08(node, node, R)`.
     Then `node += 0x90`, `k += 1`, `rec += 0x20`.
   - Unless paused: `F+0xEDC += 1.0`, and 0 if that is above 60.0. Return.
3. **Others:** the same euler/translation loop over `u32 rig+0x184` nodes from `u32 rig+0x19C`, with no
   kinds. If `s16 F+0x40 == 4`: `n = u32@(0x2DB2E8 + 0x30·side)`, and rows 0, 1, 2 of `n` are scaled by
   `fade`.
4. Return if `count == 0` or `u16 anim+4 == 0`. `decode(0x1D43710, anim, u16 F+0xEE0 & 0x3FFF,
   f32 F+0xEDC)`, its result ignored. Then as §2 steps 5–7 with `prev = u32 rig+0x1B8`, `count` channels,
   and `w = u16 F+0xEE2`.
5. For `i < count`: `idx = u32@(0x1D437B0 + 0x28·side + 4i)`; if non-zero, the channel writer (§2.1) on
   `nodes + 0x90·idx` with `k_row = f32@0x355D84`, `k_rows = f32@0x355D88`, `k_all = f32@0x355D8C`,
   `k_trans = 0.5`.

`s16 F+0x40` equals the character id in the captures (**inferred**: a second copy of it).

## 5. 0x251E30(side, B): the limb solve (frame 0x230)

`side` is unused. `B` is the bone block. Frame locals: V = sp (vector), X/Y/Z = sp+0x10/0x20/0x30
holding (1,0,0,1)/(0,1,0,1)/(0,0,1,1), NX/NY = sp+0x40/0x50 holding (−1,0,0,1)/(0,−1,0,1), Q = sp+0x60
and Q2 = sp+0x70 (quaternions), M = sp+0x80 (matrix; its rows 2 and 3 are A = sp+0xA0 and T = sp+0xB0),
N = sp+0xC0 (matrix), E = sp+0x100 (euler angles), Q3 = sp+0x110, Q4 = sp+0x120. Helpers:
`basisA` 0x251D00, `basisB` 0x251DA0, `vec_mat` 0x1D5750, `mat_mul` 0x1D57C0, `add4` 0x1D4CF8,
`dot` 0x1D4F78, `cross` 0x1D4F58, `normalize` 0x1D4E90, `quat_axis` 0x252B88, `quat_mul` 0x252F28,
`quat_from_matrix` 0x252FE0, `rigid_inverse` 0x1D58F0, `rot_z` 0x18DCC0, `sin` 0x1D4498,
`cos` 0x1D44E8, `acos` 0x297CA8, `atan2` 0x297EA8. Constants `K_xx = f32@0x355Bxx`.

### 5.1 Steps, in order

1. Identity at M; X, Y, Z, NX, NY as above; `vec_mat(V, B+0x2D0, B+0x390)`; `basisA(B+0x13B0, V, Y)`.
2. **clamp+(K_C8, −z)** (§5.2) on `B+0x2D0`. `basisB(N, V, B+0x2F0)`; N row 3 ← `B+0x300`;
   `mat_mul(M, N, B+0x360)`; `basisA(B+0x10E0, T, X)`; `scale(V, M, (B.420 · K_CC) / 3.0)`;
   `add4(V, T, V)`; `basisA(B+0x1170, V, NX)`.
3. **clamp−(K_D0, −z)** on `B+0x2D0`. `basisB(N, V, B+0x2F0)`; N row 3 ← `B+0x300`;
   `mat_mul(M, N, B+0x360)`; `scale(V, M, (B.420 · K_CC) / 3.0)`; `add4(V, T, V)`; `basisA(B+0x1050, V, Y)`.
4. Q4 = (0, 0, 1, 0); E = (K_D4, 0, K_D8, 0); **aim**(B+0x360) (§5.3) → `d`; `quat_mul(Q3, Q, Q2)`;
   **twist**(d, K_DC, negated) into `B+0x1440` (§5.4).
5. `add4(V, B+0x380, B+0x1460)`; `basisB(B+0x14D0, B+0x360, V)`;
   `rot_z(B+0x1680, atan2(B.3F4, B.3F0) · −0.5)`.
6. E = (K_E4, 0, 0, 0); **aim**(B+0x480); `quat_mul(Q, Q, Q2)`; `quat_matrix(M, Q)`;
   `rigid_inverse(M, M)`; `mat_mul(M, M, B+0x480)`; T's x, y, z = 0; `mat_mul(B+0x15F0, B+0x3F0, M)`;
   `add4(V, B+0x1610, B+0x410)`; `basisB(B+0x1560, B+0x3F0, V)`.
7. The second limb: `vec_mat(V, B+0x510, B+0x5D0)`; `basisA(B+0x1710, V, Y)`; **clamp+(K_E0, z)** on
   `B+0x510`; `basisB(N, V, B+0x530)`; N row 3 ← `B+0x540`; `mat_mul(M, N, B+0x5A0)`;
   `basisA(B+0x1290, T, NX)`; `scale(V, M, (B.660 · K_E8) / 3.0)`; `add4(V, T, V)`;
   `basisA(B+0x1320, V, X)`.
8. **clamp−(K_EC, z)** on `B+0x510`; `basisB(N, V, B+0x530)`; N row 3 ← `B+0x540`;
   `mat_mul(M, N, B+0x5A0)`; `scale(V, M, (B.660 · K_E8) / 3.0)`; `add4(V, T, V)`;
   `basisA(B+0x1200, V, Y)`.
9. Q4 = (0, 0, 1, 0); E = (K_F0, 0, K_F4, 0); **aim**(B+0x5A0) → `d`; `quat_mul(Q3, Q, Q2)`;
   **twist**(d, K_F8, not negated) into `B+0x17A0`.
10. `add4(V, B+0x5C0, B+0x17C0)`; `basisB(B+0x1830, B+0x5A0, V)`;
    `rot_z(B+0x19E0, atan2(B.634, B.630) · −0.5)`.
11. E = (K_FC, 0, 0, 0); **aim**(B+0x6C0); `quat_mul(Q, Q, Q2)`; `quat_matrix(M, Q)`;
    `rigid_inverse(M, M)`; `mat_mul(M, M, B+0x6C0)`; T's x, y, z = 0; `mat_mul(B+0x1950, B+0x630, M)`;
    `add4(V, B+0x1970, B+0x650)`; `basisB(B+0x18C0, B+0x630, V)`.
12. **chain**(B+0x7E0) into `B+0x1A70` / `B+0x1B90` (§5.5); `add4(V, B+0x800, B+0x1A90)`;
    `basisB(B+0x1B00, B+0x7E0, V)`; `rot_z(B+0x1C20, atan2(B.874, B.870) · −0.5)`.
13. **chain**(B+0xA20) into `B+0x1CB0` / `B+0x1DD0`; `add4(V, B+0xA40, B+0x1CD0)`;
    `basisB(B+0x1D40, B+0xA20, V)`; `rot_z(B+0x1E60, atan2(B.AB4, B.AB0) · −0.5)`.

### 5.2 clamp±(lim, ±z) on a row R

`V ← R` (16 bytes). `r = atan2(V.y, −V.z)` for "−z", `atan2(V.y, V.z)` for "z". For "+", when
`lim < r`; for "−", when `r < lim`: `d = sqrt(V.y·V.y + V.z·V.z)`, `V.y = sin(lim) · d`, then
`V.z = (−cos(lim)) · d` for "−z" and `cos(lim) · d` for "z".

### 5.3 aim(to)

`euler(M, E)`; `quat_from_matrix(Q, M)`; `d = dot(M, to)`; `cross(V, to, M)`; `normalize(V, V)`;
`quat_axis(Q2, V, acos(d))`. Returns `d`.

### 5.4 twist(d, k, negated) into `out`

If `d < 0`: `quat_axis(Q2, V, −acos(−d))`; `quat_mul(Q2, Q, Q2)`; Q4 = (0, 0, 1, 0);
`quat_mul(Q2, Q4, Q2)`; `g = dot(B+0x360, A)`, negated when "negated"; `t = g·k + k`, and 1.0 if `t`
is above 1.0; `slerp(Q3, Q2, Q3, t)`. In both cases: `quat_matrix(out, Q3)`.

### 5.5 chain(dir) into out1, out2

Q3 = (1, 0, 0, 0); `cross(Q4, dir, Q3)`; `normalize(Q4, Q4)`; `quat_axis(Q, Q4, acos(dot(Q3, dir)))`;
`quat_matrix(out1, Q)`; `quat_axis(Q, Q4, acos(dot(Q3, dir)) · 0.5)`; `quat_matrix(out2, Q)`.

The dot products in §5.3 and §5.5 can round past ±1. acosf then takes its error path: it returns
+0 and sets errno (sdk_libm.md).

## 6. Verification

- Diff tests (tools/diffharness/diff_skeleton_steps.cpp): `extra_nodes`, `hand_quats`, `hands`,
  `costume_nodes` and `limb_solve` on practice_mode, mid_fight2 (character 4: costume nodes, the fade)
  and tekken_force (character 0x12). They randomise the animation times, blend counts, bank flags,
  side caches, the fade and the limb rows.
- `skeleton_eval` and `skeleton_eval_blend` (diff_contact.cpp) run all of them in place. The blend
  test (E74 on, weights in [0, 1]) is what exposed the two libm paths above on tekken_force: a dot
  product past 1 gives acosf's error path, and the saturated angle 0x7FFFFFFF that follows reaches
  sinf/cosf's Payne-Hanek band (sdk_libm.md "Large arguments").
- Mutation checks (one change at a time, practice_mode, mid_fight2 and tekken_force): the 0x26
  channel check, the hands' table entry choice, the 0x3E9 kind, the 59/60 counter wrap, the
  twist's dot negation, the 0x357BC8 store, the cache epsilon's strict compare, both sides of
  the 0x44C bound and the fade clamp are all caught.
