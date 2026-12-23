# Yaw chain: 0x1A0D40 via 0x184A98 / 0x1844D8 (verified 2026-12-04, ported in core/sdk/vu0.* and core/fight/yaw.*)

The reaction yaw step of `fn @ 0x1A25A8`. All facts transcribed from the raw disassembly and
probed in the interpreter (VU0 included). It uses the ported `acosf` (`fn @ 0x297CA8`)
and a scalar model of the VU0 ops below - every op used here is plain `ee_float` arithmetic
(`madd`/`msub`/`sqrt` included), no VU0 pipeline subtleties beyond the lane masks.

## fn @ 0x1A0D40(fighter, source, float t) -> float (0x1A0D40..0x1A0DDC)

`mode = lw fighter+0x4C`; mode not in {0, 6} -> return 0.0f. Else `fn @ 0x182820(fighter)`
(result unused; it is a pure query - `fn @ 0x1BB590` only reads the global at `0x357830`);
`b = (t <= 0.0f) ? 0.0f : t - 1.0f` (`c.le.s` at `0x1A0D84`, the `<= 0` path sets f20 = 1.0
and the `jal` delay slot at `0x1A0DB0` subtracts 1.0); `fn @ 0x184A98(source, &frame[0],
fighter, b)`; return `fn @ 0x1844D8(&frame[0x20])`. The quaternion (4 words) lands at
frame+0x20; `0x184A98` writes nothing else in the caller's frame - its matrix block and
intermediate quaternions live on its own stack.

## fn @ 0x184A98(src, out, fighter, float t) (0x184A98..0x184D2C)

1. `modff(t)` -> `f22 = frac`, int at frame+0x60.
2. Gate (`0x184AD8..0x184B30`): with `mode = lw fighter+0x4C` and "live" meaning
   `lw 0x2DFBBC` in {0x2DFC44, 0x2DFC84}: mode == 0 and mode >= 8 (the branch at `0x184AE4`
   skips the `sltu` at `0x184AEC`, the delay slot leaves `a0 = 0`) take the frac gate directly
   (`frac < [0x355AF0]` -> single row, else two rows); modes 1..7 go through the live check -
   dead -> single row, live -> frac gate. (`[0x355AF0]` = 1e-5.)
3. Single row (`0x184B38..0x184BC8`): `n = trunc(t)` (cvt.w.s of the original t);
   `keyframe_row_decode(src, 0x2D96A0, n, 9)`; with `k = [0x355AF4]` (= pi) and 2^-15
   (`0x38000000`):
   - `fn @ 0x1D68C0(&frame[0x20], float(s16 0x2D96AC) * k * 2^-15)`
   - `fn @ 0x1D5C60(&frame[0x20], &frame[0x20], float(s16 0x2D96AE) * k * 2^-15)`
   - `fn @ 0x252B88(out+0x20, &frame[0x40], float(s16 0x2D96B0) * k * 2^-15)`
   (`frame+0x40` is the third quad of the matrix block: `0x1D68C0`/`0x1D5C60` write 64 bytes
   at frame+0x20, so `&frame[0x40]` = matrix row 2.)
4. Two rows (`0x184BCC..0x184D04`): `n = trunc(t)` - the `bc1f` delay slot at `0x184B34`
   reloads `f0` with `modff`'s integer part (from `frame+0x60`), which `0x184BD8` then
   converts; rows `n` and `n+1` decoded to `0x2D96A0`/`0x2D9CA0`; with `k = [0x355AF8]`
   (= pi) each row `r` contributes:
   `fn @ 0x1D68C0(&frame[0x20], r[1]*k*2^-15)`, `fn @ 0x1D5C60(&frame[0x20], &frame[0x20],
   r[2]*k*2^-15)`, `fn @ 0x252B88(qdst, &frame[0x40], r[3]*k*2^-15)` with `qdst = &frame[0]`
   for row n and `&frame[0x10]` for row n+1 (`frame+0x40` = row 2 of the matrix just built);
   then `fn @ 0x252D38(out+0x20, &frame[0x00], &frame[0x10], frac)`.

## VU0 helpers (all probed; interpreter lane semantics are the reference)

- `fn @ 0x1D4DB8(dst, src, f12)`: `dst[0..3] = src[0..3] * f12` (lqc2/qmtc2/vmulx.xyzw/sqc2).
- `fn @ 0x1D4DD8(dst, src, f12)`: `dst[0..2] = src[0..2] * f12`, `dst[3] = src[3]`
  (vmulx.xyz).
- `fn @ 0x1D4C60(f12 = x)` -> `vf28 = (sin x, cos x, 0, 0)`:
  `a = (x < 0) ? x + pi/2 : pi/2 - x` (pi/2 float at `0x35515C`); `a2 = a*a`;
  `y = a + ((c3*a)*a2) + ((c2*a)*a2)*a2 + ((c1*a)*a2)*a2 + ((c0*a)*a2)*a2` accumulated in
  that order (adds after each term); table at `0x2B6330` = `c0 = 0x362E9C14, c1 = 0xB94FB21F,
  c2 = 0x3C08873E, c3 = 0xBE2AAAA4` (the public Sony VU0 sinf coefficients);
  `s2 = msub(1.0f, y, y)` (ACC.y = 1 via `vaddaw.y`, `vmsuby.y`); `q = sqrt(s2)` (`vsqrt` =
  single rounded `ee::sqrt` in the interpreter); `sin = (x < 0) ? -q : q` (`vsubq`/`vaddq`
  picked by the x<0 flag). Interpreter facts: `qmtc2.ni` writes the GPR's 4 words (x = the
  value, yzw = 0); `vmr32.w` copies lane x to lane w (lane rotate).
- `fn @ 0x1D4450(f12 = x)` -> `f0`: the same table as a plain-FPU sine polynomial (the callers
  reduce the angle into ±pi/2 first: `0x1D4498` and `0x1D44E8` subtract it from pi/2 or add
  pi/4, at `0x355150`/`0x355154`/`0x355158`). `x2 = x·x`, `x3 = x2·x`, then one more `·x2` per
  power up to `x9`; the FPU accumulator runs `acc = 0 + x`, `acc += x3·c3`, `acc += x5·c2`,
  `acc += x7·c1` (`adda.s`/`madda.s`) and `f0 = x9·c0 + acc` (`madd.s`). Ported as
  `t4r::sdk::sin_poly`, diff test `sdk_sin_poly`.
- `fn @ 0x1D44E8(f12 = x)` -> `f0`: `cos` through that polynomial — `c = 0x355158` (pi/2),
  `a = (x < 0) ? x + c : c - x` (`c.lt.s` against +0), result `sin_poly(a)`. Ported as
  `t4r::sdk::cos_poly`, diff test `sdk_cos_poly`.
- `fn @ 0x1D68C0(dst, f12 = A)`: `(s, c) = 1D4C60(A)`; writes the 4x4 Y-rotation matrix:
  rows `+0x00 (1,0,0,0)`, `+0x10 (0,c,s,0)`, `+0x20 (0,-s,c,0)`, `+0x30 (0,0,0,1)`.
- `fn @ 0x1D5C60(dst, src, f12 = A)`: loads 4 quads from src; `(s, c) = 1D4C60(A)`; per row
  `v` (all four): `acc.x = s * v.z; acc.z = c * v.z; v.x' = madd(acc.x, c, v.x);
  v.z' = madd(acc.z, -s, v.x)` (original v.x; reads snapshot before writes) - a Y-rotation
  composition `(x,z) <- (c*x + s*z, c*z - s*x)` per row. Stores 4 quads to dst.
- `fn @ 0x1D5BF0(dst, src, f12 = A)`: the (y,z) sibling of `0x1D5C60` — same shape with
  `vf28.z = s`, `vf29.y = -s`, `vf29.z = c`: per row `acc.y = c * v.y; acc.z = s * v.y;
  v.y' = madd(acc.y, -s, v.z); v.z' = madd(acc.z, c, v.z)` — an X-rotation composition
  `(y,z) <- (c*y - s*z, s*y + c*z)` per row, x and w unchanged (ported: `sdk::rot_x_compose`).
- `fn @ 0x1D5CD0(dst, src, f12 = A)`: the (x,y) sibling — same shape with `vf29.y = c`,
  `vf29.x = s`, `vf28.x = -s`: per row `acc.x = c * v.x; acc.y = s * v.x; v.x' = madd(acc.x,
  -s, v.y); v.y' = madd(acc.y, c, v.y)` — a Z-rotation composition `(x,y) <- (c*x - s*y,
  s*x + c*y)` per row, z and w unchanged (ported: `sdk::rot_z_compose`).
- `fn @ 0x252B88(dst, axis, f12 = theta)`: `h = theta * 0.5`; `fn @ 0x1D4DD8(dst, axis,
  sinf(h))`; `dst+0xC = cosf(h)` (recomputed with fresh `sinf`/`cosf` calls, `0x252BD4..
  0x252C08` recomputes the same values - same bits). Quaternion `(axis.xyz * sin(h), cos(h))`.

## fn @ 0x252D38(dst, qa, qb, f12 = frac) - quaternion slerp (0x252D38..0x252F24)

`dot = qa[0]*qb[0] + qa[1]*qb[1] + qa[2]*qb[2] + qa[3]*qb[3]` (sequential adds); clamp to
[-1, 1] (`dot > 1` -> 1, `< -1` -> -1). If clamped > 0: `th = acosf(clamped)`,
`wa = sinf(th*(1-frac))`, `wb = sinf(th*frac)`; else `th = acosf(-clamped)`,
`wa = sinf(th*(1-frac))`, `wb = -sinf(th*frac)`. If `|th| < [0x355C00]` (= 1e-5): copy qa to
dst (4 floats). Else `inv = 1.0f / sinf(th)` and `dst[i] = (qa[i]*wa + qb[i]*wb) * inv`.
(The delay-slot order at `0x252E00..0x252E0C`/`0x252E2C..0x252E34` assigns wa/f22 = the first
sinf result, wb/f21 = the second, negated on the negative path.)

## fn @ 0x1844D8(m) -> float and fn @ 0x252C28(out, m) (0x252C28..0x252D34)

`0x1844D8`: `fn @ 0x252C28(&local[0], m)` then `return atan2f(-local[8], local[0])`
(`neg.s` in the `jal` delay slot at `0x1844F8`). `0x252C28` reads `m[0..3]` only (the scalars
`m[0]`, `m[1]`, `m[2]` plus three `1D4DB8` quad reads of `m[0..3]`), builds scratch
`scr0[0..3] = m[0..3]*m[0]`, `scr1[0..3] = m[0..3]*m[1]`, `scr2[0..3] = m[0..3]*m[2]`,
then writes (verified word by word against `0x252C6C..0x252D24`, `q = m[0..3]`):

```
out[0x00] = 1 - 2*(q1*q1 + q2*q2)      out[0x0C] = 0
out[0x04] = 2*(q1*q0 - q3*q2)          out[0x1C] = 0
out[0x08] = 2*(q2*q0 + q3*q1)          out[0x2C] = 0
out[0x10] = 2*(q1*q0 + q3*q2)          out[0x3C] = 1.0f
out[0x14] = 1 - 2*(q0*q0 + q2*q2)
out[0x18] = 2*(q2*q1 - q3*q0)
out[0x20] = 2*(q2*q0 - q3*q1)
out[0x24] = 2*(q2*q1 + q3*q0)
out[0x28] = 1 - 2*(q0*q0 + q1*q1)
```

Each `1 - 2*x` is `(1.0f - x) - x` with `x` the summed product pair (one `add`, then two
`sub`s, per the disassembly); each `2*x` is `x + x`. After `0x252C28` returns, `0x1844D8`'s
`local[0]` = `out[0]` and `local[8]` = `out[8]`, so the yaw = `atan2f(-(2*(q2*q0 + q3*q1)),
1 - 2*(q1*q1 + q2*q2))`.

## Port plan

`acosf` (`0x297CA8`) first (sdk, diff test); then `core/sdk/vu0.{h,cpp}`: `vu0_sincos`
(`1D4C60`), `rot_y_write` (`1D68C0`), `rot_y_compose` (`1D5C60`), `quad_scale` (`1D4DB8`/
`1D4DD8`); then `core/fight/yaw.cpp`: `quat_axis` (`252B88`), `quat_slerp` (`252D38`),
`quat_to_yaw` (`252C28`+`1844D8`), `yaw_params` (`184A98`), `reaction_yaw` (`1A0D40`).
Diff test each against the interpreter (VU0 state is modelled; fighters/rows as in the
follow tests). The `0x355AF4/AF8` scale is pi, `0x355AF0/0x355C00` are 1e-5, `0x35515C` is
pi/2 - all verified ROM floats.
