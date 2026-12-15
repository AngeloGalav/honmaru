#pragma once

// The head and eye aim and the arm pose (J5): the original's 0x18B5E8(f), run each frame after the
// body collision. It aims the eyes and the two aim bones (fp+0x1B0 and fp+0x240) at the opponent's
// head, blends the yaw and pitch with the per-slot state at 0x357B28, twists the root by the arm
// spin, and runs the two arm IKs. Facts in docs/specs/head_aim.md. Works on a byte image of EE RAM
// indexed by EE address; float values are PS2 float bits.

#include "base/bytes.h"

namespace t4r::fight {

// The calls the routine makes outside the ported code, by the original's entry point: integer
// arguments then the f12/f13 float bits; the result is v0, except for the float callees (0x251940,
// 0x297DA8) whose result comes back as the f0 bits.
struct HeadAimHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf);
};

// The original's 0x18B5E8(f). S is 0x270 bytes of RAM the port uses as the original's stack frame:
// its temporaries sit at the same offsets as the original's sp+0x00..0x1B0, so what the original
// carries in stale stack - the track flag at sp+0x178 outside the pause path - is the same memory.
void head_aim(std::span<u8> ram, u32 f, u32 S, const HeadAimHooks& h);

// fn @ 0x18B260(bone, slot, yaw, pitch): head_aim's rig setter (head_aim.md §2). The matrix at
// S+0x20 becomes rot_z(pitch) (the jal 0x18DCC0) with rot_x(yaw) composed onto it (the jal
// 0x1D5BF0); its quaternion (quat_from_matrix, the jal 0x252FE0, at S) is slerped from the bone's
// own matrix quaternion (the second jal 0x252FE0, at S+0x10) by the hit-tracking countdown
// s32@(0x357B28 + 4·slot) divided by 6.0 (cvt.s.w chopped; the jal 0x252D38), and the result is
// written back to the bone (quat_matrix, the jal 0x252C28). S is 0x60 bytes of RAM (the
// original's stack frame). v0 is what the last quad_scale in quat_matrix leaves (its mfc1 at
// 0x1D4DBC): the bits of the slerped quaternion's z (S+8); the callers 0x18C4F8/0x18C580 ignore it.
u32 head_aim_set_bone(std::span<u8> ram, u32 bone, u32 slot, u32 yaw, u32 pitch, u32 S);

// fn @ 0x18B320(bone, slot, yaw, pitch): the stage-2 rig setter (head_aim.md §2, §7; bone
// fp+0x240). Same as head_aim_set_bone but the matrix at S+0x20 is rot_y_transpose_write(pitch)
// (the jal 0x1D6918), then rot_z_compose by yaw and by pi/2 (u32@0x355C0C; the two jal 0x1D5CD0)
// and rot_y_compose by pi/2 (the jal 0x1D5C60). Then the same quaternion blend by the countdown
// s32@(0x357B28 + 4·slot) / 6.0 into the bone, and the same v0 (the quaternion's z bits, S+8).
u32 head_aim_set_bone2(std::span<u8> ram, u32 bone, u32 slot, u32 yaw, u32 pitch, u32 S);

} // namespace t4r::fight
