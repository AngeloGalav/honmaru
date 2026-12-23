// Differential test for the requirement condition ids (core/fight/conditions.cpp) against the
// original at 0x1B5088. Synthetic fighters, records and globals — no game data. Facts only
// (docs/specs/requirements.md §3).
//
// Every id 0..0x106 is swept (plus ids with bit 15 and ids past the table) with random fighter
// states biased to the thresholds of §3. The facing routine (the demo swap of §3.1) and the stage
// query 0x18A750 (id 0xDE) are identical stand-ins on both sides; they have their own tests.
// Collision is off, so the floor query returns 0.0. The whole RAM below 0x358000 and the raw v0
// are compared; mismatches are tallied per id.

#include "harness.h"

#include <map>
#include <vector>

#include "base/ee_float.h"
#include "condition_world.h"
#include "fight/conditions.h"

namespace t4r::diff {

using namespace cond;

DIFF_TEST(fight_req_condition, "fn_001B5088 vs t4r::fight::req_condition") {
    ctx.iterations = std::max(ctx.iterations, 0x10A * 80);
    ctx.ee.hle(0x001A54A0, [](Ee& e) { s_facing(span_of(e), e.g32(4), e.g32(5)); }, "facing");
    ctx.ee.hle(0x0018A750, [](Ee& e) { e.fpr[0] = s_query(span_of(e), e.g32(4), e.g32(5)); }, "query");
    std::vector<u8> port(kImage), orig(kFull);
    std::map<u32, int> bad;
    std::map<u32, std::pair<int, int>> seen; // id -> {passes, fails}
    int passes = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        gen_world(ee, r);
        u16 id = u16(it % 0x10A);
        if (id == 0x107)
            id = u16(0x8000 | r.range(0, 0x7FFF));
        else if (id > 0x107)
            id = u16(r.range(0x107, 0x7FFF));
        const bool ab = r.chance(0.5);
        const u32 a = ab ? kA : kB, b = ab ? kB : kA;
        ee.w16(kReq, id);
        ee.w16(kReq + 2, gen_param(r, id));
        // Reach the passing paths more often: a class already cached, a table value for 0x81,
        // fewer set bytes for 0x6F, B's state clear for the throw-style ids.
        if (id >= 0x02 && id <= 0x17 && r.chance(0.3)) {
            static constexpr u16 kSets[4][2] = {{2, 6}, {3, 7}, {4, 8}, {5, 9}};
            const u16 c = id >= 0x14 ? kSets[id - 0x14][r.range(0, 1)] : id;
            ee.w16(a + 0x1A2 + 2 * ee.r16(b + 0x3E), c);
        }
        if (id == 0x84)
            ee.w16(kReq + 2, u16(r.range(0, 4)));
        if (id == 0x81 && r.chance(0.5))
            ee.w16(kReq + 2, ee.r16(0x30E102 + 0x1C * u32(s32(s16(ee.r16(a + 0x48))))));
        if (id == 0x6F || (id >= 0x70 && id <= 0x75))
            for (u32 i = 0; i < 6; i++)
                if (r.chance(0.7))
                    ee.w8(a + 0x280 + i, 0);
        if (r.chance(0.5)) {
            ee.w8(b + 0x261, 0);
            ee.w8(b + 0x267, 0);
            ee.w8(b + 0x189, 0);
            ee.w16(a + 0x82, u16(r.range(0, 0x2AA9)));
            ee.w16(b + 0x82, u16(r.chance(0.5) ? r.range(0, 0x2AA9) : r.range(0x5556, 0x7FFF)));
        }
        if (r.chance(0.5)) {
            static constexpr u16 kFl[] = {0x412, 0x217, 0x10F};
            ee.w16(b + 0x154, kFl[r.range(0, 2)]);
            ee.w32(b + 0xC8, (ee.r32(b + 0xC8) & ~0x407u) | u32(r.range(0, 2)));
        }
        // Equality ids: half the time the param is the compared field itself.
        if (r.chance(0.5)) {
            const u32 rec = ee.r32(b + 0xC0);
            u32 src = 0;
            switch (id) {
            case 0x4D: src = a + 0x9C; break;
            case 0xB3: src = a + 0xCC; break;
            case 0xD5: ee.w16(kReq + 2, ee.r8(0x2A8C16)); break;
            case 0x69: case 0xF0: case 0xFE: case 0xF7: case 0x105: case 0xB9: src = rec + 0x14; break;
            default: break;
            }
            static constexpr u32 kCounters[7] = {0x2D6, 0x2D8, 0x2DA, 0x2DC, 0x2DE, 0x16A, 0x2E0};
            if (id >= 0x8A && id <= 0x9E)
                src = a + kCounters[(id - 0x8A) % 7];
            if (id >= 0x9F && id <= 0xB0)
                src = b + kCounters[(id - 0x9F) % 6];
            if (src)
                ee.w16(kReq + 2, ee.r16(src));
        }
        // Throw-style ids: B's flags of the id, an angle pair of the id's kind, a passing bone group.
        int which = -1;
        if (id >= 0xB5 && id <= 0xB8) which = id - 0xB5;
        if ((id >= 0xEC && id <= 0xEF) || (id >= 0xFA && id <= 0xFD)) which = (id - 0xEC) % 0xE;
        if ((id >= 0xF3 && id <= 0xF6) || (id >= 0x101 && id <= 0x104)) which = (id - 0xF3) % 0xE;
        if (which >= 0 && r.chance(0.5)) {
            static constexpr u16 kFl[] = {0x412, 0x217, 0x10F, 0x217};
            ee.w16(b + 0x154, kFl[which]);
            ee.w8(b + 0x261, 0);
            ee.w8(b + 0x189, 0);
            ee.w16(a + 0x82, u16(r.range(0, 0x2AA9)));
            const bool back = (id >= 0xF3 && id <= 0xF6) || id >= 0x101;
            ee.w16(b + 0x82, u16(back ? r.range(0x5556, 0x7FFF) : r.range(0, 0x2AA9)));
            if (r.chance(0.5))
                ee.w16(kReq + 2, 0);
        }
        // Move-group ids: the list holds B's move id.
        if ((id == 0x6A || id == 0xBA || id == 0xF1 || id == 0xFF || id == 0xF8 || id == 0x106) &&
            r.chance(0.5)) {
            ee.w16(kReq + 2, 0);
            ee.w16(kGroups, ee.r16(ee.r32(b + 0xC0) + 0x14));
            ee.w16(kGroups + 2, 0);
        }
        if (id == 0x68 && r.chance(0.5)) {
            const u16 pp = ee.r16(kReq + 2);
            const u32 n = ee.r32(0x3560E0);
            const u32 f = pp < 2 ? ee.r32(0x2A9420 + 4 * pp) : kFighter2 + (n - 2) * 0xF20;
            if (pp < n + 2 || pp < 2) {
                ee.w32(ee.r32(f + 0xC0) + 0x28, ee.r32(ee.r32(f + 0xC0) + 0x28) | 0x20);
                ee.w16(f + 0x9C, u16(r.range(0, 2)));
            }
        }
        if (id == 0x43 || id == 0x46 || id == 0x4A) {
            const u32 rec = ee.r32(b + 0xC0);
            const s16 bf = s16(ee.r16(b + 0x94));
            if (r.chance(0.5))
                ee.w16(kReq + 2, u16(id == 0x4A ? bf : ee.r8(rec + (id == 0x43 ? 0x30 : 0x31)) - bf));
        }
        ee.read_bytes(0, port.data(), kImage);
        const u32 v0 = u32(ee.call(0x001B5088, {Arg::integer(kReq), Arg::integer(a), Arg::integer(b)}).v0.lo);
        ee.read_bytes(0, orig.data(), kFull);
        const u32 ours = fight::req_condition(port, kReq, a, b, kCondStubs);
        ctx.sample();
        passes += v0 != 0;
        if (id < 0x107)
            (v0 != 0 ? seen[id].first : seen[id].second)++;
        bool same = v0 == ours;
        u32 at = 0;
        for (u32 k = 0; same && k < kFull; k++)
            if (orig[k] != port[k]) {
                same = false;
                at = k;
            }
        if (!same && bad[id]++ == 0) {
            ctx.expect_eq(u64(v0), u64(ours), [&] {
                const std::span<const u8> o(orig);
                return "id " + std::to_string(id) + " p " + std::to_string(rd16(o, kReq + 2)) +
                       " mode " + std::to_string(rd32(o, a + 0x4C)) + " gm " + std::to_string(rd32(o, 0x2A8BF8)) +
                       " mm " + std::to_string(rd32(o, 0x357D38)) + " cc " + std::to_string(rd32(o, 0x3560CC)) +
                       " e " + std::to_string(rd32(o, 0x3560D0)) +
                       (at ? " ram @" + std::to_string(at) : std::string(" v0"));
            });
            if (v0 == ours)
                ctx.expect_eq(u64(orig[at]), u64(port[at]), [&] { return "id " + std::to_string(id) + " ram"; });
        }
    }
    ctx.ee.unhle(0x001A54A0);
    ctx.ee.unhle(0x0018A750);
    std::string ids;
    for (auto& [id, n] : bad)
        ids += " " + std::to_string(id) + "x" + std::to_string(n);
    std::string one;
    for (auto& [id, pf] : seen)
        if (pf.first == 0 || pf.second == 0)
            one += " " + std::to_string(id) + (pf.first == 0 ? "-" : "+");
    ctx.note("passing samples " + std::to_string(passes) + (ids.empty() ? "" : "; failing ids:" + ids));
    ctx.note("one-sided ids (- never passed, + always passed):" + one);
}

} // namespace t4r::diff

namespace t4r::diff {

DIFF_TEST(fight_height_correction, "fn_001AF0F8 vs t4r::fight::height_correction") {
    ctx.iterations = std::max(ctx.iterations, 4000);
    std::vector<u8> img(kFull);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w8(kA + 0x270, b8(r));
        ee.w32(kA + 0x04, fl(r, -500, 500));
        for (u32 o : {0x2ECu, 0x2F0u, 0x2FCu, 0x300u, 0x304u, 0x308u})
            ee.w32(kA + o, fl(r, -50, 50));
        const u32 v = ee.call(0x001AF0F8, {Arg::integer(kA)}).f0;
        ee.read_bytes(0, img.data(), kFull);
        const u32 ours = fight::height_correction(ByteSpan(img), kA);
        ctx.expect_eq(u64(v), u64(ours), [&] {
            std::string m = "flag " + std::to_string(ee.r8(kA + 0x270));
            for (u32 o : {0x04u, 0x2ECu, 0x2F0u, 0x2FCu, 0x300u, 0x304u, 0x308u})
                m += " " + std::to_string(ee::to_host(ee.r32(kA + o)));
            return m + " K " + std::to_string(ee::to_host(ee.r32(0x354ED0)));
        });
    }
}

} // namespace t4r::diff

namespace t4r::diff {

// Every group p in 0..0x17 against every byte value, in each of the four positions (the other
// three bytes are 0xFE, in no group of that range).
DIFF_TEST(fight_bone_group, "fn_001B4C60 vs t4r::fight::bone_group_match (exhaustive)") {
    std::vector<u8> img(0x20000);
    int members = 0;
    for (u32 p = 0; p < 0x18; p++)
        for (u32 x = 0; x < 0x100; x++) {
            ctx.ee.reset();
            Ee& ee = ctx.ee;
            const u32 at = 0x11000, pos = x & 3;
            for (u32 i = 0; i < 4; i++)
                ee.w8(at + i, i == pos ? u8(x) : 0xFE);
            const u32 v0 = u32(ee.call(0x001B4C60, {Arg::integer(at), Arg::integer(p)}).v0.lo);
            ee.read_bytes(0, img.data(), 0x20000);
            const u32 ours = fight::bone_group_match(ByteSpan(img), at, u16(p));
            ctx.sample();
            members += v0 != 0;
            ctx.expect_eq(u64(v0), u64(ours), [&] { return "p " + std::to_string(p) + " byte " + std::to_string(x); });
        }
    ctx.note("members " + std::to_string(members));
}

DIFF_TEST(move_group_has, "fn_001B4EC0 vs t4r::fight::move_group_has") {
    static constexpr u32 kWin = 0x20000;
    const u32 a = 0x11000, cx = 0x15000, list = 0x16000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(a + 0xB8, cx);
        ee.w32(cx + 0x13C, list);
        const u32 n = u32(ctx.rng.range(0, 6));
        for (u32 i = 0; i < 8; i++)
            ee.w16(list + 2 * i, i < n ? u16(ctx.rng.range(1, 5)) : 0);
        const u32 id = u32(ctx.rng.range(0, 6));
        const u32 p = u32(ctx.rng.range(0, 4));
        const u64 orig =
            ee.call(0x001B4EC0, {Arg::integer(a), Arg::integer(id), Arg::integer(p)}).v0.lo;
        std::vector<u8> img(kWin);
        ee.read_bytes(0, img.data(), kWin);
        ctx.sample();
        ctx.expect_eq(orig,
                      u64(fight::move_group_has(ByteSpan(img), a, u16(id), u16(p)) ? 1 : 0),
                      [&] { return "member"; });
    }
}

} // namespace t4r::diff
