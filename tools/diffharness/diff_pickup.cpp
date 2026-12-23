// Differential tests for the pickup driver and the fighter setup (core/fight/pickup.cpp) against the
// original at 0x1A1820, 0x1A6990 and 0x1A16F8. Synthetic fighters, move headers, records and
// hit-condition tables — no game data. Facts only (docs/specs/transitions.md §6, §8).
//
// The move-setup step (0x1A25A8) and the transition queue (0x1A1BF8) have their own tests; here
// they are identical logging stand-ins on both sides. The requirement evaluator (0x1B5088) is the
// usual synthetic predicate on both sides (the real one runs in diff_transition_e2e.cpp). Everything else runs for real:
// the move-record map, the reaction class, the hit-condition walk and the fighter count.

#include "harness.h"

#include <vector>

#include "fight/pickup.h"

namespace t4r::diff {

namespace {

constexpr u32 kFull = 0x358000, kLog = 0x10000, kFrame = 0x30000;
constexpr u32 kFighter0 = 0x20000, kFighterStride = 0x1000, kMaxFighters = 6;
constexpr u32 kHeaders = 0x12000;  // 4 headers, 0x200 apart
constexpr u32 kRecArr = 0x13000;   // per header: 0x400 bytes of 0x34-byte records
constexpr u32 kAttr = 0x18000;     // hit-condition tables, lists and reaction blocks
constexpr u32 kFighterList = 0x2A9420, kCount = 0x3560E0;

u32 fighter(u32 i) { return kFighter0 + kFighterStride * i; }
u32 rnd(Rng& r) { return u32(r.range(0, 0xFFFFFFFF)); }

void log3(std::span<u8> ram, u32 id, u32 a, u32 b) {
    const u32 n = rd32(ram, kLog);
    if (n < 64) {
        const u32 e = kLog + 4 + 12 * n;
        wr32(ram, e, id);
        wr32(ram, e + 4, a);
        wr32(ram, e + 8, b);
    }
    wr32(ram, kLog, n + 1);
}

// The stand-ins (the same effect on both sides). The step leaves a visible mark the later steps
// could read back.
void s_step(std::span<u8> ram, u32 f, u32 o, u32) {
    log3(ram, 1, f, o);
    wr16(ram, f + 0x94, u16(rd16(ram, f + 0x94) + 7));
}
void s_queue(std::span<u8> ram, u32 f, u32 o) { log3(ram, 2, f, o); }
bool req_pred(u16 id, u16 param) { return (u32(id) * 31u + param) % 5u != 0; }
bool s_req(std::span<u8> ram, u32 req, u32, u32) { return req_pred(rd16(ram, req), rd16(ram, req + 2)); }

std::span<u8> span_of(Ee& e) { return std::span<u8>(e.host_ptr(0, kFull), kFull); }

void install_stubs(Ee& ee) {
    ee.hle(0x001A25A8, [](Ee& e) { s_step(span_of(e), e.g32(4), e.g32(5), 0); }, "step");
    ee.hle(0x001A1BF8, [](Ee& e) { s_queue(span_of(e), e.g32(4), e.g32(5)); }, "queue");
    ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = e.g32(4);
            e.set_v0(req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
}

void remove_stubs(Ee& ee) {
    for (u32 a : {0x001A25A8u, 0x001A1BF8u, 0x001B5088u})
        ee.unhle(a);
}

const fight::PickupHooks kStubs{s_step, s_queue, s_req};

// Move headers with record arrays; every record has a hit-condition table whose entries point to
// requirement lists and reaction blocks.
void gen_moves(Ee& ee, Rng& r) {
    for (u32 h = 0; h < 4; h++) {
        const u32 hdr = kHeaders + 0x200 * h, arr = kRecArr + 0x400 * h;
        const u32 count = u32(r.range(4, 0x400 / 0x34));
        ee.w32(hdr + 0x11C, arr);
        ee.w32(hdr + 0x120, count);
        for (u32 i = 0; i < 8; i++)
            ee.w32(hdr + 0x14 + 4 * i, u32(r.range(0, s64(count) - 1)));
        for (u32 k = 0; k < count; k++) {
            const u32 rec = arr + 0x34 * k;
            for (u32 b = 0; b < 0x34; b += 4)
                ee.w32(rec + b, rnd(r));
            ee.w8(rec + 0x1C, u8(r.range(0, 60)));
            ee.w8(rec + 0x30, u8(r.chance(0.4) ? 0 : r.range(1, 40)));
            ee.w8(rec + 0x31, u8(r.range(0, 60)));
            ee.w32(rec + 0x18, kAttr + 0x100 * ((h * 16 + k) % 32));
        }
    }
    // 32 tables of up to 4 entries; the last one is unconditional.
    for (u32 t = 0; t < 32; t++) {
        const u32 tab = kAttr + 0x100 * t, lists = kAttr + 0x2000 + 0x80 * t,
                  blocks = kAttr + 0x4000 + 0x100 * t;
        const u32 n = u32(r.range(1, 4));
        for (u32 i = 0; i < n; i++) {
            const u32 list = lists + 0x20 * i;
            const u32 k = i == n - 1 ? 0 : u32(r.range(0, 3));
            for (u32 j = 0; j < k; j++) {
                u16 id = u16(r.chance(0.3) ? (r.chance(0.5) ? 0x18 : 0xE9) : r.range(1, 0x106));
                ee.w32(list + 4 * j, u32(id) | u32(r.range(0, 0xFFFF)) << 16);
            }
            ee.w32(list + 4 * k, 0x107);
            ee.w32(tab + 12 * i, list);
            ee.w32(tab + 12 * i + 4, rnd(r));
            ee.w32(tab + 12 * i + 8, blocks + 0x40 * i);
            for (u32 b = 0; b < 0x40; b += 4)
                ee.w32(blocks + 0x40 * i + b, rnd(r));
            // The reaction id: in range, past the counts, or through the indirection table.
            const u16 id = u16(r.chance(0.6) ? r.range(0, 8) : r.chance(0.5) ? 0x8000 | r.range(0, 7)
                                                                            : r.range(0, 0x30));
            ee.w16(blocks + 0x40 * i + 0x34, id);
        }
    }
}

u32 header(Rng& r) { return kHeaders + 0x200 * u32(r.range(0, 3)); }
u32 record(Ee& ee, u32 hdr, Rng& r) {
    return ee.r32(hdr + 0x11C) + 0x34 * u32(r.range(0, s64(ee.r32(hdr + 0x120)) - 1));
}

// n fighters in play (n + 2 list entries), each with headers, links and the pickup fields.
void gen_fighters(Ee& ee, Rng& r, u32 n) {
    for (u32 i = 0; i < kMaxFighters; i++) {
        const u32 f = fighter(i);
        for (u32 b = 0; b < 0x340; b += 4)
            ee.w32(f + b, rnd(r));
        ee.w32(f + 0x54, header(r));
        ee.w32(f + 0x5C, header(r));
        ee.w32(f + 0xB8, header(r));
        ee.w32(f + 0x60, fighter(u32(r.range(0, n + 1))));
        ee.w32(f + 0x64, fighter(u32(r.range(0, n + 1))));
        ee.w32(f + 0x334, r.chance(0.25) ? 0u : record(ee, ee.r32(f + 0x54), r));
        ee.w16(f + 0x94, u16(r.range(-2, 30)));
        ee.w16(f + 0x322, u16(r.range(-2, 30)));
        const u16 cls = u16(r.chance(0.5) ? 0x1800 : r.range(0, 15) << 10);
        ee.w16(f + 0x324, u16(cls | r.range(0, 0x3FF) | (r.chance(0.3) ? 0xC000 : 0)));
        ee.w16(f + 0x32A, r.chance(0.5) ? 0 : u16(rnd(r)));
        ee.w8(f + 0x331, u8(r.range(0, 3)));
        ee.w32(f + 0x4C, u32(r.chance(0.5) ? r.range(0, 9) : r.range(0, 0xFFFFFFFF)));
    }
    ee.w32(kCount, n);
    for (u32 i = 0; i < n + 2; i++)
        ee.w32(kFighterList + 4 * i, fighter(i));
    ee.w32(kLog, 0);
}

bool compare_ram(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port,
                 const char* what) {
    for (u32 b = 0; b < kFull; b++) {
        if (orig[b] != port[b]) {
            ctx.expect_eq(u64(orig[b]), u64(port[b]),
                          [&] { return std::string(what) + ": ram byte @" + std::to_string(b); });
            return false;
        }
    }
    return true;
}

} // namespace

DIFF_TEST(fight_throw_pickup, "fn_001A1820 vs t4r::fight::throw_pickup") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    install_stubs(ctx.ee);
    std::vector<u8> base(kFull), orig(kFull);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        gen_moves(ee, r);
        gen_fighters(ee, r, 2);
        const u32 t = fighter(u32(r.range(0, 3))), p = fighter(u32(r.range(0, 3)));
        if (ee.r32(t + 0x334) == 0)
            ee.w32(t + 0x334, record(ee, ee.r32(t + 0x54), r));
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x001A1820, {Arg::integer(p), Arg::integer(t)});
        ee.read_bytes(0, orig.data(), kFull);
        std::vector<u8> port = base;
        fight::throw_pickup(port, p, t, s_req);
        ctx.sample();
        if (!compare_ram(ctx, orig, port, "throw"))
            break;
    }
    remove_stubs(ctx.ee);
}

DIFF_TEST(fight_pickup_phase, "fn_001A6990 vs t4r::fight::pickup_phase") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    install_stubs(ctx.ee);
    std::vector<u8> base(kFull), orig(kFull);
    int throws = 0, skipped = 0, special = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        gen_moves(ee, r);
        const u32 n = u32(r.range(0, kMaxFighters - 2));
        gen_fighters(ee, r, n);
        ee.w32(0x35601C, rnd(r));
        ee.w32(0x3560A0, r.chance(0.1) ? u32(r.range(1, 0xFFFF)) : 0u);
        const u32 modes[] = {0x2DFC44, 0x2DFC84, 0, 0x2DFC04};
        ee.w32(0x2DFBBC, r.chance(0.4) ? modes[r.range(0, 3)] : rnd(r));
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x001A6990, {});
        ee.read_bytes(0, orig.data(), kFull);
        std::vector<u8> port = base;
        fight::pickup_phase(port, kFrame, kStubs);
        ctx.sample();
        const std::span<const u8> b(base), o(orig);
        skipped += rd32(b, 0x3560A0) != 0;
        special += rd32(b, 0x2DFBBC) == 0x2DFC44 || rd32(b, 0x2DFBBC) == 0x2DFC84;
        // A throw pickup rewrote some fighter's +0x324 to the class of 0x1ED6.
        for (u32 i = 0; i < n + 2; i++)
            if (rd16(o, fighter(i) + 0x322) == 1 && rd16(b, fighter(i) + 0x322) != 1) {
                throws++;
                break;
            }
        if (!compare_ram(ctx, orig, port, "pickup"))
            break;
    }
    remove_stubs(ctx.ee);
    ctx.note("throw pickups " + std::to_string(throws) + ", skipped frames " +
             std::to_string(skipped) + ", special mode " + std::to_string(special));
}

DIFF_TEST(fight_fighter_setup, "fn_001A16F8 vs t4r::fight::fighter_setup") {
    ctx.iterations = std::max(ctx.iterations, 3000);
    install_stubs(ctx.ee);
    std::vector<u8> base(kFull), orig(kFull);
    int overridden = 0, linked = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        gen_moves(ee, r);
        gen_fighters(ee, r, 2);
        const u32 f = fighter(u32(r.range(0, 3))), o = fighter(u32(r.range(0, 3)));
        ee.w32(0x2A8BF8, r.chance(0.4) ? 9u : u32(r.range(0, 12)));
        // The override: on, not blocked, for this fighter, with a case in or out of 2..7.
        ee.w32(0x2AE618, r.chance(0.6) ? u32(r.range(1, 3)) : 0u);
        ee.w32(0x2AE61C, r.chance(0.7) ? 0u : u32(r.range(1, 3)));
        ee.w32(0x2AE620, r.chance(0.7) ? f : o);
        ee.w16(0x2AE610, u16(r.chance(0.8) ? r.range(0, 9) : r.range(0, 0xFFFF)));
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x001A16F8, {Arg::integer(f), Arg::integer(o)});
        ee.read_bytes(0, orig.data(), kFull);
        std::vector<u8> port = base;
        fight::fighter_setup(port, f, o, kFrame, kStubs);
        ctx.sample();
        const std::span<const u8> b(base);
        overridden += rd32(b, 0x2AE618) && !rd32(b, 0x2AE61C) && rd32(b, 0x2AE620) == f &&
                      u32(rd16(b, 0x2AE610)) - 2 < 6;
        const u32 m = rd32(b, f + 0x4C);
        linked += m == 0 || m >= 8;
        if (!compare_ram(ctx, orig, port, "setup"))
            break;
    }
    remove_stubs(ctx.ee);
    ctx.note("override ids " + std::to_string(overridden) + ", linked pairs " + std::to_string(linked));
}

DIFF_TEST(pickup_skip_set, "fn_001A6988 vs t4r::fight::pickup_skip_set") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3560A0, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001A6988, {Arg::integer(v)});
        const u64 orig = ee.r32(0x3560A0);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::pickup_skip_set(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x3560A0), [&] { return "word"; });
    }
}

} // namespace t4r::diff
