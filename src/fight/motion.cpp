#include "fight/motion.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    MotionCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

} // namespace

u32 motion_relevel(std::span<u8> ram, u32 obj, u32 mode, u32 sp, MotionCall call) {
    const Out c{ram, call};
    const u32 m0 = sp, m1 = sp + 0x40, m2 = sp + 0x80, axis = sp + 0xC0;
    c(0x2A23C4, {axis, 0, 0x10});
    wr32(ram, axis + 4, 0xBF800000u); // (0, -1, 0, 0): the swc1 in the next jal's delay slot
    c(0x1D59D8, {m0});
    c(0x252C28, {m0, obj + 0x30});
    if (mode == 1)
        return 1;
    if (ee::compare(ee::abs(rd32(ram, m0 + 0x14)), rd32(ram, 0x355B08)) < 0)
        return 1;
    c(0x1D59D8, {m1});
    c(0x1D59D8, {m2});
    c(0x252C28, {m1, obj + 0x40});
    c(0x252C28, {m2, obj + 0x50});
    c(0x1D57C0, {m1, m0, m1});
    c(0x1D57C0, {m2, m0, m2});
    const u32 yaw = c(0x1844D8, {obj + 0x20});
    c(0x252B88, {obj + 0x30, axis}, {yaw});
    c(0x252C28, {m0, obj + 0x30});
    c(0x1D58F0, {m0, m0});
    c(0x18DD88, {m1, m0, m1});
    c(0x18DD88, {m2, m0, m2});
    c(0x252FE0, {obj + 0x40, m1});
    c(0x252FE0, {obj + 0x50, m2});
    return 0;
}

} // namespace t4r::fight
