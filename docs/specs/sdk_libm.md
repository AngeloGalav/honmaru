# SDK libm: atan2f and atanf (verified)

The SDK's single-precision `atan2f`/`atanf` (Sun/fdlibm-style libm, labelled `sdk` by
`tools/re`). Ported in `src/sdk/atan2.cpp` (`t4r::sdk::atan2f`, `t4r::sdk::atanf`, raw float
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
| Payne-Hanek | `fn @ 0x2995A0` | used only for finite `|x| > 0x43490F80` (201.060546875) - **not ported** |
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
5. finite `ax > 0x43490F80`: Payne-Hanek (`0x2995A0`, table `dp32` at `0x353898`, ipio2-style
   word at `0x353C88`) - unported; the port runs band 3's chain there instead. No fight-core
   caller reaches it (angles stay within +-pi).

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

Ported as `t4r::sdk::cosf/sinf/kernel_cosf/kernel_sinf/rem_pio2f` (`src/sdk/trig.cpp`); diff
tests `sdk_cosf`, `sdk_sinf`, `sdk_kernel_cos`, `sdk_kernel_sin`, `sdk_rem_pio2f` (random
inputs per band, table-match and near-pi/2 cases, thresholds and their neighbours, inf/NaN).

## acosf (`0x297CA8`) and its kernel (`0x298228`), sqrtf (`0x299310`)

Verified 2026-12-04 from the raw disassembly, probed in the interpreter. Needed by the
quaternion slerp `0x252D38` (docs/specs/yaw_chain.md).

Wrapper `0x297CA8`: `r = __ieee754_acosf(x)`; with the library version word `[0x353D2C] = 1`
it returns `r` unchanged for every finite `|x| <= 1` (and for NaN/Inf). Finite `|x| > 1` goes
through the POSIX error handler (errno = 33 = EDOM; the handler returns +0.0f for both signs,
verified via `--call`) - not ported, unreachable from the fight core (slerp clamps first). The
port is the kernel.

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

Ported as `t4r::sdk::acosf/ieee754_acosf` (`src/sdk/acos.cpp`) and
`t4r::sdk::ieee754_sqrtf` (`src/sdk/sqrt.cpp`); diff tests `sdk_acosf`, `sdk_ieee754_acosf`,
`sdk_ieee754_sqrtf` (band edges +-1/0.5/2^-122, subnormals, exact squares, negatives,
inf/NaN).
