// The front end's list pushes, ported from docs/specs/menus.md §9.

#include "fight/front_push.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kHalf = 0x3F000000u;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

// The shared body of 0x1F2B60 / 0x1F2500: the (u, v) pairs of the four vertices, normalised by the
// texture's TEX0 size, are built at sp+0..0x1F, then the record is filled. The colour is three bytes
// read from `rgb_at` after the corners and (u, v) are written, or `grey` three times when rgb_at is 0.
void quad_push(std::span<u8> ram, u32 list, u32 count_at, s32 max, u32 tex_table, u32 max_tex, u32 tex,
               u32 flags, u32 corners, u32 rgb_at, u8 grey, u32 u, u32 v, u32 alpha, u32 sp, StepCall call) {
    const Out c{ram, call};
    if (!(s32(rd32(ram, count_at)) < max) || !(tex < max_tex))
        return;
    const u32 hdr = rd32(ram, c(0x205CE8, {tex_table}) + 32 * tex + 0x18);
    const u32 tex0_hi = rd32(ram, hdr + 0x1C), tex0_lo = rd32(ram, hdr + 0x18);
    const u64 tex0 = (u64(tex0_hi) << 32) | tex0_lo;
    const u32 H = ee::from_int(s32(1u << ((tex0 >> 30) & 0xF)));
    const u32 W = ee::from_int(s32(1u << ((tex0 >> 26) & 0xF)));
    const u32 u1 = ee::div(u, W), u0 = ee::div(kHalf, W);
    const u32 v1 = ee::div(v, H), v0 = ee::div(kHalf, H);
    // Vertices 0..3 at sp + 8k: u is u0 for 0 and 2, u1 for 1 and 3 (swapped by flags bit 3); v is v0
    // for 0 and 1, v1 for 2 and 3 (swapped by bit 4).
    const bool mu = flags & 8, mv = flags & 0x10;
    for (u32 k = 0; k < 4; k++) {
        wr32(ram, sp + 8 * k, ((k & 1) != 0) != mu ? u1 : u0);
        wr32(ram, sp + 8 * k + 4, ((k & 2) != 0) != mv ? v1 : v0);
    }
    const u32 r = c(0x205CE8, {list}) + 0xA0 * rd32(ram, count_at);
    wr32(ram, r + 0, tex);
    wr32(ram, r + 4, flags);
    for (u32 k = 0; k < 16; k++)
        wr32(ram, r + 0x10 + 4 * k, rd32(ram, corners + 4 * k));
    for (u32 k = 0; k < 8; k++)
        wr32(ram, r + 0x70 + 4 * k, rd32(ram, sp + 4 * k));
    for (u32 k = 0; k < 3; k++)
        ram[r + 0x90 + k] = rgb_at ? ram[rgb_at + k] : grey;
    wr32(ram, r + 0x94, alpha);
    wr32(ram, count_at, rd32(ram, count_at) + 1);
}

// 0x1F3470's body: like quad_push, but the four (u, v) numerators are given (0 means 0.5) and grey 0x80.
void quad_push_uv(std::span<u8> ram, u32 list, u32 count_at, s32 max, u32 tex_table, u32 max_tex, u32 tex,
                  u32 flags, u32 corners, u32 a, u32 b, u32 cv, u32 d, u32 alpha, u32 sp, StepCall call) {
    const Out c{ram, call};
    if (!(s32(rd32(ram, count_at)) < max) || !(tex < max_tex))
        return;
    const u32 hdr = rd32(ram, c(0x205CE8, {tex_table}) + 32 * tex + 0x18);
    const u64 tex0 = (u64(rd32(ram, hdr + 0x1C)) << 32) | rd32(ram, hdr + 0x18);
    const u32 H = ee::from_int(s32(1u << ((tex0 >> 30) & 0xF)));
    const u32 W = ee::from_int(s32(1u << ((tex0 >> 26) & 0xF)));
    for (u32* x : {&a, &b, &cv, &d})
        if (ee::compare(*x, 0) == 0)
            *x = kHalf;
    // u: a for vertices 0 and 2, b for 1 and 3 (swapped by flags bit 3). v: c for 0 and 1, d for 2 and 3;
    // with bit 4, d for 0 and 1 and a (not c) for 2 and 3.
    const u32 ua = ee::div(a, W), ub = ee::div(b, W);
    const bool mu = flags & 8, mv = flags & 0x10;
    const u32 v01 = mv ? ee::div(d, H) : ee::div(cv, H), v23 = mv ? ee::div(a, H) : ee::div(d, H);
    for (u32 k = 0; k < 4; k++) {
        wr32(ram, sp + 8 * k, ((k & 1) != 0) != mu ? ub : ua);
        wr32(ram, sp + 8 * k + 4, (k & 2) ? v23 : v01);
    }
    const u32 r = c(0x205CE8, {list}) + 0xA0 * rd32(ram, count_at);
    wr32(ram, r + 0, tex);
    wr32(ram, r + 4, flags);
    for (u32 k = 0; k < 16; k++)
        wr32(ram, r + 0x10 + 4 * k, rd32(ram, corners + 4 * k));
    for (u32 k = 0; k < 8; k++)
        wr32(ram, r + 0x70 + 4 * k, rd32(ram, sp + 4 * k));
    for (u32 k = 0; k < 3; k++)
        ram[r + 0x90 + k] = 0x80;
    wr32(ram, r + 0x94, alpha);
    wr32(ram, count_at, rd32(ram, count_at) + 1);
}

// The shared body of 0x1F2430 / 0x1F2360: one 0x28-byte sprite record on `list`.
void sprite_push(std::span<u8> ram, u32 list, u32 count_at, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                 u32 alpha, StepCall call) {
    const Out c{ram, call};
    const u32 n = rd32(ram, count_at);
    if (!(s32(n) < 0x10) || !(pic < 0xF))
        return;
    const u32 r = c(0x205CE8, {list}) + 0x28 * rd32(ram, count_at);
    wr32(ram, r + 0x1C, alpha);
    wr32(ram, r + 0x0, pic);
    wr32(ram, r + 0x4, flags);
    wr32(ram, r + 0x8, x);
    wr32(ram, r + 0xC, y);
    wr32(ram, r + 0x10, z);
    wr32(ram, r + 0x14, sx);
    wr32(ram, r + 0x18, sy);
    wr32(ram, count_at, rd32(ram, count_at) + 1);
}

} // namespace

void front_grid_quad_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 grey, u32 u, u32 v,
                          u32 alpha, u32 sp, StepCall call) {
    quad_push(ram, 0x86, 0x3568C8, 0x30, 0x85, 0x1B, tex, flags, corners, 0, u8(grey), u, v, alpha, sp, call);
}

void front_quad_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 rgb_at, u32 u, u32 v, u32 alpha,
                     u32 sp, StepCall call) {
    quad_push(ram, 0x7D, 0x3568C0, 0x40, 0x7A, 0xF, tex, flags, corners, rgb_at, 0, u, v, alpha, sp, call);
}

void front_sprite_push(std::span<u8> ram, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                       u32 alpha, StepCall call) {
    sprite_push(ram, 0x7C, 0x3568BC, pic, flags, x, y, z, sx, sy, alpha, call);
}

void front_quad83_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 rgb_at, u32 u, u32 v, u32 alpha,
                       u32 sp, StepCall call) {
    quad_push(ram, 0x83, 0x3568C4, 8, 0x82, 0x1C, tex, flags, corners, rgb_at, 0, u, v, alpha, sp, call);
}

void front_quad80_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 u, u32 v, u32 alpha, u32 sp,
                       StepCall call) {
    quad_push(ram, 0x80, 0x3568CC, 4, 0x7F, 0x18, tex, flags, corners, 0, 0x80, u, v, alpha, sp, call);
}

void front_quad89_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 u, u32 v, u32 alpha, u32 sp,
                       StepCall call) {
    quad_push(ram, 0x89, 0x3568D0, 0x10, 0x88, 0x28, tex, flags, corners, 0, 0x80, u, v, alpha, sp, call);
}

void front_quad89_uv_push(std::span<u8> ram, u32 tex, u32 flags, u32 corners, u32 a, u32 b, u32 cv, u32 d,
                          u32 alpha, u32 sp, StepCall call) {
    quad_push_uv(ram, 0x89, 0x3568D0, 0x10, 0x88, 0x28, tex, flags, corners, a, b, cv, d, alpha, sp, call);
}

void front_sprite7b_push(std::span<u8> ram, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                         u32 alpha, StepCall call) {
    sprite_push(ram, 0x7B, 0x3568B8, pic, flags, x, y, z, sx, sy, alpha, call);
}

} // namespace t4r::fight
