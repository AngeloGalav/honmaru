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
