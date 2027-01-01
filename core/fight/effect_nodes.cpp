// The pieces of an effect, frame by frame (J8.5), ported from docs/specs/hit_sparks.md section 6.

#include "fight/effect_nodes.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <initializer_list>
#include <utility>
#include <vector>

#include "base/ee_float.h"
#include "base/rounding.h"
#include "sdk/rand.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"
#include "fight/direct.h"
#include "fight/dispatch.h"
#include "platform/side.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kOne = 0x3F800000, kHalf = 0x3F000000, kDone = 0x10000;
const F one = F::raw(kOne), zero = F::raw(0), a_half = F::raw(kHalf);

struct Out {
    std::span<u8> ram;
    StepCall call;
    [[gnu::always_inline]] u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call_near(call, ram, addr, a, f);
    }
    F random() const { return F::raw((*this)(0x1D4520)); }
    F centred() const { return random() - a_half; }
    F cosine(F a) const { return F::raw((*this)(0x1D44E8, {}, {a.bits})); }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F num(s32 v) { return ee::int_to_f(v); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
void copy(std::span<u8> ram, u32 to, u32 from, u32 n) {
    for (u32 k = 0; k < n; k += 4)
        wr32(ram, to + k, rd32(ram, from + k));
}
void bump(std::span<u8> ram, u32 a) { wr16(ram, a, u16(rd16(ram, a) + 1)); }
void set_flag(std::span<u8> ram, u32 node) { wr32(ram, node + 0x18, rd32(ram, node + 0x18) | kDone); }
s32 modulo(s32 v, s32 by) { return by == 0 ? v : by == -1 ? 0 : v % by; }

// The sine that goes with a cosine: sqrt(1 - c²), negative for a negative angle.
F sine(F angle, F c) {
    const F s = ee::sqrt(ee::msub(one * one, c, c));
    return angle < zero ? -s : s;
}
void at_end(std::span<u8> ram, u32 node) {
    if (half(ram, node + 0x84) >= half(ram, node + 0x86))
        set_flag(ram, node);
}
bool running(const Out& out) { return out(0x197A48) != 0 && rd32(out.ram, rd32(out.ram, 0x2DFBBC) + 0x20) != 0; }
void scale3(std::span<u8> ram, u32 at, u32 by) {
    for (u32 k = 0; k < 12; k += 4)
        put(ram, at + k, real(ram, at + k) * real(ram, by + k));
}
void move3(std::span<u8> ram, u32 at, u32 by) {
    for (u32 k = 0; k < 12; k += 4)
        put(ram, at + k, real(ram, at + k) + real(ram, by + k));
}
F cosine(F a) { return F::raw(sdk::cos_poly(a.bits)); } // what 0x1D44E8 gives
struct Draws { // 0x1D4520 and 0x2A2538 from a state of their own
    static constexpr u32 kDraws = 7;
    u32 state;
    u32 next() { return (state = sdk::rand_next(state)) & 0x7FFFFFFF; }
    F centred() { return F::raw(sdk::rand_unit(next())) - a_half; }
};
// `amount` along two angles: y the sine of the first, x and z the sine and the cosine of the second.
void along(std::span<u8> ram, u32 to, F a, F b, F amount) {
    const F ca = cosine(a);
    wr32(ram, to + 0xC, 0);
    const F flat = ca * amount;
    put(ram, to + 4, sine(a, ca) * amount);
    const F cb = cosine(b);
    put(ram, to + 8, cb * flat);
    put(ram, to, sine(b, cb) * flat);
}
// `amount` along two angles: y the sine of the first, x and z the sine and the cosine of the second.
void along(const Out& out, u32 to, F a, F b, F amount) {
    const F ca = out.cosine(a);
    wr32(out.ram, to + 0xC, 0);
    const F flat = ca * amount;
    put(out.ram, to + 4, sine(a, ca) * amount);
    const F cb = out.cosine(b);
    put(out.ram, to + 8, cb * flat);
    put(out.ram, to, sine(b, cb) * flat);
}
// How much a piece shrinks and how many pictures it goes through a frame, over `life` frames.
F shrink(ByteSpan ram, u32 node, F life) {
    const F size = real(ram, node + 0x60);
    return -(word(ram, node + 0x68) == 1 ? size * a_half : size) / life;
}
F pictures(ByteSpan ram, u32 node, F life) { return num(half(ram, node + 0x8A) + 1) / life; }
void picture(std::span<u8> ram, u32 node, u32 at, u32 by) {
    const F now = real(ram, at) + real(ram, by);
    put(ram, at, now);
    wr16(ram, node + 0x88, u16(ee::to_int(now)));
}

using Row = std::array<F, 4>;
Row times(const std::array<Row, 4>& m, const Row& v) {
    Row r;
    for (u32 c = 0; c < 4; c++)
        r[c] = ee::madd(ee::madd(ee::madd(m[0][c] * v[0], m[1][c], v[1]), m[2][c], v[2]), m[3][c], v[3]);
    return r;
}
Row row(ByteSpan ram, u32 a) { return {real(ram, a), real(ram, a + 4), real(ram, a + 8), real(ram, a + 12)}; }

} // namespace

namespace {

void show_flat(std::span<u8> ram, u32 node) {
    const u32 bank = 0x1CDAFA0 + 16 * rd32(ram, node + 0x68);
    if (rd32(ram, bank + 0xC) != 1)
        return;
    const u32 slot = rd32(ram, bank + 4) + 64 * u32(half(ram, node + 0x88));
    wr32(ram, node + 0xC, rd32(ram, slot + 0x38));
    wr32(ram, slot + 0x38, node);
}

// A falling piece under way, one frame on; false when it went through the ground.
bool fall_on(std::span<u8> ram, u32 node, u32 dim) {
    const u32 way = node + 0x90, at = node + 0x50;
    move3(ram, at, way);
    if ((rd32(ram, node + 0x18) & 0x20000000) != 0 && real(ram, at + 4) < -real(ram, way + 0x20)) {
        set_flag(ram, node);
        return false;
    }
    put(ram, node + 0x60, real(ram, node + 0x60) + real(ram, way + 0x10));
    const F most = F::raw(0x437F0000), now = real(ram, dim) + real(ram, way + 0x14);
    put(ram, dim, now < zero ? zero : most < now ? most : now);
    picture(ram, node, way + 0x1C, way + 0x18);
    put(ram, way + 4, real(ram, way + 4) - real(ram, way + 0x20));
    bump(ram, node + 0x84);
    return true;
}

// A curling piece under way, one frame on.
void curl_on(std::span<u8> ram, u32 node) {
    const u32 own = node + 0x90; // node_curl
    const F turn = real(ram, own + 0x24) + real(ram, own + 0x28);
    put(ram, own + 0x24, turn);
    const F swing = (F::raw(sdk::cos_poly(turn.bits)) + one) * real(ram, 0x355818) + a_half;
    const F step = real(ram, own + 0x20) * swing + real(ram, own + 0x1C), flat = real(ram, own + 4) * step;
    const F up = real(ram, own) * step * real(ram, node + 0x44), z = real(ram, own + 0xC) * flat * real(ram, node + 0x48);
    const F x = real(ram, own + 8) * flat * real(ram, node + 0x40);
    put(ram, node + 0x54, real(ram, node + 0x54) + up);
    put(ram, node + 0x58, real(ram, node + 0x58) + z);
    put(ram, node + 0x50, real(ram, node + 0x50) + x);
    put(ram, node + 0x60, real(ram, node + 0x60) + real(ram, own + 0x10));
    picture(ram, node, own + 0x18, own + 0x14);
    bump(ram, node + 0x84);
}

// A falling piece's first frame, all but its end. Its draws are kDraws, whatever it is like.
void fall_born(std::span<u8> ram, u32 node, Fall kind, Draws draw) {
    const u32 way = node + 0x90, at = node + 0x50, dim = kind == Fall::flat ? node + 0x70 : node + 0xB4;
    wr32(ram, node + 0x64, 0);
    wr32(ram, node + 0x60, kOne);
    const F box[3] = {real(ram, way), real(ram, way + 4), real(ram, way + 8)};
    const F speed = real(ram, way + 0x10), more = real(ram, way + 0x14), wide = real(ram, way + 0x20);
    const u32 lean = rd32(ram, way + 0x18), turn = rd32(ram, way + 0x1C), weight = rd32(ram, way + 0x2C);
    const s32 grown = half(ram, way + 0x24), light = half(ram, way + 0x26), longer = half(ram, way + 0x28);
    if (word(ram, node + 0x18) < 0) { // in a ball, not a box
        const F k = real(ram, kind == Fall::flat ? 0x355824 : kind == Fall::solid ? 0x355830 : 0x355854);
        const F a = draw.centred() * k, b = draw.centred() * k, r = draw.centred();
        const F ca = cosine(a), flat = ca * r, y = sine(a, ca) * r;
        const F cb = cosine(b), z = cb * flat, x = sine(b, cb) * flat;
        put(ram, at, box[0] * x);
        put(ram, at + 4, box[1] * y);
        put(ram, at + 8, box[2] * z);
    } else {
        for (u32 k = 0; k < 3; k++)
            put(ram, at + 4 * k, draw.centred() * box[k]);
    }
    scale3(ram, at, node + 0x40);
    wr32(ram, node + 0x5C, kOne);
    const F a = draw.centred() * wide + real(ram, node + 0x30), b = draw.centred() * wide;
    along(ram, way, a, b, speed + draw.centred() * more);
    // Turned about x, then about y.
    const auto [s1, c1] = sdk::vu0_sincos(lean);
    const auto [s2, c2] = sdk::vu0_sincos(turn);
    const F sx = F::raw(s1), cx = F::raw(c1), sy = F::raw(s2), cy = zero + F::raw(c2), back = zero - sy;
    std::array<Row, 4> m = {Row{zero + one, zero, zero, zero}, Row{zero, zero + cx, zero + sx, zero}, Row{zero, zero - sx, zero + cx, zero},
                            Row{zero, zero, zero, one}};
    for (Row& r : m) {
        const F x = r[0], z = r[2];
        r[0] = ee::madd(sy * z, cy, x);
        r[2] = ee::madd(cy * z, back, x);
    }
    const Row v = times(m, row(ram, way));
    for (u32 k = 0; k < 4; k++)
        put(ram, way + 4 * k, k < 3 ? v[k] * real(ram, node + 0x40 + 4 * k) : v[k]);
    wr16(ram, node + 0x86, u16(rd16(ram, node + 0x86) + u32(modulo(s32(draw.next()), longer + 1))));
    const F life = num(half(ram, node + 0x86));
    put(ram, way + 0x10, (num(grown) / num(half(ram, node + 0x6E)) - one) / life);
    put(ram, way + 0x14, (num(light) - real(ram, node + 0x70)) / life);
    put(ram, way + 0x18, pictures(ram, node, life));
    wr32(ram, way + 0x20, weight);
    put(ram, way + 0x1C, num(half(ram, node + 0x88)));
    if (kind != Fall::flat)
        wr32(ram, dim, rd32(ram, node + 0x70));
    bump(ram, node + 0x1C);
    bump(ram, node + 0x84);
}

struct NodesBeside {
    enum : u8 { kShow, kFall, kCurl, kBirth };
    struct Held {
        u32 node, seed;
        u8 what;
        bool shown;
    };
    static constexpr u32 kFew = 48, kBirthWeighs = 8, kParts = 4, kPart = 400; // in pieces under way; a first frame is as much work as so many
    std::span<u8> ram;
    std::vector<Held> all;
    u32 weight = 0, parts = 1, from[kParts + 1] = {};
    std::atomic<u32> left{0}; // parts not done yet
    bool holding = false, going = false;

    void add(u32 node, u8 what, u32 seed = 0) { all.push_back({node, seed, what, true}), weight += weighs(what); }
    static u32 weighs(u8 what) { return what == kShow ? 0 : what == kBirth ? kBirthWeighs : 1; }
    u32 share() { // into parts of about the same weight
        const u32 n = parts = std::clamp(weight / kPart, 1u, kParts);
        u32 part = 1, sum = 0;
        for (u32 k = 0; k < all.size() && part < n; k++)
            if ((sum += weighs(all[k].what)) >= weight / n * part)
                from[part++] = k + 1;
        while (part <= n)
            from[part++] = u32(all.size());
        left.store(n, std::memory_order_relaxed);
        return n;
    }
    void fetch(size_t k, u32 b) const {
        if (k < all.size())
            for (; b < 0xC0; b += 0x20)
                __builtin_prefetch(ram.data() + all[k].node + b, 1);
    }
    void move(Held& it) {
        switch (it.what) {
        case kShow: return;
        case kFall: it.shown = fall_on(ram, it.node, it.node + 0x70); break;
        case kCurl: curl_on(ram, it.node); break;
        case kBirth: fall_born(ram, it.node, Fall::flat, {it.seed}); break;
        }
        if (it.shown)
            at_end(ram, it.node);
    }
    void work(u32 part) {
        const bool alone = parts == 1;
        for (size_t k = from[part]; k < from[part + 1]; k++) {
            fetch(k + 1, 0x40);
            move(all[k]);
            if (alone && all[k].shown)
                show_flat(ram, all[k].node);
        }
        if (!alone && left.fetch_sub(1, std::memory_order_acq_rel) == 1) // the last one done: the lists in the pieces' order
            for (const Held& it : all)
                if (it.shown)
                    show_flat(ram, it.node);
    }
};
T4R_THREAD_LOCAL NodesBeside s_nodes;

} // namespace

void node_show_flat(std::span<u8> ram, u32 node) {
    if (s_nodes.holding)
        return s_nodes.add(node, NodesBeside::kShow);
    nodes_over();
    show_flat(ram, node);
}

bool nodes_hold(std::span<u8> ram, StepCall call) {
    NodesBeside& it = s_nodes;
    nodes_over();
    const u32 state = rd32(ram, 0x357D44); // a fight, with no change of mode asked for: picture.cpp draws it
    if (call != hook_call_f || !side().any() || !dispatch_unwatched() || rd32(ram, 0x357D38) != 4 || rd32(ram, 0x357D3C) != 0xE || state < 10 || state == 0x17 ||
        state == 28)
        return false;
    it.ram = ram, it.all.clear(), it.weight = 0;
    return it.holding = true;
}

void nodes_move(u32 node, bool curls) { s_nodes.add(node, curls ? NodesBeside::kCurl : NodesBeside::kFall); }
void nodes_born(std::span<u8> ram, u32 node) { s_nodes.add(node, NodesBeside::kBirth, sdk::rand_skip(ram, Draws::kDraws)); }

void nodes_start() {
    NodesBeside& it = s_nodes;
    it.holding = false;
    const u32 n = it.share();
    if (it.weight < it.kFew)
        return it.work(0);
    it.going = true;
    side().start(Side::kNodes, n, [&it](u32 part) {
        const ee::Chopping chopping;
        it.work(part);
    });
}

void nodes_over() {
    if (std::exchange(s_nodes.going, false))
        side().over(Side::kNodes);
}

Side* nodes_hand_over() { return std::exchange(s_nodes.going, false) ? &side() : nullptr; }
void nodes_wait(Side* who) {
    if (who)
        who->over(Side::kNodes);
}

void node_show_solid(std::span<u8> ram, StepCall call, u32 node) {
    if (rd32(ram, 0x357A5C) == 0)
        return;
    if (real(ram, node + 0x60) == zero || real(ram, node + 0x64) == one || (rd32(ram, node + 0x18) & 0x2000080) != 0)
        return; // nothing to see: as far as the farthest
    const u32 view = Out{ram, call}(0x216640, {0});
    const F far[4] = {real(ram, view + 8), real(ram, view + 24), real(ram, view + 40), real(ram, view + 56)};
    const auto [s, c] = sdk::vu0_sincos(rd32(ram, node + 0x34));
    const F sn = F::raw(s), cs = F::raw(c);
    const Row turned[4] = {{zero + cs, zero, zero - sn, zero},
                           {zero, zero + one, zero, zero},
                           {zero + sn, zero, zero + cs, zero},
                           {zero + real(ram, node + 0x20), zero + real(ram, node + 0x24), zero + real(ram, node + 0x28), one}};
    // The view's matrix after the turned one, and the piece's place through both: only the depth of it, so only the third column.
    F column[4];
    for (u32 k = 0; k < 4; k++) {
        const Row& v = turned[k];
        F sum = far[0] * v[0];
        for (u32 j = 1; j < 4; j++)
            if (v[j].bits << 1 || !(sum.bits << 1)) // a product that is nothing only tells in a sum of nothing (its sign)
                sum = ee::madd(sum, far[j], v[j]);
        column[k] = sum;
    }
    const Row place = row(ram, node + 0x50);
    F depth = column[0] * place[0];
    for (u32 j = 1; j < 4; j++)
        depth = ee::madd(depth, column[j], place[j]);
    if (depth < zero || depth == real(ram, 0x357200))
        return;
    const u32 at = rd32(ram, 0x357A58);
    wr32(ram, at, node);
    put(ram, at + 4, depth);
    wr32(ram, 0x357A58, at + 8);
    wr32(ram, 0x357A5C, rd32(ram, 0x357A5C) - 1);
}

void node_on_motion(std::span<u8> ram, StepCall call, u32 node, bool loop) {
    const Out out{ram, call};
    const u32 motion = rd32(ram, node + 0x80), joint = u32(half(ram, node + 0x6C));
    const s32 frame = half(ram, node + 0x84);
    if ((rd32(ram, node + 0x18) & 0x1000000) != 0) { // the file has every frame
        const u32 wide = u32(s32(s8(ram[motion + 1])));
        const u32 v = motion + rd32(ram, motion + 8) + 4 * wide * joint + 4 * wide * (u32(frame) * u32(half(ram, motion + 6))) + 4;
        for (u32 k = 0; k < 12; k += 4)
            put(ram, node + 0x50 + k, real(ram, node + 0x40 + k) * real(ram, v + k));
        wr32(ram, node + 0x5C, kOne);
        copy(ram, node + 0x60, v + 0xC, 8);
    } else {
        if (rd32(ram, 0x3572B8) != motion || word(ram, 0x3572BC) != frame) {
            out(0x1861B0, {0x1CD7F20, motion, 0}, {num(frame).bits});
            wr32(ram, 0x3572B8, motion);
            wr32(ram, 0x3572BC, u32(frame));
        }
        const u32 v = 0x1CD7F20 + 0x30 * joint, k = loop ? 0x355804 : 0x3557FC;
        for (u32 c = 0; c < 12; c += 4)
            put(ram, node + 0x50 + c, real(ram, node + 0x40 + c) * real(ram, v + c));
        wr32(ram, node + 0x5C, rd32(ram, node + 0x4C));
        put(ram, node + 0x60, real(ram, v + 0x14) * real(ram, k));
        put(ram, node + 0x64, one - real(ram, v + 0x20) * real(ram, k + 4));
    }
    if (rd16(ram, node + 0x1C) == 0) {
        bump(ram, node + 0x1C);
        bump(ram, node + 0x84);
    } else if (running(out)) {
        const s32 last = half(ram, node + 0x8A);
        if (last > 0 && real(ram, node + 0x64) < one) {
            bump(ram, node + 0x88);
            if (last < half(ram, node + 0x88))
                wr16(ram, node + 0x88, loop ? 0 : u16(last));
        }
        bump(ram, node + 0x84);
    }
    at_end(ram, node);
    out(0x23A6B8, {node});
}

void node_curl(std::span<u8> ram, StepCall call, u32 node) {
    const Out out{ram, call};
    const u32 own = node + 0x90; // {sin a, cos a, sin b, cos b, shrink, pictures, picture, least, more, turn, turning}
    if (rd16(ram, node + 0x1C) == 0) {
        wr32(ram, node + 0x64, 0);
        wr32(ram, node + 0x60, rd32(ram, 0x35580C));
        const F wide = real(ram, 0x355810), four = F::raw(0x40800000);
        const F a = out.centred() * wide + real(ram, node + 0x30);
        const F ca = out.cosine(a);
        put(ram, own + 4, ca);
        put(ram, own, sine(a, ca));
        const F b = out.centred() * wide, cb = out.cosine(b);
        put(ram, own + 0xC, cb);
        put(ram, own + 8, sine(b, cb));
        put(ram, own + 0x1C, out.random() * four + zero);
        const F more = out.random() * four;
        wr32(ram, own + 0x24, 0);
        put(ram, own + 0x20, more + F::raw(0x41500000) - real(ram, own + 0x1C));
        put(ram, own + 0x28, real(ram, 0x355814) / num(half(ram, node + 0x86)));
        wr16(ram, node + 0x86, u16(rd16(ram, node + 0x86) + (out(0x2A2538) & 0x1F)));
        const F life = num(half(ram, node + 0x86));
        put(ram, own + 0x10, shrink(ram, node, life));
        put(ram, own + 0x14, pictures(ram, node, life));
        put(ram, own + 0x18, num(half(ram, node + 0x88)));
        for (u32 k = 0; k < 12; k += 4)
            wr32(ram, node + 0x50 + k, 0);
        wr32(ram, node + 0x5C, kOne);
        bump(ram, node + 0x1C);
        bump(ram, node + 0x84);
    } else if (running(out)) {
        curl_on(ram, node);
    }
    at_end(ram, node);
    out(0x23A6B8, {node});
}

void node_puff(std::span<u8> ram, StepCall call, u32 node) {
    const Out out{ram, call};
    const u32 way = node + 0x90, at = node + 0x50;
    if (rd16(ram, node + 0x1C) == 0) {
        wr32(ram, node + 0x64, 0);
        wr32(ram, node + 0x60, rd32(ram, 0x35581C));
        for (u32 k = 0; k < 12; k += 4)
            put(ram, at + k, out.centred() * F::raw(0x42800000) * real(ram, node + 0x40 + k));
        wr32(ram, node + 0x5C, kOne);
        const F wide = real(ram, 0x355820);
        const F a = out.centred() * wide + real(ram, node + 0x30), b = out.centred() * wide;
        along(out, way, a, b, out.random() * F::raw(0x42000000) + F::raw(0x41000000));
        scale3(ram, way, node + 0x40);
        for (u32 k = 0; k < 12; k += 4)
            put(ram, at + k, ee::madd(real(ram, at + k) + zero, real(ram, way + k), F::raw(0x3E000000)));
        wr16(ram, node + 0x86, u16(rd16(ram, node + 0x86) + (out(0x2A2538) & 0x1F)));
        const F life = num(half(ram, node + 0x86));
        put(ram, way + 0x10, shrink(ram, node, life));
        put(ram, way + 0x18, pictures(ram, node, life));
        put(ram, way + 0x1C, num(half(ram, node + 0x88)));
        bump(ram, node + 0x1C);
        bump(ram, node + 0x84);
    } else if (running(out)) {
        move3(ram, at, way);
        put(ram, node + 0x60, real(ram, node + 0x60) + real(ram, way + 0x10));
        picture(ram, node, way + 0x1C, way + 0x18);
        bump(ram, node + 0x84);
    }
    at_end(ram, node);
    out(0x23A6B8, {node});
}

void node_fall(std::span<u8> ram, StepCall call, u32 node, Fall kind) {
    const Out out{ram, call};
    const u32 at = node + 0x50, dim = kind == Fall::flat ? node + 0x70 : node + 0xB4;
    if (rd16(ram, node + 0x1C) == 0) {
        fall_born(ram, node, kind, {sdk::rand_skip(ram, Draws::kDraws)});
    } else if (running(out)) {
        if (!fall_on(ram, node, dim))
            return;
    }
    at_end(ram, node);
    if (kind == Fall::flat) {
        out(0x23A6B8, {node});
        return;
    }
    // Near the camera it fades, and nearer it isn't there.
    const u32 eye = out(0x2166A8, {0}), k = kind == Fall::solid ? 0x35583C : 0x355860;
    const F dx = real(ram, node + 0x20) - real(ram, eye), dz = real(ram, node + 0x28) - real(ram, eye + 8), d = ee::madd(dx * dx, dz, dz);
    if (d < real(ram, k)) {
        if (d < real(ram, k + 4))
            return;
        const F from = real(ram, k + 8), over = kind == Fall::solid ? real(ram, k + 12) : from;
        put(ram, node + 0x70, real(ram, dim) * (ee::sqrt(d) - from) / over);
    } else {
        wr32(ram, node + 0x70, rd32(ram, dim));
    }
    if (kind == Fall::tinted) { // the flame: one colour below the cone, another 500 above it
        const F x = real(ram, at), y = real(ram, at + 4), z = real(ram, at + 8);
        const F cone = (F::raw(0x43160000) - ee::sqrt(ee::madd(x * x, z, z))) * real(ram, 0x35586C);
        const u32 low = 0x3572C0, high = 0x3572C8;
        if (y < cone) {
            copy(ram, node + 0x7C, low, 4);
        } else if (cone + F::raw(0x43FA0000) < y) {
            copy(ram, node + 0x7C, high, 4);
        } else {
            const F t = (y - cone) * real(ram, 0x355870);
            for (u32 c = 0; c < 3; c++)
                ram[node + 0x7C + c] = u8(ram[low + c] + u32(ee::to_int(num(s32(ram[high + c]) - s32(ram[low + c])) * t)));
        }
    }
    out(0x22CAB8, {node});
}

void node_source(std::span<u8> ram, StepCall call, u32 node, u32 sp) {
    const Out out{ram, call};
    if (rd16(ram, node + 0x1C) != 0) {
        if (running(out)) {
            wr16(ram, node + 0x84, u16(rd16(ram, node + 0x84) - 1));
            if (half(ram, node + 0x84) <= 0)
                wr16(ram, node + 0x1C, 0);
        }
        return;
    }
    const u32 kind = ram[node + 0xBA];
    bool clear = true;
    for (u32 i = 0; i < 2 && clear && kind == 0x1C; i++) { // not next to a fighter
        const u32 who = rd32(ram, 0x2A9420 + 4 * i) + 0xE00;
        const F dx = real(ram, node + 0x20) - real(ram, who), dz = real(ram, node + 0x28) - real(ram, who + 8);
        clear = !(ee::madd(dx * dx, dz, dz) < real(ram, 0x35584C));
    }
    if (clear) {
        for (u32 k = 0; k < 0x30; k += 4)
            wr32(ram, sp + k, 0);
        for (u32 k = 0; k < 12; k += 4)
            wr32(ram, sp + k, u32(ee::to_int(real(ram, node + 0x20 + k))));
        along(out, sp + 0x20, real(ram, node + 0x30), real(ram, node + 0x34), real(ram, 0x355850));
        for (u32 k = 0; k < 3; k++)
            wr16(ram, sp + 0x10 + 2 * k, u16(ee::to_int(real(ram, sp + 0x20 + 4 * k))));
        out(0x23C178, {kind, sp});
    }
    if (half(ram, node + 0x8E) > 0) {
        wr16(ram, node + 0x8E, u16(rd16(ram, node + 0x8E) - 1));
        if (half(ram, node + 0x8E) <= 0) {
            set_flag(ram, node);
            return;
        }
    }
    wr16(ram, node + 0x84, u16(rd16(ram, node + 0x86) + u32(modulo(s32(out(0x2A2538)), half(ram, node + 0xB8) + 1))));
    bump(ram, node + 0x1C);
}

u32 stage_sun(std::span<u8> ram, StepCall call) {
    const u32 lights = Out{ram, call}(0x206B30) + 0x34;
    u32 at = rd32(ram, lights + 8);
    for (s32 n = word(ram, lights + 4); n > 0; n--, at += 0x30)
        if (ram[at + 0x2E] == 2)
            return at;
    return 0;
}

void face_matrix(std::span<u8> ram, StepCall call, u32 to, u32 way, u32 sp) {
    const Out out{ram, call};
    const u32 front = sp + 0x20, up = sp + 0x10, side = sp;
    copy(ram, front, way, 12);
    out(0x1D4E90, {front, front});
    const F x = real(ram, front), y = real(ram, front + 4), z = real(ram, front + 8);
    if (x == zero && z == zero) { // straight up or down
        wr32(ram, side, 0);
        put(ram, side + 8, -y * y);
        put(ram, side + 4, -y * z);
    } else {
        put(ram, side, z);
        wr32(ram, side + 4, 0);
        put(ram, side + 8, -x);
    }
    out(0x1D4E90, {side, side});
    out(0x1D4F58, {up, front, side});
    F m[9];
    for (u32 k = 0; k < 3; k++) {
        m[3 * k] = real(ram, side + 4 * k);
        m[3 * k + 1] = real(ram, up + 4 * k);
        m[3 * k + 2] = real(ram, front + 4 * k);
    }
    for (u32 r = 0; r < 4; r++)
        for (u32 c = 0; c < 4; c++)
            wr32(ram, to + 0x10 * r + 4 * c, r < 3 && c < 3 ? m[3 * r + c].bits : r == 3 && c == 3 ? kOne : 0);
}

void node_flare(std::span<u8> ram, StepCall call, u32 node, u32 sp) {
    const Out out{ram, call};
    constexpr u32 kSun = 0x2D3580, kRings = 0x1CDF9D0, kShapes = 0x3291E0; // 0x20 bytes a ring, 0xC a shape
    if (rd16(ram, node + 0x1C) == 0) {
        const u32 sun = out(0x2408D0);
        if (sun == 0) {
            set_flag(ram, node);
            return;
        }
        wr32(ram, node + 0x18, 8);
        copy(ram, kSun, sun, 16);
        for (u32 k = 0; k < 9; k++) {
            const u32 ring = out(0x233620, {0x240928});
            if (ring == 0)
                break;
            wr16(ram, ring + 0x1E, u16(k));
            for (u32 c = 0; c < 3; c++)
                ram[ring + 0x7C + c] = u8(ee::to_int(real(ram, sun + 0x20 + 4 * c) * F::raw(0x43000000)));
        }
        bump(ram, node + 0x1C);
    }
    for (u32 k = 0; k < 9; k++) {
        wr32(ram, kRings + 0x20 * k + 0x14, 0);
        wr32(ram, kRings + 0x20 * k + 0x10, 0);
    }
    out(0x1D5D40, {sp, out(0x216670, {0}), kSun, 1});
    if (word(ram, sp + 0xC) < 0)
        return; // behind the camera
    const F side = F::raw(0x3FC00000), far = F::raw(0x45FA0000), k2000 = F::raw(0x44FA0000);
    const F x = num(0x8000 - word(ram, sp)) * side, y = num(0x8000 - word(ram, sp + 4)) * side, away = ee::sqrt(ee::madd(x * x, y, y));
    if (far < away)
        return;
    F light = real(ram, 0x35594C) <= away ? (far - away) / k2000 : one;
    const F size = ee::abs(y) <= k2000 ? (k2000 - ee::abs(y)) * real(ram, 0x355950) + one : one;
    F near = real(ram, 0x357348);
    const u32 way = sp + 0x10, spot = sp + 0x20, m = sp + 0x30, view = sp + 0x70, last = sp + 0xA0;
    copy(ram, view, out(0x216640, {0}), 0x40);
    put(ram, last + 8, real(ram, last + 8) - F::raw(out(0x216688, {0})));
    out(0x1D5750, {way, view, kSun});
    out(0x251BC0, {m, way});
    out(0x1D4CF8, {last, last, way});
    wr32(ram, last + 0xC, kOne);
    out(0x1D57C0, {m, m, view});
    const auto closer = [&] {
        const F a = real(ram, spot), b = real(ram, spot + 4), d = a * a + b * b;
        if (d < near)
            near = d;
    };
    for (u32 i = 0; i < 2; i++) { // a fighter in front of the sun
        const u32 who = rd32(ram, 0x2A9420 + 4 * i);
        if (ram[who + 0x19B] == 0 || out(0x215E60, {0x40, i}) == 0)
            continue;
        out(0x1D5750, {spot, m, who + 0xE40});
        closer();
        const u32 body = rd32(ram, rd32(ram, who + 0xF08) + 0x18C);
        out(0x1D4ED8, {spot, body + 0x220, body + 0xCD0}, {kHalf});
        out(0x1D5750, {spot, m, spot});
        closer();
    }
    if (near < real(ram, 0x355954))
        light = light * (near * near / real(ram, 0x355958));
    const F dx = x * F::raw(0x3E000000), dy = y * F::raw(0x3E000000), middle = F::raw(0x47000000);
    const auto ring = [&](u32 k, F px, F py) {
        const u32 r = kRings + 0x20 * k, shape = kShapes + 0xC * k;
        wr32(ram, r, u32(ee::to_int(px)));
        wr32(ram, r + 4, u32(ee::to_int(py)));
        wr32(ram, r + 8, 65000);
        wr32(ram, r + 0xC, 10);
        put(ram, r + 0x14, real(ram, shape + 8) * light);
        put(ram, r + 0x10, real(ram, shape + 4) * size);
    };
    F px = middle, py = middle;
    for (u32 k = 4; k < 9; k++, px = px + dx, py = py + dy)
        ring(k, px, py);
    px = middle - dx, py = middle - dy;
    for (u32 k = 4; k-- > 0; px = px - dx, py = py - dy)
        ring(k, px, py);
}

void node_flare_ring(std::span<u8> ram, StepCall call, u32 node) {
    const u32 k = u32(half(ram, node + 0x1E)), ring = 0x1CDF9D0 + 0x20 * k;
    if (rd16(ram, node + 0x1C) == 0) {
        wr32(ram, node + 0x18, 0x88);
        wr32(ram, node + 0x68, 6);
        wr16(ram, node + 0x78, 1);
        wr16(ram, node + 0x6E, 0x400);
        wr16(ram, node + 0x8E, 0);
        wr32(ram, node + 0x64, 0);
        wr16(ram, node + 0x7A, 0);
        wr16(ram, node + 0x88, rd16(ram, 0x3291E0 + 0xC * k));
        bump(ram, node + 0x1C);
    }
    copy(ram, node + 0x20, ring, 16);
    wr32(ram, node + 0x60, rd32(ram, ring + 0x10));
    wr32(ram, node + 0x70, rd32(ram, ring + 0x14));
    Out{ram, call}(0x23A6B8, {node});
}

u32 motion_words(std::span<u8> ram, u32 to, u32 from, u32 head, s32 frame, s32 n) {
    (void)head;
    if (n >= 0x301)
        return ~0u;
    const s32 frames = rd16(ram, from), skip = word(ram, 0x357BAC);
    if (frame >= frames)
        frame = frames - 1;
    const u32 at = from + 2 * u32(skip / 2 + n * frame);
    for (u32 k = 0; s32(k) < n; k++)
        wr16(ram, to + 2 * k, rd16(ram, at + 2 * k));
    return 0;
}

u32 motion_frame(std::span<u8> ram, StepCall call, u32 to, u32 motion, u32 part, u32 f, u32 sp) {
    const Out out{ram, call};
    if ((motion & 1) != 0 || rd16(ram, motion + 4) < rd16(ram, motion + 6))
        return ~0u;
    const u32 tracks = rd16(ram, motion + 4), parts = rd16(ram, motion + 2), kinds = motion + 4 * parts + 8;
    const F t = F::raw(out(0x297A90, {sp + 0x60}, {f}));
    const s32 frame = ee::to_int(real(ram, sp + 0x60));
    if (s32(part) >= s32(parts))
        part = 0;
    wr32(ram, 0x357BAC, 2);
    wr32(ram, 0x357BB0, 6 * tracks + 2);
    wr32(ram, 0x357BB4, 12 * tracks + 2);
    const u32 from = motion + (rd32(ram, motion + 8 + 4 * part) & ~1u);
    const bool whole = t < real(ram, 0x355CAC); // on a frame
    u32 a = 0x2D96A0, b = a + 0x600;
    if (out(0x186138, {a, from, kinds, u32(whole ? ee::to_int(F::raw(f)) : frame), 3 * tracks}) != 0)
        return ~0u;
    if (!whole)
        out(0x186138, {b, from, kinds, u32(frame + 1), 3 * tracks});
    const F degree = real(ram, whole ? 0x355CB0 : 0x355CB4), unit = F::raw(0x38000000);
    const auto turn = [&](u32 q, u32& words) { // three angles of 32768 a half turn
        F angle[3];
        for (F& v : angle) {
            v = num(half(ram, words)) * degree * unit;
            words += 2;
        }
        out(0x1D68C0, {sp + 0x20}, {angle[0].bits});
        out(0x1D5C60, {sp + 0x20, sp + 0x20}, {angle[1].bits});
        out(0x252B88, {q, sp + 0x40}, {angle[2].bits});
    };
    for (u32 k = 0; k < tracks; k++, to += 16) {
        const u32 kind = rd16(ram, kinds + 2 * k);
        if (kind >= 5 && kind < 9) {
            if (whole) {
                turn(to, a);
            } else {
                turn(sp, a);
                turn(sp + 0x10, b);
                out(0x252D38, {to, sp, sp + 0x10}, {t.bits});
            }
            continue;
        }
        const F left = one - t;
        for (u32 c = 0; c < 3; c++, a += 2, b += 2)
            put(ram, to + 4 * c, whole ? num(half(ram, a)) : num(half(ram, a)) * left + num(half(ram, b)) * t);
        wr32(ram, to + 12, kOne);
    }
    return 0;
}

} // namespace t4r::fight
