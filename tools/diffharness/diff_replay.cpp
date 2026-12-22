// The replay's slow motion (0x198130) and the stage's debris (0x23F100, 0x23E9B8), original against port from a RAM image
// (T4R_FIGHT_STATE). The film's captures run at full speed, so replay_motion sets the moment between two frames, picks the
// frame, and now and then puts another frame after it (a pose far away: the bones that turn over), a held move and a film
// that has gone back to the cloth. Facts: docs/specs/replay_motion.md.

#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <map>
#include <string>

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

constexpr u32 kCompareEnd = 0x1F00000, kFilm = 0x2DFBB8;
Ee* s_ee = nullptr;
std::map<u32, u32> s_missing;

fight::Ret nested(std::span<u8>, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    ++s_missing[addr];
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    for (u32 i = 0; i < nf; i++)
        args.push_back(Arg::fbits(f[i]));
    const CallResult r = s_ee->call_nested(addr, args, sp);
    return fight::Ret{r.v0.lo, r.f0, false};
}

struct Bench {
    DiffContext& ctx;
    std::vector<u8> state, start, orig;
    std::map<u32, u32> ran;
    int trapped = 0;
    std::vector<u32> floats; // the next call's

    bool zeroed_all = false; // whole frames run: the frames of the shared list too

    std::vector<u32> with_stale(std::initializer_list<u32> zeroed) const {
        std::vector<u32> all(zeroed);
        if (zeroed_all)
            all.insert(all.end(), std::begin(kStaleFrames), std::end(kStaleFrames));
        return all;
    }
    bool open(std::initializer_list<u32> zeroed, std::initializer_list<u32> counted) {
        if (!load_fight_state(ctx, state))
            return false;
        std::memset(state.data() + kCompareEnd, 0, state.size() - kCompareEnd);
        s_ee = &ctx.ee;
        s_missing.clear();
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::vector<u32> watched(counted);
        for (u32 at : zeroed_all ? std::span<const u32>(kStaleFrames) : std::span<const u32>())
            if (std::find(watched.begin(), watched.end(), at) == watched.end())
                watched.push_back(at);
        for (u32 at : watched) {
            u32 frame = 0; // bytes nobody writes read as zero, as in mode4_frames
            for (u32 z : with_stale(zeroed))
                for (u32 k = 0; z == at && k < 16 && !frame; k++)
                    if (const u32 w = rd32(state, at + 4 * k); (w >> 16) == 0x27BD && s16(w) < 0)
                        frame = u32(-s32(s16(w)));
            ee.probe(at, [this, at, frame](Ee& e) {
                ++ran[at];
                if (frame)
                    std::memset(e.host_ptr(e.g32(29) - frame, frame), 0, frame);
            });
        }
        start = orig = state;
        return true;
    }
    std::span<u8> ram() { return {ctx.ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize}; }
    // One call from `start`; the original's result stays in `orig`.
    void run(u32 addr, const std::vector<u32>& a, const std::string& what, bool result = false) {
        std::memcpy(ram().data(), start.data(), start.size());
        std::vector<Arg> args;
        for (u32 v : a)
            args.push_back(Arg::integer(s64(s32(v))));
        for (u32 v : floats)
            args.push_back(Arg::fbits(v));
        ctx.ee.call_stack.clear();
        u32 v0 = 0;
        try {
            v0 = u32(ctx.ee.call(addr, args, 200'000'000).v0.lo);
        } catch (const std::exception& e) {
            ++trapped;
            if (trapped < 4)
                ctx.note("trapped: " + what + ": " + e.what());
            orig = start;
            return;
        }
        std::memcpy(orig.data(), ram().data(), orig.size());
        std::memcpy(ram().data(), start.data(), start.size());
        fight::dispatch_set_outside(nested);
        fight::dispatch_set_sp(Ee::kStackTop);
        if (const char* w = std::getenv("T4R_MODE4_WATCH"))
            fight::dispatch_watch(ram(), u32(std::strtoul(w, nullptr, 16)));
        const auto counts = ran; // a routine run as the original inside the port isn't a run of the original
        const u32 got = u32(fight::dispatch(ram(), addr, a.data(), u32(a.size()), floats.data(), u32(floats.size())).v0);
        ran = counts;
        fight::dispatch_set_outside(nullptr);
        ctx.sample();
        if (result)
            ctx.expect_eq(u64(v0), u64(got), [&] { return what + " result"; });
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 4; x += 4)
            if (const u32 o = rd32(orig, x), p = rd32(ram(), x); o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return what + " ram @" + hex32(x); });
            }
    }
    void close() {
        std::string line = "the original ran:";
        for (const auto& [a, n] : ran)
            line += " " + hex32(a) + "=" + std::to_string(n);
        ctx.note(line);
        std::string none = "without a port:";
        for (const auto& [a, n] : s_missing)
            none += " " + hex32(a) + "=" + std::to_string(n);
        ctx.note(none + "; trapped " + std::to_string(trapped));
        ctx.ee.clear_probes();
    }
};

u32 bits(float v) {
    u32 b;
    std::memcpy(&b, &v, 4);
    return b;
}

} // namespace

DIFF_TEST(replay_motion, "0x198130, the replay's poses between two filmed frames vs the port") {
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({0x198130u}, {0x198130u, 0x26A1F8u, 0x26A598u, 0x26A198u, 0x269F80u, 0x267770u, 0x267608u, 0x1897D0u, 0x26AB18u, 0x193AB8u, 0x1D58F0u}))
        return;
    const u32 now = rd32(b.state, kFilm + 4);
    if (now != kFilm + 0x8C && now != kFilm + 0xCC) {
        ctx.note("skipped: the image is not in a replay");
        return;
    }
    const u32 film = rd32(b.state, kFilm), at = rd32(b.state, film + 0xC), n = rd32(b.state, film + 0x14);
    ctx.note("film " + hex32(film) + " at " + std::to_string(at) + " end " + std::to_string(n) + " of " + std::to_string(rd32(b.state, film + 4)) +
             " cloth " + hex32(rd32(b.state, rd32(b.state, rd32(b.state, 0x2A9420) + 0xF08) + 0x1BC)) + " " +
             hex32(rd32(b.state, rd32(b.state, rd32(b.state, 0x2A9424) + 0xF08) + 0x1BC)));
    ctx.iterations = std::min(ctx.iterations, 200);
    auto& rng = ctx.rng;
    const u32 steps = rd32(b.state, film + 8), all = rd32(b.state, film);
    for (int it = 0; it < ctx.iterations; it++) {
        b.start = b.state;
        auto& s = b.start;
        const u32 back = all ? (at + all - u32(rng.range(0, 60))) % all : at;
        wr32(s, film + 0xC, back);
        wr32(s, now + 0x18, bits(rng.range(0, 9) == 0 ? 0.0f : float(rng.range(1, 1023)) / 1024.0f));
        wr32(s, 0x356068, u32(rng.range(0, 1)));
        if (all && rng.range(0, 2) == 0) { // another frame comes next
            const u32 to = steps + 0x50 * ((back + 1) % all), from = steps + 0x50 * ((back + all - u32(rng.range(2, 60))) % all);
            for (u32 k = 0; k < 0x50; k += 4)
                wr32(s, to + k, rd32(s, from + k));
        }
        if (rng.range(0, 3) == 0) // a held move
            wr16(s, rd32(s, rd32(s, 0x2A9420 + 4 * u32(rng.range(0, 1))) + 0xC0) + 0x14, 0x3875);
        if (rng.range(0, 3) == 0)
            wr32(s, now + 0xC, rd32(s, film + 4) - u32(rng.range(0, 2)));
        if (rng.range(0, 2) == 0)
            wr32(s, 0x2E0750, ~0u);
        b.run(0x198130, {u32(rng.range(0, 1))}, "it " + std::to_string(it));
    }
    b.close();
}

DIFF_TEST(cloth_normals, "0x26AC20 and 0x193AB8, the filmed cloth and its normals vs the port") {
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({}, {0x26AB18u, 0x193AB8u}))
        return;
    for (u32 i = 0; i < 2 && rd32(b.state, 0x357D38) == 4; i++) {
        const u32 f = rd32(b.state, 0x2A9420 + 4 * i), rig = f ? rd32(b.state, f + 0xF08) : 0, cloth = rig ? rd32(b.state, rig + 0x1BC) : 0;
        if (cloth == 0)
            continue;
        b.start = b.state;
        b.run(0x193AB8, {cloth}, "cloth " + std::to_string(i));
        for (u32 k = 0; k < 12; k++) { // a film of it: the nodes as they are, shaken
            b.start = b.state;
            wr32(b.start, 0x2E0750, ~0u);
            const u32 body = rd32(b.start, cloth + 0x1C), count = rd32(b.start, body + 0x1C), nodes = rd32(b.start, body + 0x24);
            const u32 frame = rd32(b.start, rd32(b.start, kFilm) + 4) - 1;
            const u32 to = 0x1D840C0 + 0x57E40 * i + 0x4B0 * ((rd32(b.start, 0x2E0748 + 4 * i) - (frame - 300)) % 300);
            for (u32 v = 0; v < count; v++)
                for (u32 c = 0; c < 3; c++) {
                    float p;
                    std::memcpy(&p, b.start.data() + nodes + 0x60 * v + 4 * c, 4);
                    wr32(b.start, to + 12 * v + 4 * c, bits(p + float(ctx.rng.range(-64, 64)) / 4.0f));
                }
            b.run(0x26AC20, {f}, "film " + std::to_string(i));
        }
    }
    b.close();
}

DIFF_TEST(stage_debris, "0x23F100, every kind of debris of the stage, and 0x23E9B8 vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({0x23EA40u, 0x269180u, 0x269248u, 0x23F100u}, {0x23F100u, 0x23EA40u, 0x23E9B8u, 0x209750u, 0x2336E8u, 0x269180u, 0x269248u, 0x233620u}))
        return;
    auto& rng = ctx.rng;
    constexpr u32 kAt = 0x1EFF000;
    const u32 stage = rd32(b.state, 0x357D5C);
    std::vector<u8> thrown;
    const auto flying = [](const std::vector<u8>& s) {
        std::vector<u32> nodes;
        for (u32 x = 0; x < kCompareEnd - 0x100; x += 16)
            if (rd32(s, x + 0x10) == 0x23E9B8 && rd32(s, x + 0x14) == rd32(s, x + 0xA4))
                nodes.push_back(x);
        return nodes;
    };
    b.start = b.state;
    for (u32 kind = 0; kind < 31; kind++)
        for (int k = 0; k < 6; k++) {
            if (k == 3)
                b.start = b.state; // the first three build up: the pieces and the nodes run short
            for (u32 c = 0; c < 3; c++)
                wr32(b.start, kAt + 4 * c, u32(rng.range(-3000, 3000)));
            for (u32 c = 0; c < 3; c++)
                wr16(b.start, kAt + 0x10 + 2 * c, u16(rng.range(-4096, 4096)));
            b.run(0x23F100, {kind, kAt}, "stage " + std::to_string(stage) + " kind " + std::to_string(kind));
            b.start = b.orig;
            if (thrown.empty() && b.ran[0x233620] != 0 && !flying(b.orig).empty())
                thrown = b.orig;
            std::memset(b.start.data() + kCompareEnd, 0, b.start.size() - kCompareEnd);
        }
    if (!thrown.empty()) { // the pieces' flight, each from its first frame
        const auto real = [&](double from, double to) { return ee::from_double(rng.uniform(from, to), ee::Round::Chop); };
        const std::vector<u32> nodes = flying(thrown);
        for (int pieces = 0; pieces < 40;) {
            const u32 node = nodes[u32(pieces) % nodes.size()];
            const std::string what = "piece " + std::to_string(pieces++);
            b.start = thrown;
            auto& s = b.start;
            wr32(s, node + 0x18, (rd32(s, node + 0x18) & 0x7FFFFFFF) | u32(rng.range(0, 1)) << 31);
            wr16(s, node + 0x96, u16(rng.range(2, 6)));
            if (rng.range(0, 2) == 0)
                wr32(s, node + 0x80, real(-3, 4)), wr32(s, node + 0x84, real(-3, 4));
            for (int f = 0; f < 6; f++) {
                if (f > 0 && rng.range(0, 1)) // past half a turn on any axis
                    for (u32 k = 0; k < 4; k++)
                        wr32(s, node + 0x40 + 4 * k, real(-7, 7));
                if (rng.range(0, 2) == 0) // near a floor
                    wr16(s, node + 0x9A, u16(rng.range(0, 2))), wr32(s, node + 0x9C, real(-3000, 3000)), wr32(s, node + 0xA0, real(-1, 0));
                b.run(0x239520, {node}, what + " frame " + std::to_string(f));
                b.start = b.orig;
                std::memset(b.start.data() + kCompareEnd, 0, b.start.size() - kCompareEnd);
            }
        }
    }
    if (!thrown.empty()) { // the pieces' end, as the node list calls it
        b.start = thrown;
        for (u32 x = 0, k = 0; x < kCompareEnd && k < 8; x += 16)
            if (rd32(thrown, x) == 0x23E9B8) {
                b.run(0x23E9B8, {x - 0x10}, "end");
                k++;
            }
    }
    b.close();
}

DIFF_TEST(stage_sound_waver, "0x221CF0, the sound of Tekken Force's third stage each frame, and 0x18CAF8 vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({}, {0x2246E8u, 0x297B30u}))
        return;
    auto& rng = ctx.rng;
    constexpr u32 kSound = 0x1EFF000, kBlock = 0x1EFE000, kZones = 0x1EFF100, kZone = 0x1EFF200;
    for (int k = 0; k < 200; k++) {
        auto& s = b.start;
        s = b.state;
        if (rd32(s, 0x357468) == 0) // an image from another mode
            std::memset(s.data() + kBlock - 0x1000, 0, 0x2000), wr32(s, 0x357468, kBlock - 0x790);
        wr32(s, rd32(s, 0x357468) + 0x790, rng.range(0, 9) == 0 ? 0 : kZones);
        wr32(s, kZones + 4, kZone);
        wr32(s, kZone + 0x4C, u32(rng.range(0, 9)));
        wr32(s, 0x356D80, u32(rng.range(0, 0xFFFF)));
        if (rng.range(0, 3) == 0)
            wr32(s, 0x357D44, 17);
        wr16(s, kSound + 4, k % 2 ? 0x117 : u16(rng.range(0, 0x120)));
        b.run(0x221CF0, {kSound}, "sound " + std::to_string(k));
        b.run(0x18CAF8, {u32(rng.range(0, 1))}, "aim " + std::to_string(k));
    }
    b.close();
}

DIFF_TEST(film_modes, "the film's modes: every routine their tables point at, and 0x267800, 0x267848 vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({}, {0x267478u, 0x2686A0u, 0x2684F0u, 0x268CB0u, 0x268CD8u}))
        return;
    const u32 film = rd32(b.state, kFilm);
    if (film == 0 || rd32(b.state, film + 8) == 0 || s32(rd32(b.state, film)) <= 0) {
        ctx.note("skipped: the image has no film yet");
        return;
    }
    auto& rng = ctx.rng;
    const u32 slots = rd32(b.state, film), at = rd32(b.state, film + 8);
    constexpr u32 kModes[] = {0x2DFBC0, 0x2DFBEC, 0x2DFC18, 0x2DFC44, 0x2DFC84};
    const auto shake = [&] {
        auto& s = b.start;
        s = b.state;
        const u32 used = rng.range(0, 4) == 0 ? 0 : u32(rng.range(1, s32(slots)));
        wr32(s, film + 4, used);
        for (u32 k = 0; k < 3; k++)
            wr32(s, film + 0xC + 4 * k, u32(rng.range(0, s32(slots) - 1)));
        for (u32 k = 0; k < slots; k++)
            wr32(s, at + 0x50 * k, rng.range(0, 40) == 0 ? 3u : u32(rng.range(0, 2)));
        wr32(s, 0x357598, u32(rng.range(0, 1)));
        wr32(s, 0x3575A0, u32(rng.range(0, 1)));
        for (u32 m : kModes) {
            const s32 frame = rng.range(0, 3) == 0 ? rng.range(0, 1) : rng.range(0, s32(slots));
            const float speed[] = {1.0f, 0.25f, -1.0f, 0.0f, 3.5f, -0.4f};
            wr32(s, m, film);
            wr32(s, m + 4, at + 0x50 * u32(rng.range(0, s32(slots) - 1)));
            wr32(s, m + 0xC, u32(frame));
            wr32(s, m + 0x10, u32(frame));
            wr32(s, m + 0x14, bits(float(frame) + float(rng.range(0, 1023)) / 1024.0f));
            wr32(s, m + 0x1C, bits(speed[rng.range(0, 5)]));
            wr32(s, m + 0x24, u32(rng.range(0, 1)));
        }
        wr32(s, kFilm + 4, kModes[rng.range(0, 4)]);
    };
    for (u32 m : kModes) {
        const u32 table = rd32(b.state, m + 0x28);
        for (u32 entry = 1; entry <= 8 && table != 0; entry++) {
            const u32 routine = rd32(b.state, table + 8 * entry + 4);
            const bool result = entry == 1 || entry == 7;
            for (int k = 0; k < (entry == 4 || entry == 8 ? 8 : 4) || (entry == 7 && k < 9); k++) {
                shake();
                b.run(routine, {m, entry == 7 ? u32(k) : kFilm}, hex32(routine), result);
            }
        }
    }
    for (int k = 0; k < 12; k++) {
        shake();
        b.run(0x267848, {film, u32(rng.range(0, s32(slots) + 1))}, "cut", true);
        shake();
        b.run(0x267800, {film, u32(rng.range(-3, 3))}, "move", true);
    }
    b.close();
}

DIFF_TEST(effect_nodes, "the routines an effect's pieces run each frame (sparks, dust, the sun's flare) vs the ports") {
    constexpr u32 kSprites[] = {0x2372A8, 0x2374D8, 0x237708, 0x237A40, 0x237D48, 0x2383A8, 0x238D10, 0x238AA0};
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({0x23BFF8u, 0x23C178u, 0x269180u, 0x269248u, 0x238AA0u, 0x23BA70u},
                {0x23C178u, 0x23BFF8u, 0x269180u, 0x269248u, 0x238AA0u, 0x23BA70u, 0x23A6B8u, 0x22CAB8u, 0x1861B0u, 0x2408D0u, 0x251BC0u, 0x215E60u, 0x1D4ED8u}))
        return;
    const u32 node = rd32(b.state, 0x1CD7C24);
    if (node == 0 || rd32(b.state, 0x357D38) != 4) {
        ctx.note("skipped: the image has no effects");
        return;
    }
    auto& rng = ctx.rng;
    std::vector<u32> banks, motions;
    for (u32 k = 0; k < 64; k++)
        if (const u32 at = 0x1CDAFA0 + 16 * k; rd32(b.state, at + 0xC) == 1) {
            banks.push_back(k);
            if (rd32(b.state, at + 8) != 0)
                motions.push_back(rd32(b.state, at + 8));
        }
    const auto real = [&](s32 low, s32 high, s32 over) { return bits(float(rng.range(low, high)) / float(over)); };
    const u32 who = rd32(b.state, 0x2A9420);
    const auto fresh = [&](u32 routine) {
        auto& s = b.start;
        s = b.state;
        if (rd32(s, node + 4) != 0)
            wr32(s, 0x1CD7C24, rd32(s, node + 4)); // taken, not free
        for (u32 k = 0; k < 0xC0; k += 4)
            wr32(s, node + k, 0);
        wr32(s, node + 8, routine);
        wr32(s, node + 0x18, (rng.range(0, 1) ? 0x80000000u : 0) | (rng.range(0, 1) ? 0x20000000u : 0) | (rng.range(0, 3) == 0 ? 0x80u : 0));
        wr16(s, node + 0x1C, u16(rng.range(0, 2)));
        for (u32 k = 0; k < 12; k += 4) {
            u32 near = rd32(s, who + 0xE00 + k);
            float f;
            std::memcpy(&f, &near, 4);
            const s32 off = rng.range(0, 2) == 0 ? 300 : 4000;
            wr32(s, node + 0x20 + k, bits(f + float(rng.range(-off, off))));
            wr32(s, node + 0x40 + k, real(1, 300, 100));
            wr32(s, node + 0x50 + k, real(-20000, 20000, 32));
        }
        wr32(s, node + 0x2C, bits(1.0f));
        wr32(s, node + 0x4C, bits(1.0f));
        wr32(s, node + 0x5C, bits(1.0f));
        wr32(s, node + 0x30, real(-3000, 3000, 1000));
        wr32(s, node + 0x34, real(-3000, 3000, 1000));
        wr32(s, node + 0x60, real(0, 400, 100));
        wr32(s, node + 0x64, rng.range(0, 5) == 0 ? bits(1.0f) : real(0, 99, 100));
        wr32(s, node + 0x68, rng.range(0, 3) == 0 ? 1 : banks[size_t(rng.range(0, s32(banks.size()) - 1))]);
        wr16(s, node + 0x6C, u16(rng.range(0, 2)));
        wr16(s, node + 0x6E, u16(rng.range(1, 200)));
        wr32(s, node + 0x70, real(0, 255, 1));
        if (!motions.empty())
            wr32(s, node + 0x80, motions[size_t(rng.range(0, s32(motions.size()) - 1))]);
        wr16(s, node + 0x84, u16(rng.range(0, 5)));
        wr16(s, node + 0x86, u16(rng.range(1, 30)));
        wr16(s, node + 0x88, u16(rng.range(0, 3)));
        wr16(s, node + 0x8A, u16(rng.range(0, 5)));
        wr16(s, node + 0x8E, u16(rng.range(0, 2)));
        for (u32 k = 0; k < 12; k += 4)
            wr32(s, node + 0x90 + k, real(-3000, 3000, 32));
        wr32(s, node + 0xA0, real(0, 3000, 100));
        wr32(s, node + 0xA4, real(0, 3000, 100));
        wr32(s, node + 0xA8, real(-3000, 3000, 1000));
        wr32(s, node + 0xAC, real(-3000, 3000, 1000));
        wr32(s, node + 0xB0, real(0, 3000, 1000));
        if (rng.range(0, 1)) { // the words of one just made; later the same place holds floats
            wr16(s, node + 0xB4, u16(rng.range(0, 400)));
            wr16(s, node + 0xB6, u16(rng.range(0, 255)));
            wr16(s, node + 0xB8, u16(rng.range(0, 20)));
        } else {
            wr32(s, node + 0xB4, real(0, 255, 1));
            wr32(s, node + 0xB8, real(0, 30, 100));
        }
        if (routine == 0x238AA0) {
            constexpr u8 kinds[] = {0x1C, 0x1B, 0x1D, 0x2E};
            wr16(s, node + 0xB8, u16(rng.range(0, 20)));
            s[node + 0xBA] = kinds[rng.range(0, 3)];
        }
        wr32(s, node + 0xBC, real(0, 200, 100));
        wr32(s, rd32(s, kFilm + 4) + 0x20, rng.range(0, 6) != 0);
        wr32(s, 0x357A5C, rng.range(0, 9) == 0 ? 0 : 0x180);
        wr32(s, 0x357A58, 0x1CD47A0);
    };
    for (u32 routine : kSprites) {
        if ((routine == 0x2372A8 || routine == 0x2374D8) && motions.empty())
            continue;
        for (int it = 0; it < 40; it++) {
            fresh(routine);
            b.run(routine, {node}, hex32(routine));
            for (int k = 0; k < 3; k++) { // and on from there
                b.start = b.orig;
                std::memset(b.start.data() + kCompareEnd, 0, b.start.size() - kCompareEnd);
                b.run(routine, {node}, hex32(routine) + " on");
            }
        }
    }
    // The flare, on its own and with its rings made; the whole list as it is.
    b.start = b.state;
    b.run(0x2408D0, {}, "sun", true);
    for (int it = 0; it < 8; it++) {
        fresh(0x2409F0);
        wr16(b.start, node + 0x1C, it < 4 ? 0 : 1);
        if (it >= 4) // the sun ahead of the camera, or a little to the side
            for (u32 k = 0; k < 12; k += 4)
                wr32(b.start, 0x2D3580 + k, real(-30000, 30000, 1));
        b.run(0x2409F0, {node}, "flare");
        b.start = b.orig;
        wr16(b.start, node + 0x1C, u16(it & 1));
        wr16(b.start, node + 0x1E, u16(it));
        b.run(0x240928, {node}, "ring");
    }
    b.close();
}

DIFF_TEST(motion_file_frame, "0x1861B0, a motion file's frame as places and turns, between two frames too, vs the port") {
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({}, {0x186138u, 0x252D38u, 0x252B88u}))
        return;
    auto& rng = ctx.rng;
    for (u32 k = 0; k < 64; k++) {
        const u32 at = 0x1CDAFA0 + 16 * k, motion = rd32(b.state, at + 8);
        if (rd32(b.state, at + 0xC) != 1 || motion == 0)
            continue;
        const s32 last = s32(rd16(b.state, motion + (rd16(b.state, motion + 2) * 4) + 8)) + 40;
        for (int it = 0; it < 10; it++) {
            b.start = b.state;
            const float frame = float(rng.range(0, last)) + (it & 1 ? float(rng.range(0, 1023)) / 1024.0f : 0.0f);
            const u32 a = bits(frame);
            b.floats = {a};
            b.run(0x1861B0, {0x1CD7F20, motion + (it == 9 ? 1u : 0u), it == 8 ? 40u : 0u}, "sheet " + std::to_string(k), true);
            b.floats.clear();
        }
    }
    b.close();
}

DIFF_TEST(stage_scene, "0x201908 and the routines that move the stage's objects vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({0x201500u}, {0x201500u, 0x2013E0u, 0x2012F8u, 0x1D6740u, 0x1D5750u, 0x1D57C0u}))
        return;
    auto& rng = ctx.rng;
    const u32 place = 0x1CD7C80; // scratch for the plain helper: overwritten in both
    for (int it = 0; it < 40; it++) {
        b.start = b.state;
        for (u32 k = 0; k < 16; k += 4)
            wr32(b.start, place + k, bits(float(rng.range(-6283, 6283)) / 1000.0f));
        b.run(0x1D6740, {place + 0x10, place}, "turn");
    }
    b.start = b.state;
    b.run(0x201908, {0}, "scene");
    const u32 which[] = {0};
    const u32 scene = rd32(b.state, 0x357D38) == 4 ? u32(fight::dispatch(b.state, 0x209E58, which, 1).v0) : 0;
    const u32 first = scene ? rd32(b.state, scene + 0x40) : 0, count = scene ? rd32(b.state, scene + 0x3C) : 0;
    u32 moved = 0;
    for (u32 k = 0; k < count && count < 0x400; k++) {
        const u32 o = first + 0x80 * k, motion = rd32(b.state, o + 0x70);
        if (s16(rd16(b.state, o + 0x48)) < 0 || motion == 0)
            continue;
        if (rd32(b.state, motion + 0x24) == 0 || ++moved > 12)
            continue;
        for (u32 state = 0; state < 4; state++) {
            b.start = b.state;
            b.start[o + 0x5D] = u8(state);
            b.start[o + 0x5E] = u8(state + 1);
            for (int pass = 0; pass < 6; pass++) {
                b.run(0x201908, {0}, "object " + std::to_string(k) + " to " + std::to_string(state));
                b.start = b.orig;
                std::memset(b.start.data() + kCompareEnd, 0, b.start.size() - kCompareEnd);
                if (pass == 3 && s16(rd16(b.start, motion + 0x28)) > 1)
                    wr16(b.start, motion + 0x28, 1); // straight to the end of it
            }
        }
        for (u8 kind = 1; kind < 0x13; kind++) { // each way to move, given to this object
            b.start = b.state;
            b.start[motion + 0x2A] = b.start[motion + 0x2B] = 1;
            b.start[o + 0x5D] = b.start[o + 0x5E] = 1;
            b.start[motion + 0x2C] = kind;
            wr16(b.start, motion + 0x28, u16(rng.range(1, 3)));
            for (u32 v = 0; v < 12; v += 4) {
                wr32(b.start, motion + v, bits(float(rng.range(-900, 900)) / 32.0f));
                wr32(b.start, motion + 0x10 + v, bits(float(rng.range(-900, 900)) / 1024.0f));
            }
            b.run(0x201500, {o, motion}, "kind " + std::to_string(kind));
        }
    }
    ctx.note("objects with a motion: " + std::to_string(moved) + " of " + std::to_string(count));
    b.close();
}

DIFF_TEST(fight_moments, "what a KO, a wall, the other fighters and the continue scene ask for vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    if (!b.open({0x241CA8u, 0x23C178u, 0x267498u, 0x2695B0u, 0x1A1188u, 0x23BA70u}, {0x241CA8u, 0x23C178u, 0x267498u, 0x2695B0u, 0x1A1188u, 0x23BA70u, 0x20CAB8u, 0x259E00u, 0x1847D0u}))
        return;
    auto& rng = ctx.rng;
    const u32 f1 = rd32(b.state, 0x2A9420), f2 = rd32(b.state, 0x2A9424);
    if (f1 == 0 || f2 == 0 || rd32(b.state, 0x357D38) != 4 || rd32(b.state, f1 + 0xC0) == 0) {
        ctx.note("skipped: no fight in the image");
        return;
    }
    for (u32 f : {f1, f2}) // the throw's move when the image has none
        if (rd32(b.state, f + 0x334) == 0)
            wr32(b.state, f + 0x334, rd32(b.state, f + 0xC0));
    const auto real = [&](s32 low, s32 high, s32 over) { return bits(float(rng.range(low, high)) / float(over)); };
    auto& s = b.start;
    constexpr u16 kMoves[] = {0x3C6E, 0x546E, 0x786E, 0x63DC, 0x63DD, 0x8772, 0xCFB2, 0x3D0, 0x3D3, 0x1234};
    constexpr u32 kStages[] = {1, 3, 4, 5};
    for (int it = 0; it < 200; it++) {
        s = b.state;
        const u32 who = rng.range(0, 1) ? f1 : f2;
        s[f1 + 0x19B] = who == f1;
        wr16(s, rd32(s, who + 0xC0) + 0x14, kMoves[rng.range(0, 9)]);
        wr16(s, who + 0x40, rng.range(0, 1) ? 8 : 0x14);
        wr32(s, 0x357D5C, kStages[rng.range(0, 3)]);
        wr32(s, 0x3577E0, u32(rng.range(0, 4)));
        b.run(0x1A8A78, {f1, f2, u32(rng.range(0, 7) == 0 ? 0x10 : rng.range(0, 3) ? 7 : 8)}, "ko place");
    }
    const u32 crowd = 0x1CE2320; // the fighters' records, the players' among them
    for (int it = 0; it < 12; it++) {
        s = b.state;
        for (u32 k = 0; k < 4 && it; k++)
            wr32(s, crowd + 0xF20 * k + 0x4C, u32(rng.range(0, 4)));
        b.run(0x1A8710, {}, "crowd places");
        wr32(s, 0x357D5C, it & 1);
        b.run(0x1BAEB0, {}, "crowd hide");
        b.run(0x1BAF18, {}, "crowd near");
    }
    for (u32 at : {0x26AC00u, 0x247FF0u, 0x246E50u, 0x1E8860u}) {
        s = b.state;
        b.run(at, {}, hex32(at));
    }
    b.run(0x2695B0, {f1, f2}, "film roots");
    b.run(0x2695B0, {f2, f1}, "film roots");
    for (int it = 0; it < 60; it++) {
        s = b.state;
        const u32 a = it & 1 ? f1 : f2, o = it & 1 ? f2 : f1;
        wr32(s, a + 0x4C, it < 40 ? (it & 2 ? 6 : 0) : u32(rng.range(0, 9)));
        for (u32 at : {0x14u, 0x1Cu, 0xE00u, 0xE08u, 0u, 8u})
            wr32(s, o + at, real(-90000, 90000, 32));
        wr16(s, o + 0xE, u16(rng.range(0, 65535)));
        wr16(s, a + 0x94, u16(rng.range(1, 20)));
        b.run(0x1A1188, {a, o, u32(it % 7 == 0)}, "throw meets");
        b.run(0x2161A8, {u32(rng.range(0, 65535)), 0x1CD7C80}, "turn y");
        wr16(s, a + 0x90, u16(rng.range(0, 2)));
        b.run(0x21F3E0, {0x1CD7C00, a, o, u32(rng.range(0, 60))}, "history side");
        wr32(s, 0x1CD7C80, real(-90000, 90000, 32));
        wr32(s, 0x1CD7C84, real(-90000, 90000, 32));
        wr32(s, 0x1CD7C88, real(-90000, 90000, 32));
        b.run(0x241CA8, {u32(it & 1), 0x1CD7C80, u32(s32(s16(rng.range(-32768, 32767))))}, "wall sparks");
    }
    for (int it = 0; it < 200; it++) {
        s = b.state;
        const u32 a = it & 1 ? f1 : f2;
        wr16(s, a + 0x15A, u16(rng.range(0, 4)));
        wr16(s, a + 0x286, u16(rng.range(-20, 20)));
        wr16(s, a + 0x158, u16(rng.range(0, 4)));
        wr32(s, a + 0x644, real(-400, 4000, 8));
        wr32(s, a + 0x690, u32(rng.range(-300, 300)));
        wr32(s, a + 0xE04, real(-90000, 3000, 32));
        wr32(s, a + 0xC8, u32(rng.range(0, 7)));
        wr16(s, a + 0x94, u16(rng.range(1, 60)));
        if (rng.range(0, 1))
            wr32(s, a + 0xC0, rd32(s, a + 0x334));
        const u32 hit = 0x1CD7C80, push = 0x1CD7CC0, pp = rd32(s, a + 0x338);
        wr16(s, a + 0x32C, u16(rng.range(0, 1)));
        if (pp == 0 || rng.range(0, 1)) {
            wr32(s, a + 0x338, hit);
            wr32(s, hit, push);
            wr16(s, hit + 0x1C, u16(rng.range(0, 65535)));
            wr16(s, hit + 0x28, u16(rng.range(0, 65535)));
            for (u32 k = 0; k < 12; k += 2)
                wr16(s, push + k, u16(rng.range(0, 65535)));
        }
        b.run(0x1B1550, {a}, "jump aim");
    }
    s = b.state;
    b.run(0x1E0220, {0x2A8BF8}, "continue", true);
    b.close();
}

DIFF_TEST(fight_end, "the states after a fight, each mode's end of a match and the record tables vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({0x266F50u, 0x1E91B0u, 0x22BAF8u}, {0x266F50u, 0x1E91B0u, 0x22BAF8u, 0x1EA788u, 0x1FBA10u, 0x1FBBC0u, 0x1EC100u, 0x198DD0u, 0x222620u, 0x19AA48u, 0x1FDAC8u, 0x1EC248u, 0x1DE6E0u}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    constexpr u32 g = 0x2A8BF8;
    const u32 f1 = rd32(b.state, 0x2A9420), f2 = rd32(b.state, 0x2A9424);
    if (f1 == 0 || f2 == 0 || rd32(b.state, 0x357D38) != 4) {
        ctx.note("skipped: no fight in the image");
        return;
    }
    const auto fresh = [&] {
        s = b.state;
        s[g + 0x2C] = u8(rng.range(0, 4)); // how the match ended, who won, who lost, who plays
        s[g + 0x2D] = u8(rng.range(0, 1));
        s[g + 0x2E] = u8(1 - s[g + 0x2D]);
        s[g + 0x29] = u8(rng.range(0, 1));
        s[g + 0x27] = u8(rng.range(0, 3));
        s[g + 0x28] = u8(rng.range(0, 3));
        s[g + 0x24] = u8(rng.range(1, 10));
        wr32(s, g + 0x30, u32(rng.range(0, 10)));
        wr32(s, g + 0x38, u32(rng.range(0, 9000)));
        wr32(s, g + 0x40, u32(rng.range(0, 90000)));
        wr32(s, 0x357860, u32(rng.range(990, 1000)));
        for (u32 f : {f1, f2})
            s[f + 0x19D] = u8(rng.range(0, 1));
        for (u32 at : {0x14u, 0x15u, 0x16u})
            s[g + at] = u8(rng.range(0, 1));
    };
    const auto team = [&] {
        s[g + 0x68] = u8(rng.range(0, 7));
        for (u32 k = 0; k < 2; k++) {
            s[g + 0x72 + 13 * k] = u8(rng.range(0, 4));
            s[g + 0x75 + 13 * k] = u8(rng.range(1, 6));
        }
    };
    for (int it = 0; it < 30; it++) {
        for (u32 end : {0x1E8C38u, 0x1E95D8u, 0x1E8E80u, 0x1E91B0u, 0x1E99E8u, 0x1E9808u, 0x1E8D70u, 0x1E8DE8u, 0x1E9668u}) {
            fresh();
            if (end == 0x1E91B0)
                team();
            if (end == 0x1E99E8)
                wr32(s, g + 0x50, u32(rng.range(0, 60)));
            b.run(end, {g}, hex32(end));
        }
        fresh();
        for (u32 k = 0; k < 21; k++)
            wr32(s, g + 0x68 + 4 * k, u32(rng.range(0, 3)));
        b.run(0x266F50, {}, "survival page");
        b.run(0x265660, {}, "team page");
        b.run(0x266CF0, {}, "time page");
        b.run(0x1DE6E0, {u32(it & 1)}, "in a row");
        b.run(0x1BB6D0, {}, "entrance");
        const u32 slot = u32(rng.range(0, 21));
        for (u32 place : {0x1EA190u, 0x1EA330u, 0x1EA650u})
            b.run(place, {slot, u32(rng.range(0, 3) ? rng.range(0, 60000) : rng.range(0, 40))}, hex32(place), true);
        b.run(0x1EA788, {u32(rng.range(0, 5)), slot, u32(rng.range(0, 1) ? rng.range(0, 2000) : 5000000), u32(rng.range(-1, 21))}, "record");
        b.run(0x1FBA10, {u32(rng.range(0, 5)), slot, u32(rng.range(0, 1))}, "name entry");
        for (u32 mark : {0x1EC450u, 0x1EC4B0u, 0x1EC248u, 0x1EC3B0u})
            b.run(mark, {slot}, hex32(mark));
        b.start = b.orig; // and once more, already won
        std::memset(b.start.data() + kCompareEnd, 0, b.start.size() - kCompareEnd);
        b.run(0x1EC248, {slot}, "unlocks again");
    }
    for (int it = 0; it < 6; it++)
        for (u32 state : {0x1E0018u, 0x1DEC70u, 0x1DEBC8u, 0x1E04C0u, 0x1DFF88u, 0x1E0580u, 0x1E00D8u, 0x1E0128u, 0x1E02B0u, 0x1E03E8u, 0x1E0430u, 0x1E05C0u}) {
            fresh();
            constexpr u32 kModes[] = {1, 2, 10, 9, 4, 2};
            wr32(s, g, kModes[it]);
            wr32(s, 0x356008, it & 1 ? 0xB4 : 0x20);
            wr32(s, 0x35788C, u32(rng.range(0, 3)));
            s[g + 0xD] = u8(rng.range(0, 1));
            s[0x3564B8] = u8(it >= 3);
            if (state == 0x1E0018 && it == 2)
                s[0x3564B8] = 1;
            if (state == 0x1E0580 && it < 4)
                wr32(s, 0x1CCAB40, 0);
            wr16(s, 0x3578B4, u16(rng.range(0, 900)));
            if (state == 0x1DEBC8)
                wr32(s, 0x357D44, 22);
            b.run(state, {g}, hex32(state), true);
        }
    b.close();
}

DIFF_TEST(start_frames, "0x1DE2C8 and 0x1DDF80, Start and Start + Select in every mode, vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x2248A0u, 0x201D48u}))
        return;
    auto& rng = ctx.rng;
    for (int it = 0; it < 400; it++) {
        auto& s = b.start;
        s = b.state;
        const auto pick = [&](std::initializer_list<u32> v) { return v.begin()[rng.range(0, int(v.size()) - 1)]; };
        wr32(s, 0x357D38, u32(rng.range(0, 13)));
        wr32(s, 0x357D44, pick({0, 1, 2, 3, 13}));
        wr32(s, 0x2A8BF8, pick({0, 1, 2, 3, 10}));
        wr32(s, 0x1CCAB44, u32(rng.range(0, 1)));
        wr32(s, 0x357828, pick({0, 1})); // a side lost: gp-0x5348
        wr32(s, 0x357D94, pick({0, 0, 1}));
        s[0x1CD58C1] = u8(rng.range(0, 9) == 0);
        s[0x3564B8] = u8(rng.range(0, 1)), s[0x357890] = u8(pick({0, 13}));
        for (u32 p = 0; p < 2; p++) {
            wr32(s, 0x357870 + 4 * p, rng.range(0, 3) == 0);
            wr32(s, 0x357D84 + 4 * p, u32(rng.range(0, 1)));
            wr32(s, 0x356020 + 4 * p, pick({0, 0x900, 0x904, 0x800, 0x940}));
            wr32(s, 0x356028 + 4 * p, pick({0, 0x800, 0x100, 0x40, 0x900}));
        }
        b.run(it & 1 ? 0x1DDF80 : 0x1DE2C8, {}, "case " + std::to_string(it));
    }
    b.close();
}

DIFF_TEST(paused_frames, "0x1A9B60, a frame of a paused fight, vs the port (a fight's RAM)") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x2248A0u}))
        return;
    auto& rng = ctx.rng;
    for (int it = 0; it < 300; it++) {
        auto& s = b.start;
        s = b.state;
        const auto pick = [&](std::initializer_list<u32> v) { return v.begin()[rng.range(0, int(v.size()) - 1)]; };
        for (u32 p = 0; p < 2; p++) {
            s[rd32(s, 0x2A9420 + 4 * p) + 0x19D] = u8(rng.range(0, 1));
            wr32(s, 0x356028 + 4 * p, pick({0, 0x800, 0x40, 0x1000}));
        }
        wr32(s, 0x3580B4, pick({0, 0, 0xFF}));
        wr32(s, 0x3580B8, u32(rng.range(-1, 2)));
        wr32(s, 0x3580BC, pick({0, 0, 0, 1}));
        wr32(s, 0x3580C0, pick({0, 0, 1}));
        wr32(s, 0x3580C4, pick({0, 1}));
        wr32(s, 0x3580C8, pick({0, 0, 0, 1}));
        wr32(s, 0x3580CC, u32(rng.range(0, 1)));
        b.run(0x1A9B60, {}, "case " + std::to_string(it));
        // Its lines: every kind, line, question and button.
        wr32(s, 0x2A8BF8, u32(rng.range(0, 9)));
        wr32(s, 0x3560AC, u32(rng.range(0, 1))), wr32(s, 0x3580DC, u32(rng.range(0, 1)));
        wr32(s, 0x3580D8, u32(rng.range(0, 4))), wr32(s, 0x3580D4, pick({0, 1, 15, 16}));
        wr32(s, 0x3577E8, u32(rng.range(0, 4)));
        for (u32 at : {0x356028u, 0x35602Cu, 0x356030u, 0x356034u, 0x356054u, 0x356058u})
            wr32(s, at, pick({0, 0x1000, 0x2000, 0x4000, 0x8000, 0x40, 0x40, 0x10}));
        b.run(0x1A9450, {pick({0, 0, 0, 1}), pick({0, 1, 1, 1})}, "lines " + std::to_string(it));
    }
    b.close();
}

// The pause menu's page (0), the page of the buttons (1) or the plain one (2), open for many frames.
void run_pause_page(DiffContext& ctx, u32 page) {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x2248A0u}))
        return;
    auto& rng = ctx.rng;
    const auto pick = [&](std::initializer_list<u32> v) { return v.begin()[rng.range(0, int(v.size()) - 1)]; };
    const auto step = [&](u32 addr, const std::string& what) {
        b.run(addr, {}, what, addr == 0x2729B0 || addr == 0x1E2A98);
        std::memcpy(b.start.data(), b.orig.data(), kCompareEnd); // and on from there
    };
    for (int run = 0; run < 5; run++) {
        auto& s = b.start;
        s = b.state;
        wr32(s, 0x1E346D8, page == 1), wr32(s, 0x1E346D4, page == 2);
        wr32(s, 0x2A8BF8, u32((run * 9 + int(rng.range(0, 1))) % 10));
        s[0x1E346EC] = u8(run % 3);
        const std::string name = "run " + std::to_string(run);
        step(0x2702B0, name + " open");
        for (int f = 0; f < 30; f++) {
            for (u32 p = 0; p < 2; p++) {
                wr32(s, 0x356020 + 4 * p, pick({0, 0, 0x2000, 0x8000, 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80}));
                wr32(s, 0x356028 + 4 * p, pick({0, 0, 0, 0x40, 0x80}));
                wr32(s, 0x356030 + 4 * p, pick({0, 0, 0x1000, 0x4000, 0x4000, 0x2000, 0x8000}));
                wr32(s, 0x1CC9C8C + 0x14 * p, pick({2, 2, 2, 1})); // a pad with or without rumble
            }
            s[0x1E346BD] = u8(rng.range(0, 1)), s[0x1E346BF] = s[0x1E346BE], s[0x1E346BE] = u8(rng.range(0, 4));
            wr32(s, 0x357678, u32(rng.range(0, 1))), wr32(s, 0x357674, u32(rng.range(0, 1)));
            const std::string at = name + " frame " + std::to_string(f);
            step(0x2729B0, at + " slide");
            if (f >= 17) {
                if (page == 1)
                    step(0x1E2A98, at + " buttons");
                step(0x2705E0, at + " page");
            }
        }
    }
    b.close();
}

DIFF_TEST(pause_page, "0x2702B0, 0x2729B0, 0x2705E0: the pause menu's page vs the ports (a fight's RAM)") { run_pause_page(ctx, 0); }
DIFF_TEST(pause_page_keys, "0x271AA0, 0x1E2A98: the page of the buttons vs the ports (a fight's RAM)") { run_pause_page(ctx, 1); }
DIFF_TEST(pause_page_plain, "0x273468: the page without lines vs the ports (a fight's RAM)") { run_pause_page(ctx, 2); }

DIFF_TEST(move_list_frames, "0x1AB240, the paused fight's list of moves scrolled for many frames, vs the ports (a fight's RAM)") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x2248A0u}))
        return;
    auto& rng = ctx.rng;
    const auto pick = [&](std::initializer_list<u32> v) { return v.begin()[rng.range(0, int(v.size()) - 1)]; };
    for (int run = 0; run < 8; run++) {
        auto& s = b.start;
        s = b.state;
        const u32 one = rd32(s, 0x2A9420), two = rd32(s, 0x2A9424);
        s[one + 0x19D] = 0, s[two + 0x19D] = u8(run & 1); // both sides of the page, or one
        if (rd32(s, 0x2A8BF8) == 7)
            wr32(s, 0x2AF1F8, run >= 4 ? 2 : 0); // practice's choice of moves to record
        if (run == 7)
            wr16(s, one + 0x42, 0x12); // the character without moves of its own
        for (int f = 0; f < 36; f++) {
            for (u32 p = 0; p < 2; p++) {
                const u32 way = pick({0, 0x1000, 0x4000, 0x4000, 0x4000, 0x2000, 0x2000, 0x8000});
                wr32(s, 0x356020 + 4 * p, way | pick({0, 0, 4, 8}));
                wr32(s, 0x356028 + 4 * p, pick({0, 0, 0, 0, 0x40, 0x100, 0x10, 0x20}));
                wr32(s, 0x356030 + 4 * p, way), wr32(s, 0x356038 + 4 * p, way);
            }
            s[0x1CD58C1] = u8(rng.range(0, 19) == 0);
            for (u32 k = 0; k < 3; k++) // the frame's queues start empty: the packets, the icons, the text
                wr32(s, 0x1D40E80 + 4 * k, rd32(b.state, 0x1D40E80 + 4 * k));
            for (u32 k = 0; k < 5; k++)
                std::memcpy(s.data() + 0x36B550 + 0x230 * k, b.state.data() + 0x36B550 + 0x230 * k, 0x230);
            wr32(s, 0x1CD07A0, rd32(b.state, 0x1CD07A0));
            for (u32 p = 0; p < (run & 1 ? 1u : 2u); p++) {
                b.run(0x1AB240, {p ? two : one, p ? one : two}, "run " + std::to_string(run) + " frame " + std::to_string(f));
                std::memcpy(s.data(), b.orig.data(), kCompareEnd);
            }
        }
    }
    b.close();
}

DIFF_TEST(ending_frames, "main mode 9, the champion's screen and the staff's names, and the screens before the title vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x22BAF8u, 0x1FE0A8u, 0x264DB8u, 0x265048u, 0x264D48u, 0x228580u, 0x1E9C98u, 0x24F090u, 0x1F0198u}))
        return;
    if (rd32(b.state, 0x2A9420) == 0 || rd32(b.state, 0x2A9424) == 0) {
        ctx.note("skipped: no fighters in the image");
        return;
    }
    auto& rng = ctx.rng;
    auto& s = b.start;
    const auto from = [&](u32 mode, u32 state) {
        s = b.state;
        wr32(s, 0x357D38, mode);
        wr32(s, 0x357D44, state);
        wr32(s, 0x357D48, 0x1F);
    };
    const auto on = [&] {
        s = b.orig;
        std::memset(s.data() + kCompareEnd, 0, s.size() - kCompareEnd);
        wr32(s, 0x1CD07A0, 0x1CD07A8); // the drawing rewinds the text queue
        for (u32 k = 0; k < 12; k += 4) // and the frame's end the packets
            wr32(s, 0x1D40E80 + k, rd32(b.state, 0x1D40E80 + k));
    };
    for (int it = 0; it < 6; it++)
        for (u32 state = 0; state < 9; state++) {
            from(9, state);
            constexpr u32 kModes[] = {0, 2, 1, 7, 9, 0};
            wr32(s, 0x2A8BF8, kModes[it]);
            wr32(s, 0x3578BC, u32(rng.range(0, 200)));
            wr32(s, 0x3578C0, u32(rng.range(0, 1) ? rng.range(58, 63) : rng.range(-1, 2)));
            wr32(s, 0x3578C4, u32(rng.range(0, 1)));
            wr32(s, 0x2A8C38, u32(rng.range(0, 400000)));
            wr32(s, 0x357938, u32(rng.range(0, 1)));
            if (it >= 4)
                s[0x356978] = 0;
            b.run(0x1EB908, {}, "ending " + std::to_string(state));
        }
    // The staff's names from their first step to the last, the long waits cut short.
    from(9, 5);
    wr32(s, 0x2A8BF8, 2);
    b.run(0x265140, {}, "setup");
    on();
    b.run(0x265190, {}, "start");
    for (int fr = 0; fr < 560; fr++) {
        on();
        const u32 step = rd32(s, 0x1D83E48);
        if ((step == 3 || step == 7) && fr % 8 == 0)
            wr32(s, 0x1D83E4C, step == 3 ? 1 : 0x21D);
        if (fr == 500) // near the last name
            for (u32 e = 0x32BF50; e < 0x32E000; e += 8)
                if ((rd32(s, e + 4) & 0xF) == 5) {
                    wr32(s, 0x1D83E54, e - 0x18);
                    break;
                }
        b.run(0x2653F8, {}, "names " + std::to_string(fr));
    }
    ctx.note("the names end in step " + std::to_string(rd32(b.orig, 0x1D83E48)));
    for (int it = 0; it < 4; it++) {
        from(9, 5);
        wr32(s, 0x1D83E48, 6 + (it & 1));
        wr32(s, 0x356028, 0x800);
        wr32(s, 0x35602C, 0x800);
        b.run(0x2653F8, {}, "skipped");
        for (u32 state = 0; state < 6; state++)
            for (u32 mode : {1u, 5u}) {
                from(mode, state);
                wr32(s, 0x357D40, u32(it & 1 ? 2 : 0));
                wr32(s, 0x356008, u32(it == 0 ? 10 : it == 1 ? 60 : it == 2 ? 0x169 : 0xB4));
                wr32(s, 0x35689C, u32(rng.range(0, 8)));
                wr32(s, 0x357D94, u32(it & 1));
                b.run(mode == 1 ? 0x1E0728 : 0x1E1208, {}, "opening " + std::to_string(mode) + "/" + std::to_string(state));
            }
    }
    b.close();
}

// Main mode 7. The drawing needs the select's own layout: a state of the select (docs/specs/quick_select.md §5).
DIFF_TEST(quick_select_frames, "main mode 7, the quick character select, and its drawing vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x22BAF8u, 0x236018u, 0x2368E8u, 0x236848u, 0x2248A0u, 0x2024A0u, 0x202598u, 0x197888u, 0x224C60u, 0x224B58u, 0x222F60u, 0x222EF0u, 0x222F80u,
                     0x1E50A0u, 0x1E22A0u, 0x197A88u}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const u32 game = 0x2A8BF8, sel = 0x36C410, one = 0x36C340, two = one + 0x68;
    const bool drawn = rd32(b.state, 0x357D38) == 7 && rd32(b.state, 0x357D44) >= 2;
    static constexpr u32 kModes[] = {4, 3, 5, 6, 4, 9, 0, 2, 7, 8, 1, 10};
    // The time of the buttons: often nothing, else a way or a choice.
    const auto pads = [&] {
        static constexpr u32 kPads[] = {0, 0x1000, 0x2000, 0x4000, 0x8000, 0x10, 0x20, 0x40, 0x80, 0x100, 0x800, 0x80};
        for (u32 k = 0; k < 2; k++) {
            const u32 pad = kPads[rng.range(0, 11)];
            wr32(s, 0x356028 + 4 * k, pad);
            wr32(s, 0x356030 + 4 * k, rng.range(0, 3) ? pad : kPads[rng.range(1, 4)]);
        }
    };
    const auto fresh = [&](u32 mode) {
        s = b.state;
        wr32(s, 0x357D38, 7);
        wr32(s, 0x357D48, 0x1F);
        wr32(s, game, mode);
        s[0x2A8C06] = u8(rng.range(0, 2) == 0);
        s[game + 0x2A] = u8(rng.range(0, 1));
        for (u32 k = 0; k < 2; k++) {
            const u32 p = one + 0x68 * k;
            for (u32 w = 0; w < 0x68; w += 4)
                wr32(s, p + w, 0);
            wr32(s, p, u32(rng.range(0, 19)));
            s[p + 0x23] = u8(k);
            wr32(s, p + 0x24, 0x7FFFF);
            wr32(s, p + 4, u32(rng.range(0, 18)));
            wr32(s, p + 0x64, k);
            wr32(s, 0x3578A0 + 4 * k, u32(rng.range(0, 60)));
            s[game + 0x75 + 13 * k] = u8(rng.range(1, 8));
        }
        wr32(s, sel + 8, 0x708);
    };
    const auto on = [&] {
        s = b.orig;
        std::memset(s.data() + kCompareEnd, 0, s.size() - kCompareEnd);
        wr32(s, 0x1CD07A0, 0x1CD07A8);
        for (u32 k = 0; k < 12; k += 4)
            wr32(s, 0x1D40E80 + k, rd32(b.state, 0x1D40E80 + k));
    };
    const auto draw = [&](const std::string& name) {
        if (!drawn)
            return;
        on();
        if (rng.range(0, 4) == 0)
            wr32(s, 0x1E374F0 + 12 * u32(rng.range(0, 19)), 3);
        b.run(0x27F9A8, {}, name + " draw");
    };
    for (u32 mode : kModes) {
        const std::string name = "quick " + std::to_string(mode);
        fresh(mode);
        b.run(0x1E68D8, {sel, one}, name + " start");
        on();
        b.run(0x1E5808, {sel, one, 1}, name + " random");
        for (int fr = 0; fr < 22; fr++) { // from the start, whatever the pads do
            on();
            pads();
            if (fr == 18)
                wr32(s, sel + 8, 20); // the time is up
            b.run(0x1E67B8, {sel, one}, name + " " + std::to_string(fr));
            if (fr % 8 == 7)
                draw(name);
        }
        for (u32 state = 0; state < 17; state++) { // each state by itself
            fresh(mode);
            for (u32 k = 0; k < 2; k++) {
                const u32 p = one + 0x68 * k, team = u32(rng.range(1, 8));
                s[p + 0x20] = s[p + 0x21] = u8(k == 0 ? state : rng.range(0, 16));
                wr32(s, p + 8, u32(rng.range(0, 18)));
                wr32(s, p + 0x10, u32(rng.range(0, 60)));
                wr32(s, p + 0x14, u32(rng.range(0, 60)));
                wr32(s, p + 0x18, rng.range(0, 1) ? rd32(s, p + 0x10) : 5);
                wr32(s, p + 0x1C, u32(rng.range(0, 2)));
                wr32(s, p + 0x24, u32(rng.range(0, 0x7FFFF)) | 0x30);
                wr32(s, p + 0x34, team);
                const u32 taken = u32(rng.range(0, s32(team)));
                wr32(s, p + 0x38, taken);
                for (u32 m = 0; m < 8; m++)
                    wr32(s, p + 0x40 + 4 * m, m < taken ? u32(rng.range(0, 60)) : ~0u);
                wr32(s, p + 0x60, u32(rng.range(1, 150)));
            }
            b.run(0x1E5768, {sel}, name + " stages");
            s = b.orig;
            wr32(s, sel + 0x80, u32(rng.range(0, s32(rd32(s, sel + 0x88)) - 1)));
            wr32(s, sel + 0x84, u32(rng.range(0, 2)));
            wr32(s, sel + 0x10, u32(rng.range(0, 3)));
            wr32(s, sel + 0x94, u32(rng.range(0, 2)));
            wr32(s, sel + 0x98, u32(rng.range(0, 1)));
            wr32(s, sel + 0xA4, u32(rng.range(0, 2)));
            wr32(s, sel + 0x90, rng.range(0, 4) == 0);
            s[game + 0x24] = 8;
            wr32(s, game + 0x30, u32(rng.range(0, 9)));
            pads();
            if (state % 5 == 4)
                wr32(s, sel + 8, 30);
            draw(name + " state " + std::to_string(state));
            if (drawn)
                on();
            b.run(0x1E61A8, {sel, one, two}, name + " player " + std::to_string(state));
            on();
            b.run(0x1E5660, {sel, one, 0}, name + " files");
        }
        fresh(mode);
        for (u32 k = 0; k < 8; k++)
            wr32(s, one + 0x40 + 4 * k, u32(rng.range(0, 60)));
        b.run(0x1E69D8, {sel, one}, name + " leave");
        for (u32 state = 0; state < 5; state++) {
            fresh(mode);
            wr32(s, 0x357D44, state);
            wr32(s, sel + 0xC, u32(rng.range(0, 1)));
            s[game + 5] = u8(rng.range(0, 1));
            b.run(0x1E6BA0, {}, name + " frame " + std::to_string(state));
        }
    }
    for (u32 who = 0; who < 24; who++)
        for (u32 k = 0; k < 4; k++) {
            s = b.state;
            b.run(0x20F988, {who, k}, "unlocked");
        }
    b.close();
}

// Tekken Force: whom the player faces, the crowd's pushes, its camera (docs/specs/tekken_force.md §2 to §4).
DIFF_TEST(force_targets, "Tekken Force's targets 0x1B4198, pushes 0x1C0870 and 0x1B90B8, camera 0x21BFF8 vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x1B33C8u, 0x1B3108u, 0x1B2F60u, 0x1B2BA0u, 0x1B2F20u, 0x1B9C00u, 0x1B96E8u, 0x1B74F8u, 0x25C390u, 0x1BFBB0u, 0x1C0348u, 0x21DBA8u,
                     0x21D9E0u, 0x2248A0u, 0x1952B0u, 0x1951C8u}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const u32 force = rd32(b.state, 0x357468), count = rd32(b.state, 0x3560E0);
    if (force == 0 || count == 0 || count > 16) {
        ctx.note("not a Tekken Force state");
        return;
    }
    const u32 self = rd32(b.state, 0x2A9420), other = rd32(b.state, 0x2A9424), first = rd32(b.state, 0x2A9428), marker = force + 0x7E0;
    std::vector<u32> all{self, other};
    for (u32 k = 0; k < count; k++)
        all.push_back(first + 0xF20 * k);
    const auto real = [&](u32 at) { return ee::F::raw(rd32(b.state, at)); };
    const auto near = [&](u32 at, s32 reach) { return (real(at) + ee::int_to_f(rng.range(-reach, reach))).bits; };
    const auto one_of = [&] { return all[size_t(rng.range(1, s32(all.size()) - 1))]; };
    const auto odds = [&](s32 n) { return rng.range(0, n - 1) == 0; };
    for (int it = 0; it < 100; it++) {
        const std::string name = "force " + std::to_string(it);
        s = b.state;
        const s32 reach = it % 4 == 0 ? 400 : it % 4 == 1 ? 1500 : 5000; // a scrum, a fight, a street
        for (u32 f : all) {
            for (u32 at : {0u, 8u})
                wr32(s, f + 0xE00 + at, near(self + 0xE00 + at, reach));
            wr32(s, f + 0xE04, near(self + 0xE04, odds(4) ? 3000 : 50));
            for (u32 at = 0; at < 12; at += 4) {
                const ee::F by = ee::F::raw(rd32(s, f + 0xE00 + at)) - real(f + 0xE00 + at);
                for (u32 part : {0u, 0x4E4u, 0x538u})
                    wr32(s, f + part + at, (real(f + part + at) + by).bits);
                for (u32 ball = 0x4B4; ball < 0x534; ball += 16)
                    if (ball + at != 0x4E4 + at)
                        wr32(s, f + ball + at, (real(f + ball + at) + by).bits);
                wr32(s, f + 0x650 + at, ee::int_to_f(rng.range(-60, 60)).bits);
            }
            wr16(s, f + 0xE, u16(rng.range(0, 0xFFFF)));
            s[f + 0x19B] = !odds(6);
            wr32(s, f + 0x6BC, odds(5) ? 0 : u32(rng.range(1, 0x1000000)));
            wr32(s, f + 0x4C, odds(3) ? u32(rng.range(0, 9)) : odds(2) ? 6 : 0);
            wr16(s, f + 0x27E, u16(rng.range(0, 90)));
            s[f + 0x27C] = odds(3);
            wr16(s, f + 0x2E4, u16(rng.range(0, 90)));
            wr16(s, f + 0x14C, odds(5));
            wr16(s, f + 0x14E, odds(3));
            wr16(s, f + 0xA2, u16(rng.range(0, 60)));
            s[f + 0x188] = odds(2);
            s[f + 0x193] = odds(4);
            wr32(s, f + 0x68, f == self ? (odds(4) ? marker : one_of()) : self);
            wr32(s, f + 0x20C, ee::int_to_f(rng.range(0, 8000)).bits);
        }
        wr16(s, self + 0x324, u16(odds(4) ? (odds(2) ? 0x1C00 : 0x1800) : rng.range(0, 0xFFFF)));
        wr32(s, self + 0x334, odds(2) ? 0 : rd32(b.state, self + 0xC0));
        wr16(s, self + 0x6CE, u16(odds(3) ? (odds(2) ? 0x800 : 0x1000) : rng.range(0, 0x7FF)));
        wr16(s, self + 0x15C, odds(2) ? rd16(s, rd32(s, self + 0xC0) + 0x10) : u16(1));
        if (odds(8)) { // the player on the second port
            s[self + 0x19D] = 1;
            s[other + 0x19D] = 0;
            wr16(s, other + 0x6CE, rd16(s, self + 0x6CE));
        }
        wr32(s, 0x3577FC, odds(3) ? one_of() : 0);
        wr32(s, 0x357800, odds(3) ? one_of() : 0);
        wr32(s, 0x357804, 1);
        wr32(s, 0x357808, u32(rng.range(0, 2)));
        wr32(s, force + 0x1DB8, odds(3));
        for (u32 at : {0u, 8u})
            wr32(s, marker + 0xE00 + at, near(self + 0xE00 + at, 6000));
        b.run(0x1B4198, {}, name + " targets");
        b.run(0x1B3D18, {self}, name + " landed");
        b.run(0x1B33C8, {self, u32(rng.range(0, 1))}, name + " turn", true);
        b.run(0x1B9C00, {self, one_of() + 0xE00}, name + " wall", true);
        b.run(0x1B2BA0, {self, one_of() + 0xE00}, name + " way");
        b.run(0x1B2F20, {self}, name + " goal");
        b.run(0x1C0870, {}, name + " crowd");
        b.run(0x1B90B8, {self, other}, name + " apart");
        // The camera, with every setting it has.
        const u32 shot = u32(rng.range(0, 1)) ? 0x1CC9000 : 0x2CA550, set = 0x1CC9930;
        for (u32 k = 0; k < 12; k += 4) {
            wr32(s, shot + 0x90 + k, near(self + 0xE00 + k, 4000));
            wr32(s, shot + 0xA0 + k, near(self + 0xE00 + k, 4000));
            wr32(s, 0x1CC9910 + k, near(self + 0xE00 + k, 4000));
        }
        wr32(s, shot + 0x54, odds(3) ? marker : one_of());
        wr32(s, shot + 0x58, one_of());
        wr32(s, shot + 0x5C, odds(5) ? u32(-1234) : u32(rng.range(-1, 3)));
        wr32(s, shot + 8, odds(2));
        wr32(s, shot + 0xD8, odds(4));
        wr32(s, shot + 0xB0, ee::int_to_f(rng.range(300, 900)).bits);
        wr32(s, set + 0x44, u32(rng.range(0, 2)));
        wr16(s, self + 0x168, u16(rng.range(0, 40)));
        if (odds(4)) {
            wr32(s, 0x2CA7B0, 7);
            wr32(s, 0x2CA7B4, u32(rng.range(0, 3)));
            wr32(s, 0x2CA7B8, odds(3));
        }
        s[0x2A8C21] = odds(6);
        wr32(s, other + 0x68, self);
        b.run(0x21BFF8, {shot, self, other}, name + " camera");
    }
    b.close();
}

DIFF_TEST(force_waves, "Tekken Force's waves, events, items and doors 0x2602C0 vs the ports, over some frames") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x25CC60u, 0x25E7A8u, 0x25ECC0u, 0x25D050u, 0x2614D8u, 0x1B74D0u, 0x1B7678u, 0x1B74F8u, 0x25C6C8u, 0x25C610u, 0x25C668u, 0x25EBB8u,
                     0x262E48u, 0x262FF8u, 0x22B1C0u, 0x259EC0u, 0x19A248u, 0x1D3948u, 0x2248D0u, 0x206408u, 0x25E208u, 0x25E240u, 0x25E328u, 0x25E490u,
                     0x25E548u, 0x25E5B8u, 0x25E678u, 0x25CB48u, 0x25CBD0u, 0x25CFE0u, 0x25CF78u, 0x25D670u, 0x25D608u, 0x2529D0u, 0x182430u}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const u32 force = rd32(b.state, 0x357468);
    if (force == 0 || force >= kCompareEnd || rd32(b.state, 0x3560E0) == 0 || rd32(b.state, 0x3560E0) > 16) {
        ctx.note("not a Tekken Force state");
        return;
    }
    const u32 player = rd32(b.state, force + 0x7A8), partner = rd32(b.state, force + 0x1754), marker = force + 0x7E0;
    const auto odds = [&](s32 n) { return rng.range(0, n - 1) == 0; };
    const auto some = [&](s32 low, s32 high) { return u32(rng.range(low, high)); };
    std::vector<u32> zones, enemies;
    s32 outside = 0;
    for (u32 z = rd32(b.state, rd32(b.state, force + 4) + 4); z != 0; z = rd32(b.state, z))
        if (rd32(b.state, z + 4) != 0 && rd32(b.state, z + 8) != 0)
            zones.push_back(z);
    for (u32 head : {0x1B0u, 0x1ACu}) // those out first: they have a source
        for (u32 e = rd32(b.state, force + head); e != 0; e = rd32(b.state, e + 12))
            enemies.push_back(e), outside += head == 0x1B0;
    const auto by = [&](u32 to, u32 from, s32 reach) { // beside a place
        for (u32 k : {0u, 8u})
            wr32(s, to + k, (ee::F::raw(rd32(b.state, from + k)) + ee::int_to_f(rng.range(-reach, reach))).bits);
    };
    const u32 parts = 0x1B21640, many_parts = (rd32(b.state, parts) - (parts + 4)) / 8;
    const auto part_id = [&] { return u32(rd16(b.state, rd32(b.state, parts + 4 + 8 * some(0, s32(many_parts) - 1)) + 0x48)); };
    const u32 source = rd32(b.state, enemies[0]);
    constexpr u32 kActs[] = {1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 22, 23, 24};
    for (int it = 0; it < 60; it++) {
        const std::string name = "waves " + std::to_string(it);
        s = b.state;
        const u32 zone = zones[size_t(some(0, s32(zones.size()) - 1))];
        by(player + 0xE00, rd32(b.state, zone + 4), 300);
        wr16(s, player + 0x7E, u16(some(0, 0xFFFF)));
        wr32(s, force + 0x1758, odds(2)); // the partner is in
        wr32(s, partner + 0x6BC, odds(3) ? 0 : 0x640000);
        for (u32 who : {player, partner}) {
            wr16(s, who + 0x27E, u16(some(0, 3)));
            s[who + 0x257] = odds(3);
        }
        s[player + 0x260] = odds(4);
        wr32(s, player + 0x140, odds(3) ? 0 : marker + 0x700); // a move with a name
        wr32(s, marker + 0x704, source + 0x1A);
        wr32(s, force + 0x1DD4, some(0, 6));
        wr32(s, force + 0x1DD8, odds(2) ? some(1, 300) : 0);
        wr32(s, force + 0x1DB0, some(-1, 2));
        wr32(s, force + 0x1DB4, some(-1, 2));
        wr32(s, force + 0x1DFC, ee::int_to_f(rng.range(-3, 3)).bits);
        wr32(s, force + 0x1780, odds(4) ? 999990 : some(0, 5000));
        wr32(s, force + 0x798, some(0, 400));
        wr32(s, force + 0x1B58, some(0, 9));
        wr16(s, force + 0x1DE0, u16(some(0, 14)));
        wr16(s, force + 0x1DE4, u16(some(-30, 30)));
        wr16(s, force + 0x1DE6, u16(some(0, 10)));
        wr32(s, 0x356064, some(0, 6200));
        wr32(s, 0x357D68, some(0, 4));
        for (u32 k = 0; k < 4; k++) {
            wr16(s, force + 0x1DE8 + 4 * k, u16(part_id()));
            wr16(s, force + 0x1DEA + 4 * k, u16(some(0, 3)));
        }
        for (u32 k = 0; k < many_parts; k++) {
            const u32 part = rd32(s, parts + 4 + 8 * k);
            s[part + 0x5D] = u8(some(0, 3));
        }
        if (odds(3)) // the stage, for the doors' sounds
            wr32(s, 0x357D5C, some(12, 15));
        for (u32 e : enemies) {
            const u32 who = rd32(s, e + 4);
            by(who + 0xE00, player + 0xE00, odds(2) ? 900 : 4000);
            s[who + 0x19B] = !odds(3);
            s[who + 0x257] = odds(3);
            wr16(s, who + 0x27E, u16(some(0, 90)));
            wr32(s, who + 0x6BC, odds(2) ? 0 : 0x320000);
            wr32(s, who + 0x144, odds(2) ? 0 : marker + 0x700);
            wr16(s, e + 0x12, u16(some(0, 1)));
            wr16(s, e + 0x14, u16(odds(2) ? some(0, 2) : some(178, 181)));
            wr16(s, e + 0x16, u16(some(0, 200)));
            wr16(s, e + 0x18, u16(some(0, 200)));
            wr16(s, e + 0x1A, 0);
            wr16(s, e + 0x1E, u16(some(-1, 20)));
        }
        // The zone's own script, with other conditions and actions in it.
        const u32 place = rd32(b.state, source);
        for (u32 event = rd32(s, zone + 8); event != 0; event = rd32(s, event)) {
            wr16(s, event + 12, u16(some(0, 1)));
            wr16(s, event + 14, u16(some(0, 2)));
            for (u32 test = rd32(s, event + 4); test != 0; test = rd32(s, test)) {
                const u32 kind = some(0, 8);
                wr16(s, test + 12, u16(kind));
                wr16(s, test + 4, u16(some(0, kind == 3 || kind == 7 ? 3 : 6)));
                wr16(s, test + 6, u16(kind == 3 ? rd16(s, rd32(s, enemies[some(0, outside - 1)]) + 6) : some(0, 6)));
                wr16(s, test + 8, u16(kind == 5 ? part_id() : some(0, 200)));
                wr16(s, test + 10, u16(some(0, 6)));
            }
            if (it % 4 == 0)
                wr32(s, event + 4, 0);
            for (u32 act = rd32(s, event + 8); act != 0; act = rd32(s, act)) {
                if (odds(3))
                    continue;
                const u32 kind = kActs[some(0, s32(std::size(kActs)) - 1)];
                wr16(s, act + 0x40, u16(kind));
                if (kind == 1 || kind == 2 || kind == 3 || kind == 4 || kind == 8 || kind == 9) {
                    wr32(s, act + 4, kind != 1 && odds(8) ? 0 : place);
                    wr16(s, act + 10, u16(some(0, 2)));
                    wr16(s, act + 12, u16(kind == 4 ? some(0, 4) : some(20, 120)));
                    wr16(s, act + 14, u16(some(0, 900)));
                    wr16(s, act + 16, u16(kind == 4 ? some(1, 4) : some(0, 1)));
                    wr16(s, act + 18, u16(some(0, 1)));
                    if (kind == 2)
                        wr16(s, act + 12, rd16(b.state, source + 8)); // the fighter
                    wr16(s, act + 0x18, u16(some(0, 9)));
                    wr16(s, act + 0x1A, u16(some(0, 1)));
                } else {
                    wr16(s, act + 4, u16(kind == 10 || kind == 16 || kind == 17 || kind == 22 ? some(0, 90) : part_id()));
                    wr16(s, act + 6, u16(some(0, 2)));
                }
            }
        }
        b.run(0x25ECC0, {rd32(s, zone + 8)}, name + " event");
        for (int frame = 0; frame < 6; frame++) {
            s = b.orig;
            std::memset(s.data() + kCompareEnd, 0, s.size() - kCompareEnd);
            wr32(s, 0x1CD07A0, 0x1CD07A8);
            for (u32 at : {0x1D40E80u, 0x1D40E84u, 0x1D40E88u})
                wr32(s, at, rd32(b.state, at));
            if (const u32 item = rd32(s, force + 0x764); item != 0 && frame % 2 == 1) { // onto an item
                wr32(s, player + 0xE00, rd32(s, item + 0x60));
                wr32(s, player + 0xE08, rd32(s, item + 0x68));
                wr32(s, player + 0x6BC, 0x100000);
                wr16(s, item + 0x82, u16(some(1, 3)));
            }
            b.run(0x2602C0, {player}, name + " frame " + std::to_string(frame));
        }
        // An item thrown at the walls near a way point.
        s = b.orig;
        std::memset(s.data() + kCompareEnd, 0, s.size() - kCompareEnd);
        const u32 at = marker + 0x800, last = marker + 0x810, speed = marker + 0x820;
        const u32 near_point = force + 0x1B5C + 16 * some(0, s32(rd32(b.state, force + 0x1D5C)) - 1);
        for (int k = 0; k < 8; k++) {
            by(at, near_point, 1500);
            by(last, near_point, 1500);
            for (u32 c : {0u, 8u})
                wr32(s, speed + c, ee::int_to_f(rng.range(-90, 90)).bits);
            b.floats = {ee::int_to_f(rng.range(50, 300)).bits};
            b.run(0x2614D8, {at, last, speed}, name + " wall", true);
            b.floats.clear();
        }
    }
    b.close();
}

DIFF_TEST(force_setup, "Tekken Force's start: 0x25DB70, the script's links 0x25DBE8, the lists 0x25DCA0 and the panel 0x262118 vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x25D6E0u, 0x25DA70u, 0x261A60u, 0x25ECC0u, 0x189D18u, 0x1B4120u}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const u32 force = rd32(b.state, 0x357468);
    if (force == 0 || force >= kCompareEnd || rd32(b.state, 0x3560E0) == 0 || rd32(b.state, 0x3560E0) > 16) {
        ctx.note("not a Tekken Force state");
        return;
    }
    const auto odds = [&](s32 n) { return rng.range(0, n - 1) == 0; };
    const auto some = [&](s32 low, s32 high) { return u32(rng.range(low, high)); };
    const u32 one = rd32(b.state, 0x2A9420), two = rd32(b.state, 0x2A9424), places = rd32(b.state, force + 8), script = rd32(b.state, force + 4);
    const u32 count = rd16(b.state, places + 6);
    for (int it = 0; it < 60; it++) {
        const std::string name = "start " + std::to_string(it);
        s = b.state;
        const bool second = odds(2);
        s[one + 0x19D] = second, s[two + 0x19D] = !second;
        b.run(0x25DB70, {}, name + " open");
        s = b.orig;
        wr32(s, 0x2A8C28, some(0, 3));
        wr32(s, 0x357D44, odds(3) ? 0x12 : 0x11);
        if (odds(8))
            wr32(s, rd32(s, force), 0x3F8CCCCD); // another version of the script
        if (odds(6))
            wr16(s, places, u16(some(0, 3)));
        const u32 player = second ? two : one;
        wr16(s, player + 0x7E, u16(some(0, 0xFFFF)));
        for (u32 head : {0u, 4u}) // other actions and places in the script
            for (u32 zone = rd32(s, script + head); zone != 0; zone = rd32(s, zone))
                for (u32 event = rd32(s, zone + 8); event != 0; event = rd32(s, event))
                    for (u32 act = rd32(s, event + 8); act != 0; act = rd32(s, act)) {
                        if (it == 0 || odds(2))
                            continue;
                        wr16(s, act + 0x40, u16(some(0, 10)));
                        wr16(s, act + 8, odds(5) ? u16(0x7FFF) : rd16(s, places + 0xC10 + 0x10 * some(0, s32(count) - 1) + 0xC));
                        wr16(s, act + 0xC, u16(some(0, 7)));
                    }
        for (u32 i = 0; i < rd32(s, 0x3560E0); i++) // enemies and barrels
            if (const u32 body = rd32(s, rd32(s, 0x2A9428) + 0xF20 * i + 0xF0C); odds(5) && body != 0)
                wr16(s, body + 0x14, u16(some(0, 2)));
        const std::vector<u8> ready = s;
        b.run(0x25DBE8, {}, name + " links");
        s = ready;
        b.run(0x262118, {}, name + " panel");
        s = b.orig; // the second time the bars have moved already
        b.run(0x262118, {}, name + " panel again");
        s = ready;
        b.run(0x25DCA0, {}, name);
    }
    b.close();
}

// The last enemy of a stage is down (tekken_force.md §6.3).
DIFF_TEST(force_clear_begin, "a stage of Tekken Force ends: 0x263DE8, 0x263098, 0x262F50 vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const u32 force = rd32(b.state, 0x357468), names = rd32(b.state, 0x3574F8);
    if (force == 0 || force >= kCompareEnd || rd32(b.state, 0x3560E0) == 0 || rd32(b.state, 0x3560E0) > 16 || names == 0 || names >= kCompareEnd) {
        ctx.note("not a Tekken Force state");
        return;
    }
    const auto some = [&](s32 low, s32 high) { return u32(rng.range(low, high)); };
    const u32 player = rd32(b.state, force + 0x7A8), texts = 0x1C00000;
    for (int it = 0; it < 200; it++) {
        s = b.state;
        const u32 stage = some(0, 3);
        wr32(s, 0x2A8C28, stage);
        wr32(s, 0x356064, some(0, 6000));
        wr32(s, player + 0x6BC, some(0, s32(rd32(s, player + 0x6C0))));
        for (u32 k = 0; k < 5; k++)
            wr16(s, force + 0x1DC6 + 2 * k, u16(some(-1, 30)));
        const u32 boss = player; // someone with a kind and a character
        wr32(s, force + 0x1754, boss);
        for (u32 k = 0; k < 40; k++) // texts of 0 to 30 letters
            for (u32 n = some(0, 30), i = 0; i < 32; i++)
                s[texts + 32 * k + i] = i < n ? u8(some('A', 'Z')) : 0;
        wr32(s, texts + 0x800 + 4, texts);
        wr32(s, boss + 0x144, rng.range(0, 2) ? texts + 0x800 : 0);
        s[rd32(s, boss + 0xC0) + 0x30] = u8(some(0, 1));
        const u32 first = stage == 0 ? 0 : some(0, 20), count = some(0, 25);
        for (u32 k = 0; k < 3; k++)
            wr32(s, names + 0x8564 + 4 * k, k < stage ? first : first + count);
        for (u32 k = first; k < first + count; k++) {
            wr32(s, names + 0x7350 + 12 * k, rng.range(0, 3) ? texts + 32 * some(0, 39) : 0);
            wr32(s, names + 0x7354 + 12 * k, rng.range(0, 3) ? texts + 32 * some(0, 39) : 0);
        }
        wr32(s, names + 0x8560, names + 0x7350 - (rng.range(0, 1) ? some(1, 200) : 0x1000)); // now and then nearly full
        b.run(rng.range(0, 1) ? 0x263DE8 : 0x263098, {}, "stage " + std::to_string(stage));
    }
    b.close();
}

// The names after the last stage begin (tekken_force.md §6.4).
DIFF_TEST(force_names_begin, "Tekken Force's names begin: 0x263338, 0x25FE80 vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const u32 force = rd32(b.state, 0x357468);
    if (force == 0 || force >= kCompareEnd || rd32(b.state, 0x3560E0) == 0 || rd32(b.state, 0x3560E0) > 16) {
        ctx.note("not a Tekken Force state");
        return;
    }
    const u32 one = rd32(b.state, 0x2A9420), two = rd32(b.state, 0x2A9424);
    for (int it = 0; it < 60; it++) {
        s = b.state;
        wr32(s, 0x2A8C28, 3);
        for (u32 at : {0x2DC420u, 0x2DC430u}) {
            wr16(s, at + 0xE, u16(rng.next()));
            wr32(s, at, bits(float(rng.uniform(-9000, 9000))));
        }
        wr32(s, 0x3560E0, rng.range(0, 1) ? 21 : 18);
        if (rng.range(0, 1))
            s[one + 0x19D] ^= 1, s[two + 0x19D] ^= 1;
        if (rng.range(0, 7) == 0)
            wr32(s, force + 0x1AC, 0);
        b.run(rng.range(0, 1) ? 0x263338 : 0x25FE80, {}, "names " + std::to_string(it));
    }
    b.close();
}

// What Tekken Force draws in a stage: the labels over the enemies, the items, the notes, the end of a stage, the names.
DIFF_TEST(force_draw, "Tekken Force's drawing: 0x260A20, the end of a stage 0x263EE8 and the names 0x263490 vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({0x23F1F8u}, {0x261250u, 0x261D60u, 0x25D3D8u, 0x23F1F8u, 0x25C810u, 0x261460u, 0x20C018u, 0x25CED8u, 0x265048u, 0x2515D8u, 0x25C668u}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const u32 force = rd32(b.state, 0x357468);
    if (force == 0 || force >= kCompareEnd || rd32(b.state, 0x3560E0) == 0 || rd32(b.state, 0x3560E0) > 16) {
        ctx.note("not a Tekken Force state");
        return;
    }
    const auto odds = [&](s32 n) { return rng.range(0, n - 1) == 0; };
    const auto some = [&](s32 low, s32 high) { return u32(rng.range(low, high)); };
    const u32 one = rd32(b.state, 0x2A9420), two = rd32(b.state, 0x2A9424), others = rd32(b.state, 0x2A9428);
    const auto begin = [&] {
        s = b.state;
        wr32(s, 0x1CD07A0, 0x1CD07A8);
        wr32(s, 0x2A8C28, some(0, 3));
        wr32(s, 0x357D44, 13);
        for (u32 k = 0; k < 4; k++) {
            static constexpr u32 kPads[] = {0, 0, 0, 0, 0x3090, 0x800, 0x3090, 0x1000};
            const u32 pad = kPads[rng.range(0, 7)];
            wr32(s, 0x356020 + 4 * k, pad);
            wr32(s, 0x356028 + 4 * k, odds(3) ? 0 : pad);
        }
        if (odds(2))
            s[one + 0x19D] ^= 1, s[two + 0x19D] ^= 1;
    };
    // An address of an enemy's place not far from the player's, so that it is on the screen now and then.
    const auto near_player = [&](u32 at) {
        for (u32 k = 0; k < 12; k += 4)
            wr32(s, at + k, ee::add(rd32(s, rd32(s, force + 0x7A8) + 0xE00 + k), ee::from_int(rng.range(-1500, 1500))));
    };
    for (int it = 0; it < 240; it++) {
        begin();
        for (u32 at = rd32(s, force + 0x1AC); at != 0; at = rd32(s, at + 0xC)) { // those that wait
            const u32 who = rd32(s, at + 4);
            s[who + 0x19B] = !odds(3);
            s[who + 0x257] = odds(2);
            wr16(s, at + 0x1C, u16(odds(3) ? some(1790, 1805) : some(0, 1799)));
            const u32 body = rd32(s, who + 0xF0C);
            wr32(s, body, some(0, 1)), wr32(s, body + 0xC, some(0, 1));
            if (odds(3))
                near_player(who + 0xE00);
        }
        wr32(s, force + 0x1B4, some(0, 13));
        for (u32 at = rd32(s, force + 0x1B0); at != 0; at = rd32(s, at + 0xC)) { // those that fight
            const u32 who = rd32(s, at + 4);
            wr16(s, at + 0x12, u16(some(0, 2)));
            wr16(s, at + 0x16, u16(some(0, 120)));
            wr16(s, rd32(s, at) + 0x10, u16(some(0, 2)));
            s[who + 0x19B] = !odds(6);
            wr32(s, rd32(s, who + 0xF0C) + 0x4C, bits(float(rng.uniform(0, 1.2))));
            if (odds(3))
                wr32(s, rd32(s, force + 0x7A8) + 0x68, who);
        }
        wr32(s, 0x357800, odds(8) ? two : 0);
        wr32(s, 0x357424, odds(4));
        wr32(s, 0x357D40, some(0, 3)); // no effect on the stage's number, which is set below
        wr32(s, 0x2DDF20, odds(4) ? some(0, 25) : 0);
        wr32(s, force + 0x1758, odds(2));
        const u32 partner = rd32(s, force + 0x1754);
        if (odds(2))
            s[partner + 0x19B] = 1, wr32(s, partner + 0x6BC, some(0, 100)), wr32(s, rd32(s, force + 0x7A8) + 0x68, partner);
        if (odds(3)) {
            static constexpr u16 kMoves[] = {0x8769, 0x876A, 0x8548, 0xAB81, 0xAB82, 0x9FFD};
            wr16(s, rd32(s, partner + 0xC0) + 0x14, kMoves[rng.range(0, 5)]);
            wr32(s, force + 0x1E00, some(0, 1));
        }
        wr32(s, force + 0x1DD8, some(0, 400));
        wr32(s, force + 0x1DB4, odds(10));
        // Items: ten places in two lists.
        const u32 kinds = 0x1C00000;
        u32 last = 0;
        wr32(s, force + 0x764, 0);
        for (u32 i = 0; i < 10; i++) {
            const u32 item = force + 0x1C0 + 0x90 * i, kind = kinds + 0x40 * i;
            if (odds(2))
                continue;
            wr32(s, item, kind);
            wr16(s, kind + 8, u16(some(0, 5))), wr16(s, kind + 10, u16(some(1, 40)));
            wr16(s, item + 0x80, u16(some(0, 2))), wr16(s, item + 0x82, u16(some(0, 200)));
            for (u32 k = 0; k < 48; k += 4)
                wr32(s, item + 0x10 + k, k % 20 == 0 ? 0x3F800000 : 0);
            near_player(item + 0x60);
            wr32(s, item + 0x6C, 0x3F800000);
            wr32(s, last ? last + 8 : force + 0x764, item);
            wr32(s, item + 8, 0);
            last = item;
        }
        // Notes.
        last = 0;
        wr32(s, force + 0x1B50, 0);
        for (u32 i = 0; i < 8; i++) {
            const u32 note = force + 0x1790 + 0x30 * i;
            if (odds(2))
                continue;
            wr16(s, note + 0x20, u16(some(0, 3)));
            wr16(s, note + 0x24, u16(some(0, 70))), wr16(s, note + 0x26, u16(some(0, 60)));
            if (rd16(s, note + 0x20) == 0)
                near_player(note + 0x10);
            else
                wr32(s, note + 0x10, ee::from_int(rng.range(0, 640))), wr32(s, note + 0x14, ee::from_int(rng.range(0, 448)));
            wr32(s, note + 0x1C, 0x3F800000);
            wr32(s, last ? last + 4 : force + 0x1B50, note);
            wr32(s, note + 4, 0);
            last = note;
        }
        if (odds(2)) // the notes in use aren't free
            wr32(s, force + 0x1B54, 0);
        wr32(s, 0x1D83E28, 0);
        const std::string name = "draw " + std::to_string(it);
        b.run(0x260A20, {}, name);
        s = b.orig;
        std::vector<u32> nodes; // the items' pieces, their first frames
        for (u32 at = 0; at < kCompareEnd - 0x100 && nodes.size() < 3; at += 16)
            if (rd32(s, at + 0x10) == 0x23E9B8 && rd32(s, at + 0x14) == rd32(s, at + 0xA4))
                nodes.push_back(at);
        for (u32 node : nodes) {
            wr16(s, node + 0x96, u16(some(1, 4)));
            if (odds(3)) // lights beyond both ends
                wr32(s, node + 0x80, bits(float(rng.uniform(-3, 4)))), wr32(s, node + 0x84, bits(float(rng.uniform(-3, 4))));
            for (u32 k = 0; k < 3; k++) {
                b.run(0x23A118, {node}, name + " piece " + hex32(node) + "/" + std::to_string(k));
                s = b.orig;
            }
        }
    }
    for (int it = 0; it < 400; it++) { // the end of a stage, each step
        begin();
        wr32(s, 0x2DDF20, u32(it % 26));
        static constexpr u32 kTimes[] = {0, 1, 2, 10, 11, 29, 30, 31, 64, 65, 66, 300, 301, 1800};
        wr32(s, 0x2DDF24, kTimes[rng.range(0, 13)]);
        for (u32 i = 0; i < 7; i++) {
            wr32(s, 0x2DDF38 + 4 * i, odds(2) ? 0 : some(0, 60));
            wr32(s, 0x2DDF54 + 4 * i, some(0, 99));
            wr32(s, 0x2DDF88 + 4 * i, some(1, 1000));
        }
        for (u32 i = 0; i < 4; i++)
            wr32(s, 0x2DDF70 + 4 * i, some(0, 30000) * (i + 1));
        wr32(s, 0x2DDF80, some(0, 1));
        wr32(s, 0x356064, some(0, 200));
        wr32(s, 0x2DD6F0, some(0, 5));
        wr32(s, 0x357D68, some(0, 2));
        wr16(s, force + 0x1DCE, u16(some(0, 2)));
        wr32(s, force + 0x1780, odds(3) ? some(0, 2000000) : some(0, 60000));
        b.run(0x263EE8, {}, "clear " + std::to_string(it) + " step " + std::to_string(it % 26));
    }
    const u32 results = rd32(b.state, 0x3574F8);
    for (int it = 0; it < 600; it++) { // the names
        begin();
        const u32 state = it % 3 ? 6 : some(0, 9);
        wr32(s, 0x1D83E28, state);
        wr32(s, 0x1D83E2C, odds(8) ? 7201 : some(0, 2));
        wr32(s, 0x1D83E30, !odds(4));
        const u32 of = some(0, 3), n = some(0, 12);
        for (u32 i = 0; i < 4; i++)
            wr32(s, results + 0x8564 + 4 * i, n + i * 3);
        wr32(s, 0x1D83E34, some(0, s32(n + 3 * of)));
        wr32(s, 0x1D83E38, some(0, 8));
        wr32(s, 0x1D83E3C, of);
        wr32(s, 0x1D83E40, some(0, 20));
        u32 line = 0x32AB20;
        for (u32 k = some(0, 7); k > 0 && rd16(s, line) != 6; k--)
            line += 12;
        wr32(s, 0x1D83E44, line);
        for (u32 i = 0; i < 16; i++) // names of others: any text will do
            for (u32 k : {0u, 4u})
                wr32(s, results + 0x7350 + 12 * i + k, odds(4) ? 0 : rd32(s, 0x31A760 + 4 * some(0, 20)));
        for (u32 i = 0; i < 4; i++)
            for (u32 k : {0u, 4u})
                wr32(s, results + 0x8430 + 12 * i + k, odds(4) ? 0 : rd32(s, 0x31A760 + 4 * some(0, 20)));
        s[0x2A8C21] = u8(some(0, 1));
        wr32(s, 0x2D8790, some(0, 2));
        wr32(s, 0x2D8794, bits(float(rng.uniform(0, 128))));
        wr32(s, 0x2D8798, bits(float(rng.uniform(-20, 20))));
        wr32(s, 0x2D879C, some(0, 10)), wr32(s, 0x2D87A0, some(0, 10));
        b.run(0x263490, {}, "names " + std::to_string(it) + " state " + std::to_string(state));
    }
    (void)others;
    b.close();
}

// Main mode 12 on a capture of the mode whose results it shows: its layout file is loaded and its nodes found.
DIFF_TEST(results_frames, "main mode 12, the results of a team battle, a time attack and a survival, with their drawing, vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x22BAF8u, 0x236018u, 0x1D6F80u, 0x1D6F10u, 0x1D9568u, 0x248180u, 0x2368E8u, 0x1FDAC8u, 0x250C78u, 0x250CD8u, 0x222F80u, 0x222EF0u, 0x2248A0u}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const u32 game = 0x2A8BF8, kind = rd32(b.state, game), mine = 0x36EE18;
    // The codes, on any capture.
    const u32 at = 0x1C00000;
    for (int it = 0; it < 24; it++) {
        s = b.state;
        for (u32 k = 0; k < 0x40; k++)
            s[at + k] = u8(rng.range(0, 255));
        const u32 value = u32(rng.range(0, it & 1 ? 2000000 : 999)), who = u32(rng.range(0, 16));
        b.run(it & 1 ? 0x20BD18 : 0x20BE98, {at, who, value}, "code pack");
        s = b.orig;
        b.run(0x20BCD0, {at, at + 0x40}, "code");
        s = b.orig;
        b.run(0x1FF218, {at, u32(rng.range(0, 60)), u32(rng.range(0, 12)), at + 0x80}, "bits read");
        b.run(0x1FF2E0, {at, u32(rng.range(0, 4095)), u32(rng.range(0, 60)), u32(rng.range(1, 12))}, "bits write");
        s[at + 0x40 + u32(rng.range(0, 11))] = it == 0 ? 0 : s[at + 0x40];
        b.run(0x248AB8, {u32(it & 1), it % 5 == 4 ? 0 : at + 0x40}, "code line start");
        s = b.orig;
        wr32(s, 0x1CE5C30, u32(it >> 1 & 1));
        wr32(s, 0x1CE5C3C, u32(rng.range(0, 72)));
        const u32 pad = u32(it & 1);
        wr32(s, 0x356020 + 4 * pad, it % 3 ? 0 : 0x3090);
        wr32(s, 0x356028 + 4 * pad, 0x1000);
        wr32(s, 0x1CD07A0, 0x1CD07A8);
        b.run(0x248B48, {}, "code line");
    }
    if (kind < 4 || kind > 6 || rd32(b.state, kind == 4 ? 0x1D83E90 : 0x1E3410C) == 0) {
        b.close();
        return;
    }
    const auto on = [&] {
        s = b.orig;
        std::memset(s.data() + kCompareEnd, 0, s.size() - kCompareEnd);
        wr32(s, 0x1CD07A0, 0x1CD07A8);
        for (u32 k = 0; k < 12; k += 4)
            wr32(s, 0x1D40E80 + k, rd32(b.state, 0x1D40E80 + k));
    };
    for (int it = 0; it < 3; it++) {
        const std::string name = "results " + std::to_string(kind) + "/" + std::to_string(it) + " ";
        s = b.state;
        wr32(s, 0x357D38, 12);
        wr32(s, 0x357D44, 0);
        wr32(s, 0x357D48, 0x1F);
        wr32(s, 0x357604, 1);
        wr32(s, 0x357614, u32(it != 0));
        s[game + 0x29] = 0;
        wr32(s, mine, u32(it & 1));
        wr32(s, mine + 4, u32(rng.range(0, 16)));
        wr32(s, mine + 8, u32(rng.range(0, 3) ? 0 : rng.range(1, 19)));
        u32 start = 0;
        if (kind == 4) {
            u32 fights = 0;
            for (u32 team : {0x69u, 0x76u}) {
                for (u32 k = 0; k < 9; k++)
                    s[game + team + k] = u8(it == 2 ? rng.range(0, 0x54) : rng.range(0, 16));
                s[game + team + 12] = u8(rng.range(1, 8));
            }
            for (u32 a = 0, c = 0; a < s[game + 0x75] && c < s[game + 0x82]; fights++) {
                const u32 how = u32(rng.range(1, 3));
                wr16(s, game + 0x48 + 2 * fights, u16(how));
                a += how != 1, c += how != 2;
            }
            s[game + 0x68] = u8(fights);
            start = 0x265660;
        } else if (kind == 5) {
            u32 whole = 0;
            for (u32 f = 0; f < 8; f++) {
                const u32 r = 0x1E33D40 + 0x68 * f, rounds = u32(rng.range(2, 3));
                s[r] = 1, s[r + 1] = u8(rounds), s[r + 0x14] = u8(rng.range(0, 16));
                wr32(s, r + 0xC, rounds == 3);
                for (u32 k = 0; k < 4; k++) {
                    const u32 time = k < rounds ? u32(rng.range(200, 6000)) : 0;
                    wr32(s, r + 0x24 + 0x10 * k, time);
                    whole += time;
                }
            }
            wr32(s, game + 0x40, whole * 60 / 100 + 40);
            start = 0x266CF0;
        } else {
            u32 wins = 0;
            for (u32 k = 0; k < 21; k++) {
                const u32 times = rng.range(0, 2) ? 0 : u32(rng.range(1, 3));
                wr32(s, game + 0x68 + 4 * k, times);
                wins += times;
            }
            wr32(s, game + 0x50, it == 1 ? 1 : it == 2 ? 1234 : wins);
            wr32(s, 0x3575D8, u32(rng.range(0, 600000)));
            start = 0x266F50;
        }
        b.run(start, {}, name + "start");
        for (int fr = 0; fr < 120; fr++) {
            on();
            const u32 page = kind == 4 ? 0x1D83E58 : kind == 5 ? 0x1D84018 : 0x1D84038;
            const u32 step = rd32(s, page), last = kind == 4 ? 4 : kind == 5 ? 6 : 7;
            static constexpr u32 kPads[] = {0, 0, 0x1000, 0x4000, 0x3090, 0x5000};
            for (u32 k = 0; k < 4; k++) {
                const u32 pad = kPads[rng.range(0, 5)];
                wr32(s, 0x356020 + 4 * k, pad);
                wr32(s, 0x356028 + 4 * k, step == last && fr > 100 ? 0x800 : kind == 4 && fr == 95 ? 0x100 : pad);
                wr32(s, 0x356030 + 4 * k, pad);
            }
            if (kind == 5 && fr % 4 == 3) { // most of the waits cut short
                if (step == 1 || step == 8)
                    wr32(s, page + 4, 1);
                if (step == 2)
                    wr32(s, page + 0xC, 30);
                if (step == 3)
                    wr32(s, page + 4, rd32(s, page + 4) + 6);
                if (step == 5)
                    wr32(s, page + 0x18, u32(rng.range(1, 2)));
            }
            if (kind == 5 && fr == 50)
                wr32(s, page + 8, 6);
            if (kind == 6 && fr % 6 == 5)
                wr32(s, 0x35760C, u32(rng.range(0, 260)));
            b.run(0x26C178, {}, name + std::to_string(fr));
            if (rd32(b.orig, 0x357D48) != 0x1F)
                break;
            if (fr % 3 == 0) {
                on();
                b.run(0x26D430, {}, name + "draw " + std::to_string(fr));
            }
        }
    }
    b.close();
}

DIFF_TEST(records_frames, "main mode 11, the records' pages and the entry of a name vs the ports") {
    Bench b{ctx, {}, {}, {}, {}};
    b.zeroed_all = true;
    if (!b.open({}, {0x22BAF8u, 0x1FAC10u, 0x1FADB0u, 0x1FAF58u, 0x1FC108u, 0x1FC420u, 0x1FD218u, 0x1FB0F0u, 0x24F090u, 0x231AB0u, 0x1DD7F8u}))
        return;
    auto& rng = ctx.rng;
    auto& s = b.start;
    const bool scene = rd32(b.state, 0x2CA7B4) != 0;
    // The save's tables with something in them, for every kind of page.
    const auto from = [&](u32 state, u32 kind, u32 entry) {
        s = b.state;
        wr32(s, 0x357D38, 11);
        wr32(s, 0x357D44, state);
        wr32(s, 0x357D48, 0x1F);
        for (u32 who = 0; who < 19; who++)
            for (u32 k = 0; k < 20; k++)
                for (u32 table : {0u, 0x11D0u}) {
                    const u32 at = 0x36C5F8 + table + 0xF0 * who + 12 * k;
                    for (u32 c = 0; c < 3; c++)
                        s[at + c] = u8(rng.range('A', 'Z'));
                    wr32(s, at + 8, u32(rng.range(0, table ? 5 : 40000)));
                }
        for (u32 k = 0; k < 20; k++) {
            const u32 at = 0x36C5F8 + 0x2730 + 12 * k;
            for (u32 c = 0; c < 3; c++)
                s[at + c] = u8(rng.range('A', 'Z'));
            wr16(s, at + 4, u16(rng.range(0, 20)));
            wr32(s, at + 8, u32(rng.range(0, 9999999)));
        }
        constexpr u32 use = 0x36EE28;
        for (u32 k = 0; k < 19 * 4; k++)
            wr32(s, use + 0x34 + 4 * k, u32(rng.range(0, 3) ? rng.range(0, 5000) : 0));
        wr32(s, 0x357934, kind);
        wr32(s, 0x357938, entry);
        wr32(s, 0x36EE18 + 4, u32(rng.range(0, 18)));
        wr32(s, 0x36EE18 + 8, u32(rng.range(0, 19)));
        wr32(s, 0x39AEC8, entry ? 1u << kind : 0);
        wr32(s, 0x39AED0, rd32(s, 0x36EE18 + 4));
        s[0x1CD58C0] = 0;
    };
    const auto on = [&] {
        s = b.orig;
        std::memset(s.data() + kCompareEnd, 0, s.size() - kCompareEnd);
        wr32(s, 0x1CD07A0, 0x1CD07A8); // the drawing empties the text queue and the lists, the frame's end the packets
        for (u32 at = 0x356908; at <= 0x356918; at += 4)
            wr32(s, at, 0);
        for (u32 k = 0; k < 12; k += 4)
            wr32(s, 0x1D40E80 + k, rd32(b.state, 0x1D40E80 + k));
    };
    for (u32 kind : {0u, 1u, 2u, 4u, 3u, 0u, 1u, 4u}) {
        static int round = 0;
        const u32 entry = round++ >= 5 ? 1 : 0;
        const std::string name = "page " + std::to_string(kind) + (entry ? " entry" : "");
        from(3, kind, entry);
        b.run(0x1FD218, {kind}, name + " rows");
        on();
        b.run(0x1FBC38, {}, name + " start");
        for (int fr = 0; fr < 90; fr++) {
            on();
            const u32 step = rd32(s, 0x39AEA8);
            if (fr % 12 == 11 && step != 6) // the waits cut short
                wr32(s, 0x39AEAC, u32(rng.range(0, 2) * 0x28));
            if (step == 1 && fr % 12 == 5)
                wr32(s, 0x39AEB4, u32(rng.range(-0x4F0, 0x4000)));
            if (step == 6) {
                wr32(s, 0x39AECC, u32(rng.range(0, 1)));
                static constexpr u32 kPads[] = {0, 0x2000, 0x8000, 0x10, 0x40, 0xA000};
                for (u32 k = 0; k < 4; k++)
                    wr32(s, 0x356028 + 4 * k, kPads[rng.range(0, 5)]);
                if (fr % 9 == 0)
                    s[0x39AEE2 + (rd32(s, 0x39AED8) & 3)] = u8(rng.range(0x33, 0x35));
                if (fr % 40 == 39)
                    wr32(s, 0x39AEAC, 1);
            }
            if (step >= 9 && fr % 5 == 0)
                wr32(s, 0x39AEA8, u32(rng.range(0, 12)));
            b.run(0x1FC420, {}, name + " " + std::to_string(fr));
        }
    }
    for (int it = 0; it < 8; it++)
        for (u32 state = 0; state < 6; state++) {
            static constexpr u32 kKinds[] = {0, 1, 2, 4, 0xFF};
            from(state, state == 5 ? kKinds[it % 5] : kKinds[it & 3], u32(it >> 2));
            if ((state == 2 || state == 3 || state == 4) && !scene) // no shot in the camera: the float library only sets its errno
                continue;
            wr32(s, 0x2A8BF8, it & 1 ? 9 : 0);
            wr32(s, 0x2A8C28, u32(it >> 1));
            wr32(s, 0x357D5C, u32(rng.range(0, 14)));
            wr32(s, 0x356008, u32(rng.range(0, 2)));
            wr32(s, 0x356924, u32(rng.range(0, 4)));
            wr32(s, 0x39AEA8, u32(rng.range(9, 11)));
            wr32(s, 0x356974, u32(it));
            s[0x1CD58C1] = u8(it == 3);
            s[0x1CD58C3] = 1;
            s[0x36C2EA] = u8(it != 2);
            b.run(0x1FD6F0, {}, "records " + std::to_string(state));
        }
    for (u32 a : {0u, 1u, 999u, 5000000u, 0x80000000u})
        for (u32 w : {0u, 1u, 1000u, 0x400000u, 0xFFFFFFFFu})
            b.run(0x1EA9D0, {a, w}, "share");
    b.close();
}

} // namespace t4r::diff
