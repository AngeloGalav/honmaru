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

constexpr u32 kUnwritten = 0x7FC0DEAD; // what the helper's block is full of before: what it does not write stays, there, what the first fighter's left
constexpr u32 kFrame = 0x60, kLower = 0x4000, kBlock = kChainFrame - kChainWork; // world_matrices' frame; the helper's stack is so far below; the chains' block

struct Pose {
    std::span<u8> ram;
    u32 fighter = 0, sp = 0; // sp: the chains' frame, as the table's call has it
    u8 kept[kBlock]; // what lay where the helper's block is
};
T4R_THREAD_LOCAL Pose s_pose; // the game's thread's; a job is handed a reference to it, as its own thread may have another
T4R_THREAD_LOCAL u32 s_chains = 0; // the helper's: its frame of the chains

struct First {
    std::span<u8> ram;
    u32 sp = 0;
    bool going = false;
    Swing swing;
};
T4R_THREAD_LOCAL First s_first; // the game's thread's, as above

u32 first_call(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) {
    if (addr != 0x18E1E0)
        return hook_call_f(ram, addr, a, n, f, nf);
    First& it = s_first;
    if (!chains_begin(ram, a[0], a[1], a[2], a[3], it.sp, hook_call_f, &it.swing))
        return 0;
    it.ram = ram, it.going = true;
    side().start(Side::kChains, 1, [&it](u32) {
        const ee::Chopping chopping;
        chains_swing(it.ram, it.swing);
    });
    return 0;
}

u32 lane_sp(u32 sp) { return sp - kLower; }

u32 lane_call(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) {
    switch (addr) {
    case 0x1D5990: return direct::copy_m(ram, a[0], a[1]), 0;
    case 0x1D57C0: return direct::mat_mul(ram, a[0], a[1], a[2]), 0;
    case 0x258D50: return rig_compose_extras_tail(ram, a[0]), 0;
    case 0x243728: return rig_block9_update(ram, a[0]), 0;
    case 0x18E1E0: return chains(ram, a[0], a[1], a[2], a[3], s_chains, lane_call), 0;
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
    Pose& it = s_pose;
    it.ram = ram, it.fighter = fighter, it.sp = sp - kFrame - kChainFrame;
    const u32 block = lane_sp(it.sp) + kChainWork;
    std::memcpy(it.kept, ram.data() + block, kBlock);
    for (u32 k = 0; k < kBlock; k += 4)
        wr32(ram, block + k, kUnwritten);
    side().start(Side::kPose, 1, [&it](u32) {
        const ee::Chopping chopping;
        const Vf9Lane own;
        s_chains = lane_sp(it.sp);
        world_matrices(it.ram, it.fighter, lane_call);
    });
    return true;
}

void first_pose(std::span<u8> ram, u32 fighter, u32 sp) {
    first_chains_over();
    s_first.sp = sp - kFrame - kChainFrame;
    world_matrices(ram, fighter, first_call);
}

void first_chains_over() {
    if (std::exchange(s_first.going, false))
        side().over(Side::kChains);
}

void second_pose_over(std::span<u8> ram) {
    side().over(Side::kPose);
    const u32 block = s_pose.sp + kChainWork;
    for (u32 k = 0; k < kBlock; k += 4)
        if (const u32 v = rd32(ram, block - kLower + k); v != kUnwritten)
            wr32(ram, block + k, v);
    std::memcpy(ram.data() + block - kLower, s_pose.kept, kBlock);
    Vf9Lane::join();
}

} // namespace t4r::fight
