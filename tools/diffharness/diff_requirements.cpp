// Differential tests for the command matcher, the requirement-list helpers and the transition
// list walk (src/fight/requirements.cpp, src/fight/transitions.cpp) against the originals at
// 0x19DD08, 0x1B4FC8, 0x1B4F38, 0x1B5058, 0x1A4460, 0x1A0448 and 0x1A04C0. Synthetic fighters,
// input histories and lists — no game data. Facts only (docs/specs/requirements.md).

#include "harness.h"

#include <vector>

#include "fight/requirements.h"
#include "fight/transitions.h"

namespace t4r::diff {

namespace {

constexpr u32 kWin = 0x20000;
constexpr u32 kFighter = 0x11000, kOther = 0x13000, kHeader = 0x14000;
constexpr u32 kEntries = 0x15000, kSubLists = 0x16000, kReqs = 0x18000, kSeqRows = 0x19000,
              kSeqSteps = 0x19400, kEffectLog = 0x10000;

// A direction word: mostly numpad one-hot bits (plus the "freshly entered" bit and the L1/R1
// bits 0x800..0x4000), sometimes anything below 0x8000.
u16 gen_dir(Rng& r) {
    if (r.chance(0.15))
        return 0;
    if (r.chance(0.15))
        return u16(r.range(0, 0x7FFF));
    u16 d = u16(1u << r.range(1, 9));
    if (r.chance(0.3))
        d |= u16(1u << r.range(1, 9));
    if (r.chance(0.3))
        d |= 0x400;
    if (r.chance(0.3))
        d |= u16(0x800u << r.range(0, 3));
    return d;
}

u16 gen_btn(Rng& r) {
    switch (r.range(0, 9)) {
    case 0: return 0;
    case 1: return u16(0x4000 + r.range(0, 4));
    case 2: return u16(r.range(0, 0xFFFF));
    default: {
        u16 b = u16(r.range(1, 0xF));
        if (r.chance(0.4)) b |= u16(r.range(0, 0xF) << 4);
        if (r.chance(0.2)) b |= u16(r.range(0, 0xF) << 8);
        if (r.chance(0.5)) b |= r.chance(0.5) ? 0x1000 : 0x2000;
        return b;
    }
    }
}

// One frame of fighter input: K (+0x6CA), D (+0x6CC), P (+0x6CE).
struct Frame {
    u16 k, d, p;
};

Frame gen_frame(Rng& r) {
    Frame f;
    f.k = r.chance(0.1) ? 0x4004 : u16(r.range(0, 0xFFF));
    if (r.chance(0.5)) {
        // Consistent buttons: pressed implies held, released = not held.
        u16 held = u16(r.range(0, 0xF)), pressed = u16(held & r.range(0, 0xF));
        f.k = u16(pressed | held << 4 | (~held & 0xF) << 8);
    }
    const u16 dirs[] = {0x20, 0x40, 0x10, 0x02, 0x04, 0x08, 0x80, 0x100, 0x200};
    f.d = dirs[r.range(0, 8)];
    if (r.chance(0.3)) f.d |= u16(0x800u << r.range(0, 3));
    if (r.chance(0.1)) f.d = u16(r.range(0, 0xFFFF));
    f.p = r.chance(0.5) ? 1 : f.d;
    if (r.chance(0.1)) f.p = u16(r.range(0, 0xFFFF));
    return f;
}

// Fighter input words and 256-frame history rings. History values favour neutral (0x20) and the
// dash directions so the dash counters are reached.
void gen_input(Ee& ee, Rng& r, u32 f) {
    Frame now = gen_frame(r);
    ee.w16(f + 0x6CA, now.k);
    ee.w16(f + 0x6CC, now.d);
    ee.w16(f + 0x6CE, now.p);
    ee.w32(f + 0x6D0, r.chance(0.2) ? 1u : u32(r.range(0, 3)));
    s32 idx = r.chance(0.1) ? s32(r.range(-3, 300)) : s32(r.range(0, 255));
    ee.w32(f + 0x6DC, u32(idx));
    const bool runs = r.chance(0.6);
    u16 run_val = 0x20;
    int run_left = 0;
    for (u32 i = 0; i < 256; i++) {
        Frame h = gen_frame(r);
        if (runs) {
            if (run_left-- <= 0) {
                const u16 v[] = {0x20, 0x40, 0x10, 0x20, 0x08};
                run_val = v[r.range(0, 4)];
                run_left = int(r.range(0, 12));
            }
            h.d = run_val;
            if (r.chance(0.05)) h.d |= 0x8000;
        }
        ee.w16(f + 0x6EA + 2 * i, h.k);
        ee.w16(f + 0x8EA + 2 * i, h.d);
        ee.w16(f + 0xAEA + 2 * i, h.p);
    }
}

// Command-sequence table at header+0x12C: rows {u16 W, u16 N, ptr steps}.
void gen_sequences(Ee& ee, Rng& r, u32 header, int rows) {
    ee.w32(header + 0x12C, kSeqRows);
    u32 steps = kSeqSteps;
    for (int i = 0; i < rows; i++) {
        const u32 n = u32(r.chance(0.05) ? 0 : r.range(1, 5));
        ee.w16(kSeqRows + 8 * i + 0, u16(r.chance(0.1) ? r.range(0, 2) : r.range(2, 30)));
        ee.w16(kSeqRows + 8 * i + 2, u16(n));
        ee.w32(kSeqRows + 8 * i + 4, steps + 4); // a step before the first is readable (n == 0)
        for (u32 s = 0; s <= n; s++) {
            ee.w16(steps + 4 * s, r.chance(0.15) ? u16(0) : r.chance(0.5) ? u16(0x20 << r.range(0, 1) >> r.range(0, 1)) : gen_dir(r));
            ee.w16(steps + 4 * s + 2, r.chance(0.4) ? 0 : gen_btn(r));
        }
        steps += 4 * (n + 1);
    }
}

void gen_entry(Ee& ee, Rng& r, u32 e, u16 dir_override = 0) {
    u16 dir = gen_dir(r);
    if (dir_override)
        dir = dir_override;
    else if (r.chance(0.2))
        dir = r.chance(0.5) ? u16(0x8001 + r.range(0, 1)) : u16(0x8005 + r.range(0, 5));
    ee.w16(e + 0, dir);
    ee.w16(e + 2, gen_btn(r));
    u32 flags = u32(r.range(0, 0xFFFFFFFF));
    if (r.chance(0.5)) flags &= 0x7FFFF;
    ee.w32(e + 0x0C, flags);
    ee.w8(e + 0x13, r.chance(0.15) ? u8(r.range(1, 255)) : 0);
}

bool req_pred(u16 id, u16 param) {
    if (id & 0x8000)
        return true;
    return (u32(id) * 31u + param) % 5u != 0;
}

// A requirement list: ids mixed from the latch ids, positional ids, effects and the rest.
void gen_reqs(Ee& ee, Rng& r, u32 at, int max_len) {
    const int n = int(r.range(0, max_len));
    for (int j = 0; j < n; j++) {
        u16 id;
        switch (r.range(0, 5)) {
        case 0: id = u16(0x5A + r.range(0, 2)); break;
        case 1: id = u16(0xEB + r.range(0, 0x1B)); break;
        case 2: id = u16(0x8000 | r.range(0, 0x7FFF)); break;
        case 3: id = u16(r.range(0x108, 0x7FFF)); break;
        default: id = u16(r.range(0, 0xEA)); break;
        }
        if (id == 0x107) id = 0x106;
        ee.w16(at + 4 * j, id);
        ee.w16(at + 4 * j + 2, u16(r.range(0, 0xFFFF)));
    }
    ee.w16(at + 4 * n, 0x107);
    ee.w16(at + 4 * n + 2, u16(r.range(0, 0xFFFF)));
}

// Stand-ins installed on both sides for the routines not ported yet.
bool req_cb(std::span<u8> ram, u32 req, u32, u32) { return req_pred(rd16(ram, req), rd16(ram, req + 2)); }

void effect_log(std::span<u8> ram, u32 req, u32 fighter, u32 phase) {
    const u32 n = rd32(ram, kEffectLog);
    if (n < 200)
        wr32(ram, kEffectLog + 4 + 4 * n, req ^ (phase << 31) ^ (fighter << 8));
    wr32(ram, kEffectLog, n + 1);
}

void install_stubs(Ee& ee) {
    ee.hle(
        0x001B5088,
        [](Ee& e) {
            const u32 r = u32(e.a(0));
            e.set_v0(req_pred(e.r16(r), e.r16(r + 2)) ? 1 : 0);
        },
        "req_eval");
    ee.hle(
        0x001C1240,
        [](Ee& e) {
            const u32 n = e.r32(kEffectLog);
            const u32 v = u32(e.a(0)) ^ (u32(e.a(2)) << 31) ^ (u32(e.a(1)) << 8);
            if (n < 200)
                e.w32(kEffectLog + 4 + 4 * n, v);
            e.w32(kEffectLog, n + 1);
        },
        "effect");
}

void remove_stubs(Ee& ee) {
    ee.unhle(0x001B5088);
    ee.unhle(0x001C1240);
}

std::vector<u8> snapshot(Ee& ee) {
    std::vector<u8> v(kWin);
    ee.read_bytes(0, v.data(), kWin);
    return v;
}

bool compare(DiffContext& ctx, const std::vector<u8>& orig, const std::vector<u8>& port) {
    for (u32 b = 0; b < kWin; b++)
        if (orig[b] != port[b]) {
            ctx.expect_eq(u64(orig[b]), u64(port[b]), [&] { return "ram byte @" + std::to_string(b); });
            return false;
        }
    return true;
}

} // namespace

DIFF_TEST(fight_command_match, "fn_0019DD08 vs t4r::fight::command_match") {
    ctx.iterations = std::max(ctx.iterations, 4000);
    int matched = 0, kinds[4] = {0, 0, 0, 0}, hits[4] = {0, 0, 0, 0};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        gen_input(ee, ctx.rng, kFighter);
        ee.w32(kFighter + 0x58, kHeader);
        gen_sequences(ee, ctx.rng, kHeader, 6);
        const u32 e = kEntries;
        u16 dir = 0;
        const int kind = int(ctx.rng.range(0, 3));
        if (kind == 1) dir = u16(0x8001 + ctx.rng.range(0, 1));
        if (kind == 2) dir = u16(0x8005 + ctx.rng.range(0, 5));
        if (kind == 3) dir = u16(0x8000 + ctx.rng.range(0, 4));
        gen_entry(ee, ctx.rng, e, dir);
        if (kind == 0 && ctx.rng.chance(0.5)) {
            // Build an entry that the current frame can match.
            ee.w16(e, ctx.rng.chance(0.5) ? 0 : u16(ee.r16(kFighter + 0x6CC) & 0x3FF));
            ee.w8(e + 0x13, 0);
        }
        if (kind == 1 || kind == 2)
            ee.w8(e + 0x13, 0);
        if (kind == 1 && ctx.rng.chance(0.6)) {
            // A dash-shaped history: back from the previous frame, n neutral frames, then f
            // frames of the dash direction, then something else (counts around the limit).
            const u16 want = ee.r16(e) == 0x8001 ? 0x40 : 0x10;
            ee.w16(kFighter + 0x6CE, want);
            s32 i = s32(ctx.rng.range(0, 255));
            ee.w32(kFighter + 0x6DC, u32(i));
            auto back = [](s32 x) { return x < 1 ? 255 : x - 1; };
            i = back(back(i));
            const int n = int(ctx.rng.range(1, 14)), f = int(ctx.rng.range(1, 14));
            for (int j = 0; j < n; j++, i = back(i))
                ee.w16(kFighter + 0x8EA + 2 * u32(i), 0x20);
            for (int j = 0; j < f; j++, i = back(i))
                ee.w16(kFighter + 0x8EA + 2 * u32(i), want);
            ee.w16(kFighter + 0x8EA + 2 * u32(i), ctx.rng.chance(0.5) ? 0x20 : 0x08);
        }
        kinds[kind]++;
        const auto base = snapshot(ee);
        const u64 orig = ee.call(0x0019DD08, {Arg::integer(kFighter), Arg::integer(e)}).v0.lo;
        const auto orig_img = snapshot(ee);
        std::vector<u8> port = base;
        const u32 ours = fight::command_match(port, kFighter, e);
        matched += orig != 0;
        hits[kind] += orig != 0;
        ctx.expect_eq(orig, ours, [&] {
            return "dir=" + std::to_string(ee.r16(e)) + " btn=" + std::to_string(ee.r16(e + 2));
        });
        compare(ctx, orig_img, port);
    }
    ctx.note("matched " + std::to_string(matched) + " of " + std::to_string(ctx.iterations) +
             " (single/dash/sequence/sentinel " + std::to_string(kinds[0]) + "/" +
             std::to_string(kinds[1]) + "/" + std::to_string(kinds[2]) + "/" +
             std::to_string(kinds[3]) + "), hits " + std::to_string(hits[0]) + "/" +
             std::to_string(hits[1]) + "/" + std::to_string(hits[2]) + "/" + std::to_string(hits[3]));
}

DIFF_TEST(fight_req_list_helpers, "fn_001B4FC8/1B4F38/1B5058/1A4460 vs t4r::fight::req_list_*") {
    install_stubs(ctx.ee);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 e = kEntries;
        gen_reqs(ee, ctx.rng, kReqs, 8);
        ee.w32(e + 4, kReqs);
        for (u32 i = 0; i < 17; i++)
            ee.w16(kFighter + 0x1A2 + 2 * i, u16(ctx.rng.range(0, 0xFFFF)));
        const u16 id = ctx.rng.chance(0.7) ? ee.r16(kReqs + 4 * u32(ctx.rng.range(0, 3)))
                                           : u16(ctx.rng.range(0, 0xFFFF));
        const auto base = snapshot(ee);
        std::vector<u8> port = base;
        ctx.expect_eq(ee.call(0x001B4FC8, {Arg::integer(e), Arg::integer(id)}).v0.lo,
                      fight::req_list_has(port, e, id), [&] { return "has"; });
        ctx.expect_eq(ee.call(0x001B4F38, {Arg::integer(0), Arg::integer(0), Arg::integer(e)}).v0.lo,
                      fight::req_list_positional(port, e), [&] { return "positional"; });
        ctx.expect_eq(
            ee.call(0x001A4460, {Arg::integer(e), Arg::integer(kFighter), Arg::integer(kOther)}).v0.lo,
            fight::req_list_all(port, e, kFighter, kOther, req_cb), [&] { return "all"; });
        ee.call(0x001B5058, {Arg::integer(kFighter)});
        fight::req_class_cache_clear(port, kFighter);
        compare(ctx, snapshot(ee), port);
    }
    remove_stubs(ctx.ee);
}

DIFF_TEST(fight_transition_walk, "fn_001A04C0 vs t4r::fight::transition_walk") {
    install_stubs(ctx.ee);
    const fight::TransitionHooks hooks{req_cb, effect_log};
    int fired = 0, ends = 0, effects = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        gen_input(ee, r, kFighter);
        ee.w32(kFighter + 0x58, kHeader);
        ee.w16(kFighter + 0x2D0, r.chance(0.5) ? 0 : u16(r.range(1, 0xFFFF)));
        gen_sequences(ee, r, kHeader, 6);
        ee.w32(0x2A8BF8, r.chance(0.4) ? 7u : u32(r.range(0, 12)));
        ee.w32(0x3577D8, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x3577DC, u32(r.range(0, 0xFFFFFFFF)));
        const s32 frame = s32(r.chance(0.1) ? r.range(-5, 300) : r.range(1, 40));
        u32 req_at = kReqs;
        auto entry = [&](u32 e) {
            gen_entry(ee, r, e);
            if (r.chance(0.3)) ee.w16(e + 2, 0);
            if (r.chance(0.3)) ee.w8(e + 0x13, 1);
            s32 a = s32(r.range(0, 45)), b = s32(r.range(0, 45));
            if (r.chance(0.5)) a = std::max(0, frame - s32(r.range(0, 3))), b = frame + s32(r.range(0, 3));
            ee.w8(e + 0x10, u8(std::min(a, b)));
            ee.w8(e + 0x11, r.chance(0.2) ? 255 : u8(std::max(a, b)));
            ee.w8(e + 0x12, u8(r.range(0, 255)));
            ee.w16(e + 8, u16(r.range(0, 0xFFFF)));
            gen_reqs(ee, r, req_at, 4);
            ee.w32(e + 4, req_at);
            req_at += 0x40;
            u32 fl = ee.r32(e + 0x0C);
            switch (r.range(0, 5)) {
            case 0: fl = (fl & ~0x3C00u) | 0x2400; break;
            case 1: fl = (fl & ~0x3Fu) | 0x10; break;
            case 2: fl = 0x3FFF; break;
            default: break;
            }
            ee.w32(e + 0x0C, fl);
        };
        // Sub-lists: contiguous, each ended by 0x8004; a 0x8000 entry closes the region so a
        // 0x3FFF skip that starts inside a sub-list stops.
        const u32 nsub = u32(r.range(1, 4));
        ee.w32(kHeader + 0x10C, kSubLists);
        u32 s = kSubLists;
        std::vector<u32> sub_start;
        for (u32 i = 0; i < nsub; i++) {
            sub_start.push_back(s);
            const u32 n = u32(r.range(0, 4));
            for (u32 j = 0; j < n; j++, s += 0x14)
                entry(s);
            ee.w16(s, 0x8004);
            s += 0x14;
        }
        ee.w16(s, 0x8000);
        ee.w32(s + 0x0C, u32(r.range(0, 0xFFFFFFFF)));
        // Main list.
        const u32 n = u32(r.range(0, 7));
        u32 e = kEntries;
        for (u32 j = 0; j < n; j++, e += 0x14) {
            if (r.chance(0.25)) {
                ee.w16(e, 0x8003);
                const u32 k = u32(r.range(0, nsub - 1));
                ee.w16(e + 8, u16((sub_start[k] - kSubLists) / 0x14));
            } else {
                entry(e);
            }
        }
        ee.w16(e, 0x8000);
        ee.w32(e + 0x0C, r.chance(0.3) ? 0x3FFFu : u32(r.range(0, 0xFFFFFFFF)));
        const auto base = snapshot(ee);
        // The port also needs the globals and the game mode: give it a full-size image.
        std::vector<u8> full(0x358000);
        ee.read_bytes(0, full.data(), 0x358000);
        const u64 orig = ee.call(0x001A04C0, {Arg::integer(kEntries), Arg::integer(u64(s64(frame))),
                                              Arg::integer(kFighter), Arg::integer(kOther)})
                             .v0.lo;
        const auto orig_img = snapshot(ee);
        const u32 g8 = ee.r32(0x3577D8), gc = ee.r32(0x3577DC);
        std::vector<u8> port = base;
        const u32 ours = fight::transition_walk(full, kEntries, frame, kFighter, kOther, hooks);
        std::copy(full.begin(), full.begin() + kWin, port.begin());
        fired += ee.r16(u32(orig)) != 0x8000;
        ends += ee.r16(u32(orig)) == 0x8000;
        effects += ee.r32(kEffectLog) != 0;
        ctx.expect_eq(orig, ours, [&] { return "returned entry"; });
        ctx.expect_eq(g8, rd32(full, 0x3577D8), [&] { return "0x3577D8"; });
        ctx.expect_eq(gc, rd32(full, 0x3577DC), [&] { return "0x3577DC"; });
        compare(ctx, orig_img, port);
    }
    remove_stubs(ctx.ee);
    ctx.note("fired " + std::to_string(fired) + ", end " + std::to_string(ends) + ", with effects " +
             std::to_string(effects));
}

// The world of the queue tests: fighter f = kFighter with input, own/context headers, records and
// two transition lists (current record, follow-up), the opponent kOther with its header.
constexpr u32 kHeadA = 0x14000, kHeadB = 0x14400, kHeadO = 0x14800;
constexpr u32 kRecA = 0x1C000, kRecB = 0x1C800, kRecO = 0x1D000, kList2 = 0x15800;

void build_world(Ee& ee, Rng& r) {
    auto flt = [&] { return u32(r.range(0, 0xFFFFFFFF)); };
    const u32 f = kFighter, o = kOther;
    gen_input(ee, r, f);
    ee.w32(0x2A8BF8, r.chance(0.3) ? 7u : r.chance(0.3) ? 9u : u32(r.range(0, 12)));
    ee.w32(0x357D38, u32(r.chance(0.3) ? 4 : r.range(0, 20)));
    // Moveset headers: own (A), context (A or B), the opponent's (O).
    const bool same = r.chance(0.5);
    const u32 heads[3] = {kHeadA, kHeadB, kHeadO}, recs[3] = {kRecA, kRecB, kRecO};
    for (int h = 0; h < 3; h++) {
        ee.w32(heads[h] + 0x10C, kSubLists);
        ee.w32(heads[h] + 0x12C, kSeqRows);
        ee.w32(heads[h] + 0x11C, recs[h]);
        ee.w32(heads[h] + 0x120, u32(r.range(8, 24)));
        ee.w32(heads[h] + 0x168, 0); // the pose evaluator returns at once
        for (u32 i = 0; i < 16; i++)
            ee.w32(heads[h] + 0x14 + 4 * i, u32(r.range(0, 23)));
        for (u32 b = 0x98; b < 0xD8; b += 2)
            ee.w16(heads[h] + b, u16(r.range(0, 0xFFFF)));
        // Records: random fields, transition lists pointing at the two generated lists.
        for (u32 i = 0; i < 24; i++) {
            const u32 rec = recs[h] + 0x34 * i;
            for (u32 b = 0; b < 0x34; b += 4)
                ee.w32(rec + b, flt());
            ee.w32(rec + 0x0C, r.chance(0.5) ? kList2 : kEntries);
            ee.w16(rec + 0x12, u16(r.chance(0.3) ? 0 : r.range(-0x8000, 0x7FFF)));
            ee.w8(rec + 0x1C, u8(r.range(1, 45)));
        }
    }
    gen_sequences(ee, r, kHeadA, 6);
    ee.w32(f + 0x54, kHeadA);
    ee.w32(f + 0xB8, same ? kHeadA : kHeadB);
    ee.w32(o + 0x54, kHeadO);
    ee.w32(o + 0xB8, kHeadO);
    ee.w32(f + 0x60, o);
    ee.w32(f + 0x68, o);
    const u32 cur = kRecA + 0x34 * u32(r.range(0, 7));
    ee.w32(f + 0xC0, cur);
    ee.w32(cur + 0x0C, kEntries);
    // Fighter state.
    ee.w32(f + 0x4C, r.chance(0.7) ? 0u : u32(r.range(1, 9)));
    ee.w32(f + 0x334, r.chance(0.1) ? flt() : 0u);
    ee.w32(f + 0x334, 0);
    ee.w16(f + 0x2D0, u16(r.chance(0.1) ? r.range(0x1A, 0x40) : r.chance(0.5) ? 0 : r.range(1, 0x19)));
    const s32 frame = s32(r.range(1, 45));
    ee.w16(f + 0x94, u16(frame));
    const s16 hs[] = {1, 1, -1, 0, 2};
    ee.w16(f + 0x14A, u16(r.chance(0.9) ? hs[r.range(0, 4)] : s16(r.range(-0x8000, 0x7FFF))));
    ee.w16(f + 0x7E, u16(r.range(0, 0xFFFF)));
    ee.wf(f + 0x20, r.uniform(-3.3f, 3.3f));
    ee.w8(f + 0x18C, u8(r.range(0, 7)));
    ee.w8(f + 0x19D, u8(r.range(0, 2)));
    ee.w32(f + 0x20C, flt());
    for (u32 x : {f, o})
        for (u32 off : {0xE00u, 0xE08u})
            ee.wf(x + off, r.uniform(-3000.0f, 3000.0f));
    // Lists: the current record's list and the follow-up list (sub-lists shared).
    const u32 nsub = u32(r.range(1, 3));
    u32 req_at = kReqs;
    auto entry = [&](u32 e) {
        gen_entry(ee, r, e);
        if (r.chance(0.3)) ee.w16(e + 2, 0);
        if (r.chance(0.3)) ee.w8(e + 0x13, 1);
        s32 a = s32(r.range(0, 45)), b = s32(r.range(0, 45));
        if (r.chance(0.5)) a = std::max(0, frame - s32(r.range(0, 3))), b = frame + s32(r.range(0, 3));
        ee.w8(e + 0x10, u8(std::min(a, b)));
        ee.w8(e + 0x11, r.chance(0.2) ? 255 : u8(std::max(a, b)));
        ee.w8(e + 0x12, u8(r.chance(0.2) ? 255 : r.range(0, 60)));
        ee.w16(e + 8, u16(r.chance(0.3) ? 0x8000 | r.range(0, 15) : r.range(0, 23)));
        gen_reqs(ee, r, req_at, 3);
        ee.w32(e + 4, req_at);
        req_at += 0x40;
    };
    ee.w32(kHeadA + 0x10C, kSubLists);
    u32 s = kSubLists;
    std::vector<u32> sub_start;
    for (u32 i = 0; i < nsub; i++) {
        sub_start.push_back(s);
        for (u32 j = u32(r.range(0, 3)); j > 0; j--, s += 0x14)
            entry(s);
        ee.w16(s, 0x8004);
        s += 0x14;
    }
    ee.w16(s, 0x8000);
    for (u32 head : {kHeadB, kHeadO})
        ee.w32(head + 0x10C, kSubLists);
    for (u32 list : {kEntries, kList2}) {
        u32 e = list;
        for (u32 j = u32(r.range(0, 3)); j > 0; j--, e += 0x14) {
            if (r.chance(0.2)) {
                ee.w16(e, 0x8003);
                ee.w16(e + 8, u16((sub_start[r.range(0, nsub - 1)] - kSubLists) / 0x14));
            } else {
                entry(e);
                if (list == kList2 && r.chance(0.7))
                    ee.w8(e + 0x10, u8(r.range(0, 1))), ee.w8(e + 0x11, u8(r.range(1, 255)));
            }
        }
        // The end entry: a window near the current frame, a target in reach.
        entry(e);
        ee.w16(e, 0x8000);
        const s32 st = frame + s32(r.range(-7, 3));
        ee.w8(e + 0x10, u8(std::max(0, st)));
        ee.w8(e + 0x11, u8(r.chance(0.3) ? 255 : std::max(0, st + s32(r.range(0, 6)))));
        u32 fl = ee.r32(e + 0x0C);
        if (r.chance(0.4)) fl = (fl & ~0x3C00u) | (r.chance(0.5) ? 0x800u : 0x400u);
        ee.w32(e + 0x0C, fl & ~0x3FFFu ? fl : fl | 0x4000); // not 0x3FFF exactly
    }
}

DIFF_TEST(fight_transition_queue, "fn_001A1BF8 vs t4r::fight::transition_queue") {
    install_stubs(ctx.ee);
    const fight::TransitionHooks hooks{req_cb, effect_log};
    constexpr u32 kFull = 0x358000;
    int kinds[5] = {0, 0, 0, 0, 0}, looks = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        build_world(ee, r);
        const u32 f = kFighter, o = kOther;
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x001A1BF8, {Arg::integer(f), Arg::integer(o)});
        std::vector<u8> orig(kFull);
        ee.read_bytes(0, orig.data(), kFull);
        std::vector<u8> port = base;
        fight::transition_queue(port, f, o, hooks);
        kinds[std::min<u32>(4, ee.r8(f + 0x178) * (ee.r32(f + 0x334) != 0))]++;
        looks += ee.r8(f + 0x279) != 0;
        ctx.sample();
        for (u32 b = 0; b < kFull; b++)
            if (orig[b] != port[b]) {
                ctx.expect_eq(u64(orig[b]), u64(port[b]), [&] { return "ram byte @" + std::to_string(b); });
                break;
            }
    }
    remove_stubs(ctx.ee);
    ctx.note("queued kind 0/1/2/3/4: " + std::to_string(kinds[0]) + "/" + std::to_string(kinds[1]) + "/" +
             std::to_string(kinds[2]) + "/" + std::to_string(kinds[3]) + "/" + std::to_string(kinds[4]) +
             ", look-aheads " + std::to_string(looks));
}

DIFF_TEST(fight_transition_step, "fn_001A6348 vs t4r::fight::transition_step") {
    install_stubs(ctx.ee);
    const fight::TransitionHooks hooks{req_cb, effect_log};
    constexpr u32 kFull = 0x358000, kRoster = 0x30000, kAttackerSlot = 0x1E000, kBlock = 0x1E200;
    int hits = 0, demo = 0, queued = 0, throws = 0, whiffs = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        build_world(ee, r);
        const u32 f = kFighter, o = kOther;
        auto flt = [&] { return u32(r.range(0, 0xFFFFFFFF)); };
        const bool in_demo = r.chance(0.5);
        if (in_demo) {
            ee.w32(0x2A8BF8, 9);
            ee.w32(0x357D38, 4);
        }
        // P0 / P1 and the roster (contiguous fighters from fighter_at(0)).
        const bool swap = r.chance(0.3);
        ee.w32(0x2A9420, swap ? o : f);
        ee.w32(0x2A9424, swap ? f : o);
        ee.w32(0x2A9428, kRoster);
        const u32 count = u32(r.range(0, 3));
        ee.w32(0x3560E0, count);
        auto fighter_like = [&](u32 x) {
            ee.w32(x + 0x54, kHeadO);
            ee.w32(x + 0xB8, kHeadO);
            ee.w32(x + 0x5C, r.chance(0.5) ? kHeadO : kHeadA);
            ee.w32(x + 0x60, f);
            ee.w32(x + 0x4C, r.chance(0.6) ? 6u : u32(r.range(0, 9)));
            ee.w32(x + 0x6BC, r.chance(0.2) ? 0u : u32(r.range(-5, 165)));
            ee.w8(x + 0x19B, u8(r.chance(0.5) ? 0 : 1));
            ee.w8(x + 0x19D, u8(r.range(0, 1)));
            ee.w8(x + 0x180, u8(r.range(0, 3)));
            ee.w32(x + 0x140, flt());
            for (u32 off : {0xE00u, 0xE08u})
                ee.wf(x + off, r.uniform(-3000.0f, 3000.0f));
        };
        for (u32 k = 0; k < 3; k++)
            fighter_like(kRoster + 0xF20 * k);
        fighter_like(o);
        ee.w32(o + 0x60, f);
        // The fighter.
        ee.w8(f + 0x26C, u8(r.range(0, 3)));
        ee.w8(f + 0x254, u8(r.chance(0.5) ? 1 : 0));
        ee.w8(f + 0x255, u8(r.chance(0.3) ? 1 : 0));
        const u32 attacker = r.chance(0.7) ? o : kRoster + 0xF20 * u32(r.range(0, 2));
        ee.w32(f + 0x5A4, kAttackerSlot);
        ee.w32(kAttackerSlot, attacker);
        ee.w8(f + 0x261, u8(r.chance(0.7) ? 0 : 1));
        ee.w32(f + 0xC8, flt());
        ee.w16(f + 0x14C, u16(r.chance(0.5) ? 0 : r.range(-3, 3)));
        ee.w8(f + 0x180, u8(r.chance(0.6) ? 1 : r.range(0, 2)));
        ee.w8(f + 0x19D, u8(r.range(0, 2)));
        ee.w16(f + 0x3E, u16(r.range(0, 1)));
        ee.w32(f + 0x68, r.chance(0.5) ? o : kRoster);
        ee.w32(f + 0x6BC, r.chance(0.4) ? 0u : u32(r.range(-5, 165)));
        ee.w8(f + 0x257, u8(r.chance(0.5) ? 1 : 0));
        ee.w16(f + 0x328, u16(r.chance(0.3) ? 0x8000 | r.range(0, 15) : r.range(0, 23)));
        ee.w16(f + 0x324, u16(r.chance(0.2) ? 0x1800 | r.range(0, 0x3FF) : r.range(0, 0xFFFF)));
        // Records the KO tail can turn into the whiff.
        for (u32 rb : {kRecA, kRecB, kRecO})
            for (u32 i = 0; i < 24; i++) {
                const u32 rec = rb + 0x34 * i;
                if (r.chance(0.5)) ee.w32(rec + 0x28, ee.r32(rec + 0x28) & ~0x800u);
                if (r.chance(0.3)) ee.w16(rec + 0x10, u16(0x8001 + r.range(0, 1)));
                if (r.chance(0.3)) ee.w32(rec + 0x04, ee.r32(rec + 0x04) & ~4u), ee.w8(rec + 0x1D, 0);
            }
        // The reaction block of the picker: move ids in reach.
        ee.w32(f + 0x338, kBlock);
        for (u32 b = 0; b < 0x50; b += 4)
            ee.w32(kBlock + b, flt());
        for (u32 b = 0x34; b < 0x50; b += 2)
            ee.w16(kBlock + b, u16(r.chance(0.3) ? 0x8000 | r.range(0, 15) : r.range(0, 23)));

        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x001A6348, {Arg::integer(f)});
        std::vector<u8> orig(kFull);
        ee.read_bytes(0, orig.data(), kFull);
        std::vector<u8> port = base;
        fight::transition_step(port, f, hooks);
        hits += ee.r8(f + 0x254) != 0;
        demo += in_demo;
        queued += ee.r32(f + 0x334) != 0;
        throws += (ee.r16(f + 0x324) & 0x3C00) == 0x1800;
        whiffs += ee.r16(f + 0x328) == 0x8019;
        ctx.sample();
        for (u32 b = 0; b < kFull; b++)
            if (orig[b] != port[b]) {
                ctx.expect_eq(u64(orig[b]), u64(port[b]), [&] { return "ram byte @" + std::to_string(b); });
                break;
            }
    }
    remove_stubs(ctx.ee);
    ctx.note("hit " + std::to_string(hits) + ", demo " + std::to_string(demo) + ", queued " +
             std::to_string(queued) + ", throw-linked " + std::to_string(throws) + ", whiff " +
             std::to_string(whiffs));
}

DIFF_TEST(fight_transition_phase, "fn_001A67B0/1A6918 vs t4r::fight::transition_phase(_roster)") {
    install_stubs(ctx.ee);
    const fight::TransitionHooks hooks{req_cb, effect_log};
    constexpr u32 kFull = 0x358000, kRoster = 0x30000;
    int special = 0, queued = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        build_world(ee, r);
        const u32 f = kFighter, o = kOther;
        ee.w32(0x2A9420, f);
        ee.w32(0x2A9424, o);
        ee.w32(0x2A9428, kRoster);
        const u32 count = u32(r.range(0, 3));
        ee.w32(0x3560E0, count);
        ee.w32(0x35601C, u32(r.range(0, 0xFFFF)));
        const bool sp = r.chance(0.2);
        special += sp;
        ee.w32(0x2DFBBC, sp ? (r.chance(0.5) ? 0x2DFC44u : 0x2DFC84u) : u32(r.range(0, 0xFFFFFFFF)));
        // The other fighters: headers, a current record, a frame, the opponent link.
        auto fighter_like = [&](u32 x, u32 opp) {
            ee.w32(x + 0x54, kHeadO);
            ee.w32(x + 0xB8, r.chance(0.5) ? kHeadO : kHeadA);
            ee.w32(x + 0x5C, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(x + 0x60, opp);
            ee.w32(x + 0x68, opp);
            ee.w32(x + 0xC0, kRecO + 0x34 * u32(r.range(0, 7)));
            ee.w16(x + 0x94, u16(r.range(1, 45)));
            ee.w16(x + 0x96, u16(r.range(0, 0xFFFF)));
            ee.w16(x + 0x14A, u16(r.chance(0.8) ? 1 : r.range(-1, 0)));
            ee.w32(x + 0x6BC, u32(r.range(0, 165)));
            for (u32 off : {0xE00u, 0xE08u})
                ee.wf(x + off, r.uniform(-3000.0f, 3000.0f));
        };
        fighter_like(o, f);
        for (u32 k = 0; k < 3; k++)
            fighter_like(kRoster + 0xF20 * k, r.chance(0.5) ? f : o);
        ee.w32(f + 0x5C, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(f + 0x6BC, u32(r.range(0, 165)));
        const bool roster_only = r.chance(0.3);
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        ee.call(roster_only ? 0x001A6918 : 0x001A67B0, {});
        std::vector<u8> orig(kFull);
        ee.read_bytes(0, orig.data(), kFull);
        std::vector<u8> port = base;
        if (roster_only)
            fight::transition_phase_roster(port, hooks);
        else
            fight::transition_phase(port, hooks);
        for (u32 x : {f, o, kRoster, kRoster + 0xF20, kRoster + 0x1E40})
            queued += ee.r32(x + 0x334) != 0;
        ctx.sample();
        for (u32 b = 0; b < kFull; b++)
            if (orig[b] != port[b]) {
                ctx.expect_eq(u64(orig[b]), u64(port[b]), [&] { return "ram byte @" + std::to_string(b); });
                break;
            }
    }
    remove_stubs(ctx.ee);
    ctx.note("special mode " + std::to_string(special) + ", fighters queued " + std::to_string(queued));
}

} // namespace t4r::diff
