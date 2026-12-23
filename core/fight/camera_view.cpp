// The camera view builder, ported from the facts in docs/specs/camera_view.md (the original's
// 0x216BB8). Every callee goes through the dispatcher hook, so the ported ones run as ports and the
// five unported ones (0x297C20, 0x298110, 0x2161A8, 0x18D3A0, 0x180498) run as the original, exactly
// as the original jal'd them.

#include "fight/camera_view.h"

#include <bit>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kBlock = 0x1CC9620;  // the camera working block (camera.md §1)
constexpr u32 kUpSrc = 0x317A60;   // the up-vector source quad (0, -1, 0, 1)
constexpr u32 kPi = 0x355530;      // gp-0x7640: π
constexpr u32 kRollScale = 0x355534;   // gp-0x763C: 2π/65536
constexpr u32 kRollScaleNeg = 0x355538; // gp-0x7638: the same, the v1 > 0x7FFF path
constexpr u32 kYawScale = 0x35553C;  // gp-0x7634: the same, the yaw angle
constexpr u32 kAtanScale = 0x355540; // gp-0x7630: 10430.3779
constexpr u32 kAspect = 0x355544;    // gp-0x762C: 0.933333337
constexpr u32 kMax16 = 0x355548;     // gp-0x7628: 65535.0
constexpr u32 kBackupWord = 0x356C20; // gp-0x5F50: gates the 0x150-byte backup copy
constexpr u32 kOne = 0x3F800000u;
constexpr u32 kHalf = 0x3F000000u;
constexpr u32 k180 = 0x43340000u;
constexpr u32 k320 = 0x43A00000u;
constexpr u32 k2048 = 0x45000000u;

using Call = u32 (*)(std::span<u8>, u32, const u32*, u32, const u32*, u32);

u32 call_f(Call call, std::span<u8> ram, u32 addr, u32 f12) {
    return call(ram, addr, nullptr, 0, &f12, 1);
}

u32 call_f2(Call call, std::span<u8> ram, u32 addr, u32 f12, u32 f13) {
    const u32 f[2] = {f12, f13};
    return call(ram, addr, nullptr, 0, f, 2);
}

void copy16(std::span<u8> ram, u32 dst, u32 src) {
    for (u32 i = 0; i < 16; i += 4)
        wr32(ram, dst + i, rd32(ram, src + i));
}

} // namespace

u32 camera_view_build(std::span<u8> ram, u32 sp, Call call) {
    // §1: entry staging. The 1.0s land before the lq/sq copies, so they reach the quads' w fields.
    wr32(ram, kBlock + 0x4C, kOne);
    wr32(ram, kBlock + 0x5C, kOne);
    copy16(ram, kBlock + 0x10, kBlock + 0x40);
    copy16(ram, kBlock + 0x20, kBlock + 0x50);
    wr32(ram, kBlock + 0x34, rd32(ram, kBlock + 0x64));
    wr32(ram, kBlock + 0x30, rd32(ram, kBlock + 0x60));
    copy16(ram, sp + 0x10, kUpSrc);
    const u32 a0z[1] = {0};
    u32 f0 = call(ram, 0x00216768, a0z, 1, nullptr, 0);

    // §2: focal length from the fov degrees.
    const u32 half_rad = ee::div(ee::mul(ee::mul(f0, rd32(ram, kPi)), kHalf), k180);
    f0 = call_f(call, ram, 0x00297C20, half_rad);  // tanf
    const u32 focal = ee::div(k320, f0);
    wr32(ram, kBlock + 0x70, focal);

    // §3: the diff quad [dx, dy, dz, 1] and the eye copy on the stack.
    const u32 dx = ee::sub(rd32(ram, kBlock + 0x20), rd32(ram, kBlock + 0x10));
    const u32 dy = ee::sub(rd32(ram, kBlock + 0x24), rd32(ram, kBlock + 0x14));
    const u32 dz = ee::sub(rd32(ram, kBlock + 0x28), rd32(ram, kBlock + 0x18));
    copy16(ram, sp + 0x20, kBlock + 0x10);
    wr32(ram, sp + 0x30, dx);
    wr32(ram, sp + 0x34, dy);
    wr32(ram, sp + 0x38, dz);
    wr32(ram, sp + 0x3C, kOne);

    // §3.1: the roll. The branch tests the full word; the angle itself is the low u16.
    if (rd32(ram, kBlock + 0x74) != 0) {
        const u32 sq = ee::add(ee::mul(dx, dx), ee::mul(dz, dz));
        u32 dist = ee::sqrt(sq);
        if (ee::compare(dist, dist) != 0)  // c.eq.s f20, f20 + bc1t: only NaN falls through
            dist = call_f(call, ram, 0x00298110, sq);
        if (ee::compare(dist, 0u) != 0) {  // c.eq.s f20, 0 + bc1tl skips to §3.2
            const u32 atan_r = call_f(call, ram, 0x002976E0, ee::div(rd32(ram, sp + 0x34), dist));
            const u32 v1 = rd16(ram, kBlock + 0x74);
            const u32 roll = v1 > 0x7FFF
                                 ? ee::mul(ee::from_int(s32(v1 - 65536)), rd32(ram, kRollScaleNeg))
                                 : ee::mul(ee::from_int(s32(v1)), rd32(ram, kRollScale));
            const u32 t = call_f(call, ram, 0x00297C20, ee::add(atan_r, roll));
            const u32 cur = rd32(ram, sp + 0x34);
            wr32(ram, sp + 0x34, ee::add(cur, ee::sub(ee::mul(dist, t), cur)));
        }
    }

    // §3.2: the matrix rotation. The negu sits in the beqz delay slot, so it runs on both paths.
    const u32 a0 = u32(0) - rd32(ram, kBlock + 0x78);
    if (a0 != 0) {
        const u32 ar[2] = {a0, sp + 0x40};
        call(ram, 0x002161A8, ar, 2, nullptr, 0);
        const u32 av[3] = {sp + 0x30, sp + 0x40, sp + 0x30};
        call(ram, 0x001D5750, av, 3, nullptr, 0);
    }

    // §3.3: the up vector. The straight-down case keeps the 0x317A60 copy; otherwise rotate the
    // (sin(ang), up.z) pair by f21. The original calls sinf/cosf on f21 twice each.
    if (!(rd32(ram, sp + 0x20) == rd32(ram, sp + 0x30) &&
          rd32(ram, sp + 0x28) == rd32(ram, sp + 0x38))) {
        const u32 ang = ee::mul(ee::from_int(s32(rd32(ram, kBlock + 0x30) + 0x8000)),
                                rd32(ram, kYawScale));
        const u32 s = call_f(call, ram, 0x00297B30, ang);
        wr32(ram, sp + 0x10, s);
        const u32 c = call_f(call, ram, 0x00297988, ang);
        wr32(ram, sp + 0x14, c);  // the original stores it in the atan2 jal's delay slot
        const u32 a2 = call_f2(call, ram, 0x00297EA8, rd32(ram, sp + 0x30), rd32(ram, sp + 0x38));
        const u32 q = u32(ee::to_int(ee::mul(a2, rd32(ram, kAtanScale)))) & 0xFFFFu;
        const u32 f21 = ee::mul(ee::from_int(s32(u32(0) - q)), rd32(ram, kYawScale));
        const u32 upz = rd32(ram, sp + 0x18);
        u32 upx = ee::mul(s, call_f(call, ram, 0x00297988, f21));
        upx = ee::sub(upx, ee::mul(upz, call_f(call, ram, 0x00297B30, f21)));
        wr32(ram, sp + 0x10, upx);
        const u32 nz = ee::add(ee::mul(s, call_f(call, ram, 0x00297B30, f21)),
                               ee::mul(upz, call_f(call, ram, 0x00297988, f21)));
        wr32(ram, sp + 0x18, nz);
    }

    // §4: the projection object, the look-at matrix and their product. The obj-init callee reads its
    // stack argument at sp+0, which the jal delay slot fills with f0 = f32@(s2+0x80) on both paths.
    wr32(ram, sp + 0x00, rd32(ram, kBlock + 0x80));
    const u32 ao[2] = {kBlock + 0xD0, 0x40};
    u32 fo[8] = {focal, kOne, rd32(ram, kAspect), k2048, k2048, 0u,
                       rd32(ram, kMax16), rd32(ram, kBlock + 0x7C)};
    call(ram, 0x001D5EE0, ao, 2, fo, 8);
    const u32 al[4] = {kBlock + 0x90, sp + 0x20, sp + 0x30, sp + 0x10};
    call(ram, 0x001D5DF0, al, 4, nullptr, 0);
    const u32 am[3] = {kBlock + 0x110, kBlock + 0xD0, kBlock + 0x90};
    call(ram, 0x001D57C0, am, 3, nullptr, 0);
    if (wide_x != 1) { // the console's is kept aside, and the wide one made in its place
        for (u32 k = 0; k < 16; k++)
            console_screen[k] = rd32(ram, kBlock + 0x110 + 4 * k);
        fo[1] = std::bit_cast<u32>(wide_x);
        call(ram, 0x001D5EE0, ao, 2, fo, 8);
        call(ram, 0x001D57C0, am, 3, nullptr, 0);
    }

    // §5: the tail. The backup copy clobbers a0 with u32@(s2+0x140); without it a0 is still s2+0x110.
    u32 a0_tail = kBlock + 0x110;
    if (rd32(ram, kBackupWord) != 0) {
        for (u32 i = 0; i < 0x150; i += 4)
            wr32(ram, kBlock + 0x150 + i, rd32(ram, kBlock + i));
        a0_tail = rd32(ram, kBlock + 0x140);
    }
    const u32 at1[1] = {a0_tail};
    call(ram, 0x0018D3A0, at1, 1, nullptr, 0);
    call(ram, 0x00200ED8, nullptr, 0, nullptr, 0);
    u32 v0 = call(ram, 0x001978A0, nullptr, 0, nullptr, 0);
    if (v0 != 6) {
        const u32 slot = call(ram, 0x00216640, a0z, 1, nullptr, 0);
        const u32 as[1] = {slot};
        v0 = call(ram, 0x00180498, as, 1, nullptr, 0);
    }
    return v0;
}

} // namespace t4r::fight
