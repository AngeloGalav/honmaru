// Differential tests for the front end's post-load setup (docs/specs/loader.md §5) against the original, on
// the main_menu or options_menu capture (T4R_FIGHT_STATE). The 2D layout records come from the user's disc:
// each test puts a slot's record, as the loader leaves it, at the slot's buffer before the call.

#include <map>

#include "state_run.h"

#include "base/ee_float.h"
#include "common/files.h"
#include "disc/disc.h"
#include "fight/dispatch.h"
#include "fight/loader.h"

namespace t4r::diff {

namespace {
constexpr u32 kSlots = 0x2C1148;
u32 slot_at(u32 i) { return kSlots + 0x54 * i; }

// The disc behind the program (ProgramInfo::source is "disc.iso:SLUS_203.28"), opened once.
const Disc* disc_of(DiffContext& ctx) {
    static Disc disc;
    static int state = 0;
    if (state == 0) {
        state = 2;
        std::string err;
        const std::string& src = ctx.program->source;
        const size_t colon = src.rfind(':');
        if (colon != std::string::npos && open_disc(disc, src.substr(0, colon), err))
            state = 1;
    }
    return state == 1 ? &disc : nullptr;
}

// The decoded record of a slot's current request, cached by row.
const Bytes& slot_record(const Disc& disc, std::span<const u8> ram, u32 slot) {
    static std::map<u32, Bytes> cache;
    const u32 S = slot_at(slot);
    const u32 row = fight::res_record_row(ram, rd32(ram, S + 0xC), u32(s16(rd16(ram, S + 2))));
    auto it = cache.find(row);
    if (it == cache.end())
        it = cache.emplace(row, row ? disc.read_record_decoded(int(row) - 1) : Bytes{}).first;
    return it->second;
}

// Puts slot's record at its buffer; returns the buffer, or 0 when it does not fit.
u32 place(const Disc& disc, std::span<u8> ram, u32 slot) {
    const Bytes& rec = slot_record(disc, ram, slot);
    const u32 dest = rd32(ram, slot_at(slot) + 0x34);
    if (rec.size() < 0x10 || dest < 0x100000 || dest + rec.size() > 0x1E00000)
        return 0;
    std::copy(rec.begin(), rec.end(), ram.begin() + dest);
    return dest;
}

// The front-end slots whose records are 2D layouts (kinds 0x28, 0x3F-0x41) in the main_menu and
// options_menu captures.
constexpr u32 kLayoutSlots[] = {99, 100, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A};
} // namespace

DIFF_TEST(front_load_hooks, "the help texts 0x2484D8, the object bounds 0x236AE8 and the menus' frame 0x249E78 vs t4r::fight (records from the disc, front-end captures)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    const u32 frame = rd32(state, 0x3573A0);
    if (const u32 mode = rd32(state, 0x357D38); (mode != 2 && mode != 3) || frame == 0) {
        ctx.note("skipped: needs the main_menu or options_menu capture");
        return;
    }
    const Disc* disc = disc_of(ctx);
    if (!disc) {
        ctx.note("skipped: the program's disc did not open");
        return;
    }
    u32 turn = 0;
    run_state(ctx, 0x2484D8, 33, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 slot = 64 + turn++ % 11, kind = slot - 64; // slots 64..73: kinds 0..9; 74 for one above
        const u32 d = kind < 10 ? place(*disc, ram, slot) : 0x1E80000;
        for (u32 a = 0x1CE50E0; a < 0x1CE5C2C; a += 4)
            wr32(ram, a, r.u32_());
        return {kind, d};
    });
    // The record as it comes from the disc, through the builder.
    run_state(ctx, 0x248298, 6, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 d = place(*disc, ram, 74);
        for (u32 a = 0x1CE5D20; a < 0x1CE60E0; a += 4)
            wr32(ram, a, r.u32_());
        return {slot_at(74), d};
    });
    // The capture's built record, its objects given ids from every branch.
    const auto objects = [&](std::span<const u8> ram) {
        std::vector<u32> all;
        for (u32 list : {frame, 0x1CE5E10u, 0x1CE5E90u, 0x1CE5ED0u, 0x1CE5F10u, 0x1CE5F50u, 0x1CE5F90u, 0x1CE5FD0u})
            for (u32 k = 0; k < rd32(ram, list + 0x28) && k < 64; k++)
                all.push_back(rd32(ram, list + 0x30 + 4 * k));
        return all;
    };
    run_state(ctx, 0x249E78, 400, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        if (r.chance(0.02))
            return {0};
        const std::vector<u32> all = objects(ram);
        const u32 n = u32(r.range(0, 40));
        for (u32 k = 0; k < n; k++) {
            const u32 o = all[size_t(r.range(0, int(all.size()) - 1))];
            wr32(ram, frame + 0x30 + 4 * k, o);
            const int pick = int(r.range(0, 9));
            wr32(ram, o + 0x54, pick < 2   ? u32(r.range(-1, 9))
                                : pick < 7 ? u32(r.range(0x12B, 0x140))
                                : pick < 9 ? u32(r.range(0x18F, 0x196))
                                           : u32(r.range(0x1F3, 0x1F7)));
            wr32(ram, o + 0x40, ee::from_host(r.uniform(-300, 300)));
            wr32(ram, o + 0x44, ee::from_host(r.uniform(-300, 300)));
        }
        wr32(ram, frame + 0x28, n);
        for (u32 a = 0x1CE5C80; a < 0x1CE60E0; a += 4)
            if (a != 0x1CE5E78 || r.chance(0.5))
                wr32(ram, a, a < 0x1CE5D20 ? u32(r.range(-400, 400)) : r.u32_());
            else
                wr32(ram, a, 0);
        return {frame};
    });
    run_state(ctx, 0x236AE8, 200, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const std::vector<u32> all = objects(ram);
        const u32 o = all[size_t(r.range(0, int(all.size()) - 1))];
        const u32 v = rd32(ram, o + 0x68);
        const u32 n = rd32(ram, o + 0x60);
        for (u32 k = 0; k < n && k < 64; k++)
            for (u32 c = 0; c < 3; c++)
                wr32(ram, v + 0x40 * k + 0x10 + 4 * c, ee::from_host(r.uniform(-200, 200)));
        return {o, 0x1E80000, 0x1E80010};
    });
    // A made-up object of several groups (the disc's have one).
    run_state(ctx, 0x236AE8, 100, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 o = 0x1E80100, first = objects(ram)[0];
        for (u32 k = 0; k < 0x60; k += 4)
            wr32(ram, o + k, rd32(ram, first + k));
        const u32 groups = u32(r.range(1, 4));
        wr32(ram, o + 0xC, groups);
        u32 at = 0x1E80200, head = o + 0x60;
        for (u32 g = 0; g < groups + 1; g++) {
            const u32 n = u32(r.range(1, 4));
            wr32(ram, head, n);
            wr32(ram, head + 8, at);
            for (u32 k = 0; k < 0x140; k += 4)
                wr32(ram, at + k, ee::from_host(r.uniform(-200, 200)));
            u32 e = at;
            for (u32 k = 0; k < n; k++) {
                const u32 extra = u32(r.range(0, 2));
                wr32(ram, e + 4, extra);
                e += 0x30 + 0x10 * extra;
            }
            head = e;
            at += 0x200;
        }
        return {o, 0x1E80000, 0x1E80010};
    });
    // Made-up texts with two-byte characters, whose second byte may be 0 or 5.
    run_state(ctx, 0x2484D8, 60, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 rec = 0x1E80000, n = 5;
        wr32(ram, rec, n);
        for (u32 k = 0; k < 0x400; k++)
            ram[rec + 0x100 + k] = r.chance(0.1) ? u8(r.chance(0.5) ? 0 : 5) : r.chance(0.3) ? u8(r.range(0x81, 0x9F)) : u8(r.range(0x20, 0x7E));
        for (u32 k = 0; k < n; k++) { // {size, offset} per block
            wr32(ram, rec + 8 * k + 4, 0x100 + 0x60 * k);
            wr32(ram, rec + 8 * k + 8, 0x60);
        }
        wr32(ram, rec + 0x400, 0);
        return {u32(r.range(0, 6)), rec};
    });
}

DIFF_TEST(front_layout_build, "fn_00248298 (the 2D layout record builder) and its helpers 0x2480C8 / 0x235850 / 0x236EE8 / 0x277F10 vs t4r::fight (records from the disc)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    if (const u32 mode = rd32(state, 0x357D38); mode != 2 && mode != 3) {
        ctx.note("skipped: needs the main_menu or options_menu capture (their layouts are loaded)");
        return;
    }
    const Disc* disc = disc_of(ctx);
    if (!disc) {
        ctx.note("skipped: the program's disc did not open");
        return;
    }
    u32 turn = 0; // every layout slot in turn
    auto pick = [&](std::span<u8> ram, Rng& r, u32& slot) -> u32 {
        for (int tries = 0; tries < 8; tries++) {
            slot = kLayoutSlots[turn++ % 8];
            const s16 kind = s16(rd16(ram, slot_at(slot) + 2));
            if (kind != 0x28 && (kind < 0x3F || kind > 0x41))
                continue;
            if (const u32 d = place(*disc, ram, slot)) {
                // Some objects get a parent (+8, an object index, -1 none; the records have none).
                const u32 L = d + rd32(ram, d + 0xC), n = rd32(ram, L + 0x28);
                for (u32 i = 0; i < n && n < 4000; i++)
                    if (r.chance(0.2))
                        wr32(ram, L + rd32(ram, L + 0x30 + 4 * i) + 8, u32(r.range(-2, s32(n) - 1)));
                return d;
            }
        }
        return 0;
    };
    run_state(ctx, 0x248298, 48, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        u32 slot = 0;
        const u32 d = pick(ram, r, slot);
        if (!d)
            return {};
        if (r.chance(0.3))
            wr32(ram, 0x357374, 0); // the camera's focal length computed again (tanf)
        return {slot_at(slot), d};
    });
    run_state(ctx, 0x235850, 40, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        u32 slot = 0;
        const u32 d = pick(ram, r, slot);
        if (!d)
            return {};
        return {d + rd32(ram, d + 0xC), d + rd32(ram, d + 4)};
    });
    run_state(ctx, 0x2480C8, 30, [](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        wr32(ram, 0x357374, r.chance(0.5) ? 0 : 1);
        wr32(ram, 0x355A74, ee::from_host(r.uniform(0.1f, 1.4f)));
        wr32(ram, 0x357AE0, ee::from_host(r.uniform(100.f, 900.f)));
        for (u32 a : {0x355A78u, 0x355A7Cu, 0x355A80u})
            wr32(ram, a, ee::from_host(r.uniform(-2000.f, 2000.f)));
        return {};
    });
    // Page 6's lists, from a relocated options layout with random object ids.
    run_state(ctx, 0x277F10, 60, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
        const u32 L = rd32(ram, 0x1E36B9C) ? rd32(ram, 0x1E36B9C) : rd32(ram, 0x1E34CC4);
        if (!L || L >= 0x2000000)
            return {};
        const u32 n = rd32(ram, L + 0x28);
        if (n == 0 || n > 2000)
            return {};
        static const s32 kIds[] = {5, 7, 0x7E7, 0x78, 0x125, 0x126, 0x2774, 0x2856, 0x2857, 10000, 10003, 10004,
                                   49999, 50000, 39999, 40000, 0x7535, 0x1838, 0x206B, 0x206C, 0x4E25, 0x1004,
                                   0x1837, 2000, 2039, 2040, 2099, 4099, 4100, -1, 0};
        for (u32 i = 0; i < n; i++)
            if (r.chance(0.7)) {
                const s32 id = r.chance(0.6) ? kIds[r.range(0, 30)] : s32(r.range(-100, 60000));
                wr32(ram, rd32(ram, L + 0x30 + 4 * i) + 0x54, u32(id));
            }
        if (r.chance(0.1)) // a list that overflows its 300 entries
            for (u32 i = 0; i < n; i++)
                wr32(ram, rd32(ram, L + 0x30 + 4 * i) + 0x54, 7);
        return {r.u32_(), L};
    });
}

DIFF_TEST(front_requests, "the screens' requests and setters 0x27D7B0 / 0x27D800 / 0x27DCA0 / 0x27DCF0 / 0x27DDB0 / 0x250C38 / 0x197550 / 0x22A980 / 0x27CF70 vs t4r::fight") {
    auto shake = [](std::span<u8> ram, Rng& r) {
        const bool most = r.chance(0.5); // all loaded but maybe one, or random
        const u32 odd = u32(r.range(99, 0x6A));
        for (u32 i = 99; i <= 0x6A; i++) {
            wr32(ram, slot_at(i) + 0x1C, most && i != odd ? 3 : u32(r.range(0, 4)));
            wr32(ram, slot_at(i) + 0x24, r.chance(0.8) ? 0x79 : u32(r.range(57, 119)));
        }
        for (u32 a = 0x1CE6610; a < 0x1CE6628; a += 4)
            wr32(ram, a, r.u32_());
        for (u32 a = 0x2D8790; a < 0x2D87A8; a += 4)
            wr32(ram, a, r.u32_());
    };
    for (u32 addr : {0x27D7B0u, 0x27D800u, 0x27DCA0u, 0x27DCF0u, 0x27DDB0u, 0x250C38u, 0x27CF70u}) {
        run_state(ctx, addr, 60, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {};
        });
    }
    for (u32 addr : {0x197550u, 0x22A980u}) {
        run_state(ctx, addr, 30, [&](std::span<u8> ram, Rng& r) -> std::vector<u32> {
            shake(ram, r);
            return {r.u32_()};
        });
    }
}

} // namespace t4r::diff
