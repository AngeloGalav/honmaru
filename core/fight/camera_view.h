#pragma once

// The camera view builder (J8.1): the original's 0x216BB8, the routine that turns the camera working
// block at 0x1CC9620 into the frame's focal length, look-at matrix, projection object and their
// product. The facts are in docs/specs/camera_view.md.

#include <array>

#include "base/bytes.h"

namespace t4r::fight {

// The wide pictures' (docs/WIDESCREEN.md): the width of a thing on the screen over what the console gives it. 1 on the console, and in every test.
inline float wide_x = 1.0f;
// The console's own matrix from the world to the screen, while the picture is wide: what the computer's player reads of the screen comes from it.
inline std::array<u32, 16> console_screen{};
// Where a 2D thing goes to be over the place x of the 3D picture, once the 2D is drawn narrower around the middle.
inline s32 over_wide(s32 x) { return wide_x == 1 ? x : 320 + s32(float(x - 320) / wide_x); }

// fn @ 0x216BB8(): takes no arguments (its caller's fighter pointers stay in registers it does not
// read). `sp` is the port's stack frame base (the original's $sp: the scratch quads sit at
// sp+0x10/0x20/0x30/0x40, and the obj-init callee reads its stack argument at sp+0). `call` runs the
// callees through the dispatcher (hook_call_f: the float-argument ones need it). Returns the
// flow_mode gate's v0 (docs/specs/camera_view.md §5).
u32 camera_view_build(std::span<u8> ram, u32 sp,
                      u32 (*call)(std::span<u8>, u32, const u32*, u32, const u32*, u32));

} // namespace t4r::fight
