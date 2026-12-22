#include "state_run.h"

#include <array>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include "fight/body_pose.h"
#include "fight/dispatch.h"

namespace t4r::diff {

namespace {

constexpr u32 kCompareEnd = 0x1F00000;
Ee* s_ee = nullptr;

fight::Ret nested(std::span<u8>, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    for (u32 i = 0; i < nf; i++)
        args.push_back(Arg::fbits(f[i]));
    const CallResult r = s_ee->call_nested(addr, args, sp);
    return fight::Ret{r.v0.lo, r.f0, false};
}

} // namespace

void use_nested_outside(Ee& ee) {
    s_ee = &ee;
    fight::dispatch_set_outside(nested);
    fight::dispatch_set_sp(Ee::kStackTop);
}

bool load_fight_state(DiffContext& ctx, std::vector<u8>& state) {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    state.resize(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return false;
    }
    return true;
}

void run_state(DiffContext& ctx, u32 addr, int iters, const StateSetup& setup) {
    run_state_f(ctx, addr, iters, [&](std::span<u8> ram, Rng& r) { return StateArgs{setup(ram, r), {}}; });
}

// Runs `addr` as the original and as its port from the same randomised state, `iters` times.
void run_state_f(DiffContext& ctx, u32 addr, int iters, const StateSetupF& setup) {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    if (!fight::find_port(addr)) { // the "port" would be the original again, and always match
        ctx.expect_eq(u64(1), u64(0), [&] { return "no port for " + hex32(addr); });
        return;
    }
    // A local count: several run_state calls in one test each get their own cap.
    const int n = std::min(ctx.iterations, iters);
    std::vector<u8> orig(kCompareEnd);
    for (int it = 0; it < n; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        // The stack region starts zeroed: records with unwritten bytes (frame_spine.md §4.1) then read
        // zero in the original, as T4R writes them.
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);
        // As in the whole-frame test: the routines that hand on stack records with unwritten bytes get
        // their frame zeroed on entry (frame_spine.md §4.1), the size read from their prologue.
        for (u32 at : {0x1A4510u, 0x1A5DA8u, 0x1F1628u, 0x241AD8u, 0x24E268u, 0x23BA70u, 0x23BFF8u, 0x269180u, 0x269248u, 0x241640u, 0x241448u, 0x241278u, 0x240F30u}) {
            u32 frame = 0;
            for (u32 k = 0; k < 16 && !frame; k++) {
                const u32 w = ee.r32(at + 4 * k);
                if ((w >> 16) == 0x27BD && s16(w) < 0)
                    frame = u32(-s32(s16(w)));
            }
            ee.probe(at, [frame](Ee& e) { std::memset(e.host_ptr(e.g32(29) - frame, frame), 0, frame); });
        }
        const StateArgs sa = setup(ram, ctx.rng);
        const std::vector<u32>& a = sa.ints;
        const std::vector<u8> base(ram.begin(), ram.end());
        std::vector<Arg> args;
        for (u32 v : a)
            args.push_back(Arg::integer(s64(s32(v))));
        for (u32 v : sa.floats)
            args.push_back(Arg::fbits(v));
        const std::array<u32, 4> vf9 = ee.vf[9]; // the stale VU0 register euler_matrix reads
        const CallResult oc = ee.call(addr, args, 2'000'000'000);
        const u32 orig_f0 = ee.fpr[0];
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), base.size());
        use_nested_outside(ee);
        for (u32 l = 0; l < 4; l++)
            fight::vu0_vf9()[l] = vf9[l];
        const fight::Ret pr = fight::dispatch(ram, addr, a.data(), u32(a.size()), sa.floats.data(),
                                              u32(sa.floats.size()));
        // The result, for ports that return one: v0 (low 32 bits, or all 64 for `wide`) or f0.
        if (const fight::Port* port = fight::find_port(addr)) {
            if (port->result == fight::Result::integer)
                ctx.expect_eq(u64(u32(oc.v0.lo)), u64(u32(pr.v0)), [&] { return "v0 iter " + std::to_string(it); });
            else if (port->result == fight::Result::wide)
                ctx.expect_eq(oc.v0.lo, pr.v0, [&] { return "v0 iter " + std::to_string(it); });
            else if (port->result == fight::Result::real)
                ctx.expect_eq(u64(orig_f0), u64(pr.f0), [&] { return "f0 iter " + std::to_string(it); });
        }
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 8; x += 4) {
            const u32 o = rd32(ByteSpan(orig), x), p = rd32(ram, x);
            if (o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "ram @" + hex32(x) + " iter " + std::to_string(it); });
            }
        }
    }
}

} // namespace t4r::diff
