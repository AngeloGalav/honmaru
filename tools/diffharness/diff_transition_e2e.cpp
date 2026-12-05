// End-to-end differential tests of the walks with the real requirement routines: the original's
// 0x1A04C0 calling its own 0x1B5088 (conditions) and 0x1C1240 (effects), against
// t4r::fight::transition_walk with req_condition and req_effect; and the hit-condition walk
// 0x1A4298 with the real 0x1B5088 against move_hit_condition with req_condition. Synthetic world (the condition
// tests' fighters plus a moveset for the effects) — no game data. Facts only
// (docs/specs/requirements.md).
//
// Stand-ins, identical on both sides: the facing routine and the layer query called by the
// conditions (own tests), and the callees of the effects outside the fight core (effect_stubs.h).
// Each list holds zero to two condition ids before a run of effect ids, so entries fire often and
// their effects run. The whole RAM below 0x358000, the effect staging block and the returned
// entry are compared.

#include "harness.h"

#include <vector>

#include "base/ee_float.h"
#include "condition_world.h"
#include "effect_stubs.h"
#include "fight/conditions.h"
#include "fight/effects.h"
#include "fight/moveset.h"
#include "fight/transitions.h"
#include "transition_world.h"

namespace t4r::diff {

namespace {

constexpr u32 kWalkHdr = 0x14000, kEntries = 0x15000, kSubLists = 0x16000, kReqs = 0x18000;
constexpr u32 kSeqRows = 0x19000, kSeqSteps = 0x19400;
constexpr u32 kMoveRecs = 0x30000, kHitTab = 0x31000, kObj = 0x31200; // the effects' moveset and scene object
constexpr u32 kStaging = 0x361040;

bool e2e_req(std::span<u8> ram, u32 req, u32 a, u32 b) {
    return fight::req_condition(ram, req, a, b, cond::kCondStubs) != 0;
}
void e2e_effect(std::span<u8> ram, u32 req, u32 f, u32 phase) {
    fight::req_effect(ram, req, f, phase, fx::kEffectStubs);
}

// The moveset fields the effects read, on top of the condition world.
void add_effect_world(Ee& ee, Rng& r) {
    using namespace cond;
    ee.w32(kHdr + 0x11C, kMoveRecs);
    ee.w32(kHdr + 0x120, 0x40);
    ee.w32(kHdr + 0xF4, kHitTab);
    for (u32 i = 0; i < 8; i++)
        ee.w32(kHdr + 0x14 + 4 * i, u32(r.range(0, 0x3F)));
    for (u32 o = 0; o < 0x34 * 0x40; o += 4)
        ee.w32(kMoveRecs + o, cond::rnd(r));
    for (u32 o = 0; o < 12 * 16; o += 4)
        ee.w32(kHitTab + o, cond::rnd(r));
    ee.w16(kObj + 0x1120, u16(cond::rnd(r)));
    for (const auto [f, o] : {std::pair{kA, kB}, std::pair{kB, kA}}) {
        ee.w32(f + 0x54, kHdr);
        ee.w32(f + 0x60, o);
        ee.w32(f + 0x68, o);
        ee.w32(f + 0xF10, kObj);
        ee.w32(f + 0x314, r.chance(0.3) ? 0u : kHitTab + 12 * u32(r.range(0, 15)));
        ee.w16(f + 0x3C, u16(r.range(0, 1)));
        ee.w32(f + 0x20, cond::fl(r, -6.5f, 6.5f));
        for (u32 i = 0; i < 8; i++)
            ee.w16(f + 0x29C + 2 * i, u16(r.chance(0.5) ? -1 : r.range(0, 8)));
        for (u32 o2 : {0x00u, 0x08u, 0x610u, 0x614u, 0x618u, 0x620u, 0x624u, 0x628u, 0x2F4u, 0x2F8u})
            ee.w32(f + o2, cond::fl(r, -3000, 3000));
    }
    ee.w32(0x357854, cond::rnd(r));
    ee.w32(0x2AF254, cond::rnd(r));
}

// An effect pair's param: bone ids within the condition world's 0x22 nodes, table indices in range.
u16 effect_param(Rng& r, u32 e) {
    switch (e) {
    case 0x73: case 0x77: return u16(r.range(0, 15));
    case 0x69: case 0x6E: case 0x70: case 0xA4:
        return u16(r.chance(0.7) ? r.range(0, 0x3F) : 0x8000 | r.range(0, 7));
    case 0xB9: case 0xBA: case 0xBB: return u16(r.range(0, 8));
    default: break;
    }
    if (e >= 0x0C && e <= 0x21) {
        // Read in phase 1 as bone indices (or a pair of them).
        const u32 bone = r.chance(0.2) ? (r.chance(0.5) ? 0x70 : 0x71) : u32(r.range(0, 0x21));
        if (e == 0x1D)
            return u16(r.range(0, 0x21) << 8 | r.range(0, 0x21));
        if (e >= 0x1A && e <= 0x1C)
            return u16(bone << 8 | r.range(0, 0xFF));
        return e == 0x10 && r.chance(0.5) ? u16(r.chance(0.5) ? 0x10 : 0x14) : u16(bone);
    }
    switch (r.range(0, 3)) {
    case 0: return u16(r.range(0, 0x20));
    case 1: return u16(r.range(0, 0x1000));
    case 2: return u16(r.range(-0x40, 0x40));
    default: return u16(cond::rnd(r));
    }
}

// A requirement list: zero to two condition ids, a few effect pairs, the 0x107 end.
void gen_list(Ee& ee, Rng& r, u32 at) {
    u32 k = 0;
    const u32 nc = u32(r.chance(0.4) ? 0 : r.range(1, 2));
    for (u32 i = 0; i < nc; i++, k++) {
        u16 id = u16(r.range(0, 0x106));
        ee.w16(at + 4 * k, id);
        ee.w16(at + 4 * k + 2, r.chance(0.5) ? u16(r.range(0, 6)) : u16(cond::rnd(r)));
    }
    const u32 ne = u32(r.range(0, 4));
    for (u32 i = 0; i < ne; i++, k++) {
        const u32 e = u32(r.range(0, 0xC0));
        ee.w16(at + 4 * k, u16(0x8000 | e));
        ee.w16(at + 4 * k + 2, effect_param(r, e));
    }
    ee.w16(at + 4 * k, 0x107);
    ee.w16(at + 4 * k + 2, u16(r.range(0, 0xFFFF)));
}

} // namespace

DIFF_TEST(fight_transition_walk_e2e, "fn_001A04C0 vs t4r::fight::transition_walk (real 0x1B5088 and 0x1C1240)") {
    using cond::kA;
    using cond::kB;
    ctx.iterations = std::max(ctx.iterations, 2000);
    Ee& ee = ctx.ee;
    ee.hle(0x001A54A0, [](Ee& e) { cond::s_facing(cond::span_of(e), e.g32(4), e.g32(5)); }, "facing");
    ee.hle(0x0018A750, [](Ee& e) { e.fpr[0] = cond::s_query(cond::span_of(e), e.g32(4), e.g32(5)); }, "query");
    fx::install_effect_stubs(ee);
    const fight::TransitionHooks hooks{e2e_req, e2e_effect};
    std::vector<u8> port(cond::kImage), orig(cond::kFull);
    int fired = 0, with_effects = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ee.reset();
        Rng& r = ctx.rng;
        cond::gen_world(ee, r);
        add_effect_world(ee, r);
        ee.w32(fx::kFxLog, 0);
        const bool ab = r.chance(0.5);
        const u32 self = ab ? kA : kB, other = ab ? kB : kA;
        walk::gen_input(ee, r, self);
        ee.w32(self + 0x58, kWalkHdr);
        ee.w16(self + 0x2D0, r.chance(0.5) ? 0 : u16(r.range(1, 0xFFFF)));
        walk::gen_sequences(ee, r, kWalkHdr, 6, kSeqRows, kSeqSteps);
        ee.w32(0x3577D8, cond::rnd(r));
        ee.w32(0x3577DC, cond::rnd(r));
        const s32 frame = s32(r.range(1, 40));
        u32 req_at = kReqs;
        auto entry = [&](u32 e) {
            walk::gen_entry(ee, r, e);
            if (r.chance(0.6)) ee.w16(e + 2, 0);
            if (r.chance(0.6)) ee.w16(e + 0, 0x8001);
            if (r.chance(0.3)) ee.w8(e + 0x13, 1);
            const s32 a = std::max(0, frame - s32(r.range(0, 3))), b = frame + s32(r.range(0, 3));
            ee.w8(e + 0x10, u8(a));
            ee.w8(e + 0x11, r.chance(0.2) ? 255 : u8(b));
            ee.w8(e + 0x12, u8(r.range(0, 255)));
            ee.w16(e + 8, u16(r.range(0, 0xFFFF)));
            gen_list(ee, r, req_at);
            ee.w32(e + 4, req_at);
            req_at += 0x40;
            if (r.chance(0.5))
                ee.w32(e + 0x0C, ee.r32(e + 0x0C) & 0x7FFFF);
        };
        // One sub-list (reached through 0x8003) and the main list, each ended properly.
        ee.w32(kWalkHdr + 0x10C, kSubLists);
        u32 s = kSubLists;
        for (u32 j = 0, n = u32(r.range(0, 3)); j < n; j++, s += 0x14)
            entry(s);
        ee.w16(s, 0x8004);
        s += 0x14;
        ee.w16(s, 0x8000);
        u32 e = kEntries;
        for (u32 j = 0, n = u32(r.range(1, 6)); j < n; j++, e += 0x14) {
            if (r.chance(0.15)) {
                ee.w16(e, 0x8003);
                ee.w16(e + 8, 0);
            } else {
                entry(e);
            }
        }
        ee.w16(e, 0x8000);
        ee.w32(e + 0x0C, cond::rnd(r));
        ee.read_bytes(0, port.data(), cond::kImage);
        const u32 ret = u32(ee.call(0x001A04C0, {Arg::integer(kEntries), Arg::integer(u64(s64(frame))),
                                                 Arg::integer(self), Arg::integer(other)})
                                .v0.lo);
        ee.read_bytes(0, orig.data(), cond::kFull);
        u8 stage[0x20];
        ee.read_bytes(kStaging, stage, 0x20);
        const u32 ours = fight::transition_walk(port, kEntries, frame, self, other, hooks);
        ctx.sample();
        fired += rd16(std::span<const u8>(orig), ret) != 0x8000;
        with_effects += rd32(std::span<const u8>(orig), fx::kFxLog) != 0;
        ctx.expect_eq(ret, ours, [&] { return "returned entry"; });
        for (u32 k = 0; k < cond::kFull; k++)
            if (orig[k] != port[k]) {
                ctx.expect_eq(u64(orig[k]), u64(port[k]), [&] { return "ram @" + std::to_string(k); });
                break;
            }
        for (u32 k = 0; k < 0x20; k++)
            if (stage[k] != port[kStaging + k]) {
                ctx.expect_eq(u64(stage[k]), u64(port[kStaging + k]), [&] { return "staging +" + std::to_string(k); });
                break;
            }
    }
    ee.unhle(0x001A54A0);
    ee.unhle(0x0018A750);
    for (u32 a : fx::kEffectStubbed)
        ee.unhle(a);
    ctx.note("fired " + std::to_string(fired) + ", with an outside effect call " + std::to_string(with_effects));
}

DIFF_TEST(move_hit_condition_e2e, "fn_001A4298 vs t4r::fight::move_hit_condition (real 0x1B5088)") {
    using cond::kA;
    using cond::kB;
    constexpr u32 kRecord = 0x13000, kHitEntries = 0x18000, kLists = 0x1A000;
    ctx.iterations = std::max(ctx.iterations, 3000);
    Ee& ee = ctx.ee;
    ee.hle(0x001A54A0, [](Ee& e) { cond::s_facing(cond::span_of(e), e.g32(4), e.g32(5)); }, "facing");
    ee.hle(0x0018A750, [](Ee& e) { e.fpr[0] = cond::s_query(cond::span_of(e), e.g32(4), e.g32(5)); }, "query");
    std::vector<u8> port(cond::kImage), orig(cond::kFull);
    int not_last = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ee.reset();
        Rng& r = ctx.rng;
        cond::gen_world(ee, r);
        const bool ab = r.chance(0.5);
        const u32 att = ab ? kA : kB, def = ab ? kB : kA;
        const u32 n = u32(r.range(1, 6));
        for (u32 i = 0; i < n; i++) {
            const u32 list = kLists + 0x100 * i;
            const u32 k = i == n - 1 ? 0 : u32(r.range(1, 3)); // the last entry always passes
            for (u32 j = 0; j < k; j++) {
                const u16 id = r.chance(0.3) ? (r.chance(0.5) ? u16(0x18) : u16(0xE9)) : u16(r.range(0, 0x106));
                ee.w16(list + 4 * j, id);
                ee.w16(list + 4 * j + 2, r.chance(0.5) ? u16(r.range(0, 6)) : u16(cond::rnd(r)));
            }
            ee.w16(list + 4 * k, 0x107);
            ee.w32(kHitEntries + 12 * i, list);
            ee.w32(kHitEntries + 12 * i + 4, cond::rnd(r));
            ee.w32(kHitEntries + 12 * i + 8, u32(r.range(0x1000, 0x1FFF)));
        }
        ee.w32(kRecord + 0x18, kHitEntries);
        ee.read_bytes(0, port.data(), cond::kImage);
        const u32 ret = u32(ee.call(0x001A4298, {Arg::integer(att), Arg::integer(def), Arg::integer(kRecord)}).v0.lo);
        ee.read_bytes(0, orig.data(), cond::kFull);
        const u32 ours = fight::move_hit_condition(port, att, def, kRecord, e2e_req);
        ctx.sample();
        not_last += ret != kHitEntries + 12 * (n - 1);
        ctx.expect_eq(ret, ours, [&] { return "entry"; });
        for (u32 k = 0; k < cond::kFull; k++)
            if (orig[k] != port[k]) {
                ctx.expect_eq(u64(orig[k]), u64(port[k]), [&] { return "ram @" + std::to_string(k); });
                break;
            }
    }
    ee.unhle(0x001A54A0);
    ee.unhle(0x0018A750);
    ctx.note("an earlier entry passed in " + std::to_string(not_last));
}

} // namespace t4r::diff
