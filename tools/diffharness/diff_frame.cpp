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

#include "fight/ai.h"
#include "fight/body.h"
#include "fight/conditions.h"
#include "fight/demo.h"
#include "fight/effects.h"
#include "fight/movement.h"
#include "fight/skeleton.h"
#include "fight/facing.h"
#include "fight/fighters.h"
#include "fight/frame.h"
#include "fight/headaim.h"
#include "fight/hitbox.h"
#include "fight/keyframe.h"
#include "fight/moveset.h"
#include "fight/opponent.h"
#include "fight/pickup.h"
#include "fight/reaction.h"
#include "fight/round.h"
#include "fight/stage.h"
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
                                 0x25BD38, 0x261460, 0x269CE8, 0x23BFF8, 0x23F100, 0x269180};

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

struct Leaf {
    u32 addr;
    void (*fn)(Ee&);
};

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

const Leaf kLeaves[] = {
    {0x25C028, [](Ee& e) { ret(e, fight::demo_active(R(e))); }},
    {0x215E60, [](Ee& e) { ret(e, fight::demo_bit(R(e), A(e, 0), s32(A(e, 1)))); }},
    {0x25C0F0, [](Ee& e) { ret(e, fight::demo_fighter(R(e), A(e, 0))); }},
    {0x1B4040, [](Ee& e) { fight::demo_hit_event(R(e)); }},
    {0x1B2B40, [](Ee& e) { fight::demo_throw_link(R(e), A(e, 0), A(e, 1)); }},
    {0x1A54A0, [](Ee& e) { fight::facing_update(R(e), A(e, 0), A(e, 1)); }},
    {0x1B4340, [](Ee& e) { fight::hitbox_build(R(e), A(e, 0)); }},
    {0x182CC8, [](Ee& e) { fight::keyframe_scale(R(e), A(e, 0), A(e, 1)); }},
    {0x1B9DF8, [](Ee& e) { ret(e, s32(fight::fighter_count(R(e)))); }},
    {0x1B9E08, [](Ee& e) { ret(e, s32(fight::fighter_at(R(e), A(e, 0)))); }},
    {0x25C0C0, [](Ee& e) { ret(e, s32(fight::fighter_list_base(R(e)))); }},
    {0x1B4C60, [](Ee& e) { ret(e, s32(fight::bone_group_match(R(e), A(e, 0), u16(A(e, 1))))); }},
    {0x1AF0F8, [](Ee& e) { retf(e, fight::height_correction(R(e), A(e, 0))); }},
    // 0x1A0360(fighter, i) reads the header at fighter+0x54 itself; the port takes the header.
    {0x1A0360, [](Ee& e) { ret(e, s32(fight::moveset_indirect(R(e), rd32(R(e), A(e, 0) + 0x54), A(e, 1)))); }},
    {0x1A0308, [](Ee& e) { ret(e, s32(fight::moveset_record_alt(R(e), A(e, 0), A(e, 1)))); }},
    {0x1A18C8, [](Ee& e) { fight::reaction_whiff(R(e), A(e, 0)); }},
    {0x1B2378, [](Ee& e) { fight::pose_ring_reset(R(e), A(e, 0)); }},
    {0x189D18, [](Ee& e) { retf(e, fight::stage_floor_height(R(e), A(e, 0))); }},
    {0x18A750, [](Ee& e) { retf(e, fight::stage_layer_min_height(R(e), A(e, 0), A(e, 1))); }},
    {0x18A228, [](Ee& e) { retf(e, fight::stage_layer_max_height(R(e), A(e, 0), A(e, 1))); }},
    {0x18AC68, [](Ee& e) { retf(e, fight::stage_object_height(R(e), A(e, 0), A(e, 1), A(e, 2))); }},
    {0x1873B8, [](Ee& e) {
         ret(e, s32(fight::body_bone_step(R(e), A(e, 0), A(e, 1), A(e, 2), A(e, 3), A(e, 4), A(e, 5), e.fpr[12])));
     }},
    {0x186D78, [](Ee& e) {
         fight::body_two_bone_ik(R(e), A(e, 0), A(e, 1), A(e, 2), A(e, 3), A(e, 4), e.fpr[12], e.fpr[13]);
     }},
    {0x1B9398, [](Ee& e) { fight::body_layer_clamp(R(e), A(e, 0), A(e, 1)); }},
    {0x1B7BB0, [](Ee& e) { ret(e, s32(fight::wall_segment_push(R(e), A(e, 0), A(e, 1), A(e, 2), A(e, 3)))); }},
    {0x1B8C88, [](Ee& e) { fight::body_apply_wall_push(R(e), A(e, 0), A(e, 1)); }},
    // 0x1AF168(f) with its outside calls run as the originals, nested at the original's depth.
    {0x1AF168, [](Ee& e) {
         s_movement_sp = e.g32(29) - 0xF0;
         fight::fighter_movement(R(e), A(e, 0), fight::MovementHooks{movement_outside});
     }},
    // 0x187808(f): the port takes the original's frame (its sp) for the vectors it passes by address.
    {0x187808, [](Ee& e) {
         s_skeleton_sp = e.g32(29) - 0x390;
         fight::body_collision(R(e), A(e, 0), s_skeleton_sp, fight::SkeletonHooks{skeleton_outside});
     }},
    // 0x18B5E8(f): the head and eye aim and the arm pose. The frame holds the track flag the
    // original carries in the stack between frames, so the port runs at the original's frame.
    // T4R_HEADAIM_DIFF=1 makes each call first run the original nested, then the port, and report
    // the RAM diff of that single call (debugging aid).
    {0x18B5E8, [](Ee& e) { headaim_leaf(e); }},
    {0x1952B0, [](Ee& e) {
         const u32 q = A(e, 1);
         if (rd32(R(e), q + 0x70) != 2)
             throw std::runtime_error("0x1952B0: query type other than 2");
         const u32 t[4] = {rd32(R(e), q + 0x30), rd32(R(e), q + 0x34), rd32(R(e), q + 0x38), rd32(R(e), q + 0x3C)};
         fight::scene_circle_query(R(e), A(e, 0), t, rd32(R(e), q + 0x40));
     }},
    // 0x1C3E60(context): the AI core, run once per frame per CPU fighter. The globals are set by
    // the original caller 0x1C3940; the core's own callees are all ported, and its two data-driven
    // pointer calls (prob slots AI+0xAC/0xB0, cancel slot AI+0xB4) run as the originals, nested.
    // T4R_AI_DIFF=1 makes each call first run the original nested, then the port, and report the
    // RAM diff of that single call (debugging aid).
    {0x1C3E60, [](Ee& e) { ai_leaf(e); }},
    {0x1AECD8, [](Ee& e) { ret(e, fight::turn_clamp(s32(A(e, 0)), s32(A(e, 1)))); }},
    {0x1AED10, [](Ee& e) { ret(e, fight::turn_overshoot(s32(A(e, 0)), s32(A(e, 1)), s32(A(e, 2)))); }},
    {0x1AED68, [](Ee& e) { ret(e, fight::track_back_angle(R(e), A(e, 0))); }},
    {0x1AEDD0, [](Ee& e) { ret(e, fight::turn_toward(s32(A(e, 0)), s32(A(e, 1)), s32(A(e, 2)))); }},
    {0x1AEE98, [](Ee& e) { ret(e, s32(fight::track_start(R(e), A(e, 0), A(e, 1)))); }},
    {0x1AEF40, [](Ee& e) { fight::track_step(R(e), A(e, 0), s32(A(e, 1)), s32(A(e, 2)), A(e, 3)); }},
    {0x1AF090, [](Ee& e) { fight::move_state_flag(R(e), A(e, 0)); }},
    {0x1BB5A8, [](Ee& e) { fight::round_health_percent(R(e)); }},
    {0x1BB5E8, [](Ee& e) { ret(e, s32(fight::round_result_code(R(e)))); }},
    {0x1BBC08, [](Ee& e) { ret(e, s32(fight::round_tie_break(R(e)))); }},
    {0x1BBE70, [](Ee& e) { fight::round_score(R(e), A(e, 0), A(e, 1)); }},
    {0x1BBB28, [](Ee& e) { fight::round_match_result(R(e), A(e, 0), A(e, 1)); }},
    {0x1973E8, [](Ee& e) { fight::round_carry_health(R(e), A(e, 0), A(e, 1)); }},
    {0x26ACA8, [](Ee& e) { fight::round_time_totals(R(e)); }},
    {0x1BE540, [](Ee& e) { ret(e, s32(fight::round_match_over(R(e), A(e, 0), A(e, 1)))); }},
    {0x1989C0, [](Ee& e) { ret(e, s32(fight::round_move_done(R(e), A(e, 0)))); }},
    {0x1BC808, [](Ee& e) { fight::round_state3(R(e), A(e, 0), A(e, 1)); }},
    {0x297988, [](Ee& e) { retf(e, sdk::cosf(e.fpr[12])); }},
    {0x297B30, [](Ee& e) { retf(e, sdk::sinf(e.fpr[12])); }},
    {0x297EA8, [](Ee& e) { retf(e, sdk::atan2f(e.fpr[12], e.fpr[13])); }},
    {0x29F110, [](Ee& e) { ret(e, s32(sdk::fptoui_sat(e.fpr[12]))); }},
};

std::set<u32> s_leaf_set; // empty: all

void install_leaves(Ee& ee) {
    for (const Leaf& l : kLeaves)
        if (s_leaf_set.empty() || s_leaf_set.count(l.addr))
        ee.hle(l.addr, [l](Ee& e) {
            if (s_leaf_hits)
                ++(*s_leaf_hits)[l.addr];
            l.fn(e);
        }, "frame_leaf");
}

u32 call_original(std::span<u8> ram, u32 from, u32 addr, const u32* args, u32 n) {
    u32 v;
    s_depth = depth(from);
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
    s_headaim_diff = std::getenv("T4R_HEADAIM_DIFF") != nullptr;
    Ee& ee = ctx.ee;
    s_ee = &ee;
    std::vector<u8> orig(kRam);
    std::map<u32, u32> seen;
    s_seen = &seen;
    u32 flow_min = ~0u, flow_max = 0;
    const char* nd = std::getenv("T4R_FRAME_DUMP"); // debugging aid: write the state before this frame
    const int dump_at = nd ? std::atoi(nd) : -1;
    for (int fr = 0; fr < frames; ++fr) {
        if (fr == dump_at)
            if (FILE* f = std::fopen("build/frame_state.bin", "wb")) {
                std::fwrite(state.data(), 1, kRam, f);
                std::fclose(f);
            }
        load(ee, state);
        if (s_watch)
            std::fprintf(stderr, "-- frame %d, original\n", fr);
        ee.watch = s_watch;
        ee.call(0x1DFE80, {Arg::integer(kCtx)}, 400'000'000);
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

} // namespace t4r::diff
