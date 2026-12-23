# SDK libm: atan2f and atanf (verified)

The SDK's single-precision `atan2f`/`atanf` (Sun/fdlibm-style libm, labelled `sdk` by
`tools/re`). Ported in `core/sdk/atan2.cpp` (`t4r::sdk::atan2f`, `t4r::sdk::atanf`, raw float
bits in and out, every arithmetic step through the shared PS2 float model `t4r::ee`); diff tests
`sdk_atan2` / `sdk_atanf`. Called from the fight code via the wrapper (e.g. the facing update,
`docs/specs/frame_data.md` "Facing").

| Routine | Address | Role |
| --- | --- | --- |
| atan2f wrapper | `fn @ 0x297EA8` | `f12` = y, `f13` = x → `f0`; error handling around the core |
| atan2 core | `fn @ 0x2989F8` | the quadrant logic and the special cases |
| atanf | `fn @ 0x2976E0` | long odd series with reduction (below) |
| fabsf | `fn @ 0x297A70` | `f0 = \|f12\|` by integer AND |
| isnanf | `fn @ 0x29A3A0` | 1 for NaN only: `(0x7F800000 − (bits & 0x7FFFFFFF)) >> 31` |

## Constants (`.data`, read from the disc image)

- `0x353760` atanhi[4] = `3eed6338 3f490fda 3f7b985e 3fc90fda` — atan(0.5), π/4, atan(1.5), π/2.
- `0x353770` atanlo[4] = `31ac3769 33222168 33140fb4 33a22168` — positive corrections.
- `0x353780..0x3537A8` series[11] = `3eaaaaab be4ccccd 3e124925 bde38e38 3dba2e6e bd9d8795
  3d886b35 bd6ef16b 3d4bda59 bd15a221 3c8569d7` (odd-power series coefficients, ~1/3, −1/5, …).
- `0x34222168` pio4lo (immediate), π = `0x40490fda`, π/2 = `0x3fc90fdb`, π/4 = `0x3f490fdb`,
  3π/4 = `0x4016cbe4` (immediates in the core).
- `0x353884` = `3f800000` — the slot the core returns for atan2(−finite, +inf); it holds **1.0f**,
  not −0.0f (verified by probe: `--call 297EA8 b:BF800000 b:7FF00000` → `f0 = 3F800000`).
- `0x353D2C` = 1 — the libm version global the wrapper reads (≠ −1, so error checks are on).

## atan2f wrapper `fn @ 0x297EA8` (verified)

`ret = core(y, x)`. With the version global ≠ −1: if `isnanf(x)` or `isnanf(y)` → return `ret`;
if `x != 0` or `y != 0` → return `ret`. So the return value is always the core's — **except**
when both are zero (any signs): then the wrapper builds a DOMAIN exception ("atan2f") and calls
the error handlers (`fn @ 0x29A290`, errno via `fn @ 0x2A1868` = EDOM, `fn 0x2A1868` returns
`u32@0x304B94`, the libc block whose word +0 is errno; ported: `sdk::errno_location`, diff test
`sdk_errno_location`, `fn @ 0x29DEC0`) and
returns their `f0`, which is **+0.0** (verified: all four sign combinations of (±0, ±0) return
`0x00000000`). The port reproduces the return value only; the errno write is not ported, so
callers that diff whole RAM must not feed it (0, 0).

## atan2 core `fn @ 0x2989F8` (verified)

With `hx = |y|`, `hy = |x|` (integer AND), quadrant `q = (y < 0) | (x < 0 ? 2 : 0)`:

1. `hy` or `hx` > `0x7F800000` (NaN) → `x + y`.
2. `x == 1.0f` → `atanf(y)`.
3. `y == ±0`: `q == 2` → +π, `q == 3` → −π, else → `y` (±0).
4. `x == ±0` (y ≠ 0): → ±π/2 by the sign of y.
5. both infinite: `q` 0/1/2/3 → `3f490fdb bf490fdb 4016cbe4 c016cbe4`.
6. `x` infinite, `y` finite: `q` 0/1/2/3 → `+0`, `0x3F800000` (see constants), +π, −π.
7. `y` infinite, `x` finite (`beq` at `0x298BE0` back into the ±π/2 block): → ±π/2 by the sign of y.
8. both finite and nonzero, `x != 1`: `d = (int)(hx − hy) >> 23` (arithmetic):
   - `d ≥ 61` (|y| ≫ |x|): `v = 0x3FC90FDC` (one ulp above π/2).
   - `x < 0` and `d < −60` (|x| ≫ |y|): `v = 0`.
   - else `v = atanf(|y / x|)` (float divide, then fabsf).
   Then `q` 0 → `v`; 1 → `−v`; 2 → `π − (v − 0x34222168)`; 3 → `(v − 0x34222168) − π`.

## atanf `fn @ 0x2976E0` (verified)

With `ax = |x|`:

- `ax > 0x507FFFFF`: NaN (`ax > 0x7F800000`) → `x + x`; infinity → ±(`atanhi[3] + atanlo[3]`)
  by the sign of x (`x <= 0` takes the negative branch).
- `ax > 0x3EDFFFFF` (0.4375): reduce to `atanhi[a0] + atan(xr)`:
  | range | a0 | xr |
  | --- | --- | --- |
  | `ax > 0x3F97FFFF` (1.1875), `ax > 0x401BFFFF` (2.4375) | 3 | `−1 / ax` |
  | `ax > 0x3F97FFFF`, else | 2 | `(ax − 1.5) / (1.5·ax + 1)` |
  | `ax > 0x3F2FFFFF` (0.6875) | 1 | `(ax − 1) / (ax + 1)` |
  | else | 0 | `(2·ax − 1) / (ax + 2)` |

  `r = poly(xr, xr²)`; result = `atanhi[a0] − (r − atanlo[a0] − xr)`, then the sign of x.
- `ax ≤ 0x30FFFFFF`: return `x` (the original tests `1.0f < x + 0x7149F2CA`, which is always
  true in this range).
- else: `r = poly(x, x²)`; return `x − r` (signed x, no reduction).

`poly(x, z)` with `p = z²` (the two interleaved Horner chains at `0x297898..0x297928`, C = the
11 coefficients): `r = x · (z · S_hi + S_lo)` where
`S_hi = C0 + p(C2 + p(C4 + p(C6 + p(C8 + p·C10))))` and
`S_lo = p(C1 + p(C3 + p(C5 + p(C7 + p·C9))))`.

All thresholds are integer `slt` against `lui/ori` immediates (the `…FFFF` values are exact;
Ghidra rounds them to the next round float). Every float step (add/sub/mul/div, the `x + x`
NaN results) goes through the PS2 FPU model, so the port and the interpreter agree bit for bit.

## SDK libm: sinf/cosf (verified, 2026-12-04)

| Routine | Address | Role |
| --- | --- | --- |
| cosf wrapper | `fn @ 0x297988` | `f12` = x -> `f0`; direct kernel or reduce + quadrant |
| sinf wrapper | `fn @ 0x297B30` | same shape, sin/cos swapped per quadrant |
| range reducer | `fn @ 0x298F30` | `__ieee754_rem_pio2f`: `f12` = x, `a0` = out ptr; returns n, stores r at `[a0]`, c at `[a0+4]` |
| Payne-Hanek | `fn @ 0x2995A0` | `__kernel_rem_pio2f`, for finite `|x| > 0x43490F80` (201.060546875); helpers scalbnf `0x29A3C8`, floorf `0x29A2B8`, copysignf `0x29A528` |
| cos kernel | `fn @ 0x299448` | `__kernel_cosf(x, y)`; its 3rd arg is ignored (re-derived from `|x|`) |
| sin kernel | `fn @ 0x299EF0` | `__kernel_sinf(x, y, flag)`; flag = 1 after reduction, 0 for the direct call |
| fabsf | `fn @ 0x297A70` | integer AND of the sign bit |

Wrappers (`0x297988`/`0x297B30`): with `ax = bits & 0x7FFFFFFF`, `ax <= 0x3F490FD8` calls the
kernel directly (`y = 0`, sin with flag 0); `ax > 0x7F7FFFFF` (inf/NaN) returns `x - x`; else
reduce and dispatch on `n & 3`: cos = `+cos(r,c) / -sin(r,c) / -cos(r,c) / +sin(r,c)` for
quadrants 0..3 (`0x2979EC..0x297A64`), sin = `+sin / +cos / -sin / -cos` (`0x297B94..0x297C10`).

Reducer bands (`0x298F60..0x2992F4`), all thresholds integer `slt` on the `|x|` bits:

1. `ax <= 0x3F490FD8`: n = 0, r = x, c = 0.
2. `ax <= 0x4016CBE3`: n = +1 (x > 0) or -1. For x > 0 subtract pi/2 words, for x < 0 add them:
   normally `r = (x - pio2_1) - pio2_1t`; when `(ax & 0xFFFFFFF0) == 0x3FC90FD0` (x within
   16 ulps of pi/2) the three-word split `(x - pio2_1) - pio2_2t - pio2_3t` is used instead.
   c is the exact residual: `c = (f12 - r) + c_word` with f12 the running subtraction.
3. finite `ax <= 0x43490F80`: `n = trunc(ax * 0x3F22F984 + 0.5f)` (cvt.w.s truncates);
   `f4 = ax - n*pio2_1`, `f3 = n*pio2_1t`, `r = f4 - f3`. If `n < 32` and `(ax & 0xFFFFFF00)`
   differs from the table word at `0x353BB0 + 4*(n-1)` the pair (r, `c = (f4 - r) - f3`) is
   final. A table **match** (or any `n >= 32`) means cancellation and runs the correction
   levels: when `exp(ax) - exp(r) >= 9` fold in `n*pio2_2t`/`n*pio2_3t` (level 2,
   `0x29914C..0x299188`), then when `exp(ax) - exp(r) >= 26` fold in `n*pio2_3t'`/`n*pio2_4t`
   (level 3, `0x2991A4..0x2991DC`); each level recomputes `c = (f4 - r) - f3` from the updated
   f4/f3. Negative x: negate r and c and return -n.
4. `ax > 0x7F7FFFFF` (inf/NaN): r = c = `x - x`, n = 0.
5. finite `ax > 0x43490F80`: Payne-Hanek, see "Large arguments" below. The fight core does
   reach it: the limb solve (skeleton_steps.md §5) can hand quat_axis (0x252B88) an angle of
   0x7FFFFFFF, whose half goes to sinf/cosf.

The table at `0x353BB0` (31 words) is `float(n * pi/2)` with the low byte cleared, n = 1..31
(verified word by word against the ROM); the port computes it from pi. Constants (inline
`lui/ori` immediates): `pio2_1 = 0x3FC90F80`, `pio2_1t = 0x37354443`, `pio2_2t = 0x37354400`,
`pio2_3t = 0x2E85A308`, `pio2_3t' = 0x2E85A300`, `pio2_4t = 0x248D3132` (they sum to pi/2 to
~46 bits), `2/pi = 0x3F22F984`.

Cos kernel (`0x299448`): `|x| <= 0x31FFFFFF` with `(int)x == 0` returns 1.0f. Else
`P = (((((z*C0)+C1)*z+C2)*z+C3)*z+C4)*z+C5` with z = x*x, C0..C5 =
`AD47D74E 310F74F6 B493F27C 37D00D01 BAB60B61 3D2AAAAB`; for `|x| <= 0x3E999999` (0.3) the
result is `1 - (z/2 - (z*(z*P) - x*y))`; above it the same value is split around a pivot f4
(`0x3E900000` = 0.28125 for `|x| > 0x3F480000`, else the bits of `|x|/2`, i.e. `ax - 0x01000000`):
`(1 - f4) - (z/2 - f4 - (z*(z*P) - x*y))`.

Sin kernel (`0x299EF0`): `|x| <= 0x31FFFFFF` with `(int)x == 0` returns x. Else
`P = ((((z*D0)+D1)*z+D2)*z+D3)*z+D4` with D0..D4 = `2F2EC9D3 B2D72F34 3638EF1B B9500D01
3C088889`; direct (flag 0): `x + x^3*(z*P - 1/6)`; reduced (flag 1):
`x - (z*(y/2 - x^3*P) - y - x^3*(-1/6))`.

### Large arguments (verified)

The reducer's band 5 (`0x299220..0x2992F4`): `e0 = (ax >> 23) - 134`, `z` = the bits
`ax - (e0 << 23)` (|x| scaled into [128, 256)); twice `tx[i] = (float)(int)z`,
`z = (z - tx[i]) * 256`; `tx[2] = z`; `nx = 3`, decremented while `tx[nx-1] == 0`. Then
`n = kernel(tx, y, e0, nx, prec = 2, ipio2)`; for negative x, `y[0]`, `y[1]` are negated and
`-n` returned. n is the kernel's `n & 7`, not the full quadrant.

The kernel `0x2995A0` is the fdlibm float `__kernel_rem_pio2f` (frame 0x210: `iq` at sp+0,
`f` at +0x50, `fq` at +0xA0, `q` at +0xF0, 20 words each). With prec 2: `jk = jp =
init_jk[2] = 9` (`init_jk` = {4, 7, 9} at `0x353C80`), `jx = nx - 1`,
`jv = ((e0 - 3 > -1) ? e0 - 3 : e0 + 4) >> 3`, clamped at 0, `q0 = e0 - 8(jv + 1)`.
1. `f[i] = (float)ipio2[jv - jx + i]` (0 when the index is negative), `i = 0..jx + jk`;
   `q[i] = sum_{j=0..jx} x[j] * f[jx + i - j]`, summed from 0 upward, `i = 0..jk`. `jz = jk`.
2. Recompute: `z = q[jz]`; for `j = jz` down to 1, `fw = (float)(int)(z * 2^-8)`,
   `iq[jz - j] = (int)(z - fw * 256)`, `z = q[j - 1] + fw`. `z = scalbnf(z, q0)`;
   `z -= floorf(z * 0.125) * 8`; `n = (int)z`; `z -= (float)n`. `ih`: for `q0 > 0`,
   `i = iq[jz-1] >> (8 - q0)`, `n += i`, `iq[jz-1] -= i << (8 - q0)`, `ih = iq[jz-1] >> (7 - q0)`;
   for `q0 == 0`, `ih = iq[jz-1] >> 8`; otherwise `ih = 2` when `0.5 <= z`.
3. If `ih > 0`: `n += 1`; complement `iq[0..jz-1]` (the first non-zero becomes `0x100 - j`,
   all later ones `0xFF - j`, with a carry flag); for `q0` = 1 / 2 mask `iq[jz-1]` with
   0x7F / 0x3F; if `ih == 2`: `z = 1 - z`, minus `scalbnf(1, q0)` if there was a carry.
4. If `z == 0` and `iq[jk..jz-1]` are all 0: `k` = 1 + the number of zero words going down
   from `iq[jk-1]`; for `i = jz+1 .. jz+k`, `f[jx+i] = (float)ipio2[jv+i]` and `q[i]` as in 1;
   `jz += k`; recompute (2).
5. Chop: if `z == 0`, `jz -= 1`, `q0 -= 8`, and again while `iq[jz] == 0`. Else
   `z = scalbnf(z, -q0)`; if `256 <= z`: `fw = (float)(int)(z * 2^-8)`,
   `iq[jz] = (int)(z - fw * 256)`, `jz += 1`, `q0 += 8`, `iq[jz] = (int)fw`; else
   `iq[jz] = (int)z`.
6. `fw = scalbnf(1, q0)`; for `i = jz` down to 0: `q[i] = fw * (float)iq[i]`, `fw *= 2^-8`.
   For `i = jz` down to 0: `fq[jz - i] = sum_{k=0..min(jp, jz-i)} PIo2[k] * q[i + k]`
   (k upward).
7. `fw` = the sum of `fq[jz]` down to `fq[0]`; `y[0] = ih ? -fw : fw`; `fw = fq[0] - fw`
   (the unnegated sum), plus `fq[1..jz]` upward; `y[1] = ih ? -fw : fw`. Return `n & 7`.

All int conversions are `cvt.w.s` (truncating) and `cvt.s.w`. Tables: `ipio2` at `0x353898`,
198 words, byte i = `floor(2/pi * 2^(8(i+1))) mod 256`; `PIo2` at `0x353C90`, 11 floats, pi/2
in pieces (piece 0 = pi/2 chopped to 7 fraction bits, piece k the next 8 bits). The port
holds both computed from pi; `sdk_payne_hanek_tables` checks every word against the ROM.

scalbnf `0x29A3C8` (`f12` = x, `a0` = n): `k` = the exponent field; for `k == 0`, return x
if `|x|` bits are 0, else `x *= 2^25` (0x4C000000), `k` = its exponent − 25, and for
`n < -50000` return `x * 1e-30`. `k == 0xFF`: `x + x`. `k += n`; `k > 0xFE`:
`copysignf(1e30, x) * 1e30`; `k > 0`: replace the exponent field; `k < -24`:
`copysignf(h, x) * h` with `h = 1e30` when `n > 50000`, else 1e-30; otherwise the exponent
`k + 25` and `* 2^-25` (0x33000000). `1e30` = 0x7149F2CA, `1e-30` = 0x0DA24260.

floorf `0x29A2B8`: `j0` = exponent − 127. For `j0 < 0`, when `0 < x + 1e30`: +0 for
non-negative bits, −1 (0xBF800000) for negative non-zero bits (−0 stays). For `0 <= j0 < 23`
with mask `m = 0x7FFFFF >> j0`: x if `bits & m == 0`; else, when `0 < x + 1e30`, add
`0x800000 >> j0` to negative bits, then clear `m`. For `j0 >= 23`: `x + x` when
`j0 == 0x80`, else x.

copysignf `0x29A528` (`f12` = x, `f13` = y): `(x & 0x7FFFFFFF) | (y & 0x80000000)`.

Ported as `t4r::sdk::cosf/sinf/kernel_cosf/kernel_sinf/rem_pio2f` (`core/sdk/trig.cpp`); diff
tests `sdk_cosf`, `sdk_sinf`, `sdk_kernel_cos`, `sdk_kernel_sin`, `sdk_rem_pio2f`,
`sdk_scalbnf`, `sdk_floorf`, `sdk_payne_hanek_tables` (random
inputs per band, table-match and near-pi/2 cases, thresholds and their neighbours, inf/NaN).

## acosf (`0x297CA8`) and its kernel (`0x298228`), sqrtf (`0x299310`)

Verified 2026-12-04 from the raw disassembly, probed in the interpreter. Needed by the
quaternion slerp `0x252D38` (docs/specs/yaw_chain.md).

Wrapper `0x297CA8`: `r = __ieee754_acosf(x)`. It returns `r` unchanged when the library version
word `[0x353D2C]` is -1, when `x` is a NaN bit pattern (`0x29A3A0`: `|x| bits > 0x7F800000`), or when
not `1.0 < fabsf(x)` (the FPU compare, so an Inf bit pattern takes the error path). Otherwise
(verified 2026-12-16, code read and `--call 297CA8 f:1.5`/`f:-1.5`/`f:1.0000001`):
- the POSIX error record is built (`0x29F210` widens x to double; the return value is double 0);
- unless the version word is 2, `matherr` (`0x29A290`) runs and returns 0;
- `*(u32@0x304B94) = 33` (EDOM; `0x2A1868` returns the errno pointer), and the record's own error
  field (0) is not stored;
- the result is the double 0 narrowed: **+0.0f** for both signs.
The limb solve `0x251E30` reaches it: its dot products of normalised vectors can round past 1.
Ported as `sdk::acosf_errno` (the table entry); `sdk::acosf` stays the pure kernel path for the
callers that clamp first (slerp).

Kernel `0x298228` (new FreeBSD-style two-polynomial form; all constants inline `lui/ori`):
`ix = |x|` as bits. `ix == 0x3F800000`: +1 -> 0, -1 -> `0x40490FDB` (pi). `ix > 0x3F800000`
(>1, inf, NaN): `(x-x)/(x-x)`. Then three bands:
* `ix <= 0x23000000` (2^-122): `0x3FC90FDB` (pi/2) exactly.
* `ix <= 0x3EFFFFFF`: u = x*x, `r = (u*A(u))/B(u)` and
  `result = pio2_hi - (x - (pio2_lo - x*r))`.
* `ix > 0x3EFFFFFF` (below 1): `t = (x+1)*0.5f` for x < 0 else `(1-x)*0.5f`; `s = sqrtf(t)`
  (the libm sqrtf below, NOT the hardware sqrt.s - the hardware model differs by 1 ulp and
  the diff test catches it); `r = (t*A(t))/B(t)`. x < 0:
  `result = pi_hi - 2*(s + s*r - pio2_lo)`. x > 0: `s_hi = bits(s) & 0xFFFFF000`,
  `corr = (t - s_hi*s_hi)/(s + s_hi)`, `result = 2*(s_hi + (s*r + corr))`.

`A(u) = (((((0x3811EF08*u + 0x3A4F7F04)*u + 0xBD241146)*u + 0x3E4E0AA8)*u + 0xBEA6B090)*u +
0x3E2AAAAB)` (leading mul first); `B(u) = ((((0x3D9DC62E*u + 0xBF303361)*u + 0x4001572D)*u +
0xC019D139)*u + 1.0f)` - the same two chains in all three bands (the interleaving in the
large bands hides the leading `mul` of the B chain between other instructions; `0x298454`).
`pi_hi = 0x40490FDA`, `pio2_hi = 0x3FC90FDA`, `pio2_lo = 0x33A22168`.

`sqrtf` `0x299310` (fdlibm-style integer-restoring sqrt, round-to-nearest): inf/NaN ->
`x*x + x`; +-0 -> x; x < 0 -> `(x-x)/(x-x)`. Else `e = bits >> 23`; subnormals (e == 0) shift
left until bit 23 is set (mask `0x00800000` - `lui 0x80`), `e = 1 - shifts`. Then
`e -= 127`, `parity = e & 1`, `e >>= 1` (sra), `m = (bits & 0x7FFFFF) | 0x800000` (the
shifted bits for subnormals), `m <<= parity`, `rem = m << 1`, `t0 = (e << 23)`. The loop
runs 25 passes from `bit = 0x01000000` (lui 0x100): `trial = root + bit`; if `rem >= trial`
(signed slt) `rem -= trial`, `root = trial + bit`, `acc += bit`; `rem <<= 1` every pass
(including the last, delay slot). Then `if (rem) acc += acc & 1` (round to odd),
`acc = (s32)acc >> 1`, result bits `= acc + 0x3F000000 + t0`.

Ported as `t4r::sdk::acosf/ieee754_acosf` (`core/sdk/acos.cpp`) and
`t4r::sdk::ieee754_sqrtf` (`core/sdk/sqrt.cpp`); diff tests `sdk_acosf`, `sdk_ieee754_acosf`,
`sdk_ieee754_sqrtf` (band edges +-1/0.5/2^-122, subnormals, exact squares, negatives,
inf/NaN).

## asinf (`0x297DA8`) and its kernel (`0x298658`)

Verified 2026-12-18 from the raw disassembly. The head aim (`docs/specs/head_aim.md`) asks for
`asin(±pitch)`; the fight's live fallback census shows `0x297DA8` at 4802 hits.

Wrapper `0x297DA8`: `r = __ieee754_asinf(x)`, structurally identical to the acosf wrapper above —
it returns `r` unchanged when the library version word `[0x353D2C]` is -1, when `x` is a NaN bit
pattern (`0x29A3A0`), or when not `1.0 < fabsf(x)` (the FPU compare, so Inf takes the error path).
Otherwise the same POSIX error record is built (`0x29F210` widens x to double), `matherr`
(`0x29A290`) runs unless the version word is 2, `*(u32@0x304B94) = 33` (EDOM), and the branch at
`0x297E80` skips the `mov.s f0, f21` return — the result is the record's double 0 narrowed:
**+0.0f** for both signs (same as acosf, same callees).

Kernel `0x298658`: `ix = |x|` as bits (integer AND).
* `ix == 0x3F800000` (`|x| == 1`): result `= x·pio2_hi + x·pio2_lo` (two muls, one add — the
  signed ±π/2, `0x298690`–`0x2986B4`).
* `ix > 0x3F800000` (>1, inf, NaN): `(x - x) / (x - x)` → NaN.
* `ix <= 0x3EFFFFFF` (small):
  - `ix <= 0x31FFFFFF` (tiny, `0x298700`–`0x298728`): FORCE_EVAL — `f = x + 0x7149F2CA`
    (≈4.08e29), and since `1.0 < f` always holds for these magnitudes the original returns `x`.
    The `bc1f` fallthrough into the polynomial is unreachable (and would run with the `bnel`
    delay-slot `z = x·x` nullified — the compiler knew it was dead).
  - else (`0x29872C`): `z = x·x`, `r = (z·A(z))/B(z)` — **the same two chains A/B as the acos
    kernel** — and result `= x + x·r`.
* `0x3EFFFFFF < ix < 1` (large, `0x298810`): `t = (1 - |x|)·0.5` (`fabsf 0x297A70`, then
  `sub`/`mul` by 0.5), `s = sqrtf(t)` (the libm `0x299310`, not `sqrt.s`), `r = (t·A(t))/B(t)`
  (the A chain's last `mul` is the `jal sqrtf` delay slot). Then two sub-bands on `0x3F799999`
  (0.975):
  - `ix > 0x3F799999`: result `= pio2_hi - (2·(s + s·r) - pio2_lo)`.
  - `ix <= 0x3F799999`: `s_hi = bits(s) & 0xFFFFF000`, `corr = (t - s_hi·s_hi)/(s + s_hi)`,
    `pi4 = 0x3F490FDB` (full π/4, not split), and
    `result = pi4 - ((2·s·r - (pio2_lo - 2·corr)) - (pi4 - 2·s_hi))`.
  - sign fixup at `0x2989C8`: `bgtz` on the raw bits of x — positive keeps the value, else
    negate (both paths share the delay slot `mov.s f0, f20`).

`pio2_hi = 0x3FC90FDA`, `pio2_lo = 0x33A22168` (the same split π/2 words as acosf).

Ported as `t4r::sdk::asinf/ieee754_asinf/asinf_errno` (`core/sdk/asin.cpp`); diff tests
`sdk_ieee754_asinf`, `sdk_asinf`, `sdk_asinf_errno` (band edges ±1/0.5/0.975/2^-28, subnormals,
uniform values per band, negatives, |x| > 1, inf/NaN, errno word compared).

## tanf (`0x297C20`) and its kernel (`0x299FF8`) (verified, 2026-12-20)

Wrapper `0x297C20(f12 = x)` — frame 0x20, `ra` at `sp+0x10`:
* `ix = bits(x) & 0x7FFFFFFF`.
* `ix <= 0x3F490FDA` (≈0.7854): direct `kernel_tanf(x, y = +0.0f, n = 1)`.
* else `ix > 0x7F7FFFFF` (inf/NaN): returns `x − x` (NaN; the `sub.s` sits in the return
  branch's delay slot).
* else: `rem_pio2f 0x298F30` (f12 = x, a0 = sp: r at `sp+0`, c at `sp+4`, v0 = n), then
  `kernel_tanf(r, c, n')` with `n' = 1 − 2·(n & 1)` (even quadrant → +1, odd → −1).

Kernel `0x299FF8(f12 = x, f13 = y, a0 = n ∈ {±1})` — fdlibm `__kernel_tanf`, frame 0x10:
* `ix = |x|` bits. Tiny band (`ix <= 0x317FFFFF` and `trunc(x) == 0`):
  * `ix == 0 && n == −1`: returns `1.0f / fabsf(x)` (`fabsf 0x297A70`) → +inf (the π/2 pole);
  * `n == 1`: returns `x`; else returns `−1.0f / x`.
* Upper band (`0x3F2CA13F < ix`, ≈0.6744): negate `x` and `y` when x's raw bits are negative
  (`bgez` on the original bits), then `x = (pio4_hw − x) + (pio4lo_hw − y)`, `y = 0`, with
  `pio4_hw = 0x3F490FDA`, `pio4lo_hw = 0x33222168`. The small band keeps x's sign (the
  polynomial is odd).
* `z = x·x`, `r = z·z`, `x3 = z·x`; the 13-coefficient table at `0x353CF8` (`.data`, fdlibm
  pS1T..pS13T) evaluated in this exact order:
  `f9 = T0·x3`; `f4 = r·T12`; `f5 = r·T11`; `f6 = T10 + f4`; `f2 = T9 + f5`; `f6 = r·f6`;
  `f2 = r·f2`; `f3 = T8 + f6`; `f0 = T7 + f2`; `f3 = r·f3`; `f0 = r·f0`; `f7 = T6 + f3`;
  `f1 = T5 + f0`; `f7 = r·f7`; `f1 = r·f1`; `f4 = T4 + f7`; `f5 = T3 + f1`; `f4 = r·f4`;
  `f5 = r·f5`; `f8 = T2 + f4`; `f3 = T1 + f5`; `f4 = z·f8`; `f0 = f3 + f4`; `f0 = x3·f0`;
  `f0 = f0 + y`; `f0 = z·f0`; `f3 = y + f0`; `f3 = f3 + f9`.
  Table (bits): T0 `0x3EAAAAAB`, T1 `0x3E088889`, T2 `0x3D5D0DD1`, T3 `0x3CB327A4`,
  T4 `0x3C11371F`, T5 `0x3B6B6916`, T6 `0x3ABEDE48`, T7 `0x3A1A26C8`, T8 `0x398137B9`,
  T9 `0x38A3F445`, T10 `0x3895C07A`, T11 `0xB79BAE5F`, T12 `0x37D95384`.
* Both paths merge at `f11 = x + f3` (the branch delay slot).
* Small band (`ix <= 0x3F2CA13F`): `n == 1` → return `f11`. Else the hi/lo split:
  `hi_u = bits(f11) & 0xFFFFF000`, `r = −1.0f / f11`, `hi_r = bits(r) & 0xFFFFF000`,
  result `= hi_r + r·(1 + hi_r·hi_u + hi_r·(f3 − (hi_u − x)))`.
* Upper band: `nf = float(n)`, `f0 = f11²/(f11 + nf) − f3`, `f0 = x − f0`, `f0 = 2·f0`,
  `f0 = nf − f0`, result `= s·f0` where `s = float(1 − ((bits(x) >> 30) & 2))` = ±1 by the
  sign of the original x (the upper band negated it first).

Ported as `t4r::sdk::tanf/kernel_tanf` (`core/sdk/trig.cpp`); diff tests `sdk_tanf`,
`sdk_kernel_tan` (the `trig_arg` bands, both `n = ±1`, pole and threshold neighbours).
