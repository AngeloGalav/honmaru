// The frame's main pass in the display list (J8.6), ported from docs/specs/draw_pass.md §6.

#include "fight/draw_scene.h"

#include <algorithm>
#include <initializer_list>
#include <cmath>
#include <bit>
#include <cstddef>
#include <utility>
#include <vector>

#include "base/ee_float.h"
#include "base/rounding.h"
#include "fight/real.h"
#include "fight/draw_fighters.h"
#include "fight/draw_pen.h"
#include "fight/direct.h"
#include "fight/dispatch.h"
#include "fight/effect_nodes.h"
#include "fight/stage_walk.h"
#include "platform/side.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

using namespace vec;
using ee::F;

constexpr u32 kOne = 0x3F800000;
constexpr u32 kShadowAt = 0x1D436C0; // the highest shadow caster, then the shadow's matrix

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const { return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0); }
};

F f(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F unit(F x) { return F::raw(kOne) < x ? F::raw(kOne) : x < F::raw(0) ? F::raw(0) : x; }

} // namespace

void draw_main(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (out(0x215E50, {8}) == 0)
        return;
    draw_fog(ram, call, out(0x197A98));
    stage_scripts(ram, call, sp);
    stage_things(ram, call);
    if (out(0x215E50, {0x800}))
        prop_places(ram, call, 0x2C7E08);
    draw_ground_light(ram, call);
    draw_stage(ram, call, 0, 0, sp);
    broken_start(ram, 0x1CDF5B0);
    draw_shadows(ram, call, sp);
    if (!broken_draw(ram))
        draw_nodes(ram, call, 0x1CDF5B0, 0, 0, sp);
    wr32(ram, 0x1CDF670, 0x1CDF5B0);
    wr32(ram, 0x1CDF63C, 0);
    constexpr u32 kRoot = 0x1B34900;
    const u32 fighter = rd32(ram, 0x2A9420);
    wr32(ram, kRoot + 0xC4, kRoot);
    wr32(ram, kRoot + 0x88, 0);
    sort_seen_through(ram, call, kRoot, fighter);
    draw_seen_through(ram, call, kRoot, fighter, sp);
    draw_blur(ram, call, 1);
}

void draw_fog(std::span<u8> ram, StepCall call, u32 stage) {
    const u32 row = 0x2D8BD0 + 0x18 * stage;
    const auto half = [&](u32 at) { return s32(s16(rd16(ram, row + at))); };
    const u32 colour = u32(half(4)) << 16 | u32(half(2)) << 8 | u32(half(0));
    Packet p;
    p.w(0x10000002, 0, 0x11000000, 0x50000002).ram(ram, 0x2D8E40, 2);
    p[8] = colour, p[9] = half(4) < 0 || half(2) < 0 || half(0) < 0 ? ~0u : 0;
    p.send(ram);
    const F near = ee::int_to_f(s32(rd32(ram, row + 8)) * 10), far = ee::int_to_f(s32(rd32(ram, row + 0x10)) * 10);
    const F at_near = ee::int_to_f(255 - half(0xC));
    F at_far = ee::int_to_f(255 - half(0x14));
    if (Out{ram, call}(0x25C028) != 0 && rd32(ram, 0x357424) != 0)
        at_far = F::raw(0x437F0000);
    const F rise = at_far - at_near, span = far - near;
    wr32(ram, 0x35741C, (rise / span).bits);
    wr32(ram, 0x357420, (at_near - (near * rise) / span).bits);
}

void stage_scripts(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 table = rd32(ram, 0x2DFBBC);
    if ((table == 0x2DFC44 || table == 0x2DFC84) && out(0x202850) != 0)
        return;
    const u32 stage = out(0x20CAB8, {2});
    if (stage == 0)
        return;
    const u32 states = rd32(ram, 0x1B33B20);
    u32 script = rd32(ram, stage + 0x54), state = states;
    for (u32 k = 0; k < 0x20; k++)
        ram[0x2DFEC8 + k] = 0;
    for (s32 left = s32(rd32(ram, stage + 0x50)); left > 0; left--, state += 0x20, script += 0x70) {
        s32 time = s32(rd32(ram, state + 0x10));
        const bool rush = ram[state + 0x1E] != 0;
        if (ram[state + 0x1D] != 0)
            time = 0;
        if (rush)
            ram[state + 0x1E] = 0, time = 0xFFFF;
        if (time > 0 || rush) {
            std::vector<u32> made;
            while (s32(rd32(ram, state + 0x18)) < s32(rd32(ram, rd32(ram, script + 0x68) + 4))) {
                const u32 step = rd32(ram, state + 0x14);
                const s32 wait = rd32(ram, step + 8) == 0 ? s32(rd32(ram, step + 12)) : 0, after = wait - time;
                if (!rush)
                    time -= wait;
                const s32 n = s32(rd32(ram, step));
                for (s32 k = 0; k < n; k++) {
                    const u32 at = step + 8 + 8 * k, what = rd32(ram, at), v = rd32(ram, at + 4);
                    if (what == 0) {
                        wr32(ram, at + 4, u32(after));
                    } else if (what == 1) {
                        bool again = false;
                        for (u32 x : made)
                            again |= x == v;
                        if (again)
                            continue;
                        made.push_back(v);
                        const auto queue = [&](u32 end) {
                            const u32 q = rd32(ram, end);
                            wr32(ram, q, v), wr32(ram, q + 4, script), wr32(ram, q + 8, states);
                            wr32(ram, end, q + 12);
                        };
                        queue(0x1B34724);
                        if (rd32(ram, 0x1B348C0) != 0)
                            queue(0x1B348B8);
                    } else if (what == 2 || what == 3) {
                        if (v)
                            stage_object_show(ram, v, what == 2);
                    } else if (what == 4) {
                        ram[state + 0x1C] = 1;
                    }
                }
                if (after <= 0) {
                    wr32(ram, state + 0x18, rd32(ram, state + 0x18) + 1);
                    wr32(ram, state + 0x14, rd32(ram, step + 4));
                }
                if (time <= 0 && !rush)
                    break;
            }
        }
        wr32(ram, state + 0x10, 0);
        ram[0x2DFEC8 + left] = u8(rd32(ram, state + 0x18));
    }
    const auto start = [&](u32 from, u32 to, u32 turn) {
        const F scale = f(ram, turn);
        for (u32 q = from; q < to; q += 12) {
            const u32 kind = rd32(ram, q), at = rd32(ram, q + 4);
            for (u32 k = 0; k < 3; k++) {
                wr32(ram, sp + 4 * k, u32(ee::to_int(f(ram, at + 0x30 + 4 * k))));
                wr16(ram, sp + 0x10 + 2 * k, u16(ee::to_int(f(ram, at + 0x20 + 4 * k) * scale)));
            }
            wr16(ram, sp + 0x1C, 0);
            s32(kind) < 100 ? out(0x23C178, {kind, sp}) : out(0x23F100, {kind - 100, sp});
        }
    };
    if (rd32(ram, 0x1B348C4) != 0) {
        start(rd32(ram, 0x1B348B4), rd32(ram, 0x1B348B8), 0x35544C);
        wr32(ram, 0x1B348C4, 0);
    }
    start(rd32(ram, 0x1B34720), rd32(ram, 0x1B34724), 0x355450);
    wr32(ram, 0x1B348C0, 0);
    wr32(ram, 0x1B34724, rd32(ram, 0x1B34720));
}

void stage_things(std::span<u8> ram, StepCall call) {
    const u32 holder = Out{ram, call}(0x209E58, {0});
    const auto settle = [&](u32 thing) { // fn @ 0x206490
        const u32 part = rd32(ram, thing + 0x58);
        if (part && ram[rd32(ram, part + 0x6C) + 0x1C] != 0) {
            ram[thing + 0x5C] &= 0xFE;
            ram[rd32(ram, part + 0x6C) + 0x1C] = 0;
        }
    };
    u32 p = rd32(ram, holder + 0x38);
    for (const u32 end = p + 0x60 * rd32(ram, holder + 0x34); p != end; p += 0x60)
        settle(p);
    p = rd32(ram, holder + 0x40);
    for (const u32 end = p + 0x80 * rd32(ram, holder + 0x3C); p != end; p += 0x80) {
        settle(p);
        if (!(ram[p + 0x5C] & 2))
            continue;
        stage_thing_place(ram, call, p);
        stage_thing_show(ram, p);
        ram[p + 0x5C] &= 0xFD;
    }
}

void stage_thing_place(std::span<u8> ram, StepCall call, u32 thing) {
    const Out out{ram, call};
    const u32 kind = rd32(ram, thing + 0x40), shape = rd32(ram, thing + 0x44);
    ram[thing + 0x5C] |= 1;
    if (kind == 3 || kind == 9) {
        out(0x201338, {rd32(ram, thing + 0x70), rd16(ram, thing + 0x48)});
        const u32 pose = rd32(ram, thing + 0x70);
        store(ram, thing + 0x60, load(ram, pose + 0x50));
        copy_m(ram, thing, pose + 0x60);
        if (kind == 3) {
            wr32(ram, shape, rd32(ram, pose + 0xA0));
            out(0x20E100, {shape + 0x10, pose + 0xB0});
        } else {
            out(0x20E100, {shape, pose + 0xA0});
        }
    }
    const Mat m = load_m(ram, thing);
    V4 centre = load(ram, rd32(ram, thing + 0x70) + 0x50);
    const u32 radius = centre.v[3];
    centre.v[3] = kOne;
    centre = vec_mat(m, centre);
    centre.v[3] = radius;
    store(ram, thing + 0x60, centre);
    if (kind != 3 && kind != 9)
        return;
    const u32 from = rd32(ram, thing + 0x70) + (kind == 3 ? 0xB0 : 0xA0), to = shape + (kind == 3 ? 0x10 : 0);
    for (s32 k = 0; k < s32(rd32(ram, from)); k++)
        for (u32 j = 1; j <= 5; j++)
            store(ram, to + 0x50 * u32(k) + 0x10 * j, vec_mat(m, load(ram, from + 0x50 * u32(k) + 0x10 * j)));
}

void stage_thing_show(std::span<u8> ram, u32 thing) {
    if (rd32(ram, thing + 0x58) == 0)
        return;
    const u32 parts = rd32(ram, thing + 0x70) + 0x40, n = rd32(ram, thing + 0x70) + 0x4C;
    for (u32 k = 0, count = rd32(ram, n); k < count; k++) {
        const u32 node = rd32(ram, parts + 4 * k);
        stage_object_show(ram, node, u8((rd32(ram, rd32(ram, node + 0x84) + 0x50) >> 11 ^ 1) & 1));
    }
}

void prop_places(std::span<u8> ram, StepCall call, u32 block) {
    const Out out{ram, call};
    for (u32 k = 0; s32(k) < s32(rd32(ram, block + 0x80)); k++) {
        const u32 who = rd32(ram, block + 0x40 + 4 * k);
        if (who == 0)
            continue;
        stage_ahead_drop(true); // it knows them at their old places
        u32 node = rd32(ram, block + 4 * k), bone = rd32(ram, rd32(ram, who + 0xF0C) + 0x20);
        const bool shown = rd32(ram, 0x3569DC) != 0 && ram[who + 0x19B] != 0;
        out(0x20E3E8, {block, shown});
        for (u32 j = 0; j < rd16(ram, rd32(ram, who + 0xF0C) + 0x18); j++, bone += 0x40, node += 0xC0) {
            const u32 part = rd32(ram, node + 0x84), own = rd32(ram, part + 0x9C);
            Mat m = load_m(ram, bone);
            m[3] = own ? load(ram, part + 0x40) : V4{{0, 0, 0, kOne}};
            const Mat w = mat_mul(m, load_m(ram, own ? own : who + 0xDD0));
            store_m(ram, node, w);
            V4 c = load(ram, part);
            c.v[3] = kOne;
            c = vec_mat(w, c);
            c.v[3] = kOne;
            store(ram, node + 0x50, c);
            stage_object_touched(ram, node);
        }
    }
}

void show_ground_light(std::span<u8> ram, StepCall call, u32 shown) {
    if (Out{ram, call}(0x215E50, {8}) != 0 && rd32(ram, 0x356C14) != 0 && rd32(ram, 0x3579BC) != 0)
        stage_object_show(ram, rd32(ram, 0x3579BC), u8(shown));
}

void draw_ground_light(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x202850) != 0)
        show_ground_light(ram, call, rd32(ram, 0x356C14) == 0);
    if (rd32(ram, 0x356C14) == 0)
        return;
    draw_register(ram, 0x3F, 0);
    draw_register(ram, 0x9, 0x8000080000A);
    draw_register(ram, 0x7, u64(out(0x2142D0, {6})) | 0x264120000);
    draw_register(ram, 0x48, 0x5180B);
    draw_register(ram, 0x43, 0x44);
    const Mat screen = load_m(ram, out(0x216670, {0}));
    V4 place[4], colour[4], st[4];
    for (u32 k = 0; k < 4; k++) {
        const V4 p = vec_mat(screen, load(ram, 0x1B349D0 + 16 * k));
        const u32 q = ee::div(kOne, p.v[3]);
        for (u32 j = 0; j < 3; j++)
            place[k].v[j] = u32(ee::fast::to_int(ee::mul(ee::mul(p.v[j], q), 0x41800000)));
        place[k].v[3] = 0;
        colour[k] = load(ram, 0x32A3C0);
        st[k] = scale4(load(ram, 0x310A30 + 16 * k), q);
    }
    draw_strip(ram, 4, place, colour, st);
    draw_flush(ram);
}

// Shadows.

namespace {

// fn @ 0x2571C0: how dark the fighter's shadow is; two stages have an edge the light falls off.
void shadow_strength(std::span<u8> ram, const Out& out, s32 stage, u32 fighter) {
    const s32 base = stage < 0x1A ? s32(s16(rd16(ram, 0x2DAF70 + 2 * u32(stage)))) : 0x40;
    const u32 to = 0x2DAF04 + 0x40 * u32(s32(s16(rd16(ram, fighter + 0x3C))));
    if (stage != 3 && stage != 5) {
        wr32(ram, to, u32(base));
        return;
    }
    const u32 u = stage == 3 ? 0 : 2, v = 2 - u; // the coordinate along the edge and the one across it
    const u32 points = stage == 3 ? 0x32A310 : 0x32A2D0;
    V4 at = load(ram, points);
    for (u32 k = 0; k < 2; k++)
        if (out(0x215E60, {0x40, k}) != 0) {
            const V4 p = load(ram, rd32(ram, 0x2A9420 + 4 * k) + 0xE40);
            if (stage == 3 ? lt(p.v[v], at.v[v]) : lt(at.v[v], p.v[v]))
                at = p;
        }
    const F from = stage == 3 ? f(ram, 0x355D50) : F::raw(0x44FA0000);
    const F t = unit((f(ram, 0x356060) - from) / F::raw(0x43FA0000));
    const V4 me = load(ram, fighter + 0xE40);
    const u32 rest = ee::sub(kOne, t.bits);
    for (u32 k = 0; k < 4; k++)
        at.v[k] = ee::madd(ee::mul(at.v[k], t.bits), me.v[k], rest);
    const F along = F::raw(at.v[u]);
    const u32 a = points + (along < f(ram, points + 0x20 + 4 * u) ? 0x10 : 0x20), b = a + 0x10;
    const F edge = f(ram, a + 4 * v) + ((f(ram, b + 4 * v) - f(ram, a + 4 * v)) * (along - f(ram, a + 4 * u))) / (f(ram, b + 4 * u) - f(ram, a + 4 * u));
    F share;
    if (stage == 3) {
        const F lo = edge - F::raw(0x447A0000);
        share = unit((F::raw(at.v[v]) - lo) / (edge - lo));
    } else {
        const F hi = edge + f(ram, 0x355D4C);
        share = unit((hi - F::raw(at.v[v])) / (hi - edge));
    }
    wr32(ram, to, u32(ee::to_int(ee::int_to_f(base) * share)));
}

// fn @ 0x257748: from the world to the shadow's picture, 256 dots wide, the fighter at its middle.
Mat shadow_matrix(std::span<u8> ram, const Out& out, u32 fighter, const V4& off, u32 sp) {
    const u32 scale = ee::div(0x43800000, rd32(ram, 0x357438));
    store(ram, sp, shadow_lamp(ram));
    out(0x251BC0, {sp + 0x10, sp});
    Mat m = load_m(ram, sp + 0x10);
    for (u32 r = 0; r < 3; r++)
        m[r] = mul4(m[r], {{scale, scale, kOne, kOne}});
    m[3] = {{0x45000000, 0x45000000, 0, kOne}};
    V4 p{{0, 0, 0, kOne}};
    for (u32 k = 0; k < 3; k++)
        p.v[k] = ee::add(ee::neg(rd32(ram, fighter + 0xE40 + 4 * k)), off.v[k]);
    m[3] = vec_mat(m, p);
    return m;
}

// Whether a mesh of two bones a corner can go to the sink.
bool has_jointed(ByteSpan ram, u32 mesh) {
    gs::ModelSink* const to = draw_models();
    bool good = to != nullptr;
    if (good)
        to->owner(gs::ModelSink::kPeople);
    u32 from = ((mesh + 15) & ~15u) + (rd32(ram, mesh + 12) & ~3u);
    for (s32 k = 0; good && k < s32(rd32(ram, mesh + 16)); k++) {
        const u32 n = rd32(ram, mesh + 20 + 8 * u32(k));
        good = to->has_posed(ram, from, 16 * n, 0x7E, 0x1C1), from += 16 * n;
    }
    if (to)
        to->owner(0);
    return good;
}

// A mesh of two bones a corner to the sink; false: something of it needs packets, and nothing has been drawn.
bool draw_jointed(std::span<u8> ram, u32 mesh, const gs::MeshJoints& joints) {
    gs::ModelSink* const to = draw_models();
    if (!to)
        return false;
    gs::ModelAt at;
    at.fog = joints.colour[1][3], at.fog_by_w = joints.colour[0][3], at.alpha = joints.ambient[3]; // one that shows whole may be drawn in another order
    for (u32 turn = 0; turn < 2; turn++) { // to see that all of it can be drawn so, then to draw it
        u32 from = ((mesh + 15) & ~15u) + (rd32(ram, mesh + 12) & ~3u);
        for (s32 k = 0; k < s32(rd32(ram, mesh + 16)); k++) {
            const u32 n = rd32(ram, mesh + 20 + 8 * u32(k));
            to->owner(gs::ModelSink::kPeople);
            const bool good = to->has_posed(ram, from, 16 * n, 0x7E, 0x1C1);
            to->owner(0);
            if (!good)
                return false;
            if (turn == 1)
                draw_model_mark(ram, to->add_jointed(at, joints));
            from += 16 * n;
        }
    }
    return true;
}

// fn @ 0x257888: the fighter's 18 bones for the shadow's program; then the mesh.
void cast_shadow(std::span<u8> ram, u32 fighter, const Mat& shadow, u32 mesh) {
    const u32 bones = rd32(ram, rd32(ram, fighter + 0xF08) + 0x18C), table = 0x2DAFA8 + 0x48 * u32(s32(s16(rd16(ram, fighter + 0x3C))));
    std::array<V4, 0x85> rows{};
    const Rows4 lamp = Rows4::of(shadow);
    for (u32 i = 18; i-- > 0;) {
        const u32 bone = bones + 0x90 * rd32(ram, table + 4 * i);
        Mat m;
        if (exact_picture) {
            m = mat_mul(load_m(ram, bone + 0x40), shadow);
        } else {
            const Rows4 place = Rows4::ram(ram, bone + 0x40);
            for (u32 r = 0; r < 4; r++)
                moved(lamp.r, place.r[r]).to(reinterpret_cast<u8*>(m[r].v));
        }
        for (u32 r = 0; r < 4; r++)
            rows[7 * i + r] = m[r];
        if (i < 15 && lt(rd32(ram, kShadowAt + 12), m[3].v[2])) {
            for (u32 k = 0; k < 3; k++)
                wr32(ram, kShadowAt + 4 * k, rd32(ram, bone + 0x70 + 4 * k));
            wr32(ram, kShadowAt + 12, m[3].v[2]);
        }
    }
    if (draw_unseen())
        return;
    if (draw_models()) {
        gs::MeshJoints joints{};
        for (u32 r = 0; r < gs::MeshJoints::kBones * gs::MeshJoints::kRows; r++)
            for (u32 k = 0; k < 4; k++)
                joints.row[r][k] = F::raw(rows[r].v[k]).host();
        if (draw_jointed(ram, mesh, joints))
            return;
    }
    Packet p;
    p.w(0x10000087, 0, 0, 0x11000000).w(0x11000000, 0, 0x01000404, 0x6C850000);
    for (const V4& v : rows)
        p.v(v);
    p.w(0x14000312, 0, 0, 0).send(ram);
    draw_shadow_mesh(ram, mesh);
}

} // namespace

void draw_shadow_mesh(std::span<u8> ram, u32 mesh) {
    Packet p;
    u32 at = ((mesh + 15) & ~15u) + (rd32(ram, mesh + 12) & ~3u);
    for (s32 k = 0; k < s32(rd32(ram, mesh + 16)); k++) {
        const u32 n = rd32(ram, mesh + 20 + 8 * u32(k));
        p.ref(at, n, 0, 0);
        at += 16 * n;
    }
    p.send(ram);
}

void draw_shadow(std::span<u8> ram, StepCall call, u32 fighter, u32 sp) {
    const Out out{ram, call};
    const auto mesh_of = [&](u32 who) { return rd32(ram, rd32(ram, who + 0xF08) + 0x1D4); };
    if (mesh_of(fighter) == 0)
        return;
    shadow_strength(ram, out, s32(out(0x197A98)), fighter);
    gs::ModelSink* const to = draw_models();
    bool plain = to != nullptr; // both fighters' silhouettes can go to a mask of their own
    for (u32 k = 0; k < 2 && plain; k++)
        if (const u32 who = rd32(ram, 0x2A9420 + 4 * k); who && mesh_of(who))
            plain = has_jointed(ram, mesh_of(who));
    if (plain)
        draw_model_mark(ram, to->add_shadow_start());
    else
        Packet().ref(0x2DAE30, 12, 0x10000000, 0x5000000C).send(ram);
    wr32(ram, kShadowAt + 12, rd32(ram, 0x35743C));
    Mat shadow = shadow_matrix(ram, out, fighter, {}, sp);
    store_m(ram, kShadowAt + 16, shadow);
    cast_shadow(ram, fighter, shadow, mesh_of(fighter));
    for (u32 k = 0; k < 2; k++)
        shadow[3].v[k] = ee::sub(shadow[3].v[k], 0x45000000);
    store_m(ram, kShadowAt + 16, shadow);
    if (rd16(ram, fighter + 0x3C) == 0) { // the other's, where it falls in the same picture
        const u32 other = out(0x1827F8, {fighter});
        if (mesh_of(other) != 0 && ram[other + 0x19B] != 0) {
            V4 off{};
            for (u32 k = 0; k < 3; k++)
                off.v[k] = ee::sub(rd32(ram, other + 0xE40 + 4 * k), rd32(ram, fighter + 0xE40 + 4 * k));
            const V4 in = vec_mat(shadow, off);
            if (lt(ee::abs(in.v[0]), ee::div(0x48960000, rd32(ram, 0x357438))) && lt(ee::abs(in.v[1]), 0x43000000)) {
                cast_shadow(ram, other, shadow_matrix(ram, out, other, off, sp), mesh_of(other));
            }
        }
    }
    if (plain)
        draw_model_mark(ram, to->add_shadow_end(rd32(ram, 0x2DAF04 + 0x40 * u32(s32(s16(rd16(ram, fighter + 0x3C)))))));
    Packet p; // the registers as the packets' way leaves them
    p.ram(ram, 0x2CDDC0, 1);
    p[0] = (p[0] & 0xFFFF) | 0x30000000;
    const u32 strength = 0x2DAEF0 + 0x40 * u32(s32(s16(rd16(ram, fighter + 0x3C))));
    if (to) // its own copy: another thread may read the list while the next frame's strength is worked out
        p.w(0x10000004, 0, 0x10000000, 0x50000004).ram(ram, strength, 4).send(ram);
    else
        p.ref(strength, 4, 0x10000000, 0x50000004).send(ram);
}

bool out_of_shadow(ByteSpan ram, u32 centre, u32 radius) {
    const V4 c = load(ram, centre), p = vec_mat(load_m(ram, kShadowAt + 16), c), lamp = shadow_lamp(ram);
    const F r = F::raw(radius), x = F::raw(p.v[0]), y = F::raw(p.v[1]);
    const F dots = (r * F::raw(0x43800000)) / f(ram, 0x357438);
    if (x + dots < F::raw(0xC3000000) || F::raw(0x43000000) < x - dots || y + dots < F::raw(0xC3800000) || F::raw(0x43800000) < y - dots)
        return true;
    // above the highest caster
    return r + F::raw(0x43960000) < F::raw(dot3(lamp, c)) - F::raw(dot3(lamp, load(ram, kShadowAt)));
}

void draw_shadows(std::span<u8> ram, StepCall call, u32 sp) {
    for (u32 p = 0x357958; p != rd32(ram, 0x357960); p += 4) {
        const u32 fighter = rd32(ram, 0x2A9420 + 4 * rd32(ram, rd32(ram, p) + 0x174));
        if (rd32(ram, rd32(ram, fighter + 0xF08) + 0x170) == 99)
            continue;
        draw_shadow(ram, call, fighter, sp);
        draw_stage(ram, call, 1, fighter, sp);
    }
}

// What is seen through.

void sort_seen_through(std::span<u8> ram, StepCall call, u32 root, u32 fighter) {
    const Out out{ram, call};
    const auto push = [&](u32 node) {
        wr32(ram, node + 0x88, rd32(ram, root + 0x88));
        wr32(ram, root + 0x88, node);
    };
    if (const std::vector<u32>* const seen = stage_late(ram, root)) { // a helper has looked at them
        for (const u32 node : *seen)
            push(node);
    } else {
        for (u32 node = rd32(ram, root + 0x8C); node; node = rd32(ram, node + 0x8C)) {
            wr32(ram, node + 0x90, 0x1820E8);
            out(0x181108, {node, 0});
            if (ram[node + 0xA4] != 0)
                push(node);
        }
    }
    u32 item = 0x1B21930, left = 0x180;
    const auto add = [&](u32 how, u32 what, const V4& at) {
        if (left == 0)
            return;
        left--;
        wr32(ram, item + 0x90, how);
        wr32(ram, item + 0x94, what);
        ram[item + 0xA4] = 1;
        store(ram, item + 0x40, at);
        push(item);
        item += 0xC0;
    };
    if (out(0x215E78, {2}) != 0)
        for (u32 k = 0; k < 2; k++, fighter += 0xF20)
            if (out(0x215E60, {0x40, k}) != 0)
                add(0x1FF738, rd32(ram, fighter + 0xF08), load(ram, rd32(ram, fighter + 0xF08) + 0x160));
    if (out(0x215E50, {0x800}) != 0) {
        u32 who = out(0x1B9E08, {0});
        for (s32 n = s32(out(0x1B9DF8)); n > 0; n--, who += 0xF20) {
            const u32 pose = rd32(ram, who + 0xF0C);
            if (rd32(ram, pose + 0x10) != 0 && rd32(ram, pose + 12) != 0 && !(rd32(ram, pose) & 2))
                add(0x25BD38, who, load(ram, pose + 0x70));
        }
    }
    for (s32 k = 0, n = 0x180 - s32(rd32(ram, 0x357A5C)); k < n; k++)
        add(0x23C328, rd32(ram, 0x1CD47A0 + 8 * u32(k)), {{0, 0, rd32(ram, 0x1CD47A4 + 8 * u32(k)), 0}});

    // fn @ 0x22CA30: from far to near. The original's list holds 0x180; when it is full the 0xC0 farthest go first.
    struct Item {
        u32 node, depth;
    };
    std::vector<Item> near_first;
    u32 last = root;
    const auto flush = [&](u32 n) {
        for (; n > 0 && !near_first.empty(); n--) {
            wr32(ram, last + 0x88, near_first.back().node);
            last = near_first.back().node;
            near_first.pop_back();
        }
        wr32(ram, last + 0x88, 0);
    };
    for (u32 node = rd32(ram, root + 0x88), next; node; node = next) {
        next = rd32(ram, node + 0x88);
        if (near_first.size() == 0x180)
            flush(0xC0);
        const u32 depth = ram[node + 0xA4] == 0 ? rd32(ram, 0x3571FC) : rd32(ram, node + 0x48);
        const auto at = std::upper_bound(near_first.begin(), near_first.end(), depth, [](u32 d, const Item& i) { return lt(d, i.depth); });
        near_first.insert(at, {node, depth});
    }
    if (rd32(ram, root + 0x88) != 0)
        flush(0x180);
}

void draw_seen_through(std::span<u8> ram, StepCall call, u32 root, u32 fighter, u32 sp) {
    wr32(ram, 0x1CDE590, 0);
    wr64(ram, 0x1CDE598, 0);
    for (u32 node = rd32(ram, root + 0x88); node; node = rd32(ram, node + 0x88)) {
        switch (rd32(ram, node + 0x90)) {
        case 0x1820E8: {
            if (stage_late_draw(ram, node))
                break;
            // The view again for each: the items between them may set another.
            PlainView view;
            if (draw_node_plain(ram, node, view))
                break;
            NodeMatrices m = node_matrices(ram, call, node, fighter, sp);
            draw_node(ram, call, node, m);
            break;
        }
        case 0x1FF738: draw_fighter_item(ram, call, node); break;
        case 0x25BD38: draw_bystander_item(ram, call, node, sp); break;
        case 0x23C328: draw_sprite_item(ram, call, node); break;
        }
    }
}

void draw_fighter_item(std::span<u8> ram, StepCall call, u32 item) {
    const u32 rig = rd32(ram, item + 0x94);
    draw_blur(ram, call, 0);
    if (rd32(ram, 0x1CC9600 + 8 * rd32(ram, rig + 0x174)) != 0)
        draw_rig_whole(ram, rig, 1);
    else
        draw_send_tag(ram, rig + 0xB0 * rd32(ram, rig + 0x1EC) + 0x210);
    wr32(ram, 0x1CDE590, 0);
    wr64(ram, 0x1CDE598, 0);
}

// The person without packets; false: something of it needs them, and nothing has been drawn.
static bool draw_person_plain(std::span<u8> ram, u32 mesh, u32 bones, const Mat& light) {
    if (!draw_models())
        return false;
    gs::MeshJoints joints{};
    for (u32 r = 0; r < 0x77; r++)
        for (u32 k = 0; k < 4; k++)
            joints.row[r][k] = f(ram, bones + 16 * r + 4 * k).host();
    for (u32 r = 0; r < 4; r++)
        for (u32 k = 0; k < 4; k++)
            (r < 3 ? joints.colour[r] : joints.ambient)[k] = F::raw(light[r].v[k]).host();
    return draw_jointed(ram, mesh, joints);
}

void draw_bystander_item(std::span<u8> ram, StepCall call, u32 item, u32 sp) {
    const Out out{ram, call};
    const u32 who = rd32(ram, item + 0x94), pose = rd32(ram, who + 0xF0C);
    out(0x208D38, {sp, pose, who + 0xE00});
    Mat light = load_m(ram, sp + 0x40);
    for (u32 k = 0; k < 3; k++)
        light[k] = scale4(light[k], 0x3C000000);
    draw_model_state(ram, 0);
    const u32 mesh = rd32(ram, pose + 0x34), shows = rd32(ram, pose + 0x4C);
    if (mesh == 0)
        return;
    light[0].v[3] = rd32(ram, 0x35741C); // fn @ 0x256D88
    light[1].v[3] = rd32(ram, 0x357420);
    light[3].v[3] = shows;
    if (!draw_person_plain(ram, mesh, rd32(ram, pose + 0x28) + 0x70, light)) {
    Packet p;
    p.w(0x10000087, 0, 0, 0x11000000).w(0x11000000, 0, 0x01000404, 0x6C850000).ram(ram, rd32(ram, pose + 0x28) + 0x70, 0x77);
    for (u32 k = 0; k < 7; k++)
        p.w(0, 0, 0, 0);
    p.m(light).w(0, 0, 0, 0).w(0, 0, 0, 0).w(0, 0, 0, 0).w(0x14000312, 0, 0, 0).send(ram);
    draw_shadow_mesh(ram, mesh);
    }
    if (out(0x197A98) == 8 || !(F::raw(shows) == F::raw(kOne)))
        return;
    const bool demo = out(0x25C028) != 0; // its shadow, a sprite
    const u32 at = demo ? who + 0xE00 : who;
    wr32(ram, sp, u32(ee::to_int(f(ram, at))));
    wr32(ram, sp + 4, u32(ee::to_int(demo ? f(ram, pose + 0x60) + F::raw(0x42C80000) : f(ram, at + 4))));
    wr32(ram, sp + 8, u32(ee::to_int(f(ram, at + 8))));
    for (u32 k = 0; k < 4; k++) // the film keeps the padding too
        wr32(ram, sp + 0x10 + 4 * k, 0);
    out(0x23C178, {demo ? 0x38u : 0x2Cu, sp});
}

// Sprites.

namespace {

struct Spot { // on the screen: 12.4, 12.4, depth, w
    s32 x, y, z;
    u32 w;
};

Spot project(const Mat& m, const V4& v) {
    const V4 p = vec_mat(m, v);
    const u32 q = ee::div(kOne, p.v[3]);
    const auto dots = [&](u32 k) { return ee::fast::to_int(ee::mul(ee::mul(p.v[k], q), 0x41800000)); };
    return {dots(0), dots(1), ee::fast::to_int(ee::mul(p.v[2], q)), u32(ee::fast::to_int(p.v[3]))};
}

// A sprite's place in the world by the camera. Those of one splash follow each other with the same turn and mostly the same place, and each row of
// the product is its own: only the rows that are new are worked out.
struct SpritePlace {
    const Mat& camera;
    Mat m;
    u32 turn = 0, at[3] = {};
    bool any = false;
    Rows4 view, all; // the same in ordinary floats
    u32 turn_fast = 0, at_fast[3] = {};
    bool any_fast = false;

    explicit SpritePlace(const Mat& c) : camera(c), view(Rows4::of(c)) {}
    const Rows4& fast(ByteSpan ram, u32 e) {
        const u32 angle = rd32(ram, e + 0x34), x = rd32(ram, e + 0x20), y = rd32(ram, e + 0x24), z = rd32(ram, e + 0x28);
        if (!any_fast || angle != turn_fast) {
            const auto [sn, cs] = sdk::vu0_sincos(angle);
            const float s = ee::to_host(sn), c = ee::to_host(cs);
            all.r[0] = view.r[0] * c - view.r[2] * s, all.r[1] = view.r[1], all.r[2] = view.r[0] * s + view.r[2] * c;
        }
        if (!any_fast || x != at_fast[0] || y != at_fast[1] || z != at_fast[2])
            all.r[3] = view.r[0] * ee::to_host(x) + view.r[1] * ee::to_host(y) + view.r[2] * ee::to_host(z) + view.r[3];
        any_fast = true, turn_fast = angle, at_fast[0] = x, at_fast[1] = y, at_fast[2] = z;
        return all;
    }
    const Mat& of(ByteSpan ram, u32 e) {
        const u32 angle = rd32(ram, e + 0x34), x = rd32(ram, e + 0x20), y = rd32(ram, e + 0x24), z = rd32(ram, e + 0x28);
        const V4 place{{ee::add(0, x), ee::add(0, y), ee::add(0, z), kOne}};
        if (!any || angle != turn) {
            const auto [s, c] = sdk::vu0_sincos(angle);
            m = mat_mul({{{{ee::add(0, c), 0, ee::sub(0, s), 0}}, {{0, kOne, 0, 0}}, {{ee::add(0, s), 0, ee::add(0, c), 0}}, place}}, camera);
        } else if (x != at[0] || y != at[1] || z != at[2]) {
            m[3] = vec_mat(camera, place);
        }
        any = true, turn = angle, at[0] = x, at[1] = y, at[2] = z;
        return m;
    }
};

// What sprites look like on the screen, worked out apart from their drawing.
struct Shapes {
    struct One {
        u64 mix; // the blend
        u32 prim, end; // its corners go up to there
        bool like(const One& o) const { return mix == o.mix && prim == o.prim; }
    };
    std::vector<One> all;
    std::vector<gs::FlatCorner> corners;
    void clear() { all.clear(), corners.clear(); }
};
constexpr u32 kLying = 0x254, kFacing = 0x256;

// Where one is on the screen.
struct Seen {
    Spot at, corner[4]; // the corners: of one that lies
    s32 r = 0;
};
enum class Sight { out, in, unsure };

// In ordinary floats, for the picture. Whether it is out of sight goes into the game's memory (its life), so where any number of that comes near its limit it
// is not said here. Not for one that has its place on the screen already.
Sight sprite_seen_fast(ByteSpan ram, u32 e, SpritePlace& places, Seen& to) {
    const u32 flags = rd32(ram, e + 0x18);
    const bool lies = flags & 0x2000000;
    const float size = float(s16(rd16(ram, e + 0x6E))) * ee::to_host(rd32(ram, e + 0x60));
    const Rows4& m = places.fast(ram, e);
    bool unsure = false;
    const auto near = [&](s32 v, s32 limit, s32 room) { unsure |= std::abs(s64(v) - limit) <= room; };
    const auto spot = [&](Real4 v) {
        float p[4];
        moved(m.r, v).to(p);
        unsure |= !(std::fabs(p[3]) > 1.0f); // at the eye
        const float q = 1 / p[3];
        return Spot{fixed({p[0] * q}, 16), fixed({p[1] * q}, 16), fixed({p[2] * q}, 1), u32(fixed({p[3]}, 1))};
    };
    const Real4 mid = Real4::ram(ram.data() + e + 0x50);
    to.at = spot(mid);
    if (unsure)
        return Sight::unsure;
    const Spot& at = to.at;
    constexpr s32 kRoom = 64; // four pixels, and as many steps of the depth
    for (const s32 v : {at.x, at.y})
        near(v, 0x1000, kRoom), near(v, 0xF000, kRoom);
    near(at.z, 0, kRoom), near(at.z, 0xFFFF, kRoom);
    if (unsure)
        return Sight::unsure;
    // `w` is put to the test as a number of the console's, though it is an integer: less than nothing is less than nothing either way.
    if (((flags & 4) && s32(at.w) < 0) || u32(at.z) - 1 >= 0xFFFE || at.x <= 0x1000 || at.y <= 0x1000 || at.x >= 0xF000 || at.y >= 0xF000)
        return Sight::out;
    const float reach = size * float(at.z >> 2) / ee::to_host(rd32(ram, e + 0x74));
    if (!(std::fabs(reach) < 1e9f))
        return Sight::unsure;
    to.r = s32(std::min(reach, 4096.0f));
    if (lies) {
        float v[4];
        mid.to(v);
        bool any = false;
        for (u32 k = 0; k < 4; k++) {
            const float c[4] = {k & 1 ? v[0] + size : v[0] - size, v[1], k & 2 ? v[2] + size : v[2] - size, 1};
            const Spot s = to.corner[k] = spot(Real4::at(c));
            near(s.x, 0x6C00, kRoom), near(s.x, 0x9400, kRoom), near(s.y, 0x7200, kRoom), near(s.y, 0x8E00, kRoom);
            any |= s.x >= 0x6C00 && s.x <= 0x9400 && s.y >= 0x7200 && s.y <= 0x8E00;
        }
        return unsure ? Sight::unsure : any ? Sight::in : Sight::out;
    }
    if (rd16(ram, e + 0x8E) != 0) {
        const s32 r = to.r, room = kRoom + std::abs(r) / 4; // a step of the depth is a part of the size
        near(at.x, 0x6C00 - r, room), near(at.y, 0x7200 - r, room), near(at.x, r + 0x9400, room), near(at.y, r + 0x8E00, room);
        if (unsure)
            return Sight::unsure;
        if (at.x < 0x6C00 - r || at.y < 0x7200 - r || r + 0x9400 < at.x || r + 0x8E00 < at.y)
            return Sight::out;
    }
    return Sight::in;
}

// As the console has it. False when it is out of sight.
bool sprite_seen(ByteSpan ram, u32 e, SpritePlace& places, Seen& to) {
    const u32 flags = rd32(ram, e + 0x18);
    const bool lies = flags & 0x2000000, flat = flags & 0x80;
    const F size = ee::int_to_f(s16(rd16(ram, e + 0x6E))) * f(ram, e + 0x60);
    auto& [at, corner, r] = to;
    if (flat && !lies) {
        const V4 v = load(ram, e + 0x20);
        at = {s32(v.v[0]), s32(v.v[1]), s32(v.v[2]), v.v[3]};
    } else {
        const Mat& m = places.of(ram, e);
        const V4 mid = load(ram, e + 0x50);
        at = project(m, mid);
        if (lies)
            for (u32 k = 0; k < 4; k++) {
                const F x = F::raw(mid.v[0]), z = F::raw(mid.v[2]);
                corner[k] = project(m, {{(k & 1 ? x + size : x - size).bits, mid.v[1], (k & 2 ? z + size : z - size).bits, kOne}});
            }
    }
    if (((flags & 4) && F::raw(at.w) < F::raw(0)) || u32(at.z) - 1 >= 0xFFFE || at.x <= 0x1000 || at.y <= 0x1000 || at.x >= 0xF000 || at.y >= 0xF000)
        return false;
    F reach = size;
    if (!flat)
        reach = (size * ee::int_to_f((at.z < 0 ? at.z + 3 : at.z) >> 2)) / f(ram, e + 0x74);
    if (F::raw(0x45800000) < reach)
        reach = F::raw(0x45800000);
    r = ee::to_int(reach);
    if (lies) {
        bool any = false;
        for (const Spot& c : corner)
            any |= c.x >= 0x6C00 && c.x <= 0x9400 && c.y >= 0x7200 && c.y <= 0x8E00;
        if (!any)
            return false;
    } else if (rd16(ram, e + 0x8E) != 0 && (at.x < 0x6C00 - r || at.y < 0x7200 - r || r + 0x9400 < at.x || r + 0x8E00 < at.y)) {
        return false;
    }
    return true;
}

// One sprite, facing the camera or lying in the world. False when it is out of sight.
bool sprite(ByteSpan ram, u32 e, SpritePlace& places, Shapes& to) {
    const u32 flags = rd32(ram, e + 0x18);
    const bool lies = flags & 0x2000000;
    Seen seen;
    const Sight sight = exact_picture || ((flags & 0x80) && !lies) ? Sight::unsure : sprite_seen_fast(ram, e, places, seen);
    if (sight == Sight::out || (sight == Sight::unsure && !sprite_seen(ram, e, places, seen)))
        return false;
    const auto& [at, corner, r] = seen;
    const s32 nearer = 4 * s16(rd16(ram, e + 0x7A));
    const u32 blend = rd16(ram, e + 0x78);
    const u32 shows = u32(ee::to_int((F::raw(kOne) - f(ram, e + 0x64)) * f(ram, e + 0x70))) & 0xFF;
    u32 alpha = 0x80;
    u64 mix;
    if (blend == 1 || blend == 2)
        mix = u64(shows) << 32 | (blend == 1 ? 0x68 : 0x62);
    else if (blend == 3)
        mix = 0x89, alpha = 0;
    else
        mix = 0x44, alpha = shows;
    const u64 colour = u64(kOne) << 32 | alpha << 24 | ram[e + 0x7E] << 16 | ram[e + 0x7D] << 8 | ram[e + 0x7C];
    const auto spot = [&](F s, u32 t, u32 x, u32 y, s32 z) { to.corners.push_back({s32(x & 0xFFFF), s32(y & 0xFFFF), u32(z), u32(colour), s.host(), F::raw(t).host(), 1}); };
    if (lies) {
        for (u32 k = 0; k < 4; k++)
            spot(F::raw(k & 1 ? kOne : 0), k & 2 ? kOne : 0, u32(corner[k].x), u32(corner[k].y), corner[k].z + nearer);
        to.all.push_back({mix, kLying, u32(to.corners.size())});
        return true;
    }
    const u32 x0 = u32(at.x - r) & 0xFFFF, x1 = u32(at.x + r) & 0xFFFF, y0 = u32(at.y - r), y1 = u32(at.y + r);
    bool turned = flags & 0x8000000, over = false; // mirrored
    if (flags & 0x10000000) {
        const u32 which = u32(s32(s16(rd16(ram, e + 0x6C)))) ^ e >> 8;
        turned = which & 1, over = which & 2;
    }
    const u32 wide = u32(std::abs(s32(x1) - s32(x0))); // a wide one goes in strips on the console; the picture is the same without
    const u32 shift = !exact_picture || wide < 0x400 ? 0 : wide < 0x1000 ? 2 : wide < 0x2000 ? 3 : 4, n = 1u << shift;
    const u32 t0 = over ? kOne : 0, t1 = over ? 0 : kOne;
    const F s0 = F::raw(turned ? kOne : 0), s1 = F::raw(turned ? 0 : kOne);
    if (n == 1) {
        spot(s0, t0, x0, y0, at.z + nearer), spot(s1, t1, x1, y1, at.z + nearer);
    } else {
        const F step = (s1 - s0) * F::raw((127 - shift) << 23); // by n
        F s = s0;
        u32 x = x0;
        for (u32 k = 1; k <= n; k++) {
            const F to = s + step;
            const u32 next = x0 + u32((s32(k) * (s32(x1) - s32(x0))) >> shift);
            spot(s, t0, x, y0, at.z + nearer), spot(to, t1, next, y1, at.z + nearer);
            s = to, x = next;
        }
    }
    to.all.push_back({mix, kFacing, u32(to.corners.size())});
    return true;
}

// The sprite's shape, if there is something to see of it.
void sprite_or_older(std::span<u8> ram, u32 e, bool paused, SpritePlace& places, Shapes& to) {
    if (f(ram, e + 0x60) == F::raw(0) || f(ram, e + 0x64) == F::raw(kOne) || sprite(ram, e, places, to))
        return;
    const s32 life = s16(rd16(ram, e + 0x8E)); // out of sight it does not last
    if (paused || life == 0)
        return;
    wr16(ram, e + 0x8C, u16(rd16(ram, e + 0x8C) + 1));
    if (life < s16(rd16(ram, e + 0x8C)))
        wr32(ram, e + 0x18, rd32(ram, e + 0x18) | 0x10000);
}

// One of them by packets.
void sprite_packet(std::span<u8> ram, u64 tex0, const Shapes::One& it, std::span<const gs::FlatCorner> corners) {
    const bool lies = it.prim == kLying;
    const u32 n = u32(corners.size()), loops = lies ? 1 : n / 2, qwords = n + 7;
    Packet p;
    p.w(0x10000000 | qwords, 0, 0x11000000, 0x50000000 | qwords).w(5, lies ? 0x112A4000 : 0x112B4000, 0xE, 0);
    p.d(tex0, 7).d(it.mix, 0x43).d(0x53005, 0x48).d(5, 9).d(u64(kOne) << 32 | corners[0].rgba, 1);
    p.w(0x8000 | loops, lies ? 0x84000000 : 0x44000000, lies ? 0x52525252 : 0x5252, 0);
    for (const gs::FlatCorner& c : corners)
        p.d(u64(std::bit_cast<u32>(c.t)) << 32 | std::bit_cast<u32>(c.s), u64(c.z) << 32 | u64(u32(c.y)) << 16 | u32(c.x));
    p.send(ram);
}

// Those from `one` on, of one texture; `from`: the first one's corners. The first of a look says whether the others can join it, all at once.
void draw_shapes(std::span<u8> ram, u64 tex0, const Shapes& shapes, u32 one, u32 end) {
    const auto start = [&](u32 k) { return k ? shapes.all[k - 1].end : 0; };
    const auto corners = [&](u32 a, u32 b) { return std::span(shapes.corners).subspan(start(a), start(b) - start(a)); };
    while (one < end) {
        const Shapes::One& it = shapes.all[one];
        u32 next = one + 1;
        pen_register(7, tex0), pen_register(0x43, it.mix), pen_register(0x48, 0x53005), pen_register(9, 5);
        if (!pen_draw(ram, it.prim, corners(one, next))) {
            sprite_packet(ram, tex0, it, corners(one, next));
        } else if (it.prim == kFacing) {
            while (next < end && shapes.all[next].like(it))
                next++;
            if (next > one + 1 && !pen_more(corners(one + 1, next)))
                next = one + 1;
        }
        one = next;
    }
}

// All of a frame's: worked out from its start, maybe on a helper, and drawn in their turn. From there to here nothing changes what is read for them.
struct Sprites {
    struct Sheet {
        u32 texture, end; // the shapes that have it go up to there
    };
    std::span<u8> ram;
    Side* before = nullptr; // who has the pieces that are still to be put on the lists
    bool going = false, fighting = false, paused = false;
    Mat camera;
    std::vector<Sheet> sheets;
    Shapes shapes;

    void begin(std::span<u8> all, StepCall call) {
        const Out out{all, call};
        ram = all, fighting = rd32(ram, 0x1CC9600) != 0 && rd32(ram, 0x1CC9608) != 0;
        if (fighting)
            camera = load_m(ram, out(0x216670, {0})), paused = out(0x1A8F70) != 0;
    }
    void work() {
        nodes_wait(before);
        sheets.clear(), shapes.clear();
        SpritePlace places(camera);
        for (u32 bank = 0x1CDAFA0; bank < 0x1CDAFA0 + 16 * 0x27; bank += 16) {
            if (rd32(ram, bank + 12) != 1)
                continue;
            u32 texture = rd32(ram, bank + 4);
            for (s32 k = 0; k < s32(rd32(ram, bank)); k++, texture += 0x40) {
                u32 e = rd32(ram, texture + 0x38);
                if (e == 0)
                    continue;
                wr32(ram, texture + 0x38, 0);
                while (e) {
                    if (const u32 after = rd32(ram, e + 12); after != 0 && after + 0xA0 <= ram.size())
                        for (u32 k = 0; k < 0xA0; k += 0x20)
                            __builtin_prefetch(ram.data() + after + k);
                    if (fighting)
                        sprite_or_older(ram, e, paused, places, shapes);
                    const u32 next = rd32(ram, e + 12);
                    wr32(ram, e + 12, 0);
                    e = next;
                }
                sheets.push_back({texture, u32(shapes.all.size())});
            }
        }
    }
};
T4R_THREAD_LOCAL Sprites s_sprites;
T4R_THREAD_LOCAL Shapes s_item; // one drawn among other things

} // namespace

void draw_sprite_item(std::span<u8> ram, StepCall call, u32 item) {
    const Mat camera = load_m(ram, Out{ram, call}(0x216670, {0}));
    const u32 e = rd32(ram, item + 0x94);
    const u32 texture = rd32(ram, 0x1CDAFA4 + 16 * rd32(ram, e + 0x68)) + 0x40 * u32(s32(s16(rd16(ram, e + 0x88))));
    if (rd32(ram, 0x1CDE590) != texture) {
        wr32(ram, 0x1CDE590, texture);
        wr64(ram, 0x1CDE598, draw_texture(ram, texture));
    }
    SpritePlace places(camera);
    Shapes& shapes = s_item;
    shapes.clear();
    sprite_or_older(ram, e, Out{ram, call}(0x1A8F70) != 0, places, shapes);
    draw_shapes(ram, rd64(ram, 0x1CDE598), shapes, 0, u32(shapes.all.size()));
}

void draw_sprites_start(std::span<u8> ram, StepCall call) {
    Sprites& it = s_sprites;
    it.before = nullptr;
    if (call != hook_call_f || !side().any() || !draw_models() || !dispatch_unwatched())
        return nodes_over();
    it.before = nodes_hand_over();
    it.begin(ram, call), it.going = true;
    side().start(Side::kSprites, 1, [&it](u32) {
        const ee::Chopping chopping; // as in draw_frame
        it.work();
    });
}

void draw_sprites(std::span<u8> ram, StepCall call) {
    Sprites& it = s_sprites;
    if (std::exchange(it.going, false))
        side().over(Side::kSprites);
    else
        it.begin(ram, call), it.work();
    if (!it.fighting || draw_unseen())
        return;
    draw_model_state(ram, 1);
    u32 one = 0;
    for (const Sprites::Sheet& sheet : it.sheets) {
        draw_shapes(ram, draw_texture_whole(ram, sheet.texture), it.shapes, one, sheet.end);
        one = sheet.end;
    }
}

// The puffs of the low fog (docs/specs/specks.md §2, vu1_programs.md §5) as sprites: `when` 0 those nearer than the fighters, 1 the others.
static std::vector<gs::FlatCorner> fog_puffs(ByteSpan ram, const Mat& screen, s32 when) {
    std::vector<gs::FlatCorner> out;
    const auto real = [&](u32 a) { return ee::to_host(rd32(ram, a)); };
    const auto half = [&](u32 a) { return s32(s16(rd16(ram, a))); };
    float eye[4][4];
    for (u32 r = 0; r < 4; r++)
        for (u32 k = 0; k < 4; k++)
            eye[r][k] = F::raw(screen[r].v[k]).host();
    const float deep = real(0x355948), middle = real(0x357344);
    const s32 now = s32(rd32(ram, 0x357A78));
    const u32 block = rd32(ram, 0x357A80), shape = rd32(ram, 0x357AA4);
    u32 look = block + 0x50, times = block + 0x90, places = block + 0x110, group = block + 0x1B8;
    for (u32 kind = 0; kind < 2; kind++) {
        const u32 groups = rd32(ram, shape + 0x70 * kind);
        if (kind == 1) // its header follows the first kind's groups
            look = group + 8, times = group + 0x2C, places = group + 0x70, group += 0x110;
        const u32 rgb = (rd32(ram, look) & 255) | (rd32(ram, look + 4) & 255) << 8 | (rd32(ram, look + 8) & 255) << 16, fade = look + 16, mask = rd32(ram, times + 0x14);
        float st[4] = {0, 0, 1, 1};
        const auto turn = [&] {
            const float first = st[0];
            st[0] = st[1], st[1] = st[2], st[2] = st[3], st[3] = first;
        };
        for (u32 g = 0; g < groups; g++, group += 0x108)
            for (u32 r = group + 4; r < group + 0x104; r += 0x20) {
                const s32 time = s16(half(r + 4) + now);
                s32 phase = s16(s16(time & s32(rd32(ram, times + 0x24))) - s32(rd32(ram, times + 0x28)));
                phase = s16((phase < 0 ? -phase : phase) - s32(rd32(ram, times + 0x2C)));
                const float swing = std::sin(float(phase) * real(times + 0x20));
                float at[4], speed[4], moved[4]{}, sum[4];
                for (u32 k = 0; k < 4; k++)
                    at[k] = float(half(r + 8 + 2 * k)), speed[k] = float(half(r + 16 + 2 * k)) * 0.0625f;
                s32 age = s16(time & s32(mask)), until = half(r + 6);
                const float x = real(fade) - at[0], z = real(fade + 8) - at[2];
                for (u32 leg = 0; leg < 3; leg++) { // each with its own drag and pull
                    const s32 left = s16(age - until);
                    if (left <= 0)
                        break;
                    for (u32 k = 0; k < 4; k++) {
                        at[k] += moved[k], moved[k] = speed[k] * float(until);
                        speed[k] = real(places + 0x50 + 0x20 * leg + 4 * k) + speed[k] * real(places + 0x40 + 0x20 * leg + 4 * k);
                    }
                    age = left, until = leg < 2 ? half(r + 2 * leg) : 0;
                }
                for (u32 k = 0; k < 4; k++)
                    sum[k] = at[k] + moved[k];
                const float ix = x * real(times + 4), iz = z * real(times + 12); // the box they repeat in goes along
                if (std::signbit(iz))
                    sum[2] -= real(times + 8);
                sum[0] += float(s32(ix)) * real(times), sum[2] += float(s32(iz)) * real(times + 8);
                const float scale = float(half(r + 30)), wide = float(half(r + 24)) * scale, high = float(half(r + 26)) * scale;
                for (u32 k = 0; k < 4; k++)
                    sum[k] += speed[k] * float(age);
                turn();
                for (u32 c = 0; c < 4; c++) {
                    turn();
                    float p[3], v[4];
                    for (u32 k = 0; k < 3; k++)
                        p[k] = sum[k] + real(times + 0x30 + 4 * k) * swing + real(places + 16 * c + 4 * k);
                    for (u32 k = 0; k < 4; k++)
                        v[k] = eye[0][k] * p[0] + eye[1][k] * p[1] + eye[2][k] * p[2] + eye[3][k];
                    const float q = 1 / v[3], depth = v[2] * q, alpha = sum[3] - real(fade + 12) * v[3] - real(fade + 4) * q;
                    const float a[2] = {(v[0] - wide) * q, (v[1] - high) * q}, b[2] = {(v[0] + wide) * q, (v[1] + high) * q};
                    const auto on = [](float n) { return n >= 0 && n <= 4095; };
                    if (std::signbit(alpha) || (when == 0) != std::signbit(depth - middle) || !on(a[0]) || !on(a[1]) || !on(b[0]) || !on(b[1]) || !(std::fabs(depth * deep - 1) <= 1))
                        continue;
                    const u32 rgba = rgb | (u32(s32(alpha)) & 255) << 24;
                    out.push_back({s32(a[0] * 16), s32(a[1] * 16), u32(depth), rgba, st[2], st[3], 1});
                    out.push_back({s32(b[0] * 16), s32(b[1] * 16), u32(depth), rgba, st[0], st[1], 1});
                }
            }
    }
    return out;
}

void draw_blur(std::span<u8> ram, StepCall call, s32 when) {
    if (rd32(ram, 0x35733C) == 0 || s32(rd32(ram, 0x357340)) > when)
        return;
    const u32 bank = 0x1CDAFA0 + 16 * rd32(ram, 0x357A9C); // fn @ 0x23B9B0
    if (rd32(ram, bank + 12) != 1 || draw_texture(ram, rd32(ram, bank + 4) + 0x40 * rd32(ram, 0x357AA0)) == 0)
        return;
    const u32 screen = Out{ram, call}(0x216670, {0}), mesh = rd32(ram, 0x357A80);
    if (draw_models()) {
        const u32 block = rd32(ram, 0x357A80);
        const gs::FlatLook look{rd64(ram, block + 0x10), 5, 0x44, 0x53005, 0x256, true};
        const std::vector<gs::FlatCorner> puffs = fog_puffs(ram, load_m(ram, screen), when);
        if (puffs.empty() || pen_draw_as(ram, look, puffs)) {
            wr32(ram, 0x357340, u32(when + 1));
            return;
        }
    }
    Packet p;
    p.w(0x10000009, 0, 0x11000000, 0x01000404);
    std::array<u32, 36> v{0, 0x6C080020};
    for (u32 k = 0; k < 16; k++)
        v[2 + k] = rd32(ram, screen + 4 * k);
    const u32 rest[14] = {kOne, kOne, rd32(ram, 0x355948), kOne, kOne, kOne, kOne, kOne, 0, 0, rd32(ram, 0x357344), 0, rd32(ram, 0x357A78), when == 0 ? 0xFFFFu : 0x7FFFu};
    for (u32 k = 0; k < 14; k++)
        v[18 + k] = rest[k];
    for (u32 k = 0; k < 36; k += 4)
        p.w(v[k], v[k + 1], v[k + 2], v[k + 3]);
    p.ref(mesh, rd32(ram, 0x357A7C), 0, 0).send(ram);
    wr32(ram, 0x357340, u32(when + 1));
}

} // namespace t4r::fight
