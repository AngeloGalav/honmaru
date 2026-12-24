#include "fight/loader.h"

#include <initializer_list>
#include <utility>
#include <cstring>
#include <vector>

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "fight/frame.h"
#include "fight/rig_load.h"

namespace t4r::fight {

namespace {

constexpr u32 kSlots = 0x2C1148;  // 120 slots of 0x54 bytes (loader.md §2.1)
constexpr u32 kSlotSize = 0x54;
constexpr u32 kSelf = 0x79;       // +0x24 / +0x28: "no parent" (the slot owns its buffer)
constexpr u32 kIndex = 0x313380;  // DATA.BIN index by row (= record + 1), 16 bytes each
constexpr u32 kResolver = 0x309760; // 71 rows {a, read type, type, self}
constexpr u32 kKindBlock = 0x39B248; // s32 per kind: the block of the parent's record, or -1
constexpr u32 kReqs = 0x1CC8800;  // 48 read requests of 0x28 bytes
constexpr u32 kQueue = 0x1CC8F80; // 48 request pointers, in issue order
constexpr u32 kReqCount = 0x1CC9040;
constexpr u32 kBusy = 0x1CC904C;  // a sector read is in flight
constexpr u32 kEnd = 0x7B;        // slot lists end with 0x7B

u32 slot_at(u32 slot) { return kSlots + kSlotSize * slot; }

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), nullptr, 0);
    }
};

// The index fields of a row.
u32 index_lba(std::span<const u8> ram, u32 row) { return rd32(ram, kIndex + 16 * row); }
s32 index_size(std::span<const u8> ram, u32 row) { return s32(rd32(ram, kIndex + 16 * row + 4)); }
u32 index_check(std::span<const u8> ram, u32 row) { return rd32(ram, kIndex + 16 * row + 8); }
s16 index_key(std::span<const u8> ram, u32 row) { return s16(rd16(ram, kIndex + 16 * row + 0xE)); }

// Insertion sort of (u32 slot, u32 key) pairs by key, unsigned; ascending when `ascending` (0x22B5D0).
template <class Get, class Swap>
void insertion_sort(s32 n, bool ascending, Get key, Swap swap) {
    for (s32 i = 0; i < n - 1; i++)
        for (s32 j = i + 1; j > 0; j--) {
            const u32 prev = key(j - 1), next = key(j);
            if (!(ascending ? next < prev : prev < next))
                break;
            swap(j - 1, j);
        }
}

} // namespace

// ---- §2: the slot layer -------------------------------------------------------------------------

void res_slot_reset(std::span<u8> ram, u32 S) {
    wr32(ram, S + 0x20, 4);
    wr32(ram, S + 0x10, 0xFFFFFFFF);
    wr32(ram, S + 0x3C, 0);
    wr32(ram, S + 0x18, 0);
    wr32(ram, S + 0x2C, 0);
    wr32(ram, S + 0x30, 0);
    wr32(ram, S + 0x1C, 4);
}

void res_mark_empty(std::span<u8> ram, u32 a, u32 b) {
    const u32 S = slot_at(a + b);
    wr32(ram, S + 0x18, 0);
    wr32(ram, S + 0x1C, 4);
}

void res_cancel(std::span<u8> ram, StepCall call, u32 slot) {
    const Out out{ram, call};
    const u32 S = slot_at(slot);
    const u32 st = rd32(ram, S + 0x20);
    if (st == 1 && rd32(ram, S + 0x24) == kSelf) { // its read is queued or running: cancel it
        out(0x214BA8, {rd32(ram, S + 0x38)});
        wr32(ram, S + 0x48, st);
        return;
    }
    out(0x2019A0, {S});
    if (rd32(ram, S + 0x4C) != 0) { // a request was waiting on the cancel: make it again
        wr32(ram, S + 0x20, 4);
        wr32(ram, S + 0x18, 1);
        wr32(ram, S + 0x4C, 0);
        wr32(ram, S + 0x1C, 0);
    }
}



void res_set_loaded(std::span<u8> ram, u32 slot) { wr32(ram, slot_at(slot) + 0x1C, 3); }

void res_request(std::span<u8> ram, u32 slot, u32 file, u32 id, u32 dest) {
    const u32 S = slot_at(slot);
    const u32 link = rd32(ram, S + 0x24);
    wr32(ram, S + 0x18, 1);
    wr32(ram, S + 0x0C, file);
    wr32(ram, S + 0x14, id);
    wr32(ram, S + 0x1C, 0);
    wr32(ram, S + 0x34, link == kSelf ? dest : rd32(ram, slot_at(link) + 0x34));
    wr32(ram, S + 0x2C, 0);
}



u32 res_place_back(std::span<u8> ram, u32 table, u32 owner) {
    const u32 wanted = table + 0x14;
    const s32 place = s32(rd32(ram, wanted + 4 * owner));
    if (place < 0)
        return 0;
    const u32 at = table + 4 * u32(place);
    const bool voices = table == 0x1B33AE0;
    wr32(ram, at + 4, voices ? 0x18 : ~0u);
    wr32(ram, at + 0xC, voices ? ~0u : 0);
    wr32(ram, wanted + 4 * u32(place), ~0u);
    if (voices)
        wr32(ram, at + 0x1C, ~0u);
    return 1;
}

void res_release_slot(std::span<u8> ram, StepCall call, u32 slot, u32 S) {
    const Out out{ram, call};
    if (out(0x201B68, {slot}) != 0)
        return;
    const s16 kind = s16(rd16(ram, S + 2));
    const u32 owner = u32(s32(s16(rd16(ram, slot_at(slot) + 6))));
    u32 r = 1;
    if (kind == 0x1A)
        r = out(0x20B110, {owner});
    else if (kind == 0x19)
        r = out(0x20B0C0, {owner});
    else if (kind == 0x1C || kind == 0x1D)
        r = out(0x20B6D0, {owner});
    if (r == 1) {
        out(0x2019F8, {slot});
        wr32(ram, S + 0x4C, 0);
        wr32(ram, S + 0x1C, 4);
        wr32(ram, S + 0x18, 0);
        wr32(ram, S + 0x20, 0);
    }
}

void res_release(std::span<u8> ram, StepCall call, u32 slot, u32 S) {
    const Out out{ram, call};
    if (out(0x201A88, {slot}) == 0)
        out(0x201BE8, {slot, S});
    else
        out(0x2019C8, {slot, 0});
}

void res_release_all(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 i = 0; i < 120; i++)
        out(0x201BE8, {i, slot_at(i)});
}

u32 res_deps_ready(std::span<u8> ram, StepCall call, u32 S) {
    const Out out{ram, call};
    u32 at = rd32(ram, S + 0x40);
    for (s32 i = 0; i < s32(rd32(ram, S + 0x44)); i++, at += 2) {
        const u32 id = u32(s32(s16(rd16(ram, at))));
        if (out(0x201A88, {id}) == 0 || out(0x2154F0, {id}) != 0)
            return 0;
    }
    return 1;
}


u32 res_deps_loaded(std::span<const u8> ram, u32 S) {
    u32 at = rd32(ram, S + 0x40);
    for (s32 i = 0; i < s32(rd32(ram, S + 0x44)); i++, at += 2)
        if (slot_1c_eq3(ram, u32(s32(s16(rd16(ram, at))))) == 0)
            return 0;
    return 1;
}


u32 res_list_loaded(std::span<const u8> ram, u32 list, u32 base) {
    for (u32 id; (id = rd32(ram, list)) != kEnd; list += 4)
        if (slot_1c_eq3(ram, id + base) == 0)
            return 0;
    return 1;
}

void res_list_release(std::span<u8> ram, StepCall call, u32 list, u32 base) {
    const Out out{ram, call};
    for (u32 id; (id = rd32(ram, list)) != kEnd;) {
        list += 4;
        out(0x201CF8, {id + base, slot_at(id + base)});
    }
}

void res_list_mark_empty(std::span<u8> ram, u32 list, u32 b) {
    for (u32 id; (id = rd32(ram, list)) != kEnd; list += 4)
        res_mark_empty(ram, id, b);
}

void res_list_call_215528(std::span<u8> ram, StepCall call, u32 list, u32 base) {
    const Out out{ram, call};
    for (u32 id; (id = rd32(ram, list)) != kEnd;) {
        list += 4;
        out(0x215528, {id + base});
    }
}

u32 res_list_settled(std::span<const u8> ram, u32 list, u32 base) {
    for (u32 id; (id = rd32(ram, list)) != kEnd; list += 4)
        if (slot_48_zero_1c_in_3_4(ram, id + base) == 0)
            return 0;
    return 1;
}

void res_list_request(std::span<u8> ram, StepCall call, u32 list, u32 base, u32 file, u32 id) {
    const Out out{ram, call};
    for (u32 k; (k = rd32(ram, list)) != kEnd;) {
        const u32 slot = k + base;
        u32 dest = 0;
        if (rd32(ram, slot_at(slot) + 0x24) == kSelf)
            dest = out(0x205CE8, {u32(s32(s16(rd16(ram, slot_at(slot) + 4))))});
        out(0x201AD0, {slot, file, id, dest});
        list += 4;
    }
}

void res_init(std::span<u8> ram) {
    for (u32 i = 0; i < 120; i++) {
        const u32 S = slot_at(i);
        res_slot_reset(ram, S);
        wr32(ram, S + 0x48, 0);
        wr32(ram, S + 0x40, 0);
        wr32(ram, S + 0x44, 0);
    }
    // The dependency lists: 120 runs of s16 slot ids at 0x311612, each ended by -1 (one u16 before each run).
    u32 at = 0x311610;
    for (u32 i = 0; i < 120; i++) {
        const u32 list = at + 2;
        u32 n = 0;
        at = list;
        while (s16(rd16(ram, at)) != -1) {
            at += 2;
            n++;
        }
        at += 2; // past the -1
        const u32 S = slot_at(i);
        wr32(ram, S + 0x44, n);
        wr32(ram, S + 0x40, list);
    }
    for (u32 i = 0; i < 120; i++) {
        wr32(ram, slot_at(i) + 0x24, kSelf);
        wr32(ram, slot_at(i) + 0x28, kSelf);
    }
    for (u32 k = 0; k < 71; k++)
        wr32(ram, kKindBlock + 4 * k, 0xFFFFFFFF);
    // The fighter kinds' blocks inside the stage / character records (loader.md §2.3).
    static constexpr std::pair<u32, u32> kBlocks1[] = {{0x0D, 0xE}, {0, 8}, {1, 9}, {2, 3}, {3, 10}, {4, 7}, {6, 2},
                                                       {7, 1}, {14, 6}, {15, 4}, {16, 5}, {17, 0xB}, {11, 0xC},
                                                       {12, 0xD}};
    for (auto [k, v] : kBlocks1)
        wr32(ram, kKindBlock + 4 * k, v);
    wr32(ram, slot_at(0) + 0x24, kSelf);
    wr32(ram, kKindBlock + 4 * 8, 0);
    wr32(ram, slot_at(0) + 0x28, 0);
    for (u32 i = 1; i < 15; i++) { // slots 1..14 read through slot 0 (the stage)
        wr32(ram, slot_at(i) + 0x24, 0);
        wr32(ram, slot_at(i) + 0x28, 0);
    }
    for (u32 p = 0; p < 2; p++) { // per player: slot 20 + 13p owns 21..28 + 13p
        const u32 owner = 0x14 + 13 * p;
        wr32(ram, slot_at(owner) + 0x24, kSelf);
        wr32(ram, slot_at(owner) + 0x28, owner);
        for (u32 k = 0x15; k < 0x1D; k++) {
            wr32(ram, slot_at(13 * p + k) + 0x24, owner);
            wr32(ram, slot_at(13 * p + k) + 0x28, owner);
        }
    }
    static constexpr std::pair<u32, u32> kBlocks2[] = {{0x12, 3}, {0x1B, 0x10}, {0x1E, 6}, {0x18, 9}, {0x15, 0xC},
                                                       {0x14, 0xD}, {0x17, 0xE}, {0x16, 0xF}};
    for (auto [k, v] : kBlocks2)
        wr32(ram, kKindBlock + 4 * k, v);
    wr32(ram, slot_at(0x2E) + 0x24, kSelf); // the third character set: slot 46 owns 47..54
    wr32(ram, slot_at(0x2E) + 0x28, 0x2E);
    wr32(ram, kKindBlock + 4 * 0x13, 0);
    for (u32 i = 0x2F; i < 0x37; i++) {
        wr32(ram, slot_at(i) + 0x24, 0x2E);
        wr32(ram, slot_at(i) + 0x28, 0x2E);
    }
}

// ---- §3: the servicer ---------------------------------------------------------------------------

u32 res_record_row(std::span<const u8> ram, u32 file_u, u32 kind_u) {
    s32 file = s32(file_u);
    const s32 kind = s32(kind_u);
    if (kind == 5) { // three title movies with fixed rows
        if (file == 100)
            return 0x72;
        if (file == 0x65)
            return 0x73;
        if (file == 0x67)
            return 0x74;
    }
    const u32 row = kResolver + 16 * u32(kind);
    s32 base = 0, a = 0, stride = 0;
    const u32 game_kind = rd32(ram, 0x2A8BF8);
    switch (rd32(ram, row + 8)) {
    case 0:
        return u32(s32(rd32(ram, row)) + file);
    case 1:
        return u32(0x3E0 + s32(rd32(ram, row)) + 4 * file);
    case 2:
        if (game_kind == 9 && (kind == 0x19 || kind == 0x1A)) { // Tekken Force's own fighter sets
            a = kind == 0x19 ? 0 : 1;
            if (file == 0x1F)
                file = 0x12;
            else if (file == 0x22)
                file = 0x13;
            else
                file = file / 4; // the compiler's signed divide
            return u32(0x118 + a + 2 * file);
        }
        if ((game_kind == 7 || game_kind == 9) && kind == 0x13)
            return u32(0x140 + 2 + 6 * file);
        return u32(0x140 + s32(rd32(ram, row)) + 6 * file);
    case 3:
        return u32(0x77 + s32(rd32(ram, row)) + 3 * file);
    case 4:
        base = 0x456;
        break;
    case 5:
        base = 0x44E;
        break;
    case 6:
        base = 0x44C;
        break;
    default:
        return u32(0 + 0 + 0 * file);
    }
    stride = 1;
    a = s32(rd32(ram, row));
    return u32(base + a + stride * file);
}

u32 res_issue(std::span<u8> ram, u32 dest, u32 file, u32 kind) {
    const u32 row = dispatch(ram, 0x196F98, std::initializer_list<u32>{file, kind}.begin(), 2).v0;
    const u32 cap = dispatch(ram, 0x205C10, &kind, 1).v0;
    const u32 a[5] = {row, dest, cap, 0, rd32(ram, kResolver + 16 * kind + 4)}; // the read type, in t0 (= a4)
    return u32(dispatch(ram, 0x214A70, a, 5).v0);
}

u32 res_read_cap(std::span<u8> ram, StepCall call, u32 kind) {
    const Out out{ram, call};
    const u32 mode = out(0x1978A0);
    const u32 game_kind = rd32(ram, 0x2A8BF8);
    u32 table = 0;
    if (mode == 1 || mode == 2 || mode == 3 || mode == 5 || mode == 0xD)
        table = 0x312018;
    else if (mode == 4 && game_kind == 7)
        table = 0x311DD8;
    else if (mode == 4 && game_kind == 9)
        table = 0x311EF8;
    if (table == 0)
        table = 0x311CB8;
    return rd32(ram, table + 4 * kind);
}


void res_loaded_hook(std::span<u8> ram, StepCall call, u32 S, u32 sp) {
    const s16 kind = s16(rd16(ram, S + 2));
    const Out out{ram, call};
    const u32 count_at = sp; // the original keeps the count at 0(sp)
    wr32(ram, count_at, rd32(ram, S + 0x3C));
    u32 data = 0;
    if (s32(rd32(ram, count_at)) > 0)
        data = out(0x202CE8, {count_at, S});
    if (rd32(ram, count_at) == 0 && (kind == 0x1C || kind == 0x1D))
        wr32(ram, count_at, 1);
    if (rd32(ram, S + 0x24) != kSelf)
        out(0x205CD0, {u32(s32(s16(rd16(ram, S + 4)))), data});
    const u32 b9 = u32(s32(s8(ram[S + 9]))), b10 = u32(s32(s8(ram[S + 10])));
    const u32 ukind = rd16(ram, S + 2);
    const u32 id = rd32(ram, S + 0x14), dest = rd32(ram, S + 0x34);
    if (s32(rd32(ram, count_at)) < 1) { // nothing read: the kinds that still need telling
        switch (ukind) {
        case 1:
            out(0x20A228, {0, b10, ukind});
            break;
        case 2:
            out(0x215580, {0});
            out(0x20A228, {0, b10, ukind});
            break;
        case 0x26:
            if (out(0x1DC3A8, {0}) == 0) {
                const u32 r = out(0x2142D0, {0xC});
                if (r != 0xFFFFFFFF)
                    out(0x1DC508, {r, 0x100});
            } else {
                out(0x215510, {0x3F, 1});
            }
            break;
        case 0x27:
            out(0x2484D8, {b9, 0});
            break;
        case 0x28:
        case 0x3F:
        case 0x40:
        case 0x41:
            out(0x248298, {S, 0});
            break;
        case 0x3D:
            out(0x2495B8, {0});
            break;
        case 0x3E:
            out(0x249808, {0});
            break;
        case 0x46:
            out(0x1FECD0, {0});
            break;
        default:
            break;
        }
        return;
    }
    switch (ukind) {
    case 0:
        out(0x20F6B8, {data});
        break;
    case 1:
    case 2:
        out(0x20A228, {data, b10, ukind});
        break;
    case 3:
        out(0x214240, {data});
        break;
    case 4:
        wr32(ram, 0x39B230 + 4 * u32(s32(s8(ram[S + 8]))), 0);
        out(0x202208, {S});
        out(0x20E610, {data});
        wr32(ram, 0x3569AC, data);
        wr32(ram, 0x35796C, out(0x20E518, {data}));
        break;
    case 5:
        out(0x224E28, {2, id, dest});
        break;
    case 6:
        out(0x206B50, {data});
        break;
    case 7:
        out(0x2569C0, {data});
        break;
    case 8:
        out(0x256BE0, {data});
        break;
    case 0xC:
        out(0x25DAB0, {S, data});
        break;
    case 0xD:
        out(0x25DAD8, {S, data});
        break;
    case 0xE:
    case 0xF:
    case 0x10:
        out(0x20CB18, {data, b9, ukind});
        if (s8(ram[S + 9]) == 2) {
            out(0x209348);
            out(0x20CBE8);
            out(0x20AEC8);
        }
        break;
    case 0x11:
        out(0x2341A8, {data});
        break;
    case 0x1B:
        if (s16(rd16(ram, S + 6)) != 99)
            out(0x23A500, {rd32(ram, 0x2A9420 + 4 * u32(s32(s16(rd16(ram, S + 6))))), data});
        break;
    case 0x1C:
        out(0x224E28, {u32(s32(s16(rd16(ram, S + 6))) + 3), id, dest});
        if (out(0x20B730) != 0) {
            out(0x224E28, {4, rd32(ram, S + 0x14), rd32(ram, S + 0x34)});
            out(0x201EF0, {0x2C1F10});
        }
        break;
    case 0x1D:
        out(0x224EF8, {u32(s32(s16(rd16(ram, S + 6))) + 2), id, dest});
        if (out(0x20B730) != 0) {
            out(0x224EF8, {3, rd32(ram, S + 0x14), rd32(ram, S + 0x34)});
            out(0x201EF0, {0x2C1F64});
        }
        break;
    case 0x22:
        out(0x20D850, {data});
        break;
    case 0x23:
        out(0x224E28, {0, id, dest});
        out(0x224EF8, {0, 0, 0});
        break;
    case 0x25:
        out(0x214548, {0});
        out(0x23A3E0, {rd32(ram, S + 0x34)});
        break;
    case 0x26:
        if (out(0x1DC3A8, {data}) == 0) {
            const u32 r = out(0x2142D0, {0xC});
            if (r != 0xFFFFFFFF)
                out(0x1DC508, {r, 0x100});
        } else {
            out(0x215510, {0x3F, 1});
        }
        break;
    case 0x27:
        out(0x2484D8, {b9, data});
        break;
    case 0x28:
    case 0x3F:
    case 0x40:
    case 0x41:
        out(0x248298, {S, data});
        break;
    case 0x29:
        out(0x1EF128);
        break;
    case 0x30:
        out(0x1F7A70);
        break;
    case 0x3C:
        out(0x224EF8, {1, id, 1});
        break;
    case 0x3D:
        out(0x2495B8, {data});
        break;
    case 0x3E:
        out(0x249808, {data});
        break;
    case 0x44:
        out(0x213890, {data});
        break;
    case 0x46:
        out(0x1FECD0, {data});
        break;
    default:
        rig_file_loaded(ram, call, S, ukind, data); // the fighters' own
        break;
    }
}

void res_reloaded_hook(std::span<u8> ram, StepCall call, u32 S, u32 sp) {
    const Out out{ram, call};
    const u32 count_at = sp;
    wr32(ram, count_at, rd32(ram, S + 0x3C));
    if (s32(rd32(ram, count_at)) > 0) {
        out(0x202CE8, {count_at, S});
        if (s32(rd32(ram, count_at)) > 0) {
            const s16 kind = s16(rd16(ram, S + 2));
            if (u32(s32(kind)) >= 0x47)
                return;
            switch (kind) {
            case 0:
                out(0x20F7F0);
                break;
            case 1:
            case 2:
                out(0x20AB20, {u32(s32(s8(ram[S + 10])))});
                break;
            case 0xE:
            case 0xF:
            case 0x10: {
                out(0x20CAD0, {u32(s32(s8(ram[S + 9])))});
                if (s8(ram[S + 9]) == 2)
                    out(0x20CD78);
                break;
            }
            default:
                break;
            }
            return;
        }
    }
    if (s16(rd16(ram, S + 2)) == 2)
        out(0x215580, {0});
}

u32 pair_sort(std::span<u8> ram, u32 pairs, s32 n, u32 ascending) {
    if (n < 2)
        return 1;
    insertion_sort(
        n, ascending != 0, [&](s32 i) { return rd32(ram, pairs + 8 * u32(i) + 4); },
        [&](s32 i, s32 j) {
            const u32 a = pairs + 8 * u32(i), b = pairs + 8 * u32(j);
            const u32 a0 = rd32(ram, a), a1 = rd32(ram, a + 4);
            wr32(ram, a + 4, rd32(ram, b + 4));
            wr32(ram, a, rd32(ram, b));
            wr32(ram, b + 4, a1);
            wr32(ram, b, a0);
        });
    return 0;
}

void res_service(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    std::vector<std::pair<u32, u32>> queue; // (slot, row): the reads to issue, on the original's stack
    for (u32 u = 0; u < 120; u++) {
        const u32 S = slot_at(u);
        const u32 link = rd32(ram, S + 0x24);
        const bool self = link == kSelf;
        const u32 P = self ? S : slot_at(link);
        const s16 kind = s16(rd16(ram, S + 2));
        if (rd32(ram, S + 0x48) != 0) { // a cancel is pending: wait for its read to end
            const s32 r = s32(out(0x2152E0, {rd32(ram, S + 0x38)}));
            if (!(u32(r - 1) < 2 || r == -4))
                continue;
            out(0x214B50, {rd32(ram, S + 0x38)});
            wr32(ram, S + 0x38, 0);
            if (rd32(ram, S + 0x4C) == 0) {
                const u32 st = rd32(ram, S + 0x1C), req = rd32(ram, S + 0x18);
                out(0x2019A0, {S});
                if (st != 1) {
                    wr32(ram, S + 0x18, req);
                    wr32(ram, S + 0x1C, st);
                }
            } else {
                wr32(ram, S + 0x1C, 0);
                wr32(ram, S + 0x20, 4);
            }
            wr32(ram, S + 0x48, 0);
            continue;
        }
        if (rd32(ram, S + 0x18) == 0)
            continue;
        const u32 st = rd32(ram, S + 0x1C);
        bool finish = false;
        if (st == 1) {
            wr32(ram, S + 0x20, 1);
            if (self) {
                if (out(0x2152E0, {rd32(ram, S + 0x38)}) == 0)
                    continue;
                wr32(ram, S + 0x3C, out(0x215358, {rd32(ram, S + 0x38)}));
            } else {
                if (s32(rd32(ram, P + 0x1C)) < 2)
                    continue;
                wr32(ram, S + 0x3C, rd32(ram, P + 0x3C));
            }
            wr32(ram, S + 0x1C, 2);
            if (rd32(ram, S + 0x24) == kSelf) {
                wr32(ram, S + 0x50, out(0x2152E0, {rd32(ram, S + 0x38)}));
                out(0x214B50, {rd32(ram, S + 0x38)});
                if (s32(rd32(ram, S + 0x50)) == -4) { // the read failed its checksum: read again
                    wr32(ram, S + 0x20, 2);
                    wr32(ram, S + 0x1C, 0);
                    continue;
                }
            }
            wr32(ram, S + 0x20, 2);
            finish = true;
        } else if (st == 2) {
            wr32(ram, S + 0x20, 2);
            finish = true;
        } else if (st == 0) {
            if (rd32(ram, S + 0x20) == 3 && rd32(ram, S + 0x30) == rd32(ram, S + 0x34) &&
                rd32(ram, S + 0x10) == rd32(ram, S + 0x14) && kind != 0x1C && kind != 0x1D) {
                out(0x203978, {S}); // the same record is still in place: no read
                wr32(ram, S + 0x1C, 3);
                wr32(ram, S + 0x18, 0);
                continue;
            }
            wr32(ram, S + 0x4C, 0);
            if (rd32(ram, P + 0x20) == 1) { // the parent is reading: cancel and request again after
                wr32(ram, S + 0x4C, 1);
                out(0x2019F8, {u});
                continue;
            }
            wr32(ram, S + 0x20, 0);
            if (link == kSelf) {
                const u32 row = out(0x196F98, {rd32(ram, S + 0xC), u32(s32(kind)), u32(s32(s8(ram[S + 9])))});
                queue.emplace_back(u, row);
            }
            wr32(ram, S + 0x1C, 1);
            continue;
        }
        if (!finish)
            continue;
        if (out(0x201E68, {S, u}) == 0)
            continue;
        out(0x215510, {u, 0});
        if (rd32(ram, S + 0x24) == kSelf) {
            if (s32(rd32(ram, S + 0x50)) == -3) {
                out(0x215510, {u, 6});
                continue;
            }
        } else if (s32(rd32(ram, S + 0x3C)) > 0) {
            wr32(ram, S + 0x3C, rd32(ram, P + 0x3C));
        }
        out(0x202D78, {S});
        wr32(ram, S + 0x10, rd32(ram, S + 0x14));
        wr32(ram, S + 0x30, rd32(ram, S + 0x34));
        wr32(ram, S + 0x18, 0);
        wr32(ram, S + 0x20, 3);
        wr32(ram, S + 0x1C, 3);
    }
    if (queue.empty())
        return;
    insertion_sort( // 0x22B5D0(queue, n, 1): by row, ascending (the disc order)
        s32(queue.size()), true, [&](s32 i) { return queue[size_t(i)].second; },
        [&](s32 i, s32 j) { std::swap(queue[size_t(i)], queue[size_t(j)]); });
    for (auto [u, row] : queue) {
        const u32 S = slot_at(u);
        const u32 h = out(0x197160, {rd32(ram, S + 0x34), rd32(ram, S + 0xC), u32(s32(s16(rd16(ram, S + 2)))),
                                     u32(s32(s8(ram[S + 9])))});
        wr32(ram, S + 0x38, h);
        wr32(ram, S + 0x20, 1);
        if (u < 0xF)
            wr32(ram, 0x3569AC, 0);
    }
}

// ---- §4: the read queue -------------------------------------------------------------------------

u32 req_issue(std::span<u8> ram, u32 row, u32 dest, u32 cap, u32 size, u32 type) {
    u32 r = 0;
    for (u32 i = 0; i < 0x30; i++)
        if (rd32(ram, kReqs + 0x28 * i + 4) == 0) {
            r = kReqs + 0x28 * i;
            break;
        }
    if (type < 8 && type != 1 && type != 5) { // types 1 and 5 leave the request's fields as they were
        wr32(ram, r + 8, type == 0 ? 0 : type);
        wr32(ram, r + 0x10, dest);
        wr32(ram, r + 0x14, size);
        wr32(ram, r + 0x20, cap);
    }
    wr32(ram, r + 0xC, row);
    wr32(ram, r + 4, 1);
    if (rd32(ram, kQueue) == 0) {
        wr32(ram, kQueue, r);
    } else {
        for (u32 i = 1; i < 0x30; i++)
            if (rd32(ram, kQueue + 4 * i) == 0) {
                wr32(ram, kQueue + 4 * i, r);
                break;
            }
    }
    wr32(ram, kReqCount, rd32(ram, kReqCount) + 1);
    return r;
}

u32 req_poll(std::span<const u8> ram, u32 r) {
    switch (rd32(ram, r + 4)) {
    case 0:
        return 0xFFFFFFFF;
    case 4: {
        const u32 v = rd32(ram, r);
        return (v == 0xFFFFFFF4 || v == 0xFFFFFFF5 || v == 0xFFFFFFF6) ? 0 : v;
    }
    case 5:
        return 2;
    default:
        return 0;
    }
}

u32 req_size(std::span<const u8> ram, u32 r) { return rd32(ram, r + 0x1C); }

void req_free(std::span<u8> ram, u32 r) {
    const u32 st = rd32(ram, r + 4);
    if (st == 4 || st == 5) {
        wr32(ram, r + 4, 0);
        wr32(ram, r, 0xFFFFFFF6);
        wr32(ram, kReqCount, rd32(ram, kReqCount) - 1);
    }
}

void req_cancel(std::span<u8> ram, StepCall call, u32 r) {
    const Out out{ram, call};
    const u32 st = rd32(ram, r + 4);
    if (st == 1) { // not issued yet
        wr32(ram, r + 4, 5);
        return;
    }
    if (st != 2)
        return;
    const u32 lba = index_lba(ram, rd32(ram, r + 0xC));
    switch (rd32(ram, r + 8)) { // the IOP's abort, by read type
    case 0:
        out(0x223400, {lba, 0});
        break;
    case 2:
        out(0x223400, {lba, 6});
        break;
    case 3:
        out(0x223400, {lba, 10});
        break;
    case 4:
        out(0x223400, {0xDEC20, 7});
        break;
    case 5:
        out(0x223400, {lba, 8});
        break;
    case 6:
        out(0x223400, {lba, 9});
        break;
    default:
        break;
    }
}

void req_init(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    for (u32 i = 0; i < 0x30; i++) {
        wr32(ram, kReqs + 0x28 * i + 4, 0);
        wr32(ram, kReqs + 0x28 * i + 0x18, 0xCD00 + i);
        wr32(ram, kReqs + 0x28 * i + 0x24, 0xFFFFFFFF);
    }
    for (u32 i = 0; i < 0x30; i++)
        wr32(ram, kQueue + 4 * i, 0);
    for (u32 at : {kReqCount, kReqCount + 4, kReqCount + 8, kBusy})
        wr32(ram, at, 0);
    out(0x2227F8, {0, rd32(ram, 0x3144F0)});
    out(0x2227F8, {1, rd32(ram, 0x3144E0)});
    out(0x2227F8, {2, rd32(ram, 0x3144D0)});
    out(0x228EA0, {0, 0x1B3D800});
    out(0x228EA0, {2, 0x1C1E800});
    out(0x228EA0, {3, 0x1C73800});
    wr32(ram, 0x1CC9058, 1);
}

namespace {

// The pump's tidy pass: drop finished or free requests from the queue, then close its gaps.
void queue_tidy(std::span<u8> ram) {
    for (u32 i = 0; i < 0x30; i++) {
        const u32 r = rd32(ram, kQueue + 4 * i);
        if (r != 0) {
            const u32 st = rd32(ram, r + 4);
            if (st == 0 || st == 4)
                wr32(ram, kQueue + 4 * i, 0);
        }
    }
    for (u32 i = 0; i + 1 < 0x30 && i < 0x2F; i++) {
        if (rd32(ram, kQueue + 4 * i) != 0)
            continue;
        for (u32 j = i + 1; j < 0x30; j++) {
            const u32 r = rd32(ram, kQueue + 4 * j);
            if (r != 0) {
                wr32(ram, kQueue + 4 * i, r);
                wr32(ram, kQueue + 4 * j, 0);
                break;
            }
        }
    }
}

// Decode the first 4 KiB with the row's key and check the sum (types 0, 1 and 10; others pass).
bool verify(std::span<u8> ram, u32 r) {
    const u32 type = rd32(ram, r + 8);
    if (!(type < 2 || type == 10))
        return true;
    const u32 row = rd32(ram, r + 0xC);
    const u32 p = rd32(ram, r + 0x10);
    const s16 key = index_key(ram, row);
    const u32 size = u32(index_size(ram, row));
    if (key >= 0) {
        u32 n = size >> 2;
        if (s32(n) >= 0x400)
            n = 0x400;
        for (u32 i = 0; i < n; i++)
            wr32(ram, p + 4 * i, ~rd32(ram, p + 4 * i) + u32(s32(key)));
    }
    if (s32(size) <= 0)
        return true;
    const u32 words = size >> 2;
    u32 sum = 0;
    if (p <= ram.size() && size <= ram.size() - p) { // a megabyte or two at a time: looked at once whether it is all there
        const u8* const from = ram.data() + p;
        for (u32 i = 0; i < words; i++) {
            u32 v;
            std::memcpy(&v, from + 4 * size_t(i), 4);
            sum += v;
        }
    } else {
        for (u32 i = 0; i < words; i++)
            sum += rd32(ram, p + 4 * i);
    }
    return (sum ^ index_check(ram, row)) == 0;
}

} // namespace

void req_pump(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    queue_tidy(ram);
    const u32 r = rd32(ram, kQueue);
    if (r != 0) {
        bool busy = false;
        if (rd32(ram, kBusy) != 0 && out(0x228E50) == 0)
            busy = true;
        bool check = false;
        switch (rd32(ram, r + 4)) {
        case 0:
        case 4:
        case 5:
            wr32(ram, r, 2);
            wr32(ram, r + 4, 4);
            break;
        case 1: {
            if (busy)
                break;
            const u32 row = rd32(ram, r + 0xC);
            const u32 type = rd32(ram, r + 8);
            bool issued = true;
            if (index_size(ram, row) < 1 && type != 8 && type != 9) {
                wr32(ram, r + 0x1C, 0);
                wr32(ram, r, 0xFFFFFFFE);
                issued = false;
            } else {
                s32 size = s32(rd32(ram, r + 0x14));
                const u32 lba = index_lba(ram, row);
                if (size < 1)
                    size = index_size(ram, row);
                out(0x280620, {0});
                u32 mode = 0;
                bool read = true;
                switch (type) {
                case 0:
                    out(0x228E60, {0});
                    break;
                case 2:
                    out(0x228E60, {0});
                    mode = 6;
                    break;
                case 3:
                case 7: { // a buffer selector in place of the destination
                    const u32 sel = rd32(ram, r + 0x10);
                    u32 to = 0;
                    if (sel == 1) {
                        to = out(0x205CE8, {0x13});
                        if (rd32(ram, 0x1CC9058) == 1)
                            out(0x228EA0, {1, to});
                    } else if (sel == 0) {
                        to = 0x1B3D800;
                    } else if (sel == 2) {
                        to = 0x1C1E800;
                    } else if (sel == 3) {
                        to = 0x1C73800;
                    }
                    wr32(ram, r + 0x10, to);
                    out(0x228E60, {0});
                    break;
                }
                case 4:
                    out(0x228E60, {0});
                    mode = 7;
                    break;
                default:
                    read = false;
                    break;
                }
                if (read) {
                    wr32(ram, kBusy, 1);
                    out(0x223360, {lba, rd32(ram, r + 0x10), u32(size), mode});
                    wr32(ram, r + 0x1C, u32(size));
                }
            }
            if (issued) {
                wr32(ram, r + 4, 2);
                break;
            }
            check = true;
            break;
        }
        case 2:
            if (rd32(ram, r) + 3 < 3) { // -3..-1: aborted
                wr32(ram, r + 4, 4);
                break;
            }
            if (busy)
                break;
            check = true;
            break;
        case 3:
            wr32(ram, kBusy, 0);
            wr32(ram, r + 4, 4);
            wr32(ram, r, 2);
            break;
        default:
            break;
        }
        if (check) {
            const bool ok = verify(ram, r);
            wr32(ram, kBusy, 0);
            wr32(ram, r + 4, 4);
            wr32(ram, r, ok ? 1 : 0xFFFFFFFC);
        }
    }
    queue_tidy(ram);
}

} // namespace t4r::fight
