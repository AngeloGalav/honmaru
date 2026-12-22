// Differential test for the 0x76 transition pump fn @ 0x1A6270 (t4r::fight::transition_pump_76,
// with its thunks 0x1B0C90 and 0x1C2C18), on the user's own fight save state (T4R_FIGHT_STATE;
// game data, never committed; skipped without it). The pump applies the transition-queue result
// (0x1A1A90) for both tracked fighters and, on a queued entry, runs the move setup, the record
// worker (flag 0) and the fighter movement, then root_motion_step when demo_bit allows (facts:
// docs/specs/transition_pump.md). What the queue and the worker read is randomized like the
// record_scan test: the gates, the frame windows and the record bank — and the record's transition
// list is sometimes pointed at a synthetic 0x76 entry (scratch past the bss end) so the v==1 path
// fires, with the demo_bit slot bits set so root_motion_step runs. The record executor runs as
// its port; 0x23C178 stays the original, nested — so the register snapshots at the task-queue
// entry 0x21E890 are taken and restored exactly as in diff_record_scan.cpp. Iterations where the
// fuzzed state traps the original are skipped.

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

// See diff_record_scan.cpp: the task chain reads callee-saved registers the original's machine
// code preserved; snapshot them at each 0x21E890 entry in the original run, restore at the
// matching nested entry in the port run.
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
    // The record_scan gates and frame windows (record_scan.md) and the 0x76 queue gate.
    wr32(ram, f + 0x4C, pick({0, 0, 0, 1}));
    wr8(ram, f + 0x19B, u8(pick({0, 1, 1, 1})));
    wr16(ram, f + 0x2C8, u16(pick({0, 0, 0, 1})));
    wr16(ram, f + 0x2CA, u16(pick({0, 0, 0, 1})));
    wr16(ram, f + 0x94, u16(pick({0, 1, 5, 10, 20, 40, 60, u32(r.range(0, 63))})));
    wr16(ram, f + 0x98, u16(pick({0, 1, 5, 10, 20, 40, 60, 0xFFFF})));
    wr16(ram, f + 0x9C, u16(pick({0, 1, 5, 10, 20, 40, 60, u32(r.range(0, 63))})));
    wr16(ram, f + 0x9E, u16(pick({0, 1, 5, 10, 20, 40, 60, 0xFFFF})));
    wr8(ram, f + 0x260, u8(pick({0, 1, 1}))); // mostly open the 0x76 queue gate
    wr32(ram, f + 0xCC, pick({0, 1, 0xFFFFFFFF, 0x8000, 0xFFFFF800}));
    if (r.chance(0.5)) {
        try {
            const u32 id = u32(r.range(0, 0x400));
            const u32 rec = fight::moveset_record(ram, f, id);
            wr32(ram, f + 0xC0, rec);
            // Sometimes point the record's transition list (+0x0C) at a synthetic 0x76 entry
            // (scratch past the bss end 0x1E3E804): that is what fires the pump's v==1 path.
            // The entry: req list [0x76, end], window always open, command_match bypassed
            // (+0x13 != 0), class bits clear of 0x2400 (requirements.md §5, transitions.md).
            if (r.chance(0.6)) {
                const u32 reqs = 0x1E50000 + (f & 0x1F00), list = reqs + 0x100;
                wr16(ram, reqs + 0, 0x76); wr16(ram, reqs + 2, 0);
                wr16(ram, reqs + 4, 0x107); wr16(ram, reqs + 6, 0);
                wr16(ram, list + 0x00, 1); wr16(ram, list + 0x02, 0);
                wr32(ram, list + 0x04, reqs);
                wr16(ram, list + 0x08, u16(id));
                wr32(ram, list + 0x0C, pick({0u, 0x4000u, 0xC000u, 0x30000u, 0x80000000u, 0x2400u}));
                wr16(ram, list + 0x0E, 1);
                wr8(ram, list + 0x10, 0); wr8(ram, list + 0x11, 0xFF);
                wr8(ram, list + 0x12, 0); wr8(ram, list + 0x13, 1);
                wr16(ram, list + 0x14, 0x8000);
                wr32(ram, rec + 0x0C, list);
            }
        } catch (const std::exception&) {
        }
    }
}

} // namespace

DIFF_TEST(transition_pump, "fn_001A6270 vs t4r::fight::transition_pump_76 (randomized save-state fighters)") {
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
        wr32(ram, 0x35601C, ctx.rng.range(0, 1) ? u32(ctx.rng.range(0, 3)) : 0u);
        if (ctx.rng.chance(0.35)) { // demo mode sometimes: it gates demo_bit and the walks
            wr32(ram, 0x2A8BF8, 9);
            wr32(ram, 0x357D38, 4);
        }
        // The demo_bit slot bits (0x40 << i), forced to a random value (set AND clear): the
        // capture's own bits are set, so an OR-only fuzz would never hide the root motion.
        wr32(ram, 0x3579E0,
             (rd32(ram, 0x3579E0) & ~0xC0u) | u32(ctx.rng.range(0, 3) * 0x40));
        fuzz_fighter(ctx.rng, ram, rd32(ram, 0x2A9420));
        fuzz_fighter(ctx.rng, ram, rd32(ram, 0x2A9424));
        const s32 count = s32(fight::fighter_count(ram));
        for (s32 k = 0; k < count; k++)
            fuzz_fighter(ctx.rng, ram, fight::fighter_at(ram, 0) + u32(k) * 0xF20);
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
            ee.call(0x001A6270, {}, 2'000'000'000);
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
        const fight::Ret r = fight::dispatch(ram, 0x001A6270, nullptr, 0);
        ctx.check(!r.declined, "iteration " + std::to_string(it) + ": the port declined a state the original ran");
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < kCompareEnd && ndiff < 8; a += 4) {
            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ram, a);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a) + " orig " + hex32(o) + " ours " + hex32(m);
        }
        ctx.check(ndiff == 0,
                  "iteration " + std::to_string(it) + first + " (" + std::to_string(ndiff) + " words)");
        ctx.sample();
    }
    if (skipped)
        ctx.note(std::to_string(skipped) +
                 " iterations skipped (original trapped on fuzzed state)");
}

} // namespace t4r::diff
