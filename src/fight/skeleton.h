#pragma once

// The body against the stage (J4, job 8): the original's 0x187808(f), run each frame after the
// root motion. It recomposes the skeleton, plants the feet on the stage, sets the anchor height
// (f+0xE04), tilts the hips and the spine, runs the bone steps and the two-bone IKs of the legs and
// the arms, and pitches the toes and the head. Facts in docs/specs/juggle_walls.md §7. Works on a
// byte image of EE RAM indexed by EE address; float values are PS2 float bits.

#include "base/bytes.h"

namespace t4r::fight {

// The calls the routine makes outside the ported code, by the original's entry point:
// 0x253E28(f, f12 = t) samples the fighter's motion at frame t into the bone array at 0x1D40EA0
// (args = {f}, fargs = {t}); 0x297DA8(f12 = x), asinf, is called only for |x| > 1 (the wrapper's
// error path; fargs = {x}) and its result is used.
struct SkeletonHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf);
};

// The original's 0x187808(f). scratch is 0x40 bytes of RAM the port may use for the vectors its
// callees take by address (the original keeps them in its stack frame).
void body_collision(std::span<u8> ram, u32 f, u32 scratch, const SkeletonHooks& h);

// fn @ 0x18DCC0(dst, f12 = a) with the VU0 macro 0x18D968: rows 0..2 of the rotation by a about
// z — (c, s, 0, 0), (-s, c, 0, 0), (0, 0, 1, 0) at dst, dst+0x10, dst+0x20; row 3 untouched.
// c is the Sony VU0 sine polynomial at pi/2 -+ a (pi/2 read from u32@0x355BBC), s =
// +-sqrt(1 - c*c) with the sign of a. juggle_walls.md §7 helpers.
void rot_z(std::span<u8> ram, u32 dst, u32 a);

} // namespace t4r::fight
