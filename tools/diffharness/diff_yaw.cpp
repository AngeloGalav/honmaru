// Differential tests for the yaw chain (core/sdk/vu0.cpp, core/fight/yaw.cpp) against the
// originals — synthetic fighters, keyframe tables and frames in emulated RAM, no game data.

#include "harness.h"

#include <cstring>
#include <vector>

#include "fight/yaw.h"
#include "sdk/vu0.h"

namespace t4r::diff {

namespace {

constexpr u32 kRam = 0x40000;

// A finite float (any sign, any exponent below the all-ones, any mantissa): the ports'
// comparison helpers follow the FPU's ordered comparisons, so NaN/Inf inputs are out of
// scope here (the libm ports already cover those).
u32 finite_float(DiffContext& ctx) {
    return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0, 0xFE)) << 23) |
           u32(ctx.rng.range(0, 0x7FFFFF));
}

// A float in a modest band (|x| < 256), so quaternion norms and dot products stay ordinary.
u32 modest_float(DiffContext& ctx) {
    return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x70, 0x85)) << 23) |
           u32(ctx.rng.range(0, 0x7FFFFF));
}

// A blend time: integer part in [-4, 7] plus a fraction (30% exactly integral). The row
// index must stay inside the seeded table neighbourhood - a huge trunc(t) walks the
// keyframe bitstream off the seeded RAM.
u32 blend_time(DiffContext& ctx) {
    float tv = float(ctx.rng.range(-4, 7));
    if (ctx.rng.chance(0.7)) {
        const float fr = float(ctx.rng.range(1, 999)) / 1000.0f;
        tv += ctx.rng.chance(0.5) ? fr : -fr;
    }
    u32 bits;
    std::memcpy(&bits, &tv, 4);
    return bits;
}

void write_floats(Ee& ee, u32 addr, DiffContext& ctx, int n, u32 (*gen)(DiffContext&)) {
    for (int i = 0; i < n; ++i)
        ee.w32(addr + 4 * u32(i), gen(ctx));
}

// Compare a window of emulated RAM after running the original and the port from the same base.
void expect_window(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port, u32 from,
                   u32 to) {
    for (u32 i = from; i < to; i++)
        if (orig[i] != port[i]) {
            ctx.expect_eq(u64(orig[i]), u64(port[i]),
                          [&] { return "ram @" + std::to_string(i); });
            return;
        }
}

} // namespace

DIFF_TEST(sdk_rot_y_write, "fn_001D68C0 vs t4r::sdk::rot_y_write") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x1000;
        const u32 A = finite_float(ctx);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001D68C0, {Arg::ptr(dst), Arg::fbits(A)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        sdk::rot_y_write(port, dst, A);
        expect_window(ctx, orig, port, dst, dst + 0x40);
    }
}

DIFF_TEST(sdk_rot_y_transpose_write, "fn_001D6918 vs t4r::sdk::rot_y_transpose_write") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x1000;
        const u32 A = finite_float(ctx);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001D6918, {Arg::ptr(dst), Arg::fbits(A)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        sdk::rot_y_transpose_write(port, dst, A);
        expect_window(ctx, orig, port, dst, dst + 0x40);
    }
}

DIFF_TEST(sdk_rot_y_compose, "fn_001D5C60 vs t4r::sdk::rot_y_compose") {    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const bool in_place = ctx.rng.chance(0.5);
        const u32 src = 0x2000, dst = in_place ? 0x2000 : 0x1000;
        write_floats(ee, src, ctx, 16, modest_float);
        const u32 A = finite_float(ctx);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001D5C60, {Arg::ptr(dst), Arg::ptr(src), Arg::fbits(A)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        sdk::rot_y_compose(port, dst, src, A);
        expect_window(ctx, orig, port, dst, dst + 0x40);
    }
}

DIFF_TEST(sdk_rot_x_compose, "fn_001D5BF0 vs t4r::sdk::rot_x_compose") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const bool in_place = ctx.rng.chance(0.5);
        const u32 src = 0x2000, dst = in_place ? 0x2000 : 0x1000;
        write_floats(ee, src, ctx, 16, modest_float);
        const u32 A = finite_float(ctx);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001D5BF0, {Arg::ptr(dst), Arg::ptr(src), Arg::fbits(A)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        sdk::rot_x_compose(port, dst, src, A);
        expect_window(ctx, orig, port, dst, dst + 0x40);
    }
}

DIFF_TEST(sdk_rot_z_compose, "fn_001D5CD0 vs t4r::sdk::rot_z_compose") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const bool in_place = ctx.rng.chance(0.5);
        const u32 src = 0x2000, dst = in_place ? 0x2000 : 0x1000;
        write_floats(ee, src, ctx, 16, modest_float);
        const u32 A = finite_float(ctx);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001D5CD0, {Arg::ptr(dst), Arg::ptr(src), Arg::fbits(A)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        sdk::rot_z_compose(port, dst, src, A);
        expect_window(ctx, orig, port, dst, dst + 0x40);
    }
}

DIFF_TEST(sdk_quad_scale, "fn_001D4DB8 / fn_001D4DD8 vs t4r::sdk::quad_scale / quad_scale3") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 src = 0x2000, dst = 0x1000;
        write_floats(ee, src, ctx, 4, finite_float);
        const u32 f = finite_float(ctx);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x001D4DB8, {Arg::ptr(dst), Arg::ptr(src), Arg::fbits(f)});
        ee.call(0x001D4DD8, {Arg::ptr(dst + 0x10), Arg::ptr(src), Arg::fbits(f)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        sdk::quad_scale(port, dst, src, f);
        sdk::quad_scale3(port, dst + 0x10, src, f);
        expect_window(ctx, orig, port, dst, dst + 0x20);
    }
}

DIFF_TEST(fight_quat_axis, "fn_00252B88 vs t4r::fight::quat_axis") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x1000, axis = 0x2000;
        write_floats(ee, axis, ctx, 4, modest_float);
        const u32 theta = modest_float(ctx); // |theta/2| stays inside the ported sinf/cosf
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x00252B88, {Arg::ptr(dst), Arg::ptr(axis), Arg::fbits(theta)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::quat_axis(port, dst, axis, theta);
        expect_window(ctx, orig, port, dst, dst + 0x10);
    }
}

DIFF_TEST(fight_quat_slerp, "fn_00252D38 vs t4r::fight::quat_slerp") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x1000, qa = 0x2000, qb = 0x2010;
        write_floats(ee, qa, ctx, 4, modest_float);
        if (ctx.rng.chance(0.25)) // equal quaternions exercise the |th| < eps copy path
            for (u32 i = 0; i < 4; ++i)
                ee.w32(qb + 4 * i, ee.r32(qa + 4 * i));
        else
            write_floats(ee, qb, ctx, 4, modest_float);
        // frac is a blend in the game: keep it in [0, 1] so th*frac stays inside the ported
        // sinf's exact band.
        const u32 frac = u32(ctx.rng.range(0, 0x3F800000));
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        ee.call(0x00252D38, {Arg::ptr(dst), Arg::ptr(qa), Arg::ptr(qb), Arg::fbits(frac)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        fight::quat_slerp(port, dst, qa, qb, frac);
        expect_window(ctx, orig, port, dst, dst + 0x10);
    }
}

DIFF_TEST(fight_quat_matrix, "fn_00252C28 / fn_001844D8 vs t4r::fight::quat_matrix / quat_yaw") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 out = 0x1000, m = 0x2000;
        write_floats(ee, m, ctx, 12, modest_float);
        std::vector<u8> base(kRam);
        ee.read_bytes(0, base.data(), kRam);
        const CallResult r = ee.call(0x001844D8, {Arg::ptr(m)});
        ee.call(0x00252C28, {Arg::ptr(out), Arg::ptr(m)});
        std::vector<u8> orig(kRam);
        ee.read_bytes(0, orig.data(), kRam);
        std::vector<u8> port = base;
        ctx.sample();
        const u32 yaw = fight::quat_yaw(port, m);
        fight::quat_matrix(port, out, m);
        ctx.expect_eq(u64(r.f0), u64(yaw), [] { return "quat_yaw f0"; });
        expect_window(ctx, orig, port, out, out + 0x40);
    }
}

namespace {

// A synthetic keyframe table: random garbage with the group-0/1 bitstream starts kept near,
// as in the keyframe_row_decode test, so the control-word walk stays inside the neighbourhood.
void seed_table(Ee& ee, DiffContext& ctx, u32 src) {
    for (u32 i = 0; i < 0x1000; i += 4)
        ee.w32(src + i, u32(ctx.rng.range(0, 0xffffffff)));
    ee.w16(src + 0x116, u16(ctx.rng.range(0x80, 0x280)));
    ee.w16(src + 0x118, u16(ctx.rng.range(0x80, 0x280)));
}

} // namespace

DIFF_TEST(fight_yaw_params, "fn_00184A98 vs t4r::fight::yaw_params") {
    ctx.iterations = std::min(ctx.iterations, 400);
    // Must cover the row scratch at 0x2D96A0/0x2D9CA0 (the original's fixed globals).
    constexpr u32 kBig = 0x2E0000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 src = 0x20000, frame = 0x1000, fighter = 0x3000;
        seed_table(ee, ctx, src);
        write_floats(ee, fighter, ctx, 0x80, modest_float);
        const u32 base_mode = u32(ctx.rng.range(0, 9));
        ee.w32(fighter + 0x4C, base_mode);
        const u32 live[] = {0u, 0x2DFC44u, 0x2DFC84u};
        const u32 base_live = live[ctx.rng.range(0, 2)];
        ee.w32(0x2DFBBC, base_live);
        // Blend t: small integer part plus fraction, so the row index stays in the table.
        const u32 tb = blend_time(ctx);
        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        ee.call(0x00184A98, {Arg::ptr(src), Arg::ptr(frame), Arg::ptr(fighter), Arg::fbits(tb)});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> port = base;
        ctx.sample();
        fight::yaw_params(port, src, frame, fighter, tb);
        const u32 mode = base_mode, live_v = base_live;
        auto show = [&] (u32 i) {
            return "ram @" + std::to_string(i) + " mode=" + std::to_string(mode) + " live=" +
                   std::to_string(live_v) + " t=" + std::to_string(tb);
        };
        for (u32 i = 0x2D96A0; i < 0x2D96B2; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]), [&] { return show(i); });
                return;
            }
        for (u32 i = 0x2D9CA0; i < 0x2D9CB2; i++)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]), [&] { return show(i); });
                return;
            }
        for (u32 i = frame; i < frame + 0x60; i++)
            if (orig[i] != port[i]) {
                std::string dump = show(i) + " rows:";
                for (u32 k = 0; k < 9; ++k)
                    dump += " " + std::to_string(s16(orig[0x2D96A0 + 2 * k]) * 1) +
                            "/" + std::to_string(s16(port[0x2D96A0 + 2 * k]) * 1);
                dump += " frameO:";
                for (u32 k = 0x20; k < 0x50; k += 4) {
                    u32 v;
                    std::memcpy(&v, &orig[frame + k], 4);
                    dump += " " + std::to_string(v);
                }
                dump += " frameP:";
                for (u32 k = 0x20; k < 0x50; k += 4) {
                    u32 v;
                    std::memcpy(&v, &port[frame + k], 4);
                    dump += " " + std::to_string(v);
                }
                ctx.expect_eq(u64(orig[i]), u64(port[i]), [&] { return dump; });
                return;
            }
    }
}

DIFF_TEST(fight_reaction_yaw, "fn_001A0D40 vs t4r::fight::reaction_yaw") {
    ctx.iterations = std::min(ctx.iterations, 400);
    // Must cover the row scratch at 0x2D96A0 (the original's fixed global) and the flow-state
    // global at 0x357830 that reaction_yaw's speed_smooth call reads.
    constexpr u32 kBig = 0x358000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 fighter = 0x3000, src = 0x20000, frame = 0x1000;
        seed_table(ee, ctx, src);
        write_floats(ee, fighter, ctx, 0x80, modest_float);
        ee.w32(fighter + 0x4C, u32(ctx.rng.range(0, 2) == 0 ? ctx.rng.range(0, 6) : 7));
        // reaction_yaw calls speed_smooth (the jal 0x1A0D7C). Its blend paths dereference
        // f+0x64 / f+0xC0, which this synthetic fighter holds as fuzz floats; force the plain
        // lerp (s16 f+0x14C == 0) so both sides stay inside the test buffer.
        ee.w16(fighter + 0x14C, 0);
        const u32 live[] = {0u, 0x2DFC44u, 0x2DFC84u};
        ee.w32(0x2DFBBC, live[ctx.rng.range(0, 2)]);
        const u32 t = blend_time(ctx);
        // The original keeps its frame on its own stack: sp = kStackTop - 0x1B0.
        const u32 orig_frame = Ee::kStackTop - 0x1B0;
        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), kBig);
        const CallResult r =
            ee.call(0x001A0D40, {Arg::ptr(fighter), Arg::ptr(src), Arg::fbits(t)});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), kBig);
        std::vector<u8> ostack(0x40);
        ee.read_bytes(orig_frame, ostack.data(), 0x40);
        std::vector<u8> port = base;
        ctx.sample();
        const u32 yaw = fight::reaction_yaw(port, fighter, src, t, frame);
        ctx.expect_eq(u64(r.f0), u64(yaw), [] { return "reaction_yaw f0"; });
        // The original wrote its quaternion on its own stack, the port at `frame`.
        for (u32 i = 0; i < 0x10; ++i)
            ctx.expect_eq(u64(ostack[0x20 + i]), u64(port[frame + 0x20 + i]),
                          [&] { return "quat @" + std::to_string(i); });
        expect_window(ctx, orig, port, 0x2D96A0, 0x2D96B2);
        // speed_smooth's plain-lerp writes (+0xDB4 = +0xDB0, +0xDB8 = the lerp).
        expect_window(ctx, orig, port, fighter + 0xDB0, fighter + 0xDC4);
    }
}

DIFF_TEST(fight_vec_basis_251da0, "fn_00251DA0 vs t4r::fight::vec_basis_251da0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 out = 0x5100, fwd = 0x5000, ref = 0x5010, scratch = 0x5200;
        for (u32 k = 0; k < 4; k++) {
            ee.w32(fwd + 4 * k, modest_float(ctx));
            ee.w32(ref + 4 * k, modest_float(ctx));
        }
        std::vector<u8> base(0x6000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x00251DA0, {Arg::ptr(out), Arg::ptr(fwd), Arg::ptr(ref)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::vec_basis_251da0(port, out, fwd, ref, scratch);
        for (u32 i = 0; i < base.size(); i++) {
            if (i >= scratch && i < scratch + 0x10)
                continue; // the port's scratch (the original scratches on its own stack)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(fight_vec_basis_251d00, "fn_00251D00 vs t4r::fight::vec_basis_251d00") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 out = 0x5100, fwd = 0x5000, ref = 0x5010, scratch = 0x5200;
        for (u32 k = 0; k < 4; k++) {
            ee.w32(fwd + 4 * k, modest_float(ctx));
            ee.w32(ref + 4 * k, modest_float(ctx));
        }
        for (u32 k = 0; k < 0x40 / 4; k++) // out is read at +0x30 and written at +0..0x2F
            ee.w32(out + 4 * k, modest_float(ctx));
        std::vector<u8> base(0x6000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x00251D00, {Arg::ptr(out), Arg::ptr(fwd), Arg::ptr(ref)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::vec_basis_251d00(port, out, fwd, ref, scratch);
        for (u32 i = 0; i < base.size(); i++) {
            if (i >= scratch && i < scratch + 0x10)
                continue; // the port's scratch (the original scratches on its own stack)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(fight_vec_basis_2519a0, "fn_002519A0 vs t4r::fight::vec_basis_2519a0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 out = 0x5100, in = 0x5000, scratch = 0x5300;
        for (u32 k = 0; k < 0x40 / 4; k++) { // the two vectors and the +0x30 payload
            ee.w32(in + 4 * k, modest_float(ctx));
            ee.w32(out + 4 * k, modest_float(ctx));
        }
        std::vector<u8> base(0x6000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x002519A0, {Arg::ptr(out), Arg::ptr(in)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::vec_basis_2519a0(port, out, in, scratch);
        for (u32 i = 0; i < base.size(); i++) {
            if (i >= scratch && i < scratch + 0x10)
                continue; // the port's scratch (the original scratches on its own stack)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

} // namespace t4r::diff
