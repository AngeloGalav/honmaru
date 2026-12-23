// The main loop (0x1969F8), whole passes of the original against t4r::fight::main_loop_frame, from a RAM image
// (T4R_FIGHT_STATE; T4R_FIGHT_FRAMES passes, 20 unless given). The steps that only drive the hardware, and the drawing
// ones the port leaves out, do nothing in the original's run (kLeftOut; docs/specs/main_loop.md). Each pass starts from
// the original's result. T4R_MODE4_PAD, _TRACE and _TO as in mode4_frames.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

#include "fight/card.h"
#include "fight/dispatch.h"
#include "fight/main_loop.h"
#include "state_run.h"
#include "fight/sound_frame.h"

namespace t4r::diff {

namespace {

constexpr u32 kCompareEnd = 0x1F00000, kReent = 0x3048A8, kReentEnd = 0x304B94;
constexpr u32 kLoop = 0x1969F8, kKernel = 0x3011A8, kTimers = 0x1E3B280; // libkernl's own, set up by its first timer
constexpr u32 kLoopHead = 0x196A28, kBackEdge = 0x196EEC;
constexpr u32 kLeftOut[] = {
    0x29A660, 0x229B60, 0x286E60, 0x22A0E8, 0x2323A0, 0x22A128, 0x286EA8, 0x22A140, 0x2324C8, 0x22A578, 0x2325F8, 0x256B40, 0x1FF888, 0x244648,
    0x196940, 0x20DB98, 0x23A778, 0x246DC8, 0x247F80, 0x248498, 0x249A68, 0x1FEFE0, 0x22B6A0, 0x250988, 0x27FDE8, 0x251290, 0x2512B8, 0x1DCA28,
    0x2512E0, 0x2329E0, 0x1EF428, 0x2211C0, 0x220B00, 0x213930, 0x1EF4D0, 0x1FFA70, 0x280620, 0x228D90,
    0x232A60, 0x227BD8, 0x287C00, 0x22A850,
    0x227568, 0x227598}; // the last two wait for the backdrop's video
Ee* s_ee = nullptr;
std::map<u32, u32> s_missing;
struct PassEnd {};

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

} // namespace

DIFF_TEST(main_loop_frames, "0x1969F8, whole passes of the main loop without the hardware's steps vs the port") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    const char* nf = std::getenv("T4R_FIGHT_FRAMES");
    const int frames = nf ? std::atoi(nf) : 20;
    std::map<int, u32> pads;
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
    s_missing.clear();
    u32 pad = 0;
    for (u32 a : kLeftOut)
        ee.hle(a, [](Ee& e) { e.set_v0(0); }, "loop_stub");
    ee.hle(fight::kRpcBusy, [](Ee& e) { e.set_v0(0); }, "rpc_busy"); // the sound driver, silent (diff_sound_frame.cpp has the frame's own test)
    for (u32 a : {fight::kMcSync, fight::kMcGetInfo, fight::kMcGetDir}) // no card
        ee.hle(a, [](Ee& e) { e.set_v0(0); }, "card_library");
    ee.hle(0x222788, [](Ee& e) { e.set_v0(0); }, "rpc_bind");
    ee.hle(fight::kRpcCall, [](Ee& e) { e.set_v0(0); }, "rpc_call");
    ee.hle(0x221540, [&pad](Ee& e) { e.set_v0(e.g32(4) == 0 ? pad : 0); }, "pad");
    ee.probe(kBackEdge, [](Ee&) { throw PassEnd{}; });
    for (u32 at : kStaleFrames) { // bytes nobody writes read as zero, as in mode4_frames
        u32 frame = 0;
        for (u32 k = 0; k < 16 && !frame; k++)
            if (const u32 w = rd32(state, at + 4 * k); (w >> 16) == 0x27BD && s16(w) < 0)
                frame = u32(-s32(s16(w)));
        ee.probe(at, [frame](Ee& e) { std::memset(e.host_ptr(e.g32(29) - frame, frame), 0, frame); });
    }
    u32 own = 0; // the loop's own stack frame
    for (u32 k = 0; k < 8 && !own; k++)
        if (const u32 w = rd32(state, kLoop + 4 * k); (w >> 16) == 0x27BD && s16(w) < 0)
            own = u32(-s32(s16(w)));
    std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
    std::vector<u8> orig(Ee::kRamSize);
    bool first = true;
    ee.probe(kLoopHead, [&](Ee& e) { // the program's start-up, run once before the loop, is not part of a pass
        if (first)
            std::memcpy(state.data(), e.host_ptr(0, Ee::kRamSize), kCompareEnd);
        first = false;
    });
    std::string states;
    u32 shown = ~0u;
    for (int fr = 0; fr < frames; fr++) {
        if (pads.count(fr))
            pad = pads[fr];
        std::memset(state.data() + kCompareEnd, 0, state.size() - kCompareEnd);
        if (const u32 st = rd32(state, 0x357D38) << 16 | rd32(state, 0x357D44) << 8 | rd32(state, 0x357830); st != shown) {
            shown = st;
            char t[48];
            std::snprintf(t, sizeof t, " %d:%u.%u/%X", fr, st >> 16, st >> 8 & 0xFF, st & 0xFF);
            states += t;
        }
        std::memcpy(ram.data(), state.data(), state.size());
        ee.call_stack.clear();
        try {
            ee.call(kLoop, {}, 2'000'000'000);
        } catch (const PassEnd&) {
        }
        ee.call_stack.clear();
        std::memcpy(orig.data(), ram.data(), orig.size());
        std::memcpy(ram.data(), state.data(), state.size());
        fight::dispatch_set_outside(nested);
        fight::dispatch_set_sp(Ee::kStackTop - own);
        if (const char* w = std::getenv("T4R_MODE4_WATCH"))
            fight::dispatch_watch(ram, u32(std::strtoul(w, nullptr, 16)));
        fight::main_loop_frame(ram, fight::hook_call_f, pad, 0);
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 6; x += 4)
            if ((x >= kReent && x < kReentEnd) || x == kKernel || (x >= kTimers && x < kTimers + 0x200) ||
                (x >= 0x1CCAA80 && x < 0x1CCAA98)) // the backdrop video's reader, whose waits are left out
                continue;
            else if (const u32 o = rd32(orig, x), p = rd32(ram, x); o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "frame " + std::to_string(fr) + " ram @" + hex32(x); });
            }
        state.swap(orig);
    }
    ctx.note("mode.state/round state from frame:" + states);
    std::vector<std::pair<u32, u32>> by;
    for (const auto& [a, c] : s_missing)
        by.push_back({c, a});
    std::sort(by.rbegin(), by.rend());
    std::string line;
    for (const auto& [c, a] : by)
        line += " " + hex32(a).substr(4) + "=" + std::to_string(c);
    ctx.note(std::to_string(by.size()) + " routines without a port:" + line);
    if (const char* to = std::getenv("T4R_MODE4_TO"))
        if (FILE* f = std::fopen(to, "wb")) {
            std::fwrite(state.data(), 1, state.size(), f);
            std::fclose(f);
        }
    fight::dispatch_set_outside(nullptr);
    ee.clear_hle();
    ee.clear_probes();
}

} // namespace t4r::diff
