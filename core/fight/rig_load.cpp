// What the loader does with a fighter's files (J8.5), ported from docs/specs/loader.md §3.4 and §8.

#include "fight/rig_load.h"

#include <bit>
#include <initializer_list>

#include "base/ee_float.h"
#include "fight/vec4.h"

namespace t4r::fight {

namespace {

constexpr u32 kFighters = 0x2A9420, kOne = 0x3F800000;
constexpr u32 kModels = 0x200, kModelSize = 0xB0, kModelIndex = 0x1EC; // of a rig: {file, bones, kind}

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

u64 rd64(std::span<const u8> ram, u32 a) { return u64(rd32(ram, a + 4)) << 32 | rd32(ram, a); }
void wr64(std::span<u8> ram, u32 a, u64 v) {
    wr32(ram, a, u32(v));
    wr32(ram, a + 4, u32(v >> 32));
}
s32 half(std::span<const u8> ram, u32 a) { return s16(rd16(ram, a)); }
s32 byte(std::span<const u8> ram, u32 a) { return s8(ram[a]); }
ee::F real(std::span<const u8> ram, u32 a) { return ee::F::raw(rd32(ram, a)); }
ee::F num(s32 v) { return ee::int_to_f(v); }
void put(std::span<u8> ram, u32 a, ee::F v) { wr32(ram, a, v.bits); }
u32 model_of(std::span<const u8> ram, u32 rig) { return rig + kModels + kModelSize * rd32(ram, rig + kModelIndex); }

// A size as the GS keeps it: the power of two at or under it.
u32 size_log2(u32 w) { return (w & 0xFF) < 2 ? 0 : u32(std::bit_width(w & 0xFF)) - 1; }

// A texture and palette address of a GS register, both 14 bits, moved by `by`.
u64 move_texture(u64 v, u32 by) {
    constexpr u64 kBase = 0x3FFF, kPalette = kBase << 37;
    return (v & ~(kBase | kPalette)) | ((v + by) & kBase) | ((v + (u64(by) << 37)) & kPalette);
}

} // namespace

// ---- the files by kind -----------------------------------------------------------------------------------

bool rig_file_loaded(std::span<u8> ram, StepCall call, u32 S, u32 kind, u32 data) {
    const Out out{ram, call};
    constexpr u32 kPick = 0x39B368; // whose file: {demo?, fighter, rig pointer, id, bones, costume}
    const auto dest = [&] { return rd32(ram, S + 0x34); };
    const auto pick = [&] {
        const s32 who = half(ram, S + 6);
        wr32(ram, kPick, who == 99);
        if (who == 99) { // the intro's figure
            wr32(ram, kPick + 4, 0);
            wr32(ram, kPick + 8, out(0x20D660));
            wr32(ram, kPick + 0xC, 0x1C);
            wr32(ram, kPick + 0x10, out(0x20D670));
            wr32(ram, kPick + 0x14, 0x5C);
        } else {
            const u32 f = rd32(ram, kFighters + 4 * u32(who));
            wr32(ram, kPick + 0xC, u32(who * 13));
            wr32(ram, kPick + 4, f);
            wr32(ram, kPick + 0x10, f + 0xDD0);
            wr32(ram, kPick + 8, f + 0xF08);
            wr32(ram, kPick + 0x14, u32(half(ram, f + 0x48)));
        }
        return rd32(ram, rd32(ram, kPick + 8));
    };
    switch (kind) {
    case 9: { // the animations every fighter shares: also where Tekken Force's others are made
        out(0x1BA050);
        out(0x251378, {out(0x1B9DF8)});
        out(0x25B280, {out(0x197A98)});
        const u32 f = out(0x1B9DF8) == 0 ? 0 : rd32(ram, kFighters + 4 * u32(half(ram, S + 6)));
        const u32 a = out(0x205CE8, {10}), b = out(0x205DE8);
        out(0x1BA088, {f, data, a, b});
        out(0x20E168, {0x2C7E08});
        return true;
    }
    case 0x12: {
        const u32 to = dest(), rig = pick();
        out(0x200298, {rig, to});
        if (rd32(ram, kPick) == 0) {
            const u32 f = rd32(ram, kPick + 4);
            wr16(ram, f + 0x40, u16(out(0x1A0378, {u32(half(ram, f + 0x40))})));
            put(ram, f + 0xDB0, real(ram, rig + 0x1E4) * real(ram, 0x3553C4));
        }
        out(0x243C18, {rig});
        return true;
    }
    case 0x13: {
        wr32(ram, 0x39B230 + 4 * u32(byte(ram, S + 8)), 0);
        out(0x202208, {S});
        const u32 to = dest();
        pick();
        const u32 rigp = rd32(ram, kPick + 8);
        out(0x2000F8, {rigp, S, rd32(ram, kPick + 0xC), rd32(ram, kPick + 0x10), to});
        out(0x2001F0, {rd32(ram, rigp), to});
        return true;
    }
    case 0x14:
        out(0x244130, {pick(), data});
        return true;
    case 0x15: {
        const u32 rig = pick();
        out(0x245080, {rig, data, rd32(ram, kPick + 0x14)});
        out(0x243BE8, {rig});
        return true;
    }
    case 0x16:
        out(0x245210, {pick(), data});
        return true;
    case 0x17: {
        const u32 rig = pick();
        out(0x243CA8, {rig, rd32(ram, kPick + 0x14), data});
        out(0x244090, {rig});
        out(0x243B80, {rig});
        return true;
    }
    case 0x18: {
        const u32 to = dest(), rig = pick();
        out(0x1FF438, {rig, to});
        out(0x243AA0, {rig});
        return true;
    }
    case 0x19: { // the moves
        const u32 who = u32(half(ram, S + 6)), f = rd32(ram, kFighters + 4 * who);
        const auto buffer = [&](u32 n) { return out(0x205CE8, {rd16(ram, f + 0x3E) + n}); };
        out(0x205FD0, {who, buffer(0x24), rd32(ram, S + 0x3C)});
        const u32 again = u32(half(ram, S + 6)), moves = buffer(0x24), more = buffer(0x26);
        out(0x19FA08, {f, again, moves, more, out(0x205DE8)});
        if (out(0x20B1C8) != 0) {
            out(0x201EF0, {0x2C1B74});
            out(0x201EF0, {0x2C1BC8});
        }
        return true;
    }
    case 0x1E: {
        const u32 to = dest(), rig = pick();
        if (rd32(ram, rig + 0x170) != 99)
            out(0x256CE0, {to, rd32(ram, kPick + 4)});
        return true;
    }
    case 0x20: {
        const u32 a = out(0x205DF8), b = out(0x205E08), c = out(0x205DE8);
        out(0x19FA08, {rd32(ram, kFighters), 0, a, b, c});
        return true;
    }
    default:
        return false;
    }
}

void others_alloc(std::span<u8> ram, StepCall call, u32 count) {
    const Out out{ram, call};
    wr32(ram, 0x357418, count);
    if (count >= 99)
        return;
    if (count != 0) {
        const u32 fighters = out(0x213E70, {2, count * 0xF20, 0xC0000, 0x10});
        const u32 bodies = out(0x213E70, {2, count * 0x1130, 0xC0001, 0x10});
        const u32 films = out(0x25C028) != 0 ? out(0x213E70, {2, count * 0x480, 0x50001, 0x10}) : 0;
        for (u32 i = 0; i < count; i++) {
            const u32 f = fighters + 0xF20 * i, b = bodies + 0x1130 * i, r = b + 0xF70;
            wr32(ram, kFighters + 4 * (i + 2), f);
            wr32(ram, f + 0xF10, b);
            wr32(ram, b + 0x10D0, f);
            wr32(ram, b + 0x10C4, 0);
            wr32(ram, b + 0x10C8, 0);
            wr32(ram, b + 0x1010, 1);
            out(0x2515B8, {b + 0x1070});
            out(0x2515B8, {b + 0x1050});
            wr32(ram, b + 0x10CC, 0);
            wr32(ram, f + 0xF0C, r);
            wr32(ram, r + 0x1C, b);
            wr32(ram, r + 0x20, b + 0x30);
            wr32(ram, r + 0x28, b + 0x4B0);
            wr32(ram, r + 0x2C, b + 0xC90);
            wr32(ram, r + 0x30, b + 0xE00);
            wr32(ram, r + 0x24, out(0x25C028) == 0 ? 0 : films + 0x480 * i);
            if (f != 0) {
                wr16(ram, f + 0x3C, 1);
                wr16(ram, f + 0x3E, u16(i + 2));
                wr32(ram, f + 0x44, 0x17);
                wr16(ram, f + 0x40, 0x14);
            }
        }
    }
    for (u32 i = count; i < 98; i++)
        wr32(ram, kFighters + 4 * (i + 2), 0);
}

// ---- the model and its bones -----------------------------------------------------------------------------

u32 rig_model_bind(std::span<u8> ram, StepCall call, u32 file, u32 rig) {
    const Out out{ram, call};
    const auto bind = [&](u32 kind) {
        const u32 m = model_of(ram, rig);
        wr32(ram, m + 4, file + 0xE0);
        wr32(ram, m, file);
        wr32(ram, m + 8, kind);
    };
    if (out(0x22B120, {file, 0x356990}) != 0) { // not a model by its name
        bind(4);
        return 1;
    }
    bind(0);
    if (out(0x22B120, {file + 8, 0x356998}) != 0) { // nor by its version
        bind(4);
        return 1;
    }
    const u32 r = out(0x1FFEC8, {rig, file});
    wr32(ram, rig + 0x1E4, out(0x1FFD78, {rig, file}));
    return r;
}

void rig_model_split(std::span<u8> ram, StepCall call, u32 rig, u32 file) {
    const Out out{ram, call};
    const u32 m = model_of(ram, rig);
    wr32(ram, m + 4, file + 0xE0);
    wr32(ram, m, file);
    wr32(ram, m + 8, 0);
    if (rd32(ram, rig + kModelIndex) == 0) {
        const u32 bones = rd32(ram, file + 0x64) + rd32(ram, file + 0x68);
        wr32(ram, rig + 0x178, bones);
        out(0x1FFBC8, {rig, rd32(ram, rig + 0x1D8), bones, 0});
    }
    wr32(ram, rig + 0x17C, rd32(ram, file + 0x68));
    wr32(ram, file + 0x70, rd32(ram, file + 0x70) + file);
    for (u32 i = 0; i < 20; i++) { // 2 details of 2 passes of 5 packet lists
        const u32 at = file + 0x88 + 4 * i;
        if (const u32 v = rd32(ram, at); v != 0)
            wr32(ram, at, v + file);
    }
    const u32 texture = rd32(ram, rig + 0x1E0);
    for (u32 i = 0; i < 20; i++)
        if (const u32 v = rd32(ram, file + 0x88 + 4 * i); v != 0)
            out(0x2006D8, {v, texture, rd32(ram, rig + 0x190)});
}

void rig_buffers_alloc(std::span<u8> ram, StepCall call, u32 rig, u32 pool, u32 bones, u32 tag) {
    const Out out{ram, call};
    for (u32 at = 0x1BC; at <= 0x1D0; at += 4)
        wr32(ram, rig + at, 0);
    const struct {
        u32 at, size, tag, align;
    } kBuffers[] = {{0x190, bones * 0x40, 0x40000, 0x40}, {0x194, bones * 0x40, 0x40006, 0x40},
                    {0x1A0, bones * 0xC, 0x4000C, 4},     {0x1A4, bones * 0xC, 0x40012, 4},
                    {0x18C, bones * 0x90, 0x40018, 0x10}, {0x1A8, 0x580, 0x50000, 0x40},
                    {0x1AC, 0x580, 0x50006, 0x40},        {0x1B0, 0x260, 0x5000C, 0x10},
                    {0x1B4, 0x1E0, 0x50012, 0x10},        {0x1B8, 0xA0, 0x50018, 0x10}};
    for (const auto& b : kBuffers)
        wr32(ram, rig + b.at, out(0x213E70, {pool, b.size, tag + b.tag, b.align}));
}

void rig_packets_relocate(std::span<u8> ram, u32 list, u32 texture, u32 matrices) {
    constexpr u32 kBytes = 0x357968; // the packet's size so far
    s32 left = s32(rd32(ram, list));
    u32 p = rd32(ram, list + 4) + list;
    wr32(ram, list + 4, p);
    wr32(ram, kBytes, 0);
    const auto grow = [&](u32 n) { wr32(ram, kBytes, rd32(ram, kBytes) + n); };
    const auto kind = [&](u32 at) { return rd32(ram, at + 8) & 0xFFFFFF; };
    while (left != 0) {
        if (kind(p) >= 2)
            wr32(ram, p + 4, rd32(ram, p + 4) + list);
        switch (kind(p)) {
        case 0: // the matrices of the packets after it
            wr32(ram, kBytes, 0);
            for (u32 i = 0;; i++) {
                p += 0x10;
                left--;
                wr32(ram, p + 0xC, (4 * i + 14) | 0x6C040000);
                wr16(ram, p + 2, 0x1000);
                wr32(ram, p + 4, matrices + 0x40 * rd32(ram, p + 4));
                if (kind(p + 0x10) != 1)
                    break;
            }
            break;
        case 2: { // vertices, then strips by texture
            const u32 n = rd32(ram, p + 0xC) & 0xFFFFFF;
            grow(n * 0x34 + 0x24);
            u32 v = rd32(ram, p + 4) + n * 0x2C + 0x24;
            for (u32 i = 0; i < n; i++, v += 8) // the bones of a vertex, as VU addresses
                for (u32 k = 0; k < 8; k += 2)
                    if (const s32 b = half(ram, v + k); b != 0)
                        wr16(ram, v + k, u16(b * 4 + 10));
            wr32(ram, v, 0x14000000);
            wr32(ram, v + 4, 0x1400058D);
            u32 textures = ram[v + 10];
            const u32 skip = 4 * ram[v + 14];
            grow(skip + 0x10);
            u32 t = v + 0x10 + skip;
            for (; textures != 0; textures--) {
                wr64(ram, t + 0x38, move_texture(rd64(ram, t + 0x38), texture));
                u32 strips = ram[t + 2];
                const u32 w = rd32(ram, t + 0x14);
                wr32(ram, t + 0x14, (w & 0xFFFFFF00) | size_log2(w));
                t += 0x58;
                grow(0x58);
                do {
                    strips--;
                    const bool last = rd32(ram, t + 8) & 0x8000;
                    const u32 parts = ram[t + 0x1E];
                    grow(0x20 + 0x10 * parts);
                    t += 0x20;
                    for (u32 i = 0; i < parts; i++, t += 0x10) {
                        wr32(ram, t + 8, (rd32(ram, t + 8) * 4 + 0x5E) & 0xFFFF);
                        wr32(ram, t + 0xC, (rd32(ram, t + 0xC) + 0x29E) & 0xFFFF);
                    }
                    if (last) {
                        wr32(ram, t, 0x14000654);
                        t += 4;
                        grow(4 + (-t & 15));
                        t = (t + 15) & ~15u;
                        break;
                    }
                } while (strips != 0);
            }
            wr16(ram, p, u16((rd32(ram, kBytes) + 15) >> 4));
            wr32(ram, kBytes, 0);
            break;
        }
        case 4:
            wr32(ram, kBytes, 0);
            break;
        default:
            break;
        }
        left--;
        p += 0x10;
    }
}

u32 rig_bones_init(std::span<u8> ram, StepCall call, u32 rig, u32 file) {
    const Out out{ram, call};
    const u32 bones = rd32(ram, rig + 0x18C), root = rd32(ram, rig + 0x188), count = rd32(ram, rig + 0x178);
    u32 from = rd32(ram, model_of(ram, rig) + 4);
    wr32(ram, root + 0x80, 0);
    wr32(ram, bones + 0x80, root);
    for (u32 i = 0; i < count; i++, from += 0x20) {
        const s32 parent = s32(rd32(ram, from));
        const u32 bone = bones + 0x90 * i, places = rd32(ram, rig + 0x1A4) + 12 * i, turns = rd32(ram, rig + 0x1A0) + 12 * i;
        wr32(ram, bone + 0x80, parent < 0 ? rd32(ram, rig + 0x188) : bones + 0x90 * u32(parent));
        for (u32 k = 0; k < 12; k += 4) {
            const u32 v = rd32(ram, from + 4 + k);
            wr32(ram, bone + 0x30 + k, v);
            wr32(ram, places + k, v);
        }
        for (u32 k = 0; k < 12; k += 4)
            wr32(ram, turns + k, rd32(ram, from + 0x10 + k));
        out(0x253F50, {u32(parent), i});
    }
    wr32(ram, out(0x1FF4C8), 0);
    out(0x1D59D8, {rd32(ram, rig + 0x188)});
    return rd32(ram, file + 0x6C);
}

void bone_parent_set(std::span<u8> ram, s32 parent, s32 bone) {
    if (bone >= 22)
        return;
    for (u32 set : {0x1D40EA0u, 0x1D41B00u}) // two skeletons of 22 bones
        wr32(ram, set + 0x80 + 0x90 * u32(bone), parent < 0 ? 0 : set + 0x90 * u32(parent));
}

// ---- the body's boxes ------------------------------------------------------------------------------------

void body_box_build(std::span<u8> ram, StepCall call, u32 to, u32 from, u32 rig) {
    using namespace vec;
    const V4 size = load(ram, from + 0x10);
    store(ram, to, size);
    Out{ram, call}(0x1D6668, {to + 0xE0, from + 0x20, from + 0x30});
    const u32 bone = rd32(ram, rig + 0x18C) + 0x90 * rd32(ram, from + 8) + 0x40;
    wr32(ram, to + 0x120, bone);
    wr32(ram, to + 0x124, rd32(ram, from));
    wr32(ram, to + 0x128, rd32(ram, from + 4));
    const Mat m = mat_mul(load_m(ram, to + 0xE0), load_m(ram, bone));
    V4 inv = size;
    for (u32 k = 0; k < 3; k++)
        inv.v[k] = ee::div(kOne, size.v[k]);
    store(ram, to + 0x10, inv);
    for (u32 r = 0; r < 4; r++)
        store(ram, to + 0x20 + 0x10 * r, r < 3 ? scale4(m[r], size.v[r]) : m[3]);
    // The way back: the turn transposed, the place through it, each axis by one over the size.
    Mat back{};
    for (u32 r = 0; r < 3; r++)
        for (u32 k = 0; k < 3; k++)
            back[r].v[k] = m[k].v[r];
    back[3] = m[3];
    for (u32 k = 0; k < 3; k++)
        back[3].v[k] = ee::msub(ee::msub(ee::msub(0, back[0].v[k], m[3].v[0]), back[1].v[k], m[3].v[1]), back[2].v[k],
                                m[3].v[2]);
    for (u32 r = 0; r < 4; r++) {
        const V4 row = mul3(back[r], inv);
        store(ram, to + 0x60 + 0x10 * r, row);
        store(ram, to + 0xA0 + 0x10 * r, row);
    }
}

void body_boxes_build(std::span<u8> ram, StepCall call, u32 rig) {
    const Out out{ram, call};
    const u32 file = rd32(ram, rig + 0x1CC);
    const s32 count = s32(rd32(ram, file + 0x30));
    const u32 from = rd32(ram, file + 0x34);
    const u32 to = out(0x213E70, {rd32(ram, rig + 0x1D8), u32(count) * 0x130, 0x70000, 0x10});
    wr32(ram, rig + 0x1D0, to);
    out(0x1FF3C0, {file, to});
    for (s32 i = 0; i < count; i++)
        out(0x2438A0, {to + 0x130 * u32(i), from + 0x40 * u32(i), rig});
}

// ---- hair and clothes: chains ----------------------------------------------------------------------------

void chain_joint_build(std::span<u8> ram, u32 to, u32 rec) {
    const ee::F one{1.0f}, half_{0.5f}, turn{180.0f}, hundred{100.0f};
    const auto flags = [&](u32 bit, bool on) {
        ram[rec + 0x13] = u8(on ? ram[rec + 0x13] | bit : ram[rec + 0x13] & ~bit);
    };
    for (u32 k = 0; k < 12; k += 4)
        wr32(ram, to + k, 0);
    wr32(ram, to + 0xC, kOne);
    put(ram, to + 0x20, num(half(ram, rec + 2)) * half_);
    put(ram, to + 0x24, one - one / num(byte(ram, rec + 4) + 1));
    put(ram, to + 0x28, one / num(101 - byte(ram, rec + 5)));
    put(ram, to + 0x2C, num(half(ram, rec + 6)));
    if (ram[rec + 0x13] & 1) { // the limits as a middle and one over half their width
        const ee::F k = real(ram, 0x355A24);
        for (u32 i = 0; i < 2; i++) {
            const s32 lo = half(ram, rec + 8 + 4 * i), hi = half(ram, rec + 10 + 4 * i);
            const ee::F mid = num(hi + lo) * k / turn * half_;
            put(ram, to + 0x34 + 8 * i, mid);
            put(ram, to + 0x30 + 8 * i, one / (num(lo) * k / turn - mid));
        }
        flags(0x60, false);
    } else { // in radians
        for (u32 i = 0; i < 2; i++) {
            const ee::F k = real(ram, 0x355A28 + 4 * i);
            const s32 lo = half(ram, rec + 8 + 4 * i), hi = half(ram, rec + 10 + 4 * i);
            put(ram, to + 0x30 + 8 * i, num(lo) * k / turn);
            put(ram, to + 0x34 + 8 * i, num(hi) * k / turn);
            flags(0x20u << i, lo != hi);
        }
    }
    put(ram, to + 0x40, num(byte(ram, rec + 0x10)) / hundred);
    put(ram, to + 0x44, -num(byte(ram, rec + 0x11)) / hundred);
    flags(0x80, rd16(ram, rec + 0x10) != 0);
    wr32(ram, to + 0x50, rec);
    wr32(ram, to + 0x4C, 0);
    put(ram, to + 0x48, num(byte(ram, rec + 0x12)) / hundred);
}

void chain_joints_build(std::span<u8> ram, StepCall call, u32 rig) {
    const Out out{ram, call};
    const s32 count = s32(rd32(ram, rig + 0x180));
    if (count == 0)
        return;
    out(0x18DE48, {rd32(ram, rig + 0x174), 1});
    const u32 records = rd32(ram, rig + 0x1C4), to = rd32(ram, rig + 0x1C8);
    const u32 bones = rd32(ram, model_of(ram, rig) + 4) + 0xDE0; // after the body's own
    for (s32 i = 0; i < count; i++)
        out(0x243DB8, {to + 0x60 * u32(i), out(0x243D48, {records, rd32(ram, bones + 0x20 * u32(i) + 0x1C)})});
}

// ---- textures --------------------------------------------------------------------------------------------

void rig_textures_load(std::span<u8> ram, StepCall call, u32 rig, u32 file) {
    const Out out{ram, call};
    const u32 side = rd32(ram, rig + 0x174);
    const s32 count = s32(out(0x257D70, {file}));
    if (rd32(ram, rig + 0x170) == 99)
        return;
    const u32 packets = 0x1CDFDB0 + 0x140 * side, registers = 0x1CE0430 + 0x20 * side, second = 0x357AD8 + 4 * side;
    wr32(ram, second, 0);
    for (u32 i = 0; s32(i) < count; i++) {
        const u32 packet = packets + 0x50 * i, reg = registers + 8 * i;
        if (out(0x257D78, {i, file}) == 0) { // an odd one missing is the one before it
            for (u32 k = 0; k < 0x50; k += 4)
                wr32(ram, packet + k, i & 1 ? rd32(ram, packet - 0x50 + k) : 0);
            wr64(ram, reg, i & 1 ? rd64(ram, reg - 8) : 0);
            continue;
        }
        const u32 pic = out(0x257D48, {i, file});
        out(0x20C570, {packet, out(0x2142D0, {side + 7}), pic});
        const u64 image = rd64(ram, pic + 0x10), size = rd64(ram, pic + 0x30);
        const u32 w = out(0x1D49F8, {u32(size) & 0xFFF}), h = out(0x1D49F8, {u32(size >> 32) & 0xFFF});
        const u64 palette = rd64(ram, pic + 0x70 + ((rd32(ram, pic + 0x50) & 0x7FFF) << 4));
        wr64(ram, reg, // TEX0: base, width, format, size, colour, the palette's base and format, load it
             (image >> 32 & 0x3FFF) | (image >> 48 & 0x3F) << 14 | (image >> 56 & 0x3F) << 20 | u64(w) << 26 |
                 u64(h) << 30 | 1ull << 34 | (palette >> 32 & 0x3FFF) << 37 | (palette >> 56 & 0x3F) << 51 | 1ull << 61);
        if (i & 1)
            wr32(ram, second, 1);
    }
    // The heights are kept against the third one's, for the packet that picks them.
    const u64 third = rd64(ram, registers + 0x10) >> 30 & 0xF;
    for (u32 i = 0; s32(i) < count; i++) {
        const u64 v = rd64(ram, registers + 8 * i);
        wr64(ram, registers + 8 * i, (v & ~(0xFull << 30)) | ((10 - (third - (v >> 30 & 0xF))) & 0xF) << 30);
    }
}

// ---- cloth -----------------------------------------------------------------------------------------------

void cloth_load(std::span<u8> ram, StepCall call, u32 rig, u32 file) {
    const Out out{ram, call};
    wr32(ram, rig + 0x1BC, file);
    out(0x245058, {file});
    const u32 cloth = rd32(ram, file + 0x1C);
    out(0x244D40, {cloth});
    wr32(ram, cloth + 8, rd32(ram, rig + 0x18C) + 0x90 * rd32(ram, cloth + 8) + 0x40);
    out(0x244508, {rig});
    out(0x18FD20, {cloth, 1});
    wr32(ram, cloth + 4, 0);
}

void cloth_relocate(std::span<u8> ram, StepCall call, u32 c) {
    const Out out{ram, call};
    for (u32 at : {0x10u, 0x14u, 0x18u, 0x20u, 0x24u, 0x2Cu, 0x30u, 0x38u})
        wr32(ram, c + at, rd32(ram, c + at) + c);
    const u32 springs = rd32(ram, c + 0x24);
    for (s32 i = 0; i < s32(rd32(ram, c + 0x1C)); i++)
        out(0x245428, {c, springs + 0x60 * u32(i) + 0x50});
    const s32 pairs = s32(rd32(ram, c + 0x28));
    const u32 pair = rd32(ram, c + 0x2C);
    for (s32 i = 0; i < pairs; i++)
        for (u32 k = 0; k < 8; k += 4)
            out(0x245470, {c, pair + 0x10 * u32(i) + k});
    const u32 groups = rd32(ram, c + 0x30);
    for (s32 i = 0; i < s32(rd32(ram, groups)); i++) {
        const u32 at = groups + 4 + 4 * u32(i), g = groups + rd32(ram, at);
        wr32(ram, at, g);
        const s32 n = s32(rd32(ram, g + 4));
        for (s32 k = 0; k < n; k++)
            out(0x245470, {c, g + 0xC + 8 * u32(k)});
    }
    for (u32 s = rd32(ram, c + 0x38);;) { // strips: a count, whether it is the last, then its points
        const s32 n = half(ram, s);
        const bool last = ram[s + 3] != 0;
        s += 4;
        for (s32 k = 0; k < n; k++, s += 4)
            out(0x245470, {c, s});
        if (last)
            break;
    }
}

void cloth_model_init(std::span<u8> ram, StepCall call, u32 rig) {
    const Out out{ram, call};
    const u32 side = rd32(ram, rig + 0x174), file = rd32(ram, rig + 0x1BC);
    const u32 m = 0x1CDFAF0 + 0xC0 * side, s = 0x1CDFC70 + 0xA0 * side;
    if (rd32(ram, rig + 0x170) == 99) {
        wr32(ram, rig + 0x1BC, 0);
        return;
    }
    vec::store_m(ram, m, vec::identity());
    wr32(ram, m + 0x84, s);
    wr32(ram, m + 0x74, kOne);
    wr32(ram, m + 0x98, rd32(ram, file + 0x10));
    ram[m + 0xA5] = 0;
    wr32(ram, m + 0x80, out(0x2142D0, {side + 7}));
    wr16(ram, s + 0x8A, 0xFFFF);
    ram[s + 0x90] = 0;
    wr16(ram, s + 0x8C, 0);
    out(0x209868, {m, 0, 0});
    const u32 model = rd32(ram, m + 0x98);
    if (model == 0)
        return;
    const s32 count = s32(rd32(ram, model + 0x10)); // where each part's state register is
    const u32 parts = rd32(ram, model + 0x14), kinds = rd32(ram, model + 0x18);
    u32 to = 0x1CE0030 + 0x200 * side;
    for (s32 i = 0; i < count; i++) {
        if (rd32(ram, kinds + 0x20 * u32(i)) != 3)
            continue;
        wr32(ram, to, rd32(ram, parts + 0x10 * u32(i) + 4) + 0x38);
        to += 4;
    }
    wr32(ram, to, 0);
}

void model_relocate(std::span<u8> ram, StepCall call, u32 object, u32 matrix, u32 blend, u32 sp) {
    const Out out{ram, call};
    const s32 mode = byte(ram, object + 0xA5);
    const u32 d = rd32(ram, object + 0x98), texture = rd32(ram, object + 0x80);
    if (d == 0)
        return;
    const u32 base_tag = mode == 1 ? 0x37D : 0x65;
    const bool first = rd32(ram, d) == 0;
    wr32(ram, d, 1);
    const s32 count = s32(rd32(ram, d + 0x10));
    const auto relocate = [&](u32 at) {
        if (const u32 v = rd32(ram, at); v != 0)
            wr32(ram, at, v + d);
    };
    if (first) {
        relocate(d + 0x18);
        relocate(d + 0x14);
        for (s32 i = 0; i < count; i++)
            relocate(rd32(ram, d + 0x14) + 0x10 * u32(i) + 4);
    }
    const u32 kinds = rd32(ram, d + 0x18), parts = rd32(ram, d + 0x14);
    for (s32 i = 0; i < count; i++) {
        if (rd32(ram, kinds + 0x20 * u32(i)) != 3)
            continue;
        const u32 p = rd32(ram, parts + 0x10 * u32(i) + 4);
        const auto w = [&](u32 at) { return rd32(ram, p + at); };
        // The VU program for its blend: opaque, two kinds of blending, or both faces.
        u32 tag = base_tag;
        if (tag == 0x65 && w(0x34) == 0 && w(0x64) == 0) {
            if (w(0x30) == 0)
                tag = 0x295;
            else if (w(0x30) == 8)
                tag = 0x456;
            else if (w(0x14) == 0 && (w(0x24) & 1) && w(0x30) == 1)
                tag = 0x3ED;
        }
        if (tag == 0x37D && (w(0x24) & 1) == 0)
            tag = 0x780;
        if (first) {
            if (mode != 1) {
                wr64(ram, p + 0x38, move_texture(u64(w(0x3C)) << 32 | w(0x38), texture));
                wr32(ram, p + 0x54, (w(0x54) & 0xFFFFFF00) | size_log2(w(0x54)));
            } else { // a shadow: no texture of its own
                wr32(ram, p + 0x18, 0x46);
                wr32(ram, p + 0x1C, 0);
                wr32(ram, p + 0x4C, 0);
                wr32(ram, p + 0x20, 0x42);
                wr32(ram, p + 0x48, 0x7100D);
                const u32 shadow = out(0x2142D0, {11});
                wr32(ram, p + 0x28, 5);
                wr32(ram, p + 0x38, shadow | 0x60210000);
                wr32(ram, p + 0x3C, 0xE);
            }
        }
        const u32 head = w(0x58), n = head & 0x7FFF;
        u32 prim = w(0x5C) | (blend != 0 ? 0x200000 : 0);
        if (mode == 1)
            prim = (prim & 0xFFBFFFFF) | 0x200000;
        wr32(ram, p + 0x5C, prim);
        const u32 vertices = p + 0x78 + 4 * n;
        for (u32 k = 0; first && matrix != 0 && k < n; k++) { // moved once: the normal, then the place
            const u32 v = vertices + 0x24 * k;
            for (u32 j = 0; j < 12; j += 4) {
                wr32(ram, sp + j, rd32(ram, v + 0xC + j));
                wr32(ram, sp + 0x10 + j, rd32(ram, v + 0x18 + j));
            }
            wr32(ram, sp + 0xC, 0);
            wr32(ram, sp + 0x1C, kOne);
            out(0x1D5750, {sp, matrix, sp});
            out(0x1D5750, {sp + 0x10, matrix, sp + 0x10});
            for (u32 j = 0; j < 12; j += 4) {
                wr32(ram, v + 0xC + j, rd32(ram, sp + j));
                wr32(ram, v + 0x18 + j, rd32(ram, sp + 0x10 + j));
            }
        }
        if (rd32(ram, 0x3569E8) != 0) { // the corners asked for
            const u32 corners = out(0x20E4D8);
            for (u32 k = 0; k < n && k < 4; k++) {
                for (u32 j = 0; j < 12; j += 4)
                    wr32(ram, corners + 0x10 * k + j, rd32(ram, vertices + 0x24 * k + 0x18 + j));
                wr32(ram, corners + 0x10 * k + 0xC, kOne);
            }
        }
        if (head & 0x8000)
            wr32(ram, vertices + 0x24 * n, tag | 0x14000000);
    }
}

void cloth_weights(std::span<u8> ram, StepCall call, u32 rig, u32 file) {
    const Out out{ram, call};
    const u32 cloth_file = rd32(ram, rig + 0x1BC);
    if (cloth_file == 0) {
        wr32(ram, rig + 0x1C0, 0);
        return;
    }
    wr32(ram, rig + 0x1C0, file);
    const u32 c = rd32(ram, cloth_file + 0x1C), w = out(0x2451A0, {file, 0});
    wr32(ram, c + 4, w);
    const auto n = [&](u32 at) { return num(half(ram, w + at)); };
    const ee::F one{1.0f}, hundred{100.0f};
    const ee::F size = real(ram, c + 0x3C) / num(s32(rd32(ram, c + 0xC) + rd32(ram, c + 0x1C)));
    const ee::F v0 = -n(0x28) / ee::F{50.0f} * real(ram, 0x355A58) / ee::F{3600.0f};
    const ee::F v1 = one / (n(0x2A) / real(ram, 0x355A54) * size);
    const ee::F v2 = n(0x2C) / real(ram, 0x355A5C) * size, v3 = n(0x2E) / hundred * size;
    const ee::F v4 = one - n(0x30) / hundred, v5 = n(0x32) / hundred;
    const ee::F v6 = num(half(ram, w + 0x34) * half(ram, w + 0x34)) / real(ram, 0x355A60);
    const ee::F v7 = -n(0x36) / hundred, v14 = n(0x3C) / ee::F{5.0f};
    const ee::F all[] = {v0, v1, v2, v3, v4, v5, v6, v7};
    for (u32 k = 0; k < 8; k++)
        put(ram, w + 4 * k, all[k]);
    put(ram, w + 0x24, size);
    put(ram, w + 0x38, v14);
    out(0x244F98, {c});
}

// ---- the chains' own models ------------------------------------------------------------------------------

void chain_model_load(std::span<u8> ram, StepCall call, u32 file, u32 fighter, u32 sp) {
    const Out out{ram, call};
    const u32 rig = rd32(ram, fighter + 0xF08), model = out(0x2000A0, {0, 6, file});
    wr32(ram, rig + 0x1D4, model);
    out(0x2566E8, {model, 0, sp, sp + 4, 1, fighter});
}

void model_packets_prepare(std::span<u8> ram, StepCall call, u32 model, u32 texture, u32 last_at, u32 count_at,
                           u32 kind, u32 fighter) {
    const Out out{ram, call};
    if (kind == 1) { // which of the rig's bones its first three parts hang from
        const u32 rig = rd32(ram, fighter + 0xF08);
        const s32 parts = s32(rd32(ram, model + 8));
        const u32 bones = rd32(ram, model_of(ram, rig) + 4), to = out(0x257140, {rd16(ram, fighter + 0x3C)});
        for (s32 i = 0; i < parts && i < 3; i++) {
            const u32 id = rd32(ram, model + 0x2C0 + 0x20 * u32(i));
            wr32(ram, to + 4 * u32(i), 0);
            for (u32 k = 0; k < rd32(ram, rig + 0x17C); k++)
                if (id == rd32(ram, bones + 0xDFC + 0x20 * k)) {
                    wr32(ram, to + 4 * u32(i), 0x6F + k);
                    break;
                }
        }
    }
    const s32 last = s32(rd32(ram, model + 0x6C));
    if (last_at != 0)
        wr32(ram, last_at, u32(last));
    u32 p = ((model + 15) & ~15u) + (rd32(ram, model + 0xC) & ~3u) + 0x20, total = 0;
    for (s32 i = 0; i <= last; i++) {
        wr64(ram, p + 0x3C, move_texture(rd64(ram, p + 0x3C), texture));
        if (kind == 1) {
            wr32(ram, p + 0x54, rd32(ram, p + 0x54) & 0xFFF7FFFF);
        } else {
            wr32(ram, p + 0x54, rd32(ram, p + 0x54) | 0x200000);
            const bool water = out(0x197A98) == 5;
            const u32 w = rd32(ram, p + 0x54);
            wr32(ram, p + 0x54, water ? w & 0xFFEFFFFF : w | 0x100000);
        }
        const u32 head = rd32(ram, p + 0x50), n = head & 0x7FFF;
        total += n;
        p += 0x50 * n + 0x60;
        if (head & 0x8000) {
            wr32(ram, p, (kind == 1 ? 0x3B9 : 0x318) | 0x15000000);
            p += 4;
        }
    }
    if (count_at != 0)
        wr32(ram, count_at, total - 2 * u32(last));
}

} // namespace t4r::fight
