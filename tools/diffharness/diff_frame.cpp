// Whole-frame differential test of the fight frame spine (src/fight/frame.cpp, J4 job 9). The original's
// sub-mode 13 handler 0x1DFE80 runs one frame from a mid-fight EE RAM image; the port's spine then runs
// the same frame from the same image, its calls going to the original's subsystems in the interpreter,
// and the whole RAM must match. Frame after frame, each starting from the original's result.
//
// The image is the user's own save state (game data, never committed): T4R_FIGHT_STATE names a 32 MiB
// EE RAM dump (docs/dev/DIFF_HARNESS.md, "Running one whole game frame"). Without it the test is skipped.
// T4R_FIGHT_FRAMES sets the frame count (default 30).

#include "harness.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>

#include "fight/frame.h"

namespace t4r::diff {

namespace {

constexpr u32 kRam = 0x2000000, kStackLow = 0x1FF0000, kCtx = 0x2A8BF8;
// GS, rumble, host printf and CD streaming: the same calls the whole-frame recipe stubs.
constexpr u32 kStubs[] = {0x181EF0, 0x182040, 0x1823E0, 0x220B00, 0x232A60, 0x287C00, 0x1FF888};

Ee* s_ee = nullptr;
u32 s_calls = 0;
std::map<u32, u32>* s_seen = nullptr; // callee -> frames it was called in (path coverage)
u32 s_watch = 0; // T4R_FRAME_WATCH: report the calls that change this word (debugging aid)

// The stack depth below the test's entry $sp at which each spine routine's callees start in the original
// (its frame and its callers' frames: 0x1DFE80 0x20, 0x19AA48 0x20, 0x19A3E8 0x40, 0x19A460 0x80,
// 0x19A790 0x10, 0x19A7B0 0x50). Callees that keep stack addresses (and those reading stale stack) then
// see the same values as in the original.
u32 depth(u32 from) {
    switch (from) {
    case 0x1DFE80: return 0x20;
    case 0x19AA48: return 0x40;
    case 0x19A3E8: return 0x80;
    case 0x19A460: return 0xC0;
    case 0x19A790: return 0x50;
    case 0x19A7B0: return 0x90;
    default: throw std::runtime_error("unknown spine routine");
    }
}

u32 call_original(std::span<u8>, u32 from, u32 addr, const u32* args, u32 n) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    ++s_calls;
    if (s_seen)
        ++(*s_seen)[addr];
    const u32 before = s_watch ? s_ee->r32(s_watch) : 0;
    s_ee->stack_top = Ee::kStackTop - depth(from);
    const u32 v = u32(s_ee->call(addr, a, 400'000'000).v0.lo);
    s_ee->stack_top = Ee::kStackTop;
    if (s_watch && s_ee->r32(s_watch) != before)
        std::fprintf(stderr, "frame watch: %08X -> %08X in call %X\n", before, s_ee->r32(s_watch), addr);
    return v;
}

bool read_state(const char* path, std::vector<u8>& out) {
    FILE* f = std::fopen(path, "rb");
    if (!f)
        return false;
    out.resize(kRam);
    const size_t got = std::fread(out.data(), 1, kRam, f);
    std::fclose(f);
    return got == kRam;
}

void load(Ee& ee, const std::vector<u8>& image) {
    ee.reset();
    std::memcpy(ee.host_ptr(0, kRam), image.data(), kRam);
    ee.syscall_nop = true;
    for (u32 s : kStubs)
        ee.hle(s, [](Ee& e) { e.set_v0(0); }, "frame_stub");
    // 0x269248 sends the round object a message built in its stack frame, and 0x26A8C8 leaves bytes
    // +6..7 and +0x12..0x13 of each fighter's record unwritten: the original passes whatever its stack
    // held there (docs/specs/frame_spine.md §4). Both runs get that buffer zeroed on entry.
    ee.probe(0x269248, [](Ee& e) { std::memset(e.host_ptr(e.g32(29) - 0x70, 0x70), 0, 0x70); });
}

} // namespace

DIFF_TEST(fight_frame_spine, "fn_001DFE80 (whole frame) vs t4r::fight::fight_tick") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state;
    if (!path || !read_state(path, state)) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a mid-fight EE RAM image");
        return;
    }
    const char* nf = std::getenv("T4R_FIGHT_FRAMES");
    const int frames = nf ? std::atoi(nf) : 30;
    const char* nw = std::getenv("T4R_FRAME_WATCH");
    s_watch = nw ? u32(std::strtoul(nw, nullptr, 16)) : 0;
    Ee& ee = ctx.ee;
    s_ee = &ee;
    std::vector<u8> orig(kRam);
    std::map<u32, u32> seen;
    s_seen = &seen;
    u32 flow_min = ~0u, flow_max = 0;
    for (int fr = 0; fr < frames; ++fr) {
        load(ee, state);
        ee.call(0x1DFE80, {Arg::integer(kCtx)}, 400'000'000);
        std::memcpy(orig.data(), ee.host_ptr(0, kRam), kRam);

        load(ee, state);
        s_calls = 0;
        const fight::FrameHooks h{call_original};
        fight::fight_tick(std::span<u8>(ee.host_ptr(0, kRam), kRam), kCtx, h);
        const u8* ours = ee.host_ptr(0, kRam);
        u32 diffs = 0, first = 0;
        for (u32 a = 0; a < kStackLow; a += 4)
            if (std::memcmp(orig.data() + a, ours + a, 4) != 0 && diffs++ == 0)
                first = a;
        ctx.expect_eq(0, diffs, [&] {
            u32 o, m;
            std::memcpy(&o, orig.data() + first, 4);
            std::memcpy(&m, ours + first, 4);
            char t[96];
            snprintf(t, sizeof t, "frame %d: %u words, first @0x%X orig %08X ours %08X", fr, diffs, first, o, m);
            return std::string(t);
        });
        const u32 flow = rd32(std::span<const u8>(orig), kCtx);
        flow_min = std::min(flow_min, flow), flow_max = std::max(flow_max, flow);
        std::memcpy(state.data(), orig.data(), kRam);
    }
    ee.clear_hle();
    ee.clear_probes();
    s_seen = nullptr;
    // Path markers: play = 0 (0x1C2BD0), closing (0x2693F0 / 0x2692E8), demo (0x2602C0), the round fade
    // (0x250C78), round end (a sub-mode 13 handler or the 0x14 request).
    std::string paths = "paths:";
    for (u32 m : {0x1C2BD0u, 0x2693F0u, 0x2692E8u, 0x2602C0u, 0x250C78u, 0x1A9B60u, 0x1A57E0u, 0x2259D0u, 0x1E8B08u,
                  0x1E95D8u, 0x1E8E80u, 0x1E91B0u, 0x1E8C38u, 0x1E99E8u, 0x1E8DE8u, 0x1E8D70u, 0x1E9808u, 0x197A18u}) {
        char t[32];
        snprintf(t, sizeof t, " %X=%u", m, seen.count(m) ? seen[m] : 0);
        paths += t;
    }
    ctx.note(paths);
    ctx.note(std::to_string(frames) + " frames, " + std::to_string(s_calls) + " calls in the last, flow word " +
             std::to_string(flow_min) + ".." + std::to_string(flow_max));
}

} // namespace t4r::diff
