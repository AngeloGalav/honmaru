// Mode 4's loading states (J8.5), ported from docs/specs/fight_states.md §3.

#include "fight/fight_load.h"

#include <initializer_list>

#include "base/ee_float.h"

namespace t4r::fight {

namespace {

constexpr u32 kKind = 0x2A8BF8;
constexpr u32 kTimer = 0x357884, kSkip = 0x357888; // the VS screen's frames, and Start pressed
constexpr u32 kStride = 0xF20;                     // from a fighter to the next
constexpr u32 kOne = 0x3F800000;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
    u32 file(u32 n) const { return (*this)(0x205CE8, {n}); } // where a file goes
    void load(u32 slot, u32 id, u32 kind, u32 to) const { (*this)(0x201AD0, {slot, id, kind, to}); }
    bool loaded(u32 slot) const { return (*this)(0x201A88, {slot}) != 0; }
};

u32 kind_of(std::span<const u8> ram) { return rd32(ram, kKind); }
u32 bits(float v) { return ee::from_host(v); }
s32 half(std::span<const u8> ram, u32 at) { return s16(rd16(ram, at)); }

void clear(std::span<u8> ram, u32 at, u32 words) {
    for (u32 i = 0; i < words; i++)
        wr32(ram, at + 4 * i, 0);
}

// Which of two shared places each fighter's files live in. A place that already holds a fighter's set is kept.
struct Places {
    u32 where[2]; // the fighter's place
    bool fresh[2] = {false, false}; // its files must be read
    bool shared = false;            // both fighters read the same set, once
};

template <class Set>
Places share_places(std::span<u8> ram, u32 held, Set&& set) {
    Places r{{rd32(ram, 0x3569D0), rd32(ram, 0x3569D4)}, {}, false};
    bool kept[2] = {}, done[2] = {};
    for (u32 i = 0; i < 2; i++) {
        const u32 v = rd32(ram, held + 4 * i);
        for (u32 p = 0; p < 2; p++)
            if (v == set(p)) {
                kept[i] = done[p] = true;
                r.where[p] = i;
            }
    }
    const bool same = set(0) == set(1);
    for (u32 i = 0; i < 2; i++) {
        if (kept[i])
            continue;
        for (u32 p = 0; p < 2; p++) {
            if (done[p])
                continue;
            done[p] = r.fresh[p] = true;
            wr32(ram, held + 4 * i, set(p));
            r.where[p] = i;
            if (!same)
                break;
        }
    }
    r.shared = same && r.fresh[0] && r.fresh[1];
    return r;
}

} // namespace

// ---- the states ------------------------------------------------------------------------------------------

u32 fight_state_vs_request(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x224C60, {1});
    out(0x233328);
    out(0x1F1EA0);
    out(0x1FAB38);
    if (kind_of(ram) != 10) {
        out(0x205928);
        out(0x1FA028);
    }
    out(0x197A18, {5});
    return 1;
}

u32 fight_state_vs_setup(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (kind_of(ram) != 10) {
        if (out(0x1FA1D0) == 0)
            return 0;
        out(0x1FA280);
        out(0x1F8048);
    }
    out(0x197A18, {6});
    return 0;
}

u32 fight_state_files(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 p0 = rd32(ram, 0x2A9420), p1 = rd32(ram, 0x2A9424);
    out(0x20B238, {p0, p1});
    out(0x20B740, {p0, p1});
    out(0x202930); // the stage's files, by the pump
    for (u32 p = 0; p < 2; p++)
        out(0x202608, {p});
    if (kind_of(ram) == 7) { // practice's own
        out(0x2023C8, {0x5C});
        out.load(0x6E, 0, 0, out.file(0x40));
        out(0x1A9F38);
    }
    out(0x197A18, {7});
    if (kind_of(ram) != 10)
        out(0x1F9DE8);
    wr32(ram, kTimer, 0);
    wr32(ram, kSkip, 0);
    return 0;
}

u32 fight_state_vs(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    wr32(ram, kTimer, rd32(ram, kTimer) + 1);
    const u32 shown = out(0x1DF300, {game});
    if (out(0x1BC198) != 0)
        return 0;
    for (u32 p = 0; p < 2; p++)
        if (out(0x197BF0, {p}) != 0 && (rd32(ram, 0x356028 + 4 * p) & 0x800) != 0) {
            wr32(ram, kSkip, 1);
            break;
        }
    if (out(0x202850) == 0)
        return 0;
    for (u32 p = 0; p < 2; p++)
        if (out(0x202510, {p}) == 0)
            return 0;
    if (vs_held)
        return 0;
    if (shown == 0 || (s32(rd32(ram, kTimer)) < 0xB4 && rd32(ram, kSkip) == 0))
        return 0;
    out(0x250C78, {0x10, 0, 0, 0});
    wr32(ram, kTimer, 0xF);
    out(0x197A18, {8});
    return 1;
}

u32 fight_state_vs_end(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    out(0x1DF300, {game});
    wr32(ram, kTimer, rd32(ram, kTimer) - 1);
    if (s32(rd32(ram, kTimer)) >= 1)
        return 0;
    out(0x1FA478);
    const u32 kind = kind_of(ram);
    if (kind == 10 || kind == 1)
        out(0x2059B8);
    else
        out(0x205808);
    if (kind == 1)
        out(0x1FAA80);
    else if (kind != 10)
        out(0x1F1C10);
    out(0x197A18, {9});
    wr32(ram, 0x3564B4, 0);
    return 0;
}

u32 fight_state_hud(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 kind = kind_of(ram);
    if (kind != 10) {
        if (out(kind == 1 ? 0x1FAAB8 : 0x1F1D28) == 0)
            return 0;
        out(kind == 1 ? 0x1FAAD8 : 0x1F1DF8);
    }
    out(0x197A18, {10});
    return 1;
}

u32 fight_state_wait(std::span<u8> ram, StepCall call, u32 game) {
    if (const s32 left = s32(rd32(ram, game + 0x20)); kind_of(ram) == 10 && left > 0) {
        wr32(ram, game + 0x20, u32(left - 1));
        return 0;
    }
    Out{ram, call}(0x197A18, {12});
    return 1;
}

// ---- the VS screen ---------------------------------------------------------------------------------------

u32 vs_frame(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    if (kind_of(ram) == 10)
        return 1;
    // Its heading, in the text printer's font 2 (the numbers of VS and TEAM in font 4), centred by digits.
    const auto centred = [&](u32 format, u32 font, u32 extra, u32 cell, u32 y, u32 n) {
        const s32 w = s32((out(0x27FC40, {n}) + extra) * cell);
        out(0x22BAF8, {format, font, 6, u32((0x280 - w) / 2), y, n});
    };
    switch (rd32(ram, game)) {
    case 0: case 2: case 5:
        if (ram[game + 0x27] != 1)
            break;
        if (rd32(ram, game + 0x30) == u32(ram[game + 0x24]) - 1)
            out(0x22BAF8, {0x30D190, 2, 6, 0xAB, 0x2C});
        else
            out(0x22BAF8, {0x30D1A8, 2, 6, 0xE1, 0x2C, rd32(ram, game + 0x30) + 1});
        break;
    case 3:
        out(0x22BAF8, {0x30D1C0, 2, 6, 0xC6, 0x2C});
        centred(0x30D1D8, 4, 0, 0x29, 0x4E, rd32(ram, game + 0x34) + 1);
        break;
    case 4:
        out(0x22BAF8, {0x30D1E8, 2, 6, 0xEF, 0x2C});
        centred(0x30D1D8, 4, 0, 0x29, 0x4E, u32(ram[game + 0x68]) + 1);
        break;
    case 6: {
        const s32 n = s32(rd32(ram, game + 0x50)) + 1;
        centred(0x30D1F8, 2, 6, 0x1B, 0x2C, u32(n > 999 ? 999 : n));
        break;
    }
    case 7: out(0x22BAF8, {0x30D210, 2, 6, 0xD4, 0x2C}); break;
    case 8: out(0x22BAF8, {0x30D228, 2, 6, 0xD4, 0x2C}); break;
    default: break;
    }
    return kind_of(ram) == 10 ? 1 : out(0x1F9DE8);
}

u32 digits(u32 n) {
    u32 d = 1;
    for (; n >= 10; n /= 10)
        d++;
    return d;
}

void vs_request(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out.load(0x56, 0, 0, out.file(0x65));
    if (kind_of(ram) == 9) {
        const u32 level = rd32(ram, 0x2A8C28) & 3;
        out.load(0x5A, level + 0x1C, 0, out(0x205FC0, {0, 0x19400}));
        out.load(0x5B, 0x20, 0, out(0x205FC0, {0x12E00, 0xC900}));
    } else {
        // The portraits; three characters have another one on the right side.
        const auto portrait = [&](u32 p) {
            return out(0x24F0F0, {out(0x1E2FF8, {u32(half(ram, rd32(ram, 0x2A9420 + 4 * p) + 0x48))})});
        };
        const u32 left = portrait(0);
        u32 right = portrait(1);
        right = right == 0xE ? 0x18 : right == 0x12 ? 0x19 : right == 0xC ? 0x1A : right;
        out.load(0x5A, left, 0, out(0x205FC0, {0, 0x12E00}));
        out.load(0x5B, right, 0, out(0x205FC0, {0x12E00, 0x12E00}));
        out.load(0x5C, 0x1B, 0, out(0x205FC0, {0x25C00, 0x9550}));
        out.load(0x54, 0, 0, out.file(0x84));
    }
    clear(ram, 0x3568E8, 4);
    out(0x24F080);
}

u32 vs_loaded(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (kind_of(ram) == 9)
        return out.loaded(0x56) && out.loaded(0x5A) && out.loaded(0x5B);
    return out.loaded(0x56) && out.loaded(0x5A) && out.loaded(0x5B) && out.loaded(0x5C) && out.loaded(0x54);
}

void picture_single(std::span<u8> ram, StepCall call, u32 from, u32 to, u32 sp) {
    const Out out{ram, call};
    const u32 pixels = out(0x2142D0, {10}), palette = out(0x2142D0, {13});
    for (u32 at : {sp, to}) {
        wr32(ram, at + 0x10, pixels);
        wr32(ram, at + 0x14, palette);
    }
    const u32 pic = out(0x1EE2D0, {out(0x1EE2C8, {from}), 0});
    out(0x1DD110, {pic, sp, 0, 0});
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, to + k, rd32(ram, sp + k));
    wr32(ram, to + 0x18, pic);
}

void vs_sound(std::span<u8> ram, StepCall call, u32 side) { // the left one on the left speaker, then the right
    Out{ram, call}(0x224758, {0xD4 + side, 0, 0x100, 0}, {side == 0 ? kOne : 0, side == 0 ? 0 : kOne});
}

void vs_pictures(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x24F0A0) == 0)
        return;
    const u32 from = out.file(0x65);
    u32 failed = out(0x24F220, {from, out.file(0x66), 12});
    const u32 table = out.file(0x6C);
    const bool force = kind_of(ram) == 9;
    const auto unpack = [&](u32 at, u32 size, u32 to) {
        const u32 packed = out(0x205FC0, {at, size});
        out(0x197CC8, {packed, out.file(to)});
    };
    unpack(0, force ? 0x19400 : 0x12E00, 0x69);
    unpack(0x12E00, force ? 0xC900 : 0x12E00, 0x6A);
    if (!force)
        unpack(0x25C00, 0x9550, 0x6B);
    failed |= out(0x24F190, {out.file(0x69), table});
    failed |= out(0x24F190, {out.file(0x6A), table + 0x20});
    if (kind_of(ram) != 9) {
        failed |= out(0x24F190, {out.file(0x6B), table + 0x40});
        const u32 names = out.file(0x84);
        failed |= out(0x24F220, {names, out.file(0x85), 27});
    }
    if (failed == 0) {
        clear(ram, 0x3568E8, 4);
        out(0x24F090);
    }
}

void vs_draw_init(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const auto constant = [&](u32 k) { return rd32(ram, 0x3552B0 + 4 * k); };
    if (kind_of(ram) != 10)
        out(0x225068);
    out(0x1D59D8, {0x39ABD0});
    wr32(ram, sp, constant(0)); // the ninth float goes on the stack
    out(0x1D5EE0, {0x39AB90}, {constant(1), kOne, constant(2), bits(2048), bits(2048), 0, constant(3), bits(200)});
    clear(ram, 0x39AC10, 12); // the eye, the target, the up vector
    for (u32 at : {0x39AC1C, 0x39AC28, 0x39AC2C, 0x39AC34, 0x39AC3C})
        wr32(ram, at, kOne);

    // A panel: rotation, position, then its four corners.
    const auto panel = [&](u32 at, u32 turn, float x, u32 z, float w, u32 top, u32 bottom) {
        const u32 v[24] = {0,        turn, 0, kOne, bits(x), bits(-8), z, kOne, bits(-w), top,    0, kOne,
                           bits(w), top,  0, kOne, bits(-w), bottom,  0, kOne, bits(w),  bottom, 0, kOne};
        for (u32 i = 0; i < 24; i++)
            wr32(ram, at + 4 * i, v[i]);
        wr16(ram, at + 0x70, 0); // its state
    };
    if (kind_of(ram) == 9)
        panel(0x39ACC0, 0, 0, constant(10), 212, ee::neg(constant(9)), constant(9));
    else
        for (u32 i = 0; i < 2; i++)
            panel(0x39ACC0 + 0x100 * i, constant(4 + i), i == 0 ? -178.f : 178.f, constant(6), 122, constant(8), constant(7));

    for (u32 i = 0; i < 13; i++) { // the other parts
        const u32 r = 0x39A920 + 0x30 * i;
        wr16(ram, r + 0x28, 0);
        wr16(ram, r + 0x2A, 0);
        wr32(ram, r + 0x14, 0x100);
        wr32(ram, r + 0x18, 0x100);
        wr32(ram, r + 0x1C, kOne);
    }
    clear(ram, 0x357920, 3);
}

// ---- the fighters' files ---------------------------------------------------------------------------------

u32 fighter_buffer(std::span<u8> ram, StepCall call, s32 which) {
    const u32 mode = Out{ram, call}(0x1978A0);
    const u32 kind = kind_of(ram);
    if ((mode != 4 && mode != 6 && mode != 7) || kind > 10 || which < 0 || which > 1)
        return 0;
    constexpr u32 kAt[3][2] = {{0x132C300, 0x13FC540}, {0x12B66C0, 0x1386900}, {0x148CE40, 0x1533C80}};
    return kAt[kind == 7 ? 1 : kind == 9 ? 2 : 0][which];
}

u32 fighter_buffer_offset(std::span<u8> ram, StepCall call, u32 a, u32 b) {
    const u32 mode = Out{ram, call}(0x1978A0);
    const u32 kind = kind_of(ram);
    if ((mode != 4 && mode != 6 && mode != 7) || kind > 10)
        return 0;
    const u32 v = rd32(ram, (kind == 9 ? 0x3121D0 : 0x3121B0) + 4 * b + 8 * a);
    return v == 0xFFFFFFFF ? 0 : v;
}

void motion_files_request(std::span<u8> ram, StepCall call, u32 p0, u32 p1) {
    const Out out{ram, call};
    constexpr u32 B = 0x1B33A90; // shared flag, the two held sets, then per file kind its two places
    const Places at = share_places(ram, B + 4, [&](u32 p) { return u32(half(ram, (p == 0 ? p0 : p1) + 0x40)); });
    wr32(ram, B, at.shared);
    wr32(ram, B + 0xC, out(0x205E58, {0}));
    wr32(ram, B + 0x34, out(0x205E58, {1}));
    const u32 held = rd32(ram, B + 8);
    const u32 size0 = out(0x205D00, {u32(held != out(0x205D00, {0, 0})), 1});
    const u32 size1 = out(0x205D00, {held == out(0x205D00, {2, 0}) ? 2u : 3u, 1});
    wr32(ram, B + 0x10, out(0x205E58, {0}) + size0);
    wr32(ram, B + 0x38, out(0x205E58, {1}) + size1);
    out(0x205CD0, {0x24, rd32(ram, B + 0xC + 4 * at.where[0])});
    out(0x205CD0, {0x25, rd32(ram, B + 0xC + 4 * at.where[1])});
    out(0x205CD0, {0x26, rd32(ram, B + 0x34 + 4 * at.where[0])});
    out(0x205CD0, {0x27, rd32(ram, B + 0x34 + 4 * at.where[1])});
    for (u32 p = 0; p < 2; p++) {
        wr32(ram, B + 0x14 + 4 * p, at.where[p]);
        wr32(ram, B + 0x3C + 4 * p, at.where[p]);
    }
    for (u32 p = 0; p < 2; p++) {
        const u32 f = p0 + kStride * p, slot = 13 * p + 0x12;
        const u32 set = u32(half(ram, f + 0x40));
        if (!at.fresh[p]) { // already there
            out(0x20B160, {rd16(ram, f + 0x3E), out.file(p + 0x24)});
            out(0x201E38, {slot, set, out.file(p + 0x24)});
            out(0x201E38, {slot + 1, set, out.file(p + 0x26)});
        } else {
            const u32 id = half(ram, f + 0x42) == 0x12 ? out(0x1E3080, {set}) : u32(half(ram, f + 0x48));
            out(0x202AF8, {slot});
            out(0x202AF8, {slot + 1});
            out.load(slot, id, set, out(0x205FA0, {p}));
            out.load(slot + 1, id, set, out.file(p + 0x26));
        }
        if (at.shared)
            break;
    }
}

void voice_files_request(std::span<u8> ram, StepCall call, u32 p0, u32 p1) {
    const Out out{ram, call};
    constexpr u32 B = 0x1B33AE0;
    const Places at = share_places(ram, B + 4, [&](u32 p) { return rd32(ram, (p == 0 ? p0 : p1) + 0x44); });
    wr32(ram, B, at.shared);
    wr32(ram, B + 0xC, 2); // the banks of the two places: the first kind's, then the second's
    wr32(ram, B + 0x10, 4);
    wr32(ram, B + 0x1C, 2);
    wr32(ram, B + 0x20, 3);
    for (u32 p = 0; p < 2; p++) {
        const u32 f = p0 + kStride * p, slot = 13 * p + 0x1D, set = rd32(ram, f + 0x44);
        const u32 bank0 = rd32(ram, B + 0xC + 4 * at.where[p]), bank1 = rd32(ram, B + 0x1C + 4 * at.where[p]);
        out(0x205CD0, {p + 0x2A, bank0});
        out(0x205CD0, {p + 0x2C, bank1});
        wr32(ram, B + 0x14 + 4 * p, at.where[p]);
        const u32 port = rd16(ram, f + 0x3E);
        u32 to0 = 0xFFFFFFFF, to1 = 0xFFFFFFFF;
        if (port < 2) {
            to0 = out(0x224DB0, {port + 3, bank0});
            to1 = out(0x224EF0, {port + 2, bank1});
        }
        if (at.shared && p == 1)
            return;
        if (!at.fresh[p]) {
            out(0x201E38, {slot, set, to0});
            out(0x201E38, {slot + 1, set, to1});
            out(0x224E28, {port + 3, set, to0});
            out(0x224EF8, {port + 2, set, to1});
            continue;
        }
        const u32 id = u32(half(ram, f + 0x48));
        out(0x202AF8, {slot});
        out.load(slot, id, set, to0);
        if (out(0x1978A0) == 9) {
            out(0x201AB0, {slot + 1});
        } else {
            out(0x202AF8, {slot + 1});
            out.load(slot + 1, id, set, to1);
        }
    }
}

// ---- the stage's files -----------------------------------------------------------------------------------

void stage_files_pump(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kStep = 0x3569A8;
    constexpr u32 kLists[5] = {0x311900, 0x311910, 0x3569B0, 0x311948, 0x3569B8};
    const u32 stage = out(0x197A98);
    const u32 step = rd32(ram, kStep);
    if (step == 0 || step > 5)
        return;
    if (step == 5) { // all read: build what the files don't hold
        if (out(0x2027D0) == 0)
            return;
        out(0x240168);
        out(0x233338);
        wr32(ram, kStep, 0);
        return;
    }
    if (step <= 2) {
        wr32(ram, 0x39B238, 0);
        for (u32 list : kLists)
            out(0x202000, {list, 0});
    }
    wr32(ram, kStep, 4);
    if (out(0x2027D0) != 0)
        return;
    // Some stages share another one's models and sounds.
    const u32 shared = stage == 11 ? 9 : stage >= 13 && stage <= 15 ? 12 : stage;
    for (u32 i = 0; i < 4; i++)
        out(0x202130, {kLists[i], 0, stage, i == 2 ? shared : stage});
    out.load(0x11, stage, shared, out(0x224DB0, {2, 1}));
    wr32(ram, kStep, 5);
}

void stage_water_build(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (rd32(ram, 0x357338) != 0)
        return;
    wr32(ram, 0x357338, 1);
    const u32 stage = out(0x197A98);
    if (stage != 6 && stage != 11) {
        wr32(ram, 0x35733C, 0);
        return;
    }
    const u32 shape = stage == 6 ? 0x2D31E8 : 0x2D32C8;
    wr32(ram, 0x357A9C, 0xD);
    wr32(ram, 0x357AA0, 0);
    wr32(ram, 0x357AA4, shape);
    const u32 size = out(0x23F678, {shape});
    const u32 to = out(0x213E70, {2, size, 0x70004, 0x10});
    out(0x23F980, {to, shape, size});
}

// The specks' packet (docs/specs/specks.md): two kinds, each a header for the VU and groups of eight records.
void stage_specks_build(std::span<u8> ram, StepCall call, u32 to, u32 shape) {
    using ee::F;
    const Out out{ram, call};
    const auto put = [&](u32 at, u32 word, u32 v) { wr32(ram, at + 4 * word, v); };
    const F one{1.0f}, half_one{0.5f};
    const auto constant = [&](u32 addr) { return F::raw(rd32(ram, addr)); };
    const auto random = [&] { return F::raw(out(0x1D4520)); };
    // An UNPACK over the words between its place and the end: of whole words, or of signed halves.
    const auto unpack = [&](u32 at, u32 end, bool halves, u32 vu) {
        const u32 words = (end - at) / 4 - 1;
        wr32(ram, at, halves ? (words >> 1 & 0xFF) << 16 | vu | 0x6D008000 : (words >> 2 & 0xFF) << 16 | vu | 0x6C000000);
    };
    // Eight records and the call that draws them; the end is returned.
    const auto group = [&](u32 at, u32 s, u32 kick) {
        const auto w = [&](u32 k) { return s32(rd32(ram, s + 4 * k)); };
        const auto num = [&](s32 v) { return F::raw(ee::from_int(v)); };
        const auto store = [&](u32 where, F v) { wr16(ram, where, u16(ee::to_int(v.bits))); };
        wr32(ram, 0x357AA8, at);
        for (u32 r = at + 4; r < at + 0x104; r += 0x20) {
            store(r + 8, num(w(0x11) - w(0x10)) * (random() - half_one));
            store(r + 10, num(w(0x13) - w(0x12)) * random() + num(w(0x12)));
            store(r + 12, num(w(0x15) - w(0x14)) * (random() - half_one));
            wr16(ram, r + 14, 0);
            for (u32 k = 0; k < 3; k++)
                store(r + 16 + 2 * k, num(w(10 + k)) + (random() - half_one) * num(w(13 + k) * 2));
            wr16(ram, r + 22, u16(w(5) * 16 / w(6)));
            wr16(ram, r + 24, u16(w(8))), wr16(ram, r + 26, u16(w(9)));
            wr16(ram, r + 28, 0), wr16(ram, r + 30, 800);
            wr16(ram, r + 4, u16(out(0x2A2538) & u32(w(1) - 1)));
            wr16(ram, r + 6, u16(w(6))), wr16(ram, r + 2, u16(w(7)));
            wr16(ram, r, u16(w(1) - w(6) - w(7)));
        }
        unpack(at, at + 0x104, true, 0);
        wr32(ram, at + 0x104, kick);
        return at + 0x108;
    };
    const auto groups = [&](u32 at, u32 s) {
        at = group(at, s, 0x140004D5);
        for (s32 i = 1; i < s32(rd32(ram, s)); i++)
            at = group(at, s, 0x17000000);
        return at;
    };
    const auto real = [&](u32 s, u32 k) { return F::raw(ee::from_int(s32(rd32(ram, s + 4 * k)))); };
    const auto range = [&](u32 s, u32 k) { return F::raw(ee::from_int(s32(rd32(ram, s + 4 * k + 4) - rd32(ram, s + 4 * k)))); };
    // The parts both kinds have, each with its own place.
    const auto look = [&](u32 at, u32 s) { // the colour, then the far edges and the size
        for (u32 k = 0; k < 3; k++)
            put(at, k, rd32(ram, s + 8 + 4 * k));
        put(at, 3, 0x80);
        put(at, 4, real(s, 0x11).bits), put(at, 6, real(s, 0x15).bits);
        put(at, 5, (real(s, 5) * real(s, 0x1A)).bits), put(at, 7, (real(s, 5) / real(s, 0x1B)).bits);
    };
    const auto times = [&](u32 at, u32 s, u32 scale) { // the box's sides, the period, the steps, the slope
        const F x = range(s, 0x10), z = range(s, 0x14);
        put(at, 0, x.bits), put(at, 1, (one / x).bits), put(at, 2, z.bits), put(at, 3, (one / z).bits);
        put(at, 5, rd32(ram, s + 4) - 1);
        const u32 steps = rd32(ram, s + 0x64) - 1;
        put(at, 8, (constant(scale) / real(s, 0x19)).bits), put(at, 9, steps), put(at, 10, steps >> 1), put(at, 11, steps >> 2);
        for (u32 k = 0; k < 3; k++)
            put(at, 12 + k, real(s, 0x16 + k).bits);
        put(at, 15, 0);
    };
    const auto corners = [&](u32 at, u32 s, u32 scale) {
        for (u32 k = 0; k < 16; k++)
            put(at, k, 0);
        const F by = constant(scale), x = range(s, 0x10) * by, y = range(s, 0x12) * by, z = range(s, 0x14) * by;
        put(at, 0, x.bits), put(at, 8, (-x).bits), put(at, 1, y.bits), put(at, 13, (-y).bits), put(at, 6, z.bits), put(at, 14, (-z).bits);
        for (u32 k = 16; k < 40; k++) // colours: from white to nothing, twice, and white
            put(at, k, k < 19 || (k >= 24 && k < 27) || (k >= 32 && k < 36) ? kOne : 0);
        put(at, 31, (-real(s, 5) / real(s, 7)).bits);
    };

    put(to, 0, 0x10000000), put(to, 1, 0x01000404), put(to, 2, 0);
    wr32(ram, 0x357A80, to), wr32(ram, 0x357A84, to + 0x10);
    // The picture's TEX0, and the registers after it.
    const u32 picture = 0x1CDAFA4 + 16 * rd32(ram, 0x357A9C);
    const u32 page = rd32(ram, picture + 8) == 1 ? rd32(ram, picture) + 0x40 * rd32(ram, 0x357AA0) + 0x30 : 0;
    put(to, 4, page ? rd32(ram, page) : 0), put(to, 5, page ? rd32(ram, page + 4) : 0);
    static constexpr u32 kSetup[] = {6, 0, 5, 0, 8, 0, 0x53005, 0, 0x47, 0, 0x44, 0, 0x42, 0};
    for (u32 k = 0; k < 14; k++)
        put(to, 6 + k, kSetup[k]);
    wr32(ram, 0x357A88, to + 0x60);
    look(to + 0x50, shape);
    static constexpr u32 kTags[] = {4, 0x10000000, 0xE, 0, 0x8020, 0x502B4000, 0x42412, 0};
    for (u32 k = 0; k < 8; k++)
        put(to, 0x1C + k, kTags[k]);
    wr32(ram, 0x357A90, to + 0xA0), wr32(ram, 0x357A98, to + 0xD0);
    times(to + 0x90, shape, 0x355934);
    corners(to + 0x110, shape, 0x355938);
    unpack(to + 0xC, to + 0x1B0, false, 0);
    put(to, 0x6C, 0x03000040), put(to, 0x6D, 0x02000220);
    u32 at = groups(to + 0x1B8, shape);

    const u32 other = shape + 0x70;
    put(at, 0, 0x10000000);
    look(at + 8, other);
    wr32(ram, 0x357A8C, at + 0x18), wr32(ram, 0x357A94, at + 0x3C);
    times(at + 0x2C, other, 0x35593C);
    corners(at + 0x70, other, 0x355940);
    unpack(at + 4, at + 0x28, false, 4), unpack(at + 0x28, at + 0x6C, false, 8), unpack(at + 0x6C, at + 0x110, false, 0x10);
    at = groups(at + 0x110, other);
    for (; at & 0xC; at += 4)
        wr32(ram, at, 0);
    wr32(ram, 0x35733C, 1), wr32(ram, 0x357A7C, u32(s32(at - to) >> 4)), wr32(ram, 0x357A78, 0);
}

void stage_effect_flags(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 i = 0; i < 17; i++) {
        const u32 r = out(0x23F580, {rd32(ram, 0x2D3100 + 4 * i)});
        ram[r + 0xB] |= 0x20;
    }
}

void stage_effects_build(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    if (rd32(ram, 0x357274) != 0)
        return;
    const auto real = [](u32 v) { // an unsigned word, halved and doubled when its top bit is set
        if (s32(v) >= 0)
            return ee::F::raw(ee::from_int(s32(v)));
        const ee::F f = ee::F::raw(ee::from_int(s32((v & 1) | (v >> 1))));
        return f + f;
    };
    out(0x23F5A8);
    constexpr u32 kPoint = 0xC0;
    u32 rows = out(0x23E900);
    const u32 row = out(0x23E8F8);
    // The effects' pool: 4,096 points and the rows, all scaled down to the room left in area 2.
    ee::F scale = real(out(0x213F18, {2}) - 0x10) / real(rows * row + 0xC0000);
    const ee::F one{1.0f};
    if (one < scale)
        scale = one;
    const s32 points = ee::to_int((ee::F{4096.0f} * scale).bits);
    rows = u32(ee::to_int((ee::F::raw(ee::from_int(s32(rows))) * scale).bits));
    wr32(ram, sp, rows);
    wr32(ram, sp + 4, row);
    wr32(ram, 0x357268, u32(points));
    u32 pool = 0;
    if (points >= 2)
        pool = out(0x213E70, {2, u32(points) * kPoint + rows * row, 0x70005, 0x10});
    wr32(ram, 0x357264, pool);
    if (pool == 0) {
        out(0x23E908, {0, 0});
        return;
    }
    wr32(ram, 0x357274, 1);
    out(0x23E908, {u32(points) * kPoint + pool, rows});
    out(0x233548);
}

// ---- the fight's 2D --------------------------------------------------------------------------------------

void hud_request(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 kind = kind_of(ram);
    if (kind != 10) {
        out.load(0x4D, 0, 0, out.file(0x45));
        out.load(0x4E, 0, 0, out.file(0x46));
        const u32 list = kind == 7 ? 2 : 1;
        out.load(0x6B, list, list, out.file(0x54));
        out(0x27DE30);
        if (kind == 7)
            out.load(0x6D, 0, 0, out.file(0x56));
        else if (kind == 9)
            out.load(0x6F, 1, 1, out.file(0x56));
    }
    clear(ram, 0x3568A4, 3);
    out(0x24F080);
}

u32 hud_loaded(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 kind = kind_of(ram);
    if (kind == 10)
        return 0;
    for (u32 slot : {0x4D, 0x4E, 0x4A, 0x6B, 0x6C})
        if (!out.loaded(slot))
            return 0;
    return kind == 7 ? out.loaded(0x6D) : kind == 9 ? out.loaded(0x6F) : 1;
}

void hud_pictures(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x24F0A0) == 0 || kind_of(ram) == 10)
        return;
    const u32 a = out.file(0x45);
    u32 failed = out(0x24F220, {a, out.file(0x47), 19});
    const u32 b = out.file(0x46);
    failed |= out(0x24F220, {b, out.file(0x48), 24});
    if (failed == 0) {
        clear(ram, 0x3568A4, 3);
        out(0x24F090);
    }
}

// ---- a second player joins -------------------------------------------------------------------------------

u32 challenger_check(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x1BB6C8) == 0)
        return 0;
    u32 joined = 0;
    for (u32 p = 0; p < 2; p++) {
        const u32 left = out(0x1E8878, {p, 0});
        if (out(0x1DE450, {p, 1}) == 0)
            continue;
        const u32 who = ram[0x2A8BFE] == 0 ? 1u << p : 3;
        out(left == 0 ? 0x1E4EE8 : 0x1E4F68, {p});
        joined = 1;
        out(0x1E4F68, {p ^ 1});
        out(0x1E4D70, {who});
        out(0x201D48);
        out(0x197A18, {0x17});
        out(0x2250E0);
        out(0x222EF0, {2});
        wr32(ram, 0x356008, 0);
        ram[0x2A8C0D + p] = 0;
    }
    return joined;
}

u32 countdown_step(std::span<u8> ram, StepCall call, u32 port, u32 sound) {
    constexpr u32 kLeft = 0x3578B4, kSecond = 0x6E;
    const s32 before = half(ram, kLeft);
    // A face button skips a second, except at the very start.
    const s32 step = (rd32(ram, 0x356028 + 4 * port) & 0xF0) != 0 && before < 0x302 ? s32(kSecond) : 1;
    const s32 now = s16(before - step);
    wr16(ram, kLeft, u16(now));
    if (const s32 n = now / s32(kSecond); sound != 0 && before / s32(kSecond) != n && n < 8)
        Out{ram, call}(0x2248A0, {u32(0x10C4 - n) & 0xFFFF, 0, 0x100});
    if (half(ram, kLeft) < 0)
        wr16(ram, kLeft, 0);
    return u32(half(ram, kLeft));
}

} // namespace t4r::fight
