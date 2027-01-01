// The secondary chains, ported from docs/specs/chains.md (0x18E1E0 and 0x18DE68). Every float step
// goes through the PS2 float model; the VU0 chains are vec4.h's helpers.

#include "fight/chains.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"
#include "fight/body_pose.h"
#include "fight/vec4.h"
#include "sdk/atan2.h"

namespace t4r::fight {

namespace {

using vec::Mat;
using vec::V4;

constexpr u32 kZero = 0, kOne = 0x3F800000u, kMinusOne = 0xBF800000u, k1000 = 0x447A0000u;
constexpr u32 kAlloc = 0x2320E0, kPadActiveP2 = 0x197A48, kFlowAddr = 0x186C68;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

V4 ld(std::span<u8> ram, u32 a) { return vec::load(ByteSpan(ram), a & ~15u); }
void st(std::span<u8> ram, u32 a, const V4& v) { vec::store(ram, a & ~15u, v); }
Mat lm(std::span<u8> ram, u32 a) { return vec::load_m(ByteSpan(ram), a & ~15u); }
u32 f32(std::span<u8> ram, u32 a) { return rd32(ram, a); }

// The work block of chains.md §0, W, as it lies in the RAM. It is read once and written once: what a step leaves, the next has here.
struct Block {
    Mat own, back, turn; // W+0, W+0x40, W+0x80
    V4 way, angle, offset, tip, root, start, wind_way, wind;
    u32 windy, rest[3];
};
static_assert(sizeof(Block) == 0x150);

// ACC = v + 0, then ACC + w*f (lanes 0..2, and 3 unless xyz: then w is v's).
V4 axpy(const V4& v, const V4& w, u32 f, bool xyz) {
    V4 r = v;
    for (u32 l = 0; l < (xyz ? 3u : 4u); l++)
        r.v[l] = ee::madd(ee::add(v.v[l], kZero), w.v[l], f);
    return r;
}
// ACC = v + 0, then ACC - w*f on xyz.
V4 axmy3(const V4& v, const V4& w, u32 f) {
    V4 r = v;
    for (u32 l = 0; l < 3; l++)
        r.v[l] = ee::msub(ee::add(v.v[l], kZero), w.v[l], f);
    return r;
}
// a*k + b*(1 - k), all four lanes; 1 - k is one FPU sub.
V4 lerp(const V4& a, const V4& b, u32 k) {
    const u32 u = ee::sub(kOne, k);
    V4 r;
    for (u32 l = 0; l < 4; l++)
        r.v[l] = ee::madd(ee::mul(a.v[l], k), b.v[l], u);
    return r;
}
void rows(const Mat& m, const V4& first, V4& to, u32 n) { // each of n vectors by the matrix; none is written before it is read
#if T4R_EE_ROWS
    ee::v4::rows(m[0].v, first.v, to.v, n);
#else
    for (u32 k = 0; k < n; k++)
        (&to)[k] = vec::vec_mat(m, (&first)[k]);
#endif
}
using vec::add3;
using vec::add4;
using vec::mul4;
using vec::scale3;
using vec::sub3;
using vec::sub4;
u32 acc3(const V4& a, const V4& b) {
    return ee::madd(ee::madd(ee::mul(a.v[0], b.v[0]), a.v[1], b.v[1]), a.v[2], b.v[2]);
}
u32 xz2(const V4& a) { return ee::madd(ee::mul(a.v[0], a.v[0]), a.v[2], a.v[2]); }
V4 norm(const V4& a) {
    const u32 inv = ee::rsqrt(kOne, acc3(a, a));
    return {{ee::mul(a.v[0], inv), ee::mul(a.v[1], inv), ee::mul(a.v[2], inv), kZero}};
}
bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
bool le(u32 a, u32 b) { return ee::compare(a, b) <= 0; }
bool eq(u32 a, u32 b) { return ee::compare(a, b) == 0; }
// The VU0 clip test with |w| = 1 over the points: some axis where all are above +1 or all below -1.
bool outside(std::initializer_list<V4> pts) {
    for (u32 l = 0; l < 3; l++) {
        bool above = true, below = true;
        for (const V4& p : pts) {
            above = above && lt(kOne, p.v[l]);
            below = below && lt(p.v[l], kMinusOne);
        }
        if (above || below)
            return true;
    }
    return false;
}

// The two angles from W's direction, as chains.md §3 step 3 / §5 / §6 step 1.
void angles(const V4& way, u32& y, u32& z) {
    const u32 cx = way.v[0], cy = way.v[1], cz = way.v[2];
    y = sdk::atan2f(ee::neg(cz), ee::sqrt(ee::madd(ee::mul(cx, cx), cy, cy)));
    z = sdk::atan2f(cy, cx);
}

// A node's two matrices, with its parent's world matrix.
struct Node {
    const Mat& parent;
    Mat own, world;
};

// The local rows from W's angles and matrix, row 3 from its offset, then the world matrix (0x18D9E0, then two products). vf9 is not kept
// between: each product leaves the parent's row 1 there, and the turn's first row before it is not read by anyone.
void rebuild(Node& n, Block& w, u32 vf9[4]) {
    euler_rows(w.turn.data(), w.angle.v[0], w.angle.v[1], w.angle.v[2], vf9);
    w.turn[3].v[3] = kOne;
    rows(w.own, w.turn[0], n.own[0], 3);
    n.own[3] = w.offset;
    rows(n.parent, n.own[0], n.world[0], 4);
    std::copy_n(n.parent[1].v, 4, vf9);
}

// chains.md §6 from the two angles of the direction, which the caller may have.
void limits(ByteSpan ram, Node& n, Block& w, u32 l, u32 flags, u32 vf9[4]) {
    const auto f32 = [&](u32 at) { return rd32(ram, l + at); };
    u32 y, z;
    angles(w.way, y, z);
    if (flags & 1) {
        const u32 a = ee::sub(y, f32(0x34)), b = ee::sub(z, f32(0x3C));
        const u32 pa = ee::mul(a, f32(0x30)), pb = ee::mul(b, f32(0x38));
        const u32 q = ee::madd(ee::mul(pa, pa), pb, pb);
        if (lt(kOne, q)) {
            const u32 r = ee::rsqrt(kOne, q);
            y = ee::add(ee::mul(a, r), f32(0x34)), z = ee::add(ee::mul(b, r), f32(0x3C));
        }
    } else {
        if (flags & 0x20) {
            if (lt(y, f32(0x34)))
                y = f32(0x34);
            else if (lt(f32(0x30), y))
                y = f32(0x30);
        }
        if (flags & 0x40) {
            if (lt(z, f32(0x3C)))
                z = f32(0x3C);
            else if (lt(f32(0x38), z))
                z = f32(0x38);
        }
    }
    w.angle.v[1] = y, w.angle.v[2] = z;
    rebuild(n, w, vf9);
    if (flags & 0x80) {
        const u32 s = n.world[0].v[1];
        const u32 k = lt(kZero, s) ? f32(0x40) : f32(0x44);
        n.own[0] = scale3(n.own[0], ee::add(ee::mul(s, k), kOne));
        rows(n.parent, n.own[0], n.world[0], 1); // the other rows come out as they are
    }
    w.tip = axpy(n.world[3], n.world[0], f32(0x2C), false);
}

} // namespace

void chain_limits(std::span<u8> ram, u32 n, u32 w, u32 l, u32 flags) {
    const Mat parent = lm(ram, rd32(ram, n + 0x80) + 0x40);
    Node node{parent, {}, {}};
    Block block = read_le<Block>(ram, w);
    limits(ram, node, block, l, flags, vu0_vf9());
    vec::store_m(ram, n, node.own), vec::store_m(ram, n + 0x40, node.world);
    write_le<Block>(ram, w, block);
}

namespace {
void swing(std::span<u8> ram, const Swing& it, Block& w, u32 vf9[4]);
}

bool chains_begin(std::span<u8> ram, u32 n0, u32 skel, u32 count, u32 v, u32 sp, StepCall call, Swing* later) {
    const Out c{ram, call};
    const u32 side = rd32(ram, skel + 0x174);
    if (count == 0)
        return false;
    if (c(kPadActiveP2, {}) == 0 && rd32(ram, 0x357AD0 + 4 * side) == 0)
        return false;
    const u32 dyn = rd32(ram, 0x357AC8 + 4 * side);
    c(kAlloc, {1, 0x150}); // the scratchpad header; the block itself is W
    const u32 floor_y = rd32(ram, c(kFlowAddr, {side}) + 0x4C);
    wr32(ram, 0x357AC8 + 4 * side, 1);
    wr32(ram, 0x357AD0 + 4 * side, 0);
    const Swing it{n0, skel, count, dyn, floor_y, rd32(ram, rd32(ram, 0x2A9420 + 4 * side) + 0x40) == 0x00120004u, ld(ram, v)};
    if (later) {
        *later = it;
        return true;
    }
    Block w = read_le<Block>(ram, sp + kChainWork);
    swing(ram, it, w, vu0_vf9());
    write_le<Block>(ram, sp + kChainWork, w);
    return true;
}

void chains(std::span<u8> ram, u32 n0, u32 skel, u32 count, u32 v, u32 sp, StepCall call) { chains_begin(ram, n0, skel, count, v, sp, call, nullptr); }

u32 chains_split(ByteSpan ram, const Swing& it, u32 least, Swing* to, u32 most) {
    constexpr u32 kLinks = 256;
    to[0] = it;
    if (it.count > kLinks || it.count < 2 * least)
        return 1;
    bool joined[kLinks + 1] = {}; // a link before this one and one from here on are parent and child
    for (u32 i = 0; i < it.count; i++) {
        const u32 off = rd32(ram, it.n0 + 0x90 * i + 0x80) - it.n0, p = off / 0x90;
        for (u32 k = std::min(i, p) + 1; p < it.count && k <= std::max(i, p); k++)
            joined[k] = true;
    }
    least = std::max(least, (it.count + most - 1) / most);
    u32 n = 0;
    for (u32 k = least; k + least / 2 <= it.count && n + 1 < most; k++)
        if (!joined[k] && k - to[n].from >= least)
            to[n].count = k, to[++n] = it, to[n].from = k;
    return n + 1;
}

void chains_swing(std::span<u8> ram, const Swing& it) {
    Block w{};
    u32 vf9[4] = {}; // the first link sets it, and who comes after the fighter whose this is has its own
    swing(ram, it, w, vf9);
}

namespace {
void swing(std::span<u8> ram, const Swing& it, Block& w, u32 vf9[4]) {
    const auto [n0, skel, count, dyn, floor_y, shown, wind, first] = it;
    w.angle.v[0] = 0;
    {
        const V4 g = scale3(wind, f32(ram, 0x355A0C));
        w.wind = g;
        w.windy = ee::sqrt(acc3(g, g));
    }

    // The frame slots of the collision tests (sp+0 .. sp+0xA0), re-read across the steps.
    V4 slot[11] = {};
    auto S = [&](u32 off) -> V4& { return slot[off / 16]; };

    u32 N = n0 + 0x90 * first, L = rd32(ram, skel + 0x1C8) + 0x60 * first;
    for (u32 i = first; i < count; i++, N += 0x90, L += 0x60) {
        const u32 P = rd32(ram, L + 0x50);
        const u32 flags = ram[P + 0x13];
        const u32 PWa = rd32(ram, N + 0x80) + 0x40;
        if (s16(rd16(ram, P)) == 0x3E8) {
            if (!shown)
                for (u32 r = 0; r < 0x30; r += 0x10)
                    st(ram, N + r, V4{});
            const V4 row1 = ld(ram, PWa + 0x10);
            vec::mat_mul_to(ram, N + 0x40, PWa, N);
            std::copy_n(row1.v, 4, vf9);
            continue;
        }

        // §2 the swing.
        const Mat PW = lm(ram, PWa);
        Node node{PW, lm(ram, N), {}};
        w.offset = node.own[3];
        w.own = {node.own[0], node.own[1], node.own[2], V4{{0, 0, 0, kOne}}};
        rows(PW, w.own[0], w.turn[0], 4);
        w.back = vec::transpose(w.turn);
        std::copy_n(PW[1].v, 4, vf9);
        const u32 L2C = f32(ram, L + 0x2C);
        V4 last; // the link's last tip
        if (dyn == 0) {
            const V4 at[3] = {axpy(node.own[3], node.own[0], L2C, false), w.offset, axpy(node.own[3], node.own[0], k1000, false)};
            V4 to[3];
            rows(PW, at[0], to[0], 3);
            w.root = to[0], w.start = to[1], w.tip = to[1];
            w.tip.v[1] = ee::sub(w.tip.v[1], f32(ram, L + 0x20));
            w.tip = lerp(to[2], w.tip, f32(ram, L + 0x28));
            w.way = norm(vec::vec_mat(w.back, sub4(w.tip, w.start)));
        } else {
            const V4 along = ld(ram, N + 0x40), from = ld(ram, N + 0x70);
            w.root = axpy(from, along, L2C, false);
            w.tip = last = axpy(from, along, k1000, false);
            w.tip = axpy(w.tip, sub4(w.tip, ld(ram, L + 0x10)), f32(ram, L + 0x24), false);
            w.tip.v[1] = ee::sub(w.tip.v[1], f32(ram, L + 0x20));
            const V4 at[2] = {axpy(node.own[3], node.own[0], k1000, false), w.offset};
            V4 to[2];
            rows(PW, at[0], to[0], 2);
            w.tip = lerp(to[0], w.tip, f32(ram, L + 0x28));
            w.start = to[1];
            const V4 seen[2] = {sub4(w.tip, w.start), w.wind};
            rows(w.back, seen[0], to[0], 2);
            w.wind_way = to[1];
            w.way = lerp(to[1], norm(to[0]), ee::mul(w.windy, f32(ram, L + 0x48)));
        }
        limits(ram, node, w, L, flags, vf9);

        // §3 the floor.
        if ((flags & 8) == 0 && lt(w.tip.v[1], floor_y)) {
            V4 d = sub4(w.tip, w.start);
            d.v[1] = 0;
            d = norm(d);
            const u32 h = ee::sub(floor_y, w.start.v[1]);
            const u32 r = ee::sqrt(ee::msub(ee::mul(L2C, L2C), h, h));
            d = scale3(d, r);
            d.v[1] = h;
            w.way = vec::vec_mat(w.back, d);
            angles(w.way, w.angle.v[1], w.angle.v[2]);
            rebuild(node, w, vf9);
            last = axpy(node.world[3], node.world[0], k1000, false);
            w.tip = axpy(node.world[3], node.world[0], L2C, false);
        }

        // §4 the collision list.
        u32 hit = 0;
        const u32 C = rd32(ram, L + 0x4C);
        if (C != 0) {
            const s32 cnt = s32(rd32(ram, C + 4));
            for (s32 k = 0; k < cnt; k++) {
                const u32 E = rd32(ram, C + 8 + 4 * u32(k));
                const Mat M2 = lm(ram, E + 0x60);
                const Mat M3 = dyn != 0 ? lm(ram, E + 0xA0) : M2;
                const V4 Sc = ld(ram, E + 0x10), Tc = ld(ram, E);
                std::copy_n(M2[1].v, 4, vf9);
                const u32 type = rd32(ram, E + 0x124);
                u32 r = 0;
                auto finish = [&](const V4& x) { w.tip = vec::vec_mat(lm(ram, E + 0x20), x); };
                // §4.1 step 8 (and §4.3 step 5): the bounce vector at sp+0x40.
                auto bounce = [&](u32 K, u32 K2) {
                    V4& a = S(0x40);
                    V4& b = S(0x50);
                    const u32 a2 = acc3(a, a);
                    if (eq(a2, kZero))
                        a = b;
                    else
                        a = scale3(a, ee::div(acc3(b, a), a2));
                    b = sub4(b, a);
                    const u32 pa = ee::mul(K, acc3(a, a)), pb = acc3(b, b);
                    V4 x = scale3(a, K2);
                    a = x;
                    if (lt(pa, pb)) {
                        x = axpy(a, b, ee::sub(kOne, ee::sqrt(ee::div(pa, pb))), true);
                        a = x;
                    }
                    a = mul4(x, Sc);
                };
                // §4.2 the segment test.
                auto segment = [&]() -> u32 {
                    if (type == 3 && lt(S(0x10).v[1], kZero))
                        return 0;
                    const u32 K = f32(ram, 0x355A10), K3 = f32(ram, 0x355A18);
                    const V4 A2 = vec::vec_mat(M2, w.tip);
                    const V4 B2 = vec::vec_mat(M3, w.root);
                    S(0x60) = A2;
                    S(0x70) = B2;
                    if (outside({A2, B2}))
                        return 0;
                    const V4 D2 = sub4(A2, B2);
                    S(0x80) = D2;
                    const u32 bb = acc3(B2, B2);
                    if (lt(bb, kOne)) {
                        V4 H = mul4(B2, Sc);
                        const V4 Dt = mul4(D2, Tc);
                        S(0x90) = H;
                        S(0xA0) = Dt;
                        u32 vdot;
                        V4 vec_;
                        if (eq(acc3(H, H), kZero)) {
                            const V4 old = S(0x90);
                            S(0x90) = Dt;
                            vdot = kZero;
                            vec_ = sub3(H, old);
                        } else {
                            vdot = acc3(Dt, H);
                            const V4 pr = scale3(H, ee::div(vdot, ee::neg(acc3(H, H))));
                            S(0x90) = pr;
                            vec_ = add3(pr, S(0xA0));
                        }
                        S(0xA0) = vec_;
                        const u32 a = ee::mul(acc3(S(0x90), S(0x90)), K), b = acc3(S(0xA0), S(0xA0));
                        const u32 f = ee::sqrt(ee::div(a, b));
                        const bool neg = lt(vdot, kZero);
                        u32 r0 = neg ? 1 : 0;
                        V4 X = scale3(S(0x90), neg ? ee::neg(K3) : K3);
                        if (lt(a, b))
                            X = axpy(X, S(0xA0), ee::sub(kOne, f), true);
                        X = add4(mul4(X, Sc), S(0x70));
                        S(0x60) = X;
                        const u32 x2 = acc3(X, X);
                        const u32 inv = ee::rsqrt(kOne, x2);
                        if (eq(x2, kZero))
                            return 0;
                        if (lt(x2, kOne)) {
                            X = scale3(X, inv);
                            r0 = 1;
                        }
                        finish(X);
                        return r0;
                    }
                    const u32 vdot = acc3(B2, D2);
                    if (le(kZero, vdot))
                        return 0;
                    const u32 kk = ee::sub(bb, kOne);
                    const u32 w2 = acc3(D2, D2);
                    const u32 disc = ee::msub(ee::mul(vdot, vdot), w2, kk);
                    const u32 sq = ee::sqrt(disc);
                    if (le(disc, kZero))
                        return 0;
                    const V4 Dt = mul4(D2, Tc);
                    S(0xA0) = Dt;
                    const u32 t = ee::div(ee::sub(ee::neg(vdot), sq), w2);
                    const u32 u = ee::sub(kOne, t);
                    if (le(u, kZero))
                        return 0;
                    const V4 Hc = axmy3(A2, D2, u);
                    S(0x70) = Hc;
                    const V4 H = mul4(Hc, Sc);
                    S(0x90) = H;
                    const u32 hv = acc3(Dt, H);
                    const V4 pr = scale3(H, ee::div(hv, ee::neg(acc3(H, H))));
                    S(0x90) = pr;
                    const V4 vec_ = add3(pr, Dt);
                    S(0xA0) = vec_;
                    const u32 a = ee::mul(acc3(S(0x90), S(0x90)), K), b = acc3(vec_, vec_);
                    V4 X = scale3(S(0x90), ee::neg(K3));
                    const u32 ab = ee::div(a, b);
                    if (lt(a, b))
                        X = axpy(X, S(0xA0), ee::sub(kOne, ee::sqrt(ab)), true);
                    X = mul4(X, Sc);
                    S(0x90) = X;
                    finish(axpy(Hc, X, u, true));
                    return 1;
                };

                if (type == 0 || type == 3) { // §4.1
                    const u32 K = f32(ram, 0x355A10), K2 = f32(ram, 0x355A14);
                    const V4 A = vec::vec_mat(M2, w.tip);
                    const V4 B = vec::vec_mat(M3, w.root);
                    const V4 C0 = vec::vec_mat(M2, w.start);
                    S(0x00) = A, S(0x10) = B, S(0x20) = C0;
                    r = [&]() -> u32 {
                        if (outside({A, B, C0}))
                            return 0;
                        const V4 D = sub4(A, B);
                        S(0x30) = D;
                        const V4 Ec = sub4(C0, B);
                        S(0x50) = Ec;
                        const V4 nrm = vec::cross_vu(D, Ec);
                        S(0x40) = nrm;
                        const u32 n2 = acc3(nrm, nrm);
                        if (eq(n2, kZero))
                            return segment();
                        const u32 d = acc3(nrm, C0);
                        S(0x40) = scale3(nrm, ee::div(d, n2));
                        if (le(kOne, ee::rsqrt(ee::abs(d), n2)))
                            return 0;
                        const u32 bb = acc3(B, B), aa = acc3(A, A), cc = acc3(C0, C0);
                        const u32 ba = acc3(B, A), bc = acc3(B, C0), ac = acc3(A, C0);
                        const u32 p = ee::sub(ee::add(bb, aa), ee::add(ba, ba));
                        if (eq(p, kZero))
                            return segment();
                        const u32 q2 = ee::add(bc, bc);
                        if (eq(ee::sub(ee::add(bb, cc), q2), kZero))
                            return segment();
                        if (le(cc, kOne) || lt(bb, kOne))
                            return segment();
                        u32 t0 = ee::mul(bb, cc);
                        const u32 e = ee::sub(bc, ac);
                        u32 g = ee::sub(cc, kOne);
                        t0 = ee::sub(t0, bb);
                        const u32 e2 = ee::mul(e, e);
                        u32 qa = ee::mul(g, p);
                        const u32 b2 = ee::mul(bc, bc);
                        t0 = ee::sub(t0, cc);
                        const u32 h = ee::sub(ba, bb);
                        u32 m = ee::sub(bc, kOne);
                        qa = ee::sub(qa, e2);
                        g = ee::mul(g, h);
                        m = ee::mul(m, e);
                        t0 = ee::sub(t0, b2);
                        const u32 qb = ee::add(g, m);
                        const u32 qc = ee::add(t0, q2);
                        u32 s;
                        if (eq(qa, kZero)) {
                            if (eq(qb, kZero))
                                return 0; // hit unchanged
                            s = ee::div(ee::neg(qc), ee::add(qb, qb));
                        } else {
                            const u32 disc = ee::sub(ee::mul(qb, qb), ee::mul(qa, qc));
                            if (le(disc, kZero))
                                return segment();
                            s = ee::div(ee::sub(ee::neg(qb), ee::sqrt(disc)), qa);
                        }
                        if (le(kOne, s))
                            return 0;
                        const V4 Bp = axpy(S(0x10), S(0x30), s, true);
                        S(0x10) = Bp;
                        const V4 Q = sub3(Bp, S(0x20));
                        S(0x40) = Q;
                        const u32 u = acc3(S(0x20), Q);
                        if (le(kZero, u))
                            return 0;
                        const u32 q2n = acc3(Q, Q);
                        if (!le(kZero, q2n))
                            return segment();
                        if (lt(s, kZero))
                            return 0;
                        const V4 Sx = axpy(S(0x20), Q, ee::div(ee::neg(u), q2n), true);
                        S(0x40) = Sx;
                        if (type == 3 && lt(Sx.v[1], kZero))
                            return 0;
                        S(0x40) = mul4(Sx, Sc);
                        S(0x50) = mul4(S(0x30), Tc);
                        bounce(K, K2);
                        S(0x00) = axpy(S(0x10), S(0x40), ee::sub(kOne, s), true);
                        finish(S(0x00));
                        return 1;
                    }();
                } else if (type == 1) { // §4.3
                    const u32 K = f32(ram, 0x355A1C), K2 = f32(ram, 0x355A20);
                    S(0x00) = vec::vec_mat(M2, w.tip);
                    S(0x10) = vec::vec_mat(M3, w.root);
                    S(0x20) = vec::vec_mat(M2, w.start);
                    r = [&]() -> u32 {
                        if (le(xz2(S(0x00)), kOne))
                            return 0;
                        const u32 b = xz2(S(0x10));
                        u32 kk;
                        if (lt(kOne, b)) {
                            const u32 inv = ee::rsqrt(kOne, b);
                            S(0x10).v[2] = ee::mul(S(0x10).v[2], inv);
                            S(0x10).v[0] = ee::mul(S(0x10).v[0], inv);
                            kk = kZero;
                        } else {
                            kk = ee::sub(b, kOne);
                        }
                        const V4 D = sub4(S(0x00), S(0x10));
                        S(0x30) = D;
                        const u32 dd = xz2(D);
                        if (eq(dd, kZero))
                            return 0;
                        const u32 vv = ee::madd(ee::mul(S(0x10).v[0], D.v[0]), S(0x10).v[2], D.v[2]);
                        const u32 sq = ee::sqrt(ee::sub(ee::mul(vv, vv), ee::mul(dd, kk)));
                        const u32 t = ee::div(ee::add(ee::neg(vv), sq), dd);
                        if (le(kOne, t))
                            return 0;
                        const V4 Bp = axpy(S(0x10), D, t, true);
                        S(0x10) = Bp;
                        S(0x40) = mul4(Bp, Sc);
                        S(0x50) = sub4(Bp, S(0x20));
                        if (eq(S(0x50).v[1], kZero)) {
                            S(0x40).v[0] = kZero, S(0x40).v[1] = kOne, S(0x40).v[2] = kZero;
                        } else {
                            const u32 num = ee::madd(ee::mul(S(0x40).v[0], S(0x50).v[0]), S(0x40).v[2],
                                                     S(0x50).v[2]);
                            S(0x40).v[1] = ee::div(num, S(0x50).v[1]);
                        }
                        S(0x50) = mul4(D, Tc);
                        bounce(K, K2);
                        V4 x = axpy(S(0x10), S(0x40), ee::sub(kOne, t), true);
                        const u32 q = xz2(x);
                        if (lt(kOne, q)) {
                            const u32 inv = ee::rsqrt(kOne, q);
                            x.v[2] = ee::mul(x.v[2], inv);
                            x.v[0] = ee::mul(x.v[0], inv);
                        }
                        S(0x00) = x;
                        finish(x);
                        return 1;
                    }();
                } else {
                    continue;
                }
                hit = (hit | r) != 0 ? 1 : 0;
            }
        }

        // §5 after the list.
        if (hit != 0) {
            w.way = norm(vec::vec_mat(w.back, sub4(w.tip, w.start)));
            angles(w.way, w.angle.v[1], w.angle.v[2]);
            rebuild(node, w, vf9);
            w.tip = axpy(node.world[3], node.world[0], L2C, false);
        }
        limits(ram, node, w, L, flags, vf9);
        if (dyn == 0)
            last = axpy(node.world[3], node.world[0], k1000, false);
        st(ram, L + 0x10, last);
        vec::store_m(ram, N, node.own), vec::store_m(ram, N + 0x40, node.world);
    }
}
} // namespace

} // namespace t4r::fight
