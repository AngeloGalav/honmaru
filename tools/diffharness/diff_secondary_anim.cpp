// Differential test for the secondary animation tick 0x1B11E0 (t4r::fight::secondary_anim_step),
// on the user's own fight save state (T4R_FIGHT_STATE; game data, never committed; skipped without
// it). The fighter comes from the state; what the routine reads is randomized: the state words,
// the mode, the speed scale, the record's window and flag, and the ED4/EDC/EE0/EE2 group
// (facts: docs/specs/secondary_anim.md). The callees 0x1A1558, 0x1978A0 and 0x185650 are ported,
// so the original runs them in the interpreter and the port calls the C++ ports directly.

#include "harness.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <vector>

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "fight/frame.h"

namespace t4r::diff {
namespace {

// Builds a valid motion bank at `bank` (moveset.h bank_entry_u16 contract) whose entry i answers
// frame count counts[i].
void make_bank(std::span<u8> ram, u32 bank, u32 n, const std::vector<u32>& counts) {
    wr16(ram, bank + 0, 1);
    wr16(ram, bank + 2, u16(n));
    wr16(ram, bank + 4, 0x10);  // >= bank+6 and < 0x101
    wr16(ram, bank + 6, 1);
    for (u32 i = 0; i < n; i++) {
        wr32(ram, bank + 8 + 4 * i, 0x100 + 2 * i);
        wr16(ram, bank + 0x100 + 2 * i, u16(counts[i % counts.size()]));
    }
}

void fuzz_fighter(Rng& r, std::span<u8> ram, u32 f, u32 bank) {
    auto pick = [&](std::initializer_list<u32> v) {
        return *(v.begin() + size_t(r.range(0, int(v.size()) - 1)));
    };
    wr32(ram, f + 0x4C, pick({0, 0, 0, 0, 6, u32(r.range(0, 0x20))}));  // mostly run
    wr16(ram, f + 0x42, u16(pick({4, 4, 4, 9, 9, 0, 1, 6, u32(r.range(0, 20))})));
    wr16(ram, f + 0x94, u16(pick({0, 1, 5, 10, 20, 30, u32(r.range(0, 40))})));
    wr32(ram, f + 0xC8, pick({0, 0x400, 0x204, 0x604, 0x4, 0x200, u32(r.range(0, 0x800))}));
    const u32 rec = rd32(ram, f + 0xC0);
    if (rec != 0 && rec < 0x1FE0000) {
        wr8(ram, rec + 0x1D, u8(pick({0, 1, 5, 10, u32(r.range(0, 40))})));
        wr8(ram, rec + 0x1E, u8(pick({0, 1, 5, 10, 30, u32(r.range(0, 40))})));
        wr32(ram, rec + 0x28, pick({0, 0x1000, u32(r.range(0, 0x2000))}));
    }
    // The ED4 group: the capture's bank stays when it is sane, else the synthetic one.
    const u32 cap_bank = rd32(ram, f + 0xED4);
    if (cap_bank == 0 || cap_bank >= 0x1FE0000 || (cap_bank & 1))
        wr32(ram, f + 0xED4, bank);
    if (r.chance(0.3))
        wr32(ram, f + 0xED4, bank);
    auto fpick = [&](std::initializer_list<float> v) {
        return *(v.begin() + size_t(r.range(0, int(v.size()) - 1)));
    };
    const float t = fpick({0.f, 1.f, 30.f, 59.f, 60.f, 61.f, 100.f, -1.f, 0.5f}) +
                    (r.chance(0.3) ? float(r.range(0, 1000)) / 16.f : 0.f);
    wr32(ram, f + 0xEDC, ee::from_host(t));
    wr16(ram, f + 0xEE0, u16(pick({0, 1, 2, 3, 4, 9, 0x4000, 0x4001, u32(r.range(0, 0x3FFF))})));
    wr16(ram, f + 0xEE2, u16(pick({0, 1, 2, 0xF, u32(r.range(0, 0x20))})));
}

} // namespace

DIFF_TEST(secondary_anim_step,
          "fn_001B11E0 vs t4r::fight::secondary_anim_step (randomized save-state fighters)") {
    std::vector<u8> state(Ee::kRamSize);
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::min(ctx.iterations, 2000);
    std::vector<u8> ours(Ee::kRamSize), orig(Ee::kRamSize);
    int skipped = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = rd32(ram, 0x2A9428 + 4 * u32(r.range(0, 1)));
        make_bank(ram, 0x1FE0000, 8, {1, 2, 10, 30, 59, 60, 61, 100});
        fuzz_fighter(r, ram, f, 0x1FE0000);
        wr32(ram, 0x357D38, u32(r.range(0, 9)));  // the mode word flow_mode reads
        u32 sp = u32(r.range(0, 0x2000));  // the speed scale (20.12)
        if (r.chance(0.35))
            sp = u32(r.range(0, 2)) * 0x1000;  // whole-frame speeds, incl. 0: exact bank hits
        wr32(ram, 0x35609C, sp);
        if (std::getenv("T4R_SAD_DBG"))
            std::fprintf(stderr,
                         "PRE it %d f=%06x 42=%d 4C=%u 94=%d C8=%08x rec=%06x w1D=%u w1E=%u "
                         "f28=%08x ED4=%06x EDC=%08x EE0=%u EE2=%u\n",
                         it, f, s16(rd16(ram, f + 0x42)), rd32(ram, f + 0x4C),
                         s16(rd16(ram, f + 0x94)), rd32(ram, f + 0xC8), rd32(ram, f + 0xC0),
                         rd8(ram, rd32(ram, f + 0xC0) + 0x1D), rd8(ram, rd32(ram, f + 0xC0) + 0x1E),
                         rd32(ram, rd32(ram, f + 0xC0) + 0x28), rd32(ram, f + 0xED4),
                         rd32(ram, f + 0xEDC), rd16(ram, f + 0xEE0), rd16(ram, f + 0xEE2));
        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        std::string what_orig;
        try {
            ee.call(0x001B11E0, {Arg::ptr(f)});
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {  // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), Ee::kRamSize);
        std::string what_port;
        try {
            fight::secondary_anim_step(std::span<u8>(ours), f);
        } catch (const std::exception& ex) {
            what_port = ex.what();
        }
        ctx.check(what_port.empty(), "iteration " + std::to_string(it) + " port trap: " + what_port);
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < 0x1FE0000; a += 4) {
            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ByteSpan(ours), a);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a) + " orig " + hex32(o) + " ours " + hex32(m);
        }
        ctx.check(ndiff == 0, "iteration " + std::to_string(it) + first + " (" +
                                  std::to_string(ndiff) + " words)");
    }
    if (skipped)
        ctx.note(std::to_string(skipped) + " iterations skipped (original trapped on fuzzed state)");

    // Deterministic boundary: EDC exactly at (and one either side of) the bank entry's frame
    // count with speed 0 — the c.lt.s float(n) < EDC boundary every blend keys on (§B).
    {
        const std::vector<u32> counts = {1, 2, 10, 30, 59, 60, 61, 100};
        for (u32 idx = 0; idx < 8; idx++)
            for (u32 p : {1u, 2u, 3u})
                for (s32 d : {-1, 0, 1})
                    for (u32 bit : {0u, 0x1000u}) {
                        ctx.ee.reset();
                        ctx.ee.clear_hle();
                        std::memcpy(ctx.ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
                        std::span<u8> ram(ctx.ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
                        const u32 f = rd32(ram, 0x2A9428);
                        make_bank(ram, 0x1FE0000, 8, counts);
                        wr32(ram, f + 0x4C, 0);
                        wr16(ram, f + 0x42, 4);
                        wr16(ram, f + 0x94, 0);
                        wr32(ram, f + 0xC8, 0x400);  // inside the window, stance set
                        const u32 rec = rd32(ram, f + 0xC0);
                        wr8(ram, rec + 0x1D, 0);
                        wr8(ram, rec + 0x1E, 255);
                        wr32(ram, rec + 0x28, bit);
                        wr32(ram, f + 0xED4, 0x1FE0000);
                        wr32(ram, f + 0xEDC, ee::from_int(s32(s32(counts[idx]) + d)));
                        wr16(ram, f + 0xEE0, u16(p));
                        wr16(ram, f + 0xEE2, 0);
                        wr32(ram, 0x357D38, 0);
                        wr32(ram, 0x35609C, 0);  // speed 0: EDC stays exactly on the boundary
                        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
                        ctx.ee.call(0x001B11E0, {Arg::ptr(f)});
                        std::memcpy(orig.data(), ram.data(), Ee::kRamSize);
                        fight::secondary_anim_step(std::span<u8>(ours), f);
                        u32 ndiff = 0;
                        std::string first;
                        for (u32 a = 0; a < 0x1FE0000; a += 4) {
                            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ByteSpan(ours), a);
                            if (o == m)
                                continue;
                            if (!ndiff++)
                                first = " first @" + hex32(a) + " orig " + hex32(o) +
                                        " ours " + hex32(m);
                        }
                        ctx.check(ndiff == 0,
                                  "boundary idx " + std::to_string(idx) + " p" +
                                      std::to_string(p) + " d" + std::to_string(d) + " bit" +
                                      std::to_string(bit) + first + " (" +
                                      std::to_string(ndiff) + " words)");
                    }
    }
}

} // namespace t4r::diff
