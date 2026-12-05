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

constexpr u32 kSpan = 0x400000, kImage = 0x2000000; // compared / whole image
constexpr u32 kA = 0x20000;
constexpr u32 kLog = 0x10400;
constexpr u32 kG = 0x2A8BF8;

// The outside callees and how many integer arguments each takes (0x1EFD20 also takes $f12, logged
// as a seventh argument).
const std::map<u32, u32> kOutside = {
    {0x2248A0, 3}, {0x224A48, 4}, {0x222FE8, 5}, {0x1BC090, 0}, {0x1EB758, 0},
    {0x224B78, 0}, {0x222F80, 3}, {0x233328, 0}, {0x202930, 0}, {0x22A030, 1}, {0x250C78, 4},
    {0x1E0578, 1}, {0x2A2A00, 3}, {0x22B330, 1}, {0x1EFD20, 6}, {0x2684F0, 2},
    {0x1BB7B0, 0}, {0x2694B0, 2}, {0x19B490, 1}, {0x1E8E28, 1}, {0x1E8A48, 1}, {0x1E9970, 1},
    {0x1BB9F0, 2}, {0x1EC490, 0}, {0x22C2B0, 2}, {0x22BAF8, 6}, {0x2257E0, 2}, {0x19C900, 0},
    {0x1DE050, 0}, {0x269520, 2}, {0x20D420, 1}, {0x233548, 0}, {0x1E2E80, 1}, {0x1E2FF8, 1},
    {0x1E2C90, 1}, {0x1E2CA8, 1}, {0x19B2A0, 1}, {0x1B4090, 1}, {0x21F3E0, 4}, {0x21E890, 6},
    {0x26AC00, 0}, {0x1A8710, 0}, {0x1BA508, 0}, {0x1BAEB0, 0}, {0x2695B0, 2}, {0x1BAF18, 0},
    {0x247FF0, 0}, {0x246E50, 0}, {0x1DDDE8, 0}, {0x1EFCE8, 0}, {0x1FAB38, 0}, {0x224BD0, 0},
    {0x251848, 3}, {0x2516C0, 0}, {0x1D3F90, 0}, {0x222EF0, 2}, {0x24EC90, 0}, {0x215410, 1},
    {0x19A338, 1}, {0x1AD968, 0}, {0x263DE8, 0}, {0x1E5070, 1}, {0x1E2FA0, 1}, {0x1EC3B0, 1},
    {0x1EAB28, 1}, {0x263338, 0}, {0x1DDE90, 0}, {0x1EA650, 2}, {0x1EA788, 4}, {0x1FBA10, 3},
    {0x1FDAC8, 0},
    {0x19B068, 0}, {0x20E090, 0}, {0x19BE08, 2}, {0x1AA0F0, 1}, {0x1D3F10, 0}, {0x1AA9F0, 0},
    {0x1BB3A0, 1}, {0x1A72B8, 0}, {0x19B908, 1}, {0x19BC88, 0}, {0x1A72E8, 1}, {0x1DDE30, 1},
    {0x20F8A0, 0}, {0x1A8F30, 0}, {0x182430, 1}, {0x253420, 1}, {0x253400, 1}, {0x1A7180, 2},
    {0x2533A8, 0}, {0x20D3F8, 0}, {0x216528, 0}, {0x25DBE8, 0}, {0x1A74C0, 1}, {0x1A1530, 0},
    {0x25CED8, 0}, {0x25FAC8, 1}, {0x1A54A0, 2}, {0x1AA198, 1}, {0x1A25A8, 2},
    {0x225658, 1}, {0x216810, 1}, {0x1A4DE0, 0}, {0x1A6990, 0}, {0x1A6988, 1}, {0x1A8A78, 3},
    {0x1A8320, 0}, {0x2598F8, 0}, {0x198130, 1}, {0x197EE0, 1}, {0x216928, 2}, {0x216BB8, 0},
    {0x1BA7A0, 0}, {0x25B330, 1}, {0x225898, 4}, {0x222408, 0}, {0x1C3920, 0}, {0x1BAE60, 0},
    {0x18CAF8, 1}, {0x18DE48, 2}, {0x193A90, 2}, {0x247DE8, 2}, {0x247ED8, 2}, {0x246CD8, 2},
    {0x25DCA0, 0}, {0x1AC5B0, 0}, {0x1AC738, 0}, {0x1B4108, 0}, {0x2A2538, 0}, {0x1A7228, 1},
    {0x1B2208, 2}, {0x1B1188, 2}, {0x1B2378, 2}, {0x19B0D8, 2}, {0x19E700, 1}, {0x19F200, 1},
    {0x1A16F8, 2}, {0x1A7F58, 1}, {0x1AEB38, 1},
};

// Callees that also take $f12 (logged after the integer arguments).
bool takes_f12(u32 addr) { return addr == 0x1EFD20 || addr == 0x251848; }

// Return values come from a table the generator fills, keyed by the callee address.
constexpr u32 kRet = 0x1F000;

// Log record: addr, then up to seven arguments. Up to 12 records after a count word. Arguments that
// point into the original's stack are logged as kRoundStackBuffer.
u32 log_call(std::span<u8> ram, u32 addr, const u32* args, u32 n) {
    // 0x22BAF8 prints a format; "%F%C%H%VREPLAY" (0x30B8D8) reads no 6th argument, whatever $t1 holds.
    if (addr == 0x22BAF8 && n > 5 && args[0] == 0x30B8D8)
        n = 5;
    const u32 k = rd32(ram, kLog);
    if (k < 256) {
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
    const u32 ret = rd32(ram, kRet + 4 * ((addr >> 2) & 0x3F));
    if (addr == 0x1A16F8 && n > 0 && args[0] + 0x80 < ram.size()) { // turns the fighter, as the real one may
        wr16(ram, args[0] + 0xE, u16(ret));
        wr16(ram, args[0] + 0x7E, u16(ret >> 16));
    }
    return ret;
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
                if (takes_f12(addr))
                    a[m++] = u32(e.fpr[12]);
                // sign-extended, as a real callee's 32-bit result
                e.set_v0(u64(s64(s32(log_call(std::span<u8>(e.host_ptr(0, kImage), kImage), addr, a, m)))));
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
    ee.w16(f + 0x9C, u16(r.range(0, 2)));
    ee.w16(f + 0x48, u16(r.range(0, 0x20)));
    ee.w32(f + 0xF08, 0x31000 + 0x200 * u32(r.range(0, 3)));
    // read by the round actions (0x198DD0, 0x199E08)
    ee.w16(f + 0x40, u16(r.chance(0.7) ? pick(r, {9, 0xD, 0xE}) : rnd(r)));
    if (r.chance(0.2))
        ee.w16(f + 0x42, 0x12);
    if (r.chance(0.3))
        ee.w32(f + 0x4C, pick(r, {7, 8, 9, 0xFFFFFFFF}));
    for (u32 o : {0x0u, 0x4u, 0x8u, 0x54u, 0xE00u, 0xE04u, 0xE08u, 0xE0Cu, 0x6D4u})
        ee.w32(f + o, rnd(r));
    for (u32 o : {0xEu, 0x7Eu})
        ee.w16(f + o, u16(rnd(r)));
    ee.w16(f + 0x7C, u16(r.chance(0.2) ? pick(r, {0, 0x4000, 0x8000, 0xC000, 0x7FFF, 0x8001, 0xFFFF}) : rnd(r)));
    if (r.chance(0.2))
        ee.w8(f + 0x19D, 4);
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
    const u32 st = u32(r.range(0, 0x22));
    ee.w32(fight::kRoundPending, st);
    ee.w32(fight::kRoundState, rnd(r));
    ee.w32(fight::kRoundTimer, u32(r.chance(0.6) ? r.range(-2, 3) : r.range(-100, 4000)));
    ee.w32(0x356100, r.chance(0.5) ? pick(r, {1, 2, 3, 0x1D, 0x1E, 0x6D, 0x6E, 0x77, 0x78, 0x79, 0x82, 0xB3, 0xB4, 0x176, 0x177, 0x3C + 0x14, 0x3C + 0x15}) : u32(r.range(-5, 300)));
    ee.w32(0x35606C, r.chance(0.3)   ? u32(r.range(0x705, 0x70A))
                     : r.chance(0.6) ? pick(r, {0, 1, 2, 7, 8, 0x6F, 0x70, 0x77, 0x78, 0x8D, 0x8E, 0x95, 0x96, 0x97, 0x98, 0xF0, 0xF1})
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
    ee.w32(0x357840, r.chance(0.5) ? u32(r.range(-1, 3)) : u32(r.range(0, 0x200)));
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
    ee.w8(kG + 0x04, u8(rnd(r)));
    ee.w8(kG + 0x09, u8(r.range(0, 1)));
    for (u32 i = 0; i < 0x40; i++)
        ee.w32(kRet + 4 * i, r.chance(0.5) ? u32(r.range(0, 1)) : r.chance(0.5) ? rnd(r) : u32(r.range(-3, 3)));
    const u32 blk = 0x38000;
    ee.w32(0x357468, blk);
    ee.w32(blk + 0x1780, rnd(r));
    ee.w32(blk + 0x1DB4, r.chance(0.7) ? 0u : 1u);
    ee.w8(0x1CD58C1, u8(r.range(0, 1)));
    ee.w32(0x2DFBBC, pick(r, {0x2DFC44, 0x2DFC84, 0x2DFC00, 0}));
    ee.w8(0x3564B8, u8(r.chance(0.5) ? 0 : rnd(r)));
    ee.w8(0x357890, u8(rnd(r)));
    ee.w8(0x357891, u8(rnd(r)));
    for (u32 a : {0x356020u, 0x356024u, 0x356050u})
        ee.w32(a, r.chance(0.3) ? 0u : r.chance(0.5) ? pick(r, {0x800, 0x100, 0x900}) : rnd(r));
    ee.w32(0x357798, r.chance(0.6) ? 0u : 1u);
    ee.w32(0x35779C, rnd(r));
    ee.w32(0x3577A0, rnd(r));
    ee.w32(0x357848, r.chance(0.5) ? 0u : 1u);
    ee.w32(0x357E18, rnd(r));
    ee.w32(0x3580A4, rnd(r));
    ee.w32(0x3580D0, rnd(r));
    ee.w32(0x357D90, rnd(r));
    ee.w32(0x357D3C, rnd(r));
    ee.w32(0x356104, rnd(r));
    ee.w32(0x356108, rnd(r));
    ee.w32(0x3560F0, rnd(r));
    ee.w32(0x2DDF20, r.chance(0.6) ? 0x19u : 0u);
    ee.w32(0x1D83E28, r.chance(0.6) ? 9u : 0u);
    ee.w32(0x3560E0, u32(r.range(0, 2)));
    ee.w32(0x2A9428, kA);
    ee.w32(0x2AF1F8, r.chance(0.5) ? 0u : 1u);
    ee.w32(0x2AF248, pick(r, {5, 10, 0, 7}));
    ee.w16(0x2AE60C, u16(rnd(r)));
    ee.w32(0x357D5C, r.chance(0.5) ? 0xDu : rnd(r));
    ee.w32(0x357E08, rnd(r));
    ee.w32(0x357D70, rnd(r));
    ee.w32(0x3577B8, r.chance(0.5) ? u32(r.range(-40, 40)) : rnd(r));
    ee.w32(0x3569D8, rnd(r));
    ee.w32(kLog, 0);
}

std::string calls(const std::vector<u8>& m) {
    std::string out;
    const u32 n = std::min<u32>(rd32(std::span<const u8>(m), kLog), 20);
    for (u32 i = 0; i < n; i++) {
        char t[16];
        snprintf(t, sizeof t, " %X", rd32(std::span<const u8>(m), kLog + 4 + 0x20 * i));
        out += t;
    }
    return out;
}

// Runs the original at addr with (a, b) and the port, then compares RAM below kSpan.
template <class Port>
void run_case(DiffContext& ctx, u32 addr, std::vector<u32> args, Port port, const char* what,
              std::vector<u8>& before, std::vector<u8>& orig) {
    Ee& ee = ctx.ee;
    ee.read_bytes(0, before.data(), kImage);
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
                       " mode " + std::to_string(rd32(std::span<const u8>(orig), kG)) + calls(orig) + " /" +
                       calls(before) + " ram @0x" +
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
    std::vector<u8> before(kImage), orig(kSpan);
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
    std::vector<u8> before(kImage), orig(kSpan);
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
    std::vector<u8> before(kImage), orig(kSpan);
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

DIFF_TEST(fight_round_later, "states 9-0x1E (0x1BD038 .. 0x1BE100) through the tick vs the port") {
    ctx.iterations = std::max(ctx.iterations, 12000);
    install(ctx.ee);
    std::vector<u8> before(kImage), orig(kSpan);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        u32 a, b;
        gen_world(ctx.ee, ctx.rng, a, b);
        ctx.ee.w32(fight::kRoundPending, pick(ctx.rng, {9, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10, 0x11, 0x12, 0x13, 0x14,
                                                       0x15, 0x18, 0x1B, 0x1C, 0x1D, 0x1E}));
        if (ctx.rng.chance(0.3)) { // the frame boundaries of states 0xB and 0xE, with no finished move
            ctx.ee.w32(0x356100, pick(ctx.rng, {0x9, 0xA, 0xB, 0x176, 0x177}));
            for (u32 f : {a, b})
                ctx.ee.w8(f + 0x272, 0), ctx.ee.w16(f + 0x94, 0xFFFE);
        }
        run_case(ctx, 0x1BE1D0, {}, [&](std::span<u8> ram) { fight::round_tick(ram, kStubs); }, "later", before, orig);
    }
    uninstall(ctx.ee);
}

DIFF_TEST(fight_round_action, "fn_00198DD0 (with 0x199E08, 0x199C78) vs t4r::fight::round_action") {
    ctx.iterations = std::max(ctx.iterations, 8000);
    install(ctx.ee);
    std::vector<u8> before(kImage), orig(kSpan);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        u32 a, b;
        gen_world(ctx.ee, ctx.rng, a, b);
        const u32 act = ctx.rng.chance(0.95) ? u32(ctx.rng.range(0, 0x23)) : rnd(ctx.rng);
        const std::string what = "action " + std::to_string(act);
        run_case(ctx, 0x198DD0, {act}, [&](std::span<u8> ram) { fight::round_action(ram, act, kStubs); },
                 what.c_str(), before, orig);
    }
    uninstall(ctx.ee);
}

} // namespace t4r::diff
