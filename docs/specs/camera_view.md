# Camera view builder (fn @ 0x216BB8)

Status: **decoded from the disc** (`build/dis_216BB8.txt`, 250 instructions, bounds
`build/re/functions.tsv` 0x216BB8–0x216F9C). Facts marked **verified** come from the interpreter or the
captures `build/ref/mid_fight/ee.bin` and `build/ref/practice_mode/ee.bin`. Port: `core/fight/camera_view.cpp`
(dispatch entry `0x216BB8`, frame 0xF0, integer result). This is the routine the fight runs 2401 times per
capture pair (census `build/outside/aggregate.txt`); its caller is 0x199AA0 (`jal func_21E890` then
`jal func_216BB8`, both with the fighter pointers in s2/s3 — the builder itself takes **no arguments**).

The builder turns the camera working block at **0x1CC9620** (camera.md §1) into the frame's camera:
focal length, look-at matrix (block+0x90), projection-style object (block+0xD0), their product at
block+0x110, and a 0x150-byte backup copy at block+0x150.

## 1. Entry staging (verified: disassembly, capture values)

`gp = 0x35CB70`. With `s2 = 0x1CC9620` and `f20 = 1.0`:

1. `f32@(s2+0x4C) = f32@(s2+0x5C) = 1.0` (the `lui 0x3F80` constant).
2. `lq/sq`: 16 bytes `s2+0x40..0x4F → s2+0x10..0x1F` (eye quad, w becomes 1.0 from step 1) and
   `s2+0x50..0x5F → s2+0x20..0x2F` (look-at quad).
3. `f32@(s2+0x34) = f32@(s2+0x64)`; `u32@(s2+0x30) = u32@(s2+0x60)` (input staging → working fields).
4. The 16 bytes at **0x317A60** go to the stack at `sp+0x10..0x1F` (`sd` pair). **Verified**: both captures
   hold `(0, -1.0, 0, 1.0)` — the up vector (used as the fallback up, §4, and as the rotation input §3.3).
5. `jal 0x216768(a0 = 0)` → f0 = `f32@(s2+0x34)` (ported: `flow_get_1cc9620_34`; the stack args a2/a3 are
   the 0x317A60 bytes, unused by the port).

## 2. Focal length (verified: disassembly)

With the gp constants (read from RAM, **verified** at these addresses):

| addr | value | meaning |
|---|---|---|
| 0x355530 (gp-0x7640) | 3.14159274 | π |
| 0x355534 (gp-0x763C) | 9.58738019e-05 | 2π/65536 (roll scale) |
| 0x355538 (gp-0x7638) | 9.58738019e-05 | 2π/65536 (roll scale, negative path) |
| 0x35553C (gp-0x7634) | 9.58738019e-05 | 2π/65536 (yaw scale) |
| 0x355540 (gp-0x7630) | 10430.3779 | atan2 → fixed-point scale |
| 0x355544 (gp-0x762C) | 0.933333337 | aspect |
| 0x355548 (gp-0x7628) | 65535.0 | obj-init field |

```
f12 = ((f0 * π) * 0.5) / 180.0        // fov degrees → half-fov radians
f0  = tanf(f12)                        // jal 0x297C20 (SDK tanf, unported → hook)
f24 = 320.0 / f0                       // focal length
f32@(s2+0x70) = f24                    // **verified**: mid_fight 853.923 = 320/tan(41.0861·π/360)
```

## 3. Diff vector, roll, rotation (verified: disassembly)

Stack scratch (frame 0xF0, `sp` = frame base): `sp+0x20..0x2F` = eye quad (copy of s2+0x10),
`sp+0x30..0x3F` = `[dx, dy, dz, 1.0]` where `d = look − eye` (components at +0x10/+0x20, +0x14/+0x24,
+0x18/+0x28), `sp+0x40..0x5F` = rotation matrix, `sp+0x10..0x1F` = up quad (§1.4, rewritten by §3.3).

### 3.1 Roll (only when `u32@(s2+0x74) != 0`; **verified** 0 in both captures)

```
sq  = dx² + dz²;  dist = sqrt.s(sq)          // word 0x460C0504 = sqrt.s f20, f12 (fd at bits 10-6)
if (dist is NaN) dist = 0x298110(sq)          // the SDK sqrtf error wrapper (unported → hook)
if (dist != 0):                               // c.eq.s f20,0 + bc1tl skips to §3.2 when zero
    atan_r = atanf(dy / dist)                 // jal 0x2976E0
    v1 = u16@(s2+0x74)                        // lhu — the roll angle, 16-bit
    roll = (v1 > 0x7FFF ? float(v1 - 65536) : float(v1)) * 2π/65536  // slt 0x7FFF<v1; the negative
                               // path is lui 0xFFFF + addu = v1 − 65536; gp-0x7638 / gp-0x763C
    t = tanf(atan_r + roll)                   // jal 0x297C20
    f32@(sp+0x34) = dy + (dist * t − dy)      // re-aim dy through the roll
```

### 3.2 Matrix rotation (only when `u32@(s2+0x78) != 0`; **verified** 0 in both captures)

`a0 = −u32@(s2+0x78)` (the `negu` is in the `beqz` delay slot, so it runs on both paths). Then
`jal 0x2161A8(a0, sp+0x40)` builds a 0x20-byte matrix from the u16 angle (unported → hook), and
`jal 0x1D5750 vec::vec_mat_to(sp+0x30, sp+0x40, sp+0x30)` rotates the diff quad in place.

### 3.3 Up vector — degenerate guard and yaw rotation

If `f32@(sp+0x20) == f32@(sp+0x30)` **and** `f32@(sp+0x28) == f32@(sp+0x38)` (eye.x == rotated dx and
eye.z == rotated dz — the straight-down look-at), the up quad at `sp+0x10` stays the 0x317A60 copy
`(0, −1, 0, 1)`. Otherwise (with `ang = float(u32@(s2+0x30) + 0x8000) * 2π/65536`, gp-0x7634):

```
f32@(sp+0x10) = sinf(ang)                     // jal 0x297B30
f32@(sp+0x14) = cosf(ang)                     // jal 0x297988 (stored in the atan2 jal's delay slot)
a2 = atan2f(f32@(sp+0x30), f32@(sp+0x38))     // jal 0x297EA8: (rotated dx, rotated dz)
q  = trunc(a2 * 10430.3779) & 0xFFFF          // cvt.w.s truncates (interpreter self-test)
f21 = float(−q) * 2π/65536
up.x = sin(ang)·cos(f21) − up.z·sin(f21)      // stored to sp+0x10; up.z = f32@0x317A68
up.z = sin(ang)·sin(f21) + up.z·cos(f21)      // stored to sp+0x18
```

`sinf(f21)` and `cosf(f21)` each run twice in the original (four SDK calls); the port calls each time.

## 4. Object, look-at, product (verified: disassembly; both paths merge here)

`f0` on entry to this section is `f32@(s2+0x80)` on both paths (main: `lwc1` at 0x216E84; fallback: the
`bc1tl` delay slot at 0x216DC8). The `swc1 f0, 0($sp)` in the `jal` delay slot stores it at `sp+0`, where
the callee reads it as its stack argument (`lwc1 f0, 0($sp)` — ported `obj_init_floats_40` reads
`rd32(ram, c.sp)`):

```
jal 0x1D5EE0 obj_init_floats_40(a0 = s2+0xD0, stack s = f32@(s2+0x80),
    f12 = focal, f13 = 1.0, f14 = 0.933333337, f15 = f16 = 2048.0, f17 = 0.0,
    f18 = 65535.0, f19 = f32@(s2+0x7C))       // **verified** s2+0x7C = 200.0, s2+0x80 = 196600.0
jal 0x1D5DF0 flow_lookat_matrix(s2+0x90, eye = sp+0x20, at = sp+0x30, up = sp+0x10)
jal 0x1D57C0 vec::mat_mul_to(s2+0x110, s2+0xD0, s2+0x90)   // the dispatcher entry also loads vf9
```

## 5. Tail (verified: disassembly; `u32@(gp-0x5F50) = u32@0x356C20` is **1** in both captures)

```
if (u32@0x356C20 != 0):
    copy 0x150 bytes s2+0x00..0x14F → s2+0x150..0x29F   // backup of the whole block
    a0 = u32@(s2+0x140)                                 // the ld after the loop clobbers a0
else:
    a0 = s2 + 0x110                                     // left by the mat_mul delay slot
jal 0x18D3A0(a0)          // unported → hook; it zeroes its own a0 at entry (verified from disasm)
jal 0x200ED8 block_2c67f0_normalize()                   // ported
v0 = flow_mode()          // jal 0x1978A0, ported
if (v0 != 6):
    v0 = camera_slot_ptr(0)                             // jal 0x216640 → 0x1CC96B0
    v0 = jal 0x180498(v0)                               // unported → hook; its v0 is the return
return v0
```

The `beq v0, 6` delay slot pre-loads `$ra` from `sp+0xB0`; the mode≠6 path reloads it after 0x180498.

## 6. Callees

Ported (called through the dispatcher, so the diff test runs the original): 0x216768, 0x1D5750, 0x1D57C0,
0x1D5DF0, 0x1D5EE0, 0x2976E0, 0x297988, 0x297B30, 0x297EA8, 0x200ED8, 0x1978A0, 0x216640.
Unported (hooked): **0x297C20** (SDK tanf, 0x297C20–0x297CA8, float in/out), **0x298110** (sqrt-NaN error
wrapper, same shape as in `flow_fighter_distance`), **0x2161A8** (u16-angle → 0x20-byte matrix),
**0x18D3A0** (writes 0x2DB530, calls 0x216688/0x2167E0/0x216800/0x258DB0), **0x180498** (view record
build from the camera slot). 0x297C20 was added to `dispatch.cpp`'s `kFloatResults`.

## 7. Port notes

- `camera_view_build(ram, sp, call)` returns the v0 of §5; `call` is `hook_call_f` (float args needed).
- Frame 0xF0; the port keeps its scratch at the original's `sp+0x10/0x20/0x30/0x40` offsets (the original
  `lq/sq` those quads 16-byte aligned — the frame base must be 16-aligned, as every dispatcher sp is).
- The register saves the original pushes (ra, s0–s2, f20–f24) are not reproduced: the stack is outside the
  diff window (0..0x1F00000) and nothing reads them back.
- The gp constants are read from RAM at the addresses of §2, as the original does.
