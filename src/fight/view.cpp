#include "fight/view.h"

#include "base/ee_float.h"
#include "fight/demo.h"

namespace t4r::fight {

namespace {
constexpr u32 kView = 0x2C66A0;          // the view volume block
constexpr u32 kViewMatrix = 0x1CC9800;   // slot 1 of the 0x150-byte array at 0x1CC96B0
constexpr u32 kProbeOn = 0x3560F0;       // u32: 0 = no view probes
constexpr u32 kProbeOff = 0x357784;      // u32: non-zero = no view probes (the original's 0x197DB8)
constexpr u32 kStageKind = 0x357D5C;     // u32 (the original's 0x197A98)
constexpr u32 kBodyHeight = 0x448FC000;  // 1150.0 (0x355048 / 0x35504C)

u32 plane_dot(ByteSpan ram, u32 plane, u32 x, u32 y, u32 z) {
    u32 acc = ee::mul(rd32(ram, plane + 0), x);
    acc = ee::madd(acc, rd32(ram, plane + 4), y);
    return ee::madd(acc, rd32(ram, plane + 8), z);
}
} // namespace

u32 view_sphere_test(ByteSpan ram, u32 point, u32 r) {
    if (ee::compare(rd32(ram, kView + 0x1D0), ee::add(rd32(ram, point + 8), r)) > 0)
        return 0;
    const u32 p = point & ~15u; // the copy is a quadword load
    u32 x = rd32(ram, p + 0), y = rd32(ram, p + 4);
    const u32 z = rd32(ram, p + 8);
    if (ee::compare(0, x) < 0)
        x = ee::neg(x);
    if (ee::compare(0, y) < 0)
        y = ee::neg(y);
    const u32 a = plane_dot(ram, kView + 0x150, x, y, z);
    const u32 b = plane_dot(ram, kView + 0x180, x, y, z);
    if (ee::compare(r, a) <= 0 && ee::compare(r, b) <= 0)
        return 1;
    const u32 nr = ee::neg(r);
    if (ee::compare(a, nr) < 0)
        return 0;
    return ee::compare(b, nr) < 0 ? 0 : 2;
}

u32 view_point_test(std::span<u8> ram, u32 point, u32 m, u32 frame) {
    const u32 p = point & ~15u;
    const u32 x = rd32(ram, p + 0), y = rd32(ram, p + 4), z = rd32(ram, p + 8);
    const u32 w = 0x3F800000; // 1.0
    for (u32 i = 0; i < 4; i++) {
        u32 acc = ee::mul(rd32(ram, m + 0x00 + 4 * i), x);
        acc = ee::madd(acc, rd32(ram, m + 0x10 + 4 * i), y);
        acc = ee::madd(acc, rd32(ram, m + 0x20 + 4 * i), z);
        wr32(ram, frame + 4 * i, ee::madd(acc, rd32(ram, m + 0x30 + 4 * i), w));
    }
    return view_sphere_test(ram, frame, rd32(ram, point + 0x0C));
}

u32 fighter_view_probe(std::span<u8> ram, u32 f, u32 frame) {
    const u32 state = f + 0xF0C;
    auto clear0 = [&] {
        wr32(ram, rd32(ram, state), 0);
        return 0u;
    };
    if (rd32(ram, f + 0x4C) == 6) {
        if (s32(rd32(ram, f + 0x6BC)) > 0)
            return clear0();
        if (rd16(ram, f + 0x15C) != rd16(ram, rd32(ram, f + 0xC0) + 0x10))
            return clear0();
        if (rd8(ram, f + 0x19B) == 0) {
            wr32(ram, rd32(ram, state), 3);
            return 1;
        }
    }
    if (rd32(ram, kProbeOn) == 0 || rd32(ram, kProbeOff) != 0)
        return clear0();
    // The probe sphere: centre at the body (+1150.0 above the position), radius 1000.0; on stage
    // kind 8 for character 0xF, 200.0 higher and radius 2000.0.
    const u32 pt = frame;
    wr32(ram, pt + 0, rd32(ram, f + 0x00));
    wr32(ram, pt + 8, rd32(ram, f + 0x08));
    wr32(ram, pt + 0xC, 0x447A0000); // 1000.0
    if (rd32(ram, kStageKind) == 8 && rd32(ram, f + 0x50) == 0xF) {
        wr32(ram, pt + 0xC, 0x44FA0000); // 2000.0
        wr32(ram, pt + 4, ee::add(ee::add(rd32(ram, f + 0x04), kBodyHeight), 0x43480000)); // + 200.0
    } else {
        wr32(ram, pt + 4, ee::add(rd32(ram, f + 0x04), kBodyHeight));
    }
    if (demo_active(ram))
        wr32(ram, pt + 4, ee::add(rd32(ram, pt + 4), rd32(ram, rd32(ram, state) + 0x58)));
    wr32(ram, rd32(ram, state), 0);
    if (rd8(ram, f + 0x191) != 0) {
        if (view_point_test(ram, pt, kViewMatrix, frame + 0x10) == 0)
            wr32(ram, rd32(ram, state), 2);
        const u32 s = rd32(ram, state);
        if (rd32(ram, f + 0x4C) != 5) {
            wr32(ram, s, rd32(ram, s) | (rd32(ram, s) != 0 ? 1u : 0u));
        } else if ((s32(rd16(ram, f + 0x3E)) - 20) % 5 != 0) {
            wr32(ram, s, rd32(ram, s) | 1u);
        }
        return rd32(ram, rd32(ram, state)) & 1;
    }
    const u32 s = rd32(ram, state);
    if (rd16(ram, s + 0x14) == 1)
        return rd32(ram, s) & 1;
    if (view_point_test(ram, pt, kViewMatrix, frame + 0x10) == 0)
        wr32(ram, rd32(ram, state), 2);
    return rd32(ram, rd32(ram, state)) & 1;
}

} // namespace t4r::fight
