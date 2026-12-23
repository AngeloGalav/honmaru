#pragma once

// The camera director (J8.1): the per-frame shot selection and camera-position overwrite.
// The facts are in docs/specs/camera_director.md (the original 0x216928).

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x216928(A, B): A and B are the fighter pointers, `sp` the port's stack frame
// (the original's $sp: the position quad lives at sp+0x00, exactly as on the original's stack),
// `call` runs the unported callees (0x216880, 0x2172E0, 0x21E678, 0x21DDA8) through the
// dispatcher.
void camera_director(std::span<u8> ram, u32 a, u32 b, u32 sp,
                     u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
