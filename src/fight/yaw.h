#pragma once

// The reaction yaw step of the move-setup step fn @ 0x1A25A8 (J4): the quaternion chain
// behind the originals' 0x1A0D40. The facts are in docs/specs/yaw_chain.md. The frame is the
// caller's stand-in for the original's stack frame: yaw_params writes the quaternion at
// frame+0x20..0x2F, reaction_yaw reads it back.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x252B88(dst, axis, f12 = theta): the quaternion (axis.xyz * sin(theta/2), cos(theta/2)).
void quat_axis(std::span<u8> ram, u32 dst, u32 axis, u32 theta);

// fn @ 0x252D38(dst, qa, qb, f12 = frac): spherical linear interpolation of two quaternions.
void quat_slerp(std::span<u8> ram, u32 dst, u32 qa, u32 qb, u32 frac);

// fn @ 0x252C28(out, m): the rotation matrix of the quaternion m = m[0..3]. Writes
// out[0..11] with out[3] = out[7] = out[11] = 0 and out[15] = 1.0f (13 words, out[12..14]
// untouched); the three quad scales multiply m by m0, m1 and m2.
void quat_matrix(std::span<u8> ram, u32 out, u32 m);

// fn @ 0x1844D8(m) -> float: the yaw of that matrix, atan2f(-out[2], out[0]).
u32 quat_yaw(std::span<u8> ram, u32 m);

// fn @ 0x184A98(source, frame, fighter, f12 = t): sample the yaw/pitch/roll keyframe rows of
// source at t and write the blended quaternion (4 words) at frame+0x20 - the matrix block and
// intermediate quaternions stay in the original's own stack. Single row (row = trunc(t)) when
// the fraction of t is below 1e-5 or the global 0x2DFBBC is dead with fighter mode 1..7;
// rows trunc(t) and trunc(t)+1 slerped by the fraction otherwise.
void yaw_params(std::span<u8> ram, u32 source, u32 frame, u32 fighter, u32 t);

// fn @ 0x1A0D40(fighter, source, f12 = t) -> float: the reaction yaw step. Returns +0.0f when
// the fighter mode (fighter+0x4C) is neither 0 nor 6; otherwise blends toward the keyframed
// orientation and returns the resulting yaw. frame (>= 0x30 bytes) is the frame scratch; the
// quaternion lands at frame+0x20.
u32 reaction_yaw(std::span<u8> ram, u32 fighter, u32 source, u32 t, u32 frame);

} // namespace t4r::fight
