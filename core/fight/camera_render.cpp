// The camera render record, ported from the facts in docs/specs/camera_render.md (the original's
// 0x18D3A0). The three small callees are ported (camera_result_float, flow_addr_1cc969c/1cc96a0);
// 0x258DB0 goes through the dispatcher hook and runs as the original until it is ported.

#include "fight/camera_render.h"

#include <bit>

#include "base/ee_float.h"
#include "fight/camera_view.h"
#include "fight/frame.h"
#include "fight/vec4.h"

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
    const u32 fl[7] = {focal, std::bit_cast<u32>(320.0f / wide_x), 0x43700000u, 0x44FF0000u, rd32(ram, 0x355DA0),
                       rd32(ram, kBlock + 0x7C), rd32(ram, kBlock + 0x80)};
    call(ram, 0x00258DB0, nullptr, 0, fl, 7);
}

void camera_projection(std::span<u8> ram, u32 sp, u32 focal, u32 w320, u32 w240, u32 w2040,
                       u32 wide, u32 near, u32 far) {
    // §1: the two normalized column matrices. Each column: (x, y, z, 0) at sp, normalized in
    // place, then stored one column into the row-major 4x4 record. The prologue also parks the
    // raw near word at 0x2DB4A8 (swc1 f23, -0x4B58).
    const u32 nf = ee::neg(focal);
    wr32(ram, 0x2DB4A8, near);
    const auto column = [&](u32 mat, u32 col, u32 x, u32 y, u32 z) {
        wr32(ram, sp + 0x0, x);
        wr32(ram, sp + 0x4, y);
        wr32(ram, sp + 0x8, z);
        wr32(ram, sp + 0xC, 0u);
        vec::normalize3_to(ram, sp, sp);
        for (u32 r = 0; r < 4; r++)
            wr32(ram, mat + 0x10 * r + 4 * col, rd32(ram, sp + 4 * r));
    };
    column(0x2DB4F0, 0, focal, 0u, w320);
    column(0x2DB4F0, 1, nf, 0u, w320);
    column(0x2DB4F0, 2, 0u, focal, w240);
    column(0x2DB4F0, 3, 0u, nf, w240);
    column(0x2DB4B0, 0, focal, 0u, w2040);
    column(0x2DB4B0, 1, nf, 0u, w2040);
    column(0x2DB4B0, 2, 0u, focal, wide);
    column(0x2DB4B0, 3, 0u, nf, wide);

    // §2: the two projection matrices. The second scales the near plane by gp-0x6DE0 only
    // after the first block consumed the raw near.
    constexpr u32 kOne = 0x3F800000u, kNegTwo = 0xC0000000u;  // f25 = 1.0, f24 = lui 0xC000 = −2.0
    const u32 d1 = ee::sub(far, near);
    vec::identity_to(ram, 0x2DB610);
    wr32(ram, 0x2DB610 + 0x00, ee::div(focal, w320));
    wr32(ram, 0x2DB610 + 0x14, ee::div(focal, w240));
    wr32(ram, 0x2DB610 + 0x3C, 0u);
    wr32(ram, 0x2DB610 + 0x2C, kOne);
    wr32(ram, 0x2DB610 + 0x28, ee::div(ee::add(far, near), d1));
    wr32(ram, 0x2DB610 + 0x38, ee::div(ee::mul(ee::mul(far, near), kNegTwo), d1));
    const u32 near2 = ee::mul(near, rd32(ram, 0x355D90));  // gp-0x6DE0: 1.01
    const u32 d2 = ee::sub(far, near2);
    vec::identity_to(ram, 0x2DB5D0);
    wr32(ram, 0x2DB5D0 + 0x00, ee::div(focal, w2040));
    wr32(ram, 0x2DB5D0 + 0x3C, 0u);
    wr32(ram, 0x2DB5D0 + 0x14, ee::div(focal, wide));
    wr32(ram, 0x2DB5D0 + 0x28, ee::div(ee::add(far, near2), d2));
    wr32(ram, 0x2DB5D0 + 0x2C, kOne);
    wr32(ram, 0x2DB5D0 + 0x38, ee::div(ee::mul(ee::mul(far, near2), kNegTwo), d2));
}

} // namespace t4r::fight
