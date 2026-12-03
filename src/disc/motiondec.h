#pragma once

// Motion payload decoder (docs/formats/skeleton.md §5.7): reproduces the original routine at
// 0x1856B8. Each motion stores frame 0 and frame N-1 as 3 s16 per channel, plus 16-frame delta
// segments; the decoder rebuilds a frame and turns each channel's triple into a 16-byte record:
// translations (type 12) as (x, y, z, 1.0) floats, rotations (types 5-8) as unit quaternions
// from three angles through the game's VU0 sin/cos. Fractional times blend two frames (linear /
// shortest-arc slerp). Body banks (23 channels) only; hand/face banks have other headers.

#include <utility>
#include <vector>

#include "base/bytes.h"
#include "disc/motion.h"

namespace t4r {

// Integer frame of the motion at `entry`; out gets 4 floats per channel (frame clamps to N-1).
void motion_decode_frame(const MotionBank& bank, u32 entry, u32 frame, std::vector<float>& out);

// Time in frames: floor(t) alone when the fraction is under 1e-5, else blended with floor(t)+1.
void motion_decode_time(const MotionBank& bank, u32 entry, float t, std::vector<float>& out);

// The game's codec trig (docs/formats/skeleton.md §5.7, corrected by full-bank verification):
// the axis angles (ax, ay) go through fn_1D4C60: cos(a) = P(pi/2 - |a|) and
// sin(a) = sign(a) * sqrt(1 - cos^2) — exactly 0 for tiny angles, 0 at +-pi. P is the game's
// polynomial (VU0 constants at 0x2B6330) in PS2 float. The half angle (az/2) instead calls the
// SDK sinf/cosf below. All return/accept PS2 float bit patterns.
std::pair<u32, u32> ee_sincos_axis(u32 a); // (sign*sqrt(1-cos^2), cos) — axis angles
u32 ee_cos(u32 a);                         // P(pi/2 - |a|)

// The original's slerp of two quaternion records (0x252D38), exposed for differential testing.
void slerp_short(const float* a, const float* b, float t, float* out);

// The SDK libm float routines the codec and slerp use (sinf 0x297B30, cosf 0x297988,
// acosf 0x298228, sqrt 0x299310), exposed for differential testing against the original.
u32 sdk_sin(u32 a);  // sin(a), valid for |a| < 3*pi/4
u32 sdk_cos(u32 a);  // cos(a), valid for |a| < 3*pi/4
u32 sdk_acos(u32 a); // acos(a) on [-1, 1]
u32 sdk_sqrt(u32 a); // sqrt(|a|), rounded up when inexact

} // namespace t4r
