// The frame's start and the fighters in the display list (J8.6), ported from docs/specs/draw_pass.md §4.

#include "fight/draw_fighters.h"

#include <initializer_list>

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
        wr64(ram, regs + 0x10, 0xA0000);
        wr64(ram, regs + 0x20, 0x720000006C00);
        wr64(ram, regs + 0x30, 0x1BF0000027F0000);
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
    for (u32 p = 0x1D42C70; p != end; p += 0x50)
        draw_send_tag(ram, p);
}

void draw_model_state(std::span<u8> ram, u32 which) {
    const u32 at = which == 1 ? 0x311980 : 0x311A20;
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

void draw_rig_layer(std::span<u8> ram, u32 rig, u32 layer, u32 pass) {
    const u32 slot = rig + 0xB0 * rd32(ram, rig + 0x1EC);
    if (rd32(ram, slot + 0x208) != layer)
        return;
    draw_send_tag(ram, slot + 0x210);
    draw_rig(ram, rig, pass);
}

void draw_fighters(std::span<u8> ram, u32 layer, u32 pass) {
    if (layer == 0)
        draw_model_state(ram, 0);
    for (u32 p = 0x357958; p != rd32(ram, 0x357960); p += 4)
        draw_rig_layer(ram, rd32(ram, p), layer, pass);
}

void draw_cloth(std::span<u8> ram, StepCall call, u32 rig) {
    const auto out = [&](u32 addr, std::initializer_list<u32> a) { return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0); };
    const u32 who = rd32(ram, rig + 0x174), costume = rd32(ram, rig + 0x1EC), cloth = 0x1CDFAF0 + 0xC0 * who;
    if (out(0x215E60, {0x200000, who}) == 0 || rd32(ram, rig + 0x1BC) == 0)
        return;
    draw_model_state(ram, 0);
    if (rd32(ram, cloth + 0x84) == 0)
        return;
    Mat light = scaled3(ram, rig + 0x120);
    const Mat place = load_m(ram, cloth);
    Mat lamps = transpose(mat_mul(transpose(load_m(ram, rig + 0xE0)), rigid_inverse(place)));
    const Mat screen = mat_mul(place, load_m(ram, out(0x216670, {0}))), view = mat_mul(place, load_m(ram, out(0x216640, {0})));
    V4 eye = sub4({{0, 0, 0, 0x3F800000}}, load(ram, rig + 0x160));
    light[0].v[3] = rd32(ram, 0x35741C); // the fog's two factors
    light[1].v[3] = rd32(ram, 0x357420);
    light[3].v[3] = rd32(ram, cloth + 0x74);
    for (u32 side = 0; side < 2; side++) {
        if (side == 0 || rd32(ram, 0x357AD8 + 4 * who) != 0) {
            const u32 set = 2 * costume + side, tex0 = 0x1CE0430 + 32 * who + 8 * set;
            draw_send_tag(ram, 0x1CDFDB0 + 0x140 * who + 0x50 * set);
            for (u32 user = 0x1CE0030 + 0x200 * who; rd32(ram, user) != 0; user += 4) {
                const u32 at = rd32(ram, user);
                wr32(ram, at, rd32(ram, tex0));
                wr32(ram, at + 4, rd32(ram, tex0 + 4));
            }
        }
        Packet p;
        p.w(0x10000017, 0, 0x11000000, 0x1400002B).w(0, 0, 0x01000404, 0x6C15000B);
        p.m(place).v(eye).m(screen).m(lamps).m(light).m(view).w(0x14000053, 0, 0, 0).send(ram);
        const u32 mesh = rd32(ram, cloth + 0x98), n = rd32(ram, mesh + 0x10);
        for (u32 k = 0, piece = rd32(ram, mesh + 0x14); s32(k) < s32(n); k++, piece += 16) {
            const u32 qwords = rd16(ram, piece);
            Packet().w(qwords | 0x10000000, rd32(ram, piece + 4), rd32(ram, piece + 8), rd32(ram, piece + 12)).send(ram);
            draw_send_ram(ram, rd32(ram, piece + 4), qwords);
        }
        if (side == 0) { // then the inside
            lamps = scaled_rows(lamps, load(ram, 0x329250));
            eye.v[3] = 1;
        }
    }
}

} // namespace t4r::fight
