// The reaction position follow, ported routine by routine from the facts in
// docs/specs/move_setup.md (the original's 0x1A0DE0). The original keeps its parameter block
// on its stack frame; this port uses the caller-provided frame address instead, with the same
// offsets (0x00..0x18 sample output, 0x20..0x38 the spaced copies, 0x40..0x58 the targets).

#include "fight/follow.h"

#include "base/ee_float.h"
#include "fight/keyframe.h"
#include "fight/speed.h"
#include "sdk/trig.h"

namespace t4r::fight {

namespace {

// The four rotated deltas of one parameter block: with c = cos(A), b = sin(A) (the original
// recomputes each inline several times — same bits every call),
// f0 = s20*c + s28*b, f1 = s20*b - s28*c, f2 = (s30+s20)*c + (s38+s28)*b,
// f3 = (s30+s20)*b - (s38+s28)*c.
struct Deltas {
    u32 f0, f1, f2, f3;
};

Deltas rotate_deltas(std::span<u8> ram, u32 frame, u32 A) {
    const u32 s20 = rd32(ram, frame + 0x20), s28 = rd32(ram, frame + 0x28);
    const u32 s30 = rd32(ram, frame + 0x30), s38 = rd32(ram, frame + 0x38);
    const u32 c = sdk::cosf(A), b = sdk::sinf(A);
    return {ee::add(ee::mul(s20, c), ee::mul(s28, b)), ee::sub(ee::mul(s20, b), ee::mul(s28, c)),
            ee::add(ee::mul(ee::add(s30, s20), c), ee::mul(ee::add(s38, s28), b)),
            ee::sub(ee::mul(ee::add(s30, s20), b), ee::mul(ee::add(s38, s28), c))};
}

// Sample at blend t, scale, copy buf[0,8,0x10,0x18] to frame+0x20..0x38 (the original's
// 0x1A0E88..0x1A0EB0 / 0x1A1000..0x1A1010).
void sample_and_copy(std::span<u8> ram, u32 source, u32 fighter, u32 frame, u32 t) {
    keyframe_sample(ram, source, frame, fighter, t);
    keyframe_scale(ram, frame, fighter);
    wr32(ram, frame + 0x20, rd32(ram, frame + 0x00));
    wr32(ram, frame + 0x28, rd32(ram, frame + 0x08));
    wr32(ram, frame + 0x30, rd32(ram, frame + 0x10));
    wr32(ram, frame + 0x38, rd32(ram, frame + 0x18));
}

} // namespace

void reaction_follow(std::span<u8> ram, u32 fighter, u32 source, u32 flag, u32 t, u32 frame) {
    const u32 mode = rd32(ram, fighter + 0x4C);
    if (mode != 0 && mode != 6) {
        if (mode < 8) {
            wr32(ram, fighter + 0x00, rd32(ram, fighter + 0xE00));
            wr32(ram, fighter + 0x08, rd32(ram, fighter + 0xE08));
        }
        return;
    }

    speed_smooth(ram, fighter);

    // First pass: sample at t, rotate, and put the targets at frame+0x40..0x58.
    sample_and_copy(ram, source, fighter, frame, t);
    const u32 px = rd32(ram, fighter + 0x00), py = rd32(ram, fighter + 0x08);
    wr32(ram, frame + 0x40, px);
    wr32(ram, frame + 0x48, py);
    wr32(ram, frame + 0x50, px);
    wr32(ram, frame + 0x58, py);
    // A = float(s16(u16 fighter+0xE)) * pi/32768 (the original negates the u16 first and
    // sign-extends the low 16 bits: s32 v = u16; v = -v; v = (v << 16) >> 16).
    const s32 neg = -s32(s16(rd16(ram, fighter + 0xE)));
    const u32 A = ee::mul(ee::from_int(neg), 0x38C90FDBu);
    const Deltas d1 = rotate_deltas(ram, frame, A);
    wr32(ram, frame + 0x40, ee::add(px, d1.f0));
    wr32(ram, frame + 0x48, ee::add(py, d1.f1));
    wr32(ram, frame + 0x50, ee::add(px, d1.f2));
    wr32(ram, frame + 0x58, ee::add(py, d1.f3));

    // Second pass at t - 1, or zeros when t == 0.
    u32 t2x = 0, t2y = 0, u2x = 0, u2y = 0;
    if (ee::compare(t, 0u) != 0) {
        sample_and_copy(ram, source, fighter, frame, ee::sub(t, 0x3F800000u));
        const Deltas d2 = rotate_deltas(ram, frame, A);
        t2x = d2.f0;
        t2y = d2.f1;
        u2x = d2.f2;
        u2y = d2.f3;
    }

    // Final position (0x1A10BC..0x1A111C), exact order of operations.
    u32 target, off, dx, dy, anchor_x, anchor_y;
    if (flag == 0) {
        target = rd32(ram, frame + 0x40);
        off = rd32(ram, frame + 0x48);
        dx = ee::sub(d1.f0, t2x);
        dy = ee::sub(d1.f1, t2y);
        anchor_x = rd32(ram, fighter + 0x14);
        anchor_y = rd32(ram, fighter + 0x1C);
    } else {
        target = rd32(ram, frame + 0x50);
        off = rd32(ram, frame + 0x58);
        dx = ee::sub(d1.f2, u2x);
        dy = ee::sub(d1.f3, u2y);
        anchor_x = rd32(ram, fighter + 0xE00);
        anchor_y = rd32(ram, fighter + 0xE08);
    }
    const u32 sx = ee::sub(target, anchor_x);
    const u32 sy = ee::sub(off, anchor_y);
    u32 fx = ee::sub(rd32(ram, fighter + 0x00), sx);
    u32 fy = ee::sub(rd32(ram, fighter + 0x08), sy);
    fx = ee::add(fx, dx);
    fy = ee::add(fy, dy);
    wr32(ram, fighter + 0x00, fx);
    wr32(ram, fighter + 0x08, fy);
}

void reaction_snap(std::span<u8> ram, u32 fighter, u32 other, u32 flag, u32 frame) {
    const u32 mode = rd32(ram, fighter + 0x4C);
    if (mode != 0 && mode != 6) {
        if (mode < 8) {
            wr32(ram, fighter + 0x00, rd32(ram, other + 0xE00));
            wr32(ram, fighter + 0x08, rd32(ram, other + 0xE08));
        }
        return;
    }
    if (flag != 0) {
        wr32(ram, fighter + 0x00, rd32(ram, other + 0x14));
        wr32(ram, fighter + 0x08, rd32(ram, other + 0x1C));
        return;
    }

    speed_smooth(ram, fighter);
    const u32 source = rd32(ram, rd32(ram, fighter + 0x334) + 0x00);
    keyframe_sample(ram, source, frame, fighter, 0u);
    keyframe_scale(ram, frame, fighter);

    // rot = (s20*c + s28*b, s20*b - s28*c) with A the other fighter's facing (the original
    // negates the u16 first and sign-extends: s32 v = u16; v = -v; v = (v << 16) >> 16).
    const u32 s20 = rd32(ram, frame + 0x00), s28 = rd32(ram, frame + 0x08);
    const s32 neg = -s32(s16(rd16(ram, other + 0xE)));
    const u32 A = ee::mul(ee::from_int(neg), 0x38C90FDBu);
    const u32 c = sdk::cosf(A), b = sdk::sinf(A);
    const u32 rot_x = ee::add(ee::mul(s20, c), ee::mul(s28, b));
    const u32 rot_z = ee::sub(ee::mul(s20, b), ee::mul(s28, c));

    // Stores (0x1A12A8..0x1A1304), exact order of operations.
    const u32 ox = rd32(ram, other + 0x00), oy = rd32(ram, other + 0x08);
    const u32 nx = ee::sub(ox, ee::sub(ee::add(ox, rot_x), rd32(ram, fighter + 0x14)));
    const u32 ny = ee::sub(oy, ee::sub(ee::add(oy, rot_z), rd32(ram, fighter + 0x1C)));
    wr32(ram, fighter + 0x00, nx);
    wr32(ram, fighter + 0x08, ny);
    wr16(ram, fighter + 0x2BC, 16);
    wr32(ram, fighter + 0x30C, ee::mul(ee::sub(ox, nx), 0x3D800000u));
    wr32(ram, fighter + 0x310, ee::mul(ee::sub(oy, ny), 0x3D800000u));
}

} // namespace t4r::fight
