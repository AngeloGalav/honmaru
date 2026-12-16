// Differential tests for the contact phase's hit steps (src/fight/contact.cpp, docs/specs/contact.md),
// the movement phase's fighter step and attachment triggers (docs/specs/attachments.md) and the pose
// drivers (src/fight/pose_drivers.cpp, docs/specs/pose_drivers.md).
//
// They run on the user's save state (T4R_FIGHT_STATE, a fight EE RAM image read at run time; skipped
// without one) with the fields each routine reads randomised. The original runs whole; then the port
// runs on the same snapshot through fight::dispatch, its unported callees as the originals, nested.
// All RAM below the stack is compared.

#include "harness.h"

#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <vector>

#include "fight/contact.h"
#include "fight/dispatch.h"
#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kCompareEnd = 0x1F00000;
constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;
Ee* s_ee = nullptr;

fight::Ret nested(std::span<u8>, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    for (u32 i = 0; i < nf; i++)
        args.push_back(Arg::fbits(f[i]));
    const CallResult r = s_ee->call_nested(addr, args, sp);
    return fight::Ret{r.v0.lo, r.f0, false};
}

bool load_state(DiffContext& ctx, std::vector<u8>& state) {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    state.resize(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return false;
    }
    return true;
}

using Setup = std::function<std::vector<u32>(std::span<u8> ram, Rng& r)>;

// Runs `addr` as the original and as its port from the same randomised state, `iters` times.
void run(DiffContext& ctx, u32 addr, int iters, const Setup& setup) {
    std::vector<u8> state;
    if (!load_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, iters);
    std::vector<u8> orig(kCompareEnd);
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        // The stack region starts zeroed: records with unwritten bytes (frame_spine.md §4.1) then read
        // zero in the original, as T4R writes them.
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);
        // As in the whole-frame test: the routines that hand on stack records with unwritten bytes get
        // their frame zeroed on entry (frame_spine.md §4.1), the size read from their prologue.
        for (u32 at : {0x1A4510u, 0x1A5DA8u, 0x24E268u, 0x23BFF8u, 0x269180u}) {
            u32 frame = 0;
            for (u32 k = 0; k < 16 && !frame; k++) {
                const u32 w = ee.r32(at + 4 * k);
                if ((w >> 16) == 0x27BD && s16(w) < 0)
                    frame = u32(-s32(s16(w)));
            }
            ee.probe(at, [frame](Ee& e) { std::memset(e.host_ptr(e.g32(29) - frame, frame), 0, frame); });
        }
        const std::vector<u32> a = setup(ram, ctx.rng);
        const std::vector<u8> base(ram.begin(), ram.end());
        std::vector<Arg> args;
        for (u32 v : a)
            args.push_back(Arg::integer(s64(s32(v))));
        ee.call(addr, args, 2'000'000'000);
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), base.size());
        s_ee = &ee;
        fight::dispatch_set_outside(nested);
        fight::dispatch_set_sp(Ee::kStackTop);
        fight::dispatch(ram, addr, a.data(), u32(a.size()));
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 8; x += 4) {
            const u32 o = rd32(ByteSpan(orig), x), p = rd32(ram, x);
            if (o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "ram @" + hex32(x) + " iter " + std::to_string(it); });
            }
        }
    }
}

u32 fb(float v) { return ps2f::from_host(v); }

// Game mode: as captured, the demo playback (demo_active), or mode 7 (the move-request gate).
void random_mode(std::span<u8> ram, Rng& r) {
    const double p = double(r.range(0, 99)) / 100.0;
    if (p < 0.4) {
        wr32(ram, 0x2A8BF8, 9);
        wr32(ram, 0x357D38, 4);
    } else if (p < 0.6) {
        wr32(ram, 0x2A8BF8, 7);
        wr32(ram, 0x2AF20C, r.chance(0.5) ? 1u : 0u);
    }
}

// The roster: none, or P0/P1 again (fighter_at(0) = P0, stride 0xF20 makes P1 the second).
void random_roster(std::span<u8> ram, Rng& r) {
    if (r.chance(0.4))
        return;
    wr32(ram, 0x3560E0, u32(r.range(1, 2)));
    wr32(ram, 0x2A9428, rd32(ram, kP0));
}

// A fighter's hit slots and the fields fighter_damage reads (contact.md §3).
void random_hits(std::span<u8> ram, Rng& r, u32 f, u32 other) {
    for (u32 i = 0; i < 2; i++) {
        const u32 s = f + 0x544 + 0x30 * i;
        if (r.chance(0.4))
            continue;
        wr32(ram, s + 0, other);
        for (u32 k = 4; k < 0x10; k += 4)
            wr32(ram, s + k, u32(r.range(-3000, 3000)));
        for (u32 k = 0x14; k < 0x1A; k += 2)
            wr16(ram, s + k, u16(r.range(-500, 500)));
        wr32(ram, s + 0x1C, fb(r.uniform(-2, 2)));
        wr32(ram, s + 0x20, u32(r.range(0, 4)));
        wr16(ram, s + 0x24, u16(r.chance(0.3) ? r.range(0x14, 0x16) : r.range(0, 40)));
        wr16(ram, s + 0x26, u16(r.chance(0.5) ? 0 : r.range(-3, 12)));
        wr8(ram, s + 0x28, r.chance(0.8) ? 1 : 0);
        for (u32 k = 0x29; k < 0x30; k++)
            wr8(ram, s + k, r.chance(0.3) ? 1 : 0);
    }
    wr8(ram, f + 0x254, r.chance(0.6) ? 1 : 0);
    wr8(ram, f + 0x255, r.chance(0.25) ? 1 : 0);
    wr8(ram, f + 0x264, r.chance(0.15) ? 1 : 0);
    static const u32 kinds[] = {0, 0, 0, 6, 3, 4, 5, 1, 7};
    wr32(ram, f + 0x4C, kinds[r.range(0, 8)]);
    if (r.chance(0.3))
        wr32(ram, f + 0x6BC, u32(r.range(-0x50000, 0)));
    else if (r.chance(0.6))
        wr32(ram, f + 0x6BC, u32(r.range(1, 0xB00000)));
    if (r.chance(0.2))
        wr32(ram, f + 0x6C0, u32(r.range(0, 0x600000)));
    static const u16 t27e[] = {0, 1, 0x3A, 0x3B, 0x3C, 0xFFFE, 0xFFFF};
    wr16(ram, f + 0x27E, t27e[r.range(0, 6)]);
    wr8(ram, f + 0x27D, u8(r.chance(0.5) ? r.range(0x7D, 0x80) : r.range(0, 10)));
    if (r.chance(0.2))
        wr32(ram, 0x356074, 1);
    if (r.chance(0.2))
        wr32(ram, 0x356084, 1);
}

} // namespace

DIFF_TEST(contact_hit_tests, "fn_001A6DC0 vs t4r::fight::contact_hit_tests (save state)") {
    run(ctx, 0x1A6DC0, 200, [](std::span<u8> ram, Rng& r) {
        random_mode(ram, r);
        random_roster(ram, r);
        for (u32 slot : {kP0, kP1}) {
            const u32 f = rd32(ram, slot);
            wr8(ram, f + 0x170, u8(r.chance(0.5) ? 10 : r.range(0, 12)));
            wr8(ram, f + 0x19D, u8(r.chance(0.8) ? r.range(0, 1) : 2));
            wr16(ram, f + 0x2E6, u16(r.range(0, 1)));
            wr8(ram, f + 0x19B, r.chance(0.7) ? 1 : 0);
            wr32(ram, f + 0x4C, r.chance(0.5) ? 6u : 0u);
            if (r.chance(0.3))
                wr32(ram, f + 0x6BC, u32(r.range(-2, 2)));
            if (r.chance(0.3)) {
                const u32 rec = rd32(ram, f + 0xC0);
                wr32(ram, rec + 0x28, rd32(ram, rec + 0x28) ^ 0x40000u);
            }
        }
        return std::vector<u32>{};
    });
}

namespace {
std::vector<u32>* g_pairs = nullptr;
u32 pair_hook(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) {
    if (addr == 0x1A5A48) {
        g_pairs->push_back(a[0]);
        g_pairs->push_back(a[1]);
        return 0;
    }
    return fight::hook_call_f(ram, addr, a, n, f, nf);
}
} // namespace

// The pairs the driver hands to hit_confirm (0x1A5A48, replaced by a logger on both sides), in order.
DIFF_TEST(contact_hit_pairs, "fn_001A6DC0 vs t4r::fight::contact_hit_tests (hit_confirm call log)") {
    std::vector<u8> state;
    if (!load_state(ctx, state))
        return;
    ctx.iterations = std::min(ctx.iterations, 400);
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        random_mode(ram, r);
        random_roster(ram, r);
        for (u32 slot : {kP0, kP1}) {
            const u32 f = rd32(ram, slot);
            wr8(ram, f + 0x170, u8(r.chance(0.5) ? 10 : r.range(0, 12)));
            wr8(ram, f + 0x19D, u8(r.chance(0.8) ? r.range(0, 1) : 2));
            wr16(ram, f + 0x2E6, u16(r.range(0, 1)));
            wr8(ram, f + 0x19B, r.chance(0.7) ? 1 : 0);
            wr32(ram, f + 0x4C, r.chance(0.5) ? 6u : 0u);
            if (r.chance(0.5))
                wr32(ram, f + 0x6BC, u32(r.range(-1, 1)));
            if (r.chance(0.3)) {
                const u32 rec = rd32(ram, f + 0xC0);
                wr32(ram, rec + 0x28, rd32(ram, rec + 0x28) ^ 0x40000u);
            }
        }
        const std::vector<u8> base(ram.begin(), ram.end());
        std::vector<u32> orig_pairs, port_pairs;
        g_pairs = &orig_pairs;
        ee.hle(0x1A5A48, [](Ee& e) {
            g_pairs->push_back(u32(e.a(0)));
            g_pairs->push_back(u32(e.a(1)));
            e.set_v0(0);
        });
        ee.call(0x1A6DC0, {}, 2'000'000'000);
        ee.clear_hle();
        std::memcpy(ram.data(), base.data(), base.size());
        g_pairs = &port_pairs;
        s_ee = &ee;
        fight::dispatch_set_outside(nested);
        fight::dispatch_set_sp(Ee::kStackTop);
        fight::contact_hit_tests(ram, pair_hook);
        g_pairs = nullptr;
        ctx.sample();
        ctx.expect_eq(u64(orig_pairs.size()), u64(port_pairs.size()), [&] { return "pair count, iter " + std::to_string(it); });
        for (size_t i = 0; i < std::min(orig_pairs.size(), port_pairs.size()); i++)
            ctx.expect_eq(u64(orig_pairs[i]), u64(port_pairs[i]), [&] { return "pair word " + std::to_string(i); });
    }
}

DIFF_TEST(contact_damage, "fn_001A6CA0 vs t4r::fight::contact_damage (save state)") {
    run(ctx, 0x1A6CA0, 60, [](std::span<u8> ram, Rng& r) {
        random_mode(ram, r);
        random_roster(ram, r);
        const u32 p0 = rd32(ram, kP0), p1 = rd32(ram, kP1);
        random_hits(ram, r, p0, p1);
        random_hits(ram, r, p1, p0);
        for (u32 f : {p0, p1}) {
            wr8(ram, f + 0x265, u8(r.range(0, 1)));
            wr16(ram, f + 0x298, u16(r.range(0, 100)));
        }
        return std::vector<u32>{};
    });
}

DIFF_TEST(fighter_damage, "fn_001A5DA8 vs t4r::fight::fighter_damage (save state)") {
    run(ctx, 0x1A5DA8, 120, [](std::span<u8> ram, Rng& r) {
        random_mode(ram, r);
        const u32 side = u32(r.range(0, 1));
        const u32 f = rd32(ram, kP0 + 4 * side), o = rd32(ram, kP1 - 4 * side);
        random_hits(ram, r, f, o);
        wr8(ram, rd32(ram, kP0) + 0x19D, u8(r.range(0, 1)));
        wr16(ram, f + 0x29A, u16(r.range(-2, 2)));
        for (u32 k = 0; k < 3; k++)
            wr32(ram, f + 0xE00 + 4 * k, fb(r.uniform(-30000, 30000)));
        return std::vector<u32>{f};
    });
}

DIFF_TEST(hit_effects, "fn_001A4510 vs t4r::fight::hit_effects (save state)") {
    run(ctx, 0x1A4510, 120, [](std::span<u8> ram, Rng& r) {
        random_mode(ram, r);
        const u32 side = u32(r.range(0, 1));
        const u32 f = rd32(ram, kP0 + 4 * side), o = rd32(ram, kP1 - 4 * side);
        random_hits(ram, r, f, o);
        wr32(ram, f + 0x20, fb(r.uniform(-7, 7)));
        const u32 slot = f + 0x544 + 0x30 * u32(r.range(0, 1));
        const u32 d = r.chance(0.3) ? u32(r.range(0, 0x30000)) : u32(r.chance(0.3) ? r.range(0x14, 0x16) : r.range(-5, 40));
        return std::vector<u32>{f, slot, d};
    });
}

// The attachment entries armed on the fighters' current records; the objects are scratch records
// in the free RAM above the program's data, zeroed but for their transform pointer.
void random_attachments(std::span<u8> ram, Rng& r) {
    for (u32 side = 0; side < 2; side++) {
        const u32 f = rd32(ram, kP0 + 4 * side);
        const u32 rec = rd32(ram, f + 0xC0);
        if (r.chance(0.8)) {
            const u8 trig = u8(r.chance(0.1) ? 0 : r.range(1, 40));
            wr8(ram, rec + 0x30, trig);
            if (r.chance(0.7))
                wr16(ram, f + 0x94, trig);
        }
        wr32(ram, f + 0x20, fb(r.chance(0.2) ? (r.chance(0.5) ? 3.14159274f : -3.14159274f) : r.uniform(-7, 7)));
        for (u32 k = 0; k < 4; k++) {
            const u32 e = f + 0x110 + 0xC * k;
            const u32 obj = 0x1E80000 + 0x1000 * (4 * side + k);
            for (u32 q = 0; q < 0x100; q += 4)
                wr32(ram, obj + q, 0);
            wr32(ram, obj + 0x6C, obj + 0x800);
            wr16(ram, e + 0, u16(r.range(0, 0xFFFF)));
            wr16(ram, e + 2, u16(r.range(-0x8000, 0x7FFF)));
            wr32(ram, e + 4, obj);
            wr32(ram, e + 8, r.chance(0.3) ? 0u : (r.chance(0.8) ? rec : rec + 0x34));
        }
    }
}

DIFF_TEST(attachment_triggers, "fn_001B94E8 vs t4r::fight::attachment_triggers (save state)") {
    run(ctx, 0x1B94E8, 200, [](std::span<u8> ram, Rng& r) {
        random_attachments(ram, r);
        return std::vector<u32>{};
    });
}

DIFF_TEST(fighter_step, "fn_001B0C00 vs t4r::fight::fighter_step (save state)") {
    run(ctx, 0x1B0C00, 30, [](std::span<u8> ram, Rng& r) {
        random_roster(ram, r);
        random_attachments(ram, r);
        return std::vector<u32>{};
    });
}

DIFF_TEST(skeleton_eval, "fn_00183170 vs t4r::fight::skeleton_eval (save state)") {
    run(ctx, 0x183170, 30, [](std::span<u8> ram, Rng& r) {
        const u32 f = rd32(ram, kP0 + 4 * u32(r.range(0, 1)));
        wr32(ram, f + 0xE74, r.chance(0.6) ? 1u : 0u);
        wr32(ram, f + 0xE88, fb(r.uniform(-1.5f, 1.5f)));
        if (r.chance(0.2))
            wr32(ram, 0x2DFBBC, 0x2DFC18);
        return std::vector<u32>{f};
    });
}

DIFF_TEST(world_matrices, "fn_00182B08 vs t4r::fight::world_matrices (save state)") {
    run(ctx, 0x182B08, 30, [](std::span<u8> ram, Rng& r) {
        const u32 f = rd32(ram, kP0 + 4 * u32(r.range(0, 1)));
        for (u32 k = 0; k < 0x40; k += 4)
            if (r.chance(0.3))
                wr32(ram, f + 0xDD0 + k, fb(r.uniform(-2, 2)));
        return std::vector<u32>{f};
    });
}

} // namespace t4r::diff
