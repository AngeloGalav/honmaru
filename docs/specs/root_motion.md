# The root-motion step's routines (J8.1)

`fn @ 0x1833D0(f)`, the root-motion step (juggle_walls.md §1), is the only writer of a fighter's
position `f+0xE00` in a frame. The engine's fighters do not move until it and its subtree are
ported (HANDOFF 2026-12-16). This file holds the facts for the routines under it, read from the
disassembly with every branch target computed. Ported in `core/fight/motion.cpp` unless noted.
The SDK math they use is in `libm.md` (`fmodf`, the ±π wrap `0x251940`).

## 1. Re-level: `fn @ 0x185168(obj, mode)` → 0/1 (verified 2026-12-16; port `motion_relevel`, diff test `motion_relevel`)

A 0x150-byte frame: matrices `A` = sp+0, `B` = sp+0x40, `C` = sp+0x80, and a 16-byte axis at
sp+0xC0.
1. The axis = `(0, −1, 0, 0)`: a 16-byte memset (`0x2A23C4`), then −1.0 at +4.
2. `A` = identity (`0x1D59D8`), then `0x252C28(A, obj+0x30)` (the quaternion's matrix).
3. `mode == 1` → return 1. `|A.m11|` (sp+0x14) `< f32@0x355B08` → return 1.
4. `B`, `C` = identity, then the matrices of the quaternions at obj+0x40 and obj+0x50.
   `0x1D57C0(B, A, B)` and `0x1D57C0(C, A, C)`.
5. `yaw = 0x1844D8(obj+0x20)`. `0x252B88(obj+0x30, axis, yaw)`: the quaternion at obj+0x30
   becomes the pure rotation by yaw about the axis.
6. `A` = its matrix (`0x252C28`), inverted (`0x1D58F0(A, A)`). `0x18DD88(B, A, B)` and
   `0x18DD88(C, A, C)`. The quaternions at obj+0x40 / +0x50 are rebuilt from B and C
   (`0x252FE0`). Return 0.

## 2. Motion values of one frame: `fn @ 0x185320(dst, motion, types, f, t0 = n)` → 0 / −1 (verified 2026-12-16; port `motion_frame_values`, diff test `motion_frame_values`)

The RAM form of the payload codec in skeleton.md §5.7: it rebuilds the n s16 values (3 per
channel) of frame f of the motion at `motion` into `dst`. `types` holds a u16 channel type per
channel.
- `n > 0x300` → return −1.
- The block offsets come from globals, each in bytes and truncated to even toward zero:
  frame 0 at `s32@0x357BAC`, frame N−1 at `s32@0x357BB0`, the segment table at `s32@0x357BB4`.
- `f + 1 ≥ N` (`N = u16 motion+0`, a signed compare): copy the frame N−1 values, return 0.
- Otherwise copy the frame 0 values. `f == 0` returns 0.
- Otherwise:
  - the segment is `(f − 1) / 16` (truncating) and the step count `((f − 1) & 15) + 1`;
  - the segment's first sub-stream starts at word `u16@(motion + 2·(segment + table / 2))` of
    the motion;
  - each value then runs its sub-stream exactly as in §5.7. The shift S is 4 when the channel
    type `u16 types[i / 3]` is 5..8, else 2.
  - The bit buffer reloads a little-endian u16 at the current bit count whenever fewer than 16
    bits remain before a code, and fewer than 12 before an absolute operand. Operands of codes
    1–6 are read after the code (and the repeat nibble). Results wrap to s16.
- Return 0.

## 3. Sample a motion at time t: `fn @ 0x184D30(bank, out, obj, f12 = t)` (verified 2026-12-16; port `motion_sample`, diff test `motion_sample`)

It writes the 23 channel records (16 bytes each) of the motion at time t into `out`. The routine has
a 0x120-byte frame. The return value is not used by any caller.
1. `φ = modff(t, &ip)` (`0x297A90`), with the integer part as a float at sp+0x60.
2. **One frame or two.** Let `m = u32 obj+0x4C`.
   - If `1 ≤ m ≤ 7` and `u32@0x2DFBBC` is neither 0x2DFC44 nor 0x2DFC84, a single frame is used,
     whatever φ is.
   - Otherwise a single frame is used when `φ < f32@0x355AFC`, and two frames are blended when not.
3. **Single frame.** The frame is `trunc(ip)`.
   - `0x184508(bank, 0x2D96A0, frame, 0x45)` writes the 0x45 s16 values into the global buffer.
   - Channel i (0..22) is a quaternion when bit i of 0xFFFFBC is set. Channels 0, 1 and 6 are
     translations.
   - **Quaternion channel.** From its three values a_k: `ang = (float(a) × f32@0x355B00) × 2⁻¹⁵`,
     multiplied in that order. Then `0x1D68C0(sp+0x20, ang_x)`, `0x1D5C60(sp+0x20, sp+0x20, ang_y)`
     and `0x252B88(out_i, sp+0x40, ang_z)`.
   - **Translation channel.** `out_i = (float(a_x), float(a_y), float(a_z))`; +12 is not written.
4. **Blend.**
   - The frames `trunc(ip)` and `trunc(ip) + 1` are decoded to 0x2D96A0 and 0x2D96A0 + 0x600.
   - **Quaternion channel.** Built as in step 3, with the scale `f32@0x355B04`: frame A into sp+0
     and frame B into sp+0x10, both with axis sp+0x40. Then `0x252D38(out_i, sp+0, sp+0x10, φ)`
     (the slerp).
   - **Translation channel.** `out_i.k = float(a_k) × (1 − φ) + float(b_k) × φ`, each product formed
     in that order.
5. Negate the floats at `out+8` and `out+0x18` with a sign flip: the z of channels 0 and 1.

## 4. `fn @ 0x1852E0(bank, out, obj, mode, f12 = t)` → the re-level's result (verified 2026-12-16; port `motion_sample_relevel`)

`0x184D30(bank, out, obj, mode, t)`, then return `0x185168(out, mode)`.

## 5. Decode a bank motion at time t: `fn @ 0x1856B8(out, bank, entry, f12 = t)` → 0 / −1 (verified 2026-12-16; port `motion_decode`, diff test `motion_decode`)

The RAM form of skeleton.md §5.7's whole decoder. Bank header:
- u16 at +2 is the motion count M;
- u16 at +4 is the channel count c, and u16 at +6 the bank's own count;
- +8 holds M u32 motion offsets;
- then c u16 channel types.

The routine has a 0x130-byte frame.
1. Return −1 when `bank` is odd, or when `u16 +4 < u16 +6` (unsigned).
2. `φ = modff(t, &ip)` (`0x297A90`, ip as a float at sp+0x60).
3. `entry` becomes 0 when it is negative or `≥ M`.
4. Store the block offsets for §2: `s32@0x357BAC = 2`, `@0x357BB0 = 6c + 2`, `@0x357BB4 = 12c + 2`.
   The types sit at `bank + 8 + 4M`. The motion is at `bank + (u32@(bank + 8 + 4·entry) & ~1)`.
5. **φ < f32@0x355C98: a single frame.**
   - `0x185320(0x2D96A0, motion, types, trunc(t), 3c)`; nonzero → return −1.
   - Channel i is a quaternion when its type is 5..8. Each of its three angles is
     `(float(v) × f32@0x355C9C) × 2⁻¹⁵`. Then `0x1D68C0(sp+0x20, ax)`,
     `0x1D5C60(sp+0x20, sp+0x20, ay)` and `0x252B88(out_i, sp+0x40, az)`.
   - Every other channel is `(float(x), float(y), float(z), 1.0)`.
6. **Otherwise, a blend.**
   - Frames `trunc(ip)` (into 0x2D96A0; nonzero → return −1) and `trunc(ip) + 1` (into 0x2D9CA0;
     its result is ignored).
   - A quaternion uses the scale `f32@0x355CA0`: frame A goes into sp+0 and frame B into sp+0x10,
     both with axis sp+0x40, then `0x252D38(out_i, sp, sp+0x10, φ)`.
   - Every other channel is `a·(1 − φ) + b·φ` with w = 1.0.
7. Return 0. With c = 0, the routine returns 0 after the first decode.

## 6. The root-motion step: `fn @ 0x1833D0(f)` (verified 2026-12-16; port `root_motion_step`, diff test `root_motion_step`)

f is the fighter; the frame is 0xC0 bytes (scratch at sp+0, sp+0x20, sp+0x30). Floats are EE-single,
formed in the order written. `K` = 0x2DBA30 (7 floats, the root keyframe sample) and `R` = 0x2DBA50.
`C1` = f32@0x355DB8, `C2` = f32@0x355DBC, `C3` = f32@0x355DC0. sinf / cosf are 0x297B30 / 0x297988.
Positions: f+0 (x, y, z), the previous one at f+0x14, the base at f+0xE00 (= f+0xDD0+0x30).

1. `g = u32 f+0xF08`; `0x207B80(u32 g+0x174, u32 g+0x188 + 0x70)`. `0x182820(f)`.
2. If `0x1A8F70()` returns 0 and `s32 f+0xDC0 > 0`, decrement f+0xDC0.
3. `0x1847D0(u32 (u32 f+0xBC), K, f, f12 = f+0xA8 − 1)`; `0x182CC8(K, f)`. Then f+0x24/0x28/0x2C =
   K0/K1/K2; f+0x30/0x34 = K4/K5; f+0x6C = K0 + K4; f+0x70 = K1 + K5; f+0x38 = K6; f+0x74 = K2 + K6.
4. `p = u32 f+0xBC`: `0x1852E0(u32 p+0, R, f, (u32 p+0x28) >> 31, f12 = f+0xA4 − 1)`.
5. `y = 0x1844D8(R + 0x20)`; f+0x20 = `0x251940(float(s16 f+0x7E) × C1 + y)`.
6. **If u8 f+0x198 ≠ 0** (cleared to 0 here, on both paths):
   - `t = (f+0xA8 − float(s32 f+0xCC) × 2⁻¹²) − 1`, raised to 0 when negative.
   - `0x1847D0(u32 (u32 f+0xBC), sp, f, t)` and `0x182CC8(sp, f)`.
   - `a = float(s16(−u16 f+0xE)) × C1`, `u = S0 + S4` and `w = S2 + S6` (S = the floats at sp).
   - When `u32 f+0xE74 ≠ 0` and `s32 f+0xE90 > 0`: `q = float(s32 f+0xE98) / float(s32 f+0xE90)`;
     `w += f+0xE84 × q`, then `u += f+0xE7C × q`.
   - `f+0 = f+0xE00 − (u·cos a + w·sin a)` and `f+8 = f+0xE08 − (u·sin a − w·cos a)`.
7. If `u32@0x35607C ≠ 0`: `0x253440(f)`.
8. `v = (float(s16 f+0xC), float(s16 f+0x7E), float(s16 f+0x10)) × C2` at sp+0x20, then
   `0x18DB50(f+0xDD0, sp+0x20)`. Next, sp+0x20 = (f+0x30, f+0x34, f+0x38): call this `d`.
9. **Blend weight.** When `u32 f+0xE74 ≠ 0` and `s32 f+0xE90 > 0`:
   - `f+0xE88 = float(s32 f+0xE98) / float(s32 f+0xE90)`;
   - if bit 0x08000000 of `u32 (u32 f+0xC0)+0x28` is set, f+0xE80 = 0;
   - otherwise, if `u16 f+0x31C ≠ 0`, f+0xE7C/E80/E84 = 0;
   - then `d += (f+0xE7C, f+0xE80, f+0xE84) × f+0xE88`, each sum formed as product + d.
   Otherwise f+0xE88 = 1. Either way f+0xE60..E68 = d.
10. If bit 0x08000000 of `u32 (u32 f+0xC0)+0x28` is set: `h = 0x189D18(&(f+0, f+4, f+8, 0))`
    (the vector copied to sp+0x30), and f+0xE64 = f+4 − h.
11. f+0xE00..E08 = f+0..8. Let `a = float(s16(−u16 f+0xE)) × C3` and
    `b = float(s16(−u16 f+0x7E)) × C3`. Then f+0x14..0x1C = f+0..8.
12. Branch on `u8 f+0x181`:
    - **0:**
      - `E00 += ((d.x·cos b + f24·cos a) + d.z·sin b) + f2C·sin a`;
      - `E04 += d.y + f28`;
      - `E08 += ((d.x·sin b + f24·sin a) − d.z·cos b) − f2C·cos a`;
      - `f+0x18 += f28`;
      - `f+0x14 += f24·cos a + f2C·sin a`;
      - `f+0x1C += f24·sin a − f2C·cos a`.
      
      Here f24/f28/f2C are the floats at f+0x24/0x28/0x2C.
    - **2:** `E04 += d.y`.
13. `0x183170(f)`.

## 7. Both fighters' motion: `fn @ 0x197EE0(all)` (verified 2026-12-16; port `fighters_motion_tick`, diff test `fighters_motion_tick`)

P0 = `u32@0x2A9420` and P1 = `u32@0x2A9424`, both read on entry. Let `active(i)` = `all ≠ 0`, or
else `0x215E60(0x40, i) ≠ 0`; it is evaluated afresh at each use. `vcall(arg)` reads
`o = u32@0x2DFBB8`, then calls the function `u32 o+0x1C` with
`(o + s16 o+0x18, 0x267730(o), arg)`: the adjusted pointer is formed before the 0x267730 call and
the function pointer is read after it. `hooked` = `u32@0x2DFBBC == 0x2DFC18`, re-read each time.
1. `0x2075F8()`.
2. If `active(0)`: `0x1833D0(P0)`. Then if `active(1)`: `0x1833D0(P1)`.
3. If hooked: `vcall(0x2DFEE8)`.
4. If `0x1A8F70() == 0`: `0x1A6270()`. If `0x1A8F70() == 0` (called again): `0x1B8C88(P0, P1)`.
   Then `0x1B9398(P0, P1)`.
5. If hooked:
   - `0x26A1C8(0x2E0050, P0)`, then `0x26A1C8(0x2E0050, P1)`, then `vcall(0x2E0050)`;
   - `0x269760(0x2DFE78, P0, P1)`, then `vcall(0x2DFE78)`.
6. For i = 0, then 1: if `active(i)`, run `0x182B08(Pi)` and `0x193800(u32 Pi+0xF08, Pi + 0x660)`,
   then `0x26AA50(Pi)` if hooked.
