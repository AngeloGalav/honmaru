#pragma once

// The camera shot helpers (J8.1): the FOV look-at builder (the original's 0x215E88), the shot-pair
// blend and push-out (0x21D9E0) and the shot distance metric (0x21E310) that the shot selector
// 0x2172E0 runs below it. Facts in docs/specs/camera_shot_helpers.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x215E88(dst, eye, target, fov): the 4x4 look-at matrix at dst, built from the eye point,
// the eye→target direction and the up quad at 0x317A60; the half-angle tanf is computed and
// discarded. `sp` is the port's frame (scratch quads at sp+0/0x10/0x20).
void camera_lookat_fov(std::span<u8> ram, u32 sp, u32 dst, u32 eye, u32 target, u32 fov);

// fn @ 0x21D9E0(outA, outB, X, Y, Z, W, flag, f12, f13, w): outA = X·w + Z·(1−w),
// outB = Y·w + W·(1−w) (w component 1.0), return f12·w + f13·(1−w); with flag, outA is then
// placed at the blended distance flow_dist_3d(X,Y)·w + flow_dist_3d(Z,W)·(1−w) from outB, along
// the outA−outB line. `sp` is the port's frame (the difference quad sits at sp+0).
u32 camera_shot_blend(std::span<u8> ram, u32 sp, u32 out_a, u32 out_b, u32 px, u32 py, u32 pz,
                      u32 pw, u32 flag, u32 f12, u32 f13, u32 w,
                      u32 (*call)(std::span<u8>, u32, const u32*, u32));

// fn @ 0x21E310(M, P, obj1, obj2, fov): the shot table rows of obj1/obj2 (s16@+0x3C of the table
// at 0x2CA540), each pushed 500.0 horizontally away from P; the FOV look-at from M to P landing
// at the frame base (sp+0x00); both rows projected by that look-at matrix; and the clamped
// screen-distance metric over their integer grid differences (spec §3). `sp` is the port's frame.
u32 camera_shot_distance(std::span<u8> ram, u32 sp, u32 mat, u32 pivot, u32 obj1, u32 obj2,
                         u32 fov);

} // namespace t4r::fight
