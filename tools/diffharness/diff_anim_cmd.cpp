// Differential tests for the animation command processor 0x2259D0 (t4r::fight::anim_cmd_step) and the
// reaction processor 0x226370 (t4r::fight::reaction_step), on the user's own fight save state
// (T4R_FIGHT_STATE; game data, never committed; skipped without it). The fighters come from the state;
// what the routines read is randomized: the state words, the flag bytes, the u16 command stream and the
// mode. Facts only (docs/specs/anim_cmd.md). The unported callees 0x2256B0 and 0x2254F8 run as originals
// in the interpreter, with the port's RAM synced in and the callee's writes synced back.

#include "harness.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <vector>

#include "fight/dispatch.h"
#include "fight/frame.h"
#include "base/ee_float.h"

namespace t4r::diff {
namespace {

Ee* s_ee = nullptr;
bool s_dbg = false;  // T4R_ANIM_DBG=1: log the callee call sequence of both runs

// The unported callees: sync the port's RAM into the interpreter, run the original callee below the
// port's frame, and sync its writes back into the port's RAM.
fight::Ret sync_outside(std::span<u8> r, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, u32 sp) {
    s_ee->write_bytes(0, {r.data(), u32(r.size())});
    std::vector<Arg> args;
    for (u32 i = 0; i < n; i++)
        args.push_back(Arg::integer(s64(s32(a[i]))));
    for (u32 i = 0; i < nf; i++)
        args.push_back(Arg::fbits(f[i]));
    const CallResult res = s_ee->call_nested(addr, args, sp);
    s_ee->read_bytes(0, r.data(), u32(r.size()));
    return fight::Ret{res.v0.lo, res.f0, false};
}

// The port's call hook: ported callees run as ports on the port's RAM, the rest through sync_outside.
u32 port_call(std::span<u8> r, u32 addr, const u32* a, u32 n) {
    if (s_dbg) {
        std::fprintf(stderr, "  port call %06x", addr);
        for (u32 i = 0; i < n; i++)
            std::fprintf(stderr, " a%u=%08x", i, a[i]);
        std::fprintf(stderr, "\n");
    }
    return u32(fight::dispatch(r, addr, a, n).v0);
}

// Re-arming HLE log of one callee during the original's run: log the args, run the original nested.
void dbg_wrap(Ee& ee, u32 addr) {
    ee.hle(addr, [addr](Ee& e) {
        std::fprintf(stderr, "  orig call %06x a0=%08x a1=%08x a2=%08x\n", addr, u32(e.a(0)),
                     u32(e.a(1)), u32(e.a(2)));
        const u32 sp = e.g32(29);
        e.unhle(addr);
        e.call_nested(addr, {Arg::integer(e.a(0)), Arg::integer(e.a(1)), Arg::integer(e.a(2))}, sp);
        dbg_wrap(e, addr);
    }, "dbg");
}

// Randomizes the fighter fields the two processors read, keeping every pointer the state gave.
void fuzz_fighter(Rng& r, std::span<u8> ram, u32 x, u32 scratch) {
    auto pick = [&](std::initializer_list<u32> v) {
        return *(v.begin() + size_t(r.range(0, int(v.size()) - 1)));
    };
    wr32(ram, x + 0x44, pick({0, 1, 5, 6, 0x10, 0x16, 0x17, 0x20, u32(r.range(0, 0x30))}));
    wr32(ram, x + 0x4C, pick({0, 6, 1, 2, 3, u32(r.range(0, 0x100))}));
    wr16(ram, x + 0x94, u16(pick({0, 1, 2, 8, 9, 10, u32(r.range(0, 20))})));
    wr16(ram, x + 0x152, u16(pick({0, 0xC, 0xD, 0x16, 0x17, 0x20, 0x21, u32(r.range(0, 0x30))})));
    wr16(ram, x + 0x14C, u16(pick({0, 1, u32(r.range(0, 0x100))})));
    wr8(ram, x + 0x170, u8(pick({0, 0xA, u32(r.range(0, 255))})));
    for (u32 off : {0x19Bu, 0x254u, 0x256u, 0x257u, 0x258u, 0x25Fu, 0x262u, 0x263u, 0x264u, 0x266u})
        wr8(ram, x + off, u8(pick({0, 1, u32(r.range(0, 255))})));
    wr8(ram, x + 0x18B, u8(r.range(0, 255)));
    for (u32 off : {0x6BCu, 0xEF4u, 0xEF8u, 0xEFCu, 0xF00u, 0xF04u})
        wr32(ram, x + off, pick({0, 1, 2, 4, 8, u32(r.range(0, 0x1000))}));
    const u32 rec = rd32(ram, x + 0xC0);
    if (rec == 0)
        return;
    wr8(ram, rec + 0x1D, u8(pick({0, 1, u32(r.range(0, 255))})));
    wr8(ram, rec + 0x2C, u8(pick({0, 1, u32(r.range(0, 255))})));
    wr8(ram, rec + 0x30, u8(pick({0, 1, 2, 3, 10, u32(r.range(0, 255))})));
    const bool bias = r.chance(0.06);  // rare: walk the second-block and the case 2/3 gates open
    if (bias) {
        wr32(ram, x + 0x4C, 0);   // the state gate takes its 0x170 word branch
        wr16(ram, x + 0x94, 1);
        wr32(ram, x + 0x6BC, 1);
        wr32(ram, x + 0xEF8, 0);
        wr32(ram, x + 0xF00, 0);
        wr16(ram, x + 0x14C, 0);
        wr16(ram, x + 0x152, 1);
        wr8(ram, x + 0x170, 1);
        wr8(ram, x + 0x257, 1);
        wr8(ram, x + 0x25F, 1);
        wr8(ram, x + 0x266, 1);
        wr32(ram, x + 0x44, 6);
    }
    if (r.chance(0.75)) {  // a fresh command stream: one to three commands, then the terminator
        wr32(ram, rec + 0x20, scratch);
        const int ncmd = r.range(0, 3);
        for (int k = 0; k < ncmd; k++) {
            const u32 op = u32(r.range(0, 10));  // 9 and up take the counted, und dispatched path
            wr16(ram, scratch + 2 * k, u16((op << 12) | u32(r.range(0, 4))));
        }
        if (bias && ncmd > 0)
            wr16(ram, scratch, (2u << 12) | u32(r.range(0, 4)));  // case 2 through the seven gates
        wr16(ram, scratch + 2 * ncmd, 0xFFFF);
    } else if (r.chance(0.5))
        wr32(ram, rec + 0x20, 0);  // the no-stream tail
}
// Loads the state, resets the interpreter onto it and hands back the live RAM.
bool load_state(DiffContext& ctx, std::vector<u8>& state) {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(state.data()), std::streamsize(state.size())))
        return false;
    return true;
}

void start_iteration(DiffContext& ctx, const std::vector<u8>& state) {
    ctx.ee.reset();
    ctx.ee.clear_hle();
    std::memcpy(ctx.ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
    s_ee = &ctx.ee;
}

} // namespace

DIFF_TEST(anim_cmd_step, "fn_002259D0 vs t4r::fight::anim_cmd_step (randomized save-state fighters)") {
    std::vector<u8> state(Ee::kRamSize);
    if (!load_state(ctx, state)) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::min(ctx.iterations, 2000);
    s_dbg = std::getenv("T4R_ANIM_DBG") != nullptr;
    std::vector<u8> ours(Ee::kRamSize), orig(Ee::kRamSize);
    int skipped = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        start_iteration(ctx, state);
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = rd32(ram, 0x2A9428 + 4 * u32(r.range(0, 1)));
        u32 other = rd32(ram, 0x2A9428 + 4 * u32(1 - r.range(0, 1)));
        if (r.chance(0.1))
            other = 0;  // the no-opponent paths
        fuzz_fighter(r, ram, f, 0x1FE0000 + 0x40 * u32(it % 40));
        if (other != 0)
            fuzz_fighter(r, ram, other, 0x1FE0000 + 0x40 * u32(39 - it % 40));
        wr32(ram, 0x2A8BF8, u32(r.range(0, 10)));  // the mode
        wr32(ram, 0x35601C, r.chance(0.5) ? u32(r.range(0, 4)) : u32(r.range(0, 0x100)));
        for (u32 q = 0x1CCA948; q < 0x1CCA960; q += 4)
            wr32(ram, q, r.chance(0.5) ? 0u : u32(r.range(0, 0x1000)));
        const u32 flag = u32(r.range(0, 1));
        if (s_dbg) {
            std::fprintf(stderr, "it %d f=%06x other=%06x flag=%u mode=%u\n", it, f, other, flag,
                         rd32(ram, 0x2A8BF8));
            const u32 rec = rd32(ram, f + 0xC0), st = rd32(ram, rec + 0x20);
            std::fprintf(stderr, "  rec=%06x stream=%06x first=%04x cmd0=%04x cmd1=%04x cmd2=%04x\n",
                         rec, st, st ? rd16(ram, st) : 0xFFFFu, st ? rd16(ram, st) : 0u,
                         st ? rd16(ram, st + 2) : 0u, st ? rd16(ram, st + 4) : 0u);
                for (u32 c : {0x186BC8u, 0x2001A0u, 0x20E038u, 0x224038u, 0x2240B8u, 0x2248A0u,
                              0x224BA8u, 0x2254F8u, 0x225530u, 0x2256B0u, 0x226DE0u, 0x2A2538u})
                    dbg_wrap(ee, c);
        }
        if (const char* dv = std::getenv("T4R_ACS_DUMP");
            dv && std::atoi(dv) == it) {  // one-shot: the exact fuzzed input of one iteration
            std::ofstream out("/work/build/acs_dump.bin", std::ios::binary);
            out.write(reinterpret_cast<const char*>(ram.data()), std::streamsize(ram.size()));
            std::fprintf(stderr, "dump it %d: f=%06x other=%06x flag=%u\n", it, f, other, flag);
        }

        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        std::string what_orig;
        try {
            ee.call(0x002259D0, {Arg::ptr(f), Arg::ptr(other), Arg::integer(s64(s32(flag)))});
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {  // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), Ee::kRamSize);
        fight::dispatch_set_outside(sync_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);
        std::string what_port;
        try {
            fight::anim_cmd_step(std::span<u8>(ours), f, other, flag, port_call);
        } catch (const std::exception& ex) {
            what_port = ex.what();
        }
        ctx.check(what_port.empty(), "iteration " + std::to_string(it) + " port trap: " + what_port);
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < 0x1FF0000; a += 4) {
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
}

DIFF_TEST(reaction_step, "fn_00226370 vs t4r::fight::reaction_step (randomized save-state fighters)") {
    std::vector<u8> state(Ee::kRamSize);
    if (!load_state(ctx, state)) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::min(ctx.iterations, 2000);
    s_dbg = std::getenv("T4R_ANIM_DBG") != nullptr;
    std::vector<u8> ours(Ee::kRamSize), orig(Ee::kRamSize);
    int skipped = 0;
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        start_iteration(ctx, state);
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 f = rd32(ram, 0x2A9428 + 4 * u32(r.range(0, 1)));
        u32 other = rd32(ram, 0x2A9428 + 4 * u32(1 - r.range(0, 1)));
        if (r.chance(0.1))
            other = 0;  // the no-opponent paths
        fuzz_fighter(r, ram, f, 0x1FE0000 + 0x40 * u32(it % 40));
        if (other != 0)
            fuzz_fighter(r, ram, other, 0x1FE0000 + 0x40 * u32(39 - it % 40));
        wr32(ram, 0x2A8BF8, r.chance(0.8) ? 9u : u32(r.range(0, 10)));  // the mode, mostly 9
        wr32(ram, 0x35601C, r.chance(0.5) ? u32(r.range(0, 4)) : u32(r.range(0, 0x100)));
        for (u32 base : {0x1CCA948u, 0x1CCA954u}) {  // the two queue pairs: small counts, a cmd
            wr32(ram, base, r.chance(0.3) ? 0u : u32(r.range(1, 3)));
            wr32(ram, base + 4, r.chance(0.3) ? 0u : u32(r.range(1, 3)));
            const u32 cmds[4] = {0x7000, 0x700C, 0x700D, 0x700F};
            const u32 cmd = r.chance(0.8) ? cmds[u32(r.range(0, 3))] : u32(r.range(0, 0xFFFF));
            wr16(ram, base + 8, u16(cmd));
        }
        if (s_dbg) {
            std::fprintf(stderr, "it %d f=%06x other=%06x mode=%u\n", it, f, other,
                         rd32(ram, 0x2A8BF8));
            for (u32 x : {f, other})
                if (x)
                    std::fprintf(stderr,
                                 "  x=%06x 3C=%04x 19B=%02x 256=%02x 257=%02x 152=%04x "
                                 "EF4=%x EFC=%x 4C=%x\n",
                                 x, rd16(ram, x + 0x3C), rd8(ram, x + 0x19B), rd8(ram, x + 0x256),
                                 rd8(ram, x + 0x257), rd16(ram, x + 0x152), rd32(ram, x + 0xEF4),
                                 rd32(ram, x + 0xEFC), rd32(ram, x + 0x4C));
            for (u32 q = 0x1CCA948; q < 0x1CCA960; q += 4)
                std::fprintf(stderr, "  q%06x=%x", q, rd32(ram, q));
            std::fprintf(stderr, "\n");
            for (u32 c : {0x186BC8u, 0x2001A0u, 0x20E038u, 0x224038u, 0x2240B8u, 0x2248A0u,
                          0x224BA8u, 0x2254F8u, 0x225530u, 0x2256B0u, 0x226DE0u, 0x2A2538u})
                dbg_wrap(ee, c);
        }
        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        if (s_dbg) {
            const u32 blk = rd32(ByteSpan(ram), 0x304B94);
            std::fprintf(stderr, "  pre: lcg@%06x=%08x 3569D8=%08x\n", blk + 0x58,
                         rd32(ByteSpan(ram), blk + 0x58), rd32(ByteSpan(ram), 0x3569D8));
        }
        std::string what_orig;
        try {
            ee.call(0x00226370, {Arg::ptr(f), Arg::ptr(other)});
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {  // the randomized state trapped the original: not a port failure
            ++skipped;
            continue;
        }
        std::memcpy(orig.data(), ram.data(), Ee::kRamSize);
        fight::dispatch_set_outside(sync_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);
        std::string what_port;
        try {
            fight::reaction_step(std::span<u8>(ours), f, other, port_call);
        } catch (const std::exception& ex) {
            what_port = ex.what();
        }
        ctx.check(what_port.empty(), "iteration " + std::to_string(it) + " port trap: " + what_port);
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < 0x1FF0000; a += 4) {
            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ByteSpan(ours), a);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a) + " orig " + hex32(o) + " ours " + hex32(m);
            if (ndiff <= 16)
                std::fprintf(stderr, "  it %d diff @%06x orig %08x ours %08x\n", it, a, o, m);
        }
        ctx.check(ndiff == 0, "iteration " + std::to_string(it) + first + " (" +
                                  std::to_string(ndiff) + " words)");
    }
    if (skipped)
        ctx.note(std::to_string(skipped) + " iterations skipped (original trapped on fuzzed state)");
}

DIFF_TEST(end_pose_apply, "fn_00207B80 vs t4r::fight::end_pose_apply (randomized save-state blocks)") {
    std::vector<u8> state(Ee::kRamSize);
    if (!load_state(ctx, state)) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a fight EE RAM image");
        return;
    }
    ctx.iterations = std::min(ctx.iterations, 2000);
    s_dbg = std::getenv("T4R_ANIM_DBG") != nullptr;
    std::vector<u8> ours(Ee::kRamSize), orig(Ee::kRamSize);
    auto flt = [](Rng& r) {
        if (r.chance(0.06))
            return 0x7F7FFFFFu;  // huge: the squares overflow, the rsqrt sums reach zero
        return r.chance(0.3) ? 0u : u32(r.range(0, 0x43000000));
    };
    int skipped = 0;
    const auto in_ram = [](u32 a, u32 n) { return a + n <= 0x1FF0000u; };
    for (int it = 0; it < ctx.iterations; ++it) {
        Rng& r = ctx.rng;
        Ee& ee = ctx.ee;
        start_iteration(ctx, state);
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        const u32 id = r.chance(0.7) ? u32(r.range(0, 1)) : u32(r.range(0, 3));
        const u32 B = 0x1B21790u + 0x50 * id;
        const u32 quad = 0x1FD0000u + 0x40 * u32(it % 40);
        for (u32 k = 0; k < 4; ++k)
            wr32(ram, quad + 4 * k, flt(r));
        wr32(ram, 0x357D38,
             r.chance(0.1) ? 6u : (r.chance(0.85) ? 9u : u32(r.range(0, 10))));  // flow_mode
        wr32(ram, B + 0x14, r.chance(0.2) ? 0u : u32(r.range(0, 13)));  // the A count
        for (u32 k : {0x18u, 0x1Au, 0x1Cu})  // the per-fp counts (inline u16 at B+0x18)
            wr16(ram, B + k, u16(r.chance(0.2) ? 0 : r.range(0, 8)));
        for (u32 i = 0; i < 3; ++i) {  // the §5.5 flags and their vectors
            wr32(ram, 0x1B21870u + 12 * id + 4 * i, r.chance(0.4) ? 1u : 0u);
            for (u32 k = 0; k < 3; ++k)
                wr32(ram, 0x1B21890u + 0x30 * id + 0x10 * i + 4 * k, flt(r));
        }
        for (u32 k = 0; k < 3; ++k)  // the §5.6 record and its apply flag
            wr32(ram, 0x1B21850u + 16 * id + 4 * k, flt(r));
        wr32(ram, 0x357970u + 4 * id, r.chance(0.5) ? 1u : 0u);
        const u32 A = rd32(ram, B + 0x08);
        for (u32 i = 0; i < 13 && A != 0 && in_ram(A, 0x30 * 13); ++i)  // the A records' read fields
            for (u32 k : {0x10u, 0x14u, 0x18u, 0x20u, 0x24u})
                wr32(ram, A + 0x30 * i + k, flt(r));
        const u32 bb = rd32(ram, B + 0x0C);
        for (u32 j = 0; j < 0x40 && bb != 0 && in_ram(bb, 0x40 * 0x40); ++j) {  // weights, parents
            wr32(ram, bb + 0x40 * j + 0x38, flt(r));
            wr16(ram, bb + 0x40 * j + 0x3E, u16(r.range(0, 4)));
        }
        for (u32 fp = 0; fp < 3; ++fp) {  // the bone index arrays, kept inside the records
            const u32 idx = rd32(ram, B + 0x20 + 4 * fp);
            for (u32 j = 0; j < 8 && idx != 0 && in_ram(idx, 16); ++j)
                wr16(ram, idx + 2 * j, u16(r.range(0, 0x3F)));
        }
        if (s_dbg)
            std::fprintf(stderr, "it %d id=%u B=%06x mode=%u n=%u cnt=%04x/%04x/%04x\n", it, id, B,
                         rd32(ram, 0x357D38), rd32(ram, B + 0x14), rd16(ram, B + 0x18),
                         rd16(ram, B + 0x1A), rd16(ram, B + 0x1C));

        std::memcpy(ours.data(), ram.data(), Ee::kRamSize);
        std::string what_orig;
        try {
            ee.call(0x00207B80, {Arg::integer(s64(s32(id))), Arg::ptr(quad)});
        } catch (const std::exception& ex) {
            what_orig = ex.what();
        }
        if (!what_orig.empty()) {  // the randomized state trapped the original: not a port failure
            ++skipped;
            if (s_dbg) std::fprintf(stderr, "[skip] it %d orig trap: %s\n", it, what_orig.c_str());
            continue;
        }
        std::memcpy(orig.data(), ram.data(), Ee::kRamSize);
        fight::dispatch_set_outside(sync_outside);
        fight::dispatch_set_sp(Ee::kStackTop - 0x20);
        std::string what_port;
        try {
            fight::end_pose_apply(std::span<u8>(ours), id, quad, port_call);
        } catch (const std::exception& ex) {
            what_port = ex.what();
        }
        ctx.check(what_port.empty(), "iteration " + std::to_string(it) + " port trap: " + what_port);
        if (s_dbg) {
            std::fprintf(stderr, "  id=%u quad=%06x q=%08x,%08x,%08x,%08x n=%u cnts=%04x,%04x,%04x\n",
                         id, quad, rd32(ByteSpan(orig), quad), rd32(ByteSpan(orig), quad + 4),
                         rd32(ByteSpan(orig), quad + 8), rd32(ByteSpan(orig), quad + 0xC),
                         rd32(ByteSpan(orig), B + 0x14), rd16(ByteSpan(orig), B + 0x18),
                         rd16(ByteSpan(orig), B + 0x1A), rd16(ByteSpan(orig), B + 0x1C));
            std::fprintf(stderr, "  ram0=%08x resid=%04x,%04x,%04x\n", rd32(ByteSpan(orig), 0),
                         rd16(ByteSpan(orig), id), rd16(ByteSpan(orig), id + 2),
                         rd16(ByteSpan(orig), id + 4));
            for (u32 fp = 0; fp < 3; fp++) {
                const u32 idxp = rd32(ByteSpan(orig), B + 0x20 + 4 * fp);
                std::fprintf(stderr, "  fp%u idx=%06x:", fp, idxp);
                for (u32 j = 0; j < 8 && in_ram(idxp, 16); ++j)
                    std::fprintf(stderr, " %04x", rd16(ByteSpan(orig), idxp + 2 * j));
                std::fprintf(stderr, "\n");
            }
            const u32 bb0 = rd32(ByteSpan(orig), B + 0x0C);
            const u32 n20 = rd32(ByteSpan(orig), B + 0x04);
            for (u32 j = 0; j < 0x14 && in_ram(n20, 0x50); ++j)
                std::fprintf(stderr, "  n2+%02x: o=%08x m=%08x\n", 4 * j,
                             rd32(ByteSpan(orig), n20 + 4 * j), rd32(ByteSpan(ours), n20 + 4 * j));
            for (u32 fp = 0; fp < 3; fp++) {
                const u32 idxp = rd32(ByteSpan(orig), B + 0x20 + 4 * fp);
                if (!in_ram(idxp, 16))
                    continue;
                for (u32 j = 0; j < rd16(ByteSpan(orig), B + 0x18 + 2 * fp) && j < 8; ++j) {
                    const u32 bone = bb0 + rd16(ByteSpan(orig), idxp + 2 * j) * 0x40;
                    if (!in_ram(bone, 0x40))
                        continue;
                    std::fprintf(stderr, "  fp%u j%u bone=%06x 38o=%08x 38m=%08x\n", fp, j, bone,
                                 rd32(ByteSpan(orig), bone + 0x38), rd32(ByteSpan(ours), bone + 0x38));
                }
            }
            for (u32 j = 0; j < 0x40 && in_ram(bb0, 0x40 * 0x40); ++j)
                if (rd32(ByteSpan(orig), bb0 + 0x40 * j + 0x30) != rd32(ByteSpan(ours), bb0 + 0x40 * j + 0x30))
                    std::fprintf(stderr, "  bone%02x 30: o=%08x m=%08x\n", j,
                                 rd32(ByteSpan(orig), bb0 + 0x40 * j + 0x30),
                                 rd32(ByteSpan(ours), bb0 + 0x40 * j + 0x30));
        }
        u32 ndiff = 0;
        std::string first;
        for (u32 a = 0; a < 0x1FF0000; a += 4) {
            const u32 o = rd32(ByteSpan(orig), a), m = rd32(ByteSpan(ours), a);
            if (o == m)
                continue;
            if (!ndiff++)
                first = " first @" + hex32(a) + " orig " + hex32(o) + " ours " + hex32(m);
            if (ndiff <= 16)
                std::fprintf(stderr, "  it %d diff @%06x orig %08x ours %08x\n", it, a, o, m);
        }
        ctx.check(ndiff == 0, "iteration " + std::to_string(it) + first + " (" +
                                  std::to_string(ndiff) + " words)");
    }
    if (skipped)
        ctx.note(std::to_string(skipped) + " iterations skipped (original trapped on fuzzed state)");
}

} // namespace t4r::diff
