# The SDK libm float routines the fight uses (J8.1)

Facts read from the disassembly (`build/re/disasm.s`), every branch target computed. The routines
work on raw IEEE-754 single bits. Their few float operations use the PS2 FPU model
(`core/base/ee_float.h`). Ported in `core/sdk/fmod.cpp` (diff tests `sdk_fmodf_raw`, `sdk_fmodf`,
`angle_wrap_pi`).

## `fmodf` core: `fn @ 0x298CE0(f12 = x, f13 = y)` (verified 2026-12-16)

newlib's `__ieee754_fmodf` algorithm. `hx = x & 0x7FFFFFFF`, `hy = y & 0x7FFFFFFF`,
`sx = x & 0x80000000`.
1. `hy == 0`, `hx > 0x7F7FFFFF` (x inf or NaN) or `hy > 0x7F800000` (y NaN): return
   `(x · y) / (x · y)` (two FPU operations).
2. `hx < hy` → return x. `hx == hy` → return `f32@(0x353890 + 4·(sx >> 31))` (±0 from a table).
3. `ix` = the binary exponent of x: `(hx >> 23) − 0x7F` when `hx > 0x7FFFFF`. For a denormal it
   starts at −0x7E and counts down once for each left shift of `hx << 8` while that stays
   positive. `iy` is the same for y, except that its denormal loop runs while the shifted
   value stays non-negative.
4. The mantissas: `(h & 0x7FFFFF) | 0x800000` when the exponent is ≥ −0x7E. Otherwise
   `h << (−0x7E − exp)`.
5. `n = ix − iy` steps of `d = mx − my`: if `d < 0`, `mx <<= 1`; else `d == 0` returns the ±0 of
   step 2, else `mx = d << 1`. Then once more: `d = mx − my`, `mx = d` when `d ≥ 0`. `mx == 0`
   returns ±0.
6. Normalise: while `mx ≤ 0x7FFFFF`, `mx <<= 1`, `iy -= 1`. The result is
   `((mx − 0x800000) | ((iy + 0x7F) << 23)) | sx` when `iy ≥ −0x7E`, else
   `(mx >> (−0x7E − iy)) | sx` (an arithmetic shift).

## `fmodf` wrapper: `fn @ 0x297FD0(x, y)` (verified 2026-12-16)

`z = 0x298CE0(x, y)`. It returns z when:
- `_LIB_VERSION` (`s32@0x353D2C`) is −1 (`_IEEE_`);
- or `isnanf(y)` / `isnanf(x)` (`fn @ 0x29A3A0`: `(0x7F800000 − (v & 0x7FFFFFFF)) >> 31`);
- or y does not compare equal to 0 (`c.eq.s`; ±0 and denormals are 0).

Otherwise (y == 0) it runs the `matherr` / `errno` path (`0x29F210`, `0x29A290`, `0x2A1868`,
`0x29DEC0`). The port declines that case to the outside.

## Angle wrap: `fn @ 0x251940(f12 = a)` (verified 2026-12-16)

`T = f32@0x355B98`, `r = 0x297FD0(a, T)`. Then:
- `f32@0x355B9C < r` → `r − T`;
- else `r < f32@0x355BA0` → `r + T`;
- else r.

The three constants are read from the program image.
