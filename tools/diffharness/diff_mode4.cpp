// The whole of mode 4, frame by frame: the pads, the mode's handler (0x1DEB40) and the loop's mode switch
// (0x1978D0), the original against the ports, from any RAM image of mode 4 (T4R_FIGHT_STATE; T4R_FIGHT_FRAMES
// frames, 20 unless given). Each frame starts from the original's result. The routines without a port run
// as the original, and are listed with their calls: what the app still misses on this path.
//
//   T4R_MODE4_PAD=<frame>:<raw>[,...]   the first pad's raw word (hex) from that frame on
//   T4R_MODE4_WATCH=<addr>              the ports that change this word (hex), as they do
//   T4R_MODE4_PROBE=<addr>              the original's calls of this routine: the return address, $sp, $a0..$a2
//   T4R_MODE4_TRACE=1                   the fighters' moves, health and buttons as they change
//   T4R_MODE4_TO=<file>                 writes the last frame's RAM
//   T4R_MODE4_ORIG, T4R_MODE4_OURS=<file>  each frame's results, the last one stays

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "fight/dispatch.h"
#include "fight/input.h"
#include "state_run.h"

namespace t4r::diff {

namespace {

constexpr u32 kCompareEnd = 0x1F00000;
// The C library's own state (its _reent block: errno, set by atan2f(0, 0), and the stdio streams, set up by
// the first sprintf). Nothing in the game reads it.
constexpr u32 kReent = 0x3048A8, kReentEnd = 0x304B94;
Ee* s_ee = nullptr;
std::map<u32, u32>* s_missing = nullptr;

fight::Ret nested_logged(std::span<u8>, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    ++(*s_missing)[addr];
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    for (u32 i = 0; i < nf; i++)
        args.push_back(Arg::fbits(f[i]));
    const CallResult r = s_ee->call_nested(addr, args, sp);
    return fight::Ret{r.v0.lo, r.f0, false};
}

// `from`: the state to start in, -1 the image's. `frames`: how many, T4R_FIGHT_FRAMES says otherwise.
void run_mode4(DiffContext& ctx, int from, int frames) {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    if (rd32(state, 0x357D38) != 4) {
        ctx.note("skipped: the image is not in mode 4");
        return;
    }
    if (const char* nf = std::getenv("T4R_FIGHT_FRAMES"))
        frames = std::atoi(nf);
    std::map<int, u32> pads;
    if (const char* s = std::getenv("T4R_MODE4_SKIP"))
        fight::dispatch_skip(u32(std::strtoul(s, nullptr, 16)));
    for (const char* q = std::getenv("T4R_MODE4_PAD"); q && *q;) {
        char* end;
        const int at = int(std::strtol(q, &end, 10));
        pads[at] = *end == ':' ? u32(std::strtoul(end + 1, &end, 16)) : 0;
        q = *end ? end + 1 : end;
    }
    Ee& ee = ctx.ee;
    ee.reset();
    ee.clear_hle();
    ee.clear_probes();
    ee.syscall_nop = true;
    s_ee = &ee;
    std::map<u32, u32> missing;
    s_missing = &missing;
    std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
    std::vector<u8> orig(Ee::kRamSize);
    // Records on the stack with bytes nobody writes read as zero, as in fight_frame_spine.
    for (u32 at : kStaleFrames) {
        u32 frame = 0;
        for (u32 k = 0; k < 16 && !frame; k++)
            if (const u32 w = rd32(state, at + 4 * k); (w >> 16) == 0x27BD && s16(w) < 0)
                frame = u32(-s32(s16(w)));
        ee.probe(at, [frame](Ee& e) { std::memset(e.host_ptr(e.g32(29) - frame, frame), 0, frame); });
    }
    if (const char* w = std::getenv("T4R_MODE4_PROBE"))
        ee.probe(u32(std::strtoul(w, nullptr, 16)), [](Ee& e) {
            std::fprintf(stderr, "  probe: ra %X sp %X a0 %X a1 %X a2 %X\n", e.g32(31), e.g32(29), e.g32(4), e.g32(5), e.g32(6));
        });
    if (const char* st = std::getenv("T4R_MODE4_STATE"))
        from = std::atoi(st);
    if (from >= 0) {
        wr32(state, 0x357D44, u32(from));
        wr32(state, 0x357D48, 0x1F);
    }
    u32 pad = 0;
    std::string states;
    u32 shown = ~0u;
    for (int fr = 0; fr < frames; fr++) {
        if (pads.count(fr))
            pad = pads[fr];
        std::memset(state.data() + kCompareEnd, 0, state.size() - kCompareEnd);
        fight::input_frame(state, pad, 0);
        if (const u32 st = rd32(state, 0x357D44) << 8 | rd32(state, 0x357830); st != shown) {
            shown = st;
            char t[48];
            std::snprintf(t, sizeof t, " %d:%u/%X", fr, st >> 8, st & 0xFF);
            states += t;
        }
        std::memcpy(ram.data(), state.data(), state.size());
        ee.call(0x1DEB40, {}, 2'000'000'000);
        ee.call(0x1978D0, {}, 2'000'000'000);
        std::memcpy(orig.data(), ram.data(), orig.size());
        if (std::getenv("T4R_MODE4_TRACE")) // each fighter's move, health and buttons, when they change
            for (u32 i = 0; i < 2; i++) {
                const u32 f = rd32(orig, 0x2A9420 + 4 * i), w = rd32(state, 0x2A9420 + 4 * i);
                const u32 now[3] = {rd16(orig, rd32(orig, f + 0xC0) + 0x14), rd32(orig, f + 0x6BC), rd32(orig, f + 0x6D4)};
                const u32 was[3] = {rd16(state, rd32(state, w + 0xC0) + 0x14), rd32(state, w + 0x6BC), rd32(state, w + 0x6D4)};
                if (std::memcmp(now, was, sizeof now) != 0)
                    std::fprintf(stderr, "  %d P%u move %X health %d buttons %X wait %d\n", fr, i + 1, now[0], s32(now[1]), now[2],
                                 s32(rd32(orig, 0x361060 + 0x480 * i + 0x8C)));
            }
        if (const char* d = std::getenv("T4R_MODE4_ORIG")) // the original's result of this frame
            if (FILE* f = std::fopen(d, "wb")) {
                std::fwrite(orig.data(), 1, orig.size(), f);
                std::fclose(f);
            }
        std::memcpy(ram.data(), state.data(), state.size());
        fight::dispatch_set_outside(nested_logged);
        fight::dispatch_set_sp(Ee::kStackTop);
        if (const char* w = std::getenv("T4R_MODE4_WATCH"))
            fight::dispatch_watch(ram, u32(std::strtoul(w, nullptr, 16)));
        fight::dispatch(ram, 0x1DEB40, nullptr, 0);
        fight::dispatch(ram, 0x1978D0, nullptr, 0);
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 6; x += 4)
            if ((x >= kReent && x < kReentEnd))
                continue;
            else if (const u32 o = rd32(orig, x), p = rd32(ram, x); o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "frame " + std::to_string(fr) + " ram @" + hex32(x); });
            }
        if (const char* d = std::getenv("T4R_MODE4_OURS"))
            if (FILE* f = std::fopen(d, "wb")) {
                std::fwrite(ram.data(), 1, ram.size(), f);
                std::fclose(f);
            }
        state.swap(orig);
    }
    ctx.note("state/round state from frame:" + states);
    std::vector<std::pair<u32, u32>> by;
    for (const auto& [a, c] : missing)
        by.push_back({c, a});
    std::sort(by.rbegin(), by.rend());
    std::string line;
    for (const auto& [c, a] : by) {
        char t[32];
        std::snprintf(t, sizeof t, " %X=%u", a, c);
        line += t;
    }
    ctx.note(std::to_string(by.size()) + " routines without a port:" + line);
    if (const char* to = std::getenv("T4R_MODE4_TO"))
        if (FILE* f = std::fopen(to, "wb")) {
            std::fwrite(state.data(), 1, state.size(), f);
            std::fclose(f);
        }
    s_missing = nullptr;
}

} // namespace

DIFF_TEST(mode4_frames, "0x1DEB40 and 0x1978D0, whole frames of mode 4 from a RAM image vs the ports") { run_mode4(ctx, -1, 20); }
DIFF_TEST(mode4_game_over, "mode 4 from state 14: game over, then the title's mode") { run_mode4(ctx, 14, 240); }
DIFF_TEST(mode4_challenger, "mode 4 from state 16: a challenger, then the select screen's mode") { run_mode4(ctx, 16, 240); }
DIFF_TEST(mode4_continue, "mode 4 from state 18: the continue countdown") { run_mode4(ctx, 18, 240); }

} // namespace t4r::diff
