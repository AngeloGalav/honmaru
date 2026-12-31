// The replay's slow motion (J8.5), ported from docs/specs/replay_motion.md.

#include "fight/replay.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "fight/vec4.h"
#include "sdk/rand.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kFilm = 0x2DFBB8, kOne = 0x3F800000, kHalf = 0x3F000000;
constexpr u32 kPoses = 0x2DFEE8, kRoots = 0x2E0050, kHands = 0x2DFE78; // the film's present moment
constexpr u32 kStep = 0x50, kPose = 0xB0, kRoot = 0x14, kBone = 0x90;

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
void copy(std::span<u8> ram, u32 to, u32 from, u32 n) {
    for (u32 k = 0; k < n; k += 4)
        wr32(ram, to + k, rd32(ram, from + k));
}
void fill(std::span<u8> ram, u32 at, u32 n) {
    for (u32 k = 0; k < n; k += 4)
        wr32(ram, at + k, 0);
}
bool replaying(ByteSpan ram) {
    const u32 now = rd32(ram, kFilm + 4);
    return now == kFilm + 0x8C || now == kFilm + 0xCC;
}
// The film's reader (+0x20 its object, +0x24 its routine): a record of the moment `at`; 0 when there is none.
u32 read_film(const Out& out, u32 film, u32 at, u32 rec) {
    const u32 self = film + u32(half(out.ram, film + 0x20));
    return out(rd32(out.ram, film + 0x24), {self, at, rec});
}

} // namespace

u32 film_next(std::span<u8> ram, StepCall call, u32 film, u32 sp) {
    wr32(ram, sp, rd32(ram, film + 0xC) + 1);
    Out{ram, call}(0x268CB0, {film, sp});
    return rd32(ram, film + 8) + rd32(ram, sp) * kStep;
}

void replay_frame(std::span<u8> ram, StepCall call, u32 force, u32 sp) {
    const Out out{ram, call};
    const u32 p[2] = {rd32(ram, 0x2A9420), rd32(ram, 0x2A9424)};
    const u32 next = sp + 0x20, next_root = sp + 0x190, held = sp + 0x1C0, held_root = sp + 0x330;
    out(0x267498, {next, 2, 0x168, 0x10});
    out(0x267498, {next_root, 3, 0x30, 0x10});
    const u32 film = rd32(ram, kFilm);
    const F t = real(ram, rd32(ram, kFilm + 4) + 0x18);
    F held_t = t; // of the fighter whose move is held on every other frame
    out(0x2075F8);
    const auto whole = [&](u32 least) { return rd32(ram, film + 0xC) == rd32(ram, film + 0x14) || !(real(ram, least) < t); };
    const auto holds = [&](u32 f) { return rd16(ram, rd32(ram, f + 0xC0) + 0x14) == 0x3875; };
    const auto ending = [&] { return word(ram, film + 4) - 2 < word(ram, rd32(ram, kFilm + 4) + 0xC); };
    if (replaying(ram)) {
        for (u32 rec : {kPoses, kRoots, kHands})
            read_film(out, film, out(0x267730, {film}), rec);
        out(0x269878, {kHands, p[0], p[1]});
        if (whole(0x354B80)) {
            for (u32 f : p)
                out(0x269F80, {kPoses, f});
        } else {
            for (u32 rec : {next, next_root})
                read_film(out, film, out(0x267770, {film}), rec);
            for (u32 i = 0; i < 2; i++) {
                const u32 pose = 8 + kPose * i, root = 8 + kRoot * i;
                if (holds(p[i])) {
                    out(0x267498, {held, 2, 0x168, 0x10});
                    out(0x267498, {held_root, 3, 0x30, 0x10});
                    if (ending()) {
                        out(0x269F80, {kPoses, p[i]});
                        continue;
                    }
                    // The film holds this move's odd or even frames only: from the last to the next in two halves.
                    const u32 n = rd32(ram, film + 0xC);
                    const bool first = rd32(ram, 0x356068) == (n & 1);
                    const u32 at = first ? sp + 0x360 : sp + 0x364;
                    wr32(ram, at, first ? n + 2 : n - 1);
                    out(0x268CB0, {film, at});
                    const u32 step = rd32(ram, film + 8) + rd32(ram, at) * kStep;
                    out(0x267608, {step, held});
                    out(0x267608, {step, held_root});
                    copy(ram, (first ? next : kPoses) + pose, held + pose, kPose);
                    copy(ram, (first ? next_root : kRoots) + root, held_root + root, kRoot);
                    held_t = t * F::raw(kHalf);
                    if (!first)
                        held_t = held_t + F::raw(kHalf);
                    out(0x26A1F8, {p[i], kPoses, next}, {held_t.bits});
                } else {
                    out(0x26A1F8, {p[i], kPoses, next}, {t.bits});
                }
                out(0x1D59D8, {p[i] + 0xDD0});
            }
        }
    }
    const auto drawn = [&](u32 i) { return force != 0 || out(0x215E60, {0x40, i}) != 0; };
    for (u32 i = 0; i < 2; i++)
        if (drawn(i))
            out(0x1839E0, {p[i]});
    if (replaying(ram)) {
        const bool all = whole(0x354B84);
        for (u32 f : p) {
            const bool hold = !all && holds(f);
            if (all || (hold && ending()))
                out(0x26A198, {kRoots, f});
            else
                out(0x26A598, {f, kRoots, next_root, kPoses, next}, {(hold ? held_t : t).bits});
        }
    }
    for (u32 i = 0; i < 2; i++) {
        if (!drawn(i))
            continue;
        out(0x182B08, {p[i]});
        if (out(0x26AC98) == 0) {
            out(0x193800, {rd32(ram, p[i] + 0xF08), p[i] + 0x660});
        } else {
            out(0x182B08, {p[i]});
            out(0x26AC20, {p[i]});
        }
    }
    out(0x26AC88);
    if (out(0x197A48) != 0)
        wr32(ram, 0x356068, rd32(ram, 0x356068) ^ 1);
}

void replay_bones(std::span<u8> ram, StepCall call, u32 t, u32 f, u32 now, u32 next, u32 sp) {
    const Out out{ram, call};
    const u32 q0 = sp, q1 = sp + 0x10, m0 = sp + 0x20, m1 = sp + 0x60;
    const u32 off = 8 + kPose * u32(half(ram, f + 0x3C)), bones = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    // Bones 5 and 9 and their children 6 and 10. When the blend turns one over (its x axis against the first
    // frame's), the child is blended in the parent's space and taken back out of it.
    struct Pair {
        u32 a, b, back;
        bool over;
    } pair[2] = {{sp + 0xA0, sp + 0xE0, sp + 0x1A0, false}, {sp + 0x120, sp + 0x160, sp + 0x1E0, false}};
    const auto slerp = [&] { out(0x252D38, {q0, q0, q1}, {t}); };
    for (u32 k = 0; k < 22; k++) {
        out(0x269F20, {now + off + 8 * k, q0});
        if (k != 0) {
            out(0x269F20, {next + off + 8 * k, q1});
            if (k == 5 || k == 9) {
                Pair& e = pair[k == 9];
                out(0x252C28, {e.a, q0});
                out(0x252C28, {e.b, q1});
                slerp();
                if (F::raw(out(0x1D4F78, {e.a + 0x10, e.b + 0x10})) < F()) {
                    out(0x252C28, {e.back, q0});
                    e.over = true;
                    out(0x1D58F0, {e.back, e.back});
                }
            } else if ((k == 6 || k == 10) && pair[k == 10].over) {
                const Pair& e = pair[k == 10];
                out(0x252C28, {m0, q0});
                out(0x252C28, {m1, q1});
                out(0x1D57C0, {m0, e.a, m0});
                out(0x1D57C0, {m1, e.b, m1});
                out(0x252FE0, {q0, m0});
                out(0x252FE0, {q1, m1});
                slerp();
                out(0x252C28, {m0, q0});
                out(0x1D57C0, {m0, e.back, m0});
                out(0x252FE0, {q0, m0});
            } else {
                slerp();
            }
        }
        out(0x252C28, {bones + kBone * k, q0});
    }
}

void replay_root(std::span<u8> ram, StepCall call, u32 t, u32 f, u32 root0, u32 root1, u32 now, u32 next, u32 sp) {
    const Out out{ram, call};
    const u32 q0 = sp, q1 = sp + 0x10, a = sp + 0x20, b = sp + 0x60, m = sp + 0xA0, ra = sp + 0xE0, rb = sp + 0x120, back = sp + 0x160,
              child = sp + 0x1A0;
    const u32 who = u32(half(ram, f + 0x3C)), root = f + 0xDD0, bones = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    const F to = F::raw(t), from = F::raw(kOne) - to;
    now += 8 + kPose * who;
    next += 8 + kPose * who;
    const auto slerp = [&] { out(0x252D38, {q0, q0, q1}, {t}); };
    out(0x269F20, {now, q0});
    out(0x269F20, {next, q1});
    out(0x1D59D8, {a});
    out(0x1D59D8, {b});
    out(0x252C28, {a, q0});
    out(0x252C28, {b, q1});
    out(0x26A120, {root0 + 8 + kRoot * who, ra});
    out(0x26A120, {root1 + 8 + kRoot * who, rb});
    out(0x1D57C0, {a, ra, a});
    out(0x1D57C0, {b, rb, b});
    const auto place = [&] {
        out(0x1D59D8, {m});
        out(0x252C28, {m, q0});
        out(0x1D5990, {bones, m});
    };
    if (F::raw(out(0x1D4F78, {a, b})) < F()) { // turned over: the body stays, its two children turn
        out(0x1D58F0, {back, a});
        out(0x1D57C0, {back, back, b});
        out(0x252FE0, {q0, a});
        place();
        for (u32 k : {1u, 13u}) {
            out(0x269F20, {now + 8 * k, q0});
            out(0x269F20, {next + 8 * k, q1});
            out(0x252C28, {child, q1});
            out(0x1D57C0, {child, back, child});
            out(0x252FE0, {q1, child});
            slerp();
            out(0x252C28, {bones + kBone * k, q0});
        }
    } else {
        out(0x252FE0, {q0, a});
        out(0x252FE0, {q1, b});
        slerp();
        place();
    }
    out(0x1D59D8, {root});
    for (u32 k = 0x30; k < 0x3C; k += 4)
        put(ram, root + k, real(ram, a + k) * from + real(ram, b + k) * to);
}

void replay_rig(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const u32 rig = rd32(ram, f + 0xF08), bones = rd32(ram, rig + 0x18C);
    const u32 port = rd16(ram, f + 0x3E);
    out(0x207B80, {rd32(ram, rig + 0x174), rd32(ram, rig + 0x188) + 0x70});
    if (!replaying(ram))
        return;
    const s32 n = word(ram, rig + 0x17C);
    const u32 turns = rd32(ram, rig + 0x1A0) + 0x534;
    for (s32 i = 0; i < n; i++)
        out(0x18D9E0, {bones + 0x3E70 + kBone * u32(i), turns + 12 * u32(i)});
    for (u32 step : {0x183B88u, 0x1842F8u, 0x2586A8u, 0x1897D0u})
        out(step, {f});
    out(0x251E30, {port, bones});
}

void replay_world(std::span<u8> ram, StepCall call, u32 f, u32 sp) {
    const Out out{ram, call};
    const u32 who = u32(half(ram, f + 0x3C)), bones = rd32(ram, rd32(ram, f + 0xF08) + 0x18C), rec = 0x1CE6DA0 + 0x54 * who;
    for (u32 k = 0; k < 21; k++)
        if (const u32 b = bones + kBone * k; k != 17)
            out(0x1D57C0, {b + 0x40, rd32(ram, b + 0x80) + 0x40, b});
    const auto floor = [&](u32 at, u32 point, u32 to) { wr32(ram, rec + to, out(0x18AC68, {rec + at, point, 1})); };
    floor(0, bones + 0xDF0, 4);
    floor(0xC, bones + 0xF10, 0x10);
    floor(0x18, bones + 0x4F0, 0x1C);
    floor(0x24, bones + 0x730, 0x10); // the original's: the second one's height again, not its own
    floor(0x30, bones + 0x220, 0x34);
    copy(ram, sp, 0x1CE6E50 + 0x10 * who, 0x10);
    out(0x1D5750, {sp, bones + 0x280, sp});
    floor(0x3C, sp, 0x40);
    floor(0x48, f + 0xE40, 0x4C);
}

void replay_cloth(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const u32 rig = rd32(ram, f + 0xF08), cloth = rig != 0 ? rd32(ram, rig + 0x1BC) : 0;
    if (word(ram, 0x2E0750) >= 0 || cloth == 0)
        return;
    out(0x26AB18, {f, rd32(ram, rd32(ram, kFilm) + 4) - 1});
    out(0x193AB8, {cloth});
}

void replay_cloth_points(std::span<u8> ram, u32 f, u32 frame) {
    const u32 rig = rd32(ram, f + 0xF08), cloth = rig != 0 ? rd32(ram, rig + 0x1BC) : 0;
    if (cloth == 0)
        return;
    const u32 who = u32(half(ram, f + 0x3C)), body = rd32(ram, cloth + 0x1C);
    u32 from = 0x1D840C0 + 0x57E40 * who + 0x4B0 * ((rd32(ram, 0x2E0748 + 4 * who) - (frame - 300)) % 300);
    u32 node = rd32(ram, body + 0x24);
    for (s32 i = 0; i < word(ram, body + 0x1C); i++, from += 12, node += 0x60) {
        for (u32 at : {node, node + 0x30}) {
            copy(ram, at, from, 12);
            wr32(ram, at + 12, kOne);
        }
        fill(ram, node + 0x20, 16);
    }
}

void cloth_normals(std::span<u8> ram, u32 cloth) {
    using vec::V4;
    const auto load = [&](u32 a) { return vec::load(ByteSpan(ram), a & ~15u); };
    const auto store = [&](u32 a, const V4& v) { vec::store(ram, a & ~15u, v); };
    const auto lanes = [](const V4& a, const V4& b, auto op) {
        V4 r;
        for (int i = 0; i < 4; i++)
            r.v[i] = op(a.v[i], b.v[i]);
        return r;
    };
    const auto add = [&](const V4& a, const V4& b) { return lanes(a, b, [](u32 x, u32 y) { return ee::add(x, y); }); };
    const auto sub = [&](const V4& a, const V4& b) { return lanes(a, b, [](u32 x, u32 y) { return ee::sub(x, y); }); };
    const u32 body = rd32(ram, cloth + 0x1C);
    const auto through = [&](u32 at) { // a point through the body's matrix
        const u32 m = rd32(ram, body + 8);
        const V4 p = load(at), r[4] = {load(m), load(m + 0x10), load(m + 0x20), load(m + 0x30)};
        V4 v;
        for (int i = 0; i < 4; i++)
            v.v[i] = ee::madd(ee::madd(ee::madd(ee::mul(r[0].v[i], p.v[0]), r[1].v[i], p.v[1]), r[2].v[i], p.v[2]), r[3].v[i], p.v[3]);
        return v;
    };
    const u32 fixed = rd32(ram, body + 0x18), loose = rd32(ram, body + 0x24);
    const s32 fixed_n = word(ram, body + 0xC), loose_n = word(ram, body + 0x1C);
    u32 w = 0; // the cross product leaves the register's w: the last point's
    for (s32 i = 0; i < fixed_n; i++) {
        const u32 n = fixed + 0x60 * u32(i);
        const V4 v = through(rd32(ram, body + 0x10) + 16 * u32(i));
        for (u32 at : {0u, 0x40u, 0x30u})
            store(n + at, v);
        fill(ram, n + 0x20, 16);
        w = v.v[3];
    }
    for (s32 i = 0; i < fixed_n; i++)
        fill(ram, fixed + 0x60 * u32(i) + 0x10, 16);
    for (s32 i = 0; i < loose_n; i++)
        fill(ram, loose + 0x60 * u32(i) + 0x10, 16);
    // Each strip {count, turned, last; nodes...}: every triangle's normal onto its three nodes.
    for (u32 at = rd32(ram, body + 0x38);;) {
        const u32 a = rd32(ram, at + 4), b = rd32(ram, at + 8);
        bool even = ram[at + 2] == 0;
        const bool last = ram[at + 3] != 0;
        V4 left = load(even ? a : b), right = load(even ? b : a), d0{}, d1{};
        (even ? d0 : d1) = even ? sub(left, right) : sub(right, left);
        V4 na = load(a + 0x10), nb = load(b + 0x10);
        const s32 n = half(ram, at) - 2;
        at += 12;
        for (s32 i = 0; i < n; i++, at += 4) {
            const u32 node = rd32(ram, at);
            if (even) {
                left = load(node);
                d1 = sub(right, left);
            } else {
                right = load(node);
                d0 = sub(left, right);
            }
            even = !even;
            V4 normal = vec::cross_vu(d0, d1);
            normal.v[3] = w;
            const V4 nc = load(node + 0x10);
            store(rd32(ram, at - 8) + 0x10, add(na, normal));
            na = add(nb, normal);
            nb = add(nc, normal);
        }
        store(rd32(ram, at - 8) + 0x10, na);
        store(rd32(ram, at - 4) + 0x10, nb);
        if (last)
            break;
    }
    const auto unit = [&](u32 first, s32 n) {
        for (s32 i = 0; i < n; i++) {
            const u32 v = first + 0x60 * u32(i) + 0x10;
            const F x = real(ram, v), y = real(ram, v + 4), z = real(ram, v + 8);
            const F k = ee::rsqrt(F::raw(kOne), ee::madd(ee::madd(x * x, y, y), z, z));
            put(ram, v, x * k);
            put(ram, v + 4, y * k);
            put(ram, v + 8, z * k);
            wr32(ram, v + 12, 0);
        }
    };
    unit(fixed, fixed_n);
    unit(loose, loose_n);
    for (s32 i = 0; i < fixed_n; i++) // the fixed nodes' own normals
        store(fixed + 0x60 * u32(i) + 0x10, through(rd32(ram, body + 0x14) + 16 * u32(i)));
    for (u32 l = rd32(ram, cloth + 0x14);; l += 8) { // what else follows a node: {part, node, where to}
        const s32 part = half(ram, l), node = half(ram, l + 2), to = word(ram, l + 4);
        if (part < 0 || node < 0 || to < 0)
            break;
        const u32 n = rd32(ram, rd32(ram, cloth + 0x1C + 4 * u32(part)) + 0x18) + 0x60 * u32(node);
        copy(ram, cloth + u32(to), n + 0x10, 12);
        copy(ram, cloth + u32(to) + 12, n, 12);
    }
}

void replay_events(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 film = rd32(ram, kFilm);
    out(0x267498, {sp, 1, 0x28, 4});
    if (rd32(ram, rd32(ram, kFilm + 4) + 0x20) != 0) {
        if (read_film(out, film, out(0x267730, {film}), 0x2DFD40) != 0)
            out(0x269A10, {0x2DFD40});
        if (read_film(out, film, out(0x267730, {film}), 0x2DFD78) != 0)
            out(0x269CE8, {0x2DFD78});
    }
    if (read_film(out, film, out(0x267730, {film}), sp) != 0)
        out(0x20D420, {sp});
}

void replay_sounds(std::span<u8> ram, StepCall call, u32 list) {
    for (u32 i = 0; i < rd32(ram, list + 8); i++) {
        const u32 e = list + 0xC + 0x14 * i;
        Out{ram, call}(0x224758, {rd16(ram, e), rd32(ram, e + 4), rd32(ram, e + 8), 0}, {rd32(ram, e + 0xC), rd32(ram, e + 0x10)});
    }
}

void replay_sparks(std::span<u8> ram, StepCall call, u32 list) {
    for (u32 i = 0; i < rd32(ram, list + 8); i++) {
        const u32 e = list + 0xC + 0x28 * i;
        if (const u32 how = rd32(ram, e); how < 3)
            Out{ram, call}(how == 0 ? 0x23C178 : how == 1 ? 0x23BFF8 : 0x23F100, {rd32(ram, e + 4), e + 8});
    }
}

void debris(std::span<u8> ram, StepCall call, u32 kind, u32 at, u32 sp) {
    const Out out{ram, call};
    const u32 turn = sp + 0x10;
    if (kind >= 30)
        return;
    out(0x269180, {kind, at, 2});
    for (u32 k = 0; k < 3; k++)
        put(ram, sp + 4 * k, num(word(ram, at + 4 * k)));
    wr32(ram, sp + 12, kOne);
    fill(ram, turn, 16);
    wr32(ram, turn + 4, out(0x297EA8, {}, {num(half(ram, at + 0x10)).bits, num(half(ram, at + 0x14)).bits}));
    const u32 rec = out(0x23F608, {kind});
    if (rec == 0)
        return;
    if (!replaying(ram))
        out(0x226D98, {ram[rec + 0x31]});
    out(0x23EA40, {rec, sp, turn});
}

u32 debris_model(std::span<u8> ram, u32 id) { // a binary search, by the word +0x134
    u32 low = 0, high = rd32(ram, 0x357994);
    while (low < high) {
        const u32 mid = (low + high) >> 1, at = rd32(ram, 0x357990) + 0x140 * mid;
        const s32 d = s32(id - rd32(ram, at + 0x134));
        if (d == 0)
            return at;
        (d < 0 ? high : low) = d < 0 ? mid : mid + 1;
    }
    return 0;
}

void nodes_make_room(std::span<u8> ram, StepCall call, s32 n) {
    if (s32(Out{ram, call}(0x233510)) >= n || word(ram, 0x35726C) < n)
        return;
    for (u32 at = rd32(ram, 0x1CD7B64); at != 0; at = rd32(ram, at + 4))
        if (const u32 flags = rd32(ram, at + 0x18); (flags & 0x4000000) != 0)
            wr32(ram, at + 0x18, flags | 0x10000);
}

void debris_end(std::span<u8> ram, u32 node) {
    const u32 piece = rd32(ram, node + 0x14), n = rd32(ram, 0x1CDE5AC) - 1;
    ram[piece + 0xA6] = 0;
    wr32(ram, 0x1CDE5AC, n);
    wr32(ram, 0x1CDE5B0 + 4 * n, piece);
}

// A node of the record's list with a piece of its own, copied from the model's; 0 when either has run out.
static u32 debris_node(std::span<u8> ram, StepCall call, u32 rec, u32 piece, u32 flags, u32 sp) {
    const Out out{ram, call};
    const u32 node = out(0x233620, {out(0x23A290, {rd32(ram, rec)})});
    if (node == 0)
        return 0;
    const u32 used = rd32(ram, 0x1CDE5AC);
    const u32 own = used < rd32(ram, 0x1CDE5A4) ? rd32(ram, 0x1CDE5B0 + 4 * used) : 0;
    if (used < rd32(ram, 0x1CDE5A4))
        wr32(ram, 0x1CDE5AC, used + 1);
    if (own == 0) {
        wr32(ram, node + 0x18, rd32(ram, node + 0x18) | 0x10000);
        return 0;
    }
    wr32(ram, node + 0x10, 0x23E9B8);
    wr32(ram, node + 0x14, own);
    wr32(ram, node + 0x18, flags);
    copy(ram, own, piece, 0xC0);
    ram[own + 0xA6] = 1;
    copy(ram, node + 0x20, sp, 0x90);
    wr32(ram, node + 0xA4, own);
    return node;
}

// The middle of a piece in the world: its own point (+0x84) through its matrix.
static void piece_middle(std::span<u8> ram, u32 own, const vec::Mat& m) {
    const vec::V4 middle = vec::load(ram, rd32(ram, own + 0x84));
    vec::V4 to{{0, 0, 0, kOne}};
    for (u32 k = 0; k < 3; k++) {
        const auto by = [&](u32 row) { return F::raw(m[row].v[k]); };
        to.v[k] = (ee::madd(ee::madd(by(0) * F::raw(middle.v[0]), by(1), F::raw(middle.v[1])), by(2), F::raw(middle.v[2])) + by(3)).bits; // times one
    }
    vec::store(ram, own + 0x50, to);
}

// sdk::rot_z_compose, rot_y_compose and rot_x_compose, without the memory between them.
struct Turn {
    F s, c, back;
    explicit Turn(u32 angle) {
        const auto [sine, cosine] = sdk::vu0_sincos(angle);
        s = F::raw(sine), c = F::raw(cosine), back = F::raw(0) - s;
    }
    void z(F& a, F& b) const { const F was = a; a = ee::madd(c * was, back, b), b = ee::madd(s * was, c, b); }
    void y(F& a, F& c_) const { const F was = a; a = ee::madd(s * c_, c, was), c_ = ee::madd(c * c_, back, was); }
    void x(F& b, F& c_) const { const F was = b; b = ee::madd(c * was, back, c_), c_ = ee::madd(s * was, c, c_); }
};
// The matrix turned by the angles at `turn` (z, y, x).
static void turn_by(ByteSpan ram, vec::Mat& m, u32 turn) {
    const Turn z(rd32(ram, turn + 8)), y(rd32(ram, turn + 4)), x(rd32(ram, turn));
    for (vec::V4& row : m) {
        F a = F::raw(row.v[0]), b = F::raw(row.v[1]), c = F::raw(row.v[2]);
        z.z(a, b), y.y(a, c), x.x(b, c);
        row.v[0] = a.bits, row.v[1] = b.bits, row.v[2] = c.bits;
    }
}
// A flying piece's: of one size every way, and at `place`. It turns about two axes only, so most of what the turns multiply is nothing, and that need not be worked
// out as long as the rest is something: then its sign shows nowhere. The same bits.
static vec::Mat piece_matrix(ByteSpan ram, u32 size, u32 turn, u32 place) {
    vec::Mat m = vec::identity();
    for (u32 k = 0; k < 3; k++)
        m[k].v[k] = size;
    const vec::V4 to = vec::load(ram, place);
    const auto plain = [](F v) { return ((v.bits >> 23) & 0xFF) - 87 < 80; }; // from 2^-40 to 2^40: no product of a few of them gets near nothing or the end
    if (rd32(ram, turn + 8) == 0 && plain(F::raw(size)) && (to.v[0] << 1) && (to.v[1] << 1) && (to.v[2] << 1)) {
        const Turn y(rd32(ram, turn + 4)), x(rd32(ram, turn)); // (the third's sine is nothing and its cosine one)
        if (plain(y.s) && plain(y.c) && plain(x.s) && plain(x.c)) {
            const F by = F::raw(size), zero = F::raw(0), deep = y.c * by;
            const F once = F::raw(kOne) * by, side = y.back * once; // by that cosine: the console's product may be one less in its last place
            m[0] = {{(y.c * once).bits, (x.back * side).bits, (x.c * side).bits, 0}};
            m[1] = {{(y.s * zero + y.c * zero).bits, (x.c * once).bits, (x.s * once).bits, 0}};
            m[2] = {{(y.s * by).bits, (x.back * deep).bits, (x.c * deep).bits, 0}};
            m[3] = {{to.v[0], to.v[1], to.v[2], kOne}};
            return m;
        }
    }
    turn_by(ram, m, turn);
    m[3] = vec::add3(m[3], to);
    return m;
}

// A direction from two angles, `size` long.
static vec::V4 toward(F a, F b, F size) {
    const F zero = F::raw(0), one = F::raw(kOne);
    const F ca = F::raw(sdk::cos_poly(a.bits)), cb = F::raw(sdk::cos_poly(b.bits)), flat = ca * size;
    F sa = ee::sqrt(ee::msub(one, ca, ca)), sb = ee::sqrt(ee::msub(one, cb, cb));
    if (a < zero)
        sa.bits ^= 0x80000000u;
    if (b < zero)
        sb.bits ^= 0x80000000u;
    return {{(sb * flat).bits, (sa * size).bits, (cb * flat).bits, 0}};
}

// The first frame of a piece that flies: where it starts, which way, how long.
static void debris_launch(std::span<u8> ram, StepCall call, u32 node, u32 sp) {
    const F half_one = F::raw(kHalf), ten = F::raw(0x41200000);
    const auto at = [&](u32 k) { return real(ram, node + k); };
    const auto some = [&] { return F::raw(sdk::rand_float_0_to_1(ram)) - half_one; };
    if (word(ram, node + 0x18) < 0) { // anywhere around its place
        const F round = real(ram, 0x355874);
        const F a = some() * round, b = some() * round, size = some() * ten;
        vec::store(ram, node + 0x50, vec::mul3(vec::load(ram, node + 0x50), toward(a, b, size)));
    } else {
        for (u32 k = 0x50; k < 0x5C; k += 4) {
            const F by = some() * ten;
            put(ram, node + k, at(k) * by);
        }
    }
    wr32(ram, node + 0x5C, kOne);
    vec::Mat m = vec::identity();
    for (vec::V4& row : m) {
        const vec::V4 size = vec::load(ram, node + 0x30);
        row = vec::mul3(row, size);
    }
    turn_by(ram, m, node + 0x40);
    vec::store_m(ram, sp, m);
    vec::store(ram, node + 0x50, vec::add3(vec::vec_mat(m, vec::load(ram, node + 0x50)), vec::load(ram, node + 0x20)));

    const F a = some() * at(0x78), b = some() * at(0x78);
    copy(ram, node + 0x78, node + 0x6C, 4);
    const F speed = at(0x60) + some() * at(0x64);
    vec::store(ram, node + 0x60, toward(a, b, speed));
    sdk::rot_y_write(ram, sp + 0x40, rd32(ram, node + 0x70));
    sdk::rot_y_compose(ram, sp + 0x40, sp + 0x40, rd32(ram, node + 0x74));
    vec::Mat way = vec::load_m(ram, sp + 0x40);
    for (vec::V4& row : way)
        row = vec::vec_mat(m, row);
    vec::store(ram, node + 0x60, vec::vec_mat(way, vec::load(ram, node + 0x60)));

    const s32 more = s32(Out{ram, call}(0x2A2538)) % (word(ram, node + 0x7C) + 1);
    wr16(ram, node + 0x94, 0);
    wr16(ram, node + 0x96, u16(rd16(ram, node + 0x96) + u32(more)));
    const F frames = num(half(ram, node + 0x96));
    put(ram, node + 0x84, (at(0x84) - at(0x80)) / frames); // the ends become steps a frame
    put(ram, node + 0x8C, (at(0x8C) - at(0x88)) / frames);
    put(ram, node + 0x70, some() * at(0x78));
    put(ram, node + 0x74, some() * at(0x78));
    wr16(ram, node + 0x1C, u16(rd16(ram, node + 0x1C) + 1));
}

// Angles past half a turn come back by a whole one. The original's masks give w a turn when z went under.
static void turn_wrap(std::span<u8> ram, u32 angles) {
    vec::V4 v = vec::load(ram, angles), side{};
    const F most = F::raw(ee::fast::mul(rd32(ram, 0x355888), kOne));
    bool any = false;
    for (u32 k = 0; k < 3; k++) {
        const F x = F::raw(v.v[k]), least = F::raw(most.bits ^ 0x80000000u);
        side.v[k] = x < least ? 0xBF800000 : most < x ? kOne : 0;
        any |= side.v[k] != 0;
    }
    if (!any)
        return;
    side.v[3] = side.v[2] == 0xBF800000 ? side.v[2] : 0;
    for (u32 k = 0; k < 4; k++)
        v.v[k] = ee::msub(F::raw(v.v[k]) + F::raw(0), F::raw(side.v[k]), real(ram, 0x35588C)).bits;
    vec::store(ram, angles, v);
}

void debris_step(std::span<u8> ram, StepCall call, u32 node, u32 sp) {
    const Out out{ram, call};
    const auto at = [&](u32 k) { return real(ram, node + k); };
    const u32 own = rd32(ram, node + 0xA4);
    if (out(0x215E50, {8}) == 0) {
        wr32(ram, node + 0x18, rd32(ram, node + 0x18) | 0x10000);
        return;
    }
    if (half(ram, node + 0x1C) == 0)
        debris_launch(ram, call, node, sp);
    if (out(0x197A48) != 0 && rd32(ram, rd32(ram, kFilm + 4) + 0x20) != 0) {
        put(ram, node + 0x40, at(0x40) + at(0x70));
        put(ram, node + 0x44, at(0x44) + at(0x74));
        turn_wrap(ram, node + 0x40);
        vec::add3_to(ram, node + 0x50, node + 0x50, node + 0x60);
        if (half(ram, node + 0x9A) > 0 && at(0x54) < at(0x9C)) { // the floor: it bounces
            wr16(ram, node + 0x9A, u16(rd16(ram, node + 0x9A) - 1));
            put(ram, node + 0x64, at(0x64) * at(0xA0));
        }
        const F two = F::raw(0x40000000), light = at(0x80) + at(0x84);
        put(ram, node + 0x64, at(0x64) - at(0x90));
        put(ram, node + 0x88, at(0x88) + at(0x8C));
        put(ram, node + 0x80, light < F::raw(0) ? F::raw(0) : two < light ? two : light);
        wr16(ram, node + 0x94, u16(rd16(ram, node + 0x94) + 1));
    }
    copy(ram, own + 0x74, node + 0x80, 4);
    const vec::Mat m = piece_matrix(ram, rd32(ram, node + 0x88), node + 0x40, node + 0x50);
    vec::store_m(ram, own, m);
    piece_middle(ram, own, m);
    if (half(ram, node + 0x94) >= half(ram, node + 0x96))
        wr32(ram, node + 0x18, rd32(ram, node + 0x18) | 0x10000);
    out(0x23E9E8, {own});
}

void debris_still_step(std::span<u8> ram, StepCall call, u32 node) {
    const Out out{ram, call};
    const u32 own = rd32(ram, node + 0xA4);
    if (out(0x215E50, {8}) == 0) {
        wr32(ram, node + 0x18, rd32(ram, node + 0x18) | 0x10000);
        return;
    }
    const auto at = [&](u32 k) { return real(ram, node + k); };
    if (half(ram, node + 0x1C) == 0) { // the ends become steps a frame
        const F frames = num(half(ram, node + 0x96));
        wr16(ram, node + 0x94, 0);
        put(ram, node + 0x8C, (at(0x8C) - at(0x88)) / frames);
        put(ram, node + 0x84, (at(0x84) - at(0x80)) / frames);
        wr16(ram, node + 0x1C, 1);
    }
    const F two = F::raw(0x40000000);
    F light = at(0x80) + at(0x84);
    put(ram, node + 0x88, at(0x88) + at(0x8C));
    if (light < F::raw(0))
        light = F::raw(0);
    else if (two < light)
        light = two;
    const u16 time = u16(rd16(ram, node + 0x94) + 1);
    put(ram, node + 0x80, light);
    wr16(ram, node + 0x94, time);
    put(ram, own + 0x74, light);
    piece_middle(ram, own, vec::load_m(ram, own));
    if (s16(time) >= half(ram, node + 0x96))
        wr32(ram, node + 0x18, rd32(ram, node + 0x18) | 0x10000);
    out(0x23E9E8, {own});
}

void debris_whole(std::span<u8> ram, StepCall call, u32 kind, u32 matrix) {
    const Out out{ram, call};
    if (s32(kind) >= 30)
        return;
    const u32 rec = out(0x23F608, {kind});
    if (rec == 0)
        return;
    if (const u32 now = rd32(ram, 0x2DFBBC); now != 0x2DFC44 && now != 0x2DFC84)
        out(0x226D98, {ram[rec + 0x31]});
    out(0x23F1F8, {rec, matrix});
}

void debris_still(std::span<u8> ram, StepCall call, u32 rec, u32 matrix, u32 sp) {
    const Out out{ram, call};
    const u32 model = out(0x209750, {u32(half(ram, rec + 8))});
    if (model == 0)
        return;
    const u32 flags = (ram[rec + 0xB] & 4) != 0 ? 0x80000004 : 4;
    const s32 each = half(ram, rec + 0x1C);
    const F part = F::raw(0x3C000000);
    fill(ram, sp, 0x90); // the words not written here keep the stack's in the original
    copy(ram, sp, matrix + 0x30, 16);
    wr32(ram, sp + 0x2C, kOne);
    put(ram, sp + 0x60, num(half(ram, rec + 0x12)) * part);
    put(ram, sp + 0x64, num(half(ram, rec + 0x24)) * part);
    put(ram, sp + 0x68, num(half(ram, rec + 0x16)) * part);
    put(ram, sp + 0x6C, num(half(ram, rec + 0x26)) * part);
    wr16(ram, sp + 0x76, rd16(ram, rec + 0x1E));
    wr16(ram, sp + 0x7A, rd16(ram, rec + 0x1A));
    const s32 pieces = word(ram, model + 0x130);
    out(0x2336E8, {u32(pieces * each)});
    u32 piece = rd32(ram, model + 0x10);
    for (s32 i = 0; i < pieces; i++, piece += 0xC0) {
        copy(ram, piece, matrix, 0x40);
        for (s32 j = 0; j < each; j++)
            if (debris_node(ram, call, rec, piece, flags, sp) == 0)
                return;
    }
}

void debris_pieces(std::span<u8> ram, StepCall call, u32 rec, u32 place, u32 turn, u32 sp) {
    const Out out{ram, call};
    const u32 model = out(0x209750, {u32(half(ram, rec + 8))});
    if (model == 0)
        return;
    const s32 each = half(ram, rec + 0x1C);
    const u32 flags = (ram[rec + 0xB] & 4) != 0 ? 0x80000004 : 4;
    const u32 at = sp + 0x90, m = sp + 0xA0;
    fill(ram, sp, 0x90); // words 0x48, 0x88 and 0x8C (and 0x7C, 0x80 without a floor) keep the stack's in the original
    out(0x1D59D8, {m});
    out(0x1D5A20, {m, m, turn});
    copy(ram, m + 0x30, place, 12);
    wr32(ram, m + 0x3C, kOne);
    const F size = real(ram, 0x355928), pull = real(ram, 0x355920), byte = real(ram, 0x355924), unit = real(ram, 0x35592C), part = F::raw(0x3C000000);
    const auto h = [&](u32 k) { return num(half(ram, rec + k)); };
    const auto b = [&](u32 k) { return num(ram[rec + k]); };
    const auto c = [&](u32 k) { return num(s8(ram[rec + k])); };
    copy(ram, sp, place, 16);
    put(ram, sp + 0x10, h(0xC) * size);
    put(ram, sp + 0x14, h(0xE) * size);
    put(ram, sp + 0x18, h(0x10) * size);
    wr32(ram, sp + 0x1C, kOne);
    copy(ram, sp + 0x20, turn, 16);
    for (u32 k = 0; k < 3; k++)
        put(ram, sp + 0x30 + 4 * k, b(0x20 + k));
    wr32(ram, sp + 0x3C, kOne);
    const F fast = h(0x28) * pull;
    put(ram, sp + 0x40, fast);
    put(ram, sp + 0x44, b(0x2A) * byte * fast);
    put(ram, sp + 0x4C, b(0x2F) * pull / F::raw(0x42B40000) * unit);
    put(ram, sp + 0x50, c(0x2B) * size * unit);
    put(ram, sp + 0x54, c(0x2C) * size * unit);
    put(ram, sp + 0x58, b(0x2D) * byte * unit);
    wr32(ram, sp + 0x5C, ram[rec + 0x2E]);
    put(ram, sp + 0x60, h(0x12) * part);
    put(ram, sp + 0x64, h(0x24) * part);
    put(ram, sp + 0x68, h(0x16) * part);
    put(ram, sp + 0x6C, h(0x26) * part);
    put(ram, sp + 0x70, c(0x23) * real(ram, 0x355930));
    wr16(ram, sp + 0x76, rd16(ram, rec + 0x1E));
    wr16(ram, sp + 0x7A, rd16(ram, rec + 0x1A));
    if (half(ram, rec + 0x1A) > 0) {
        wr32(ram, sp + 0x7C, out(0x189D18, {place}));
        put(ram, sp + 0x80, F::raw(ee::mul(b(0x33).bits ^ 0x80000000u, size.bits)));
    }
    out(0x2336E8, {rd32(ram, model + 0x130) * u32(each)});
    const s32 pieces = word(ram, model + 0x130);
    u32 piece = rd32(ram, model + 0x10);
    for (s32 i = 0; i < pieces; i++, piece += 0xC0) {
        for (u32 k = 0; k < 12; k += 4)
            put(ram, at + k, real(ram, piece + 0x30 + k) - real(ram, model + k));
        wr32(ram, at + 12, rd32(ram, piece + 0x3C));
        for (s32 j = 0; j < each; j++) {
            const u32 node = debris_node(ram, call, rec, piece, flags, sp);
            if (node == 0)
                return;
            for (u32 k = 0; k < 16; k += 4)
                put(ram, node + 0x20 + k, ee::madd(ee::madd(ee::madd(real(ram, m + k) * real(ram, at), real(ram, m + 0x10 + k), real(ram, at + 4)),
                                                            real(ram, m + 0x20 + k), real(ram, at + 8)), real(ram, m + 0x30 + k), real(ram, at + 12)));
        }
    }
}

} // namespace t4r::fight
