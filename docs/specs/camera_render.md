# Camera render record `fn @ 0x18D3A0` (verified)

The view builder's tail callee (`docs/specs/camera_view.md` §5, 2401 live hits). Frame 0x30,
`ra` at `sp+0x10`, `s0` at `sp+0`, `f20` at `sp+0x20`. Its one argument is **zeroed at entry**
(`daddu a0, zero, zero`), so callers' a0 is dead. Raw facts, disassembly `build/dis_18D3A0.txt`:

## 1. The record at 0x2DB530

With `v0 = 0x2DB530` (`lui 0x2E` + `addiu −0x4AD0`) and the gp floats read from RAM:

| addr | gp | value (disc) |
|---|---|---|
| 0x355D94 | gp−0x6DDC | 0x38000100 (3.0518e−05) |
| 0x355D98 | gp−0x6DD8 | 0x3A001002 (4.8876e−04) |
| 0x355D9C | gp−0x6DD4 | 0x3F800001 (≈1.0) |
| 0x355DA0 | gp−0x6DD0 | 0x45089B6E (2185.71436) |

```
0x2DB548 = f32@0x355D94
0x2DB530 = 1.0f
0x2DB538 = 1.0f
0x2DB53C = f32@0x355D9C
0x2DB544 = f32@0x355D98
0x2DB534 = 1.0f
jal 0x216688(a0 = 0)          // camera_result_float: f32@(0x1CC9620+0x70), the builder's focal
    delay: 0x2DB540 = f32@0x355D98
```
(+0x00 of the record is the `−0x4AD0($v1)` store; +0x1C and +0x20 are never written.)

## 2. The 0x258DB0 call

```
jal 0x2167E0 → v0 = 0x1CC969C   // flow_addr_1cc969c; delay slot: f20 = f0 = the focal
jal 0x216800 → v0 = 0x1CC96A0   // flow_addr_1cc96a0; delay slot: s0 = v0 = 0x1CC969C (!)
f17 = f32@0(s0)                 // = f32@0x1CC969C = block+0x7C
f12 = f20                       // the focal
f13 = 320.0f, f14 = 240.0f, f15 = 2040.0f
f16 = f32@0x355DA0
jal 0x258DB0(f12..f18)          // unported → hook; delay slot: f18 = f32@0(v0) = block+0+0x80
```
The delay-slot subtlety: `daddu s0, v0, zero` runs **before** `0x216800` executes, so `s0` is
the *previous* callee's result `0x1CC969C` — `f17` reads block+0x7C, while `f18` (the
`0x258DB0` delay slot, after `0x216800` returned) reads block+0x80.

The function returns with v0 = whatever `0x258DB0` left; no caller reads it (the view builder
overwrites v0 right after).

## 3. Port

`t4r::fight::camera_render_setup(ram, call)` (`core/fight/camera_render.cpp`), dispatch entry
`P(0x18D3A0, 0x30, none, …)`. The three small callees are ported (`camera_result_float`,
`flow_addr_1cc969c/1cc96a0` — pure reads/constants, called directly); `0x258DB0` (224 insns,
the render-config consumer) goes through the dispatcher hook and is the new census entry.
Diff test `camera_render` fuzzes the four gp floats, the focal (block+0x70) and block+0x7C/0x80.

# Camera projection setup `fn @ 0x258DB0` (verified, 2026-12-20)

`0x258DB0(f12 = focal, f13 = 320.0, f14 = 240.0, f15 = 2040.0, f16 = f32@0x355DA0, f17 =
block+0x7C, f18 = block+0x80)` — frame 0xA0, callee-saved `s0/s1/s2` and `f20..f29` on the
stack. Disassembly `build/dis_258DB0.txt`. It fills four 0x40-byte records:

## 1. Two normalized column matrices (0x1D4E90 = vec::normalize3_to, dst = src = sp)

Each column: write `(x, y, z, 0)` at `sp+0`, `normalize3_to(sp, sp)`, then store `sp[0..3]` to
`mat+0x00/0x10/0x20/0x30 + 4·col` (row-major 4×4, one column per call). With `f = focal`,
`nf = −focal` (`neg.s` once, kept in `f24`):

| call | matrix | col | vector |
|---|---|---|---|
| 1 | 0x2DB4F0 | 0 | (f, 0, 320) |
| 2 | 0x2DB4F0 | 1 | (nf, 0, 320) |
| 3 | 0x2DB4F0 | 2 | (0, f, 240) |
| 4 | 0x2DB4F0 | 3 | (0, nf, 240) |
| 5 | 0x2DB4B0 | 0 | (f, 0, 2040) |
| 6 | 0x2DB4B0 | 1 | (nf, 0, 2040) |
| 7 | 0x2DB4B0 | 2 | (0, f, f32@0x355DA0) |
| 8 | 0x2DB4B0 | 3 | (0, nf, f32@0x355DA0) |

(`normalize3_to` sets w = 0, so row 3 of both matrices is all zeros.)

## 2. Two projection matrices (0x1D59D8 = vec::identity_to first, then six stores each)

With `n = f17` (block+0x7C, near), `fa = f18` (block+0x80, far), `g = f32@0x355D90` (gp−0x6DE0,
1.01):

```
identity_to(0x2DB610)
0x2DB610+0x00 = f / 320          +0x14 = f / 240
             +0x3C = 0.0         +0x2C = 1.0
             +0x28 = (fa + n) / (fa − n)
             +0x38 = −2·(fa·n) / (fa − n)      // (fa·n)·(−2.0f), two muls
identity_to(0x2DB5D0)
n' = n · g                        // computed AFTER the first block used n raw
0x2DB5D0+0x00 = f / 2040         +0x14 = f / f32@0x355DA0
             +0x3C = 0.0         +0x2C = 1.0
             +0x28 = (fa + n') / (fa − n')
             +0x38 = −2·(fa·n') / (fa − n')
```
The `−2.0f` is `lui 0xC000` (`f24` — `0xC0000000`, not `−1.0`), `1.0f` is `f25`; the second
block reuses `f22/f23/f0/f1` after the `n·g` overwrite at `0x259070`, so `n'` (not `n`) scales
the second matrix.

Ported as `t4r::fight::camera_projection(ram, sp, f12..f18)` (`core/fight/camera_render.cpp`),
dispatch entry `P(0x258DB0, 0xA0, none, …)`; both callees are ported, so no hook is needed.
Diff test `camera_projection` fuzzes the focal, near, far and the two gp floats.
