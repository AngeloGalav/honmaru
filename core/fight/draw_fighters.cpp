// The frame's start and the fighters in the display list (J8.6), ported from docs/specs/draw_pass.md §4.

#include "fight/draw_fighters.h"
#include "fight/draw_frame.h"

#include <algorithm>
#include <initializer_list>
#include <utility>
#include <vector>

#include "base/ee_float.h"
#include "base/rounding.h"
#include "fight/draw_nodes.h"
#include "fight/draw_pen.h"
#include "fight/real.h"
#include "fight/rig_frame.h"
#include "fight/second_pose.h"
#include "platform/side.h"

namespace t4r::fight {

namespace {

using namespace vec;

constexpr u32 kPerMetre = 0x3C000000; // 1/128
constexpr u32 kEnvironment = 0x2CDCC0;

Mat scaled3(ByteSpan ram, u32 at) { // the first three rows' x, y, z a 128th
    Mat m = load_m(ram, at);
    for (u32 i = 0; i < 3; i++)
        m[i] = scale3(m[i], kPerMetre);
    return m;
}
Mat scaled_rows(Mat m, const V4& by) {
    for (u32 i = 0; i < 3; i++)
        m[i] = scale4(m[i], by.v[i]);
    return m;
}

} // namespace

void draw_environment(std::span<u8> ram) {
    Packet p;
    auto entry = [&](u32 k) {
        p.ram(ram, kEnvironment + 16 * k, 1);
        u32& tag = p[4 * p.qwords() - 4];
        tag = (tag & 0xFFFF) | 0x30000000;
        return p[4 * p.qwords() - 3];
    };
    entry(0);
    const u32 at = kEnvironment + 32, n = rd16(ram, at); // the picture's circuits, by the field and the buffer
    p.ram(ram, at, 1);
    p[4 * p.qwords() - 4] = n | 0x10000000;
    p.ram(ram, rd32(ram, at + 4), n);
    const u32 last = 4 * p.qwords() - 12;
    const u32 circuit = 0x31E480 + 8 * ram[0x1CCAFB6], buffer = 0x31E4C8 + 8 * rd32(ram, 0x1CCAFA4);
    for (u32 k = 0; k < 2; k++) {
        p[last + 4 + k] = rd32(ram, circuit + 4 * k);
        p[last + 8 + k] = rd32(ram, buffer + 4 * k);
    }
    entry(3);
    for (u32 k : {0x10u, 0x11u}) { // both contexts: the frame at page 0, 640 by 448, no half-line offset
        const u32 regs = entry(k);
        // Always the same: written once, as another thread may be reading the last frame's list.
        const auto put = [&](u32 at, u64 v) {
            if (rd64(ram, at) != v)
                wr64(ram, at, v);
        };
        put(regs + 0x10, 0xA0000), put(regs + 0x20, 0x720000006C00), put(regs + 0x30, 0x1BF0000027F0000);
        pen_registers(ram, regs + 0x10, 6);
    }
    p.send(ram);
}

void draw_list_split(std::span<u8> ram) {
    Packet().ref(0x31E740, 0x11, 0x10000000, 0x50000011).w(0x70000000, 0, 0, 0).send(ram);
}

void draw_queued(std::span<u8> ram) {
    if (rd32(ram, 0x357434) == 0)
        return;
    wr32(ram, 0x357434, 0);
    const u32 end = rd32(ram, 0x1D43670);
    for (u32 p = 0x1D42C70; p != end; p += 0x50) {
        if (gs::ModelSink* const to = draw_models())
            to->owner(gs::ModelSink::kPeople), list_textures(ram, p), to->owner(0);
        draw_send_tag(ram, p);
    }
}

void draw_model_state(std::span<u8> ram, u32 which) {
    const u32 at = which == 1 ? 0x311980 : 0x311A20;
    pen_registers(ram, at + 0x10, 7), pen_registers(ram, at + 0x90, 1);
    Packet().ref(at, 8, 0x11000000, 0x50000008).ref(at + 0x80, 2, 0, 0x50000002).send(ram);
}

void draw_mesh_list(std::span<u8> ram, u32 count, u32 list) {
    for (s32 left = s32(count); left > 0;) {
        draw_send_ram(ram, list, 1);
        left--;
        const s32 matrices = (rd32(ram, list + 8) & 0xFFFFFF) == 0 ? s32(rd32(ram, list + 4)) : 0;
        list += 16;
        for (s32 k = 0; k < matrices; k++, left--, list += 16)
            Packet().ram(ram, list, 1).ram(ram, rd32(ram, list + 4), 4).send(ram);
    }
}

// The rig without packets to the sink, each block's number to `added`; its owner stays the rig. False: something of it needs packets, and some may have
// been added before that showed.
template <class Added> static bool rig_blocks(ByteSpan ram, u32 rig, u32 pass, gs::ModelSink& to, Added added) {
    const auto rows = [&](float (*m)[4], u32 at, u32 n) {
        const u8* const p = ram.subspan(at, 16 * n).data();
        for (u32 r = 0; r < n; r++)
            Real4::ram(p + 16 * r).to(m[r]);
    };
    const u32 model = rd32(ram, rig + 0xB0 * rd32(ram, rig + 0x1EC) + 0x200);
    gs::MeshSkin skin;
    std::memset(static_cast<void*>(&skin), 0, offsetof(gs::MeshSkin, bone));
    gs::ModelAt at;
    rows(&skin.offset, rig, 1), rows(&skin.towards, rig + 0x10, 1), rows(at.clip, rig + 0x20, 4), rows(skin.lights, rig + 0x60, 3);
    rows(skin.colour, rig + 0xA0, 3), rows(&skin.ambient, rig + 0xD0, 1);
    for (auto& c : skin.colour)
        for (u32 k = 0; k < 3; k++)
            c[k] *= 1.0f / 128;
    at.fog = skin.colour[1][3], at.fog_by_w = skin.colour[0][3];
    std::vector<gs::RigBatch> batches; // its own: the two fighters may be done side by side
    batches.reserve(40);
    gs::RigBatch b{};
    for (u32 list = 0; list < 10; list++) {
        if (rd32(ram, 0x356988) == 1 && list >= 5)
            break;
        const u32 mesh = rd32(ram, model + 0x88 + 4 * list + 0x28 * pass);
        if (!mesh)
            continue;
        u32 entry = rd32(ram, mesh + 4);
        for (s32 left = s32(rd32(ram, mesh)); left > 0; left--, entry += 16) {
            const u32 word = rd32(ram, entry), from = rd32(ram, entry + 4) & 0x1FFFFFFF, qwords = word & 0xFFFF;
            if ((word >> 28 & 7) != 3)
                return false;
            if ((rd32(ram, entry + 8) & 0xFFFFFF) == 0 && qwords == 0) { // bones follow
                for (s32 bones = s32(from); bones > 0; bones--) {
                    left--, entry += 16;
                    const u32 code = rd32(ram, entry + 12), slot = (code & 0x3FF) - 0x0E;
                    if (code >> 16 != 0x6C04 || slot % 4 || slot / 4 >= gs::MeshSkin::kBones)
                        return false;
                    b.bone[slot / 4] = rd32(ram, entry + 4) & 0x1FFFFFFF;
                }
            } else if (qwords == 1) { // the double buffer
                for (u32 k = 0; k < 4; k++)
                    if (const u32 code = rd32(ram, from + 4 * k); code >> 24 == 3)
                        b.base = code & 0x3FF;
                    else if (code >> 24 == 2)
                        b.offset = code & 0x3FF;
            } else {
                b.at = from, b.bytes = 16 * qwords, batches.push_back(b);
            }
        }
    }
    u32 first = 0;
    if (const u32 n = exact_picture ? 0 : to.add_rig(ram, at, skin, batches, first)) {
        for (u32 k = 0; k < n; k++)
            added(first + k);
        return true;
    }
    std::memset(static_cast<void*>(skin.bone), 0, sizeof skin.bone); // by packets, or a batch at a time
    u32 there[gs::MeshSkin::kBones] = {};
    for (const gs::RigBatch& one : batches) {
        if (!to.has_posed(ram, one.at, one.bytes, one.base, one.offset))
            return false;
        for (u32 k = 0; k < gs::MeshSkin::kBones; k++)
            if (one.bone[k] != there[k])
                rows(skin.bone[k], there[k] = one.bone[k], 4);
        added(to.add_posed(at, skin));
    }
    return true;
}

namespace {
u32 rig_textures(ByteSpan ram, u32 rig) { return rig + 0xB0 * rd32(ram, rig + 0x1EC) + 0x210; }

// The fighters of a frame. Each is drawn in two passes, with the same textures. A helper, if there is one, does both of both from the frame's start:
// what they are made of (fighters_ready's matrices, the models) stays as it is until the frame's end, and nothing of it goes back into the RAM.
struct Rigs {
    gs::ModelSink* const* beside = nullptr; // one for each fighter
    bool frame = false; // between draw_rigs_start and draw_rigs_over
    bool going = false, never = false; // never: one needed packets, in this program's run
    std::span<u8> ram;
    u32 n = 0;
    struct {
        u32 rig;
        const void* bones; // still to be made, or null
        bool listed, asked[2], good[2]; // its textures are with the sink; a pass's mark is in the list; the sink could take it
    } of[2];

    void work(u32 k) {
        const ee::Chopping chopping; // as in draw_frame
        gs::ModelSink& to = *beside[k];
        if (of[k].bones)
            bones_work(ram, of[k].bones);
        to.owner(of[k].rig);
        list_textures_to(to, ram, rig_textures(ram, of[k].rig));
        for (u32 pass = 0; pass < 2; pass++) {
            to.group(gs::ModelSink::kRigs + 2 * k + pass);
            of[k].good[pass] = rig_blocks(ram, of[k].rig, pass, to, [](u32) {});
        }
    }
};
T4R_THREAD_LOCAL Rigs s_rigs;
} // namespace

void draw_rigs_beside(gs::ModelSink* const* sink) { s_rigs.beside = sink; }

void draw_rigs_start(std::span<u8> ram) {
    chains_over();
    Rigs& it = s_rigs;
    it.ram = ram, it.frame = true, it.n = 0;
    for (u32 p = 0x357958; p != rd32(ram, 0x357960) && it.n < std::size(it.of); p += 4)
        it.of[it.n++] = {rd32(ram, p), bones_waiting(rd32(ram, p)), false, {}, {}};
    it.going = it.n && it.beside && draw_models() && !it.never && !draw_unseen() && !exact_picture;
    for (u32 k = 0; k < 2; k++) // those of a fighter who is not drawn, or whom this thread draws
        if (const u32 rig = rd32(ram, rd32(ram, 0x2A9420 + 4 * k) + 0xF08); const void* const bones = bones_waiting(rig)) {
            const bool later = it.going && std::any_of(it.of, it.of + it.n, [&](const auto& one) { return one.rig == rig; });
            if (!later)
                bones_work(ram, bones);
        }
    bones_may_wait(false);
    if (it.going)
        side().start(Side::kRigs, it.n, [&it](u32 k) { it.work(k); });
}

static bool draw_rig_plain(std::span<u8> ram, u32 rig, u32 pass) {
    gs::ModelSink* const to = draw_models();
    if (!to)
        return false;
    if (draw_unseen())
        return true;
    bool listed = false;
    if (s_rigs.frame)
        for (u32 k = 0; k < s_rigs.n; k++)
            if (auto& one = s_rigs.of[k]; one.rig == rig) {
                if (s_rigs.going) {
                    one.asked[pass] = true;
                    return draw_model_mark(ram, to->add_group(gs::ModelSink::kRigs + 2 * k + pass)), true;
                }
                listed = std::exchange(one.listed, true);
            }
    to->owner(rig);
    if (!listed)
        list_textures(ram, rig_textures(ram, rig));
    const u32 before = draw_list_at();
    const bool good = rig_blocks(ram, rig, pass, *to, [&](u32 number) { draw_model_mark(ram, number); });
    to->owner(0);
    if (!good)
        draw_list_set(before); // all of it goes by packets
    return good;
}

void draw_rig(std::span<u8> ram, u32 rig, u32 pass) {
    const u32 model = rd32(ram, rig + 0xB0 * rd32(ram, rig + 0x1EC) + 0x200);
    Packet p;
    p.w(0x10000010, 0, 0x11000000, 0).w(0, 0, 0x01000404, 0x6C0E0000).ram(ram, rig, 2);
    p.m(load_m(ram, rig + 0x20)).m(load_m(ram, rig + 0x60));
    Mat light = scaled3(ram, rig + 0xA0);
    light[3] = load(ram, rig + 0xD0);
    p.m(light).w(0, 0, 0, 0).send(ram);
    for (u32 half = 0; half < 2; half++) {
        if (rd32(ram, 0x356988) == 1 && half == 1)
            continue;
        for (u32 k = 0; k < 5; k++)
            if (const u32 mesh = rd32(ram, model + 0x88 + 4 * k + 0x14 * half + 0x28 * pass))
                draw_mesh_list(ram, rd32(ram, mesh), rd32(ram, mesh + 4));
    }
}

void draw_rig_whole(std::span<u8> ram, u32 rig, u32 pass) {
    if (draw_rig_plain(ram, rig, pass))
        return;
    draw_send_tag(ram, rig_textures(ram, rig));
    draw_rig(ram, rig, pass);
}

void draw_rigs_over(std::span<u8> ram) {
    Rigs& it = s_rigs;
    it.frame = false;
    if (!std::exchange(it.going, false))
        return;
    side().over(Side::kRigs);
    for (u32 k = 0; k < it.n; k++)
        for (u32 pass = 0; pass < 2; pass++)
            if (it.of[k].asked[pass] && !it.of[k].good[pass]) { // out of its order, in one frame: from the next on this thread does it all
                it.never = true;
                draw_send_tag(ram, rig_textures(ram, it.of[k].rig));
                draw_rig(ram, it.of[k].rig, pass);
            }
}

void draw_rig_layer(std::span<u8> ram, u32 rig, u32 layer, u32 pass) {
    const u32 slot = rig + 0xB0 * rd32(ram, rig + 0x1EC);
    if (rd32(ram, slot + 0x208) != layer)
        return;
    draw_rig_whole(ram, rig, pass);
}

void draw_fighters(std::span<u8> ram, u32 layer, u32 pass) {
    if (layer == 0)
        draw_model_state(ram, 0);
    for (u32 p = 0x357958; p != rd32(ram, 0x357960); p += 4)
        draw_rig_layer(ram, rd32(ram, p), layer, pass);
}

namespace {
// The costume's textures for one side of the cloth: where its model finds them, and for the sink themselves.
struct ClothSide {
    u32 who, set, cloth, images;
    ClothSide(ByteSpan ram, u32 rig, u32 side)
        : who(rd32(ram, rig + 0x174)), set(2 * rd32(ram, rig + 0x1EC) + side), cloth(0x1CDFAF0 + 0xC0 * who), images(0x1CDFDB0 + 0x140 * who + 0x50 * set) {}
    bool own(ByteSpan ram) const { return set % 2 == 0 || rd32(ram, 0x357AD8 + 4 * who) != 0; } // else the inside has the outside's
    template <class Each> void users(ByteSpan ram, Each each) const { // the model's words for its texture, and what belongs there
        const u64 tex0 = rd64(ram, 0x1CE0430 + 32 * who + 8 * set);
        for (u32 user = 0x1CE0030 + 0x200 * who; rd32(ram, user) != 0; user += 4)
            each(rd32(ram, user), tex0);
    }
    void textures(std::span<u8> ram, gs::ModelSink* to) const {
        users(ram, [&](u32 at, u64 tex0) { wr64(ram, at, tex0); });
        if (to)
            to->owner(cloth), list_textures(ram, images);
    }
    bool model(ByteSpan ram, gs::ModelSink* to, gs::MovingModel& from) const { return to->owner(cloth), to->has_moving(ram, rd32(ram, cloth + 0x98), from, set % 2, set % 2); }
};
struct ClothsLater { // those whose place in the list is kept, and whose corners a helper is still at
    u32 n = 0;
    struct { u32 rig, number[2]; } of[2];
    bool never = false; // one needed packets: in this program's run the drawing waits for them all
};
T4R_THREAD_LOCAL ClothsLater s_later;
} // namespace

void draw_cloth(std::span<u8> ram, StepCall call, u32 rig) {
    const auto out = [&](u32 addr, std::initializer_list<u32> a) { return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0); };
    const u32 who = rd32(ram, rig + 0x174), cloth = 0x1CDFAF0 + 0xC0 * who;
    if (out(0x215E60, {0x200000, who}) == 0 || rd32(ram, rig + 0x1BC) == 0)
        return;
    if (draw_unseen()) { // its model is left with the last side's texture; a helper may stay at the cloth until the next step, if that is there already
        const ClothSide inside(ram, rig, 1), last = inside.own(ram) ? inside : ClothSide(ram, rig, 0);
        bool there = rd32(ram, cloth + 0x84) == 0;
        if (!there)
            there = true, last.users(ram, [&](u32 at, u64 tex0) { there &= rd64(ram, at) == tex0; });
        if (!there)
            cloth_over(), last.textures(ram, nullptr);
        return;
    }
    draw_model_state(ram, 0);
    if (rd32(ram, cloth + 0x84) == 0)
        return;
    gs::ModelSink* const to = draw_models();
    const bool later = cloth_going() && to && !s_later.never && s_later.n < std::size(s_later.of);
    if (!later)
        cloth_over();
    Mat light = scaled3(ram, rig + 0x120);
    const Mat place = load_m(ram, cloth);
    Mat lamps = transpose(mat_mul(transpose(load_m(ram, rig + 0xE0)), rigid_inverse(place)));
    const Mat screen = mat_mul(place, load_m(ram, out(0x216670, {0}))), view = mat_mul(place, load_m(ram, out(0x216640, {0})));
    V4 eye = sub4({{0, 0, 0, 0x3F800000}}, load(ram, rig + 0x160));
    light[0].v[3] = rd32(ram, 0x35741C); // the fog's two factors
    light[1].v[3] = rd32(ram, 0x357420);
    light[3].v[3] = rd32(ram, cloth + 0x74);
    if (later)
        s_later.of[s_later.n].rig = rig;
    gs::MovingModel here;
    bool textured = false; // the packets' way: its texture is there
    for (u32 side = 0; side < 2; side++) {
        const ClothSide it(ram, rig, side);
        if (!later && it.own(ram))
            it.textures(ram, to), textured = false;
        if (later || (to && it.model(ram, to, here))) {
            gs::ModelAt at = model_at(place, screen, lamps, light, view);
            at.scroll[0] = ee::to_host(eye.v[0]), at.scroll[1] = ee::to_host(eye.v[1]), at.turned = u16(eye.v[3]) != 0, at.cut = false;
            const u32 number = later ? to->add_later(at) : to->add(at);
            draw_model_mark(ram, number);
            if (later)
                s_later.of[s_later.n].number[side] = number;
        } else {
            const u32 mesh = rd32(ram, cloth + 0x98), n = rd32(ram, mesh + 0x10);
            if (!textured)
                draw_send_tag(ram, it.own(ram) ? it.images : it.images - 0x50), textured = true;
            Packet p;
            p.w(0x10000017, 0, 0x11000000, 0x1400002B).w(0, 0, 0x01000404, 0x6C15000B);
            p.m(place).v(eye).m(screen).m(lamps).m(light).m(view).w(0x14000053, 0, 0, 0).send(ram);
            for (u32 k = 0, piece = rd32(ram, mesh + 0x14); s32(k) < s32(n); k++, piece += 16) {
                const u32 qwords = rd16(ram, piece);
                Packet().w(qwords | 0x10000000, rd32(ram, piece + 4), rd32(ram, piece + 8), rd32(ram, piece + 12)).send(ram);
                draw_send_ram(ram, rd32(ram, piece + 4), qwords);
            }
        }
        if (to)
            to->owner(0);
        if (side == 0) { // then the inside
            lamps = scaled_rows(lamps, load(ram, 0x329250));
            eye.v[3] = 1;
        }
    }
    s_later.n += later;
}

void draw_cloth_over(std::span<u8> ram, StepCall call) {
    if (!s_later.n)
        return;
    cloth_over();
    gs::ModelSink* const to = draw_models();
    for (u32 k = 0, n = std::exchange(s_later.n, 0); k < n; k++) {
        const auto& one = s_later.of[k];
        bool all = true;
        gs::MovingModel here, *from = cloth_model(one.rig);
        if (!from)
            from = &here;
        for (u32 side = 0; side < 2; side++) { // both with the textures as they are at its turn
            const ClothSide it(ram, one.rig, side);
            if (it.own(ram))
                it.textures(ram, to);
            const bool is = it.model(ram, to, *from);
            to->came(one.number[side], is), all &= is;
        }
        to->owner(0);
        if (!all) // out of its order, in one frame
            s_later.never = true, draw_cloth(ram, call, one.rig);
    }
}

} // namespace t4r::fight
