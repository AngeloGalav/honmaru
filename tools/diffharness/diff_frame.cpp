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
#include <utility>
#include <set>
#include <stdexcept>
#include <vector>

#include "disc/lz.h"
#include "fight/ai.h"
#include "fight/body.h"
#include "fight/conditions.h"
#include "fight/demo.h"
#include "fight/dispatch.h"
#include "fight/effects.h"
#include "fight/movement.h"
#include "fight/skeleton.h"
#include "fight/facing.h"
#include "fight/fighters.h"
#include "fight/frame.h"
#include "sdk/rand.h"
#include "fight/vec4.h"
#include "fight/headaim.h"
#include "fight/input.h"
#include "fight/hitbox.h"
#include "fight/keyframe.h"
#include "fight/moveset.h"
#include "fight/opponent.h"
#include "fight/pickup.h"
#include "fight/pose.h"
#include "fight/reaction.h"
#include "fight/round.h"
#include "fight/speed.h"
#include "fight/stage.h"
#include "sdk/rand.h"
#include "fight/tracking.h"
#include "fight/transitions.h"
#include "sdk/atan2.h"
#include "sdk/cvt.h"
#include "sdk/trig.h"

namespace t4r::diff {

namespace {

constexpr u32 kRam = 0x2000000, kStackLow = 0x1FF0000, kCtx = 0x2A8BF8;
// GS, rumble, host printf and CD streaming: the same calls the whole-frame recipe stubs.
constexpr u32 kStubs[] = {0x181EF0, 0x182040, 0x1823E0, 0x220B00, 0x232A60, 0x287C00, 0x1FF888};

// The routines whose stack records carry unwritten bytes into RAM (frame_spine.md §4.1): the round message
// 0x269248, and the builders of the effect records that 0x23C178 / 0x269180 copy into the round object's
// event log (the callers of those two), and 0x269180 itself, whose log message leaves +0xC unwritten.
constexpr u32 kStalePadding[] = {0x269248, 0x1C27E8, 0x1A4510, 0x1A5DA8, 0x1C1240, 0x20CEA8, 0x238AA0, 0x240650,
                                 0x240F30, 0x241278, 0x241448, 0x241640, 0x241938, 0x241AD8, 0x241CA8, 0x242040,
                                 0x25BD38, 0x261460, 0x269CE8, 0x23BFF8, 0x23F100, 0x269180, 0x24E268, 0x23BA70};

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

u32 run_original(u32 sp_depth, u32 addr, const u32* args, u32 n, bool last_is_f12 = false);

// The ported subsystems swapped in for the originals (T4R_FRAME_SWAPS: "all" (default), "none", or a comma
// list of hex addresses). Their own outside calls run the originals, nested below their frame.
std::set<u32> s_swaps;
u32 s_depth = 0; // the stack depth of the hooked call being replaced

// The round's outside calls run at 0x1BE1D0's depth (frame 0x30). The intro 0x1BC888 (frame 0x70,
// jumped to from 0x1BE1D0) passes a text buffer at its own sp, which the port writes as
// kRoundStackBuffer: such calls get the real address and run below the intro's frame. 0x1EFD20 and
// 0x251848 take $f12 after their integer arguments.
u32 round_outside(std::span<u8>, u32 addr, const u32* args, u32 n) {
    u32 depth = s_depth + 0x30;
    u32 a[8];
    for (u32 i = 0; i < n && i < 8; i++) {
        a[i] = args[i];
        if (a[i] == fight::kRoundStackBuffer && (addr == 0x2A2A00 || addr == 0x22B330 || addr == 0x1EFD20)) {
            depth = s_depth + 0x30 + 0x70;
            a[i] = Ee::kStackTop - depth;
        }
    }
    return run_original(depth, addr, a, n, addr == 0x1EFD20 || addr == 0x251848);
}

// A routine's frame size: the addiu $sp, $sp, -size among its first instructions.
u32 frame_of(Ee& ee, u32 at) {
    for (u32 k = 0; k < 16; k++) {
        const u32 w = ee.r32(at + 4 * k);
        if ((w >> 16) == 0x27BD && s16(w) < 0)
            return u32(-s32(s16(w)));
    }
    throw std::runtime_error("routine without a stack frame");
}

// The transition swap's effects (0x1C1240): its outside calls run the originals, at the depth of
// 0x1C1240 under 0x19A7B0 -> 0x1A67B0 -> 0x1A6348 -> 0x1A1BF8 -> 0x1A04C0 -> 0x1A0448. Vectors go
// through a buffer in 0x1C1240's own frame.
u32 s_effect_depth = 0;

u32 fx(u32 addr, std::initializer_list<u32> args) {
    return run_original(s_effect_depth, addr, args.begin(), u32(args.size()));
}

u32 fx_buffer() { return Ee::kStackTop - s_effect_depth + 0x20; }

const fight::EffectHooks& effect_original_hooks() {
    static const fight::EffectHooks h{
        [](std::span<u8>, u32 a) { fx(0x216538, {a}); },
        [](std::span<u8>, u32 a) { fx(0x216570, {a}); },
        [](std::span<u8>, s32 port, u32 pos) { fx(0x241AD8, {u32(port), pos}); },
        [](std::span<u8>, s32 port, u32 pos, s32 arg) { fx(0x241CA8, {u32(port), pos, u32(arg)}); },
        [](std::span<u8>, s32 port, u32 kind) { fx(0x220F38, {u32(port), kind}); },
        [](std::span<u8>, u32 kind, u32 staging) { fx(0x23C178, {kind, staging}); },
        [](std::span<u8>, u32 id, u32 staging) { fx(0x23BFF8, {id, staging}); },
        [](std::span<u8> ram, u32 id, u32 out[4]) {
            fx(0x1A89C8, {id, fx_buffer()});
            for (u32 i = 0; i < 4; i++)
                out[i] = rd32(ram, fx_buffer() + 4 * i);
        },
        [](std::span<u8>, u32 f, u32 p, u32 kind) { fx(0x1A8110, {f, p, kind}); },
        [](std::span<u8>, u32 a, u32 b, u32 c) { fx(0x1FEE60, {a, b, c}); },
        [](std::span<u8>, u32 a, u32 b, u32 c, u32 d) { fx(0x1FEED8, {a, b, c, d}); },
        [](std::span<u8>, u32 list, u32 kind, u32 f, u32 g, u32 p, s32 arg) {
            fx(0x21E890, {list, kind, f, g, p, u32(arg)});
        },
        [](std::span<u8>, u32 f, u32 kind, u32 p) { fx(0x226BE8, {f, kind, p}); },
        [](std::span<u8>, u32 f, u32 p, u32 a, u32 b) { fx(0x224A48, {f, p, a, b}); },
        [](std::span<u8>, u32 model, u32 arg) { fx(0x193A90, {model, arg}); },
        [](std::span<u8> ram, u32 matrix, u32 vec[4]) {
            for (u32 i = 0; i < 4; i++)
                wr32(ram, fx_buffer() + 4 * i, vec[i]);
            fx(0x255B38, {matrix, fx_buffer()});
            for (u32 i = 0; i < 4; i++)
                vec[i] = rd32(ram, fx_buffer() + 4 * i);
        },
        fight::effect_default_hooks().pose,
    };
    return h;
}

void effect_with_originals(std::span<u8> ram, u32 req, u32 f, u32 phase) {
    fight::req_effect(ram, req, f, phase, effect_original_hooks());
}

// Scratch for the move-setup step's callees: in the stack region, which is not compared.
constexpr u32 kStepScratch = 0x1FF8000;
// Scratch for the AI core's candidate arrays (at most 16 words each): same un-compared region.
constexpr u32 kAiScratch = 0x1FF7F00;

bool swapped(std::span<u8> ram, u32 addr, const u32* args, u32& v) {
    if (!s_swaps.count(addr))
        return false;
    v = 0;
    switch (addr) {
    case 0x25C028: v = fight::demo_active(ram) ? 1 : 0; return true;
    case 0x215E60: v = fight::demo_bit(ram, args[0], s32(args[1])) ? 1 : 0; return true;
    case 0x1A6990: fight::pickup_phase(ram, kStepScratch, fight::pickup_default_hooks()); return true;
    case 0x1A67B0: {
        s_effect_depth = s_depth;
        for (u32 r : {0x1A67B0u, 0x1A6348u, 0x1A1BF8u, 0x1A04C0u, 0x1A0448u, 0x1C1240u})
            s_effect_depth += frame_of(*s_ee, r);
        fight::transition_phase(ram, fight::TransitionHooks{fight::req_condition_pass, effect_with_originals});
        return true;
    }
    case 0x1BE1D0: fight::round_tick(ram, fight::RoundHooks{round_outside}); return true;
    default: return false;
    }
}

constexpr u32 kSwappable[] = {0x25C028, 0x215E60, 0x1A6990, 0x1A67B0, 0x1BE1D0};

// Self-contained ports (no outside calls of their own) swapped in wherever the original is called inside
// the port run, through the interpreter's HLE (T4R_FRAME_LEAVES=0 turns them off). Integer results are
// sign-extended into v0 as the originals leave them; float results go to f0.
std::map<u32, u32>* s_leaf_hits = nullptr;

std::span<u8> R(Ee& e) { return {e.host_ptr(0, kRam), kRam}; }
u32 A(Ee& e, int i) { return u32(e.a(i)); }
void ret(Ee& e, s32 v) { e.set32(2, u32(v)); }
void retf(Ee& e, u32 bits) { e.fpr[0] = bits; }

u32 s_movement_sp = 0;
u32 movement_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    for (u32 i = 0; i < nf; i++)
        a.push_back(Arg::fbits(fargs[i]));
    const u32 sp = s_movement_sp;
    const u32 v = u32(s_ee->call_nested(addr, a, sp).v0.lo);
    s_movement_sp = sp;
    return v;
}

u32 s_skeleton_sp = 0;
u32 skeleton_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    for (u32 i = 0; i < nf; i++)
        a.push_back(Arg::fbits(fargs[i]));
    const u32 sp = s_skeleton_sp;
    const CallResult res = s_ee->call_nested(addr, a, sp);
    s_skeleton_sp = sp;
    return addr == 0x297DA8 ? res.f0 : u32(res.v0.lo);
}

// The head aim's outside calls, nested at its frame: the float callees (the 0x251940 wrap and the
// 0x297DA8 asinf) return in f0, the rest in v0.
u32 s_headaim_sp = 0;
u32 headaim_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    for (u32 i = 0; i < nf; i++)
        a.push_back(Arg::fbits(fargs[i]));
    const u32 sp = s_headaim_sp;
    const CallResult res = s_ee->call_nested(addr, a, sp);
    s_headaim_sp = sp;
    return (addr == 0x251940 || addr == 0x297DA8) ? res.f0 : u32(res.v0.lo);
}

// T4R_HEADAIM_DIFF=1 (debugging aid): per head aim call, run the original nested, snapshot,
// restore, run the port, and report the first differing words of that single call.
bool s_headaim_diff = false;
u32 s_headaim_calls = 0;

void headaim_leaf(Ee& e) {
    s_headaim_sp = e.g32(29) - 0x270;
    const auto ram = R(e);
    const u32 f = A(e, 0);
    const auto run_port = [&] { fight::head_aim(ram, f, s_headaim_sp, fight::HeadAimHooks{headaim_outside}); };
    if (!s_headaim_diff) {
        run_port();
        return;
    }
    ++s_headaim_calls;
    std::fprintf(stderr, "headaim call %u f=%06x slot=%d state=%u pause=%u frame=%06x stale178=%08x\n",
                 s_headaim_calls, f, s16(rd16(ram, f + 0x3C)), rd32(ram, 0x357830),
                 (rd32(ram, 0x3580A0) | rd32(ram, 0x3580AC)) != 0 ? 1u : 0u, s_headaim_sp,
                 rd32(ram, s_headaim_sp + 0x178));
    std::vector<u8> base(kRam), orig(kRam);
    e.read_bytes(0, base.data(), kRam);
    e.unhle(0x18B5E8);
    if (std::getenv("T4R_HEADAIM_TRACE") && s_headaim_calls == 1)
        e.trace = true;
    e.call_nested(0x18B5E8, {Arg::integer(s64(s32(f)))}, e.g32(29));
    e.trace = false;
    e.read_bytes(0, orig.data(), kRam);
    auto o32 = [&](u32 a) { u32 v; memcpy(&v, orig.data() + a, 4); return v; };
    std::fprintf(stderr, "headaim call %u orig frame: 178=%08x 17c=%08x 180=%08x 170=%08x\n", s_headaim_calls,
                 o32(s_headaim_sp + 0x178), o32(s_headaim_sp + 0x17C), o32(s_headaim_sp + 0x180),
                 o32(s_headaim_sp + 0x170));
    for (u32 off : {0x10u, 0x20u, 0x40u, 0x70u, 0x80u, 0x90u, 0xD0u}) {
        std::fprintf(stderr, "  slot %02x orig:", off);
        for (u32 i = 0; i < 16; i += 4)
            std::fprintf(stderr, " %08x", o32(s_headaim_sp + off + i));
        std::fprintf(stderr, "\n");
    }
    const u32 fpx = o32(s_headaim_sp + 0x170);
    const u32 rig = o32(fpx + 0xF08), fpxx = o32(rig + 0x18C);
    auto dump_m = [&](const char* tag, u32 a) {
        std::fprintf(stderr, "  %s %06x:", tag, a);
        for (u32 i = 0; i < 0x40; i += 4)
            std::fprintf(stderr, " %08x", o32(a + i));
        std::fprintf(stderr, "\n");
    };
    dump_m("fp", fpxx);
    dump_m("fp+90", fpxx + 0x90);
    dump_m("fp+D0", fpxx + 0xD0);
    dump_m("fp+110ptr", fpxx + 0x110);
    dump_m("bone110", o32(fpxx + 0x110) + 0x40);
    dump_m("fp+120", fpxx + 0x120);
    dump_m("fp+1A0ptr", fpxx + 0x1A0);
    dump_m("bone1A0", o32(fpxx + 0x1A0) + 0x40);
    dump_m("fp+160", fpxx + 0x160);
    dump_m("fp+1B0", fpxx + 0x1B0);
    dump_m("fp+1F0", fpxx + 0x1F0);
    dump_m("fp+240", fpxx + 0x240);
    dump_m("fp+280", fpxx + 0x280);
    e.write_bytes(0, {base.data(), kRam});
    e.hle(0x18B5E8, [](Ee& x) { headaim_leaf(x); }, "frame_leaf");
    run_port();
    for (u32 off : {0x10u, 0x20u, 0x40u, 0x70u, 0x80u, 0x90u, 0xD0u}) {
        std::fprintf(stderr, "  slot %02x ours:", off);
        for (u32 i = 0; i < 16; i += 4)
            std::fprintf(stderr, " %08x", rd32(ram, s_headaim_sp + off + i));
        std::fprintf(stderr, "\n");
    }
    u32 n = 0;
    for (u32 i = 0; i < kRam && n < 400; i += 4) {
        if (i >= 0x1FF0000)
            continue; // the spine compares no stack
        u32 o, p2;
        memcpy(&o, orig.data() + i, 4);
        memcpy(&p2, ram.data() + i, 4);
        if (o != p2) {
            std::fprintf(stderr, "headaim diff call %u @%06x orig=%08x ours=%08x\n", s_headaim_calls, i, o, p2);
            ++n;
        }
    }
}

// The AI core's prob/cancel pointer calls (the function pointers at AI+0xAC/0xB0/0xB4) run as
// the originals, nested below the ported handler chain: 0x1C3E60 (0x10) + 0x1CBF50 (0x20)
// + 0x1C7130 (0xB0) + 0x1CA218 (0x60) = 0x140, plus slack.
u32 s_ai_sp = 0;
u32 ai_outside(u32 addr, u32 arg) {
    const u32 sp = s_ai_sp;
    const u32 v = u32(s_ee->call_nested(addr, {Arg::integer(s64(s32(arg)))}, sp).v0.lo);
    s_ai_sp = sp;
    return v;
}

// T4R_AI_DIFF=1 (debugging aid): per AI-core call, run the original nested, snapshot, restore,
// run the port, and report the first differing words of that single call.
bool s_ai_diff = false;
u32 s_ai_calls = 0;
constexpr u32 kAiDiffEnd = 0x400000; // AI block, queue, fighters, rand states; below the stack

void ai_leaf(Ee& e) {
    s_ai_sp = e.g32(29) - 0x150;
    const auto ram = R(e);
    const u32 ai = rd32(ram, 0x356178), self = rd32(ram, 0x35617C), core = rd32(ram, 0x356180);
    const auto run_port = [&] {
        return fight::ai_core_1c3e60(
            ram, ai, self, core, kAiScratch, fight::req_condition_pass,
            [](u32 a, u32 p) { return s32(ai_outside(p, a)); },
            [](u32 en, u32 p) { return s32(ai_outside(p, en)); });
    };
    if (!s_ai_diff) {
        ret(e, run_port());
        return;
    }
    ++s_ai_calls;
    std::vector<u8> base(kAiDiffEnd), orig(kAiDiffEnd);
    e.read_bytes(0, base.data(), kAiDiffEnd);
    e.unhle(0x1C3E60);
    e.call_nested(0x1C3E60, {}, e.g32(29));
    const u32 state_orig = e.r32(0x356174);
    e.read_bytes(0, orig.data(), kAiDiffEnd);
    e.write_bytes(0, {base.data(), kAiDiffEnd});
    e.hle(0x1C3E60, [](Ee& x) { ai_leaf(x); }, "frame_leaf");
    const s32 v = run_port();
    u32 n = 0;
    for (u32 i = 0; i < kAiDiffEnd && n < 16; i += 4) {
        u32 o, p2;
        memcpy(&o, orig.data() + i, 4);
        memcpy(&p2, ram.data() + i, 4);
        if (o != p2) {
            if (n == 0)
                std::fprintf(stderr, "ai diff call %u state orig=%x ours=%x\n", s_ai_calls,
                             state_orig, rd32(ram, 0x356174));
            std::fprintf(stderr, "ai diff call %u @%06x orig=%08x ours=%08x\n", s_ai_calls, i, o,
                         p2);
            ++n;
        }
    }
    ret(e, v);
}

// The ports run in place of the originals: the whole table of fight/dispatch.h, each entry through the
// interpreter's HLE at the original's entry point, its outside calls run as the originals nested below
// its frame. (Formerly a list here; the table is now shared with the engine.)
fight::Ret nested_outside(std::span<u8>, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf, u32 sp) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    for (u32 i = 0; i < nf; i++)
        a.push_back(Arg::fbits(fargs[i]));
    const u32 saved = fight::dispatch_sp();
    const CallResult res = s_ee->call_nested(addr, a, sp);
    fight::dispatch_set_sp(saved);
    return fight::Ret{res.v0.lo, res.f0, false};
}

void table_leaf(Ee& e, const fight::Port& p) {
    u32 a[8], f[8], t[8];
    for (int i = 0; i < 8; i++) {
        a[i] = A(e, i);
        f[i] = e.fpr[12 + i];
        t[i] = e.g32(8 + i); // t0..t7: a few callers pass the 5th and later arguments here
    }
    fight::dispatch_set_outside(nested_outside);
    const fight::Ret r = fight::run_port(p, R(e), a, f, t, e.g32(29) - p.frame);
    if (r.declined) { // the original runs instead (as the engine's dispatcher falls back to the outside)
        e.hle_fall_through = true;
        return;
    }
    if (p.result == fight::Result::integer)
        ret(e, s32(u32(r.v0)));
    else if (p.result == fight::Result::wide)
        e.set_v0(r.v0);
    else if (p.result == fight::Result::real)
        retf(e, r.f0);
}

std::set<u32> s_leaf_set; // empty: all

// T4R_LEAF_DIFF=<hex> (debugging aid): every call of that table leaf runs the original nested on a
// snapshot, then the port on the same snapshot, and the first calls whose RAM (stack excluded)
// differs are reported word by word. The port's result is the one the run continues with.
u32 s_leaf_diff = 0, s_leaf_diff_calls = 0, s_leaf_diff_reports = 0;
// T4R_FRAME_STUB=<hex,...>: these routines return 0 and do nothing (the engine's stand-ins), to
// find which missing port a live behaviour depends on.
std::set<u32> s_stub;
void install_leaves(Ee& ee);
void diff_leaf(Ee& e, const fight::Port& p) {
    ++s_leaf_diff_calls;
    std::vector<u8> base(kRam), orig(kRam);
    e.read_bytes(0, base.data(), kRam);
    std::vector<Arg> args;
    for (int i = 0; i < 8; i++)
        args.push_back(Arg::integer(s64(s32(A(e, i)))));
    for (int i = 0; i < 2; i++)
        args.push_back(Arg::fbits(e.fpr[12 + i]));
    const u32 sp = e.g32(29);
    // The original's whole subtree, with no leaf replaced: otherwise both sides would run the same
    // ports below this one and only its own body would be compared.
    for (const fight::Port& q : fight::port_table())
        e.unhle(q.addr);
    e.unhle(0x18B5E8);
    e.unhle(0x1C3E60);
    const CallResult res = e.call_nested(p.addr, args, sp);
    install_leaves(e);
    e.read_bytes(0, orig.data(), kRam);
    e.write_bytes(0, {base.data(), kRam});
    table_leaf(e, p);
    if (s_leaf_diff_reports >= 3)
        return;
    u32 n = 0;
    const auto ram = R(e);
    const bool stack = std::getenv("T4R_LEAF_DIFF_STACK") != nullptr; // the dead stack below sp too
    for (u32 i = 0; i < (stack ? kRam : kStackLow); i += 4) {
        const u32 o = rd32(ByteSpan(orig), i), q = rd32(ram, i);
        if (o == 0x01FFFFF0u && q == 0) // the nested call's sentinel $ra, saved by the original only
            continue;
        if (o != q && n++ < 40)
            std::fprintf(stderr, "leafdiff %s call %u @%06x orig=%08x ours=%08x\n", p.name, s_leaf_diff_calls, i, o, q);
    }
    if (u32(res.v0.lo) != e.g32(2))
        std::fprintf(stderr, "leafdiff %s call %u v0 orig=%08x ours=%08x\n", p.name, s_leaf_diff_calls,
                     u32(res.v0.lo), e.g32(2));
    if (n)
        ++s_leaf_diff_reports;
}

void install_leaves(Ee& ee) {
    // 0x242040 (juggle_wall_tick) reads its callers' stale f0/s0 (the gate-miss store at 0x2432D8)
    // and leaves f0/v1/LO modified; the C++ frame chain that calls it carries no guest register
    // context, so the port cannot reproduce those reads in the whole-frame run. It is verified by
    // its own diff test (diff_juggle_wall_tick.cpp, with the original's register replay) and stays
    // machine code here until the dispatcher carries caller registers (docs/HANDOFF.md).
    std::set<u32> skip = {0x00242040};
    for (const fight::Port& p : fight::port_table())
        if ((s_leaf_set.empty() || s_leaf_set.count(p.addr)) && !skip.count(p.addr))
            ee.hle(p.addr, [&p](Ee& e) {
                if (s_leaf_hits)
                    ++(*s_leaf_hits)[p.addr];
                if (p.addr == s_leaf_diff)
                    diff_leaf(e, p);
                else
                    table_leaf(e, p);
            }, "frame_leaf");
    // Debugging aids that replace two entries with a per-call original-vs-port diff.
    if (s_headaim_diff)
        ee.hle(0x18B5E8, [](Ee& e) { headaim_leaf(e); }, "frame_leaf");
    if (s_ai_diff)
        ee.hle(0x1C3E60, [](Ee& e) { ai_leaf(e); }, "frame_leaf");
    for (u32 a : s_stub)
        ee.hle(a, [](Ee& e) { e.set_v0(0); }, "frame_leaf");
}

u32 call_original(std::span<u8> ram, u32 from, u32 addr, const u32* args, u32 n) {
    u32 v;
    s_depth = depth(from);
    if (s_stub.count(addr))
        return 0;
    if (swapped(ram, addr, args, v)) {
        if (s_seen)
            ++(*s_seen)[addr];
        return v;
    }
    return run_original(depth(from), addr, args, n);
}

u32 run_original(u32 sp_depth, u32 addr, const u32* args, u32 n, bool last_is_f12) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(last_is_f12 && i + 1 == n ? Arg::fbits(args[i]) : Arg::integer(s64(s32(args[i]))));
    ++s_calls;
    if (s_seen)
        ++(*s_seen)[addr];
    const u32 before = s_watch ? s_ee->r32(s_watch) : 0;
    s_ee->stack_top = Ee::kStackTop - sp_depth;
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
    ee.clear_hle();
    std::memcpy(ee.host_ptr(0, kRam), image.data(), kRam);
    ee.syscall_nop = true;
    for (u32 s : kStubs)
        ee.hle(s, [](Ee& e) { e.set_v0(0); }, "frame_stub");
    // Routines that build a record in their stack frame, leave some of its bytes unwritten and pass it on:
    // the original sends whatever its stack held there (docs/specs/frame_spine.md §4.1). Both runs get
    // the routine's frame zeroed on entry.
    // The frame size is the routine's own: the addiu $sp, $sp, -size among its first instructions.
    for (u32 at : kStalePadding) {
        u32 frame = 0;
        for (u32 k = 0; k < 16 && !frame; k++) {
            const u32 w = ee.r32(at + 4 * k);
            if ((w >> 16) == 0x27BD && s16(w) < 0)
                frame = u32(-s32(s16(w)));
        }
        if (!frame)
            throw std::runtime_error("stale-padding routine without a stack frame");
        ee.probe(at, [frame](Ee& e) { std::memset(e.host_ptr(e.g32(29) - frame, frame), 0, frame); });
    }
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
    s_swaps.clear();
    const char* sw = std::getenv("T4R_FRAME_SWAPS");
    if (!sw || std::strcmp(sw, "all") == 0)
        s_swaps.insert(std::begin(kSwappable), std::end(kSwappable));
    else if (std::strcmp(sw, "none") != 0)
        for (const char* q = sw; *q;) {
            char* end;
            s_swaps.insert(u32(std::strtoul(q, &end, 16)));
            q = *end ? end + 1 : end;
        }
    const char* nl = std::getenv("T4R_FRAME_LEAVES");
    const bool leaves = !(nl && std::strcmp(nl, "0") == 0);
    s_leaf_set.clear();
    if (nl && std::strcmp(nl, "0") != 0 && std::strcmp(nl, "all") != 0)
        for (const char* q = nl; *q;) {
            char* end;
            s_leaf_set.insert(u32(std::strtoul(q, &end, 16)));
            q = *end ? end + 1 : end;
        }
    std::map<u32, u32> leaf_hits;
    s_leaf_hits = &leaf_hits;
    const char* nw = std::getenv("T4R_FRAME_WATCH");
    s_watch = nw ? u32(std::strtoul(nw, nullptr, 16)) : 0;
    s_ai_diff = std::getenv("T4R_AI_DIFF") != nullptr;
    if (const char* ld = std::getenv("T4R_LEAF_DIFF"))
        s_leaf_diff = u32(std::strtoul(ld, nullptr, 16));
    s_headaim_diff = std::getenv("T4R_HEADAIM_DIFF") != nullptr;
    s_stub.clear();
    if (const char* st = std::getenv("T4R_FRAME_STUB"))
        for (const char* q = st; *q;) {
            char* end;
            s_stub.insert(u32(std::strtoul(q, &end, 16)));
            q = *end ? end + 1 : end;
        }
    Ee& ee = ctx.ee;
    s_ee = &ee;
    std::vector<u8> orig(kRam);
    std::map<u32, u32> seen;
    s_seen = &seen;
    u32 flow_min = ~0u, flow_max = 0;
    const char* nd = std::getenv("T4R_FRAME_DUMP"); // debugging aid: write the state before this frame
    const int dump_at = nd ? std::atoi(nd) : -1;
    // T4R_FRAME_COVERAGE=<file>: count, per routine start of build/re/functions.tsv (T4R_FUNCTIONS
    // overrides the path), the entries during the original's frames, and write "addr<TAB>count" for
    // every routine entered. The port queue (tools/re/port_queue.py --coverage) scopes the work by it.
    const char* cov_path = std::getenv("T4R_FRAME_COVERAGE");
    static std::map<u32, u64> cov;
    static bool cov_on = false;
    cov.clear();
    std::vector<u32> starts;
    if (cov_path) {
        const char* fp = std::getenv("T4R_FUNCTIONS");
        if (FILE* f = std::fopen(fp ? fp : "build/re/functions.tsv", "r")) {
            char line[512];
            while (std::fgets(line, sizeof line, f))
                if (u32 a = u32(std::strtoul(line, nullptr, 16)))
                    starts.push_back(a);
            std::fclose(f);
        }
        if (starts.empty())
            ctx.note("coverage: no routine list (build/re/functions.tsv)");
        for (u32 a : starts)
            ee.add_probe(a, [a](Ee&) { if (cov_on) ++cov[a]; });
    }
    // T4R_FRAME_PAD=<raw0>[,<raw1>] (hex, the game's raw pad layout, input.md): before every frame the
    // ported pad pump (input_frame, 0x197800) runs on the state with these words held, for both runs.
    // T4R_FRAME_TRACE=1: per frame, each fighter's current record, move frame, queue and x, both runs.
    // A schedule takes ';'-separated holds "<raw0>[,<raw1>]@<from>-<to>" (frames inclusive); frames no
    // hold covers get zero words.
    const char* np = std::getenv("T4R_FRAME_PAD");
    struct Hold {
        u32 raw0, raw1;
        int from, to;
    };
    std::vector<Hold> holds;
    for (const char* q = np; q && *q;) {
        char* end;
        Hold h{u32(std::strtoul(q, &end, 16)), 0, 0, 1 << 30};
        if (*end == ',')
            h.raw1 = u32(std::strtoul(end + 1, &end, 16));
        if (*end == '@') {
            h.from = int(std::strtol(end + 1, &end, 10));
            h.to = *end == '-' ? int(std::strtol(end + 1, &end, 10)) : h.from;
        }
        holds.push_back(h);
        q = *end ? end + 1 : end;
    }
    const bool trace = std::getenv("T4R_FRAME_TRACE") != nullptr;
    auto trace_line = [](const char* tag, int fr, const u8* m) {
        const std::span<const u8> r(m, kRam);
        std::fprintf(stderr, "trace %d %s", fr, tag);
        for (u32 slot : {0x2A9420u, 0x2A9424u}) {
            const u32 f = rd32(r, slot);
            float x;
            std::memcpy(&x, m + f + 0x14, 4);
            std::fprintf(stderr, " | rec %06X fr %d id %X q %X/%06X in %X hp %d x %.1f", rd32(r, f + 0xC0),
                         int(s16(rd16(r, f + 0x94))), rd16(r, f + 0x15C), rd16(r, f + 0x328),
                         rd32(r, f + 0x334), rd32(r, f + 0x6D4), int(s32(rd32(r, f + 0x6BC))), x);
        }
        std::fprintf(stderr, "\n");
    };
    for (int fr = 0; fr < frames; ++fr) {
        if (np) {
            u32 pad0 = 0, pad1 = 0;
            for (const Hold& h : holds)
                if (fr >= h.from && fr <= h.to)
                    pad0 |= h.raw0, pad1 |= h.raw1;
            fight::input_frame(std::span<u8>(state.data(), kRam), pad0, pad1);
        }
        if (fr == dump_at)
            if (FILE* f = std::fopen("build/frame_state.bin", "wb")) {
                std::fwrite(state.data(), 1, kRam, f);
                std::fclose(f);
            }
        load(ee, state);
        if (s_watch)
            std::fprintf(stderr, "-- frame %d, original\n", fr);
        ee.watch = s_watch;
        if (cov_path) // load() re-installs the stale-padding probes over ours: chain ours again
            for (u32 a : kStalePadding)
                ee.add_probe(a, [a](Ee&) { if (cov_on) ++cov[a]; });
        cov_on = cov_path != nullptr;
        ee.call(0x1DFE80, {Arg::integer(kCtx)}, 400'000'000);
        cov_on = false;
        ee.watch = 0;
        std::memcpy(orig.data(), ee.host_ptr(0, kRam), kRam);

        load(ee, state);
        if (leaves)
            install_leaves(ee);
        s_calls = 0;
        if (s_watch)
            std::fprintf(stderr, "-- frame %d, port\n", fr);
        ee.watch = s_watch;
        const fight::FrameHooks h{call_original};
        fight::fight_tick(std::span<u8>(ee.host_ptr(0, kRam), kRam), kCtx, h);
        ee.watch = 0;
        const u8* ours = ee.host_ptr(0, kRam);
        if (trace) {
            trace_line("orig", fr, orig.data());
            trace_line("ours", fr, ours);
        }
        u32 diffs = 0, first = 0;
        for (u32 a = 0; a < kStackLow; a += 4)
            if (std::memcmp(orig.data() + a, ours + a, 4) != 0) {
                if (diffs++ == 0)
                    first = a;
                if (s_watch && diffs <= 16) {
                    u32 o, m;
                    std::memcpy(&o, orig.data() + a, 4);
                    std::memcpy(&m, ours + a, 4);
                    std::fprintf(stderr, "frame %d diff @0x%X orig %08X ours %08X\n", fr, a, o, m);
                }
            }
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
        // T4R_FRAME_OWN=1: the next frame starts from the port's result instead of the original's
        // (with T4R_FRAME_STUB, how the engine's own state evolves).
        static const bool own = std::getenv("T4R_FRAME_OWN") != nullptr;
        std::memcpy(state.data(), own ? ours : orig.data(), kRam);
    }
    ee.clear_hle();
    ee.clear_probes();
    s_seen = nullptr;
    if (cov_path) {
        if (FILE* f = std::fopen(cov_path, "w")) {
            for (auto [a, c] : cov)
                std::fprintf(f, "%06X\t%llu\n", a, (unsigned long long)c);
            std::fclose(f);
        }
        ctx.note("coverage: " + std::to_string(cov.size()) + " routines entered, written to " + cov_path);
    }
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
    std::string sws = "swapped in:";
    for (u32 a : s_swaps) {
        char t[16];
        snprintf(t, sizeof t, " %X", a);
        sws += t;
    }
    ctx.note(s_swaps.empty() ? "no ports swapped in" : sws);
    std::string lh = leaves ? "leaf ports hit:" : "leaf ports off";
    for (auto [a, c] : leaf_hits) {
        char t[32];
        snprintf(t, sizeof t, " %X=%u", a, c);
        lh += t;
    }
    s_leaf_hits = nullptr;
    ctx.note(lh);
    ctx.note(std::to_string(frames) + " frames, " + std::to_string(s_calls) + " calls in the last, flow word " +
             std::to_string(flow_min) + ".." + std::to_string(flow_max));
}

DIFF_TEST(frame_counter, "fn_00197C90 vs t4r::fight::frame_counter") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                      (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.w32(0x356018, v);
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197C90, {}).v0.lo);
        std::vector<u8> ram(0x357000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::frame_counter(ByteSpan(ram)),
                      [&] { return "counter " + std::to_string(v); });
    }
}

DIFF_TEST(flow_get_357784, "fn_00197DB8 vs t4r::fight::flow_get_357784") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357784, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197DB8, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357784(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_357788, "fn_0019A330 vs t4r::fight::flow_get_357788") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357788, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x0019A330, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357788(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_state, "fn_001BB590 vs t4r::fight::flow_state") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357830, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001BB590, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_state(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_357818, "fn_001BAE58 vs t4r::fight::flow_get_357818") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357818, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        const u64 orig = ee.call(0x001BAE58, {}).f0;
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357818(ByteSpan(ram)), [&] { return "bits"; });
    }
}

DIFF_TEST(flow_get_357814, "fn_001BAE50 vs t4r::fight::flow_get_357814") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357814, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        const u64 orig = ee.call(0x001BAE50, {}).f0;
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357814(ByteSpan(ram)), [&] { return "bits"; });
    }
}

DIFF_TEST(flow_set_3560f0, "fn_001B9E48 vs t4r::fight::flow_set_3560f0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3560F0, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001B9E48, {Arg::integer(v)});
        const u64 orig = ee.r32(0x3560F0);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_3560f0(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x3560F0), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3577e0, "fn_001A7270 vs t4r::fight::flow_get_3577e0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3577E0, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001A7270, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_3577e0(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(block_1b348d0_ptr, "fn_0020E4E8 vs t4r::fight::block_1b348d0_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x0020E4E8, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_1b348d0_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(camera_slot_80_ptr, "fn_00216670 vs t4r::fight::camera_slot_80_ptr") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 slot = u32(ctx.rng.range(0, 8));
        const u64 orig = ctx.ee.call(0x00216670, {Arg::integer(slot)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::camera_slot_80_ptr(slot)), [&] { return "address"; });
    }
}

DIFF_TEST(view_record_build, "fn_00209178 vs t4r::fight::view_record_build") {
    ctx.iterations = std::min(ctx.iterations, 50); // the window reaches 0x1B21780
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x5000, ta = 0x6000, tb = 0x6100, tc = 0x6200;
        ee.w32(0x1B21774, ta);
        ee.w32(0x1B21778, tb);
        ee.w32(0x1B21780, tc);
        for (u32 k = 0; k < 12; k++) ee.w32(ta + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 12; k++) ee.w32(tb + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 4; k++) ee.w32(tc + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x1B22000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x00209178, {Arg::ptr(p)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::view_record_build(port, p);
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(camera_slot_focal_ptr, "fn_00216658 vs t4r::fight::camera_slot_focal_ptr") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 slot = u32(ctx.rng.range(0, 8));
        const u64 orig = ctx.ee.call(0x00216658, {Arg::integer(slot)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::camera_slot_focal_ptr(slot)), [&] { return "address"; });
    }
}

DIFF_TEST(camera_slot_ptr, "fn_00216640 vs t4r::fight::camera_slot_ptr") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 slot = u32(ctx.rng.range(0, 8));
        const u64 orig = ctx.ee.call(0x00216640, {Arg::integer(slot)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::camera_slot_ptr(slot)), [&] { return "address"; });
    }
}

DIFF_TEST(flow_set_1cc9420, "fn_00215510 vs t4r::fight::flow_set_1cc9420") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x2F0));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1CC9420 + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00215510, {Arg::integer(i), Arg::integer(v)});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1cc9420(ram, i, v);
        ctx.sample();
        ctx.expect_eq(ee.r32(0x1CC9420 + 4 * i), rd32(ByteSpan(ram), 0x1CC9420 + 4 * i),
                      [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_1b3d7a8, "fn_00214308 vs t4r::fight::flow_get_1b3d7a8") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x200));
        ee.w32(0x1B3D7A8 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                      (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00214308, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1b3d7a8(ByteSpan(ram), i), [&] { return "word"; });
    }
}

DIFF_TEST(managed_buffer_base, "fn_002142D0 vs t4r::fight::managed_buffer_base") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x200));
        const u32 e = ctx.rng.chance(0.25) ? 0xFFFFFFFFu : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1B3D7A8 + 4 * i, e);
        const u64 orig = u32(ee.call(0x002142D0, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::managed_buffer_base(ByteSpan(ram), i))),
                      [&] { return "base"; });
    }
}

DIFF_TEST(fighter_set_19e_19f_flags,
          "fn_002164F0 vs t4r::fight::fighter_set_19e_19f_flags") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x340000, b = 0x341000;  // outside .text
        ee.w32(0x2CA540, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w16(a + 0x3C, u16(ctx.rng.range(0, 2)));
        ee.w32(a + 0xDA8, u32(s32(ctx.rng.range(-120, 120))));
        ee.w32(b + 0xDA8, u32(s32(ctx.rng.range(-120, 120))));
        const u64 orig = u32(ee.call(0x002164F0, {Arg::ptr(a), Arg::ptr(b)}).v0.lo);
        std::vector<u8> ram(0x359000);  // the window covers the fighters and 0x2CA540
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::fighter_set_19e_19f_flags(ram, a, b);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r8(a + 0x19E), rd8(ByteSpan(ram), a + 0x19E), [&] { return "19E"; });
        ctx.expect_eq(ee.r8(a + 0x19F), rd8(ByteSpan(ram), a + 0x19F), [&] { return "19F"; });
    }
}

DIFF_TEST(flow_phase7_end_pose, "fn_001AE4A0 vs t4r::fight::flow_phase7_end_pose") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B23000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x340000, b = 0x341000;  // outside .text
        ee.w32(0x2A9420, a);
        ee.w32(0x2A9424, b);
        ee.w8(a + 0x19D, ctx.rng.chance(0.5) ? u8(0) : u8(1));
        for (u32 f : {a, b}) {
            ee.w8(f + 0x278, u8(ctx.rng.range(0, 2)));
            ee.w8(f + 0x27B, ctx.rng.chance(0.5) ? u8(0) : u8(1));
            ee.w16(f + 0x3E, u16(ctx.rng.range(0, 0x3F)));
            ee.w16(f + 0x40, u16(ctx.rng.range(0, 0xFFFF)));
            ee.w16(f + 0x42, u16(ctx.rng.range(0, 0xFFFF)));
        }
        // the wall gate inputs (0x1AD788) and the apply gate
        ee.w32(0x2AE618, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w32(0x2AE61C, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w32(0x2AF140, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w32(0x2AF210, ctx.rng.chance(0.5) ? 0u : 1u);
        ee.w32(0x2C7A24, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 0x90; k += 2)  // the per-move end-animation table
            ee.w16(0x2AEF78 + 0x63C + k, u16(ctx.rng.range(0, 0xFFFF)));
        for (u32 id = 0; id < 0x40; ++id) {  // random destinations, so every write shows up
            ee.w32(0x357970 + 4 * id, u32(ctx.rng.range(0, 3)));
            for (u32 k = 0; k < 12; k += 4) {
                ee.w32(0x1B21850 + 16 * id + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
                ee.w32(0x1B21870 + 12 * id + k, u32(ctx.rng.range(0, 3)));
            }
            for (u32 i = 0; i < 3; ++i)
                for (u32 k = 0; k < 12; k += 4)
                    ee.w32(0x1B21890 + 0x30 * id + 16 * i + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        std::vector<u8> port(0x1B23000);  // the original writes the compared regions: snapshot first
        ee.read_bytes(0, port.data(), port.size());
        ee.call(0x001AE4A0, {});
        fight::flow_phase7_end_pose(port);
        ctx.sample();
        ctx.expect_eq(ee.r32(0x2C7A24), rd32(ByteSpan(port), 0x2C7A24), [&] { return "2c7a24"; });
        for (u32 f : {a, b}) {
            ctx.expect_eq(ee.r16(f + 0x40), rd16(ByteSpan(port), f + 0x40), [&] { return "40"; });
            ctx.expect_eq(ee.r16(f + 0x42), rd16(ByteSpan(port), f + 0x42), [&] { return "42"; });
            ctx.expect_eq(ee.r8(f + 0x27B), rd8(ByteSpan(port), f + 0x27B), [&] { return "27B"; });
            const u32 id = rd16(ByteSpan(port), f + 0x3E);
            ctx.expect_eq(ee.r32(0x357970 + 4 * id), rd32(ByteSpan(port), 0x357970 + 4 * id),
                          [&] { return "flag"; });
            for (u32 k = 0; k < 12; k += 4) {
                const u32 d1 = 0x1B21850 + 16 * id + k, d3 = 0x1B21870 + 12 * id + k;
                ctx.expect_eq(ee.r32(d1), rd32(ByteSpan(port), d1), [&] { return "vec"; });
                ctx.expect_eq(ee.r32(d3), rd32(ByteSpan(port), d3), [&] { return "flags"; });
            }
            for (u32 i = 0; i < 3; ++i)
                for (u32 k = 0; k < 12; k += 4) {
                    const u32 d2 = 0x1B21890 + 0x30 * id + 16 * i + k;
                    ctx.expect_eq(ee.r32(d2), rd32(ByteSpan(port), d2), [&] { return "vecs"; });
                }
        }
    }
}

DIFF_TEST(flow_clear_1cca948_pair, "fn_00226338 vs t4r::fight::flow_clear_1cca948_pair") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCB000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 k = 0; k < 0x20; k += 4)
            ee.w32(0x1CCA940 + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00226338, {});
        std::vector<u8> ram(0x1CCB000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_1cca948_pair(ram);
        ctx.sample();
        for (u32 k = 0; k < 0x20; k += 4) {
            const u32 addr = 0x1CCA940 + k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(flow_calc_356000_gaps, "fn_00233510 vs t4r::fight::flow_calc_356000_gaps") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (const u32 addr : {0x356000u, 0x357268u, 0x35726Cu, 0x357270u})
            ee.w32(addr, ctx.rng.chance(0.3) ? u32(ctx.rng.range(0, 200))
                                             : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x00233510, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::flow_calc_356000_gaps(ByteSpan(ram)))),
                      [&] { return "result"; });
    }
}

DIFF_TEST(flow_node_alloc_1cd7b60, "fn_00233620 vs t4r::fight::flow_node_alloc_1cd7b60") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n1 = 0x330000, n2 = 0x330100, tail = ctx.rng.chance(0.5) ? n2 : 0u;
        const u32 payload = u32(ctx.rng.range(0, 0xFFFFFFFF));
        // Free list: n1 -> n2 -> 0 (or empty). Active list: tail -> 0.
        ee.w32(0x1CD7C24, ctx.rng.chance(0.15) ? 0u : n1);
        ee.w32(n1 + 0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(n1 + 4, ctx.rng.chance(0.5) ? n2 : 0u);
        ee.w32(n2 + 0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(n2 + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 n : {n1, n2})
            for (u32 off = 8; off <= 0x1C; off += 4) ee.w32(n + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CD7B60, tail);
        ee.w32(0x35726C, u32(ctx.rng.range(0, 0x40)));
        ee.w32(0, u32(ctx.rng.range(0, 0xFFFFFFFF)));  // a tail of 0 makes the original write
        ee.w32(4, u32(ctx.rng.range(0, 0xFFFFFFFF)));  // the new node's link at address 4
        std::vector<u8> ram(0x1CD8000);  // snapshot before: the original relinks the lists
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x00233620, {Arg::integer(payload)}).v0.lo);
        const u32 ours = fight::flow_node_alloc_1cd7b60(ram, payload);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "node"; });
        const std::vector<u32> addrs = {0, 4, 0x1CD7B60, 0x1CD7C24, 0x35726C,
                                        n1 + 0, n1 + 4, n1 + 8,  n1 + 0x10, n1 + 0x14,
                                        n1 + 0x18, n1 + 0x1C, n2 + 0, n2 + 4, n2 + 8,
                                        n2 + 0x10, n2 + 0x14, n2 + 0x18, n2 + 0x1C};
        for (u32 a : addrs)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_request_357a68, "fn_00233690 vs t4r::fight::flow_request_357a68") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n1 = 0x330000, n2 = 0x330100;
        const u32 payload = u32(ctx.rng.range(0, 0xFFFFFFFF)), bit = 1u << ctx.rng.range(0, 31);
        ee.w32(0x1CD7C24, ctx.rng.chance(0.2) ? 0u : n1);  // free list n1 -> n2/n0
        ee.w32(n1 + 4, ctx.rng.chance(0.5) ? n2 : 0u);
        ee.w32(n1 + 0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(n2 + 0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CD7B60, ctx.rng.chance(0.5) ? n2 : 0u);  // active tail
        ee.w32(0x35726C, u32(ctx.rng.range(0, 0x40)));
        ee.w32(0x357A68, ctx.rng.chance(0.4) ? bit : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x1CD8000);  // snapshot before: the original relinks and sets the mask
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x00233690, {Arg::integer(payload), Arg::integer(bit)}).v0.lo);
        const u32 ours = fight::flow_request_357a68(ram, payload, bit);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "node"; });
        const std::vector<u32> addrs = {0x1CD7B60, 0x1CD7C24, 0x35726C, 0x357A68, n1 + 0,
                                        n1 + 4,    n1 + 8,    n2 + 0,   n2 + 4};
        for (u32 a : addrs)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_request_2409f0, "fn_002433C0 vs t4r::fight::flow_request_2409f0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n1 = 0x330000;
        ee.w32(0x1CD7C24, ctx.rng.chance(0.2) ? 0u : n1);
        ee.w32(n1 + 4, 0);
        ee.w32(0x1CD7B60, 0);
        ee.w32(0x35726C, u32(ctx.rng.range(0, 0x40)));
        ee.w32(0x357A68, ctx.rng.chance(0.4) ? 1u : u32(ctx.rng.range(0, 0xFFFFFFFE)));
        std::vector<u8> ram(0x1CD8000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x002433C0, {}).v0.lo);
        const u32 ours = fight::flow_request_2409f0(ram);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "node"; });
        for (u32 a : {0x1CD7B60u, 0x1CD7C24u, 0x35726Cu, 0x357A68u, n1 + 0, n1 + 4, n1 + 8})
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_clear_flagged_records_1cdafa0,
          "fn_0023A708 vs t4r::fight::flow_clear_flagged_records_1cdafa0") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 g = 0; g < 0x27; ++g) {  // 39 group headers, each with its own record strip
            const u32 h = 0x1CDAFA0 + 0x10 * g, base = 0x330000 + 0x100 * g;
            ee.w32(h + 0x0, u32(ctx.rng.range(-2, 4)));  // count (sometimes ≤ 0)
            ee.w32(h + 0x4, base);
            ee.w32(h + 0xC, ctx.rng.chance(0.4) ? 1u : u32(ctx.rng.range(0, 3) + 2));
            for (u32 k = 0; k < 4; ++k)
                for (u32 off = 0; off < 0x40; off += 4)
                    ee.w32(base + 0x40 * k + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        std::vector<u8> ram(0x1CDB300);  // snapshot before: the original clears flagged slots
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0023A708, {});
        fight::flow_clear_flagged_records_1cdafa0(ram);
        ctx.sample();
        for (u32 g = 0; g < 0x27; ++g) {
            const u32 base = 0x330000 + 0x100 * g;
            for (u32 k = 0; k < 4; ++k)
                for (u32 off = 0; off < 0x40; off += 4) {
                    const u32 a = base + 0x40 * k + off;
                    ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a),
                                  [&] { return "word @" + hex32(a); });
                }
        }
    }
}

DIFF_TEST(block20_init, "fn_002346B0 vs t4r::fight::block20_init") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000;  // outside .text
        for (u32 k = 0; k < 0x20; k += 4)
            ee.w32(p + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002346B0, {Arg::ptr(p)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::block20_init(ram, p);
        ctx.sample();
        for (u32 k = 0; k < 0x20; k += 4) {
            const u32 addr = p + k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(mat_init_flip_yz, "fn_00235810 vs t4r::fight::mat_init_flip_yz") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000;  // outside .text
        const u32 f12 = u32(ctx.rng.range(0xC0000000, 0x42000000));
        for (u32 k = 0; k < 0x40; k += 4)
            ee.w32(p + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00235810, {Arg::ptr(p), Arg::fbits(f12)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::mat_init_flip_yz(ram, p, f12);
        ctx.sample();
        for (u32 k = 0; k < 0x40; k += 4) {
            const u32 addr = p + k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(obj_find_by_54, "fn_002358F8 vs t4r::fight::obj_find_by_54") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        const s32 n = s32(ctx.rng.range(-2, 8));
        ee.w32(o + 0x28, u32(n));
        const u32 key = u32(ctx.rng.range(0, 6));
        for (s32 i = 0; i < 8; i++) {
            const u32 e = 0x341000 + 0x100 * i;
            ee.w32(o + 0x30 + 4 * i, e);
            ee.w32(e + 0x54, u32(ctx.rng.range(0, 6)));
        }
        const u64 orig = u32(ee.call(0x002358F8, {Arg::ptr(o), Arg::integer(key)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::obj_find_by_54(ByteSpan(ram), o, key)), [&] { return "found"; });
    }
}

DIFF_TEST(obj_find_slot_by_54, "fn_00235930 vs t4r::fight::obj_find_slot_by_54") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        const s32 n = s32(ctx.rng.range(-2, 8));
        ee.w32(o + 0x28, u32(n));
        const u32 key = u32(ctx.rng.range(0, 6));
        for (s32 i = 0; i < 8; i++) {
            const u32 e = 0x341000 + 0x100 * i;
            ee.w32(o + 0x30 + 4 * i, e);
            ee.w32(e + 0x54, u32(ctx.rng.range(0, 6)));
        }
        const u64 orig = u32(ee.call(0x00235930, {Arg::ptr(o), Arg::integer(key)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::obj_find_slot_by_54(ByteSpan(ram), o, key)),
                      [&] { return "slot"; });
    }
}

DIFF_TEST(obj_bbd_add10_48, "fn_0026C8B8 vs t4r::fight::obj_bbd_add10_48") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1E35000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        ee.w32(o + 0x28, u32(ctx.rng.range(-2, 8)));
        for (u32 i = 0; i < 8; i++) {
            const u32 e = 0x341000 + 0x100 * i;
            ee.w32(o + 0x30 + 4 * i, e);
            ee.w32(e + 0x54, ctx.rng.chance(0.3) ? 0xBBDu : u32(ctx.rng.range(0, 3)));
            ee.w32(e + 0x48, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.w32(0x48, u32(ctx.rng.range(0x30000000, 0x42000000)));  // the e = 0 case
        std::vector<u8> ram(0x1E35000);  // snapshot before: the port reads what the original writes
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x0026C8B8, {Arg::ptr(o)}).v0.lo);
        const u32 ours = fight::obj_bbd_add10_48(ram, o);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "entry"; });
        ctx.expect_eq(ee.r32(0x1E3410C), rd32(ByteSpan(ram), 0x1E3410C), [&] { return "global"; });
        ctx.expect_eq(ee.r32(0x48), rd32(ByteSpan(ram), 0x48), [&] { return "zero"; });
        for (u32 i = 0; i < 8; i++) {
            const u32 addr = 0x341000 + 0x100 * i + 0x48;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "float"; });
        }
    }
}

DIFF_TEST(fighter_in_list_104, "fn_001A4C90 vs t4r::fight::fighter_in_list_104") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        for (u32 i = 0; i < 3; i++)
            ee.w32(o + 0x104 + 4 * i, u32(ctx.rng.range(0, 4)));
        const u32 v = ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 4)) : u32(ctx.rng.range(5, 9));
        const u64 orig = u32(ee.call(0x001A4C90, {Arg::ptr(o), Arg::integer(v)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::fighter_in_list_104(ByteSpan(ram), o, v)),
                      [&] { return "member"; });
    }
}

DIFF_TEST(char_model_index, "fn_001AC0C0 vs t4r::fight::char_model_index") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text
        const s32 id = ctx.rng.chance(0.5) ? s32(ctx.rng.range(0x10, 0x14))
                                           : s32(ctx.rng.range(-4, 0x20));
        ee.w16(f + 0x40, u16(id));
        const u64 orig = u32(ee.call(0x001AC0C0, {Arg::ptr(f)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::char_model_index(ByteSpan(ram), f))),
                      [&] { return "index"; });
    }
}

DIFF_TEST(char_model_record, "fn_001B2348 vs t4r::fight::char_model_record") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text
        const s32 id = ctx.rng.chance(0.5) ? s32(ctx.rng.range(0x10, 0x14))
                                           : s32(ctx.rng.range(-4, 0x20));
        ee.w16(f + 0x40, u16(id));
        const u64 orig = u32(ee.call(0x001B2348, {Arg::ptr(f)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::char_model_record(ByteSpan(ram), f)), [&] { return "record"; });
    }
}

DIFF_TEST(clut_base, "fn_00214320 vs t4r::fight::clut_base") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 charIdx = u32(ctx.rng.range(0, 0x100));
        const u32 e = ctx.rng.chance(0.25) ? 0xFFFFFFFFu : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1B3D7A8 + 4 * (charIdx + 7), e);
        const u64 orig = u32(ee.call(0x00214320, {Arg::integer(charIdx)}).v0.lo);
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::clut_base(ByteSpan(ram), charIdx))),
                      [&] { return "base"; });
    }
}

DIFF_TEST(flow_get_1b33b08, "fn_0020CAB8 vs t4r::fight::flow_get_1b33b08") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B34000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x9E));  // stays inside the 0x1B34000 window
        ee.w32(0x1B33B08 + 8 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                      (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x0020CAB8, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x1B34000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1b33b08(ByteSpan(ram), i), [&] { return "word"; });
    }
}

DIFF_TEST(buffer_table_get, "fn_00205CE8 vs t4r::fight::buffer_table_get") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B22000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x100));
        ee.w32(0x1B213C0 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                     (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00205CE8, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x1B22000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::buffer_table_get(ByteSpan(ram), i), [&] { return "word"; });
    }
}

DIFF_TEST(buffer_table_set, "fn_00205CD0 vs t4r::fight::buffer_table_set") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B22000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x100));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1B213C0 + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00205CD0, {Arg::integer(i), Arg::integer(v)});
        std::vector<u8> ram(0x1B22000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::buffer_table_set(ram, i, v);
        ctx.sample();
        ctx.expect_eq(ee.r32(0x1B213C0 + 4 * i), rd32(ByteSpan(ram), 0x1B213C0 + 4 * i),
                      [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_1000_triple, "fn_001A4CD0 vs t4r::fight::flow_set_1000_triple") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(f + 0x20C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(f + 0x210, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x356060, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001A4CD0, {Arg::integer(f)});
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1000_triple(ram, f);
        ctx.sample();
        for (const u32 addr : {f + 0x20C, f + 0x210, 0x356060u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(cursor_add_words, "fn_00291EB8 vs t4r::fight::cursor_add_words") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 4 * u32(ctx.rng.range(0, 0x100));
        const u32 n = u32(ctx.rng.range(0, 0x100));
        ee.w32(p, u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot: the port reads p+0
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00291EB8, {Arg::integer(p), Arg::integer(n)}).v0.lo);
        const u64 orig_word = u32(ee.r32(p));
        const u32 port = fight::cursor_add_words(ram, p, n);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), p), [&] { return "word"; });
    }
}

DIFF_TEST(obj_record16_patch_last, "fn_00291EE8 vs t4r::fight::obj_record16_patch_last") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 ctl = 0x5000;
        const u32 p = 0x6000 + 8 * u32(ctx.rng.range(0, 0x80)); // 8-aligned: the ld
        const u32 cursor = p + 4 * u32(ctx.rng.range(-8, 16));  // 4-aligned, may be below p
        for (u32 a = 0; a < 0x7000; a += 4)
            if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(ctl + 0x0, cursor);
        ee.w32(ctl + 0xC, p);
        ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF))); // the record's low word: flag+nibble
        ee.w32(p + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> mem(0x7000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig = u32(ee.call(0x00291EE8, {Arg::integer(ctl)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::obj_record16_patch_last(port, ctl);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(range_count_16, "fn_00291D18 vs t4r::fight::range_count_16") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 4 * u32(ctx.rng.range(0, 0x100));
        ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(p + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ctx.ee.call(0x00291D18, {Arg::integer(p)}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::range_count_16(ByteSpan(ram), p), [&] { return "count"; });
    }
}

DIFF_TEST(store_v_v_0, "fn_00291CB0 vs t4r::fight::store_v_v_0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(p + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(p + 8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00291CB0, {Arg::integer(p), Arg::integer(v)});
        const u64 orig_a = ee.r32(p);
        const u64 orig_b = ee.r32(p + 4);
        const u64 orig_c = ee.r32(p + 8);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::store_v_v_0(ram, p, v);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), p), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), p + 4), [&] { return "b"; });
        ctx.expect_eq(orig_c, rd32(ByteSpan(ram), p + 8), [&] { return "c"; });
    }
}

DIFF_TEST(flow_clear_1cc9cb4_pair, "fn_00222408 vs t4r::fight::flow_clear_1cc9cb4_pair") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1CC9CB4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CC9CB8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00222408, {});
        const u64 orig_a = ee.r32(0x1CC9CB4);
        const u64 orig_b = ee.r32(0x1CC9CB8);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_1cc9cb4_pair(ram);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x1CC9CB4), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x1CC9CB8), [&] { return "b"; });
    }
}

DIFF_TEST(flow_set_1e34cc0_pair_clear_52,
          "fn_00274DA8 vs t4r::fight::flow_set_1e34cc0_pair_clear_52") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1E35000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x340000;  // outside .text, 4-aligned
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(b + 0x28, u32(ctx.rng.range(0, 6)));  // the count, re-read every pass
        for (u32 k = 0; k < 8; k++) {                // the pointer array at b+0x30
            ee.w32(b + 0x30 + 4 * k, 0x350000 + 0x200 * k);
            ee.w16(0x350000 + 0x200 * k + 0x52, u16(ctx.rng.range(0, 0xFFFF)));
        }
        std::vector<u8> base(0x1E35000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes here
        ee.call(0x00274DA8, {Arg::integer(a), Arg::ptr(b)});
        std::vector<u8> orig(0x1E35000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_set_1e34cc0_pair_clear_52(port, a, b);
        ctx.sample();
        const auto win = [&](u32 lo, u32 hi) {
            for (u32 p = lo; p < hi; p++)
                ctx.expect_eq(orig[p], port[p], [&] { return "byte @" + hex32(p); });
        };
        win(0x1E34CC0, 0x1E34CC8);
        win(b, b + 0x54);
        for (u32 k = 0; k < 8; k++)
            win(0x350000 + 0x200 * k + 0x50, 0x350000 + 0x200 * k + 0x58);
    }
}

DIFF_TEST(flow_set_1e346b0_pair_clear_52,
          "fn_00272908 vs t4r::fight::flow_set_1e346b0_pair_clear_52") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1E346B0 and the slots
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x340000;  // outside .text, 4-aligned
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x2C1148 + 0x54 * 107 + 0x1C, ctx.rng.chance(0.5) ? 3u : 2u);  // slot 0x6B state
        ee.w32(b + 0x28, u32(ctx.rng.range(0, 6)));  // the count, re-read every pass
        for (u32 k = 0; k < 8; k++) {                // the pointer array at b+0x30
            ee.w32(b + 0x30 + 4 * k, 0x350000 + 0x200 * k);
            ee.w16(0x350000 + 0x200 * k + 0x52, u16(ctx.rng.range(0, 0xFFFF)));
        }
        std::vector<u8> base(0x1E35000);  // the window reaches the globals and the slot table
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes here
        ee.call(0x00272908, {Arg::integer(a), Arg::ptr(b)});
        std::vector<u8> orig(0x1E35000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_set_1e346b0_pair_clear_52(port, a, b);
        ctx.sample();
        const auto win = [&](u32 lo, u32 hi) {
            for (u32 p = lo; p < hi; p++)
                ctx.expect_eq(orig[p], port[p], [&] { return "byte @" + hex32(p); });
        };
        win(0x1E346B0, 0x1E346B8);
        win(b, b + 0x54);
        for (u32 k = 0; k < 8; k++)
            win(0x350000 + 0x200 * k + 0x50, 0x350000 + 0x200 * k + 0x58);
    }
}

DIFF_TEST(flow_set_1e34db0_pair_clear_52,
          "fn_00277620 vs t4r::fight::flow_set_1e34db0_pair_clear_52") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1E34DB0 and the slots
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x340000;  // outside .text, 4-aligned
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x2C1148 + 0x54 * 105 + 0x1C, ctx.rng.chance(0.5) ? 3u : 2u);  // slot 0x69 state
        ee.w32(b + 0x28, u32(ctx.rng.range(0, 6)));  // the count, re-read every pass
        for (u32 k = 0; k < 8; k++) {                // the pointer array at b+0x30
            ee.w32(b + 0x30 + 4 * k, 0x350000 + 0x200 * k);
            ee.w16(0x350000 + 0x200 * k + 0x52, u16(ctx.rng.range(0, 0xFFFF)));
        }
        std::vector<u8> base(0x1E35000);  // the window reaches the globals and the slot table
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes here
        ee.call(0x00277620, {Arg::integer(a), Arg::ptr(b)});
        std::vector<u8> orig(0x1E35000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_set_1e34db0_pair_clear_52(port, a, b);
        ctx.sample();
        const auto win = [&](u32 lo, u32 hi) {
            for (u32 p = lo; p < hi; p++)
                ctx.expect_eq(orig[p], port[p], [&] { return "byte @" + hex32(p); });
        };
        win(0x1E34DB0, 0x1E34DB8);
        win(b, b + 0x54);
        for (u32 k = 0; k < 8; k++)
            win(0x350000 + 0x200 * k + 0x50, 0x350000 + 0x200 * k + 0x58);
    }
}

DIFF_TEST(flow_record_copy_by_0_thunk,
          "fn_00268FB8 vs t4r::fight::flow_record_copy_by_0_thunk") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x340000, rec = 0x342000;  // outside .text
        const u32 tag = u32(ctx.rng.range(0, 8));
        for (u32 k = 0; k < 0x40; k++)  // the table: some slots 0, some point at records
            ee.w32(table + 4 * k,
                   ctx.rng.chance(0.25) ? 0u : u32(0x343000 + 0x100 * ctx.rng.range(0, 7)));
        for (u32 k = 0; k < 8; k++) {  // the records: random tags, lengths, payloads
            const u32 r = 0x343000 + 0x100 * k;
            ee.w16(r, u16(ctx.rng.range(0, 8)));
            ee.w32(r + 4, u32(ctx.rng.range(0, 0x40)));
            for (u32 a = r + 8; a < r + 0x60; a += 4)
                if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        for (u32 a = rec; a < rec + 0x60; a += 4)
            if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w16(rec, u16(tag));  // the tag, after the fill so it survives
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig = u32(ee.call(0x00268FB8, {Arg::ptr(0x344000), Arg::ptr(table),
                                                  Arg::ptr(rec)})
                                 .v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::flow_record_copy_by_0_thunk(port, 0x344000, table, rec);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_record_copy_by_0,
          "fn_00267608 vs t4r::fight::flow_record_copy_by_0") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x340000, rec = 0x342000;  // outside .text
        const u32 tag = u32(ctx.rng.range(0, 8));
        for (u32 k = 0; k < 0x40; k++)  // the table: some slots 0, some point at records
            ee.w32(table + 4 * k,
                   ctx.rng.chance(0.25) ? 0u : u32(0x343000 + 0x100 * ctx.rng.range(0, 7)));
        for (u32 k = 0; k < 8; k++) {  // the records: random tags, lengths, payloads
            const u32 r = 0x343000 + 0x100 * k;
            ee.w16(r, u16(ctx.rng.range(0, 8)));
            ee.w32(r + 4, u32(ctx.rng.range(0, 0x40)));
            for (u32 a = r + 8; a < r + 0x60; a += 4)
                if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        for (u32 a = rec; a < rec + 0x60; a += 4)
            if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w16(rec, u16(tag));  // the tag, after the fill so it survives
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig =
            u32(ee.call(0x00267608, {Arg::ptr(table), Arg::ptr(rec)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::flow_record_copy_by_0(port, table, rec);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(mem_copy, "fn_002A2314 vs t4r::fight::mem_copy") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        u32 dst = 0x340000 + u32(ctx.rng.range(0, 0x1F));
        u32 src = 0x350000 + u32(ctx.rng.range(0, 0x1F));
        if (ctx.rng.chance(0.2))
            dst = src + u32(ctx.rng.range(-0x20, 0x20));  // overlap, either direction
        if (dst == src) dst += 1;
        const u32 n = u32(ctx.rng.range(0, 0x61));
        for (u32 a = 0x340000; a < 0x351000; a += 4)
            if (ctx.rng.chance(0.4)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig =
            u32(ee.call(0x002A2314, {Arg::ptr(dst), Arg::ptr(src), Arg::integer(n)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::mem_copy(port, dst, src, n);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_clear_30_records, "fn_00183F18 vs t4r::fight::flow_clear_30_records") {
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> ram(0x1D45000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 a0 = 0x400000, p = 0x500000, b = 0x600000;
        ee.w32(a0 + 0x3C, u32(u16(s16(r.range(-0x100, 0x300)))));  // the index, low halfword
        ee.w32(a0 + 0xF08, p);
        ee.w32(p + 0x1B4, b);
        for (u32 a = a0 + 0xEC0; a < a0 + 0xED8; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = b; a < b + 0x200; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1D42A00; a < 0x1D44300; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const auto grab = [&](u32 from, u32 to) {
            ee.read_bytes(from, ram.data() + from, to - from);
        };
        grab(a0, a0 + 0xF10);
        grab(p, p + 0x1B8);
        grab(b, b + 0x200);
        grab(0x1D42A00, 0x1D44300);
        const CallResult orig = ee.call(0x00183F18, {Arg::ptr(a0)});
        const u32 ours = fight::flow_clear_30_records(ram, a0);
        ctx.sample();
        ctx.expect_eq(orig.v0.lo, u64(s64(s32(ours))), [&] { return "v0"; });
        for (u32 a = a0 + 0xEC0; a < a0 + 0xED8; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @a+" + hex32(a); });
        for (u32 a = b; a < b + 0x200; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "rec @" + hex32(a); });
        for (u32 a = 0x1D42A00; a < 0x1D44300; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "glob @" + hex32(a); });
    }
}

DIFF_TEST(mem_move, "fn_002A7004 vs t4r::fight::mem_move") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        u32 dst = 0x340000 + u32(ctx.rng.range(0, 0x1F));
        u32 src = 0x350000 + u32(ctx.rng.range(0, 0x1F));
        if (ctx.rng.chance(0.5))
            dst = src + u32(ctx.rng.range(-0x20, 0x20));  // overlap, either direction
        if (dst == src) dst += 1;
        const u32 n = u32(ctx.rng.range(0, 0x61));
        for (u32 a = 0x340000; a < 0x351000; a += 4)
            if (ctx.rng.chance(0.4)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig =
            u32(ee.call(0x002A7004, {Arg::ptr(dst), Arg::ptr(src), Arg::integer(n)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::mem_move(port, dst, src, n);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(block20_array_resize_234928,
          "fn_00234928 vs t4r::fight::block20_array_resize_234928") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 s0 = 0x340000;  // outside .text
        const u32 counts[] = {0, 1, 3, 5, 8, 0xFFFFFFFF};
        ee.w32(s0 + 0x10, counts[ctx.rng.range(0, 5)]);
        for (u32 a = s0 + 0x20; a < s0 + 0x200; a += 4)  // the record slots
            if (ctx.rng.chance(0.4)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 n = u32(ctx.rng.range(0, 9));
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig =
            u32(ee.call(0x00234928, {Arg::ptr(s0), Arg::integer(n)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::block20_array_resize_234928(port, s0, n);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_set_1e34d60_pair_clear_52,
          "fn_00276658 vs t4r::fight::flow_set_1e34d60_pair_clear_52") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1E35000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x340000;  // outside .text, 4-aligned
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x2C1148 + 0x54 * 103 + 0x1C, ctx.rng.chance(0.5) ? 3u : 2u);  // slot 0x67
        ee.w32(b + 0x28, u32(ctx.rng.range(0, 6)));  // the count, re-read every pass
        for (u32 k = 0; k < 8; k++) {                // the pointer array at b+0x30
            ee.w32(b + 0x30 + 4 * k, 0x350000 + 0x200 * k);
            ee.w16(0x350000 + 0x200 * k + 0x52, u16(ctx.rng.range(0, 0xFFFF)));
        }
        std::vector<u8> base(0x1E35000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes here
        const u64 orig =
            u32(ee.call(0x00276658, {Arg::integer(a), Arg::ptr(b)}).v0.lo);
        std::vector<u8> orig_mem(0x1E35000);
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = base;
        const u32 got = fight::flow_set_1e34d60_pair_clear_52(port, a, b);
        ctx.sample();
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        const auto win = [&](u32 lo, u32 hi) {
            for (u32 p = lo; p < hi; p++)
                ctx.expect_eq(orig_mem[p], port[p], [&] { return "byte @" + hex32(p); });
        };
        win(0x1E34D60, 0x1E34D80);
        win(0x3576C0, 0x3576C8);
        win(b, b + 0x54);
        for (u32 k = 0; k < 8; k++)
            win(0x350000 + 0x200 * k + 0x50, 0x350000 + 0x200 * k + 0x58);
    }
}

DIFF_TEST(flow_set_1e34c20_pair_clear_52,
          "fn_00273930 vs t4r::fight::flow_set_1e34c20_pair_clear_52") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1E35000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x340000;  // outside .text, 4-aligned
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (u32 p = 0x1E34C20; p < 0x1E34C34; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(b + 0x28, u32(ctx.rng.range(0, 6)));  // the count, re-read every pass
        for (u32 k = 0; k < 8; k++) {                // the pointer array at b+0x30
            ee.w32(b + 0x30 + 4 * k, 0x350000 + 0x200 * k);
            ee.w16(0x350000 + 0x200 * k + 0x52, u16(ctx.rng.range(0, 0xFFFF)));
        }
        std::vector<u8> base(0x1E35000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes here
        ee.call(0x00273930, {Arg::integer(a), Arg::ptr(b)});
        std::vector<u8> orig(0x1E35000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_set_1e34c20_pair_clear_52(port, a, b);
        ctx.sample();
        const auto win = [&](u32 lo, u32 hi) {
            for (u32 p = lo; p < hi; p++)
                ctx.expect_eq(orig[p], port[p], [&] { return "byte @" + hex32(p); });
        };
        win(0x1E34C20, 0x1E34C34);
        win(b, b + 0x54);
        for (u32 k = 0; k < 8; k++)
            win(0x350000 + 0x200 * k + 0x50, 0x350000 + 0x200 * k + 0x58);
    }
}

DIFF_TEST(flow_set_1e34d10_pair, "fn_00275998 vs t4r::fight::flow_set_1e34d10_pair") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1E35000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 b = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1E34D10, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1E34D14, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00275998, {Arg::integer(a), Arg::integer(b)});
        const u64 orig_a = ee.r32(0x1E34D10);
        const u64 orig_b = ee.r32(0x1E34D14);
        std::vector<u8> ram(0x1E35000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1e34d10_pair(ram, a, b);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x1E34D10), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x1E34D14), [&] { return "b"; });
    }
}

DIFF_TEST(flow_set_1e34c70_pair, "fn_00273FB0 vs t4r::fight::flow_set_1e34c70_pair") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1E35000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 b = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1E34C70, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1E34C74, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00273FB0, {Arg::integer(a), Arg::integer(b)});
        const u64 orig_a = ee.r32(0x1E34C70);
        const u64 orig_b = ee.r32(0x1E34C74);
        std::vector<u8> ram(0x1E35000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1e34c70_pair(ram, a, b);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x1E34C70), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x1E34C74), [&] { return "b"; });
    }
}

DIFF_TEST(flow_event_word_set_if_zero,
          "fn_002684F0 vs t4r::fight::flow_event_word_set_if_zero") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 old = ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF));
        ee.w32(p + 0xF8, old);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot: the port reads p+0xF8
        const u64 orig = u32(ee.call(0x002684F0, {Arg::integer(p), Arg::integer(v)}).v0.lo);
        const u64 orig_word = ee.r32(p + 0xF8);
        const u32 port = fight::flow_event_word_set_if_zero(ram, p, v);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), p + 0xF8), [&] { return "word"; });
    }
}

DIFF_TEST(flow_u32_by_0, "fn_00267530 vs t4r::fight::flow_u32_by_0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 obj = 0x340000 + 4 * u32(ctx.rng.range(0, 0x1000));  // outside .text
        const u32 idx = u32(ctx.rng.range(0, 0x100));
        ee.w16(obj, u16(idx));
        ee.w32(table + 4 * idx + 4, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                     (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00267530, {Arg::integer(table), Arg::integer(obj)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_u32_by_0(ByteSpan(ram), table, obj), [&] { return "word"; });
    }
}

DIFF_TEST(store_u16_u32_u16, "fn_00267498 vs t4r::fight::store_u16_u32_u16") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 lo = u32(ctx.rng.range(0, 0xFFFF));
        const u32 word = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 hi = u32(ctx.rng.range(0, 0xFFFF));
        ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(p + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x00267498,
            {Arg::integer(p), Arg::integer(lo), Arg::integer(word), Arg::integer(hi)}).v0.lo);
        const u64 orig_a = ee.r32(p);
        const u64 orig_b = ee.r32(p + 4);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::store_u16_u32_u16(ram, p, lo, word, hi);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), p), [&] { return "lo/hi"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), p + 4), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_1cd58c3_1, "fn_00231AE8 vs t4r::fight::flow_set_1cd58c3_1") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CD6000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w8(0x1CD58C3, u8(ctx.rng.range(0, 0xFF)));
        const u64 orig = ctx.ee.call(0x00231AE8, {}).v0.lo;
        const u64 orig_byte = ee.r8(0x1CD58C3);
        std::vector<u8> ram(0x1CD6000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::flow_set_1cd58c3_1(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_byte, rd8(ByteSpan(ram), 0x1CD58C3), [&] { return "byte"; });
    }
}

DIFF_TEST(flow_or_u8_set_1cd58c3,
          "fn_001EC070 vs t4r::fight::flow_or_u8_set_1cd58c3") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CD6000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text
        const u32 idx = u32(ctx.rng.range(0, 0x40));
        const u32 mask = u32(ctx.rng.range(0, 0xFF));
        ee.w8(f + 0x60 + idx, u8(ctx.rng.range(0, 0xFF)));
        ee.w8(0x1CD58C3, u8(ctx.rng.range(0, 0xFF)));
        std::vector<u8> base(0x1CD6000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig =
            u32(ee.call(0x001EC070, {Arg::integer(f), Arg::integer(idx), Arg::integer(mask)}).v0.lo);
        std::vector<u8> ram = base;
        const u32 ours = fight::flow_or_u8_set_1cd58c3(ram, f, idx, mask);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r8(f + 0x60 + idx), rd8(ByteSpan(ram), f + 0x60 + idx),
                      [&] { return "byte"; });
        ctx.expect_eq(ee.r8(0x1CD58C3), rd8(ByteSpan(ram), 0x1CD58C3), [&] { return "flag"; });
    }
}

DIFF_TEST(flow_or_bit_u64_set_1cd58c3,
          "fn_001EC0B8 vs t4r::fight::flow_or_bit_u64_set_1cd58c3") {
    ctx.iterations = std::min(ctx.iterations, 200); // the window reaches 0x1CD6000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000; // outside .text
        const u32 bit = u32(ctx.rng.range(0, 40)); // >= 32 exercises the sllv shift mask
        ee.w64(f + 0x58, u64(ctx.rng.range(0, 0xFFFFFFFF)) << 32 |
                             u64(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(0x1CD58C3, u8(ctx.rng.range(0, 0xFF)));
        std::vector<u8> base(0x1CD6000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig =
            u32(ee.call(0x001EC0B8, {Arg::integer(f), Arg::integer(s64(s32(bit)))}).v0.lo);
        std::vector<u8> ram = base;
        const u32 ours = fight::flow_or_bit_u64_set_1cd58c3(ram, f, bit);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r64(f + 0x58), rd64(ByteSpan(ram), f + 0x58), [&] { return "u64"; });
        ctx.expect_eq(ee.r8(0x1CD58C3), rd8(ByteSpan(ram), 0x1CD58C3), [&] { return "flag"; });
    }
}

DIFF_TEST(unlock_entries_apply, "fn_001EC100 vs t4r::fight::unlock_entries_apply") {
    ctx.iterations = std::min(ctx.iterations, 200); // the window reaches 0x1CD6000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000, list = 0x341000, entries = 0x342000;
        const s32 n = ctx.rng.chance(0.15) ? -1 : ctx.rng.range(0, 6);
        ee.w32(list, u32(n));
        ee.w32(list + 4, entries);
        for (s32 i = 0; i < n + 1; i++) { // one past the end too
            ee.w8(entries + 3 * u32(i) + 0, u8(ctx.rng.range(0, 3))); // kinds 0, 1, other
            ee.w8(entries + 3 * u32(i) + 1, u8(ctx.rng.range(0, 0x40)));
            ee.w8(entries + 3 * u32(i) + 2, u8(ctx.rng.range(0, 0xFF)));
        }
        for (u32 a = f + 0x58; a < f + 0xA4; a++)
            ee.w8(a, u8(ctx.rng.range(0, 0xFF)));
        ee.w8(0x1CD58C3, u8(ctx.rng.range(0, 0xFF)));
        std::vector<u8> base(0x1CD6000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x001EC100, {Arg::integer(f), Arg::integer(list)});
        std::vector<u8> ram = base;
        fight::unlock_entries_apply(ram, f, list);
        ctx.sample();
        for (u32 a = f + 0x58; a < f + 0xA4; a++)
            ctx.expect_eq(u64(ee.r8(a)), u64(rd8(ByteSpan(ram), a)),
                          [&] { return "byte @" + std::to_string(a); });
        ctx.expect_eq(ee.r8(0x1CD58C3), rd8(ByteSpan(ram), 0x1CD58C3), [&] { return "flag"; });
    }
}

DIFF_TEST(options_unlock_char, "fn_001EC1A0 vs t4r::fight::options_unlock_char") {
    ctx.iterations = std::min(ctx.iterations, 100); // the window reaches 0x1CD6000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = u32(ctx.rng.range(0, 3));
        ee.w16(0x30E100 + 0x1C * f, u16(ctx.rng.range(0, 0xFFFF))); // the s16 char id
        for (u32 a = 0x36C2F8; a < 0x36C380; a++) // options block: +0x40/+0x50 and write zone
            ee.w8(a, u8(ctx.rng.range(0, 0xFF)));
        for (u32 i = 0; i <= 9; i++) { // the stride-8 unlock-list table at 0x30F7A0
            const u32 list = 0x342000 + 0x100 * i;
            ee.w32(0x30F7A0 + 8 * i, u32(ctx.rng.range(0, 4)));
            ee.w32(0x30F7A0 + 8 * i + 4, list);
            for (u32 j = 0; j < 5; j++) { // one past the count too
                ee.w8(list + 3 * j + 0, u8(ctx.rng.range(0, 3)));
                ee.w8(list + 3 * j + 1, u8(ctx.rng.range(0, 0x40)));
                ee.w8(list + 3 * j + 2, u8(ctx.rng.range(0, 0xFF)));
            }
        }
        ee.w8(0x1CD58C3, u8(ctx.rng.range(0, 0xFF)));
        std::vector<u8> mem(0x1CD6000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig = u32(ee.call(0x001EC1A0, {Arg::integer(f)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::options_unlock_char(port, f);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_alloc_1b348d0_3, "fn_0020E610 vs t4r::fight::flow_alloc_1b348d0_3") {
    ctx.iterations = std::min(ctx.iterations, 200); // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D38, u32(ctx.rng.range(0, 15))); // flow_mode
        const u32 s0 = 0x1B3D6C0 + 24; // heap slot 2
        ee.w32(s0 + 4, u32(ctx.rng.range(0, 0x100000)));
        ee.w32(s0 + 8, u32(ctx.rng.range(0, 0x100000)));
        ee.w32(0x3579BC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0; a < 0x100000; a += 4)
            if (ctx.rng.chance(0.3)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> mem(0x1B3E000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0020E610, {});
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::flow_alloc_1b348d0_3(port);
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(arr20_alloc_clear_20cb60,
          "fn_0020CB60 vs t4r::fight::arr20_alloc_clear_20cb60") {
    ctx.iterations = std::min(ctx.iterations, 200); // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D38, u32(ctx.rng.range(0, 15))); // flow_mode
        const u32 s0 = 0x1B3D6C0 + 24; // heap slot 2
        ee.w32(s0 + 4, u32(ctx.rng.range(0, 0x100000))); // limit
        ee.w32(s0 + 8, u32(ctx.rng.range(0, 0x100000))); // cursor
        const u32 rec = 0x5000;
        const s32 n = s32(ctx.rng.range(-2, 6));
        ee.w32(rec + 0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(rec + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0; a < 0x100000; a += 4) // the arena the block lands in
            if (ctx.rng.chance(0.3)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> mem(0x1B3E000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig =
            u32(ee.call(0x0020CB60, {Arg::ptr(rec), Arg::integer(s64(n))}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const s32 got = fight::arr20_alloc_clear_20cb60(port, rec, u32(n));
        ctx.expect_eq(orig, u64(u32(got)), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(heap_alloc, "fn_00213E70 vs t4r::fight::heap_alloc") {
    ctx.iterations = std::min(ctx.iterations, 200); // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D38, u32(ctx.rng.range(0, 15))); // flow_mode
        const u32 heap = u32(ctx.rng.range(0, 0xC)); // heap slot index
        const u32 s0 = 0x1B3D6C0 + 12 * heap;
        ee.w32(s0 + 0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(s0 + 4, u32(ctx.rng.range(0, 0x2000000))); // limit
        ee.w32(s0 + 8, u32(ctx.rng.range(0, 0x2000000))); // cursor
        const u32 size = u32(ctx.rng.range(0, 0x1000));
        const u32 aligns[] = {0, 1, 2, 4, 8, 0x10, 0x40, 3, 0x1000};
        const u32 align = aligns[ctx.rng.range(0, 8)];
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size()); // snapshot: the original moves the cursor
        const u64 ret = u32(ee.call(
                0x00213E70,
                {Arg::integer(heap), Arg::integer(size), Arg::integer(0x40000),
                 Arg::integer(align)}).v0.lo);
        const u64 o0 = ee.r32(s0), o4 = ee.r32(s0 + 4), o8 = ee.r32(s0 + 8);
        const u32 got = fight::heap_alloc(ram, heap, size, align);
        ctx.sample();
        ctx.expect_eq(ret, u64(got), [&] { return "return"; });
        ctx.expect_eq(o0, rd32(ByteSpan(ram), s0), [&] { return "word +0"; });
        ctx.expect_eq(o4, rd32(ByteSpan(ram), s0 + 4), [&] { return "limit"; });
        ctx.expect_eq(o8, rd32(ByteSpan(ram), s0 + 8), [&] { return "cursor"; });
    }
}

DIFF_TEST(obj_list_collect_mats_20ac28,
          "fn_0020AC28 vs t4r::fight::obj_list_collect_mats_20ac28") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x5000, x = 0x340000, listbuf = 0x342000;
        ee.w32(o + 0x58, x);
        ee.w32(o + 0x70, listbuf);
        ee.w32(x + 0x68, 0x341000 - 0xC); // the list starts at u32@(x+0x68) + 0xC
        for (u32 b = 0; b < 2; b++) {
            const u32 blk = 0x341000 + 0x100 * b;
            ee.w32(blk, u32(ctx.rng.range(0, 5)));
            ee.w32(blk + 4, b == 0 ? 0x341100u : 0u); // next block, raw
            for (u32 j = 0; j < 5; j++) {
                ee.w32(blk + 8 + 8 * j, u32(ctx.rng.range(0, 4))); // kind
                ee.w32(blk + 8 + 8 * j + 4,
                       ctx.rng.chance(0.2) ? 0u : 0x343000u + 0x100 * (j + 5 * b));
            }
        }
        for (u32 j = 0; j < 10; j++) // the items: matrices at +0, a word at +0x9C
            for (u32 a = 0; a < 0xA0; a += 4)
                ee.w32(0x343000 + 0x100 * j + a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x2C6EA0, 0x344000); // the matrix pool base and cursor
        ee.w32(0x2C6EA4, u32(ctx.rng.range(0, 3)));
        for (u32 a = 0x344000; a < 0x344200; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0020AC28, {Arg::ptr(o)});
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::obj_list_collect_mats_20ac28(port, o);
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(obj_init_scan_201338, "fn_00201338 vs t4r::fight::obj_init_scan_201338") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x5000; // 16-aligned: the sq stores
        const u32 idx = u32(ctx.rng.range(0, 3));
        ee.w32(0x357D5C, idx);
        for (u32 i = 0; i < 4; i++) // the chain heads (one null)
            ee.w32(0x2C0FB8 + 4 * i,
                   ctx.rng.chance(0.15) ? 0 : 0x6000 + 0x400 * i);
        for (u32 i = 0; i < 4; i++)
            for (u32 j = 0; j < 7; j++) { // six links, then the -1 terminator
                const u32 e = 0x6000 + 0x400 * i + 0x30 * j;
                for (u32 a = 0; a < 0x30; a += 4)
                    ee.w32(e + a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
                ee.w32(e + 0x10, j == 6 ? 0xFFFFFFFF
                                        : u32(s32(ctx.rng.range(-1, 7))));
            }
        for (u32 a = 0; a < 0x40; a += 4)
            ee.w32(o + a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 a1 = u32(s32(ctx.rng.range(-1, 7)));
        std::vector<u8> mem(0x358000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig = u32(ee.call(0x00201338, {Arg::ptr(o), Arg::integer(a1)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const s32 got = fight::obj_init_scan_201338(port, o, a1);
        ctx.expect_eq(orig, u64(u32(got)), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(text_font_desc_addr, "fn_0022C210 vs t4r::fight::text_font_desc_addr") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 font = u32(ctx.rng.range(0, 8));
        const u64 orig = ctx.ee.call(0x0022C210, {Arg::integer(font)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::text_font_desc_addr(font)), [&] { return "address"; });
    }
}

DIFF_TEST(text_lead_table_byte, "fn_001EC678 vs t4r::fight::text_lead_table_byte") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 idx = u32(ctx.rng.range(0, 0x80));
        ee.w8(0x30F9D0 + idx, u8(ctx.rng.range(0, 0xFF)));
        const u32 b = ctx.rng.range(0, 1) == 0 ? idx : idx + 0x80;
        const u64 orig = u32(ee.call(0x001EC678, {Arg::integer(b)}).v0.lo);
        std::vector<u8> ram(0x310000);  // the window reaches the lead table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::text_lead_table_byte(ByteSpan(ram), b), [&] { return "byte"; });
    }
}

DIFF_TEST(flow_match_233da8, "fn_00233DA8 vs t4r::fight::flow_match_233da8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a0 = 0x5000, hdr = 0x5100, rec = 0x5200, q = 0x5300;
        ee.w32(a0 + 4, hdr);
        ee.w32(hdr + 0x3C, rec);
        const u64 x = u64(ctx.rng.range(0, 0xFFFFFFFF)) | (u64(ctx.rng.range(0, 0xFFFFFFFF)) << 32);
        const u64 y = u64(ctx.rng.range(0, 0xFFFFFFFF)) | (u64(ctx.rng.range(0, 0xFFFFFFFF)) << 32);
        ee.w64(rec + 0x10, x);
        ee.w64(rec + 0x30, y);
        ee.w32(rec + 0x50, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        if (ctx.rng.chance(0.5)) { // half the samples match all three fields
            ee.w16(q + 0xE, u16((x >> 56) & 0x3F));
            ee.w16(q + 8, u16(y & 0xFFF));
            ee.w16(q + 0xA, u16((y >> 32) & 0xFFF));
        } else {
            ee.w16(q + 0xE, u16(ctx.rng.range(0, 0x3F)));
            ee.w16(q + 8, u16(ctx.rng.range(0, 0xFFF)));
            ee.w16(q + 0xA, u16(ctx.rng.range(0, 0xFFF)));
        }
        const CallResult r = ee.call(0x00233DA8, {Arg::ptr(a0), Arg::ptr(q)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(u64(r.v0.lo), fight::flow_match_233da8(ByteSpan(ram), a0, q),
                      [&] { return "return"; });
    }
}

DIFF_TEST(text_byte_len, "fn_0022B330 vs t4r::fight::text_byte_len") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 k = 0; k < 0x80; k++) // the lead table: half the lead bytes active
            ee.w8(0x30F9D0 + k, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xFF)));
        for (u32 k = 0; k < 40; k++) // the string: a quarter zeros, rest any byte
            ee.w8(0x5000 + k, u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(1, 0xFF)));
        const CallResult r = ee.call(0x0022B330, {Arg::ptr(0x5000)});
        std::vector<u8> ram(0x310000); // the window reaches the lead table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(r.v0.lo))), u64(s64(fight::text_byte_len(ByteSpan(ram), 0x5000))),
                      [&] { return "return"; });
    }
}

DIFF_TEST(text_copy_sjis, "fn_0022B1C0 vs t4r::fight::text_copy_sjis") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 k = 0; k < 0x80; k++) // the lead table: half the lead bytes active
            ee.w8(0x30F9D0 + k, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xFF)));
        for (u32 k = 0; k < 64; k++) // the string: a quarter zeros, rest any byte
            ee.w8(0x5000 + k, u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(1, 0xFF)));
        std::vector<u8> base(0x310000); // reaches the lead table
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x0022B1C0, {Arg::ptr(0x6000), Arg::ptr(0x5000)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        const u32 got = fight::text_copy_sjis(port, 0x6000, 0x5000);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got), [&] { return "return"; });
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(text_record_str_copy, "fn_0022C3A8 vs t4r::fight::text_record_str_copy") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 k = 0; k < 0x80; k++) // the lead table: half the lead bytes active
            ee.w8(0x30F9D0 + k, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xFF)));
        for (u32 k = 0; k < 64; k++) // the string: a quarter zeros, rest any byte
            ee.w8(0x5000 + k, u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(1, 0xFF)));
        ee.w32(0x357A54, 0x6000); // the record string cursor
        std::vector<u8> base(0x358000);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x0022C3A8, {Arg::ptr(0x5000)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        const u32 got = fight::text_record_str_copy(port, 0x5000);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got), [&] { return "return"; });
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(text_hex_digit_count, "fn_0022B4F8 vs t4r::fight::text_hex_digit_count") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 v = ctx.rng.range(0, 9) == 0 ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u64 orig = u32(ctx.ee.call(0x0022B4F8, {Arg::integer(v)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::text_hex_digit_count(v)), [&] { return "count"; });
    }
}

DIFF_TEST(text_dec_bcd, "fn_0022AFD0 vs t4r::fight::text_dec_bcd") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        if (ctx.rng.chance(0.25)) {  // stress the divisor-table walk: random divisors, some 0
            for (u32 k = 0; k < 8; k++)
                ee.w32(0x31F030 + 4 * k, ctx.rng.chance(0.3) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        }
        u32 v;
        switch (ctx.rng.range(0, 3)) {
        case 0: v = u32(ctx.rng.range(0, 99999999)); break;
        case 1: v = u32(ctx.rng.range(99999990, 100000010)); break;
        case 2: v = u32(ctx.rng.range(0, 0xFFFFFFFF)); break;
        default: v = u32(ctx.rng.range(0, 0xFFFF)); break;
        }
        std::vector<u8> ram(0x320000);  // the original writes nothing; snapshot before is fine
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x0022AFD0, {Arg::integer(v)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, fight::text_dec_bcd(ByteSpan(ram), v), [&] { return "bcd"; });
    }
}

DIFF_TEST(obj_size_blocks64, "fn_001EEFD0 vs t4r::fight::obj_size_blocks64") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 size = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 type = ctx.rng.range(0, 3) == 0 ? u32(ctx.rng.range(0x13, 0x14))
                                                  : u32(ctx.rng.range(0, 0x20));
        const u64 orig =
            u32(ctx.ee.call(0x001EEFD0, {Arg::integer(size), Arg::integer(type)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::obj_size_blocks64(size, type)), [&] { return "blocks"; });
    }
}

DIFF_TEST(obj_swizzle_tail_offset, "fn_001EF000 vs t4r::fight::obj_swizzle_tail_offset") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 fmt = r.chance(0.5) ? u32(r.range(0, 44))
                                      : u32(r.chance(0.5) ? r.range(45, 0x1FF)
                                                          : u32(r.range(0, 20)));
        const u32 a1 = r.chance(0.5) ? u32(r.range(0, 40)) : u32(r.range(0, 0xFFFF));
        const u32 a2 = r.chance(0.5) ? u32(r.range(0, 40)) : u32(r.range(0, 0xFFFF));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x001EF000, {Arg::ptr(fmt), Arg::ptr(a1), Arg::ptr(a2)});
        const u32 ours = fight::obj_swizzle_tail_offset(fmt, a1, a2);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
    }
}

DIFF_TEST(obj_pack_blocks, "fn_001EE708 vs t4r::fight::obj_pack_blocks") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 hdr = 0x340000;  // outside .text
        ee.w8(hdr + 0x11, u8(r.chance(0.2) ? r.range(0, 1) : r.range(0, 12)));
        ee.w8(hdr + 0x13, u8(r.range(0, 20)));
        ee.w16(hdr + 0x14, u16(r.chance(0.3) ? r.range(0, 0x200) : r.range(0, 0xFFFF)));
        for (u32 a = 0x356878; a < 0x356880; a++)  // the block-type table
            ee.w8(a, u8(r.chance(0.4) ? r.range(0x13, 0x14) : r.range(0, 0x20)));
        const u32 a1 = u32(r.range(0, 0xFFFFFFFF)), a2 = u32(r.range(0, 0xFFFFFFFF));
        const u32 a3 = u32(r.range(0, 0xFFFFFF)), t0 = u32(r.range(0, 4));
        const CallResult orig =
            ee.call(0x001EE708, {Arg::ptr(hdr), Arg::integer(a1), Arg::integer(a2),
                                 Arg::integer(a3), Arg::integer(t0)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig.v0.lo, fight::obj_pack_blocks(ram, hdr, a1, a2, a3, t0),
                      [&] { return "packed"; });
    }
}

DIFF_TEST(obj_pack_descriptor, "fn_001EE580 vs t4r::fight::obj_pack_descriptor") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 hdr = 0x340000;  // outside .text
        ee.w8(hdr + 0x12, u8(r.range(0, 20)));
        ee.w8(hdr + 0x13, u8(r.range(0, 20)));
        ee.w16(hdr + 0x14, u16(r.chance(0.3) ? r.range(0, 0x200) : r.range(0, 0xFFFF)));
        ee.w16(hdr + 0x16, u16(r.chance(0.3) ? r.range(0, 0x200) : r.range(0, 0xFFFF)));
        for (u32 a = 0x356878; a < 0x356880; a++)  // the block-type table
            ee.w8(a, u8(r.chance(0.4) ? r.range(0x13, 0x14) : r.range(0, 0x20)));
        const u32 a1 = u32(r.range(0, 0xFFFFFFFF)), a2 = u32(r.range(0, 0xFFFFFFFF));
        const u32 a3 = u32(r.range(0, 0xFFFFFFFF)), t0 = u32(r.range(0, 0x1FFFFFF));
        const u32 t1 = u32(r.chance(0.5) ? r.range(0, 0xFF) : r.range(0, 0xFFFFFFFF));
        const u32 t2 = u32(r.range(0, 7));
        const CallResult orig =
            ee.call(0x001EE580, {Arg::ptr(hdr), Arg::integer(a1), Arg::integer(a2),
                                 Arg::integer(a3), Arg::integer(t0), Arg::integer(t1),
                                 Arg::integer(t2)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig.v0.lo,
                      fight::obj_pack_descriptor(ram, hdr, a1, a2, a3, t0, t1, t2),
                      [&] { return "packed"; });
    }
}

DIFF_TEST(obj_pack_all, "fn_001DCC00 vs t4r::fight::obj_pack_all") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 obj = 0x340000;  // outside .text
        ee.w8(obj + 0x11, u8(r.range(0, 6)));
        ee.w8(obj + 0x12, u8(r.range(0, 20)));
        ee.w8(obj + 0x13, u8(r.range(0, 20)));
        ee.w16(obj + 0x14, u16(r.chance(0.3) ? r.range(0, 0x200) : r.range(0, 0xFFFF)));
        ee.w16(obj + 0x16, u16(r.chance(0.3) ? r.range(0, 0x200) : r.range(0, 0xFFFF)));
        for (u32 a = 0x356878; a < 0x356880; a++)  // the block-type table
            ee.w8(a, u8(r.chance(0.4) ? r.range(0x13, 0x14) : r.range(0, 0x20)));
        for (u32 o : {0x18u, 0x20u, 0x30u, 0x38u})  // poison the destinations
            ee.w64(obj + o, u64(r.range(0, 0xFFFFFFFF)) << 32 | u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001DCC00, {Arg::ptr(obj)});
        fight::obj_pack_all(ram, obj);
        ctx.sample();
        for (u32 o : {0x18u, 0x20u, 0x30u, 0x38u})
            ctx.expect_eq(ee.r64(obj + o), rd64(ByteSpan(ram), obj + o),
                          [&] { return "word @" + hex32(o); });
    }
}

DIFF_TEST(obj_pack_descriptor_table, "fn_001EF298 vs t4r::fight::obj_pack_descriptor_table") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B3D7D0
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x2C2A00, u32(r.chance(0.7) ? 3 : r.range(0, 5)));  // slot 0x4B +0x1C, its status
        ee.w32(0x371000, u32(r.chance(0.7) ? r.range(1, 4) : 0));  // the block count
        const u32 blk = 0x340000 + 4 * u32(r.range(0, 0x100));
        ee.w32(0x371004, blk - 0x371000);  // the block offset
        ee.w16(blk + 6, u16(r.range(0, 3)));  // the walk gate
        ee.w8(blk + 0x12, u8(r.range(0, 20)));
        ee.w8(blk + 0x13, u8(r.range(0, 20)));
        ee.w16(blk + 0x14, u16(r.chance(0.3) ? r.range(0, 0x200) : r.range(0, 0xFFFF)));
        ee.w16(blk + 0x16, u16(r.chance(0.3) ? r.range(0, 0x200) : r.range(0, 0xFFFF)));
        for (u32 a = 0x356878; a < 0x356880; a++) ee.w8(a, u8(r.range(0, 0x20)));
        ee.w32(0x1B3D7D0, r.chance(0.2) ? 0xFFFFFFFFu : u32(r.range(0, 0xFFFFFFFF)));
        for (u32 i = 0; i < 25; i++) {  // the source words and the poisoned destinations
            ee.w32(0x3926C8 + 4 * i, u32(r.range(0, 0xFFFFFFFF)));
            ee.w64(0x392600 + 8 * i, u64(r.range(0, 0xFFFFFFFF)) << 32 | u32(r.range(0, 0xFFFFFFFF)));
        }
        const CallResult orig = ee.call(0x001EF298, {});
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 ours = fight::obj_pack_descriptor_table(ram);
        ctx.sample();
        ctx.expect_eq(u64(orig.v0.lo), ours, [&] { return "v0"; });
        for (u32 i = 0; i < 25; i++)
            ctx.expect_eq(ee.r64(0x392600 + 8 * i), rd64(ByteSpan(ram), 0x392600 + 8 * i),
                          [&] { return "entry"; });
    }
}

DIFF_TEST(flow_announce_text, "fn_001EFD20 vs t4r::fight::flow_announce_text") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 i = 0; i < 16; i++) {  // the slots: random states and payloads
            const u32 s = 0x392730 + i * 0x74;
            ee.w32(s, u32(r.chance(0.3) ? 0 : r.range(1, 3)));
            for (u32 o = 4; o < 0x74; o += 4) ee.w32(s + o, u32(r.range(0, 0xFFFFFFFF)));
        }
        const u32 str = 0x340000;
        const u32 len = u32(r.chance(0.25) ? r.range(0x40, 0x55) : r.range(0, 0x3F));
        for (u32 k = 0; k < 0x60; k++) {  // the string, with possible SJIS leads
            u32 b = u32(r.range(0x20, 0x7E));
            if (r.chance(0.15)) b = u32(r.range(0x81, 0xAF));
            if (k == len) b = 0;
            ee.w8(str + k, u8(b));
        }
        const u32 x = u32(r.range(0, 0xFFFF)), y = u32(r.range(0, 0xFFFF));
        const u32 colour = u32(r.range(0, 32)), font = u32(r.range(0, 4));
        const u32 hold = u32(r.range(0, 0x1FF));
        const u32 scale = r.chance(0.6) ? u32(r.chance(0.5) ? 0x3FA00000 : 0x40000000)
                                        : u32(r.range(0, 0xFFFFFFFF));
        std::vector<u8> ram(0x393000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: the slot states are input
        const CallResult orig =
            ee.call(0x001EFD20, {Arg::integer(x), Arg::integer(y), Arg::integer(colour),
                                 Arg::integer(font), Arg::integer(str), Arg::integer(hold),
                                 Arg::fbits(scale)});
        const u32 ours = fight::flow_announce_text(ram, x, y, colour, font, str, hold, scale);
        ctx.sample();
        ctx.expect_eq(u64(orig.v0.lo), u64(ours), [&] { return "v0"; });
        for (u32 a = 0x340000; a < 0x340060; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "string"; });
        for (u32 a = 0x392730; a < 0x392E90; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a),
                          [&] { return "slot@" + hex32(a); });
    }
}

DIFF_TEST(flow_announce_result, "fn_001BB9F0 vs t4r::fight::flow_announce_result") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 i = 0; i < 16; i++) {  // the slots: random states and payloads
            const u32 s = 0x392730 + i * 0x74;
            ee.w32(s, u32(r.chance(0.3) ? 0 : r.range(1, 3)));
            for (u32 o = 4; o < 0x74; o += 4) ee.w32(s + o, u32(r.range(0, 0xFFFFFFFF)));
        }
        for (u32 a = 0x361000; a < 0x361080; a++)  // the two lines, non-zero until terminated
            ee.w8(a, u8(r.chance(0.15) ? r.range(0x81, 0xAF) : r.range(1, 0x7E)));
        const u32 len1 = u32(r.chance(0.25) ? r.range(0x20, 0x3F) : r.range(0, 0x1F));
        const u32 len2 = u32(r.range(0, 0x20));
        ee.w8(0x361000 + len1, 0);
        ee.w8(0x361020 + len2, 0);
        ee.w32(0x357D38, r.chance(0.2) ? 9u : u32(r.range(0, 12)));  // flow_mode
        ee.w32(0x356104, u32(r.range(0, 3)));
        ee.w32(0x356108, u32(r.range(0, 32)));
        std::vector<u8> ram(0x393000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: the slots are input
        ee.call(0x001BB9F0, {});
        fight::flow_announce_result(ram);
        ctx.sample();
        for (u32 a = 0x361000; a < 0x361080; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "lines"; });
        for (u32 a = 0x392730; a < 0x392E90; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a),
                          [&] { return "slot@" + hex32(a); });
    }
}

DIFF_TEST(flow_copy_pair_and_clamp_968,
          "fn_0021E040 vs t4r::fight::flow_copy_pair_and_clamp_968") {
    ctx.iterations = std::min(ctx.iterations, 1000);  // the window reaches 0x2CB000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2CA540; a < 0x2CB000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 obj1 = 0x340000, obj2 = 0x340200, dst1 = 0x341000, dst2 = 0x341200;
        ee.w32(obj1 + 0x3C, u32(s32(s16(r.range(-4, 0x80)))));
        ee.w32(obj2 + 0x3C, u32(s32(s16(r.range(-4, 0x80)))));
        for (u32 f : {obj1, obj2}) {  // the bone-0 world position chain
            ee.w32(f + 0xF08, 0x344000);
            ee.w32(0x344000 + 0x18C, 0x345000);
        }
        for (u32 a = 0x345070; a < 0x345090; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 d : {dst1, dst2})
            for (u32 o = 0; o < 0x10; o += 4) ee.w32(d + o, u32(r.range(0, 0xFFFFFFFF)));
        const u32 mode = u32(r.range(0, 1)), clamp = u32(r.range(0, 1));
        ee.call(0x0021E040, {Arg::integer(0), Arg::ptr(dst1), Arg::ptr(dst2), Arg::integer(0),
                             Arg::integer(obj1), Arg::integer(obj2), Arg::integer(mode),
                             Arg::integer(clamp)});
        std::vector<u8> ram(0x346000);  // covers the table and the fighter chains
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_copy_pair_and_clamp_968(ram, dst1, dst2, obj1, obj2, mode, clamp);
        ctx.sample();
        for (u32 d : {dst1, dst2})
            for (u32 o = 0; o < 0x20; o += 4)
                ctx.expect_eq(ee.r32(d + o), rd32(ByteSpan(ram), d + o),
                              [&] { return "dst@" + hex32(d + o); });
        for (u32 a = 0x2CA540; a < 0x2CB000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "table"; });
    }
}

DIFF_TEST(flow_midpoint_pair, "fn_0021E280 vs t4r::fight::flow_midpoint_pair") {
    ctx.iterations = std::min(ctx.iterations, 1000);  // the window reaches 0x2CB000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2CA540; a < 0x2CB000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 obj1 = 0x340000, obj2 = 0x340200, dst = 0x341000;
        ee.w32(obj1 + 0x3C, u32(s32(s16(r.range(-4, 0x80)))));
        ee.w32(obj2 + 0x3C, u32(s32(s16(r.range(-4, 0x80)))));
        for (u32 f : {obj1, obj2}) {  // the bone-0 world position chain
            ee.w32(f + 0xF08, 0x344000);
            ee.w32(0x344000 + 0x18C, 0x345000);
        }
        for (u32 a = 0x345070; a < 0x345090; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 o = 0; o < 0x10; o += 4) ee.w32(dst + o, u32(r.range(0, 0xFFFFFFFF)));
        const u32 mode = u32(r.range(0, 1)), clamp = u32(r.range(0, 1));
        ee.call(0x0021E280, {Arg::integer(0), Arg::ptr(dst), Arg::integer(obj1),
                             Arg::integer(obj2), Arg::integer(mode), Arg::integer(clamp)});
        std::vector<u8> ram(0x346000);  // covers the table and the fighter chains
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_midpoint_pair(ram, dst, obj1, obj2, mode, clamp);
        ctx.sample();
        for (u32 o = 0; o < 0x10; o += 4)
            ctx.expect_eq(ee.r32(dst + o), rd32(ByteSpan(ram), dst + o),
                          [&] { return "dst@" + hex32(dst + o); });
        for (u32 a = 0x2CA540; a < 0x2CB000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "table"; });
    }
}

DIFF_TEST(flow_lerp_pair_by_dist, "fn_0021E170 vs t4r::fight::flow_lerp_pair_by_dist") {
    ctx.iterations = std::min(ctx.iterations, 1000);  // the window reaches 0x2CB000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        s_ee = &ee;
        auto fbits = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x7E)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        ee.w32(0x353D2C, 0xFFFFFFFF);  // the shipped math-error flag: the wrapper stays quiet
        for (u32 a = 0x2CA540; a < 0x2CB000; a += 4) ee.w32(a, fbits());
        const u32 obj1 = 0x340000, obj2 = 0x340200, dst = 0x341000, target = 0x342000;
        ee.w32(obj1 + 0x3C, u32(s32(s16(r.range(-4, 0x80)))));
        ee.w32(obj2 + 0x3C, u32(s32(s16(r.range(-4, 0x80)))));
        for (u32 f : {obj1, obj2}) {  // the bone-0 world position chain
            ee.w32(f + 0xF08, 0x344000);
            ee.w32(0x344000 + 0x18C, 0x345000);
        }
        for (u32 a = 0x345070; a < 0x345090; a += 4) ee.w32(a, fbits());
        for (u32 a = 0x342000; a < 0x342010; a += 4) ee.w32(a, fbits());
        for (u32 o = 0; o < 0x10; o += 4) ee.w32(dst + o, fbits());
        if (r.chance(0.2)) ee.w32(target + 4 * u32(r.range(0, 3)), 0x7FC00000u);  // NaN path
        const u32 mode = u32(r.range(0, 1)), clamp = u32(r.range(0, 1));
        ee.call(0x0021E170, {Arg::integer(0), Arg::ptr(dst), Arg::ptr(target), Arg::integer(obj1),
                             Arg::integer(obj2), Arg::integer(mode), Arg::integer(clamp)});
        std::vector<u8> ram(0x359000);  // covers the table, the chains and the error flag
        ee.read_bytes(0, ram.data(), ram.size());
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);  // the nested 0x298110 frame
        fight::flow_lerp_pair_by_dist(
            ram, dst, target, obj1, obj2, mode, clamp,
            [](std::span<u8> rr, u32 addr, const u32* a, u32 n) {
                return u32(fight::dispatch(rr, addr, a, n).v0);
            });
        ctx.sample();
        for (u32 o = 0; o < 0x10; o += 4)
            ctx.expect_eq(ee.r32(dst + o), rd32(ByteSpan(ram), dst + o),
                          [&] { return "dst@" + hex32(dst + o); });
        for (u32 a = 0x2CA540; a < 0x2CB000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "table"; });
        ctx.expect_eq(ee.r32(0x353D2C), rd32(ByteSpan(ram), 0x353D2C), [&] { return "flag"; });
    }
}

DIFF_TEST(flow_reset_feet_set_gates, "fn_001866D8 vs t4r::fight::flow_reset_feet_set_gates") {
    ctx.iterations = std::min(ctx.iterations, 100);  // the window reaches 0x1CE7000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x7E)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        const u32 f = 0x340000, skel = 0x345000;
        ee.w32(f + 0x3C, u32(r.range(0, 1)));  // the side
        ee.w32(f + 0xF08, 0x344000);
        ee.w32(0x344000 + 0x18C, skel);
        ee.w32(f + 0xDB0, fbits());
        ee.w32(0x355B0C, fbits());
        for (u32 o : {0x150u, 0x1E0u, 0x810u, 0x8A0u, 0x930u, 0xD20u})
            ee.w32(skel + o, fbits());
        ee.w32(skel + 0xC98, r.chance(0.5) ? fbits() : (r.chance(0.5) ? 0x41200000u : 0x40E00000u));
        for (u32 a = 0x1CE6C80; a < 0x1CE6D60; a += 4)  // poison both side records
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x357B00; a < 0x357B24; a += 4) ee.w32(a, fbits());
        ee.call(0x001866D8, {Arg::ptr(f)});
        std::vector<u8> ram(0x1CE7000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_reset_feet_set_gates(ram, f);
        ctx.sample();
        for (u32 a = 0x1CE6C80; a < 0x1CE6D60; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "rec"; });
        for (u32 a = 0x357B00; a < 0x357B24; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "gate"; });
        for (u32 a = 0x345000; a < 0x345E00; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "skel"; });
    }
}

DIFF_TEST(flow_efc_pad_set, "fn_00225818 vs t4r::fight::flow_efc_pad_set") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x340000, other = 0x340100;
        ee.w32(f + 0x3C, u32(s32(s16(r.range(0, 3)))));  // the pad port
        ee.w32(other + 0x3C, u32(s32(s16(r.range(0, 3)))));
        for (u32 p = 0; p < 4; p++) ee.w32(0x356020 + 4 * p, u32(r.range(0, 0xFFFFFFFF)));
        ee.w8(f + 0x19D, u8(r.range(0, 2)));
        ee.w8(other + 0x19D, u8(r.range(0, 2)));
        ee.w32(f + 0xEFC, u32(r.range(0, 2)));
        ee.w32(other + 0xEFC, u32(r.range(0, 2)));
        const u32 a2 = u32(r.range(0, 2));
        ee.call(0x00225818, {Arg::ptr(f), Arg::ptr(other), Arg::integer(a2)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_efc_pad_set(ram, f, other, a2);
        ctx.sample();
        ctx.expect_eq(ee.r32(f + 0xEFC), rd32(ByteSpan(ram), f + 0xEFC), [&] { return "f efc"; });
        ctx.expect_eq(ee.r32(other + 0xEFC), rd32(ByteSpan(ram), other + 0xEFC),
                      [&] { return "other efc"; });
    }
}

DIFF_TEST(flow_record_round_result, "fn_00225898 vs t4r::fight::flow_record_round_result") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 a = 0x340000, b = 0x340100;
        ee.w32(0x357830, u32(r.chance(0.7) ? 4 : r.range(0, 6)));  // flow_state
        ee.w32(0x2AC868, u32(r.chance(0.3) ? 1 : 0));              // flow_replay_mode
        ee.w32(0x357A10, u32(r.range(0, 0xFFFF)));
        ee.w32(a + 0x3C, u32(s32(s16(r.range(0, 3)))));
        ee.w32(b + 0x3C, u32(s32(s16(r.range(0, 3)))));
        for (u32 p = 0; p < 4; p++) ee.w32(0x356020 + 4 * p, u32(r.range(0, 0xFFFFFFFF)));
        ee.w8(a + 0x19D, u8(r.range(0, 2)));
        ee.w8(b + 0x19D, u8(r.range(0, 2)));
        ee.w32(a + 0xEFC, u32(r.range(0, 2)));
        ee.w32(b + 0xEFC, u32(r.range(0, 2)));
        const u32 s1 = u32(r.range(0, 2));
        const s32 n = u32(r.chance(0.15) ? r.range(-3, 0) : r.range(0, 12));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: the flags are input
        ee.call(0x00225898, {Arg::ptr(a), Arg::ptr(b), Arg::integer(s1), Arg::integer(s64(n))});
        fight::flow_record_round_result(ram, a, b, s1, n);
        ctx.sample();
        ctx.expect_eq(ee.r32(0x357A10), rd32(ByteSpan(ram), 0x357A10), [&] { return "357a10"; });
        ctx.expect_eq(ee.r32(a + 0xEFC), rd32(ByteSpan(ram), a + 0xEFC), [&] { return "a efc"; });
        ctx.expect_eq(ee.r32(b + 0xEFC), rd32(ByteSpan(ram), b + 0xEFC), [&] { return "b efc"; });
    }
}

DIFF_TEST(flow_demo_record_setup, "fn_0025B148 vs t4r::fight::flow_demo_record_setup") {
    ctx.iterations = std::min(ctx.iterations, 150);  // the window reaches 0x1D42C00
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x7E)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        const u32 f = 0x340000, s3 = 0x341000, rec = 0x342000, u16s = 0x343000, mats = 0x348000;
        const u32 i = u32(r.range(0, 3));
        ee.w32(f + 0xF0C, s3);
        ee.w32(s3 + 0x14, r.chance(0.25) ? u32(r.range(1, 5)) : 0u);
        ee.w32(0x357BD0, u32(r.range(0, 4)));  // the gate of flow_get_1d42af0_12_gate
        ee.w32(0x1D42AF0 + 12 * i, r.chance(0.25) ? 0u : rec);
        ee.w32(0x2A8BF8, r.chance(0.5) ? 9u : u32(r.range(0, 12)));  // demo mode
        ee.w32(0x357D38, r.chance(0.5) ? 4u : u32(r.range(0, 6)));   // demo sub-state
        ee.w32(rec + 4, fbits());
        ee.w32(0x355E00, fbits());
        const u32 n = u32(r.range(0, 5));
        ee.w32(s3 + 0x18, n);
        ee.w32(s3 + 0x1C, u16s);
        ee.w32(s3 + 0x20, mats);
        for (u32 a = rec; a < rec + 0x70 + 32 * 5; a += 4) ee.w32(a, fbits());
        for (u32 a = u16s; a < u16s + 16; a += 4) ee.w32(a, u32(r.range(0, 0xFFFF)));
        for (u32 a = mats; a < mats + 64 * 5 + 0x40; a += 4) ee.w32(a, fbits());
        for (u32 o = 0; o < 0xC; o += 4) ee.w32(f + 0xDB0 + o, fbits());
        ee.call(0x0025B148, {Arg::ptr(f), Arg::integer(i)});
        std::vector<u8> ram(0x1D42C00);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_demo_record_setup(ram, f, i);
        ctx.sample();
        for (u32 a = 0x340000; a < 0x340F10; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "f"; });
        for (u32 a = 0x341000; a < 0x341038; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "s3"; });
        for (u32 a = 0x342000; a < 0x342220; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "rec"; });
        for (u32 a = 0x343000; a < 0x343010; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "u16s"; });
        for (u32 a = 0x348000; a < 0x348240; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "mats"; });
    }
}

DIFF_TEST(flow_set_3579a0_pack, "fn_0020D850 vs t4r::fight::flow_set_3579a0_pack") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 o = 0x340000 + 4 * u32(r.range(0, 0x100));  // outside .text
        ee.w16(o + 6, u16(r.range(0, 8)));
        ee.w8(o + 5, u8(r.range(0, 2)));
        // The walk follows the words it reads, so keep them small multiples of 4.
        for (u32 a = 0x33FF80; a < 0x342000; a += 4) ee.w32(a, 4 * u32(r.range(0, 0x40)));
        for (u32 a = 0x356878; a < 0x356880; a++) ee.w8(a, u8(r.range(0, 0x20)));
        ee.w32(0x3579A0, u32(r.range(0, 0xFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0020D850, {Arg::ptr(o)});
        fight::flow_set_3579a0_pack(ram, o);
        const u32 v = fight::obj_addr_walk_if_6_gt_i(ByteSpan(ram), o, 0);
        ctx.sample();
        ctx.expect_eq(ee.r32(0x3579A0), rd32(ByteSpan(ram), 0x3579A0), [&] { return "3579a0"; });
        for (u32 x : {0x18u, 0x20u, 0x30u, 0x38u})
            ctx.expect_eq(ee.r64(v + x), rd64(ByteSpan(ram), v + x), [&] { return "word"; });
    }
}

DIFF_TEST(flow_copy_two_field_records,
          "fn_00269760 vs t4r::fight::flow_copy_two_field_records") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 dst = 0x340000, s0 = 0x341000, s1 = 0x343000;  // outside .text
        for (u32 a = 0x340000; a < 0x345000; a += 4)  // dirty sources and destination
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x00269760, {Arg::ptr(dst), Arg::ptr(s0), Arg::ptr(s1)});
        const u32 ours = fight::flow_copy_two_field_records(ram, dst, s0, s1);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 a = dst; a < dst + 0x60; a += 4)  // the two records and a guard past them
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_apply_two_field_records,
          "fn_00269878 vs t4r::fight::flow_apply_two_field_records") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 recs = 0x340000, fa = 0x341000, fb = 0x343000;  // outside .text
        for (u32 a = recs; a < recs + 0x40; a += 4)  // the two source records
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0xEB0; a < 0xEF0; a += 4) {  // the fighters' field windows, dirty
            ee.w32(fa + a, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(fb + a, u32(r.range(0, 0xFFFFFFFF)));
        }
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig =
            ee.call(0x00269878, {Arg::ptr(recs), Arg::ptr(fa), Arg::ptr(fb)});
        const u32 ours = fight::flow_apply_two_field_records(ram, recs, fa, fb);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 f : {fa, fb})
            for (u32 a = 0xEB0; a < 0xEF0; a += 4)  // +0xEB0 and +0xEE4.. stay dirty, guards
                ctx.expect_eq(ee.r32(f + a), rd32(ByteSpan(ram), f + a),
                              [&] { return "word @" + hex32(f + a); });
        for (u32 a = recs; a < recs + 0x40; a += 4)  // the records are read-only
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "rec @" + hex32(a); });
    }
}

DIFF_TEST(fighter_ec4_timer_tick, "fn_001A7060 vs t4r::fight::fighter_ec4_timer_tick") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x340000, bank0 = 0x344000, bank1 = 0x345000;  // outside .text
        for (u32 a = 0x340000; a < 0x359000; a += 4)  // dirty gates, timers, counters, banks
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(f + 0x4C, r.chance(0.2) ? u32(r.range(0, 6)) : 0u);
        ee.w32(f + 0xEBC, bank0);
        ee.w32(f + 0xEC0, bank1);
        ee.w32(0x35609C, u32(r.range(-8192, 8192)));  // the speed scale
        for (u32 b : {bank0, bank1}) {  // plausible bank headers: count, bounds, small directory
            ee.w16(b + 2, u16(r.range(0, 6)));
            ee.w16(b + 4, u16(r.chance(0.7) ? r.range(0, 0x100) : r.range(0, 0x400)));
            ee.w16(b + 6, u16(r.range(0, 0x200)));
            for (u32 k = 0; k < 8; k++) ee.w32(b + 8 + 4 * k, u32(0x20 + 2 * r.range(0, 0x10)));
        }
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x001A7060, {Arg::ptr(f)});
        const u32 ours = fight::fighter_ec4_timer_tick(ram, f);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 a = f + 0xEC4; a < f + 0xED4; a += 4)  // the timers, gates and counters
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_classify_hit_slot, "fn_001A4738 vs t4r::fight::flow_classify_hit_slot") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 def = 0x340000, att = 0x342000, slot = 0x344000, rec = 0x346000;
        for (u32 a = 0x340000; a < 0x359000; a += 4) ee.w32(a, 0);
        for (u32 a : {0x2A8BF8u, 0x2AF1F8u, 0x2AF214u, 0x2AF254u, 0x357D6Cu})
            if (r.chance(0.5)) ee.w32(a, u32(r.range(0, 3)));
        ee.w16(att + 0x152, u16(r.chance(0.7) ? r.range(1, 5) : 0));
        ee.w16(def + 0x152, u16(r.chance(0.5) ? r.range(1, 5) : 0));
        ee.w16(def + 0x156, u16(r.range(0, 0x1F)));
        ee.w16(att + 0x154, u16(r.range(0, 0x1F)));
        ee.w16(def + 0x82, u16(r.chance(0.5) ? r.range(0, 0x3FFF) : r.range(0x3FFF, 0x8000)));
        ee.w16(def + 0x88, u16(r.chance(0.7) ? 0 : r.range(1, 3)));
        ee.w32(def + 0xC0, rec);
        ee.w8(rec + 0x30, u8(r.range(0, 20)));
        ee.w16(def + 0x94, u16(r.range(-5, 25)));
        ee.w16(def + 0x2C8, u16(r.chance(0.3) ? r.range(-3, 3) : 0));
        ee.w32(att + 0x2C8, r.chance(0.3) ? u32(r.range(1, 9)) : 0u);
        ee.w32(def + 0x6BC, r.chance(0.3) ? 0u : u32(r.range(1, 10000)));
        ee.w8(def + 0x261, u8(r.chance(0.3) ? 1 : 0));
        ee.w32(def + 0xC8, u32(r.chance(0.4) ? 0x400 : r.range(0, 0x3FF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig =
            ee.call(0x001A4738, {Arg::ptr(def), Arg::ptr(att), Arg::ptr(slot)});
        const u32 ours = fight::flow_classify_hit_slot(ram, def, att, slot);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 o = 0x28; o <= 0x30; o++)
            ctx.expect_eq(u64(ee.r8(slot + o)), u64(rd8(ByteSpan(ram), slot + o)),
                          [&] { return "slot +" + std::to_string(o); });
    }
}

DIFF_TEST(fighter_pick_better_hit_slot,
          "fn_001A4AA8 vs t4r::fight::fighter_pick_better_hit_slot") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x340000;  // outside .text
        for (u32 s : {f + 0x544u, f + 0x574u}) {  // the two hit slots: dirty flags and damage
            for (u32 a = 0x20; a < 0x30; a++) ee.w8(s + a, u8(r.range(0, 255)));
            if (r.chance(0.3)) ee.w8(s + 0x28, 0);  // sometimes free
        }
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x001A4AA8, {Arg::ptr(f)});
        const u32 ours = fight::fighter_pick_better_hit_slot(ram, f);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 s : {f + 0x544u, f + 0x574u})  // pure: the slots stay as they were
            for (u32 a = 0x20; a < 0x30; a += 4)
                ctx.expect_eq(ee.r32(s + a), rd32(ByteSpan(ram), s + a), [&] { return "word"; });
    }
}

DIFF_TEST(flow_lorenz_history_tick, "fn_001B1B50 vs t4r::fight::flow_lorenz_history_tick") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 p = 0x340000;  // outside .text
        ee.w32(0x354F68, 0x3D4CCCCDu);  // dt = 0.05f
        ee.w32(0x354F6C, 0x41000000u);  // beta = 8.0f
        for (u32 a = 0x48; a < 0x5C; a += 4)  // a plausible Lorenz state and outputs
            ee.w32(p + a, ee::from_int(r.range(-40, 40)));
        ee.w32(p + 0x54, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(p + 0x58, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(p + 4, u32(r.range(0, 1000)));
        const u32 idx = u32(r.range(0, 0x3FF));
        ee.w32(p + 0x44, idx);
        const s32 n = r.chance(0.4) ? s32(r.range(-50, -1))
                                    : s32(r.chance(0.3) ? 0 : r.range(1, 4));
        ee.w32(p + 0x40, u32(n));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x001B1B50, {Arg::ptr(p)});
        const u32 ours = fight::flow_lorenz_history_tick(ram, p);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 a = 0; a < 0x60; a += 4)  // the record header and state
            ctx.expect_eq(ee.r32(p + a), rd32(ByteSpan(ram), p + a), [&] { return "word +" + std::to_string(a); });
        ctx.expect_eq(ee.r32(p + 0x5C + 4 * idx), rd32(ByteSpan(ram), p + 0x5C + 4 * idx),
                      [&] { return "ring slot"; });
    }
}

DIFF_TEST(flow_tick_lorenz_records, "fn_001B20B0 vs t4r::fight::flow_tick_lorenz_records") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x354F68, 0x3D4CCCCDu);  // dt = 0.05f
        ee.w32(0x354F6C, 0x41000000u);  // beta = 8.0f
        std::array<u32, 3> idx{};
        for (u32 i = 0; i < 3; i++) {
            const u32 p = 0x3580F0u + 0x1060 * i;
            ee.w32(p, r.chance(0.75) ? u32(r.range(1, 0xFFFF)) : 0u);  // sometimes skipped
            for (u32 a = 0x48; a < 0x5C; a += 4) ee.w32(p + a, ee::from_int(r.range(-40, 40)));
            ee.w32(p + 0x54, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(p + 0x58, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(p + 4, u32(r.range(0, 1000)));
            idx[i] = u32(r.range(0, 0x3F));  // small so the ring slot stays inside the record
            ee.w32(p + 0x44, idx[i]);
            ee.w32(p + 0x40, r.chance(0.4) ? u32(s32(r.range(-50, -1)))
                                           : u32(r.chance(0.3) ? 0 : r.range(1, 4)));
        }
        std::vector<u8> ram(0x35C000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x001B20B0, {});
        const u32 ours = fight::flow_tick_lorenz_records(ram);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 i = 0; i < 3; i++) {
            const u32 p = 0x3580F0u + 0x1060 * i;
            for (u32 a = 0; a < 0x60; a += 4)
                ctx.expect_eq(ee.r32(p + a), rd32(ByteSpan(ram), p + a),
                              [&] { return "word +" + std::to_string(a); });
            ctx.expect_eq(ee.r32(p + 0x5C + 4 * idx[i]), rd32(ByteSpan(ram), p + 0x5C + 4 * idx[i]),
                          [&] { return "ring slot"; });
        }
    }
}

DIFF_TEST(flow_init_record_237090, "fn_00237090 vs t4r::fight::flow_init_record_237090") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 p = 0x340000;  // outside .text
        for (u32 a = p; a < p + 0x80; a += 4)  // dirty: +0x30/+0x34 must survive untouched
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x00237090, {Arg::ptr(p)});
        const s32 ours = fight::flow_init_record_237090(ram, p);
        ctx.sample();
        ctx.expect_eq(orig.v0.lo, u64(s64(ours)), [&] { return "v0"; });
        for (u32 a = p; a < p + 0x80; a += 4)  // past +0x70: the +0x30/+0x34 dirt and a guard
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_init_record_237058, "fn_00237058 vs t4r::fight::flow_init_record_237058") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 buf = 0x340000, entry = 0x341000;  // outside .text
        for (u32 a = buf; a < buf + 0x80; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(entry + 0x28, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x00237058, {Arg::ptr(buf), Arg::ptr(entry)});
        const u32 ours = fight::flow_init_record_237058(ram, buf, entry);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 a = buf; a < buf + 0x80; a += 4)  // +0x70.. is untouched, a guard past the record
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_request_24de80, "fn_0024E268 vs t4r::fight::flow_request_24de80") {
    ctx.iterations = std::min(ctx.iterations, 300);  // the 0x1CE7000 window is big
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 node = 0x1CD8000, tail = 0x1CD9000, src = 0x340000;
        for (u32 a = 0x1CD7B00; a < 0x1CD9100; a += 4)  // sentinel, node and tail record, dirty
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CE60D0; a < 0x1CE6200; a += 4)  // the five 60-byte table entries
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = src; a < src + 0x20; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CD7C24, r.chance(0.8) ? node : 0u);  // the free list head, sometimes empty
        ee.w32(node + 4, 0);                           // a single node
        ee.w32(0x1CD7B60, tail);
        for (u32 a = 0x01FFFF00 - 0x200; a < 0x01FFFF00; a += 4)
            ee.w32(a, 0);  // zero the frames the original copies its undefined bytes from (§4.1)
        const u32 idx = u32(r.range(0, 6));
        const u32 val = u32(r.range(0, 0xFFFFFFFF));
        std::vector<u8> ram(0x1CE7000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 s0 = rd64(ByteSpan(ram), src), s1 = rd64(ByteSpan(ram), src + 8);
        const CallResult orig = ee.call(
            0x0024E268, {Arg::integer(s64(s32(idx))), Arg::ptr(src), Arg::integer(s64(s32(val)))});
        const u64 ours = fight::flow_request_24de80(ram, idx, s0, s1, val);
        ctx.sample();
        ctx.expect_eq(orig.v0.lo, ours, [&] { return "v0"; });
        for (u32 a = 0x1CD7B00; a < 0x1CD9100; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
        for (u32 a = 0x1CE60D0; a < 0x1CE6200; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "table @" + hex32(a); });
        ctx.expect_eq(ee.r32(0x35726C), rd32(ByteSpan(ram), 0x35726C), [&] { return "count"; });
    }
}

DIFF_TEST(flow_move_request, "fn_001AC100 vs t4r::fight::flow_move_request") {
    ctx.iterations = std::min(ctx.iterations, 300);  // the 0x1CE7000 window is big
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 rec = 0x340000, obj = 0x342000, node = 0x1CD8000, tail = 0x1CD9000;
        for (u32 a = 0x1CD7B00; a < 0x1CD9100; a += 4)  // sentinel, node and tail record, dirty
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CE60D0; a < 0x1CE6200; a += 4)  // the five 60-byte table entries
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CD7C24, r.chance(0.8) ? node : 0u);  // the free list head, sometimes empty
        ee.w32(node + 4, 0);                           // a single node
        ee.w32(0x1CD7B60, tail);
        ee.w32(0x2A8BF8, r.chance(0.6) ? 7u : u32(r.range(0, 9)));
        ee.w32(0x2AF20C, r.chance(0.6) ? u32(r.range(1, 3)) : 0u);
        ee.w32(rec, obj);  // rec+0 is the object pointer the id is read from
        ee.w32(rec + 0x4, u32(r.range(-100000, 100000)));
        const u32 ids[] = {0x10F, 0x217, 0x31F, 0x412, 0x51F, 0x607, 0x706, 0x800,
                           0,     0x218, 0x520, 0x801, 0x1234};
        ee.w16(obj + 0x154, u16(ids[r.range(0, 12)]));
        ee.w32(rec + 0x8, u32(r.range(-100000, 100000)));
        ee.w32(rec + 0xC, u32(r.range(-100000, 100000)));
        ee.w8(rec + 0x29, u8(r.range(0, 1)));
        for (u32 a = 0x01FFFF00 - 0x300; a < 0x01FFFF00; a += 4)
            ee.w32(a, 0);  // zero the frames the original copies its undefined bytes from (§4.1)
        std::vector<u8> ram(0x1CE7000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x001AC100, {Arg::ptr(rec)});
        const u64 ours = fight::flow_move_request(ram, rec);
        ctx.sample();
        ctx.expect_eq(orig.v0.lo, ours, [&] { return "v0"; });
        for (u32 a = 0x1CD7B00; a < 0x1CD9100; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
        for (u32 a = 0x1CE60D0; a < 0x1CE6200; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "table @" + hex32(a); });
        ctx.expect_eq(ee.r32(0x35726C), rd32(ByteSpan(ram), 0x35726C), [&] { return "count"; });
    }
}

DIFF_TEST(text_builder_put_byte, "fn_0022B750 vs t4r::fight::text_builder_put_byte") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x1000 + 4 * u32(ctx.rng.range(0, 0x100));
        const u32 cur = 0x2000 + u32(ctx.rng.range(0, 0x1000));
        const u32 byte = u32(ctx.rng.range(0, 0xFF));
        ee.w32(b + 0x10, cur);
        ee.w8(cur, u8(ctx.rng.range(0, 0xFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before the call: the port reads the cursor
        const u64 orig = u32(ee.call(0x0022B750, {Arg::integer(b), Arg::integer(byte)}).v0.lo);
        const u64 orig_byte = ee.r8(cur);
        const u64 orig_cur = ee.r32(b + 0x10);
        const u32 port = fight::text_builder_put_byte(ram, b, byte);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_byte, rd8(ByteSpan(ram), cur), [&] { return "byte"; });
        ctx.expect_eq(orig_cur, rd32(ByteSpan(ram), b + 0x10), [&] { return "cursor"; });
    }
}

DIFF_TEST(vec_mul3_to, "fn_001D4D98 vs t4r::fight::vec::mul3_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 pa = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 pb = 0x342000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.call(0x001D4D98, {Arg::integer(dst), Arg::integer(pa), Arg::integer(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::mul3_to(ram, dst, pa, pb);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_mul4_to, "fn_001D4D78 vs t4r::fight::vec::mul4_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 pa = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 pb = 0x342000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.call(0x001D4D78, {Arg::integer(dst), Arg::integer(pa), Arg::integer(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::mul4_to(ram, dst, pa, pb);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_identity_to, "fn_001D59D8 vs t4r::fight::vec::identity_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 d = dst & ~15u;  // the rows the sq/sqc2 stores touch
        for (u32 k = 0; k < 0x40; k += 4)
            ee.w32(d + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001D59D8, {Arg::integer(dst)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::identity_to(ram, dst);
        ctx.sample();
        for (u32 k = 0; k < 0x40; k += 4) {
            const u32 addr = d + k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(vec_copy_m, "fn_001D5990 vs t4r::fight::vec::copy_m") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 src = 0x341000 + 4 * u32(ctx.rng.range(0, 0x40));
        const u32 d = dst & ~15u, s = src & ~15u;  // the rows the lq/sq pairs touch
        for (u32 k = 0; k < 0x40; k += 4) {
            ee.w32(s + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(d + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x001D5990, {Arg::integer(dst), Arg::integer(src)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::copy_m(ram, dst, src);
        ctx.sample();
        for (u32 k = 0; k < 0x40; k += 4) {
            const u32 addr = d + k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(vec_mat_mul_to, "fn_001D57C0 vs t4r::fight::vec::mat_mul_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 m1 = 0x341000 + 4 * u32(ctx.rng.range(0, 0x10));  // outside .text
        const u32 m2 = 0x342000 + 4 * u32(ctx.rng.range(0, 0x10));
        const u32 dst = ctx.rng.chance(0.25) ? m1 : 0x340000 + 4 * u32(ctx.rng.range(0, 0x10));
        for (u32 base : {0x340000u, 0x341000u, 0x342000u})  // random float bits everywhere
            for (u32 k = 0; k < 0x80; k += 4)
                ee.w32(base + k, ctx.rng.chance(0.1) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                                     : u32(ctx.rng.range(0x3F000000, 0x42C00000)));
        std::vector<u8> ram(0x359000);  // snapshot before: dst may alias m1 or m2
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001D57C0, {Arg::integer(dst), Arg::integer(m1), Arg::integer(m2)});
        fight::vec::mat_mul_to(ram, dst, m1, m2);
        ctx.sample();
        for (u32 base : {0x340000u, 0x341000u, 0x342000u})
            for (u32 k = 0; k < 0x80; k += 4) {
                const u32 addr = base + k;
                ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr),
                              [&] { return "word @" + hex32(addr); });
            }
    }
}

DIFF_TEST(vec_mat_mul_row3_to, "fn_0018DD88 vs t4r::fight::vec::mat_mul_row3_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 m = 0x341000 + 4 * u32(ctx.rng.range(0, 0x10));  // outside .text
        const u32 a = 0x342000 + 4 * u32(ctx.rng.range(0, 0x10));
        const u32 dst = ctx.rng.chance(0.25) ? a : 0x340000 + 4 * u32(ctx.rng.range(0, 0x10));
        for (u32 base : {0x340000u, 0x341000u, 0x342000u})  // random float bits everywhere
            for (u32 k = 0; k < 0x80; k += 4)
                ee.w32(base + k, ctx.rng.chance(0.1) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                                     : u32(ctx.rng.range(0x3F000000, 0x42C00000)));
        std::vector<u8> ram(0x359000);  // snapshot before: dst may alias m or a
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0018DD88, {Arg::integer(dst), Arg::integer(m), Arg::integer(a)});
        fight::vec::mat_mul_row3_to(ram, dst, m, a);
        ctx.sample();
        for (u32 base : {0x340000u, 0x341000u, 0x342000u})
            for (u32 k = 0; k < 0x80; k += 4) {
                const u32 addr = base + k;
                ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr),
                              [&] { return "word @" + hex32(addr); });
            }
    }
}

DIFF_TEST(vec_div_w_to, "fn_001D4DF8 vs t4r::fight::vec::div_w_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 src = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 w = u32(ctx.rng.range(0x30000000, 0x42000000)) |
                      (ctx.rng.chance(0.5) ? 0x80000000u : 0u);  // finite, non-zero
        for (u32 k = 0; k < 4; ++k)
            ee.w32(src + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        ee.call(0x001D4DF8, {Arg::integer(dst), Arg::integer(src), Arg::fbits(w)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::div_w_to(ram, dst, src, w);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_quat_mul_to, "fn_00252F28 vs t4r::fight::vec::quat_mul_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 pa = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 pb = 0x342000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        const u64 orig = ee.call(0x00252F28, {Arg::integer(dst), Arg::integer(pa),
                                              Arg::integer(pb)})
                             .v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::quat_mul_to(ram, dst, pa, pb);
        ctx.expect_eq(orig, rd64(ByteSpan(ram), dst), [&] { return "return"; });
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_cross_vu_to, "fn_001D4F58 vs t4r::fight::vec::cross_vu_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 pa = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 pb = 0x342000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.call(0x001D4F58, {Arg::integer(dst), Arg::integer(pa), Arg::integer(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::cross_vu_to(ram, dst, pa, pb);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_vec_mat_to, "fn_001D5750 vs t4r::fight::vec::vec_mat_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, pm = 0x341000, pv = 0x342000;  // outside .text
        for (u32 k = 0; k < 16; ++k)  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pm + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        for (u32 k = 0; k < 4; ++k)
            ee.w32(pv + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        ee.call(0x001D5750, {Arg::integer(dst), Arg::integer(pm), Arg::integer(pv)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::vec_mat_to(ram, dst, pm, pv);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_vec_mat3_to, "fn_0018DE08 vs t4r::fight::vec::vec_mat3_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, pm = 0x341000, pv = 0x342000;  // outside .text
        for (u32 k = 0; k < 16; ++k)  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pm + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        for (u32 k = 0; k < 12; ++k)
            ee.w32(pv + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        ee.call(0x0018DE08, {Arg::integer(dst), Arg::integer(pm), Arg::integer(pv)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::vec_mat3_to(ram, dst, pm, pv);
        ctx.sample();
        for (u32 k = 0; k < 12; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(vec_lerp4_to, "fn_001D4ED8 vs t4r::fight::vec::lerp4_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, pa = 0x341000, pb = 0x342000;  // outside .text
        const u32 t = u32(ctx.rng.range(0x3F000000, 0x3F800000));  // a t in (0.5, 1]
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.call(0x001D4ED8,
                {Arg::integer(dst), Arg::integer(pa), Arg::integer(pb), Arg::fbits(t)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::lerp4_to(ram, dst, pa, pb, t);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_transpose_to, "fn_001D58A8 vs t4r::fight::vec::transpose_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, src = 0x341000;  // outside .text
        for (u32 k = 0; k < 16; ++k)
            ee.w32(src + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        ee.call(0x001D58A8, {Arg::integer(dst), Arg::integer(src)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::transpose_to(ram, dst, src);
        ctx.sample();
        for (u32 k = 0; k < 16; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(vec_rigid_inverse_to, "fn_001D58F0 vs t4r::fight::vec::rigid_inverse_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, src = 0x341000;  // outside .text
        for (u32 k = 0; k < 16; ++k)
            ee.w32(src + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        ee.w32(src + 0x3C, u32(ctx.rng.range(0x30000000, 0x42000000)));  // row 3 w: kept
        ee.call(0x001D58F0, {Arg::integer(dst), Arg::integer(src)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::rigid_inverse_to(ram, dst, src);
        ctx.sample();
        for (u32 k = 0; k < 16; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(vec_vec_mat_rigid_inverse_to,
          "fn_002518B0 vs t4r::fight::vec::vec_mat_rigid_inverse_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, pm = 0x341000, pv = 0x342000;  // outside .text
        for (u32 k = 0; k < 16; ++k)
            ee.w32(pm + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        for (u32 k = 0; k < 4; ++k)
            ee.w32(pv + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        ee.call(0x002518B0, {Arg::ptr(dst), Arg::ptr(pm), Arg::ptr(pv)});
        std::vector<u8> ram(0x359000);  // the inverse lands in the original's stack frame, above
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::vec_mat_rigid_inverse_to(ram, dst, pm, pv);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(vec_copy4_after_dead_sub, "fn_0020E670 vs t4r::fight::vec::copy4_after_dead_sub") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, src = 0x341000;  // outside .text
        for (u32 k = 0; k < 8; ++k)
            ee.w32(src + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        ee.call(0x0020E670, {Arg::integer(dst), Arg::integer(src)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::copy4_after_dead_sub(ram, dst, src);
        ctx.sample();
        for (u32 k = 0; k < 8; ++k) {  // +0x10.. catches writes past the quad
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(fighter_store_slot_damage,
          "fn_001A4BD0 vs t4r::fight::fighter_store_slot_damage") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000, slot = 0x340100, other = 0x340200;  // outside .text
        const s32 d = ctx.rng.chance(0.15) ? -32768 : s32(ctx.rng.range(-400, 400));
        ee.w16(slot + 0x26, u16(d));
        for (const u32 off : {0x29u, 0x2Bu, 0x2Cu, 0x2Du})
            ee.w8(slot + off, u8(ctx.rng.range(0, 255)));
        ee.w32(slot, other);
        ee.call(0x001A4BD0, {Arg::ptr(f), Arg::ptr(slot)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_store_slot_damage(ram, f, slot);
        ctx.sample();
        for (const u32 addr : {f + 0x286u, other + 0x164u})
            ctx.expect_eq(ee.r16(addr), rd16(ByteSpan(ram), addr), [&] { return "damage"; });
        for (const u32 addr : {f + 0x256u, f + 0x257u, f + 0x25Au, f + 0x25Bu})
            ctx.expect_eq(ee.r8(addr), rd8(ByteSpan(ram), addr), [&] { return "flag"; });
    }
}

DIFF_TEST(fighter_push_list_104, "fn_001A4C48 vs t4r::fight::fighter_push_list_104") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        for (u32 i = 0; i < 3; i++)
            ee.w32(o + 0x104 + 4 * i, ctx.rng.chance(0.4) ? 0u
                                                          : u32(ctx.rng.range(1, 0xFFFF)));
        const u32 v = u32(ctx.rng.range(1, 0xFFFF));
        std::vector<u8> ram(0x359000);  // snapshot before: the port reads what the original does
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001A4C48, {Arg::ptr(o), Arg::integer(v)});
        fight::fighter_push_list_104(ram, o, v);
        ctx.sample();
        for (u32 i = 0; i < 3; i++) {
            const u32 addr = o + 0x104 + 4 * i;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "slot"; });
        }
    }
}

DIFF_TEST(fighter_reset_2d2_rand, "fn_001B0E78 vs t4r::fight::fighter_reset_2d2_rand") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000, block = 0x341000;  // outside .text
        ee.w32(0x304B94, block);
        ee.w32(block + 0x58, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: both advance the same LCG
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001B0E78, {Arg::ptr(f)});
        fight::fighter_reset_2d2_rand(ram, f);
        ctx.sample();
        for (const u32 addr : {f + 0xEB8u, f + 0x2D2u})
            ctx.expect_eq(ee.r16(addr), rd16(ByteSpan(ram), addr), [&] { return "half"; });
        for (const u32 addr : {f + 0xEB4u, block + 0x58u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_3579a8_pair_set_flags,
          "fn_0020DDB0 vs t4r::fight::flow_clear_3579a8_pair_set_flags") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 addr : {0x3579A8u, 0x3579ACu, 0x1CC9248u, 0x356C08u, 0x356C18u})
            ee.w32(addr, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x0020DDB0, {});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_3579a8_pair_set_flags(ram);
        ctx.sample();
        for (u32 addr : {0x3579A8u, 0x3579ACu, 0x1CC9248u, 0x356C08u, 0x356C18u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(managed_buffer_table_clear, "fn_00214290 vs t4r::fight::managed_buffer_table_clear") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 i = 0; i < 16; i++)
            if (ctx.rng.chance(0.5))
                ee.w32(0x1B3D7A8 + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00214290, {});
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::managed_buffer_table_clear(ram);
        ctx.sample();
        for (u32 i = 0; i < 16; i++) {
            const u32 addr = 0x1B3D7A8 + 4 * i;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "entry"; });
        }
    }
}

DIFF_TEST(pad_record_word_if_30, "fn_00221580 vs t4r::fight::pad_record_word_if_30") {
    ctx.iterations = std::min(ctx.iterations, 2000);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const s32 p = s32(ctx.rng.range(-2, 5));
        for (u32 k = 0; k < 6; k++) {
            ee.w32(0x1CC9C80 + 0x14 * k, ctx.rng.chance(0.5) ? 0x30u
                                                             : u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(0x1CC9C80 + 0x14 * k + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        const u64 orig = u32(ee.call(0x00221580, {Arg::integer(p)}).v0.lo);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::pad_record_word_if_30(ByteSpan(ram), p))),
                      [&] { return "word"; });
    }
}

DIFF_TEST(rec48_1cdb1b0_clear9, "fn_0023A4C0 vs t4r::fight::rec48_1cdb1b0_clear9") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CDC000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const s32 i = s32(ctx.rng.range(-1, 4));
        for (u32 k = 0; k < 0x120; k += 4)
            ee.w32(0x1CDB1B0 + k, u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.call(0x0023A4C0, {Arg::integer(i)});
        std::vector<u8> ram(0x1CDC000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::rec48_1cdb1b0_clear9(ram, i);
        ctx.sample();
        for (u32 k = 0; k < 0x120; k += 4) {
            const u32 addr = 0x1CDB1B0 + k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(add_scale64_mod_prev_slot,
          "fn_002677B8 vs t4r::fight::add_scale64_mod_prev_slot") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        ee.w32(o, ctx.rng.chance(0.15) ? 0u : u32(ctx.rng.range(-400, 400)));
        ee.w32(o + 8, u32(ctx.rng.range(0x340000, 0x341000)));
        ee.w32(o + 0xC, u32(ctx.rng.range(-5000, 5000)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x002677B8, {Arg::ptr(o)}).v0.lo);
        const u32 ours = fight::add_scale64_mod_prev_slot(ram, o);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "slot"; });
        ctx.expect_eq(ee.r32(o + 0xC), rd32(ByteSpan(ram), o + 0xC), [&] { return "counter"; });
    }
}

DIFF_TEST(add_scale64_mod_slot, "fn_00267730 vs t4r::fight::add_scale64_mod_slot") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        ee.w32(o, ctx.rng.chance(0.15) ? 0u : u32(ctx.rng.range(-400, 400)));
        ee.w32(o + 8, u32(ctx.rng.range(0x340000, 0x341000)));
        ee.w32(o + 0xC, u32(ctx.rng.range(-5000, 5000)));
        std::vector<u8> ram(0x359000);  // snapshot before: the port writes what the original does
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x00267730, {Arg::ptr(o)}).v0.lo);
        const u32 ours = fight::add_scale64_mod_slot(ram, o);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "slot"; });
        ctx.expect_eq(ee.r32(o + 0xC), rd32(ByteSpan(ram), o + 0xC), [&] { return "counter"; });
    }
}

DIFF_TEST(half_float_decode, "fn_00269E78 vs t4r::fight::half_float_decode") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000;  // outside .text
        const u16 h = u16(ctx.rng.range(0, 0xFFFF));
        ee.w16(p, h);
        const u64 orig = ee.call(0x00269E78, {Arg::ptr(p)}).f0;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::half_float_decode(ByteSpan(ram), p)),
                      [&] { return "f0 bits"; });
    }
}

DIFF_TEST(half_float_encode, "fn_00269E18 vs t4r::fight::half_float_encode") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000;  // outside .text
        u32 f;
        switch (ctx.rng.range(0, 3)) {  // normals, tiny, huge, NaN/inf
        case 0: f = (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x70, 0x8F)) << 23) |
                        u32(ctx.rng.range(0, 0x7FFFFF));
            break;
        case 1: f = (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x01, 0x6F)) << 23) |
                        u32(ctx.rng.range(0, 0x7FFFFF));
            break;
        case 2: f = (u32(ctx.rng.range(0, 1)) << 31) | 0x7F800000u |
                        (ctx.rng.chance(0.5) ? u32(ctx.rng.range(1, 0x7FFFFF)) : 0u);
            break;
        default: f = u32(ctx.rng.range(0, 0xFFFFFFFF));
        }
        ee.w16(p, u16(ctx.rng.range(0, 0xFFFF)));
        ee.fpr[12] = f;
        const CallResult r = ee.call(0x00269E18, {Arg::ptr(p)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::half_float_encode(ram, p, f);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(r.v0.lo)))), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.expect_eq(ee.r16(p), rd16(ByteSpan(ram), p), [&] { return "u16"; });
    }
}

DIFF_TEST(half_float_decode4, "fn_00269F20 vs t4r::fight::half_float_decode4") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000, q = 0x341000;  // outside .text
        for (u32 i = 0; i < 4; i++) ee.w16(p + 2 * i, u16(ctx.rng.range(0, 0xFFFF)));
        for (u32 i = 0; i < 4; i++) ee.w32(q + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00269F20, {Arg::ptr(p), Arg::ptr(q)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::half_float_decode4(ram, p, q);
        ctx.sample();
        for (u32 i = 0; i < 4; i++)
            ctx.expect_eq(ee.r32(q + 4 * i), rd32(ByteSpan(ram), q + 4 * i),
                          [&] { return "f32"; });
    }
}

DIFF_TEST(obj_xform_record_build, "fn_0020E950 vs t4r::fight::obj_xform_record_build") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    auto modest = [&] { // finite, well-scaled floats so the VU0 path stays ordinary
        return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x70, 0x85)) << 23) |
               u32(ctx.rng.range(0, 0x7FFFFF));
    };
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 out = 0x5000, rec = 0x5200, table = 0x6000; // all 16-byte aligned
        const s32 idx = ctx.rng.chance(0.3) ? s32(ctx.rng.range(-8, -1))
                                            : s32(ctx.rng.range(0, 3));
        ee.w16(rec + 0x8A, u16(s16(idx)));
        for (u32 k = 0; k < 4; k++) ee.w32(rec + 4 * k, modest()); // p
        for (u32 k = 0; k < 0x10; k++) ee.w32(rec + 0x10 + 4 * k, modest()); // the matrix
        for (u32 k = 0; k < 0x30; k++) ee.w32(table + 4 * k, modest()); // entry 0
        for (u32 k = 0; k < 0x30; k++) ee.w32(table + 0xC0 + 4 * k, modest()); // entry 1
        std::vector<u8> base(0x7000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0020E950, {Arg::ptr(out), Arg::ptr(rec), Arg::ptr(table)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::obj_xform_record_build(port, out, rec, table);
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(round_message_record_fill, "fn_0026A8C8 vs t4r::fight::round_message_record_fill") {
    ctx.iterations = std::min(ctx.iterations, 400);
    constexpr u32 kRec = 0x4000, kF = 0x5000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x82)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        for (u32 a = 0; a < 0x400; a += 4) ee.w32(kF + a, fbits());
        ee.w16(kF + 0x3C, u16(r.range(0, 3)));  // the record index
        for (u32 a = 0; a < 0x60; a += 4) ee.w32(kRec + a, fbits());
        // The record gaps the original leaves alone: the port zeroes them (§4.1), so seed zero.
        for (u32 id = 0; id < 4; id++) {
            ee.w16(kRec + 8 + 0x14 * id + 0x6, 0);
            ee.w16(kRec + 8 + 0x14 * id + 0x12, 0);
        }
        for (u32 a = 0; a < 0x40; a += 4) ee.w32(0x2CA540 + a, fbits());  // the flow_f32_by_3c block
        std::vector<u8> ram(0x2D0000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult res = ee.call(0x0026A8C8, {Arg::ptr(kRec), Arg::ptr(kF)});
        const u32 ret = fight::round_message_record_fill(ram, kRec, kF);
        ctx.sample();
        ctx.expect_eq(res.v0.lo, u64(s64(s32(ret))), [&] { return "return"; });
        // The record itself, plus the two gaps the original leaves alone (+6..7, +0x12..0x13).
        for (u32 a = 0; a < 0x60; a += 4)
            ctx.expect_eq(ee.r32(kRec + a), rd32(ByteSpan(ram), kRec + a),
                          [&] { return "record word @" + hex32(a); });
    }
}

DIFF_TEST(half_float_record_fill, "fn_0026A9C0 vs t4r::fight::half_float_record_fill") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x5000, rec = 0x6000;
        for (u32 k = 0; k < 0x400; k++) ee.w8(table + k, u8(ctx.rng.range(0, 0xFF)));
        ee.w16(rec + 0x3C, u16(ctx.rng.range(0, 0x30))); // the entry index
        std::vector<u8> base(0x7000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0026A9C0, {Arg::ptr(table), Arg::ptr(rec)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::half_float_record_fill(port, table, rec);
        ctx.sample();
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(half_float_encode4, "fn_00269EB8 vs t4r::fight::half_float_encode4") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000, q = 0x341000;  // outside .text
        for (u32 i = 0; i < 0x10; i++) ee.w8(p + i, u8(ctx.rng.range(0, 255)));
        for (u32 i = 0; i < 4; i++)
            ee.w32(q + 4 * i, ctx.rng.chance(0.5)
                                   ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                   : ((u32(ctx.rng.range(0, 1)) << 31) |
                                      (u32(ctx.rng.range(0x60, 0x82)) << 23) |
                                      u32(ctx.rng.range(0, 0x7FFFFF))));  // the branch ranges
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes p
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x00269EB8, {Arg::ptr(p), Arg::ptr(q)}).v0.lo;
        fight::half_float_encode4(ram, p, q);
        ctx.sample();
        ctx.expect_eq(orig, 0ull, [&] { return "v0"; });  // the loop's slti leaves 0
        for (u32 i = 0; i < 0x10; i++)
            ctx.expect_eq(ee.r8(p + i), ram[p + i], [&] { return "byte"; });
    }
}

DIFF_TEST(block_3548b8_ptr, "fn_002A6D30/2A6D70 vs t4r::fight::block_3548b8_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x002A6D30, {}).v0.lo;
        const u64 orig2 = ctx.ee.call(0x002A6D70, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_3548b8_ptr()), [&] { return "address"; });
        ctx.expect_eq(orig2, u64(fight::block_3548b8_ptr()), [&] { return "address2"; });
    }
}

DIFF_TEST(byte_nonzero_or_neg1, "fn_002A6EE8 vs t4r::fight::byte_nonzero_or_neg1") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = ctx.rng.chance(0.3) ? 0u : 0x340000u;  // outside .text
        const u32 q = ctx.rng.chance(0.3) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF));
        if (p) ee.w8(p, u8(ctx.rng.range(0, 2)));
        const u64 orig = u32(ee.call(0x002A6EE8, {Arg::integer(0), Arg::integer(0),
                                                  Arg::integer(p), Arg::integer(q)})
                                 .v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::byte_nonzero_or_neg1(ByteSpan(ram), p, q))),
                      [&] { return "result"; });
    }
}

DIFF_TEST(flow_dec_3577f4_if_3577f0_1_or_3,
          "fn_001A9F40 vs t4r::fight::flow_dec_3577f4_if_3577f0_1_or_3") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3577F0, u32(s32(ctx.rng.range(-2, 5))));
        ee.w32(0x3577F4, u32(s32(ctx.rng.range(-3, 4))));
        std::vector<u8> ram(0x359000);  // snapshot before: the port writes what the original does
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x001A9F40, {}).v0.lo);
        const s32 ours = fight::flow_dec_3577f4_if_3577f0_1_or_3(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(ours)), [&] { return "result"; });
        ctx.expect_eq(ee.r32(0x3577F4), rd32(ByteSpan(ram), 0x3577F4), [&] { return "counter"; });
    }
}

DIFF_TEST(glyph_index_310430, "fn_001FBB58 vs t4r::fight::glyph_index_310430") {
    ctx.iterations = std::min(ctx.iterations, 2000);  // the window reaches 0x311000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const s32 c = ctx.rng.chance(0.5)
                          ? s32(s8(char(ee.r8(0x310430 + u32(ctx.rng.range(0, 0x35))))))
                          : s32(ctx.rng.range(-128, 127));
        const u64 orig = u32(ee.call(0x001FBB58, {Arg::integer(s64(c))}).v0.lo);
        std::vector<u8> ram(0x311000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::glyph_index_310430(ByteSpan(ram), c))),
                      [&] { return "index"; });
    }
}

DIFF_TEST(atan2_turn_16, "fn_0021D9A0 vs t4r::fight::atan2_turn_16") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 mag = u32(ctx.rng.range(0x30000000, 0x42000000));  // finite magnitudes
        const u32 a = ctx.rng.chance(0.1) ? 0u : (ctx.rng.chance(0.5) ? mag : mag | 0x80000000u);
        const u32 b = ctx.rng.chance(0.1) ? 0u : (ctx.rng.chance(0.5) ? mag : mag | 0x80000000u);
        const u64 orig = u32(ee.call(0x0021D9A0, {Arg::fbits(a), Arg::fbits(b)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::atan2_turn_16(ByteSpan(ram), a, b)), [&] { return "angle"; });
    }
}

namespace {
Ee* s_call30_ee = nullptr;
u32 call30_hook(std::span<u8> ram, u32 addr, const u32* args, u32 n) {
    if (addr == 0x002436E8) { // the reset ticks route the gate through the dispatcher
        const u32 o = args[0];
        return fight::obj_call_30_gate_20(ram, o, call30_hook);
    }
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    return u32(s_call30_ee->call_nested(addr, a, 0x342000).v0.lo);
}
} // namespace

DIFF_TEST(obj_call_30_gate_20, "fn_002436E8 vs t4r::fight::obj_call_30_gate_20") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_call30_ee = &ee;
        const u32 o = 0x340000;  // outside .text
        ee.w16(o + 0x20, u16(ctx.rng.chance(0.3) ? 0 : ctx.rng.range(1, 5)));
        ee.w32(o + 0x24, u32(ctx.rng.range(0, 100)));
        ee.w32(o + 0x30, ctx.rng.chance(0.3) ? 0u : 0x001A0378u);  // char_clamp(o)
        std::vector<u8> ram(0x359000);  // snapshot before: the port writes what the original does
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x002436E8, {Arg::ptr(o)}).v0.lo);
        const u32 ours = fight::obj_call_30_gate_20(ram, o, call30_hook);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "result"; });
        ctx.expect_eq(ee.r32(o + 0x24), rd32(ByteSpan(ram), o + 0x24), [&] { return "count"; });
    }
}

DIFF_TEST(block_2d3630_reset_tick, "fn_002433E8 vs t4r::fight::block_2d3630_reset_tick") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        s_call30_ee = &ee;
        ee.w32(0x357354, r.chance(0.5) ? 0u : u32(r.range(1, 0xFFFFFFFF)));
        for (u32 a = 0x2D3630; a < 0x2D4300; a += 4)  // the four blocks
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 s1 = 0; s1 < 0x311; s1 += 0x310)  // the two ticked blocks' gates and call targets
            for (u32 i = 0; i < 7; i++) {
                const u32 o = 0x2D3630 + s1 + 0x70 * u32(i);
                ee.w16(o + 0x20, u16(r.chance(0.4) ? 0 : r.range(1, 5)));
                ee.w32(o + 0x30, r.chance(0.4) ? 0u : 0x001A0378u);  // char_clamp(o)
            }
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret = ee.call(0x002433E8, {}).v0.lo;
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::block_2d3630_reset_tick(port, call30_hook);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2D3630; q < 0x2D4300; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
        ctx.expect_eq(ee.r32(0x357354), rd32(ByteSpan(port), 0x357354), [&] { return "flag"; });
    }
}

DIFF_TEST(block_2d3c50_reset_tick, "fn_00243568 vs t4r::fight::block_2d3c50_reset_tick") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        s_call30_ee = &ee;
        ee.w32(0x357350, r.chance(0.5) ? 0u : u32(r.range(1, 0xFFFFFFFF)));
        for (u32 a = 0x2D3630; a < 0x2D4300; a += 4)  // the four blocks
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 s1 = 0; s1 < 0x311; s1 += 0x310)  // the two ticked blocks' gates and call targets
            for (u32 i = 0; i < 7; i++) {
                const u32 o = 0x2D3C50 + s1 + 0x70 * u32(i);
                ee.w16(o + 0x20, u16(r.chance(0.4) ? 0 : r.range(1, 5)));
                ee.w32(o + 0x30, r.chance(0.4) ? 0u : 0x001A0378u);  // char_clamp(o)
            }
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret = ee.call(0x00243568, {}).v0.lo;
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::block_2d3c50_reset_tick(port, call30_hook);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2D3630; q < 0x2D4300; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
        ctx.expect_eq(ee.r32(0x357350), rd32(ByteSpan(port), 0x357350), [&] { return "flag"; });
    }
}

DIFF_TEST(steps_to_one_halve_up, "fn_001D49F8 vs t4r::fight::steps_to_one_halve_up") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        u32 a = 0;
        switch (int(ctx.rng.range(0, 4))) {
        case 0: a = u32(ctx.rng.range(0, 8)); break;
        case 1: a = u32(ctx.rng.range(0, 0x7FFFFFFF)); break;
        case 2: a = u32(ctx.rng.range(0x80000001, 0xFFFFFFFE)); break;  // negative, not -1
        case 3: a = u32(1) << ctx.rng.range(0, 30); break;
        default: a = (u32(1) << ctx.rng.range(0, 30)) - 1; break;
        }
        const u64 orig = u32(ee.call(0x001D49F8, {Arg::integer(s64(s32(a)))}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::steps_to_one_halve_up(a))), [&] { return "steps"; });
    }
}

DIFF_TEST(vec_copy_add_row3_to, "fn_001D5958 vs t4r::fight::vec::copy_add_row3_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, src = 0x341000, pv = 0x342000;  // outside .text
        for (u32 k = 0; k < 16; ++k)  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(src + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        for (u32 k = 0; k < 4; ++k)
            ee.w32(pv + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        ee.call(0x001D5958, {Arg::integer(dst), Arg::integer(src), Arg::integer(pv)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::copy_add_row3_to(ram, dst, src, pv);
        ctx.sample();
        for (u32 k = 0; k < 16; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(vec_len3, "fn_001D4690 vs t4r::fight::vec::len3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // outside .text
        for (u32 k = 0; k < 3; ++k)  // finite magnitudes: FPU and interpreter agree
            ee.w32(p + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        const u64 orig = ee.call(0x001D4690, {Arg::integer(p)}).f0;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::vec::len3(ByteSpan(ram), p), [&] { return "length"; });
    }
}

DIFF_TEST(vec_dot3, "fn_001D4F78 vs t4r::fight::vec::dot3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 pa = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 pb = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 3; ++k) {  // finite magnitudes: FPU and interpreter agree
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        const u64 orig = ee.call(0x001D4F78, {Arg::integer(pa), Arg::integer(pb)}).f0;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::vec::dot3(fight::vec::load(ByteSpan(ram), pa),
                                             fight::vec::load(ByteSpan(ram), pb)),
                      [&] { return "dot"; });
    }
}

DIFF_TEST(vec_sub3_to, "fn_001D4D58 vs t4r::fight::vec::sub3_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 pa = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 pb = 0x342000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.call(0x001D4D58, {Arg::integer(dst), Arg::integer(pa), Arg::integer(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::sub3_to(ram, dst, pa, pb);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_sub4_to, "fn_001D4D38 vs t4r::fight::vec::sub4_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 pa = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 pb = 0x342000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.call(0x001D4D38, {Arg::integer(dst), Arg::integer(pa), Arg::integer(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::sub4_to(ram, dst, pa, pb);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_add3_to, "fn_001D4D18 vs t4r::fight::vec::add3_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 pa = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 pb = 0x342000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.call(0x001D4D18, {Arg::integer(dst), Arg::integer(pa), Arg::integer(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::add3_to(ram, dst, pa, pb);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(vec_add4_to, "fn_001D4CF8 vs t4r::fight::vec::add4_to") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // all outside .text
        const u32 pa = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 pb = 0x342000 + 16 * u32(ctx.rng.range(0, 0x40));
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        ee.call(0x001D4CF8, {Arg::integer(dst), Arg::integer(pa), Arg::integer(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::vec::add4_to(ram, dst, pa, pb);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

DIFF_TEST(flow_set_357278_1_thunk, "fn_001BD948 vs t4r::fight::flow_set_357278_1_thunk") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357278, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x001BD948, {}).v0.lo);
        const u32 port = fight::flow_set_357278_1_thunk(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(ee.r32(0x357278), rd32(ByteSpan(ram), 0x357278), [&] { return "word"; });
    }
}

DIFF_TEST(flow_state_1d_body, "fn_001BD900 vs t4r::fight::flow_state_1d_body") {
    ctx.iterations = std::min(ctx.iterations, 60);
    constexpr u32 kFull = 0x1CCB000, kF1 = 0x40000, kF2 = 0x41000, kBuf = 0x100000;
    std::vector<u8> port(kFull), after(kFull);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x2A9420, kF1);  // the fighter pointers round_clear_19b_pair_set_357780 writes
        ee.w32(0x2A9424, kF2);
        for (u32 a = kF1; a < kF1 + 0x400; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kF2; a < kF2 + 0x400; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x356000; a < 0x358000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x392700; a < 0x393000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CC9000; a < 0x1CC9100; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kBuf; a < kBuf + 0x200; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 36; k++) ee.w16(0x1CCA6B8 + 12 * k, u16(r.range(0, 0x13)));
        ee.w32(0x1CCA8D8, u32(r.range(0, 15)));
        ee.w32(0x1CCA8E4, kBuf + 8 * u32(r.range(0, 11)));
        ee.read_bytes(0, port.data(), kFull);  // the state before: both runs start from it
        ee.call(0x001BD900, {});
        fight::flow_state_1d_body(port);
        ee.read_bytes(0, after.data(), kFull);
        ctx.sample();
        u32 bad = 0xFFFFFFFFu;
        for (u32 q = 0; q < kFull; q += 64)
            if (std::memcmp(after.data() + q, port.data() + q, 64) != 0) { bad = q; break; }
        if (bad == 0xFFFFFFFFu)
            ctx.expect_eq(u64(0), u64(0), [&] { return "ram"; });
        else
            for (u32 q = bad; q < bad + 64; q += 4)
                ctx.expect_eq(u64(rd32(ByteSpan(after), q)), u64(rd32(ByteSpan(port), q)),
                              [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_lookat_matrix, "fn_001D5DF0 vs t4r::fight::flow_lookat_matrix") {
    constexpr u32 kFull = 0x2000, kDst = 0x1000, kP = 0x1100, kDir = 0x1200, kUp = 0x1300;
    auto fb = [](float f) { u32 v; std::memcpy(&v, &f, 4); return v; };
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kP; a < kUp + 0x10; a += 4)  // mostly small lattice floats, some raw patterns
            ee.w32(a, r.chance(0.2) ? u32(r.range(0, 0xFFFFFFFF))
                                    : fb(0.5f * float(s32(r.range(-60, 60)))));
        std::vector<u8> mem(kFull);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x001D5DF0, {Arg::ptr(kDst), Arg::ptr(kP), Arg::ptr(kDir), Arg::ptr(kUp)});
        std::vector<u8> port = mem;
        fight::flow_lookat_matrix(port, kDst, kP, kDir, kUp);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sort_records_by_48, "fn_00206310 vs t4r::fight::sort_records_by_48") {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kFull = 0x35C000, kList = 0x358000, kRecs = 0x359000;
    std::vector<u8> port(kFull), after(kFull);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 n = u32(r.range(0, 12));
        for (u32 k = 0; k < 12; k++)  // the blocks the records point into
            for (u32 a = kRecs + 0x60 * k; a < kRecs + 0x60 * k + 0x50; a += 4)
                ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < n; k++) {  // {pointer, word} records
            ee.w32(kList + 4 + 8 * k, kRecs + 0x60 * k);
            ee.w32(kList + 8 + 8 * k, u32(r.range(0, 0xFFFFFFFF)));
        }
        ee.w32(kList, kList + 4 + 8 * n);  // the end pointer the count comes from
        ee.read_bytes(0, port.data(), kFull);
        ee.call(0x00206310, {Arg::ptr(kList)});
        fight::sort_records_by_48(port, kList);
        ee.read_bytes(0, after.data(), kFull);
        ctx.sample();
        u32 bad = 0xFFFFFFFFu;
        for (u32 q = 0; q < kFull; q += 64)
            if (std::memcmp(after.data() + q, port.data() + q, 64) != 0) { bad = q; break; }
        if (bad == 0xFFFFFFFFu)
            ctx.expect_eq(u64(0), u64(0), [&] { return "ram"; });
        else
            for (u32 q = bad; q < bad + 64; q += 4)
                ctx.expect_eq(u64(rd32(ByteSpan(after), q)), u64(rd32(ByteSpan(port), q)),
                              [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(copy_float3, "fn_00206960 vs t4r::fight::copy_float3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 src = 0x341000 + 4 * u32(ctx.rng.range(0, 0x100));
        for (u32 k = 0; k < 3; ++k) {
            ee.w32(src + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(dst + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x00206960, {Arg::integer(dst), Arg::integer(src)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::copy_float3(ram, dst, src);
        ctx.sample();
        for (u32 k = 0; k < 3; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "float"; });
        }
    }
}

DIFF_TEST(staging_buffer_ptr, "fn_00205FA0 vs t4r::fight::staging_buffer_ptr") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 side = u32(ctx.rng.range(0, 2));
        const u64 orig = ctx.ee.call(0x00205FA0, {Arg::integer(side)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::staging_buffer_ptr(side)), [&] { return "address"; });
    }
}

DIFF_TEST(zero3_set_one_f, "fn_002515B8 vs t4r::fight::zero3_set_one_f") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (u32 k = 0; k < 4; ++k)
            ee.w32(p + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002515B8, {Arg::integer(p)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::zero3_set_one_f(ram, p);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = p + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(set_if_unset_14, "fn_00236D98 vs t4r::fight::set_if_unset_14") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000 + 8 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(p + 0x14, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w32(p + 0x18, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(p + 0x1C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x00236D98, {Arg::integer(p), Arg::integer(v)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::set_if_unset_14(ram, p, v);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        for (const u32 off : {0x14u, 0x18u, 0x1Cu}) {
            const u32 addr = p + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(flow_tag_entries_3180b,
          "fn_00236CD8 vs t4r::fight::flow_tag_entries_3180b") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 T = 0x340000;  // outside .text
        for (u32 a = T; a < 0x34C000; a += 4)  // dirty the play area
            if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const s32 n = s32(ctx.rng.range(-2, 5));  // the round count at T+0xC
        ee.w32(T + 0xC, u32(n));
        if (n > 0) {
            u32 obj = 0x34A000;  // the entry objects
            auto blk = [&](s32 k) { return k == 0 ? T + 0x60 : 0x341000u + 0x1000 * u32(k - 1); };
            for (s32 k = 0; k < n; k++) {
                const u32 block = blk(k);
                const s32 c0 = s32(ctx.rng.range(0, 4));  // the entry count
                const s32 c1 = s32(ctx.rng.range(0, 3));  // the chain length
                ee.w32(block + 0, u32(c1));
                ee.w32(block + 0xC, u32(c0));
                for (s32 j = 0; j < c0; j++) {
                    ee.w32(block + 0x18 + 0x10 * u32(j), obj);
                    if (ctx.rng.chance(0.5)) ee.w32(obj + 0x14, 0);  // taggable half the time
                    obj += 0x40;
                }
                // The chain, built backwards so its walk ends exactly at the next block.
                const u32 target = k + 1 < n ? blk(k + 1) : 0x349000;
                std::vector<u32> jumps;
                for (s32 j = 0; j < c1; j++) jumps.push_back(u32(ctx.rng.range(0, 3)));
                u32 node = target;
                for (s32 j = c1 - 1; j >= 0; j--) node -= 16 * jumps[u32(j)] + 0x30;
                ee.w32(block + 8, node);
                for (auto v : jumps) {
                    ee.w32(node + 4, v);
                    node = node + 16 * v + 0x30;
                }
            }
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        const u64 orig = u32(ee.call(0x00236CD8, {Arg::ptr(T)}).v0.lo);
        const u32 got = fight::flow_tag_entries_3180b(ram, T);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < ram.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            const u8 a = ee.r8(i);
            if (a != ram[i]) {
                ctx.expect_eq(u64(a), u64(ram[i]), [&] { return "byte @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_recip_58_after_adds,
          "fn_00244F98 vs t4r::fight::flow_recip_58_after_adds") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x340000, base = 0x340100, list = 0x340400, src = 0x340500;
        const s32 n = s32(ctx.rng.range(0, 5));
        const s32 m = s32(ctx.rng.range(0, 4));
        ee.w32(a + 0x1C, u32(n));
        ee.w32(a + 0x24, base);
        ee.w32(a + 0x28, u32(m));
        ee.w32(a + 0x2C, list);
        ee.w32(a + 0x04, src);
        ee.w32(src + 8, u32(ctx.rng.range(0x30000000, 0x42000000)));  // the added float
        for (s32 i = 0; i < n; i++)  // dirty the records' +0x58
            ee.w32(base + 0x60 * u32(i) + 0x58, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (s32 j = 0; j < m; j++)  // the list: records or side objects
            for (u32 k : {0u, 4u}) {
                const u32 p = ctx.rng.chance(0.5)
                                  ? base + 0x60 * u32(ctx.rng.range(0, 5))
                                  : 0x340600u + 0x80 * u32(ctx.rng.range(0, 6));
                ee.w32(list + 0x10 * u32(j) + k, p);
            }
        for (u32 x = 0x340600; x < 0x340900; x += 4)  // dirty the side objects
            if (ctx.rng.chance(0.6)) ee.w32(x, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        ee.call(0x00244F98, {Arg::ptr(a)});  // the return is loop garbage — not compared
        fight::flow_recip_58_after_adds(ram, a);
        ctx.sample();
        for (u32 i = 0; i < ram.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            const u8 x = ee.r8(i);
            if (x != ram[i]) {
                ctx.expect_eq(u64(x), u64(ram[i]), [&] { return "byte @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_reaction_start_frame,
          "fn_001A0A10 vs t4r::fight::flow_reaction_start_frame") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 cls = ctx.rng.chance(0.3f) ? 0x400u
                        : ctx.rng.chance(0.5f) ? 0x800u
                                               : u32(ctx.rng.range(0, 0x3C01));
        ee.w16(f + 0x324, u16(cls));
        ee.w16(f + 0x326, u16(ctx.rng.range(0, 0x10000)));
        ee.w16(f + 0x322, u16(ctx.rng.range(0, 0x10000)));
        ee.w16(f + 0x94, u16(ctx.rng.range(0, 0x10000)));
        ee.w16(f + 0x9C, u16(ctx.rng.range(0, 0x10000)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x001A0A10, {Arg::ptr(f)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::flow_reaction_start_frame(ram, f))),
                      [&] { return "return"; });
    }
}

DIFF_TEST(flow_reaction_start_frame_thunk,
          "fn_001A4278 vs t4r::fight::flow_reaction_start_frame_thunk") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        ee.w16(f + 0x324, u16(ctx.rng.chance(0.5f) ? 0x800u : u32(ctx.rng.range(0, 0x3C01))));
        ee.w16(f + 0x326, u16(ctx.rng.range(0, 0x10000)));
        ee.w16(f + 0x322, u16(ctx.rng.range(0, 0x10000)));
        ee.w16(f + 0x94, u16(ctx.rng.range(0, 0x10000)));
        ee.w16(f + 0x9C, u16(ctx.rng.range(0, 0x10000)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = u32(ee.call(0x001A4278, {Arg::ptr(f)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::flow_reaction_start_frame_thunk(ram, f))),
                      [&] { return "return"; });
    }
}

DIFF_TEST(fighters_clear_25c_25e, "fn_001A5720 vs t4r::fight::fighters_clear_25c_25e") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p0 = 0x340000, p1 = 0x340000 + 0xF20, arr = 0x344000;  // outside .text
        ee.w32(0x2A9420, p0);
        ee.w32(0x2A9424, p1);
        ee.w32(0x2A9428, arr);  // fighter_at(0)
        const u32 n = u32(ctx.rng.range(0, 4));
        ee.w32(0x3560E0, n);  // fighter_count
        for (const u32 f : {p0, p1}) {
            for (u32 x = f; x < f + 0x260; x += 4)
                if (ctx.rng.chance(0.6)) ee.w32(x, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w16(f + 0x14C, ctx.rng.chance(0.5f) ? 0u : u16(ctx.rng.range(1, 0xFFFF)));
            ee.w32(f + 0x64, ctx.rng.chance(0.5f) ? (f == p0 ? p1 : p0)
                                                  : arr + 0xF20 * u32(ctx.rng.range(0, 4)));
        }
        for (u32 x = arr; x < arr + 0xF20 * 4; x += 4)
            if (ctx.rng.chance(0.6)) ee.w32(x, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        ee.call(0x001A5720, {});
        fight::fighters_clear_25c_25e(ram);
        ctx.sample();
        for (u32 i = 0; i < ram.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            const u8 x = ee.r8(i);
            if (x != ram[i]) {
                ctx.expect_eq(u64(x), u64(ram[i]), [&] { return "byte @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_set_2e0f60_pair_tag_54_7,
          "fn_0026F468 vs t4r::fight::flow_set_2e0f60_pair_tag_54_7") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a0 = u32(ctx.rng.range(0, 0xFFFF));
        const u32 a1 = 0x341000;  // outside .text
        ee.w32(0x0C, 0);  // a null find reads the arena count at 0xC
        for (u32 x = 0x340000; x < 0x34C000; x += 4)  // dirty the play area
            if (ctx.rng.chance(0.6)) ee.w32(x, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x2E0F60, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x2E0F64, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x2C1148 + 0x54 * 0x6B + 0x1C,
               ctx.rng.chance(0.4) ? 3u : u32(ctx.rng.range(0, 3)));  // the slot state
        const s32 cnt = s32(ctx.rng.range(0, 4));
        const s32 hit = s32(ctx.rng.range(-1, 4));  // which entry answers to key 7
        ee.w32(a1 + 0x28, u32(cnt));
        u32 found = 0;
        for (s32 j = 0; j < cnt; j++) {
            const u32 e = 0x342000 + 0x400 * u32(j);
            ee.w32(a1 + 0x30 + 4 * u32(j), e);
            ee.w32(e + 0x54, j == hit ? 7u : 8u + u32(j));
            if (j == hit) found = e;
        }
        if (found) {  // the found entry is the arena the tag walk runs on
            const s32 n = s32(ctx.rng.range(0, 4));
            ee.w32(found + 0xC, u32(n));
            if (n > 0) {
                u32 obj = 0x34A000;
                auto blk = [&](s32 k) {
                    return k == 0 ? found + 0x60 : 0x345000u + 0x1000 * u32(k - 1);
                };
                for (s32 k = 0; k < n; k++) {
                    const u32 block = blk(k);
                    const s32 c0 = s32(ctx.rng.range(0, 4));
                    const s32 c1 = s32(ctx.rng.range(0, 3));
                    ee.w32(block + 0, u32(c1));
                    ee.w32(block + 0xC, u32(c0));
                    for (s32 j = 0; j < c0; j++) {
                        ee.w32(block + 0x18 + 0x10 * u32(j), obj);
                        if (ctx.rng.chance(0.5)) ee.w32(obj + 0x14, 0);
                        obj += 0x40;
                    }
                    const u32 target = k + 1 < n ? blk(k + 1) : 0x349000;
                    std::vector<u32> jumps;
                    for (s32 j = 0; j < c1; j++) jumps.push_back(u32(ctx.rng.range(0, 3)));
                    u32 node = target;
                    for (s32 j = c1 - 1; j >= 0; j--) node -= 16 * jumps[u32(j)] + 0x30;
                    ee.w32(block + 8, node);
                    for (auto v : jumps) {
                        ee.w32(node + 4, v);
                        node = node + 16 * v + 0x30;
                    }
                }
            }
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        const u64 orig =
            u32(ee.call(0x0026F468, {Arg::integer(a0), Arg::ptr(a1)}).v0.lo);
        const u32 got = fight::flow_set_2e0f60_pair_tag_54_7(ram, a0, a1);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < ram.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            const u8 x = ee.r8(i);
            if (x != ram[i]) {
                ctx.expect_eq(u64(x), u64(ram[i]), [&] { return "byte @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(opponent_context_ptr, "fn_001827F8 vs t4r::fight::opponent_context_ptr") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        ee.w16(f + 0x3C, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(0x2A9420, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(0x2A9424, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u64 orig = u32(ee.call(0x001827F8, {Arg::integer(f)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::opponent_context_ptr(ByteSpan(ram), f), [&] { return "pointer"; });
    }
}

DIFF_TEST(pass_lt_280, "fn_00224120 vs t4r::fight::pass_lt_280") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 v = ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 0x300))
                                          : u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u64 orig = u32(ctx.ee.call(0x00224120, {Arg::integer(v)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::pass_lt_280(v)), [&] { return "result"; });
    }
}

DIFF_TEST(bone_world_pos_copy, "fn_0021D528 vs t4r::fight::bone_world_pos_copy") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;                    // the fighter, outside .text
        const u32 rig = 0x341000, skel = 0x342000;
        const u32 dst = 0x343000;
        const u32 bone = u32(ctx.rng.range(0, 3));
        ee.w32(f + 0xF08, rig);
        ee.w32(rig + 0x18C, skel);
        const u32 src = skel + 0x90 * bone + 0x70;
        for (u32 k = 0; k < 4; ++k) {
            ee.w32(src + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(dst + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x0021D528, {Arg::integer(0), Arg::integer(dst), Arg::integer(f),
                             Arg::integer(bone)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::bone_world_pos_copy(ram, dst, f, bone);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(flow_set_1cc98c0_quads_f, "fn_00217000 vs t4r::fight::flow_set_1cc98c0_quads_f") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 q = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 f = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (u32 k = 0; k < 4; ++k) {
            ee.w32(p + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(q + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        for (u32 k = 0; k < 9; ++k)  // the whole written block starts dirty
            ee.w32(0x1CC98C0 + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00217000, {Arg::integer(p), Arg::integer(q), Arg::fbits(f)});
        std::vector<u8> ram(0x1CCA000);  // the window reaches the camera block
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1cc98c0_quads_f(ram, p, q, f);
        ctx.sample();
        for (u32 k = 0; k < 9; ++k) {
            const u32 addr = 0x1CC98C0 + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(camera_slot_670_copy, "fn_00216738 vs t4r::fight::camera_slot_670_copy") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 i = u32(ctx.rng.range(0, 2));
        for (u32 k = 0; k < 4; ++k) {
            ee.w32(0x1CC9670 + 0x150 * i + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(dst + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x00216738, {Arg::integer(dst), Arg::integer(i)});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::camera_slot_670_copy(ram, dst, i);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(camera_slot_640_copy, "fn_00216718 vs t4r::fight::camera_slot_640_copy") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 i = u32(ctx.rng.range(0, 2));
        for (u32 k = 0; k < 4; ++k) {
            ee.w32(0x1CC9640 + 0x150 * i + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(dst + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x00216718, {Arg::integer(dst), Arg::integer(i)});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::camera_slot_640_copy(ram, dst, i);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(camera_slot_660_copy, "fn_002166E0 vs t4r::fight::camera_slot_660_copy") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 i = u32(ctx.rng.range(0, 2));
        for (u32 k = 0; k < 4; ++k) {
            ee.w32(0x1CC9660 + 0x150 * i + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(dst + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x002166E0, {Arg::integer(dst), Arg::integer(i)});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::camera_slot_660_copy(ram, dst, i);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(camera_slot_10_copy, "fn_002166C0 vs t4r::fight::camera_slot_10_copy") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 i = u32(ctx.rng.range(0, 2));
        for (u32 k = 0; k < 4; ++k) {
            ee.w32(0x1CC9630 + 0x150 * i + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(dst + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x002166C0, {Arg::integer(dst), Arg::integer(i)});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::camera_slot_10_copy(ram, dst, i);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(flow_get_1cc9620_64, "fn_00216788 vs t4r::fight::flow_get_1cc9620_64") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 2));
        ee.w32(0x1CC9620 + 0x150 * i + 0x64, u32(ctx.rng.range(0x30000000, 0x42000000)));
        const u64 orig = ee.call(0x00216788, {Arg::integer(i)}).f0;
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1cc9620_64(ByteSpan(ram), i), [&] { return "bits"; });
    }
}

DIFF_TEST(flow_set_1cc9660_pair_word_f,
          "fn_002167A8 vs t4r::fight::flow_set_1cc9660_pair_word_f") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 pa = 0x340000 + 16 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 pb = 0x341000 + 16 * u32(ctx.rng.range(0, 0x40));
        const u32 w = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 f = u32(ctx.rng.range(0x30000000, 0x42000000));
        for (u32 k = 0; k < 4; ++k) {
            ee.w32(pa + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(pb + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x002167A8, {Arg::integer(pa), Arg::integer(pb), Arg::integer(w), Arg::fbits(f)});
        std::vector<u8> ram(0x1CCA000);  // the window reaches the camera block
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1cc9660_pair_word_f(ram, pa, pb, w, f);
        ctx.sample();
        for (u32 k = 0; k < 0x28 / 4; ++k) {  // 0x1CC9660 .. 0x1CC9684
            const u32 addr = 0x1CC9660 + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(flow_get_1cc9620_34, "fn_00216768 vs t4r::fight::flow_get_1cc9620_34") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 2));
        ee.w32(0x1CC9620 + 0x150 * i + 0x34, u32(ctx.rng.range(0x30000000, 0x42000000)));
        const u64 orig = ee.call(0x00216768, {Arg::integer(i)}).f0;
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1cc9620_34(ByteSpan(ram), i), [&] { return "bits"; });
    }
}

DIFF_TEST(camera_result_float, "fn_00216688 vs t4r::fight::camera_result_float") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 2));
        const u32 bits = u32(ctx.rng.range(0x30000000, 0x42000000));
        ee.w32(0x1CC9620 + 0x150 * i + 0x70, bits);
        const u64 orig = ee.call(0x00216688, {Arg::integer(i)}).f0;
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::camera_result_float(ByteSpan(ram), i), [&] { return "float"; });
    }
}

DIFF_TEST(flow_set_1cc9060_1, "fn_00215528 vs t4r::fight::flow_set_1cc9060_1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x100));
        ee.w32(0x1CC9060 + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00215528, {Arg::integer(i)});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1cc9060_1(ram, i);
        ctx.sample();
        ctx.expect_eq(ee.r32(0x1CC9060 + 4 * i), rd32(ByteSpan(ram), 0x1CC9060 + 4 * i),
                      [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_1cc9060_58_clear_357afc_3568fc,
          "fn_001FAB38 vs t4r::fight::flow_set_1cc9060_58_clear_357afc_3568fc") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (const u32 a : {0x1CC9060u + 4 * 0x58u, 0x357AFCu, 0x3568FCu})
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001FAB38, {});
        std::vector<u8> ram(0x1CCA000);  // the window reaches all three words
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1cc9060_58_clear_357afc_3568fc(ram);
        ctx.sample();
        for (const u32 a : {0x1CC9060u + 4 * 0x58u, 0x357AFCu, 0x3568FCu})
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word"; });
    }
}

DIFF_TEST(flow_test_1cc9420, "fn_002154F0 vs t4r::fight::flow_test_1cc9420") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x100));
        ee.w32(0x1CC9420 + 4 * i, ctx.rng.chance(0.5) ? 0u
                                                      : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x002154F0, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_test_1cc9420(ByteSpan(ram), i), [&] { return "flag"; });
    }
}

DIFF_TEST(flow_set_1b3d7a8_pages, "fn_00214340 vs t4r::fight::flow_set_1b3d7a8_pages") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (u32 k = 0; k < 5; k++) ee.w32(0x1B3D7A8 + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00214340, {Arg::integer(s64(s32(a)))});
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1b3d7a8_pages(ram, a);
        ctx.sample();
        for (u32 k = 0; k < 5; k++)
            ctx.expect_eq(ee.r32(0x1B3D7A8 + 4 * k), rd32(ByteSpan(ram), 0x1B3D7A8 + 4 * k),
                          [&] { return "word"; });
    }
}

DIFF_TEST(flow_init_1b3d7a8_3, "fn_00214428/2144C8 vs t4r::fight::flow_init_1b3d7a8_3") {
    ctx.iterations = std::min(ctx.iterations, 20);  // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const bool second = ctx.rng.chance(0.5);  // 0x214428 or 0x2144C8
        const u32 d8 = second ? 0x1DBu : 0x11Bu, dc = second ? 0x1FBu : 0x1A7u;
        for (const u32 addr : {0x1B3D7A8u, 0x1B3D7ACu, 0x1B3D7B0u, 0x1B3D7B4u, 0x1B3D7B8u,
                               0x1B3D7D0u, 0x1B3D7D8u, 0x1B3D7DCu})
            ee.w32(addr, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(second ? 0x002144C8 : 0x00214428, {});
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_init_1b3d7a8_3(ram, d8, dc);
        ctx.sample();
        for (const u32 addr : {0x1B3D7A8u, 0x1B3D7ACu, 0x1B3D7B0u, 0x1B3D7B4u, 0x1B3D7B8u,
                               0x1B3D7D0u, 0x1B3D7D8u, 0x1B3D7DCu})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(flow_init_1b3d7a8_c4, "fn_00214460 vs t4r::fight::flow_init_1b3d7a8_c4") {
    ctx.iterations = std::min(ctx.iterations, 20);  // the window reaches 0x1B3E000
    const u32 addrs[] = {0x1B3D7A8u, 0x1B3D7ACu, 0x1B3D7B0u, 0x1B3D7B4u, 0x1B3D7B8u, 0x1B3D7C4u,
                         0x1B3D7C8u, 0x1B3D7D0u, 0x1B3D7D8u, 0x1B3D7DCu};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (const u32 addr : addrs) ee.w32(addr, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00214460, {});
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_init_1b3d7a8_c4(ram);
        ctx.sample();
        for (const u32 addr : addrs)
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(flow_lorenz_step, "fn_001B1AC0 vs t4r::fight::flow_lorenz_step") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x5000;
        for (const u32 addr : {p + 0x48u, p + 0x4Cu, p + 0x50u})
            ee.w32(addr, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // dt and beta kept finite so the step stays in the normal range
        ee.w32(0x354F68, u32(ctx.rng.range(0, 0x3F800000)));
        ee.w32(0x354F6C, u32(ctx.rng.range(0, 0x42000000)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult r = ee.call(0x001B1AC0, {Arg::ptr(p)});
        const u32 ret = fight::flow_lorenz_step(ram, p);
        ctx.sample();
        ctx.expect_eq(u64(r.f0), u64(ret), [&] { return "f0"; });
        for (const u32 addr : {p + 0x48u, p + 0x4Cu, p + 0x50u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(flow_project_2215c0, "fn_002215C0 vs t4r::fight::flow_project_2215c0") {
    ctx.iterations = std::min(ctx.iterations, 100); // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x5000, out = 0x5100, scratch = 0x5200; // all 16-byte aligned
        for (u32 k = 0; k < 4; k++) ee.w32(p + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 0x10; k++) // the camera slot 0 matrix at 0x1CC9730
            ee.w32(0x1CC9730 + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x1CCA000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x002215C0, {Arg::ptr(p), Arg::ptr(out)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::flow_project_2215c0(port, p, out, scratch);
        for (u32 i = 0; i < base.size(); i++) {
            if (i >= scratch && i < scratch + 0x50)
                continue; // the port's scratch (the original scratches on its own stack)
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_init_1b3d7a8_14, "fn_002143A0 vs t4r::fight::flow_init_1b3d7a8_14") {
    ctx.iterations = std::min(ctx.iterations, 20); // the window reaches 0x1B3E000
    const u32 addrs[] = {0x1B3D7A8u, 0x1B3D7ACu, 0x1B3D7B0u, 0x1B3D7B4u, 0x1B3D7B8u, 0x1B3D7BCu,
                         0x1B3D7C0u, 0x1B3D7C4u, 0x1B3D7C8u, 0x1B3D7CCu, 0x1B3D7D0u, 0x1B3D7D4u,
                         0x1B3D7D8u, 0x1B3D7DCu, 0x1B3D7E0u};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (const u32 addr : addrs) ee.w32(addr, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002143A0, {});
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_init_1b3d7a8_14(ram);
        ctx.sample();
        for (const u32 addr : addrs)
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(flow_init_1b3d7a8_e4, "fn_00214508 vs t4r::fight::flow_init_1b3d7a8_e4") {
    ctx.iterations = std::min(ctx.iterations, 20);  // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (const u32 addr : {0x1B3D7A8u, 0x1B3D7ACu, 0x1B3D7B0u, 0x1B3D7B4u, 0x1B3D7B8u,
                               0x1B3D7D0u, 0x1B3D7D8u, 0x1B3D7DCu, 0x1B3D7E4u})
            ee.w32(addr, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00214508, {});
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_init_1b3d7a8_e4(ram);
        ctx.sample();
        for (const u32 addr : {0x1B3D7A8u, 0x1B3D7ACu, 0x1B3D7B0u, 0x1B3D7B4u, 0x1B3D7B8u,
                               0x1B3D7D0u, 0x1B3D7D8u, 0x1B3D7DCu, 0x1B3D7E4u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(flow_sin_lerp, "fn_0021CC70 vs t4r::fight::flow_sin_lerp") {
    ctx.iterations = std::min(ctx.iterations, 2000);  // the original runs the ROM's sinf
    const auto bits = [&](int lo, int hi) {  // a float with a random sign/exponent/mantissa
        return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(lo, hi)) << 23) |
               u32(ctx.rng.range(0, 0x7FFFFF));
    };
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x35573C, bits(0x70, 0x80));  // k1
        ee.w32(0x355740, bits(0x70, 0x82));  // k2
        const u32 x = bits(0x76, 0x82), y = bits(0x70, 0x84), z = bits(0x70, 0x84);
        const u32 orig = ee.call(0x0021CC70, {Arg::fbits(x), Arg::fbits(y), Arg::fbits(z)}).f0;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(u64(orig), u64(fight::flow_sin_lerp(ByteSpan(ram), x, y, z)),
                      [&] { return "f0 bits"; });
    }
}

DIFF_TEST(fighter_set_e6c_e70_e74, "fn_00253840/2562B8 vs t4r::fight::fighter_set_e6c_e70_e74") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000;  // outside .text
        const u32 rec = ctx.rng.chance(0.2) ? 0u : 0x331000u;
        ee.w32(f + 0xC0, rec);
        ee.w8(rec + 0x1C, u8(ctx.rng.range(0, 40)));
        ee.w32(f + 0x334, ctx.rng.chance(0.3) ? 0u : u32(ctx.rng.range(1, 5)));
        ee.w16(f + 0x94, u16(ctx.rng.range(-4, 40)));
        ee.w16(f + 0x14A, u16(ctx.rng.range(-2, 2)));
        ee.w8(f + 0x26E, u8(ctx.rng.range(0, 2)));
        for (const u32 off : {0xE6Cu, 0xE70u, 0xE74u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes the E6C group
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(ctx.rng.chance(0.5) ? 0x00253840 : 0x002562B8,
                                     {Arg::ptr(f)})
                                 .v0.lo);
        const u32 ours = fight::fighter_set_e6c_e70_e74(ram, f);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.expect_eq(ee.r8(f + 0x26E), rd8(ByteSpan(ram), f + 0x26E), [&] { return "26e"; });
        for (const u32 off : {0xE6Cu, 0xE70u, 0xE74u}) {
            const u32 addr = f + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(fighter_set_e6c_e70_e74_window,
          "fn_00253728/2561A0 vs t4r::fight::fighter_set_e6c_e70_e74_window") {
    static constexpr u32 kWin = 0x20000;  // below the program load at 0x180080
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x10000; a < kWin; a += 4)  // record slots and thunk fields, dirty
            if (r.chance(0.5)) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const auto hdr = [&](u32 h, u32 arr, u32 count) {
            ee.w32(h + 0x11c, arr);
            ee.w32(h + 0x120, count);
            for (u32 i = 0; i < 8; i++)
                ee.w32(h + 0x14 + 4 * i, u32(r.range(0, s64(count) - 1)));
        };
        const u32 f = 0x11000, fb = 0x12000, rec = 0x13000;
        const u32 ho = 0x14000, hc = 0x15000, hp = 0x16000, hpc = 0x17000;
        const u32 count_own = u32(r.range(1, 0x80)), count_ctx = u32(r.range(1, 0x80));
        hdr(ho, 0x18000, count_own);
        hdr(hc, 0x1A000, count_ctx);
        hdr(hp, 0x1C000, count_own);
        hdr(hpc, 0x1E000, count_ctx);
        ee.w32(f + 0x54, ho);
        ee.w32(f + 0x60, fb);
        ee.w32(f + 0xb8, r.chance(0.5) ? ho : hc);
        ee.w32(fb + 0x54, hp);
        ee.w32(fb + 0x60, f);
        ee.w32(fb + 0xb8, r.chance(0.5) ? hp : hpc);
        const u32 ctx_count = ee.r32(ee.r32(f + 0xb8) + 0x120);
        const u32 id = r.chance(0.7) ? u32(r.range(0, s64(ctx_count) - 1))
                                     : u32(r.range(0, 7)) | 0x8000u;
        ee.w32(f + 0x334, r.chance(0.3) ? 0u : u32(r.range(1, 5)));
        ee.w8(f + 0x178, u8(r.chance(0.25) ? 3 : r.range(0, 255)));
        ee.w16(f + 0x94, u16(r.range(-4, 40)));
        ee.w16(f + 0x322, u16(r.range(-4, 40)));
        ee.w16(f + 0x328, u16(id));
        ee.w32(f + 0xC0, rec);
        ee.w8(rec + 0x30, u8(r.range(0, 6)));
        ee.w8(rec + 0x31, u8(r.range(0, 6)));
        ee.w32(f + 0xC4, r.chance(0.2) ? 0u : u32(r.range(1, 9)));
        ee.w8(f + 0x17B, u8(r.range(0, 40)));
        ee.w8(f + 0x26E, u8(r.range(0, 2)));
        std::vector<u8> ram(kWin);
        ee.read_bytes(0, ram.data(), kWin);
        const u32 orig = u32(ee.call(ctx.rng.chance(0.5) ? 0x00253728 : 0x002561A0,
                                     {Arg::ptr(f)})
                                 .v0.lo);
        const u32 ours = fight::fighter_set_e6c_e70_e74_window(ram, f);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
        for (u32 a = 0x10000; a < kWin; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_set_1b3d6c0_4, "fn_00213F40 vs t4r::fight::flow_set_1b3d6c0_4") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x70));  // stays inside the 0x1B3E000 window
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1B3D6C0 + 12 * i + 4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x00213F40, {Arg::integer(i), Arg::integer(v)}).v0.lo);
        std::vector<u8> ram(0x1B3E000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::flow_set_1b3d6c0_4(ram, i, v);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(ee.r32(0x1B3D6C0 + 12 * i + 4), rd32(ByteSpan(ram), 0x1B3D6C0 + 12 * i + 4),
                      [&] { return "word"; });
    }
}

DIFF_TEST(flow_copy_1b3d6c0_0_8, "fn_00213E08 vs t4r::fight::flow_copy_1b3d6c0_0_8") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D38, u32(ctx.rng.range(0, 16)));  // flow_mode
        const u32 i = u32(ctx.rng.range(0, 3));
        for (u32 k = 0; k < 4; k++)
            for (u32 w = 0; w < 3; w++)
                ee.w32(0x1B3D6C0 + 12 * k + 4 * w, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x1B3E000);  // snapshot before: the original writes +8
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00213E08, {Arg::integer(i)});
        fight::flow_copy_1b3d6c0_0_8(ram, i);
        ctx.sample();
        for (u32 k = 0; k < 4; k++)
            for (u32 w = 0; w < 3; w++) {
                const u32 addr = 0x1B3D6C0 + 12 * k + 4 * w;
                ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
            }
    }
}

DIFF_TEST(flow_enable_port, "fn_001DE450 vs t4r::fight::flow_enable_port") {
    ctx.iterations = std::min(ctx.iterations, 300);  // compares the whole window each round
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 3));
        const u32 force = ctx.rng.chance(0.3) ? 0u
                          : ctx.rng.chance(0.5) ? 1u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x357870 + 4 * i, ctx.rng.chance(0.3) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        // The 120 resource slots: all ready, or one random slot fails the check.
        const bool all_ready = ctx.rng.chance(0.4);
        const u32 bad = u32(ctx.rng.range(0, 119));
        for (u32 k = 0; k < 120; k++) {
            const bool pass = all_ready || k != bad;
            ee.w32(0x2C1148 + 0x54 * k + 0x48, pass ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
            ee.w32(0x2C1148 + 0x54 * k + 0x1C,
                   pass ? u32(ctx.rng.range(3, 4)) : u32(ctx.rng.range(0, 2)));
        }
        ee.w16(0x3578B4, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(0x357D84 + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));  // the pad word
        std::vector<u8> base(0x358000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes
        const u64 orig_ret =
            u32(ee.call(0x001DE450, {Arg::integer(i), Arg::integer(force)}).v0.lo);
        std::vector<u8> orig(0x358000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 port_ret = fight::flow_enable_port(port, i, force);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(port_ret), [&] { return "return"; });
        for (u32 p = 0; p < 0x358000; p++) ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_clear_357870_slot, "fn_001DE1D0 vs t4r::fight::flow_clear_357870_slot") {
    ctx.iterations = std::min(ctx.iterations, 300);  // compares the whole window each round
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 127));
        for (u32 p = 0x357870; p < 0x358000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x358000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes
        const u64 orig_ret = u32(ee.call(0x001DE1D0, {Arg::integer(i)}).v0.lo);
        std::vector<u8> orig(0x358000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 port_ret = fight::flow_clear_357870_slot(port, i);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(port_ret), [&] { return "return"; });
        for (u32 p = 0; p < 0x358000; p++) ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_clear_3578b4, "fn_001E8870 vs t4r::fight::flow_clear_3578b4") {
    ctx.iterations = std::min(ctx.iterations, 300);  // compares the whole window each round
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w16(0x3578B4, u16(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(0x358000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot before: the original writes
        ee.call(0x001E8870, {});
        std::vector<u8> orig(0x358000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_clear_3578b4(port);
        ctx.sample();
        for (u32 p = 0; p < 0x358000; p++) ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_get_3578b4_if, "fn_001E8930 vs t4r::fight::flow_get_3578b4_if") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 v = ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 0x100))
                                          : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w8(0x2A8C26, u8(ctx.rng.range(0, 0xFF)));
        ee.w16(0x3578B4, u16(ctx.rng.range(0, 0xFFFF)));
        // lh sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001E8930, {Arg::integer(v)}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u32(fight::flow_get_3578b4_if(ByteSpan(ram), v)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3579a8_if7, "fn_0020D680 vs t4r::fight::flow_get_3579a8_if7") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2A8BF8, ctx.rng.chance(0.5) ? 7u : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x3579A8, u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x0020D680, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_3579a8_if7(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(options_theater_flag, "fn_001EC490 vs t4r::fight::options_theater_flag") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w8(0x36C2B8 + 0x75, u8(ctx.rng.range(0, 0xFF)));
        const u64 orig = u32(ee.call(0x001EC490, {}).v0.lo);
        std::vector<u8> ram(0x36D000);  // the window reaches the options block
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::options_theater_flag(ByteSpan(ram)), [&] { return "byte"; });
    }
}

DIFF_TEST(file_id_10, "fn_001E2E60 vs t4r::fight::file_id_10") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 id = u32(ctx.rng.range(0, 112));  // the table has 112 files
        ee.w16(f + 0x48, u16(id));
        ee.w32(0x30E100 + 0x1C * id + 0x10, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                            (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001E2E60, {Arg::integer(f)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::file_id_10(ByteSpan(ram), f), [&] { return "word"; });
    }
}

DIFF_TEST(file_char_id, "fn_001E2FA0 vs t4r::fight::file_char_id") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 112));  // the table has 112 files
        ee.w16(0x30E100 + 0x1C * i, u16(ctx.rng.range(0, 0xFFFF)));
        // lh sign-extends into the 64-bit register.
        const u64 orig = u32(ee.call(0x001E2FA0, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u32(fight::file_char_id(ByteSpan(ram), i)), [&] { return "char id"; });
    }
}

DIFF_TEST(zero_64, "fn_001D61A8 vs t4r::fight::zero_64") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (u32 k = 0; k < 20; ++k)
            ee.w32(p + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001D61A8, {Arg::integer(p)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::zero_64(ram, p);
        ctx.sample();
        for (u32 k = 0; k < 20; ++k) {
            const u32 addr = p + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(copy_680_to_68c, "fn_001B0D48 vs t4r::fight::copy_680_to_68c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 src = 0x100000 + 4 * u32(ctx.rng.range(0, 0x1000));
        for (u32 k = 0; k < 3; ++k) {
            ee.w32(src + 0x680 + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(dst + 0x68C + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        ee.call(0x001B0D48, {Arg::integer(dst), Arg::integer(src)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::copy_680_to_68c(ram, dst, src);
        ctx.sample();
        for (u32 k = 0; k < 3; ++k) {
            const u32 addr = dst + 0x68C + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(fighter_clear_hit_bytes, "fn_001A61D8 vs t4r::fight::fighter_clear_hit_bytes") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        for (const u32 off : {0x256u, 0x257u, 0x25Au, 0x25Bu, 0x264u})
            ee.w8(f + off, u8(ctx.rng.range(0, 0xFF)));
        ee.w16(f + 0x286, u16(ctx.rng.range(0, 0xFFFF)));
        ee.call(0x001A61D8, {Arg::integer(f)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_clear_hit_bytes(ram, f);
        ctx.sample();
        for (const u32 off : {0x256u, 0x257u, 0x25Au, 0x25Bu, 0x264u, 0x286u}) {
            const u32 addr = f + off;
            ctx.expect_eq(ee.r8(addr), rd8(ByteSpan(ram), addr), [&] { return "byte"; });
        }
    }
}

DIFF_TEST(fighters_set_6d0, "fn_00199D08 vs t4r::fight::fighters_set_6d0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p0 = 0x1000 + 4 * u32(ctx.rng.range(0, 0x100));
        const u32 p1 = 0x4000 + 4 * u32(ctx.rng.range(0, 0x100));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x2A9420, p0);
        ee.w32(0x2A9424, p1);
        ee.w32(p0 + 0x6D0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(p1 + 0x6D0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00199D08, {Arg::integer(v)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighters_set_6d0(ram, v);
        ctx.sample();
        ctx.expect_eq(ee.r32(p0 + 0x6D0), rd32(ByteSpan(ram), p0 + 0x6D0), [&] { return "p0"; });
        ctx.expect_eq(ee.r32(p1 + 0x6D0), rd32(ByteSpan(ram), p1 + 0x6D0), [&] { return "p1"; });
    }
}

DIFF_TEST(fighter_extra_set_6d0, "fn_00199D28 vs t4r::fight::fighter_extra_set_6d0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 base = 0x340000;
        const s32 n = ctx.rng.chance(0.2) ? s32(ctx.rng.range(-2, 0)) : s32(ctx.rng.range(1, 3));
        ee.w32(0x3560E0, u32(n));
        ee.w32(0x2A9428, base);  // fighter_at(0)
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (s32 k = 0; k < 4; k++)
            ee.w32(base + u32(k) * 0xF20 + 0x6D0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00199D28, {Arg::integer(s64(s32(v)))});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_extra_set_6d0(ram, v);
        ctx.sample();
        for (s32 k = 0; k < 4; k++)
            ctx.expect_eq(ee.r32(base + u32(k) * 0xF20 + 0x6D0),
                          rd32(ByteSpan(ram), base + u32(k) * 0xF20 + 0x6D0),
                          [&] { return "word"; });
    }
}

DIFF_TEST(fighter_copy_140_to_144_if_demo,
          "fn_001B3DE0 vs t4r::fight::fighter_copy_140_to_144_if_demo") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000, g = 0x331000;  // outside .text
        ee.w32(0x2A8BF8, ctx.rng.chance(0.5) ? 9u : u32(ctx.rng.range(0, 20)));  // demo gate
        ee.w32(f + 0x140, ctx.rng.chance(0.3) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w32(f + 0x4C, ctx.rng.chance(0.4) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w8(f + 0x19D, u8(ctx.rng.range(0, 2)));
        ee.w32(g + 0x144, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001B3DE0, {Arg::ptr(f), Arg::ptr(g)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_copy_140_to_144_if_demo(ram, f, g);
        ctx.sample();
        ctx.expect_eq(ee.r32(g + 0x144), rd32(ByteSpan(ram), g + 0x144), [&] { return "g+144"; });
    }
}

DIFF_TEST(fighter_set3_ec4_set_ed0_ed2,
          "fn_001A7200 vs t4r::fight::fighter_set3_ec4_set_ed0_ed2") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000 + 4 * u32(ctx.rng.range(0, 0x1000));  // outside .text
        const u32 n = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (const u32 off : {0xEC4u, 0xEC8u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (const u32 off : {0xECCu, 0xECEu, 0xED0u, 0xED2u})
            ee.w16(f + off, u16(ctx.rng.range(0, 0xFFFF)));
        ee.call(0x001A7200, {Arg::integer(f), Arg::integer(n)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_set3_ec4_set_ed0_ed2(ram, f, n);
        ctx.sample();
        for (const u32 off : {0xEC4u, 0xEC8u}) {
            const u32 addr = f + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
        for (const u32 off : {0xECCu, 0xECEu, 0xED0u, 0xED2u}) {
            const u32 addr = f + off;
            ctx.expect_eq(ee.r16(addr), rd16(ByteSpan(ram), addr), [&] { return "half"; });
        }
    }
}

DIFF_TEST(flow_addr_1ce6da0, "fn_00186C68 vs t4r::fight::flow_addr_1ce6da0") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 side = u32(ctx.rng.range(0, 3));  // the original masks with 1
        const u64 orig = ctx.ee.call(0x00186C68, {Arg::integer(side)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_1ce6da0(side)), [&] { return "address"; });
    }
}

DIFF_TEST(move_id_is_562c_562e, "fn_001A03B0 vs t4r::fight::move_id_is_562c_562e") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 fighter = 0x340000;  // outside .text
        ee.w32(fighter + 0xC0, 0x341000);
        const u32 id = ctx.rng.range(0, 2) == 0
                           ? u32(ctx.rng.range(0, 1) == 0 ? 0x562C : 0x562E)
                           : u32(ctx.rng.range(0, 0xFFFF));
        ee.w16(0x341014, u16(id));
        const u64 orig = u32(ee.call(0x001A03B0, {Arg::integer(fighter)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::move_id_is_562c_562e(ByteSpan(ram), fighter) ? 1 : 0),
                      [&] { return "flag"; });
    }
}

DIFF_TEST(flow_addr_1ce6630_step, "fn_00186C88 vs t4r::fight::flow_addr_1ce6630_step") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 side = u32(ctx.rng.range(0, 3));  // the original masks with 1
        const u32 bone = ctx.rng.range(0, 9) == 0 ? u32(ctx.rng.range(0, 0x40000000))
                                                  : u32(ctx.rng.range(0, 8));
        const u64 orig = u32(ctx.ee.call(0x00186C88, {Arg::integer(side), Arg::integer(bone)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_1ce6630_step(side, bone)),
                      [&] { return "address"; });
    }
}

DIFF_TEST(body_state_50_addr, "fn_001866B0 vs t4r::fight::body_state_50_addr") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 side = u32(ctx.rng.range(0, 1));
        const u32 bone = ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 6))
                                             : u32(ctx.rng.range(0, 0x1000));
        const u64 orig = ctx.ee.call(0x001866B0, {Arg::integer(side), Arg::integer(bone)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::body_state_50_addr(side, bone)), [&] { return "address"; });
    }
}

DIFF_TEST(fighter_clear_ec4_set_ed0_ed2,
          "fn_001A71E0 vs t4r::fight::fighter_clear_ec4_set_ed0_ed2") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000 + 4 * u32(ctx.rng.range(0, 0x1000));  // outside .text
        const u32 n = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (const u32 off : {0xEC4u, 0xEC8u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (const u32 off : {0xECCu, 0xECEu, 0xED0u, 0xED2u})
            ee.w16(f + off, u16(ctx.rng.range(0, 0xFFFF)));
        ee.call(0x001A71E0, {Arg::integer(f), Arg::integer(n)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_clear_ec4_set_ed0_ed2(ram, f, n);
        ctx.sample();
        for (const u32 off : {0xEC4u, 0xEC8u, 0xECCu, 0xECEu, 0xED0u, 0xED2u}) {
            const u32 addr = f + off;
            ctx.expect_eq(ee.r16(addr), rd16(ByteSpan(ram), addr), [&] { return "half"; });
        }
    }
}

DIFF_TEST(fighter_set_ec4_ed2_if_not_state3,
          "fn_001A7180 vs t4r::fight::fighter_set_ec4_ed2_if_not_state3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x330000 + 4 * u32(ctx.rng.range(0, 0x1000));  // outside .text
        ee.w32(0x357830, ctx.rng.chance(0.3) ? 3u : u32(ctx.rng.range(0, 10)));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (const u32 off : {0xEC4u, 0xEC8u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (const u32 off : {0xECCu, 0xECEu, 0xED0u, 0xED2u})
            ee.w16(f + off, u16(ctx.rng.range(0, 0xFFFF)));
        ee.call(0x001A7180, {Arg::integer(f), Arg::integer(v)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_set_ec4_ed2_if_not_state3(ram, f, v);
        ctx.sample();
        for (const u32 off : {0xEC4u, 0xEC8u, 0xECCu, 0xECEu, 0xED0u, 0xED2u}) {
            const u32 addr = f + off;
            ctx.expect_eq(ee.r16(addr), rd16(ByteSpan(ram), addr), [&] { return "half"; });
        }
    }
}

DIFF_TEST(flow_clear_357ac8_set_357ad0,
          "fn_0018DE48 vs t4r::fight::flow_clear_357ac8_set_357ad0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 4));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x357AC8 + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x357AD0 + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x0018DE48, {Arg::integer(i), Arg::integer(v)});
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_357ac8_set_357ad0(ram, i, v);
        ctx.sample();
        ctx.expect_eq(ee.r32(0x357AC8 + 4 * i), rd32(ByteSpan(ram), 0x357AC8 + 4 * i),
                      [&] { return "clear"; });
        ctx.expect_eq(ee.r32(0x357AD0 + 4 * i), rd32(ByteSpan(ram), 0x357AD0 + 4 * i),
                      [&] { return "set"; });
    }
}

DIFF_TEST(near_ceiling_lost, "fn_00186C48 vs t4r::fight::near_ceiling_lost") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 side = u32(ctx.rng.range(0, 3));  // the original masks with 1
        ee.w32(0x1CE6D8C + 16 * (side & 1), u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                                 (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00186C48, {Arg::integer(side)}).v0.lo);
        std::vector<u8> ram(0x1CE7000);  // the window reaches the mask block
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::near_ceiling_lost(ByteSpan(ram), side), [&] { return "word"; });
    }
}

DIFF_TEST(near_ceiling_gained, "fn_00186C08 vs t4r::fight::near_ceiling_gained") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 side = u32(ctx.rng.range(0, 3));  // the original masks with 1
        ee.w32(0x1CE6D88 + 16 * (side & 1), u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                                 (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00186C08, {Arg::integer(side)}).v0.lo);
        std::vector<u8> ram(0x1CE7000);  // the window reaches the mask block
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::near_ceiling_gained(ByteSpan(ram), side), [&] { return "word"; });
    }
}

DIFF_TEST(near_ceiling_mask, "fn_00186C28 vs t4r::fight::near_ceiling_mask") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 side = u32(ctx.rng.range(0, 3));  // the original masks with 1
        ee.w32(0x1CE6D80 + 16 * (side & 1), u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                                (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00186C28, {Arg::integer(side)}).v0.lo);
        std::vector<u8> ram(0x1CE7000);  // the window reaches the mask block
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::near_ceiling_mask(ByteSpan(ram), side), [&] { return "mask"; });
    }
}

DIFF_TEST(near_floor_gained, "fn_00186BC8 vs t4r::fight::near_floor_gained") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 side = u32(ctx.rng.range(0, 3));  // the original masks with 1
        ee.w32(0x1CE6D68 + 16 * (side & 1), u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                                 (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00186BC8, {Arg::integer(side)}).v0.lo);
        std::vector<u8> ram(0x1CE7000);  // the window reaches the mask block
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::near_floor_gained(ByteSpan(ram), side), [&] { return "word"; });
    }
}

DIFF_TEST(near_floor_mask, "fn_00186BE8 vs t4r::fight::near_floor_mask") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 side = u32(ctx.rng.range(0, 3));  // the original masks with 1
        ee.w32(0x1CE6D60 + 16 * (side & 1), u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                                (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00186BE8, {Arg::integer(side)}).v0.lo);
        std::vector<u8> ram(0x1CE7000);  // the window reaches the mask block
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::near_floor_mask(ByteSpan(ram), side), [&] { return "mask"; });
    }
}

DIFF_TEST(flow_addr_2dafe4, "fn_00257140 vs t4r::fight::flow_addr_2dafe4") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 i = u32(ctx.rng.range(0, 0x100));
        const u64 orig = ctx.ee.call(0x00257140, {Arg::integer(i)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_2dafe4(i)), [&] { return "address"; });
    }
}

DIFF_TEST(flow_init_2dae30_pair, "fn_00257158 vs t4r::fight::flow_init_2dae30_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1B3D7A8 + 44, u32(ctx.rng.range(0, 0xFFFFFFFF)));  // the table word it reads
        std::vector<u8> ram(0x1B3E000);  // snapshot before: the original writes 0x2DAE40/50
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00257158, {});
        fight::flow_init_2dae30_pair(ram);
        ctx.sample();
        for (u32 q = 0x2DAE30; q < 0x2DAE58; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word"; });
    }
}

DIFF_TEST(or_f0_and_set_one, "fn_00254F30 vs t4r::fight::or_f0_and_set_one") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 q = 0x100000 + 4 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(q, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot: the port reads q
        const u64 orig = u32(ee.call(0x00254F30, {Arg::integer(p), Arg::integer(q)}).v0.lo);
        const u64 orig_p = ee.r32(p);
        const u64 orig_q = ee.r32(q);
        const u32 port = fight::or_f0_and_set_one(ram, p, q);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_p, rd32(ByteSpan(ram), p), [&] { return "p"; });
        ctx.expect_eq(orig_q, rd32(ByteSpan(ram), q), [&] { return "q"; });
    }
}

DIFF_TEST(motion_sample_ptr, "fn_00253F38 vs t4r::fight::motion_sample_ptr") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 i = u32(ctx.rng.range(0, 0x100));
        const u64 orig = ctx.ee.call(0x00253F38, {Arg::integer(i)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::motion_sample_ptr(i)), [&] { return "address"; });
    }
}

DIFF_TEST(flow_get_31fb88, "fn_00239508 vs t4r::fight::flow_get_31fb88") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x100));
        ee.w32(0x31FB88 + 4 * i, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                     (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00239508, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_31fb88(ByteSpan(ram), i), [&] { return "word"; });
    }
}

DIFF_TEST(flow_addr_31cc00, "fn_00226DE0 vs t4r::fight::flow_addr_31cc00") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 i = u32(ctx.rng.range(0, 0x100));
        const u64 orig = ctx.ee.call(0x00226DE0, {Arg::integer(i)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_31cc00(i)), [&] { return "address"; });
    }
}

DIFF_TEST(copy_30f_e60_c0_e78, "fn_002532C8 / fn_00255DE0 vs t4r::fight::copy_30f_e60_c0_e78") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        for (const u32 off : {0x30u, 0x34u, 0x38u, 0xC0u, 0xE60u, 0xE64u, 0xE68u, 0xE78u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x002532C8, {Arg::integer(f)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::copy_30f_e60_c0_e78(ram, f);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        for (const u32 off : {0xE60u, 0xE64u, 0xE68u, 0xE78u})
            ctx.expect_eq(ee.r32(f + off), rd32(ByteSpan(ram), f + off), [&] { return "word"; });
        // The 0x255DE0 twin: same copy map, different register order.
        for (const u32 off : {0x30u, 0x34u, 0x38u, 0xC0u, 0xE60u, 0xE64u, 0xE68u, 0xE78u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig2 = u32(ee.call(0x00255DE0, {Arg::integer(f)}).v0.lo);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours2 = fight::copy_30f_e60_c0_e78(ram, f);
        ctx.sample();
        ctx.expect_eq(orig2, u64(ours2), [&] { return "return 2"; });
        for (const u32 off : {0xE60u, 0xE64u, 0xE68u, 0xE78u})
            ctx.expect_eq(ee.r32(f + off), rd32(ByteSpan(ram), f + off), [&] { return "word 2"; });
    }
}

DIFF_TEST(fighter_clear_root_push, "fn_00255E08 vs t4r::fight::fighter_clear_root_push") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        for (const u32 off : {0x30u, 0x34u, 0x38u, 0xC0u, 0xE60u, 0xE64u, 0xE68u, 0xE74u, 0xE78u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 off = 0xE7C; off <= 0xE98; off += 4)
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(f + 0x26E, u8(ctx.rng.range(0, 0xFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes f
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00255E08, {Arg::integer(f)});  // the return value is loop garbage — not compared
        fight::fighter_clear_root_push(ram, f);
        ctx.sample();
        std::vector<u32> offs = {0x30u,  0x34u,  0x38u,  0xC0u,  0xE60u, 0xE64u,
                                 0xE68u, 0xE74u, 0xE78u, 0xE7Cu, 0xE80u, 0xE84u,
                                 0xE88u, 0xE8Cu, 0xE90u, 0xE94u, 0xE98u};
        for (u32 off : offs)
            ctx.expect_eq(ee.r32(f + off), rd32(ByteSpan(ram), f + off),
                          [&] { return "word @" + hex32(f + off); });
        ctx.expect_eq(ee.r8(f + 0x26E), ram[f + 0x26E], [&] { return "byte 26E"; });
    }
}

DIFF_TEST(fighter_stage_motion_bones,
          "fn_002532F0 vs t4r::fight::fighter_stage_motion_bones") {
    std::vector<u8> ram(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000, motion = 0x342000;  // outside .text
        for (const u32 off : {0x30u, 0x34u, 0x38u, 0xC0u, 0xE60u, 0xE64u, 0xE68u, 0xE74u, 0xE78u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 off = 0xE7C; off <= 0xE98; off += 4)
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(f + 0x26E, u8(ctx.rng.range(0, 0xFF)));
        ee.w32(f + 0xF08, motion);  // the motion struct
        const u32 bones = 0x343000;
        ee.w32(motion + 0x18C, bones);  // the motion's bone array
        for (u32 a = bones; a < bones + 0xC60; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1D40EA0; a < 0x1D41B00; a += 4)  // dirty the sample buffer
            if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {
            {f, 0xF10}, {motion + 0x18C, 4}, {bones, 0x90 * 21 + 0x40},
            {0x1D40EA0, 0x90 * 21 + 0x40}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        ee.call(0x002532F0, {Arg::ptr(f)});  // the return is loop garbage — not compared
        fight::fighter_stage_motion_bones(ram, f);
        ctx.sample();
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 a = ee.r8(at + k), b = ram[at + k];
                if (a != b) {
                    ctx.expect_eq(u64(a), u64(b),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(fighter_stage_bones_20_356088,
          "fn_00253400 vs t4r::fight::fighter_stage_bones_20_356088") {
    std::vector<u8> ram(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000, motion = 0x342000, bones = 0x343000;  // outside .text
        for (const u32 off : {0x30u, 0x34u, 0x38u, 0xC0u, 0xE60u, 0xE64u, 0xE68u, 0xE74u, 0xE78u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(f + 0xF08, motion);
        ee.w32(motion + 0x18C, bones);
        for (u32 a = bones; a < bones + 0xC60; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1D40EA0; a < 0x1D41B00; a += 4)  // dirty the sample buffer
            if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x356088, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {
            {f, 0xF10}, {motion + 0x18C, 4}, {bones, 0x90 * 21 + 0x40},
            {0x1D40EA0, 0x90 * 21 + 0x40}, {0x356088, 4}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        ee.call(0x00253400, {Arg::ptr(f)});  // the return is loop garbage — not compared
        fight::fighter_stage_bones_20_356088(ram, f);
        ctx.sample();
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 a = ee.r8(at + k), b = ram[at + k];
                if (a != b) {
                    ctx.expect_eq(u64(a), u64(b),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(fighters_stage_bones_20_356088,
          "fn_002533A8 vs t4r::fight::fighters_stage_bones_20_356088") {
    std::vector<u8> ram(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f0 = 0x340000, f1 = 0x344000;  // the fighters, outside .text
        const u32 m0 = 0x342000, m1 = 0x346000;  // their motion structs
        const u32 b0 = 0x343000, b1 = 0x347000;  // their bone arrays
        ee.w32(0x2A9420, f0);
        ee.w32(0x2A9424, f1);
        for (auto [f, m, b] : {std::tuple<u32, u32, u32>{f0, m0, b0},
                               std::tuple<u32, u32, u32>{f1, m1, b1}}) {
            for (const u32 off : {0x30u, 0x34u, 0x38u, 0xC0u, 0xE60u, 0xE64u, 0xE68u})
                ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(f + 0xF08, m);
            ee.w32(m + 0x18C, b);
            for (u32 a = b; a < b + 0xC60; a += 4)
                ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        for (u32 a = 0x1D40EA0; a < 0x1D41B00; a += 4)  // dirty the sample buffer
            if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x356088, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {
            {0x2A9420, 8},         {f0, 0xF10},
            {m0 + 0x18C, 4},       {b0, 0x90 * 21 + 0x40},
            {f1, 0xF10},           {m1 + 0x18C, 4},
            {b1, 0x90 * 21 + 0x40}, {0x1D40EA0, 0x90 * 21 + 0x40},
            {0x356088, 4}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        ee.call(0x002533A8, {});  // the return is loop garbage — not compared
        fight::fighters_stage_bones_20_356088(ram);
        ctx.sample();
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 a = ee.r8(at + k), b = ram[at + k];
                if (a != b) {
                    ctx.expect_eq(u64(a), u64(b),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

namespace {
std::vector<u32> s_close_log;
u32 close_hook(std::span<u8>, u32 addr, const u32* args, u32 n) {
    s_close_log.push_back(addr);
    for (u32 i = 0; i < n; i++) s_close_log.push_back(args[i]);
    return 0x1234;
}
}  // namespace

DIFF_TEST(flow_round_close_2693f0,
          "fn_002693F0 vs t4r::fight::flow_round_close_2693f0") {
    std::vector<u8> ram(0x359000);
    const u32 fn_at = 0x001A6990;  // the state-handler target — logged, not run
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x341000, p0 = 0x340000, p1 = 0x344000, buf = 0x348000;
        const std::vector<u8> zeros(0x1000, u8(0));
        ee.write_bytes(0x1FF000, ByteSpan(zeros));  // the original's stack buffer reads zero
        ee.w32(0x2DFBB8, o);
        ee.w32(0x2DFBBC, ctx.rng.chance(0.35f) ? 0x2DFC44u
                         : ctx.rng.chance(0.5f) ? 0x2DFC84u
                                                : 0x1234u);  // the gate
        ee.w32(o + 0x00, u32(ctx.rng.range(0, 6)));  // add_scale64_mod_slot's inputs
        ee.w32(o + 0x08, 0x346000);
        ee.w32(o + 0x0C, u32(ctx.rng.range(0, 8)));
        ee.w16(o + 0x20, u16(ctx.rng.range(0, 0x40)) * 4);
        ee.w32(o + 0x24, fn_at);
        for (u32 p : {p0, p1}) {
            for (u32 x = p; x < p + 0x300; x += 4)
                if (ctx.rng.chance(0.5)) ee.w32(x, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w16(p + 0x3C, u16(ctx.rng.range(0, 2)));  // the side picks the record entry
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        std::fill(ram.begin() + buf, ram.begin() + buf + 0x80, u8(0));  // the port's scratch
        std::vector<u32> log_orig;
        ee.hle(fn_at, [&](Ee& e) {  // the state handler: log the call, return a dirty value
            log_orig.push_back(fn_at);
            for (int i = 0; i < 3; i++) log_orig.push_back(e.g32(4 + i));
            e.set32(2, 0x1234);
        });
        ee.call(0x002693F0, {Arg::ptr(p0), Arg::ptr(p1)});
        s_close_log.clear();
        fight::flow_round_close_2693f0(ram, p0, p1, buf, fight::RoundCloseHooks{close_hook});
        ctx.sample();
        ctx.expect_eq(log_orig.size(), s_close_log.size(), [&] { return "log size"; });
        for (size_t i = 0; i < std::min(log_orig.size(), s_close_log.size()); i++) {
            if (i % 4 == 3) continue;  // the third argument is the frame scratch — not comparable
            ctx.expect_eq(log_orig[i], s_close_log[i],
                          [&] { return "log word " + std::to_string(i); });
        }
        const std::pair<u32, u32> regions[] = {
            {0x2DFBB8, 0x10}, {o, 0x28}, {p0, 0x300}, {p1, 0x300}};
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 x = ee.r8(at + k);
                if (x != ram[at + k]) {
                    ctx.expect_eq(u64(x), u64(ram[at + k]),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(flow_angle16_rot_matrix, "fn_002162A8 vs t4r::fight::flow_angle16_rot_matrix") {
    ctx.iterations = std::min(ctx.iterations, 600);
    constexpr u32 kOut = 0x4000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x82)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        // The scale globals: exponents <= 0x75 keep the sinf/cosf argument inside the
        // bit-exact band (|x| <= 201.06, sdk/trig.h).
        auto scale = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x75)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        for (u32 a = 0x355510; a < 0x355520; a += 4) ee.w32(a, scale());
        for (u32 a = 0; a < 0x40; a += 4) ee.w32(kOut + a, fbits());
        const u32 angle = u32(r.range(0, 0xFFFF)) | (u32(r.range(0, 0xFFFF)) << 16);
        std::vector<u8> ram(0x356000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x002162A8, {Arg::integer(angle), Arg::ptr(kOut)});
        fight::flow_angle16_rot_matrix(ram, angle, kOut);
        ctx.sample();
        for (u32 a = 0; a < 0x40; a += 4)
            ctx.expect_eq(ee.r32(kOut + a), rd32(ByteSpan(ram), kOut + a),
                          [&] { return "matrix word +" + hex32(a); });
    }
}

DIFF_TEST(flow_round_message, "fn_00269248 vs t4r::fight::flow_round_message") {
    std::vector<u8> ram(0x359000);
    const u32 fn_at = 0x001A6990;  // the state-handler target — logged, not run
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x341000, p0 = 0x340000, p1 = 0x344000, buf = 0x348000;
        const std::vector<u8> zeros(0x1000, u8(0));
        ee.write_bytes(0x1FF000, ByteSpan(zeros));  // the original's stack buffer reads zero
        ee.w32(0x2DFBB8, o);
        ee.w32(0x2DFBBC, ctx.rng.chance(0.5f) ? 0x2DFC18u : 0x1234u);  // the gate
        ee.w32(o + 0x00, u32(ctx.rng.range(0, 6)));  // add_scale64_mod_slot's inputs
        ee.w32(o + 0x08, 0x346000);
        ee.w32(o + 0x0C, u32(ctx.rng.range(0, 8)));
        ee.w16(o + 0x18, u16(ctx.rng.range(0, 0x40)) * 4);
        ee.w32(o + 0x1C, fn_at);
        for (u32 p : {p0, p1}) {
            for (u32 x = p; x < p + 0x300; x += 4)
                if (ctx.rng.chance(0.5)) ee.w32(x, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w16(p + 0x3C, u16(ctx.rng.range(0, 2)));  // the side picks the record entry
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        std::fill(ram.begin() + buf, ram.begin() + buf + 0x80, u8(0));  // the port's scratch
        std::vector<u32> log_orig;
        ee.hle(fn_at, [&](Ee& e) {  // the state handler: log the call, return a dirty value
            log_orig.push_back(fn_at);
            for (int i = 0; i < 3; i++) log_orig.push_back(e.g32(4 + i));
            e.set32(2, 0x1234);
        });
        ee.call(0x00269248, {Arg::ptr(p0), Arg::ptr(p1)});
        s_close_log.clear();
        fight::flow_round_message(ram, p0, p1, buf, fight::RoundCloseHooks{close_hook});
        ctx.sample();
        ctx.expect_eq(log_orig.size(), s_close_log.size(), [&] { return "log size"; });
        for (size_t i = 0; i < std::min(log_orig.size(), s_close_log.size()); i++) {
            if (i % 4 == 3) continue;  // the third argument is the frame scratch — not comparable
            ctx.expect_eq(log_orig[i], s_close_log[i],
                          [&] { return "log word " + std::to_string(i); });
        }
        // The message itself: the original's stack frame (zeroed above, so the record gaps match)
        // against the port's scratch.
        for (u32 k = 0; k < 0x48; k += 4)  // 0x48: the record slots go up to +8+2*0x14+0x14
            ctx.expect_eq(ee.r32(Ee::kStackTop - 0x70 + k), rd32(ByteSpan(ram), buf + k),
                          [&] { return "message word +" + hex32(k); });
        const std::pair<u32, u32> regions[] = {
            {0x2DFBB8, 0x10}, {o, 0x28}, {p0, 0x300}, {p1, 0x300}};
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 x = ee.r8(at + k);
                if (x != ram[at + k]) {
                    ctx.expect_eq(u64(x), u64(ram[at + k]),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(flow_set_1d84080_pair, "fn_002694B0 vs t4r::fight::flow_set_1d84080_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x330000, b = 0x331000;
        for (u32 o : {a, b}) {
            ee.w16(o + 0x2DE, u16(ctx.rng.range(0, 0xFFFF)));
            ee.w32(o + 0xEDC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w16(o + 0xEE0, u16(ctx.rng.range(0, 0xFFFF)));
            ee.w16(o + 0xEE2, u16(ctx.rng.range(0, 0xFFFF)));
        }
        for (u32 off = 0x1D84080; off < 0x1D84098; off += 4)  // dirty the record first
            ee.w32(off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x1D85000);  // snapshot before: the original writes the record
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x002694B0, {Arg::integer(a), Arg::integer(b)});
        fight::flow_set_1d84080_pair(ram, a, b);
        ctx.sample();
        for (u32 off = 0x1D84080; off < 0x1D84098; off += 4)
            ctx.expect_eq(ee.r32(off), rd32(ByteSpan(ram), off), [&] { return "word @" + hex32(off); });
    }
}

DIFF_TEST(flow_restore_1d84080_pair, "fn_00269520 vs t4r::fight::flow_restore_1d84080_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x330000, b = 0x331000;
        for (u32 off = 0x1D84080; off < 0x1D84098; off += 4)  // the record the pair is restored from
            ee.w32(off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 o : {a, b}) {  // dirty the destinations first
            ee.w16(o + 0x2DE, u16(ctx.rng.range(0, 0xFFFF)));
            ee.w32(o + 0xEDC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w16(o + 0xEE0, u16(ctx.rng.range(0, 0xFFFF)));
            ee.w16(o + 0xEE2, u16(ctx.rng.range(0, 0xFFFF)));
        }
        std::vector<u8> ram(0x1D85000);  // snapshot before: the original writes the fighters
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00269520, {Arg::integer(a), Arg::integer(b)});
        fight::flow_restore_1d84080_pair(ram, a, b);
        ctx.sample();
        for (u32 o : {a, b}) {
            ctx.expect_eq(ee.r16(o + 0x2DE), rd16(ByteSpan(ram), o + 0x2DE), [&] { return "2DE"; });
            ctx.expect_eq(ee.r32(o + 0xEDC), rd32(ByteSpan(ram), o + 0xEDC), [&] { return "EDC"; });
            ctx.expect_eq(ee.r16(o + 0xEE0), rd16(ByteSpan(ram), o + 0xEE0), [&] { return "EE0"; });
            ctx.expect_eq(ee.r16(o + 0xEE2), rd16(ByteSpan(ram), o + 0xEE2), [&] { return "EE2"; });
        }
    }
}

DIFF_TEST(obj_push_record20, "fn_00269998 vs t4r::fight::obj_push_record20") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 ctl = 0x330000;  // outside .text, 4-aligned
        ee.w32(ctl + 8, u32(ctx.rng.range(0, 4)));  // the count gate: 0, 1 or full
        for (u32 o = 0; o < 0x40; o += 4)           // pre-fill, catches missed writes
            ee.w32(ctl + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 a1 = u32(ctx.rng.range(0, 0xFFFFFFFF)), a2 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 a3 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 f12 = u32(ctx.rng.range(0, 0xFFFFFFFF)), f13 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes the list
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig =
            ee.call(0x00269998, {Arg::ptr(ctl), Arg::integer(s64(s32(a1))), Arg::integer(s64(s32(a2))),
                                 Arg::integer(s64(s32(a3))), Arg::fbits(f12), Arg::fbits(f13)})
                .v0.lo;
        const u32 ours = fight::obj_push_record20(std::span<u8>(ram), ctl, a1, a2, a3, f12, f13);
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 o = 0; o < 0x40; o += 4)
            ctx.expect_eq(ee.r32(ctl + o), rd32(ByteSpan(ram), ctl + o),
                          [&] { return "word @" + hex32(ctl + o); });
    }
}

DIFF_TEST(flow_mat_mul_inv_copy, "fn_0020E6B8 vs t4r::fight::flow_mat_mul_inv_copy") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000, out = 0x341000, t = 0x342000;  // outside .text
        for (u32 base : {0x340000u, 0x341000u, 0x342000u})
            for (u32 k = 0; k < 0x80; k += 4)
                ee.w32(base + k, ctx.rng.chance(0.1) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                                     : u32(ctx.rng.range(0x3F000000, 0x42C00000)));
        std::vector<u8> ram(0x359000);  // snapshot before: p+0x10 is overwritten
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0020E6B8, {Arg::ptr(p), Arg::ptr(out), Arg::ptr(t)});
        fight::flow_mat_mul_inv_copy(ram, p, out, t);
        ctx.sample();
        for (u32 base : {0x340000u, 0x341000u, 0x342000u})
            for (u32 k = 0; k < 0x80; k += 4) {
                const u32 addr = base + k;
                ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr),
                              [&] { return "word @" + hex32(addr); });
            }
    }
}

DIFF_TEST(flow_set_1ce3220_c_1, "fn_00248030 vs t4r::fight::flow_set_1ce3220_c_1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const int idx = ctx.rng.chance(0.25) ? int(ctx.rng.range(-0x10, 0))
                                             : int(ctx.rng.range(0, 0x10));
        ee.w16(f + 0x3C, u16(s16(idx)));
        const u64 orig = u32(ee.call(0x00248030, {Arg::integer(f)}).v0.lo);
        std::vector<u8> ram(0x1CF3000);  // reaches the test buffer and the 0x1CE3220 table
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::flow_set_1ce3220_c_1(ram, f);
        const u32 row = 0x1CE3220 + 0xF20 * u32(s16(idx));  // the row the store lands in
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r32(row + 0xC), rd32(ByteSpan(ram), row + 0xC), [&] { return "store"; });
    }
}

DIFF_TEST(flow_set_2d5530_1c_1, "fn_00246E90 vs t4r::fight::flow_set_2d5530_1c_1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const int idx = ctx.rng.chance(0.25) ? int(ctx.rng.range(-0x10, 0))
                                             : int(ctx.rng.range(0, 0x10));
        ee.w16(f + 0x3C, u16(s16(idx)));
        const u64 orig = u32(ee.call(0x00246E90, {Arg::integer(f)}).v0.lo);
        std::vector<u8> ram(0x359000);  // reaches both the test buffer and the 0x2D5530 table
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::flow_set_2d5530_1c_1(ram, f);
        const u32 row = 0x2D5530 + 0x54 * u32(s16(idx));  // the row the store lands in
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r32(row + 0x1C), rd32(ByteSpan(ram), row + 0x1C), [&] { return "store"; });
    }
}

DIFF_TEST(flow_addr_320180, "fn_0023F580 vs t4r::fight::flow_addr_320180") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 i = u32(ctx.rng.range(0, 0x60));  // the bound is 0x43
        const u64 orig = ctx.ee.call(0x0023F580, {Arg::integer(i)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_320180(i)), [&] { return "address"; });
    }
}

DIFF_TEST(flow_set_1b348c8_1, "fn_0020D3F8 vs t4r::fight::flow_set_1b348c8_1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1B348C4, u32(ctx.rng.range(0, 2)));
        ee.w32(0x1B348C8, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        std::vector<u8> base(0x1B35000);  // the window reaches the block
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig = u32(ee.call(0x0020D3F8, {}).v0.lo);
        std::vector<u8> ram = base;
        const u32 ours = fight::flow_set_1b348c8_1(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r32(0x1B348C4), rd32(ByteSpan(ram), 0x1B348C4), [&] { return "c4"; });
        ctx.expect_eq(ee.r32(0x1B348C8), rd32(ByteSpan(ram), 0x1B348C8), [&] { return "c8"; });
    }
}

DIFF_TEST(copy_14_10_34_30_set_1c_20_3,
          "fn_00201EF0 vs t4r::fight::copy_14_10_34_30_set_1c_20_3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (const u32 off : {0x10u, 0x14u, 0x18u, 0x1Cu, 0x20u, 0x30u, 0x34u})
            ee.w32(o + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00201EF0, {Arg::integer(o)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::copy_14_10_34_30_set_1c_20_3(ram, o);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        for (const u32 off : {0x10u, 0x18u, 0x1Cu, 0x20u, 0x30u})
            ctx.expect_eq(ee.r32(o + off), rd32(ByteSpan(ram), o + off), [&] { return "word"; });
    }
}

DIFF_TEST(flow_s8_2c0988, "fn_002001A0 vs t4r::fight::flow_s8_2c0988") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = u32(ctx.rng.range(0, 0x80));  // the bound is 0x6F
        ee.w8(0x2C0988 + 2 * n, u8(ctx.rng.range(0, 0xFF)));
        // lb sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x002001A0, {Arg::integer(n)}).v0.lo);
        std::vector<u8> ram(0x2C4000);  // the window reaches the table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_s8_2c0988(ByteSpan(ram), n), [&] { return "value"; });
    }
}

DIFF_TEST(flow_s8_2c0989, "fn_002001C8 vs t4r::fight::flow_s8_2c0989") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = u32(ctx.rng.range(0, 0x80));  // the bound is 0x6F
        ee.w8(0x2C0989 + 2 * n, u8(ctx.rng.range(0, 0xFF)));
        // lb sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x002001C8, {Arg::integer(n)}).v0.lo);
        std::vector<u8> ram(0x2C4000);  // the window reaches the table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_s8_2c0989(ByteSpan(ram), n), [&] { return "value"; });
    }
}

DIFF_TEST(flow_357a54_diff_sh1, "fn_0022C380 vs t4r::fight::flow_357a54_diff_sh1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000 + 2 * u32(ctx.rng.range(0, 0x100));  // outside .text
        ee.w32(0x357A54, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w16(p, u16(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig = u32(ee.call(0x0022C380, {Arg::integer(p)}).v0.lo);
        std::vector<u8> ram = base;
        const u32 ours = fight::flow_357a54_diff_sh1(ram, p);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r16(p), rd16(ByteSpan(ram), p), [&] { return "store"; });
        ctx.expect_eq(ee.r32(0x357A54), rd32(ByteSpan(ram), 0x357A54), [&] { return "counter"; });
    }
}

DIFF_TEST(text_font_desc_copy, "fn_0022C488 vs t4r::fight::text_font_desc_copy") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 8 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 font = u32(ctx.rng.range(0, 8));  // nine descriptors (text.md §4)
        for (u32 k = 0; k < 8; k += 4)
            ee.w32(0x31F1D8 + 8 * font + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w16(dst + 8, u16(ctx.rng.range(0, 0xFFFF)));
        const u64 orig = u32(ee.call(0x0022C488, {Arg::integer(dst), Arg::integer(font)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::text_font_desc_copy(ram, dst, font);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r16(dst + 8), rd16(ByteSpan(ram), dst + 8), [&] { return "font"; });
        for (u32 k = 0; k < 8; k += 4) {
            const u32 addr = dst + 0xC + k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "desc"; });
        }
    }
}

DIFF_TEST(model_record_resolve_ptrs,
          "fn_00245058 vs t4r::fight::model_record_resolve_ptrs") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 r = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (const u32 off : {0x10u, 0x14u, 0x1Cu})
            ee.w32(r + off, u32(ctx.rng.range(0, 0x1000)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig = u32(ee.call(0x00245058, {Arg::integer(r)}).v0.lo);
        std::vector<u8> ram = base;
        const u32 ours = fight::model_record_resolve_ptrs(ram, r);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        for (const u32 off : {0x10u, 0x14u, 0x1Cu})
            ctx.expect_eq(ee.r32(r + off), rd32(ByteSpan(ram), r + off), [&] { return "word"; });
    }
}

DIFF_TEST(record_key_resolve_list, "fn_00244F00 vs t4r::fight::record_key_resolve_list") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 list = 0x5000, table = 0x5100, ents = 0x5200, recs = 0x10000;
        ee.w32(list + 0x30, table);
        const s32 nEnt = ctx.rng.range(0, 6), nRec = ctx.rng.range(0, 8);
        const s32 n = ctx.rng.range(-1, 9);
        ee.w32(table, u32(nEnt));
        for (s32 j = 0; j < nRec; j++) { // records with random keys
            ee.w32(recs + 0x130 * u32(j) + 0x124, u32(s32(s16(ctx.rng.range(-0x8000, 0x7FFF)))));
            ee.w32(recs + 0x130 * u32(j) + 0x128, u32(ctx.rng.range(0, 0xFFFF)));
        }
        for (s32 k = 0; k < nEnt; k++) {
            const u32 key = u32(ctx.rng.range(0, 0xFFFF)) << 16 | u32(ctx.rng.range(0, 0xFFFF));
            ee.w32(ents + 8 * u32(k), key);
            ee.w32(table + 4 + 4 * u32(k), ents + 8 * u32(k));
            if (nRec > 0 && ctx.rng.chance(0.5)) { // plant a record that matches
                const s32 j = ctx.rng.range(0, nRec - 1);
                ee.w32(recs + 0x130 * u32(j) + 0x124, u32(s32(key) >> 16));
                ee.w32(recs + 0x130 * u32(j) + 0x128, key & 0xFFFF);
            }
        }
        std::vector<u8> base(0x11000);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x00244F00,
                                     {Arg::ptr(list), Arg::ptr(recs), Arg::integer(s64(n))});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        const u32 got = fight::record_key_resolve_list(port, list, recs, u32(n));
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got), [&] { return "return"; });
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(rig_block9_bind_records, "fn_00243BE8 vs t4r::fight::rig_block9_bind_records") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rig = 0x5000, block9 = 0x5100, v1 = 0x5200, list = 0x5300, table = 0x5400;
        const u32 ents = 0x5500, recs = 0x10000;
        ee.w32(rig + 0x1CC, block9);
        ee.w32(rig + 0x1D0, recs);
        const bool have_v1 = ctx.rng.chance(0.8);
        ee.w32(rig + 0x1BC, have_v1 ? v1 : 0);
        ee.w32(v1 + 0x1C, list);
        ee.w32(list + 0x30, table);
        const s32 nEnt = ctx.rng.range(0, 6), nRec = ctx.rng.range(0, 8);
        const s32 n = ctx.rng.range(-1, 9);
        ee.w32(block9 + 0x30, u32(n));
        ee.w32(table, u32(nEnt));
        for (s32 j = 0; j < nRec; j++) {
            ee.w32(recs + 0x130 * u32(j) + 0x124, u32(s32(s16(ctx.rng.range(-0x8000, 0x7FFF)))));
            ee.w32(recs + 0x130 * u32(j) + 0x128, u32(ctx.rng.range(0, 0xFFFF)));
        }
        for (s32 k = 0; k < nEnt; k++) {
            const u32 key = u32(ctx.rng.range(0, 0xFFFF)) << 16 | u32(ctx.rng.range(0, 0xFFFF));
            ee.w32(ents + 8 * u32(k), key);
            ee.w32(table + 4 + 4 * u32(k), ents + 8 * u32(k));
            if (nRec > 0 && ctx.rng.chance(0.5)) {
                const s32 j = ctx.rng.range(0, nRec - 1);
                ee.w32(recs + 0x130 * u32(j) + 0x124, u32(s32(key) >> 16));
                ee.w32(recs + 0x130 * u32(j) + 0x128, key & 0xFFFF);
            }
        }
        std::vector<u8> base(0x11000);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x00243BE8, {Arg::ptr(rig)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        const u32 got = fight::rig_block9_bind_records(port, rig);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got), [&] { return "return"; });
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(self_rel_lists_relocate, "fn_0025BEA8 vs t4r::fight::self_rel_lists_relocate") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 delta = 0x1000, base = 0x10000, slot = 0x5000, obj = 0x11000;
        if (!ctx.rng.chance(0.1)) ee.w32(slot, obj - base); // else the empty slot
        for (int head = 0; head < 2; head++) { // chain at obj+0 and obj+4
            const s32 len = ctx.rng.range(0, 3);
            u32 field = obj + 4 * head;
            for (s32 k = 0; k < len; k++) {
                const u32 node = 0x12000 + 0x10 * u32(head * 4 + k);
                ee.w32(field, node - base);
                field = node; // the node's +0 word is the next link
            }
        }
        std::vector<u8> mem(0x13000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0025BEA8, {Arg::ptr(delta), Arg::ptr(base), Arg::ptr(slot)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::self_rel_lists_relocate(port, delta, base, slot);
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(self_rel_relocate_walk, "fn_0025BF40 vs t4r::fight::self_rel_relocate_walk") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 delta = 0x1000, base = 0x10000, slot = 0x5000, obj = 0x11000, str = 0x11400;
        if (!ctx.rng.chance(0.1)) ee.w32(slot, obj - base); // else the empty slot
        for (int head = 0; head < 2; head++) { // the object's own +0 chain
            const s32 len = ctx.rng.range(0, 3);
            u32 field = obj + 4 * head;
            for (s32 k = 0; k < len; k++) {
                const u32 node = 0x12000 + 0x10 * u32(head * 4 + k);
                ee.w32(field, node - base);
                field = node;
            }
        }
        if (ctx.rng.chance(0.8)) ee.w32(obj + 8, str - base); // the callee's slot
        for (int head = 0; head < 2; head++) { // the struct's +0 and +4 chains
            const s32 len = ctx.rng.range(0, 3);
            u32 field = str + 4 * head;
            for (s32 k = 0; k < len; k++) {
                const u32 node = 0x12100 + 0x10 * u32(head * 4 + k);
                ee.w32(field, node - base);
                field = node;
            }
        }
        std::vector<u8> mem(0x13000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0025BF40, {Arg::ptr(delta), Arg::ptr(base), Arg::ptr(slot)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::self_rel_relocate_walk(port, delta, base, slot);
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(self_rel_relocate_pair, "fn_0025BFD0 vs t4r::fight::self_rel_relocate_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 delta = 0x1000, base = 0x10000, hdr = 0x5000;
        const s32 len = ctx.rng.range(0, 3);
        u32 field = 0x11000; // obj1's +0 chain
        for (s32 k = 0; k < len; k++) {
            const u32 node = 0x12000 + 0x10 * u32(k);
            ee.w32(field, node - base);
            field = node;
        }
        const s32 len2 = ctx.rng.range(0, 3);
        field = 0x11400; // obj2's +0 chain
        for (s32 k = 0; k < len2; k++) {
            const u32 node = 0x12100 + 0x10 * u32(k);
            ee.w32(field, node - base);
            field = node;
        }
        if (ctx.rng.chance(0.9)) ee.w32(hdr + 0xC, 0x11000 - base);
        if (ctx.rng.chance(0.9)) ee.w32(hdr + 0x10, 0x11400 - base);
        if (ctx.rng.chance(0.8)) ee.w32(0x11000 + 8, 0x11800 - base); // callee slots
        if (ctx.rng.chance(0.8)) ee.w32(0x11400 + 8, 0x11C00 - base);
        for (const u32 str : {0x11800u, 0x11C00u}) // the structs' +0 and +4 chains
            for (int head = 0; head < 2; head++) {
                const s32 n = ctx.rng.range(0, 3);
                u32 f = str + 4 * head;
                for (s32 k = 0; k < n; k++) {
                    const u32 node = 0x12200 + 0x10 * u32((str - 0x11800) / 0x400 * 4 + head * 4 + k);
                    ee.w32(f, node - base);
                    f = node;
                }
            }
        std::vector<u8> mem(0x14000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0025BFD0, {Arg::ptr(delta), Arg::ptr(base), Arg::ptr(hdr)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::self_rel_relocate_pair(port, delta, base, hdr);
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(self_rel_table_relocate, "fn_00209788 vs t4r::fight::self_rel_table_relocate") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x5000;
        // words to relocate: 0 or small 4-aligned values, so every relocated value and
        // every relocated pointer stays aligned and inside the window
        for (u32 a = 0; a < 0x7000; a += 4)
            if (ctx.rng.chance(0.4)) ee.w32(a, 4 * u32(ctx.rng.range(0, 0x400)));
        const u32 n = u32(ctx.rng.range(0, 4));
        ee.w32(obj + 0x64, n);
        for (u32 i = 0; i < n; i++) {
            const u32 e = obj + 0x78 + 0x10 * i;
            ee.w32(e + 0x0, 4 * u32(ctx.rng.range(0, 0x400))); // r0, untouched
            ee.w32(e + 0x4, u32(ctx.rng.range(0, 4))); // walk count
            ee.w32(e + 0x8, ctx.rng.chance(0.25) ? 0 : 4 * u32(ctx.rng.range(1, 0x400)));
            // relC stays clear of the header/entries (>= 0x200) so a walk can never
            // relocate the count fields and unbound the loops
            ee.w32(e + 0xC, ctx.rng.chance(0.25) ? 0 : 4 * u32(ctx.rng.range(0x80, 0x400)));
        }
        std::vector<u8> mem(0x8000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x00209788, {Arg::ptr(obj)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::self_rel_table_relocate(port, obj);
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(self_rel_table_relocate_once,
          "fn_00209828 vs t4r::fight::self_rel_table_relocate_once") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x5000;
        for (u32 a = 0; a < 0x7000; a += 4)
            if (ctx.rng.chance(0.4)) ee.w32(a, 4 * u32(ctx.rng.range(0, 0x400)));
        const u32 n = u32(ctx.rng.range(0, 4));
        ee.w32(obj + 0x64, n);
        for (u32 i = 0; i < n; i++) {
            const u32 e = obj + 0x78 + 0x10 * i;
            ee.w32(e + 0x0, 4 * u32(ctx.rng.range(0, 0x400)));
            ee.w32(e + 0x4, u32(ctx.rng.range(0, 4)));
            ee.w32(e + 0x8, ctx.rng.chance(0.25) ? 0 : 4 * u32(ctx.rng.range(1, 0x400)));
            ee.w32(e + 0xC, ctx.rng.chance(0.25) ? 0 : 4 * u32(ctx.rng.range(0x80, 0x400)));
        }
        ee.w8(obj + 0x10, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xFF)));
        std::vector<u8> mem(0x8000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig = u32(ee.call(0x00209828, {Arg::ptr(obj)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::self_rel_table_relocate_once(port, obj);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(self_rel_pair_finalize, "fn_0025DAD8 vs t4r::fight::self_rel_pair_finalize") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 cxt = 0x5000, rec = 0x6000, g = 0x7000;
        ee.w32(0x357468, g);
        ee.w32(cxt + 0x3C, u32(ctx.rng.range(0, 5)));
        ee.w32(rec, ctx.rng.chance(0.4) ? 0x3F800000u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w16(rec + 0x18, u16(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xFFFF)));
        // self-relative pair, delta = base = rec: obj1 at rec+0x200, obj2 at rec+0x300
        ee.w32(rec + 0xC, 0x200);
        ee.w32(rec + 0x10, 0x300);
        ee.w32(rec + 0x200, 0x240); // obj1's +0 chain → node at rec+0x240
        ee.w32(rec + 0x240, 0);
        ee.w32(rec + 0x208, 0x280); // obj1's callee slot → struct at rec+0x280
        ee.w32(rec + 0x280, 0);
        ee.w32(rec + 0x284, 0x2C0); // the struct's +4 chain → node at rec+0x2C0
        ee.w32(rec + 0x2C0, 0);
        ee.w32(rec + 0x300, 0); // obj2's +0 chain empty
        ee.w32(rec + 0x308, 0); // obj2's callee slot empty
        std::vector<u8> mem(0x358000); // reaches the global at 0x357468
        ee.read_bytes(0, mem.data(), mem.size());
        const CallResult r = ee.call(0x0025DAD8, {Arg::ptr(cxt), Arg::ptr(rec)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::self_rel_pair_finalize(port, cxt, rec);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(record_block_checked, "fn_00257D48 vs t4r::fight::record_block_checked") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 h = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 i = u32(ctx.rng.range(0, 8));
        ee.w32(h, u32(ctx.rng.range(0, 10)));  // the count
        ee.w32(h + 8 * i + 4, u32(ctx.rng.range(0, 0x1000)));
        const u64 orig = u32(ee.call(0x00257D48, {Arg::integer(i), Arg::integer(h)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::record_block_checked(ByteSpan(ram), i, h),
                      [&] { return "block"; });
    }
}

DIFF_TEST(flow_set_357468_8_flag, "fn_0025DAB0 vs t4r::fight::flow_set_357468_8_flag") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));    // outside .text
        const u32 p = 0x341000 + 4 * u32(ctx.rng.range(0, 0x40));
        const u32 rec = 0x342000;
        ee.w32(0x357468, rec);
        ee.w32(a + 0x3C, u32(ctx.rng.range(0, 6)));
        ee.w32(rec + 8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x0025DAB0, {Arg::integer(a), Arg::integer(p)});
        std::vector<u8> ram(0x359000);  // the window reaches the recorder global
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_357468_8_flag(ram, a, p);
        ctx.sample();
        ctx.expect_eq(ee.r32(rec + 8), rd32(ByteSpan(ram), rec + 8), [&] { return "rec"; });
        ctx.expect_eq(ee.r16(p), rd16(ByteSpan(ram), p), [&] { return "flag0"; });
        ctx.expect_eq(ee.r16(p + 2), rd16(ByteSpan(ram), p + 2), [&] { return "flag2"; });
    }
}

DIFF_TEST(add_scale64_mod, "fn_00268CB0 vs t4r::fight::add_scale64_mod") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 q = 0x340000, p = 0x340010;  // outside .text
        u32 x = u32(ctx.rng.range(0, 0xFFFFFFFF));
        if (ctx.rng.range(0, 3) == 0) x = 0;          // exercise the div-by-zero model
        if (ctx.rng.range(0, 3) == 0) x = 0xFFFFFFFF;  // and the -1 divisor
        ee.w32(q, x);
        ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig = u32(ee.call(0x00268CB0, {Arg::integer(q), Arg::integer(p)}).v0.lo);
        std::vector<u8> ram = base;
        const u32 ours = fight::add_scale64_mod(ram, q, p);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r32(p), rd32(ByteSpan(ram), p), [&] { return "store"; });
    }
}

DIFF_TEST(flow_get_1d42af0_12_gate, "fn_00256D38 vs t4r::fight::flow_get_1d42af0_12_gate") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 0x100));
        ee.w32(0x357BD0, u32(ctx.rng.range(0, 0x40)));  // the gate
        ee.w32(0x1D42AF0 + 12 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1D42AF0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x00256D38, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x1D44000);  // the window reaches the table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1d42af0_12_gate(ByteSpan(ram), i),
                      [&] { return "word"; });
    }
}

DIFF_TEST(slot_107_eq3, "fn_0026D640 vs t4r::fight::slot_107_eq3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2C1148 + 0x54 * 107 + 0x1C, ctx.rng.chance(0.3) ? 3u : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x0026D640, {}).v0.lo);
        std::vector<u8> ram(0x2C4000);  // the window reaches the slot table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::slot_107_eq3(ByteSpan(ram)), [&] { return "flag"; });
    }
}

DIFF_TEST(slots_all_48_zero_1c_in_3_4, "fn_00201BA0 vs t4r::fight::slots_all_48_zero_1c_in_3_4") {
    ctx.iterations = std::min(ctx.iterations, 400);  // each call scans the 120-slot table
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const bool all_pass = ctx.rng.chance(0.3);  // otherwise one random slot fails
        const u32 bad = u32(ctx.rng.range(0, 119));
        for (u32 i = 0; i < 120; i++) {
            const bool pass = !all_pass && i == bad ? ctx.rng.chance(0.5) : true;
            ee.w32(0x2C1148 + 0x54 * i + 0x48, pass ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
            ee.w32(0x2C1148 + 0x54 * i + 0x1C, pass ? u32(ctx.rng.range(3, 4))
                                                    : ctx.rng.chance(0.5) ? 2u
                                                                          : u32(ctx.rng.range(5, 0xFFFFFFFF)));
        }
        const u64 orig = u32(ee.call(0x00201BA0, {}).v0.lo);
        std::vector<u8> ram(0x2C4000);  // the window reaches the slot table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::slots_all_48_zero_1c_in_3_4(ByteSpan(ram)),
                      [&] { return "flag"; });
    }
}

DIFF_TEST(slot_48_zero_1c_in_3_4, "fn_00201B68 vs t4r::fight::slot_48_zero_1c_in_3_4") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 119));  // the slot table has 120 entries
        ee.w32(0x2C1148 + 0x54 * i + 0x48,
               ctx.rng.chance(0.4) ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x2C1148 + 0x54 * i + 0x1C,
               ctx.rng.chance(0.5) ? u32(ctx.rng.range(2, 5)) : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x00201B68, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x2C4000);  // the window reaches the slot table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::slot_48_zero_1c_in_3_4(ByteSpan(ram), i),
                      [&] { return "flag"; });
    }
}

DIFF_TEST(slot_1c_eq3, "fn_00201A88 vs t4r::fight::slot_1c_eq3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 119));  // the slot table has 120 entries
        const u32 v = ctx.rng.chance(0.3) ? 3u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x2C1148 + 0x54 * i + 0x1C, v);
        const u64 orig = u32(ee.call(0x00201A88, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x2C4000);  // the window reaches the slot table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::slot_1c_eq3(ByteSpan(ram), i), [&] { return "flag"; });
    }
}

DIFF_TEST(slot_set_10_30_and_1c_20_3,
          "fn_00201E38 vs t4r::fight::slot_set_10_30_and_1c_20_3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 119));  // the slot table has 120 entries
        const u32 a1 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 a2 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (const u32 off : {0x10u, 0x1Cu, 0x20u, 0x30u})
            ee.w32(0x2C1148 + 0x54 * i + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00201E38, {Arg::integer(i), Arg::integer(a1), Arg::integer(a2)});
        std::vector<u8> ram(0x2C4000);  // the window reaches the slot table
        ee.read_bytes(0, ram.data(), ram.size());
        fight::slot_set_10_30_and_1c_20_3(ram, i, a1, a2);
        ctx.sample();
        for (const u32 off : {0x10u, 0x1Cu, 0x20u, 0x30u}) {
            const u32 addr = 0x2C1148 + 0x54 * i + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(obj_list_find_60_set_58, "fn_0020ABE0 vs t4r::fight::obj_list_find_60_set_58") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000, list = 0x340100, entries = 0x340200;  // outside .text
        const s32 key = ctx.rng.chance(0.15) ? -1 : s32(ctx.rng.range(-3, 4));
        const s32 count = s32(ctx.rng.range(0, 5));
        ee.w32(o + 0x58, u32(key));
        ee.w32(list + 0x50, u32(count));
        ee.w32(list + 0x54, entries);
        for (u32 k = 0; k < 5; k++)
            ee.w32(entries + 0x70 * k + 0x60, u32(ctx.rng.range(-3, 4)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original overwrites o+0x58
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0020ABE0, {Arg::ptr(o), Arg::ptr(list)});
        fight::obj_list_find_60_set_58(ram, o, list);
        ctx.sample();
        ctx.expect_eq(ee.r32(o + 0x58), rd32(ByteSpan(ram), o + 0x58), [&] { return "entry"; });
    }
}

DIFF_TEST(obj_list_set_5d_1d, "fn_0020AAC0 vs t4r::fight::obj_list_set_5d_1d") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x340000;  // outside .text
        const u32 count = u32(ctx.rng.range(0, 4));
        for (u32 k = 0; k < 4; k++) {
            const u32 o = 0x341000 + 0x100 * k, sub = 0x342000 + 0x100 * k, q = 0x343000 + 0x10 * k;
            ee.w32(a + 4 + 8 * k, o);
            ee.w16(a + 4 + 8 * k + 4, u16(ctx.rng.range(-2, 3)));
            ee.w8(o + 0x5D, u8(ctx.rng.range(0, 255)));
            ee.w32(o + 0x58, sub);
            ee.w32(sub + 0x6C, q);
            ee.w8(q + 0x1D, u8(ctx.rng.range(0, 255)));
        }
        ee.w32(a, a + 4 + 8 * count);  // the end pointer
        ee.call(0x0020AAC0, {Arg::ptr(a)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::obj_list_set_5d_1d(ram, a);
        ctx.sample();
        for (u32 k = 0; k < 4; k++) {
            const u32 o = 0x341000 + 0x100 * k, sub = 0x342000 + 0x100 * k, q = 0x343000 + 0x10 * k;
            ctx.expect_eq(ee.r8(o + 0x5D), rd8(ByteSpan(ram), o + 0x5D), [&] { return "5d"; });
            ctx.expect_eq(ee.r8(q + 0x1D), rd8(ByteSpan(ram), q + 0x1D), [&] { return "1d"; });
        }
    }
}

DIFF_TEST(obj_50_bit7_set, "fn_0020E7D8 vs t4r::fight::obj_50_bit7_set") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 on = ctx.rng.range(0, 1) == 0 ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(o + 0x50, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0020E7D8, {Arg::integer(o), Arg::integer(on)});
        std::vector<u8> ram = base;
        fight::obj_50_bit7_set(ram, o, on);
        ctx.sample();
        ctx.expect_eq(ee.r32(o + 0x50), rd32(ByteSpan(ram), o + 0x50), [&] { return "word"; });
    }
}

DIFF_TEST(obj_50_bit11_set, "fn_0020E808 vs t4r::fight::obj_50_bit11_set") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 on = ctx.rng.range(0, 1) == 0 ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(o + 0x50, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0020E808, {Arg::integer(o), Arg::integer(on)});
        std::vector<u8> ram = base;
        fight::obj_50_bit11_set(ram, o, on);
        ctx.sample();
        ctx.expect_eq(ee.r32(o + 0x50), rd32(ByteSpan(ram), o + 0x50), [&] { return "word"; });
    }
}

DIFF_TEST(obj_50_bit1_set, "fn_0020E838 vs t4r::fight::obj_50_bit1_set") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 on = ctx.rng.range(0, 1) == 0 ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(o + 0x50, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0020E838, {Arg::integer(o), Arg::integer(on)});
        std::vector<u8> ram = base;
        fight::obj_50_bit1_set(ram, o, on);
        ctx.sample();
        ctx.expect_eq(ee.r32(o + 0x50), rd32(ByteSpan(ram), o + 0x50), [&] { return "word"; });
    }
}

DIFF_TEST(obj_pair_set_if_11_ge2, "fn_001EE550 vs t4r::fight::obj_pair_set_if_11_ge2") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        ee.w8(o + 0x11, u8(ctx.rng.range(0, 4)));
        const u32 a1 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 a2 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 a3 = u32(ctx.rng.range(0, 3));
        ee.w64(o + 0x30, (u64(u32(ctx.rng.range(0, 0xFFFFFFFF))) << 32) |
                             u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w64(o + 0x38, (u64(u32(ctx.rng.range(0, 0xFFFFFFFF))) << 32) |
                             u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // the callers pass sign-extended u32s via daddu
        ee.call(0x001EE550, {Arg::integer(o), Arg::integer(s64(s32(a1))),
                             Arg::integer(s64(s32(a2))), Arg::integer(a3)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::obj_pair_set_if_11_ge2(ram, o, u64(s64(s32(a1))), u64(s64(s32(a2))), a3);
        ctx.sample();
        ctx.expect_eq(ee.r64(o + 0x30), rd64(ByteSpan(ram), o + 0x30), [&] { return "lo"; });
        ctx.expect_eq(ee.r64(o + 0x38), rd64(ByteSpan(ram), o + 0x38), [&] { return "hi"; });
    }
}

DIFF_TEST(table_7f8_contains_key, "fn_002065B0 vs t4r::fight::table_7f8_contains_key") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 base = 0x340000;  // outside .text
        const u32 n = u32(ctx.rng.range(0, 20));  // entries in the array
        for (u32 k = 0; k < n; ++k)
            ee.w32(base + 8 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(base + 0x7F8, base + 8 * n);  // the end pointer
        const u32 key = ctx.rng.chance(0.5) && n > 0
                            ? ee.r32(base + 8 * u32(ctx.rng.range(0, s32(n) - 1)))
                            : u32(ctx.rng.range(0, 0xFFFFFFFF));
        // the original compares the sign-extending lw against the full 64-bit a1; callers
        // pass sign-extended u32s via daddu
        const u64 orig =
            u32(ee.call(0x002065B0, {Arg::integer(base), Arg::integer(s64(s32(key)))}).v0.lo);
        std::vector<u8> ram(0x359000);  // the window reaches base + 0x7F8
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::table_7f8_contains_key(ByteSpan(ram), base, key)),
                      [&] { return "flag"; });
    }
}

DIFF_TEST(circle_list_add, "fn_00206618 vs t4r::fight::circle_list_add") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x340000;  // outside .text
        const u32 pool[6] = {0x344000, 0x344010, 0x344020, 0x344030, 0x344040, 0x344050};
        const u32 n = u32(ctx.rng.range(0, 4));  // entries already listed
        ee.w32(obj + 0x814, ctx.rng.chance(0.15) ? 255u : n);
        ee.w32(obj + 0x7F8, obj + 8 * n);  // the end pointer
        for (u32 k = 0; k < n; ++k)
            ee.w32(obj + 8 * k, pool[u32(ctx.rng.range(0, 5))]);
        const u32 val = pool[u32(ctx.rng.range(0, 5))];  // often a duplicate
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes the list and +0x54
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x00206618, {Arg::integer(obj), Arg::integer(val)}).v0.lo;
        const u32 ours = fight::circle_list_add(ram, obj, val);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "count"; });
        for (u32 q = 0x340000; q < 0x345000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(circle_list_add_word, "fn_00206688 vs t4r::fight::circle_list_add_word") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x340000;  // outside .text
        const u32 pool[6] = {0x344000, 0x344010, 0x344020, 0x344030, 0x344040, 0x344050};
        const u32 n = u32(ctx.rng.range(0, 4));  // entries already listed
        ee.w32(obj + 0x814, ctx.rng.chance(0.15) ? 255u : n);
        ee.w32(obj + 0x7F8, obj + 8 * n);  // the end pointer
        for (u32 k = 0; k < n; ++k)
            ee.w32(obj + 8 * k, pool[u32(ctx.rng.range(0, 5))]);
        const u32 val = pool[u32(ctx.rng.range(0, 5))];  // often a duplicate
        const u32 word = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes the list and +0x54
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig =
            ee.call(0x00206688, {Arg::integer(obj), Arg::integer(val), Arg::integer(word)}).v0.lo;
        const u32 ours = fight::circle_list_add_word(ram, obj, val, word);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "count"; });
        for (u32 q = 0x340000; q < 0x345000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(scene_add_if_5c_bit, "fn_00194FD8 vs t4r::fight::scene_add_if_5c_bit") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x2C1000 + 8 * u32(ctx.rng.range(0, 4));
        ee.w8(obj + 0x5C, u8(ctx.rng.range(0, 3)) | u8(ctx.rng.chance(0.5) ? 1 : 0));
        const u32 n = u32(ctx.rng.range(0, 3));  // entries already in the 0x2C5600 list
        ee.w32(0x2C5E14, n);
        ee.w32(0x2C5DF8, 0x2C5600 + 8 * n);
        for (u32 k = 0; k < n; ++k)
            ee.w32(0x2C5600 + 8 * k, ctx.rng.chance(0.4) ? obj : 0x2C2000u + 8 * k);
        std::vector<u8> ram(0x2C6000);  // snapshot before: the original writes the list and +0x54
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x00194FD8, {Arg::integer(obj)}).v0.lo;
        const u32 ours = fight::scene_add_if_5c_bit(ram, obj);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "result"; });
        for (u32 q = 0x2C1000; q < 0x2C6000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(scene_add_if_5c_bit_word,
          "fn_001950F8 vs t4r::fight::scene_add_if_5c_bit_word") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x2C1000 + 8 * u32(ctx.rng.range(0, 4));
        const u32 cx = 0x2C1800;  // the query context
        ee.w8(obj + 0x5C, u8(ctx.rng.range(0, 3)) | u8(ctx.rng.chance(0.5) ? 1 : 0));
        ee.w32(cx + 0x48, u32(ctx.rng.range(0, 0xFFFFFFFF)));  // the context word
        const u32 n = u32(ctx.rng.range(0, 3));  // entries already in the 0x2C5600 list
        ee.w32(0x2C5E14, n);
        ee.w32(0x2C5DF8, 0x2C5600 + 8 * n);
        for (u32 k = 0; k < n; ++k)
            ee.w32(0x2C5600 + 8 * k, ctx.rng.chance(0.4) ? obj : 0x2C2000u + 8 * k);
        std::vector<u8> ram(0x2C6000);  // snapshot before: the original writes the list and +0x54
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x001950F8, {Arg::integer(obj), Arg::integer(cx)}).v0.lo;
        const u32 ours = fight::scene_add_if_5c_bit_word(ram, obj, cx);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "result"; });
        for (u32 q = 0x2C1000; q < 0x2C6000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(copy_38_3c_from_14c_swap,
          "fn_002184E8 vs t4r::fight::copy_38_3c_from_14c_swap") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000, f1 = 0x341000, f2 = 0x342000;  // outside .text
        ee.w16(f1 + 0x3C, u16(ctx.rng.range(0, 3)));
        ee.w16(f1 + 0x14C, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w16(f2 + 0x14C, u16(ctx.rng.range(0, 0xFFFF)));
        const u64 orig = u32(ee.call(0x002184E8, {Arg::ptr(o), Arg::ptr(f1), Arg::ptr(f2)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const s32 ours = fight::copy_38_3c_from_14c_swap(ram, o, f1, f2);
        ctx.sample();
        ctx.expect_eq(orig, u32(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r32(o + 0x3C), rd32(ByteSpan(ram), o + 0x3C), [&] { return "hi"; });
    }
}

DIFF_TEST(obj_50_bit8_set_f2, "fn_0020E868 vs t4r::fight::obj_50_bit8_set_f2") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        const u32 on = ctx.rng.range(0, 1) == 0 ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 f12 = u32(ctx.rng.range(0x30000000, 0x42000000));
        const u32 f13 = u32(ctx.rng.range(0x30000000, 0x42000000));
        ee.w32(o + 0x50, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0020E868,
                {Arg::ptr(o), Arg::integer(on), Arg::fbits(f12), Arg::fbits(f13)});
        std::vector<u8> ram = base;
        fight::obj_50_bit8_set_f2(ram, o, on, f12, f13);
        ctx.sample();
        for (const u32 off : {0x50u, 0x54u, 0x58u}) {
            const u32 addr = o + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(obj_50_bit9_set_f2, "fn_0020E8A0 vs t4r::fight::obj_50_bit9_set_f2") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        const u32 on = ctx.rng.range(0, 1) == 0 ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 f12 = u32(ctx.rng.range(0x30000000, 0x42000000));
        const u32 f13 = u32(ctx.rng.range(0x30000000, 0x42000000));
        ee.w32(o + 0x50, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0020E8A0,
                {Arg::ptr(o), Arg::integer(on), Arg::fbits(f12), Arg::fbits(f13)});
        std::vector<u8> ram = base;
        fight::obj_50_bit9_set_f2(ram, o, on, f12, f13);
        ctx.sample();
        for (const u32 off : {0x50u, 0x5Cu, 0x60u}) {
            const u32 addr = o + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(obj_50_bit5_set_f2, "fn_0020E918 vs t4r::fight::obj_50_bit5_set_f2") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        const u32 on = ctx.rng.range(0, 1) == 0 ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 f12 = u32(ctx.rng.range(0x30000000, 0x42000000));
        const u32 f13 = u32(ctx.rng.range(0x30000000, 0x42000000));
        ee.w32(o + 0x50, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0020E918,
                {Arg::ptr(o), Arg::integer(on), Arg::fbits(f12), Arg::fbits(f13)});
        std::vector<u8> ram = base;
        fight::obj_50_bit5_set_f2(ram, o, on, f12, f13);
        ctx.sample();
        for (const u32 off : {0x50u, 0x74u, 0x78u}) {
            const u32 addr = o + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(obj_50_bit4_set_f4, "fn_0020E8D8 vs t4r::fight::obj_50_bit4_set_f4") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        const u32 on = ctx.rng.range(0, 1) == 0 ? 0u : u32(ctx.rng.range(0, 0xFFFFFFFF));
        u32 f[4];
        for (u32 k = 0; k < 4; k++) f[k] = u32(ctx.rng.range(0x30000000, 0x42000000));
        ee.w32(o + 0x50, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x0020E8D8, {Arg::ptr(o), Arg::integer(on), Arg::fbits(f[0]), Arg::fbits(f[1]),
                             Arg::fbits(f[2]), Arg::fbits(f[3])});
        std::vector<u8> ram = base;
        fight::obj_50_bit4_set_f4(ram, o, on, f[0], f[1], f[2], f[3]);
        ctx.sample();
        for (const u32 off : {0x50u, 0x64u, 0x68u, 0x6Cu, 0x70u}) {
            const u32 addr = o + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(obj_clear_32_at_840, "fn_0023A2A8 vs t4r::fight::obj_clear_32_at_840") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000, ptr = 0x341000, base = 0x342000;  // outside .text
        ee.w32(o + 0x34, ptr);
        ee.w32(ptr + 0x14, base);
        for (u32 k = 0x800; k < 0x880; k++)
            ee.w8(base + k, u8(ctx.rng.range(1, 0xFF)));
        ee.call(0x0023A2A8, {Arg::ptr(o)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::obj_clear_32_at_840(ram, o);
        ctx.sample();
        for (u32 k = 0x800; k < 0x880; k++) {
            const u32 addr = base + k;
            ctx.expect_eq(ee.r8(addr), rd8(ByteSpan(ram), addr), [&] { return "byte"; });
        }
    }
}

DIFF_TEST(flow_ring_357dc0_pair, "fn_0019B030 vs t4r::fight::flow_ring_357dc0_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const s32 i = ctx.rng.chance(0.3) ? s32(ctx.rng.range(-40, 40))
                                          : s32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 x = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 y = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x3577B8, u32(i));
        std::vector<u8> ram(0x359000);  // snapshot before: the port reads what the original writes
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0019B030, {Arg::integer(x), Arg::integer(y)});
        fight::flow_ring_357dc0_pair(ram, x, y);
        ctx.sample();
        const u32 slot = 0x357DC0 + 4 * u32(i % 31);
        ctx.expect_eq(ee.r32(0x3577B8), rd32(ByteSpan(ram), 0x3577B8), [&] { return "count"; });
        ctx.expect_eq(ee.r32(slot + 0x1CC), rd32(ByteSpan(ram), slot + 0x1CC), [&] { return "x"; });
        ctx.expect_eq(ee.r32(slot + 0x248), rd32(ByteSpan(ram), slot + 0x248), [&] { return "y"; });
    }
}

DIFF_TEST(ceil_log2_u32, "fn_001EEF98 vs t4r::fight::ceil_log2_u32") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    static constexpr u32 kEdges[] = {0, 1, 2, 3, 0x7FFFFFFF, 0x80000000, 0x80000001, 0xFFFFFFFF};
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = it < 8                       ? kEdges[it]
                      : ctx.rng.range(0, 3) == 0   ? u32(1) << ctx.rng.range(0, 31)
                                                   : u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u64 orig = u32(ee.call(0x001EEF98, {Arg::integer(a)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::ceil_log2_u32(a)), [&] { return "log2"; });
    }
}

DIFF_TEST(text_glyph_y_offset, "fn_0022C280 vs t4r::fight::text_glyph_y_offset") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 desc = 0x340000, table = 0x341000;  // outside .text
        ee.w32(desc, ctx.rng.chance(0.15) ? 0u : table);
        for (int k = 0; k < 0x200; k += 4)
            ee.w32(table + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 code =
            ctx.rng.chance(0.25) ? 0x100u + u32(ctx.rng.range(0, 0xFF00)) : u32(ctx.rng.range(0, 0xFF));
        const u64 orig =
            u32(ee.call(0x0022C280, {Arg::ptr(desc), Arg::integer(code)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::text_glyph_y_offset(ByteSpan(ram), desc, code))),
                      [&] { return "offset"; });
    }
}

DIFF_TEST(byte_class_31faa0, "fn_002349D8 vs t4r::fight::byte_class_31faa0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        ee.w8(o, u8(ctx.rng.range(0, 0xFF)));
        const u64 orig = u32(ee.call(0x002349D8, {Arg::ptr(o)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::byte_class_31faa0(ByteSpan(ram), o))),
                      [&] { return "class"; });
    }
}

DIFF_TEST(flow_text_count_stats, "fn_00235218 vs t4r::fight::flow_text_count_stats") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 str = 0x340000, o3 = 0x341000, o5 = 0x341004, o4 = 0x341008;  // outside .text
        for (u32 a = 0x30F9D0; a < 0x30FA50; a += 4)  // the lead-byte table, dirty
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 len = u32(r.range(1, 40));
        for (u32 k = 0; k < len; k++) ee.w8(str + k, u8(r.range(0, 0xFF)));
        ee.w8(str + len, 0);  // two stops: one of them always lands on a classified byte
        ee.w8(str + len + 1, 0);
        for (u32 o : {o3, o5, o4}) ee.w32(o, u32(r.range(0, 0xFFFFFFFF)));  // dirty outputs
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig =
            ee.call(0x00235218, {Arg::ptr(o3), Arg::ptr(o5), Arg::ptr(o4), Arg::ptr(str)});
        const u32 ours = fight::flow_text_count_stats(ram, o3, o5, o4, str);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
        for (u32 o : {o3, o5, o4})
            ctx.expect_eq(ee.r32(o), rd32(ByteSpan(ram), o), [&] { return "out @" + hex32(o); });
    }
}

DIFF_TEST(fighter_bone_code, "fn_00225530 vs t4r::fight::fighter_bone_code") {
    ctx.iterations = std::min(ctx.iterations, 300);  // the big snapshot window is slow
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x340000;  // outside .text
        ee.w32(0x356C08, r.chance(0.3) ? u32(r.range(0, 1)) : u32(r.range(0, 4)));
        ee.w32(f + 0x44, r.chance(0.5) ? u32(r.range(-5, 0x16)) : u32(r.range(0x17, 0x40)));
        ee.w32(f + 0x4C, r.chance(0.4) ? 0u : (r.chance(0.4) ? 6u : u32(r.range(0, 0xFFFF))));
        ee.w32(f + 0xF08, 0x345000);
        ee.w32(0x345000 + 0x170, r.chance(0.4) ? 0x63u : u32(r.range(0, 0xFFFF)));
        ee.w32(f + 0x3C, u32(r.range(0, 0xFFFF)));  // the side halfword
        const u32 bone = u32(r.range(0, 0x10));
        for (u32 s = 0; s < 2; s++)  // both sides' bone tables
            for (u32 k = 0; k < 0x20; k++)
                ee.w32(0x1CE6DA0u + 0x54 * s + 12 * k, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x1CF0000);  // covers the bone tables at 0x1CE6DA0
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x00225530, {Arg::ptr(f), Arg::ptr(bone)});
        const u32 ours = fight::fighter_bone_code(ram, f, bone);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
    }
}

DIFF_TEST(grid_cell_test, "fn_00193F50 vs t4r::fight::grid_cell_test") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 p = 0x340000, grid = 0x340100, centre = 0x340200, rho = 0x340300;  // .text-free
        auto flt = [&](double lo, double hi) {
            return ee::from_int(r.range(int(lo * 64), int(hi * 64))) ^
                   (r.chance(0.5) ? 0u : 0x80000000u);  // signed, quarter-unit steps
        };
        ee.w32(p, flt(-8, 8));
        ee.w32(p + 8, flt(-8, 8));
        ee.w32(centre, flt(-8, 8));
        ee.w32(centre + 8, flt(-8, 8));
        ee.w32(grid + 0x20, ee::from_int(r.range(1, 12)));  // side 1..12
        ee.w32(rho, r.chance(0.15) ? 0u : flt(0, 6));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig =
            ee.call(0x00193F50, {Arg::ptr(p), Arg::ptr(grid), Arg::ptr(centre), Arg::ptr(rho)});
        const u32 ours = fight::grid_cell_test(ram, p, grid, centre, rho);
        ctx.sample();
        ctx.expect_eq(u64(u32(orig.v0.lo)), u64(ours), [&] { return "v0"; });
    }
}

DIFF_TEST(text_copy_lead_run, "fn_00234A90 vs t4r::fight::text_copy_lead_run") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000, src = 0x341000; // both outside .text
        for (u32 k = 0; k < 48; k++) { // the run: a third stoppers, a third lead bytes
            const s32 pick = ctx.rng.range(0, 2);
            ee.w8(src + k, u8(pick == 0 ? ctx.rng.range(0, 5)
                                        : pick == 1 ? ctx.rng.range(0x80, 0xFF)
                                                    : ctx.rng.range(0x20, 0x7E)));
        }
        const u32 stops[] = {0, 3, 5, 0xA, 0x17}; // the class-non-zero bytes
        ee.w8(src + u32(ctx.rng.range(0, 20)), u8(stops[u32(ctx.rng.range(0, 4))]));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x00234A90,
                                     {Arg::integer(0), Arg::ptr(dst), Arg::ptr(src)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        const u32 got = fight::text_copy_lead_run(port, dst, src);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got), [&] { return "return"; });
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(rec_is_42eq4_or_40eq120004,
          "fn_00248098 vs t4r::fight::rec_is_42eq4_or_40eq120004") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        ee.w32(o + 0x40, ctx.rng.chance(0.3) ? 0x120004u : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // +0x42 is the high half of +0x40: written after it, so the u32 keeps the low half
        ee.w16(o + 0x42, ctx.rng.chance(0.3) ? 4u : u16(ctx.rng.range(0, 0xFFFF)));
        const u64 orig = u32(ee.call(0x00248098, {Arg::ptr(o)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::rec_is_42eq4_or_40eq120004(ByteSpan(ram), o)),
                      [&] { return "flag"; });
    }
}

DIFF_TEST(obj_diff_33c_348_to_680, "fn_001B0D10 vs t4r::fight::obj_diff_33c_348_to_680") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text
        for (u32 k = 0x33C; k <= 0x688; k += 4)
            ee.w32(o + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001B0D10, {Arg::ptr(o)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::obj_diff_33c_348_to_680(ram, o);
        ctx.sample();
        for (u32 i = 0; i < 3; ++i) {
            const u32 addr = o + 0x680 + 4 * i;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(magic_tim2_clt2, "fn_001EE290 vs t4r::fight::magic_tim2_clt2") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000;  // outside .text
        const u32 w = ctx.rng.range(0, 2) == 0   ? 0x324D4954u
                      : ctx.rng.range(0, 1) == 0 ? 0x32544C43u
                                                 : u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(p, w);
        const u64 orig = u32(ee.call(0x001EE290, {Arg::ptr(p)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::magic_tim2_clt2(ByteSpan(ram), p))),
                      [&] { return "magic"; });
    }
}

DIFF_TEST(flow_clear_392730_heads, "fn_001EFCE8 vs t4r::fight::flow_clear_392730_heads") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 i = 0; i < 16; i++)
            ee.w32(0x392730 + 0x74 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001EFCE8, {});
        std::vector<u8> ram(0x3A0000);  // the window reaches 0x392730 + 15*0x74
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_392730_heads(ram);
        ctx.sample();
        for (u32 i = 0; i < 16; i++) {
            const u32 addr = 0x392730 + 0x74 * i;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(flow_dec_357978_if_p2_pad,
          "fn_002075F8 vs t4r::fight::flow_dec_357978_if_p2_pad") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w16(0x357978, u16(ctx.rng.range(0, 3)));
        ee.w32(0x357D8C, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the port reads what the original writes
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x002075F8, {});
        fight::flow_dec_357978_if_p2_pad(ram);
        ctx.sample();
        ctx.expect_eq(ee.r16(0x357978), rd16(ByteSpan(ram), 0x357978), [&] { return "count"; });
    }
}

DIFF_TEST(flow_set_357978_36_207550,
          "fn_00207550 vs t4r::fight::flow_set_357978_36_207550") {
    ctx.iterations = std::min(ctx.iterations, 200); // the window reaches 0x1B22000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a0 = 0x340000, a1 = 0x341000; // outside .text, 16-byte aligned
        for (u32 k = 0; k < 16; k += 4)
            ee.w32(a0 + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 3; k++)
            ee.w8(a1 + k, u8(ctx.rng.range(0, 255)));
        // The block's 4th word is the stack word at sp+0xC (dead data); zero it so the
        // original reads the same 0 the port writes.
        ee.w32(Ee::kStackTop - 0x10 + 0xC, 0);
        std::vector<u8> base(0x1B22000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x00207550, {Arg::ptr(a0), Arg::ptr(a1)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::flow_set_357978_36_207550(port, a0, a1);
        for (u32 i = 0; i < base.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000)
                continue; // the interpreter stack the original writes its frame on
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(arr20_clear_10, "fn_0020CBB0 vs t4r::fight::arr20_clear_10") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rec = 0x340000, base = 0x341000;  // outside .text
        const s32 n = s32(ctx.rng.range(-2, 10));
        ee.w32(rec, base);
        ee.w32(rec + 4, u32(n));
        for (u32 k = 0; k < 0x200; k += 4)
            ee.w32(base + k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x0020CBB0, {Arg::ptr(rec)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::arr20_clear_10(ram, rec);
        ctx.sample();
        for (u32 k = 0; k < 0x200; k += 4) {
            const u32 addr = base + k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(obj_addr_walk_if_6_gt_i, "fn_001EE2D0 vs t4r::fight::obj_addr_walk_if_6_gt_i") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        ee.w16(o + 6, u16(ctx.rng.range(0, 8)));
        ee.w8(o + 5, u8(ctx.rng.range(0, 2)));
        // The walk follows the words it reads, so keep them small multiples of 4 (aligned lw).
        for (u32 a = 0x33FF80; a < 0x342000; a += 4)
            ee.w32(a, 4 * u32(ctx.rng.range(0, 0x40)));
        const s32 i = ctx.rng.range(-2, 8);
        const u64 orig = u32(ee.call(0x001EE2D0, {Arg::integer(o), Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::obj_addr_walk_if_6_gt_i(ByteSpan(ram), o, u32(i)),
                      [&] { return "address"; });
    }
}

DIFF_TEST(obj_addr_sum_if_11_gt_i, "fn_001EE460 vs t4r::fight::obj_addr_sum_if_11_gt_i") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        ee.w8(o + 0x11, u8(ctx.rng.range(0, 6)));
        ee.w16(o + 0xC, u16(ctx.rng.range(0, 0x1000)));
        for (u32 k = 0; k < 8; k++) ee.w32(o + 0x40 + 4 * k, u32(ctx.rng.range(0, 0x10000)));
        const s32 i = ctx.rng.range(-2, 6);
        // s64 keeps a negative i sign-extended, as a 32-bit caller would leave it; the original's
        // blez reads the whole 64-bit register.
        const u64 orig = u32(ee.call(0x001EE460, {Arg::integer(o), Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::obj_addr_sum_if_11_gt_i(ByteSpan(ram), o, u32(i)),
                      [&] { return "address"; });
    }
}

DIFF_TEST(obj_addr_if_4_set, "fn_001EE4C8 vs t4r::fight::obj_addr_if_4_set") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        ee.w32(o + 4, ctx.rng.chance(0.25) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.w16(o + 0xC, u16(ctx.rng.range(0, 0xFFFF)));
        ee.w32(o + 8, u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001EE4C8, {Arg::integer(o)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::obj_addr_if_4_set(ByteSpan(ram), o), [&] { return "address"; });
    }
}

DIFF_TEST(obj_word_by_index_or_8, "fn_001EE4F0 vs t4r::fight::obj_word_by_index_or_8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 i = u32(ctx.rng.range(0, 8));
        ee.w8(o + 0x11, ctx.rng.chance(0.5) ? 1 : u8(ctx.rng.range(0, 0xFF)));
        ee.w32(o + 8, u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        ee.w32(o + 4 * i + 0x40,
               u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001EE4F0, {Arg::integer(o), Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::obj_word_by_index_or_8(ByteSpan(ram), o, i),
                      [&] { return "word"; });
    }
}

DIFF_TEST(copy_e00_to_538, "fn_001BF2F0 vs t4r::fight::copy_e00_to_538") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (const u32 off : {0xE00u, 0xE04u, 0xE08u, 0x538u, 0x53Cu, 0x540u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001BF2F0, {Arg::integer(f)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::copy_e00_to_538(ram, f);
        ctx.sample();
        for (const u32 off : {0x538u, 0x53Cu, 0x540u})
            ctx.expect_eq(ee.r32(f + off), rd32(ByteSpan(ram), f + off), [&] { return "float"; });
    }
}

DIFF_TEST(copy_e00_to_4b4_points, "fn_001BF2A8 vs t4r::fight::copy_e00_to_4b4_points") {
    ctx.iterations = std::min(ctx.iterations, 2000);  // the window reaches 0x35784C
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (const u32 off : {0xE00u, 0xE04u, 0xE08u, 0x534u})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 8; k++)
            for (u32 j = 0; j < 4; j++)
                ee.w32(f + 0x4B4 + 0x10 * k + 4 * j, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x35784C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001BF2A8, {Arg::integer(f)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::copy_e00_to_4b4_points(ram, f);
        ctx.sample();
        for (u32 k = 0; k < 8; k++)  // +0xC catches writes past each point's three floats
            for (u32 j = 0; j < 4; j++) {
                const u32 addr = f + 0x4B4 + 0x10 * k + 4 * j;
                ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "point"; });
            }
        for (const u32 addr : {f + 0x534u, 0x35784Cu})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(fighter_reset_e00_copies,
          "fn_00199D88 vs t4r::fight::fighter_reset_e00_copies") {
    ctx.iterations = std::min(ctx.iterations, 2000);  // the window reaches 0x35784C
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // 4-aligned: lq/sq truncate
        for (u32 off = 0x4B0; off < 0x700; off += 4)
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (const u32 off : {0xE00u, 0xE04u, 0xE08u, 0xE0Cu})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x35784C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00199D88, {Arg::integer(f)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_reset_e00_copies(ram, f);
        ctx.sample();
        for (u32 off = 0x4B0; off < 0x700; off += 4) {
            const u32 addr = f + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
        for (const u32 addr : {f + 0xE00u, f + 0xE04u, f + 0xE08u, f + 0xE0Cu, 0x35784Cu})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(fighter_copy_e00_630_pos_674,
          "fn_001B0CB0 vs t4r::fight::fighter_copy_e00_630_pos_674") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (u32 k = 0; k < 4; ++k) {
            ee.w32(((f + 0xE00) & ~15u) + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(((f + 0x630) & ~15u) + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        for (const u32 off : {0x0u, 0x4u, 0x8u, 0x674u, 0x678u, 0x67Cu})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001B0CB0, {Arg::integer(f)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::fighter_copy_e00_630_pos_674(ram, f);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = ((f + 0x630) & ~15u) + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "quad"; });
        }
        for (const u32 off : {0x674u, 0x678u, 0x67Cu})
            ctx.expect_eq(ee.r32(f + off), rd32(ByteSpan(ram), f + off), [&] { return "float"; });
    }
}

DIFF_TEST(fighter_pos_delta_640, "fn_001B0CD8 vs t4r::fight::fighter_pos_delta_640") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        for (u32 k = 0; k < 4; ++k) {  // finite magnitudes: VU0 and the FPU agree on these
            ee.w32(((f + 0xE00) & ~15u) + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
            ee.w32(((f + 0x630) & ~15u) + 4 * k, u32(ctx.rng.range(0x30000000, 0x42000000)));
        }
        for (const u32 off : {0x0u, 0x4u, 0x8u, 0x674u, 0x678u, 0x67Cu})
            ee.w32(f + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the port reads what the original writes
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001B0CD8, {Arg::integer(f)});
        fight::fighter_pos_delta_640(ram, f);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = ((f + 0x640) & ~15u) + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "delta"; });
        }
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = ((f + 0x630) & ~15u) + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "copy"; });
        }
        for (const u32 off : {0x674u, 0x678u, 0x67Cu})
            ctx.expect_eq(ee.r32(f + off), rd32(ByteSpan(ram), f + off), [&] { return "float"; });
    }
}

DIFF_TEST(scene_transform_addr, "fn_00253FD0 vs t4r::fight::scene_transform_addr") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 side = u32(ctx.rng.range(0, 1));
        const u32 f = 0x341000 + 0x1000 * side;  // the fighter, outside .text
        ee.w32(0x2A9420 + 4 * side, f);
        ee.w32(f + 0xF10, 0x345000);
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00253FD0, {Arg::integer(side)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::scene_transform_addr(ByteSpan(ram), side),
                      [&] { return "address"; });
    }
}

DIFF_TEST(flow_get_1d40e80, "fn_00251088 vs t4r::fight::flow_get_1d40e80") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 5));  // i ≥ 3 wraps to slot 0
        for (u32 k = 0; k < 4; ++k)
            ee.w32(0x1D40E80 + 4 * k, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                         (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00251088, {Arg::integer(i)}).v0.lo);
        std::vector<u8> ram(0x1D42000);  // the window reaches the table
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1d40e80(ByteSpan(ram), i), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_1d40e80_if_lt, "fn_002510A8 vs t4r::fight::flow_set_1d40e80_if_lt") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 5));  // i ≥ 3 wraps to slot 0
        u32 p;
        switch (ctx.rng.range(0, 3)) {
        case 0: p = u32(ctx.rng.range(0, 0xFFFFFFFF)); break;
        case 1: {  // right at one of the three uncached bases, ± small
            static constexpr u32 kBase[3] = {0x21CF6E80u, 0x21D00E80u, 0x21D40E80u};
            p = kBase[u32(ctx.rng.range(0, 2))] + u32(ctx.rng.range(-8, 8));
            break;
        }
        default: p = u32(ctx.rng.range(0x300000, 0x1E00000)); break;  // plain cached pointers
        }
        for (u32 k = 0; k < 4; ++k) ee.w32(0x1D40E80 + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x1D41000);  // the store lands at 0x1D40E80 + 4·i (mirror-mapped)
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x002510A8, {Arg::integer(p), Arg::integer(i)});
        fight::flow_set_1d40e80_if_lt(ram, p, i);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k)
            ctx.expect_eq(ee.r32(0x1D40E80 + 4 * k), rd32(ByteSpan(ram), 0x1D40E80 + 4 * k),
                          [&] { return "word @" + hex32(0x1D40E80 + 4 * k); });
    }
}

DIFF_TEST(quad40_set_word1_f, "fn_00249E08 vs t4r::fight::quad40_set_word1_f") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000 + 4 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 f = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (u32 k = 0; k < 4; ++k)
            ee.w32(((p + 0x40) & ~15u) + 4 * k, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00249E08, {Arg::integer(p), Arg::fbits(f)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::quad40_set_word1_f(ram, p, f);
        ctx.sample();
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = ((p + 0x40) & ~15u) + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(flow_addr_31d1e4, "fn_00226E10 vs t4r::fight::flow_addr_31d1e4") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 i = u32(ctx.rng.range(0, 0x400));
        const u32 j = u32(ctx.rng.range(0, 2));
        const u64 orig = ctx.ee.call(0x00226E10, {Arg::integer(i), Arg::integer(j)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_31d1e4(i, j)), [&] { return "address"; });
    }
}

DIFF_TEST(flow_copy16_by_3c, "fn_0021D770 vs t4r::fight::flow_copy16_by_3c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x1000 + 16 * u32(ctx.rng.range(0, 0x1000));
        const u32 dst = 0x340000 + 16 * u32(ctx.rng.range(0, 0x100));  // outside .text
        const u32 obj = 0x348000 + 4 * u32(ctx.rng.range(0, 0x100));
        const s32 idx = s32(ctx.rng.range(-8, 8));
        ee.w16(obj + 0x3C, u16(s16(idx)));
        const u32 src = table + u32(16 * idx) + 0x10;
        for (u32 k = 0; k < 16; ++k)
            ee.w8(src + k, u8(ctx.rng.range(0, 0xFF)));
        ee.call(0x0021D770,
                {Arg::integer(table), Arg::integer(dst), Arg::integer(obj)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_copy16_by_3c(ram, dst, table, obj);
        ctx.sample();
        for (u32 k = 0; k < 16; ++k) {
            const u32 addr = dst + k;
            ctx.expect_eq(ee.r8(addr), rd8(ByteSpan(ram), addr), [&] { return "byte"; });
        }
    }
}

DIFF_TEST(flow_f32_by_3c, "fn_0021D850 vs t4r::fight::flow_f32_by_3c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 obj = 0x340000 + 4 * u32(ctx.rng.range(0, 0x1000));  // outside .text
        const s32 idx = s32(ctx.rng.range(-8, 8));
        ee.w16(obj + 0x3C, u16(s16(idx)));
        const u32 addr = table + u32(4 * idx) + 0x30;
        ee.w32(addr, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ee.call(0x0021D850, {Arg::integer(table), Arg::integer(obj)}).f0;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_f32_by_3c(ByteSpan(ram), table, obj), [&] { return "bits"; });
    }
}

DIFF_TEST(flow_copy_1cc98d0, "fn_00217038 vs t4r::fight::flow_copy_1cc98d0") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 16 * u32(ctx.rng.range(0, 0x100));
        for (u32 k = 0; k < 16; ++k)
            ee.w8(0x1CC98D0 + k, u8(ctx.rng.range(0, 0xFF)));
        ee.call(0x00217038, {Arg::integer(p)});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_copy_1cc98d0(ram, p);
        ctx.sample();
        for (u32 k = 0; k < 16; ++k) {
            const u32 addr = p + k;
            ctx.expect_eq(ee.r8(addr), rd8(ByteSpan(ram), addr), [&] { return "byte"; });
        }
    }
}

DIFF_TEST(flow_copy_1cc98c0, "fn_00217020 vs t4r::fight::flow_copy_1cc98c0") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 16 * u32(ctx.rng.range(0, 0x100));
        for (u32 k = 0; k < 16; ++k)
            ee.w8(0x1CC98C0 + k, u8(ctx.rng.range(0, 0xFF)));
        ee.call(0x00217020, {Arg::integer(p)});
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_copy_1cc98c0(ram, p);
        ctx.sample();
        for (u32 k = 0; k < 16; ++k) {
            const u32 addr = p + k;
            ctx.expect_eq(ee.r8(addr), rd8(ByteSpan(ram), addr), [&] { return "byte"; });
        }
    }
}

DIFF_TEST(flow_player_file, "fn_001E5070 vs t4r::fight::flow_player_file") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = u32(ctx.rng.range(0, 3));
        ee.w32(0x3578A0 + 4 * n, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                 (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001E5070, {Arg::integer(n)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_player_file(ByteSpan(ram), n), [&] { return "file"; });
    }
}

DIFF_TEST(flow_clear_2b61ec_pair, "fn_001D3F10 vs t4r::fight::flow_clear_2b61ec_pair") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x2B6200
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2B61EC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x2B61F4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001D3F10, {});
        const u64 orig_a = ee.r32(0x2B61EC);
        const u64 orig_b = ee.r32(0x2B61F4);
        std::vector<u8> ram(0x2B6200);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_2b61ec_pair(ram);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x2B61EC), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x2B61F4), [&] { return "b"; });
    }
}

DIFF_TEST(flow_clear_3577fc_quad, "fn_001B4108 vs t4r::fight::flow_clear_3577fc_quad") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 off = 0; off < 0x10; off += 4)
            ee.w32(0x3577FC + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001B4108, {});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_3577fc_quad(ram);
        ctx.sample();
        for (u32 off = 0; off < 0x10; off += 4) {
            const u32 addr = 0x3577FC + off;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        }
    }
}

DIFF_TEST(store_u16_flag_u8, "fn_0019BEB8 vs t4r::fight::store_u16_flag_u8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 v = u32(ctx.rng.range(0, 0xFFFF));
        const u32 w = u32(ctx.rng.range(0, 0xFF));
        ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ctx.ee.call(0x0019BEB8, {Arg::integer(p), Arg::integer(v), Arg::integer(w)}).v0.lo;
        const u64 orig_word = ee.r32(p);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::store_u16_flag_u8(ram, p, v, w);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), p), [&] { return "record"; });
    }
}

DIFF_TEST(flow_request_mode_sub, "fn_00197888 vs t4r::fight::flow_request_mode_sub") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 mode = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 sub = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x357D3C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x357D48, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00197888, {Arg::integer(mode), Arg::integer(sub)});
        const u64 orig_mode = ee.r32(0x357D3C);
        const u64 orig_sub = ee.r32(0x357D48);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_request_mode_sub(ram, mode, sub);
        ctx.sample();
        ctx.expect_eq(orig_mode, rd32(ByteSpan(ram), 0x357D3C), [&] { return "mode"; });
        ctx.expect_eq(orig_sub, rd32(ByteSpan(ram), 0x357D48), [&] { return "sub"; });
    }
}

DIFF_TEST(sdk_rand_lcg_seed, "fn_002A2528 vs t4r::sdk::rand_lcg_seed") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        u32 block = 0x3048A8 + 4 * u32(ctx.rng.range(0, 0x100));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        if (block + 0x58 == 0x304B94) block += 4;  // the seed word must not alias the pointer word
        ee.w32(0x304B94, block);
        ee.w32(block + 0x58, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002A2528, {Arg::integer(v)});
        const u64 orig = ee.r32(block + 0x58);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        sdk::rand_lcg_seed(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), block + 0x58), [&] { return "state"; });
    }
}

DIFF_TEST(rand_float_0_to_1, "fn_001D4520 vs t4r::sdk::rand_float_0_to_1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        u32 block = 0x3048A8 + 4 * u32(ctx.rng.range(0, 0x100));
        if (block + 0x58 == 0x304B94) block += 4;  // the state word must not alias the pointer word
        ee.w32(0x304B94, block);
        ee.w32(block + 0x58, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig = ee.call(0x001D4520, {}).f0;
        std::vector<u8> ram = base;
        const u32 ours = sdk::rand_float_0_to_1(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "bits"; });
        ctx.expect_eq(ee.r32(block + 0x58), rd32(ByteSpan(ram), block + 0x58),
                      [&] { return "state"; });
    }
}

DIFF_TEST(record_block_locate, "fn_00202CE8 vs t4r::fight::record_block_locate") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 out = 0x5000, rec = 0x5100;
        const u32 k = u32(ctx.rng.range(0, 0x40)); // the record's block type
        const u32 T = ctx.rng.chance(0.5)
                          ? 0xFFFFFFFFu            // "no block" sentinel
                          : u32(ctx.rng.range(0, 0x40)); // the block index
        const u32 slot = u32(ctx.rng.range(0, 120));
        const u32 data = 0x2000 + 4 * u32(ctx.rng.range(0, 0x100));
        const u32 S = 0x3000 + 4 * u32(ctx.rng.range(0, 0x100)); // the block directory
        ee.w16(rec + 2, u16(k));
        ee.w32(rec + 0x28, slot);
        ee.w32(rec + 0x34, data);
        ee.w32(0x2C1148 + 0x54 * slot + 0x34, S);
        ee.w32(0x39B248 + 4 * k, T);
        ee.w32(data + 8 * (T & 0xFF) + 8, u32(ctx.rng.range(0, 0x10000))); // the size
        ee.w32(S + 8 * (T & 0xFF) + 4, u32(ctx.rng.range(0, 0x10000)));    // the block entry
        ee.w32(out, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x39C000); // the window reaches the table at 0x39B248
        ee.read_bytes(0, base.data(), base.size());
        const CallResult r = ee.call(0x00202CE8, {Arg::ptr(out), Arg::ptr(rec)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        const u32 got = fight::record_block_locate(port, out, rec);
        ctx.expect_eq(u64(u32(r.v0.lo)), u64(got), [&] { return "return"; });
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(record_block_size, "fn_00257D78 vs t4r::fight::record_block_size") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 k = u32(ctx.rng.range(0, 0x100));
        const u32 data = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(data + 8 * k + 8, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                                     (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00257D78, {Arg::integer(k), Arg::integer(data)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::record_block_size(ByteSpan(ram), k, data), [&] { return "size"; });
    }
}

DIFF_TEST(text_record_str_addr, "fn_0022C370 vs t4r::fight::text_record_str_addr") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rec = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(0x357A54, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // sw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x0022C370, {Arg::integer(rec)}).v0.lo);
        const u64 orig_word = u32(ee.r32(0x357A54));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::text_record_str_addr(ram, rec);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), 0x357A54), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_1cc9900_5, "fn_00216FB0 vs t4r::fight::flow_set_1cc9900_5") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1CC9900, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ctx.ee.call(0x00216FB0, {}).v0.lo;
        const u64 orig_word = ee.r32(0x1CC9900);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::flow_set_1cc9900_5(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), 0x1CC9900), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_1cc98fc_1, "fn_00216FA0 vs t4r::fight::flow_set_1cc98fc_1") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1CC98FC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ctx.ee.call(0x00216FA0, {}).v0.lo;
        const u64 orig_word = ee.r32(0x1CC98FC);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::flow_set_1cc98fc_1(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), 0x1CC98FC), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_3579f0_pair, "fn_00216528 vs t4r::fight::flow_clear_3579f0_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3579F0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x3579F4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00216528, {});
        const u64 orig_a = ee.r32(0x3579F0);
        const u64 orig_b = ee.r32(0x3579F4);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_3579f0_pair(ram);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x3579F0), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x3579F4), [&] { return "b"; });
    }
}

DIFF_TEST(flow_advance_3579f0_pair,
          "fn_002165A8 vs t4r::fight::flow_advance_3579f0_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2DFBBC, 0x330200);  // the round object's state record
        ee.w32(0x330200 + 0x20, ctx.rng.chance(0.7) ? 1u : 0u);
        for (u32 slot = 0; slot < 2; slot++) {
            const u32 p = ctx.rng.chance(0.8) ? 0x330000 + 0x100 * slot : 0u;
            ee.w32(0x3579F0 + 4 * slot, p);
            if (p == 0) continue;
            for (u32 k = 0; k < 4; k++)  // the string bytes, -128 biased
                ee.w8(p + k, u8(ctx.rng.chance(0.4) ? 0x80 : ctx.rng.range(0, 0xFF)));
        }
        ee.w32(0x1CC9694, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CC9698, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x1CCA000);  // covers the outputs at 0x1CC9694
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x002165A8, {});
        fight::flow_advance_3579f0_pair(ram);
        ctx.sample();
        for (const u32 a : {0x1CC9694u, 0x1CC9698u, 0x3579F0u, 0x3579F4u})
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(flow_test_3579e4, "fn_00215E78 vs t4r::fight::flow_test_3579e4") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 mask = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x3579E4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ctx.ee.call(0x00215E78, {Arg::integer(mask)}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_test_3579e4(ByteSpan(ram), mask), [&] { return "flag"; });
    }
}

DIFF_TEST(flow_test_3579e0, "fn_00215E50 vs t4r::fight::flow_test_3579e0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 mask = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x3579E0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ctx.ee.call(0x00215E50, {Arg::integer(mask)}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_test_3579e0(ByteSpan(ram), mask), [&] { return "flag"; });
    }
}

DIFF_TEST(block_2c7a40_ptr, "fn_0020D670 vs t4r::fight::block_2c7a40_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x0020D670, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_2c7a40_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(block_2c7a34_ptr, "fn_0020D660 vs t4r::fight::block_2c7a34_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x0020D660, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_2c7a34_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(ai_scan_1400_test, "fn_001CAEF8 vs t4r::fight::ai_scan_1400_test") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 target = 0x3000 + 4 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(entry + 8, target);
        ee.w32(target + 0xC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ctx.ee.call(0x001CAEF8, {Arg::integer(entry)}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::ai_scan_1400_test(ByteSpan(ram), entry), [&] { return "flags"; });
    }
}

DIFF_TEST(ai_scan_10f_test, "fn_001CA478 vs t4r::fight::ai_scan_10f_test") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x340000, p = 0x341000;  // outside .text
        ee.w32(entry + 4, p);
        u32 w = u32(ctx.rng.range(0, 0xFFFFFFFF));
        if (ctx.rng.chance(0.3)) w = (w & 0xFFFF0000u) | 0x10Fu;
        if (ctx.rng.chance(0.3)) w |= 0x10000u;
        ee.w32(p + 8, w);
        const u64 orig = u32(ee.call(0x001CA478, {Arg::integer(entry)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::ai_scan_10f_test(ByteSpan(ram), entry)),
                      [&] { return "flag"; });
    }
}

DIFF_TEST(scene_node_mark, "fn_0018FD20 vs t4r::fight::scene_node_mark") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 node = 0x1000 + u32(ctx.rng.range(0, 0x1000));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w8(node, u8(ctx.rng.range(0, 0xFF)));
        ee.w8(node + 1, u8(ctx.rng.range(0, 0xFF)));
        const u64 orig = ctx.ee.call(0x0018FD20, {Arg::integer(node), Arg::integer(v)}).v0.lo;
        const u64 orig_a = ee.r8(node);
        const u64 orig_b = ee.r8(node + 1);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::scene_node_mark(ram, node, v);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_a, rd8(ByteSpan(ram), node), [&] { return "node+0"; });
        ctx.expect_eq(orig_b, rd8(ByteSpan(ram), node + 1), [&] { return "node+1"; });
    }
}

DIFF_TEST(scene_mark_via_1bc, "fn_00193A90 vs t4r::fight::scene_mark_via_1bc") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text
        const u32 node = ctx.rng.chance(0.25) ? 0u : 0x345000 + 4 * u32(ctx.rng.range(0, 0x40));
        const u32 node2 = 0x344000 + 4 * u32(ctx.rng.range(0, 0x40));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(o + 0x1BC, node);
        if (node) ee.w32(node + 0x1C, node2);
        ee.w8(node2, u8(ctx.rng.range(0, 0xFF)));
        ee.w8(node2 + 1, u8(ctx.rng.range(0, 0xFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size()); // pristine: the port must not see the original's writes
        const u64 orig = ctx.ee.call(0x00193A90, {Arg::integer(o), Arg::integer(v)}).v0.lo;
        const u64 orig_a = ee.r8(node2), orig_b = ee.r8(node2 + 1);
        const u32 port = fight::scene_mark_via_1bc(ram, o, v);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_a, rd8(ByteSpan(ram), node2), [&] { return "node2+0"; });
        ctx.expect_eq(orig_b, rd8(ByteSpan(ram), node2 + 1), [&] { return "node2+1"; });
    }
}

DIFF_TEST(sdk_errno_location, "fn_002A1868 vs t4r::sdk::errno_location") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x304B94, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x002A1868, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, sdk::errno_location(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(sdk_libm_error_handler, "fn_0029A290 vs t4r::sdk::libm_error_handler") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rec = 0x340000;  // outside .text
        const u64 x = ctx.rng.chance(0.3)
                          ? u64(ctx.rng.range(0, 1)) << 63 | 0x7FF0000000000000ull |
                                u64(ctx.rng.range(0, 1))
                          : u64(ctx.rng.range(0, 0xFFFFFFFF)) << 32 |
                                u64(ctx.rng.range(0, 0xFFFFFFFF));  // sometimes a NaN
        ee.w64(rec + 8, x);
        const u64 orig = u32(ee.call(0x0029A290, {Arg::ptr(rec)}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(sdk::libm_error_handler(ram, rec)), [&] { return "v0"; });
    }
}

DIFF_TEST(block_1e375e0_ptr, "fn_0027FBB0 vs t4r::fight::block_1e375e0_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x0027FBB0, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_1e375e0_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_get_2e0750, "fn_0026AC98 vs t4r::fight::flow_get_2e0750") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2E0750, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x0026AC98, {}).v0.lo);
        std::vector<u8> ram(0x2E0800);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2e0750(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_2e0750, "fn_0026AC88 vs t4r::fight::flow_clear_2e0750") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2E0750, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x0026AC88, {});
        const u64 orig = ee.r32(0x2E0750);
        std::vector<u8> ram(0x2E0800);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_2e0750(ram);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x2E0750), [&] { return "word"; });
    }
}

DIFF_TEST(byte_at_plus8, "fn_00269E08 vs t4r::fight::byte_at_plus8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 base = 0x1000 + u32(ctx.rng.range(0, 0x1000));
        const u32 off = u32(ctx.rng.range(0, 0x1000));
        ee.w8(base + off + 8, u8(ctx.rng.range(0, 0xFF)));
        const u64 orig = ee.call(0x00269E08, {Arg::integer(base), Arg::integer(off)}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::byte_at_plus8(ByteSpan(ram), base, off), [&] { return "byte"; });
    }
}

DIFF_TEST(flow_addr_3575a4, "fn_00267488 vs t4r::fight::flow_addr_3575a4") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00267488, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_3575a4()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_addr_357598, "fn_00267458 vs t4r::fight::flow_addr_357598") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00267458, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_357598()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_set_f_2dd7c4, "fn_002623B8 vs t4r::fight::flow_set_f_2dd7c4") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 bits = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x2DD7C4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002623B8, {Arg::fbits(bits)});
        const u64 orig = ee.r32(0x2DD7C4);
        std::vector<u8> ram(0x2DD800);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_f_2dd7c4(ram, bits);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x2DD7C4), [&] { return "word"; });
    }
}

DIFF_TEST(block_2dcdd0_find4, "fn_002623C8 vs t4r::fight::block_2dcdd0_find4") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000; // the object list, outside .text
        ee.w32(o + 0x28, u32(s32(ctx.rng.range(-2, 8))));
        for (s32 i = 0; i < 8; i++) {
            const u32 e = 0x341000 + 0x100 * i;
            ee.w32(o + 0x30 + 4 * i, e);
            ee.w32(e + 0x54, u32(ctx.rng.range(0, 6)));
        }
        for (u32 i = 0; i < 4; i++) // the four keys
            ee.w32(0x32A9A0 + 4 * i, u32(ctx.rng.range(0, 6)));
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x002623C8, {Arg::ptr(o)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::block_2dcdd0_find4(port, o);
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(block_2dcdd0_find1_demo,
          "fn_00262470 vs t4r::fight::block_2dcdd0_find1_demo") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2A8BF8, ctx.rng.chance(0.5) ? 9u : u32(ctx.rng.range(0, 15))); // mode
        ee.w32(0x357D38, ctx.rng.chance(0.5) ? 4u : u32(ctx.rng.range(0, 7))); // sub
        const u32 o = 0x340000; // the object list, outside .text
        ee.w32(o + 0x28, u32(s32(ctx.rng.range(-2, 8))));
        for (s32 i = 0; i < 8; i++) {
            const u32 e = 0x341000 + 0x100 * i;
            ee.w32(o + 0x30 + 4 * i, e);
            ee.w32(e + 0x54, u32(ctx.rng.range(0, 6)));
        }
        ee.w32(0x3574F0, u32(ctx.rng.range(0, 6))); // the key
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x00262470, {Arg::ptr(o)});
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::block_2dcdd0_find1_demo(port, o);
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_clear_357460_pair, "fn_002598E8 vs t4r::fight::flow_clear_357460_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357460, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x357464, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002598E8, {});
        const u64 orig_a = ee.r32(0x357460);
        const u64 orig_b = ee.r32(0x357464);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_357460_pair(ram);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x357460), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x357464), [&] { return "b"; });
    }
}

DIFF_TEST(flow_set_357434_1, "fn_002566D8 vs t4r::fight::flow_set_357434_1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357434, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ee.call(0x002566D8, {}).v0.lo;
        const u64 orig_word = ee.r32(0x357434);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::flow_set_357434_1(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), 0x357434), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_357338_pair, "fn_0023F660 vs t4r::fight::flow_clear_357338_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357338, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x35733C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x0023F660, {});
        const u64 orig_a = ee.r32(0x357338);
        const u64 orig_b = ee.r32(0x35733C);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_357338_pair(ram);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x357338), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x35733C), [&] { return "b"; });
    }
}

DIFF_TEST(flow_set_357330_pair, "fn_0023E908 vs t4r::fight::flow_set_357330_pair") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = u32(ctx.rng.range(0, 0xFFFFFFFF));
        const u32 b = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x357330, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x357334, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x0023E908, {Arg::integer(a), Arg::integer(b)});
        const u64 orig_a = ee.r32(0x357330);
        const u64 orig_b = ee.r32(0x357334);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_357330_pair(ram, a, b);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x357330), [&] { return "a"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x357334), [&] { return "b"; });
    }
}

DIFF_TEST(flow_set_357278_1, "fn_00233328 vs t4r::fight::flow_set_357278_1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357278, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ee.call(0x00233328, {}).v0.lo;
        const u64 orig_word = ee.r32(0x357278);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::flow_set_357278_1(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), 0x357278), [&] { return "word"; });
    }
}

DIFF_TEST(text_queue_terminate, "fn_0022C7A8 vs t4r::fight::text_queue_terminate") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 wp = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 p = 0x9000 + 2 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(wp, p);
        ee.w16(p, u16(ctx.rng.range(1, 0xFFFF)));
        const u64 orig = u32(ee.call(0x0022C7A8, {Arg::integer(wp)}).v0.lo);
        const u64 orig_half = ee.r16(p);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::text_queue_terminate(ram, wp);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_half, rd16(ByteSpan(ram), p), [&] { return "terminator"; });
    }
}

DIFF_TEST(text_queue_rewind, "fn_0022C798 vs t4r::fight::text_queue_rewind") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 q = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(q, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x0022C798, {Arg::integer(q)}).v0.lo);
        const u64 orig_word = ee.r32(q);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::text_queue_rewind(ram, q);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), q), [&] { return "pointer"; });
    }
}

DIFF_TEST(text_builder_reset, "fn_0022B6C0 vs t4r::fight::text_builder_reset") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(b + 0x10, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x0022B6C0, {Arg::integer(b)}).v0.lo);
        const u64 orig_word = ee.r32(b + 0x10);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::text_builder_reset(ram, b);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), b + 0x10), [&] { return "cursor"; });
    }
}

DIFF_TEST(flow_set_f_2cc7ac, "fn_002251D8 vs t4r::fight::flow_set_f_2cc7ac") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 bits = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x2CC7AC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002251D8, {Arg::fbits(bits)});
        const u64 orig = ee.r32(0x2CC7AC);
        std::vector<u8> ram(0x2CC800);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_f_2cc7ac(ram, bits);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x2CC7AC), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_f_1cc98e0, "fn_00217050 vs t4r::fight::flow_get_f_1cc98e0") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 bits = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1CC98E0, bits);
        const u64 orig = ee.call(0x00217050, {}).f0;
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_f_1cc98e0(ByteSpan(ram)), [&] { return "bits"; });
    }
}

DIFF_TEST(flow_get_1cc9900, "fn_00216FF0 vs t4r::fight::flow_get_1cc9900") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1CC9900, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00216FF0, {}).v0.lo);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1cc9900(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_1cc98fc, "fn_00216FE0 vs t4r::fight::flow_get_1cc98fc") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1CC98FC, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00216FE0, {}).v0.lo);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1cc98fc(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_1cc9900, "fn_00216FD0 vs t4r::fight::flow_clear_1cc9900") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1CC9900, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00216FD0, {});
        const u64 orig = ee.r32(0x1CC9900);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_1cc9900(ram);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x1CC9900), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_1cc98fc, "fn_00216FC0 vs t4r::fight::flow_clear_1cc98fc") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1CC98FC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00216FC0, {});
        const u64 orig = ee.r32(0x1CC98FC);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_1cc98fc(ram);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x1CC98FC), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_1cc9620, "fn_00216820 vs t4r::fight::flow_get_1cc9620") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1CC9620, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00216820, {}).v0.lo);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1cc9620(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_1cc9620, "fn_00216810 vs t4r::fight::flow_set_1cc9620") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1CC9620, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00216810, {Arg::integer(v)});
        const u64 orig = ee.r32(0x1CC9620);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1cc9620(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x1CC9620), [&] { return "word"; });
    }
}

DIFF_TEST(flow_addr_1cc96a0, "fn_00216800 vs t4r::fight::flow_addr_1cc96a0") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00216800, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_1cc96a0()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_set_f_1cc96a0, "fn_002167F0 vs t4r::fight::flow_set_f_1cc96a0") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 bits = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1CC96A0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002167F0, {Arg::fbits(bits)});
        const u64 orig = ee.r32(0x1CC96A0);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_f_1cc96a0(ram, bits);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x1CC96A0), [&] { return "word"; });
    }
}

DIFF_TEST(flow_addr_1cc969c, "fn_002167E0 vs t4r::fight::flow_addr_1cc969c") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x002167E0, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_1cc969c()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_set_f_1cc969c, "fn_002167D0 vs t4r::fight::flow_set_f_1cc969c") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 bits = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1CC969C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002167D0, {Arg::fbits(bits)});
        const u64 orig = ee.r32(0x1CC969C);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_f_1cc969c(ram, bits);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x1CC969C), [&] { return "word"; });
    }
}

DIFF_TEST(flow_addr_356c18, "fn_00215638 vs t4r::fight::flow_addr_356c18") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00215638, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_addr_356c18()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_set_356c0c_1, "fn_00215628 vs t4r::fight::flow_set_356c0c_1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356C0C, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = ee.call(0x00215628, {}).v0.lo;
        const u64 orig_word = ee.r32(0x356C0C);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::flow_set_356c0c_1(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(port), [&] { return "result"; });
        ctx.expect_eq(orig_word, rd32(ByteSpan(ram), 0x356C0C), [&] { return "word"; });
    }
}

DIFF_TEST(collision_off, "fn_002155D0 vs t4r::fight::collision_off") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356C08, ctx.rng.chance(0.5) ? 0u
                                             : u32(ctx.rng.range(1, 0x7FFFFFFF)) |
                                                   (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        const u64 orig = ctx.ee.call(0x002155D0, {}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::collision_off(ByteSpan(ram)), [&] { return "result"; });
    }
}

DIFF_TEST(collision_off_addr, "fn_002155C0 vs t4r::fight::collision_off_addr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x002155C0, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::collision_off_addr()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_set_1cc9248, "fn_002155B0 vs t4r::fight::flow_set_1cc9248") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1CC9248, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002155B0, {Arg::integer(v)});
        const u64 orig = ee.r32(0x1CC9248);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1cc9248(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x1CC9248), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_1cc9254, "fn_00215580 vs t4r::fight::flow_set_1cc9254") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CCA000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x1CC9254, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x00215580, {Arg::integer(v)});
        const u64 orig = ee.r32(0x1CC9254);
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_1cc9254(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x1CC9254), [&] { return "word"; });
    }
}

DIFF_TEST(scene_ptr, "fn_00213F88 vs t4r::fight::scene_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00213F88, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::scene_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(block_1b348e0_ptr, "fn_0020F908 vs t4r::fight::block_1b348e0_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x0020F908, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_1b348e0_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(block_1b349d0_ptr, "fn_0020E4D8 vs t4r::fight::block_1b349d0_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x0020E4D8, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_1b349d0_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_get_1b33ae0, "fn_0020B730 vs t4r::fight::flow_get_1b33ae0") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1B34000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x1B33AE0, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x0020B730, {}).v0.lo);
        std::vector<u8> ram(0x1B34000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_1b33ae0(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(move_2f_in_1_to_3, "fn_00206B40 vs t4r::fight::move_2f_in_1_to_3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 x = u32(ctx.rng.range(0, 0xFFFF));
        const u64 orig = ctx.ee.call(0x00206B40, {Arg::integer(x)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::move_2f_in_1_to_3(x)), [&] { return "result"; });
    }
}

DIFF_TEST(circle_list_link, "fn_002065A0 vs t4r::fight::circle_list_link") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 entry = 0x1000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 object = 0x20000 + 4 * u32(ctx.rng.range(0, 0x1000));
        ee.w32(entry, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(object + 0x54, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x002065A0, {Arg::integer(entry), Arg::integer(object)});
        const u64 orig_a = ee.r32(entry);
        const u64 orig_b = ee.r32(object + 0x54);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::circle_list_link(ram, entry, object);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), entry), [&] { return "entry"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), object + 0x54), [&] { return "back"; });
    }
}

DIFF_TEST(block_1b21640_ptr, "fn_002062E0 vs t4r::fight::block_1b21640_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x002062E0, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_1b21640_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(block_645240_ptr, "fn_00205F60 vs t4r::fight::block_645240_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00205F60, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_645240_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(block_5cd940_ptr, "fn_00205E08 vs t4r::fight::block_5cd940_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00205E08, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_5cd940_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(block_5cb000_ptr, "fn_00205DF8 vs t4r::fight::block_5cb000_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00205DF8, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::block_5cb000_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(ext_block_ptr, "fn_00205DE8 vs t4r::fight::ext_block_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00205DE8, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::ext_block_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_get_36c2f1, "fn_001E2248 vs t4r::fight::flow_get_36c2f1") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w8(0x36C2F1, u8(ctx.rng.range(0, 0xFF)));
        const u64 orig = ctx.ee.call(0x001E2248, {}).v0.lo;
        std::vector<u8> ram(0x36D000); // the options block is past the usual window
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_36c2f1(ByteSpan(ram)), [&] { return "byte"; });
    }
}

DIFF_TEST(options_block_ptr, "fn_001E2050 vs t4r::fight::options_block_ptr") {
    ctx.iterations = std::min(ctx.iterations, 20);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x001E2050, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::options_block_ptr()), [&] { return "address"; });
    }
}

DIFF_TEST(flow_result_flags, "fn_001BE5C0 vs t4r::fight::flow_result_flags") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357838, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001BE5C0, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_result_flags(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_result_flag_bit, "fn_001BE4B0 vs t4r::fight::flow_result_flag_bit") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357838, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 p = ctx.rng.chance(0.8) ? u32(ctx.rng.range(0, 7)) : u32(ctx.rng.range(0, 40));
        const u64 orig = ee.call(0x001BE4B0, {Arg::integer(s64(s32(p)))}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))),
                      u64(s64(s32(fight::flow_result_flag_bit(ByteSpan(ram), p)))),
                      [&] { return "bit"; });
    }
}

DIFF_TEST(obj_load_rig_list, "fn_0020E168 vs t4r::fight::obj_load_rig_list") {
    // The span must reach the block at 0x1B348E0, so iterations are capped to stay fast.
    constexpr u32 kBig = 0x1B35000;
    ctx.iterations = std::min(ctx.iterations, 60);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000;
        // Randomise the regions involved only — .text must survive.
        for (u32 p = 0x340000; p < 0x359000; p += 4) ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 p = 0x1B30000; p < kBig; p += 4) ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 count = ctx.rng.chance(0.2) ? 0u
                          : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                                : u32(ctx.rng.range(1, 8));
        ee.w32(0x1B348E0, count);
        ee.w32(0x1B348F0, 0x1B30000);  // the source pointer array
        for (u32 i = 0; i < 12; i++) ee.w32(0x1B30000 + 4 * i, 0x1B31000u + 0x40 * i);
        ee.w32(0x3569DC, u32(ctx.rng.range(0, 0xFF)));  // the byte value (used as a byte)
        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes dst
        ee.call(0x0020E168, {Arg::integer(dst)});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::obj_load_rig_list(port, dst);
        ctx.sample();
        for (u32 p = 0; p < kBig; p++) {
            if (p >= 0x1FF000 && p < 0x200000) p = 0x1FFFFF;  // the interpreter stack
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
        }
    }
}

DIFF_TEST(obj_set_byte_in_rig_slots,
          "fn_0020E3E8 vs t4r::fight::obj_set_byte_in_rig_slots") {
    ctx.iterations = std::min(ctx.iterations, 300);  // compares the whole window each round
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 arr = 0x340000;
        const u32 byte = u32(ctx.rng.range(0, 0xFF));
        for (u32 p = 0x340000; p < 0x359000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 count = ctx.rng.chance(0.15) ? 0u
                          : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                                : u32(ctx.rng.range(1, 5));
        ee.w32(arr + 0x80, count);
        for (u32 i = 0; i < 6; i++) {  // the entry pointers: some null, some into the pool
            const u32 e = ctx.rng.chance(0.2) ? 0u : 0x341000u + 0x400 * i;
            ee.w32(arr + 0x40 + 4 * i, e);
            ee.w32(arr + 4 * i, 0x342000u + 0x400 * i);  // the store base (arr+0x00 array)
            if (e == 0) continue;
            ee.w32(e + 0xF0C, 0x344000 + 0x100 * i);  // the rig
            ee.w16(0x344000 + 0x100 * i + 0x18, u16(ctx.rng.range(0, 4)));
        }
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes the slots
        ee.call(0x0020E3E8, {Arg::integer(arr), Arg::integer(byte)});
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::obj_set_byte_in_rig_slots(port, arr, byte);
        ctx.sample();
        for (u32 p = 0; p < 0x359000; p++) ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(obj_resolve_self_rel_34_64,
          "fn_0020C6A8 vs t4r::fight::obj_resolve_self_rel_34_64") {
    ctx.iterations = std::min(ctx.iterations, 300);  // compares the whole window each round
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;
        const u32 offs[7] = {0x34, 0x3C, 0x44, 0x4C, 0x54, 0x5C, 0x64};
        for (u32 off : offs)  // zero, a small self-relative offset, or arbitrary bits
            ee.w32(o + off, ctx.rng.chance(0.3)
                                  ? 0u
                                  : ctx.rng.chance(0.5) ? u32(ctx.rng.range(1, 0x200))
                                                        : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original rewrites the fields
        const u64 orig_ret = u32(ee.call(0x0020C6A8, {Arg::integer(o)}).v0.lo);
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 port_ret = fight::obj_resolve_self_rel_34_64(port, o);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(port_ret), [&] { return "return"; });
        for (u32 p = 0; p < 0x359000; p++) ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(obj_collect_type3_68, "fn_0020C958 vs t4r::fight::obj_collect_type3_68") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 x = 0x340000, dst = 0x342000, b1 = 0x330000, b2 = 0x330200;
        ee.w32(x + 0x68, b1 - 0xC);  // the list starts at u32@(x+0x68) + 0xC
        const u32 next = ctx.rng.chance(0.5) ? b2 : 0u;
        for (const u32 b : {b1, b2}) {
            ee.w32(b + 0, u32(ctx.rng.range(-1, 4)));  // count (sometimes ≤ 0)
            ee.w32(b + 4, b == b1 ? next : 0u);
            for (u32 k = 0; k < 4; ++k) {  // entries {kind, payload}, kind biased to 3
                ee.w32(b + 8 + 8 * k, ctx.rng.chance(0.5) ? 3u : u32(ctx.rng.range(0, 6)));
                ee.w32(b + 12 + 8 * k,
                       ctx.rng.chance(0.25) ? 0u : u32(ctx.rng.range(1, 0xFFFF)));
            }
        }
        const u32 cap = u32(ctx.rng.range(0, 6));
        std::vector<u8> ram(0x359000);  // snapshot before: the original fills dst
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(
            ee.call(0x0020C958, {Arg::ptr(x), Arg::ptr(dst), Arg::integer(s64(s32(cap)))}).v0.lo);
        const u32 ours = fight::obj_collect_type3_68(ram, x, dst, cap);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "count"; });
        for (u32 a = dst; a < dst + 0x20; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(obj_set_50_8000_tail, "fn_00234130 vs t4r::fight::obj_set_50_8000_tail") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a0 = 0x340000;  // outside .text, 4-aligned
        const s32 count = ctx.rng.range(-1, 5);
        ee.w32(a0, u32(count));
        for (s32 i = 0; i < 5; i++) {  // pointer array and the pointed records
            ee.w32(a0 + 4 + 8 * u32(i), 0x330000 + 0x100 * u32(i));
            ee.w32(0x330000 + 0x100 * u32(i) + 0x50,
                   u32(ctx.rng.range(0, 0xFFFF)) |
                       (ctx.rng.chance(0.4) ? 0x8000u : 0u));  // bit often already set
        }
        std::vector<u8> ram(0x359000);  // snapshot before: the original sets bits
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x00234130, {Arg::ptr(a0)}).v0.lo);
        const u32 ours = fight::obj_set_50_8000_tail(ram, a0);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
        for (s32 i = 0; i < 5; i++) {
            const u32 a = 0x330000 + 0x100 * u32(i) + 0x50;
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
        }
    }
}

DIFF_TEST(bone_halfquat_matrices, "fn_00269F80 vs t4r::fight::bone_halfquat_matrices") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x5000, f = 0x6000, rig = 0x7000, bones = 0x8000;
        ee.w32(f + 0xF08, rig);
        ee.w32(rig + 0x18C, bones);
        ee.w16(f + 0x3C, u16(s16(ctx.rng.range(-1, 3))));
        for (u32 k = 0; k < 4 * 0xB0 + 0x100; k += 2) // the half-float quaternions
            ee.w16(table + k, u16(ctx.rng.range(0, 0xFFFF)));
        std::vector<u8> base(0xA000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x00269F80, {Arg::ptr(table), Arg::ptr(f)});
        std::vector<u8> orig(base.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        ctx.sample();
        fight::bone_halfquat_matrices(port, table, f);
        for (u32 i = 0; i < base.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(mat_from_halfquat_rec, "fn_0026A120 vs t4r::fight::mat_from_halfquat_rec") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rec = 0x340000, out = 0x330000;  // outside .text
        for (u32 i = 0; i < 4; i++)
            ee.w16(rec + 2 * i, u16(ctx.rng.range(0, 0x7BFF)));  // finite halfs, no NaN/Inf
        for (u32 i = 0; i < 3; i++) ee.w32(rec + 8 + 4 * i, u32(ctx.rng.range(0, 0xFFFF)));
        for (u32 o = 0; o < 0x40; o += 4)  // pre-fill out to catch a missed write
            ee.w32(out + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes the matrix
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0026A120, {Arg::ptr(rec), Arg::ptr(out)});
        fight::mat_from_halfquat_rec(ram, rec, out);
        ctx.sample();
        for (u32 o = 0; o < 0x40; o += 4)
            ctx.expect_eq(ee.r32(out + o), rd32(ByteSpan(ram), out + o),
                          [&] { return "word @" + hex32(out + o); });
    }
}

DIFF_TEST(fighter_root_mat_from_records,
          "fn_0026A198 vs t4r::fight::fighter_root_mat_from_records") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 records = 0x330000, f = 0x340000;  // outside .text
        const u32 id = u32(ctx.rng.range(0, 4));  // record at records + 8 + 0x14·id
        ee.w16(f + 0x3C, u16(id));
        const u32 rec = records + 8 + 0x14 * id;
        for (u32 i = 0; i < 4; i++)  // the quaternion halfs, finite
            ee.w16(rec + 2 * i, u16(ctx.rng.range(0, 0x7BFF)));
        for (u32 i = 0; i < 3; i++) ee.w32(rec + 8 + 4 * i, u32(ctx.rng.range(0, 0xFFFF)));
        for (u32 o = 0; o < 0x40; o += 4)  // pre-fill the output to catch a missed write
            ee.w32(f + 0xDD0 + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes f+0xDD0
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0026A198, {Arg::ptr(records), Arg::ptr(f)});
        fight::fighter_root_mat_from_records(ram, records, f);
        ctx.sample();
        for (u32 o = 0; o < 0x40; o += 4)
            ctx.expect_eq(ee.r32(f + 0xDD0 + o), rd32(ByteSpan(ram), f + 0xDD0 + o),
                          [&] { return "word @" + hex32(f + 0xDD0 + o); });
    }
}

DIFF_TEST(flow_set_pending_state, "fn_001BB598 vs t4r::fight::flow_set_pending_state") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357834, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001BB598, {Arg::integer(v)});
        const u64 orig = ee.r32(0x357834);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_pending_state(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x357834), [&] { return "word"; });
    }
}

DIFF_TEST(flow_state_sync, "fn_001BB580 vs t4r::fight::flow_state_sync") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357830, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(0x357834, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001BB580, {}).v0.lo);
        const u64 orig_mem = ee.r32(0x357830);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 port = fight::flow_state_sync(ram);
        ctx.sample();
        ctx.expect_eq(orig, port, [&] { return "return"; });
        ctx.expect_eq(orig_mem, rd32(ByteSpan(ram), 0x357830), [&] { return "state"; });
    }
}

DIFF_TEST(flow_set_look_ahead, "fn_001B4C50 vs t4r::fight::flow_set_look_ahead") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3560CC, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        ee.w32(0x3560D0, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 flag = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        const u32 entry = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001B4C50, {Arg::integer(flag), Arg::integer(entry)});
        const u64 orig_a = ee.r32(0x3560CC);
        const u64 orig_b = ee.r32(0x3560D0);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_look_ahead(ram, flag, entry);
        ctx.sample();
        ctx.expect_eq(orig_a, rd32(ByteSpan(ram), 0x3560CC), [&] { return "flag"; });
        ctx.expect_eq(orig_b, rd32(ByteSpan(ram), 0x3560D0), [&] { return "entry"; });
    }
}

DIFF_TEST(flow_get_2af140, "fn_001AD4B0 vs t4r::fight::flow_get_2af140") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AF140, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001AD4B0, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2af140(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_2af5b0, "fn_001AD460 vs t4r::fight::flow_get_2af5b0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AF5B0, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001AD460, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2af5b0(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_2af5ac, "fn_001AD440 vs t4r::fight::flow_get_2af5ac") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AF5AC, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001AD440, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2af5ac(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_2af218, "fn_001AC398 vs t4r::fight::flow_get_2af218") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AF218, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001AC398, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2af218(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_2af248, "fn_001AC2E8 vs t4r::fight::flow_get_2af248") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AF248, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001AC2E8, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2af248(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_2af1f8, "fn_001AC2D8 vs t4r::fight::flow_get_2af1f8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AF1F8, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001AC2D8, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2af1f8(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(mode7_state_flag, "fn_001AC3F8 vs t4r::fight::mode7_state_flag") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2A8BF8, u32(ctx.rng.chance(0.4) ? 7 : ctx.rng.range(0, 9)));
        ee.w32(0x2AF1F8, u32(ctx.rng.chance(0.6) ? 0 : ctx.rng.range(0, 3)));
        ee.w32(0x2AF248, u32(ctx.rng.range(0, 12)));
        const u64 orig = u32(ee.call(0x001AC3F8, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::mode7_state_flag(ByteSpan(ram)) ? 1 : 0),
                      [&] { return "flag"; });
    }
}

DIFF_TEST(mode7_flag, "fn_001AC448 vs t4r::fight::mode7_flag") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2A8BF8, ctx.rng.range(0, 2) == 0 ? 7u : u32(ctx.rng.range(0, 12)));
        ee.w32(0x2AF20C, ctx.rng.range(0, 2) == 0 ? 1u : u32(ctx.rng.range(0, 3)));
        const u64 orig = u32(ee.call(0x001AC448, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::mode7_flag(ByteSpan(ram)) ? 1 : 0), [&] { return "flag"; });
    }
}

DIFF_TEST(flow_get_2ae61c, "fn_001AA100 vs t4r::fight::flow_get_2ae61c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AE61C, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001AA100, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2ae61c(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_2ae61c, "fn_001AA0F0 vs t4r::fight::flow_set_2ae61c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AE61C, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001AA0F0, {Arg::integer(v)});
        const u64 orig = ee.r32(0x2AE61C);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_2ae61c(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x2AE61C), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_2ae618, "fn_001AA0E0 vs t4r::fight::flow_get_2ae618") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AE618, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001AA0E0, {}).v0.lo);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_2ae618(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_2ae618, "fn_001AA0D0 vs t4r::fight::flow_set_2ae618") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AE618, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001AA0D0, {Arg::integer(v)});
        const u64 orig = ee.r32(0x2AE618);
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_2ae618(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x2AE618), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_3580b0, "fn_001A90F0 vs t4r::fight::flow_set_3580b0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3580B0, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001A90F0, {Arg::integer(v)});
        const u64 orig = ee.r32(0x3580B0);
        std::vector<u8> ram(0x359000); // 0x3580B0 is past the usual 0x358000 window
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_3580b0(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x3580B0), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3580b0, "fn_001A90E0 vs t4r::fight::flow_get_3580b0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3580B0, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001A90E0, {}).v0.lo);
        std::vector<u8> ram(0x359000); // 0x3580B0 is past the usual 0x358000 window
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_3580b0(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3580e0, "fn_001A90A0 vs t4r::fight::flow_get_3580e0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3580E0, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001A90A0, {}).v0.lo);
        std::vector<u8> ram(0x359000); // 0x3580E0 is past the usual 0x358000 window
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_3580e0(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_pause2, "fn_001A8FE0 vs t4r::fight::flow_set_pause2") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3580AC, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001A8FE0, {Arg::integer(v)});
        const u64 orig = ee.r32(0x3580AC);
        std::vector<u8> ram(0x359000); // 0x3580AC is past the usual 0x358000 window
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_pause2(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x3580AC), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3580a8, "fn_001A8FC0 vs t4r::fight::flow_get_3580a8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3580A8, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001A8FC0, {}).v0.lo);
        std::vector<u8> ram(0x359000); // 0x3580A8 is past the usual 0x358000 window
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_3580a8(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3580a0, "fn_001A8FB0 vs t4r::fight::flow_get_3580a0") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3580A0, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001A8FB0, {}).v0.lo);
        std::vector<u8> ram(0x359000); // 0x3580A0 is past the usual 0x358000 window
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_3580a0(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_paused, "fn_001A8F70 vs t4r::fight::flow_paused") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3580A0, u32(ctx.rng.range(0, 2) == 0 ? 0 : 0x1234));
        ee.w32(0x3580AC, u32(ctx.rng.range(0, 2) == 0 ? 0 : 0x5678));
        const u64 orig = u32(ee.call(0x001A8F70, {}).v0.lo);
        std::vector<u8> ram(0x359000);  // the pause words are past the usual window
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_paused(ByteSpan(ram)), [&] { return "flag"; });
    }
}

DIFF_TEST(sext16, "fn_001A4500 vs t4r::fight::sext16") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        // sra sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ctx.ee.call(0x001A4500, {Arg::integer(v)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::sext16(v))), [&] { return "sext16"; });
    }
}

DIFF_TEST(flow_replay_mode, "fn_0019AAA8 vs t4r::fight::flow_replay_mode") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AC868, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x0019AAA8, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_replay_mode(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_round_limit, "fn_00197B98 vs t4r::fight::flow_round_limit") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D78, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197B98, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_round_limit(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_rounds_to_win, "fn_00197B78 vs t4r::fight::flow_rounds_to_win") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D74, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197B78, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_rounds_to_win(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_357d6c, "fn_00197B38 vs t4r::fight::flow_get_357d6c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D6C, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197B38, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357d6c(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_357d68, "fn_00197B18 vs t4r::fight::flow_get_357d68") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D68, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197B18, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357d68(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_357d5c, "fn_00197A98 vs t4r::fight::flow_get_357d5c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D5C, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197A98, {Arg::integer(0x1111), Arg::integer(0x2222)}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357d5c(ByteSpan(ram)), [&] { return "word"; });
    }
}

namespace {
std::vector<u32> s_meter_log;
u32 s_meter_ret = 0;
u32 meter_hook(std::span<u8>, u32 addr, const u32* args, u32 n) {
    s_meter_log.push_back(addr);
    for (u32 i = 0; i < n; i++) s_meter_log.push_back(args[i]);
    return s_meter_ret;
}
}  // namespace

namespace {
std::vector<u32> s_rec_log;
u32 rec_pred(std::span<u8> ram, u32 addr, const u32* args, u32 n) {
    s_rec_log.push_back(addr);
    s_rec_log.push_back(args[0]);
    s_rec_log.push_back(args[1]);
    return rd32(ram, args[0]) & 1u;  // the same rule as the hle below
}
}  // namespace

DIFF_TEST(find_first_failing_record, "fn_00206790 vs t4r::fight::find_first_failing_record") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 records = 0x340000;  // outside .text
        const u32 stride = 4u << u32(ctx.rng.range(0, 3));
        const u32 count = u32(ctx.rng.range(0, 6));  // 0 covers the empty case
        const u32 ctxw = u32(ctx.rng.range(0, 0xFFFFFFFF));
        for (u32 p = records; p < records + 0x100; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        std::vector<u8> port = base;
        s_rec_log.clear();
        const u32 ours =
            fight::find_first_failing_record(port, ctxw, records, count, stride, 0x350000,
                                             fight::RecordPredHooks{rec_pred});
        std::vector<u32> log_orig;
        ee.hle(0x350000, [&](Ee& e) {  // the predicate pointer, same rule as rec_pred
            const u32 rec = e.g32(4);
            log_orig.push_back(0x350000);
            log_orig.push_back(rec);
            log_orig.push_back(e.g32(5));
            e.set32(2, e.r32(rec) & 1u);
        });
        const u64 orig = ee.call(0x00206790, {Arg::integer(ctxw), Arg::ptr(records),
                                              Arg::integer(count), Arg::integer(stride),
                                              Arg::ptr(0x350000)})
                             .v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(s32(ours))), [&] { return "ret"; });
        ctx.expect_eq(log_orig.size(), s_rec_log.size(), [&] { return "log size"; });
        for (size_t i = 0; i < std::min(log_orig.size(), s_rec_log.size()); i++)
            ctx.expect_eq(log_orig[i], s_rec_log[i], [&] { return "log word " + std::to_string(i); });
        for (u32 p = 0; p < 0x359000; p++)  // the routine itself writes no RAM
            ctx.expect_eq(base[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_meter_tiebreak_draw, "fn_001EAFE8 vs t4r::fight::flow_meter_tiebreak_draw") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 meter = ctx.rng.chance(0.25)          ? 0u
                          : ctx.rng.chance(0.33f)       ? u32(ctx.rng.range(1, 9))
                          : ctx.rng.chance(0.5f)        ? u32(ctx.rng.range(10, 99))
                                                        : u32(ctx.rng.range(100, 0xFFFFFFFF));
        const u32 winner = ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF));
        const u32 a0 = u32(ctx.rng.range(0, 0xFFFFFFFF)), a1 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(0x357864, meter);   // the meter snapshot
        ee.w32(0x357D60, winner);  // the tie-break winner
        s_meter_ret = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        std::vector<u8> port = base;
        s_meter_log.clear();
        const u32 ours = fight::flow_meter_tiebreak_draw(port, fight::HudDrawHooks{meter_hook});
        std::vector<u32> log_orig;
        ee.hle(0x1F2100, [&](Ee& e) {  // the unported drawer: log the call, return the dirty value
            log_orig.push_back(0x1F2100);
            for (u32 i = 0; i < 3; i++) log_orig.push_back(e.g32(4 + int(i)));
            e.set32(2, s_meter_ret);
        });
        const u64 orig = ee.call(0x001EAFE8, {Arg::integer(a0), Arg::integer(a1)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(s32(ours))), [&] { return "ret"; });
        ctx.expect_eq(log_orig.size(), s_meter_log.size(), [&] { return "log size"; });
        for (size_t i = 0; i < std::min(log_orig.size(), s_meter_log.size()); i++)
            ctx.expect_eq(log_orig[i], s_meter_log[i], [&] { return "log word " + std::to_string(i); });
        for (u32 p = 0; p < 0x359000; p++)  // the routine itself writes no RAM
            ctx.expect_eq(base[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_get_357d60, "fn_00197AD8 vs t4r::fight::flow_get_357d60") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D60, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        const u64 orig = u32(ee.call(0x00197AD8, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357d60(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_play, "fn_00197A58 vs t4r::fight::flow_set_play") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D90, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x00197A58, {Arg::integer(v)});
        const u64 orig = ee.r32(0x357D90);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_play(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x357D90), [&] { return "word"; });
    }
}

DIFF_TEST(flow_submode, "fn_00197A28 vs t4r::fight::flow_submode") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D44, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00197A28, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_submode(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_submode, "fn_00197A18 vs t4r::fight::flow_set_submode") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D48, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x00197A18, {Arg::integer(v)});
        const u64 orig = ee.r32(0x357D48);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_submode(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x357D48), [&] { return "word"; });
    }
}

DIFF_TEST(flow_mode, "fn_001978A0 vs t4r::fight::flow_mode") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D38, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001978A0, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_mode(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(deref_u32, "fn_00257D70 vs t4r::fight::deref_u32") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 addr = 0x1000 + 4 * u32(ctx.rng.range(0, 0x10000));
        const u32 v = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(addr, v);
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00257D70, {Arg::integer(addr)}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::deref_u32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_357afc, "fn_0024F078 vs t4r::fight::flow_clear_357afc") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357AFC, u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.call(0x0024F078, {});
        const u64 orig = ee.r32(0x357AFC);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_357afc(ram);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x357AFC), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_357384, "fn_00248490 vs t4r::fight::flow_clear_357384") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357384, u32(ctx.rng.range(1, 0xFFFFFFFF)));
        ee.call(0x00248490, {});
        const u64 orig = ee.r32(0x357384);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_357384(ram);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x357384), [&] { return "word"; });
    }
}

DIFF_TEST(sound_70_gate_356efc, "fn_00222F80 vs t4r::fight::sound_70_gate_356efc") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 buf = 0x340000;  // outside .text
        ee.w32(0x357A00, buf);
        ee.w32(0x357A04, u32(ctx.rng.range(0, 0x7D)));
        ee.w32(0x356EFC, ctx.rng.chance(0.5) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF)));
        for (u32 k = 0; k < 10; k++) ee.w8(buf + k, u8(ctx.rng.range(0, 255)));
        const u32 a = ctx.rng.chance(0.5) ? u32(ctx.rng.range(-0x8000, -1))
                                          : u32(ctx.rng.range(0, 0x7FFF));
        const u32 b = u32(ctx.rng.range(-0x8000, 0x7FFF)), c = u32(ctx.rng.range(0, 255));
        std::vector<u8> ram(0x359000);  // snapshot before: the original moves the write pointer
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00222F80, {Arg::integer(s64(s32(a))), Arg::integer(s64(s32(b))),
                             Arg::integer(s64(s32(c)))});
        fight::sound_70_gate_356efc(ram, a, b, c);
        ctx.sample();
        for (u32 k = 0; k < 10; k++)
            ctx.expect_eq(ee.r8(buf + k), rd8(ByteSpan(ram), buf + k), [&] { return "byte"; });
        for (const u32 addr : {0x356EFCu, 0x357A00u, 0x357A04u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(sound_cmd_70_emit, "fn_00222E50 vs t4r::fight::sound_cmd_emit_s16_2") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 buf = 0x340000;  // outside .text
        ee.w32(0x357A00, buf);
        ee.w32(0x357A04, u32(ctx.rng.range(0, 0x7D)));
        for (u32 k = 0; k < 10; k++) ee.w8(buf + k, u8(ctx.rng.range(0, 255)));
        const u32 n = u32(ctx.rng.range(0, 255));
        const u32 v1 = u32(ctx.rng.range(-0x8000, 0x7FFF)), v2 = u32(ctx.rng.range(-0x8000, 0x7FFF));
        std::vector<u8> ram(0x359000);  // snapshot before: the original moves the write pointer
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00222E50, {Arg::integer(s64(s32(n))), Arg::integer(s64(s32(v1))),
                             Arg::integer(s64(s32(v2)))});
        fight::sound_cmd_emit_s16_2(ram, n, v1, v2);
        ctx.sample();
        for (u32 k = 0; k < 10; k++)  // +5.. catches writes past the five bytes
            ctx.expect_eq(ee.r8(buf + k), rd8(ByteSpan(ram), buf + k), [&] { return "byte"; });
        for (const u32 addr : {0x357A00u, 0x357A04u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(sound_cmd_40_emit, "fn_00222D48 vs t4r::fight::sound_cmd_emit_3 (0x40)") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 buf = 0x340000;  // outside .text
        ee.w32(0x357A00, buf);
        ee.w32(0x357A04, u32(ctx.rng.range(0, 0x7D)));
        for (u32 k = 0; k < 8; k++) ee.w8(buf + k, u8(ctx.rng.range(0, 255)));
        const u32 a[4] = {u32(ctx.rng.range(0, 255)), u32(ctx.rng.range(0, 255)),
                          u32(ctx.rng.range(0, 255)), u32(ctx.rng.range(0, 255))};
        std::vector<u8> ram(0x359000);  // snapshot before: the original moves the write pointer
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00222D48, {Arg::integer(a[0]), Arg::integer(a[1]), Arg::integer(a[2]),
                             Arg::integer(a[3])});
        fight::sound_cmd_emit_3(ram, 0x40, a[0], a[1], a[2], a[3]);
        ctx.sample();
        for (u32 k = 0; k < 8; k++)  // +4.. catches writes past the four bytes
            ctx.expect_eq(ee.r8(buf + k), rd8(ByteSpan(ram), buf + k), [&] { return "byte"; });
        for (const u32 addr : {0x357A00u, 0x357A04u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(sound_cmd_50_emit, "fn_00222D90 vs t4r::fight::sound_cmd_emit_3 (0x50)") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 buf = 0x340000;  // outside .text
        ee.w32(0x357A00, buf);
        ee.w32(0x357A04, u32(ctx.rng.range(0, 0x7D)));
        for (u32 k = 0; k < 8; k++) ee.w8(buf + k, u8(ctx.rng.range(0, 255)));
        const u32 a[4] = {u32(ctx.rng.range(0, 255)), u32(ctx.rng.range(0, 255)),
                          u32(ctx.rng.range(0, 255)), u32(ctx.rng.range(0, 255))};
        std::vector<u8> ram(0x359000);  // snapshot before: the original moves the write pointer
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00222D90, {Arg::integer(a[0]), Arg::integer(a[1]), Arg::integer(a[2]),
                             Arg::integer(a[3])});
        fight::sound_cmd_emit_3(ram, 0x50, a[0], a[1], a[2], a[3]);
        ctx.sample();
        for (u32 k = 0; k < 8; k++)
            ctx.expect_eq(ee.r8(buf + k), rd8(ByteSpan(ram), buf + k), [&] { return "byte"; });
        for (const u32 addr : {0x357A00u, 0x357A04u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
    }
}

DIFF_TEST(sound_channel_index, "fn_00223D48 vs t4r::fight::sound_channel_index") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 k = 0; k < 0x24; k++)
            ee.w16(0x1CCA6B8u + 0xC * k, u16(ctx.rng.range(0, 8)));
        const u32 id = ctx.rng.chance(0.1) ? 0x10000u + u32(ctx.rng.range(0, 8))
                                           : u32(ctx.rng.range(0, 10));  // 9 is absent
        const u64 orig = ee.call(0x00223D48, {Arg::integer(s64(s32(id)))}).v0.lo;
        std::vector<u8> ram(0x1CCB000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(fight::sound_channel_index(ByteSpan(ram), id))),
                      [&] { return "index"; });
    }
}

DIFF_TEST(sound_channel_index_10, "fn_00223CF0 vs t4r::fight::sound_channel_index_10") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 k = 0; k < 0x24; k++)
            ee.w16(0x1CCA6B8u + 0xC * k, u16(ctx.rng.chance(0.2) ? 10 : ctx.rng.range(0, 8)));
        const u64 orig = ee.call(0x00223CF0, {}).v0.lo;
        std::vector<u8> ram(0x1CCB000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(fight::sound_channel_index_10(ByteSpan(ram)))),
                      [&] { return "index"; });
    }
}

DIFF_TEST(sound_channel_find_free, "fn_00223C88 vs t4r::fight::sound_channel_find_free") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const s32 free_at = ctx.rng.range(0, 36);  // 36 leaves the table full
        for (u32 k = 0; k < 36; k++) {
            const u32 e = 0x1CCA6B8u + 0xC * k;
            const bool free = s32(k) == free_at;
            const bool half = !free && ctx.rng.chance(0.3);  // one of the two words zero
            ee.w16(e, u16(free || (half && ctx.rng.chance(0.5)) ? 0 : ctx.rng.range(1, 0xFFFF)));
            ee.w16(e + 0xA,
                   u16(free || (half && !ctx.rng.chance(0.5)) ? 0 : ctx.rng.range(1, 0xFFFF)));
        }
        const u64 orig = ee.call(0x00223C88, {}).v0.lo;
        std::vector<u8> ram(0x1CCB000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(fight::sound_channel_find_free(ByteSpan(ram)))),
                      [&] { return "index"; });
    }
}

DIFF_TEST(sound_channel_query, "fn_00223D90 vs t4r::fight::sound_channel_query") {
    ctx.iterations = std::min(ctx.iterations, 800);
    std::vector<u8> ram(0x1CCB000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 k = 0; k < 36; k++) {  // small ids so the three queries hit often
            const u32 e = 0x1CCA6B8u + 0xC * k;
            ee.w16(e, u16(r.range(0, 12)));
            ee.w16(e + 0xA, u16(r.range(0, 3)));
        }
        const u32 id = r.chance(0.8) ? u32(r.range(0, 20)) : u32(r.range(0, 0x40));
        const u32 flags = u32(r.range(0, 3));
        ee.read_bytes(0x31B0B0, ram.data() + 0x31B0B0, 0x50);  // the jump table
        ee.read_bytes(0x1CCA6B8, ram.data() + 0x1CCA6B8, 36 * 0xC);
        const CallResult orig = ee.call(0x00223D90, {Arg::integer(id), Arg::integer(flags)});
        const s32 ours = fight::sound_channel_query(ram, id, flags);
        ctx.sample();
        ctx.expect_eq(u64(s64(orig.v0_s32())), u64(s64(ours)), [&] {
            return "id=" + std::to_string(id) + " flags=" + std::to_string(flags);
        });
    }
}

DIFF_TEST(sound_voice_trigger, "fn_00224A48 vs t4r::fight::sound_voice_trigger") {
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> ram(0x1CCB000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x357A00, 0x340000);  // the command stream lands at 0x340000
        ee.w32(0x357A04, 0);
        ee.w32(0x357D38, u32(r.range(0, 8)));  // flow_mode
        ee.w32(0x356C08, u32(r.chance(0.4) ? 1 : r.range(0, 3)));  // the collision-off flag
        for (u32 a = 0x1CCA468; a < 0x1CCA4A8; a += 4)  // the kind table
            ee.w32(a, u32(r.range(0, 60)));
        for (u32 a = 0x1CCA6B8; a < 0x1CCB000; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 packed = r.chance(0.6) ? u32(r.range(1, 50) << 8 | r.range(0, 0xFF))
                                         : u32(r.range(0, 0xFFFF));
        const u32 record = r.chance(0.15) ? 0 : u32(r.range(0, 0x30));
        const u32 flags = u32(r.range(0, 3));
        const auto grab = [&](u32 from, u32 to) {
            ee.read_bytes(from, ram.data() + from, to - from);
        };
        grab(0x340000, 0x340100);
        grab(0x356C08, 0x356C0C);
        grab(0x357A00, 0x357A08);
        grab(0x357D38, 0x357D3C);
        grab(0x1CCA468, 0x1CCB000);
        const CallResult orig =
            ee.call(0x00224A48, {Arg::integer(0), Arg::integer(packed), Arg::integer(record),
                                 Arg::integer(flags)});
        const s32 ours = fight::sound_voice_trigger(ram, 0, packed, record, flags);
        ctx.sample();
        ctx.expect_eq(u64(s64(orig.v0_s32())), u64(s64(ours)), [&] { return "v0"; });
        const auto cmp = [&](u32 from, u32 to) {
            for (u32 a = from; a < to; a += 4)
                ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a),
                              [&] { return "word @" + hex32(a); });
        };
        cmp(0x340000, 0x340100);
        cmp(0x356C08, 0x356C0C);
        cmp(0x357A00, 0x357A08);
        cmp(0x357D38, 0x357D3C);
        cmp(0x1CCA468, 0x1CCB000);
    }
}

DIFF_TEST(flow_rand_u16_pick, "fn_002240B8 vs t4r::fight::flow_rand_u16_pick") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 block = 0x344000, tbl = 0x342000, sel = 0x341000;  // outside .text
        ee.w32(0x304B94, block);                       // the libc block holding the LCG state
        ee.w32(block + 0x58, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CCA8D0, sel);                        // the selector block for i >= 7
        ee.w32(sel + 0x10, u32(ctx.rng.range(0, 9)));
        for (u32 k = 0; k < 16; k++) ee.w16(tbl + 2 * k, u16(ctx.rng.range(0, 0xFFFF)));
        for (u32 idx = 0; idx < 10; idx++)
            for (u32 j = 0; j < 2; j++) {
                ee.w32(0x31D1E4 + 0x14 * idx + 8 * j, u32(ctx.rng.range(0, 8)));
                ee.w32(0x31D1E4 + 0x14 * idx + 8 * j + 4, tbl);
            }
        const u32 i = u32(ctx.rng.range(0, 10)), j = u32(ctx.rng.range(0, 1));
        std::vector<u8> ram(0x1CCB000);  // snapshot before: both advance the LCG state
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x002240B8, {Arg::ptr(0), Arg::integer(i),
                                                  Arg::integer(j)})
                                 .v0.lo);
        const u32 ours = fight::flow_rand_u16_pick(ram, i, j);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.expect_eq(ee.r32(block + 0x58), rd32(ByteSpan(ram), block + 0x58),
                      [&] { return "lcg state"; });
    }
}

DIFF_TEST(flow_copy_e00_538_all, "fn_001BFB28 vs t4r::fight::flow_copy_e00_538_all") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches the fighter structs
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = ctx.rng.chance(0.2) ? 0u
                      : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                            : u32(ctx.rng.range(1, 4));
        ee.w32(0x2A9420, 0x340000);  // the two tracked fighters
        ee.w32(0x2A9424, 0x341000);
        ee.w32(0x2A9428, 0x360000);  // fighter_at(0), stride 0xF20
        for (u32 p = 0x340000; p < 0x370000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x3560E0, n);  // after the randomiser: 0x3560E0 lies inside the fighter region
        std::vector<u8> base(0x370000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes fighters
        ee.call(0x001BFB28, {});
        std::vector<u8> orig(0x370000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_copy_e00_538_all(port);
        ctx.sample();
        for (u32 p = 0; p < 0x370000; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_hurtbox_build_all, "fn_001B4BC8 vs t4r::fight::flow_hurtbox_build_all") {
    // The span must reach hurtbox_build's offset table at 0x1CE6600 (as in its own diff test),
    // so iterations are capped to stay fast.
    constexpr u32 kWin = 0x370000, kTab = 0x1CE6600, kBig = 0x1CE7F00;
    ctx.iterations = std::min(ctx.iterations, 40);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = ctx.rng.chance(0.2) ? 0u
                      : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                            : u32(ctx.rng.range(1, 4));
        ee.w32(0x2A9420, 0x340000);  // the two tracked fighters
        ee.w32(0x2A9424, 0x341000);
        ee.w32(0x2A9428, 0x360000);  // fighter_at(0), stride 0xF20
        for (u32 p = 0x340000; p < kWin; p += 4) ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // Shared read-only blocks hurtbox_build walks (as in its own diff test).
        ee.w32(0x1518C, 0x16000);  // skeleton; bones at +id*0x90+0x70, matrix at +0x700
        for (u32 o = 0; o < 0x3F00; o += 4) ee.w32(0x16000 + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1A024, 0x1B000);  // node array; world points at +idx*0x40+0x30
        for (u32 o = 0; o < 0x1100; o += 4) ee.w32(0x1B000 + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 i = 0; i < 111; i++)  // fn_1B4F08's id->node map, indices kept small
            ee.w16(0x2B0AC8 + 2 * i, u16(ctx.rng.range(0, 0x3F)));
        for (u32 o = 0; o < kBig - kTab; o += 4) ee.w32(kTab + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // Pass mode 0 (skeleton) with a box list inside each fighter — two bone ids per entry,
        // 0 = none — so the callee really writes and a wrong walk would show.
        const u32 fighters[6] = {0x340000, 0x341000, 0x360000, 0x360000 + 0xF20, 0x360000 + 2 * 0xF20,
                                 0x360000 + 3 * 0xF20};
        for (const u32 f : fighters) {
            ee.w32(f + 0x4C, 0);
            ee.w16(f + 0x40, u16(ctx.rng.chance(0.5) ? 4 : ctx.rng.range(0, 8)));  // 4: matrix path
            ee.w16(f + 0x3E, u16(ctx.rng.range(0, 7)));  // character index, kept small
            ee.w8(f + 0x17D, u8(ctx.rng.range(0, 31)));
            ee.w32(f + 0xC0, f + 0x900);  // the box list header; entries at +0x2C
            for (u32 i = 0; i < 32; i++)
                for (u32 k = 0; k < 2; k++)
                    ee.w8(f + 0x92C + 2 * i + k, u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(1, 0x72)));
            ee.w32(f + 0xF08, 0x15000);  // the shared skeleton
            ee.w32(f + 0xF0C, 0x1A000);  // the shared node array
        }
        ee.w32(0x3560E0, n);  // after the randomiser: 0x3560E0 lies inside the fighter region
        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes fighters
        ee.call(0x001B4BC8, {});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_hurtbox_build_all(port);
        ctx.sample();
        for (u32 p = 0; p < kBig; p++) {
            if (p >= kWin && p < kTab) p = kTab - 1;  // compare the fighters' window and the table
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
        }
    }
}

DIFF_TEST(flow_hitbox_build_all, "fn_001B4B40 vs t4r::fight::flow_hitbox_build_all") {
    // The span must reach hitbox_build's offset table at 0x1CE6600 (as in its own diff test),
    // so iterations are capped to stay fast.
    constexpr u32 kWin = 0x370000, kTab = 0x1CE6600, kBig = 0x1CE7F00;
    ctx.iterations = std::min(ctx.iterations, 40);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = ctx.rng.chance(0.2) ? 0u
                      : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                            : u32(ctx.rng.range(1, 4));
        ee.w32(0x2A9420, 0x340000);  // the two tracked fighters
        ee.w32(0x2A9424, 0x341000);
        ee.w32(0x2A9428, 0x360000);  // fighter_at(0), stride 0xF20
        for (u32 p = 0x340000; p < kWin; p += 4) ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // Shared read-only blocks hitbox_build walks (as in its own diff test).
        ee.w32(0x1518C, 0x16000);  // skeleton; bone world points at +id*0x90+0x70
        for (u32 o = 0; o < 0x3F00; o += 4) ee.w32(0x16000 + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1A024, 0x1B000);  // node array; world points at +idx*0x40+0x30
        for (u32 o = 0; o < 0x1100; o += 4) ee.w32(0x1B000 + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 i = 0; i < 111; i++)  // fn_1B4F08's id->node map, indices kept small
            ee.w16(0x2B0AC8 + 2 * i, u16(ctx.rng.range(0, 0x3F)));
        for (u32 o = 0; o < kBig - kTab; o += 4) ee.w32(kTab + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // Pass mode 0 (move record) with a box list inside each fighter, so the callee really
        // writes and a wrong walk would show. Fields as in hitbox_build's own diff test.
        const u32 fighters[6] = {0x340000, 0x341000, 0x360000, 0x360000 + 0xF20, 0x360000 + 2 * 0xF20,
                                 0x360000 + 3 * 0xF20};
        for (const u32 f : fighters) {
            ee.w32(f + 0x4C, 0);
            ee.w16(f + 0x3E, u16(ctx.rng.range(0, 7)));  // character index, kept small
            ee.w8(f + 0x17D, u8(ctx.rng.range(0, 31)));
            ee.w32(f + 0xC0, f + 0x900);  // the box list header; entries at +0x2C
            for (u32 i = 0; i < 32; i++) {
                const u32 id = ctx.rng.chance(0.3) ? u32(ctx.rng.range(0x6F, 0x72))
                                                   : u32(ctx.rng.range(0, 0x6E));
                ee.w8(f + 0x92C + 2 * i, u8(id));
                ee.w8(f + 0x92C + 2 * i + 1, u8(ctx.rng.chance(0.25) ? 1 : 0));  // skip flag
            }
            ee.w32(f + 0xF08, 0x15000);  // the shared skeleton
            ee.w32(f + 0xF0C, 0x1A000);  // the shared node array
        }
        ee.w32(0x3560E0, n);  // after the randomiser: 0x3560E0 lies inside the fighter region
        std::vector<u8> base(kBig);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes fighters
        ee.call(0x001B4B40, {});
        std::vector<u8> orig(kBig);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_hitbox_build_all(port);
        ctx.sample();
        for (u32 p = 0; p < kBig; p++) {
            if (p >= kWin && p < kTab) p = kTab - 1;  // compare the fighters' window and the table
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
        }
    }
}

DIFF_TEST(flow_diff_33c_348_all, "fn_001B0DF0 vs t4r::fight::flow_diff_33c_348_all") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches the fighter structs
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = ctx.rng.chance(0.2) ? 0u
                      : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                            : u32(ctx.rng.range(1, 4));
        ee.w32(0x2A9420, 0x340000);  // the two tracked fighters
        ee.w32(0x2A9424, 0x341000);
        ee.w32(0x2A9428, 0x360000);  // fighter_at(0), stride 0xF20
        for (u32 p = 0x340000; p < 0x370000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x3560E0, n);  // after the randomiser: 0x3560E0 lies inside the fighter region
        std::vector<u8> base(0x370000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes fighters
        ee.call(0x001B0DF0, {});
        std::vector<u8> orig(0x370000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_diff_33c_348_all(port);
        ctx.sample();
        for (u32 p = 0; p < 0x370000; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_pos_delta_all, "fn_001B0D68 vs t4r::fight::flow_pos_delta_all") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches the fighter structs
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = ctx.rng.chance(0.2) ? 0u
                      : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                            : u32(ctx.rng.range(1, 4));
        ee.w32(0x2A9420, 0x340000);  // the two tracked fighters
        ee.w32(0x2A9424, 0x341000);
        ee.w32(0x2A9428, 0x360000);  // fighter_at(0), stride 0xF20
        for (u32 p = 0x340000; p < 0x370000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x3560E0, n);  // after the randomiser: 0x3560E0 lies inside the fighter region
        std::vector<u8> base(0x370000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes fighters
        ee.call(0x001B0D68, {});
        std::vector<u8> orig(0x370000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_pos_delta_all(port);
        ctx.sample();
        for (u32 p = 0; p < 0x370000; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_clear_hit_bytes_all, "fn_001A6C18 vs t4r::fight::flow_clear_hit_bytes_all") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches the fighter structs
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = ctx.rng.chance(0.2) ? 0u
                      : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                            : u32(ctx.rng.range(1, 4));
        ee.w32(0x2A9420, 0x340000);  // the two tracked fighters
        ee.w32(0x2A9424, 0x341000);
        ee.w32(0x2A9428, 0x360000);  // fighter_at(0), stride 0xF20
        for (u32 p = 0x340000; p < 0x370000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x3560E0, n);  // after the randomiser: 0x3560E0 lies inside the fighter region
        std::vector<u8> base(0x370000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes fighters
        ee.call(0x001A6C18, {});
        std::vector<u8> orig(0x370000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_clear_hit_bytes_all(port);
        ctx.sample();
        for (u32 p = 0; p < 0x370000; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_reset_hit_slots_all, "fn_001A6B90 vs t4r::fight::flow_reset_hit_slots_all") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches the fighter structs
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 n = ctx.rng.chance(0.2) ? 0u
                      : ctx.rng.chance(0.1) ? 0xFFFFFFFFu
                                            : u32(ctx.rng.range(1, 4));
        ee.w32(0x2A9420, 0x340000);  // the two tracked fighters
        ee.w32(0x2A9424, 0x341000);
        ee.w32(0x2A9428, 0x360000);  // fighter_at(0), stride 0xF20
        for (u32 p = 0x340000; p < 0x370000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x3560E0, n);  // after the randomiser: 0x3560E0 lies inside the fighter region
        std::vector<u8> base(0x370000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes fighters
        ee.call(0x001A6B90, {});
        std::vector<u8> orig(0x370000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_reset_hit_slots_all(port);
        ctx.sample();
        for (u32 p = 0; p < 0x370000; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_fill_1d83e90, "fn_00266908 vs t4r::fight::flow_fill_1d83e90") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches past the 97-word array
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000;  // outside .text, 4-aligned
        ee.w32(o + 0x28, u32(ctx.rng.range(0, 6)));  // the obj_find_by_54 list
        for (u32 k = 0; k < 8; k++) {
            ee.w32(o + 0x30 + 4 * k, 0x350000 + 0x100 * k);
            ee.w32(0x350000 + 0x100 * k + 0x54, u32(ctx.rng.range(0, 8)));
        }
        for (u32 k = 0; k < 97; k++)  // the key table, small keys so matches happen
            ee.w16(0x32CA80 + 2 * k, u16(ctx.rng.range(0, 8)));
        std::vector<u8> base(0x1D85000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes the array
        ee.call(0x00266908, {Arg::ptr(o)});
        std::vector<u8> orig(0x1D85000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_fill_1d83e90(port, o);
        ctx.sample();
        for (u32 p = 0x1D83E90; p < 0x1D83E90 + 4 * 97; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_eq_0_1_3, "fn_00225108 vs t4r::fight::flow_eq_0_1_3") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357D38, ctx.rng.chance(0.5) ? 6u : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        static constexpr u32 kVals[] = {0u, 1u, 2u, 3u, 4u, 7u, 0x80000000u, 0xFFFFFFFFu};
        const u32 a0 = kVals[u32(ctx.rng.range(0, 7))];
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x00225108, {Arg::integer(s64(s32(a0)))}).v0.lo;
        const u32 ours = fight::flow_eq_0_1_3(ByteSpan(ram), a0);
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(s32(ours))), [&] { return "ret"; });
    }
}

DIFF_TEST(flow_rand_u16_row, "fn_00224038 vs t4r::fight::flow_rand_u16_row") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 block = 0x344000, sel = 0x341000;  // outside .text
        ee.w32(0x304B94, block);                     // the libc block holding the LCG state
        ee.w32(block + 0x58, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CCA8D0, sel);                      // the selector block for group >= 7
        ee.w32(sel + 0x10, u32(ctx.rng.range(0, 9)));
        for (u32 k = 0; k < 0x80; k++)               // the u16 table at 0x31B6D0
            ee.w16(0x31B6D0 + 2 * k, u16(ctx.rng.range(0, 0xFFFF)));
        const u32 group = ctx.rng.chance(0.5) ? u32(ctx.rng.range(0, 6))
                                              : u32(ctx.rng.range(7, 2000));
        std::vector<u8> ram(0x1CCB000);  // snapshot before: both advance the LCG state
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 orig = u32(ee.call(0x00224038, {Arg::ptr(0), Arg::integer(s64(s32(group)))}).v0.lo);
        const u32 ours = fight::flow_rand_u16_row(ram, group);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.expect_eq(ee.r32(block + 0x58), rd32(ByteSpan(ram), block + 0x58),
                      [&] { return "lcg state"; });
    }
}

DIFF_TEST(sound_channels_free, "fn_00224508 vs t4r::fight::sound_channels_free") {
    constexpr u32 kTab = 0x1CCA6B8, kCount = 0x1CCA8D8, kWp = 0x1CCA8E4;
    constexpr u32 kLo = 0x1CC0000, kHi = 0x1CCC000, kBuf = 0x100000, kBufEnd = 0x100200;
    std::vector<u8> port(kHi);  // the queue and the table both sit at 0x1CC…
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kLo; a < kHi; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kBuf; a < kBufEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 36; k++) ee.w16(kTab + 12 * k, u16(r.range(0, 16)));
        ee.w32(kCount, u32(r.range(0, 15)));
        ee.w32(kWp, kBuf + 8 * u32(r.range(0, 11)));
        const u32 id = u32(r.range(0, 17));
        std::vector<u8> base0(kHi - kLo), base1(kBufEnd - kBuf);
        ee.read_bytes(kLo, base0.data(), base0.size());  // snapshot before: the original writes
        ee.read_bytes(kBuf, base1.data(), base1.size());
        ee.call(0x00224508, {Arg::integer(id)});
        std::copy(base0.begin(), base0.end(), port.begin() + kLo);
        std::copy(base1.begin(), base1.end(), port.begin() + kBuf);
        fight::sound_channels_free(port, id);
        ctx.sample();
        for (u32 q = kLo; q < kHi; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kBuf; q < kBufEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sound_channels_free_8_9, "fn_00224BA8 vs t4r::fight::sound_channels_free_8_9") {
    constexpr u32 kTab = 0x1CCA6B8, kCount = 0x1CCA8D8, kWp = 0x1CCA8E4;
    constexpr u32 kLo = 0x1CC0000, kHi = 0x1CCC000, kBuf = 0x100000, kBufEnd = 0x100200;
    std::vector<u8> port(kHi);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kLo; a < kHi; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kBuf; a < kBufEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 36; k++) ee.w16(kTab + 12 * k, u16(r.range(6, 11)));  // ids 8 and 9 often
        ee.w32(kCount, u32(r.range(0, 15)));
        ee.w32(kWp, kBuf + 8 * u32(r.range(0, 11)));
        std::vector<u8> base0(kHi - kLo), base1(kBufEnd - kBuf);
        ee.read_bytes(kLo, base0.data(), base0.size());
        ee.read_bytes(kBuf, base1.data(), base1.size());
        ee.call(0x00224BA8, {});
        std::copy(base0.begin(), base0.end(), port.begin() + kLo);
        std::copy(base1.begin(), base1.end(), port.begin() + kBuf);
        fight::sound_channels_free_8_9(port);
        ctx.sample();
        for (u32 q = kLo; q < kHi; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kBuf; q < kBufEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sound_channels_free_batch,
          "fn_00224BD0 vs t4r::fight::sound_channels_free_batch") {
    constexpr u32 kTab = 0x1CCA6B8, kCount = 0x1CCA8D8, kWp = 0x1CCA8E4;
    constexpr u32 kLo = 0x1CC0000, kHi = 0x1CCC000, kBuf = 0x100000, kBufEnd = 0x100200;
    std::vector<u8> port(kHi);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kLo; a < kHi; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kBuf; a < kBufEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 36; k++) ee.w16(kTab + 12 * k, u16(r.range(1, 0x13)));
        ee.w32(kCount, u32(r.range(0, 15)));
        ee.w32(kWp, kBuf + 8 * u32(r.range(0, 11)));
        std::vector<u8> base0(kHi - kLo), base1(kBufEnd - kBuf);
        ee.read_bytes(kLo, base0.data(), base0.size());
        ee.read_bytes(kBuf, base1.data(), base1.size());
        ee.call(0x00224BD0, {});
        std::copy(base0.begin(), base0.end(), port.begin() + kLo);
        std::copy(base1.begin(), base1.end(), port.begin() + kBuf);
        fight::sound_channels_free_batch(port);
        ctx.sample();
        for (u32 q = kLo; q < kHi; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kBuf; q < kBufEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sound_channels_queue_id, "fn_002245F8 vs t4r::fight::sound_channels_queue_id") {
    ctx.iterations = std::min(ctx.iterations, 400);
    constexpr u32 kTab = 0x1CCA6B8, kCount = 0x1CCA8DC, kWp = 0x1CCA8E8;
    constexpr u32 kLo = 0x1CC0000, kHi = 0x1CCC000, kBuf = 0x100000, kBufEnd = 0x100200;
    auto fb = [](float f) { u32 v; std::memcpy(&v, &f, 4); return v; };
    std::vector<u8> port(kHi);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kLo; a < kHi; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kBuf; a < kBufEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 36; k++) {  // the in-use field and the id (the two words at +6/+8 stay random)
            ee.w16(kTab + 12 * k, u16(r.range(0, 2)));
            ee.w16(kTab + 12 * k + 2, u16(r.range(0, 6)));
        }
        ee.w32(kCount, u32(r.range(0, 15)));
        ee.w32(kWp, kBuf + 12 * u32(r.range(0, 11)));
        const u32 id = u32(r.range(0, 6));
        const auto fac = [&] {  // mostly inside [0, 1], sometimes outside it, NaN or negative
            switch (int(r.range(0, 5))) {
            case 0: return u32(r.range(0, 0xFFFFFFFF));
            case 1: return 0x3F800000u;
            case 2: return 0x7FC00000u;
            case 3: return 0xBF800000u;
            case 4: return fb(float(r.range(0, 999)) / 1000.f);
            default: return fb(float(r.range(-40, 40)) / 8.f);
            }
        };
        const u32 f12 = fac(), f13 = fac();
        std::vector<u8> base0(kHi - kLo), base1(kBufEnd - kBuf);
        ee.read_bytes(kLo, base0.data(), base0.size());
        ee.read_bytes(kBuf, base1.data(), base1.size());
        ee.call(0x002245F8, {Arg::integer(id), Arg::fbits(f12), Arg::fbits(f13)});
        std::copy(base0.begin(), base0.end(), port.begin() + kLo);
        std::copy(base1.begin(), base1.end(), port.begin() + kBuf);
        fight::sound_channels_queue_id(port, id, f12, f13);
        ctx.sample();
        for (u32 q = kLo; q < kHi; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kBuf; q < kBufEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sound_channels_queue_scaled,
          "fn_002246E8 vs t4r::fight::sound_channels_queue_scaled") {
    ctx.iterations = std::min(ctx.iterations, 400);
    constexpr u32 kTab = 0x1CCA6B8, kCount = 0x1CCA8DC, kWp = 0x1CCA8E8;
    constexpr u32 kLo = 0x1CC0000, kHi = 0x1CCC000, kBuf = 0x100000, kBufEnd = 0x100200;
    constexpr u32 kSc = 0x2CC700, kScEnd = 0x2CD000;
    auto fb = [](float f) { u32 v; std::memcpy(&v, &f, 4); return v; };
    std::vector<u8> port(kHi);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kLo; a < kHi; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kBuf; a < kBufEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kSc; a < kScEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 36; k++) {
            ee.w16(kTab + 12 * k, u16(r.range(0, 2)));
            ee.w16(kTab + 12 * k + 2, u16(r.range(0, 6)));
        }
        ee.w32(kCount, u32(r.range(0, 15)));
        ee.w32(kWp, kBuf + 12 * u32(r.range(0, 11)));
        ee.w32(0x2CC79C, u32(r.range(-40, 40)));  // the int the scale converts
        ee.w32(0x2CC7AC, r.chance(0.3) ? u32(r.range(0, 0xFFFFFFFF))
                                       : fb(float(r.range(0, 999)) / 1000.f));
        const u32 id = u32(r.range(0, 6));  // 0 takes the early return
        const auto fac = [&] {
            switch (int(r.range(0, 5))) {
            case 0: return u32(r.range(0, 0xFFFFFFFF));
            case 1: return 0x3F800000u;
            case 2: return 0x7FC00000u;
            case 3: return 0xBF800000u;
            case 4: return fb(float(r.range(0, 999)) / 1000.f);
            default: return fb(float(r.range(-40, 40)) / 8.f);
            }
        };
        const u32 f12 = fac(), f13 = fac();
        std::vector<u8> base0(kHi - kLo), base1(kBufEnd - kBuf), base2(kScEnd - kSc);
        ee.read_bytes(kLo, base0.data(), base0.size());
        ee.read_bytes(kBuf, base1.data(), base1.size());
        ee.read_bytes(kSc, base2.data(), base2.size());
        ee.call(0x002246E8, {Arg::integer(id), Arg::fbits(f12), Arg::fbits(f13)});
        std::copy(base0.begin(), base0.end(), port.begin() + kLo);
        std::copy(base1.begin(), base1.end(), port.begin() + kBuf);
        std::copy(base2.begin(), base2.end(), port.begin() + kSc);
        fight::sound_channels_queue_scaled(port, id, f12, f13);
        ctx.sample();
        for (u32 q = kLo; q < kHi; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kBuf; q < kBufEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kSc; q < kScEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sound_channels_queue_at, "fn_002225F8 vs t4r::fight::sound_channels_queue_at") {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kTab = 0x1CCA6B8, kCount = 0x1CCA8DC, kWp = 0x1CCA8E8;
    constexpr u32 kLo = 0x1CC0000, kHi = 0x1CCC000, kBuf = 0x100000, kBufEnd = 0x100200;
    constexpr u32 kSc = 0x2CC700, kScEnd = 0x2CD000, kP = 0x358000, kPEnd = 0x359000;
    auto fb = [](float f) { u32 v; std::memcpy(&v, &f, 4); return v; };
    std::vector<u8> port(kHi);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kLo; a < kHi; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kBuf; a < kBufEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kSc; a < kScEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kP; a < kPEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 36; k++) {
            ee.w16(kTab + 12 * k, u16(r.range(0, 2)));
            ee.w16(kTab + 12 * k + 2, u16(r.range(0, 6)));
        }
        ee.w32(kCount, u32(r.range(0, 15)));
        ee.w32(kWp, kBuf + 12 * u32(r.range(0, 11)));
        ee.w32(0x2CC79C, u32(r.range(-40, 40)));
        ee.w32(0x2CC7AC, r.chance(0.3) ? u32(r.range(0, 0xFFFFFFFF))
                                       : fb(float(r.range(0, 999)) / 1000.f));
        ee.w16(kP + 4, u16(r.range(0, 6)));  // the id the wrapper reads in the jal delay slot
        std::vector<u8> base0(kHi - kLo), base1(kBufEnd - kBuf), base2(kScEnd - kSc);
        std::vector<u8> base3(kPEnd - kP);
        ee.read_bytes(kLo, base0.data(), base0.size());
        ee.read_bytes(kBuf, base1.data(), base1.size());
        ee.read_bytes(kSc, base2.data(), base2.size());
        ee.read_bytes(kP, base3.data(), base3.size());
        ee.call(0x002225F8, {Arg::ptr(kP)});
        std::copy(base0.begin(), base0.end(), port.begin() + kLo);
        std::copy(base1.begin(), base1.end(), port.begin() + kBuf);
        std::copy(base2.begin(), base2.end(), port.begin() + kSc);
        std::copy(base3.begin(), base3.end(), port.begin() + kP);
        fight::sound_channels_queue_at(port, kP);
        ctx.sample();
        for (u32 q = kLo; q < kHi; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kBuf; q < kBufEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kSc; q < kScEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kP; q < kPEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sound_channels_fade_line_dist,
          "fn_002224E8 vs t4r::fight::sound_channels_fade_line_dist") {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kTab = 0x1CCA6B8, kCount = 0x1CCA8DC, kWp = 0x1CCA8E8;
    constexpr u32 kLo = 0x1CC0000, kHi = 0x1CCC000, kBuf = 0x100000, kBufEnd = 0x100200;
    constexpr u32 kSc = 0x2CC700, kScEnd = 0x2CD000;
    constexpr u32 kTh = 0x3557D0, kThEnd = 0x355800, kRec = 0x358000, kRecEnd = 0x359000;
    constexpr u32 kScratch = 0x350000;  // the port's stand-in for the caller's stack
    auto fb = [](float f) { u32 v; std::memcpy(&v, &f, 4); return v; };
    std::vector<u8> port(kHi);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kLo; a < kHi; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kBuf; a < kBufEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kSc; a < kScEnd; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kRec; a < kRecEnd; a += 4)
            ee.w32(a, r.chance(0.15) ? u32(r.range(0, 0xFFFFFFFF))
                                     : fb(0.5f * float(s32(r.range(-60, 60)))));
        for (u32 a = kTh; a < kThEnd; a += 4)
            ee.w32(a, r.chance(0.2) ? u32(r.range(0, 0xFFFFFFFF))
                                    : fb(0.25f * float(s32(r.range(-20, 40)))));
        for (u32 k = 0; k < 36; k++) {
            ee.w16(kTab + 12 * k, u16(r.range(0, 2)));
            ee.w16(kTab + 12 * k + 2, u16(r.range(0, 6)));
        }
        ee.w32(kCount, u32(r.range(0, 15)));
        ee.w32(kWp, kBuf + 12 * u32(r.range(0, 11)));
        ee.w32(0x2CC79C, u32(r.range(-40, 40)));
        ee.w32(0x2CC7AC, r.chance(0.3) ? u32(r.range(0, 0xFFFFFFFF))
                                       : fb(float(r.range(0, 999)) / 1000.f));
        ee.w16(kRec + 4, u16(r.range(0, 6)));
        ee.w16(kRec + 6, u16(r.range(0, 6)));
        std::vector<u8> base0(kHi - kLo), base1(kBufEnd - kBuf), base2(kScEnd - kSc);
        std::vector<u8> base3(kThEnd - kTh), base4(kRecEnd - kRec);
        ee.read_bytes(kLo, base0.data(), base0.size());
        ee.read_bytes(kBuf, base1.data(), base1.size());
        ee.read_bytes(kSc, base2.data(), base2.size());
        ee.read_bytes(kTh, base3.data(), base3.size());
        ee.read_bytes(kRec, base4.data(), base4.size());
        ee.call(0x002224E8, {Arg::ptr(kRec)});
        std::copy(base0.begin(), base0.end(), port.begin() + kLo);
        std::copy(base1.begin(), base1.end(), port.begin() + kBuf);
        std::copy(base2.begin(), base2.end(), port.begin() + kSc);
        std::copy(base3.begin(), base3.end(), port.begin() + kTh);
        std::copy(base4.begin(), base4.end(), port.begin() + kRec);
        fight::sound_channels_fade_line_dist(port, kRec, kScratch);
        ctx.sample();
        for (u32 q = kLo; q < kHi; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kBuf; q < kBufEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kSc; q < kScEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kTh; q < kThEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kRec; q < kRecEnd; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sound_cmd_kind, "fn_002249E0 vs t4r::fight::sound_cmd_kind") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 k = 0; k < 4; k++) {  // the four records
            ee.w32(0x1CCA468u + 0x10 * k + 4, u32(ctx.rng.range(0, 6)));
            ee.w32(0x1CCA468u + 0x10 * k + 8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        const u32 id = u32(ctx.rng.range(0, 8));  // 7 and 8 hit the default kind 4
        ee.w32(0x1CCA4B0, u32(ctx.rng.range(5, 0xFFFFFFFF)));  // decoy: the default is not a load
        const u64 orig = ee.call(0x002249E0, {Arg::integer(id)}).v0.lo;
        std::vector<u8> ram(0x1CCB000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(s32(fight::sound_cmd_kind(ByteSpan(ram), id)))),
                      [&] { return "kind"; });
    }
}

DIFF_TEST(obj_flag_pack_11, "fn_001EE6B0 vs t4r::fight::obj_flag_pack_11") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x340000;  // outside .text, 4-aligned
        ee.w8(obj + 0x11, u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(0, 255)));
        u32 v[6];
        for (u32& x : v)
            x = ctx.rng.chance(0.25) ? u32(ctx.rng.range(0, 0xFFFFFFFF)) : u32(ctx.rng.range(0, 3));
        const auto arg = [](u32 x) { return Arg::integer(s64(s32(x))); };
        const u64 orig = ee.call(0x001EE6B0, {Arg::ptr(obj), arg(v[0]), arg(v[1]), arg(v[2]),
                                              arg(v[3]), arg(v[4]), arg(v[5])})
                             .v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::obj_flag_pack_11(ByteSpan(ram), obj, v[0], v[1], v[2], v[3],
                                                    v[4], v[5]),
                      [&] { return "v0"; });
    }
}

DIFF_TEST(text_icon_width, "fn_001DC5A0 vs t4r::fight::text_icon_width") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (const u32 a : {0x30CEB0u, 0x30CEC0u, 0x30CED0u, 0x30CEE0u, 0x30CEF0u, 0x30CF00u})
            ee.w16(a, u16(ctx.rng.range(0, 64)));
        const u32 code = ctx.rng.chance(0.75)
                             ? u32(std::vector<u32>{0x40, 0x4F, 0x54, 0x63, 0x64, 0x67, 0x74, 0x75,
                                                    0x76, 0x77}[size_t(ctx.rng.range(0, 9))])
                             : u32(ctx.rng.range(0, 0xFF));
        const u64 orig = ee.call(0x001DC5A0, {Arg::integer(s64(s32(code)))}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(fight::text_icon_width(ByteSpan(ram), code))),
                      [&] { return "width code=" + hex32(code); });
    }
}

DIFF_TEST(text_char_advance, "fn_0022C228 vs t4r::fight::text_char_advance") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 desc = 0x340000;  // outside .text, 4-aligned
        const bool table = ctx.rng.chance(0.5);
        ee.w32(desc, table ? 0x350000 : 0);
        ee.w8(desc + 4, u8(ctx.rng.range(0, 255)));
        for (u32 k = 0; k < 0x100; k++)
            ee.w8(0x350000 + k, u8(ctx.rng.range(0, 255)));
        for (const u32 a : {0x30CEB0u, 0x30CEC0u, 0x30CED0u, 0x30CEE0u, 0x30CEF0u, 0x30CF00u})
            ee.w16(a, u16(ctx.rng.range(0, 64)));
        const u32 code = ctx.rng.chance(0.25)
                             ? 0xF000u + u32(ctx.rng.range(0x40, 0x7F))
                             : (ctx.rng.chance(0.25) ? u32(ctx.rng.range(0x100, 0xFFFF))
                                                     : u32(ctx.rng.range(0, 0xFF)));
        const u64 orig =
            ee.call(0x0022C228, {Arg::ptr(desc), Arg::integer(s64(s32(code)))}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(fight::text_char_advance(ByteSpan(ram), desc, code))),
                      [&] { return "advance"; });
    }
}

DIFF_TEST(text_run_width, "fn_0022C2B0 vs t4r::fight::text_run_width") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 text = 0x340000;  // outside .text
        const u32 font = u32(ctx.rng.range(0, 9));
        const u32 len = u32(ctx.rng.range(0, 40));
        for (u32 k = 0; k < len; k++)  // random bytes: half carry the lead bit
            ee.w8(text + k, u8(ctx.rng.range(0, 255)));
        ee.w8(text + len, 0);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig =
            ee.call(0x0022C2B0, {Arg::integer(s64(s32(font))), Arg::ptr(text)}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::text_run_width(ram, font, text)),
                      [&] { return "width"; });
    }
}

DIFF_TEST(flow_text_spacing_div,
          "fn_00235488 vs t4r::fight::flow_text_spacing_div") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 r = 0x340000;  // outside .text, 4-aligned
        ee.w32(r + 0x10, u32(ctx.rng.range(-8, 8)));  // the count, often <= 0
        ee.w32(r + 0x14, u32(ctx.rng.range(0, 9)));   // the font
        const u32 len = u32(ctx.rng.range(0, 20));
        for (u32 k = 0; k < len; k++)  // the inline string at r+0x18
            ee.w8(r + 0x18 + k, u8(ctx.rng.range(0, 255)));
        ee.w8(r + 0x18 + len, 0);
        const u32 total = u32(ctx.rng.range(-4000, 4000));
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x00235488, {Arg::ptr(r), Arg::integer(s64(s32(total)))}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(fight::flow_text_spacing_div(ram, r, total))),
                      [&] { return "return"; });
        for (u32 a = r; a < r + 0x10; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a),
                          [&] { return "word @" + std::to_string(a); });
    }
}

DIFF_TEST(text_builder_flush, "fn_0022B6D0 vs t4r::fight::text_builder_flush") {
    std::vector<u8> ram(0x1CD2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x340000, rec = 0x1CD1000;  // outside .text, 4-aligned
        ee.w32(0x1CD07A0, rec);  // the text queue write address
        for (u32 a = b; a < b + 0x10; a += 4)
            if (ctx.rng.chance(0.7)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(b + 6, u8(ctx.rng.range(0, 8)));  // the font
        const u32 len = u32(ctx.rng.range(0, 24));
        for (u32 k = 0; k < len; k++)  // the accumulated string
            ee.w8(b + 0x14 + k, u8(ctx.rng.range(0, 255)));
        ee.w32(b + 0x10, b + 0x14 + len);  // the write cursor
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        const u64 orig = ee.call(0x0022B6D0, {Arg::ptr(b)}).v0.lo;
        const u64 ours = u64(s64(s32(fight::text_builder_flush(ram, b))));
        ctx.sample();
        ctx.expect_eq(orig, ours, [&] { return "return"; });
        const std::pair<u32, u32> regions[] = {
            {b, 0x40}, {0x1CD07A0, 8}, {rec, 0x100}, {0x357A54, 4}};
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 x = ee.r8(at + k);
                if (x != ram[at + k])
                    ctx.expect_eq(u64(x), u64(ram[at + k]),
                                  [&] { return "byte @" + std::to_string(at + k); });
            }
    }
}

DIFF_TEST(text_builder_flush_setters,
          "fn_0022B768..fn_0022B898 vs t4r::fight::text_builder_flush_set_*") {
    std::vector<u8> ram(0x1CD2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 b = 0x340000, rec = 0x1CD1000;  // outside .text, 4-aligned
        ee.w32(0x1CD07A0, rec);  // the text queue write address
        for (u32 a = b; a < b + 0x10; a += 4)
            if (ctx.rng.chance(0.7)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w8(b + 6, u8(ctx.rng.range(0, 8)));
        const u32 len = u32(ctx.rng.range(0, 24));
        for (u32 k = 0; k < len; k++)
            ee.w8(b + 0x14 + k, u8(ctx.rng.range(0, 255)));
        ee.w32(b + 0x10, b + 0x14 + len);
        const int which = int(ctx.rng.range(0, 5));
        const u32 v = which == 1 ? u32(ctx.rng.range(0, 255)) : u32(ctx.rng.range(0, 0x10000));
        static const u32 kFn[6] = {0x0022B768, 0x0022B7A0, 0x0022B7F0,
                                   0x0022B828, 0x0022B860, 0x0022B898};
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        const u64 orig = ee.call(kFn[which], {Arg::ptr(b), Arg::integer(s64(s32(v)))}).v0.lo;
        u64 ours = 0;
        switch (which) {
            case 0: ours = u32(fight::text_builder_flush_set_7(ram, b, v)); break;
            case 1: ours = u32(fight::text_builder_flush_set_font(ram, b, v)); break;
            case 2: ours = u32(fight::text_builder_flush_set_4(ram, b, v)); break;
            case 3: ours = u32(fight::text_builder_flush_set_x(ram, b, v)); break;
            case 4: ours = u32(fight::text_builder_flush_set_y(ram, b, v)); break;
            default: ours = u32(fight::text_builder_flush_set_8(ram, b, v)); break;
        }
        ctx.sample();
        ctx.expect_eq(orig, ours, [&] { return "return"; });
        const std::pair<u32, u32> regions[] = {
            {b, 0x40}, {0x1CD07A0, 8}, {rec, 0x100}, {0x357A54, 4}};
        for (auto [at, len2] : regions)
            for (u32 k = 0; k < len2; k++) {
                const u8 x = ee.r8(at + k);
                if (x != ram[at + k])
                    ctx.expect_eq(u64(x), u64(ram[at + k]),
                                  [&] { return "byte @" + std::to_string(at + k); });
            }
    }
}

DIFF_TEST(flow_record_place_by_0,
          "fn_00267548 vs t4r::fight::flow_record_place_by_0") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x340000, rec = 0x341000;  // outside .text, 4-aligned
        const u32 tag = u32(ctx.rng.range(0, 0x10));
        ee.w16(rec + 0, u16(tag));
        ee.w16(rec + 2, u16(ctx.rng.range(0, 8)));   // the wrap modulus m
        ee.w32(rec + 4, u32(ctx.rng.range(0, 0x40)));  // the record length
        for (u32 a = rec + 8; a < rec + 0x60; a += 4)
            if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(table + 0x44, 0x342000);  // the allocator base
        ee.w32(table + 0x48, 0x342000 + 4 * u32(ctx.rng.range(0, 0x40)));  // the cursor
        ee.w32(table + 0x4C, 0x343000);  // the limit
        const u32 slot = table + 4 * tag + 4;  // flow_u32_by_0's read
        if (ctx.rng.chance(0.5)) {
            ee.w32(slot, 0);  // empty: the allocate path
        } else {
            ee.w32(slot, 0x344000);  // an existing record
            ee.w16(0x344000, ctx.rng.chance(0.5f) ? u16(tag)
                                                  : u16(ctx.rng.range(0, 0x10)));
            for (u32 a = 0x344004; a < 0x344080; a += 4)
                if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        const u64 orig =
            ee.call(0x00267548, {Arg::ptr(table), Arg::ptr(rec)}).v0.lo;
        const u64 ours = u64(s64(fight::flow_record_place_by_0(ram, table, rec)));
        ctx.sample();
        ctx.expect_eq(orig, ours, [&] { return "return"; });
        const std::pair<u32, u32> regions[] = {
            {table, 0x60}, {rec, 0x80}, {0x342000, 0x1080}, {0x344000, 0x100}};
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 x = ee.r8(at + k);
                if (x != ram[at + k])
                    ctx.expect_eq(u64(x), u64(ram[at + k]),
                                  [&] { return "byte @" + std::to_string(at + k); });
            }
    }
}

DIFF_TEST(flow_record_place_by_0_thunk,
          "fn_00268FD8 vs t4r::fight::flow_record_place_by_0_thunk") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 table = 0x340000, rec = 0x341000;  // outside .text, 4-aligned
        const u32 tag = u32(ctx.rng.range(0, 0x10));
        ee.w16(rec + 0, u16(tag));
        ee.w16(rec + 2, u16(ctx.rng.range(0, 8)));
        ee.w32(rec + 4, u32(ctx.rng.range(0, 0x40)));
        for (u32 a = rec + 8; a < rec + 0x60; a += 4)
            if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(table + 0x44, 0x342000);
        ee.w32(table + 0x48, 0x342000 + 4 * u32(ctx.rng.range(0, 0x40)));
        ee.w32(table + 0x4C, 0x343000);
        const u32 slot = table + 4 * tag + 4;
        if (ctx.rng.chance(0.5)) {
            ee.w32(slot, 0);
        } else {
            ee.w32(slot, 0x344000);
            ee.w16(0x344000, ctx.rng.chance(0.5f) ? u16(tag)
                                                  : u16(ctx.rng.range(0, 0x10)));
        }
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        const u64 orig = ee.call(0x00268FD8, {Arg::ptr(0x349000), Arg::ptr(table),
                                              Arg::ptr(rec)})
                             .v0.lo;
        const u64 ours =
            u64(s64(fight::flow_record_place_by_0_thunk(ram, 0x349000, table, rec)));
        ctx.sample();
        ctx.expect_eq(orig, ours, [&] { return "return"; });
        const std::pair<u32, u32> regions[] = {
            {table, 0x60}, {rec, 0x80}, {0x342000, 0x1080}, {0x344000, 0x100}};
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 x = ee.r8(at + k);
                if (x != ram[at + k])
                    ctx.expect_eq(u64(x), u64(ram[at + k]),
                                  [&] { return "byte @" + std::to_string(at + k); });
            }
    }
}

DIFF_TEST(mem_set, "fn_002A23C4 vs t4r::fight::mem_set") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x340000 + 4 * u32(ctx.rng.range(0, 4));  // mixed alignments
        const u32 byte = u32(ctx.rng.range(0, 0xFF));
        const u32 n = u32(ctx.rng.range(0, 0x60));
        for (u32 a = dst; a < dst + 0x80; a += 4)
            if (ctx.rng.chance(0.5)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::fill(ram.begin(), ram.end(), u8(0));
        ee.read_bytes(0, ram.data(), ram.size());  // snapshot before: the original writes
        const u64 orig = ee.call(0x002A23C4,
                                 {Arg::ptr(dst), Arg::integer(s64(s32(byte))),
                                  Arg::integer(s64(s32(n)))})
                             .v0.lo;
        const u64 ours = u64(fight::mem_set(ram, dst, byte, n));
        ctx.sample();
        ctx.expect_eq(orig, ours, [&] { return "return"; });
        for (u32 a = dst; a < dst + 0x80; a++) {
            const u8 x = ee.r8(a);
            if (x != ram[a])
                ctx.expect_eq(u64(x), u64(ram[a]),
                              [&] { return "byte @" + std::to_string(a); });
        }
    }
}

DIFF_TEST(fighter_set_ef4_clear_ef8_f00_f04,
          "fn_00225658 vs t4r::fight::fighter_set_ef4_clear_ef8_f00_f04") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text, 4-aligned
        const u32 state =
            ctx.rng.chance(0.6)
                ? std::vector<u32>{5, 7, 8, 0xA, 0x13, 0x15}[size_t(ctx.rng.range(0, 5))]
                : u32(ctx.rng.range(0, 0x20));
        ee.w32(f + 0x44, state);
        for (u32 o = 0xEF4; o <= 0xF04; o += 4)
            ee.w32(f + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(0x00225658, {Arg::ptr(f)});
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::fighter_set_ef4_clear_ef8_f00_f04(port, f);
        ctx.sample();
        for (u32 p = f + 0xEF0; p < f + 0xF08; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "byte @" + hex32(p); });
    }
}

DIFF_TEST(obj_align16_bump_count, "fn_00291CC0 vs t4r::fight::obj_align16_bump_count") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 a = 0x340000; a < 0x359000; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 p = 0x340000;
        const u32 ptr = 0x350000 + 4 * u32(ctx.rng.range(0, 0x200));
        ee.w32(p, ptr);
        const bool have_base = ctx.rng.chance(0.7);
        const u32 base =
            have_base ? ptr - 16 * u32(ctx.rng.range(0, 8)) + u32(ctx.rng.range(0, 3)) * 4 : 0u;
        ee.w32(p + 8, base);
        std::vector<u8> base_ram(0x359000);
        ee.read_bytes(0, base_ram.data(), base_ram.size());
        const u64 orig_ret = ee.call(0x00291CC0, {Arg::ptr(p)}).v0.lo;
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base_ram;
        const u32 ours = fight::obj_align16_bump_count(port, p);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x340000; q < 0x359000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_push_record16, "fn_00291D30 vs t4r::fight::obj_push_record16") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 a = 0x340000; a < 0x359000; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 ctl = 0x340000;
        const u32 ptr = 0x350000 + 4 * u32(ctx.rng.range(0, 0x200));  // cursor, often unaligned
        ee.w32(ctl, ptr);
        const bool have_base = ctx.rng.chance(0.7);
        const u32 base =
            have_base ? ptr - 16 * u32(ctx.rng.range(0, 8)) + u32(ctx.rng.range(0, 3)) * 4 : 0u;
        ee.w32(ctl + 8, base);
        const u32 a1 = u32(ctx.rng.range(0, 0xFFFFFFFF)), a2 = u32(ctx.rng.range(0, 0xFFFFFFFF)),
                a3 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> base_ram(0x359000);
        ee.read_bytes(0, base_ram.data(), base_ram.size());
        const u64 orig_ret =
            ee.call(0x00291D30,
                    {Arg::ptr(ctl), Arg::integer(s64(s32(a1))), Arg::integer(s64(s32(a2))),
                     Arg::integer(s64(s32(a3)))})
                .v0.lo;
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base_ram;
        const u32 ours = fight::obj_push_record16(port, ctl, a1, a2, a3);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x340000; q < 0x359000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_push_record16_7000, "fn_00291E40 vs t4r::fight::obj_push_record16_7000") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 a = 0x340000; a < 0x359000; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 ctl = 0x340000;
        const u32 ptr = 0x350000 + 4 * u32(ctx.rng.range(0, 0x200));  // cursor, often unaligned
        ee.w32(ctl, ptr);
        const bool have_base = ctx.rng.chance(0.7);
        const u32 base =
            have_base ? ptr - 16 * u32(ctx.rng.range(0, 8)) + u32(ctx.rng.range(0, 3)) * 4 : 0u;
        ee.w32(ctl + 8, base);
        const u32 a1 = u32(ctx.rng.range(0, 0xFFFFFFFF)), a2 = u32(ctx.rng.range(0, 0xFFFFFFFF)),
                a3 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> base_ram(0x359000);
        ee.read_bytes(0, base_ram.data(), base_ram.size());
        const u64 orig_ret =
            ee.call(0x00291E40,
                    {Arg::ptr(ctl), Arg::integer(s64(s32(a1))), Arg::integer(s64(s32(a2))),
                     Arg::integer(s64(s32(a3)))})
                .v0.lo;
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base_ram;
        const u32 ours = fight::obj_push_record16_7000(port, ctl, a1, a2, a3);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x340000; q < 0x359000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_push_record16_3000, "fn_00291DA8 vs t4r::fight::obj_push_record16_3000") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 a = 0x340000; a < 0x359000; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 ctl = 0x340000;
        const u32 ptr = 0x350000 + 4 * u32(ctx.rng.range(0, 0x200)); // cursor, often unaligned
        ee.w32(ctl, ptr);
        const bool have_base = ctx.rng.chance(0.7);
        const u32 base =
            have_base ? ptr - 16 * u32(ctx.rng.range(0, 8)) + u32(ctx.rng.range(0, 3)) * 4 : 0u;
        ee.w32(ctl + 8, base);
        const u32 a1 = u32(ctx.rng.range(0, 0xFFFFFFFF)), a2 = u32(ctx.rng.range(0, 0xFFFFFFFF)),
                a3 = u32(ctx.rng.range(0, 0xFFFFFFFF)), t0 = u32(ctx.rng.range(0, 0xFFFFFFFF)),
                t1 = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> base_ram(0x359000);
        ee.read_bytes(0, base_ram.data(), base_ram.size());
        const u64 orig_ret =
            ee.call(0x00291DA8,
                    {Arg::ptr(ctl), Arg::integer(s64(s32(a1))), Arg::integer(s64(s32(a2))),
                     Arg::integer(s64(s32(a3))), Arg::integer(s64(s32(t0))),
                     Arg::integer(s64(s32(t1)))})
                .v0.lo;
        std::vector<u8> orig(0x359000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base_ram;
        const u32 ours = fight::obj_push_record16_3000(port, ctl, a1, a2, a3, t0, t1);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x340000; q < 0x359000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_chain_flush_records, "fn_0020C318 vs t4r::fight::obj_chain_flush_records") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x3C0000; a += 4)  // the chain region (above .text)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x3D0000; a < 0x3D9000; a += 4)  // the control block and the push cursor
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 ctl = 0x3D0000, head = 0x2B0000;
        const u32 ptr = 0x3D1000 + 4 * u32(r.range(0, 0x200));
        ee.w32(ctl, ptr);
        ee.w32(ctl + 8, r.chance(0.7) ? ptr - 16 * u32(r.range(0, 8)) + u32(r.range(0, 3)) * 4 : 0u);
        const u32 start = u32(r.range(0, 0xFFFFFFFF));
        const int n = int(r.range(1, 6));
        u32 rec = head;
        for (int i = 0; i < n; i++) {
            const u32 v1 = u32(r.chance(0.5) ? r.range(0, 0x40) : r.range(0, 0x2800));
            const bool last = i + 1 == n || r.chance(0.15);
            ee.w64(rec + 0x10, u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
            rec += (v1 << 4) + 0x60;
        }
        std::vector<u8> base(0x3D9000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret =
            ee.call(0x0020C318, {Arg::ptr(ctl), Arg::ptr(head), Arg::integer(s64(s32(start)))}).v0.lo;
        std::vector<u8> orig(0x3D9000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::obj_chain_flush_records(port, ctl, head, start);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2B0000; q < 0x3C0000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
        for (u32 q = 0x3D0000; q < 0x3D9000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_chain_flush_end, "fn_0020C488 vs t4r::fight::obj_chain_flush_end") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x3C0000; a += 4)  // the chain region (above .text)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x3D0000; a < 0x3D9000; a += 4) {  // the control block and the push cursor
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        }
        const u32 ctl = 0x3D0000, head = 0x2B0000;
        const u32 ptr = 0x3D1000 + 4 * u32(r.range(0, 0x1F0));  // room for the terminator push
        ee.w32(ctl, ptr);
        ee.w32(ctl + 8, r.chance(0.7) ? ptr - 16 * u32(r.range(0, 8)) + u32(r.range(0, 3)) * 4 : 0u);
        const u32 start = u32(r.range(0, 0xFFFFFFFF));
        const int n = int(r.range(1, 6));
        u32 rec = head;
        for (int i = 0; i < n; i++) {
            const u32 v1 = u32(r.chance(0.5) ? r.range(0, 0x40) : r.range(0, 0x2800));
            const bool last = i + 1 == n || r.chance(0.15);
            ee.w64(rec + 0x10, u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
            rec += (v1 << 4) + 0x60;
        }
        std::vector<u8> base(0x3D9000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret =
            ee.call(0x0020C488, {Arg::ptr(ctl), Arg::ptr(head), Arg::integer(s64(s32(start)))}).v0.lo;
        std::vector<u8> orig(0x3D9000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::obj_chain_flush_end(port, ctl, head, start);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2B0000; q < 0x3C0000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
        for (u32 q = 0x3D0000; q < 0x3D9000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_record_flush_build, "fn_00233968 vs t4r::fight::obj_record_flush_build") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x3C0000; a += 4)  // the chain region and the out record
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 src = 0x2B0000, out = 0x3B0000, sp = 0x3D8000;  // sp: the port's ctl block
        ee.w32(src + 0x50, u32(r.range(0, 0x10)));  // keeps the +0x70 read inside the window
        const u32 start = u32(r.range(0, 0xFFFFFFFF));
        const int n = int(r.range(1, 6));
        u32 rec = src;
        for (int i = 0; i < n; i++) {
            const u32 v1 = u32(r.chance(0.5) ? r.range(0, 0x40) : r.range(0, 0x2800));
            const bool last = i + 1 == n || r.chance(0.15);
            ee.w64(rec + 0x10, u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
            rec += (v1 << 4) + 0x60;
        }
        std::vector<u8> base(0x3D9000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret =
            ee.call(0x00233968, {Arg::ptr(out), Arg::ptr(src), Arg::integer(s64(s32(start)))}).v0.lo;
        std::vector<u8> orig(0x3D9000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::obj_record_flush_build(port, out, src, start, sp);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2B0000; q < 0x3C0000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_record_list_build, "fn_00233CE0 vs t4r::fight::obj_record_list_build") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x3C0000; a += 4)  // the chains, the records and the out block
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 list = 0x2B1000, records = 0x3B0000, out = 0x3B8000, sp = 0x3D8000;
        const u32 start = u32(r.range(0, 0xFFFFFFFF));
        const int n = int(r.range(1, 4));
        ee.w32(list, u32(n));
        ee.w32(list + 4, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(list + 8, r.chance(0.5) ? 0u : u32(r.range(1, 0xFFFFFFFF)));
        for (int i = 1; i < n; i++) {  // one small chain per list entry (the flush sizes stay put)
            const u32 head = 0x2B2000 + 0x2000u * u32(i - 1);
            ee.w32(list + 8 * u32(i) + 4, head);
            u32 rec = head;
            const int m = int(r.range(1, 4));
            for (int k = 0; k < m; k++) {
                const u32 v1 = u32(r.range(0, 0x40));
                const bool last = k + 1 == m || r.chance(0.15);
                ee.w64(rec + 0x10, u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
                ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
                rec += (v1 << 4) + 0x60;
            }
        }
        std::vector<u8> base(0x3D9000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret = ee.call(0x00233CE0, {Arg::ptr(out), Arg::ptr(list), Arg::ptr(records),
                                                  Arg::integer(s64(s32(start)))})
                                 .v0.lo;
        std::vector<u8> orig(0x3D9000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::obj_record_list_build(port, out, list, records, start, sp);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2B0000; q < 0x3C0000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(block_645240_list_build, "fn_0023A2E0 vs t4r::fight::block_645240_list_build") {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kSize = 0x1CE0000;  // reaches the 0x1CDAFA0/0x1CDB210 blocks
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x645000; a < 0x650000; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CDAF00; a < 0x1CDC000; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 s3 = 0x645240;
        const int n = int(r.range(0, 3));
        ee.w32(s3, u32(n));
        // The obj_clear_32_at_840 chain: s3+0x34 -> 0x645800, +0x14 -> 0x645900, clear +0x840.
        ee.w32(s3 + 0x34, 0x645800);
        ee.w32(0x645800 + 0x14, 0x645900);
        // Managed buffer 9 -> base 0x646000, the start passed down to the flushes.
        ee.w32(0x1B3D7CC, 0x646000 >> 5);
        int chain = 0;
        for (int i = 0; i < n; i++) {  // each s3 entry points at a record list header
            const u32 list = 0x645600 + 0x100u * u32(i);
            ee.w32(s3 + 8 * u32(i) + 4, list);
            const int nl = int(r.chance(0.2) ? r.range(0x200, 0x2000) : r.range(1, 3));
            ee.w32(list, u32(nl));  // the sum gate Σ(nl - 1) < 0xCF fails on the big ones
            if (nl > 0x40)
                continue;  // the gate fails, no flush, no chains needed
            for (int j = 1; j < nl; j++) {  // one small chain per list entry
                const u32 head = 0x648000u + 0x2000u * u32(chain++);
                ee.w32(list + 8 * u32(j) + 4, head);
                u32 rec = head;
                const int m = int(r.range(1, 3));
                for (int k = 0; k < m; k++) {
                    const u32 v1 = u32(r.range(0, 0x40));
                    const bool last = k + 1 == m || r.chance(0.15);
                    ee.w64(rec + 0x10,
                           u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
                    ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
                    rec += (v1 << 4) + 0x60;
                }
            }
        }
        std::vector<u8> base(kSize);
        ee.read_bytes(0, base.data(), kSize);
        const u64 orig_ret = ee.call(0x0023A2E0, {}).v0.lo;
        std::vector<u8> orig(kSize);
        ee.read_bytes(0, orig.data(), kSize);
        std::vector<u8> port = base;
        const u32 ours = fight::block_645240_list_build(port, 0x3D8000);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x645000; q < 0x650000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
        for (u32 q = 0x1CDAF00; q < 0x1CDC000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(block_list_relocate_build, "fn_0023A3E0 vs t4r::fight::block_list_relocate_build") {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kSize = 0x1CE0000;  // reaches the 0x1CDAFA0/0x1CDB210 blocks
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x644000; a < 0x650000; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CDAF00; a < 0x1CDC000; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 s3 = 0x645240;  // the list to relocate is the one block_645240_list_build walks
        const int n = int(r.range(0, 3));
        ee.w32(s3, u32(n));
        ee.w32(s3 + 0x34, 0x645800);  // the obj_clear_32_at_840 chain
        ee.w32(0x645800 + 0x14, 0x645900);
        ee.w32(0x1B3D7CC, 0x646000 >> 5);  // managed buffer 9 -> base 0x646000
        int chain = 0;
        for (int i = 0; i < n; i++) {  // the s3 entries hold offsets from s3
            const u32 list = 0x645600 + 0x100u * u32(i);
            ee.w32(s3 + 8 * u32(i) + 4, list - s3);
            const int nl = int(r.chance(0.2) ? r.range(0x200, 0x2000) : r.range(1, 3));
            ee.w32(list, u32(nl));  // the sum gate Σ(nl - 1) < 0xCF fails on the big ones
            if (nl > 0x40)
                continue;  // the gate fails, no flush, no chains needed
            for (int j = 1; j < nl; j++) {  // the list entries hold offsets from the list
                const u32 head = 0x648000u + 0x2000u * u32(chain++);
                ee.w32(list + 8 * u32(j) + 4, head - list);
                u32 rec = head;
                const int m = int(r.range(1, 3));
                for (int k = 0; k < m; k++) {
                    const u32 v1 = u32(r.range(0, 0x40));
                    const bool last = k + 1 == m || r.chance(0.15);
                    ee.w64(rec + 0x10,
                           u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
                    ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
                    rec += (v1 << 4) + 0x60;
                }
            }
        }
        std::vector<u8> base(kSize);
        ee.read_bytes(0, base.data(), kSize);
        const u64 orig_ret = ee.call(0x0023A3E0, {Arg::ptr(s3)}).v0.lo;
        std::vector<u8> orig(kSize);
        ee.read_bytes(0, orig.data(), kSize);
        std::vector<u8> port = base;
        const u32 ours = fight::block_list_relocate_build(port, s3, 0x3D8000);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x644000; q < 0x650000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
        for (u32 q = 0x1CDAF00; q < 0x1CDC000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_chain_build, "fn_0020C4E0 vs t4r::fight::obj_chain_build") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x3C0000; a += 4)  // the chain and the display list
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 buf = 0x3B0000, head = 0x2B0000, sp = 0x3D8000;  // sp: the port's ctl block
        const int n = int(r.range(1, 6));
        u32 rec = head;
        for (int i = 0; i < n; i++) {
            const u32 v1 = u32(r.chance(0.5) ? r.range(0, 0x40) : r.range(0, 0x2800));
            const bool last = i + 1 == n || r.chance(0.15);
            ee.w64(rec + 0x10, u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
            rec += (v1 << 4) + 0x60;
        }
        const u32 start = u32(r.range(0, 0xFFFFFFFF));
        std::vector<u8> base(0x3D9000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret =
            ee.call(0x0020C4E0, {Arg::ptr(buf), Arg::ptr(head), Arg::integer(s64(s32(start)))}).v0.lo;
        std::vector<u8> orig(0x3D9000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::obj_chain_build(port, buf, head, start, sp);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2B0000; q < 0x3C0000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_chain_build_swap, "fn_0020C570 vs t4r::fight::obj_chain_build_swap") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x3C0000; a += 4)  // the chain and the display list
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 buf = 0x3B0000, head = 0x2B0000, sp = 0x3D8000;  // sp: the port's ctl block
        const int n = int(r.range(1, 6));
        u32 rec = head;
        for (int i = 0; i < n; i++) {
            const u32 v1 = u32(r.chance(0.5) ? r.range(0, 0x40) : r.range(0, 0x2800));
            const bool last = i + 1 == n || r.chance(0.15);
            ee.w64(rec + 0x10, u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
            rec += (v1 << 4) + 0x60;
        }
        const u32 start = u32(r.range(0, 0xFFFFFFFF));
        std::vector<u8> base(0x3D9000);
        ee.read_bytes(0, base.data(), base.size());
        // The routine swaps the last two arguments before the walk: pass start as a1, head as a2.
        const u64 orig_ret =
            ee.call(0x0020C570, {Arg::ptr(buf), Arg::integer(s64(s32(start))), Arg::ptr(head)}).v0.lo;
        std::vector<u8> orig(0x3D9000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::obj_chain_build_swap(port, buf, start, head, sp);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2B0000; q < 0x3C0000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_chain_build_pair, "fn_00209260 vs t4r::fight::obj_chain_build_pair") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x3C0000; a += 4)  // the chain and the display list
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 buf = 0x3B0000, head = 0x2B0000, sp = 0x3D8000;  // sp: the port's ctl frames
        const int n = int(r.range(1, 6));
        u32 rec = head;
        for (int i = 0; i < n; i++) {
            const u32 v1 = u32(r.chance(0.5) ? r.range(0, 0x40) : r.range(0, 0x2800));
            const bool last = i + 1 == n || r.chance(0.15);
            ee.w64(rec + 0x10, u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
            rec += (v1 << 4) + 0x60;
        }
        const u32 start = u32(r.range(0, 0xFFFFFFFF));
        std::vector<u8> base(0x3D9000);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret =
            ee.call(0x00209260, {Arg::ptr(head), Arg::integer(s64(s32(start))), Arg::ptr(buf)}).v0.lo;
        std::vector<u8> orig(0x3D9000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::obj_chain_build_pair(port, head, start, buf, sp);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2B0000; q < 0x3C0000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(obj_chain_build_pair_to, "fn_00209300 vs t4r::fight::obj_chain_build_pair_to") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x3C0000; a += 4)  // the chain and the display list
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 buf = 0x3B0000, head = 0x2B0000, sp = 0x3D8000;  // sp: the port's ctl frames
        const int n = int(r.range(1, 6));
        u32 rec = head;
        for (int i = 0; i < n; i++) {
            const u32 v1 = u32(r.chance(0.5) ? r.range(0, 0x40) : r.range(0, 0x2800));
            const bool last = i + 1 == n || r.chance(0.15);
            ee.w64(rec + 0x10, u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rec + 0x50, v1 | (last ? 0x8000u : 0u));
            rec += (v1 << 4) + 0x60;
        }
        const u32 start = u32(r.range(0, 0xFFFFFFFF));
        std::vector<u8> base(0x3D9000);
        ee.read_bytes(0, base.data(), base.size());
        // The wrapper permutes its arguments: 0x209260 is called (a1, a2, a0).
        const u64 orig_ret =
            ee.call(0x00209300, {Arg::ptr(buf), Arg::ptr(head), Arg::integer(s64(s32(start)))}).v0.lo;
        std::vector<u8> orig(0x3D9000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        const u32 ours = fight::obj_chain_build_pair_to(port, buf, head, start, sp);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0x2B0000; q < 0x3C0000; q++)
            ctx.expect_eq(orig[q], port[q], [&] { return "byte @" + hex32(q); });
    }
}

DIFF_TEST(flow_build_block_lists, "fn_0020E518 vs t4r::fight::flow_build_block_lists") {
    ctx.iterations = std::min(ctx.iterations, 200); // the window reaches 0x1B3E000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x1B2C000; a < 0x1B3E000; a += 4) // the arena
            if (r.chance(0.3))
                ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x357D38, u32(r.range(0, 15)));                            // flow_mode
        ee.w32(0x1B3D7A8 + 4 * 5, r.chance(0.1) ? 0xFFFFFFFFu : r.range(0, 0x7FFFFFF));
        const u32 rec = 0x1B2C000;
        const u32 n = r.range(0, 4); // the block count
        ee.w32(rec, n);
        for (u32 i = 0; i < n; i++) {
            const u32 off = 0x1000 + i * 0x2000; // the chain head, below the 0x1B348D0 table
            ee.w32(rec + 8 * i + 4, off);
            ee.w32(rec + 8 * i + 8, r.chance(0.2) ? 0u : u32(r.range(1, 0x100)));
            u32 chain = rec + off;
            const int nrec = int(r.range(1, 4));
            for (int k = 0; k < nrec; k++) {
                const u32 v1 = u32(r.range(0, 0x40));
                const bool last = k + 1 == nrec || r.chance(0.15);
                ee.w64(chain + 0x10,
                       u64(u32(r.range(0, 0xFFFFFFFF))) << 32 | u32(r.range(0, 0xFFFFFFFF)));
                ee.w32(chain + 0x50, v1 | (last ? 0x8000u : 0u));
                chain += (v1 << 4) + 0x60;
            }
        }
        for (u32 i = 0; i < 4; i++) // the three-buffer table
            ee.w32(0x1B348D0 + 4 * i, 0x1B35000 + i * 0x1000);
        std::vector<u8> mem(0x1B3E000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig_ret = ee.call(0x0020E518, {Arg::ptr(rec)}).v0.lo;
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        const u32 ours = fight::flow_build_block_lists(port, rec, 0x1B39000);
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "ret"; });
        for (u32 q = 0; q < mem.size(); q++) {
            if (q >= 0x1FF000 && q < 0x200000) continue; // the interpreter's stack
            if (q >= 0x1B39000 && q < 0x1B390C0) continue; // the port's ctl frames
            if (orig[q] != port[q]) {
                ctx.expect_eq(u64(orig[q]), u64(port[q]), [&] { return "byte @" + hex32(q); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_counter_gate, "fn_001AC2F8 vs t4r::fight::flow_counter_gate") {
    ctx.iterations = std::min(ctx.iterations, 300); // big window, read-only routine
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 defender = 0x5000;
        ee.w32(0x2A8BF8, ctx.rng.chance(0.3) ? 7u : u32(ctx.rng.range(0, 0xF)));
        ee.w32(0x2AE618, ctx.rng.chance(0.7) ? 0u : 1u);
        ee.w32(0x2AF140, ctx.rng.chance(0.7) ? 0u : 1u);
        ee.w32(0x2AF1F8, ctx.rng.chance(0.4) ? u32(ctx.rng.range(0, 2)) : 5u);
        ee.w32(0x2AF214, ctx.rng.chance(0.7) ? 1u : 0u);
        ee.w16(defender + 0x88, u16(ctx.rng.chance(0.6) ? 0 : ctx.rng.range(1, 0xFFFF)));
        ee.w32(0x2AF254, ctx.rng.chance(0.6) ? 0u : 1u);
        std::vector<u8> mem(0x2B0000);
        ee.read_bytes(0, mem.data(), mem.size());
        const CallResult r = ee.call(0x001AC2F8, {Arg::ptr(defender)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::flow_counter_gate(ByteSpan(port), defender);
        ctx.expect_eq(u64(s64(s32(r.v0.lo))), u64(s64(s32(got))), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(obj_list_60_collect_8, "fn_0020ACD0 vs t4r::fight::obj_list_60_collect_8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 list = 0x5000, lbase = 0x7000, items = 0x10000, outc = 0x6000;
        const s32 nEnt = ctx.rng.range(0, 4);
        ee.w32(list + 0x50, u32(nEnt));
        ee.w32(list + 0x54, lbase);
        for (s32 k = 0; k < nEnt; k++) ee.w32(lbase + 0x70 * u32(k) + 0x60, u32(k));
        const s32 count = ctx.rng.range(0, 5);
        for (s32 k = 0; k < count; k++) {
            ee.w32(items + 0x60 * u32(k) + 0x58, u32(s32(ctx.rng.range(-1, 4))));
            ee.w16(items + 0x60 * u32(k) + 0x48,
                   u16(s16(ctx.rng.chance(0.3) ? -1 : ctx.rng.range(0, 0x7FFF))));
        }
        ee.w32(outc, 0x6100);
        std::vector<u8> mem(0x12000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x0020ACD0, {Arg::integer(s64(s32(count))), Arg::ptr(items), Arg::ptr(list),
                             Arg::ptr(outc)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::obj_list_60_collect_8(port, u32(count), items, list, outc);
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(obj_list_items_collect_type3,
          "fn_0020AD70 vs t4r::fight::obj_list_items_collect_type3") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 list = 0x5000, lbase = 0x7000, items = 0x10000;
        const s32 nEnt = ctx.rng.range(0, 4);
        ee.w32(list + 0x50, u32(nEnt));
        ee.w32(list + 0x54, lbase);
        for (s32 k = 0; k < nEnt; k++) { // each entry keys k and owns a small block list
            const u32 blk = 0x20000 + 0x200 * u32(k);
            ee.w32(lbase + 0x70 * u32(k) + 0x60, u32(k));
            ee.w32(lbase + 0x70 * u32(k) + 0x68, blk - 0xC); // the list is at value + 0xC
            const s32 nE = ctx.rng.range(0, 4);
            ee.w32(blk, u32(nE));
            ee.w32(blk + 4, 0); // single block
            for (s32 i = 0; i < nE; i++) {
                ee.w32(blk + 8 + 8 * u32(i), ctx.rng.chance(0.6) ? 3u : 1u);
                ee.w32(blk + 0xC + 8 * u32(i), ctx.rng.chance(0.8) ? 0xAA00u + u32(i) : 0u);
            }
        }
        const s32 count = ctx.rng.range(0, 4);
        for (s32 k = 0; k < count; k++) {
            ee.w32(items + 0x80 * u32(k) + 0x58, u32(s32(ctx.rng.range(-1, 4))));
            ee.w16(items + 0x80 * u32(k) + 0x48,
                   u16(s16(ctx.rng.chance(0.3) ? -1 : ctx.rng.range(0, 0x7FFF))));
            ee.w32(items + 0x80 * u32(k) + 0x70, 0x30000u - 0x40 + 4 * u32(ctx.rng.range(0, 8)));
        }
        std::vector<u8> mem(0x31000);
        ee.read_bytes(0, mem.data(), mem.size());
        const CallResult r = ee.call(0x0020AD70,
                                     {Arg::integer(s64(s32(count))), Arg::ptr(items),
                                      Arg::ptr(list)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::obj_list_items_collect_type3(port, u32(count), items, list);
        ctx.expect_eq(u64(s64(s32(r.v0.lo))), u64(s64(s32(got))), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(record_kind_slot_set, "fn_00220560 vs t4r::fight::record_kind_slot_set") {
    ctx.iterations = std::min(ctx.iterations, 300); // wide window, tiny routine
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 a = 0x1CC9A00; a < 0x1CC9A60; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const s32 index = ctx.rng.range(0, 3);
        for (s32 i = 0; i <= index; i++)
            ee.w32(0x31A1E8 + 16 * u32(i) + 8, u32(ctx.rng.range(0, 5))); // kinds, some >= 4
        const s32 which = ctx.rng.range(-1, 4);
        std::vector<u8> mem(0x1CC9A60); // reaches the tables at 0x1CC9A28/0x1CC9A38
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x00220560, {Arg::integer(s64(which)), Arg::integer(s64(index))});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::record_kind_slot_set(port, u32(which), u32(index));
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_walk_link_236848, "fn_00236848 vs t4r::fight::flow_walk_link_236848") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // Every word is 0..3, so every walk stride is 0x30..0x60; the stored list+0x10 values
        // stay small because the list base is chosen so a1 starts at 0. Two outer iterations
        // keep the poisoned-word growth inside the window.
        for (u32 a = 0; a < 0x20000; a += 4) ee.w32(a, 4 * u32(ctx.rng.range(0, 3)));
        const s32 outer = ctx.rng.range(0, 2);
        ee.w32(0x100 + 0xC, u32(outer));
        std::vector<u8> mem(0x20000);
        ee.read_bytes(0, mem.data(), mem.size());
        const CallResult r =
            ee.call(0x00236848, {Arg::integer(0x100), Arg::integer(s64(s32(-0x60)))});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::flow_walk_link_236848(port, 0x100, u32(-0x60));
        if (outer > 0) // with a non-positive count the original returns the caller's v0
            ctx.expect_eq(u64(s64(s32(r.v0.lo))), u64(s64(s32(got))), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_view_build_357330, "fn_0023E918 vs t4r::fight::flow_view_build_357330") {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kBase = 0x10000;
    std::vector<u8> img(0x1CE0000); // the port's image: only the touched regions are copied
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const s32 n = ctx.rng.chance(0.2) ? -1 : ctx.rng.range(0, 4);
        ee.w32(0x357330, kBase);
        ee.w32(0x357334, u32(n));
        for (u32 a = 0; a < 0x400; a += 4) ee.w32(kBase + a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CDE5A0; a < 0x1CDE5D0; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CDF630; a < 0x1CDF680; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::fill(img.begin(), img.end(), u8(0));
        ee.read_bytes(kBase, img.data() + kBase, 0x400);
        ee.read_bytes(0x1CDE5A0, img.data() + 0x1CDE5A0, 0x30);
        ee.read_bytes(0x1CDF630, img.data() + 0x1CDF630, 0x50);
        ee.read_bytes(0x357330, img.data() + 0x357330, 8);
        std::vector<u8> orig = img;
        ee.call(0x0023E918, {});
        ee.read_bytes(kBase, orig.data() + kBase, 0x400);
        ee.read_bytes(0x1CDE5A0, orig.data() + 0x1CDE5A0, 0x30);
        ee.read_bytes(0x1CDF630, orig.data() + 0x1CDF630, 0x50);
        std::vector<u8> port = img;
        ctx.sample();
        fight::flow_view_build_357330(port);
        for (u32 a = 0; a < 0x400; a++)
            ctx.expect_eq(u64(orig[kBase + a]), u64(port[kBase + a]),
                          [&] { return "record byte " + std::to_string(a); });
        for (u32 a = 0; a < 0x30; a++)
            ctx.expect_eq(u64(orig[0x1CDE5A0 + a]), u64(port[0x1CDE5A0 + a]),
                          [&] { return "view1 byte " + std::to_string(a); });
        for (u32 a = 0; a < 0x50; a++)
            ctx.expect_eq(u64(orig[0x1CDF630 + a]), u64(port[0x1CDF630 + a]),
                          [&] { return "view2 byte " + std::to_string(a); });
    }
}

DIFF_TEST(rec40_init_from_355a30, "fn_00245100 vs t4r::fight::rec40_init_from_355a30") {
    ctx.iterations = std::min(ctx.iterations, 500); // window to the globals, read-mostly
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 rec = 0x5000;
        for (u32 a = 0; a < 0x40; a += 4) ee.w32(rec + a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x355A30; a < 0x355A54; a += 4)
            ee.w32(a, ctx.rng.chance(0.1) ? 0x41200000u : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 key = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> mem(0x356000);
        ee.read_bytes(0, mem.data(), mem.size());
        ee.call(0x00245100, {Arg::ptr(rec), Arg::integer(s64(s32(key)))});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        fight::rec40_init_from_355a30(port, rec, key);
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(rec40_array_claim, "fn_002451A0 vs t4r::fight::rec40_array_claim") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 arr = 0x5000;
        const s32 n = ctx.rng.chance(0.15) ? -1 : ctx.rng.range(0, 4);
        ee.w32(arr, u32(n));
        for (s32 i = 0; i <= n + 1; i++) // the records and the free slot
            for (u32 a = 0; a < 0x40; a += 4)
                ee.w32(arr + 4 + 0x40 * u32(i) + a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x355A30; a < 0x355A54; a += 4)
            ee.w32(a, ctx.rng.chance(0.1) ? 0x41200000u : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // the key: half the time one of the record keys (a hit), else a fresh one
        const u32 key = n > 0 && ctx.rng.chance(0.5)
                            ? ee.r32(arr + 4 + 0x40 * u32(ctx.rng.range(0, n)) + 0x20)
                            : u32(ctx.rng.range(1, 0xFFFFFFFF));
        std::vector<u8> mem(0x356000);
        ee.read_bytes(0, mem.data(), mem.size());
        const CallResult r = ee.call(0x002451A0, {Arg::ptr(arr), Arg::integer(s64(s32(key)))});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::rec40_array_claim(port, arr, key);
        ctx.expect_eq(u64(s64(s32(r.v0.lo))), u64(s64(s32(got))), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(dot10_f32, "fn_0021CDA8 vs t4r::fight::dot10_f32") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x5000, b = 0x5100;
        for (u32 i = 0; i < 10; i++) {
            ee.w32(a + 4 * i, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(b + 4 * i, ctx.rng.chance(0.3) ? 0 : u32(ctx.rng.range(0, 0xFFFFFFFF)));
        }
        std::vector<u8> mem(0x6000);
        ee.read_bytes(0, mem.data(), mem.size());
        const CallResult r = ee.call(0x0021CDA8, {Arg::integer(0), Arg::ptr(a), Arg::ptr(b)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::dot10_f32(port, a, b);
        ctx.expect_eq(u64(r.f0), u64(got), [&] { return "f0 bits"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(flow_curve_lookup, "fn_0021CE48 vs t4r::fight::flow_curve_lookup") {
    constexpr u32 kFull = 0x6000, kA = 0x4000, kB = 0x5000;
    auto fb = [](float f) { u32 v; std::memcpy(&v, &f, 4); return v; };
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 n = u32(r.range(1, 9));
        float next = float(s32(r.range(-40, 40)));
        std::vector<float> a(n), b(n);
        for (u32 k = 0; k < n; k++) {  // ascending knots, repeats allowed
            a[k] = next;
            b[k] = 0.25f * float(s32(r.range(-400, 400)));
            next += float(r.range(0, 8));
        }
        float x;
        switch (r.range(0, 4)) {
            case 0: x = a[u32(r.range(0, s64(n - 1)))]; break;        // exactly a knot
            case 1: x = a[u32(r.range(0, s64(n - 1)))] + 0.5f; break; // between two
            case 2: x = float(s32(r.range(-60, 60))); break;          // anywhere
            case 3: x = a[n - 1] + float(r.range(1, 20)); break;      // past the curve
            default: x = a[0] - float(r.range(1, 20)); break;         // before it
        }
        for (u32 k = 0; k < n; k++) {
            ee.w32(kA + 4 * k, fb(a[k]));
            ee.w32(kB + 4 * k, fb(b[k]));
        }
        std::vector<u8> mem(kFull);
        ee.read_bytes(0, mem.data(), kFull);
        const u32 orig = ee.call(0x0021CE48, {Arg::integer(0), Arg::ptr(kA), Arg::ptr(kB),
                                              Arg::integer(n), Arg::fbits(fb(x))})
                             .f0;
        std::vector<u8> port = mem;
        const u32 got = fight::flow_curve_lookup(port, kA, kB, n, fb(x));
        ctx.sample();
        ctx.expect_eq(u64(orig), u64(got), [&] { return "f0 bits"; });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(sound_announce_select,
          "fn_00222FE8 vs t4r::fight::sound_announce_select") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357A00, 0x340000);  // the sound stream pointer and length
        ee.w32(0x357A04, u32(ctx.rng.range(0, 0x40)) * 4);
        for (u32 k = 0; k < 0x2B; k++) {  // the table rows
            const u32 e = 0x31ACA8 + 24 * k;
            ee.w32(e + 4, u32(ctx.rng.range(0, 8)));
            ee.w32(e + 8, ctx.rng.chance(0.2) ? 0u : u32(ctx.rng.range(1, 0xFF)));
            ee.w32(e + 0xC, u32(ctx.rng.range(0, 0xFF)));
            ee.w32(e + 0x10, ctx.rng.chance(0.25) ? 0u : u32(ctx.rng.range(1, 5)));
        }
        const u32 idx = u32(ctx.rng.range(0, 0x30));
        const u32 mode = u32(ctx.rng.range(0, 3));
        const u32 a3 = u32(ctx.rng.range(0, 10));
        const s32 seed = s32(ctx.rng.range(-6, 6));
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig = u32(ee.call(0x00222FE8, {Arg::integer(idx), Arg::integer(0),
                                                  Arg::integer(mode), Arg::integer(a3),
                                                  Arg::integer(s64(seed))})
                                 .v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::sound_announce_select(port, idx, mode, a3, u32(seed));
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(obj_xform_inverse_20e720,
          "fn_0020E720 vs t4r::fight::obj_xform_inverse_20e720") {
    std::vector<u8> ram(0x359000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000, out = 0x341000, p = 0x342000;  // outside .text
        auto rnd = [&] { return u32(ctx.rng.range(0x30000000, 0x42000000)); };
        for (u32 a = o; a < o + 0x60; a += 4)  // the matrix at o+0x10 and the quad at o+0x40
            ee.w32(a, rnd());
        for (u32 a = out; a < out + 0x40; a += 4)
            if (ctx.rng.chance(0.5)) ee.w32(a, rnd());
        for (u32 a = p; a < p + 0x10; a += 4)  // the point
            ee.w32(a, rnd());
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{o, 0x60}, {out, 0x40}, {p, 0x10}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        const u64 orig =
            ee.call(0x0020E720, {Arg::ptr(o), Arg::ptr(out), Arg::ptr(p)}).v0.lo;
        const u64 got = fight::obj_xform_inverse_20e720(ram, o, out, p, 0x343000);
        ctx.expect_eq(orig, got, [&] { return "return"; });
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 a = ee.r8(at + k), b = ram[at + k];
                if (a != b) {
                    ctx.expect_eq(u64(a), u64(b),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(obj_list_stage_items_20ae10,
          "fn_0020AE10 vs t4r::fight::obj_list_stage_items_20ae10") {
    ctx.iterations = std::min(ctx.iterations, 500);
    std::vector<u8> ram(0x1B3E000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 list = 0x5000, lbase = 0x7000, items = 0x100000, out = 0x101000;
        ee.w32(0x357D38, u32(ctx.rng.range(0, 15)));  // flow_mode
        ee.w32(0x1B3D6D8, u32(ctx.rng.range(0, 0xFFFFFFFF)));  // heap slot 2
        ee.w32(0x1B3D6DC, 0u);                                //   limit
        ee.w32(0x1B3D6E0, 0x1B00000u);                        //   cursor
        const s32 nEnt = ctx.rng.range(0, 4);
        ee.w32(list + 0x50, u32(nEnt));
        ee.w32(list + 0x54, lbase);
        for (s32 k = 0; k < nEnt; k++) {  // the list entries, key k
            const u32 blk = 0x20000 + 0x200 * u32(k);
            ee.w32(lbase + 0x70 * u32(k) + 0x60, u32(k));
            ee.w32(lbase + 0x70 * u32(k) + 0x68, blk - 0xC);
            const s32 nE = ctx.rng.range(0, 4);
            ee.w32(blk, u32(nE));
            ee.w32(blk + 4, 0);
            for (s32 i = 0; i < nE; i++) {
                ee.w32(blk + 8 + 8 * u32(i), ctx.rng.chance(0.6) ? 3u : 1u);
                ee.w32(blk + 0xC + 8 * u32(i),
                       ctx.rng.chance(0.8) ? 0xAA00u + 0x100 * u32(i) : 0u);
            }
        }
        const s32 n = ctx.rng.range(-2, 6);
        for (s32 k = 0; k < 6; k++) {  // the items
            ee.w32(items + 0x80 * u32(k) + 0x48,
                   u32(ctx.rng.chance(0.3) ? 0xFFFFu : ctx.rng.range(0, 3)));
            ee.w32(items + 0x80 * u32(k) + 0x58, u32(s32(ctx.rng.range(-1, 4))));
            ee.w32(items + 0x80 * u32(k) + 0x70, 0x30000u - 0x40 + 0x100 * u32(k));
        }
        for (u32 j = 0; j < 10; j++)  // the collected items: matrices at +0, +0x9C
            for (u32 a = 0; a < 0xA0; a += 4)
                ee.w32(0xAA00 + 0x100 * j + a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(out, 0x101010);  // the record cursor
        ee.w32(0x2C6EA4, u32(ctx.rng.range(0, 3)));  // the pool slot counter
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {
            {0, 0x600}, {0x5000, 0x60}, {0x7000, 0x200}, {0x20000, 0x900},
            {0x30000, 0x700}, {0xAA00, 0xB00}, {0x100000, 0x300}, {0x101000, 0x100},
            {0x2C6EA0, 8}, {0x357D38, 4}, {0x1AFE000, 0x2000}, {0x1B3D6D8, 12}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        const u64 orig = ee.call(0x0020AE10, {Arg::integer(s64(n)), Arg::ptr(items),
                                              Arg::ptr(list), Arg::ptr(out)})
                             .v0.lo;
        const u64 got = fight::obj_list_stage_items_20ae10(ram, u32(n), items, list, out);
        ctx.expect_eq(orig, got, [&] { return "return"; });
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 a = ee.r8(at + k), b = ram[at + k];
                if (a != b) {
                    ctx.expect_eq(u64(a), u64(b),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(obj_list_collect_sort_apply,
          "fn_0020AEC8 vs t4r::fight::obj_list_collect_sort_apply") {
    ctx.iterations = std::min(ctx.iterations, 150);
    constexpr u32 kFile = 0x1B2A000, kLbase = 0x1B22000, kKey = 0x1B23000;
    constexpr u32 kS1 = 0x1B30000, kIt1 = 0x1B31000, kIt2 = 0x1B32000;
    std::vector<u8> ram(0x1B3E000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        // u32@0x2C6E88 names the two tables; u32@0x1B33B18 is the stage's link file
        ee.w32(0x1B33B18, kFile);
        ee.w32(0x2C6E88, r.chance(0.1) ? 0u : kS1);
        for (u32 a = kS1; a < kS1 + 0x60; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(kS1 + 0x34, u32(r.range(0, 3)));  // count and base of the stride-0x60 items
        ee.w32(kS1 + 0x38, kIt1);
        ee.w32(kS1 + 0x3C, u32(r.range(0, 3)));  //   and of the stride-0x80 ones
        ee.w32(kS1 + 0x40, kIt2);
        ee.w32(0x357D38, u32(r.range(0, 15)));  // flow_mode, read by the staging callee
        ee.w32(0x1B3D6D8, u32(r.range(0, 0xFFFFFFFF)));  // heap slot 2
        ee.w32(0x1B3D6DC, 0u);
        ee.w32(0x1B3D6E0, 0x1B00000u);
        ee.w32(0x2C6EA4, u32(r.range(0, 3)));  // the pool slot counter
        const s32 nEnt = r.range(0, 4);
        ee.w32(kFile + 0x50, u32(nEnt));  // the entry table both collects look keys up in
        ee.w32(kFile + 0x54, kLbase);
        for (s32 k = 0; k < nEnt; k++) {
            const u32 blk = 0x20000 + 0x200 * u32(k);
            ee.w32(kLbase + 0x70 * u32(k) + 0x60, u32(k));
            ee.w32(kLbase + 0x70 * u32(k) + 0x68, blk - 0xC);
            ee.w32(kLbase + 0x70 * u32(k) + 0x6C, kKey + 0x10 * u32(k));
            const s32 nE = r.range(0, 4);
            ee.w32(blk, u32(nE));
            ee.w32(blk + 4, 0);
            for (s32 i = 0; i < nE; i++) {
                ee.w32(blk + 8 + 8 * u32(i), r.chance(0.6) ? 3u : 1u);
                ee.w32(blk + 0xC + 8 * u32(i), r.chance(0.8) ? 0xAA00u + 0x100 * u32(i) : 0u);
            }
        }
        for (s32 k = 0; k < 4; k++) {  // the stride-0x60 items
            ee.w32(kIt1 + 0x60 * u32(k) + 0x48, u32(r.chance(0.3) ? 0xFFFF : r.range(0, 3)));
            ee.w32(kIt1 + 0x60 * u32(k) + 0x58, u32(s32(r.range(-1, 4))));
        }
        for (s32 k = 0; k < 4; k++) {  // the stride-0x80 items
            ee.w32(kIt2 + 0x80 * u32(k) + 0x48, u32(r.chance(0.3) ? 0xFFFF : r.range(0, 3)));
            ee.w32(kIt2 + 0x80 * u32(k) + 0x58, u32(s32(r.range(-1, 4))));
            ee.w32(kIt2 + 0x80 * u32(k) + 0x70, 0x30000u - 0x40 + 0x100 * u32(k));
        }
        for (u32 j = 0; j < 10; j++)  // the collected items' matrices
            for (u32 a = 0; a < 0xA0; a += 4)
                ee.w32(0xAA00 + 0x100 * j + a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kKey; a < kKey + 0x80; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {
            {0x1B21640, 0x400}, {0x1B22000, 0x200}, {0x1B23000, 0x80},
            {0x2C6E80, 0x10},  {0x1B30000, 0x60},  {0x1B31000, 0x180}, {0x1B32000, 0x400},
            {0x20000, 0x900},  {0x30000, 0x700},  {0xAA00, 0xB00},     {0x2C6EA0, 8},
            {0x357D38, 4},     {0x1AFE000, 0x2000}, {0x1B00000, 0x2000}, {0x1B3D6D8, 12},
            {0x1B33B00, 0x40}, {kFile, 0x60}};
        for (auto [at, len] : regions) ee.read_bytes(at, ram.data() + at, len);
        ee.call(0x0020AEC8, {});
        fight::obj_list_collect_sort_apply(ram);
        ctx.sample();
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 a = ee.r8(at + k), b = ram[at + k];
                if (a != b) {
                    ctx.expect_eq(u64(a), u64(b), [&] { return "byte @" + hex32(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(fighter_reset_1b0_quats,
          "fn_00183AD0 vs t4r::fight::fighter_reset_1b0_quats") {
    std::vector<u8> ram(0x2000000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 F = 0x340000, ctrl = 0x341000, arr = 0x342000;  // outside .text
        ee.w32(F + 0xF08, ctrl);
        ee.w32(ctrl + 0x1B0, arr);
        for (u32 a = arr; a < arr + 0x280; a += 4)  // the 38 stride-0x10 entries
            if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = F + 0xEB0; a < F + 0xEC0; a += 4)  // the speed-mode fields
            if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x357BB0; a < 0x357BD0; a += 4)  // the side globals
            if (ctx.rng.chance(0.6)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // The port's image: every region the reset reads or writes, copied before the call.
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {
            {F, 0xF10}, {ctrl + 0x1B0, 4}, {arr, 0x280}, {0x357BB0, 0x20}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        const u64 orig = u32(ee.call(0x00183AD0, {Arg::ptr(F)}).v0.lo);
        const u32 got = fight::fighter_reset_1b0_quats(ram, F);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 a = ee.r8(at + k), b = ram[at + k];
                if (a != b) {
                    ctx.expect_eq(u64(a), u64(b),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(obj_tag_52_six_keys, "fn_0026B648 vs t4r::fight::obj_tag_52_six_keys") {
    std::vector<u8> ram(0x1E35000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x341000, list = 0x342000, objs = 0x343000;  // outside .text
        ee.w32(0x2C1148 + 0x54 * 0x6C + 0x1C,
               u32(ctx.rng.chance(0.3) ? 3 : ctx.rng.range(0, 6)));  // the slot_1c_eq3 gate
        for (u32 k = 0; k < 6; k++)  // the six keys, stride 8
            ee.w32(0x310938 + 8 * k, u32(ctx.rng.range(0, 10)));
        ee.w32(0x1E3410C, o);
        const u32 n = u32(ctx.rng.range(0, 8));
        ee.w32(o + 0x28, n);  // s32 count
        ee.w32(o + 0x30, list);
        for (u32 k = 0; k < 8; k++)  // the list: object pointers or null
            ee.w32(list + 4 * k, ctx.rng.chance(0.2) ? 0u : objs + 0x100 * k);
        for (u32 k = 0; k < 8; k++) {  // the objects: tags at +0x52, keys at +0x54
            ee.w16(objs + 0x100 * k + 0x52, u16(ctx.rng.range(0, 0xFFFF)));
            ee.w32(objs + 0x100 * k + 0x54, u32(ctx.rng.range(0, 10)));
        }
        const u32 tag = u32(ctx.rng.range(0, 0xFFFF));
        std::fill(ram.begin(), ram.end(), u8(0));
        const std::pair<u32, u32> regions[] = {{0x50, 8}, {0x310938, 0x18}, {0x2C34D4, 4},
                                               {0x1E34108, 8}, {o, 0x2900}};
        for (auto [at, len] : regions)
            ee.read_bytes(at, ram.data() + at, len);
        const u64 orig = u32(ee.call(0x0026B648, {Arg::integer(tag)}).v0.lo);
        const u32 got = fight::obj_tag_52_six_keys(ram, tag);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (auto [at, len] : regions)
            for (u32 k = 0; k < len; k++) {
                const u8 a = ee.r8(at + k), b = ram[at + k];
                if (a != b) {
                    ctx.expect_eq(u64(a), u64(b),
                                  [&] { return "byte @" + std::to_string(at + k); });
                    break;
                }
            }
    }
}

DIFF_TEST(text_record_build, "fn_0022C3D0 vs t4r::fight::text_record_build") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 fp = 0x340000, p = 0x341000, str = 0x342000;  // outside .text
        ee.w32(fp, p);
        for (u32 k = 0; k < 0x80; k++)  // the lead table: half the lead bytes active
            ee.w8(0x30F9D0 + k, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xFF)));
        for (u32 k = 0; k < 64; k++)  // the source string, a quarter zeros
            ee.w8(str + k, u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(1, 0xFF)));
        for (u32 a = p; a < p + 0x80; a += 4)  // the record area
            if (ctx.rng.chance(0.4)) ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 w2 = u32(ctx.rng.range(0, 0xFFFF)), w4 = u32(ctx.rng.range(0, 0xFFFF));
        const u32 w6 = u32(ctx.rng.range(0, 0xFFFF)), b8 = u32(ctx.rng.range(0, 0xFF));
        const u32 b9 = u32(ctx.rng.range(0, 0xFF)), bA = u32(ctx.rng.range(0, 0xFF));
        std::vector<u8> mem(0x359000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig = u32(ee.call(0x0022C3D0,
                                     {Arg::ptr(fp), Arg::integer(w2), Arg::integer(w4),
                                      Arg::integer(w6), Arg::integer(b8), Arg::integer(b9),
                                      Arg::integer(bA), Arg::ptr(str)})
                                 .v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::text_record_build(port, fp, w2, w4, w6, b8, b9, bA, str);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue;  // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(text_append_sjis, "fn_0022B078 vs t4r::fight::text_append_sjis") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x5000, src = 0x5200;
        for (u32 k = 0; k < 0x80; k++) // the lead table: half the lead bytes active
            ee.w8(0x30F9D0 + k, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xFF)));
        for (u32 k = 0; k < 64; k++) { // dst string and source, a quarter zeros
            ee.w8(dst + k, u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(1, 0xFF)));
            ee.w8(src + k, u8(ctx.rng.chance(0.25) ? 0 : ctx.rng.range(1, 0xFF)));
        }
        std::vector<u8> mem(0x310000);
        ee.read_bytes(0, mem.data(), mem.size());
        const u64 orig = u32(ee.call(0x0022B078, {Arg::ptr(dst), Arg::ptr(src)}).v0.lo);
        std::vector<u8> orig_mem(mem.size());
        ee.read_bytes(0, orig_mem.data(), orig_mem.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const u32 got = fight::text_append_sjis(port, dst, src);
        ctx.expect_eq(orig, u64(got), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (i >= 0x1FF000 && i < 0x200000) continue; // the interpreter's stack
            if (orig_mem[i] != port[i]) {
                ctx.expect_eq(u64(orig_mem[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(text_tag_cmp, "fn_0022B120 vs t4r::fight::text_tag_cmp") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 text = 0x5000, pattern = 0x5100;
        for (u32 k = 0; k < 0x80; k++) // the lead table: half the lead bytes active
            ee.w8(0x30F9D0 + k, u8(ctx.rng.chance(0.5) ? 0 : ctx.rng.range(1, 0xFF)));
        for (u32 a = 0; a < 0x100; a += 1) {
            // mostly ASCII, some high bytes, with forced NULs so both strings end
            ee.w8(text + a, ctx.rng.chance(0.1) ? 0 : u8(ctx.rng.chance(0.25) ? ctx.rng.range(0x80, 0xFF) : ctx.rng.range(1, 0x7F)));
            ee.w8(pattern + a, ctx.rng.chance(0.1) ? 0 : u8(ctx.rng.chance(0.25) ? ctx.rng.range(0x80, 0xFF) : ctx.rng.range(1, 0x7F)));
        }
        if (ctx.rng.chance(0.4)) // sometimes make them equal for a stretch
            for (u32 a = 0; a < u32(ctx.rng.range(0, 0x40)); a++) ee.w8(text + a, ee.r8(pattern + a));
        std::vector<u8> mem(0x310000); // reaches the lead table
        ee.read_bytes(0, mem.data(), mem.size());
        const CallResult r = ee.call(0x0022B120, {Arg::ptr(text), Arg::ptr(pattern)});
        std::vector<u8> orig(mem.size());
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = mem;
        ctx.sample();
        const s32 got = fight::text_tag_cmp(port, text, pattern);
        ctx.expect_eq(u64(s64(s32(r.v0.lo))), u64(s64(got)), [&] { return "return"; });
        for (u32 i = 0; i < mem.size(); i++) {
            if (orig[i] != port[i]) {
                ctx.expect_eq(u64(orig[i]), u64(port[i]),
                              [&] { return "ram @" + std::to_string(i); });
                break;
            }
        }
    }
}

DIFF_TEST(round_next_health, "fn_001988C8 vs t4r::fight::round_next_health") {
    ctx.iterations = std::min(ctx.iterations, 300);  // compares the whole window each round
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;
        for (u32 p = 0x340000; p < 0x361000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x2AC868, ctx.rng.chance(0.4) ? 0u : 1u);  // the replay flag
        ee.w8(0x2A8C01, u8(ctx.rng.range(0, 2)));         // the carry-health gate
        ee.w32(0x3577C0, 0x360000);                       // the replay entry array
        std::vector<u8> base(0x361000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes f
        ee.call(0x001988C8, {Arg::integer(f)});
        std::vector<u8> orig(0x361000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::round_next_health(port, f);
        ctx.sample();
        for (u32 p = 0; p < 0x361000; p++) {
            if (p >= 0x1FF000 && p < 0x200000) p = 0x1FFFFF;  // the interpreter stack
            ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
        }
    }
}

DIFF_TEST(round_replay_health, "fn_0019B2A0 vs t4r::fight::round_replay_health") {
    ctx.iterations = std::min(ctx.iterations, 300);  // compares the whole window each round
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;
        for (u32 p = 0x340000; p < 0x361000; p += 4)
            ee.w32(p, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w16(f + 0x3E, u16(ctx.rng.range(0, 3)));  // often the skipping index 2
        ee.w32(0x3577C0, 0x360000);                  // the entry array
        std::vector<u8> base(0x361000);
        ee.read_bytes(0, base.data(), base.size());  // snapshot: the original writes f
        ee.call(0x0019B2A0, {Arg::integer(f)});
        std::vector<u8> orig(0x361000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::round_replay_health(port, f);
        ctx.sample();
        for (u32 p = 0; p < 0x361000; p++) ctx.expect_eq(orig[p], port[p], [&] { return "byte"; });
    }
}

DIFF_TEST(flow_demo_health_reset, "fn_001B4090 vs t4r::fight::flow_demo_health_reset") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // outside .text
        ee.w32(0x2A8BF8, ctx.rng.chance(0.5) ? 9u : u32(ctx.rng.range(0, 10)));  // demo mode
        ee.w32(0x357D38, ctx.rng.chance(0.5) ? 4u : u32(ctx.rng.range(0, 5)));   // playback sub
        ee.w32(f + 0x4C, ctx.rng.chance(0.7) ? 0u : 1u);
        ee.w8(f + 0x19D, u8(ctx.rng.chance(0.6) ? 1 : ctx.rng.range(0, 3)));
        const s32 st = ctx.rng.chance(0.4) ? 0xE : ctx.rng.range(-30000, 30000);
        ee.w16(f + 0x40, u16(st));
        for (const u32 o : {0x6BCu, 0x6C0u, 0x6C4u}) ee.w32(f + o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original may write the health
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001B4090, {Arg::ptr(f)});
        fight::flow_demo_health_reset(ram, f);
        ctx.sample();
        for (const u32 o : {0x6BCu, 0x6C0u, 0x6C4u})
            ctx.expect_eq(ee.r32(f + o), rd32(ByteSpan(ram), f + o),
                          [&] { return "word @" + hex32(f + o); });
    }
}

DIFF_TEST(flow_set_1e375e0_pair, "fn_0027D830 / fn_0027DF50 vs t4r::fight::flow_set_1e375e0_pair") {
    ctx.iterations = std::min(ctx.iterations, 300);  // the window reaches 0x1E38000
    for (int it = 0; it < ctx.iterations; ++it) {
        const bool second = ctx.rng.chance(0.5);  // 0x27DF50 uses word 0x6C
        const u32 word = second ? 0x6C : 0x63;
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = ctx.rng.chance(0.3) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF));
        const u32 b = ctx.rng.chance(0.3) ? 0u : u32(ctx.rng.range(1, 0xFFFFFFFF));
        ee.w32(0x1E375E8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1E375F0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1E375F4, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CC9420 + 4 * 0x63u, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CC9420 + 4 * 0x6Cu, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(0x1E38000);
        ee.read_bytes(0, base.data(), base.size());
        ee.call(second ? 0x0027DF50 : 0x0027D830,
                {Arg::integer(s64(s32(a))), Arg::integer(s64(s32(b)))});
        std::vector<u8> orig(0x1E38000);
        ee.read_bytes(0, orig.data(), orig.size());
        std::vector<u8> port = base;
        fight::flow_set_1e375e0_pair(port, a, b, word);
        ctx.sample();
        for (u32 p = 0x1E375E0; p < 0x1E375F8; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "byte @" + hex32(p); });
        for (u32 p = 0x1CC9420 + 4 * word; p < 0x1CC9420 + 4 * word + 4; p++)
            ctx.expect_eq(orig[p], port[p], [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_357a10, "fn_002257E0 vs t4r::fight::flow_get_357a10") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357A10, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x002257E0, {Arg::integer(0x1111), Arg::integer(0x2222)}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357a10(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_sync_357e18, "fn_0019B260 vs t4r::fight::flow_sync_357e18") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357A10, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x357E18, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u64 orig = u32(ee.call(0x0019B260, {}).v0.lo);
        std::vector<u8> ram(0x359000);  // the window reaches 0x357E18
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::flow_sync_357e18(ram);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        ctx.expect_eq(ee.r32(0x357E18), rd32(ByteSpan(ram), 0x357E18), [&] { return "store"; });
    }
}

DIFF_TEST(flow_set_356c08, "fn_002155E0 vs t4r::fight::flow_set_356c08") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356C08, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x002155E0, {Arg::integer(v)});
        const u64 orig = ee.r32(0x356C08);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_356c08(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x356C08), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_356c10, "fn_00215590 vs t4r::fight::flow_get_356c10") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356C10, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00215590, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_356c10(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3579d8, "fn_00213F80 vs t4r::fight::flow_get_3579d8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3579D8, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00213F80, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_3579d8(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3579b4, "fn_0020E4B0 vs t4r::fight::flow_get_3579b4") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3579B4, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x0020E4B0, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_3579b4(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(leaf_noop, "fn_00209170 / fn_002106F8 vs t4r::fight::leaf_noop") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 addr = 0x350000 + 4 * u32(ctx.rng.range(0, 0x1000));
        const u32 before = u32(ctx.rng.range(0, 0xFFFFFFFF));
        ee.w32(addr, before);
        const u64 v0 = ee.call(0x00209170, {}).v0.lo;
        const u64 v1 = ee.call(0x002106F8, {}).v0.lo;
        ctx.sample();
        // The leaves touch nothing: v0 keeps its entry value and RAM is untouched.
        ctx.expect_eq(u64(before), ee.r32(addr), [&] { return "ram"; });
        ctx.expect_eq(v0, u64(0), [&] { return "v0"; });
        ctx.expect_eq(v1, u64(0), [&] { return "v0 2"; });
    }
}

DIFF_TEST(flow_get_35796c, "fn_00202728 vs t4r::fight::flow_get_35796c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x35796C, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x00202728, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_35796c(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_set_35688c, "fn_001EF420 vs t4r::fight::flow_set_35688c") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x35688C, u32(ctx.rng.range(0, 0x7FFFFFFF)));
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        ee.call(0x001EF420, {Arg::integer(v)});
        const u64 orig = ee.r32(0x35688C);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_set_35688c(ram, v);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x35688C), [&] { return "word"; });
    }
}

DIFF_TEST(flow_clear_356888, "fn_001EF128 vs t4r::fight::flow_clear_356888") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356888, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.call(0x001EF128, {});
        // Compare the whole word: the original clears only the low halfword.
        const u64 orig = ee.r32(0x356888);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::flow_clear_356888(ram);
        ctx.sample();
        ctx.expect_eq(orig, rd32(ByteSpan(ram), 0x356888), [&] { return "word"; });
    }
}

DIFF_TEST(leaf_identity, "fn_001EE2C8 vs t4r::fight::leaf_identity") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u32 v = u32(ctx.rng.range(0, 0x7FFFFFFF)) | (ctx.rng.chance(0.5) ? 0x80000000u : 0u);
        // daddu sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ctx.ee.call(0x001EE2C8, {Arg::integer(v)}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, fight::leaf_identity(v), [&] { return "identity"; });
    }
}

DIFF_TEST(flow_get_356710, "fn_001E9E20 vs t4r::fight::flow_get_356710") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356710, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001E9E20, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_356710(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(flow_get_3564b8, "fn_001DFFD0 vs t4r::fight::flow_get_3564b8") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        // The byte is the low byte of a random word; over the samples both signs are covered.
        ee.w32(0x3564B8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        // lb sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ctx.ee.call(0x001DFFD0, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(u32(fight::flow_get_3564b8(ByteSpan(ram)))), [&] { return "byte"; });
    }
}

DIFF_TEST(flow_get_357864, "fn_001DE760 vs t4r::fight::flow_get_357864") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357864, u32(ctx.rng.range(0, 0x7FFFFFFF)) |
                             (ctx.rng.chance(0.5) ? 0x80000000u : 0u));
        // lw sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ee.call(0x001DE760, {}).v0.lo);
        std::vector<u8> ram(0x358000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, fight::flow_get_357864(ByteSpan(ram)), [&] { return "word"; });
    }
}

DIFF_TEST(leaf_minus_one, "fn_001D3DD8 / fn_001D3DE0 vs t4r::fight::leaf_minus_one") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        // addiu -1 sign-extends into the 64-bit register; callers use the low 32 bits.
        const u64 orig = u32(ctx.ee.call(0x001D3DD8, {}).v0.lo);
        const u64 orig2 = u32(ctx.ee.call(0x001D3DE0, {}).v0.lo);
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::leaf_minus_one()), [&] { return "minus one"; });
        ctx.expect_eq(orig2, u64(fight::leaf_minus_one()), [&] { return "minus one 2"; });
    }
}

DIFF_TEST(leaf_one, "fn_001CA2D0 / fn_002695A8 vs t4r::fight::leaf_one") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x001CA2D0, {}).v0.lo;
        const u64 orig2 = ctx.ee.call(0x002695A8, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::leaf_one()), [&] { return "one"; });
        ctx.expect_eq(orig2, u64(fight::leaf_one()), [&] { return "one 2"; });
    }
}

DIFF_TEST(flow_gate_one, "fn_001BB4A8 vs t4r::fight::flow_gate_one") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x357830, u32(ctx.rng.range(0, 0x14)));  // the flow state the gate re-reads
        const u64 orig = ee.call(0x001BB4A8, {}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::flow_gate_one(ByteSpan(ram))), [&] { return "one"; });
        ctx.expect_eq(ee.r32(0x357830), rd32(ByteSpan(ram), 0x357830), [&] { return "state"; });
    }
}

DIFF_TEST(leaf_zero, "fn_001C557C vs t4r::fight::leaf_zero") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x001C557C, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::leaf_zero()), [&] { return "zero"; });
    }
}

DIFF_TEST(gate_zero, "fn_00197CC0 vs t4r::fight::gate_zero") {
    ctx.iterations = std::min(ctx.iterations, 200);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        const u64 orig = ctx.ee.call(0x00197CC0, {}).v0.lo;
        ctx.sample();
        ctx.expect_eq(orig, u64(fight::gate_zero()), [&] { return "zero"; });
    }
}

DIFF_TEST(vec_normalize3_to, "fn_001D4E90 vs t4r::fight::vec::normalize3_to") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 src = 0x341000;  // outside .text
        const u32 dst = ctx.rng.chance(0.2) ? src : 0x340000;  // the original reads before it writes
        for (u32 k = 0; k < 4; ++k) {
            const u32 mag = u32(ctx.rng.range(0x30000000, 0x42000000));
            ee.w32(src + 4 * k, mag | (u32(ctx.rng.range(0, 1)) << 31));
        }
        std::vector<u8> ram(0x359000);  // snapshot before: dst may alias src
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x001D4E90, {Arg::ptr(dst), Arg::ptr(src)}).v0.lo;
        const u32 ours = fight::vec::normalize3_to(ram, dst, src);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "scale"; });
        for (u32 k = 0; k < 4; ++k) {
            const u32 addr = dst + 4 * k;
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "lane"; });
        }
    }
}

namespace {
Ee* s_gate_ee = nullptr;
std::span<u8> s_gate_ram;
// Runs the callee as the original in the interpreter, then copies back the block it writes
// (0x1CC98FC/0x1CC9900 and the 0x48-byte records at 0x1CC9930) into the port's RAM.
u32 gate_call_hook(std::span<u8>, u32 addr, const u32* args, u32 n) {
    std::vector<Arg> a;
    for (u32 i = 0; i < n; i++)
        a.push_back(Arg::integer(s64(s32(args[i]))));
    const u32 r = u32(s_gate_ee->call_nested(addr, a, 0x342000).v0.lo);
    s_gate_ee->read_bytes(0x1CC9000, s_gate_ram.data() + 0x1CC9000, 0x1CCA000 - 0x1CC9000);
    return r;
}
} // namespace

DIFF_TEST(obj_store_0_call_218460_gate,
          "fn_0021F500 vs t4r::fight::obj_store_0_call_218460_gate") {
    ctx.iterations = std::min(ctx.iterations, 400);  // the 0x1CCA000 window is big
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_gate_ee = &ee;
        const u32 o = 0x340000;  // outside .text
        const s32 v = s32(ctx.rng.range(-4, 4));
        ee.w32(o, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x356C40, u32(ctx.rng.range(0, 8)));  // the record index 0x218460 uses
        ee.w8(0x2A8C21, u8(ctx.rng.range(0, 255)));
        ee.w32(0x1CC98FC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x1CC9900, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 12; k++)  // the 0x48-byte records at 0x1CC9930
            for (u32 j = 0; j < 0x48; j += 4)
                ee.w32(0x1CC9930u + 0x48 * k + j, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x1CCA000);  // snapshot before: the callees write the records
        ee.read_bytes(0, ram.data(), ram.size());
        s_gate_ram = ram;
        ee.call(0x0021F500, {Arg::ptr(o), Arg::integer(s64(v))});
        fight::obj_store_0_call_218460_gate(ram, o, u32(v), gate_call_hook);
        ctx.sample();
        for (const u32 addr : {o, 0x1CC98FCu, 0x1CC9900u})
            ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "word"; });
        for (u32 k = 0; k < 12; k++)
            for (u32 j = 0; j < 0x48; j += 4) {
                const u32 addr = 0x1CC9930u + 0x48 * k + j;
                ctx.expect_eq(ee.r32(addr), rd32(ByteSpan(ram), addr), [&] { return "record"; });
            }
    }
}

DIFF_TEST(obj_0c_records_3c_absolute, "fn_00206810 vs t4r::fight::obj_0c_records_3c_absolute") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x340000;  // outside .text
        const u32 n = u32(ctx.rng.range(0, 6));
        ee.w32(obj + 0x30, n);
        for (u32 i = 0; i < n + 2; i++)
            ee.w32(obj + i * 0xCu + 0x3C,
                   ctx.rng.chance(0.25) ? 0u : u32(ctx.rng.range(0, 0x1000)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original rewrites the fields
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x00206810, {Arg::ptr(obj)});
        fight::obj_0c_records_3c_absolute(ram, obj);
        ctx.sample();
        for (u32 i = 0; i < n + 2; i++)  // +2 records catch writes past the loop
            ctx.expect_eq(ee.r32(obj + i * 0xCu + 0x3C), rd32(ByteSpan(ram), obj + i * 0xCu + 0x3C),
                          [&] { return "pointer"; });
        ctx.expect_eq(ee.r32(obj + 0x30), rd32(ByteSpan(ram), obj + 0x30), [&] { return "count"; });
    }
}

DIFF_TEST(obj_0c_records_3c_absolute_once,
          "fn_00206860 vs t4r::fight::obj_0c_records_3c_absolute_once") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x340000;  // outside .text
        const u32 n = u32(ctx.rng.range(0, 6));
        ee.w32(obj + 0x30, n);
        ee.w8(obj + 0x10, u8(ctx.rng.range(0, 255)));
        for (u32 i = 0; i < n + 2; i++)
            ee.w32(obj + i * 0xCu + 0x3C,
                   ctx.rng.chance(0.25) ? 0u : u32(ctx.rng.range(0, 0x1000)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original rewrites the fields
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x00206860, {Arg::ptr(obj)}).v0.lo;
        const s32 ours = fight::obj_0c_records_3c_absolute_once(ram, obj);
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(ours)), [&] { return "return"; });
        for (u32 i = 0; i < n + 2; i++)
            ctx.expect_eq(ee.r32(obj + i * 0xCu + 0x3C), rd32(ByteSpan(ram), obj + i * 0xCu + 0x3C),
                          [&] { return "pointer"; });
        ctx.expect_eq(ee.r8(obj + 0x10), rd8(ByteSpan(ram), obj + 0x10), [&] { return "flag"; });
    }
}

DIFF_TEST(obj_list_0c_append, "fn_0020AFD8 vs t4r::fight::obj_list_0c_append") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 obj = 0x340000, arena = 0x341000;  // outside .text
        const u32 nodes = 24;
        ee.w32(obj + 0x18, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(obj + 0x0C, arena + 0xC * u32(ctx.rng.range(0, 32)));  // sentinel next
        ee.w32(obj + 0x14, arena + 0xC * u32(ctx.rng.range(0, 32)));  // sentinel prev
        for (u32 k = 0; k < nodes; k++) {
            ee.w32(arena + 0xC * k + 0x4, arena + 0xC * u32(ctx.rng.range(0, 32)));
            ee.w32(arena + 0xC * k + 0x8, arena + 0xC * u32(ctx.rng.range(0, 32)));
        }
        const u32 s = u32(ctx.rng.range(0, 16)), i = u32(ctx.rng.range(0, 8));
        const u32 node = arena + 0xC * s;
        std::vector<u8> ram(0x359000);  // snapshot before: the original rewires the list
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0020AFD8, {Arg::ptr(obj), Arg::integer(i), Arg::ptr(node)});
        fight::obj_list_0c_append(ram, obj, i, node);
        ctx.sample();
        for (u32 k = 0; k < nodes; k++)
            for (const u32 off : {4u, 8u})
                ctx.expect_eq(ee.r32(arena + 0xC * k + off),
                              rd32(ByteSpan(ram), arena + 0xC * k + off), [&] { return "link"; });
        for (const u32 a : {obj + 0x0Cu, obj + 0x10u, obj + 0x14u, obj + 0x18u})
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "head"; });
    }
}

DIFF_TEST(flow_submode_13_or_1cc9620_lt4,
          "fn_00216830 vs t4r::fight::flow_submode_13_or_1cc9620_lt4") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2A8BF8, u32(ctx.rng.chance(0.5) ? 9 : ctx.rng.range(0, 10)));
        ee.w32(0x357D44, u32(ctx.rng.chance(0.5) ? 0x13 : ctx.rng.range(0, 0x20)));
        ee.w32(0x1CC9620, u32(ctx.rng.chance(0.5) ? ctx.rng.range(0, 3) : ctx.rng.range(4, 9)));
        const u64 orig = ee.call(0x00216830, {}).v0.lo;
        std::vector<u8> ram(0x1CCA000);
        ee.read_bytes(0, ram.data(), ram.size());
        const s32 ours = fight::flow_submode_13_or_1cc9620_lt4(
            ram, [](std::span<u8> r, u32, const u32*, u32) { return fight::flow_submode(r); });
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(ours)), [&] { return "flag"; });
    }
}

DIFF_TEST(ease_sin_lerp, "fn_0021CBC8 vs t4r::fight::ease_sin_lerp") {
    for (int it = 0; it < ctx.iterations; ++it) {
        // |a·pi/2| stays inside sdk::sinf's bit-exact band (|x| <= 201).
        const u32 a = std::bit_cast<u32>(float(ctx.rng.range(-6400, 6400)) / 100.0f);
        const u32 b = ctx.rng.chance(0.3) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                          : std::bit_cast<u32>(ctx.rng.range(-1000, 1000) / 4.0f);
        const u32 c = ctx.rng.chance(0.3) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                          : std::bit_cast<u32>(ctx.rng.range(-1000, 1000) / 4.0f);
        ctx.ee.reset();
        ctx.ee.call(0x0021CBC8, {Arg::fbits(a), Arg::fbits(b), Arg::fbits(c)});
        const u32 ours = fight::ease_sin_lerp(a, b, c);
        ctx.sample();
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours),
                      [&] { return "L(" + hexf(a) + "," + hexf(b) + "," + hexf(c) + ")"; });
    }
}

DIFF_TEST(approach_clamp, "fn_0025B2E0 vs t4r::fight::approach_clamp") {
    for (int it = 0; it < ctx.iterations; ++it) {
        const u32 snap = u32(ctx.rng.range(0, 2)), pass = u32(ctx.rng.range(0, 2));
        const u32 x = std::bit_cast<u32>(ctx.rng.range(-2000, 2000) / 8.0f);
        const u32 base = std::bit_cast<u32>(ctx.rng.range(-2000, 2000) / 8.0f);
        const u32 lim = ctx.rng.chance(0.1)
                            ? u32(ctx.rng.range(0, 0xFFFFFFFF))  // NaN/Inf/negative too
                            : std::bit_cast<u32>(ctx.rng.range(-100, 100) / 8.0f);
        ctx.ee.reset();
        ctx.ee.call(0x0025B2E0, {Arg::integer(s64(s32(snap))), Arg::integer(s64(s32(pass))),
                                 Arg::fbits(x), Arg::fbits(base), Arg::fbits(lim)});
        const u32 ours = fight::approach_clamp(snap, pass, x, base, lim);
        ctx.sample();
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours),
                      [&] { return "C(" + hexf(x) + "," + hexf(base) + "," + hexf(lim) + ")"; });
    }
}

DIFF_TEST(obj_48_advance_wrap, "fn_002674E0 vs t4r::fight::obj_48_advance_wrap") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000, p = 0x340080;  // outside .text
        ee.w32(o + 0x44, u32(ctx.rng.range(0, 0x2000)));
        ee.w32(o + 0x48, u32(ctx.rng.range(0, 0x2000)));
        ee.w32(o + 0x4C, u32(ctx.rng.range(0, 0x2000)));
        ee.w16(p + 0x2, u16(ctx.rng.chance(0.15) ? 0 : ctx.rng.range(0, 0x40)));
        ee.w32(p + 0x4, u32(ctx.rng.range(0, 0x1000)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original moves the cursor
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x002674E0, {Arg::ptr(o), Arg::ptr(p)}).v0.lo;
        const u32 ours = fight::obj_48_advance_wrap(ram, o, p);
        ctx.sample();
        ctx.expect_eq(orig, u64(s64(s32(ours))), [&] { return "return"; });
        for (const u32 a : {o + 0x44u, o + 0x48u, o + 0x4Cu})
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a),
                          [&] { return "word@" + hex32(a); });
    }
}

DIFF_TEST(flow_bump_36ee5c, "fn_001EAA48 vs t4r::fight::flow_bump_36ee5c") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CD6000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 i = u32(ctx.rng.range(0, 4)), j = u32(ctx.rng.range(0, 4));
        const u32 p = 0x36EE5Cu + j * 4u + i * 0x10u;
        ee.w32(p, ctx.rng.chance(0.2) ? 0xFFFFFFFFu : u32(ctx.rng.range(0, 0x100)));
        ee.w8(0x1CD58C3, u8(ctx.rng.range(0, 2)));
        std::vector<u8> ram(0x1CD6000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001EAA48, {Arg::integer(s64(s32(i))), Arg::integer(s64(s32(j)))});
        fight::flow_bump_36ee5c(
            ram, i, j, [](std::span<u8> r, u32, const u32*, u32) { return fight::flow_set_1cd58c3_1(r); });
        ctx.sample();
        ctx.expect_eq(ee.r32(p), rd32(ByteSpan(ram), p), [&] { return "counter"; });
        ctx.expect_eq(ee.r8(0x1CD58C3), rd8(ByteSpan(ram), 0x1CD58C3), [&] { return "flag"; });
    }
}

DIFF_TEST(flow_bump_36ee5c_mod19, "fn_001EAB28 vs t4r::fight::flow_bump_36ee5c_mod19") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CD6000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 s = u32(ctx.rng.range(-60, 60));
        const u32 p = 0x36EE5Cu + u32(s32(s) % 19) * 0x10u;
        ee.w32(p, ctx.rng.chance(0.2) ? 0xFFFFFFFFu : u32(ctx.rng.range(0, 0x100)));
        ee.w8(0x1CD58C3, u8(ctx.rng.range(0, 2)));
        std::vector<u8> ram(0x1CD6000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001EAB28, {Arg::integer(s64(s32(s)))});
        fight::flow_bump_36ee5c_mod19(
            ram, s, [](std::span<u8> r, u32, const u32*, u32) { return fight::flow_set_1cd58c3_1(r); });
        ctx.sample();
        ctx.expect_eq(ee.r32(p), rd32(ByteSpan(ram), p), [&] { return "counter"; });
        ctx.expect_eq(ee.r8(0x1CD58C3), rd8(ByteSpan(ram), 0x1CD58C3), [&] { return "flag"; });
    }
}

DIFF_TEST(flow_round_end_entry0, "fn_001E8B08 vs t4r::fight::flow_round_end_entry0") {
    ctx.iterations = std::min(ctx.iterations, 200);  // the window reaches 0x1CD6000
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 g = 0x340000;  // outside .text
        ee.w8(g + 0x24, u8(r.range(0, 4)));  // rounds to play
        ee.w8(g + 0x27, u8(r.range(0, 4)));  // mode
        ee.w8(g + 0x29, u8(r.range(0, 1)));  // player side
        ee.w8(g + 0x2D, u8(r.range(0, 1)));  // winner
        ee.w8(g + 0x2E, u8(r.range(0, 1)));  // loser
        ee.w32(g + 0x30, u32(r.range(0, 4)));  // round index
        ee.w32(g + 0x38, u32(r.range(0, 0x700)));  // frames fought
        ee.w32(g + 0x3C, u32(r.range(0, 0xFFFF)));
        ee.w32(g + 0x40, u32(r.range(0, 0xFFFF)));
        for (u32 n = 0; n < 2; n++) ee.w32(0x3578A0u + 4 * n, u32(r.range(0, 0x10)));  // files
        for (u32 k = 0; k < 0x11; k++)  // the file table's char ids
            ee.w16(0x30E100u + 0x1C * k, u16(r.chance(0.2) ? r.range(-8, -1) : r.range(0, 40)));
        ee.w64(0x36C2B8u + 0x40, u64(r.range(0, 0x3F)) << (r.chance(0.3) ? 32 : 0));
        ee.w64(0x36C2B8u + 0x50, u64(r.range(0, 0x3FF)));  // the nine unlock slots
        for (u32 k = 0; k < 19; k++) ee.w32(0x36EE5Cu + 0x10 * k, u32(r.range(0, 0x100)));
        for (u32 k = 1; k <= 18; k++)  // negative rows (a negative char id, signed div)
            ee.w32(0x36EE5Cu - 0x10 * k, u32(r.range(0, 0x100)));
        ee.w8(0x1CD58C3, u8(r.range(0, 2)));
        for (u32 a : {0x357D3Cu, 0x357D48u, 0x357D58u, 0x357D84u, 0x357D88u})
            ee.w32(a, u32(r.range(0, 0xFF)));
        std::vector<u8> ram(0x1CD6000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001E8B08, {Arg::ptr(g)});
        fight::flow_round_end_entry0(
            ram, g, [](std::span<u8> r, u32, const u32*, u32) { return fight::flow_set_1cd58c3_1(r); });
        ctx.sample();
        for (u32 o : {0x30u, 0x38u, 0x3Cu, 0x40u})
            ctx.expect_eq(ee.r32(g + o), rd32(ByteSpan(ram), g + o),
                          [&] { return "g+" + hex32(o); });
        for (u32 a : {0x357D3Cu, 0x357D48u, 0x357D58u, 0x357D84u, 0x357D88u})
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "glob"; });
        for (u32 k = 0; k < 19; k++)
            ctx.expect_eq(ee.r32(0x36EE5Cu + 0x10 * k), rd32(ByteSpan(ram), 0x36EE5Cu + 0x10 * k),
                          [&] { return "counters"; });
        for (u32 k = 1; k <= 18; k++)
            ctx.expect_eq(ee.r32(0x36EE5Cu - 0x10 * k), rd32(ByteSpan(ram), 0x36EE5Cu - 0x10 * k),
                          [&] { return "counters-"; });
        for (u32 o : {0x40u, 0x44u, 0x50u, 0x54u})
            ctx.expect_eq(ee.r32(0x36C2B8u + o), rd32(ByteSpan(ram), 0x36C2B8u + o),
                          [&] { return "options"; });
        ctx.expect_eq(ee.r8(0x1CD58C3), rd8(ByteSpan(ram), 0x1CD58C3), [&] { return "flag"; });
    }
}

namespace {
u32 s_seed_c1;
u32 seed_call_hook(std::span<u8> ram, u32 addr, const u32* a, u32) {
    if (addr == 0x197C90) return s_seed_c1;
    sdk::rand_lcg_seed(ram, a[0]);
    return 0;
}
} // namespace

DIFF_TEST(rand_seed_from_counters, "fn_0020E090 vs t4r::fight::rand_seed_from_counters") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x356018, u32(ctx.rng.range(0, 0x10000)));  // the frame counter
        ee.w32(0x304B94, 0x340000u);                       // the LCG state block
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x0020E090, {}).v0.lo;
        s_seed_c1 = fight::frame_counter(ByteSpan(ram));  // the leaf never advances
        const u32 ours = fight::rand_seed_from_counters(ram, ee.r32(0x10000000), seed_call_hook);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(s64(s32(ours))), [&] { return "seed"; });
        ctx.expect_eq(ee.r32(0x340058), rd32(ByteSpan(ram), 0x340058), [&] { return "state"; });
    }
}

DIFF_TEST(flow_set_3569e8_gate_356c10, "fn_0020E9E8 vs t4r::fight::flow_set_3569e8_gate_356c10") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 x = 0x340000;  // outside .text
        ee.w16(x + 0x88, u16(ctx.rng.chance(0.4) ? 1 : ctx.rng.range(0, 3)));
        ee.w32(0x356C10, u32(ctx.rng.range(0, 2)));
        ee.w32(0x3569E8, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(0x3579BC, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 y = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0020E9E8, {Arg::ptr(x), Arg::integer(s64(s32(y)))});
        fight::flow_set_3569e8_gate_356c10(ram, x, y);
        ctx.sample();
        for (const u32 a : {0x3569E8u, 0x3579BCu})
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word@" + hex32(a); });
    }
}

DIFF_TEST(obj_adjacent_pair_14c, "fn_00218580 vs t4r::fight::obj_adjacent_pair_14c") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x340000, b = 0x340100, c = 0x340200;  // outside .text
        const s32 b14c = s32(ctx.rng.range(-3, 3));
        ee.w16(b + 0x14C, u16(b14c));
        ee.w16(c + 0x14C, u16(s32(ctx.rng.range(-3, 3))));
        ee.w32(a + 0x38, u32(s32(ctx.rng.range(-4, 4))));
        ee.w32(a + 0x3C, u32(s32(ctx.rng.range(-4, 4))));
        const u64 orig = ee.call(0x00218580, {Arg::ptr(a), Arg::ptr(b), Arg::ptr(c)}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::obj_adjacent_pair_14c(ByteSpan(ram), a, b, c);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(ours), [&] { return "flag"; });
    }
}

DIFF_TEST(obj_sign_pair_14c, "fn_00218518 vs t4r::fight::obj_sign_pair_14c") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 a = 0x340000, b = 0x340100, c = 0x340200;  // outside .text
        ee.w16(b + 0x14C, u16(s32(ctx.rng.range(-3, 3))));
        ee.w16(c + 0x14C, u16(s32(ctx.rng.range(-3, 3))));
        ee.w32(a + 0x38, u32(s32(ctx.rng.range(-2, 2))));
        ee.w32(a + 0x3C, u32(s32(ctx.rng.range(-2, 2))));
        const u64 orig = ee.call(0x00218518, {Arg::ptr(a), Arg::ptr(b), Arg::ptr(c)}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::obj_sign_pair_14c(ByteSpan(ram), a, b, c);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(ours), [&] { return "flag"; });
    }
}

DIFF_TEST(obj_flag_xor_eq_21d3d8, "fn_0021D3D8 vs t4r::fight::obj_flag_xor_eq_21d3d8") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o = 0x340000 + 4 * u32(ctx.rng.range(0, 0x40));  // outside .text, 4-aligned
        ee.w16(o + 0x14C, u16(ctx.rng.range(-2, 2)));
        ee.w8(o + 0x261, u8(ctx.rng.range(0, 2)));
        ee.w32(o + 0xC8, u32(ctx.rng.range(0, 8)));
        const u32 a2 = u32(ctx.rng.range(0, 6));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig =
            ee.call(0x0021D3D8, {Arg::integer(0), Arg::ptr(o), Arg::integer(s64(s32(a2)))}).v0.lo;
        const u32 ours = fight::obj_flag_xor_eq_21d3d8(ByteSpan(ram), o, a2);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(ours), [&] { return "flag"; });
    }
}

DIFF_TEST(obj_flag_xor_eq_21d428, "fn_0021D428 vs t4r::fight::obj_flag_xor_eq_21d428") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 o1 = 0x340000, o2 = 0x340400;  // outside .text, 4-aligned
        for (const u32 o : {o1, o2}) {
            ee.w16(o + 0x14C, u16(ctx.rng.range(-2, 2)));
            ee.w8(o + 0x261, u8(ctx.rng.range(0, 2)));
            ee.w32(o + 0xC8, u32(ctx.rng.range(0, 8)));
        }
        const u32 a3 = u32(ctx.rng.range(0, 6));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x0021D428, {Arg::integer(0), Arg::ptr(o1), Arg::ptr(o2),
                                              Arg::integer(s64(s32(a3)))})
                             .v0.lo;
        const u32 ours = fight::obj_flag_xor_eq_21d428(ByteSpan(ram), o1, o2, a3);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(ours), [&] { return "flag"; });
    }
}

DIFF_TEST(fighter_record_31fc40, "fn_0023F530 vs t4r::fight::fighter_record_31fc40") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 f = 0x340000;  // the fighter, outside .text
        const u32 i = u32(ctx.rng.range(0, 3));
        const s32 id = s32(ctx.rng.range(0, 30));
        ee.w32(0x2A9420 + 4 * i, f);
        ee.w16(f + 0x48, u16(id));
        ee.w32(0x30E100 + 0x1C * u32(id) + 0x10, u32(ctx.rng.range(0, 24)));
        const u64 orig = ee.call(0x0023F530, {Arg::integer(s64(s32(i)))}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::fighter_record_31fc40(ByteSpan(ram), i);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(s64(s32(ours))), [&] { return "record"; });
    }
}

DIFF_TEST(obj_add_f32_14_pair, "fn_00249E28 vs t4r::fight::obj_add_f32_14_pair") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 x = 0x340000, b = 0x341000;  // outside .text
        const u32 k = u32(ctx.rng.range(0, 4));
        const u32 f = ctx.rng.chance(0.3) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                          : std::bit_cast<u32>(ctx.rng.range(-1000, 1000) / 8.0f);
        ee.w32(x + 0x68, b);
        ee.w32(b + 4, k);
        ee.w32(b + 0x14, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        ee.w32(b + 0x30 + 16 * k + 0x14, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x00249E28, {Arg::ptr(x), Arg::fbits(f)}).v0.lo;
        const u32 ours = fight::obj_add_f32_14_pair(ram, x, f);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(s64(s32(ours))), [&] { return "v0"; });
        for (const u32 a : {b + 0x14u, b + 0x30 + 16 * k + 0x14u})
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "f32"; });
    }
}

namespace {
std::vector<std::string>* s_flow_gate_log = nullptr;
std::string flow_gate_line(u32 addr, u32 a0, u32 a1, u32 a2, u32 a3) {
    return std::to_string(addr) + ":" + std::to_string(a0) + ":" + std::to_string(a1) + ":" +
           std::to_string(a2) + ":" + std::to_string(a3);
}
u32 flow_gate_hook(std::span<u8>, u32 addr, const u32* args, u32) {
    s_flow_gate_log->push_back(flow_gate_line(addr, args[0], args[1], args[2], args[3]));
    return 0;
}
} // namespace

DIFF_TEST(flow_3577f0_gate_call_250cd8,
          "fn_001AA008 vs t4r::fight::flow_3577f0_gate_call_250cd8") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x3577F0, u32(ctx.rng.range(0, 3)));
        ee.w32(0x3577F4, u32(ctx.rng.range(-2, 2)));
        std::vector<std::string> log_orig;
        s_flow_gate_log = &log_orig;
        ee.hle(0x00250CD8, [](Ee& e) {
            s_flow_gate_log->push_back(flow_gate_line(0x250CD8, u32(e.a(0)), u32(e.a(1)),
                                                      u32(e.a(2)), u32(e.a(3))));
        }, "gate_250cd8");
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u64 orig = ee.call(0x001AA008, {}).v0.lo;
        std::vector<std::string> log_ours;
        s_flow_gate_log = &log_ours;
        const u32 ours = fight::flow_3577f0_gate_call_250cd8(ram, flow_gate_hook);
        ee.unhle(0x00250CD8);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(s64(s32(ours))), [&] { return "v0"; });
        ctx.expect_eq(ee.r32(0x3577F0), rd32(ByteSpan(ram), 0x3577F0), [&] { return "3577f0"; });
        ctx.expect_eq(u64(log_orig.size()), u64(log_ours.size()), [&] { return "calls"; });
        if (log_orig.size() == log_ours.size())
            for (size_t k = 0; k < log_orig.size(); k++)
                ctx.expect_eq(log_orig[k] == log_ours[k], 1, [&] { return "call " + log_orig[k]; });
    }
}

DIFF_TEST(flow_dist_3d, "fn_0021CA58 vs t4r::fight::flow_dist_3d") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_ee = &ee;
        auto fbits = [&] {
            return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x60, 0x7E)) << 23) |
                   u32(ctx.rng.range(0, 0x7FFFFF));
        };
        ee.w32(0x353D2C, 0xFFFFFFFF);  // the shipped math-error flag: the wrapper stays quiet
        const u32 pa = 0x340000 + 16 * u32(ctx.rng.range(0, 3));
        const u32 pb = 0x341000 + 16 * u32(ctx.rng.range(0, 3));
        for (u32 a = 0x340000; a < 0x342010; a += 4) ee.w32(a, fbits());
        if (ctx.rng.chance(0.2)) ee.w32(pa + 4 * u32(ctx.rng.range(0, 3)), 0x7FC00000u);
        const CallResult r = ee.call(0x0021CA58, {Arg::ptr(0), Arg::ptr(pa), Arg::ptr(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);  // the nested 0x298110 frame of the original
        const u32 ours = fight::flow_dist_3d(
            ram, pa, pb, [](std::span<u8> r, u32 addr, const u32* a, u32 n) {
                return u32(fight::dispatch(r, addr, a, n).v0);
            });
        ctx.sample();
        ctx.expect_eq(r.f0, ours, [&] { return "f0"; });
        for (u32 q = 0x340000; q < 0x359000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_fighter_distance,
          "fn_001A4CE8 vs t4r::fight::flow_fighter_distance") {
    ctx.iterations = std::min(ctx.iterations, 400);
    constexpr u32 kP0 = 0x340000, kP1 = 0x341000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_ee = &ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x7E)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        for (u32 a = 0; a < 0xF20; a += 4) {  // the two fighter blocks
            ee.w32(kP0 + a, fbits());
            ee.w32(kP1 + a, fbits());
        }
        ee.w32(0x2A9420, kP0);
        ee.w32(0x2A9424, kP1);
        for (u32 p : {kP0, kP1}) {
            if (r.chance(0.35)) ee.w16(p + 0x42, 0xB);  // the character id that costs 40.0
            if (r.chance(0.08)) ee.w32(p + 0xE00, 0x7FC00000u);  // NaN positions
            if (r.chance(0.05)) ee.w32(p + 0xE08, 0x7FC00000u);
        }
        ee.w32(0x353D2C, 0xFFFFFFFF);  // the shipped math-error flag: the wrapper stays quiet
        ee.w32(0x356060, fbits());
        std::vector<u8> ram(0x360000);
        ee.read_bytes(0, ram.data(), ram.size());
        const CallResult orig = ee.call(0x001A4CE8, {});
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x30);  // the nested 0x298110 frame of the original
        const u32 ours =
            fight::flow_fighter_distance(ram, fight::FlowDistanceHooks{fight::hook_call_f});
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig.v0.lo)))), u64(s64(s32(ours))), [&] { return "v0"; });
        for (u32 q = 0; q < 0x360000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_line_dist_quad, "fn_001B1C78 vs t4r::fight::flow_line_dist_quad") {
    ctx.iterations = std::min(ctx.iterations, 400);
    constexpr u32 kRec = 0x4000, kDst = 0x6000, kPt = 0x7000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x82)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        for (u32 a = 0; a < 0x1060; a += 4) ee.w32(kRec + a, fbits());  // the stage line record
        for (u32 a = 0; a < 0x10; a += 4) {
            ee.w32(kDst + a, fbits());
            ee.w32(kPt + a, fbits());
        }
        if (r.chance(0.1)) ee.w32(kRec + 0x38, 0x7FC00000u);  // a NaN slope
        std::vector<u8> ram(0x8000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001B1C78,
                {Arg::ptr(kRec), Arg::ptr(kDst), Arg::ptr(kPt)});
        fight::flow_line_dist_quad(ram, kRec, kDst, kPt,
                                   fight::FlowDistanceHooks{fight::hook_call_f});
        ctx.sample();
        for (u32 q = kRec; q < kRec + 0x1060; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kDst; q < kDst + 0x10; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kPt; q < kPt + 0x10; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_stage_lines_quad, "fn_001B2118 vs t4r::fight::flow_stage_lines_quad") {
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kOut = 0x4000, kScr = 0x5000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x82)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        for (u32 i = 0; i < 3; i++) {  // the three stage line slots
            const u32 slot = 0x3580F0 + 0x1060 * i;
            ee.w32(slot, r.chance(0.2) ? 0u : 1u);
            for (u32 a = 4; a < 0x1060; a += 4) ee.w32(slot + a, fbits());
        }
        for (u32 a = 0; a < 0x10; a += 4) ee.w32(kOut + a, fbits());
        const u32 x = fbits(), y = fbits(), z = fbits();
        std::vector<u8> ram(0x35C000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001B2118, {Arg::ptr(kOut), Arg::fbits(x), Arg::fbits(y), Arg::fbits(z)});
        fight::flow_stage_lines_quad(ram, kOut, x, y, z, kScr,
                                     fight::FlowDistanceHooks{fight::hook_call_f});
        ctx.sample();
        const std::pair<u32, u32> regions[] = {
            {0x3580F0, 0x3180}, {kOut, 0x10}, {0x358000, 0xF0}, {0x35B270, 0x100}};
        for (auto [at, len] : regions)
            for (u32 q = at; q < at + len; q += 4)
                ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_dist_xz, "fn_0021CB58 vs t4r::fight::flow_dist_xz") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_ee = &ee;
        auto fbits = [&] {
            return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x60, 0x7E)) << 23) |
                   u32(ctx.rng.range(0, 0x7FFFFF));
        };
        ee.w32(0x353D2C, 0xFFFFFFFF);  // the shipped math-error flag: the wrapper stays quiet
        const u32 pa = 0x340000 + 16 * u32(ctx.rng.range(0, 3));
        const u32 pb = 0x341000 + 16 * u32(ctx.rng.range(0, 3));
        for (u32 a = 0x340000; a < 0x342010; a += 4) ee.w32(a, fbits());
        if (ctx.rng.chance(0.2)) ee.w32(pa + 4 * u32(ctx.rng.range(0, 3)), 0x7FC00000u);
        const CallResult r = ee.call(0x0021CB58, {Arg::ptr(0), Arg::ptr(pa), Arg::ptr(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);  // the nested 0x298110 frame of the original
        const u32 ours = fight::flow_dist_xz(
            ram, pa, pb, [](std::span<u8> r, u32 addr, const u32* a, u32 n) {
                return u32(fight::dispatch(r, addr, a, n).v0);
            });
        ctx.sample();
        ctx.expect_eq(r.f0, ours, [&] { return "f0"; });
        for (u32 q = 0x340000; q < 0x359000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_set_38_dist_3d, "fn_0021D868 vs t4r::fight::flow_set_38_dist_3d") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_ee = &ee;
        auto fbits = [&] {
            return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x60, 0x7E)) << 23) |
                   u32(ctx.rng.range(0, 0x7FFFFF));
        };
        ee.w32(0x353D2C, 0xFFFFFFFF);  // the shipped math-error flag: the wrapper stays quiet
        const u32 table = 0x340000, x = 0x344000, y = 0x344100;  // outside .text
        for (u32 a = 0x33FF80; a < 0x342010; a += 4) ee.w32(a, fbits());
        ee.w16(x + 0x3C, u16(s32(ctx.rng.range(-4, 8))));  // the two row indices
        ee.w16(y + 0x3C, u16(s32(ctx.rng.range(-4, 8))));
        if (ctx.rng.chance(0.2))  // sometimes a NaN row, which takes the SDK wrapper path
            ee.w32(table + 0x10 + 16 * u32(ctx.rng.range(0, 8)) + 4 * u32(ctx.rng.range(0, 3)),
                   0x7FC00000u);
        std::vector<u8> ram(0x359000);  // snapshot before: the original stores at table+0x38
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0021D868, {Arg::ptr(table), Arg::ptr(x), Arg::ptr(y)});
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);  // the nested 0x298110 frame of the original
        fight::flow_set_38_dist_3d(
            ram, table, x, y,
            [](std::span<u8> r, u32 addr, const u32* a, u32 n) {
                return u32(fight::dispatch(r, addr, a, n).v0);
            });
        ctx.sample();
        for (u32 q = 0x33FF80; q < 0x359000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_set_3c_dist_xz, "fn_0021D8D0 vs t4r::fight::flow_set_3c_dist_xz") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_ee = &ee;
        auto fbits = [&] {
            return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x60, 0x7E)) << 23) |
                   u32(ctx.rng.range(0, 0x7FFFFF));
        };
        ee.w32(0x353D2C, 0xFFFFFFFF);  // the shipped math-error flag: the wrapper stays quiet
        const u32 table = 0x340000, x = 0x344000, y = 0x344100;  // outside .text
        for (u32 a = 0x33FF80; a < 0x342010; a += 4) ee.w32(a, fbits());
        ee.w16(x + 0x3C, u16(s32(ctx.rng.range(-4, 8))));  // the two row indices
        ee.w16(y + 0x3C, u16(s32(ctx.rng.range(-4, 8))));
        if (ctx.rng.chance(0.2))  // sometimes a NaN row, which takes the SDK wrapper path
            ee.w32(table + 0x10 + 16 * u32(ctx.rng.range(0, 8)) + 4 * u32(ctx.rng.range(0, 3)),
                   0x7FC00000u);
        std::vector<u8> ram(0x359000);  // snapshot before: the original stores at table+0x3C
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0021D8D0, {Arg::ptr(table), Arg::ptr(x), Arg::ptr(y)});
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);  // the nested 0x298110 frame of the original
        fight::flow_set_3c_dist_xz(
            ram, table, x, y,
            [](std::span<u8> r, u32 addr, const u32* a, u32 n) {
                return u32(fight::dispatch(r, addr, a, n).v0);
            });
        ctx.sample();
        for (u32 q = 0x33FF80; q < 0x359000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_dist_dy, "fn_0021CB00 vs t4r::fight::flow_dist_dy") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_ee = &ee;
        auto fbits = [&] {
            return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x60, 0x7E)) << 23) |
                   u32(ctx.rng.range(0, 0x7FFFFF));
        };
        ee.w32(0x353D2C, 0xFFFFFFFF);  // the shipped math-error flag: the wrapper stays quiet
        const u32 pa = 0x340000 + 16 * u32(ctx.rng.range(0, 3));
        const u32 pb = 0x341000 + 16 * u32(ctx.rng.range(0, 3));
        for (u32 a = 0x340000; a < 0x342010; a += 4) ee.w32(a, fbits());
        if (ctx.rng.chance(0.2)) ee.w32(pa + 4, 0x7FC00000u);  // a NaN y lane reaches the wrapper
        const CallResult r = ee.call(0x0021CB00, {Arg::ptr(0), Arg::ptr(pa), Arg::ptr(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);  // the nested 0x298110 frame of the original
        const u32 ours = fight::flow_dist_dy(
            ram, pa, pb, [](std::span<u8> r, u32 addr, const u32* a, u32 n) {
                return u32(fight::dispatch(r, addr, a, n).v0);
            });
        ctx.sample();
        ctx.expect_eq(r.f0, ours, [&] { return "f0"; });
        for (u32 q = 0x340000; q < 0x359000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_set_40_abs_dy, "fn_0021D938 vs t4r::fight::flow_set_40_abs_dy") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_ee = &ee;
        auto fbits = [&] {
            return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x60, 0x7E)) << 23) |
                   u32(ctx.rng.range(0, 0x7FFFFF));
        };
        ee.w32(0x353D2C, 0xFFFFFFFF);  // the shipped math-error flag: the wrapper stays quiet
        const u32 table = 0x340000, x = 0x344000, y = 0x344100;  // outside .text
        for (u32 a = 0x33FF80; a < 0x342010; a += 4) ee.w32(a, fbits());
        ee.w16(x + 0x3C, u16(s32(ctx.rng.range(-4, 8))));  // the two row indices
        ee.w16(y + 0x3C, u16(s32(ctx.rng.range(-4, 8))));
        if (ctx.rng.chance(0.2))  // sometimes a NaN row, which takes the SDK wrapper path
            ee.w32(table + 0x10 + 16 * u32(ctx.rng.range(0, 8)) + 4, 0x7FC00000u);
        std::vector<u8> ram(0x359000);  // snapshot before: the original stores at table+0x40
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0021D938, {Arg::ptr(table), Arg::ptr(x), Arg::ptr(y)});
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);  // the nested 0x298110 frame of the original
        fight::flow_set_40_abs_dy(
            ram, table, x, y,
            [](std::span<u8> r, u32 addr, const u32* a, u32 n) {
                return u32(fight::dispatch(r, addr, a, n).v0);
            });
        ctx.sample();
        for (u32 q = 0x33FF80; q < 0x359000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(obj_lerp_quad_w0, "fn_00206A78 vs t4r::fight::obj_lerp_quad_w0") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        auto fbits = [&] {
            return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x60, 0x7E)) << 23) |
                   u32(ctx.rng.range(0, 0x7FFFFF));
        };
        const u32 dst = 0x340000 + 4 * u32(ctx.rng.range(0, 3));  // exercise the unaligned sw
        const u32 pa = 0x341000 + 4 * u32(ctx.rng.range(0, 3));
        const u32 pb = 0x342000 + 4 * u32(ctx.rng.range(0, 3));
        for (u32 a = 0x340000; a < 0x343010; a += 4) ee.w32(a, fbits());
        const u32 t = ctx.rng.chance(0.2)
                          ? (ctx.rng.chance(0.5) ? 0x3F800000u : 0u)
                          : fbits();
        ee.fpr[12] = t;
        ee.call(0x00206A78, {Arg::ptr(dst), Arg::ptr(pa), Arg::ptr(pb)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        fight::obj_lerp_quad_w0(ram, dst, pa, pb, t);
        ctx.sample();
        for (u32 q = dst & ~15u; q < dst + 0x10; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(ram), q),
                          [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(obj_init_floats_40, "fn_001D5EE0 vs t4r::fight::obj_init_floats_40") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        auto fbits = [&] {
            return (u32(ctx.rng.range(0, 1)) << 31) | (u32(ctx.rng.range(0x60, 0x7E)) << 23) |
                   u32(ctx.rng.range(0, 0x7FFFFF));
        };
        u32 f[8];
        for (u32& x : f) x = fbits();
        const u32 s = ctx.rng.chance(0.1) ? f[7] : fbits();  // sometimes the exact divide-by-zero
        const u32 a = 0x340000;
        for (u32 q = 0; q < 0x40; q += 4) ee.w32(a + q, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (int i = 0; i < 8; i++) ee.fpr[12 + i] = f[i];
        ee.w32(Ee::kStackTop, s);  // the original's lwc1 f0, 0($sp)
        const CallResult r = ee.call(0x001D5EE0, {Arg::ptr(a)});
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::obj_init_floats_40(ram, a, s, f);
        ctx.sample();
        ctx.expect_eq(r.f0, ours, [&] { return "f0"; });
        for (u32 q = 0; q < 0x40; q += 4)
            ctx.expect_eq(ee.r32(a + q), rd32(ByteSpan(ram), a + q),
                          [&] { return "word +" + hex32(q); });
    }
}

DIFF_TEST(flow_call_1ac228_pair, "fn_001AC738 vs t4r::fight::flow_call_1ac228_pair") {
    ctx.iterations = std::min(ctx.iterations, 40);  // the original runs the release code of 0x1D36B8
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        s_ee = &ee;
        ee.w32(0x2A8BF8, ctx.rng.chance(0.6) ? 7u : u32(ctx.rng.range(0, 20)));
        ee.w32(0x2A9420, 0x340000);
        ee.w32(0x2A9424, 0x341000);
        ee.w32(0x2AF250, u32(ctx.rng.range(0, 6)));
        for (u32 a = 0x340000; a < 0x342000; a += 4)
            ee.w32(a, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        const u32 win = 0x01FFFE00;  // below the interpreter stack: the nested frames save
                                     // inherited callee-saved registers the port cannot reproduce
        std::vector<u8> base(win);
        ee.read_bytes(0, base.data(), base.size());
        const u64 orig_ret = ee.call(0x001AC738, {}).v0.lo;
        std::vector<u8> orig(win);
        ee.read_bytes(0, orig.data(), orig.size());
        ee.write_bytes(0, base);  // same start state for the port
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x30);  // the nested 0x1AC228 frame of the original
        const u32 ours = fight::flow_call_1ac228_pair(
            R(ee), [](std::span<u8> r, u32 addr, const u32* a, u32 n) {
                return u32(fight::dispatch(r, addr, a, n).v0);
            });
        ctx.sample();
        ctx.expect_eq(orig_ret, u64(s64(s32(ours))), [&] { return "v0"; });
        std::span<u8> now = R(ee);
        u32 off = 0;
        while (off < win && orig[off] == now[off]) off++;
        ctx.expect_eq(off, win, [&] {
            return "first diff @" + hex32(off) + " o=" + hex32(orig[off]) + " p=" +
                   hex32(off < win ? now[off] : 0);
        });
    }
}

DIFF_TEST(flow_wall_gate_2ae618_2af140,
          "fn_001AD788 vs t4r::fight::flow_wall_gate_2ae618_2af140") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w32(0x2AE618, u32(ctx.rng.range(0, 2)));
        ee.w32(0x2AE61C, u32(ctx.rng.range(0, 2)));
        ee.w32(0x2AF140, u32(ctx.rng.range(0, 2)));
        const u64 orig = ee.call(0x001AD788, {}).v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::flow_wall_gate_2ae618_2af140(ByteSpan(ram));
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(ours), [&] { return "gate"; });
    }
}

DIFF_TEST(flow_find_30c950, "fn_001D3DE8 vs t4r::fight::flow_find_30c950") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        for (u32 i = 0; i < 20; i++)
            for (const u32 off : {0u, 4u, 8u})
                ee.w32(0x30C950 + 12 * i + off, u32(ctx.rng.range(0, 40)));
        const u32 sel = u32(ctx.rng.range(0, 2));
        const u32 key = ctx.rng.chance(0.7) ? u32(ctx.rng.range(0, 40)) : 0xFFFFu;
        const u64 orig = ee.call(0x001D3DE8,
                                 {Arg::integer(s64(s32(sel))), Arg::integer(s64(s32(key))),
                                  Arg::integer(0)})
                             .v0.lo;
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        const u32 ours = fight::flow_find_30c950(ByteSpan(ram), sel, key);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(u32(orig)))), u64(s64(s32(ours))), [&] { return "word"; });
    }
}

DIFF_TEST(obj_list_130_fixup, "fn_001FF368 vs t4r::fight::obj_list_130_fixup") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 list = 0x340000;  // outside .text, 4-aligned
        ee.w32(list + 4, u32(ctx.rng.range(0, 6)));
        for (u32 i = 0; i < 8; i++)
            ee.w32(list + 8 + 4 * i, u32(ctx.rng.range(0, 0x100000)));
        const u32 base = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001FF368, {Arg::ptr(list), Arg::integer(s64(s32(base)))});
        fight::obj_list_130_fixup(ram, list, base);
        ctx.sample();
        for (u32 i = 0; i < 8; i++) {
            const u32 a = list + 8 + 4 * i;
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "entry"; });
        }
    }
}

DIFF_TEST(obj_lists130_fixup_all, "fn_001FF3C0 vs t4r::fight::obj_lists130_fixup_all") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 hdr = 0x340000, first = 0x330000;  // outside .text
        const u32 nlists = u32(ctx.rng.range(0, 4));
        ee.w32(hdr + 0x38, nlists);
        ee.w32(hdr + 0x3C, first);
        u32 list = first;
        for (u32 k = 0; k < 4; k++) {  // packed lists, each {u32, u32 count, count words}
            const u32 cnt = u32(ctx.rng.range(0, 5));
            ee.w32(list + 0, u32(ctx.rng.range(0, 0xFFFFFFFF)));
            ee.w32(list + 4, cnt);
            for (u32 i = 0; i < cnt; i++)
                ee.w32(list + 8 + 4 * i, u32(ctx.rng.range(0, 0x100000)));
            list += 8 + 4 * cnt;
        }
        const u32 base = u32(ctx.rng.range(0, 0xFFFFFFFF));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001FF3C0, {Arg::ptr(hdr), Arg::integer(s64(s32(base)))});
        fight::obj_lists130_fixup_all(ram, hdr, base);
        ctx.sample();
        for (u32 a = first; a < list + 0x20; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "word @" + hex32(a); });
    }
}

DIFF_TEST(progress_ratio, "fn_00206AD8 vs t4r::fight::progress_ratio") {
    for (int it = 0; it < ctx.iterations; ++it) {
        const auto val = [&] {
            return ctx.rng.chance(0.2) ? u32(ctx.rng.range(0, 0xFFFFFFFF))
                                       : std::bit_cast<u32>(ctx.rng.range(-100, 100) / 8.0f);
        };
        const u32 a = val(), b = val(), c = val();
        ctx.ee.reset();
        ctx.ee.call(0x00206AD8, {Arg::fbits(a), Arg::fbits(b), Arg::fbits(c)});
        const u32 ours = fight::progress_ratio(a, b, c);
        ctx.sample();
        ctx.expect_eq(u64(ctx.ee.fpr[0]), u64(ours),
                      [&] { return "L(" + hexf(a) + "," + hexf(b) + "," + hexf(c) + ")"; });
    }
}

DIFF_TEST(flow_frames_to_time, "fn_001E9C30 vs t4r::fight::flow_frames_to_time") {
    ctx.iterations = std::min(ctx.iterations, 4000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 p = 0x340000;  // outside .text
        const s32 n = ctx.rng.chance(0.3) ? s32(ctx.rng.range(-200000, 200000))
                                          : s32(ctx.rng.range(0, 400000));
        ee.w32(p, u32(n));
        for (const u32 off : {4u, 8u, 0xCu}) ee.w32(p + off, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes p+4..p+0xC
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x001E9C30, {Arg::ptr(p)});
        fight::flow_frames_to_time(ram, p);
        ctx.sample();
        for (const u32 off : {4u, 8u, 0xCu})
            ctx.expect_eq(ee.r32(p + off), rd32(ByteSpan(ram), p + off), [&] { return "word"; });
    }
}

DIFF_TEST(obj_list_copy_50, "fn_0020E100 vs t4r::fight::obj_list_copy_50") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        const u32 dst = 0x330000, src = 0x331000;  // outside .text
        const u32 count = u32(ctx.rng.range(0, 4));
        ee.w32(src, count);
        ee.w32(dst, u32(ctx.rng.range(0, 0xFFFFFFFF)));
        for (u32 k = 0; k < 0x150; k++) {
            ee.w8(src + 0x10 + k, u8(ctx.rng.range(0, 255)));
            ee.w8(dst + 0x10 + k, u8(ctx.rng.range(0, 255)));
        }
        std::vector<u8> ram(0x359000);  // snapshot before: the original writes dst
        ee.read_bytes(0, ram.data(), ram.size());
        ee.call(0x0020E100, {Arg::ptr(dst), Arg::ptr(src)});
        fight::obj_list_copy_50(ram, dst, src);
        ctx.sample();
        ctx.expect_eq(ee.r32(dst), rd32(ByteSpan(ram), dst), [&] { return "count"; });
        for (u32 k = 0; k < 0x150; k++)  // past count*0x50 too: nothing more may be written
            ctx.expect_eq(ee.r8(dst + 0x10 + k), ram[dst + 0x10 + k], [&] { return "byte"; });
    }
}

DIFF_TEST(cam_floor_by_side, "fn_0021D788 vs t4r::fight::flow_cam_floor_by_side") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    constexpr u32 kFull = 0x359000, kScene = 0x1B3D710, kSideBlk = 0x1CE6DA0, PSP = 0x360000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x3400, cam = 0x34200, skelA = 0x34400, skel = 0x34480, cell = 0x34600;
        const u32 side = u32(r.range(0, r.chance(0.8) ? 1 : 2));
        ee.w16(f + 0x3C, u16(side));
        ee.w16(f + 0x168, u16(r.chance(0.3) ? 0x73 : r.range(0, 0x72)));
        ee.w32(f + 0x4, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x2DFBBC, r.chance(0.6)
                               ? u32(r.chance(0.5) ? 0x2DFC44 : 0x2DFC84)
                               : u32(r.range(0, 0x100000) | 1u));
        // The sentinel: often the -max "no floor" value or 0.0, sometimes wild.
        ee.w32(0x356C58, r.chance(0.4) ? 0xFF7FFFFFu
                                       : (r.chance(0.3) ? 0u : u32(r.range(0, 0xFFFFFFFF))));
        // The per-side object blocks: the +0x4C floor heights.
        for (u32 a = kSideBlk; a < kSideBlk + 0xA8; a += 4)
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        // The bone-0 world position: f -> skelA -> skel, row at skel + 0x70.
        const float px = r.uniform(-200, 200), pz = r.uniform(-200, 200);
        ee.w32(f + 0xF08, skelA);
        ee.w32(skelA + 0x18C, skel);
        ee.wf(skel + 0x70, px);
        ee.wf(skel + 0x74, r.uniform(-50, 50));
        ee.wf(skel + 0x78, pz);
        ee.wf(skel + 0x7C, 1.0f);
        // The stage: collision sometimes off; else one cell with a square around the point.
        ee.w32(0x356C08, r.chance(0.2) ? 1u : 0u);
        if (r.chance(0.7)) {
            ee.w32(kScene + 0x1C, cell);
            ee.wf(cell + 0x00, px);
            ee.wf(cell + 0x08, pz);
            ee.wf(cell + 0x0C, 1e6f);
            ee.w32(cell + 0x14, 1);
            ee.w32(cell + 0x1C, 0);
            const u32 p = cell + 0x20;
            ee.wf(p + 0x10, r.uniform(-0.3f, 0.3f));
            ee.wf(p + 0x14, r.uniform(-100.f, 300.f));
            ee.wf(p + 0x18, r.uniform(-0.3f, 0.3f));
            ee.w32(p + 0x1C, 4);
            const float s = r.uniform(10, 300), y = r.uniform(-200, 400);
            const float vx[4] = {px - s, px + s, px + s, px - s},
                        vz[4] = {pz - s, pz - s, pz + s, pz + s};
            for (u32 k = 0; k < 4; k++) {
                ee.wf(p + 0x20 + 16 * k, vx[k]);
                ee.wf(p + 0x24 + 16 * k, y);
                ee.wf(p + 0x28 + 16 * k, vz[k]);
            }
        } else
            ee.w32(kScene + 0x1C, 0);
        for (u32 a = cam; a < cam + 0x40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original stores at cam+0x30
        const CallResult res = ee.call(0x0021D788, {Arg::ptr(cam), Arg::ptr(f)});
        std::vector<u8> port(0x2000000);  // the floor query reads the scene; the side block is far
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(kScene, port.data() + kScene, 0x20);
        ee.read_bytes(kSideBlk, port.data() + kSideBlk, 0xA8);
        fight::dispatch_set_outside(nested_outside);
        fight::dispatch_set_sp(PSP);
        const u32 ours = fight::flow_cam_floor_by_side(port, cam, f, PSP, fight::hook_call);
        ctx.sample();
        ctx.expect_eq(u64(res.v0.lo), u64(ours), [&] { return "return"; });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_cam_record_write, "fn_0021D548 vs t4r::fight::flow_cam_record_write") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    constexpr u32 kFull = 0x359000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x340000, hdr = 0x341000, rig = 0x342000, skel = 0x343000;
        const u32 cam = 0x2CA540;  // the block base the original hardcodes
        for (u32 a = f; a < f + 0x100; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = cam; a < cam + 0x400; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = skel; a < skel + 0x90; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w16(f + 0x3C, u16(u32(r.range(0, 0x1F))));  // the record index
        const u32 mode = r.chance(0.6) ? u32(r.chance(0.5) ? 8 : (r.chance(0.5) ? 0x10 : 0x11))
                                       : u32(r.range(0, 0x3F));  // keeps the table reads in range
        ee.w16(f + 0x40, u16(mode));
        ee.w16(f + 0x42, u16(u32(r.chance(0.4) ? 0x12 : r.range(0, 0x10))));
        // The moveset: record = u32@(hdr+0x11c) + u32@(hdr+0x18) * 0x34 for id 0x8001.
        ee.w32(f + 0x54, hdr);
        const u32 mbase = u32(r.range(0, 0x3FF)), mind = u32(r.range(0, 0x1F));
        const u32 record = mbase + mind * 0x34;
        ee.w32(hdr + 0x11c, mbase);
        ee.w32(hdr + 0x18, mind);
        ee.w32(f + 0xC0, r.chance(0.5) ? record : u32(r.range(0, 0xFFFFFFFF)));
        // The bone-0 world position: f -> rig -> skel, row at skel + 0x70.
        ee.w32(f + 0xF08, rig);
        ee.w32(rig + 0x18C, skel);
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes the record
        const CallResult res = ee.call(0x0021D548, {Arg::ptr(cam), Arg::ptr(f)});
        std::vector<u8> port = base;
        const u32 ours = fight::flow_cam_record_write(port, cam, f);
        ctx.sample();
        ctx.expect_eq(u64(res.v0.lo), u64(ours), [&] { return "return"; });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_cam_record_min_1008, "fn_0021D6C8 vs t4r::fight::flow_cam_record_min_1008") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    constexpr u32 kFull = 0x359000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x340000, hdr = 0x341000, rig = 0x342000, skel = 0x343000;
        const u32 cam = 0x2CA540;  // the block base the original hardcodes in the record write
        for (u32 a = f; a < f + 0x100; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = cam; a < cam + 0x400; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = skel; a < skel + 0x90; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w16(f + 0x3C, u16(u32(r.range(0, 0x1F))));
        // Mode 4 drives the clamp; the record write's own switch values and plain others too.
        const u32 mode = r.chance(0.4) ? 4u
                         : (r.chance(0.6) ? u32(r.chance(0.5) ? 8 : (r.chance(0.5) ? 0x10 : 0x11))
                                          : u32(r.range(0, 0x3F)));
        ee.w16(f + 0x40, u16(mode));
        ee.w16(f + 0x42, u16(u32(r.chance(0.4) ? 0x12 : r.range(0, 0x10))));
        ee.w32(f + 0x54, hdr);
        const u32 mbase = u32(r.range(0, 0x3FF)), mind = u32(r.range(0, 0x1F));
        const u32 record = mbase + mind * 0x34;
        ee.w32(hdr + 0x11c, mbase);
        ee.w32(hdr + 0x18, mind);
        ee.w32(f + 0xC0, r.chance(0.5) ? record : u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(f + 0xF08, rig);
        ee.w32(rig + 0x18C, skel);
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes the record
        const CallResult res = ee.call(0x0021D6C8, {Arg::ptr(cam), Arg::ptr(f)});
        std::vector<u8> port = base;
        const u32 ours = fight::flow_cam_record_min_1008(port, cam, f);
        ctx.sample();
        ctx.expect_eq(u64(res.v0.lo), u64(ours), [&] { return "return"; });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_reset_block_group, "fn_0021E630 vs t4r::fight::flow_reset_block_group") {
    constexpr u32 kFull = 0x359000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 p = 0x3400;
        for (u32 a = p; a < p + 0x350; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes the group
        ee.call(0x0021E630, {Arg::ptr(p)});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::flow_reset_block_group(port, p);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_reset_block_2186e8,
          "fn_002186E8 vs t4r::fight::flow_reset_block_2186e8") {
    constexpr u32 kFull = 0x359000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 p = 0x3400;
        for (u32 a = p; a < p + 0xE0; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes the block
        ee.call(0x002186E8, {Arg::ptr(p)});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::flow_reset_block_2186e8(port, p);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(fighters_reset_rig_matrices,
          "fn_0025B280 vs t4r::fight::fighters_reset_rig_matrices") {
    constexpr u32 kFull = 0x359000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x3560E0, u32(r.range(0, 3)));  // fighter_count
        ee.w32(0x2A9428, 0x3400);              // the base; calls start at base + 0xF20
        for (u32 k = 0; k <= 3; k++) {         // rigs for the base and the three strides
            const u32 f = 0x3400 + 0xF20 * k, rig = 0x8000 + 0x1000 * k;
            for (u32 a = rig; a < rig + 0x20 + 0x12 * 0x40; a += 4)
                ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rig + 0x1C, rig + 0x100);  // after the seed: 0x1C/0x20 sit inside it
            ee.w32(rig + 0x20, rig + 0x200);
            for (u32 a = f + 0xDA0; a < f + 0xE20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(f + 0xF0C, rig);  // last: 0xF0C sits inside the seeded 0xDA0..0xE20 band
        }
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes everywhere
        ee.call(0x0025B280, {});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::fighters_reset_rig_matrices(port);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(fighter_reset_rig_quaternions,
          "fn_0025A080 vs t4r::fight::fighter_reset_rig_quaternions") {
    constexpr u32 kFull = 0x359000, f = 0x3400, s1 = 0x4400;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = f; a < f + 0xF10; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = s1; a < s1 + 0x60; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x4500; a < 0x4670; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x4700; a < 0x4870; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(f + 0xF0C, s1);
        ee.w32(s1 + 0x2C, 0x4500);  // the two 23-entry record lists
        ee.w32(s1 + 0x30, 0x4700);
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes everywhere
        ee.call(0x0025A080, {Arg::ptr(f)});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::fighter_reset_rig_quaternions(port, f);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(fighter_reset_rig_matrices,
          "fn_0025B078 vs t4r::fight::fighter_reset_rig_matrices") {
    constexpr u32 kFull = 0x359000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x3400;
        ee.w32(f + 0xF0C, 0x4400);  // the rig block
        const u32 a2 = u32(r.range(0, 0xFFFF));
        ee.w32(f + 0x00, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(f + 0x08, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x4400 + 0x1C, 0x4500);  // the u16 array
        ee.w32(0x4400 + 0x20, 0x4600);  // the matrix list, 0x12 slots of 0x40
        for (u32 a = 0x4500; a < 0x4540; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x4600; a < 0x4600 + 0x12 * 0x40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = f + 0xDA0; a < f + 0xE20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = f + 0xDD0; a < f + 0xE10; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes everywhere
        ee.call(0x0025B078, {Arg::ptr(f), Arg::integer(0), Arg::integer(a2)});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::fighter_reset_rig_matrices(port, f, a2);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_dist_point_line, "fn_00221938 vs t4r::fight::flow_dist_point_line") {
    constexpr u32 kFull = 0x359000, kScratch = 0x360000;  // the frame, outside the window
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {  // tame magnitudes, like the other vector tests
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x7E)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        for (const u32 v : {0x3400u, 0x3410u, 0x3420u})
            for (u32 k = 0; k < 16; k += 4) ee.w32(v + k, fbits());
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        const CallResult res = ee.call(0x00221938, {Arg::ptr(0x3400), Arg::ptr(0x3410),
                                                   Arg::ptr(0x3420), Arg::fbits(fbits())});
        std::vector<u8> port(0x2000000);
        std::copy(base.begin(), base.end(), port.begin());
        const u32 ours = fight::flow_dist_point_line(port, 0x3400, 0x3410, 0x3420, kScratch);
        ctx.sample();
        ctx.expect_eq(res.f0, ours, [&] { return "return"; });  // f0 bits
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_push_record_3568fc,
          "fn_001FA710 vs t4r::fight::flow_push_record_3568fc") {
    constexpr u32 kFull = 0x357000, kBuf = 0x1B21550;  // buffer_table_get(0x64)
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 a = r.range(0, 6);  // the a0 gate is u32 < 5
        const u32 v[7] = {a, u32(r.range(0, 0xFFFFFFFF)), u32(r.range(0, 0xFFFFFFFF)),
                          u32(r.range(0, 0xFFFFFFFF)), u32(r.range(0, 0xFFFFFFFF)),
                          u32(r.range(0, 0xFFFFFFFF)), u32(r.range(0, 0xFFFFFFFF))};
        const u32 f = u32(r.range(0, 0xFFFFFFFF));
        ee.w32(0x3568FC, u32(r.range(0, 9)));  // the count, sometimes at/over the gate
        ee.w32(kBuf, 0x3600);                   // the queue base, inside the window
        for (u32 q = 0x3600; q < 0x3600 + 0x90; q += 4) ee.w32(q, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes the queue
        std::vector<u8> port(0x2000000);
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(kBuf, port.data() + kBuf, 4);  // the buffer pointer the port must see
        ee.call(0x001FA710,
                {Arg::integer(v[0]), Arg::integer(v[1]), Arg::integer(v[2]), Arg::integer(v[3]),
                 Arg::integer(v[4]), Arg::integer(v[5]), Arg::integer(v[6]), Arg::fbits(f)});
        fight::flow_push_record_3568fc(port, v[0], v[1], v[2], v[3], v[4], v[5], v[6], f);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        ctx.expect_eq(ee.r32(kBuf), rd32(ByteSpan(port), kBuf), [&] { return "buffer"; });
    }
}

DIFF_TEST(flow_progress_357c34, "fn_00270518 vs t4r::fight::flow_progress_357c34") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const s32 a0 = s32(r.chance(0.4) ? r.range(-2000, 2000) : r.range(0, 0x7FFFFFFF));
        ee.w32(0x1E346F8, u32(r.range(0, 0xFFFFFFFF)) & 0x7FFFFFFF);  // the scale float
        ee.w32(0x1E346FC, u32(r.range(-3, 60)));                      // the packed count
        ee.w32(0x2C3504, u32(r.chance(0.5) ? 3 : r.range(0, 5)));     // slot 0x6B state
        ee.w32(0x357C34, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> port(0x2000000);  // region-based: the block sits far above the frame
        for (const auto [a, n] : {std::pair{0x1E346F0u, 0x10u}, std::pair{0x357C30u, 8u},
                                  std::pair{0x2C3500u, 8u}})
            ee.read_bytes(a, port.data() + a, n);  // snapshot before the call
        const CallResult res = ee.call(0x00270518, {Arg::integer(a0)});
        const u32 ours = fight::flow_progress_357c34(port, a0);
        ctx.sample();
        ctx.expect_eq(res.v0.lo, u64(s64(s32(ours))), [&] { return "return"; });
        for (const u32 q : {0x1E346F8u, 0x1E346FCu, 0x357C30u, 0x357C34u, 0x2C3500u, 0x2C3504u})
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_record_sample_write,
          "fn_0026AA50 vs t4r::fight::flow_record_sample_write") {
    constexpr u32 kLo = 0x1D840C0, kSide = 0x57E40;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x3400;
        ee.w16(f + 0x3C, u16(r.range(0, 1)));  // the side
        const u32 side = ee.r32(f + 0x3C) & 1;
        // Object chain: f+0xF08 = 0x4308 sits inside the header block 0x4300..0x44C0, so the
        // header field is left as the seeded pointer; t3 lives at 0x4500, records at 0x4600.
        ee.w32(f + 0xF08, r.chance(0.1) ? 0u : 0x4300u);
        ee.w32(0x4300 + 0x1BC, r.chance(0.1) ? 0u : 0x4500u);
        ee.w32(0x4500 + 0x1C, 0x4510u);  // t3 (the original never null-checks it)
        ee.w32(0x4510 + 0x1C, u32(r.chance(0.2) ? -1 : r.range(0, 4)));  // count
        ee.w32(0x4510 + 0x24, 0x4600);  // the source records
        for (u32 a = 0x4600; a < 0x4600 + 5 * 0x60; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        // Counters seeded so the slot lands small (or wraps): slot = (old + 1) % 0x12C.
        const u32 old = u32(r.chance(0.5) ? r.range(0, 1) : r.range(0x12B, 0x12C));
        ee.w32(0x2E0748 + 4 * side, old);
        ee.w32(0x2E0748 + 4 * (side ^ 1), u32(r.range(0, 0xFFFFFFFF)));
        const u32 slot = (old + 1) % 0x12C;
        for (const u32 s : {0u, 1u})  // seed the two candidate destinations with garbage
            for (u32 a = kLo + kSide * s + 0x4B0 * slot; a < kLo + kSide * s + 0x4B0 * slot + 0x60;
                 a += 4)
                ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> port(0x2000000);  // region-based: the arrays sit far above the frame
        ee.read_bytes(0, port.data(), 0x4800);
        ee.read_bytes(0x2E0740, port.data() + 0x2E0740, 0x20);
        for (const u32 s : {0u, 1u})
            ee.read_bytes(kLo + kSide * s + 0x4B0 * slot, port.data() + kLo + kSide * s + 0x4B0 * slot,
                          0x60);
        ee.call(0x0026AA50, {Arg::ptr(f)});
        fight::flow_record_sample_write(port, f);
        ctx.sample();
        for (u32 q = 0; q < 0x4800; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = 0x2E0740; q < 0x2E0760; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (const u32 s : {0u, 1u})
            for (u32 q = kLo + kSide * s + 0x4B0 * slot; q < kLo + kSide * s + 0x4B0 * slot + 0x60;
                 q += 4)
                ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(moveset_decompress, "fn_00205FD0 vs t4r::fight::moveset_decompress") {
    constexpr u32 kH = 0x4000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 side = u32(r.range(0, 1));
        const u32 src = 0x71E300 + 0x21980 * side;
        std::vector<u8> stream;
        for (int g = 0; g < r.range(1, 6); g++) {
            const int n = r.range(0, 7);
            int kinds = 0;
            for (int b = 0; b < n; b++)
                kinds |= (r.chance(0.5) ? 1 : 0) << b;
            stream.push_back(u8((1 << n) | kinds));
            for (int b = 0; b < n; b++)
                if ((kinds >> b) & 1) {
                    stream.push_back(u8(r.range(0, 255)));
                } else {
                    const u32 tok = (u32(r.range(0, 31)) << 11) | u32(r.range(0, 0x7FF));
                    stream.push_back(u8(tok >> 8));
                    stream.push_back(u8(tok & 0xFF));
                }
        }
        stream.push_back(0);
        for (u32 a = kH; a < kH + 0x1000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (size_t i = 0; i < stream.size(); i++) ee.w8(src + u32(i), stream[i]);
        std::vector<u8> port(0x2000000);  // the staging buffer sits past the usual window
        ee.read_bytes(kH, port.data() + kH, 0x1000);
        ee.read_bytes(src, port.data() + src, 0x800);  // snapshot before: the original writes h
        const u64 orig = ee.call(0x00205FD0, {Arg::integer(side), Arg::ptr(kH)}).v0.lo;
        const u32 ours = fight::moveset_decompress(port, side, kH);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
        for (u32 q = kH; q < kH + 0x1000; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = src; q < src + 0x800; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(namco_lz_decompress_ram, "fn_00197CC8 vs t4r::namco_lz_decompress_ram") {
    constexpr u32 kFull = 0x359000, kSrc = 0x10000, kDst = 0x4000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        std::vector<u8> stream;
        if (r.chance(0.5)) {  // raw noise: short garbage streams
            for (int i = 0; i < 200; i++) stream.push_back(u8(r.range(0, 255)));
        } else {  // well-formed: flag (1 << n) | kinds, kinds = n op bits, then the 0 flag
            for (int g = 0; g < r.range(1, 6); g++) {
                const int n = r.range(0, 7);
                int kinds = 0;
                for (int b = 0; b < n; b++)
                    kinds |= (r.chance(0.5) ? 1 : 0) << b;
                stream.push_back(u8((1 << n) | kinds));
                for (int b = 0; b < n; b++)
                    if ((kinds >> b) & 1) {
                        stream.push_back(u8(r.range(0, 255)));
                    } else {
                        const u32 tok = (u32(r.range(0, 31)) << 11) | u32(r.range(0, 0x7FF));
                        stream.push_back(u8(tok >> 8));
                        stream.push_back(u8(tok & 0xFF));
                    }
            }
            stream.push_back(0);
        }
        for (u32 a = kDst; a < kDst + 0x2000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (size_t i = 0; i < stream.size(); i++) ee.w8(kSrc + u32(i), stream[i]);
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes dst
        const u64 orig = ee.call(0x00197CC8, {Arg::ptr(kSrc), Arg::ptr(kDst)}).v0.lo;
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        const u32 ours = namco_lz_decompress_ram(port, kSrc, kDst);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(fighter_arm_root_push,
          "fn_00253650 / fn_002560C8 vs t4r::fight::fighter_arm_root_push") {
    constexpr u32 kFull = 0x359000, kF = 0x4000, kT = 0x5000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = kF; a < kF + 0x1000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kT; a < kT + 0x40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(kF + 0xC0, kT);
        if (r.chance(0.5)) ee.w32(kF + 0xE78, kT);
        ee.w32(kF + 0x178, r.chance(0.5) ? 3u : u32(r.range(0, 5)));
        ee.w8(kF + 0x25F, u8(r.range(0, 3)));
        if (r.chance(0.3)) ee.w32(kT + 0x30, 0);  // the b == 0 path
        for (const u32 fn : {0x00253650u, 0x002560C8u}) {  // byte-identical twins
            std::vector<u8> base(kFull);
            ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes f
            const u64 orig = ee.call(fn, {Arg::ptr(kF)}).v0.lo;
            std::vector<u8> port(kFull);
            std::copy(base.begin(), base.end(), port.begin());
            const u32 ours = fight::fighter_arm_root_push(port, kF);
            ctx.sample();
            ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))), [&] { return "v0"; });
            for (u32 q = 0; q < kFull; q += 4)
                ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        }
    }
}

DIFF_TEST(flow_build_1ce0470_table,
          "fn_00245610 vs t4r::fight::flow_build_1ce0470_table") {
    constexpr u32 kRec = 0x3400, kTbl = 0x1CE0470;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 w1 = u32(r.range(0, 0xFFFFFFFF)), w2 = u32(r.range(0, 0xFFFFFFFF));
        const u32 t0 = u32(r.range(0, 0xFFFFFFFF)), a3 = u32(r.range(0, 0xFFFFFFFF));
        for (u32 a = kRec; a < kRec + 0x10; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x357360; a < 0x357370; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kTbl; a < kTbl + 0x40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> port(0x2000000);  // the table sits past the usual window
        ee.read_bytes(kRec, port.data() + kRec, 0x10);
        ee.read_bytes(0x355A64, port.data() + 0x355A64, 4);  // the .data constant k (1/6)
        ee.read_bytes(0x357360, port.data() + 0x357360, 0x10);
        ee.read_bytes(kTbl, port.data() + kTbl, 0x40);  // snapshot before: the original writes
        const u64 orig = ee.call(0x00245610,
                                 {Arg::ptr(kRec), Arg::integer(w1), Arg::integer(w2),
                                  Arg::integer(a3), Arg::integer(t0)})
                             .v0.lo;
        fight::flow_build_1ce0470_table(port, kRec, w1, w2, t0, a3);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), 0, [&] { return "v0"; });
        for (u32 q = kRec; q < kRec + 0x10; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = 0x357360; q < 0x357370; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kTbl; q < kTbl + 0x40; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_catmull_rom_weights,
          "fn_002454B8 vs t4r::fight::flow_catmull_rom_weights") {
    constexpr u32 kFull = 0x356000, kDst = 0x3400, kArr = 0x4000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const s32 n = s32(r.range(-2, 20));
        const u32 k = (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x7E)) << 23) |
                      u32(r.range(0, 0x7FFFFF));
        ee.w32(0x355A64, k);
        for (u32 a = kArr; a < kArr + 0x200; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(kDst, kArr);
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes arr
        const u64 orig =
            ee.call(0x002454B8, {Arg::ptr(kDst), Arg::ptr(kArr), Arg::integer(n)}).v0.lo;
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        const u32 ours = fight::flow_catmull_rom_weights(port, kDst, kArr, n);
        ctx.sample();
        ctx.expect_eq(u64(s64(s32(orig))), u64(s64(s32(ours))),
                      [&] { return "v0 n=" + std::to_string(n); });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_clear_node_pool, "fn_002332E8 vs t4r::fight::flow_clear_node_pool") {
    constexpr u32 kFull = 0x359000, kFlag = 0x8000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (const u32 o : {0x357264u, 0x357268u, 0x35726Cu, 0x357274u, 0x357278u, 0x357330u,
                            0x357334u, 0x357A68u, 0x357384u})
            ee.w32(o, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 g = 0; g < 39; g++) {  // the flagged-group headers
            ee.w32(0x1CDAFA0 + 0x10 * g, u32(r.range(0, 2)));
            ee.w32(0x1CDAFA0 + 0x10 * g + 4, kFlag);
            ee.w32(0x1CDAFA0 + 0x10 * g + 0xC, r.chance(0.3) ? 1u : 0u);
        }
        for (u32 a = kFlag; a < kFlag + 2 * 0x40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CD7B60; a < 0x1CD7C40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> port(0x2000000);
        ee.read_bytes(0, port.data(), kFull);  // snapshot before: the original writes everywhere
        ee.read_bytes(0x1CD7B60, port.data() + 0x1CD7B60, 0x7B20);  // covers the bands
        ee.call(0x002332E8, {});
        fight::flow_clear_node_pool(port);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = 0x1CD7B60; q < 0x1CDF680; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_reset_node_alloc, "fn_00233548 vs t4r::fight::flow_reset_node_alloc") {
    constexpr u32 kFull = 0x359000, kNodes = 0x4000, kView = 0x6000, kFlag = 0x8000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.w32(0x357264, r.chance(0.3) ? 0u : kNodes);  // the node array, sometimes absent
        ee.w32(0x357268, u32(r.range(0, 5)));           // the node count
        ee.w32(0x357330, kView);                        // the view record array
        ee.w32(0x357334, u32(r.range(0, 3)));           // the view count
        for (u32 g = 0; g < 39; g++) {  // the flagged-group headers
            ee.w32(0x1CDAFA0 + 0x10 * g, u32(r.range(0, 2)));
            ee.w32(0x1CDAFA0 + 0x10 * g + 4, kFlag);
            ee.w32(0x1CDAFA0 + 0x10 * g + 0xC, r.chance(0.3) ? 1u : 0u);
        }
        for (u32 a = kNodes; a < kNodes + 6 * 0xC0; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kView; a < kView + 3 * 0xC0; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = kFlag; a < kFlag + 2 * 0x40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (const u32 o : {0x357A68u, 0x35726Cu, 0x357278u, 0x357384u})
            ee.w32(o, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CD7B60; a < 0x1CD7C40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> port(0x2000000);
        ee.read_bytes(0, port.data(), kFull);  // snapshot before: the original writes everywhere
        ee.read_bytes(0x1CD7B60, port.data() + 0x1CD7B60, 0x7B20);  // covers the three bands
        ee.call(0x00233548, {});
        fight::flow_reset_node_alloc(port);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = 0x1CD7B60; q < 0x1CDF680; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_record_1cca468, "fn_00224EF8 vs t4r::fight::flow_record_1cca468") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 a0 = u32(r.chance(0.7) ? r.range(0, 3) : r.range(0, 8));
        const u32 a1 = u32(r.range(0, 0x1C));  // keeps every table read inside the seeded bands
        const u32 a2 = u32(r.range(0, 0xFFFFFFFF));
        for (u32 a = 0; a < 0x20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x31B560; a < 0x31B710; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x356F00; a < 0x356F80; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CCA460; a < 0x1CCA4B0; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> port(0x2000000);  // only these regions are read or written
        ee.read_bytes(0, port.data(), 0x20);
        ee.read_bytes(0x31B560, port.data() + 0x31B560, 0x1B0);  // snapshot before the call
        ee.read_bytes(0x356F00, port.data() + 0x356F00, 0x80);
        ee.read_bytes(0x1CCA460, port.data() + 0x1CCA460, 0x50);
        ee.call(0x00224EF8, {Arg::integer(a0), Arg::integer(a1), Arg::integer(a2)});
        fight::flow_record_1cca468(port, a0, a1, a2);
        ctx.sample();
        for (u32 q = 0; q < 0x20; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = 0x31B560; q < 0x31B710; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = 0x356F00; q < 0x356F80; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = 0x1CCA460; q < 0x1CCA4B0; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_record_1cca868, "fn_00224E28 vs t4r::fight::flow_record_1cca868") {
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 a0 = u32(r.chance(0.6) ? r.range(0, 4) : r.range(0, 8));
        const u32 a1 = u32(r.chance(0.5) ? r.range(0x60, 0x70) : r.range(0, 0x40));
        const u32 a2 = u32(r.range(0, 0xFFFFFFFF));
        for (u32 a = 0; a < 0x20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CCA860; a < 0x1CCA8C0; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> port(0x2000000);  // the function reads nothing; only these regions move
        ee.read_bytes(0, port.data(), 0x20);
        ee.read_bytes(0x1CCA860, port.data() + 0x1CCA860, 0x60);  // snapshot before the call
        ee.call(0x00224E28, {Arg::integer(a0), Arg::integer(a1), Arg::integer(a2)});
        fight::flow_record_1cca868(port, a0, a1, a2);
        ctx.sample();
        for (u32 q = 0; q < 0x20; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = 0x1CCA860; q < 0x1CCA8C0; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_fill_39b128_records,
          "fn_001FECD0 vs t4r::fight::flow_fill_39b128_records") {
    constexpr u32 kFull = 0x39C000;  // the table 0x39B128 and the count 0x39B228
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 p = 0x3400;  // a synthesized record header
        const s32 n = s32(r.chance(0.2) ? r.range(-5, 0) : r.range(1, 80));
        ee.w32(p, u32(n));
        for (u32 i = 0; i < 64; i++)  // the block offsets, u32@(p + 8i + 4)
            ee.w32(p + 8 * i + 4, u32(r.range(0x100, 0x2000)));
        ee.w32(0x356984, u32(r.range(0, 0xFFFFFFFF)));  // the filler
        for (u32 a = 0x39B128; a < 0x39B22C; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes the table
        ee.call(0x001FECD0, {Arg::ptr(p)});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::flow_fill_39b128_records(port, p);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(fighter_reset_3a8_pairs,
          "fn_001AEB38 vs t4r::fight::fighter_reset_3a8_pairs") {
    constexpr u32 kFull = 0x2B0000;  // the table base sits at 0x2AFD70
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x3400;
        ee.w32(f + 0x4C, u32(r.chance(0.4) ? 0 : r.range(0, 10)));
        const u32 idx = u32(r.range(0, 2));
        ee.w16(f + 0x42, u16(idx));  // the game only passes seeded indices
        // Three h-lists; the table at 0x2AFD70 points at them (and at wild slots sometimes).
        for (u32 t = 0; t < 3; t++) {
            ee.w32(0x2AFD70 + 4 * t, 0x3600 + 0x40 * t);
            for (u32 k = 0; k < 14; k++)
                ee.w16(0x3600 + 0x40 * t + 2 * k, u16(r.range(-300, 300)));
        }
        for (u32 a = f + 0x3A8; a < f + 0x3A8 + 280; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes f+0x3A8..
        ee.call(0x001AEB38, {Arg::ptr(f)});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::fighter_reset_3a8_pairs(port, f);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_sound_request, "fn_00216538 vs t4r::fight::flow_sound_request") {
    constexpr u32 kFull = 0x358000, kTables = 0x1CC9A28;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 i = u32(r.range(0, 3));
        for (u32 a = 0x2C9EC8; a < 0x2C9EC8 + 0x10; a += 4) ee.w32(a, u32(r.range(0, 0xFFFF)));
        ee.w32(0x3579F0, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x3579F4, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x2A9420, 0x3400);
        ee.w32(0x2A9424, 0x3500);
        for (const u32 f : {0x3400u, 0x3500u})
            ee.w8(f + 0x19B, u8(r.chance(0.5) ? 1 : r.range(0, 0xFF)));
        ee.w32(0x2AC868, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // the replay flag
        for (u32 p = 0; p < 4; p++)
            ee.w32(0x357D84 + 4 * p, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // pads
        ee.w32(0x2A8BF8, r.chance(0.4) ? 7u : u32(r.range(0, 20)));
        ee.w32(0x2AF248, r.chance(0.4) ? 10u : u32(r.range(0, 30)));
        ee.w8(0x1B34D64, u8(r.chance(0.4) ? r.range(0, 1) : r.range(0, 0xFF)));
        for (u32 a = kTables; a < kTables + 0x20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x00216538, {Arg::integer(i)});
        std::vector<u8> port(0x2000000);
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(0x1B34D64, port.data() + 0x1B34D64, 4);
        ee.read_bytes(kTables, port.data() + kTables, 0x20);
        fight::flow_sound_request(port, i);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kTables; q < kTables + 0x20; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_record_all_players,
          "fn_00220EF0 vs t4r::fight::flow_record_all_players") {
    constexpr u32 kFull = 0x359000, kTables = 0x1CC9A28;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 v = u32(r.range(0, 3));
        ee.w32(0x2A9420, 0x3400);
        ee.w32(0x2A9424, 0x3500);
        for (const u32 f : {0x3400u, 0x3500u})
            ee.w8(f + 0x19B, u8(r.chance(0.5) ? 1 : r.range(0, 0xFF)));
        ee.w32(0x2AC868, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // the replay flag
        for (u32 p = 0; p < 4; p++)
            ee.w32(0x357D84 + 4 * p, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // pads
        ee.w32(0x2A8BF8, r.chance(0.4) ? 7u : u32(r.range(0, 20)));
        ee.w32(0x2AF248, r.chance(0.4) ? 10u : u32(r.range(0, 30)));
        ee.w8(0x1B34D64, u8(r.chance(0.4) ? r.range(0, 1) : r.range(0, 0xFF)));
        for (u32 a = kTables; a < kTables + 0x20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x00220EF0, {Arg::integer(v)});
        std::vector<u8> port(0x2000000);
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(0x1B34D64, port.data() + 0x1B34D64, 4);
        ee.read_bytes(kTables, port.data() + kTables, 0x20);
        fight::flow_record_all_players(port, v);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kTables; q < kTables + 0x20; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_bernstein9_to, "fn_0021CCD0 vs t4r::fight::flow_bernstein9_to") {
    constexpr u32 kFull = 0x359000, kDst = 0x3400;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        // |x| < 2^63-ish keeps the 9th powers finite; also sample small and near-1 values.
        const u32 x = (u32(r.range(0, 1)) << 31) | (u32(r.range(0x5F, 0x7E)) << 23) |
                      u32(r.range(0, 0x7FFFFF));
        for (u32 a = kDst; a < kDst + 0x28; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes dst
        ee.call(0x0021CCD0, {Arg::integer(0), Arg::ptr(kDst), Arg::fbits(x)});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::flow_bernstein9_to(port, kDst, x);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_hud_kind, "fn_001EB328 vs t4r::fight::flow_hud_kind") {
    constexpr u32 kFull = 0x359000, rec = 0x3400, f = 0x3600;  // covers 0x357xxx and 0x2A9420
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        std::vector<u8> ram(kFull);  // pure reads: seed both sides the same, compare the return
        const u32 port = u32(r.range(0, 3));
        auto seed = [&](u32 a, u32 v) { ee.w32(a, v); wr32(ram, a, v); };
        auto seed8 = [&](u32 a, u32 v) { ee.w8(a, u8(v)); ram[a] = u8(v); };
        seed8(0x2A8C26, r.chance(0.5) ? port : r.range(0, 0xFF));  // the 3578b4 gate
        seed(0x3578B4, u32(r.range(0, 0xFFFF)));
        for (u32 p = 0; p < 4; p++)
            seed(0x357D84 + 4 * p, r.chance(0.5) ? u32(r.range(1, 9)) : 0u);  // pads
        seed(0x357828, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // round_human_lost
        seed(0x357D44, r.chance(0.3) ? 0xFu : u32(r.range(0, 0x40)));  // flow_submode
        seed8(rec + 0x27, r.chance(0.5) ? 1u : r.range(0, 0xFF));
        seed8(rec + 0x29, r.chance(0.5) ? port : r.range(0, 0xFF));
        seed8(rec + 0x2C, r.chance(0.3) ? 0u : r.range(1, 0xFF));
        seed8(rec + 0x2E, r.chance(0.5) ? port : r.range(0, 0xFF));
        seed(0x2A9420 + 4 * port, f);  // the fighter for the port
        seed8(f + 0x19D, r.chance(0.5) ? 1u : r.range(0, 0xFF));
        const CallResult res = ee.call(0x001EB328, {Arg::ptr(rec), Arg::integer(port)});
        const u32 ours = fight::flow_hud_kind(ram, rec, port);
        ctx.sample();
        ctx.expect_eq(u32(res.v0.lo), ours, [&] { return "return"; });
    }
}

DIFF_TEST(fighter_step_root_push,
          "fn_00253D50 / fn_00256600 vs t4r::fight::fighter_step_root_push") {
    constexpr u32 kFull = 0x359000, f = 0x3400;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (const u32 fn : {0x00253D50u, 0x00256600u}) {  // byte-identical twins
            ee.w32(f + 0xE74, u32(s32(r.chance(0.2) ? -1 : r.range(-3, 6))));  // the state
            ee.w32(f + 0xCC, u32(r.range(0, 0xFFFFFFFF)));  // the step, sometimes negative
            for (const u32 o : {0xE8Cu, 0xE90u, 0xE94u, 0xE98u})
                ee.w32(f + o, u32(r.chance(0.3) ? -1 : r.range(-4, 4)));
            std::vector<u8> base(kFull);
            ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes f
            ee.call(fn, {Arg::ptr(f)});
            std::vector<u8> port(kFull);
            std::copy(base.begin(), base.end(), port.begin());
            fight::fighter_step_root_push(port, f);
            ctx.sample();
            for (u32 q = 0; q < kFull; q += 4)
                ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q),
                              [&] { return "word @" + hex32(q); });
        }
    }
}

DIFF_TEST(flow_mat_euler_build, "fn_001D6668 vs t4r::fight::flow_mat_euler_build") {
    constexpr u32 kFull = 0x359000, kOut = 0x3400, kAng = 0x3480, kTr = 0x3490;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto fbits = [&] {  // tame magnitudes, like the other VU0 tests
            return (u32(r.range(0, 1)) << 31) | (u32(r.range(0x60, 0x7E)) << 23) |
                   u32(r.range(0, 0x7FFFFF));
        };
        for (u32 k = 0; k < 4; k++) ee.w32(kAng + 4 * k, fbits());  // the three angles
        for (u32 k = 0; k < 4; k++) ee.w32(kTr + 4 * k, fbits());   // the translation quad
        for (u32 a = kOut; a < kOut + 0x40; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);  // snapshot before: the original writes out
        ee.call(0x001D6668, {Arg::ptr(kOut), Arg::ptr(kAng), Arg::ptr(kTr)});
        std::vector<u8> port(kFull);
        std::copy(base.begin(), base.end(), port.begin());
        fight::flow_mat_euler_build(port, kOut, kAng, kTr);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_record_kinds_by_case,
          "fn_00220F38 vs t4r::fight::flow_record_kinds_by_case") {
    constexpr u32 kFull = 0x359000, kTables = 0x1CC9A28;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 side = u32(r.chance(0.15) ? -1 : r.range(0, 4));
        const u32 which = u32(r.range(0, 8));  // sometimes past the gate
        ee.w32(0x2A9420, 0x3400);
        ee.w32(0x2A9424, 0x3500);
        for (const u32 f : {0x3400u, 0x3500u})
            ee.w8(f + 0x19B, u8(r.chance(0.5) ? 1 : r.range(0, 0xFF)));
        ee.w32(0x2AC868, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // the replay flag
        for (u32 p = 0; p < 4; p++)
            ee.w32(0x357D84 + 4 * p, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // pads
        ee.w32(0x2A8BF8, r.chance(0.4) ? 7u : u32(r.range(0, 20)));
        ee.w32(0x2AF248, r.chance(0.4) ? 10u : u32(r.range(0, 30)));
        ee.w8(0x1B34D64, u8(r.chance(0.4) ? side : r.range(0, 0xFF)));
        for (u32 a = kTables; a < kTables + 0x20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x00220F38, {Arg::integer(side), Arg::integer(which)});
        std::vector<u8> port(0x2000000);
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(0x1B34D64, port.data() + 0x1B34D64, 4);
        ee.read_bytes(kTables, port.data() + kTables, 0x20);
        fight::flow_record_kinds_by_case(port, side, which);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kTables; q < kTables + 0x20; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_record_kind_for_players,
          "fn_002206C8 vs t4r::fight::flow_record_kind_for_players") {
    constexpr u32 kFull = 0x359000, kTables = 0x1CC9A28;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const s32 i = s32(r.chance(0.15) ? -1 : r.range(0, 4));
        const u32 v = u32(r.range(0, 3));
        ee.w32(0x2A9420, 0x3400);
        ee.w32(0x2A9424, 0x3500);
        for (const u32 f : {0x3400u, 0x3500u})
            ee.w8(f + 0x19B, u8(r.chance(0.5) ? 1 : r.range(0, 0xFF)));
        ee.w32(0x2AC868, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // the replay flag
        for (u32 p = 0; p < 4; p++)
            ee.w32(0x357D84 + 4 * p, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // pads
        ee.w32(0x2A8BF8, r.chance(0.4) ? 7u : u32(r.range(0, 20)));
        ee.w32(0x2AF248, r.chance(0.4) ? 10u : u32(r.range(0, 30)));
        ee.w8(0x1B34D64, u8(r.chance(0.4) ? u32(i) : r.range(0, 0xFF)));
        for (u32 a = kTables; a < kTables + 0x20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        ee.call(0x002206C8, {Arg::integer(i), Arg::integer(v)});
        std::vector<u8> port(0x2000000);  // the tables sit at 0x1CC9A28, the replay byte at 0x1B34D64
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(0x1B34D64, port.data() + 0x1B34D64, 4);
        ee.read_bytes(kTables, port.data() + kTables, 0x20);
        fight::flow_record_kind_for_players(port, i, v);
        ctx.sample();
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kTables; q < kTables + 0x20; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_record_fighter_flag_kinds,
          "fn_00220BA0 vs t4r::fight::flow_record_fighter_flag_kinds") {
    constexpr u32 kFull = 0x359000, kTables = 0x1CC9A28;
    ctx.iterations = std::min(ctx.iterations, 300);  // the port vector is 32 MB
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x340000;
        const s32 i = s32(r.chance(0.15) ? -1 : r.range(0, 4));
        ee.w32(0x2A9420, 0x3400);
        ee.w32(0x2A9424, 0x3500);
        for (const u32 p : {0x3400u, 0x3500u})
            ee.w8(p + 0x19B, u8(r.chance(0.5) ? 1 : r.range(0, 0xFF)));
        ee.w32(0x2AC868, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // the replay flag
        for (u32 p = 0; p < 4; p++)
            ee.w32(0x357D84 + 4 * p, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // pads
        ee.w32(0x2A8BF8, r.chance(0.4) ? 7u : u32(r.range(0, 20)));
        ee.w32(0x2AF248, r.chance(0.4) ? 10u : u32(r.range(0, 30)));
        ee.w8(0x1B34D64, u8(r.range(0, 0xFF)));
        for (const u32 off : {0x255u, 0x256u, 0x25Au, 0x25Bu, 0x263u, 0x264u, 0x265u, 0x277u})
            ee.w8(f + off, r.chance(0.5) ? u8(0) : u8(r.range(1, 0xFF)));
        ee.w16(f + 0x29A, u16(s16(r.range(-5, 40))));
        ee.w16(f + 0x40, r.chance(0.3) ? u16(0x10) : u16(r.range(0, 0xFFFF)));
        ee.w16(f + 0x9C, r.chance(0.3) ? u16(1) : u16(r.range(0, 0xFFFF)));
        ee.w32(f + 0xC0, f + 0x800);
        ee.w16(f + 0x814, r.chance(0.3) ? u16(0xC12A) : u16(r.range(0, 0xFFFF)));
        for (u32 a = kTables; a < kTables + 0x20; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        std::vector<u8> port(0x2000000);  // the tables sit at 0x1CC9A28, the replay byte at 0x1B34D64
        ee.read_bytes(0, port.data(), port.size());  // the original writes the tables: snapshot first
        const u64 orig = u32(ee.call(0x00220BA0, {Arg::ptr(f), Arg::integer(i)}).v0.lo);
        const u32 ours = fight::flow_record_fighter_flag_kinds(port, f, i);
        ctx.sample();
        ctx.expect_eq(orig, u64(ours), [&] { return "return"; });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
        for (u32 q = kTables; q < kTables + 0x20; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "table @" + hex32(q); });
    }
}

DIFF_TEST(flow_get_1b34d64, "fn_002119B0 vs t4r::fight::flow_get_1b34d64") {
    std::vector<u8> ram(0x1B34D68);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        ee.w8(0x1B34D64, u8(ctx.rng.range(0, 0xFF)));
        const CallResult r = ee.call(0x002119B0, {});
        ee.read_bytes(0x1B34D64, ram.data() + 0x1B34D64, 4);
        const s32 ours = fight::flow_get_1b34d64(ram);
        ctx.sample();
        ctx.expect_eq(r.v0.lo, u64(s64(ours)), [&] { return "return"; });  // the lb sign-extends
    }
}

DIFF_TEST(flow_port_is_player, "fn_00220600 vs t4r::fight::flow_port_is_player") {
    constexpr u32 kFull = 0x358000;  // covers the pads 0x357D84, the flag 0x2AC868, gate 0x2AF248
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 i = u32(r.chance(0.8) ? r.range(0, 3) : r.range(0, 8));
        ee.w32(0x2A9420, 0x3400);
        ee.w32(0x2A9424, 0x3500);
        for (const u32 f : {0x3400u, 0x3500u})
            ee.w8(f + 0x19B, u8(r.chance(0.5) ? 1 : r.range(0, 0xFF)));
        ee.w32(0x2AC868, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // the replay flag
        for (u32 p = 0; p < 4; p++)
            ee.w32(0x357D84 + 4 * p, r.chance(0.4) ? u32(r.range(1, 9)) : 0u);  // pads
        ee.w32(0x2A8BF8, r.chance(0.4) ? 7u : u32(r.range(0, 20)));
        ee.w32(0x2AF248, r.chance(0.4) ? 10u : u32(r.range(0, 30)));
        // The replay byte: often the port index itself, sometimes wild (incl. negative s8).
        ee.w8(0x1B34D64, u8(r.chance(0.4) ? i : r.range(0, 0xFF)));
        std::vector<u8> base(kFull);
        ee.read_bytes(0, base.data(), kFull);
        const CallResult res = ee.call(0x00220600, {Arg::integer(i)});
        std::vector<u8> port(0x2000000);  // the replay byte sits at 0x1B34D64
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(0x1B34D64, port.data() + 0x1B34D64, 4);
        const u32 ours = fight::flow_port_is_player(port, i);
        ctx.sample();
        ctx.expect_eq(u64(res.v0.lo), u64(ours), [&] { return "return"; });
        for (u32 q = 0; q < kFull; q += 4)
            ctx.expect_eq(ee.r32(q), rd32(ByteSpan(port), q), [&] { return "word @" + hex32(q); });
    }
}

DIFF_TEST(flow_record_chain_patch, "fn_00236EE8 vs t4r::fight::flow_record_chain_patch") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 block = 0x340000, rec = 0x341000, buf = 0x344000, o = 0x345000;
        for (u32 a = 0x341000; a < 0x342000; a += 4) ee.w32(a, 0);  // the chain region
        for (u32 a = 0x345000; a < 0x346000; a += 4) ee.w32(a, u32(4 * r.range(0, 4)));
        for (u32 i = 0; i < 8; i++) ee.w32(block + 0x30 + 4 * i, 0x341000u + 0x60u * u32(i));
        ee.w32(block + 0x2C, buf);
        ee.w32(rec + 8, r.chance(0.25) ? 0xFFFFFFFFu : u32(r.range(0, 7)));
        ee.w32(rec + 0xC, u32(r.range(0, 3)));
        ee.w32(rec + 0x50, u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(rec + 0x5C, u32(r.range(0, 0xFFFFFFFF)));
        const u32 s2 = rec + 0x60;
        ee.w32(s2, u32(r.range(0, 3)));                    // the walk count
        ee.w32(s2 + 8, u32(0x10 * r.range(5, 0x20)));      // walk start, past the entries
        ee.w32(s2 + 0xC, u32(r.range(0, 4)));              // the entry count
        for (u32 k = 0; k < 4; k++) {                      // the entries
            ee.w32(s2 + 0x10 + 16 * k, u32(r.range(0, 8)));
            ee.w32(s2 + 0x14 + 16 * k, u32(r.range(0, 3)));
            ee.w32(s2 + 0x18 + 16 * k, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(s2 + 0x1C + 16 * k, u32(r.range(0, 0xFFFFFFFF)));
        }
        ee.w8(o + 5, u8(r.range(0, 2)));
        ee.w16(o + 6, u16(r.range(0, 3)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        ee.call(0x00236EE8, {Arg::ptr(rec), Arg::ptr(block), Arg::ptr(o)});
        fight::flow_record_chain_patch(ram, rec, block, o);
        ctx.sample();
        for (u32 a = 0x340000; a < 0x340050; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "block"; });
        for (u32 a = 0x341000; a < 0x342000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "rec@" + hex32(a); });
        for (u32 a = 0x345000; a < 0x346000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "o"; });
    }
}

DIFF_TEST(flow_record_block_patch, "fn_00235850 vs t4r::fight::flow_record_block_patch") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 block = 0x340000, o = 0x345000;
        const u32 n = u32(r.range(0, 4));
        ee.w32(block + 0x28, n);
        ee.w32(block + 0x2C, u32(4 * r.range(0, 0x40)));
        for (u32 i = 0; i < 8; i++) ee.w32(block + 0x30 + 4 * i, 0x1000u + 0x400u * i);
        for (u32 a = 0x341000; a < 0x342100; a += 4) ee.w32(a, 0);  // the record region
        for (u32 a = 0x345000; a < 0x346000; a += 4) ee.w32(a, u32(4 * r.range(0, 4)));
        for (u32 i = 0; i < 8; i++) {  // seed each record as the chain-patch test does
            const u32 rec = 0x341000 + 0x400 * i, s2 = rec + 0x60;
            ee.w32(rec + 8, r.chance(0.25) ? 0xFFFFFFFFu : u32(r.range(0, 7)));
            ee.w32(rec + 0xC, u32(r.range(0, 3)));
            ee.w32(rec + 0x50, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(rec + 0x5C, u32(r.range(0, 0xFFFFFFFF)));
            ee.w32(s2, u32(r.range(0, 2)));                // the walk count
            ee.w32(s2 + 8, u32(0x10 * r.range(5, 0x10)));  // walk start, past the entries
            ee.w32(s2 + 0xC, u32(r.range(0, 4)));          // the entry count
            for (u32 k = 0; k < 4; k++) {
                ee.w32(s2 + 0x10 + 16 * k, u32(r.range(0, 8)));
                ee.w32(s2 + 0x14 + 16 * k, u32(r.range(0, 3)));
                ee.w32(s2 + 0x18 + 16 * k, u32(r.range(0, 0xFFFFFFFF)));
                ee.w32(s2 + 0x1C + 16 * k, u32(r.range(0, 0xFFFFFFFF)));
            }
        }
        ee.w8(o + 5, u8(r.range(0, 2)));
        ee.w16(o + 6, u16(r.range(0, 3)));
        std::vector<u8> ram(0x359000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        ee.call(0x00235850, {Arg::ptr(block), Arg::ptr(o)});
        fight::flow_record_block_patch(ram, block, o);
        ctx.sample();
        for (u32 a = 0x340000; a < 0x340050; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "block"; });
        for (u32 a = 0x341000; a < 0x342100; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "rec"; });
        for (u32 a = 0x345000; a < 0x346000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(ram), a), [&] { return "o"; });
    }
}

DIFF_TEST(flow_box_floor_test, "fn_0021CFD8 vs t4r::fight::flow_box_floor_test") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    constexpr u32 PSP = 0x360000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 table = 0x341000, objA = 0x340000, objB = 0x340020;
        ee.w32(0x356C08, u32(r.chance(0.2) ? 1 : (r.chance(0.2) ? 2 : 0)));
        ee.w32(0x357D5C, u32(r.chance(0.6) ? 5 : r.range(0, 9)));
        for (u32 a = 0x355744; a < 0x355754; a += 4) ee.wf(a, r.uniform(-100, 100));
        const u32 sentinel = r.chance(0.3) ? 0u : u32(r.range(0, 0xFFFFFFFF));
        ee.w32(0x356C50, sentinel);
        ee.w32(0x356BEC, r.chance(0.3) ? sentinel : u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x1B3D778, 0);  // layer 1: empty walk, so the answer is the start value
        ee.w16(objA + 0x3C, u16(r.range(0, 3)));
        ee.w16(objB + 0x3C, u16(r.range(0, 3)));
        for (u32 a = table; a < table + 0x100; a += 4) ee.wf(a, r.uniform(-500, 500));
        std::vector<u8> base(0x359000);
        ee.read_bytes(0, base.data(), base.size());  // BEFORE the call: everything is input
        const CallResult res = ee.call(0x0021CFD8, {Arg::ptr(table), Arg::ptr(objA), Arg::ptr(objB)});
        std::vector<u8> port(0x2000000);  // the layer walk reads 0x1B3D778
        std::copy(base.begin(), base.end(), port.begin());
        ee.read_bytes(0x1B3D700, port.data() + 0x1B3D700, 0x100);
        const u32 ours = fight::flow_box_floor_test(port, table, objA, objB, PSP);
        ctx.sample();
        ctx.expect_eq(u64(res.v0.lo), u64(ours), [&] { return "return"; });
        for (u32 a = 0; a < 0x359000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
    }
}

DIFF_TEST(flow_blend_dir_to_state, "fn_00207630 vs t4r::fight::flow_blend_dir_to_state") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    constexpr u32 PSP = 0x360000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 i = u32(r.range(0, 3)), a1 = 0x340000;
        const u32 s0 = 0x1B21790u + 0x50u * i, rec = 0x1B21C00u + 0x100u * i;
        ee.w16(0x357978, r.chance(0.2) ? u16(r.range(-5, 0)) : u16(r.range(1, 30000)));
        for (u32 a = 0x2DFB00; a < 0x2DFD00; a += 4) ee.wf(a, r.uniform(-100, 100));
        ee.w32(0x2DFBBC, r.chance(0.5) ? u32(r.chance(0.5) ? 0x2DFC44 : 0x2DFC84)
                                       : u32(r.range(0, 0x1000) | 0x2DF000u));
        ee.wf(0x3553D4, r.uniform(-2, 2));
        ee.wf(0x3553D8, r.uniform(-2, 2));
        ee.wf(0x3553DC, r.uniform(-2000, 2000));  // progress_ratio hits all three branches
        for (u32 a = 0x1B21700; a < 0x1B22000; a += 4) ee.wf(a, r.uniform(-500, 500));
        ee.w32(s0 + 4, rec);  // the record pointer
        for (u32 a = 0x340000; a < 0x340010; a += 4) ee.wf(a, r.uniform(-500, 500));
        std::vector<u8> port(0x2000000);  // the table and record sit at 0x1B21790..
        ee.read_bytes(0, port.data(), 0x359000);  // BEFORE the call: everything is input
        ee.read_bytes(0x1B21700, port.data() + 0x1B21700, 0x900);
        ee.read_bytes(0x2DFB00, port.data() + 0x2DFB00, 0x200);
        ee.call(0x00207630, {Arg::integer(i), Arg::ptr(a1)});
        fight::flow_blend_dir_to_state(port, i, a1, PSP);
        ctx.sample();
        for (u32 a = 0x1B21700; a < 0x1B22000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a),
                          [&] { return "tab@" + hex32(a); });
        for (u32 a = 0x2DFB00; a < 0x2DFD00; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "state"; });
        for (u32 a = 0x340000; a < 0x340010; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "a1"; });
        for (u32 a = 0x3553D0; a < 0x3553E0; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "cst"; });
    }
}

DIFF_TEST(flow_track_rec_state, "fn_00247020 vs t4r::fight::flow_track_rec_state") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 rec = 0x1CE3220u + 0xF20u * u32(r.range(0, 1)), f = 0x350000, c = 0x340000;
        ee.w32(rec, r.chance(0.15) ? 0 : 1);  // the u32@rec gate
        ee.w8(f + 0x19B, r.chance(0.15) ? 0 : u8(r.range(1, 255)));
        ee.w16(f + 0x2DE, r.chance(0.5) ? 0 : u16(r.range(1, 5)));
        ee.w16(f + 0x48, r.chance(0.5) ? 0x11 : u16(r.range(0, 30)));
        ee.w32(f + 0xC0, c);
        for (u32 a = 0x04; a < 0x30; a += 4) ee.w32(rec + a, u32(r.range(0, 2)));
        ee.w32(rec + 0x20, u32(r.range(0, 0x22)));  // the timer, around the 0x1E set
        ee.w32(c + 0x28, r.u32_());  // the flag word: bits 0x4000 and 0x8000 matter
        for (u32 k = 0; k < 4; ++k)
            ee.w8(c + 0x2C + k,
                  r.chance(0.3) ? u8(r.chance(0.5) ? 0x70 : 0x71) : u8(r.range(0, 0x6F)));
        ee.w8(c + 0x30, u8(r.range(0, 2)));
        std::vector<u8> port(0x2000000);  // the record table sits at 0x1CE3220..
        ee.read_bytes(0, port.data(), 0x359000);  // BEFORE the call: everything is input
        ee.read_bytes(0x1CE3200, port.data() + 0x1CE3200, 0x1000);
        ee.call(0x00247020, {Arg::ptr(rec), Arg::ptr(f)});
        fight::flow_track_rec_state(port, rec, f);
        ctx.sample();
        for (u32 a = 0; a < 0x359000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
        for (u32 a = 0x1CE3200; a < 0x1CE4200; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "rec@" + hex32(a); });
    }
}

DIFF_TEST(flow_track_fighter_rec, "fn_00247F48 vs t4r::fight::flow_track_fighter_rec") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x350000, c = 0x340000;
        const u32 slot = u32(r.range(0, 1)), rec = 0x1CE3220u + 0xF20u * slot;
        ee.w16(f + 0x3C, s16(slot));
        ee.w32(rec, r.chance(0.15) ? 0 : 1);  // the u32@rec gate
        ee.w8(f + 0x19B, r.chance(0.15) ? 0 : u8(r.range(1, 255)));
        ee.w16(f + 0x2DE, r.chance(0.5) ? 0 : u16(r.range(1, 5)));
        ee.w16(f + 0x48, r.chance(0.5) ? 0x11 : u16(r.range(0, 30)));
        ee.w32(f + 0xC0, c);
        for (u32 a = 0x04; a < 0x30; a += 4) ee.w32(rec + a, u32(r.range(0, 2)));
        ee.w32(rec + 0x20, u32(r.range(0, 0x22)));
        ee.w32(c + 0x28, r.u32_());
        for (u32 k = 0; k < 4; ++k)
            ee.w8(c + 0x2C + k,
                  r.chance(0.3) ? u8(r.chance(0.5) ? 0x70 : 0x71) : u8(r.range(0, 0x6F)));
        ee.w8(c + 0x30, u8(r.range(0, 2)));
        std::vector<u8> port(0x2000000);
        ee.read_bytes(0, port.data(), 0x359000);  // BEFORE the call: everything is input
        ee.read_bytes(0x1CE3200, port.data() + 0x1CE3200, 0x1000);
        ee.call(0x00247F48, {Arg::ptr(f)});
        fight::flow_track_fighter_rec(port, f);
        ctx.sample();
        for (u32 a = 0; a < 0x359000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
        for (u32 a = 0x1CE3200; a < 0x1CE4200; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "rec@" + hex32(a); });
    }
}

DIFF_TEST(flow_track_rec_pair, "fn_00247ED8 vs t4r::fight::flow_track_rec_pair") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 p0 = 0x350000, p1 = 0x351000, c0 = 0x340000, c1 = 0x340100;
        for (int k = 0; k < 2; ++k) {
            const u32 rec = 0x1CE3220u + 0xF20u * u32(k), f = k ? p1 : p0, c = k ? c1 : c0;
            ee.w32(rec, r.chance(0.15) ? 0 : 1);  // the u32@rec gate
            ee.w8(f + 0x19B, r.chance(0.15) ? 0 : u8(r.range(1, 255)));
            ee.w16(f + 0x2DE, r.chance(0.5) ? 0 : u16(r.range(1, 5)));
            ee.w16(f + 0x48, r.chance(0.5) ? 0x11 : u16(r.range(0, 30)));
            ee.w32(f + 0xC0, c);
            for (u32 a = 0x04; a < 0x30; a += 4) ee.w32(rec + a, u32(r.range(0, 2)));
            ee.w32(rec + 0x20, u32(r.range(0, 0x22)));
            ee.w32(c + 0x28, r.u32_());
            for (u32 j = 0; j < 4; ++j)
                ee.w8(c + 0x2C + j,
                      r.chance(0.3) ? u8(r.chance(0.5) ? 0x70 : 0x71) : u8(r.range(0, 0x6F)));
            ee.w8(c + 0x30, u8(r.range(0, 2)));
        }
        std::vector<u8> port(0x2000000);
        ee.read_bytes(0, port.data(), 0x359000);  // BEFORE the call: everything is input
        ee.read_bytes(0x1CE3200, port.data() + 0x1CE3200, 0x1000);
        ee.call(0x00247ED8, {Arg::ptr(p0), Arg::ptr(p1)});
        fight::flow_track_rec_pair(port, p0, p1);
        ctx.sample();
        for (u32 a = 0; a < 0x359000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
        for (u32 a = 0x1CE3200; a < 0x1CE4200; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "rec@" + hex32(a); });
    }
}

DIFF_TEST(flow_init_rec_246ed8, "fn_00246ED8 vs t4r::fight::flow_init_rec") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x350000, slot = u32(r.range(0, 1)), rec = 0x1CE3220u + 0xF20u * slot;
        ee.w32(f + 0x40, r.chance(0.2) ? 0x120004 : r.u32_());  // the 0x248098 gate (the w16
        ee.w16(f + 0x42, r.chance(0.7) ? 4 : u16(r.range(0, 10)));  // below wins the overlap)
        ee.w16(f + 0x3C, s16(slot));
        ee.w16(f + 0x48, r.chance(0.7)
                             ? u16(r.range(0, 3) == 0 ? 0x10 : r.range(0, 3) == 1 ? 0x11
                                                 : r.range(0, 1) ? 0x48 : 0x49)
                             : u16(r.range(0, 0x60)));
        ee.w16(f + 0x2DE, r.chance(0.5) ? 0 : u16(r.range(1, 5)));
        for (u32 a = 0; a < 0x30; a += 4) ee.w32(rec + a, u32(r.range(0, 3)));
        for (u32 a = 0xF00; a < 0xF10; a += 4) ee.w32(rec + a, r.u32_());
        for (u32 a = 0x2DB200; a < 0x2DB400; a += 4) ee.w32(a, r.u32_());
        ee.wf(0x355A64, r.uniform(0.1f, 0.9f));  // the catmull 1/6 denominator
        for (u32 a = 0x1CE3100; a < 0x1CE5200; a += 4) ee.w32(a, r.u32_());
        std::vector<u8> port(0x2000000);
        ee.read_bytes(0, port.data(), 0x359000);  // BEFORE the call: everything is input
        ee.read_bytes(0x1CE3100, port.data() + 0x1CE3100, 0x2100);
        ee.read_bytes(0x2DB200, port.data() + 0x2DB200, 0x200);
        ee.call(0x00246ED8, {Arg::ptr(rec), Arg::ptr(f)});
        fight::flow_init_rec(port, rec, f);
        ctx.sample();
        for (u32 a = 0; a < 0x359000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
        for (u32 a = 0x1CE3100; a < 0x1CE5200; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "rec@" + hex32(a); });
        for (u32 a = 0x2DB200; a < 0x2DB400; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "tab@" + hex32(a); });
    }
}

DIFF_TEST(flow_init_fighter_rec, "fn_00247E70 vs t4r::fight::flow_init_fighter_rec") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 f = 0x350000, slot = u32(r.range(0, 1)), rec = 0x1CE3220u + 0xF20u * slot;
        ee.w32(f + 0x40, r.chance(0.2) ? 0x120004 : r.u32_());
        ee.w16(f + 0x42, r.chance(0.7) ? 4 : u16(r.range(0, 10)));
        ee.w16(f + 0x3C, s16(slot));
        ee.w16(f + 0x48, r.chance(0.7)
                             ? u16(r.range(0, 3) == 0 ? 0x10 : r.range(0, 3) == 1 ? 0x11
                                                 : r.range(0, 1) ? 0x48 : 0x49)
                             : u16(r.range(0, 0x60)));
        ee.w16(f + 0x2DE, r.chance(0.5) ? 0 : u16(r.range(1, 5)));
        for (u32 a = 0; a < 0x30; a += 4) ee.w32(rec + a, u32(r.range(0, 3)));
        for (u32 a = 0xF00; a < 0xF10; a += 4) ee.w32(rec + a, r.u32_());
        for (u32 a = 0x2DB200; a < 0x2DB400; a += 4) ee.w32(a, r.u32_());
        ee.wf(0x355A64, r.uniform(0.1f, 0.9f));
        for (u32 a = 0x1CE3100; a < 0x1CE5200; a += 4) ee.w32(a, r.u32_());
        std::vector<u8> port(0x2000000);
        ee.read_bytes(0, port.data(), 0x359000);
        ee.read_bytes(0x1CE3100, port.data() + 0x1CE3100, 0x2100);
        ee.read_bytes(0x2DB200, port.data() + 0x2DB200, 0x200);
        ee.call(0x00247E70, {Arg::ptr(f)});
        fight::flow_init_fighter_rec(port, f);
        ctx.sample();
        for (u32 a = 0; a < 0x359000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
        for (u32 a = 0x1CE3100; a < 0x1CE5200; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "rec@" + hex32(a); });
        for (u32 a = 0x2DB200; a < 0x2DB400; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "tab@" + hex32(a); });
    }
}

DIFF_TEST(flow_init_rec_pair, "fn_00247DE8 vs t4r::fight::flow_init_rec_pair") {
    ctx.iterations = std::min(ctx.iterations, 500);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 a = 0x350000, b = 0x351000, c0 = 0x340000, c1 = 0x340100;
        for (int k = 0; k < 2; ++k) {
            const u32 rec = 0x1CE3220u + 0xF20u * u32(k), f = k ? b : a, c = k ? c1 : c0;
            ee.w32(f + 0x40, r.chance(0.2) ? 0x120004 : r.u32_());
            ee.w16(f + 0x42, r.chance(0.7) ? 4 : u16(r.range(0, 10)));
            ee.w16(f + 0x3C, s16(r.range(0, 1)));
            ee.w16(f + 0x48, r.chance(0.7)
                                 ? u16(r.range(0, 3) == 0 ? 0x10 : r.range(0, 3) == 1 ? 0x11
                                                     : r.range(0, 1) ? 0x48 : 0x49)
                                 : u16(r.range(0, 0x60)));
            ee.w16(f + 0x2DE, r.chance(0.5) ? 0 : u16(r.range(1, 5)));
            ee.w32(f + 0xC0, c);
            for (u32 x = 0; x < 0x30; x += 4) ee.w32(rec + x, u32(r.range(0, 3)));
            for (u32 x = 0xF00; x < 0xF10; x += 4) ee.w32(rec + x, r.u32_());
            for (u32 x = 0; x < 4; ++x)
                ee.w8(c + 0x2C + x,
                      r.chance(0.3) ? u8(r.chance(0.5) ? 0x70 : 0x71) : u8(r.range(0, 0x6F)));
        }
        for (u32 x = 0x2DB200; x < 0x2DB400; x += 4) ee.w32(x, r.u32_());
        ee.wf(0x355A64, r.uniform(0.1f, 0.9f));
        for (u32 x = 0x1CE3100; x < 0x1CE5200; x += 4) ee.w32(x, r.u32_());
        std::vector<u8> port(0x2000000);
        ee.read_bytes(0, port.data(), 0x359000);
        ee.read_bytes(0x1CE3100, port.data() + 0x1CE3100, 0x2100);
        ee.read_bytes(0x2DB200, port.data() + 0x2DB200, 0x200);
        ee.call(0x00247DE8, {Arg::ptr(a), Arg::ptr(b)});
        fight::flow_init_rec_pair(port, a, b);
        ctx.sample();
        for (u32 x = 0; x < 0x359000; x += 4)
            ctx.expect_eq(ee.r32(x), rd32(ByteSpan(port), x), [&] { return "word@" + hex32(x); });
        for (u32 x = 0x1CE3100; x < 0x1CE5200; x += 4)
            ctx.expect_eq(ee.r32(x), rd32(ByteSpan(port), x), [&] { return "rec@" + hex32(x); });
        for (u32 x = 0x2DB200; x < 0x2DB400; x += 4)
            ctx.expect_eq(ee.r32(x), rd32(ByteSpan(port), x), [&] { return "tab@" + hex32(x); });
    }
}

DIFF_TEST(flow_rot_offset_xyz, "fn_002163A8 vs t4r::fight::flow_rot_offset_xyz") {
    ctx.iterations = std::min(ctx.iterations, 1000);
    constexpr u32 PSP = 0x360000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 xo = 0x340000, yo = 0x340010, zo = 0x340020;
        for (u32 a = 0x355510; a < 0x355530; a += 4) ee.wf(a, r.uniform(-0.003f, 0.003f));
        const auto angle = [&] {
            const u32 v = u32(r.chance(0.5) ? r.range(0, 0x7FFF) : r.range(0x8000, 0xFFFF));
            return v | (r.chance(0.3) ? u32(r.range(0, 0xFFFF)) << 16 : 0);
        };
        const u32 ax = angle(), ay = angle(), facing = r.u32_();
        ee.wf(0x340030, r.uniform(-500, 500));
        const u32 h = ee.r32(0x340030);
        ee.w32(xo, r.u32_()); ee.w32(yo, r.u32_()); ee.w32(zo, r.u32_());
        std::vector<u8> port(0x2000000);  // the frame goes at PSP = 0x360000
        ee.read_bytes(0, port.data(), 0x359000);  // BEFORE the call: everything is input
        ee.call(0x002163A8, {Arg::ptr(xo), Arg::ptr(yo), Arg::ptr(zo), Arg::integer(ax),
                             Arg::integer(ay), Arg::integer(facing), Arg::fbits(h)});
        fight::flow_rot_offset_xyz(port, xo, yo, zo, ax, ay, facing, h, PSP);
        ctx.sample();
        for (u32 a = 0; a < 0x359000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
    }
}

DIFF_TEST(block_2d6c18_setup, "fn_002495B8 vs t4r::fight::block_2d6c18_setup") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 obj = 0x360000, first = 0x361000, blk = 0x362000, recs = 0x363000;
        auto flt = [&] {
            return r.chance(0.15) ? u32(r.range(0, 0xFFFFFFFF))
                                  : u32(r.range(0x3D000000, 0x43000000));
        };
        for (u32 a = 0x2D0000; a < 0x2D7000; a += 4) ee.w32(a, flt());
        for (u32 a = obj; a < recs + 0x800; a += 4) ee.w32(a, flt());
        // zero walk deltas: obj_pack_all rewrites the walk words, so only 0 keeps every
        // iteration's walk inside the block (the walk itself has its own diff test)
        for (u32 a = first + 0x10; a < first + 0x100; a += 4) ee.w32(a, 0);
        ee.w16(first + 6, u16(r.range(0, 4)));
        ee.w8(first + 5, r.chance(0.5) ? u8(1) : u8(0));
        ee.w32(obj + 0x4, r.chance(0.15) ? u32(0u - obj) : first - obj);
        ee.w32(obj + 0xC, r.chance(0.15) ? u32(0u - obj) : blk - obj);
        const u32 keys[8] = {0, 1, 2, 3, 0xA, 0xB, 0xC, 0xFF};
        const u32 nrec = u32(r.range(0, 8));
        ee.w32(blk + 0x28, nrec);
        for (u32 i = 0; i < 8; i++) {
            ee.w32(blk + 0x30 + 4 * i, recs + 0x100 * i - blk);
            const u32 rec = recs + 0x100 * i;
            ee.w32(rec + 0x54, keys[i]);
            ee.w32(rec + 0xC, 0);  // the chain walk of flow_record_chain_patch stops
            ee.w32(rec + 0x8, r.chance(0.2) ? u32(-1) : u32(r.range(0, 8)));
        }
        const u32 arg = r.chance(0.1) ? 0u : obj;
        std::vector<u8> ram(0x364000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        ee.call(0x002495B8, {Arg::ptr(arg)});
        std::vector<u8> port = ram;
        fight::block_2d6c18_setup(port, arg);
        ctx.sample();
        for (u32 a = 0; a < ram.size(); a += 4) {
            if (a >= 0x1FF000 && a < 0x200000)
                continue;  // the interpreter stack
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
        }
    }
}

DIFF_TEST(table_310ab0_normalize, "fn_00200D58 vs t4r::fight::table_310ab0_normalize") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 dst = 0x360000;
        auto flt = [&] {
            return r.chance(0.2) ? u32(r.range(0, 0xFFFFFFFF)) : u32(r.uniform(-100.0f, 100.0f));
        };
        // the source table and the 0x3553C0 divisor are disc data; randomize them so both
        // sides read the same fuzzed values
        for (u32 a = 0x310A00; a < 0x310B00; a += 4) ee.w32(a, flt());
        for (u32 a = dst; a < dst + 0x40; a += 4) ee.w32(a, flt());
        ee.w32(0x3553C0, r.chance(0.1) ? 0u : flt());
        const u32 f[3] = {flt(), flt(), r.chance(0.05) ? 0u : flt()};
        std::vector<u8> ram(0x364000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        ee.call(0x00200D58, {Arg::ptr(dst), Arg::fbits(f[0]), Arg::fbits(f[1]), Arg::fbits(f[2])});
        std::vector<u8> port = ram;
        fight::table_310ab0_normalize(port, dst, f[0], f[1], f[2]);
        ctx.sample();
        for (u32 a = 0x310A00; a < ram.size(); a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
    }
}

DIFF_TEST(flow_build_1d42af0_table, "fn_002569C0 vs t4r::fight::flow_build_1d42af0_table") {
    ctx.iterations = std::min(ctx.iterations, 120);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0x2B0000; a < 0x2E0000; a += 4)  // the header, directory and chains
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1D42000; a < 0x1D44000; a += 4)  // the table and the display-list buffer
            ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x357000; a < 0x358000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x1CC9000; a < 0x1CCA000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        const u32 h = 0x2B0000, sp = 0x3D8000;  // sp: the port's ctl block for obj_chain_build
        const s32 n = r.chance(0.2) ? s32(r.range(0x20, 0x24)) : s32(r.range(0, 6));
        ee.w32(h, u32(n));
        for (s32 i = 0; i < 0x24; i++) {
            const u32 blk = h + 0x400u + 0x1000u * u32(i);
            ee.w32(h + 8 * u32(i) + 4, blk - h);
            ee.w32(h + 8 * u32(i) + 8, r.chance(0.3) ? 0u : u32(r.range(1, 0x100)));
            ee.w32(blk + 0x50, u32(r.range(0, 0x40)) | 0x8000u);  // a one-record chain
        }
        ee.w32(0x357D38, r.chance(0.4) ? 9u : u32(r.range(0, 20)));  // flow_mode
        std::vector<u8> ram(0x1D44000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        const u32 orig_ret = u32(ee.call(0x002569C0, {Arg::ptr(h)}).v0.lo);
        std::vector<u8> port = ram;
        const u32 ours = fight::flow_build_1d42af0_table(port, h, sp);
        ctx.sample();
        ctx.expect_eq(orig_ret, ours, [&] { return "ret"; });
        const std::pair<u32, u32> win[] = {{0x2B0000, 0x2E0000},
                                           {0x1D42000, 0x1D44000},
                                           {0x357000, 0x358000},
                                           {0x1CC9000, 0x1CCA000}};
        for (auto [lo, hi] : win)
            for (u32 a = lo; a < hi; a += 4)
                ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
    }
}

DIFF_TEST(block_2c67f0_normalize, "fn_00200ED8 vs t4r::fight::block_2c67f0_normalize") {
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        auto flt = [&] {
            return r.chance(0.2) ? u32(r.range(0, 0xFFFFFFFF)) : u32(r.uniform(-100.0f, 100.0f));
        };
        for (u32 a = 0x310A00; a < 0x310B00; a += 4) ee.w32(a, flt());  // the source table
        for (u32 a = 0x2C6000; a < 0x2C7000; a += 4) ee.w32(a, flt());  // the two blocks + f20
        ee.w32(0x3553C0, r.chance(0.1) ? 0u : flt());
        std::vector<u8> ram(0x364000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        ee.call(0x00200ED8, {});
        std::vector<u8> port = ram;
        fight::block_2c67f0_normalize(port);
        ctx.sample();
        for (u32 a = 0x2C6000; a < 0x2C7000; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
        for (u32 a = 0x310A00; a < 0x310B00; a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
    }
}

DIFF_TEST(table_357bf8_sample, "fn_00259C88 vs t4r::fight::table_357bf8_sample") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        const u32 out = 0x360000, table = 0x361000, arrays = 0x362000;
        auto flt = [&] {
            return r.chance(0.15) ? u32(r.range(0, 0xFFFFFFFF))
                                  : u32(r.range(0x3D000000, 0x43000000));
        };
        // The low region is the keyframe_sample fallback source (bounded rows, as in
        // diff_keyframe); the high region is the table, records and out. The disc's own data
        // in between must stay intact: the row decoder jumps through the table at 0x32A120.
        for (u32 a = 0; a < 0x22000; a += 4) ee.w32(a, u32(r.range(0, 0xFFFFFFFF)));
        for (u32 a = 0x360000; a < 0x364000; a += 4) ee.w32(a, flt());
        const u32 ids[5] = {0x20000, 0x20100, 0x20200, 0x20300, 0x20400};
        for (u32 id : ids) {
            ee.w16(id + 0x116, u16(r.range(0x80, 0x280)));
            ee.w16(id + 0x118, u16(r.range(0x80, 0x280)));
        }
        for (u32 k = 0; k < 4; k++) ee.w32(arrays + 0x800 * k, u32(r.range(1, 4)));  // counts
        ee.w32(0x357464, u32(r.range(0, 4)));  // entry count
        ee.w32(0x357BF8, table);
        for (u32 i = 0; i < 4; i++) {
            ee.w32(table + 8 * i, ids[i]);
            ee.w32(table + 8 * i + 4, arrays + 0x800 * i);
        }
        ee.w32(0x3000 + 0x4C, u32(r.range(0, 9)));  // the keyframe_sample mode gate
        ee.w32(0x355AEC, 0x3727C5AC);               // 1e-5, as in diff_keyframe
        ee.w32(0x2DFBBC, r.chance(0.7) ? (r.chance(0.5) ? 0x2DFC44u : 0x2DFC84u)
                                       : u32(r.range(0, 0xFFFFFFFF)));
        ee.w32(0x355DC8, u32(r.uniform(0.0f, 1.0f)));
        const u32 id = r.chance(0.75) ? ids[r.range(0, 3)] : ids[4];
        const float f = r.chance(0.4) ? float(r.range(-3, 20)) : float(r.range(-30, 200)) / 16.0f;
        const u32 fbits = t4r::ee::from_host(f);
        std::vector<u8> ram(0x364000);
        ee.read_bytes(0, ram.data(), ram.size());  // BEFORE the call: everything is input
        ee.call(0x00259C88, {Arg::integer(id), Arg::ptr(out), Arg::ptr(0x3000), Arg::fbits(fbits)});
        std::vector<u8> port = ram;
        fight::table_357bf8_sample(port, id, out, 0x3000, fbits);
        ctx.sample();
        for (u32 a = 0x2D0000; a < ram.size(); a += 4)
            ctx.expect_eq(ee.r32(a), rd32(ByteSpan(port), a), [&] { return "word@" + hex32(a); });
    }
}

} // namespace t4r::diff
