// Differential tests for the front end's post-load setup (docs/specs/loader.md §5) against the original, on
// the main_menu or options_menu capture (T4R_FIGHT_STATE). The 2D layout records come from the user's disc:
// each test puts a slot's record, as the loader leaves it, at the slot's buffer before the call.

#include <map>

#include "state_run.h"

#include "base/ee_float.h"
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
        if (colon != std::string::npos && disc.open(src.substr(0, colon), err))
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
