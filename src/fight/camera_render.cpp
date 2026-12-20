// The camera render record, ported from the facts in docs/specs/camera_render.md (the original's
// 0x18D3A0). The three small callees are ported (camera_result_float, flow_addr_1cc969c/1cc96a0);
// 0x258DB0 goes through the dispatcher hook and runs as the original until it is ported.

#include "fight/camera_render.h"

#include "fight/frame.h"

namespace t4r::fight {

namespace {

constexpr u32 kRecord = 0x2DB530;   // the render record
constexpr u32 kBlock = 0x1CC9620;   // the camera working block (camera.md §1)
constexpr u32 kOne = 0x3F800000u;

} // namespace

void camera_render_setup(std::span<u8> ram,
                         u32 (*call)(std::span<u8>, u32, const u32*, u32, const u32*, u32)) {
    // §1: the record. The gp floats are read from RAM, like the original's lwc1.
    wr32(ram, kRecord + 0x18, rd32(ram, 0x355D94));  // gp-0x6DDC
    wr32(ram, kRecord + 0x00, kOne);
    wr32(ram, kRecord + 0x08, kOne);
    wr32(ram, kRecord + 0x0C, rd32(ram, 0x355D9C));  // gp-0x6DD4
    wr32(ram, kRecord + 0x14, rd32(ram, 0x355D98));  // gp-0x6DD8
    wr32(ram, kRecord + 0x04, kOne);
    wr32(ram, kRecord + 0x10, rd32(ram, 0x355D98));  // the jal 0x216688 delay slot
    const u32 focal = camera_result_float(ByteSpan(ram), 0);

    // §2: the 0x258DB0 call. The delay slots see the previous callee's v0, so f17 reads
    // block+0x7C (0x2167E0's 0x1CC969C) and f18 reads block+0x80 (0x216800's 0x1CC96A0).
    const u32 fl[7] = {focal, 0x43A00000u, 0x43700000u, 0x44FF0000u, rd32(ram, 0x355DA0),
                       rd32(ram, kBlock + 0x7C), rd32(ram, kBlock + 0x80)};
    call(ram, 0x00258DB0, nullptr, 0, fl, 7);
}

} // namespace t4r::fight
