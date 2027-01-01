#include "fight/second_pose.h"

#include <utility>

#include "base/rounding.h"
#include "fight/dispatch.h"
#include "fight/body.h"
#include "fight/body_pose.h"
#include "fight/chains.h"
#include "fight/direct.h"
#include "fight/frame.h"
#include "fight/input.h"
#include "fight/rig.h"
#include "fight/pose_drivers.h"
#include "platform/side.h"

namespace t4r::fight {

namespace {

constexpr u32 kFrame = 0x60, kLower = 0x4000; // world_matrices' frame; the helper's stack is so far below

struct Pose {
    std::span<u8> ram;
    u32 fighter = 0, sp = 0; // sp: the chains' frame, as the table's call has it
};
T4R_THREAD_LOCAL Pose s_pose; // the game's thread's; a job is handed a reference to it, as its own thread may have another

// The chains of both, when both are where they are. A fighter with many is done in parts: the game waits for one a helper is in the middle of, so none is to be long.
struct Swings {
    std::span<u8> ram;
    u32 sp = 0;
    Swing of[2];
    bool is[2] = {}, going = false; // is: there is something to swing
    static constexpr u32 kLeast = 11, kParts = 4; // links in a part; parts of a fighter
    Swing part[2 * kParts];
};
T4R_THREAD_LOCAL Swings s_swings; // the game's thread's, as above
struct Lane {
    u32 sp = 0;
    Swings* to = nullptr;
};
T4R_THREAD_LOCAL Lane s_lane; // the helper's

u32 first_call(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) {
    if (addr != 0x18E1E0)
        return hook_call_f(ram, addr, a, n, f, nf);
    Swings& it = s_swings;
    it.is[0] = chains_begin(ram, a[0], a[1], a[2], a[3], it.sp, hook_call_f, &it.of[0]);
    return 0;
}

u32 lane_sp(u32 sp) { return sp - kLower; }

u32 lane_call(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) {
    switch (addr) {
    case 0x1D5990: return direct::copy_m(ram, a[0], a[1]), 0;
    case 0x1D57C0: return direct::mat_mul(ram, a[0], a[1], a[2]), 0;
    case 0x258D50: return rig_compose_extras_tail(ram, a[0]), 0;
    case 0x243728: return rig_block9_update(ram, a[0]), 0;
    case 0x18E1E0: return s_lane.to->is[1] = chains_begin(ram, a[0], a[1], a[2], a[3], s_lane.sp, lane_call, &s_lane.to->of[1]), 0;
    case 0x1896E0: return u32(body_step_history_shift(ram, a[0]));
    case 0x197A48: return u32(pad_active_p2(ram));
    case 0x186C68: return u32(flow_addr_1ce6da0(a[0]));
    case 0x2320E0: return 0x70000050; // the scratchpad: nobody uses what it gives
    default: (void)n, (void)f, (void)nf; throw FormatError("second pose: a call it does not know");
    }
}

} // namespace

bool second_pose_start(std::span<u8> ram, u32 fighter, u32 sp, StepCall call) {
    if (call != hook_call_f || !side().any() || !dispatch_unwatched())
        return false;
    chains_over();
    Pose& it = s_pose;
    it.ram = ram, it.fighter = fighter, it.sp = sp - kFrame - kChainFrame;
    Swings& swings = s_swings;
    swings.ram = ram, swings.sp = it.sp, swings.is[0] = swings.is[1] = false;
    side().start(Side::kPose, 1, [&it, &swings](u32) {
        const ee::Chopping chopping;
        const Vf9Lane own;
        s_lane = {lane_sp(it.sp), &swings};
        world_matrices(it.ram, it.fighter, lane_call);
    });
    return true;
}

void first_pose(std::span<u8> ram, u32 fighter) { world_matrices(ram, fighter, first_call); }

void second_pose_over(std::span<u8>) {
    side().over(Side::kPose);
    Vf9Lane::join();
    Swings& it = s_swings;
    u32 n = 0;
    for (u32 k = 0; k < 2; k++)
        if (it.is[k])
            n += chains_split(it.ram, it.of[k], Swings::kLeast, it.part + n, Swings::kParts);
    if (n == 0)
        return;
    it.going = true;
    side().start(Side::kChains, n, [&it](u32 k) {
        const ee::Chopping chopping;
        chains_swing(it.ram, it.part[k]);
    });
}

void chains_over() {
    if (std::exchange(s_swings.going, false))
        side().over(Side::kChains);
}

} // namespace t4r::fight
