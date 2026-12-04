#pragma once

// The VU0 macro-mode helpers of the yaw chain (J4): the originals' 0x1D4C60 (sine/cosine),
// 0x1D68C0 (Y-rotation matrix), 0x1D5C60 (Y-rotation composition) and 0x1D4DB8 / 0x1D4DD8
// (quad scales). Facts in docs/specs/yaw_chain.md. Every op is plain PS2 float arithmetic
// through the shared model (t4r::ee) - vsqrt is one rounded sqrt, the vmadd/vmsub forms are
// fused - so the port and the interpreter's VU0 macro mode agree bit for bit.

#include "base/bytes.h"

namespace t4r::sdk {

// fn @ 0x1D4C60(f12 = x) -> {sin x, cos x} bits (the original leaves (sin, cos, ., 0) in
// vf28). With a = (x < 0) ? x + pi/2 : pi/2 - x, the public Sony VU0 sine polynomial gives
// y = sin(a) = cos x; sin x = ±sqrt(1 - y*y) takes the sign of x through the original's
// 0 - q / 0 + q forms.
std::pair<u32, u32> vu0_sincos(u32 x);

// fn @ 0x1D68C0(dst, f12 = A): the 4x4 Y-rotation matrix, rows of 4 floats at dst+0x00..0x30:
// (1,0,0,0), (0,c,s,0), (0,-s,c,0), (0,0,0,1) with (s,c) = vu0_sincos(A).
void rot_y_write(std::span<u8> ram, u32 dst, u32 A);

// fn @ 0x1D5C60(dst, src, f12 = A): compose a Y rotation onto each of the four rows of src:
// (x,z) <- (c*x + s*z, c*z - s*x) with (s,c) = vu0_sincos(A), each row read as a snapshot
// before it is written (the original loads all four quads up front).
void rot_y_compose(std::span<u8> ram, u32 dst, u32 src, u32 A);

// fn @ 0x1D4DB8(dst, src, f12): dst.xyzw = src.xyzw * f12.
void quad_scale(std::span<u8> ram, u32 dst, u32 src, u32 f);

// fn @ 0x1D4DD8(dst, src, f12): dst.xyz = src.xyz * f12, dst.w = src.w.
void quad_scale3(std::span<u8> ram, u32 dst, u32 src, u32 f);

} // namespace t4r::sdk
