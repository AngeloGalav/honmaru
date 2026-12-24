#pragma once

// The rig builder (J8.1): 0x18FD30 takes the frame the rig floor frame left at u32 block+0x34 and
// re-projects the rig's bone lists into it. Facts: docs/specs/rig_builder.md. It calls nothing:
// every loop is its own, so the port needs no hook.

#include "base/bytes.h"
#include "fight/vec4.h"

namespace t4r::fight {

// fn @ 0x18FD30(block, a1, a2): rig_builder.md §1-7. a1 is the camera (read at §6 head), a2 is
// dead. The builder's own stack scratch is kept in locals: nothing above the compared RAM reads it.
void rig_builder(std::span<u8> ram, u32 block, u32 a1);
// What it takes of the frame around it: the floor's frame with its inverse, the bone the cloth hangs on (at block+0x08) and the wind (at a1). With
// these given, the fighters may move on while it works.
struct RigGiven {
    vec::Mat frame, inverse, bone;
    vec::V4 wind;
    static RigGiven of(ByteSpan ram, u32 block, u32 a1, const vec::Mat& frame, const vec::Mat& inverse) {
        return {frame, inverse, vec::load_m(ram, rd32(ram, block + 0x08) & ~15u), vec::load(ram, a1 & ~15u)};
    }
};
void rig_builder(std::span<u8> ram, u32 block, const RigGiven& given);

} // namespace t4r::fight
