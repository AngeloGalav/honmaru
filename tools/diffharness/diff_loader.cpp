// Differential tests for the resource loader (docs/specs/loader.md) against the original, from any capture
// (T4R_FIGHT_STATE). The IOP side under the pump (the sector read 0x223360, its busy poll 0x228E50, the
// cache flush and the IOP buffer calls) is replaced on both sides by the same scripted stubs.

#include <algorithm>

#include "state_run.h"

#include "fight/dispatch.h"

namespace t4r::diff {

namespace {
constexpr u32 kSlots = 0x2C1148, kReqs = 0x1CC8800, kQueue = 0x1CC8F80, kIndex = 0x313380;
constexpr u32 kLog = 0x1EFF000; // where the stubs log their calls (below the compared end, unused in captures)

u32 slot_at(u32 i) { return kSlots + 0x54 * i; }

u32 mix(u32 x) {
    x ^= x >> 16;
    x *= 0x7FEB352D;
    x ^= x >> 15;
    x *= 0x846CA68B;
    return x ^ (x >> 16);
}

// A stub that logs (addr, its n arguments) to kLog and returns a value made from them: the same in both
// runs. Only the arguments the routine takes are read: other argument registers hold leftovers that differ.
void log_stub(Ee& e, u32 addr, u32 nargs) {
    const u32 n = e.r32(kLog);
    u32 h = addr;
    for (u32 k = 0; k < nargs; k++)
        h = mix(h ^ e.g32(4 + int(k)));
    if (n < 200) {
        const u32 at = kLog + 4 + 20 * n;
        e.w32(at, addr);
        for (u32 k = 0; k < 4; k++)
            e.w32(at + 4 + 4 * k, k < nargs ? e.g32(4 + int(k)) : 0);
        e.w32(kLog, n + 1);
    }
    e.set_v0(u64(s64(s32(h))));
}

struct Stub {
    u32 addr, nargs;
};

void stub_all(Ee& ee, std::initializer_list<Stub> stubs) {
    for (Stub st : stubs)
        if (!fight::find_port(st.addr))
            ee.hle(st.addr, [st](Ee& e) { log_stub(e, st.addr, st.nargs); }, "loader_stub");
}

// The IOP-side calls under the loader, stubbed the same on both sides. The sector read writes a pattern
// whose decoded sum matches the row's check `pass` of the time (loader.md §4.3), so both the good and the
// failed checksum paths run.
void stub_iop(Ee& ee, u32 busy, bool pass) {
    stub_all(ee, {{0x223400, 2}, {0x228E60, 1}, {0x280620, 1}, {0x228EA0, 2}, {0x2227F8, 2}});
    ee.hle(0x228E50, [busy](Ee& e) { e.set_v0(busy); }, "iop_done");
    ee.hle(0x223360, [pass](Ee& e) {
        const u32 lba = e.g32(4), dest = e.g32(5), size = e.g32(6);
        log_stub(e, 0x223360, 4);
        if (dest < 0x100000 || dest + size > 0x1E00000 || size > 0x80000)
            return;
        s16 key = -1;
        u32 check = 0;
        for (u32 row = 1; row < 1122; row++)
            if (e.r32(kIndex + 16 * row) == lba) {
                key = s16(e.r32(kIndex + 16 * row + 0xC) >> 16);
                check = e.r32(kIndex + 16 * row + 8);
                break;
            }
        const u32 n = size / 4, lim = n < 0x400 ? n : 0x400;
        u32 sum = 0;
        for (u32 i = 0; i < n; i++) {
            const u32 w = mix(lba * 0x9E37 + i);
            e.w32(dest + 4 * i, w);
            if (i + 1 < n)
                sum += key >= 0 && i < lim ? ~w + u32(s32(key)) : w;
        }
        if (n > 0) {
            const u32 d = check - sum + (pass ? 0 : 1);
            const u32 i = n - 1;
            e.w32(dest + 4 * i, key >= 0 && i < lim ? ~(d - u32(s32(key))) : d);
        }
    }, "iop_read");
}

// The front-end slots whose post-load hook does nothing (loader.md §3.4), so the servicer test can drive
// them through every state without building screens.
constexpr u32 kQuietSlots[] = {57, 58, 59, 61, 75, 76, 77, 78, 79, 80, 81, 83, 84, 85, 86,
                               87, 88, 89, 90, 91, 92, 93, 94, 95, 112, 113, 115, 116, 117, 118};
constexpr u32 kQuiet = sizeof kQuietSlots / 4;

// Random states for the quiet slots; every other slot idle (no request, no cancel).
void shake_slots(std::span<u8> ram, Rng& r) {
    for (u32 i = 0; i < 120; i++) {
        wr32(ram, slot_at(i) + 0x18, 0);
        wr32(ram, slot_at(i) + 0x48, 0);
    }
    for (u32 i : kQuietSlots) {
        const u32 S = slot_at(i);
        if (r.chance(0.5))
            continue;
        wr32(ram, S + 0x18, r.chance(0.8) ? 1 : 0);
        wr32(ram, S + 0x1C, u32(r.range(0, 4)));
        wr32(ram, S + 0x20, u32(r.range(0, 4)));
        wr32(ram, S + 0x0C, u32(r.range(0, 3)));
        wr32(ram, S + 0x14, u32(r.range(0, 2)));
        wr32(ram, S + 0x10, r.chance(0.5) ? rd32(ram, S + 0x14) : u32(r.range(0, 2)));
        wr32(ram, S + 0x34, 0x1000000 + 0x10000 * u32(r.range(0, 63)));
        wr32(ram, S + 0x30, r.chance(0.5) ? rd32(ram, S + 0x34) : 0);
        wr32(ram, S + 0x38, kReqs + 0x28 * u32(r.range(0, 47)));
        wr32(ram, S + 0x3C, u32(r.range(-1, 3)) * 0x1000);
        static const u32 kRes[] = {1, 2, 0xFFFFFFFD, 0xFFFFFFFC, 0};
        wr32(ram, S + 0x50, kRes[r.range(0, 4)]);
        wr32(ram, S + 0x4C, r.chance(0.2) ? 1 : 0);
        if (r.chance(0.1))
            wr32(ram, S + 0x48, 1);
        if (r.chance(0.15))
            wr32(ram, S + 0x24, kQuietSlots[r.range(0, kQuiet - 1)]); // read through another slot
    }
}

void shake_requests(std::span<u8> ram, Rng& r) {
    for (u32 i = 0; i < 0x30; i++) {
        const u32 R = kReqs + 0x28 * i;
        wr32(ram, R + 4, r.chance(0.4) ? 0 : u32(r.range(0, 5)));
        static const u32 kRes[] = {1, 2, 0, 0xFFFFFFFC, 0xFFFFFFF6, 0xFFFFFFF4, 0xFFFFFFFE, 0xFFFFFFFF, 0xFFFFFFFD};
        wr32(ram, R, kRes[r.range(0, 8)]);
        static const u32 kTypes[] = {0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        wr32(ram, R + 8, kTypes[r.range(0, 12)]);
        // Rows with records up to 512 KiB, or the odd empty one.
        u32 row = 0;
        for (int k = 0; k < 20 && row == 0; k++) {
            const u32 c = u32(r.range(1, 1121));
            if (rd32(ram, kIndex + 16 * c + 4) <= 0x80000)
                row = c;
        }
        wr32(ram, R + 0xC, row);
        static const u32 kSel[] = {0, 1, 2, 3, 7};
        const u32 type = rd32(ram, R + 8); // a buffer selector only where the pump reads one (types 3, 7)
        const bool sel = (type == 3 || type == 7) && r.chance(0.6);
        wr32(ram, R + 0x10, sel ? kSel[r.range(0, 4)] : 0x1000000 + 0x80000 * u32(r.range(0, 15)));
        wr32(ram, R + 0x14, r.chance(0.7) ? 0 : u32(r.range(1, 0x2000)));
        wr32(ram, R + 0x1C, u32(r.range(0, 0x1000)));
    }
    for (u32 i = 0; i < 0x30; i++)
        wr32(ram, kQueue + 4 * i, r.chance(0.5) ? kReqs + 0x28 * u32(r.range(0, 47)) : 0);
    wr32(ram, 0x1CC904C, u32(r.range(0, 1)));
    wr32(ram, 0x1CC9058, u32(r.range(0, 1)));
    wr32(ram, 0x1CC9040, u32(r.range(0, 10)));
}
} // namespace

DIFF_TEST(loader_row, "fn_00196F98 (kind, file -> index row) and fn_00205C10 (read cap) vs t4r::fight::res_record_row") {
    run_state(ctx, 0x196F98, 600, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x2A8BF8, r.chance(0.3) ? 9 : u32(r.range(0, 11))); // 9 (Tekken Force) has its own rows
        if (r.chance(0.2)) // its kinds 0x19 / 0x1A with signed file numbers
            return {u32(r.range(-9, 9)), u32(r.range(0x19, 0x1A))};
        static const u32 kFiles[] = {0x1F, 0x22, 100, 0x65, 0x67};
        const u32 file = r.chance(0.2) ? kFiles[r.range(0, 4)] : u32(r.range(-5, 60));
        return {file, u32(r.range(0, 70))};
    });
    run_state(ctx, 0x205C10, 300, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x357D38, u32(r.range(0, 14)));
        wr32(ram, 0x2A8BF8, u32(r.range(0, 11)));
        return {u32(r.range(0, 70))};
    });
}

DIFF_TEST(loader_init, "fn_00203A50 (the slot table's init) vs t4r::fight::res_init") {
    run_state(ctx, 0x203A50, 20, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        for (u32 i = 0; i < 120 * 0x54 / 4; i++)
            wr32(ram, kSlots + 4 * i, r.u32_());
        for (u32 k = 0; k < 71; k++)
            wr32(ram, 0x39B248 + 4 * k, r.u32_());
        return {};
    });
}

DIFF_TEST(loader_place_back, "0x20B0C0, 0x20B110, 0x20B6D0 vs t4r::fight::res_place_back (random places)") {
    for (const auto& [addr, table] : {std::pair<u32, u32>{0x20B0C0, 0x1B33A90}, {0x20B110, 0x1B33AB8}, {0x20B6D0, 0x1B33AE0}})
        run_state(ctx, addr, 100, [&, table](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            for (u32 k = 0; k < 10; k++)
                wr32(ram, table + 4 * k, r.u32_());
            for (u32 k = 0; k < 2; k++)
                wr32(ram, table + 0x14 + 4 * k, u32(r.range(-1, 1)));
            return {u32(r.range(0, 1))};
        });
}

DIFF_TEST(loader_slots, "the slot routines 0x2019A0..0x202130 vs t4r::fight::res_* (random slot states)") {
    Ee* ee = &ctx.ee;
    auto prep = [ee](std::span<u8> ram, Rng& r) {
        stub_iop(*ee, 1, true);
        stub_all(*ee, {{0x20B110, 1}, {0x20B0C0, 1}, {0x20B6D0, 1}});
        wr32(ram, kLog, 0);
        shake_slots(ram, r);
        shake_requests(ram, r);
    };
    const u32 kQ = kQuiet;
    run_state(ctx, 0x2019A0, 30, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        return {slot_at(kQuietSlots[r.range(0, kQ - 1)])};
    });
    run_state(ctx, 0x2019C8, 30, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        return {u32(r.range(0, 100)), u32(r.range(0, 19))};
    });
    for (u32 addr : {0x2019F8u, 0x201AB0u}) {
        run_state(ctx, addr, 150, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            return {kQuietSlots[r.range(0, kQ - 1)]};
        });
    }
    run_state(ctx, 0x201AD0, 100, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        return {kQuietSlots[r.range(0, kQ - 1)], u32(r.range(0, 9)), u32(r.range(0, 9)), r.u32_()};
    });
    for (u32 addr : {0x201BE8u, 0x201CF8u}) {
        run_state(ctx, addr, 150, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            static const u32 kExtra[] = {18, 31, 29, 42, 44, 55}; // kinds 0x19, 0x1A, 0x1C, 0x1D
            const u32 i = r.chance(0.3) ? kExtra[r.range(0, 5)] : kQuietSlots[r.range(0, kQ - 1)];
            if (r.chance(0.5))
                wr32(ram, slot_at(i) + 0x48, 0);
            return {i, slot_at(i)};
        });
    }
    run_state(ctx, 0x201D48, 40, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        return {};
    });
    for (u32 addr : {0x201D98u, 0x201E68u}) {
        run_state(ctx, addr, 100, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            for (u32 i = 0; i < 120; i++)
                if (r.chance(0.3))
                    wr32(ram, slot_at(i) + 0x1C, u32(r.range(0, 4)));
            for (u32 i = 0; i < 0x80; i++) // 0x2154F0's flags
                wr32(ram, 0x1CC9420 + 4 * i, r.chance(0.8) ? 0 : 1);
            static const u32 kDeps[] = {58, 59, 69, 98, 110, 112, 113, 8, 15};
            const u32 i = kDeps[r.range(0, 8)];
            return {slot_at(i), i};
        });
    }
    // The lists: runs of slot ids ended by 0x7B, in a scratch area.
    auto list = [&](std::span<u8> ram, Rng& r) {
        const u32 L = 0x1EFE000;
        const u32 n = u32(r.range(0, 6));
        for (u32 k = 0; k < n; k++)
            wr32(ram, L + 4 * k, kQuietSlots[r.range(0, kQ - 1)] - 40);
        wr32(ram, L + 4 * n, 0x7B);
        for (u32 i = 0; i < 120; i++)
            if (r.chance(0.3))
                wr32(ram, slot_at(i) + 0x1C, u32(r.range(2, 4)));
        return L;
    };
    for (u32 addr : {0x201F18u, 0x201F88u, 0x202000u, 0x202060u, 0x2020C0u}) {
        run_state(ctx, addr, 80, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            const u32 L = list(ram, r);
            return {L, addr == 0x202000 ? u32(r.range(0, 3)) : 40u};
        });
    }
    run_state(ctx, 0x202130, 80, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        const u32 L = list(ram, r);
        return {L, 40, u32(r.range(0, 9)), u32(r.range(0, 9))};
    });
}

DIFF_TEST(loader_requests, "the read queue 0x214A70 / 0x2152E0 / 0x215358 / 0x214B50 / 0x214BA8 and the pair sort 0x22B5D0 vs t4r::fight::req_*") {
    Ee* ee = &ctx.ee;
    auto prep = [ee](std::span<u8> ram, Rng& r) {
        stub_iop(*ee, 1, true);
        wr32(ram, kLog, 0);
        shake_requests(ram, r);
    };
    run_state(ctx, 0x214A70, 200, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        prep(ram, r);
        if (r.chance(0.05)) // no free request
            for (u32 i = 0; i < 0x30; i++)
                wr32(ram, kReqs + 0x28 * i + 4, 1);
        if (r.chance(0.1))
            for (u32 i = 0; i < 0x30; i++)
                wr32(ram, kQueue + 4 * i, kReqs);
        return {u32(r.range(1, 1121)), r.u32_(), r.u32_(), u32(r.range(0, 2)), u32(r.range(0, 9))};
    });
    run_state(ctx, 0x22B5D0, 150, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 n = u32(r.range(0, 24));
        for (u32 k = 0; k < n; k++) { // (slot, key) pairs, keys often equal, some with bit 31 set
            wr32(ram, 0x1EFE000 + 8 * k, k);
            wr32(ram, 0x1EFE004 + 8 * k, r.chance(0.2) ? 0x80000000u + u32(r.range(0, 3)) : u32(r.range(0, 8)));
        }
        return {0x1EFE000, n, u32(r.range(0, 1))};
    });
    for (u32 addr : {0x2152E0u, 0x215358u, 0x214B50u, 0x214BA8u}) {
        run_state(ctx, addr, 150, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            prep(ram, r);
            return {kReqs + 0x28 * u32(r.range(0, 47))};
        });
    }
}

DIFF_TEST(loader_pump, "fn_00214CB8 (the read pump) vs t4r::fight::req_pump (scripted IOP)") {
    Ee* ee = &ctx.ee;
    run_state(ctx, 0x214CB8, 400, [ee](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        stub_iop(*ee, r.chance(0.7) ? 1 : 0, r.chance(0.7));
        wr32(ram, kLog, 0);
        shake_requests(ram, r);
        // The head request: often a fresh one, or one whose read just ended.
        const u32 R = rd32(ram, kQueue) ? rd32(ram, kQueue) : kReqs;
        wr32(ram, kQueue, R);
        if (r.chance(0.6))
            wr32(ram, R + 4, r.chance(0.5) ? 1 : 2);
        return {};
    });
}

DIFF_TEST(loader_service, "fn_00203E00 (the slot servicer) vs t4r::fight::res_service (quiet slots, scripted IOP)") {
    Ee* ee = &ctx.ee;
    run_state(ctx, 0x203E00, 300, [ee](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        stub_iop(*ee, 1, true);
        wr32(ram, kLog, 0);
        shake_slots(ram, r);
        shake_requests(ram, r);
        for (u32 i = 0; i < 120; i++) // deps of the quiet slots: loaded or not
            if (r.chance(0.2))
                wr32(ram, slot_at(i) + 0x1C, r.chance(0.5) ? 3 : 1);
        return {};
    });
}

DIFF_TEST(loader_hooks, "fn_00202D78 / fn_00203978 (the post-load hooks) vs t4r::fight::res_loaded_hook (stubbed callees)") {
    Ee* ee = &ctx.ee;
    // Kinds whose callee reads the file itself: here with nothing read; with their files in diff_rig_load.cpp.
    const auto needs_file = [](u32 k) {
        return k <= 3 || (k >= 6 && k <= 9) || (k >= 0xE && k <= 0x19) || k == 0x1B || k == 0x1E || k == 0x20 || k == 0x44;
    };
    auto prep = [ee, needs_file](std::span<u8> ram, Rng& r, bool loads) -> std::vector<u32> {
        stub_iop(*ee, 1, true);
        // Every callee the hooks reach, logged; the ported ones run as ports and originals.
        stub_all(*ee, {{0x20F6B8, 1}, {0x20A228, 3}, {0x214240, 1}, {0x202208, 1}, {0x20E610, 1}, {0x20E518, 1},
                       {0x224E28, 3}, {0x206B50, 1}, {0x2569C0, 1}, {0x256BE0, 1}, {0x25DAB0, 2}, {0x25DAD8, 2},
                       {0x20CB18, 3}, {0x209348, 0}, {0x20CBE8, 0}, {0x20AEC8, 0}, {0x2341A8, 1}, {0x23A500, 2},
                       {0x224EF8, 3}, {0x20B730, 0}, {0x20D850, 1}, {0x214548, 1}, {0x23A3E0, 1}, {0x1DC3A8, 1},
                       {0x2142D0, 1}, {0x1DC508, 2}, {0x2484D8, 2}, {0x248298, 2}, {0x1EF128, 0}, {0x1F7A70, 0},
                       {0x2495B8, 1}, {0x249808, 1}, {0x213890, 1}, {0x1FECD0, 1}, {0x257D78, 2}, {0x215580, 1},
                       {0x20F7F0, 0}, {0x20AB20, 1}, {0x20CAD0, 1}, {0x20CD78, 0}, {0x213F40, 2}, {0x213E08, 1},
                       {0x23A4C0, 1}, {0x23F660, 0}, {0x2332E8, 0}});
        wr32(ram, kLog, 0);
        wr32(ram, 0x1CC9254, r.u32_() | 1); // what 0x215580 clears
        wr32(ram, 0x1B33AE0, r.chance(0.5) ? 1 : 0); // 0x20B730: the second sound bank
        // A slot of any kind but a story scene's texts (diff_story_scene.cpp), its fields random.
        u32 kind;
        do
            kind = u32(r.range(0, 72));
        while (kind == 0x3E);
        const u32 i = u32(r.range(57, 119));
        const u32 S = slot_at(i);
        wr16(ram, S + 2, u16(kind));
        wr16(ram, S + 4, u16(r.range(0, 0x9F)));
        wr16(ram, S + 6, u16(r.chance(0.3) ? 99 : r.range(0, 1)));
        ram[S + 8] = u8(r.range(0, 5));
        ram[S + 9] = u8(r.range(-1, 3));
        ram[S + 10] = u8(r.range(-1, 3));
        wr32(ram, S + 0x14, u32(r.range(0, 5)));
        wr32(ram, S + 0x24, r.chance(0.7) ? 0x79 : u32(r.range(57, 119)));
        wr32(ram, S + 0x28, r.chance(0.7) ? 0x79 : u32(r.range(57, 119)));
        const u32 dest = 0x1000000 + 0x10000 * u32(r.range(0, 63));
        wr32(ram, S + 0x34, dest);
        std::fill(ram.begin() + dest, ram.begin() + dest + 0x4000, u8(0)); // what ported callees read: zeros
        wr32(ram, S + 0x3C, u32(r.range(-1, 2)) * u32(r.range(1, 0x8000)));
        if (r.chance(0.5)) // the block-in-parent path
            wr32(ram, 0x39B248 + 4 * kind, u32(r.range(0, 5)));
        if (kind == 0x27 || kind == 0x28 || (kind >= 0x3F && kind <= 0x41)) { // texts, 2D layouts: never empty or a block
            wr32(ram, S + 0x3C, u32(r.range(1, 0x4000)));
            wr32(ram, 0x39B248 + 4 * kind, 0xFFFFFFFF);
        }
        if (loads && needs_file(kind))
            wr32(ram, S + 0x3C, u32(r.range(-1, 0)));
        return {S};
    };
    // The parent's buffer: a block table at a known place, for the block path.
    auto parents = [](std::span<u8> ram) {
        std::fill(ram.begin() + 0x1400000, ram.begin() + 0x1400000 + 0x2000 * 120, u8(0));
        for (u32 i = 0; i < 120; i++)
            wr32(ram, slot_at(i) + 0x34, 0x1400000 + 0x2000 * i);
        for (u32 i = 0; i < 120; i++)
            for (u32 k = 0; k < 8; k++)
                wr32(ram, 0x1400000 + 0x2000 * i + 8 * k + 4, 0x100 * k);
    };
    run_state(ctx, 0x202D78, 500, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        parents(ram);
        return prep(ram, r, true);
    });
    run_state(ctx, 0x203978, 300, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        parents(ram);
        return prep(ram, r, false);
    });
}

} // namespace t4r::diff
