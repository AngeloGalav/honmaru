# The root-motion step's routines (J8.1)

`fn @ 0x1833D0(f)`, the root-motion step (juggle_walls.md §1), is the only writer of a fighter's
position `f+0xE00` in a frame. The engine's fighters do not move until it and its subtree are
ported (HANDOFF 2026-12-16). This file holds the facts for the routines under it, read from the
disassembly with every branch target computed. Ported in `src/fight/motion.cpp` unless noted.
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
