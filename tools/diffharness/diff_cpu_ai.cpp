// Differential test for the CPU fighter AI tick 0x253FF0 (t4r::fight::cpu_ai_tick), on the user's
// fight save state (T4R_FIGHT_STATE; game data, never committed; skipped without it). The AI object,
// its fighter, the replay record and the camera-cut matrix are synthetic (so every branch is
// reachable), the stage walls, the stage floor, the camera projection and the P0/P1 fighters come
// from the capture. Facts: docs/specs/cpu_ai.md. The callees 0x2215C0, 0x189D18, 0x2A23C4, 0x1D59D8,
// 0x1D5990, 0x254EB0 and 0x254F30 are ported; 0x1952B0 (the wall query) runs as the original, nested.

#include "harness.h"
#include "state_run.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "base/ee_float.h"
#include "fight/dispatch.h"

namespace t4r::diff {
namespace {

// Synthetic bases (below the compared end, above the capture's used heap top in every fight state).
constexpr u32 kAi = 0x1300000, kFighter = 0x131000, kRec = 0x132000, kMat = 0x133000;
constexpr u32 kMOut = 0x134000, kEOut = 0x134004;
constexpr u32 kOther = 0x135000; // four synthetic solver-2 objects, stride 0x3000

u32 fpick(Rng& r, std::initializer_list<float> v) {
    const float f = *(v.begin() + size_t(r.range(0, int(v.size()) - 1)));
    return ee::from_host(f);
}

void vec_rand(Rng& r, std::span<u8> ram, u32 a) {
    const u32 x = fpick(r, {0.f, 0.5f, -0.5f, 1.f, -1.f, 10.f, -10.f, 100.f, -100.f, 1000.f, -1000.f});
    const u32 y = fpick(r, {0.f, 1.f, 40.f, -40.f});
    const u32 z = fpick(r, {0.f, 0.5f, -0.5f, 1.f, -1.f, 10.f, -10.f, 100.f, -100.f, 100.f, 1000.f,
                            -1000.f});
    wr32(ram, a, x);
    wr32(ram, a + 4, y);
    wr32(ram, a + 8, z);
    wr32(ram, a + 12, r.chance(0.5) ? 0x3F800000u : 0u);
}

StateArgs setup(std::span<u8> ram, Rng& r) {
    auto pick = [&](std::initializer_list<u32> v) {
        return *(v.begin() + size_t(r.range(0, int(v.size()) - 1)));
    };
    // The capture's P0 position keeps the synthetic fighter inside the stage (floor, projection).
    const u32 p0 = rd32(ram, 0x2A9420), p1 = rd32(ram, 0x2A9424);
    const u32 px = rd32(ram, p0 + 0xE40), pz = rd32(ram, p0 + 0xE48);
    const float jx = ee::to_host(px) + r.uniform(-50.f, 50.f);
    const float jz = ee::to_host(pz) + r.uniform(-50.f, 50.f);

    // The AI object.
    std::memset(ram.data() + kAi, 0, 0x200);
    wr32(ram, kAi + 0x00, pick({0, 1, 2, 3, 7})); // the state word
    wr32(ram, kAi + 0xB4, pick({0, 1, 2, 3, 4, 1244, u32(r.range(0, 3000))})); // counter
    wr32(ram, kAi + 0xB8, u32(r.range(0, 5000))); // state-change counter
    wr32(ram, kAi + 0xC0, kFighter);
    wr32(ram, kAi + 0x118, pick({0, 6, 100, 0xFFFFFFFF, 0xFFFFFEC8})); // the timer (incl. < 0)
    wr32(ram, kAi + 0xBC, pick({0, 1}));
    wr32(ram, kAi + 0x11C, pick({0u, rd32(ram, 0x2C5600)})); // solver 3's last wall node
    for (u32 off : {0x30u, 0xD0u, 0xF0u, 0xA0u, 0x60u, 0x90u, 0x40u, 0x50u, 0x70u, 0x80u})
        vec_rand(r, ram, kAi + off);
    wr32(ram, kAi + 0x30, ee::from_host(jx));
    wr32(ram, kAi + 0x38, ee::from_host(jz));
    if (r.chance(0.35)) // +0xD0 == +0x30: the +0x108 == 0 turn branch
        for (u32 k = 0; k < 4; k++)
            wr32(ram, kAi + 0xD0 + 4 * k, rd32(ram, kAi + 0x30 + 4 * k));
    if (r.chance(0.35)) // +0xA0 == +0x30: the solver-3 gate skips the wall solver
        for (u32 k = 0; k < 4; k++)
            wr32(ram, kAi + 0xA0 + 4 * k, rd32(ram, kAi + 0x30 + 4 * k));

    // The fighter, its replay record and the camera-cut matrix.
    std::memset(ram.data() + kFighter, 0, 0xF20);
    wr32(ram, kFighter + 0x00, ee::from_host(jx));
    wr32(ram, kFighter + 0x04, fpick(r, {0.f, 40.f}));
    wr32(ram, kFighter + 0x08, ee::from_host(jz));
    wr16(ram, kFighter + 0x0E, u16(pick({0, 1, 0x100, 0x7FFF, 0x8000, 0xFFFF, u32(r.range(0, 0xFFFF))})));
    wr32(ram, kFighter + 0x6D4, r.u32_() & pick({~0x4040u, ~0x8020u, ~0u, 0xFFFFFFFF}));
    wr32(ram, kFighter + 0xF0C, kRec);
    for (u32 k = 0; k < 4; k++) // f+0xDD0: a plain matrix the cut path multiplies
        for (u32 l = 0; l < 4; l++)
            wr32(ram, kFighter + 0xDD0 + 0x10 * k + 4 * l,
                 r.chance(0.6) ? fpick(r, {0.f, 1.f, -1.f, 0.5f, 2.f}) : r.u32_());

    std::memset(ram.data() + kRec, 0, 0x40);
    wr32(ram, kRec + 0x00, pick({0, 0, 1}));
    wr32(ram, kRec + 0x0C, pick({0, 0, 1}));
    wr32(ram, kRec + 0x10, pick({0, 0, 1}));
    wr32(ram, kRec + 0x20, kMat);
    for (u32 k = 0; k < 4; k++)
        for (u32 l = 0; l < 4; l++)
            wr32(ram, kMat + 0x10 * k + 4 * l,
                 r.chance(0.6) ? fpick(r, {0.f, 1.f, -1.f, 0.5f, 2.f}) : r.u32_());

    // The §6 gate: +0x261 == 0 and +0x14C == 0 on P0 and (when P0 passes) on P1 select the
    // 2000/2500 solver distances; else 3500/5000.
    wr8(ram, p0 + 0x261, u8(pick({0, 0, 0, 1})));
    wr16(ram, p0 + 0x14C, u16(pick({0, 0, 0, 7})));
    wr8(ram, p1 + 0x261, u8(pick({0, 0, 0, 1})));
    wr16(ram, p1 + 0x14C, u16(pick({0, 0, 0, 7})));
    for (u32 i = 0; i < 2; i++) {
        const u32 p = i ? p1 : p0;
        const float d = float(r.range(1, 9000));
        const float ang = r.uniform(0.f, 6.28f);
        wr32(ram, p + 0xE40, ee::from_host(jx + d * std::cos(ang)));
        wr32(ram, p + 0xE44, fpick(r, {0.f, 40.f}));
        wr32(ram, p + 0xE48, ee::from_host(jz + d * std::sin(ang)));
        wr32(ram, p + 0x640, fpick(r, {0.f, 30.f, 100.f}));
        wr32(ram, p + 0x648, fpick(r, {0.f, 30.f, 100.f}));
    }

    // The solver-2 objects: four synthetic ones with ids matching (or not) the AI fighter's.
    for (u32 i = 0; i < 4; i++) {
        const u32 o = kOther + 0x3000 * i;
        std::memset(ram.data() + o, 0, 0x3000);
        wr16(ram, o + 0x3E, u16(pick({0, 0, 1})));
        wr32(ram, o + 0xF10, o + 0x1000);
        const float d = float(r.range(1, 9000));
        const float ang = r.uniform(0.f, 6.28f);
        wr32(ram, o + 0x1000 + 0x1040, ee::from_host(jx + d * std::cos(ang)));
        wr32(ram, o + 0x1000 + 0x1044, fpick(r, {0.f, 40.f}));
        wr32(ram, o + 0x1000 + 0x1048, ee::from_host(jz + d * std::sin(ang)));
        wr32(ram, 0x2A9420 + 4 * (i + 2), o);
    }
    wr32(ram, 0x357418, pick({0, 1, 2, 4})); // the solver-2 object count
    wr16(ram, kFighter + 0x3E, u16(pick({0, 1}))); // the AI fighter's id (vs the objects' +0x3E)

    wr32(ram, 0x357D5C, u32(r.range(0, 5))); // the camera mode (flow_get_357d5c)
    wr32(ram, 0x3579E0, pick({0u, 0x40u, 0x80u, 0xC0u, r.u32_()})); // the demo enable bits
    wr32(ram, kMOut, r.u32_());
    wr32(ram, kEOut, r.u32_());
    return StateArgs{{kAi, kMOut, kEOut}, {}};
}

} // namespace

DIFF_TEST(cpu_ai_tick, "fn_00253FF0 vs t4r::fight::cpu_ai_tick (synthetic AI objects on a fight state)") {
    run_state_f(ctx, 0x00253FF0, 3000, setup);
}

} // namespace t4r::diff
