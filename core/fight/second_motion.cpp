#include "fight/second_motion.h"

#include "base/rounding.h"
#include "fight/body_pose.h"
#include "fight/demo.h"
#include "fight/direct.h"
#include "fight/fighter_pose.h"
#include "fight/fighter_state.h"
#include "fight/frame.h"
#include "fight/keyframe.h"
#include "fight/pose_drivers.h"
#include "fight/skeleton_steps.h"
#include "fight/speed.h"
#include "fight/stage.h"
#include "fight/vec4.h"
#include "fight/yaw.h"
#include "platform/side.h"
#include "sdk/fmod.h"
#include "sdk/modf.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

constexpr u32 kUnwritten = 0x7FC0DEAD;               // what the helper's memory is full of before: what it does not write stays, there
constexpr u32 kLower = 0x4000, kDepth = 0x4C0, kPosesDepth = 0x800; // the helper's stack is so far below, and so deep: for a motion, for poses
constexpr u32 kRootFrame = 0xC0, kSkeletonFrame = 0x110; // the frames of 0x1833D0 and 0x183170

// The work areas' copies, below that stack, one after the other.
struct Area {
    u32 at, size;
};
constexpr u32 kRows = 0x100; // for up to 0x28 channels; the rows are of 16-bit values, so how many there are is counted
constexpr Area kAreas[] = {{kMotionWork.layout, 0x10}, {kMotionWork.root, 0x190}, {kMotionWork.extra, 0x350}, {kMotionWork.costume, 0xA0}};
constexpr u32 areas_size() {
    u32 n = 0;
    for (const Area& a : kAreas)
        n += a.size;
    return n;
}
constexpr u32 kCopies = 2 * kRows + areas_size();

enum class Left { kPump, kApply, kSolve }; // what the game goes on with

struct Step {
    std::span<u8> ram;
    u32 fighter = 0;
    u32 sp = 0;        // the caller's frame
    u32 at = 0;        // where the helper's now is
    u32 rows[2] = {};  // values in each row
    MotionWork work;
    Left left = Left::kPump;
    u32 depth = kDepth;
    PosesBeside poses;
    u32 player = 0;    // whom the heads of `poses` look at
    u8 kept[kCopies + kPosesDepth]; // what lay where the helper works
    u32 all() const { return kCopies + depth; }
};
T4R_THREAD_LOCAL Step s_step; // the game's thread's
T4R_THREAD_LOCAL Step* s_mine = nullptr; // the one the thread that runs a job is at: `s_step` may be another there

u32 own_low(const Step& it) { return it.sp - kLower - it.all(); }

u32 beside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);
u32 beside3(std::span<u8> ram, u32 addr, const u32* a, u32 n) { return beside(ram, addr, a, n, nullptr, 0); }

struct Down { // a routine's frame
    explicit Down(u32 frame) : frame_(frame) { s_mine->at -= frame; }
    ~Down() { s_mine->at += frame_; }
    u32 sp() const { return s_mine->at; }
    u32 frame_;
};

void counted(u32 row, u32 n) {
    Step& it = *s_mine;
    u32& have = it.rows[row == it.work.rows ? 0 : 1];
    have = std::max(have, n);
}

// What the table (dispatch_table.cpp) does at these addresses, with the helper's stack and work areas.
u32 beside(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) {
    const MotionWork& work = s_mine->work;
    switch (addr) {
    case 0x1D57C0: return direct::mat_mul(ram, a[0], a[1], a[2]), 0;
    case 0x18DE08: return direct::vec_mat3(ram, a[0], a[1], a[2]), 0;
    case 0x1D4CF8: return direct::add4(ram, a[0], a[1], a[2]), 0;
    case 0x1D4D38: return direct::sub4(ram, a[0], a[1], a[2]), 0;
    case 0x1D4F58: return direct::cross(ram, a[0], a[1], a[2]), 0;
    case 0x1D5990: return direct::copy_m(ram, a[0], a[1]), 0;
    case 0x1D4E90: return direct::normalize3(ram, a[0], a[1]);
    case 0x1D4F78: return direct::dot3(ram, a[0], a[1]);
    case 0x252C28: return quat_matrix(ram, a[0], a[1]), 0;
    case 0x18D9E0: return euler_matrix(ram, a[0], a[1], vu0_vf9()), 0;
    case 0x1D4DB8: return sdk::quad_scale(ram, a[0], a[1], f[0]), 0;
    case 0x1D4DD8: return sdk::quad_scale3(ram, a[0], a[1], f[0]), 0;
    case 0x1D5C60: return sdk::rot_y_compose(ram, a[0], a[1], f[0]), 0;
    case 0x252B88: return quat_axis(ram, a[0], a[1], f[0]), 0;
    case 0x252D38: return quat_slerp(ram, a[0], a[1], a[2], f[0]), 0;
    case 0x1D68C0: return sdk::rot_y_write(ram, a[0], f[0]), 0;
    case 0x297988: return sdk::cosf(f[0]);
    case 0x297B30: return sdk::sinf(f[0]);
    case 0x1A8F70: return flow_paused(ram);
    case 0x1D4ED8: return vec::lerp4_to(ram, a[0], a[1], a[2], f[0]), 0;
    case 0x1D59D8: return vec::identity_to(ram, a[0]), 0;
    case 0x297A90: {
        const auto [frac, whole] = sdk::modff(f[0]);
        wr32(ram, a[0], whole);
        return frac;
    }
    case 0x207B80: {
        const Down own(0x110);
        return end_pose_apply(ram, a[0], a[1], beside3), 0;
    }
    case 0x207630: {
        const Down own(0x40);
        return flow_blend_dir_to_state(ram, a[0], a[1], own.sp()), 0;
    }
    case 0x182820: return speed_smooth(ram, a[0]), 0;
    case 0x1847D0: {
        keyframe_sample(ram, a[0], a[1], a[2], f[0], work);
        counted(work.rows, 6);
        if (rd32(ram, work.next_rows) != kUnwritten || rd32(ram, work.next_rows + 4) != kUnwritten || rd32(ram, work.next_rows + 8) != kUnwritten)
            counted(work.next_rows, 6);
        return 0;
    }
    case 0x182CC8: return keyframe_scale(ram, a[0], a[1]), 0;
    case 0x1852E0: {
        const Down own(0x30);
        return motion_sample_relevel(ram, a[0], a[1], a[2], a[3], f[0], beside);
    }
    case 0x184D30: {
        const Down own(0x120);
        return motion_sample(ram, a[0], a[1], a[2], f[0], own.sp(), beside, work), 0;
    }
    case 0x184508: return counted(a[1], a[3]), keyframe_row_decode(ram, a[0], a[1], s32(a[2]), s32(a[3])), 0;
    case 0x185168: {
        const Down own(0x150);
        return motion_relevel(ram, a[0], a[1], own.sp(), beside);
    }
    case 0x2A23C4: return u32(mem_set(ram, a[0], a[1], a[2]));
    case 0x1844D8: return quat_yaw(ram, a[0]);
    case 0x1D58F0: return vec::rigid_inverse_to(ram, a[0], a[1]), 0;
    case 0x18DD88: return vec::mat_mul_row3_to(ram, a[0], a[1], a[2]), 0;
    case 0x252FE0: return quat_from_matrix(ram, a[0], a[1]), 0;
    case 0x251940: return sdk::angle_wrap_pi(ram, f[0]).value_or(0);
    case 0x18DB50: return euler_matrix_zyx(ram, a[0], a[1]), 0;
    case 0x189D18: return stage_floor_height(ram, a[0]);
    case 0x182D28: return body_write(ram, a[1], a[2], a[3]), 0;
    case 0x183B88: {
        const Down own(0xB0);
        return extra_nodes(ram, a[0], beside, work), 0;
    }
    case 0x1842F8: {
        const Down own(0xE0);
        return hands(ram, a[0], own.sp(), beside, work), 0;
    }
    case 0x184028: {
        const Down own(0xE0);
        return hand_quats(ram, a[0], a[1], beside, work), 0;
    }
    case 0x2586A8: {
        const Down own(0x110);
        return costume_nodes(ram, a[0], own.sp(), beside, work), 0;
    }
    case 0x1856B8: {
        const Down own(0x130);
        return motion_decode(ram, a[0], a[1], s32(a[2]), f[0], own.sp(), beside, work);
    }
    case 0x185320: {
        const Down own(0x50);
        counted(a[0], a[4]);
        return motion_frame_values(ram, a[0], a[1], a[2], s32(a[3]), s32(a[4]), work);
    }
    // A pose's (fighter_pose.cpp).
    case 0x25C028: return demo_active(ram) ? 1 : 0;
    case 0x25C068: return s_mine->player;
    case 0x259AA0: {
        const Down own(0x80);
        return motion_pose_sample(ram, beside, a[0], a[1], a[2], a[3], f[0]), 0;
    }
    case 0x259C88: return beside(ram, 0x1847D0, a, n, f, nf); // none of this motion is kept (pose_goes_apart)
    case 0x255DE0: return copy_30f_e60_c0_e78(ram, a[0]);
    case 0x25A158: {
        const Down own(0x70);
        return fighter_root_place(ram, a[0], own.sp()), 0;
    }
    case 0x25A498: {
        const Down own(0x50);
        return fighter_floor_follow(ram, beside, a[0], a[1]), 0;
    }
    case 0x257D88: {
        const Down own(0x130);
        return fighter_head_turn(ram, beside, a[0], a[1], a[2], own.sp()), 0;
    }
    case 0x1BB590: return u32(flow_state(ram));
    case 0x197DB8: return flow_get_357784(ram);
    case 0x1D5750: return vec::vec_mat_to(ram, a[0], a[1], a[2]), 0;
    case 0x2518B0: return vec::vec_mat_rigid_inverse_to(ram, a[0], a[1], a[2]), 0;
    case 0x1D5CD0: return sdk::rot_z_compose(ram, a[0], a[1], f[0]), 0;
    case 0x1D6918: return sdk::rot_y_transpose_write(ram, a[0], f[0]), 0;
    default: (void)n, (void)nf; throw FormatError("second motion: a call it does not know");
    }
}

void run(Step& it) {
    it.at = it.sp - kLower - kRootFrame;
    it.rows[0] = it.rows[1] = 0;
    root_motion_sample(it.ram, it.fighter, it.at, beside, it.work);
    if (rd32(it.ram, 0x35607C) != 0) {
        const PumpLeft left = fighter_state_pump_beside(it.ram, it.fighter);
        if (left != PumpLeft::kNone) {
            it.left = left == PumpLeft::kAll ? Left::kPump : Left::kApply;
            return;
        }
    }
    root_motion_move(it.ram, it.fighter, it.at, beside);
    const Down own(kSkeletonFrame);
    skeleton_pose(it.ram, it.fighter, own.sp(), beside, it.work);
    it.left = Left::kSolve;
}

// The banks' channels have a place in the copies.
bool fits(ByteSpan ram, u32 f) {
    const auto channels = [&](u32 number, u32 one, u32 other) { return rd16(ram, rd32(ram, f + ((rd16(ram, f + number) & 0x4000) ? other : one)) + 4); };
    if (channels(0xECC, 0xEBC, 0xEC0) > 15 || channels(0xECE, 0xEBC, 0xEC0) > 15)
        return false;
    const u32 side = u32(s32(s16(rd16(ram, f + 0x3C))));
    return rd32(ram, 0x357BD8 + 4 * side) == 0 || channels(0xEE0, 0xED4, 0xED8) <= 10;
}

// The helper's memory, made ready; and put where the original leaves it, when it is over.
void set_out(Step& it, std::span<u8> ram, u32 sp, u32 depth) {
    it.ram = ram, it.sp = sp, it.depth = depth;
    const u32 low = own_low(it);
    std::memcpy(it.kept, ram.data() + low, it.all());
    for (u32 k = 0; k < it.all(); k += 4)
        wr32(ram, low + k, kUnwritten);
    u32 at = low;
    it.work.rows = at, it.work.next_rows = at + kRows, at += 2 * kRows;
    it.work.layout = at, at += kAreas[0].size;
    it.work.root = at, it.work.pose = at + (kMotionWork.pose - kMotionWork.root), at += kAreas[1].size;
    it.work.extra = at, it.work.hand = at + (kMotionWork.hand - kMotionWork.extra), at += kAreas[2].size;
    it.work.costume = at;
}
void bring_back(Step& it) {
    const std::span<u8> ram = it.ram;
    const u32 low = own_low(it);
    std::memcpy(ram.data() + kMotionWork.rows, ram.data() + it.work.rows, 2 * it.rows[0]);
    std::memcpy(ram.data() + kMotionWork.next_rows, ram.data() + it.work.next_rows, 2 * it.rows[1]);
    const auto put = [&](u32 to, u32 from, u32 size) {
        for (u32 k = 0; k < size; k += 4)
            if (const u32 v = rd32(ram, from + k); v != kUnwritten)
                wr32(ram, to + k, v);
    };
    u32 at = low + 2 * kRows;
    for (const Area& a : kAreas)
        put(a.at, at, a.size), at += a.size;
    put(it.sp - it.depth, at, it.depth);
    std::memcpy(ram.data() + low, it.kept, it.all());
    Vf9Lane::join();
}

} // namespace

bool second_motion_start(std::span<u8> ram, u32 fighter, u32 sp, MotionCall call) {
    // In Tekken Force a head may look at where a fighter stands, not at its bones.
    if (call != hook_call_f || !side().idle(Side::kMotion) || !dispatch_unwatched() || demo_active(ram) || rd32(ram, kFighterReset) != 0 || !fits(ram, fighter))
        return false;
    Step& it = s_step;
    it.fighter = fighter;
    set_out(it, ram, sp, kDepth);
    side().start(Side::kMotion, 1, [&it](u32) {
        const ee::Chopping chopping;
        const Vf9Lane own;
        s_mine = &it;
        run(it);
    });
    return true;
}
void second_motion_over(std::span<u8> ram) {
    side().over(Side::kMotion);
    Step& it = s_step;
    bring_back(it);
    // The rest, where the original's frames are.
    const u32 f = it.fighter, root = it.sp - kRootFrame;
    dispatch_set_sp(root);
    if (it.left != Left::kSolve) {
        if (it.left == Left::kPump)
            fighter_state_pump(ram, f);
        else
            fighter_state_apply(ram, f);
        root_motion_move(ram, f, root, hook_call_f);
        hook_call(ram, 0x183170, {f});
    } else {
        dispatch_set_sp(root - kSkeletonFrame);
        skeleton_solve(ram, f, hook_call_f);
    }
    dispatch_set_sp(it.sp);
}

void poses_beside_start(std::span<u8> ram, const PosesBeside& of, u32 sp) {
    Step& it = s_step;
    it.poses = of, it.player = demo_pad_fighters(ram);
    set_out(it, ram, sp, kPosesDepth);
    side().start(Side::kPoses, 1, [&it](u32) {
        const ee::Chopping chopping;
        const Vf9Lane own;
        s_mine = &it;
        it.at = it.sp - kLower;
        it.rows[0] = it.rows[1] = 0;
        const Down pose(0x190), sample(0x110); // of 0x25ABA0 and 0x25A5D0
        for (u32 k = 0; k < it.poses.n; k++)
            pose_middle(it.ram, beside, it.poses.f[k], it.poses.still, sample.sp());
    });
}

void poses_beside_over(std::span<u8>) {
    side().over(Side::kPoses);
    bring_back(s_step);
}

} // namespace t4r::fight
