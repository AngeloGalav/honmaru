// Differential tests for the head-aim rig setters (core/fight/headaim.cpp) against the originals at
// 0x18B260 and 0x18B320 (which also runs rot_y_transpose_write 0x1D6918, rot_z_compose 0x1D5CD0 and
// rot_y_compose 0x1D5C60), including its callees rot_z (0x18DCC0), sdk::rot_x_compose (0x1D5BF0),
// quat_from_matrix (0x252FE0), quat_slerp (0x252D38) and quat_matrix (0x252C28). Synthetic bone
// matrices and countdown values — no game data. Facts only.

#include "harness.h"

#include <bit>
#include <vector>

#include "fight/headaim.h"

namespace t4r::diff {
template <typename Port>
void run_setter(DiffContext& ctx, u32 addr, Port port) {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kBone = 0x11000, kState = 0x357B28, kS = 0x360000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        // The game's domain: a rotation-like bone matrix (entries in [-1, 1], sometimes the
        // identity diagonal), the countdown 0..6 (set to 6, minus 2 per frame, clamped at 0:
        // head_aim.md), and atan2f angles in [-pi, pi]. quat_slerp is verified exact only for a
        // blend in [0, 1] (diff_yaw.cpp), which the countdown / 6.0 keeps.
        const auto unit = [&] {
            return std::bit_cast<u32>(float(r.range(-1000000, 1000000)) / 1e6f);
        };
        for (u32 off = 0; off < 0x30; off += 4)  // the bone's current matrix
            ee.w32(kBone + off, unit());
        if (r.chance(0.3))
            for (const u32 off : {0u, 0x14u, 0x28u}) ee.w32(kBone + off, 0x3F800000u);
        for (u32 a = kState; a < kState + 0x40; a += 4)  // the countdown table
            ee.w32(a, u32(r.range(0, 6)));
        const u32 slot = u32(r.range(0, 5));
        const auto angle = [&] {
            return std::bit_cast<u32>(float(r.range(-3141592, 3141592)) / 1e6f);
        };
        const u32 yaw = angle(), pitch = angle();
        std::vector<u8> base(0x361000);
        ee.read_bytes(0, base.data(), base.size());
        const auto res = ee.call(addr, {Arg::ptr(kBone), Arg::integer(s64(slot)),
                                              Arg::fbits(yaw), Arg::fbits(pitch)});
        const u32 ours = port(base, kBone, slot, yaw, pitch, kS);
        ctx.expect_eq(u64(s64(res.v0_s32())), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.sample();
        for (u32 a = kBone; a < kBone + 0x30; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(base), a), [&] { return "word @" + hex32(a); });
        for (u32 a = kState; a < kState + 0x40; a += 4)  // read-only, but check it stayed
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(base), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(head_aim_set_bone, "fn_0018B260 vs t4r::fight::head_aim_set_bone") {
    run_setter(ctx, 0x0018B260, fight::head_aim_set_bone);
}

DIFF_TEST(head_aim_set_bone2, "fn_0018B320 vs t4r::fight::head_aim_set_bone2") {
    run_setter(ctx, 0x0018B320, fight::head_aim_set_bone2);
}
}  // namespace t4r::diff
