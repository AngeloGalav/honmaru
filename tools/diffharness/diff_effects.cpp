// Differential test for the requirement effects (core/fight/effects.cpp) against the original at
// 0x1C1240. Synthetic fighters, records and globals — no game data. Facts only
// (docs/specs/requirements.md §5.1).
//
// Every effect id 0..0xC0 in both phases, with random fighter states. The callees outside the fight
// core (sound, particles, rumble, text, camera, scene graph, the model reset and the transform) and
// the pose evaluator (its own test) are identical logging stand-ins on both sides; the move-record
// map, the floor query (collision off), the random generator and the VU0 helpers run for real.
// The whole RAM below 0x358000 is compared; mismatches are tallied per id.

#include "harness.h"

#include <map>
#include <stdexcept>
#include <vector>

#include "base/ee_float.h"
#include "effect_stubs.h"
#include "fight/effects.h"

namespace t4r::diff {

namespace {

constexpr u32 kFull = 0x358000, kImage = 0x2000000;
constexpr u32 kF = 0x20000, kO = 0x24000, kReq = 0x10000;
constexpr u32 kHdrF = 0x28000, kHdrO = 0x28400, kRecs = 0x29000, kHitTab = 0x2C000;
constexpr u32 kNodesF = 0x30000, kNodesO = 0x34400, kSkelF = 0x38800, kSkelO = 0x38A00;
constexpr u32 kObj = 0x39000, kRandBlock = 0x3B200;

using namespace fx;

u32 rnd(Rng& r) { return u32(r.range(0, 0xFFFFFFFF)); }
u32 fl(Rng& r, float lo, float hi) { return ee::from_host(float(r.uniform(lo, hi))); }

void gen_header(Ee& ee, Rng& r, u32 h, u32 arr, u32 count) {
    ee.w32(h + 0x11C, arr);
    ee.w32(h + 0x120, count);
    for (u32 i = 0; i < 8; i++)
        ee.w32(h + 0x14 + 4 * i, u32(r.range(0, s64(count) - 1)));
    ee.w32(h + 0xF4, kHitTab);
}

void gen_fighter(Ee& ee, Rng& r, u32 f, u32 other, u32 hdr, u32 skel, u32 nodes) {
    for (u32 o = 0; o < 0xF20; o += 4)
        ee.w32(f + o, rnd(r));
    for (u32 o : {0x00u, 0x04u, 0x08u, 0x20u, 0x2ECu, 0x2F0u, 0x2F4u, 0x2F8u, 0x2FCu, 0x300u, 0x304u,
                  0x308u, 0x610u, 0x614u, 0x618u, 0x620u, 0x624u, 0x628u, 0x644u, 0xE00u, 0xE04u, 0xE08u})
        ee.w32(f + o, fl(r, -3000, 3000));
    ee.w32(f + 0x20, fl(r, -6.5f, 6.5f));
    ee.w32(f + 0x644, r.chance(0.2) ? (r.chance(0.5) ? 0u : 0x80000000u) : fl(r, -5, 5));
    ee.w32(f + 0x4C, u32(r.chance(0.7) ? (r.chance(0.6) ? 0 : r.range(1, 9)) : rnd(r)));
    ee.w32(f + 0x54, hdr);
    ee.w32(f + 0xB8, hdr);
    ee.w32(f + 0x60, other);
    ee.w32(f + 0x68, other);
    ee.w32(f + 0xC0, kRecs + 0x34 * u32(r.range(0, 0x3F)));
    ee.w32(f + 0xF08, skel);
    ee.w32(skel + 0x18C, nodes);
    ee.w32(skel + 0x1E8, u32(r.range(-5, 40)));
    ee.w32(f + 0xF10, kObj);
    ee.w16(f + 0x3C, u16(r.range(0, 1)));
    ee.w16(f + 0x42, u16(r.chance(0.3) ? 0x12 : r.range(0, 0x14)));
    ee.w16(f + 0x14C, u16(r.chance(0.5) ? 0 : r.range(-2, 2)));
    ee.w16(f + 0x168, u16(r.range(0, 2)));
    for (u32 i = 0; i < 8; i++)
        ee.w16(f + 0x29C + 2 * i, u16(r.chance(0.5) ? -1 : r.range(0, 8)));
    ee.w32(f + 0x314, r.chance(0.3) ? 0u : kHitTab + 12 * u32(r.range(0, 15)));
    for (u32 o = 0; o < 0x73 * 0x90; o += 4)
        ee.w32(nodes + o, fl(r, -2000, 2000));
}

u16 gen_param(Rng& r, u32 e, u32 phase) {
    if (phase) {
        if (e == 0x1D)
            return u16(r.range(0, 0x21) << 8 | r.range(0, 0x21));
        if (e == 0x1B || e == 0x1C)
            return u16(r.range(0, 0x74) << 8 | r.range(0, 0xFF));
        if (e == 0x10 && r.chance(0.6))
            return r.chance(0.5) ? 0x10 : 0x14;
        return u16(r.chance(0.8) ? r.range(0, 0x74) : rnd(r));
    }
    switch (e) {
    case 0x73: case 0x77: return u16(r.range(0, 15));
    case 0x69: case 0x6E: case 0x70: case 0xA4:
        return u16(r.chance(0.7) ? r.range(0, 0x30) : 0x8000 | r.range(0, 7));
    case 0xB9: case 0xBA: case 0xBB: return u16(r.range(0, 8));
    default: break;
    }
    switch (r.range(0, 3)) {
    case 0: return u16(r.range(0, 0x20));
    case 1: return u16(r.range(0, 0x1000));
    case 2: return u16(r.range(-0x40, 0x40));
    default: return u16(rnd(r));
    }
}

} // namespace

DIFF_TEST(fight_req_effect, "fn_001C1240 vs t4r::fight::req_effect (outside callees stubbed)") {
    ctx.iterations = std::max(ctx.iterations, 0xC1 * 2 * 25);
    install_effect_stubs(ctx.ee);
    std::vector<u8> port(kImage), orig(kFull);
    std::map<u32, int> bad;
    int changed = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 e = u32(it / 2 % 0xC1), phase = u32(it & 1) ? u32(r.range(1, 3)) : 0u;
        gen_header(ee, r, kHdrF, kRecs, 0x40);
        gen_header(ee, r, kHdrO, kRecs + 0x34 * 0x20, 0x20);
        for (u32 o = 0; o < 0x34 * 0x60; o += 4)
            ee.w32(kRecs + o, rnd(r));
        for (u32 o = 0; o < 12 * 16; o += 4)
            ee.w32(kHitTab + o, rnd(r));
        gen_fighter(ee, r, kF, kO, kHdrF, kSkelF, kNodesF);
        gen_fighter(ee, r, kO, kF, kHdrO, kSkelO, kNodesO);
        ee.w16(kObj + 0x1120, u16(rnd(r)));
        ee.w32(0x2A8BF8, r.chance(0.5) ? 7u : u32(r.range(0, 10)));
        ee.w32(0x357854, rnd(r));
        ee.w32(0x2AF254, rnd(r));
        ee.w32(0x1CE6D80, rnd(r) & 3);
        ee.w32(0x1CE6D90, rnd(r) & 3);
        ee.w32(0x304B94, kRandBlock);
        ee.w32(kRandBlock + 0x58, rnd(r));
        ee.w32(0x356C08, 1);
        ee.w32(kFxLog, 0);
        const u16 id = u16(r.chance(0.05) ? r.range(0, 0x7FFF) : 0x8000 | e);
        ee.w16(kReq, id);
        ee.w16(kReq + 2, gen_param(r, e, phase));
        ee.read_bytes(0, port.data(), kImage);
        try {
            ee.call(0x001C1240, {Arg::integer(kReq), Arg::integer(kF), Arg::integer(phase)});
        } catch (const std::exception& x) {
            throw std::runtime_error("orig, e " + std::to_string(e) + " phase " + std::to_string(phase) + ": " + x.what());
        }
        ee.read_bytes(0, orig.data(), kFull);
        u8 stage[0x20];
        ee.read_bytes(0x361040, stage, 0x20); // the staging block, above the compared window
        try {
            fight::req_effect(port, kReq, kF, phase, kEffectStubs);
        } catch (const std::exception& x) {
            throw std::runtime_error("port, e " + std::to_string(e) + " phase " + std::to_string(phase) + ": " + x.what());
        }
        ctx.sample();
        u32 at = ~0u;
        for (u32 k = 0; k < kFull; k++) {
            if (orig[k] != port[k] && at == ~0u)
                at = k;
        }
        for (u32 k = 0; k < 0x20 && at == ~0u; k++)
            if (stage[k] != port[0x361040 + k])
                at = 0x361040 + k;
        if (at != ~0u && bad[e | (phase ? 0x1000 : 0)]++ == 0)
            ctx.expect_eq(u64(at < kFull ? orig[at] : stage[at - 0x361040]), u64(port[at]), [&] {
                return "e " + std::to_string(e) + " phase " + std::to_string(phase) + " p " +
                       std::to_string(rd16(std::span<const u8>(orig), kReq + 2)) + " ram @" + std::to_string(at);
            });
        changed += rd32(std::span<const u8>(orig), kFxLog) != 0;
    }
    for (u32 a : kEffectStubbed)
        ctx.ee.unhle(a);
    std::string ids;
    for (auto& [k, n] : bad)
        ids += " " + std::string(k & 0x1000 ? "p1:" : "") + std::to_string(k & 0xFFF) + "x" + std::to_string(n);
    ctx.note("samples with a stub call " + std::to_string(changed) + (ids.empty() ? "" : "; failing:" + ids));
}

} // namespace t4r::diff
