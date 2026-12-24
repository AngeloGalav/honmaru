// The rig floor frame, ported from docs/specs/rig_frame.md (0x193800). Every float step goes
// through the PS2 float model; the VU0 products are vec4.h's helpers.

#include "fight/rig_frame.h"

#include <initializer_list>
#include <iterator>

#include "base/ee_float.h"
#include "base/rounding.h"
#include "fight/dispatch.h"
#include "fight/frame.h"
#include "fight/real.h"
#include "fight/rig_builder.h"
#include "fight/vec4.h"
#include "platform/side.h"

namespace t4r::fight {

namespace {

using vec::V4;

constexpr u32 kOne = 0x3F800000u;
constexpr u32 kDemoMask = 0x00200000u; // lui $a0, 0x20: bit 21+s0 of the gate word
constexpr u32 kDemoGate = 0x215E60, kFlowAddr = 0x186C68, kBuilder = 0x18FD30, kPadActiveP2 = 0x197A48;
constexpr u32 kPointB = 0x2D1A80, kPointC = 0x2D1A90, kPointA = 0x2D1AA0;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

// The VU0 sum of squares of rig_frame.md §2 step 2: vmul.xyz, then vmulax.w/vmadday.w/vmaddz.w
// with $vf0 (w = 1) as the first operand; the sum lands in the w lane.
u32 len2(const V4& v) {
    const u32 x = ee::mul(v.v[0], v.v[0]), y = ee::mul(v.v[1], v.v[1]), z = ee::mul(v.v[2], v.v[2]);
    return ee::madd(ee::madd(ee::mul(kOne, x), kOne, y), kOne, z);
}

// vsub.xyz $fd, $vf0, $v: 0 − v per lane, keep w. Not a sign flip: 0 − 0 is +0, so a zero lane
// keeps its sign here where negating would set it.
V4 neg3(const V4& v) {
    return {{ee::sub(0, v.v[0]), ee::sub(0, v.v[1]), ee::sub(0, v.v[2]), v.v[3]}};
}

// vsub.w $fd, $fs, $fs: zero the w lane the way the original does — x − x, so a NaN w stays NaN.
u32 zero_w(u32 w) { return ee::sub(w, w); }

struct Cloth {
    u32 s1 = 0, s2 = 0, rig = 0, record = 0; // the place of the replay's sample
    bool build = false;
    RigGiven given;
};
void work(std::span<u8> ram, const Cloth& it) {
    const u32 s1 = it.s1;
    if (it.build) {
        rig_builder(ram, it.s2, it.given);
        ram[it.s2 + 1] = 0;
    }
    // The bone copy table (spec §4), a2 = u32 s1+0x14 on every path.
    u32 a2 = rd32(ram, s1 + 0x14);
    for (;;) {
        const s32 i0 = s16(rd16(ByteSpan(ram), a2));
        if (i0 < 0)
            break;
        const s32 i1 = s16(rd16(ByteSpan(ram), a2 + 2));
        if (i1 < 0)
            break;
        const s32 off = s32(rd32(ram, a2 + 4));
        if (off < 0)
            break;
        const u32 p = rd32(ram, s1 + 0x1C + 4 * u32(i0));
        const u32 src = rd32(ram, p + 0x18) + 0x60 * u32(i1);
        const u32 dst = s1 + u32(off);
        for (u32 k = 0; k < 3; k++)
            wr32(ram, dst + 4 * k, rd32(ram, src + 0x10 + 4 * k));
        for (u32 k = 0; k < 3; k++)
            wr32(ram, dst + 12 + 4 * k, rd32(ram, src + 4 * k));
        a2 += 8;
    }
}

struct Cloths {
    ClothRead later = nullptr;
    bool may = false, gathering = false, going = false, older = false; // older: the last frame's
    u32 n = 0;
    Cloth of[2];
    gs::MovingModel models[2];
    std::span<u8> ram;
};
T4R_THREAD_LOCAL Cloths s_cloths; // the game's thread's; the helper is handed a pointer to it

} // namespace

void cloth_later(ClothRead read) {
    if (s_cloths.later != read) // a helper may be reading it
        s_cloths.later = read;
}
bool cloth_going() { return s_cloths.going; }
void cloth_older() { s_cloths.older = s_cloths.going; }
void cloth_older_over() {
    if (!s_cloths.older)
        return;
    const bool may = s_cloths.may;
    cloth_over();
    s_cloths.may = may;
}
void cloth_may() { s_cloths.may = true; }
void cloth_gather(StepCall call) {
    s_cloths.gathering = s_cloths.may && !s_cloths.going && side().any() && call == hook_call_f && !exact_picture;
}
bool cloth_record(std::span<u8> ram, u32 fighter) {
    if (!s_cloths.gathering || !s_cloths.n || s_cloths.of[s_cloths.n - 1].rig != rd32(ram, fighter + 0xF08))
        return false;
    s_cloths.of[s_cloths.n - 1].record = flow_record_sample_next(ram, fighter);
    return true;
}
void cloth_start(std::span<u8> ram) {
    Cloths& all = s_cloths;
    all.gathering = false;
    if (!all.n)
        return;
    all.ram = ram;
    all.going = true;
    side().start(Side::kCloth, all.n, [&all](u32 k) {
        const ee::Chopping chopping;
        work(all.ram, all.of[k]);
        if (all.of[k].record)
            flow_record_sample_copy(all.ram, all.of[k].s2, all.of[k].record);
        const u32 cloth = 0x1CDFAF0 + 0xC0 * rd32(all.ram, all.of[k].rig + 0x174);
        if (all.models[k].mesh = nullptr; all.later && rd32(all.ram, cloth + 0x84) != 0)
            all.later(all.models[k], all.ram, rd32(all.ram, cloth + 0x98) & 0x1FFFFFFF);
    });
}
gs::MovingModel* cloth_model(u32 rig) {
    for (u32 k = 0; k < std::size(s_cloths.of); k++)
        if (s_cloths.of[k].rig == rig && s_cloths.models[k].mesh)
            return &s_cloths.models[k];
    return nullptr;
}
void cloth_done() {
    s_cloths.may = false;
    if (!s_cloths.later)
        cloth_over();
}
void cloth_over() {
    s_cloths.may = false;
    if (!s_cloths.going)
        return;
    side().over(Side::kCloth);
    s_cloths.going = s_cloths.older = false;
    s_cloths.n = 0;
}

bool rig_frame_step(std::span<u8> ram, u32 rig, u32 a1, u32 sp, StepCall call) {
    if (s_cloths.going) // the round's start comes here too
        cloth_over();
    const u32 s1 = rd32(ram, rig + 0x1BC);
    const u32 s0 = rd32(ram, rig + 0x174); // the side index
    if (s1 == 0)
        return true;
    if (s1 + 0x20 > ram.size())
        return false; // the original would trap on this pointer; decline instead
    const u32 s2 = rd32(ram, s1 + 0x1C);
    const u32 a2 = rd32(ram, s1 + 0x14);
    if (s2 + 0x40 > ram.size() || a2 + 8 > ram.size())
        return false;
    Out out{ram, call};
    if (out(kDemoGate, {kDemoMask, s0}) == 0 && ram[s2 + 1] == 0)
        return true;

    // The floor height into the +4 word of the three points, then the frame (spec §2).
    const u32 fl = out(kFlowAddr, {s0});
    const u32 floor = rd32(ram, fl + 0x4C);
    wr32(ram, kPointB + 4, floor);
    wr32(ram, kPointA + 4, floor);
    wr32(ram, kPointC + 4, floor);
    const V4 A = vec::load(ByteSpan(ram), kPointA & ~15u);
    const V4 B = vec::load(ByteSpan(ram), kPointB & ~15u);
    const V4 C = vec::load(ByteSpan(ram), kPointC & ~15u);
    V4 u = vec::sub4(A, B);
    V4 v = vec::sub4(C, B);
    const u32 qu = ee::rsqrt(kOne, len2(u));
    u.v[3] = zero_w(u.v[3]); // vsub.w
    V4 c = vec::cross_vu(v, u);
    // Bit 6 of the VU0 MAC flags is the sign of the last arithmetic's y, here the vopmsub's: a normal that points down is turned up.
    if (c.v[1] >> 31)
        c = neg3(c);
    v = c;
    const V4 e0 = vec::scale3(u, qu);
    const u32 qv = ee::rsqrt(kOne, len2(v));
    v.v[3] = zero_w(v.v[3]); // vsub.w
    const V4 e1 = vec::scale3(v, qv);
    const V4 e2 = vec::cross_vu(e1, neg3(e0));

    // The frame M at sp (masked quad stores, row 3's w set by an unmasked swc1), then its rigid
    // inverse at sp+0x40, built from the rows read back — the original's exact order.
    vec::store(ram, (sp + 0x30) & ~15u, B);
    vec::store(ram, (sp + 0x00) & ~15u, e0);
    wr32(ram, sp + 0x3C, kOne);
    vec::store(ram, (sp + 0x10) & ~15u, e1);
    vec::store(ram, (sp + 0x20) & ~15u, e2);
    vec::store_m(ram, (sp + 0x40) & ~15u, vec::rigid_inverse(vec::load_m(ByteSpan(ram), sp & ~15u)));

    // Hand the frame over and run the builder (spec §3).
    Cloth it{s1, s2, rig, 0, out(kPadActiveP2, {}) != 0 || ram[s2 + 1] != 0, {}};
    if (it.build) {
        wr32(ram, s2 + 0x34, sp);
        it.given = RigGiven::of(ram, s2, a1, vec::load_m(ByteSpan(ram), sp & ~15u), vec::load_m(ByteSpan(ram), (sp + 0x40) & ~15u));
    }
    if (s_cloths.gathering && s_cloths.n < std::size(s_cloths.of)) {
        s_cloths.of[s_cloths.n++] = it;
        return true;
    }
    if (it.build && (call != hook_call_f || !dispatch_unwatched())) { // a test's own calls, or a developer aid
        out(kBuilder, {s2, a1, kPointB});
        ram[s2 + 1] = 0;
        it.build = false;
    }
    work(ram, it);
    return true;
}

} // namespace t4r::fight
