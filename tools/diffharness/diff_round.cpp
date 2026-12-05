// Differential tests for the round flow (src/fight/round.cpp) against the original's round state
// machine 0x1BE1D0 and its round-end routines. Synthetic fighters and globals, no game data except
// the program's own tables read from RAM. Facts only (docs/specs/round_flow.md).
//
// The calls outside the ported part (sound, announcer, camera, the game-flow actions 0x198DD0, the
// state handlers not ported yet, 0x1BC090 and 0x1EB758) are identical logging stand-ins on both
// sides. RAM below 0x400000 is compared (the HUD flags of 0x1F0F50 are at 0x392E70).

#include "harness.h"

#include <map>
#include <stdexcept>
#include <vector>

#include "fight/round.h"

namespace t4r::diff {

namespace {

constexpr u32 kSpan = 0x400000;
constexpr u32 kA = 0x20000;
constexpr u32 kLog = 0x10400;
constexpr u32 kG = 0x2A8BF8;

// The outside callees and how many integer arguments each takes (0x1EFD20 also takes $f12, logged
// as a seventh argument).
const std::map<u32, u32> kOutside = {
    {0x2248A0, 3}, {0x224A48, 4}, {0x222FE8, 5}, {0x198DD0, 1}, {0x1BC090, 0}, {0x1EB758, 0},
    {0x1BD038, 2}, {0x1BD3F0, 2}, {0x1BD7B0, 2}, {0x1BDAD8, 2}, {0x1BDB80, 2}, {0x1BDD78, 2},
    {0x1BDDB0, 2}, {0x1BDE40, 2}, {0x1BE018, 2}, {0x1BE060, 2}, {0x1BE100, 2}, {0x1BD968, 2},
    {0x1BD900, 2}, {0x1BD948, 2}, {0x224B78, 0}, {0x222F80, 3}, {0x233328, 0}, {0x202930, 0},
    {0x22A030, 1}, {0x250C78, 4}, {0x1E0578, 1}, {0x2A2A00, 3}, {0x22B330, 1}, {0x1EFD20, 6},
    {0x199C78, 1}, {0x2684F0, 2}, {0x1BB7B0, 0}, {0x2694B0, 2}, {0x19B490, 1}, {0x1E8E28, 1},
    {0x1E8A48, 1}, {0x1E9970, 1},
};

// Log record: addr, then up to seven arguments. Up to 12 records after a count word. Arguments that
// point into the original's stack are logged as kRoundStackBuffer.
u32 log_call(std::span<u8> ram, u32 addr, const u32* args, u32 n) {
    const u32 k = rd32(ram, kLog);
    if (k < 12) {
        const u32 e = kLog + 4 + 0x20 * k;
        wr32(ram, e, addr);
        for (u32 i = 0; i < 7; i++) {
            u32 v = i < n ? args[i] : 0;
            if (v >= 0x1F00000 && v < 0x2000000)
                v = fight::kRoundStackBuffer;
            wr32(ram, e + 4 + 4 * i, v);
        }
    }
    wr32(ram, kLog, k + 1);
    return 0;
}

const fight::RoundHooks kStubs{log_call};

void install(Ee& ee) {
    for (auto [addr, n] : kOutside) {
        ee.hle(
            addr,
            [addr = addr, n = n](Ee& e) {
                u32 a[7];
                for (u32 i = 0; i < n; i++)
                    a[i] = e.g32(4 + int(i));
                u32 m = n;
                if (addr == 0x1EFD20)
                    a[m++] = u32(e.fpr[12]);
                log_call(std::span<u8>(e.host_ptr(0, kSpan), kSpan), addr, a, m);
                e.set_v0(0);
            },
            "round_outside");
    }
}

void uninstall(Ee& ee) {
    for (auto [addr, n] : kOutside)
        ee.unhle(addr);
}

u32 rnd(Rng& r) { return u32(r.range(0, 0xFFFFFFFF)); }

u32 pick(Rng& r, std::initializer_list<u32> v) { return *(v.begin() + r.range(0, s64(v.size()) - 1)); }

void gen_fighter(Ee& ee, Rng& r, u32 f) {
    const s32 max = r.chance(0.02) ? 0 : s32(r.chance(0.7) ? 180 : r.range(1, 400));
    s32 h = s32(r.range(0, max));
    if (r.chance(0.3))
        h = 0;
    else if (r.chance(0.2))
        h = max;
    else if (r.chance(0.1))
        h = s32(r.range(-20, 3));
    ee.w32(f + 0x6BC, u32(h));
    ee.w32(f + 0x6C0, u32(max));
    ee.w32(f + 0x6C4, rnd(r));
    ee.w16(f + 0x6C8, u16(r.chance(0.5) ? r.range(0, 5) : r.chance(0.5) ? 100 : r.range(0, 0xFFFF)));
    ee.w16(f + 0x8E, u16(r.chance(0.9) ? r.range(0, 4) : r.range(-2, 0xFFFF)));
    ee.w16(f + 0x90, u16(rnd(r)));
    ee.w16(f + 0x3C, u16(r.range(0, 3)));
    ee.w16(f + 0x3E, u16(r.range(0, 2)));
    ee.w8(f + 0x19D, u8(r.chance(0.8) ? r.range(0, 1) : r.range(0, 3)));
    ee.w8(f + 0x272, u8(r.chance(0.8) ? 0 : r.range(1, 255)));
    ee.w16(f + 0x42, u16(r.chance(0.3) ? 0xE : r.range(0, 0x20)));
    ee.w32(f + 0x4C, r.chance(0.7) ? 0u : u32(r.range(1, 3)));
    ee.w8(f + 0x19B, u8(rnd(r)));
    ee.w32(f + 0x6D0, rnd(r));
    const u32 rec = 0x30000 + 0x40 * u32(r.range(0, 7));
    ee.w32(f + 0xC0, rec);
    ee.w8(rec + 0x1C, u8(r.range(0, 40)));
    ee.w16(f + 0x94, u16(r.chance(0.3) ? s32(ee.r8(rec + 0x1C)) - 1 : r.range(-2, 40)));
}

void gen_world(Ee& ee, Rng& r, u32& a, u32& b) {
    gen_fighter(ee, r, kA);
    gen_fighter(ee, r, kA + 0xF20);
    if (r.chance(0.6)) {
        const s32 h = s32(ee.r32(kA + 0x6BC));
        ee.w32(kA + 0xF20 + 0x6BC, u32(r.chance(0.5) ? h : h + s32(r.range(-2, 2))));
        if (r.chance(0.5))
            ee.w16(kA + 0xF20 + 0x6C8, ee.r16(kA + 0x6C8));
        ee.w32(kA + 0xF20 + 0x6C0, ee.r32(kA + 0x6C0));
    }
    const bool swap = r.chance(0.15);
    a = swap ? kA + 0xF20 : kA;
    b = swap ? kA : kA + 0xF20;
    ee.w32(0x2A9420, a);
    ee.w32(0x2A9424, b);
    ee.w32(kG, pick(r, {0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12}));
    ee.w8(kG + 0x08, u8(r.range(0, 1)));
    for (u32 o : {0x14u, 0x15u, 0x16u})
        ee.w8(kG + o, u8(r.range(0, 1)));
    ee.w8(kG + 0x27, u8(r.range(0, 3)));
    ee.w8(kG + 0x28, u8(r.range(0, 4)));
    ee.w8(kG + 0x29, u8(r.range(0, 1)));
    for (u32 o : {0x2Cu, 0x2Du, 0x2Eu})
        ee.w8(kG + o, u8(r.chance(0.9) ? r.range(0, 2) : rnd(r)));
    ee.w32(kG + 0x30, u32(r.range(0, 9)));
    ee.w32(kG + 0x38, r.chance(0.3)   ? pick(r, {299, 300, 599, 600, 899, 900, 1199, 1200, 1499, 1500, 1799, 1800,
                                                0x833, 0x834})
                      : r.chance(0.7) ? u32(r.range(0, 2400))
                                      : rnd(r));
    const u32 st = r.chance(0.6) ? pick(r, {0, 1, 2, 3, 4, 5, 6, 7, 8, 0x16, 0x17, 0x19, 0x1A}) : u32(r.range(0, 0x22));
    ee.w32(fight::kRoundPending, st);
    ee.w32(fight::kRoundState, rnd(r));
    ee.w32(fight::kRoundTimer, u32(r.chance(0.6) ? r.range(-2, 3) : r.range(-100, 4000)));
    ee.w32(0x356100, r.chance(0.5) ? pick(r, {1, 2, 3, 0x6D, 0x6E, 0x77, 0x78, 0x79}) : u32(r.range(-5, 300)));
    ee.w32(0x35606C, r.chance(0.3)   ? u32(r.range(0x705, 0x70A))
                     : r.chance(0.6) ? pick(r, {0, 1, 2, 7, 8, 0x6F, 0x70, 0x77, 0x78, 0x96, 0x97, 0x98})
                                     : u32(r.range(0, 300)));
    ee.w32(0x2AC868, r.chance(0.8) ? 0u : 1u);
    ee.w32(0x357D84, r.chance(0.8) ? 1u : 0u);
    ee.w32(0x357D88, r.chance(0.8) ? 1u : 0u);
    for (u32 a : {0x356028u, 0x35602Cu, 0x356054u})
        ee.w32(a, r.chance(0.5) ? 0u : r.chance(0.5) ? pick(r, {0x800, 0x100, 0x80, 0x10}) : rnd(r));
    ee.w32(0x357598, r.chance(0.5) ? 0u : 1u);
    ee.w32(0x3575A4, r.chance(0.5) ? 0u : 1u);
    for (u32 a : {0x357844u, 0x357D5Cu, 0x357780u})
        ee.w32(a, rnd(r));
    ee.w32(0x356074, rnd(r));
    ee.w32(0x356078, u32(r.range(0, 6)));
    ee.w32(0x356080, r.chance(0.8) ? 0u : 1u);
    ee.w32(0x357838, r.chance(0.5) ? pick(r, {0, 1, 2, 0x20, 0x26, 0xA, 0x12}) : rnd(r));
    ee.w32(0x35783C, rnd(r));
    ee.w32(0x357840, u32(r.range(-1, 3)));
    ee.w32(0x357828, rnd(r));
    ee.w32(0x357788, rnd(r));
    ee.w32(0x357D38, u32(r.range(0, 10)));
    ee.w32(0x357D74, u32(r.range(1, 4)));
    ee.w32(0x357D78, u32(r.range(0, 6)));
    ee.w32(0x357D8C, r.chance(0.8) ? 1u : 0u);
    ee.w32(0x357D60, u32(r.range(0, 1)));
    ee.w32(0x357D58, rnd(r));
    ee.w32(0x357D48, rnd(r));
    ee.w32(0x3580A0, r.chance(0.85) ? 0u : 1u);
    ee.w32(0x3580AC, r.chance(0.85) ? 0u : 1u);
    ee.w32(0x3575D8, rnd(r));
    ee.w32(0x3575DC, rnd(r));
    for (u32 o = 0; o < 0x40; o += 4)
        ee.w32(0x392E70 + o, 0);
    ee.w32(kLog, 0);
}

// Runs the original at addr with (a, b) and the port, then compares RAM below kSpan.
template <class Port>
void run_case(DiffContext& ctx, u32 addr, std::vector<u32> args, Port port, const char* what,
              std::vector<u8>& before, std::vector<u8>& orig) {
    Ee& ee = ctx.ee;
    ee.read_bytes(0, before.data(), kSpan);
    std::vector<Arg> a;
    for (u32 v : args)
        a.push_back(Arg::integer(v));
    ee.call(addr, a);
    ee.read_bytes(0, orig.data(), kSpan);
    port(std::span<u8>(before));
    ctx.sample();
    for (u32 k = 0; k < kSpan; k++) {
        if (orig[k] != before[k]) {
            ctx.expect_eq(u64(orig[k]), u64(before[k]), [&] {
                return std::string(what) + " state " + std::to_string(rd32(std::span<const u8>(orig), fight::kRoundState)) +
                       " mode " + std::to_string(rd32(std::span<const u8>(orig), kG)) + " ram @0x" +
                       [&] { char s[16]; snprintf(s, sizeof s, "%X", k); return std::string(s); }();
            });
            break;
        }
    }
}

} // namespace

DIFF_TEST(fight_round_tick, "fn_001BE1D0 vs t4r::fight::round_tick (outside callees stubbed)") {
    ctx.iterations = std::max(ctx.iterations, 6000);
    install(ctx.ee);
    std::vector<u8> before(kSpan), orig(kSpan);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        u32 a, b;
        gen_world(ctx.ee, ctx.rng, a, b);
        run_case(ctx, 0x1BE1D0, {}, [&](std::span<u8> ram) { fight::round_tick(ram, kStubs); }, "tick", before, orig);
    }
    uninstall(ctx.ee);
}

DIFF_TEST(fight_round_end, "fn_001BBC70 / 0x1BBE70 / 0x1BBB28 / 0x1973E8 / 0x1BCB08 / 0x1BB6D0 / 0x1BB628 vs the port") {
    ctx.iterations = std::max(ctx.iterations, 7 * 2000);
    install(ctx.ee);
    std::vector<u8> before(kSpan), orig(kSpan);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        u32 a, b;
        gen_world(ctx.ee, ctx.rng, a, b);
        switch (it % 7) {
        case 0:
            run_case(ctx, 0x1BBC70, {a, b}, [&](std::span<u8> ram) { fight::round_result(ram, a, b, kStubs); }, "result", before, orig);
            break;
        case 1:
            run_case(ctx, 0x1BBE70, {a, b}, [&](std::span<u8> ram) { fight::round_score(ram, a, b); }, "score", before, orig);
            break;
        case 2:
            run_case(ctx, 0x1BBB28, {a, b}, [&](std::span<u8> ram) { fight::round_match_result(ram, a, b); }, "match", before, orig);
            break;
        case 3:
            run_case(ctx, 0x1973E8, {a, b}, [&](std::span<u8> ram) { fight::round_carry_health(ram, a, b); }, "carry", before, orig);
            break;
        case 4:
            run_case(ctx, 0x1BCB08, {a, b}, [&](std::span<u8> ram) { fight::round_live(ram, a, b, kStubs); }, "live", before, orig);
            break;
        case 5:
            run_case(ctx, 0x1BB6D0, {}, [&](std::span<u8> ram) { fight::round_start(ram, kStubs); }, "start", before, orig);
            break;
        default:
            run_case(ctx, 0x1BB628, {}, [&](std::span<u8> ram) { fight::round_voice_countdown(ram, kStubs); }, "voice", before, orig);
            break;
        }
    }
    uninstall(ctx.ee);
}

DIFF_TEST(fight_round_states, "fn_001BC2A8 / 0x1BC4A0 / 0x1BC660 / 0x1BC888 / 0x1BCC38 vs the port") {
    ctx.iterations = std::max(ctx.iterations, 5 * 2000);
    install(ctx.ee);
    std::vector<u8> before(kSpan), orig(kSpan);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        u32 a, b;
        gen_world(ctx.ee, ctx.rng, a, b);
        ctx.ee.w32(fight::kRoundState, pick(ctx.rng, {0, 0x16, 0x17, 0x19, 0x1A, 1, 2, 4, 8}));
        switch (it % 5) {
        case 0:
            run_case(ctx, 0x1BC2A8, {a, b}, [&](std::span<u8> ram) { fight::round_state0(ram, a, b, kStubs); }, "state0", before, orig);
            break;
        case 1:
            run_case(ctx, 0x1BC4A0, {a, b}, [&](std::span<u8> ram) { fight::round_state1(ram, a, b, kStubs); }, "state1", before, orig);
            break;
        case 2:
            run_case(ctx, 0x1BC660, {a, b}, [&](std::span<u8> ram) { fight::round_state2(ram, a, b, kStubs); }, "state2", before, orig);
            break;
        case 3:
            run_case(ctx, 0x1BC888, {a, b}, [&](std::span<u8> ram) { fight::round_intro(ram, a, b, kStubs); }, "intro", before, orig);
            break;
        default:
            run_case(ctx, 0x1BCC38, {a, b}, [&](std::span<u8> ram) { fight::round_end_wait(ram, a, b, kStubs); }, "end_wait", before, orig);
            break;
        }
    }
    uninstall(ctx.ee);
}

} // namespace t4r::diff
