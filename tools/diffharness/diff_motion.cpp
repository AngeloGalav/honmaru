// Differential tests for the root-motion step's routines (core/fight/motion.cpp,
// docs/specs/root_motion.md). Each port runs as its table entry through fight::dispatch, at the
// interpreter's own stack depth, so the callees it reaches by address run as their ports.
// Synthetic objects, no game data.

#include "harness.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <vector>

#include "fight/dispatch.h"
#include "fight/motion.h"
#include "ps2float.h"

namespace t4r::diff {

namespace {

constexpr u32 kObj = 0x100000;
constexpr u32 kSnap = 0x2000000;

u32 unit(Rng& r) { return ps2f::from_host(float(r.range(-1000, 1000)) / 1000.0f); }

// A unit quaternion (x, y, z, w) at a.
void quat(Ee& ee, Rng& r, u32 a) {
    float q[4], n = 0;
    for (float& v : q) {
        v = float(r.range(-1000, 1000)) / 1000.0f;
        n += v * v;
    }
    n = n > 0 ? std::sqrt(n) : 1.0f;
    for (u32 i = 0; i < 4; i++)
        ee.w32(a + 4 * i, ps2f::from_host(n > 0 ? q[i] / n : (i == 3 ? 1.0f : 0.0f)));
}

fight::Ret no_outside(std::span<u8>, u32 addr, const u32*, u32, const u32*, u32, u32) {
    throw std::runtime_error("unported callee " + hex32(addr));
}

std::vector<u8> snap(Ee& ee) {
    std::vector<u8> ram(kSnap);
    ee.read_bytes(0, ram.data(), ram.size());
    return ram;
}

} // namespace

DIFF_TEST(motion_relevel, "fn_00185168 vs t4r::fight::motion_relevel") {
    ctx.iterations = std::min(ctx.iterations, 2000);
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0; a < 0x30; a += 4)
            ee.w32(kObj + a, unit(r));
        for (u32 q : {0x30u, 0x40u, 0x50u})
            quat(ee, r, kObj + q);
        if (r.chance(0.2)) // a near-level rotation: |m11| under the threshold
            for (u32 i = 0; i < 4; i++)
                ee.w32(kObj + 0x30 + 4 * i, ps2f::from_host(i == 0 ? 0.7071f : i == 3 ? 0.7071f : 0.0f));
        const u32 mode = r.chance(0.2) ? 1u : u32(r.range(0, 3));
        std::vector<u8> ours = snap(ee);
        const CallResult o = ee.call(0x00185168, {Arg::ptr(kObj), Arg::integer(mode)});
        fight::dispatch_set_outside(no_outside);
        fight::dispatch_set_sp(Ee::kStackTop);
        const u32 a[2] = {kObj, mode};
        const fight::Ret p = fight::dispatch(ours, 0x185168, a, 2);
        ctx.sample();
        ctx.expect_eq(u64(o.v0.lo & 0xFFFFFFFF), u64(p.v0 & 0xFFFFFFFF), [&] { return "return"; });
        for (u32 x = kObj; x < kObj + 0x60; x += 4)
            ctx.expect_eq(u64(ee.r32(x)), u64(rd32(ByteSpan(ours), x)), [&] { return "obj @" + hex32(x); });
    }
}

// Synthetic motions: random payload words (every code, repeat and operand path), the frame count,
// block offsets and segment table kept inside the buffer. Both sides decode the same RAM.
DIFF_TEST(motion_frame_values, "fn_00185320 vs t4r::fight::motion_frame_values") {
    ctx.iterations = std::min(ctx.iterations, 3000);
    constexpr u32 kMotion = 0x100000, kTypes = 0x130000, kDst = 0x140000;
    for (int it = 0; it < ctx.iterations; ++it) {
        ctx.ee.reset();
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        for (u32 a = 0; a < 0x20000; a += 4)
            ee.w32(kMotion + a, r.u32_());
        const u32 nframes = u32(r.range(1, 80));
        ee.w16(kMotion, u16(nframes));
        const s32 n = r.chance(0.05) ? s32(r.range(0x2F0, 0x310)) : s32(r.range(0, 0x45));
        ee.w32(0x357BAC, u32(s32(r.range(2, 0x200))));
        ee.w32(0x357BB0, u32(s32(r.range(2, 0x400))));
        const u32 table = u32(r.range(0x400, 0x600));
        ee.w32(0x357BB4, table);
        for (u32 sgi = 0; sgi < 8; sgi++) // segment starts, in words
            ee.w16(kMotion + 2 * (sgi + table / 2), u16(r.range(0x400, 0x8000)));
        for (u32 c = 0; c < 0x110; c++)
            ee.w16(kTypes + 2 * c, u16(r.range(0, 13)));
        for (u32 a = 0; a < 0x620; a += 4)
            ee.w32(kDst + a, r.u32_());
        const s32 frame = r.chance(0.1) ? s32(r.range(-3, 0)) : s32(r.range(0, s64(nframes) + 2));
        std::vector<u8> ours = snap(ee);
        const CallResult o = ee.call(0x00185320, {Arg::ptr(kDst), Arg::ptr(kMotion), Arg::ptr(kTypes),
                                                  Arg::integer(frame), Arg::integer(n)});
        const u32 v = fight::motion_frame_values(ours, kDst, kMotion, kTypes, frame, n);
        ctx.sample();
        ctx.expect_eq(u64(o.v0.lo & 0xFFFFFFFF), u64(v), [&] { return "return"; });
        for (u32 a = kDst; a < kDst + 0x620; a += 4)
            ctx.expect_eq(u64(ee.r32(a)), u64(rd32(ByteSpan(ours), a)), [&] {
                return "dst @" + hex32(a) + " frame " + std::to_string(frame) + " n " + std::to_string(n);
            });
    }
}

// A synthetic 23-channel motion (random payload; the segment starts kept near the motion so the
// sub-stream walk stays in RAM), sampled at integer and fractional times, under each branch of the
// single/blend choice. Compares the 23 records and the global value buffers.
namespace {

void sample_case(DiffContext& ctx, bool relevel) {
    constexpr u32 kMotion = 0x100000, kObj = 0x120000, kOut = 0x130000, kValues = 0x2D96A0;
    Ee& ee = ctx.ee;
    Rng& r = ctx.rng;
    ee.reset();
    for (u32 a = 0; a < 0x4000; a += 4)
        ee.w32(kMotion + a, r.u32_());
    const u32 n = u32(r.range(2, 40));
    ee.w16(kMotion, u16(n));
    for (u32 sg = 0; sg < 16; sg++)
        ee.w16(kMotion + 0x116 + 2 * sg, u16(r.range(0x80, 0x1000)));
    for (u32 a = 0; a < 0x200; a += 4)
        ee.w32(kObj + a, r.u32_());
    ee.w32(kObj + 0x4C, u32(r.range(0, 9)));
    static const u32 kG[] = {0x2DFC44, 0x2DFC84, 0x2DFC04, 0};
    ee.w32(0x2DFBBC, kG[r.range(0, 3)]);
    for (u32 a = 0; a < 0x170; a += 4)
        ee.w32(kOut + a, r.u32_());
    const float base = float(r.range(0, s64(n) + 1));
    const float frac = r.chance(0.3) ? 0.0f : r.chance(0.2) ? 0.000001f * float(r.range(0, 20))
                                                             : float(r.range(0, 9999)) / 10000.0f;
    const u32 t = ps2f::from_host(base + frac);
    const u32 mode = r.chance(0.3) ? 1u : 0u;
    std::vector<u8> ours = snap(ee);
    const u32 fn = relevel ? 0x1852E0 : 0x184D30;
    const CallResult o = ee.call(fn, {Arg::ptr(kMotion), Arg::ptr(kOut), Arg::ptr(kObj),
                                      Arg::integer(mode), Arg::fbits(t)});
    fight::dispatch_set_outside(no_outside);
    fight::dispatch_set_sp(Ee::kStackTop);
    const u32 a[4] = {kMotion, kOut, kObj, mode};
    const u32 f[1] = {t};
    const fight::Ret p = fight::dispatch(ours, fn, a, 4, f, 1);
    ctx.sample();
    if (relevel)
        ctx.expect_eq(u64(o.v0.lo & 0xFFFFFFFF), u64(p.v0 & 0xFFFFFFFF), [&] { return "return"; });
    for (u32 x = kOut; x < kOut + 0x170; x += 4)
        ctx.expect_eq(u64(ee.r32(x)), u64(rd32(ByteSpan(ours), x)),
                      [&] { return "out @" + hex32(x) + " t=" + hex32(t); });
    for (u32 x = kValues; x < kValues + 0xC00; x += 4)
        ctx.expect_eq(u64(ee.r32(x)), u64(rd32(ByteSpan(ours), x)), [&] { return "values @" + hex32(x); });
}

} // namespace

DIFF_TEST(motion_sample, "fn_00184D30 vs t4r::fight::motion_sample") {
    ctx.iterations = std::min(ctx.iterations, 600);
    for (int it = 0; it < ctx.iterations; ++it)
        sample_case(ctx, false);
}

DIFF_TEST(motion_sample_relevel, "fn_001852E0 vs t4r::fight::motion_sample_relevel") {
    ctx.iterations = std::min(ctx.iterations, 300);
    for (int it = 0; it < ctx.iterations; ++it)
        sample_case(ctx, true);
}

// A synthetic bank: a few motions with random payloads (segment starts kept near each motion),
// random channel types, sampled at integer and fractional times. Also the odd-bank and
// short-header refusals and out-of-range entries.
DIFF_TEST(motion_decode, "fn_001856B8 vs t4r::fight::motion_decode") {
    ctx.iterations = std::min(ctx.iterations, 600);
    constexpr u32 kBank = 0x100000, kOut = 0x130000, kValues = 0x2D96A0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Ee& ee = ctx.ee;
        Rng& r = ctx.rng;
        ee.reset();
        for (u32 a = 0; a < 0x10000; a += 4)
            ee.w32(kBank + a, r.u32_());
        const u32 m = u32(r.range(1, 4)), ch = r.chance(0.05) ? 0u : u32(r.range(1, 30));
        ee.w16(kBank + 2, u16(m));
        ee.w16(kBank + 4, u16(ch));
        ee.w16(kBank + 6, u16(r.chance(0.1) ? ch + 1 : r.range(0, s64(ch))));
        for (u32 e = 0; e < m; e++) {
            const u32 off = 0x1000 + 0x3000 * e + (r.chance(0.1) ? 1 : 0);
            ee.w32(kBank + 8 + 4 * e, off);
            const u32 mot = kBank + (off & ~1u);
            ee.w16(mot, u16(r.range(2, 40)));
            for (u32 sg = 0; sg < 3; sg++)
                ee.w16(mot + 12 * ch + 2 + 2 * sg, u16(r.range(0x40 + 6 * ch, 0x1000)));
        }
        for (u32 i = 0; i < ch; i++)
            ee.w16(kBank + 8 + 4 * m + 2 * i, u16(r.range(0, 13)));
        for (u32 a = 0; a < 0x200; a += 4)
            ee.w32(kOut + a, r.u32_());
        const u32 bank = kBank + (r.chance(0.05) ? 2 : 0) + (r.chance(0.03) ? 1 : 0);
        const s32 entry = r.chance(0.1) ? s32(r.range(-2, 6)) : s32(r.range(0, s64(m) - 1));
        const float frac = r.chance(0.3) ? 0.0f : float(r.range(0, 9999)) / 10000.0f;
        const u32 t = ps2f::from_host(float(r.range(0, 30)) + frac);
        std::vector<u8> ours = snap(ee);
        const CallResult o = ee.call(0x1856B8, {Arg::ptr(kOut), Arg::ptr(bank), Arg::integer(u32(entry)),
                                                Arg::fbits(t)});
        fight::dispatch_set_outside(no_outside);
        fight::dispatch_set_sp(Ee::kStackTop);
        const u32 a[3] = {kOut, bank, u32(entry)};
        const u32 f[1] = {t};
        const fight::Ret p = fight::dispatch(ours, 0x1856B8, a, 3, f, 1);
        ctx.sample();
        ctx.expect_eq(u64(o.v0.lo & 0xFFFFFFFF), u64(p.v0 & 0xFFFFFFFF), [&] { return "return"; });
        for (u32 x = kOut; x < kOut + 0x200; x += 4)
            ctx.expect_eq(u64(ee.r32(x)), u64(rd32(ByteSpan(ours), x)),
                          [&] { return "out @" + hex32(x) + " t=" + hex32(t); });
        for (u32 x = kValues; x < kValues + 0xC00; x += 4)
            ctx.expect_eq(u64(ee.r32(x)), u64(rd32(ByteSpan(ours), x)), [&] { return "values @" + hex32(x); });
        for (u32 x = 0x357BAC; x < 0x357BB8; x += 4)
            ctx.expect_eq(u64(ee.r32(x)), u64(rd32(ByteSpan(ours), x)), [&] { return "global @" + hex32(x); });
    }
}

// The root-motion step on the user's own fight save state (T4R_FIGHT_STATE; game data, never
// committed; skipped without it), with the fields it branches on randomized. The original runs whole
// in the interpreter; the port runs on the same snapshot with its unported callees run as the
// originals, nested at its frame. All RAM below the stack is compared.
namespace {
Ee* s_motion_ee = nullptr;
fight::Ret motion_nested(std::span<u8>, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    for (u32 i = 0; i < nf; i++)
        args.push_back(Arg::fbits(f[i]));
    const CallResult r = s_motion_ee->call_nested(addr, args, sp);
    return fight::Ret{r.v0.lo, r.f0, false};
}
u32 fb(float v) { return ps2f::from_host(v); }
} // namespace

DIFF_TEST(root_motion_step, "fn_001833D0 vs t4r::fight::root_motion_step (save-state fighters)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::min(ctx.iterations, 300);
    constexpr u32 kCompareEnd = 0x1F00000;
    std::vector<u8> orig(kCompareEnd);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = rd32(ram, 0x2A9420 + 4 * r.range(0, 1));
        if (r.chance(0.5))
            wr8(ram, f + 0x198, u8(r.range(1, 255)));
        if (r.chance(0.4))
            wr8(ram, f + 0x181, u8(r.range(0, 3)));
        if (r.chance(0.5)) {
            wr32(ram, f + 0xE74, r.chance(0.8) ? 1u : 0u);
            wr32(ram, f + 0xE90, u32(r.range(-2, 30)));
            wr32(ram, f + 0xE98, u32(r.range(0, 30)));
            for (u32 k = 0; k < 3; k++)
                wr32(ram, f + 0xE7C + 4 * k, fb(r.uniform(-300, 300)));
            wr16(ram, f + 0x31C, u16(r.chance(0.5) ? 0 : r.range(1, 5)));
        }
        if (r.chance(0.3))
            wr32(ram, f + 0xCC, u32(r.range(0, 0x20000)));
        if (r.chance(0.3))
            wr32(ram, f + 0xDC0, u32(r.range(-2, 5)));
        for (u32 off : {0xCu, 0xEu, 0x10u, 0x7Eu})
            if (r.chance(0.3))
                wr16(ram, f + off, u16(r.range(0, 0xFFFF)));
        if (r.chance(0.2))
            wr32(ram, rd32(ram, f + 0xC0) + 0x28, rd32(ram, rd32(ram, f + 0xC0) + 0x28) ^ 0x08000000u);
        const std::vector<u8> base(ram.begin(), ram.end());
        ee.call(0x1833D0, {Arg::ptr(f)}, 400'000'000);
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), base.size());
        s_motion_ee = &ee;
        fight::dispatch_set_outside(motion_nested);
        fight::dispatch_set_sp(Ee::kStackTop);
        const u32 a[1] = {f};
        fight::dispatch(ram, 0x1833D0, a, 1);
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 8; x += 4) {
            const u32 o = rd32(ByteSpan(orig), x), p = rd32(ram, x);
            if (o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "ram @" + hex32(x) + " f=" + hex32(f); });
            }
        }
    }
}

// Both fighters' motion step on the save state, `all` 0 or 1 (0 asks 0x215E60 per fighter); the
// hooked-object path is forced on in some iterations by pointing 0x2DFBBC at 0x2DFC18.
DIFF_TEST(fighters_motion_tick, "fn_00197EE0 vs t4r::fight::fighters_motion_tick (save state)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> state(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::min(ctx.iterations, 40);
    constexpr u32 kCompareEnd = 0x1F00000;
    std::vector<u8> orig(kCompareEnd);
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        for (u32 side = 0; side < 2; side++) {
            const u32 f = rd32(ram, 0x2A9420 + 4 * side);
            if (r.chance(0.5))
                wr8(ram, f + 0x198, u8(r.range(1, 255)));
            if (r.chance(0.3))
                wr8(ram, f + 0x181, u8(r.range(0, 3)));
        }
        const u32 all = r.chance(0.5) ? 1u : 0u;
        const std::vector<u8> base(ram.begin(), ram.end());
        ee.call(0x197EE0, {Arg::integer(all)}, 2'000'000'000);
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), base.size());
        s_motion_ee = &ee;
        fight::dispatch_set_outside(motion_nested);
        fight::dispatch_set_sp(Ee::kStackTop);
        const u32 a[1] = {all};
        fight::dispatch(ram, 0x197EE0, a, 1);
        ctx.sample();
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 8; x += 4) {
            const u32 o = rd32(ByteSpan(orig), x), p = rd32(ram, x);
            if (o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "ram @" + hex32(x) + " all=" + std::to_string(all); });
            }
        }
    }
}

} // namespace t4r::diff
