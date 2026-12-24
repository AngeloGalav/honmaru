// Differential tests for the start of a fight, mode 4's states 10 and 12 (docs/specs/fight_states.md §6).

#include "base/ee_float.h"
#include <algorithm>
#include <cstring>

#include "fight/dispatch.h"
#include "fight/round_begin.h"
#include "fight/round_start.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

constexpr u32 G = 0x2A8BF8;

u32 fighter(std::span<u8> ram, u32 p) { return rd32(ram, 0x2A9420 + 4 * p); }

void match(std::span<u8> ram, Rng& r) { // any match: kind, stage, who plays, replay or not
    wr32(ram, G, u32(r.range(0, 11)));
    const u32 stage = r.chance(0.4) ? u32(r.range(6, 7)) : u32(r.range(0, 25));
    wr32(ram, 0x357D5C, stage);
    wr32(ram, G + 0x30, r.chance(0.7) ? stage : u32(r.range(0, 25)));
    wr32(ram, 0x357D44, u32(r.range(0, 28)));
    ram[G + 0x2B] = u8(r.range(0, 7));
    for (u32 at = 0x14; at < 0x1E; at++)
        ram[G + at] = u8(r.range(0, 1));
    ram[G + 0x24] = u8(r.range(0, 10));
    for (u32 i = 0; i < 10; i++)
        wr32(ram, 0x36C578 + 4 * i, r.chance(0.2) ? 11 : u32(r.range(0, 17)));
    for (u32 i = 0; i < 15; i++)
        wr16(ram, G + 0x48 + 2 * i, u16(r.range(0, 3)));
    for (u32 p = 0; p < 2; p++) {
        const u32 f = fighter(ram, p);
        const int who[] = {9, 13, 14, 15};
        wr32(ram, 0x357D7C + 4 * p, u32(r.range(0, 1)));
        ram[f + 0x19D] = u8(r.chance(0.9) ? r.range(0, 1) : 2);
        wr16(ram, f + 0x40, u16(r.chance(0.3) ? 9 : r.range(0, 22)));
        wr16(ram, f + 0x42, u16(r.chance(0.7) ? who[r.range(0, 3)] : r.range(0, 22)));
        wr16(ram, f + 0x48, u16(r.range(0, 3)));
        wr16(ram, f + 0x8E, u16(r.range(0, 3)));
        wr16(ram, G + 0x46 + 4 * p, u16(r.chance(0.2) ? 0 : r.range(1, 250)));
        if (r.chance(0.3))
            wr32(ram, f + 0x4C, u32(r.range(0, 7)));
    }
    wr32(ram, 0x356078, r.chance(0.8) ? 0 : 1);
    wr32(ram, 0x3564B4, u32(r.range(0, 1)));
    wr32(ram, 0x2AC864, r.chance(0.8) ? 0 : u32(r.range(1, 0x1F)));
    ram[0x357E47] = u8(r.range(0, 7));
}

void run(DiffContext& ctx, u32 addr, int iters, std::vector<u32> args) {
    run_state(ctx, addr, iters, [args](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        match(ram, r);
        return args;
    });
}

} // namespace

DIFF_TEST(begin_state, "mode 4's state 10 (0x1DF830): the start of a fight vs t4r::fight") {
    run(ctx, 0x1DF830, 12, {G});
}

DIFF_TEST(begin_fight, "0x198B48: the fighters, score, sounds and waves at the start of a fight vs t4r::fight") {
    run_state(ctx, 0x198B48, 12, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        match(ram, r);
        return {u32(r.range(0, 1)), u32(r.range(0, 1))};
    });
}

// The table of the first poses, all of it sampled; here they wait until they are read, so the rest is asked for.
DIFF_TEST(first_poses, "0x2598F8: the first poses of the fighters' motions vs t4r::fight") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    constexpr u32 kArea = 0x1B3D6C0 + 12 * 2; // from, taken from the start, from the end
    Ee& ee = ctx.ee;
    for (int it = 0; it < std::min(ctx.iterations, 2); it++) {
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        const std::span<u8> theirs(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memcpy(theirs.data(), state.data(), state.size());
        // Blocks come off the area's end, and the state's own table took all but 0xC800 bytes: its room is given back up to its last pose.
        u32 last = 0;
        for (u32 k = 0; k < rd32(theirs, 0x357464); k++) {
            const u32 at = rd32(theirs, rd32(theirs, 0x357BF8) + 8 * k + 4);
            last = std::max(last, at + 4 + 0x170 * rd32(theirs, at));
        }
        if (!last)
            return ctx.note("skipped: the state has no table, and no room for one");
        if (last > rd32(theirs, kArea + 8))
            wr32(theirs, kArea + 8, (last + 0x1000) & ~15u);
        wr32(theirs, 0x357460, 0);
        wr32(theirs, 0x357464, 0);
        if (it) { // the other fighter first: other modes, another order
            const u32 a = fighter(theirs, 0) + 0xBC, b = fighter(theirs, 1) + 0xBC, m = rd32(theirs, a);
            wr32(theirs, a, rd32(theirs, b));
            wr32(theirs, b, m);
        }
        std::vector<u8> ours(theirs.begin(), theirs.end());
        ee.call(0x2598F8, {}, 2'000'000'000);
        fight::dispatch_set_sp(0x1FF0000);
        fight::dispatch(ours, 0x2598F8, nullptr, 0, nullptr, 0);
        const u32 table = rd32(theirs, 0x357BF8), n = rd32(theirs, 0x357464);
        ctx.expect_eq(u64(n), u64(rd32(ByteSpan(ours), 0x357464)), [] { return "how many motions"; });
        ctx.expect_eq(u64(table), u64(rd32(ByteSpan(ours), 0x357BF8)), [] { return "where"; });
        ctx.expect_eq(u64(1), u64(n > 0 && table != 0), [] { return "that there are any"; });
        if (!n || !table)
            return;
        u32 poses = 0, waiting = 0, end = table + 0x200;
        for (u32 k = 0; k < n; k++) {
            const u32 at = rd32(theirs, table + 8 * k + 4), count = rd32(theirs, at);
            for (u32 i = 0; i < count; i++, poses++)
                waiting += (rd32(ByteSpan(ours), at + 4 + 0x170 * i) & ~1u) == 0x7FC0DEA0;
            end = at + 4 + 0x170 * count;
        }
        ctx.expect_eq(u64(poses), u64(waiting), [] { return "that all wait"; });
        std::printf("  %u motions, %u poses\n", n, poses);
        fight::first_poses_finish(ours, fight::hook_call_f);
        for (u32 x = table; x < end; x += 4) {
            ctx.sample();
            ctx.expect_eq(u64(rd32(theirs, x)), u64(rd32(ByteSpan(ours), x)), [&] { return "pose word @" + hex32(x); });
        }
    }
}

// The entrance's choice, on any match. The action itself (0x198DD0, tested by fight_round_action) needs the
// characters' own films, so both sides only write down what they were asked for.
DIFF_TEST(begin_entrance, "mode 4's state 12 (0x1DF968): which entrance to show vs t4r::fight") {
    constexpr u32 kLog = 0x1EFFF00;
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    u32 seen[32] = {};
    for (int it = 0; it < std::min(ctx.iterations, 700); it++) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        match(ram, ctx.rng);
        if (ctx.rng.chance(0.5)) { // more of the story's own entrances: a person in Arcade or Story, stage 6 or 7
            wr32(ram, G, 2);
            wr32(ram, G + 0x30, u32(ctx.rng.range(6, 7)));
            wr32(ram, 0x2AC864, 0);
            wr32(ram, 0x356078, 0);
            ram[fighter(ram, u32(ctx.rng.range(0, 1))) + 0x19D] = 0;
        }
        const std::vector<u8> base(ram.begin(), ram.end());
        ee.hle(0x198DD0, [](Ee& e) { wr32(std::span<u8>(e.host_ptr(0, Ee::kRamSize), Ee::kRamSize), kLog, e.g32(4) + 1); },
               "round_action");
        const u32 v0 = u32(ee.call(0x1DF968, {Arg::integer(G)}, 100'000'000).v0.lo);
        const std::vector<u8> orig(ram.begin(), ram.begin() + 0x1F00000);
        std::memcpy(ram.data(), base.data(), base.size());
        use_nested_outside(ee);
        const u32 ours = fight::fight_state_entrance(
            ram,
            [](std::span<u8> m, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) -> u32 {
                if (addr == 0x198DD0) {
                    wr32(m, kLog, a[0] + 1);
                    return 0;
                }
                return u32(fight::dispatch(m, addr, a, n, f, nf).v0);
            },
            G);
        ctx.expect_eq(u64(v0), u64(ours), [&] { return "v0 iter " + std::to_string(it); });
        seen[(rd32(ByteSpan(orig), kLog) - 1) & 31]++;
        for (u32 x = 0, bad = 0; x < orig.size() && bad < 8; x += 4)
            if (rd32(ByteSpan(orig), x) != rd32(ram, x))
                bad++, ctx.expect_eq(u64(rd32(ByteSpan(orig), x)), u64(rd32(ram, x)),
                                     [&] { return "ram @" + std::to_string(x) + " iter " + std::to_string(it); });
        ctx.sample();
    }
    if (ctx.iterations >= 700)
        for (u32 a : {2u, 3u, 5u, 9u, 0x10u, 0x16u, 0x18u, 0x1Au, 0x1Bu, 0x1Cu, 0x1Eu, 0x1Fu})
            ctx.expect_eq(u64(seen[a] > 0), u64(1), [&] { return "never asked for action " + std::to_string(a); });
}

DIFF_TEST(begin_score, "0x1F1530, 0x1E7BA8: the score and the ladder's stages at the start of a fight vs t4r::fight") {
    run(ctx, 0x1F1530, 30, {});
    run_state(ctx, 0x1E7BA8, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        match(ram, r);
        return {u32(r.range(-1, 10))};
    });
}

DIFF_TEST(begin_sounds, "0x221E08, 0x19A338, 0x223C28, 0x221650: a stage's sounds and music vs t4r::fight") {
    run_state(ctx, 0x221E08, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        match(ram, r);
        return {u32(r.range(0, 14))};
    });
    run_state(ctx, 0x1A8918, 60, [](std::span<u8>, Rng& r) -> std::vector<u32> {
        return {0x1CC9D80, r.chance(0.7) ? u32(r.range(100, 101)) : u32(r.range(0, 110))};
    });
    run_state(ctx, 0x2226F0, 80, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        match(ram, r);
        return {u32(r.range(0, 28)), u32(r.range(-1, 2))};
    });
    run_state(ctx, 0x19A338, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        match(ram, r);
        return {u32(r.range(-1, 1))};
    });
    run_state(ctx, 0x223C28, 40, [](std::span<u8>, Rng& r) -> std::vector<u32> { return {u32(r.range(-1, 25))}; });
    run_state(ctx, 0x221650, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        for (u32 i = 0; i < 6; i++)
            wr32(ram, 0x1CC9CC8 + 0x10 * i, r.chance(0.8) ? 3 : 0xFFFFFFFF);
        return {u32(r.range(0xD6, 0x117)), u32(r.range(-1, 4))};
    });
}

DIFF_TEST(begin_parts, "0x1971D8, 0x1D3E78, 0x19AD98, 0x1A7280, 0x2074F0, 0x1FA7E0, 0x268FF8 vs t4r::fight") {
    run_state(ctx, 0x1971D8, 120, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        match(ram, r);
        return {fighter(ram, u32(r.range(0, 1)))};
    });
    run_state(ctx, 0x1B7390, 60, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        match(ram, r);
        return {fighter(ram, u32(r.range(0, 1)))};
    });
    for (u32 addr : {0x1D3E78u, 0x19AD98u, 0x1A7280u, 0x2074F0u, 0x1FA7E0u, 0x268FF8u})
        run(ctx, addr, 40, {});
}

void waves(DiffContext& ctx, u32 from, u32 to) {
    for (u32 stage = from; stage < to; stage++)
        run(ctx, 0x1B1FE0, 1, {stage});
}
DIFF_TEST(begin_waves_a, "0x1B1FE0, 0x1B1D70: the waves of stages 0-5's water vs t4r::fight") { waves(ctx, 0, 6); }
DIFF_TEST(begin_waves_b, "0x1B1FE0, 0x1B1D70: the waves of stages 6-12's water vs t4r::fight") { waves(ctx, 6, 13); }
DIFF_TEST(begin_waves_c, "0x1B1FE0, 0x1B1D70: the waves of stages 13-19's water vs t4r::fight") { waves(ctx, 13, 20); }
DIFF_TEST(begin_waves_d, "0x1B1FE0, 0x1B1D70: the waves of stages 20-25's water vs t4r::fight") { waves(ctx, 20, 26); }

} // namespace t4r::diff
