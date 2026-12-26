#include "fight/pose_drivers.h"
#include "fight/direct.h"

#include <initializer_list>

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    PoseCall call;
    [[gnu::always_inline]] u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call_near(call, ram, addr, a, f);
    }
};

constexpr u32 kPaused = 0x1A8F70, kCopyM = 0x1D5990;

} // namespace

void skeleton_pose(std::span<u8> ram, u32 f, u32 sp, PoseCall call, const MotionWork& work) {
    const Out c{ram, call};
    const u32 side = rd16(ram, f + 0x3E);
    wr32(ram, sp + 0x50, side);
    const u32 skel = rd32(ram, f + 0xF08);
    const u32 bones = rd32(ram, skel + 0x18C);
    wr32(ram, sp + 0x54, bones);
    c(0x182D28, {side, f, work.pose, bones});
    {
        u32 node = bones + 0x3E70, rec = rd32(ram, skel + 0x1A0) + 0x534;
        for (s32 k = s32(rd32(ram, skel + 0x17C)); k > 0; k--, node += 0x90, rec += 0xC)
            c(0x18D9E0, {node, rec});
    }
    c(0x183B88, {f});
    c(0x1842F8, {f});
    c(0x2586A8, {f});
    if (rd32(ram, f + 0xE74) != 0) {
        const u32 w = rd32(ram, f + 0xE88);
        for (u32 b = 1; b < 0x16; b++) {
            wr32(ram, sp + 0x58, b + 1);
            const u32 n = bones + 0x90 * b;
            for (u32 k = 0; k < 3; k++) {
                const u32 v = sp + 0x10 * k;
                c(0x1D4DD8, {v, rd32(ram, rd32(ram, f + 0xF08) + 0x1AC) + 0x40 * b + 0x10 * k}, {w});
                c(0x1D4CF8, {v, v, n + 0x10 * k});
                wr32(ram, v + 0xC, 0);
            }
            c(0x1D4E90, {n, sp});
            const u32 d = c(0x1D4F78, {sp + 0x10, n});
            c(0x1D4DB8, {sp + 0x40, n}, {d});
            c(0x1D4D38, {sp + 0x40, sp + 0x10, sp + 0x40});
            c(0x1D4E90, {n + 0x10, sp + 0x40});
            c(0x1D4F58, {n + 0x20, n, n + 0x10});
        }
    }
    if (c(kPaused, {}) == 0) {
        u32 m = rd32(ram, rd32(ram, f + 0xF08) + 0x1A8), node = bones;
        for (u32 i = 0; i < 0x16; i++, m += 0x40, node += 0x90)
            c(kCopyM, {m, node});
    }
}

void skeleton_eval(std::span<u8> ram, u32 f, u32 sp, PoseCall call) {
    skeleton_pose(ram, f, sp, call);
    skeleton_solve(ram, f, call);
}

void skeleton_solve(std::span<u8> ram, u32 f, PoseCall call) {
    const Out c{ram, call};
    const u32 side = rd16(ram, f + 0x3E), bones = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    c(0x18B5E8, {f});
    if (c(kPaused, {}) == 0)
        c(0x1B8798, {f});
    c(0x187808, {f});
    if (rd32(ram, 0x2DFBBC) == 0x2DFC18)
        c(0x26A018, {0x2DFEE8, f});
    c(0x251E30, {side, bones});
}

void world_matrices(std::span<u8> ram, u32 f, PoseCall call) {
    const Out c{ram, call};
    const u32 skel = rd32(ram, f + 0xF08);
    u32 node = rd32(ram, skel + 0x18C);
    c(kCopyM, {f + 0xE10, f + 0xDD0});
    for (u32 i = 0; i < 0x6F; i++, node += 0x90)
        c(0x1D57C0, {node + 0x40, rd32(ram, node + 0x80) + 0x40, node});
    c(0x258D50, {f});
    c(0x243728, {skel});
    c(0x18E1E0, {rd32(ram, skel + 0x198), skel, rd32(ram, skel + 0x180), f + 0x660});
    c(0x1896E0, {f});
}

} // namespace t4r::fight
