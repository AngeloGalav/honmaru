// Tekken Force's camera (J8.5), ported from docs/specs/tekken_force.md §4.

#include "fight/force_camera.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kCamera = 0x2CA540, kGoal = 0x1CC9910, kWay = 0x1CC9920, kSettings = 0x1CC9930;
constexpr u32 kOne = 0x3F800000, kHalf = 0x3F000000, kHundred = 0x42C80000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    F real(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const { return F::raw((*this)(addr, a, f)); }
};

F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
F lit(u32 bits) { return F::raw(bits); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
void copy16(std::span<u8> ram, u32 to, u32 from) {
    for (u32 b = 0; b < 16; b += 4)
        wr32(ram, to + b, rd32(ram, from + b));
}

} // namespace

F camera_angles(std::span<u8> ram, StepCall call, u32 eye, u32 at, u32 pitch, u32 yaw) {
    const Out out{ram, call};
    const F x = real(ram, eye) - real(ram, at), y = real(ram, eye + 4) - real(ram, at + 4), z = real(ram, eye + 8) - real(ram, at + 8);
    const F all = ee::sqrt(x * x + y * y + z * z), floor = ee::sqrt(x * x + z * z), scale = real(ram, 0x3554EC);
    const u32 round = u32(ee::to_int(out.real(0x297EA8, {}, {x.bits, z.bits}) * scale)) & 0xFFFF;
    const s32 up = ee::to_int(out.real(0x297EA8, {}, {y.bits, floor.bits}) * scale);
    wr32(ram, pitch, (0u - u32(up)) & 0xFFFF);
    wr32(ram, yaw, (0x10000 - round) & 0xFFFF);
    return all;
}

F camera_blend_round(std::span<u8> ram, StepCall call, u32 to, u32 aim, u32 eye, u32 at, u32 last_eye, u32 last_at, u32 sp, F lens, F part, F turn) {
    const Out out{ram, call};
    const F now = out.real(0x215F60, {eye, at, sp, sp + 4}), rest = lit(kOne) - part;
    const F last = out.real(0x215F60, {last_eye, last_at, sp + 8, sp + 12});
    const F reach = now * part + last * rest;
    for (u32 b = 0; b < 12; b += 4)
        put(ram, aim + b, real(ram, at + b) * part + real(ram, last_at + b) * rest);
    wr32(ram, aim + 12, kOne);
    u32 angle[2];
    for (u32 k = 0; k < 2; k++) {
        const u32 from = rd32(ram, sp + 8 + 4 * k);
        s32 gap = s32(rd32(ram, sp + 4 * k) - from);
        if (gap > 0x8000)
            gap -= 0x10000;
        else if (gap < -0x8000)
            gap += 0x10000;
        angle[k] = from + u32(ee::to_int(ee::int_to_f(gap) * turn));
    }
    out(0x2163A8, {sp + 0x10, sp + 0x14, sp + 0x18, angle[0], angle[1], 0}, {reach.bits});
    for (u32 b = 0; b < 12; b += 4)
        put(ram, to + b, real(ram, aim + b) + real(ram, sp + 0x10 + b));
    wr32(ram, to + 12, kOne);
    return lens;
}

void force_camera(std::span<u8> ram, StepCall call, u32 shot, u32 one, u32 two, u32 sp) {
    const Out out{ram, call};
    const u32 set = kSettings + 0x48 * rd32(ram, 0x356C40), self = ram[0x2A8C21] != 0 ? two : one, wanted = rd32(ram, self + 0x68);
    const auto marker = [&](u32 who) { return out(0x25C0F0, {who}) != 0; };

    // Whom it looks at: a new target only after a while when the old one lives.
    if (s32(rd32(ram, shot + 0x5C)) == -1234) {
        wr32(ram, shot + 0x58, wanted);
        wr32(ram, shot + 0x5C, ~0u);
        wr32(ram, shot + 0x54, wanted);
    } else if (const u32 had = rd32(ram, shot + 0x54); had != wanted) {
        const bool waits = !marker(had) && s32(rd32(ram, had + 0x6BC)) > 0;
        wr32(ram, shot + 0x5C, waits ? rd32(ram, set + 0x40) : 0);
        wr32(ram, shot + 0x54, wanted);
    }
    const s32 wait = s32(rd32(ram, shot + 0x5C));
    u32 seen = rd32(ram, shot + 0x54);
    if (wait > 0) {
        seen = rd32(ram, shot + 0x58);
        wr32(ram, shot + 0x5C, u32(wait - 1));
    } else if (wait == 0) {
        wr32(ram, shot + 0x5C, ~0u);
        wr32(ram, shot + 0x58, seen);
    }

    const bool thrown = rd16(ram, self + 0x14C) != 0 && rd16(ram, self + 0x168) - 0xEu >= 9;
    const u32 spot = sp + 0x10, goal = sp + 0x20, way = sp + 0x40, side = sp + 0x50;
    out(0x21D770, {kCamera, spot, self});
    out(0x21D850, {kCamera, self});
    if (rd32(ram, shot + 0xD8) != 0) {
        for (u32 b = 0; b < 12; b += 4)
            wr32(ram, goal + b, rd32(ram, seen + 0xE00 + b));
    } else { // follows the target, late
        const F late = real(ram, set + (marker(seen) ? 0x3C : 0x38)) * real(ram, 0x35570C);
        for (u32 b : {0u, 8u})
            put(ram, goal + b, real(ram, seen + 0xE00 + b) + (real(ram, kGoal + b) - real(ram, seen + 0xE00 + b)) * late);
        wr32(ram, goal + 4, rd32(ram, seen + 0xE04));
    }
    wr32(ram, goal + 12, kOne);
    wr32(ram, shot + 0xD8, 0);
    copy16(ram, kGoal, goal);

    // Behind the player on the line from the target; the last line when they are too close or in a throw.
    out(0x1D4D38, {way, spot, goal});
    wr32(ram, way + 4, 0);
    const F x = real(ram, way), z = real(ram, way + 8);
    if (thrown || x * x + z * z < real(ram, set + 0x2C))
        copy16(ram, way, kWay);
    else
        out(0x1D4E90, {way, way});
    const u32 eye = shot + 0x60, at = shot + 0x70, last_eye = shot + 0x90, last_at = shot + 0xA0;
    out(0x1D4DD8, {side, way}, {rd32(ram, set + 0x18)});
    out(0x1D4CF8, {eye, side, spot});
    copy16(ram, kWay, way);
    const F ahead = -real(ram, set + 0x1C);
    out(0x1D4DD8, {side, way}, {(thrown ? ahead * lit(kHalf) : ahead).bits});
    out(0x1D4CF8, {at, side, spot});
    put(ram, eye + 4, out.real(0x2185D0, {spot}) + real(ram, set + 0x20));
    put(ram, at + 4, out.real(0x2185D0, {at}) + real(ram, set + 0x28));
    if (real(ram, eye + 4) < F())
        wr32(ram, eye + 4, 0);
    if (real(ram, at + 4) < F())
        wr32(ram, at + 4, rd32(ram, eye + 4));
    const u32 reach = out(0x21CB58, {kCamera, eye, at});
    const F drop = real(ram, eye + 4) - real(ram, at + 4);

    // How far it may turn in a frame.
    const auto lines = [&](u32 w) {
        out(0x1D4D38, {way, eye, at});
        out(0x1D4D38, {side, last_eye, last_at});
        for (u32 v : {way, side}) {
            wr32(ram, v + 4, 0);
            if (w != 0)
                wr32(ram, v + 12, w);
        }
        for (u32 v : {way, side})
            out(0x1D4E90, {v, v});
        return out(0x1D4F78, {way, side});
    };
    const u32 same = lines(kOne);
    out(0x1D4F58, {sp + 0x60, way, side});
    F turned = out.real(0x297CA8, {}, {same}) * real(ram, 0x355710);
    if (F() < real(ram, sp + 0x64))
        turned = -turned;
    if (rd32(ram, shot + 8) != 0) {
        const F least = real(ram, set + 0xC), most = real(ram, set + 0x10);
        if (turned < least || most < turned) {
            const F by = ((turned < least ? least : most) - turned) * real(ram, 0x355714);
            const F cos = out.real(0x297988, {}, {by.bits}), sin = out.real(0x297B30, {}, {by.bits});
            const F sx = real(ram, side), sz = real(ram, side + 8);
            put(ram, side, sx * cos - sz * sin);
            put(ram, side + 8, sx * sin + sz * cos);
        }
        out(0x1D4DB8, {side, side}, {reach});
        put(ram, side + 4, drop);
        out(0x1D4CF8, {eye, at, side});
    }
    lines(0);

    wr32(ram, shot + 0x20, 0);
    wr32(ram, shot + 0x88, kOne);
    wr32(ram, shot + 0x80, rd32(ram, set + 0x14));
    wr32(ram, shot + 0x84, 0);
    if (rd32(ram, 0x2CA7B0) == 7 && rd32(ram, 0x2CA7B4) < 3 && rd32(ram, 0x2CA7B8) == 0)
        wr32(ram, shot + 0x20, 1);
    if (rd32(ram, shot + 0x20) == 0) {
        const u32 kind = rd32(ram, set + 0x44), lens = rd32(ram, shot + 0x80), last = rd32(ram, shot + 0xB0);
        const u32 part = (real(ram, set + 0x30) / lit(kHundred)).bits;
        if (kind == 0)
            wr32(ram, shot + 0x80, out(0x21DBA8, {kCamera, way, side, eye, at, last_eye, last_at},
                                       {lens, last, part, (real(ram, set + 0x34) / lit(kHundred)).bits}));
        else if (kind == 1)
            wr32(ram, shot + 0x80, out(0x21D9E0, {kCamera, way, side, eye, at, last_eye, last_at, 1}, {lens, last, part}));
        copy16(ram, eye, way);
        copy16(ram, at, side);
    }
    copy16(ram, last_eye, eye);
    copy16(ram, last_at, at);
    for (u32 b = 0; b < 12; b += 4)
        wr32(ram, shot + 0xB0 + b, rd32(ram, shot + 0x80 + b));
    out(0x218888, {shot, eye, at, u32(ee::to_int(real(ram, shot + 0x84)))}, {rd32(ram, shot + 0x80), rd32(ram, shot + 0x88)});
}

} // namespace t4r::fight
