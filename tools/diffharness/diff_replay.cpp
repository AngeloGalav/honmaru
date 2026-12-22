// The replay's slow motion (0x198130) and the stage's debris (0x23F100, 0x23E9B8), original against port from a RAM image
// (T4R_FIGHT_STATE). The film's captures run at full speed, so replay_motion sets the moment between two frames, picks the
// frame, and now and then puts another frame after it (a pose far away: the bones that turn over), a held move and a film
// that has gone back to the cloth. Facts: docs/specs/replay_motion.md.

#include <cstring>
#include <map>
#include <string>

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
        for (u32 at : counted) {
            u32 frame = 0; // bytes nobody writes read as zero, as in mode4_frames
            for (u32 z : zeroed)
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
    void run(u32 addr, const std::vector<u32>& a, const std::string& what) {
        std::memcpy(ram().data(), start.data(), start.size());
        std::vector<Arg> args;
        for (u32 v : a)
            args.push_back(Arg::integer(s64(s32(v))));
        ctx.ee.call_stack.clear();
        try {
            ctx.ee.call(addr, args, 200'000'000);
        } catch (const std::exception&) {
            ++trapped;
            orig = start;
            return;
        }
        std::memcpy(orig.data(), ram().data(), orig.size());
        std::memcpy(ram().data(), start.data(), start.size());
        fight::dispatch_set_outside(nested);
        fight::dispatch_set_sp(Ee::kStackTop);
        const auto counts = ran; // a routine run as the original inside the port isn't a run of the original
        fight::dispatch(ram(), addr, a.data(), u32(a.size()));
        ran = counts;
        fight::dispatch_set_outside(nullptr);
        ctx.sample();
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
            if (thrown.empty() && b.ran[0x233620] != 0)
                thrown = b.orig;
            std::memset(b.start.data() + kCompareEnd, 0, b.start.size() - kCompareEnd);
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

} // namespace t4r::diff
