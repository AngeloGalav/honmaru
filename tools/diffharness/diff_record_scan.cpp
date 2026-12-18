// Differential test for the record-scan pump 0x1C2B08 (t4r::fight::record_scan_pump, with its
// worker 0x1C27E8), on the user's own fight save state (T4R_FIGHT_STATE; game data, never
// committed; skipped without it). The pump runs the worker on the two tracked objects and every
// fighter; what the worker reads is randomized: the frame windows, the gate bytes and the record
// bank (facts: docs/specs/record_scan.md). Half the time a fighter runs on another move's real
// record (moveset_record), so the record-list scans see real rows. The record executor 0x1C1240
// is ported (req_effect) and runs as its port in the port run; 0x23C178 stays the original,
// nested. Iterations where the fuzzed state traps the original are skipped.

#include "harness.h"
#include "state_run.h"

#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include "fight/body_pose.h" // vu0_vf9
#include "fight/dispatch.h"
#include "fight/fighters.h"
#include "fight/moveset.h"

namespace t4r::diff {
namespace {

constexpr u32 kCompareEnd = 0x1F00000;

// The interpreter register file at a task-queue call 0x21E890. The original's pump/worker/
// req_effect machine code preserved callee-saved registers (f21, the s registers, ...) that the
// task chain reads back; the C++ ports do not maintain them, so the test snapshots the file at
// each task entry in the original run and restores it at the matching nested call in the port
// run (the req_effect call sequences are identical, so the k-th entry matches the k-th).
struct RegSnap {
    std::array<u128, 32> gpr;
    std::array<u32, 32> fpr;
    std::array<std::array<u32, 4>, 32> vf;
    u32 fcr31, facc;
    u128 hi, lo;
    u32 vq, vp, vi_reg, vr, vstatus, vmac, vclip;
    std::array<u8, Ee::kScratchSize> scratch;
    std::array<u8, Ee::kVu0MemSize> vu0mem;
};

void fuzz_fighter(Rng& r, std::span<u8> ram, u32 f) {
    auto pick = [&](std::initializer_list<u32> v) {
        return *(v.begin() + size_t(r.range(0, int(v.size()) - 1)));
    };
    // The §2/§4 gates.
    wr32(ram, f + 0x4C, pick({0, 0, 0, 1}));
    wr8(ram, f + 0x19B, u8(pick({0, 1, 1, 1}))); // mostly open the record-scan gate
    wr16(ram, f + 0x2C8, u16(pick({0, 0, 0, 1})));
    wr16(ram, f + 0x2CA, u16(pick({0, 0, 0, 1})));
    // The frame windows (§4/§5).
    wr16(ram, f + 0x94, u16(pick({0, 1, 5, 10, 20, 40, 60, u32(r.range(0, 63))})));
    wr16(ram, f + 0x98, u16(pick({0, 1, 5, 10, 20, 40, 60, 0xFFFF})));
    wr16(ram, f + 0x9C, u16(pick({0, 1, 5, 10, 20, 40, 60, u32(r.range(0, 63))})));
    wr16(ram, f + 0x9E, u16(pick({0, 1, 5, 10, 20, 40, 60, 0xFFFF})));
    wr8(ram, f + 0x260, u8(pick({0, 1})));
    wr32(ram, f + 0xCC, pick({0, 1, 0xFFFFFFFF, 0x8000, 0xFFFFF800}));
    // Half the time, run on another move's record: the capture's current move has few or no
    // record rows, which would leave the scans blind. moveset_record answers every id — but only
    // on fighters with real moveset headers (the far slots of a 40-fighter count are unused).
    if (r.chance(0.5)) {
        try {
            wr32(ram, f + 0xC0, fight::moveset_record(ram, f, u32(r.range(0, 0x400))));
        } catch (const std::exception&) {
        }
    }
}

} // namespace

DIFF_TEST(record_scan, "fn_001C2B08 vs t4r::fight::record_scan_pump (randomized save-state fighters)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    std::vector<u8> orig(kCompareEnd), base(kCompareEnd);
    int skipped = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);
        const u32 which = u32(ctx.rng.range(0, 1));
        wr32(ram, 0x35601C, ctx.rng.range(0, 1) ? u32(ctx.rng.range(0, 3)) : 0u);
        // Fuzz every fighter the pump can reach: the tracked objects and both fighter walks.
        fuzz_fighter(ctx.rng, ram, rd32(ram, 0x2A9420));
        fuzz_fighter(ctx.rng, ram, rd32(ram, 0x2A9424));
        const s32 count = s32(fight::fighter_count(ram));
        for (u32 w = 0; w < 2; w++)
            for (s32 k = 0; k < count; k++)
                fuzz_fighter(ctx.rng, ram, fight::fighter_at(ram, w) + u32(k) * 0xF20);
        std::memcpy(base.data(), ram.data(), kCompareEnd);
        const std::array<u32, 4> vf9 = ee.vf[9]; // the stale VU0 register euler_matrix reads
        std::vector<RegSnap> snaps;
        size_t snap_i = 0;
        bool port_phase = false;
        ee.probe(0x0021E890, [&](Ee& e) {
            if (!port_phase) {
                RegSnap s{e.gpr, e.fpr, e.vf, e.fcr31, e.facc, e.hi, e.lo,
                          e.vq, e.vp, e.vi_reg, e.vr, e.vstatus, e.vmac, e.vclip, {}, {}};
                std::memcpy(s.scratch.data(), e.host_ptr(Ee::kScratchBase, Ee::kScratchSize),
                            Ee::kScratchSize);
                std::memcpy(s.vu0mem.data(), e.host_ptr(Ee::kVu0MemBase, Ee::kVu0MemSize),
                            Ee::kVu0MemSize);
                snaps.push_back(s);
                return;
            }
            if (snap_i >= snaps.size())
                return;
            const RegSnap& s = snaps[snap_i++];
            for (u32 r = 0; r < 32; r++)
                if (r != 29 && r != 31) // keep the nested call's own sp and return address
                    e.gpr[r] = s.gpr[r];
            e.fpr = s.fpr;
            e.vf = s.vf;
            e.fcr31 = s.fcr31;
            e.facc = s.facc;
            e.hi = s.hi;
            e.lo = s.lo;
            e.vq = s.vq;
            e.vp = s.vp;
            e.vi_reg = s.vi_reg;
            e.vr = s.vr;
            e.vstatus = s.vstatus;
            e.vmac = s.vmac;
            e.vclip = s.vclip;
            std::memcpy(e.host_ptr(Ee::kScratchBase, Ee::kScratchSize), s.scratch.data(),
                        Ee::kScratchSize);
            std::memcpy(e.host_ptr(Ee::kVu0MemBase, Ee::kVu0MemSize), s.vu0mem.data(),
                        Ee::kVu0MemSize);
        });
        ee.call_stack.clear();
        std::string what_orig;
        try {
            ee.call(0x001C2B08, {Arg::integer(s64(which))}, 2'000'000'000);
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) { // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), kCompareEnd);
        use_nested_outside(ee);
        ee.call_stack.clear();
        port_phase = true;
        for (u32 l = 0; l < 4; l++)
            fight::vu0_vf9()[l] = vf9[l];
        fight::dispatch(ram, 0x001C2B08, &which, 1, nullptr, 0);
        ctx.sample();
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < kCompareEnd && ndiff < 8; a += 4) {
            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ram, a);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a) + " orig " + hex32(o) + " ours " + hex32(m);
        }
        ctx.check(ndiff == 0, "iteration " + std::to_string(it) + " which=" + hex32(which) +
                                  first + " (" + std::to_string(ndiff) + " words)");
    }
    if (skipped)
        ctx.note(std::to_string(skipped) +
                 " iterations skipped (original trapped on fuzzed state)");
}

} // namespace t4r::diff
