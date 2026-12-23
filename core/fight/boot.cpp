// The game's start (J8.5), ported from docs/specs/boot.md.

#include "fight/boot.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>

#include "base/ee_float.h"
#include "disc/elf.h"

namespace t4r::fight {

namespace {

constexpr u32 kFighters = 0x2A9420, kFighter0 = 0x2A95B0, kFighterSize = 0xF20;
constexpr u32 kSlots = 0x2BA620;        // roster slots: {files*, u16 count, u16 open, u16 character}
constexpr u32 kPages = 0x2B9DF0;        // the 15 option pages
constexpr u32 kBootList = 0x2C38A8;     // s16 {slot, id, buffer} ended by 0x7B
constexpr u32 kEndOfList = 0x7B;
constexpr u32 kCursorP1 = 0x36C520, kCursorP2 = 0x36C4B8;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

void set(std::span<u8> ram, std::initializer_list<std::pair<u32, u32>> words) {
    for (auto [a, v] : words)
        wr32(ram, a, v);
}

void clear(std::span<u8> ram, std::initializer_list<u32> words) {
    for (u32 a : words)
        wr32(ram, a, 0);
}

} // namespace

// ---- resets -------------------------------------------------------------------------------------------

void fighters_boot_reset(std::span<u8> ram) {
    for (u32 i = 0; i < 100; i++)
        wr32(ram, kFighters + 4 * i, i < 2 ? kFighter0 + i * kFighterSize : 0);
    wr32(ram, 0x357418, 0);
    for (u32 i = 0; i < 2; i++) {
        const u32 f = kFighter0 + i * kFighterSize;
        wr16(ram, f + 0x3C, u16(i));
        wr16(ram, f + 0x3E, u16(i));
    }
}

void block_35b240_clear(std::span<u8> ram) {
    std::fill_n(ram.begin() + 0x35B240, 20 * 0x300, u8(0));
}

void pads_words_clear(std::span<u8> ram) {
    for (u32 a = 0x356020; a <= 0x35604C; a += 4)
        wr32(ram, a, 0);
    wr32(ram, 0x35786C, 0);
}

void records_20b028_reset(std::span<u8> ram) {
    for (u32 base : {0x1B33A94u, 0x1B33ABCu})
        for (u32 i = 0; i < 2; i++)
            set(ram, {{base + 4 * i, ~0u}, {base + 8 + 4 * i, 0}, {base + 0x10 + 4 * i, ~0u}});
}

void records_20b668_reset(std::span<u8> ram) {
    for (u32 i = 0; i < 2; i++)
        set(ram, {{0x1B33AE4 + 4 * i, 0x18}, {0x1B33AEC + 4 * i, ~0u}, {0x1B33AF4 + 4 * i, ~0u},
                  {0x1B33AFC + 4 * i, ~0u}});
}

void pause_reset(std::span<u8> ram) {
    for (u32 a = 0x3580A0; a <= 0x3580D0; a += 4)
        if (a != 0x3580B4 && a != 0x3580CC) // +0x14 is not touched
            wr32(ram, a, a == 0x3580B8 ? 2 : 0);
    wr16(ram, 0x3580CC, 0); // a halfword
}

void rankings_cursor_reset(std::span<u8> ram) { clear(ram, {0x36EE18, 0x36EE1C, 0x36EE20}); }

u32 slot_name_ptr(std::span<const u8> ram, u32 slot) {
    const s32 file = s16(rd16(ram, kSlots + 8 + 12 * slot));
    const u32 name = rd32(ram, 0x30E104 + u32(file) * 0x1C);
    return rd32(ram, 0x31A5C8 + 4 * name);
}

void rankings_defaults(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto entry = [&](u32 at, u32 slot, u32 value) {
        wr32(ram, at + 8, value);
        wr16(ram, at + 4, u16(out(0x1E2F50, {slot, 0})));
        out(0x22B258, {at, out(0x1E2EE0, {slot}), 3});
    };
    for (u32 slot = 0; slot < 19; slot++) {
        for (u32 k = 0; k < 20; k++) {
            entry(0x36C5F8 + 0xF0 * slot + 12 * k, slot, 0x57030); // 99:00:00-style time
            entry(0x36D7C8 + 0xF0 * slot + 12 * k, slot, 7);
        }
        for (u32 k = 0; k < 4; k++)
            entry(0x36E998 + 0x30 * slot + 12 * k, slot, 0x2A30);
    }
    for (u32 k = 0; k < 20; k++)
        entry(0x36ED28 + 12 * k, rd32(ram, 0x30F538 + 4 * (k % 10)), 30000);
    out(0x1E9F08);
}

void packet_buffers_reset(std::span<u8> ram) {
    // Uncached addresses of the two packet buffers and their ends.
    set(ram, {{0x1D40E80, 0x21CE6E80}, {0x1D40E84, 0x21CF6E80}, {0x1D40E88, 0x21D00E80},
              {0x1D40E8C, 0x21CE6E80}, {0x1D40E90, 0x21CF6E80}, {0x1D40E94, 0x21D00E80}, {0x1D40E98, 0}});
}

void front_packets_reset(std::span<u8> ram, StepCall call) {
    clear(ram, {0x1D40E80, 0x1D40E84, 0x1D40E88});
    Out{ram, call}(0x251030);
}

void text_queue_init(std::span<u8> ram, StepCall call, u32 queue, u32 size) {
    wr32(ram, queue + 4, size);
    Out{ram, call}(0x22C798, {queue});
}

void film_buffers_table(std::span<u8> ram) {
    static constexpr u32 kFirst[] = {0x6C7500, 0x6FE3C0, 0x6FF2C0, 0x701D00, 0x702140, 0x7039C0,
                                     0x703AC0, 0x703C00, 0x703D00, 0x706180, 0x706540};
    for (u32 i = 0; i < 11; i++)
        wr32(ram, 0x1B2151C + 4 * i, kFirst[i]);
    set(ram, {{0x1B21624, 0x706580}, {0x1B21628, 0x712980}, {0x1B2162C, 0x712D80}, {0x1B21630, 0x716A40},
              {0x1B21634, 0x71A680}, {0x1B21638, 0x77B8C0}});
}

void options_boot_defaults(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 pg = 0; pg < 15; pg++)
        out(0x1E15D0, {kPages + 0x18 * pg});
    std::fill_n(ram.begin() + 0x36C2ED, 5, u8(0));
    out(0x1E4EB8);
    set(ram, {{0x36C330, 0}, {0x36C334, 0}});
    ram[0x36C338] = ram[0x36C339] = 0;
}

void options_page_apply(std::span<u8> ram, StepCall call, u32 page) {
    // Every item that has a value and a setter: call the setter with the value.
    const Out out{ram, call};
    for (u32 i = 0; i < ram[page + 4]; i++) {
        const u32 item = rd32(ram, page) + 0x18 * i;
        const u32 value = rd32(ram, item), setter = rd32(ram, item + 4);
        if (value != 0 && setter != 0)
            out(setter, {ram[value]});
    }
}

void options_buttons_apply(std::span<u8> ram, u32 player, u32 alt) {
    const u32 set_base = (alt == 0 ? 0x36C2C3 : 0x36C2D3) + 8 * player;
    const u32 to = (alt == 0 ? 0x2A8F70 : 0x2A8FB0) + 0x20 * player; // 0x197560 (input.md)
    for (u32 i = 0; i < 8; i++)
        wr16(ram, to + 2 * i, rd16(ram, 0x30E0E0 + 2 * ram[set_base + i]));
}

void unlocks_count(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    wr32(ram, 0x35789C, 0);
    for (u32 slot = 0; slot < 21; slot++)
        wr16(ram, kSlots + 6 + 12 * slot, 0);
    for (u32 file = 0; file < 0x70; file++) {
        const u32 slot = out(0x1E2FA0, {file});
        if (out(0x1E2DA0, {file}) == 0)
            continue;
        wr32(ram, 0x35789C, rd32(ram, 0x35789C) | 1u << (slot & 31));
        const u32 open = kSlots + 6 + 12 * slot;
        if (s32(rd16(ram, open)) < s32(s16(rd16(ram, kSlots + 4 + 12 * slot))))
            wr16(ram, open, u16(rd16(ram, open) + 1));
    }
}

void select_lists_init(std::span<u8> ram) {
    wr32(ram, 0x3578B0, 0);
    for (u32 i = 0; i < 0x15; i++)
        wr32(ram, kCursorP1 + 4 * i, i);
    for (u32 i = 0; i < 0x1A; i++)
        wr32(ram, kCursorP2 + 4 * i, i);
    wr32(ram, kCursorP1 + 4 * 0x13, ~0u);
    wr32(ram, kCursorP1 + 4 * 0x14, ~0u);
}

void sound_channels_reset(std::span<u8> ram) {
    for (u32 i = 0; i < 4; i++) {
        const u32 c = 0x1CCA8F8 + 0x14 * i;
        set(ram, {{c, 0}, {c + 4, 0}, {c + 0xC, 0x41200000}, {c + 0x10, rd32(ram, 0x3557EC)}});
    }
}

void sound_slots_reset(std::span<u8> ram) {
    for (u32 i = 0; i < 14; i++)
        wr32(ram, 0x2CCE70 + 12 * i, ~0u);
}

void camera_shake_order(std::span<u8> ram) {
    // The current camera record's two angles, smaller first; mirrored when the sides are swapped.
    const u32 c = 0x1CC9930 + 0x48 * rd32(ram, 0x356C40);
    const bool keep = (rd32(ram, c) == 0) != (ram[0x2A8C21] != 0);
    u32 a = rd32(ram, c + 4), b = rd32(ram, c + 8);
    if (!keep) {
        const u32 na = ee::neg(a);
        a = ee::neg(b);
        b = na;
    }
    const bool in_order = ee::compare(a, b) < 0;
    wr32(ram, c + 0xC, in_order ? a : b);
    wr32(ram, c + 0x10, in_order ? b : a);
}

void camera_boot_reset(std::span<u8> ram, StepCall call) {
    constexpr u32 c = 0x1CC9930;
    set(ram, {{c, 0}, {c + 4, 0xC2200000}, {c + 8, 0xC20C0000}, {c + 0x14, 0x423A0000},
              {c + 0x18, rd32(ram, 0x355784)}, {c + 0x1C, 0x44FA0000}, {c + 0x20, 0x44C30000},
              {c + 0x24, 0x44FA0000}, {c + 0x28, 0x447A0000}, {c + 0x2C, rd32(ram, 0x355788)},
              {c + 0x30, 0x40A00000}, {c + 0x34, 0x40400000}, {c + 0x38, 0x40000000}, {c + 0x3C, 0x41F00000},
              {c + 0x40, 0xF}, {c + 0x44, 0}});
    Out{ram, call}(0x218460);
}

// ---- the resident resources ---------------------------------------------------------------------------

u32 sound_buffer(u32 bank, u32 mode) {
    switch (s32(bank)) {
    case 0: return 0x5010;
    case 2: return 0x12B090;
    case 3:
    case 4: return mode == 2 ? 0x15F110 : 0x188F90;
    default: return 1;
    }
}

namespace {
struct Request {
    u32 slot, file, buffer;
};
void request_buffers(const Out& out, std::initializer_list<Request> list) {
    for (const Request& r : list)
        out(0x201AD0, {r.slot, r.file, r.file, out(0x205CE8, {r.buffer})});
}
u32 all_loaded(const Out& out, std::initializer_list<u32> slots) {
    for (u32 s : slots)
        if (out(0x201A88, {s}) == 0)
            return 0;
    return 1;
}
} // namespace

void boot_request_list(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 p = kBootList; s16(rd16(ram, p)) != s32(kEndOfList); p += 6) {
        const u32 slot = u32(s32(s16(rd16(ram, p))));
        out(0x2019F8, {slot});
        const u32 file = u32(s32(s8(ram[p + 2])));
        const u32 to = out(0x205CE8, {u32(s32(s16(rd16(ram, p + 4))))});
        out(0x201AD0, {slot, file, file, to});
    }
}

u32 boot_list_loaded(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 p = kBootList; s16(rd16(ram, p)) != s32(kEndOfList); p += 6)
        if (out(0x201A88, {u32(s32(s16(rd16(ram, p))))}) == 0)
            return 0;
    return 1;
}

void boot_request_rest(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x201AD0, {0x3D, 0, 0, 0});
    out(0x201AD0, {0x3E, 0, 0, out(0x205F60)});
    request_buffers(out, {{0x40, 0, 0x58}, {0x41, 1, 0x59}, {0x42, 2, 0x5A}, {0x43, 3, 0x5B}, {0x44, 4, 0x5C},
                          {0x45, 5, 0x5D}, {0x46, 6, 0x5E}, {0x4A, 0, 0x57}});
    out(0x201AD0, {0x39, 0, 0, out(0x205DE8)});
    out(0x201AD0, {0x3A, 0, 0, out(0x205DF8)});
    out(0x201AD0, {0x3B, 0, 0, out(0x205E08)});
    out(0x201AD0, {0x5F, 0, 0, out(0x205F90)});
    out(0x202BD8);
}

void boot_request_first(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    clear(ram, {0x1CCAF1C, 0x1CCAF20, 0x1CCAF24, 0x1CCAF28});
    out(0x214548, {0});
    out(0x201AD0, {0x4B, 0, 0, out(0x1EF130)});
    out(0x201AD0, {0x3C, 0, 0, out(0x224DB0, {0, 0})});
    out(0x201AD0, {0x3F, 0, 0, out(0x205F70)});
    request_buffers(out, {{0x47, 7, 0x5F}, {0x48, 8, 0x60}, {0x49, 9, 0x61}});
    out(0x228EB8);
}

u32 boot_first_loaded(std::span<u8> ram, StepCall call) {
    return all_loaded(Out{ram, call}, {0x3C, 0x3F, 0x47, 0x48, 0x49, 0x4B});
}

u32 boot_all_loaded(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    return all_loaded(out, {0x3C, 0x3E, 0x39, 0x3A, 0x3B, 0x4B, 0x3D, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45,
                            0x46, 0x47, 0x48, 0x49}) && out(0x202C70)
               ? 1
               : 0;
}

// ---- the start ----------------------------------------------------------------------------------------

void boot_globals(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x197888, {0, 0});
    out(0x1E9F30);
    set(ram, {{0x357BF4, 0x21D43800}, {0x357BF0, 0x21D43800}}); // 0x259618: a packet buffer and its pointer
    out(0x22C7F0, {0x1CD07A0, 0x4000});
    out(0x250FE8);
    out(0x250C38);
    out(0x1A8F30);
    out(0x24F078);
    out(0x1EFCE8);
    clear(ram, {0x357938, 0x39AEC8}); // 0x1FBAA8
    out(0x1E9F08);
    clear(ram, {0x36C288, 0x36C28C, 0x36C290}); // 0x1E0A78
    out(0x2674B0, {0x2DFCDC, 0, 0});
    out(0x267690, {0x2DFCB4, 0x2DFCDC, 1, 0, 0});
    out(0x268400, {0x2DFBB8, 0x2DFCB4});
    out(0x1BE528);
    clear(ram, {0x3577A4, 0x3577A8, 0x3577AC, 0x3577B0, 0x3577B4, 0x2AC868}); // 0x19AD58, 0x19AD60, 0x19ABD0
    set(ram, {{0x36EF9C, 0x34BC0}, {0x36EF90, 0}, {0x36EF94, 0}, {0x36EF98, 0}}); // 0x1EC5B8
    out(0x205A48);
    out(0x1E1E88);
    ram[0x36EFA0] = ram[0x36EFA3] = 0; // 0x1EDBE8: the memory card's autosave
    wr32(ram, 0x1B34CA0 + 0x24, 1);    // 0x212568
    ram[0x1B34CA0 + 0x5C] = ram[0x1B34CA0 + 0x5D] = 0;
}

void boot_systems(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x198A68);
    out(0x1B2280);
    out(0x197BD8, {0, 0});
    out(0x197BD8, {1, 0});
    out(0x197A88, {0});
    out(0x203A50);
    for (u32 i = 0; i < 2; i++) // 0x20A180
        set(ram, {{0x2C6E88 + 12 * i, 0}, {0x2C6E8C + 12 * i, 0x48}});
    out(0x229248);
    out(0x224FE8);
    out(0x225480);
    wr32(ram, 0x356C20, 1); // 0x216620
    out(0x21F440);
}

void boot_options_apply(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    wr32(ram, 0x3565F4, 0); // the option setters stay silent
    for (u32 pg = 0; pg < 15; pg++)
        out(0x1E1F10, {kPages + 0x18 * pg});
    for (u32 alt = 0; alt < 2; alt++)
        for (u32 player = 0; player < 2; player++)
            out(0x1E2570, {player, alt});
    out(0x1E24C8); // the display offset
    out(0x1E2520, {ram[0x36C2E3]});
    out(0x1E2CC0);
    wr32(ram, 0x3565F4, 1);
}

// ---- the static constructors ----

void init_1fe098(std::span<u8> ram) { wr32(ram, 0x357934, rd32(ram, 0x3103B8)); }

void init_209208(std::span<u8> ram) {
    for (u32 base : {0x1B21730u, 0x1B21750u}) // two records: 1, 1, 0, 1, 1, 0
        for (u32 k = 0; k < 6; k++)
            wr32(ram, base + 4 * k, k % 3 == 2 ? 0 : 0x3F800000);
    wr32(ram, 0x1B21748, 0x3F800000);
    wr32(ram, 0x1B21768, 0x3F800000);
}

void init_23d420(std::span<u8> ram) {
    for (u32 i = 0; i < 39; i++)
        for (u32 k = 4; k < 0x10; k += 4)
            wr32(ram, 0x1CDAFA0 + 0x10 * i + k, 0);
}

void init_help_texts(std::span<u8> ram) {
    for (u32 i = 0; i < 241 * 3; i++)
        wr32(ram, 0x1CE50E0 + 4 * i, 0);
}

namespace {

struct TextBox { // x, y, w, h, horizontal mode, vertical mode, line step (layout2d.md §5.3)
    u32 at, x, y, w, h, across, down, step;
};

void set_box(const Out& out, const TextBox& b) { out(0x2346E8, {b.at, b.x, b.y, b.w, b.h, b.across, b.down, b.step}); }

} // namespace

void init_menu_boxes(std::span<u8> ram, StepCall call) {
    for (u32 i = 0; i < 3; i++) {
        const u32 r = 0x1CE5D20 + 0x50 * i;
        for (u32 k = 0; k <= 0x18; k += 4)
            wr32(ram, r + k, 0);
        wr32(ram, r + 0x20, 4);
    }
    for (u32 a = 0x1CE5C80; a < 0x1CE5D20; a += 4)
        wr32(ram, a, 0);
    const Out out{ram, call};
    for (const TextBox& b : {TextBox{0x1CE5CD0, 196, 82, 414, 20, 0, 1, 0}, TextBox{0x1CE5CF0, 196, 107, 400, 48, 2, 3, 0},
                             TextBox{0x1CE5C80, 0, 82, 610, 20, 2, 1, 0}, TextBox{0x1CE5CA0, 0, 107, 596, 48, 2, 3, 0},
                             TextBox{0x1CE5C60, 24, 400, 592, 24, 1, 0, 0}})
        set_box(out, b);
}

void init_film_modes(std::span<u8> ram, StepCall call) {
    set(ram, {{0x2DFBE8, 0x32CDB8}, {0x2DFC14, 0x32CCE0}, {0x2DFC40, 0x32CD70}, {0x2DFCAC, 0x32CC98}, {0x2DFC6C, 0x32CD28}});
    const Out out{ram, call};
    out(0x267498, {0x2DFD40, 5, 0x34, 4});
    out(0x267498, {0x2DFD78, 6, 0xFC, 4});
    out(0x267498, {0x2DFE78, 0, 0x48, 0x10});
    out(0x267498, {0x2DFEC0, 1, 0x28, 4});
    out(0x267498, {0x2DFEE8, 2, 0x168, 0x10});
    out(0x267498, {0x2E0050, 3, 0x30, 0x10});
}

void init_26d4b0(std::span<u8> ram) {
    for (u32 i = 0; i < 9; i++) {
        const u32 r = 0x1E33D40 + 0x68 * i;
        ram[r + 1] = 0;
        wr32(ram, r + 8, 0);
        wr32(ram, r + 0xC, 0);
    }
}

void init_text_boxes(std::span<u8> ram, StepCall call, u32 ctor) {
    const Out out{ram, call};
    // The help box over the whole width, its left and right halves, and the two columns above.
    const auto wide = [&](u32 at) { set_box(out, {at, 36, 361, 568, 64, 0, 1, 0}); };
    const auto halves = [&](u32 left, u32 right) {
        set_box(out, {left, 36, 361, 280, 64, 0, 1, 0});
        set_box(out, {right, 324, 361, 280, 64, 0, 1, 0});
    };
    const auto columns = [&](u32 left, u32 right) {
        set_box(out, {left, 32, 72, 288, 288, 1, 0, 0});
        set_box(out, {right, 320, 72, 288, 288, 1, 0, 0});
    };
    switch (ctor) {
    case 0x26FF40: wide(0x1E34168); break;
    case 0x273650:
        wide(0x1E34250);
        halves(0x1E34230, 0x1E34210);
        set_box(out, {0x1E341F0, 36, 293, 568, 136, 0, 1, 0});
        set_box(out, {0x1E341D0, 336, 156, 272, 100, 1, 1, 0});
        columns(0x1E341B0, 0x1E34190);
        break;
    case 0x279748:
        wide(0x1E34900);
        halves(0x1E348E0, 0x1E348C0);
        columns(0x1E348A0, 0x1E34880);
        break;
    case 0x27C2F0:
        wide(0x1E36C90);
        wide(0x1E36C70);
        break;
    default: break;
    }
}

void static_init(std::span<u8> ram, StepCall call) {
    for (u32 at = 0x2A8BB4; const u32 ctor = rd32(ram, at); at += 4)
        if (ctor != 0x196EF8)
            Out{ram, call}(ctor);
}

bool boot_ram(std::span<u8> ram, ByteSpan raw, StepCall call, u32 mode, std::string& err) {
    ElfImage elf;
    if (!elf.load(raw, err))
        return false;
    std::fill(ram.begin(), ram.end(), u8(0));
    for (const ElfImage::Seg& s : elf.segments()) {
        const ByteSpan b = elf.at(s.vaddr, s.size);
        if (b.size() < s.size || s.vaddr > ram.size() || s.size > ram.size() - s.vaddr) {
            err = "the program doesn't fit in RAM";
            return false;
        }
        std::memcpy(ram.data() + s.vaddr, b.data(), s.size);
    }
    const Out out{ram, call};
    static_init(ram, call);
    // 0x229968 without its hardware setup.
    out(0x223B08);
    for (u32 i = 0; i < 120; i++)
        set(ram, {{0x1CC9060 + 4 * i, 0}, {0x1CC9240 + 4 * i, 1}, {0x1CC9420 + 4 * i, 0}});
    clear(ram, {0x1CC92D0, 0x1CC9250, 0x1CC9254, 0x1CC9258, 0x1CC929C, 0x3579E8, 0x3579EC});
    for (u32 a = 0x1CC9600; a < 0x1CC9620; a += 4)
        wr32(ram, a, 1);
    set(ram, {{0x1CCAB48, 1}, {0x1CCAB44, 4}, {0x1CCABA4, 0x61800}, {0x1CCAF38, ~0u}}); // the movie player
    out(0x214958);
    out(0x1977B8);
    out(0x20B028);
    out(0x20B668);
    boot_globals(ram, call);
    boot_systems(ram, call);
    boot_options_apply(ram, call);
    out(0x1E6F80);
    out(0x197A58, {1});
    wr32(ram, 0x357D94, 1); // 0x197CA8: the resident resources are still loading
    out(0x197888, {mode, 0});
    return true;
}

} // namespace t4r::fight
