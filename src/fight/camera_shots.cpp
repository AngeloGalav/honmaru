// The camera's special shots (J8.5), ported from docs/specs/camera_shots.md.

#include "fight/camera_shots.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "fight/vec4.h"
#include "sdk/trig.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kTable = 0x2CA540, kOne = 0x3F800000, kActs = 0x317D80;
constexpr u32 kSpread = kTable + 0x3C, kFar = kTable + 0x40; // the fighters' distance; the camera's

// A record of 0xE0 bytes.
enum Rec : u32 {
    kType = 0, kSub = 4, kTime = 8, kEnd = 0xC, kFollow = 0x10, kBank = 0x14, kFull = 0x18, kEnding = 0x1C, kCut = 0x20,
    kWait = 0x24, kFlags = 0x28, kLow = 0x2C, kWho = 0x30, kAct = 0x34, kHitA = 0x38, kHitB = 0x3C, kBase = 0x40,
    kTurn = 0x50, kEye = 0x60, kAt = 0x70, kFov = 0x80, kRoll = 0x84, kWeight = 0x88, kEye0 = 0x90, kAt0 = 0xA0,
    kFov0 = 0xB0, kRoll0 = 0xB4, kWeight0 = 0xB8, kOffset = 0xC0, kWeightEnd = 0xD0, kFovEnd = 0xD4, kHeld = 0xD8,
};

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F num(s32 v) { return ee::int_to_f(v); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
void quad(std::span<u8> ram, u32 to, u32 from) { vec::store(ram, to & ~15u, vec::load(ByteSpan(ram), from & ~15u)); }
u32 act(ByteSpan ram, u32 f) { return rd16(ram, f + 0x168); }
bool mirrored(ByteSpan ram, u32 f) { return ram[f + 0x19F] != 0; }
F lit(u32 bits) { return F::raw(bits); }
constexpr u32 k50 = 0x42480000, k60 = 0x42700000, k44 = 0x42300000, k200 = 0x43480000, k500 = 0x43FA0000,
              k600 = 0x44160000, k1000 = 0x447A0000, k2000 = 0x44FA0000, k4000 = 0x457A0000, k65536 = 0x47800000,
              k360 = 0x43B40000, kHalf = 0x3F000000, kMinus3 = 0xC0400000;

// The game's random number as 0..1.
F chance(const Out& out) { return num(s32(out(0x2A2538))) * lit(0x30000000); }

// A 16-bit turn's sine and cosine; every routine has its own copy of the same constant.
struct Turn {
    F s, c;
};
Turn turn_of(ByteSpan ram, u32 turn, u32 scale) {
    const u32 a = (num(s16(turn)) * real(ram, scale)).bits;
    return {F::raw(sdk::sinf(a)), F::raw(sdk::cosf(a))};
}

// (x, z) turned, onto the x and z at `at`.
void add_turned(std::span<u8> ram, u32 to, u32 at, F x, F z, const Turn& t) {
    const F bx = real(ram, at), bz = real(ram, at + 8);
    put(ram, to, bx + x * t.c - z * t.s);
    put(ram, to + 8, bz + x * t.s + z * t.c);
}

void remember(std::span<u8> ram, u32 rec) {
    quad(ram, rec + kEye0, rec + kEye);
    quad(ram, rec + kAt0, rec + kAt);
    wr32(ram, rec + kFov0, rd32(ram, rec + kFov));
}
void show(const Out& out, u32 rec, u32 roll = 0) {
    out(0x218888, {rec, rec + kEye, rec + kAt, roll}, {rd32(out.ram, rec + kFov), rd32(out.ram, rec + kWeight)});
}
// The shot eased from the frame before: `w` of the new one. The two ends land at sp and sp + 0x10.
u32 ease(const Out& out, u32 rec, u32 sp, u32 fov, u32 fov0, u32 w) {
    return out(0x21D9E0, {kTable, sp, sp + 0x10, rec + kEye, rec + kAt, rec + kEye0, rec + kAt0, 1}, {fov, fov0, w});
}
void ease_all(const Out& out, u32 rec, u32 sp, u32 w) {
    wr32(out.ram, rec + kFov, ease(out, rec, sp, rd32(out.ram, rec + kFov), rd32(out.ram, rec + kFov0), w));
    quad(out.ram, rec + kEye, sp);
    quad(out.ram, rec + kAt, sp + 0x10);
}
F ease_in(const Out& out, F t) { return F::raw(out(0x21CC70, {kTable}, {t.bits, 0, kOne})); }
F ease_out(const Out& out, F t) { return F::raw(out(0x21CC70, {kTable}, {t.bits, kOne, 0})); }

// The fighter the shot is about, and what makes it end early: a new act of theirs.
u32 subject(ByteSpan ram, u32 rec, u32 a, u32 b) {
    return word(ram, rec + kHitB) > 0 ? b : word(ram, rec + kHitA) > 0 ? a : 0;
}
void watch(const Out& out, u32 rec, u32 a, u32 b, u32 who) {
    const auto next = [&] {
        wr32(out.ram, rec + kEnding, 1);
        out(0x21F050, {kTable, a, b});
    };
    if (out(0x218580, {rec, a, b}) != 0) {
        if (who == 0)
            return;
        if (act(out.ram, who) != 2)
            next();
    }
    if (who != 0 && act(out.ram, who) != rd32(out.ram, rec + kAct) && act(out.ram, who) > 3)
        next();
}
bool both_settled(const Out& out, u32 a, u32 b) { return out(0x1C2C78, {a}) != 0 && out(0x1C2C78, {b}) != 0; }

// The base of a recorded shot: where f stands, and its facing.
void base_from(const Out& out, u32 rec, u32 f) {
    const std::span<u8> ram = out.ram;
    wr32(ram, rec + kBase, rd32(ram, f));
    put(ram, rec + kBase + 4, real(ram, f + 4) + F::raw(out(0x21D850, {kTable, f})));
    wr32(ram, rec + kBase + 8, rd32(ram, f + 8));
    wr32(ram, rec + kBase + 0xC, kOne);
    wr32(ram, rec + kTurn, (0x4000 - u32(half(ram, f + 0xE))) & 0xFFFF);
}

} // namespace

// ---- shared steps ----------------------------------------------------------------------------------------

void shot_show(std::span<u8> ram, StepCall call, u32 rec, u32 eye, u32 at, u32 roll, u32 fov, u32 weight, u32 sp) {
    const Out out{ram, call};
    out(0x2166E0, {sp + 0x20, 0});
    out(0x216738, {sp + 0x30, 0});
    const u32 now = out(0x216788, {0});
    const u32 mixed = out(0x21D9E0, {kTable, sp, sp + 0x10, eye, at, sp + 0x20, sp + 0x30, 1}, {fov, now, weight});
    wr32(ram, rec + kTime, rd32(ram, rec + kTime) + 1);
    out(0x2167A8, {sp, sp + 0x10, roll}, {mixed});
}

void shot_heights_clamp(std::span<u8> ram, StepCall call, u32 tbl, u32 eye, u32 at) {
    const Out out{ram, call};
    if (out(0x197A98) != 2) {
        out(0x21DDA8, {tbl, eye});
        return;
    }
    const F top = F::raw(out(0x21D2B8, {tbl, eye}));
    if (!(top == real(ram, 0x356C64)))
        for (u32 q : {eye, at})
            if (top - lit(k200) < real(ram, q + 4))
                put(ram, q + 4, top - lit(k200));
    const F low = F::raw(out(0x21D118, {tbl, eye}));
    if (!(low == real(ram, 0x356C68)))
        for (u32 q : {eye, at})
            if (real(ram, q + 4) < low + lit(k200))
                put(ram, q + 4, low + lit(k200));
}

void shot_height_clamp_top(std::span<u8> ram, StepCall call, u32 tbl, u32 eye, u32 top_bits) {
    const Out out{ram, call};
    const F ceiling = F::raw(out(0x21D2B8, {tbl, eye})), top = lit(top_bits);
    if (!(ceiling == real(ram, 0x356C6C)) && ceiling - lit(k200) < real(ram, eye + 4))
        put(ram, eye + 4, ceiling - lit(k200));
    if (top < real(ram, eye + 4))
        put(ram, eye + 4, top);
    const F low = F::raw(out(0x21D118, {tbl, eye}));
    if (!(low == real(ram, 0x356C70)) && real(ram, eye + 4) < low + lit(k200))
        put(ram, eye + 4, low + lit(k200));
}

u32 shot_line_turn(std::span<u8> ram, StepCall call, u32 tbl, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    out(0x21D770, {tbl, sp, a});
    out(0x21D770, {tbl, sp + 0x10, b});
    return out(0x21D9A0, {tbl}, {(real(ram, sp + 0x10) - real(ram, sp)).bits, (real(ram, sp + 0x18) - real(ram, sp + 8)).bits});
}

void shot_tick(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b) {
    static constexpr u32 kSteps[13] = {0,        0,        0x218A58, 0x219858, 0x21A190, 0x21AA88, 0x21AE20,
                                       0x21F858, 0x21B4B8, 0x21B4B8, 0x21C6F8, 0x21C7A8, 0x21C8F0};
    if (const u32 type = rd32(ram, rec); type < 13 && kSteps[type] != 0)
        Out{ram, call}(kSteps[type], {rec, a, b});
}

// ---- type 2: a recorded camera around the loser ----------------------------------------------------------

void shot_recorded(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    const u32 who = subject(ram, rec, a, b), other = who == 0 ? 0 : who == a ? b : a;
    const u32 eye = rec + kEye, at = rec + kAt, v = sp, sample = sp + 0x10, q0 = sp + 0x70, q1 = sp + 0x80;
    if (other != 0 && rd16(ram, other + 0x14C) != 0) { // stays with them while they are hit
        wr32(ram, rec + kBase, rd32(ram, other));
        wr32(ram, rec + kBase + 0xC, kOne);
        wr32(ram, rec + kBase + 8, rd32(ram, other + 8));
        wr32(ram, rec + kTurn, (0x4000 - u32(half(ram, other + 0xE))) & 0xFFFF);
    }
    out(0x1856B8, {sample, out(0x205F90), rd32(ram, rec + kSub)}, {num(word(ram, rec + kTime)).bits});
    const Turn t = turn_of(ram, rd32(ram, rec + kTurn), 0x3555DC);
    const u32 flags = rd32(ram, rec + kFlags);
    const auto place = [&](u32 to, u32 from) {
        out(0x1D4DB8, {v, from}, {0x40200000});
        const F x = real(ram, v), z = real(ram, v + 8);
        wr32(ram, to + 0xC, kOne);
        put(ram, to + 4, real(ram, rec + kBase + 4) + real(ram, v + 4));
        add_turned(ram, to, rec + kBase, (flags & 0x100) != 0 ? -x : x, (flags & 0x200) != 0 ? -z : z, t);
    };
    place(eye, sample);
    if ((flags & 0x80) != 0 && (flags & 0x40) == 0) {
        out(0x21E170, {kTable, at, eye, a, b, 0, 1});
    } else {
        place(at, sample + 0x10);
        if (other != 0 && act(ram, other) == 1) {
            out(0x21E170, {kTable, q0, eye, a, b, 0, 1});
            put(ram, at, (real(ram, at) + real(ram, q0)) * lit(kHalf));
            put(ram, at + 8, (real(ram, at + 8) + real(ram, q0 + 8)) * lit(kHalf));
        }
    }
    put(ram, rec + kFov, real(ram, sample + 0x20) * real(ram, 0x3555F0) * real(ram, 0x3555F4));
    put(ram, rec + kWeight, lit(kOne) - real(ram, sample + 0x30) * real(ram, 0x3555EC));
    const s32 time = word(ram, rec + kTime);
    if (time == 0 && who != 0 && half(ram, who + 0x14C) > 1) { // a shot from the camera's own side fades in
        const u32 e = sp + 0x90, c = sp + 0xA0;
        out(0x2166E0, {e, 0});
        out(0x216738, {c, 0});
        vec::sub4_to(ram, q0, at, eye);
        vec::sub4_to(ram, q1, c, e);
        vec::normalize3_to(ram, q0, q0);
        vec::normalize3_to(ram, q1, q1);
        if (F() < F::raw(out(0x1D4F78, {q0, q1})))
            wr32(ram, rec + kCut, 1);
    }
    if (time < 60 && rd32(ram, rec + kCut) != 0)
        put(ram, rec + kWeight, real(ram, rec + kWeight) * (num(time) / lit(k60)));
    if (rd32(ram, rec + kEnding) != 0) {
        vec::add4_to(ram, eye, rec + kOffset, rec + kEye0);
        quad(ram, at, rec + kAt0);
        wr32(ram, rec + kFov, rd32(ram, rec + kFovEnd));
        put(ram, rec + kWeight, real(ram, rec + kWeightEnd) * (lit(kOne) - num(word(ram, rec + kEnding)) / lit(k60)));
    }
    out(0x21DE60, {kTable, eye, at});
    // A weight that jumps from nothing to all, or back, is a cut.
    const auto jumps = [&](u32 k) {
        const F w = real(ram, rec + kWeight), w0 = real(ram, rec + kWeight0);
        return (real(ram, k) < w && w0 < real(ram, k + 4)) || (w < real(ram, k + 8) && real(ram, k) < w0);
    };
    if (jumps(0x3555F8))
        out(0x216FA0);
    else if (rd32(ram, rec + kTime) != 0)
        ease_all(out, rec, q0, rd32(ram, 0x355604));
    if (rd32(ram, rec + kEnding) == 0) {
        vec::sub4_to(ram, rec + kOffset, eye, rd32(ram, rec + kTime) != 0 || jumps(0x355608) ? eye : rec + kEye0);
        wr32(ram, rec + kFovEnd, rd32(ram, rec + kFov));
        wr32(ram, rec + kWeightEnd, rd32(ram, rec + kWeight));
    }
    remember(ram, rec);
    wr32(ram, rec + kWeight0, rd32(ram, rec + kWeight));
    wr32(ram, rec + kFull, real(ram, 0x355614) < real(ram, rec + kWeight));
    show(out, rec);
    if (const u32 ending = rd32(ram, rec + kEnding); ending != 0) {
        wr32(ram, rec + kEnding, ending + 1);
        if (s32(ending + 1) > 60)
            wr32(ram, rec, 0);
        return;
    }
    if (word(ram, rec + kTime) >= word(ram, rec + kEnd))
        wr32(ram, rec, 0);
    if (out(0x218518, {rec, a, b}) != 0)
        wr32(ram, rec + kEnding, 1);
    watch(out, rec, a, b, who);
}

void shot_recorded_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 p, u32 q) {
    const Out out{ram, call};
    out(0x2186E8, {rec});
    base_from(out, rec, b);
    wr32(ram, rec + kSub, p);
    wr32(ram, rec, 2);
    wr32(ram, rec + kEnd, out(0x185650, {out(0x205F90), p}));
    wr32(ram, rec + kFlags, q);
    wr32(ram, rec + kFull, 0);
    wr32(ram, rec + kAct, act(ram, a));
    out(0x2184E8, {rec, a, b});
}

// ---- type 3: from the side -------------------------------------------------------------------------------

void shot_side(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    u32 who = subject(ram, rec, a, b), other = who == 0 ? 0 : who == a ? b : a;
    const u32 eye = rec + kEye, at = rec + kAt;
    if (word(ram, rec + kWait) < 0x10) { // waits, then picks its place
        wr32(ram, rec + kWait, rd32(ram, rec + kWait) + 1);
        if (act(ram, a) == 0 && act(ram, b) == 0 && rd16(ram, a + 0x14C) == 0 && rd16(ram, b + 0x14C) == 0 && both_settled(out, a, b))
            wr32(ram, rec + kWait, 0x10);
        if (out(0x218518, {rec, a, b}) != 0)
            wr32(ram, rec, 0);
        if (rd32(ram, rec + kWait) != 0x10)
            return;
        if (who == 0) {
            who = rd32(ram, rec + kWho);
            other = rd32(ram, who + 0x64);
        }
        out(0x219270, {rec, who, other, rd32(ram, rec + kSub)});
        if (rd32(ram, rec + kWait) == 0x10 && rd32(ram, rec + kCut) != 0)
            out(0x216FA0);
        return;
    }
    const F t = num(word(ram, rec + kTime)), in = lit(0x42340000);
    const u32 ending = rd32(ram, rec + kEnding);
    put(ram, rec + kWeight, t < in && rd32(ram, rec + kCut) == 0 ? ease_in(out, t / in) : lit(kOne));
    if (ending != 0) {
        const F fade = ease_out(out, num(s32(ending)) / lit(k50));
        put(ram, rec + kWeight, t < in ? real(ram, rec + kWeight) * fade : fade);
        wr32(ram, rec + kEnding, ending + 1);
        if (s32(ending + 1) >= 50) {
            if (rd16(ram, a + 0x14C) == 0 && rd16(ram, b + 0x14C) == 0)
                wr32(ram, rec, 0);
            wr32(ram, rec + kWeight, 0);
        }
    }
    if (rd32(ram, rec + kTime) == 0)
        out(0x21E280, {kTable, at, a, b, 0, 0});
    else
        out(0x21E170, {kTable, at, rec + kEye0, a, b, 0, 1});
    wr32(ram, rec + kFov, rd32(ram, rec + kFov0));
    const u32 far = out(0x21E310, {kTable, rec + kEye0, at, a, b}, {rd32(ram, rec + kFov)});
    vec::sub4_to(ram, sp, rec + kEye0, rec + kAt0); // the same height over the target, on the same line
    const F up = real(ram, sp + 4);
    wr32(ram, sp + 4, 0);
    vec::normalize3_to(ram, sp, sp);
    out(0x1D4DB8, {sp, sp}, {far});
    put(ram, eye, real(ram, at) + real(ram, sp));
    put(ram, eye + 4, real(ram, at + 4) + up);
    put(ram, eye + 8, real(ram, at + 8) + real(ram, sp + 8));
    out(0x21DE60, {kTable, eye, at});
    if (rd32(ram, rec + kTime) != 0) {
        const F now = F::raw(out(0x21CA58, {kTable, eye, at})), old = F::raw(out(0x21CA58, {kTable, rec + kEye0, rec + kAt0}));
        ease_all(out, rec, sp, rd32(ram, old < now ? 0x355638 : 0x355634));
    }
    remember(ram, rec);
    wr32(ram, rec + kFull, real(ram, 0x35563C) < real(ram, rec + kWeight));
    show(out, rec);
    if (rd32(ram, rec + kEnding) != 0)
        return;
    const auto busy = [&] {
        if (who != 0 && rd16(ram, who + 0x14C) == 0)
            return false;
        const u32 doing = act(ram, who);
        return (doing > 3 || doing == 1 || doing == 2) && (!both_settled(out, a, b) || who == 0 || act(ram, who) == 0x4E);
    };
    if (!busy() && lit(k600) < real(ram, kSpread))
        wr32(ram, rec + kEnding, 1);
    watch(out, rec, a, b, who);
}

void shot_side_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 p, u32 q) {
    const Out out{ram, call};
    out(0x2186E8, {rec});
    wr32(ram, rec + kSub, p);
    wr32(ram, rec, 3);
    wr32(ram, rec + kFlags, q);
    wr32(ram, rec + kWho, a);
    wr32(ram, rec + kAct, act(ram, a));
    out(0x2184E8, {rec, a, b});
    if ((rd32(ram, rec + kFlags) & 4) != 0)
        wr32(ram, rec + kWait, 0xF);
}

void shot_side_place(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    const u32 eye = rec + kEye, at = rec + kAt;
    wr32(ram, rec + kTurn, out(0x21E5C0, {kTable, a, b}));
    const s32 sub = word(ram, rec + kSub);
    wr32(ram, rec + kCut, sub >= 15);
    const u32 how = rd32(ram, 0x317B28 + u32(sub % 15) * 4), side = how >> 4 & 0xF;
    const bool close = (rd32(ram, rec + kFlags) & 8) != 0;
    const F fov = chance(out) * lit(kMinus3) + lit(k44);
    put(ram, rec + kFov, close ? fov + lit(0x40A00000) : fov);
    out(0x21E280, {kTable, at, a, b, 0, 1});
    const F spread = chance(out) * lit(close ? 0x41200000 : 0x42280000) + lit(close ? 0x41A00000 : 0x41E00000);
    const bool odd = (ee::to_int(spread) & 1) != 0;
    if (side < 3) {
        constexpr u32 k90 = 0x42B40000, k180 = 0x43340000, k270 = 0x43870000;
        F deg;
        if (!mirrored(ram, a))
            deg = side == 0 ? lit(k90) - spread : side == 2 ? spread + lit(k270) : odd ? spread : -spread;
        else
            deg = side == 0 ? spread + lit(k90) : side == 2 ? lit(k270) - spread : odd ? spread + lit(k180) : lit(k180) - spread;
        wr32(ram, rec + kTurn, rd32(ram, rec + kTurn) + u32(ee::to_int((deg * lit(k65536) / lit(k360)).bits)));
    }
    const Turn t = turn_of(ram, rd32(ram, rec + kTurn), 0x355618);
    wr32(ram, eye + 0xC, kOne);
    put(ram, eye, real(ram, at) + t.s * real(ram, 0x355620));
    wr32(ram, eye + 4, rd32(ram, at + 4));
    put(ram, eye + 8, real(ram, at + 8) + t.c * real(ram, 0x35562C));
    F up;
    switch (how & 0xF) {
    case 0: up = chance(out) * lit(0x43C80000) + lit(0xC3480000); break;  // 400, -200
    case 2: up = F() - (chance(out) * lit(k1000) - lit(0xC3FA0000)); break; // -500
    case 3: up = F() - (chance(out) * lit(0x43960000) - lit(0xC3480000)); break;
    case 4: up = chance(out) * lit(0x44E10000) + lit(k1000); break;       // 1800
    case 5: up = chance(out) * lit(0x44480000) + lit(k200); break;        // 800
    default: break;
    }
    put(ram, eye + 4, real(ram, eye + 4) + up);
    out(0x21DE60, {kTable, eye, at});
    if (rd32(ram, rec + kCut) != 0) { // no cut to nearly the same picture
        const u32 e = sp, c = sp + 0x10, was = sp + 0x20, now = sp + 0x30;
        out(0x2166E0, {e, 0});
        out(0x216738, {c, 0});
        vec::sub4_to(ram, was, e, c);
        vec::sub4_to(ram, now, eye, at);
        vec::normalize3_to(ram, was, was);
        vec::normalize3_to(ram, now, now);
        if (real(ram, 0x355630) < F::raw(out(0x1D4F78, {was, now})) || half(ram, a + 0x14C) > 1)
            wr32(ram, rec + kCut, 0);
    }
    remember(ram, rec);
}

// ---- type 4: nearer, along the camera's own line ---------------------------------------------------------

void shot_approach(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    const u32 sub = rd32(ram, rec + kSub), eye = rec + kEye, at = rec + kAt, ending = rd32(ram, rec + kEnding);
    const u32 who = subject(ram, rec, a, b);
    const F t = num(word(ram, rec + kTime)), in = real(ram, 0x318430 + 4 * sub), away = real(ram, 0x318450 + 4 * sub);
    const bool opening = t < in;
    put(ram, rec + kWeight, opening && rd32(ram, rec + kCut) == 0 ? ease_in(out, t / in) : lit(kOne));
    if (ending != 0) {
        const F fade = ease_out(out, num(s32(ending)) / away);
        put(ram, rec + kWeight, opening ? real(ram, rec + kWeight) * fade : fade);
        if (opening || sub < 7) {
            wr32(ram, rec + kEnding, ending + 1);
            if (away <= num(s32(ending + 1))) {
                if (sub >= 2 || (rd16(ram, a + 0x14C) == 0 && rd16(ram, b + 0x14C) == 0))
                    wr32(ram, rec, 0);
                if (sub < 2)
                    wr32(ram, rec + kWeight, 0);
            }
        }
    }
    const u32 v = sp, e = sp + 0x10, c = sp + 0x20;
    out(0x216738, {at, 0});
    wr32(ram, rec + kFov, rd32(ram, rec + kFov0));
    out(0x2166E0, {e, 0});
    out(0x216738, {c, 0});
    const u32 far = sub == 1 ? out(0x21E310, {kTable, e, c, a, b}, {k50}) : out(0x21CA58, {kTable, e, c});
    vec::sub4_to(ram, v, rec + kEye0, rec + kAt0);
    vec::normalize3_to(ram, v, v);
    out(0x1D4DB8, {v, v}, {far});
    for (u32 k = 0; k < 3; k++)
        put(ram, eye + 4 * k, real(ram, at + 4 * k) + real(ram, v + 4 * k));
    out(0x21DE60, {kTable, eye, at});
    if (rd32(ram, rec + kTime) != 0)
        ease_all(out, rec, sp, rd32(ram, 0x355670));
    remember(ram, rec);
    wr32(ram, rec + kFull, real(ram, 0x355674) < real(ram, rec + kWeight));
    show(out, rec);

    const F spread = real(ram, kSpread), far0 = real(ram, kFar);
    if (const u32 now = rd32(ram, rec + kEnding); now != 0) { // back in, when the reason is there again
        bool again = false;
        if (rd16(ram, a + 0x14C) != 0 || rd16(ram, b + 0x14C) != 0)
            again = sub == 0 && spread < lit(k600);
        else if (sub == 3)
            again = spread < lit(0x43C80000);
        else if (sub == 4)
            again = spread < lit(k500);
        else if (sub == 5)
            again = lit(k2000) < far0;
        if (again)
            wr32(ram, rec + kEnding, now - 2);
        return;
    }
    const auto end = [&](bool when) {
        if (when)
            wr32(ram, rec + kEnding, 1);
    };
    const u32 act_a = act(ram, a), act_b = act(ram, b);
    switch (sub) {
    case 0:
    case 1:
        if (sub == 0) {
            if (!both_settled(out, a, b)) {
                end(true);
                out(0x21F050, {kTable, a, b});
                return;
            }
            end(word(ram, rec + kTime) > 0x19 && lit(k600) < spread);
        } else {
            end(both_settled(out, a, b) && lit(k600) < spread);
        }
        watch(out, rec, a, b, who);
        end(out(0x218518, {rec, a, b}) != 0);
        break;
    case 2: end(act_a - 0xE >= 7 && act_b - 0xE >= 7); break;
    case 3: end(lit(0x43C80000) < spread); break;
    case 4: end(lit(k500) < spread); break;
    case 5: end(far0 < lit(k2000)); break;
    case 6: end(act_a - 10 > 3 && act_b - 10 > 3 && act_a != 1 && act_b != 1); break;
    default: end(true); break;
    }
}

void shot_approach_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 p) {
    const Out out{ram, call};
    out(0x2186E8, {rec});
    wr32(ram, rec + kSub, p);
    wr32(ram, rec, 4);
    wr32(ram, rec + kAct, act(ram, a));
    out(0x2184E8, {rec, a, b});
    const auto lens = [&] { return chance(out) * lit(kMinus3) + lit(k44); };
    F fov;
    if (p != 6) {
        out(0x2166E0, {rec + kEye0, 0});
        out(0x216738, {rec + kAt0, 0});
        fov = F::raw(out(0x216788, {0}));
    } else { // a fixed corner of the fighter who fell
        F angle;
        if (const u32 k = rd32(ram, rec + kAct) - 10; k < 4)
            angle = -(num(half(ram, a + 0xE)) * real(ram, 0x355640 + 8 * k) * lit(0x38000000)) + real(ram, 0x355644 + 8 * k);
        const F r = chance(out), twelve = lit(0x41400000);
        angle = angle + (mirrored(ram, a) ? -r * real(ram, 0x355660) / twelve - real(ram, 0x355664)
                                          : r * real(ram, 0x355668) / twelve + real(ram, 0x35566C));
        out(0x216738, {rec + kAt0, 0});
        quad(ram, rec + kEye0, rec + kAt0);
        const F far = lit(k1000), c = F::raw(sdk::cosf(angle.bits)) * far, s = F::raw(sdk::sinf(angle.bits)) * far;
        put(ram, rec + kEye0, real(ram, rec + kEye0) + (c - s));
        put(ram, rec + kEye0 + 4, real(ram, rec + kEye0 + 4) + chance(out) * lit(k500));
        put(ram, rec + kEye0 + 8, real(ram, rec + kEye0 + 8) + (s + c));
        fov = lens();
    }
    put(ram, rec + kFov0, fov);
    if (rd32(ram, rec + kSub) == 0)
        wr32(ram, rec + kCut, 1);
    if (rd32(ram, rec + kSub) == 1)
        put(ram, rec + kFov0, lens());
}

// ---- type 5: the wall hit --------------------------------------------------------------------------------

void shot_wall(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b) {
    const Out out{ram, call};
    const u32 want = rd32(ram, rec + kAct), eye = rec + kEye, at = rec + kAt;
    const u32 who = act(ram, a) == want ? a : b, other = who == a ? b : a;
    const s32 time = word(ram, rec + kTime), end = word(ram, rec + kEnd);
    if (end < time && act(ram, a) != want && act(ram, b) != want)
        wr32(ram, rec, 0);
    if (time < 2)
        wr32(ram, rec + kFollow, ram[who + 0x174] != 0 && ram[who + 0x173] == 0 && ram[other + 0x173] != 0 && ram[other + 0x175] == 0);
    const bool on = rd32(ram, rec + kFollow) != 0;
    if (time == 2 && on)
        out(0x216FA0);
    if (time < 3 || time >= end || !on) {
        wr32(ram, rec + kTime, u32(time + 1));
        return;
    }
    if (time == 3) {
        out(0x2166E0, {eye, 0});
        out(0x216738, {at, 0});
        wr32(ram, rec + kTurn, out(0x21E5C0, {kTable, who, other}));
        const s32 way = ee::to_int(chance(out) * lit(0x40800000));
        u32 by = 0;
        if (mirrored(ram, who))
            by = way == 0 ? 0xAAAA : way == 1 ? 0x5555 : 0x8000;
        else
            by = way == 0 ? 0x2AAA : way == 1 ? u32(-0x2AAA) : 0;
        wr32(ram, rec + kTurn, rd32(ram, rec + kTurn) + by);
        const Turn t = turn_of(ram, rd32(ram, rec + kTurn), 0x355678);
        wr32(ram, rec + kWeight, kOne);
        put(ram, eye, real(ram, at) + t.s * lit(k4000));
        wr32(ram, rec + kFov, 0x420C0000);
        put(ram, eye + 8, real(ram, at + 8) + t.c * lit(k4000));
        wr32(ram, eye + 0xC, kOne);
    } else if (time == end - 1) {
        out(0x216FA0);
    }
    show(out, rec); // counts the frame
}

void shot_wall_start(std::span<u8> ram, StepCall call, u32 rec, u32 what) {
    Out{ram, call}(0x2186E8, {rec});
    wr32(ram, rec, 5);
    if (what >= 4 && what <= 9) {
        static constexpr u8 kEnds[6] = {0xD, 0x12, 0x17, 0xD, 0x12, 0x17};
        wr32(ram, rec + kEnd, kEnds[what - 4]);
    }
    wr32(ram, rec + kAct, what);
}

// ---- type 6: the stage's own side ------------------------------------------------------------------------

void shot_stage_side(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    const u32 eye = rec + kEye, at = rec + kAt;
    const u32 who = half(ram, a + 0x90) == 1 ? a : half(ram, b + 0x90) == 1 ? b : 0, other = who == a ? b : a;
    if (who == 0) {
        out(0x21E280, {kTable, at, a, b, 1, 0});
        out(0x21E170, {kTable, at, eye, a, b, 1, 0});
        quad(ram, eye, at);
        put(ram, eye, real(ram, eye) + F::raw(sdk::sinf(k60)) * lit(k4000));
        put(ram, eye + 4, real(ram, eye + 4) + lit(k2000));
        put(ram, eye + 8, real(ram, eye + 8) + F::raw(sdk::cosf(k60)) * lit(k4000));
    } else {
        out(0x21D770, {kTable, eye, who});
        const F x0 = real(ram, 0x317BD0), z = real(ram, 0x317BD8);
        const u32 side = rd32(ram, kTable + 0x44 + 4 * out(0x197A98));
        const Turn t = turn_of(ram, side, 0x355688);
        const F x = (side & 1) != 0 ? -x0 : x0;
        put(ram, eye + 8, real(ram, eye + 8) + (x * t.s + z * t.c));
        put(ram, eye, real(ram, eye) + (x * t.c - z * t.s));
        if (rd32(ram, rec + kLow) == 0) {
            out(0x21D528, {kTable, sp, other, 0});
            const F h = real(ram, sp + 4) - F::raw(out(0x21D850, {kTable, other}));
            const F d = real(ram, kSpread), near = real(ram, 0x355698), y = real(ram, eye + 4);
            if (d < near)
                put(ram, eye + 4, y + (h * real(ram, 0x35569C) + real(ram, 0x3556A0)));
            else if (d <= real(ram, 0x3556A4))
                put(ram, eye + 4, y + (h * real(ram, 0x3556A8) + real(ram, 0x3556AC)) * (lit(kOne) - (d - near) / near));
        }
    }
    if (rd32(ram, rec + kTime) == 0)
        out(0x21E280, {kTable, at, a, b, 1, 0});
    out(0x21E170, {kTable, at, eye, a, b, 1, 0});
    wr32(ram, rec + kFov, k50);
    if (const F d = real(ram, kSpread); real(ram, 0x3556B0) < d)
        put(ram, rec + kFov, (d - real(ram, 0x3556B0)) * real(ram, 0x3556B4) + lit(k50));
    const u32 far = out(0x21E310, {kTable, eye, at, a, b}, {rd32(ram, rec + kFov)});
    vec::sub4_to(ram, sp, eye, at);
    vec::normalize3_to(ram, sp, sp);
    out(0x1D4DB8, {sp, sp}, {far});
    vec::add4_to(ram, eye, at, sp);
    wr32(ram, rec + kFov, 0x42140000);
    wr32(ram, rec + kWeight, kOne);
    out(0x21DDA8, {kTable, eye});
    if (rd32(ram, rec + kTime) != 0) {
        ease(out, rec, sp, 0, 0, rd32(ram, 0x3556B8));
        quad(ram, eye, sp);
        ease(out, rec, sp, 0, 0, rd32(ram, 0x3556BC));
        quad(ram, at, sp + 0x10);
    }
    show(out, rec);
    remember(ram, rec);
}

void shot_stage_side_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b) {
    const Out out{ram, call};
    out(0x2186E8, {rec});
    wr32(ram, rec, 6);
    out(0x216FA0);
    if (out(0x21CFB0, {kTable, a, b}) != 0 || out(0x21CFD8, {kTable, a, b}) != 0)
        wr32(ram, rec + kLow, 1);
}

// ---- type 7: along a curve, for the entrances and the end of a round -------------------------------------

void shot_curve(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    const u32 sub = rd32(ram, rec + kSub), eye = rec + kEye, at = rec + kAt, q = rec + kBase;
    out(0x21D6C8, {kTable, a});
    out(0x21D6C8, {kTable, b});
    const auto length = [&](u32 f, u32 by, u32 of) {
        return u32(ee::to_int((num(ram[rd32(ram, f + 0xC0) + 0x1C]) * lit(by) / lit(of)).bits));
    };
    constexpr u32 k150 = 0x43160000, k250 = 0x437A0000, k300 = 0x43960000;
    u32 path = 0, centre = 0, base = 0; // the points; who is looked at; who it is placed by
    switch (sub) {
    case 0:
    case 1:
    case 2:
        path = 0x319F48 + 0x40 * sub;
        base = b;
        wr32(ram, rec + kEnd, 60);
        break;
    case 3:
    case 4:
        path = 0x31A088;
        centre = base = sub == 3 ? a : b;
        wr32(ram, rec + kEnd, length(centre, k250, k150));
        break;
    case 5:
        path = half(ram, a + 0x90) == 1 ? 0x31A048 : 0x31A008;
        centre = base = half(ram, a + 0x90) == 1 ? b : half(ram, b + 0x90) == 1 ? a : 0;
        wr32(ram, rec + kEnd, centre != 0 ? length(centre, k200, k150) : 200);
        break;
    case 6: {
        path = 0x31A088;
        const u32 f = half(ram, a + 0x90) == 1 ? a : half(ram, b + 0x90) == 1 ? b : ram[a + 0x19B] != 0 ? a : ram[b + 0x19B] != 0 ? b : 0;
        centre = base = f != 0 ? f : a;
        wr32(ram, rec + kEnd, f != 0 ? length(f, k300, k250) : 300);
        break;
    }
    case 0x11:
        wr32(ram, rec + kHeld, 1);
        path = ram[0x2A8C21] == 0 ? 0x31A088 : 0x31A0C8;
        centre = base = ram[0x2A8C21] == 0 ? a : b;
        wr32(ram, rec + kEnd, 60);
        break;
    default:
        if (sub >= 7 && sub <= 0x10) {
            path = sub == 9 || sub == 0xA || sub >= 0xF ? 0x31A148 : 0x31A108;
            centre = base = ram[a + 0x19B] != 0 ? a : ram[b + 0x19B] != 0 ? b : ram[0x2A8C24] == 2 ? a : b;
            wr32(ram, rec + kEnd, 1500);
        }
        break;
    }
    const bool on_move = sub == 3 || sub == 4 || sub == 6, close_up = sub == 8 || (sub >= 0xB && sub <= 0xE);
    const auto progress = [&] { return (num(word(ram, rec + kTime)) / num(word(ram, rec + kEnd))).bits; };
    const u32 points = sp, weights = sp + 0x30;
    out(0x21CCD0, {kTable, weights}, {progress()});
    for (u32 axis = 0; axis < 3; axis++) {
        for (u32 k = 0; k < 10; k++)
            put(ram, points + 4 * k, num(half(ram, path + 6 * k + 2 * axis)));
        wr32(ram, eye + 4 * axis, out(0x21CDA8, {kTable, points, weights}));
    }
    if (rd32(ram, rec + kTime) == 0 && base != 0)
        wr32(ram, rec + kTurn, u32(ee::to_int((real(ram, base + 0x20) * lit(k65536) / real(ram, 0x35578C)).bits)));
    if (centre == 0) {
        out(0x21E280, {kTable, q, a, b, 1, 1});
    } else {
        out(0x21D770, {kTable, q, centre});
        if (on_move)
            put(ram, q + 4, real(ram, q + 4) + lit(k300));
    }
    if (sub == 5) {
        out(0x21E280, {kTable, sp, a, b, 1, 1});
        wr32(ram, q + 4, rd32(ram, sp + 4));
    }
    quad(ram, at, q);
    const auto ground = [&](u32 f) { return F::raw(out(0x21D850, {kTable, f})); };
    if (sub == 7) {
        const F h = ground(centre), head = h + lit(0x44720000); // 968
        out(0x21D770, {kTable, sp, centre});
        const F y = real(ram, sp + 4) < head ? head : real(ram, sp + 4);
        put(ram, q + 4, (y + lit(k1000) + h) * lit(kHalf));
    }
    const u32 turn = 0x8000 - rd32(ram, rec + kTurn);
    const Turn t = base == 0 ? Turn{lit(kOne), F()} : turn_of(ram, turn, 0x355790);
    const F x = real(ram, eye), y = real(ram, eye + 4), z = real(ram, eye + 8);
    const auto base_height = [&] {
        return base != 0 ? ground(base) : (real(ram, kTable + 0x30) + real(ram, kTable + 0x34)) * lit(kHalf);
    };
    put(ram, eye, real(ram, q) + (x * t.c - z * t.s));
    put(ram, eye + 4, y + lit(k500) + base_height());
    wr32(ram, eye + 0xC, kOne);
    put(ram, eye + 8, real(ram, q + 8) + (x * t.s + z * t.c));
    if (base != 0 && on_move)
        put(ram, eye + 4, real(ram, eye + 4) + (real(ram, q + 4) - lit(k500) - lit(0x43C80000) - ground(base)));
    if (sub == 5 || sub == 7)
        put(ram, eye + 4, real(ram, eye + 4) + (real(ram, q + 4) - lit(k500) - base_height()));
    wr32(ram, rec + kFov, k50);
    wr32(ram, rec + kWeight, sub < 3 ? out(0x21CBC8, {kTable}, {progress(), kOne, 0}) : kOne);
    if (!(sub == 1 && out(0x197A98) != 10) && !(sub == 0 && out(0x197A98) == 6)) {
        if (base != 0 && sub == 7)
            out(0x21DF70, {kTable, eye}, {(ground(base) + real(ram, 0x3557A0)).bits});
        else
            out(0x21DDA8, {kTable, eye});
    }
    if (rd32(ram, rec + kTime) != 0) {
        ease(out, rec, sp, 0, 0, rd32(ram, 0x3557A4));
        quad(ram, eye, sp);
        quad(ram, at, sp + 0x10);
    }
    if (sub == 9 || sub == 0xA || sub == 0xF || sub == 0x10)
        put(ram, at + 4, real(ram, eye + 4) + lit(k1000));
    if (close_up && word(ram, rec + kTime) > 0) { // stays where it began
        quad(ram, eye, rec + kEye0);
        quad(ram, at, rec + kAt0);
        wr32(ram, rec + kFov, rd32(ram, rec + kFov0));
    }
    remember(ram, rec);
    if (close_up) {
        const u32 p = 0x319BA8 + 0x18 * (sub == 8 ? 0 : sub - 0xA);
        const Turn c = turn_of(ram, turn, 0x3557A8);
        for (u32 k = 0; k < 2; k++) {
            const u32 to = eye + 0x10 * k, by = p + 0xC * k;
            const F bx = real(ram, by), bz = real(ram, by + 8);
            put(ram, to, real(ram, to) + (bx * c.c - bz * c.s));
            put(ram, to + 4, real(ram, to + 4) + real(ram, by + 4));
            put(ram, to + 8, real(ram, to + 8) + (bx * c.s + bz * c.c));
        }
    }
    show(out, rec);
    if (word(ram, rec + kTime) >= word(ram, rec + kEnd)) {
        if (sub < 3 || sub == 0x11)
            wr32(ram, rec, 0);
        else
            wr32(ram, rec + kTime, rd32(ram, rec + kEnd));
    }
}

void shot_curve_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 why) {
    const Out out{ram, call};
    constexpr u32 kNext = 0x356CD8; // the entrances' shots take turns
    const u32 stage = out(0x197A98), place = 1u << (out(0x1A7270) & 0x1F);
    out(0x2186E8, {rec});
    out(0x216FA0);
    const auto set = [&](u32 sub) {
        wr32(ram, rec + kSub, sub);
        wr32(ram, rec, 7);
    };
    switch (why) {
    case 2: set(3); break;
    case 3: set(4); break;
    case 6: set(5); break;
    case 7: set(6); break;
    case 4:
        wr32(ram, kNext, u32(ee::to_int(chance(out) * lit(0x40400000))));
        [[fallthrough]];
    case 5: {
        wr32(ram, rec, 7);
        s32 next = word(ram, kNext);
        if (next == 1 && (rd16(ram, shot_stage_flags(stage) + 6) & place) != 0)
            next = 2;
        if (next >= 0 && next <= 2)
            wr32(ram, rec + kSub, u32(next));
        wr32(ram, kNext, u32((next + 1) % 3));
        break;
    }
    case 8:
    case 0x15: {
        u32 sub = 7;
        out(0x1A7270);
        if ((rd16(ram, shot_stage_flags(stage) + 4) & place) != 0) { // the winner's pose has its own
            const u32 winner = ram[0x2A8C24], f = winner == 2 ? b : winner == 1 ? a : 0;
            if (f != 0) {
                const u32 pose = rd16(ram, rd32(ram, f + 0xC0) + 0x14);
                u32 i = 0;
                while (i != 0xA2 && rd32(ram, 0x319CC0 + 4 * i) != pose)
                    i++;
                sub = 8 + i % 9;
            }
        }
        set(sub);
        break;
    }
    case 0x11:
        wr32(ram, rec + kSub, 0);
        wr32(ram, rec, 0xB);
        break;
    case 0x12:
    case 0x14:
        out(0x21F500, {kTable, 2});
        set(0x11);
        break;
    case 0x16: set(ram[0x2A8C21] == 1 ? 4 : 3); break;
    default: break;
    }
}

// ---- types 8 and 9: a character's own camera motion ------------------------------------------------------

void shot_motion(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    const u32 eye = rec + kEye, s0 = sp + 0x10, s1 = sp + 0x60, first = sp + 0xB0, second = sp + 0x100;
    const bool between = rd32(ram, rec) == 8 && rd32(ram, kTable + 0xC) == 0x32, free = rd32(ram, 0x2A8BF8) == 10;
    F at_frame = between ? num(word(ram, rec + kTime)) * real(ram, 0x3556C0) : F();
    const u32 follow = rd32(ram, rec + kFollow);
    if (const u32 f = follow == 1 ? a : follow == 2 ? b : 0; f != 0) {
        const F y = real(ram, f + 4) + F::raw(out(0x21D850, {kTable, f}));
        const u32 k = follow == 1 ? 0x3556C4 : 0x3556CC;
        put(ram, rec + kBase + 4, free ? y : y * real(ram, k + 4) + real(ram, rec + kBase + 4) * real(ram, k));
    }
    const auto sample = [&](u32 to, F frame) { out(0x1856B8, {to, rd32(ram, rec + kBank), rd32(ram, rec + kSub)}, {frame.bits}); };
    constexpr u32 k8000 = 0x45FA0000;
    if (between) { // 60 frames a second from 50: two samples and the part between them
        const s32 frame = ee::to_int(at_frame);
        s32 low = frame + 2;
        F high = num(frame + 3);
        if (frame + 3 >= word(ram, rec + kEnd)) {
            low = word(ram, rec + kEnd) - 1;
            high = at_frame = num(low);
        }
        sample(s0, num(low));
        sample(s1, high);
        const F one = lit(kOne), least = real(ram, 0x3556D4);
        const bool hidden = one - real(ram, s0 + 0x30) < least || one - real(ram, s1 + 0x30) < least;
        wr32(ram, rec + kCut, hidden);
        if (hidden) {
            wr32(ram, s0 + 0x30, k8000);
        } else {
            const F part = at_frame - num(ee::to_int(at_frame)), rest = one - part;
            for (u32 k : {0u, 4u, 8u, 0x10u, 0x14u, 0x18u, 0x20u, 0x40u})
                put(ram, s0 + k, real(ram, s0 + k) * rest + real(ram, s1 + k) * part);
        }
        if (free)
            wr32(ram, s0 + 0x30, k8000);
    } else {
        sample(s0, num(word(ram, rec + kTime) + 2));
    }
    // The first two frames are the scale and the origin of the others.
    sample(first, F());
    sample(second, lit(kOne));
    const auto value = [&](u32 k) {
        return real(ram, s0 + k) / (real(ram, first + k) * real(ram, 0x3556D8)) + real(ram, second + k) * lit(0x41200000);
    };
    const Turn t = turn_of(ram, rd32(ram, rec + kTurn), 0x3556E0);
    for (u32 k = 0; k < 2; k++) {
        const F x = value(0x10 * k), y = value(0x10 * k + 4), z = value(0x10 * k + 8);
        add_turned(ram, eye + 0x10 * k, rec + kBase, x, z, t);
        put(ram, eye + 0x10 * k + 4, real(ram, rec + kBase + 4) + y);
        wr32(ram, eye + 0x10 * k + 0xC, kOne);
    }
    put(ram, rec + kFov, real(ram, s0 + 0x20) / lit(0x42C80000));
    const F weight = lit(kOne) - real(ram, s0 + 0x30) / lit(k8000);
    wr32(ram, rec + kCut, weight < real(ram, 0x3556F0) || (free && word(ram, kTable + 0x278) < 3));
    wr32(ram, rec + kWeight, kOne);
    const F roll = real(ram, s0 + 0x40) / real(ram, 0x3556DC);
    put(ram, rec + kRoll, num(ee::to_int((roll * lit(k65536) * lit(kHalf) / real(ram, 0x3556F4)).bits)));
    if (rd32(ram, rec) != 9)
        out(0x21DDA8, {kTable, eye});
    if (rd32(ram, rec + kTime) == 0 || rd32(ram, rec + kCut) != 0) {
        out(0x216FA0);
        out(0x216FB0);
    } else {
        ease_all(out, rec, sp + 0x150, kHalf);
        out(0x216FC0);
        out(0x216FD0);
    }
    remember(ram, rec);
    wr32(ram, rec + kWeight0, rd32(ram, rec + kWeight));
    wr32(ram, rec + kRoll0, rd32(ram, rec + kRoll));
    show(out, rec, u32(ee::to_int(rd32(ram, rec + kRoll))));
    s32 now = word(ram, rec + kTime);
    if (between)
        now = ee::to_int(out(0x197A98) == 11 ? at_frame : num(now) * real(ram, 0x3556F8));
    if (now < word(ram, rec + kEnd))
        return;
    if (rd32(ram, rec) == 8) // over
        wr32(ram, rec, 0);
    else if (rd32(ram, rec) == 9) // from the start again
        wr32(ram, rec + kTime, 0);
}

void shot_motion_start(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 p, u32 q) {
    const Out out{ram, call};
    out(0x2186E8, {rec});
    wr32(ram, rec, 8);
    wr32(ram, rec + kSub, p & 0xFFFF3FFF);
    if (q < 100)
        wr32(ram, rec + kBank, rd32(ram, a + ((p & 0x4000) != 0 ? 0xEE8 : 0xEE4)));
    if (word(ram, rec + kSub) >= rd16(ram, rd32(ram, rec + kBank) + 2))
        wr32(ram, rec + kSub, 0);
    wr32(ram, rec + kEnd, out(0x185650, {rd32(ram, rec + kBank), rd32(ram, rec + kSub)}) - 2);
    wr32(ram, rec + kFollow, q);
    if (q == 1 || q == 2) {
        base_from(out, rec, q == 1 ? a : b);
    } else if (q == 0) {
        wr32(ram, rec + kTurn, 0);
        for (u32 k = 0; k < 4; k++)
            wr32(ram, rec + kBase + 4 * k, k == 3 ? kOne : 0);
    }
    out(0x216FA0);
}

void shot_replayed_start(std::span<u8> ram, StepCall call, u32 rec, u32 p, u32 bank) {
    const Out out{ram, call};
    out(0x2186E8, {rec});
    wr32(ram, rec, 9);
    wr32(ram, rec + kBank, bank);
    wr32(ram, rec + kSub, s32(p) >= rd16(ram, bank + 2) ? 0 : p);
    wr32(ram, rec + kEnd, out(0x185650, {bank, rd32(ram, rec + kSub)}) - 2);
    out(0x216FA0);
}

// ---- types 10 to 12: the ending's ------------------------------------------------------------------------

void shot_fixed_start(std::span<u8> ram, StepCall call, u32 rec) {
    const Out out{ram, call};
    out(0x2186E8, {rec});
    wr32(ram, rec, 10);
    out(0x216FA0);
}

void shot_orbit_start(std::span<u8> ram, StepCall call, u32 rec, u32 f) {
    const Out out{ram, call};
    out(0x2186E8, {rec});
    wr32(ram, rec + kSub, 0);
    wr32(ram, rec, 12);
    out(0x216FA0);
    for (u32 k = 0; k < 3; k++)
        wr32(ram, rec + kAt + 4 * k, rd32(ram, f + 0xE00 + 4 * k));
}

void shot_fixed(std::span<u8> ram, StepCall call, u32 rec) {
    const u32 v[11] = {0, k1000, rd32(ram, 0x355718), kOne, 0, k1000, k500, kOne, k60, 0, kOne};
    for (u32 k = 0; k < 11; k++)
        wr32(ram, rec + kEye + 4 * k, v[k]);
    show(Out{ram, call}, rec);
}

void shot_shaking(std::span<u8> ram, StepCall call, u32 rec, u32 sp) {
    const Out out{ram, call};
    const u32 eye = rec + kEye, at = rec + kAt;
    for (u32 k = 0; k < 3; k++)
        wr32(ram, at + 4 * k, rd32(ram, 0x35571C + 4 * k));
    out(0x2163A8, {sp, sp + 4, sp + 8, 0x7D2, 0xF1C7, 0}, {rd32(ram, 0x355728)});
    for (u32 k = 0; k < 3; k++)
        put(ram, eye + 4 * k, real(ram, at + 4 * k) + real(ram, sp + 4 * k));
    wr32(ram, eye + 0xC, kOne);
    wr32(ram, at + 0xC, kOne);
    const s32 shake = s32(out(0x20E038, {0x40})) - 0x20;
    wr32(ram, rec + kWeight, kOne);
    wr32(ram, rec + kRoll, 0);
    wr32(ram, rec + kFov, k60);
    put(ram, at + 4, real(ram, at + 4) + num(shake));
    show(out, rec);
}

void shot_orbit(std::span<u8> ram, StepCall call, u32 rec, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kAngle = 0x356C4C;
    const u32 f = ram[0x2A8C21] != 0 ? b : a, eye = rec + kEye, at = rec + kAt;
    for (u32 k = 0; k < 3; k++)
        wr32(ram, sp + 4 * k, rd32(ram, f + 0xE00 + 4 * k));
    wr32(ram, sp + 0xC, kOne);
    const F floor = F::raw(out(0x2185D0, {sp})), rate = real(ram, 0x35572C);
    const F to[3] = {real(ram, f + 0xE00), floor + lit(k1000), real(ram, f + 0xE08)};
    for (u32 k = 0; k < 3; k++)
        put(ram, at + 4 * k, real(ram, at + 4 * k) + (to[k] - real(ram, at + 4 * k)) * rate);
    wr32(ram, at + 0xC, kOne);
    const u32 v = sp + 0x10;
    out(0x2163A8, {v, v + 4, v + 8, 0xFFFFF82E, rd32(ram, kAngle), 0}, {k4000});
    wr32(ram, kAngle, (rd32(ram, kAngle) + 0x40) & 0xFFFF);
    for (u32 k = 0; k < 3; k++)
        put(ram, eye + 4 * k, real(ram, at + 4 * k) + real(ram, v + 4 * k));
    wr32(ram, eye + 0xC, kOne);
    wr32(ram, rec + kWeight, kOne);
    wr32(ram, rec + kRoll, 0);
    wr32(ram, rec + kFov, k60);
    show(out, rec);
}

// ---- which shot ------------------------------------------------------------------------------------------

void shot_start(std::span<u8> ram, StepCall call, u32 tbl, u32 type, u32 a, u32 b, u32 p, u32 q) {
    const Out out{ram, call};
    const u32 rec = tbl + 0x270;
    const bool on = rd32(ram, tbl + 4) != 0;
    const auto move_up = [&] {
        for (u32 k = 0; k < 0x1C0; k += 4)
            wr32(ram, tbl + 0xB0 + k, rd32(ram, tbl + 0x190 + k));
    };
    switch (type) {
    case 2:
    case 3:
        if (!on) {
            out(0x21E890, {tbl, 4, a, b, 0, 0});
            break;
        }
        move_up();
        out(type == 2 ? 0x218978 : 0x2191D8, {rec, a, b, p, q});
        break;
    case 4:
        if (p > 6 || (p == 6 && rd32(ram, kTable + 4) == 0))
            break;
        if (p == 1 && rd32(ram, kTable + 4) == 0)
            p = 0;
        move_up();
        out(0x219E48, {rec, a, b, p});
        break;
    case 5:
        if (!on)
            break;
        move_up();
        out(0x21A9F8, {rec, p});
        break;
    case 6: out(0x21AD90, {rec, a, b}); break;
    case 7: out(0x21F548, {rec, a, b, p}); break;
    case 8:
        out(0x21B328, {rec, a, b, p, q});
        out(0x21B4B8, {rec, a, b});
        break;
    case 9:
        out(0x21BD00, {rec, p, q});
        out(0x21B4B8, {rec, a, b});
        break;
    case 10: out(0x21C6C8, {rec}); break;
    case 12: out(0x21C898, {rec, a}); break;
    default: break;
    }
}

u32 shot_of_act(std::span<u8> ram, StepCall call, u32 tbl, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    const u32 list = rd32(ram, kActs + 8 * act(ram, a)); // {flags, chance, shot, shot mirrored}
    const s32 n = word(ram, kActs + 8 * act(ram, a) + 4);
    if (n < 1)
        return 0;
    if (out(0x21CFD8, {kTable, a, b}) != 0) {
        if (const u32 doing = act(ram, a); doing != 0x48 && doing != 0x56 && doing != 0xC7 && doing != 0x75) {
            wr32(ram, tbl + 8, rd16(ram, list));
            return 0x10;
        }
    }
    F total;
    for (s32 i = 0; i < n; i++)
        total = total + num(rd16(ram, list + 8 * u32(i) + 2));
    const F pick = chance(out) * total;
    s32 i = 0;
    for (F sum = num(rd16(ram, list + 2)); sum <= pick;) {
        if (++i == n)
            break;
        sum = sum + num(rd16(ram, list + 8 * u32(i) + 2));
    }
    const auto flags = [&] { return rd16(ram, list + 8 * u32(i)); };
    if (rd32(ram, out(0x2155C0)) != 1) {
        if ((flags() & 0x10) != 0 && (rd32(ram, shot_stage_flags(out(0x197A98))) & 1) != 0)
            i = 0;
        if ((flags() & 0x20) != 0) { // only with nothing overhead
            out(0x2166E0, {sp, 0});
            out(0x21D770, {kTable, sp + 0x10, a});
            out(0x21D770, {kTable, sp + 0x20, b});
            const F none = real(ram, 0x356C74);
            const auto open = [&](u32 at, u32 layer) { return F::raw(out(0x18A228, {at, layer})) == none; };
            if (open(sp, 3) || !(open(sp, 2) && open(sp + 0x10, 2) && open(sp + 0x20, 2)))
                i = 0;
        }
    }
    const u32 e = list + 8 * u32(i);
    wr32(ram, tbl + 8, mirrored(ram, a) ? rd16(ram, e) : rd16(ram, e) & 0xFCFF);
    return rd16(ram, e + (mirrored(ram, a) ? 6 : 4));
}

void shot_choose(std::span<u8> ram, StepCall call, u32 tbl, u32 a, u32 b) {
    const Out out{ram, call};
    if (out(0x1BE4A8) != 0 && out(0x1BB590) == 8)
        return;
    const bool hit_b = half(ram, b + 0x14C) > 0;
    const u32 who = hit_b ? b : half(ram, a + 0x14C) > 0 ? a : 0, other = who == 0 ? 0 : hit_b ? a : b;
    const auto start = [&](u32 type, u32 f, u32 g, u32 p, u32 q = 0) { out(0x21E890, {tbl, type, f, g, p, q}); };
    u32 wall = 0;
    for (u32 f : {a, b})
        if (act(ram, f) >= 4 && act(ram, f) <= 9 && ram[f + 0x174] != 0)
            wall = act(ram, f);
    if (wall != 0) {
        start(5, a, b, wall);
        return;
    }
    if (act(ram, a) >= 10 && act(ram, a) < 14) {
        start(4, a, b, 6);
        return;
    }
    if (act(ram, b) >= 10 && act(ram, b) < 14) {
        start(4, b, a, 6);
        return;
    }
    if (who == 0) {
        if (rd32(ram, tbl + 0x270) != 0)
            return;
        const bool one_down = out(0x21D428, {kTable, a, b, 3}) != 0 || out(0x21D428, {kTable, a, b, 4}) != 0;
        if (real(ram, kSpread) < lit(one_down ? 0x43E10000 : 0x43AF0000)) // 450, 350
            start(4, a, b, one_down ? 4 : 3);
        else if (lit(k2000) < real(ram, kFar))
            start(4, a, b, 5);
        return;
    }
    if (act(ram, who) == 0x17)
        return;
    if (act(ram, who) == 0) {
        if (!both_settled(out, other, who))
            start(4, who, other, 1);
        else if (!(rd32(ram, tbl + 0x270) == 4 && rd32(ram, kTable + 0x274) < 2) && rd32(ram, kTable + 0x270) != 3)
            start(4, who, other, 0);
    }
    if (act(ram, who) < 4 && act(ram, who) != 1)
        return;
    if (both_settled(out, other, who))
        return;
    if (act(ram, who) > 0xD5)
        wr16(ram, who + 0x168, 0);
    const u32 shot = out(0x21ED88, {tbl, who, other});
    if (shot < 30)
        start(3, who, other, shot, rd32(ram, tbl + 8));
    else
        start(2, who, other, shot - 30, rd32(ram, tbl + 8));
}

} // namespace t4r::fight
