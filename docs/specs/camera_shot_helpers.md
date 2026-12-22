# Camera shot helpers: 0x215E88, 0x21D9E0, 0x21E310

Three internal camera routines that the shot selector `0x2172E0` (and, for two of them,
the other `0x218xxx–0x21Fxxx` camera routines) runs as original code. None is a census
entry of its own — they only run through their callers — but each is ported so the shot
selector port has no original code below it. Facts from `build/re/disasm.s`; the
disassembly with resolved branch targets is in `build/dis_215E88.txt`, `build/dis_21D9E0.txt`,
`build/dis_21E310.txt`.

All three were verified against the interpreter by the diff test `camera_shot_helpers`
(fuzzed save state, `tools/diffharness/diff_camera_shot_helpers.cpp`).

## 1. `0x215E88` — the FOV look-at builder (55 insns, frame 0x70)

Callers: `0x21E310` only. `(a0 = dst64, a1 = eye, a2 = target, f12 = fov_degrees)`;
no return value.

1. `f12 = f12 · f32@0x3554E8 · 0.5 / 180.0` — the half-angle in radians
   (`0x3554E8` = π in every capture). Then `jal 0x297C20` (SDK `tanf`): **the result is
   discarded** — `f0` is overwritten by the `lwc1` at `0x215F0C` before any use. The call
   is a pure no-op; the port calls `sdk::tanf` and drops the value.
2. The 16 bytes at `0x317A60` (the up quad `(0, −1, 0, 1)`, same source as
   `camera_view.md`) are copied to `sp+0x00` with a plain `sd` pair (no alignment mask).
3. The eye quad: `lq $v0, 0($a1)` / `sq $v0, 0x10($sp)` — 16 bytes from `eye & ~15`
   (the `lq` masks the low 4 bits) to `sp+0x10`.
4. `dir = target − eye` per component (`x` at `0x215F18`, `y` at `0x215F20`, `z` first at
   `0x215F04`) stored at `sp+0x20..0x28`, and `1.0` at `sp+0x2C` (the `jal`'s delay slot).
5. `flow_lookat_matrix(dst, p = sp+0x10, dir = sp+0x20, up = sp+0x00)` (`jal 0x1D5DF0`).

## 2. `0x21D9E0` — the shot-pair blend and push-out (114 insns, frame 0xA0)

Callers: `0x2172E0`, `0x218888`, `0x218A58`, `0x219858`, `0x21A190`, `0x21AE20`,
`0x21B4B8`, `0x21BFF8`, `0x21F858`.
`(a0 = ignored — callers pass 0x2CA540, a1 = outA, a2 = outB, a3 = X, t0 = Y, t1 = Z,
t2 = W, t3 = flag, f12, f13, f14 = w)`; returns `f0`.

With `u = 1.0 − w` (`f22`, `0x21DA30`):

1. `outA.xyz = X·w + Z·u` (mul then add per lane), `outA.w = 1.0` (`0x21DA78`).
2. `outB.xyz = Y·w + W·u`, `outB.w = 1.0` (`0x21DAC4`). The `outB.z` store rides the
   `beqz $t3` delay slot (`0x21DAD4`), so it happens on both paths.
3. Return value `f0 = f12·w + f13·u` (`f24`, computed at `0x21DA48`, returned at
   `0x21DB70`).
4. If `t3 == 0` the function ends there. Otherwise:
   - `d0 = flow_dist_3d(X, Y)` and `d1 = flow_dist_3d(Z, W)` (`jal 0x21CA58` twice,
     `a0 = 0x2CA540` ignored), `d = d0·w + d1·u` (the second `mul.s` and the `add.s`
     ride delay slots: `0x21DB04`, `0x21DB0C`, `0x21DB1C`).
   - `v = outA − outB` (`vec::sub4_to` at `sp+0x00`), `normalize3_to`, `quad_scale3` by
     `d` (`f12 = f20` via the `mov.s` at `0x21DB2C`).
   - `outA = outB + v` per lane — the base is **outB**, not the old outA (`0x21DB40`
     loads `0(s2)`), and `outA.w = 1.0` again (`0x21DB64`).

So with the flag the blended first point is placed at exactly the blended distance `d`
from the blended second point, along the line between them.

**Frame side effects (stale-stack contract).** The prologue saves `f20..f24` at
`[base+0x70..0x90]` and `s0..s4`/`ra` at `[base+0x10..0x60]` (base = caller sp − 0xA0); the
two `jal fn_0021CA58` (frame 0x20) leave the squared-difference quad at `[base−0x20..−0x14]`
and the saved-ra pair 0x21DAF0/0x21DB04 at `[base−0x10]`. `fn_0021B4B8` (unported, called
later from the shot record's tail) reads some of these slots back as float inputs — see
`docs/specs/camera_shot_select.md` §7.1. The port reproduces the `fn_0021CA58` frame bytes
(the `dist_jal` lambda in `camera_shot_blend`); the caller's f23/f24 saves are written by
the selector port at its call site. Verified by `camera_director` (full-stack restore, all
captures): without them the director test NaNs at 0x2CA818.

## 3. `0x21E310` — the shot distance metric (172 insns, frame 0x140)

Callers: `0x2172E0`, `0x219858`, `0x21A190`, `0x21AE20`.
`(a0 = ignored, a1 = M, a2 = P, a3 = obj1, t0 = obj2, f12 = fov)`; returns `f0` (float).

`M` is the eye point of the look-at (through §1); `P` is the pivot vec3; `obj1`/`obj2`
are objects whose `s16@+0x3C` selects a row of the shot table at `0x2CA540` (the record
the shot record routine `0x21E678` maintains).

1. `pos1 = flow_copy16_by_3c(sp+0x40, 0x2CA540, obj1)`,
   `pos2 = flow_copy16_by_3c(sp+0x50, 0x2CA540, obj2)` (`jal 0x21D770` twice).
2. Each point is pushed 500.0 horizontally away from `P` (`f20 = 500.0`; `v.y` zeroed
   **after** the subtraction): `v = pos − P` (`vec::sub4_to` at `sp+0xA0`), then `v.y = 0`
   (`sw $zero, 0xA4($sp)`) and `v.w = 1.0` (`swc1 $f21, 0xAC($sp)`) — the writes swap
   order between the two blocks but the effect is the same — `normalize3_to`,
   `quad_scale3` by 500.0, `pos += v`. The `mov.s $f12, $f20` (500.0) at `0x21E3CC` is
   the **first** `quad_scale3`'s delay slot (`jal 0x21E3C8`) — delay slots run before the
   callee's first instruction — so **both** pushes scale by 500.0.
3. `M2 = §1(dst = sp+0x00, eye = M, target = P, fov)` — the `daddu $a0, $sp` at `0x21E434`
   is that jal's delay slot, so the 64-byte look-at matrix lands at the frame base.
4. `q1 = vec_mat_to(sp+0x60, mat = sp+0x00, src = pos1)` and
   `q2 = vec_mat_to(sp+0x70, mat = sp+0x00, src = pos2)` — **both** projections use the
   look-at matrix `M2` (`daddu $a1, $sp` rides each `jal 0x1D5750`'s delay slot); the
   results land inside `M2` at `sp+0x60..0x7F` (rows 2–3, dead after the read).
5. Each of `q1.xyz`, `q2.xyz` is scaled by `1/16` (`f4 = 0x3D800000`) and `cvt.w.s`
   (chop-and-saturate, `ee::to_int`); the six ints go to dead frame words
   (`0x80 = q1.x`, `0x90 = q2.x`, `0x84 = q1.y`, `0x94 = q2.y`, `0x88 = q1.z`,
   `0x98 = q2.z`).
6. `fx = |cvt.s.w(q2.x_int − q1.x_int)|` (integer `subu` first, then `cvt.s.w`, then the
   `c.lt.s`/`bc1tl`+`neg.s` absolute value), `fy = |cvt.s.w(q2.y_int − q1.y_int)|`.
7. `fx = fx · 4000.0 / 270.0 − (−1120.0)`, `fy = fy · 4000.0 / 100.0`
   (`0x457A0000`, `0x43870000`, `0xC48C0000`, `0x42C80000`).
8. `f = (fy < fx) ? fx : fy` (the `c.lt.s`/`bc1f` pair at `0x21E544` with the `mov.s`
   delay slot — a max, NaN taking the `fy` side); then `f = max(f, 4000.0)`
   (`bc1tl` at `0x21E568`), then `f = min(f, f32@0x355780)` (`bc1tl` at `0x21E57C`;
   `0x355780` = 100000.0 in every capture). Return `f`.

## Traps found while porting

- The `tanf` result in §1 is **discarded** — a literal port that "uses" it diverges.
- §3's projection matrix is the look-at matrix at `sp+0x00`, not the entry `M` and not
  stale stack — the `daddu $a0, $sp` and both `daddu $a1, $sp` ride jal delay slots.
- §2's final add bases on `outB`, not on the just-written `outA`.
- §3's push zeroes `v.y` **after** the subtraction (horizontal-only push) and the two
  blocks write `y`/`w` in opposite order.
- The `lq` eye copy in §1 reads from `eye & ~15`, not `eye`.
