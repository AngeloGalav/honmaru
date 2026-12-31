// The drawing: the routines that build the frame's display list (docs/specs/draw_pass.md), the original against the port
// from a RAM image (T4R_FIGHT_STATE), whole RAM and so the packets' ring compared. T4R_DRAW_OUT=<file> writes the original's
// RAM with the list closed by an END tag, for t4r_gsreplay.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>

#include "fight/dispatch.h"
#include "fight/draw_frame.h"
#include "fight/draw_list.h"
#include "gs/gs.h"
#include "state_run.h"
#include "vu1.h"

namespace t4r::diff {

namespace {

constexpr u32 kFrom = 0x1000D000, kList = 0x1000A0;

// VU0's programs, uploaded by the chain at 0x3094F0 (0x18D4E8 sends it at the start of the pass).
struct Vu0 {
    gs::Gs none;
    Vu1Interp vu{none};
    explicit Vu0(ByteSpan ram) {
        vu.exact = true;
        for (u32 tag = 0x3094F0; (rd32(ram, tag) >> 28 & 7) == 1; tag += 16 + 16 * rd16(ram, tag))
            vu.feed(ram.data() + tag + 8, 8 + 16 * rd16(ram, tag));
    }
    void run(Ee& e, u32 pc) {
        for (u32 r = 0; r < 32; r++)
            for (u32 c = 0; c < 4; c++)
                vu.vf[r][c] = e.vf[r][c];
        for (u32 r = 0; r < 16; r++)
            vu.vi[r] = e.vi[r];
        for (u32 c = 0; c < 4; c++)
            vu.acc[c] = e.vacc[c];
        vu.q = e.vq, vu.i = e.vi_reg, vu.clip = e.vclip;
        vu.run(pc);
        for (u32 r = 1; r < 32; r++)
            for (u32 c = 0; c < 4; c++)
                e.vf[r][c] = vu.vf[r][c];
        for (u32 r = 1; r < 16; r++)
            e.vi[r] = vu.vi[r];
        for (u32 c = 0; c < 4; c++)
            e.vacc[c] = vu.acc[c];
        e.vq = vu.q, e.vclip = vu.clip;
    }
};

// The scratchpad's words and the channel's registers as they stand when the frame starts to draw.
void drawing_state(Ee& ee) {
    ee.dma = true;
    std::memset(ee.host_ptr(Ee::kScratchBase, 0x4000), 0, 0x4000);
    const u32 split[] = {0x30000011, 0x31E740, 0x10000000, 0x50000011, 0x70000000};
    for (u32 k = 0; k < 5; k++)
        ee.w32(0x70000000 + 4 * k, split[k]);
    ee.w8(0x7000002F, 19);
    ee.w32(0x70000030, 0x7FFF);
    ee.w32(0x70000034, 0x10009000);
    ee.w32(0x10009030, 0x100000);
    ee.w32(kFrom, 0);
    ee.w32(kFrom + 0x10, kList);
}

struct PassEnd {};

// The main loop from a RAM image, up to the end of the frame's drawing.
struct FrameRun {
    std::vector<u8> state;
    std::unique_ptr<Vu0> vu0;
    bool ready = false;
    explicit FrameRun(DiffContext& ctx) {
        if (!load_fight_state(ctx, state))
            return;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        drawing_state(ee);
        vu0 = std::make_unique<Vu0>(state);
        ee.vu0_micro = [this](Ee& e, u32 pc) { vu0->run(e, pc); };
        for (u32 a : {0x29A660u, 0x229B60u, 0x286E60u, 0x22A0E8u, 0x2323A0u, 0x22A128u, 0x286EA8u, 0x22A140u})
            ee.hle(a, [](Ee& e) { e.set_v0(0); }, "wait");
        ready = true;
    }
    static std::string run(Ee& ee) {
        ee.call_stack.clear();
        std::string trap;
        try {
            ee.call(0x1969F8, {}, 2'000'000'000);
        } catch (const PassEnd&) {
        } catch (const EeTrap& x) {
            trap = std::string(" trap: ") + x.what() + " in";
            for (u32 a : ee.call_stack)
                trap += " " + hex32(a);
        }
        return trap;
    }
    static void done(Ee& ee) {
        ee.clear_hle();
        ee.clear_probes();
        ee.dma = false;
        ee.vu0_micro = nullptr;
    }
};

// Ported builders, each checked at every call of the frame.
constexpr u32 kBuilders[] = {
#include "draw_builders.inc"
};
// What the original leaves of its work and nothing reads: the clipper's matrices and buffers, the sprites' templates made
// at the first use.
constexpr struct {
    u32 from, to;
} kWork[] = {{0x2DB460, 0x2DB4A0}, {0x2DB550, 0x2DB5D0}, {0x357450, 0x357460}, {0x357BE8, 0x357BF0}, {0x1CDAF20, 0x1CDAFA0}, {0x3572D8, 0x3572F8}, {0x35727C, 0x357280}, {0x1CD7CE0, 0x1CD7CF0}};

// The bytes of a packet the original leaves as the scratchpad had them become zeros, or for registers' unused bits, so.
void scrub(std::span<u8> ram, u32 from, u32 to) {
    for (u32 a = from; a < to; a += 16) {
        const u32 q[4] = {rd32(ram, a), rd32(ram, a + 4), rd32(ram, a + 8), rd32(ram, a + 12)};
        const auto zero = [&](u32 at, u32 n) { std::memset(ram.data() + a + at, 0, n); };
        if (q[2] == 0x01000404 && q[3] == 0x6C15000B) {
            zero(0x58, 4), zero(0xD0, 16); // the texture's shift is two numbers, the lamps three rows
        } else if (q[0] == 0x11000000 && q[2] == 0x01000404 && q[3] == 0x6C850000) {
            if (rd32(ram, a + 0x1C) == 0 && rd32(ram, a + 0x2C) == 0)
                for (u32 k = 0; k < 18; k++)
                    zero(0x50 + 0x70 * k, 0x30); // the shadows' bones: a matrix of each 0x70 bytes
            else
                zero(0x780, 0x70);
            if (rd32(ram, a + 0x1C) == 0 && rd32(ram, a + 0x2C) == 0)
                zero(0x7F0, 0x40);
            zero(0x830, 0x30), zero(0x864, 12);
        } else if (q[1] == 0xC12E4000 && q[2] == 0x12412412) { // a corner left out
            if (rd32(ram, a + 0x9C) == 0x8000)
                zero(0x10, 0x30);
            if (rd32(ram, a + 0xCC) == 0x8000)
                zero(0xA0, 0x2C);
        } else if (q[0] == 1 && q[1] == 0x10000000 && (q[2] == 7 || q[2] == 9)) {
            zero(0x18, 8);
        } else if (q[1] == 0x6C080020) {
            zero(0x80, 16);
        } else if (q[2] == 0x43 && q[3] == 0) {
            const u32 how = q[0] & 0xFF;
            wr32(ram, a, how);
            wr32(ram, a + 4, (how >> 4 & 3) == 2 ? q[1] & 0xFF : 0);
        }
    }
}

Ee* s_ee = nullptr;
std::map<u32, u32> s_missing;

fight::Ret nested(std::span<u8>, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    ++s_missing[addr];
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    for (u32 i = 0; i < nf; i++)
        args.push_back(Arg::fbits(f[i]));
    s_ee->w32(kFrom + 0x10, fight::draw_list_at());
    const CallResult r = s_ee->call_nested(addr, args, sp);
    fight::draw_list_set(s_ee->r32(kFrom + 0x10));
    return fight::Ret{r.v0.lo, r.f0, false};
}

} // namespace

DIFF_TEST(draw_builders, "every call of a ported builder of the display list in a frame, on the frame's own RAM; T4R_DRAW_ONLY=<hex>") {
    FrameRun frame(ctx);
    if (!frame.ready)
        return;
    Ee& ee = ctx.ee;
    s_ee = &ee;
    s_missing.clear();
    constexpr u32 kEnd = 0x1F00000;
    const char* only = std::getenv("T4R_DRAW_ONLY");
    if (const char* p = std::getenv("T4R_POKE")) // <address>=<word>,... in hex, before the frame: to reach what no capture shows
        for (char* at = const_cast<char*>(p); *at;) {
            const u32 a = u32(std::strtoul(at, &at, 16)), v = u32(std::strtoul(at + 1, &at, 16));
            ee.w32(a, v);
            at += *at == ',';
        }
    std::map<u32, u32> calls;
    bool in_port = false;
    u32 sent = 0;
    std::vector<u32> todo;
    for (u32 a : kBuilders)
        if (!only || a == std::strtoul(only, nullptr, 16))
            todo.push_back(a);
    for (u32 addr : todo) {
        std::function<void(Ee&)>* self = new std::function<void(Ee&)>;
        *self = [&, addr, self](Ee& e) {
            if (in_port || ++calls[addr] > 40) { // enough of them; let the original go on
                e.hle_fall_through = true;
                return;
            }
            const fight::Port* port = fight::find_port(addr);
            if (!port) {
                ctx.expect_eq(1, 0, [&] { return "no port for " + hex32(addr); });
                throw PassEnd{};
            }
            u32 a[8], f[8], t[8];
            std::vector<Arg> args;
            for (u32 k = 0; k < 8; k++)
                a[k] = e.g32(int(4 + k)), t[k] = e.g32(int(8 + k)), f[k] = e.fpr[12 + k];
            for (u32 k = 0; k < 8; k++)
                args.push_back(Arg::integer(s64(e.a(int(k)))));
            for (u32 k = 0; k < 8; k++)
                args.push_back(Arg::fbits(f[k]));
            const u32 sp = e.g32(29), at = e.r32(kFrom + 0x10);
            std::span<u8> ram(e.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
            std::memset(ram.data() + sp - 0x2000, 0, 0x2000);
            const std::vector<u8> before(ram.begin(), ram.end());
            std::array<u8, 0x4000> pad;
            std::memcpy(pad.data(), e.host_ptr(Ee::kScratchBase, 0x4000), pad.size());
            in_port = true;
            fight::draw_list_open(true);
            fight::dispatch_set_outside(nested);
            fight::dispatch_set_sp(sp - port->frame);
            fight::draw_list_set(at);
            const fight::Ret pr = fight::run_port(*port, ram, a, f, t, sp - port->frame);
            in_port = false;
            fight::draw_list_open(false);
            const u32 end = fight::draw_list_at();
            std::vector<u8> ported(ram.begin(), ram.begin() + kEnd);
            std::memcpy(ram.data(), before.data(), before.size());
            std::memcpy(e.host_ptr(Ee::kScratchBase, 0x4000), pad.data(), pad.size());
            e.w32(kFrom + 0x10, at);
            const std::string what = hex32(addr) + " call " + std::to_string(calls[addr]) + " a " + hex32(a[0]) + " " + hex32(a[1]);
            e.unhle(addr);
            const CallResult r = e.call_nested(addr, args, sp);
            e.hle(addr, [self](Ee& x) { (*self)(x); }, "builder");
            ctx.sample();
            sent += e.r32(kFrom + 0x10) - at;
            const u32 orig_end = e.r32(kFrom + 0x10);
            ctx.expect_eq(orig_end - at, end - at, [&] { return what + ": bytes in the list"; });
            if (port->result == fight::Result::integer)
                ctx.expect_eq(u64(u32(r.v0.lo)), u64(u32(pr.v0)), [&] { return what + ": v0"; });
            std::vector<u8> theirs(ram.begin(), ram.begin() + kEnd);
            scrub(theirs, at, orig_end);
            scrub(ported, at, end);
            for (const auto& w : kWork)
                std::memcpy(ported.data() + w.from, theirs.data() + w.from, w.to - w.from);
            u32 bad = 0;
            if (const char* to = std::getenv("T4R_DRAW_DUMP"); to && theirs != ported) // both lists of the last mismatch
                for (const auto* v : {&theirs, &ported})
                    if (FILE* f = std::fopen((std::string(to) + (v == &theirs ? ".orig" : ".ours")).c_str(), "wb")) {
                        std::fwrite(v->data() + at, 1, orig_end - at, f);
                        std::fclose(f);
                    }
            for (u32 x = 0; x < kEnd && bad < 6; x += 4)
                if (const u32 o = rd32(theirs, x), p = rd32(ported, x); o != p) {
                    ++bad;
                    ctx.expect_eq(o, p, [&] {
                        return what + (x >= at && x < orig_end ? ": list @" + hex32(x) + " +" + hex32(x - at) : ": ram @" + hex32(x));
                    });
                }
            e.set_v0(r.v0.lo);
            e.fpr[0] = r.f0;
        };
        ee.hle(addr, [self](Ee& x) { (*self)(x); }, "builder");
    }
    ee.probe(0x196C38, [](Ee&) { throw PassEnd{}; });
    const std::string trap = FrameRun::run(ee);
    if (!trap.empty())
        ctx.expect_eq(1, 0, [&] { return trap; });
    std::string line;
    for (const auto& [a, n] : calls)
        line += " " + hex32(a).substr(4) + "x" + std::to_string(n);
    ctx.note("calls:" + line);
    ctx.note("in the list: " + std::to_string(sent / 16) + " qwords");
    line.clear();
    for (const auto& [a, n] : s_missing)
        line += " " + hex32(a).substr(4) + "x" + std::to_string(n);
    ctx.note("routines without a port:" + line);
    FrameRun::done(ee);
    fight::dispatch_set_outside(nullptr);
}

DIFF_TEST(draw_ready, "0x1FFA70, the fighters made ready for a frame's drawing: as captured, with kind 10's lamps, with the end's lamps") {
    constexpr u32 kAll = 0x1F00000;
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    Ee& ee = ctx.ee;
    std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
    for (u32 k = 0; k < 40; k++) {
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        std::memcpy(ram.data(), state.data(), state.size());
        if (k >= 1 && k < 30) // the lamps' waves from any point
            for (u32 a : {0x1B21730u, 0x1B21734u, 0x1B2173Cu, 0x1B21740u, 0x1B21748u, 0x1B21750u, 0x1B21754u, 0x1B2175Cu, 0x1B21760u, 0x1B21768u})
                wr32(ram, a, 0x3F800000 + (k * 0x9E3779B1u * a >> 9)), wr32(ram, 0x2A8BF8, 10), wr32(ram, 0x1B21758, k & 1), wr32(ram, 0x1B21764, k >> 1 & 1);
        if (k >= 30) // no close-up, and the round's state
            wr32(ram, 0x2A8BF8, 0), wr32(ram, 0x357830, (k - 29) * 3);
        const std::vector<u8> before(ram.begin(), ram.end());
        const auto one = [&](bool port) {
            if (!port) {
                ee.call(0x1FFA70, {}, 200'000'000);
                return;
            }
            s_ee = &ee;
            fight::dispatch_set_outside(nested);
            fight::dispatch_set_sp(0x01FFE000);
            fight::dispatch(ram, 0x1FFA70, nullptr, 0);
            fight::dispatch_set_outside(nullptr);
        };
        one(false);
        std::vector<u8> theirs(ram.begin(), ram.begin() + kAll);
        std::memcpy(ram.data(), before.data(), before.size());
        one(true);
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kAll && bad < 6; x += 4)
            if (const u32 o = rd32(theirs, x), p = rd32(ram, x); o != p)
                ++bad, ctx.expect_eq(o, p, [&] { return "case " + std::to_string(k) + " ram @" + hex32(x); });
    }
    ee.clear_hle();
}

DIFF_TEST(draw_order, "0x196A78 to 0x196BC8 of the main loop: which builders a frame calls, by what is shown, vs t4r::fight::draw_frame") {
    static constexpr u32 kCalled[] = {0x256B40, 0x1FF888, 0x244648, 0x196940, 0x20DB98, 0x23A778, 0x246DC8, 0x247F80, 0x248498, 0x249A68, 0x1FEFE0};
    static constexpr u32 kHead[] = {0x2324C8, 0x22A578, 0x2325F8};
    static std::string s_calls; // the port's
    FrameRun frame(ctx);
    if (!frame.ready)
        return;
    Ee& ee = ctx.ee;
    std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
    const auto said = [](u32 addr, u32 a0, u32 a1) {
        const u32 n = addr == 0x1FF888 ? 2 : addr == 0x244648 || addr == 0x246DC8 || addr == 0x247F80 ? 1 : 0;
        return " " + hex32(addr) + (n > 0 ? "(" + hex32(a0) : "") + (n > 1 ? ", " + hex32(a1) : "") + (n > 0 ? ")" : "");
    };
    std::string theirs;
    for (u32 a : kHead)
        ee.hle(a, [](Ee& e) { e.set_v0(0); }, "head");
    for (u32 a : kCalled)
        ee.hle(a, [&, a](Ee& e) { theirs += said(a, e.g32(4), e.g32(5)), e.set_v0(0); }, "builder");
    ee.hle(0x1978A0, [](Ee&) { throw PassEnd{}; }, "end");
    static decltype(said) s_said = said;
    // Each fighter there (0x40, 0x80) and shown, the fighters' part of the picture, the stage's.
    for (u32 k = 0; k < 64; k++) {
        std::memcpy(ram.data(), frame.state.data(), frame.state.size());
        drawing_state(ee);
        for (u32 i = 0; i < 2; i++) {
            const u32 there = 0x40u << i;
            wr32(ram, 0x3579E0u, (rd32(ram, 0x3579E0u) & ~there) | (k >> i & 1 ? there : 0));
            wr32(ram, 0x1CC9600 + 8 * i, k >> (2 + i) & 1);
        }
        wr32(ram, 0x3579E4u, (rd32(ram, 0x3579E4u) & ~2u) | (k >> 4 & 1) * 2);
        wr32(ram, 0x3579E0, (rd32(ram, 0x3579E0) & ~8u) | (k >> 5 & 1) * 8);
        theirs.clear(), s_calls.clear();
        const std::string trap = FrameRun::run(ee);
        fight::draw_frame(ram, [](std::span<u8> all, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) -> u32 {
            if (std::find(std::begin(kCalled), std::end(kCalled), addr) != std::end(kCalled))
                return s_calls += s_said(addr, n > 0 ? a[0] : 0, n > 1 ? a[1] : 0), 0;
            return addr == 0x22A490 ? 0 : fight::hook_call_f(all, addr, a, n, f, nf);
        });
        ctx.sample();
        ctx.expect_eq(1, theirs == s_calls && trap.empty() && theirs.size() > 50, [&] { return "case " + std::to_string(k) + trap + ": the original" + theirs + ", the port" + s_calls; });
    }
    FrameRun::done(ee);
}

DIFF_TEST(draw_trial, "the frame's drawing by the original alone, from the main loop; T4R_DRAW_OUT=<file>") {
    FrameRun frame(ctx);
    if (!frame.ready)
        return;
    Ee& ee = ctx.ee;
    static constexpr u32 kSteps[] = {0x196A68, 0x196A78, 0x196A80, 0x196B00, 0x196B08, 0x196B10, 0x196B5C, 0x196B64, 0x196BB8, 0x196BC0, 0x196BC8,
                                     0x196BD0, 0x196BE8, 0x196BF0, 0x196BF8, 0x196C10, 0x196C18, 0x196C20, 0x196C38};
    std::string steps;
    u32 was = 0, at = 0;
    for (u32 a : kSteps)
        ee.probe(a, [&, a](Ee& e) {
            const u32 now = e.r32(kFrom + 0x10);
            if (at)
                steps += " " + hex32(at).substr(4) + "=" + std::to_string((now - was) / 16);
            was = now, at = a;
            if (a == 0x196C38)
                throw PassEnd{};
        });
    steps += FrameRun::run(ee);
    ctx.note("qwords by step:" + steps);
    const u32 end = ee.r32(kFrom + 0x10);
    ctx.note("list ends at " + hex32(end));
    ee.w64(end, 0x70000000);
    ee.w64(end + 8, 0);
    if (const char* to = std::getenv("T4R_DRAW_OUT"))
        if (FILE* f = std::fopen(to, "wb")) {
            std::fwrite(ee.host_ptr(0, Ee::kRamSize), 1, Ee::kRamSize, f);
            std::fclose(f);
        }
    ctx.sample();
    FrameRun::done(ee);
}

} // namespace t4r::diff
