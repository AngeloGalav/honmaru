// From the main menu to the character select (J8.5), ported from docs/specs/menus.md §10.

#include "fight/mode_launch.h"

#include <initializer_list>
#include <vector>

#include "base/ee_float.h"
#include "fight/frame.h"

namespace t4r::fight {

namespace {

constexpr u32 kGame = 0x2A8BF8;    // the game's settings: kind +0, then flags
constexpr u32 kVideoState = 0x35697C;
constexpr u32 kOne = 0x3F800000;
constexpr u32 kSettle = 0x357AFC;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

u32 bits(float v) { return ee::from_host(v); }

void fill(std::span<u8> ram, u32 at, u32 words, u32 v) {
    for (u32 i = 0; i < words; i++)
        wr32(ram, at + 4 * i, v);
}

void clear_loaded(std::span<u8> ram) { fill(ram, 0x3568B8, 7, 0); }

} // namespace

// ---- the launch ----------------------------------------------------------------------------------------

void first_port_set(std::span<u8> ram, StepCall call, u32 port) {
    const Out out{ram, call};
    out(0x197AC8, {port});
    out(0x197AE8, {(port + 1) & 1});
    wr32(ram, 0x357860, 0);
    wr32(ram, 0x357864, 0);
}

void select_cell_reset(std::span<u8> ram, StepCall call, u32 port) {
    const Out out{ram, call};
    const u32 players = out(0x1E4FD8);
    const u32 cell = out(0x1E20A0) == 0 ? (port == 0 ? 9 : 10) : out(0x1E2288, {port});
    wr32(ram, players + 0x68 * port, cell);
}

void ladder_draw(std::span<u8> ram, StepCall call, u32 fights, u32 sp) {
    const Out out{ram, call};
    const u32 left = sp + 0x70; // the characters still to give, -1 once given
    const s32 last = s32(fights) - 1;
    out(0x1E6E20, {26, left});
    out(0x1E6E50, {9, left});
    out(0x1E6E50, {11, left});
    s32 i = 0;
    for (; i < last; i++) {
        const u32 pool = 0x30F2D0 + 8 * u32(i);
        std::vector<u32> open;
        for (s32 k = 0; k < s32(rd32(ram, pool)); k++) {
            const u32 who = rd32(ram, rd32(ram, pool + 4) + 4 * u32(k));
            if (rd32(ram, left + 4 * who) != 0xFFFFFFFF)
                open.push_back(who);
        }
        const s32 r = s32(out(0x2A2538));
        const u32 who = open.empty() ? 0 : open[size_t(r % s32(open.size()))];
        wr32(ram, 0x36C578 + 4 * u32(i), who);
        out(0x1E6E50, {who, left});
    }
    wr32(ram, 0x36C578 + 4 * u32(i), 11); // the last opponent
}

void step_script_load(std::span<u8> ram, u32 script, s32 line) {
    const u32 S = 0x2B8E60 + 0x38 * script;
    const s32 count = s32(rd32(ram, S));
    if (line >= count)
        line = count - 1;
    // The values of the lines before are skipped: codes 0x19 and 0x1D take one each from their own list.
    u8 a = 0, b = 0;
    for (s32 i = 0; i < line; i++)
        for (u32 p = rd32(ram, rd32(ram, S + 4) + 4 * u32(i)); ram[p] != 0x18; p++) {
            a = u8(a + (ram[p] == 0x19));
            b = u8(b + (ram[p] == 0x1D));
        }
    u32 p = rd32(ram, rd32(ram, S + 4) + 4 * u32(line)), to = 0x36C140;
    for (;; p++, to += 2) {
        const u8 code = ram[p];
        ram[to] = code;
        ram[to + 1] = code == 0x19 ? ram[rd32(ram, S + 0xC) + a++] : code == 0x1D ? ram[rd32(ram, S + 0x14) + b++] : u8(0);
        if (code == 0x18)
            break;
    }
    ram[0x357879] = a;
    ram[0x35787A] = b;
}

void sound_byte(std::span<u8> ram, u32 v) {
    const u32 at = rd32(ram, 0x357A00);
    wr32(ram, 0x357A00, at + 1);
    wr32(ram, 0x357A04, rd32(ram, 0x357A04) + 1);
    ram[at] = u8(v | 0x60);
}

void mode_launch(std::span<u8> ram, StepCall call, u32 kind, u32 pads) {
    const Out out{ram, call};
    const auto flag = [&](std::initializer_list<u32> at, u8 v) {
        for (u32 a : at)
            ram[kGame + a] = v;
    };
    const auto rounds = [&](u32 v) { out(0x197B48, {v}); };
    const auto damage = [&](u32 v) { out(0x197B28, {v}); };
    const auto level = [&](u32 v) { out(0x197B08, {v}); };

    out(0x1E2CC0);
    wr32(ram, kGame, kind);
    flag({0x13, 0xE, 0xF, 0x10}, 0);
    ram[kGame + 0x2B] = u8(out(0x1E2070) + 1);
    if (out(0x19AAA8) == 0)
        fill(ram, kGame + 0x30, 2, 0);
    fill(ram, kGame + 0x38, 3, 0);
    ram[kGame + 0x24] = 8;
    level(out(0x1E2060));
    rounds(out(0x1E2080));
    damage(out(0x19AAA8) == 0 ? out(0x1E2090) : out(0x19B290));
    wr32(ram, 0x356080, 0);
    wr32(ram, 0x356084, 0);
    if (out(0x19AAA8) == 0)
        for (s32 p = 1; p >= 0; p--)
            if ((s32(pads) >> p) & 1)
                out(0x1DE6A8, {u32(p)});
    if (kind == 3) // VS: both play
        pads = 3;
    for (s32 i = 1; i >= 0; i--) {
        const u32 p = u32(i);
        wr16(ram, rd32(ram, 0x2A9420 + 4 * p) + 0x3C, u16(p));
        wr16(ram, rd32(ram, 0x2A9420 + 4 * p) + 0x3E, u16(p));
        out(0x1E50A0, {p, 0});
        out(0x1E50B8, {p, 0});
        out(0x1E8870, {p});
        out(0x1972A0, {p});
        out(0x197BD8, {p, 0});
        out(0x197BA8, {p, 1});
        ram[kGame + 0x15 + p] = 0;
        if ((s32(pads) >> p) & 1)
            out(0x197BD8, {p, 1});
        out(0x1E4EE8, {p});
    }
    out(0x1DDDE8);
    flag({4, 5, 6, 7, 0xB, 0xD}, 1);
    flag({8, 9, 0xA}, 0);
    ram[kGame + 0xC] = u8(out(0x1E20B0));
    out(0x1FBAA8);
    out(0x197550, {u32(kind == 9)});
    out(0x1DE7C0, {kGame});

    u32 next = 6;
    switch (kind) {
    case 1: case 10: // straight to the fight
        flag({4, 5, 7}, 0);
        flag({0xB, 0xA}, 1);
        next = 4;
        rounds(1);
        break;
    case 2: flag({5, 0xD}, 0); break;
    case 3:
        flag({5}, 0);
        flag({0xC, 8, 0xA}, 1);
        wr16(ram, kGame + 0x44, 0);
        wr16(ram, kGame + 0x46, 100);
        wr16(ram, kGame + 0x48, 0);
        wr16(ram, kGame + 0x4A, 100);
        wr16(ram, kGame + 0x4C, 0);
        fill(ram, kGame + 0x50, 3, 0xFFFFFFFF);
        break;
    case 4:
        flag({7}, 0);
        flag({0x2B, 6, 8, 9, 0xA, 0xC}, 1);
        wr32(ram, kGame + 0x44, 0);
        fill(ram, kGame + 0xEC, 26, 0);
        fill(ram, kGame + 0xDC, 4, 26);
        wr32(ram, kGame + 0xD8, 0);
        if (out(0x19AAA8) == 0) {
            flag({0x82, 0x75}, 4); // four a side
            fill(ram, kGame + 0x84, 21, 0);
        }
        break;
    case 5:
        flag({4}, 1);
        flag({0x2B}, 2);
        flag({5, 6, 7, 8, 9, 0xA, 0xD}, 0);
        level(1);
        rounds(2);
        damage(0);
        break;
    case 6:
        flag({5, 6, 8}, 0);
        flag({0x2B, 4, 7, 9, 0xA}, 1);
        level(1);
        rounds(2);
        damage(0);
        if (out(0x19AAA8) == 0)
            fill(ram, kGame + 0x4C, 2, 0);
        fill(ram, kGame + 0x68, 21, 0);
        fill(ram, kGame + 0x58, 4, 21);
        wr32(ram, kGame + 0x54, 0);
        fill(ram, kGame + 0xD0, 26, 0);
        fill(ram, kGame + 0xC0, 4, 26);
        wr32(ram, kGame + 0xBC, 0);
        break;
    case 7: case 8:
        flag({5, 7, 8, 0xA}, 0);
        flag({0x2B}, 1);
        rounds(5);
        if (kind == 8)
            wr32(ram, 0x356084, 1);
        break;
    case 9:
        flag({5, 7, 8, 0xA, 0xD}, 0);
        damage(0);
        ram[kGame + 0x24] = 4;
        break;
    default: break;
    }
    if (out(0x19AAA8) != 0) {
        ram[kGame + 5] = 0;
        next = 4;
    }
    if (out(0x197B58) >= 5)
        wr32(ram, 0x356080, 1);
    if (next == 6) {
        out(0x1BB6C0, {ram[kGame + 5]});
        out(0x1E4D70, {3});
        out(0x1E7240, {ram[kGame + 0x24]});
        out(0x1E4FB0, {0});
        out(0x1DDE48);
    } else {
        out(0x197888, {next, 0});
    }
    out(0x222F60, {0});
}

void backdrop_release(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const s32 mode = s32(out(0x1978A0));
    if (mode == 1 || mode == 2 || mode == 6) {
        if (rd32(ram, kVideoState) >= 3) {
            const u32 stream = out(0x205CE8, {mode == 6 ? 0x8Au : 0x77u});
            const u32 buffer = out(0x205CE8, {mode == 6 ? 0x8Bu : 0x78u});
            out(0x226F98, {stream, buffer});
        }
        wr32(ram, kVideoState, 0);
    }
    out(0x215528, {0x5D});
    out(0x215528, {0x5E});
}

void players_count(std::span<u8> ram, StepCall call, u32 game) {
    const Out out{ram, call};
    const u8 a = u8(out(0x197BF0, {0})), b = u8(out(0x197BF0, {1}));
    const u8 mask = u8(a | b << 1);
    ram[game + 0x27] = u8(a + b); // how many play
    ram[game + 0x28] = mask;
    if (mask <= 3) { // the lead's port, and the other one's
        ram[game + 0x29] = mask == 2;
        ram[game + 0x2A] = mask == 1;
    }
    ram[game + 0x2E] = 0;
    wr32(ram, game + 0x38, rd32(ram, game + 0x3C));
    ram[game + 0x2D] = 0;
}

// ---- the select's resources ------------------------------------------------------------------------------

void select_request(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kFiles[][2] = {{0x50, 0x79}, {0x51, 0x7E}, {0x53, 0x84}, {0x55, 0x87}, {0x52, 0x81}};
    for (const auto& [slot, file] : kFiles)
        out(0x201AD0, {slot, 0, 0, out(0x205CE8, {file})});
    clear_loaded(ram);
    out(0x24F080);
    wr32(ram, 0x3568D4, 0);
}

u32 select_requested_loaded(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 slot : {0x50, 0x51, 0x53, 0x55}) // 0x52 is not waited for
        if (out(0x201A88, {slot}) == 0)
            return 0;
    return 1;
}

void picture_place(std::span<u8> ram, StepCall call, u32 pic, u32 rec, u32 tcc, u32 tfx) {
    const Out out{ram, call};
    const u32 pixels = rd32(ram, rec + 0x10), palette = rd32(ram, rec + 0x14);
    const u64 tex0 = (obj_pack_descriptor(ByteSpan(ram), pic, 0, 1, 0, 0, 0, 1) & 0xFFF8001FFFFFC000ull) |
                     (pixels & 0x3FFF) | (u64(palette & 0x3FFF) << 37);
    const u64 tex1 = obj_flag_pack_11(ByteSpan(ram), pic, 1, tcc, tfx, 0, 0, 0);
    wr64(ram, pic + 0x18, tex0);
    wr64(ram, pic + 0x20, tex1);
    wr64(ram, rec, tex0);
    wr64(ram, rec + 8, tex1);
    const u32 colours = rd16(ram, pic + 0xE);
    const u32 size = out(0x1EF000, {u32(tex0 >> 20) & 0x3F, rd16(ram, pic + 0x14), rd16(ram, pic + 0x16)});
    const u32 clut = out(0x1EF000, {u32(tex0 >> 51) & 0xF, 0x10, (colours + 0xF) >> 4});
    wr32(ram, rec + 0x10, pixels + size); // where the next one would go
    wr32(ram, rec + 0x14, palette + clut);
}

u32 picture_table(std::span<u8> ram, StepCall call, u32 record, u32 to, s32 count, u32 sp) {
    const Out out{ram, call};
    if (s32(out(0x257D70, {record})) != count)
        return 1;
    const u32 pixels = out(0x2142D0, {10}), palette = out(0x2142D0, {13});
    for (s32 i = 0; i < count; i++, to += 0x20) {
        for (u32 at : {sp, to}) { // every picture at the same place: one is uploaded at a time
            wr32(ram, at + 0x10, pixels);
            wr32(ram, at + 0x14, palette);
        }
        const u32 pic = out(0x1EE2D0, {out(0x1EE2C8, {out(0x257D48, {u32(i), record})}), 0});
        out(0x1DD110, {pic, sp, 0, 0});
        for (u32 k = 0; k < 16; k += 4)
            wr32(ram, to + k, rd32(ram, sp + k));
        wr32(ram, to + 0x18, pic);
    }
    return 0;
}

void select_pictures(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x24F0A0) == 0)
        return;
    u32 failed = 0;
    constexpr u32 kTables[][3] = {{0x79, 0x7A, 15}, {0x7E, 0x7F, 24}, {0x84, 0x85, 27}, {0x87, 0x88, 40}};
    for (const auto& [file, table, count] : kTables) {
        const u32 from = out(0x205CE8, {file});
        failed |= out(0x24F220, {from, out(0x205CE8, {table}), count});
    }
    if (failed == 0) {
        clear_loaded(ram);
        out(0x24F090);
    }
}

void select_release(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 slot : {0x50, 0x52, 0x51, 0x53, 0x55})
        out(0x215528, {slot});
    clear_loaded(ram);
    out(0x24F078);
}

void select_sound_request(std::span<u8> ram, StepCall call, u32 kind) {
    const Out out{ram, call};
    if (kind == 1 || kind > 9)
        return;
    const u32 bank = kind == 9 ? 0x67 : kind >= 7 ? 0x65 : 0x64;
    out(0x201AD0, {0x11, bank, bank, out(0x224DB0, {2, 1})});
}

u32 select_sound_loaded(std::span<u8> ram, StepCall call, u32 kind) {
    return kind == 1 || kind > 9 ? 1 : Out{ram, call}(0x201A88, {0x11});
}

void select_voice(std::span<u8> ram, StepCall call, u32 kind) {
    if (kind == 1 || kind > 9)
        return;
    Out{ram, call}(0x2248A0, {kind == 9 ? 0x111Au : kind >= 7 ? 0x1119u : 0x1118u, 0, 0x100});
}

void select_music(std::span<u8> ram, StepCall call, u32 track) {
    const Out out{ram, call};
    const u32 t = 0x31ACA8 + 0x18 * track;
    const u32 a = rd32(ram, t), b = rd32(ram, t + 4);
    out(0x222E50, {0, 0, 1});
    out(0x222D48, {0, a, b, 0});
    wr32(ram, 0x356EFC, 1);
}

void backdrop_start(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (rd32(ram, kVideoState) < 2)
        return;
    const u32 mode = out(0x1978A0);
    if (mode != 1 && mode != 6)
        return;
    const u32 stream = out(0x205CE8, {mode == 6 ? 0x8Au : 0x77u});
    out(0x226E88, {stream, out(0x205CE8, {mode == 6 ? 0x8Bu : 0x78u}), 0});
    wr32(ram, kVideoState, 3);
}

u32 fighter_ready(std::span<u8> ram, StepCall call, u32 port) {
    const Out out{ram, call};
    const bool files = out(0x202448, {port}) != 0;
    if (out(0x1978A0) == 6)
        return files;
    // Outside the select the second list and slot 7 count too.
    return files && out(0x201F18, {0x3118C0, port * 13}) != 0 && out(0x201A88, {7}) != 0;
}

void fighter_files_pump(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 p = 0; p < 2; p++) {
        const u32 want = 0x3569A0 + 4 * p; // 1: asked for by the select (0x202608)
        const u32 state = rd32(ram, want);
        if (state != 1 && state != 2)
            continue;
        wr32(ram, want, 2);
        const u32 slot = 0x2A9420 + 4 * p;
        const u32 port = rd16(ram, rd32(ram, slot) + 0x3E);
        out(0x2024E8, {port});
        if (out(0x202510, {p}) == 0)
            out(0x202470, {port, u32(s32(s16(rd16(ram, rd32(ram, slot) + 0x48))))});
        wr32(ram, want, 0);
    }
}

// ---- the select's draw state ----------------------------------------------------------------------------

void quad_set(std::span<u8> ram, u32 w, u32 h, u32 at) {
    const u32 half = bits(0.5f);
    const u32 x = ee::mul(w, half), y = ee::mul(ee::div(h, rd32(ram, 0x355178)), half);
    for (u32 k = 0; k < 2; k++) { // position and rotation: 0, 0, 0, 1
        fill(ram, at + 0x80 + 0x10 * k, 3, 0);
        wr32(ram, at + 0x8C + 0x10 * k, kOne);
    }
    for (u32 k = 0; k < 4; k++) { // the corners
        const u32 c = at + 0xA0 + 0x10 * k;
        wr32(ram, c, k & 1 ? x : ee::neg(x));
        wr32(ram, c + 4, k & 2 ? y : ee::neg(y));
        wr32(ram, c + 8, 0);
        wr32(ram, c + 0xC, kOne);
    }
}

void select_draw_init(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const auto constant = [&](u32 k) { return rd32(ram, 0x355278 + 4 * k); }; // the block's f32 constants
    const auto quad = [&](u32 at, float w, float h) { out(0x1F22C8, {at}, {bits(w), bits(h)}); };
    const auto put = [&](u32 at, float v) { wr32(ram, at, bits(v)); };

    out(0x1D59D8, {0x396FB0});
    wr32(ram, sp, constant(0)); // the ninth float goes on the stack
    out(0x1D5EE0, {0x396F70},
        {constant(1), kOne, constant(2), bits(2048), bits(2048), 0, constant(3), bits(200)});
    // The eye, the target and the up vector's record: three points of (0, 0, 0 or 1, 1).
    fill(ram, 0x396FF0, 12, 0);
    for (u32 at : {0x396FFC, 0x397008, 0x39700C, 0x397014, 0x39701C})
        wr32(ram, at, kOne);

    // Offsets in a record: x +0x90, y +0x94, z +0x98, turn +0x84; state +0xF0, timer +0xF4.
    for (u32 i = 0; i < 2; i++) { // the big portraits
        const u32 r = 0x397530 + 400 * i;
        quad(r, 244, 306);
        wr32(ram, r + 0x84, constant(i == 0 ? 4 : 5));
        put(r + 0x90, i == 0 ? -207.f : 207.f);
        put(r + 0x94, -43);
        wr32(ram, r + 0x98, constant(6));
        fill(ram, r + 0xF0, 2, 0);
    }
    quad(0x397170, 0, 0);
    wr32(ram, 0x397200, 0);
    put(0x397204, -13);
    wr32(ram, 0x3971F0, constant(7));
    wr32(ram, 0x397208, constant(8));
    for (u32 i = 0; i < 20; i++) { // the grid's cells
        const u32 r = 0x397850 + 400 * i;
        quad(r, 48, 50);
        fill(ram, r + 0xF0, 3, 0);
        put(r + 0x90, float(i % 4) * 55.f - 82.5f);
        put(r + 0x94, float(i / 4) * 60.f - 120.f);
    }
    for (u32 i = 0; i < 2; i++) { // the cursors, on the last row's middle cells
        const u32 r = 0x399790 + 400 * i, cell = 17 + i;
        quad(r, 72, 72);
        wr32(ram, r + 0x88, i == 0 ? 0 : constant(9));
        wr32(ram, r + 0x104, cell);
        wr32(ram, r + 0x108, cell);
        put(r + 0x90, float(cell % 4) * 55.f - 82.5f);
        put(r + 0x94, float(cell / 4) * 60.f - 120.f);
        for (u32 k : {0xE0, 0xF0, 0xF4})
            wr32(ram, r + k, 0);
    }
    for (u32 i = 0; i < 2; i++) {
        const u32 r = 0x397260 + 0xF0 * i;
        quad(r, 0, 0);
        wr32(ram, r + 0x80, constant(12));
        wr32(ram, r + 0x84, constant(i == 0 ? 10 : 11));
        put(r + 0x90, i == 0 ? -432.f : 432.f);
        put(r + 0x94, 172);
        put(r + 0x98, 800);
    }
    for (u32 i = 0; i < 2; i++) { // the name plates
        const u32 r = 0x399AB0 + 400 * i;
        quad(r, 0, 0);
        put(r + 0x90, i == 0 ? 228.f : -228.f);
        fill(ram, r + 0xF0, 2, 0);
    }
    quad(0x397440, 0, 0);
    wr32(ram, 0x3974D8, constant(13));

    // The panel block.
    const u32 T = 0x39A8C0;
    for (u32 k : {0x0, 0x4, 0x10, 0x18, 0x1C, 0x20, 0x28, 0x2C, 0x30})
        wr32(ram, T + k, 0);
    wr32(ram, T + 0xC, kOne);
    put(T + 0x38, 125);
    put(T + 0x3C, -125);
    put(T + 0x40, -72);
    put(T + 0x44, 72);
    put(T + 0x48, 0.5f);
    put(T + 0x4C, 249);
    put(T + 0x50, 0.5f);
    put(T + 0x54, 143);
    struct Part {
        float w, h, x, y;
        bool has_x, has_y;
    };
    constexpr Part kParts[] = {{250, 144, 0, 0, false, false}, {160, 22, 0, 61, false, true}, {32, 28, 112, 61, true, true},
                               {48, 61, -128, 0, true, false}, {48, 61, 128, 0, true, false}, {32, 18, 0, -80, false, true},
                               {32, 18, 0, 80, false, true}};
    for (u32 i = 0; i < 7; i++) {
        const u32 r = 0x399DD0 + 400 * i;
        quad(r, kParts[i].w, kParts[i].h);
        if (kParts[i].has_x)
            put(r + 0x90, kParts[i].x);
        if (kParts[i].has_y)
            put(r + 0x94, kParts[i].y);
    }
    for (u32 i = 0; i < 3; i++) {
        const u32 r = 0x397020 + 0x34 * i;
        fill(ram, r + 0x14, 2, 0x100);
        wr32(ram, r + 0x1C, kOne);
        fill(ram, r + 0x28, 2, 0);
    }
    for (u32 at : {0x397120, 0x397124, 0x397158, 0x39715C, 0x3970E8, 0x3970EC, 0x3578F4, 0x3578F8})
        wr32(ram, at, 0);
    wr32(ram, 0x3568D8, 0x1270);
    out(0x1F2198);
}

} // namespace t4r::fight
