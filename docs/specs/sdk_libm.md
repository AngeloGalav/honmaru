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
the error handlers (`fn @ 0x29A290`, errno via `fn @ 0x2A1868` = EDOM, `fn @ 0x29DEC0`) and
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
