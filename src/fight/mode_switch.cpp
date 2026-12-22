// The mode switch of the loop tail (J8.5), ported from docs/specs/loader.md §7.

#include "fight/mode_switch.h"

#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kBuffers = 0x1B213C0; // the buffer table, u32 per buffer id
constexpr u32 kBufferFlags = 0x312220; // u8 per buffer id: which releases keep it
constexpr u32 kNumBuffers = 0x9F;
constexpr u32 kAreas = 0x1B3D6C0; // the allocator areas, 12 bytes each: end, start, cursor
constexpr u32 kMode = 0x357D38;
constexpr u32 kGameKind = 0x2A8BF8;
constexpr u32 kFrontBase = 0x77C0C0; // where every mode's buffers start
constexpr u32 kCamera = 0x2DFBB8; // the film object the switch resets, and its two parts
constexpr u32 kCameraFilm = 0x2DFCB4;
constexpr u32 kCameraTrack = 0x2DFCDC;

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

void set_buffer(std::span<u8> ram, u32 id, u32 at) { wr32(ram, kBuffers + 4 * id, at); }

// The modes that own the fighters' memory: the fight and the two screens before it.
bool fight_memory(std::span<const u8> ram) {
    const s32 mode = s32(rd32(ram, kMode));
    return mode == 4 || mode == 6 || mode == 7;
}

// The end goes out through memory, the start is the result.
u32 area(std::span<u8> ram, u32 out, u32 start, u32 end) {
    wr32(ram, out, end);
    return start;
}

// An area re-read by its routine, stored, and its cursor put at the end (0x213E08).
void store_area(const Out& out, u32 id, u32 start, u32 sp) {
    out(0x213F60, {id, start, rd32(out.ram, sp)});
    out(0x213E08, {id});
}

} // namespace

// ---- allocator areas ----------------------------------------------------------------------------------

void area_set(std::span<u8> ram, u32 id, u32 start, u32 end) {
    wr32(ram, kAreas + 12 * id, end);
    wr32(ram, kAreas + 12 * id + 4, start);
}

u32 area_fighter(std::span<u8> ram, u32 out, u32 i, u32 kind) {
    if (!fight_memory(ram))
        return area(ram, out, 0, 0);
    u32 start = 0;
    if (kind == 7 || kind == 9)
        start = i * 0x145780 + 0x881800;
    else if (kind <= 10)
        start = i * 0x1CD9C0 + 0x909A40;
    return area(ram, out, start, start + 0x40000);
}

u32 area_partner(std::span<u8> ram, u32 out, u32 kind) {
    if (!fight_memory(ram) || kind != 7)
        return area(ram, out, 0, 0);
    return area(ram, out, 0xA93380, 0xAA004C);
}

u32 area_stage(std::span<u8> ram, u32 out, u32 kind) {
    u32 start = 0;
    if (s32(rd32(ram, kMode)) == 0xB)
        start = 0xFFF7C0;
    else if (!fight_memory(ram))
        return area(ram, out, 0, 0);
    else if (kind == 7)
        start = 0xF89B80;
    else if (kind == 9)
        start = 0xE84B00;
    else if (kind <= 10)
        start = 0xFFF7C0;
    return area(ram, out, start, start + 0x2DCAE0);
}

u32 area_3(std::span<u8> ram, u32 out, u32 kind) {
    u32 start = 0;
    if (s32(rd32(ram, kMode)) == 0xD)
        start = 0x119DB40;
    else if (fight_memory(ram) && kind == 2)
        start = 0xEB4C40;
    else
        return area(ram, out, 0, 0);
    return area(ram, out, start, start + 0x100000);
}

u32 area_5(std::span<u8> ram, u32 out) {
    if (s32(rd32(ram, kMode)) != 0xD)
        return area(ram, out, 0, 0);
    return area(ram, out, 0xDC0340, 0xE00340);
}

// ---- release --------------------------------------------------------------------------------------------

void buffers_clear(std::span<u8> ram, u32 keep) {
    for (u32 id = 0; id < kNumBuffers; id++)
        if ((ram[kBufferFlags + id] & (keep | 1)) == 0)
            set_buffer(ram, id, 0);
}

void flag_fighter_slots(std::span<u8> ram, StepCall call, u32 i) {
    const Out out{ram, call};
    out(0x202060, {0x311898, 13 * i});
    out(0x215568, {i});
    out(0x202620, {i});
}

void flag_partner_slots(std::span<u8> ram, StepCall call) { Out{ram, call}(0x202060, {0x3118D8, 0}); }

void flag_stage_slots(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 list : {0x311900u, 0x311910u, 0x3569B0u, 0x311948u, 0x3569B8u})
        out(0x202060, {list, 0});
    out(0x215548);
    out(0x215558);
    out(0x202940);
}

void flag_fighter_extras(std::span<u8> ram, StepCall call) {
    for (u32 i = 0; i < 2; i++)
        Out{ram, call}(0x202060, {0x3118C0, 13 * i});
}

void release_fighters(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 kind = rd32(ram, kGameKind);
    for (u32 i = 0; i < 2; i++) {
        out(0x2024A0, {i});
        store_area(out, i, out(0x204388, {sp, i, kind}), sp);
    }
}

void release_partners(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 kind = rd32(ram, kGameKind);
    out(0x202400);
    store_area(out, 4, out(0x204480, {sp, kind}), sp);
}

void release_slot_6e(std::span<u8> ram, StepCall call) { Out{ram, call}(0x215528, {0x6E}); }

void release_stage(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    const u32 kind = rd32(ram, kGameKind);
    out(0x2028B8);
    store_area(out, 2, out(0x204510, {sp, kind}), sp);
}

void release_area3(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    store_area(out, 3, out(0x2045F0, {sp, rd32(ram, kGameKind)}), sp);
}

void release_area5(std::span<u8> ram, StepCall call, u32 sp) {
    const Out out{ram, call};
    store_area(out, 5, out(0x204698, {sp}), sp);
}

void release_front(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x2046F0, {0});
    for (u32 step : {0x204738u, 0x2047A8u, 0x204818u, 0x2047F8u, 0x204868u, 0x2048A8u})
        out(step);
}

void release_keep_fighters(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x2046F0, {2});
    for (u32 step : {0x204818u, 0x2047F8u, 0x204868u, 0x2048A8u})
        out(step);
}

// ---- the buffer table -------------------------------------------------------------------------------

void buffers_front(std::span<u8> ram, u32 base) {
    struct Entry {
        u32 id, off;
    };
    // The front end's layouts and lists, the block after them (0x13-0x15, 0x98) and the last one (0x71-0x73).
    constexpr Entry kFront[] = {
        {0x4C, 0x47E2C0}, {0x4D, 0x4F2340}, {0x4E, 0x4FD640}, {0x4F, 0x513100}, {0x50, 0x51F140}, {0x51, 0x53E840},
        {0x52, 0x545B00}, {0x53, 0x54F900}, {0x54, 0x5DD980}, {0x74, 0},        {0x75, 0x47E100}, {0x76, 0x47E180},
        {0x77, 0x5100},   {0x78, 0x366100},
    };
    for (const Entry& e : kFront)
        set_buffer(ram, e.id, base + e.off);
    const u32 fonts = base + 0x60A700;
    set_buffer(ram, 0x98, fonts);
    const u32 sound = fonts + 0x79B80;
    set_buffer(ram, 0x13, sound);
    set_buffer(ram, 0x14, sound + 0x200000);
    set_buffer(ram, 0x15, sound + 0x39C000);
    const u32 last = base + 0x132E640;
    set_buffer(ram, 0x71, last);
    set_buffer(ram, 0x72, last + 0x74040);
    set_buffer(ram, 0x73, last + 0x744C0);
}

void buffers_front_enter(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x204D08, {kFrontBase});
    out(0x202B28);
}

void buffers_select(std::span<u8> ram, u32 base) {
    // Buffers 0x79-0x8B, in order.
    constexpr u32 kSelect[] = {0,        0x459B00, 0x45AC00, 0x45AE80, 0x45B100, 0x41000,  0x459D00,
                               0x45D900, 0x50000,  0x45A000, 0x45DB80, 0x256800, 0x45A380, 0x45E080,
                               0x270100, 0x45A700, 0x45FE80, 0x348300, 0x430700};
    u32 id = 0x79;
    for (u32 off : kSelect)
        set_buffer(ram, id++, base + off);
}

void buffers_select_enter(std::span<u8> ram) {
    const u32 kind = rd32(ram, kGameKind);
    if (kind > 10)
        return;
    // Two fighters, each a block with its last 0x40 bytes a buffer of their own, then the select's.
    const bool small = kind == 7 || kind == 9;
    const u32 size = small ? 0x145780 : 0x1CD9C0;
    for (u32 i = 0; i < 2; i++) {
        const u32 at = kFrontBase + i * size;
        set_buffer(ram, 0x18 + i, at);
        set_buffer(ram, 0x30 + i, at + size - 0x40);
    }
    buffers_select(ram, kFrontBase + (kind == 7 ? 0x325740 : 2 * size));
}

// ---- what a switch resets ------------------------------------------------------------------------------

namespace {

// Both 8-byte marks (an empty frame and its routine) of a film (+0x18, +0x20) or a film object.
void copy_mark_twice(std::span<u8> ram, u32 to, u32 from) {
    const u32 lo = rd32(ram, from), hi = rd32(ram, from + 4);
    for (u32 k = 0; k < 2; k++) {
        wr32(ram, to + 8 * k, lo);
        wr32(ram, to + 8 * k + 4, hi);
    }
}

} // namespace

void film_track_set(std::span<u8> ram, u32 track, u32 start, u32 size) {
    const u32 at = (start + 15) & ~15u;
    wr32(ram, track + 0x44, at);
    wr32(ram, track + 0x48, at);
    wr32(ram, track + 0x4C, size - (at - start));
}

void film_track_clear(std::span<u8> ram, u32 track) {
    for (u32 k = 0; k < 16; k++)
        wr32(ram, track + 4 + 4 * k, 0);
    wr32(ram, track + 0x48, rd32(ram, track + 0x44));
}

void film_track_rewind(std::span<u8> ram, u32 track) {
    film_track_clear(ram, track);
    wr32(ram, track, 0);
}

void film_track_init(std::span<u8> ram, StepCall call, u32 track, u32 start, u32 size) {
    const Out out{ram, call};
    out(0x268D30, {track, start, size});
    out(0x268D08, {track});
}

void film_clear_marks(std::span<u8> ram, u32 film) { copy_mark_twice(ram, film + 0x18, 0x3575A8); }
void film_object_clear_marks(std::span<u8> ram, u32 obj) { copy_mark_twice(ram, obj + 0x174, 0x3575C0); }

void film_init(std::span<u8> ram, StepCall call, u32 film, u32 tracks, s32 n, u32 start, s32 size) {
    const Out out{ram, call};
    wr32(ram, film + 8, tracks);
    wr32(ram, film + 0xC, 0);
    wr32(ram, film, u32(n));
    if (n > 0) {
        const u32 each = u32(size / n);
        s32 i = 0;
        do {
            out(0x2674B0, {rd32(ram, film + 8) + 0x50 * u32(i), start, each});
            start += each;
            i++;
        } while (i < s32(rd32(ram, film)));
    }
    out(0x268C80, {film});
}

void film_stop_enter(std::span<u8> ram, StepCall call, u32 mode, u32 obj) {
    const u32 film = rd32(ram, obj);
    wr32(ram, mode, film);
    wr32(ram, mode + 0xC, 1);
    wr32(ram, mode + 0x10, 1);
    wr32(ram, mode + 0x14, 0x3F800000);
    wr32(ram, mode + 0x18, 0);
    wr32(ram, mode + 0x1C, 0x3F800000);
    wr32(ram, mode + 0x20, 1);
    wr32(ram, mode + 0x24, 0);
    film_clear_marks(ram, film);
    Out{ram, call}(0x268C20, {obj});
}

void film_object_stop(std::span<u8> ram, StepCall call, u32 obj) {
    const Out out{ram, call};
    const u32 mode = obj + 8;
    wr32(ram, obj + 4, mode);
    const u32 table = rd32(ram, mode + 0x28); // the mode's virtual table; its entry 1 enters the mode
    out(rd32(ram, table + 0xC), {mode + u32(s32(s16(rd16(ram, table + 8)))), obj});
    film_clear_marks(ram, rd32(ram, obj));
    out(0x268C20, {obj});
}

void film_object_init(std::span<u8> ram, StepCall call, u32 obj, u32 film) {
    wr32(ram, obj, film);
    wr32(ram, obj + 0xF8, 0);
    Out{ram, call}(0x2686A0, {obj});
}

void picture_memory_layout(std::span<u8> ram, StepCall call, u32 layout) {
    const Out out{ram, call};
    constexpr u32 kLayouts[] = {0x2143A0, 0x214428, 0x214460, 0x2144C8, 0x214508};
    out(0x214290);
    if (layout < 5)
        out(kLayouts[layout]);
    out(0x1EF298);
    const u32 at = out(0x2142D0, {0xC});
    if (at != 0xFFFFFFFF)
        out(0x1DC508, {at, 0x100});
    out(0x257158);
}

void picture_memory_by_mode(std::span<u8> ram, StepCall call, u32 mode) {
    const Out out{ram, call};
    switch (mode) {
    case 1:
    case 2:
    case 5:
    case 10:
        out(0x214548, {1});
        break;
    case 4:
    case 6:
    case 7:
    case 9:
        out(0x214548, {0});
        break;
    case 0xD:
        out(0x214548, {4});
        break;
    default:
        break;
    }
}

// ---- the switch -------------------------------------------------------------------------------------------

void mode_resources(std::span<u8> ram, StepCall call, u32 now, u32 before) {
    const Out out{ram, call};
    switch (now) {
    case 1:
    case 2:
    case 3:
    case 5:
        out(0x2048E0);
        out(0x2050C0);
        break;
    case 6:
        out(before == 4 ? 0x204930 : 0x2048E0);
        out(0x205390);
        break;
    case 4:
    case 9: out(0x205540, {before}); break;
    case 7: out(0x205630, {before}); break;
    case 8: out(0x205688, {now, before}); break;
    case 0xB: out(0x2056F0, {before}); break;
    case 0xD: out(0x205788, {before}); break;
    default: break;
    }
}

void fight_resources(std::span<u8> ram, StepCall call, u32 before) {
    const Out out{ram, call};
    out(0x1F0340);
    out(0x1FE5B8);
    out(0x202060, {0x3569C0, 0});
    if (before == 4 || before == 7) // everything is in place
        return;
    out(before == 6 || before == 8 ? 0x204930 : 0x2048E0);
    out(0x205320, {before != 8});
}

void quick_select_resources(std::span<u8> ram, StepCall call, u32 before) {
    const Out out{ram, call};
    if (before == 4)
        return;
    out(0x2048E0);
    out(0x205320, {before != 8});
}

void movie_resources(std::span<u8> ram, StepCall call, u32 before) {
    const Out out{ram, call};
    if (before == 4)
        out(0x204930);
    else if (before != 1 && before != 2 && before != 5 && before != 0xD)
        out(0x2048E0);
    out(0x205408, {before});
}

void movie_buffers(std::span<u8> ram, StepCall call, u32 before) {
    Out{ram, call}(0x2028B8);
    if (before == 4) {
        set_buffer(ram, 0x95, 0xB17440);
        set_buffer(ram, 0x96, 0x1137440);
    } else if (before == 5 || before == 0xD) {
        set_buffer(ram, 0x95, 0x129DB40);
        set_buffer(ram, 0x96, 0x18BDB40);
    }
}

void ranking_resources(std::span<u8> ram, StepCall call, u32 before) {
    const Out out{ram, call};
    const u32 kind = rd32(ram, kGameKind);
    const bool keeps = before == 9 || before == 0xC || (before == 4 && !(kind >= 7 && kind <= 9));
    out(keeps ? 0x204970 : 0x2048E0);
    out(0x205498);
}

void ranking_buffers(std::span<u8> ram, u32 base) {
    constexpr u32 kIds[12][2] = {{0x8C, 0},       {0x8D, 0x54C00}, {0x8E, 0x55400}, {0x8F, 0x55680},
                                 {0x90, 0x56940}, {0x91, 0x59140}, {0x84, 0x32900}, {0x85, 0x54D80},
                                 {0x86, 0x55A40}, {0x46, 0x4C200}, {0x48, 0x55100}, {0x4A, 0x561C0}};
    for (const auto& [id, at] : kIds)
        set_buffer(ram, id, base + at);
}

void theater_resources(std::span<u8> ram, StepCall call, u32 before) {
    const Out out{ram, call};
    if (before == 4) {
        out(0x2048E0);
        out(0x2050C0);
    } else if (before == 1 || before == 2 || before == 8) {
        out(0x204868);
        out(0x2048A8);
        out(0x204AB8, {0xD867C0});
    }
}

void fight_buffers(std::span<u8> ram, StepCall call, u32 fighters) {
    if (const u32 kind = rd32(ram, kGameKind); kind <= 10)
        Out{ram, call}(kind == 7 ? 0x2051A0 : kind == 9 ? 0x205268 : 0x2050E8, {fighters});
}

namespace {

void fighters_ready(const Out& out, u32 fighters) {
    if (fighters == 0)
        return;
    out(0x20B028);
    out(0x20B668);
    out(0x19AC20);
}

} // namespace

void fight_buffers_common(std::span<u8> ram, StepCall call, u32 fighters) {
    const Out out{ram, call};
    out(0x206000, {0xB17440});
    out(0x204A88, {0xB17440});
    for (u32 i = 0; i < 2; i++)
        out(0x206048, {i, kFrontBase + 0x1CD9C0 * i});
    out(0x204A58, {0x1AAA700});
    fighters_ready(out, fighters);
}

void fight_buffers_practice(std::span<u8> ram, StepCall call, u32 fighters) {
    const Out out{ram, call};
    out(0x206000, {0xAA1800});
    for (u32 i = 0; i < 2; i++)
        out(0x206080, {i, kFrontBase + 0x145780 * i});
    out(0x2060B8, {0xA06FC0});
    out(0x2060F8, {0xAA00C0});
    out(0x206108, {0xAA1500});
    out(0x204A58, {0x1A34AC0});
    fighters_ready(out, fighters);
}

void fight_buffers_force(std::span<u8> ram, StepCall call, u32 fighters) {
    const Out out{ram, call};
    set_buffer(ram, 0x97, 0x1473E40);
    out(0x206110, {0xA06FC0});
    for (u32 i = 0; i < 2; i++)
        out(0x206080, {i, kFrontBase + 0x145780 * i});
    out(0x204A58, {0x1A52B40});
    fighters_ready(out, fighters);
}

void replay_buffers(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 poses = out(0x205CE8, {0x71});
    wr32(ram, 0x3577BC, poses);
    const u32 records = out(0x205CE8, {0x72});
    wr32(ram, 0x3577C0, records);
    const u32 rest = out(0x205CE8, {0x73});
    wr32(ram, 0x3577C4, rest);
    for (u32 i = 0; i < 10; i++) { // ten records of 0x70 bytes, each for both fighters
        const u32 r = records + 0x70 * i;
        for (u32 p = 0; p < 2; p++)
            wr32(ram, r + 0x54 + 0x10 * p, poses + 0xB9A0 * i + 0x5CD0 * p);
        wr32(ram, r + 0x6C, rest + 0x400 * i);
    }
    for (u32 p = 0; p < 2; p++)
        wr32(ram, rd32(ram, 0x2A9420 + 4 * p) + 0xD80, records + 0x48 + 0x10 * p);
}

void request_mode(std::span<u8> ram, StepCall call, u32 mode) {
    const Out out{ram, call};
    out(0x1DDDE8);
    out(0x22A980, {0});
    out(0x197888, {mode, 0});
}

void mode_switch(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 pending = rd32(ram, kMode + 4);
    if (pending != 0xE) {
        const u32 before = rd32(ram, kMode);
        wr32(ram, kMode + 4, 0xE);
        wr32(ram, kMode + 8, before);
        wr32(ram, kMode, pending);
        out(0x205B48, {pending, before});
        if (rd32(ram, kGameKind) == 9 && rd32(ram, kMode) == 4)
            out(0x25DB70);
        out(0x2674B0, {kCameraTrack, 0, 0});
        out(0x267690, {kCameraFilm, kCameraTrack, 1, 0, 0});
        out(0x268400, {kCamera, kCameraFilm});
        out(0x24F078);
        out(0x1EFCE8);
        out(0x214610, {rd32(ram, kMode)});
        out(0x233548);
    }
    const u32 sub = rd32(ram, kMode + 0x10);
    if (sub != 0x1F) {
        const u32 current = rd32(ram, kMode + 0xC);
        wr32(ram, kMode + 0x10, 0x1F);
        wr32(ram, kMode + 0x14, current);
        wr32(ram, kMode + 0xC, sub);
        // Subs 16 and 17 of the fight keep the film object as it is.
        const bool keeps = sub - 0x10 < 2 && out(0x1978A0) == 4;
        if (!keeps)
            out(0x2686A0, {kCamera});
    }
    wr32(ram, kMode + 0x54, rd32(ram, kMode + 0x58));
}

} // namespace t4r::fight
