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

// The same with the four quaternion words already in hand (callers whose quaternion sits in a
// stack local, which the ports hold as an array instead of an address).
void quat_matrix_words(std::span<u8> ram, u32 out, const u32 q[4]);

// The same again with the matrix as 16 words in hand (callers whose matrix output is the
// original's own stack, which the ports hold as an array). out[0..11] and out[15] are written,
// out[12..14] left as they were.
void quat_matrix_words_to(const u32 q[4], u32 out[16]);

// fn @ 0x252FE0(out, m): the quaternion of the rotation matrix m — the inverse of
// quat_matrix. With the rows at m+0x00/+0x10/+0x20 (stride 0x10, fourth column unused), the
// squared components are x² = (m00−m11−m22+1)/4, y² = (−m00+m11−m22+1)/4, z² =
// (−m00−m11+m22+1)/4 and w² = 1−x²−y²−z² = (m00+m11+m22+1)/4, in the original's exact order
// of operations (every sum/difference single-rounded, the /4 a mul by the 0.25 constant). The
// largest of x², y², z² picks the sign-fixing branch: x² largest negs y when (m01+m10)/4 < 0,
// z when (m20+m02)/4 < 0 and w when (m21−m12)/4 < 0; y² largest negs z when (m12+m21)/4 < 0,
// x when (m01+m10)/4 < 0 and w when (m02−m20)/4 < 0; else (z² largest) negs x when
// (m20+m02)/4 < 0, y when (m12+m21)/4 < 0 and w when (m10−m01)/4 < 0. out[0..3] = x, y, z, w
// as four f32s; the roots are sqrt(|·|) like every EE sqrt. The v0 return is the caller's
// (untouched).
void quat_from_matrix(std::span<u8> ram, u32 out, u32 m);

// fn @ 0x1844D8(m) -> float: the yaw of that matrix, atan2f(-out[2], out[0]).
u32 quat_yaw(std::span<u8> ram, u32 m);

// fn @ 0x184A98(source, frame, fighter, f12 = t): sample the yaw/pitch/roll keyframe rows of
// source at t and write the blended quaternion (4 words) at frame+0x20 - the matrix block and
// intermediate quaternions stay in the original's own stack. Single row (row = trunc(t)) when
// the fraction of t is below 1e-5 or the global 0x2DFBBC is dead with fighter mode 1..7;
// rows trunc(t) and trunc(t)+1 slerped by the fraction otherwise.
void yaw_params(std::span<u8> ram, u32 source, u32 frame, u32 fighter, u32 t);

// fn @ 0x251DA0(out, fwd, ref, frame): the Gram-Schmidt basis of a forward and a reference
// vector (0x251E30(side, skeleton) builds it from skeleton+0x2D0/+0x390): out[0] = *fwd
// (16-byte lq/sq copy, addresses masked & ~15); with d = dot3(*ref, *out): tmp = *out · d
// (sdk::quad_scale), tmp = *ref − tmp (vec::sub4_to), out[2] = normalize3(tmp)
// (vec::normalize3_to at out+0x20), out[1] = out[2] × out[0] (vec::cross_vu_to at
// out+0x10). `frame` (>= 0x50) is the original's stack frame; the 16-byte scratch sits at
// frame+0.
void vec_basis_251da0(std::span<u8> ram, u32 out, u32 fwd, u32 ref, u32 frame);
// The original's 0x251D00(out, fwd, ref): the cousin that derives the first axis instead of
// copying it: out[0] = normalize3(*fwd − *(out+0x30)) (vec::sub4_to then vec::normalize3_to);
// with d = dot3(*ref, *out): tmp = *out·d (sdk::quad_scale), tmp = *ref − tmp (vec::sub4_to),
// out[2] = normalize3(tmp) at out+0x20, out[1] = out[2] × out[0] (vec::cross_vu_to at
// out+0x10). `frame` (>= 0x50) is the original's stack frame; the 16-byte scratch sits at
// frame+0.
void vec_basis_251d00(std::span<u8> ram, u32 out, u32 fwd, u32 ref, u32 frame);

// fn @ 0x2519A0(out, in): the Gram-Schmidt basis of the two vectors in the record at in
// (the caller is body_write, 0x182D28): out[0] = normalize3(*in) (vec::normalize3_to),
// with d = dot3(*(in+0x10), *out) (vec::dot3, the f0 return), tmp = *out · d
// (sdk::quad_scale), tmp = *(in+0x10) − tmp (vec::sub4_to), out[1] = normalize3(tmp)
// (at out+0x10), out[2] = out[0] × out[1] (vec::cross_vu_to at out+0x20), and the
// 16 bytes at in+0x30 copied to out+0x30 (lq/sq, masked). The lq result also lands in
// v0:v1 and the caller stores it to its stack, but nothing reads it. `frame` (>= 0x60)
// is the original's stack frame; the 16-byte scratch sits at frame+0.
void vec_basis_2519a0(std::span<u8> ram, u32 out, u32 in, u32 frame);

// fn @ 0x1A0D40(fighter, source, f12 = t) -> float: the reaction yaw step. Returns +0.0f when
// the fighter mode (fighter+0x4C) is neither 0 nor 6; otherwise blends toward the keyframed
// orientation and returns the resulting yaw. frame (>= 0x30 bytes) is the frame scratch; the
// quaternion lands at frame+0x20.
u32 reaction_yaw(std::span<u8> ram, u32 fighter, u32 source, u32 t, u32 frame);

} // namespace t4r::fight
