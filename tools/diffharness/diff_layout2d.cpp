// Differential tests for the 2D layout engine (core/fight/layout2d.cpp, docs/specs/layout2d.md) on a front-end
// capture (T4R_FIGHT_STATE: main_menu, options_menu or title_press_start hold the menu layouts). Besides RAM,
// they compare what goes to the GS. The original's register writes, picture uploads and sprites are taken
// from probes on its packet builders (layout2d.md §4); the port's come from its sink. Its DMA kicks are
// stubbed.

#include "harness.h"
#include "state_run.h"

#include <algorithm>
#include <cstring>
#include <sstream>

#include "fight/dispatch.h"
#include "fight/frame.h"
#include "fight/layout2d.h"
#include "fight/records_page.h"
#include "fight/theater.h"
#include "ps2float.h"

namespace t4r::diff {

namespace {

using fight::LayoutGsCmd;

constexpr u32 kCompareEnd = 0x1F00000;

u32 fb(float v) { return ps2f::from_host(v); }

std::string show(const LayoutGsCmd& c) {
    std::ostringstream o;
    if (c.kind == LayoutGsCmd::kPicture)
        o << "picture " << hex32(u32(c.value));
    else if (c.kind == LayoutGsCmd::kReg)
        o << "reg " << int(c.reg) << " = " << std::hex << c.value;
    else {
        o << "sprite";
        for (int k = 0; k < 20; k++)
            o << (k % 4 ? "," : " ") << std::hex << c.q[k];
    }
    return o.str();
}

bool same(const LayoutGsCmd& a, const LayoutGsCmd& b) {
    return a.kind == b.kind && a.reg == b.reg && a.value == b.value && std::memcmp(a.q, b.q, sizeof a.q) == 0;
}

// The original's GS traffic, from probes (layout2d.md §4).
void record_original(Ee& ee, std::vector<LayoutGsCmd>& out) {
    auto reg = [&out](u32 at, u8 r) {
        return std::make_pair(at, [&out, r](Ee& e) { out.push_back({LayoutGsCmd::kReg, r, e.a(0), {}}); });
    };
    for (auto [at, fn] : {reg(0x1D6F80, 0x48), reg(0x1D6F10, 0x43), reg(0x1D6EB0, 0x09), reg(0x1D6E50, 0x07),
                          reg(0x1D6FF0, 0x15)})
        ee.add_probe(at, fn);
    ee.add_probe(0x1DCDD0, [&out](Ee& e) { out.push_back({LayoutGsCmd::kPicture, 0, u32(e.a(0)), {}}); });
    ee.add_probe(0x1D938C, [&out](Ee& e) { // 0x1D92B0's accept point: s1, s2 corners, s3 colour, s4, s5 UV
        LayoutGsCmd c{LayoutGsCmd::kSprite, 0, 0, {}};
        const u32 at[5] = {e.g32(19), e.g32(20), e.g32(17), e.g32(21), e.g32(18)};
        for (int q = 0; q < 5; q++)
            for (int k = 0; k < 4; k++)
                c.q[4 * q + k] = s32(e.r32(at[q] + 4 * u32(k)));
        out.push_back(c);
    });
    ee.add_probe(0x1D9410, [&out](Ee& e) {
        const u32 n = e.g32(4), buf = e.g32(5);
        for (u32 i = 0; i < n && i < 256; i++) {
            LayoutGsCmd c{LayoutGsCmd::kSprite, 0, 0, {}};
            for (u32 k = 0; k < 20; k++)
                c.q[k] = s32(e.r32(buf + 0x50 * i + 4 * k));
            out.push_back(c);
        }
    });
    ee.add_probe(0x1D7060, [&out](Ee& e) { out.push_back({LayoutGsCmd::kReg, u8(e.a(0)), e.a(1), {}}); });
    ee.add_probe(0x1D9568, [&out](Ee& e) { // a sprite of one colour (all in range here)
        LayoutGsCmd c{LayoutGsCmd::kFlat, 0, 0, {}};
        const u32 at[3] = {e.g32(6), e.g32(4), e.g32(5)};
        for (int q = 0; q < 3; q++)
            for (int k = 0; k < 4; k++)
                c.q[8 * q + k] = s32(e.r32(at[q] + 4 * u32(k)));
        out.push_back(c);
    });
    ee.hle(0x1803B0, [](Ee&) {}, "dma_send");
}

using Setup = std::function<StateArgs(std::span<u8> ram, Rng& r)>;

// Runs `addr` as the original and as its port from the same randomised capture, comparing RAM below the stack,
// the result and the GS traffic.
void run_gs(DiffContext& ctx, u32 addr, int iters, const Setup& setup, bool menus = true) {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    if (menus && (rd32(ByteSpan(state), fight::kMenuBlock + 0x14) == 0 || rd32(ByteSpan(state), fight::kFrameList + 0x28) == 0)) {
        ctx.note("skipped: the capture has no menu layouts (main_menu, options_menu, title_press_start do)");
        return;
    }
    const int n = std::min(ctx.iterations, iters);
    std::vector<u8> orig(kCompareEnd);
    size_t items = 0, sprites = 0;
    for (int it = 0; it < n; ++it) {
        Ee& ee = ctx.ee;
        ee.reset();
        ee.clear_hle();
        ee.clear_probes();
        ee.syscall_nop = true;
        std::memcpy(ee.host_ptr(0, Ee::kRamSize), state.data(), state.size());
        std::span<u8> ram(ee.host_ptr(0, Ee::kRamSize), Ee::kRamSize);
        std::memset(ram.data() + kCompareEnd, 0, Ee::kRamSize - kCompareEnd);
        const StateArgs sa = setup(ram, ctx.rng);
        const std::vector<u8> base(ram.begin(), ram.end());
        // 0x27C550 hands on stack bytes it never writes (its UV quads' words 2..3): its frame starts zeroed
        // in the original, as the port writes them (frame_spine.md §4.1).
        auto zero_frames = [](Ee& e) {
            e.add_probe(0x27C550, [](Ee& x) { std::memset(x.host_ptr(x.g32(29) - 0xB0, 0xB0), 0, 0xB0); });
        };
        std::vector<Arg> args;
        for (u32 v : sa.ints)
            args.push_back(Arg::integer(s64(s32(v))));
        for (u32 v : sa.floats)
            args.push_back(Arg::fbits(v));
        std::vector<LayoutGsCmd> want, got;
        record_original(ee, want);
        zero_frames(ee);
        const CallResult oc = ee.call(addr, args, 400'000'000);
        const u32 orig_f0 = ee.fpr[0];
        std::memcpy(orig.data(), ram.data(), kCompareEnd);
        std::memcpy(ram.data(), base.data(), base.size());
        // The port's run: its own GS traffic goes to the sink; the original routines it calls (the unported ones,
        // and the inputs it declines) are recorded by the same probes, into the same stream, in order.
        ee.clear_probes();
        ee.clear_hle();
        record_original(ee, got);
        zero_frames(ee);
        use_nested_outside(ee);
        fight::layout_set_sink(&got);
        const fight::Ret pr = fight::dispatch(ram, addr, sa.ints.data(), u32(sa.ints.size()), sa.floats.data(),
                                              u32(sa.floats.size()));
        fight::layout_set_sink(nullptr);
        if (const fight::Port* port = fight::find_port(addr)) {
            if (port->result == fight::Result::integer)
                ctx.expect_eq(u64(u32(oc.v0.lo)), u64(u32(pr.v0)), [&] { return "v0 iter " + std::to_string(it); });
            else if (port->result == fight::Result::real)
                ctx.expect_eq(u64(orig_f0), u64(pr.f0), [&] { return "f0 iter " + std::to_string(it); });
        }
        ctx.sample();
        // The shapes of 3 or 4 corners have no probe: draw_builders checks them, in the display list.
        std::erase_if(got, [](const LayoutGsCmd& c) { return c.kind == LayoutGsCmd::kShape; });
        items += want.size();
        for (const LayoutGsCmd& c : want)
            sprites += c.kind == LayoutGsCmd::kSprite;
        {
            ctx.check(got.size() == want.size(), "iter " + std::to_string(it) + ": " + std::to_string(got.size()) +
                                                     " GS items, the original " + std::to_string(want.size()));
            for (size_t i = 0; i < std::min(got.size(), want.size()); i++)
                if (!same(got[i], want[i])) {
                    ctx.check(false, "iter " + std::to_string(it) + " item " + std::to_string(i) + ": port " +
                                         show(got[i]) + " / original " + show(want[i]));
                    break;
                }
        }
        u32 bad = 0;
        for (u32 x = 0; x < kCompareEnd && bad < 8; x += 4) {
            const u32 o = rd32(ByteSpan(orig), x), p = rd32(ram, x);
            if (o != p) {
                ++bad;
                ctx.expect_eq(u64(o), u64(p), [&] { return "ram @" + hex32(x) + " iter " + std::to_string(it); });
            }
        }
    }
    ctx.note(hex32(addr) + ": " + std::to_string(items) + " GS items compared, " + std::to_string(sprites) + " sprites");
}

// An object of one of the captures' lists.
u32 random_object(std::span<u8> ram, Rng& r) {
    static const u32 kLists[3] = {0, fight::kFrameList, fight::kPanelList};
    u32 list = 0;
    s32 n = 0;
    for (s32 k = r.range(0, 2), tries = 0; n <= 0 && tries < 3; k = (k + 1) % 3, tries++) { // a capture may have an empty list
        list = kLists[k] ? kLists[k] : rd32(ram, fight::kMenuBlock + 0x14);
        n = list ? s32(rd32(ram, list + 0x28)) : 0;
    }
    if (n <= 0)
        throw std::runtime_error("no layout object in this capture");
    return rd32(ram, list + 0x30 + 4 * u32(r.range(0, n - 1)));
}

// Moves, scales and recolours an object so the draw meets strips, clipping, fades and the other types.
void shake_object(std::span<u8> ram, Rng& r, u32 o) {
    if (r.chance(0.5))
        wr32(ram, o + 0x40, fb(float(r.uniform(-700, 700))));
    if (r.chance(0.3))
        wr32(ram, o + 0x44, fb(float(r.uniform(-500, 500))));
    if (r.chance(0.3))
        // Shrunk or mirrored only: the original's frame holds 9 strips (576 px), and some objects are wider.
        wr32(ram, o + 0x10, fb(float(r.uniform(0.3, 1.0) * (r.chance(0.3) ? -1 : 1))));
    if (r.chance(0.2))
        wr32(ram, o + 0x48, fb(float(r.uniform(-1000, 100))));
    if (r.chance(0.5))
        wr32(ram, o + 0x5C, r.chance(0.2) ? 0u : fb(float(r.uniform(0, 1.5))));
    if (r.chance(0.15))
        wr16(ram, o + 0x52, 0);
    // Projections 0..2 only: any other value leaves vf4..vf7 stale in the original, its corners saturate and its
    // strip loop runs past its frame. The port declines those.
    if (r.chance(0.2))
        wr32(ram, o + 0x58, u32(r.range(0, 2)));
    if (r.chance(0.15)) {
        static const u32 kTypes[] = {0, 1, 2, 11, 0xFFFFFFFFu};
        wr32(ram, o, kTypes[r.range(0, 4)]);
    }
    if (r.chance(0.3)) { // the first group's first primitive's colour
        const u32 p = rd32(ram, o + 0x68);
        for (u32 k = 0; k < 4; k++)
            wr32(ram, p + 0x20 + 4 * k, fb(float(r.uniform(-0.2, 2.5))));
    }
    if (r.chance(0.3)) { // its render state
        const u32 st = rd32(ram, rd32(ram, o + 0x64) + 8);
        wr32(ram, st, r.chance(0.5) ? 1u : 0u);
        wr32(ram, st + 4, u32(r.range(0, 9)));
        wr32(ram, st + 0x10, r.chance(0.5) ? 1u : 0u);
        wr32(ram, st + 0x14, r.chance(0.5) ? 1u : 0u);
    }
}

void shake_globals(std::span<u8> ram, Rng& r) {
    if (r.chance(0.5))
        wr32(ram, 0x3573DC, u32(r.range(0, 9)));
    if (r.chance(0.3))
        wr32(ram, 0x357D38, u32(r.range(0, 14)));
    if (r.chance(0.3))
        wr32(ram, 0x357D44, r.chance(0.5) ? 8u : u32(r.range(0, 10)));
    if (r.chance(0.3))
        wr32(ram, 0x2A8BF8, u32(r.range(0, 11)));
    if (r.chance(0.5))
        wr32(ram, 0x3573D8, u32(r.range(-1, 6)));
    if (r.chance(0.2)) // the view's row 1 y: the scale's sign
        wr32(ram, fight::kLayoutView + 0x14, fb(float(r.uniform(-2, 2))));
}

} // namespace

DIFF_TEST(layout_draw, "fn_00236EB8/236018 vs t4r::fight::layout_draw (menu capture)") {
    run_gs(ctx, 0x236EB8, 120, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_globals(ram, r);
        const u32 o = random_object(ram, r);
        shake_object(ram, r, o);
        return {{o}, {}};
    });
}

DIFF_TEST(layout_frame, "fn_0024CC60 (the menu frame) vs t4r::fight::menu_frame (menu capture)") {
    run_gs(ctx, 0x24CC60, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_globals(ram, r);
        for (u32 i = 0; i < 2; i++)
            if (r.chance(0.5))
                shake_object(ram, r, rd32(ram, fight::kFrameList + 0x30 + 4 * i));
        return {{}, {r.chance(0.2) ? 0u : fb(float(r.uniform(0, 1.2)))}};
    });
}

DIFF_TEST(pause_page_draw, "fn_002723C8 (the pause menu) vs t4r::fight::pause_page_draw (a paused fight's RAM)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    if (rd32(ByteSpan(state), 0x2A8BF8) == 7) {
        ctx.note("skipped: practice loads another page, without these objects");
        return;
    }
    run_gs(ctx, 0x2723C8, 90, [](std::span<u8> ram, Rng& r) -> StateArgs {
        const u32 page = u32(r.range(0, 2)), list = rd32(ram, 0x1E346B4), n = rd32(ram, list + 0x28);
        ram[0x1E346B9] = u8(!r.chance(0.05));
        wr32(ram, 0x1E346D8, page == 1), wr32(ram, 0x1E346D4, page == 2);
        ram[0x1E346EC] = u8(r.range(0, 2));
        wr32(ram, 0x357670, u32(r.range(0, 1)));
        wr32(ram, 0x357678, u32(r.range(0, 1))), wr32(ram, 0x357674, u32(r.range(0, 1)));
        if (r.chance(0.3))
            wr32(ram, 0x2A8BF8, u32(r.range(0, 9)));
        for (u32 i = 0; i < n; i++)
            if (r.chance(0.3))
                wr16(ram, rd32(ram, list + 0x30 + 4 * i) + 0x52, u16(r.range(0, 1)));
        return {{}, {}};
    });
}

DIFF_TEST(fight_windows, "fn_0024C6F0 (the fight's menus) vs t4r::fight::fight_windows (a paused fight's RAM)") {
    run_gs(ctx, 0x24C6F0, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        wr32(ram, 0x3573AC, r.chance(0.7)), wr32(ram, 0x3573B0, r.chance(0.9));
        if (r.chance(0.5))
            wr32(ram, 0x3573D8, u32(r.range(-1, 6)));
        for (u32 w = 0x1CE5D20; w < 0x1CE5E10; w += 0x50) {
            if (rd32(ram, w + 0x24) == 0 || rd32(ram, w + 0x20) == 0)
                continue;
            wr32(ram, w + 0x44, 1);
            if (r.chance(0.5))
                wr32(ram, w + 0xC, u32(r.range(0, 8)));
            if (r.chance(0.5))
                wr32(ram, w + 0x18, u32(r.range(0, 5)));
            if (r.chance(0.3))
                wr32(ram, w + 0x38, u32(r.range(-1, 1)));
        }
        return {{}, {}};
    });
}

DIFF_TEST(layout_panels, "fn_0024CDE8 (the side panels) vs t4r::fight::menu_panels (menu capture)") {
    run_gs(ctx, 0x24CDE8, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_globals(ram, r);
        const u32 list = rd32(ram, fight::kMenuBlock + 0x14);
        const u32 a = r.chance(0.8) ? fight::layout_find(ram, list, 5) : 0u;
        const u32 b = r.chance(0.8) ? fight::layout_find(ram, list, 7) : 0u;
        if (r.chance(0.3))
            shake_object(ram, r, fight::layout_find(ram, fight::kPanelList, 6));
        return {{a, b}, {fb(float(r.uniform(0, 1.2)))}};
    });
}

DIFF_TEST(layout_main_menu, "fn_0027D310 (the main menu) vs t4r::fight::menu_main (menu capture)") {
    run_gs(ctx, 0x27D310, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_globals(ram, r);
        if (r.chance(0.2))
            wr32(ram, 0x357724, u32(r.range(1, 3)));
        const s32 n = s32(rd32(ram, 0x357894));
        if (r.chance(0.6))
            wr32(ram, 0x36C288, u32(r.range(0, n - 1)));
        if (r.chance(0.4))
            wr32(ram, 0x357720, u32(r.range(-1, n)));
        for (u32 k = 0; k < 11; k++)
            if (r.chance(0.3))
                wr32(ram, 0x1E37470 + 4 * k, u32(r.range(-2, 3)));
        if (r.chance(0.3)) // the entries' "needs two pads" bytes
            for (s32 i = 0; i < n; i++)
                ram[0x36C150 + 0x1C * u32(i) + 5] = u8(r.chance(0.5) ? 1 : 0);
        return {{}, {}};
    });
}

DIFF_TEST(menu_modes, "fn_0027D8B0 (the list of modes) vs t4r::fight::menu_modes_draw (menu capture)") {
    run_gs(ctx, 0x27D8B0, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_globals(ram, r);
        wr32(ram, 0x1CD07A0, 0x1CD07A8);
        wr32(ram, 0x357724, r.chance(0.9) ? 1u : u32(r.range(0, 3)));
        wr32(ram, 0x36C288, u32(r.range(0, 4)));
        wr32(ram, 0x357720, u32(r.range(0, 4)));
        for (u32 k = 0; k < 11; k++)
            wr32(ram, 0x1E37470 + 4 * k, r.chance(0.7) ? 0u : u32(r.range(-2, 3)));
        return {{}, {}};
    });
}

DIFF_TEST(menu_notice, "fn_0027D000 (the menu's notice) vs t4r::fight::menu_notice_draw (menu capture)") {
    run_gs(ctx, 0x27D000, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_globals(ram, r);
        wr32(ram, 0x1CD07A0, 0x1CD07A8);
        wr32(ram, 0x357724, r.chance(0.95) ? 3u : u32(r.range(0, 3)));
        for (u32 k = 0; k < 0x40; k += 4)
            wr32(ram, 0x1E374A0 + k, u32(r.range(0, 640)));
        wr32(ram, 0x1E374E0, u32(r.range(0, 2)));
        wr32(ram, 0x1E374E4, u32(16 * r.range(0, 16)));
        wr32(ram, 0x1E374E8, u32(r.range(0, 16)));
        return {{}, {}};
    });
}

DIFF_TEST(force_panel, "fn_00262640 (Tekken Force's panel) vs t4r::fight::force_panel_draw (a Tekken Force capture)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    const u32 force = rd32(ByteSpan(state), 0x357468);
    if (force == 0 || force >= kCompareEnd || rd32(ByteSpan(state), 0x2A8BF8) != 9) {
        ctx.note("skipped: not a Tekken Force state");
        return;
    }
    run_gs(ctx, 0x262640, 200, [](std::span<u8> ram, Rng& r) -> StateArgs {
        const u32 force = rd32(ram, 0x357468), one = rd32(ram, 0x2A9420), two = rd32(ram, 0x2A9424);
        if (r.chance(0.3))
            ram[one + 0x19D] ^= 1, ram[two + 0x19D] ^= 1;
        wr32(ram, force + 0x1780, u32(r.range(0, 1200000)));
        wr32(ram, force + 0x79C, u32(r.range(0, 75)));
        wr32(ram, 0x2DDF20, r.chance(0.3) ? u32(r.range(1, 20)) : 0u);
        wr32(ram, 0x2DD7C4, fb(float(r.uniform(0, 100))));
        wr32(ram, 0x2DD6F0, u32(r.range(0, 100)));
        wr16(ram, force + 0x1DE0, u16(r.range(0, 3))), wr16(ram, force + 0x1DE2, u16(r.range(0, 120)));
        wr16(ram, force + 0x1DE4, u16(r.range(-200, 100))), wr16(ram, force + 0x1DE6, u16(r.range(0, 128)));
        for (u32 i = 0; i < 15; i++) { // the lives as known and lost
            wr32(ram, 0x2DD2F0 + 4 * i, u32(r.range(0, 120)));
            wr32(ram, 0x2DD52C + 4 * i, u32(r.range(0, 3)));
            for (u32 k = 0; k < 4; k++) {
                wr32(ram, 0x2DD32C + 0x20 * i + 8 * k, u32(r.range(-10, 150)));
                wr32(ram, 0x2DD330 + 0x20 * i + 8 * k, r.chance(0.6) ? 0u : u32(r.range(1, 30)));
            }
        }
        const auto life = [&](u32 f) {
            wr32(ram, f + 0x6BC, u32(r.range(-5, 110)));
            wr32(ram, f + 0x6C0, u32(r.range(80, 110)));
        };
        life(one), life(two);
        for (u32 at = rd32(ram, force + 0x1B0); at != 0; at = rd32(ram, at + 0xC)) {
            const u32 who = rd32(ram, at + 4);
            life(who);
            ram[who + 0x176] = u8(r.chance(0.5));
            ram[who + 0x19B] = u8(r.chance(0.8));
            wr32(ram, rd32(ram, who + 0xF0C) + 0x4C, fb(float(r.uniform(0, 1.2))));
            if (r.chance(0.3))
                wr32(ram, force + 0x1DD0, who);
        }
        const u32 partner = rd32(ram, force + 0x1754);
        ram[partner + 0x176] = u8(r.chance(0.4));
        if (r.chance(0.3))
            wr32(ram, force + 0x1DD0, partner);
        wr32(ram, 0x357424, r.chance(0.3));
        return {{}, {}};
    });
}

// Practice's settings, lines and answers, any of them (practice.md §1, §3, §4).
void shake_practice(std::span<u8> ram, Rng& r) {
    constexpr u32 kSet = 0x2AEF78, kPage = 0x2E0F60;
    const auto pick = [&](u32 at, s32 most) { wr32(ram, kSet + at, u32(r.chance(0.02) ? most : r.range(0, most - 1))); };
    const u32 page = u32(r.range(0, 2));
    wr32(ram, 0x357640, kSet);
    wr32(ram, kSet + 0x280, page);
    pick(0x294, 3), pick(0x298, 2), pick(0x29C, 2), pick(0x2A0, 2), pick(0x2C8, 3), pick(0x2D0, 11), pick(0x2D8, 5);
    const u32 line = u32(r.range(0, page == 0 ? 9 : page == 1 ? 7 : 8));
    ram[kPage + 0xE] = u8(line);
    ram[kPage + 0xF] = u8(r.chance(0.5) ? s32(line) : r.range(0, 9));
    ram[kPage + 0xD] = u8(r.range(0, 1));
    wr16(ram, kPage + 0x10, u16(r.chance(0.5) ? -1 : r.range(0xA0, 0xE0)));
    wr32(ram, kPage + 0x30, r.chance(0.1));
    for (u32 at = 0x357624; at < 0x357634; at += 4)
        wr32(ram, at, u32(r.range(0, 1)));
}

DIFF_TEST(practice_page, "practice's page of settings (0x26F310, 0x26F500, 0x26EB50 and below) vs t4r::fight (practice_mode)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    if (rd32(ByteSpan(state), 0x2A8BF8) != 7 || rd32(ByteSpan(state), 0x2E0F64) == 0) {
        ctx.note("skipped: not a practice state");
        return;
    }
    const auto list = [](ByteSpan ram) { return rd32(ram, 0x2E0F64); };
    for (u32 addr : {0x26D508u, 0x26D660u, 0x26D6E8u, 0x26D878u, 0x26D988u, 0x26DFD8u, 0x26E318u, 0x26E650u, 0x26EB50u})
        run_gs(ctx, addr, addr == 0x26EB50 ? 150 : addr == 0x26E650 ? 120 : 40, [](std::span<u8> ram, Rng& r) -> StateArgs {
            shake_practice(ram, r);
            wr32(ram, 0x1CD07A0, 0x1CD07A8);
            return {{}, {}};
        }, false);
    for (u32 addr : {0x26F748u, 0x26FC68u, 0x26F880u})
        run_gs(ctx, addr, 60, [&](std::span<u8> ram, Rng& r) -> StateArgs {
            shake_practice(ram, r);
            const u32 from = u32(r.range(0, 6));
            return {{from, from + u32(r.range(1, 12)), u32(r.range(0, 17))}, {}};
        }, false);
    run_gs(ctx, 0x26F500, 60, [&](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_practice(ram, r);
        wr32(ram, 0x35763C, u32(r.range(0, 18)));
        return {{}, {}};
    }, false);
    run_gs(ctx, 0x26F310, 60, [&](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_practice(ram, r);
        ram[0x2E0F69] = u8(r.chance(0.7));
        wr32(ram, 0x357620, u32(r.range(0, 1)));
        for (u32 k = 0; k < rd32(ram, list(ram) + 0x28); k++)
            wr16(ram, rd32(ram, list(ram) + 0x30 + 4 * k) + 0x52, u16(r.range(0, 1)));
        return {{}, {}};
    }, false);
    run_gs(ctx, 0x27C460, 20, [&](std::span<u8> ram, Rng& r) -> StateArgs { return {{list(ram), u32(r.range(0, 1)), u32(r.range(0, 1))}, {}}; }, false);
    for (u32 addr : {0x26FD60u, 0x26FDA0u, 0x26FDC0u})
        run_gs(ctx, addr, 12, [&](std::span<u8> ram, Rng& r) -> StateArgs {
            wr32(ram, 0x1CD07A0, 0x1CD07A8);
            const u32 text = u32(r.range(0x11, 0x12));
            wr32(ram, 0x1CE50E8 + 12 * text, rd32(ram, 0x1CE50E4 + 12 * text)); // all of it shown
            return {{addr == 0x26FD60 ? 0xD2u : u32(r.range(0, 1))}, {}};
        }, false);
}

DIFF_TEST(practice_lines, "practice's lines over the fight (0x24D630, 0x24DDD0, 0x2359E8) vs t4r::fight (practice_mode)") {
    std::vector<u8> state;
    if (!load_fight_state(ctx, state))
        return;
    if (rd32(ByteSpan(state), 0x2A8BF8) != 7) {
        ctx.note("skipped: not a practice state");
        return;
    }
    run_gs(ctx, 0x24D630, 400, [](std::span<u8> ram, Rng& r) -> StateArgs {
        constexpr u32 kSet = 0x2AEF78;
        shake_practice(ram, r);
        wr32(ram, kSet + 0x280, r.chance(0.8) ? 0 : 1);
        const auto put = [&](u32 k, s32 v) { wr32(ram, kSet + k, u32(v)); };
        put(0x2E8, r.range(0, 99)), put(0x2EC, r.range(0, 3)), put(0x2F0, r.range(0, 999));
        put(0x300, r.range(0, 1)), put(0x304, r.range(0, 1)), put(0x630, r.range(-1, 1));
        put(0x308, r.range(-1, 1) * r.range(0, 200)), wr32(ram, kSet + 0x314, fb(float(r.uniform(0, 300))));
        put(0x318, r.range(0, 99999)), put(0x31C, r.range(0, 99999));
        put(0x2A4, r.range(0, 1)), put(0x2A8, r.range(0, 1)), put(0x2BC, r.range(0, 1));
        wr16(ram, kSet + 0x2B0, u16(r.range(0, 3))), wr16(ram, kSet + 0x2B2, u16(r.range(0, 1)));
        for (u32 k = 0; k < 0xC0; k++)
            wr32(ram, 0x2AF2A0 + 4 * k, 0);
        wr32(ram, 0x2AF2A0, u32(r.range(0, 1)));
        wr32(ram, 0x35601C, u32(r.chance(0.9) ? r.range(2, 600) : 1));
        for (u32 at : {0x2AF5B4u, 0x2AF1F8u})
            wr32(ram, at, u32(r.range(0, 2)));
        wr32(ram, 0x1CD07A0, 0x1CD07A8);
        return {{0, kSet}, {}};
    }, false);
    run_gs(ctx, 0x24DDD0, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        wr32(ram, 0x3573F4, r.chance(0.9));
        for (u32 list : {rd32(ram, 0x357AEC), 0x1CE6240u})
            for (u32 k = 0; k < rd32(ram, list + 0x28); k++)
                wr16(ram, rd32(ram, list + 0x30 + 4 * k) + 0x52, u16(r.range(0, 1)));
        return {{}, {}};
    }, false);
}

DIFF_TEST(layout_options_page0, "fn_00273C98 (the options page 0) vs t4r::fight::options_page0_draw (options capture)") {
    { // page 0's layout holds live objects only on the options screen (mode 3)
        std::vector<u8> st;
        if (!load_fight_state(ctx, st))
            return;
        if (rd32(ByteSpan(st), 0x357D38) != 3) {
            ctx.note("skipped: the capture is not the options screen (mode 3)");
            return;
        }
    }
    run_gs(ctx, 0x273C98, 120, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_globals(ram, r);
        ram[0x1E34C29] = u8(r.chance(0.85) ? 1 : 0); // the draw flag
        if (r.chance(0.4))
            wr32(ram, 0x3576A8, u32(r.range(0, 1))); // the entrance done: the help panel
        const u32 L = rd32(ram, 0x1E34C24);
        for (u32 i = 0; i < rd32(ram, L + 0x28); i++)
            if (r.chance(0.15))
                shake_object(ram, r, rd32(ram, L + 0x30 + 4 * i));
        return {{}, {}};
    });
}

DIFF_TEST(layout_preview, "fn_0027C550 (a menu entry's preview) vs t4r::fight::menu_preview (menu capture)") {
    { // the records only hold live objects while the main menu is the screen (mode 2)
        std::vector<u8> st;
        if (!load_fight_state(ctx, st))
            return;
        if (rd32(ByteSpan(st), 0x357D38) != 2) {
            ctx.note("skipped: the capture is not the main menu (mode 2)");
            return;
        }
    }
    run_gs(ctx, 0x27C550, 200, [](std::span<u8> ram, Rng& r) -> StateArgs {
        const s32 n = s32(rd32(ram, 0x357894));
        u32 rec = 0x1E36CE0 + 0xB0 * u32(r.range(0, n - 1));
        if (r.chance(0.8))
            wr32(ram, rec, u32(r.chance(0.4) ? 1 : r.range(0, 10))); // state 1 picks the slide direction
        if (r.chance(0.6))
            wr32(ram, rec + 4, u32(r.range(-1, 9)));
        if (r.chance(0.5))
            wr32(ram, 0x36C288, u32(r.range(0, n - 1)));
        else // the cursor on this record's own entry (+0x18 = its id), so state 1 starts a slide
            for (s32 j = 0; j < n; j++)
                if (rd32(ram, 0x36C150 + 0x1C * u32(j) + 0x18) == rd32(ram, rec + 8))
                    wr32(ram, 0x36C288, u32(j));
        if (r.chance(0.7)) { // the previous cursor: the wrap-around cases
            const s32 c = s32(rd32(ram, 0x36C288));
            const s32 picks[] = {0, 1, 2, n - 2, n - 1, c - 1, c + 1, c};
            wr32(ram, 0x357720, u32(std::clamp(picks[r.range(0, 7)], 0, n - 1)));
        }
        if (r.chance(0.3)) { // a wrap-around pair (previous, current), the cursor's record shown
            const s32 pairs[][2] = {{0, n - 2}, {1, n - 1}, {n - 2, 0}, {n - 1, 1}, {n - 1, 2}, {0, n - 1}};
            const auto& pr = pairs[r.range(0, 5)];
            wr32(ram, 0x357720, u32(pr[0]));
            wr32(ram, 0x36C288, u32(pr[1]));
            const u32 id = rd32(ram, 0x36C150 + 0x1C * u32(pr[1]) + 0x18);
            for (s32 j = 0; j < n; j++)
                if (rd32(ram, 0x1E36CE0 + 0xB0 * u32(j) + 8) == id)
                    rec = 0x1E36CE0 + 0xB0 * u32(j);
            wr32(ram, rec, 1);
        }
        if (r.chance(0.5)) {
            static const s32 kSlides[] = {0x8E0, -0x8E0, 0xD80, -0xD80, 0x123, -0x45, 0};
            wr32(ram, rec + 0xA4, u32(kSlides[r.range(0, 6)]));
            wr32(ram, rec + 0xA8, u32(r.chance(0.7) ? 0 : kSlides[r.range(0, 6)]));
            wr32(ram, rec + 0x70, u32(kSlides[r.range(0, 6)]));
            wr32(ram, rec + 0x74, u32(kSlides[r.range(0, 6)]));
        }
        if (r.chance(0.5))
            wr32(ram, rec + 0xAC, fb(float(r.uniform(-4, 4))));
        if (r.chance(0.3))
            wr32(ram, rec + 0xA0, r.chance(0.5) ? 1u : 0u);
        return {{rec}, {}};
    });
}

DIFF_TEST(layout_text_box, "the menu help box: 0x22B258, 0x248758, 0x234710 and 0x2735F0 vs the ports (menu capture)") {
    constexpr u32 kText = 0x1EF0200, kBox = 0x1EF0100, kDst = 0x1EF0600;
    // A help string, or one made of words, separators (3), line ends, a box end (0x17), Shift-JIS pairs.
    auto put_text = [](std::span<u8> ram, Rng& r, u32 at) {
        if (r.chance(0.5)) {
            const u32 i = u32(r.range(0, 9));
            const u32 str = rd32(ram, 0x1CE50E0 + 12 * i);
            const u32 len = rd32(ram, 0x1CE50E4 + 12 * i);
            const u32 cut = r.chance(0.5) ? len : u32(r.range(0, s32(len)));
            for (u32 k = 0; k < cut; k++)
                wr8(ram, at + k, rd8(ram, str + k));
            wr8(ram, at + cut, 0);
            return;
        }
        static const char* kWords[] = {"Fight", "a", "continuously", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW",
                                       "the", "\xf0" "D", "\x82\xa0\x82\xa2", "Mode.", "  "};
        static const u8 kSeps[] = {3, 3, 3, ' ', 10, 10, 0x17, 5};
        u32 k = 0;
        const int n = r.range(0, 24);
        for (int j = 0; j < n && k < 0x180; j++) {
            for (const char* w = kWords[r.range(0, 8)]; *w; w++)
                wr8(ram, at + k++, u8(*w));
            wr8(ram, at + k++, kSeps[r.range(0, 7)]);
        }
        wr8(ram, at + k, 0);
    };
    run_gs(ctx, 0x22B258, 60, [&](std::span<u8> ram, Rng& r) -> StateArgs {
        put_text(ram, r, kText);
        for (u32 k = 0; k < 0x60; k++) // the padding must show
            wr8(ram, kDst + k, 0xAA);
        return {{kDst, kText, u32(r.range(0, 80))}, {}};
    });
    run_gs(ctx, 0x248758, 80, [&](std::span<u8> ram, Rng& r) -> StateArgs {
        const u32 i = u32(r.range(0, 9));
        if (r.chance(0.5)) { // a text with Shift-JIS pairs (the help strings have none)
            put_text(ram, r, kText);
            u32 n = 0;
            while (rd8(ram, kText + n) != 0)
                n++;
            wr32(ram, 0x1CE50E0 + 12 * i, kText);
            wr32(ram, 0x1CE50E4 + 12 * i, n);
        }
        const s32 len = s32(rd32(ram, 0x1CE50E4 + 12 * i));
        wr32(ram, 0x1CE50E8 + 12 * i, u32(r.chance(0.2) ? len : r.range(0, len)));
        return {{i, kDst}, {}};
    });
    run_gs(ctx, 0x234710, 150, [&](std::span<u8> ram, Rng& r) -> StateArgs {
        put_text(ram, r, kText);
        const bool menu = r.chance(0.3); // the main menu's own box
        const u32 box[7] = {menu ? 0x24u : u32(r.range(0, 300)), menu ? 0x152u : u32(r.range(0, 400)),
                            menu ? 0x238u : u32(r.range(40, 600)), menu ? 0x58u : u32(r.range(0, 200)),
                            menu ? 0u : u32(r.range(0, 4)), menu ? 1u : u32(r.range(0, 4)),
                            u32(r.range(-4, 12))};
        for (u32 k = 0; k < 7; k++)
            wr32(ram, kBox + 4 * k, box[k]);
        static const u32 kFonts[] = {6, 6, 0, 1, 2, 3, 7};
        const u32 font = kFonts[r.range(0, 6)];
        if (r.chance(0.3)) { // the box exactly as wide as the first word, or its first two
            u32 end = 0, words = r.chance(0.5) ? 1 : 2;
            for (;; end++) {
                const u8 b = rd8(ram, kText + end);
                if (b == 0 || b == 5 || b == 10 || b == 0x17 || (b == 3 && --words == 0))
                    break;
            }
            std::vector<u8> keep(end + 1);
            for (u32 k = 0; k <= end; k++)
                keep[k] = rd8(ram, kText + k);
            u32 w = 0, at = 0;
            for (u32 k = 0; k <= end; k++) { // the words' widths, without the separators
                const u8 b = k == end ? 0 : keep[k];
                if (b == 3 || b == 0) {
                    wr8(ram, kDst + at, 0);
                    w += fight::text_run_width(ram, font, kDst);
                    at = 0;
                } else {
                    wr8(ram, kDst + at++, b);
                }
            }
            for (u32 k = 0; k < 0x100; k++)
                wr8(ram, kDst + k, 0);
            wr32(ram, kBox + 8, w);
        }
        return {{kBox, kText, font, u32(r.range(0, 10))}, {}};
    });
    run_gs(ctx, 0x2735F0, 80, [&](std::span<u8> ram, Rng& r) -> StateArgs { // the two texts of Tekken Force's page
        for (u32 k = 0; k < 2; k++) {
            const u32 at = kText - 0x100 + 0x200 * k, entry = 0x1CE50E0 + 12 * (0xE3 + k), box = 0x1E341D0 + 0x20 * k;
            put_text(ram, r, at);
            u32 n = 0;
            while (rd8(ram, at + n) != 0)
                n++;
            wr32(ram, entry, at), wr32(ram, entry + 4, n), wr32(ram, entry + 8, u32(r.chance(0.7) ? s32(n) : r.range(0, s32(n))));
            const u32 words[7] = {u32(r.range(0, 300)), u32(r.range(0, 400)), u32(r.range(40, 600)), u32(r.range(0, 200)),
                                  u32(r.range(0, 4)), u32(r.range(0, 4)), u32(r.range(-4, 12))};
            for (u32 j = 0; j < 7; j++)
                wr32(ram, box + 4 * j, words[j]);
        }
        return {{}, {}};
    });
}

DIFF_TEST(layout_small, "the layout lookups, colours and the cursor pulse (menu capture)") {
    run_gs(ctx, 0x2481F8, 40, [](std::span<u8> ram, Rng& r) -> StateArgs {
        if (r.chance(0.5))
            wr32(ram, 0x357380, rd32(ram, 0x1CCAF9C) + (r.chance(0.5) ? 0u : 1u));
        if (r.chance(0.5))
            wr32(ram, 0x35737C, fb(float(r.uniform(-1, 8))));
        return {{r.chance(0.3) ? 1u : 0u}, {}};
    });
    run_gs(ctx, 0x27FBC0, 40, [](std::span<u8> ram, Rng& r) -> StateArgs {
        static const u32 kIds[] = {5, 7, 0x6E, 2007, 1000, 9999, 0};
        const u32 list = rd32(ram, fight::kMenuBlock + 0x14);
        if (r.chance(0.2))
            wr32(ram, list + 0x30 + 4 * u32(r.range(0, 5)), 0);
        return {{list, kIds[r.range(0, 6)]}, {}};
    });
    run_gs(ctx, 0x2368E8, 30, [](std::span<u8> ram, Rng& r) -> StateArgs {
        constexpr u32 kColour = 0x1EF0000;
        for (u32 k = 0; k < 4; k++)
            wr32(ram, kColour + 4 * k, u32(r.next()));
        return {{random_object(ram, r), kColour}, {}};
    });
    run_gs(ctx, 0x236980, 30, [](std::span<u8> ram, Rng& r) -> StateArgs {
        constexpr u32 kColour = 0x1EF0010; // 0x1D5000 loads with ld: 8-aligned
        for (u32 k = 0; k < 3; k++)
            wr32(ram, kColour + 4 * k, u32(r.next()));
        return {{random_object(ram, r), kColour}, {}};
    });
    run_gs(ctx, 0x27FC10, 30, [](std::span<u8> ram, Rng& r) -> StateArgs {
        static const u32 kIds[] = {5, 7, 0x6E, 2007, 9999};
        return {{rd32(ram, fight::kMenuBlock + 0x14), kIds[r.range(0, 4)]}, {}};
    });
}

DIFF_TEST(training_draw, "(a training state) 0x24EF20: training's table of times as it slides in vs t4r::fight") {
    run_gs(ctx, 0x24EF20, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
        wr32(ram, 0x3573F8, r.chance(0.9));
        wr32(ram, 0x3573FC, u32(r.range(0, 14)));
        wr32(ram, 0x1CE65FC, r.chance(0.5)), wr32(ram, 0x1CE6600, r.chance(0.5) ? ~0u : 0);
        wr32(ram, 0x1CE5C30, r.chance(0.5)), wr32(ram, 0x1CE5C34, r.chance(0.5)), wr32(ram, 0x1CE5C3C, u32(r.range(0, 0x48)));
        wr32(ram, 0x1CD07A0, 0x1CD07A8);
        return {};
    }, false);
}

namespace {

// The options capture with its pages moved about: rows, answers, records, pads.
void shake_options(std::span<u8> ram, Rng& r) {
    wr32(ram, 0x3576A8, u32(r.range(0, 1)));
    for (u32 file = 0x64; file < 0x6B; file++)
        wr32(ram, 0x2C1148 + 0x54 * file + 0x1C, r.chance(0.97) ? 3 : 1);
    wr32(ram, 0x357700, r.chance(0.9) ? 0x11 : u32(r.range(0, 0x10))); // the entrance's step
    for (u32 k : {0x1E34C70u, 0x1E34CC0u, 0x1E34D10u, 0x1E34D60u, 0x1E34DB0u}) {
        ram[k + 9] = r.chance(0.9);
        ram[k + 0xD] = u8(r.range(0, 1));
        ram[k + 0xE] = u8(r.range(0, k == 0x1E34C70 ? 7 : k == 0x1E34DB0 ? 3 : 4));
        wr32(ram, k + 0x30, r.chance(0.05));
    }
    for (u32 at = 0x357C38; at < 0x357C48; at += 4)
        wr32(ram, at, u32(r.range(0, 1)));
    for (u32 port = 0; port < 2; port++) {
        wr32(ram, 0x357C50 + 4 * port, u32(r.range(0, 3)));
        wr32(ram, 0x357C60 + 4 * port, u32(r.range(0, 8)));
        wr32(ram, 0x357C68 + 4 * port, u32(r.range(0, 1)));
        wr32(ram, 0x357C70 + 4 * port, u32(r.range(0, 1)));
        wr32(ram, 0x3576C0 + 4 * port, u32(r.range(0, 1)));
        wr32(ram, 0x1CC9C8C + 0x14 * port, u32(r.range(0, 3)));
        ram[0x36C2C1 + port] = u8(r.range(0, 1));
    }
    for (u32 i = 0; i < 16; i++)
        ram[0x36C2B8 + 0xB + i] = u8(r.range(0, 11));
    wr32(ram, 0x3576B0, u32(r.range(0, 1)));
    ram[0x3576B8] = u8(r.range(0, 4));
    ram[0x36C2E3] = u8(r.range(0, 1));
    wr32(ram, 0x356054, r.chance(0.5) ? 0 : 1u << r.range(4, 15));
    wr32(ram, 0x356058, r.chance(0.4) ? 0 : 1u << r.range(12, 15));
}

void shake_records(std::span<u8> ram, Rng& r) {
    shake_options(ram, r);
    const u32 page = u32(r.range(0, 4)), one = page != 0 && page != 4 && r.chance(0.4);
    const s32 end = one && page == 1 ? 0 : one || page == 0 ? 16 : 15;
    wr32(ram, 0x3576C8, page), wr32(ram, 0x3576E4, one);
    const s32 top = r.chance(0.3) ? end : r.range(0, end), row = r.range(0, 3);
    wr32(ram, 0x3576CC, u32(-69 * top)), wr32(ram, 0x3576D0, u32(row));
    wr32(ram, 0x3576D8, u32(-69 * r.range(0, 10))), wr32(ram, 0x3576D4, u32(r.range(0, 3)));
    wr32(ram, 0x3576DC, u32(top + row)), wr32(ram, 0x3576E0, u32(r.range(0, 18)));
    wr32(ram, 0x3576FC, u32(r.range(0, 1)));
    wr32(ram, 0x357C84, r.chance(0.2));
    for (u32 k = 0; k < 12; k += 4)
        wr32(ram, 0x3576EC + k, rd32(ram, 0x3576DC + k));
    wr32(ram, 0x3576E8, r.chance(0.7) ? page : 0);
    wr32(ram, 0x35789C, r.chance(0.5) ? 0x7FFFF : u32(r.range(0, 0x7FFFF)) | 0xFF); // the characters open
    ram[0x1E36BA1] = r.chance(0.9);
    for (u32 i = 0; i < 19 * 20 * 2 + 19 * 4 + 20; i++) { // every record: three letters, a number, the time or the wins
        const u32 at = 0x36C5F8 + 0xC * i;
        for (u32 k = 0; k < 3; k++)
            ram[at + k] = u8(r.chance(0.1) ? '0' : r.chance(0.05) ? '~' : r.range('A', 'Z'));
        wr16(ram, at + 4, u16(r.range(0, 18)));
        wr32(ram, at + 8, u32(r.chance(0.3) ? r.range(0, 9) : r.chance(0.5) ? r.range(0, 999) : r.range(0, 1200000)));
    }
}

bool options_capture(DiffContext& ctx) {
    std::vector<u8> st;
    if (!load_fight_state(ctx, st))
        return false;
    if (rd32(ByteSpan(st), 0x357D38) != 3) {
        ctx.note("skipped: the capture is not the options screen (mode 3)");
        return false;
    }
    return true;
}

} // namespace

DIFF_TEST(options_pages, "fn_00273FC8, fn_00274E00, fn_00276708, fn_002759B0, fn_002776A0, fn_001E22B8 (the options' pages) vs t4r::fight (options capture)") {
    if (!options_capture(ctx))
        return;
    run_gs(ctx, 0x273FC8, 150, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_options(ram, r);
        return {{u32(r.range(0, 5)), u32(r.range(0, 5)), u32(r.range(0, 6)), u32(r.range(0, 2)), u32(r.range(0, 2)), u32(r.range(0, 2))}, {}};
    });
    run_gs(ctx, 0x274E00, 150, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_options(ram, r);
        return {{u32(r.range(0, 1)), u32(r.range(0, 10)), u32(r.range(0, 10))}, {}};
    });
    run_gs(ctx, 0x276708, 150, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_options(ram, r);
        return {{0x36C2B8}, {}};
    });
    run_gs(ctx, 0x2759B0, 100, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_options(ram, r);
        return {{}, {}};
    });
    run_gs(ctx, 0x2776A0, 100, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_options(ram, r);
        if (r.chance(0.2))
            ram[0x1E34DBE] = u8(r.chance(0.5) ? r.range(4, 5) : r.range(7, 9));
        return {{0, 0, u32(r.range(0, 1))}, {}};
    });
    run_gs(ctx, 0x1E22B8, 300, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_options(ram, r);
        for (u32 at = 0x36C2E4; at < 0x36C2EA; at++)
            ram[at] = u8(r.range(-20, 20));
        ram[0x1CCAFB4] = r.chance(0.3), ram[0x1CCAFB5] = r.chance(0.3);
        return {{0x36C5C0, rd32(ram, 0x356054), rd32(ram, 0x356058)}, {}};
    });
}

DIFF_TEST(options_entrances, "fn_00273E40, fn_00274C10, fn_00276080, fn_00275760, fn_00277488, fn_00279048, fn_00276560 vs t4r::fight (options capture)") {
    if (!options_capture(ctx))
        return;
    for (u32 enter : {0x273E40u, 0x274C10u, 0x276080u, 0x275760u, 0x277488u, 0x279048u})
        run_gs(ctx, enter, 60, [enter](std::span<u8> ram, Rng& r) -> StateArgs {
            shake_options(ram, r);
            for (u32 list : {rd32(ram, 0x1E34C74), rd32(ram, 0x1E34CC4), rd32(ram, 0x1E34D14), rd32(ram, 0x1E34D64), rd32(ram, 0x1E34DB4), 0x1E34E00u})
                for (u32 i = 0; i < rd32(ram, list + 0x28); i++)
                    wr16(ram, rd32(ram, list + 0x30 + 4 * i) + 0x52, 0);
            const s32 last = enter == 0x276080 ? 15 : 16; // the last step of some asks for a row that isn't there
            return {{6, 16, u32(r.range(4, r.chance(0.2) ? 18 : last))}, {}};
        });
    run_gs(ctx, 0x276560, 200, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_options(ram, r);
        wr32(ram, 0x357C48, u32(r.range(0, 1)));
        ram[0x36C5C0] = u8(r.range(0, 3));
        return {{0x36C5C0}, {}};
    });
}

DIFF_TEST(options_pages_draw, "fn_00274A68, fn_00275518, fn_002772C0, fn_00275D28, fn_00277B80 (the options' pages drawn) vs t4r::fight::options_page_draw (options capture)") {
    if (!options_capture(ctx))
        return;
    for (u32 draw : {0x274A68u, 0x275518u, 0x2772C0u, 0x275D28u, 0x277B80u})
        run_gs(ctx, draw, 40, [](std::span<u8> ram, Rng& r) -> StateArgs {
            shake_globals(ram, r);
            shake_options(ram, r);
            return {{}, {}};
        });
}

DIFF_TEST(records_page, "fn_002786A8, fn_001FDBD0 (the page of records) vs t4r::fight::records_page_frame, record_rows (options capture)") {
    if (!options_capture(ctx))
        return;
    run_gs(ctx, 0x1FDBD0, 200, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_records(ram, r);
        wr32(ram, 0x357938, u32(r.range(0, 1)));
        return {{u32(r.range(0, 5))}, {}};
    });
    run_gs(ctx, 0x2786A8, 250, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_records(ram, r);
        return {{}, {}};
    });
}

DIFF_TEST(records_page_draw, "fn_00278C20 (the page of records drawn) vs t4r::fight::records_draw (options capture)") {
    if (!options_capture(ctx))
        return;
    run_gs(ctx, 0x278C20, 80, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_records(ram, r);
        for (u32 i = 0; i < 20; i++)
            ram[0x1E36CB0 + i] = u8(r.next()), ram[0x1E36CC8 + i] = u8(r.next());
        // The page's two views, as its frame leaves them: moved to the page, one of them scrolled.
        const u32 page = rd32(ram, 0x3576C8);
        for (u32 view : {0x1E36BF0u, 0x1E36C30u}) {
            std::memcpy(ram.data() + view, ram.data() + fight::kLayoutView, 0x40);
            wr32(ram, view + 0x30, ee::add(rd32(ram, view + 0x30), fb(640.0f * float(page))));
        }
        wr32(ram, 0x1E36C24, ee::add(rd32(ram, 0x1E36C24), fb(float(s32(rd32(ram, 0x3576CC))))));
        fight::records_page_show(ram, page, 1);
        // The title's matrix while it slides comes from the page's own title.
        static constexpr u32 kLists[5] = {0x1E366B0, 0x1E361C0, 0x1E35CD0, 0x1E357E0, 0x1E352F0}, kHeads[5] = {0xC355, 0x9C45, 0x7535, 0x4E25, 5};
        for (u32 i = 0; i < rd32(ram, kLists[page] + 0x28); i++)
            if (const u32 o = rd32(ram, kLists[page] + 0x30 + 4 * i); rd32(ram, o + 0x54) == kHeads[page])
                std::memcpy(ram.data() + 0x1E34AA0, ram.data() + o + 0x10, 0x40);
        return {{}, {}};
    });
}

namespace {

constexpr u32 kFound = 0x1B34EC0;

// The Theater's RAM with its parts moved about: the menu, the films' place, the song, a card of replays, the pads.
void shake_theater(std::span<u8> ram, Rng& r) {
    using namespace fight;
    const auto word = [&](u32 at, s64 lo, s64 hi) { wr32(ram, at, u32(r.range(lo, hi))); };
    const u32 t = kTheater, m = kTheaterFilms, u = kTheaterMusic, p = kTheaterReplays;
    word(t + 0xC, 0, 1), word(t + 8, 0, 1), word(t + 0x2AC, 0, 3);
    for (u32 on = 0x356A00; on <= 0x356A0C; on += 4)
        word(on, 0, 1);
    wr32(ram, 0x1B34D04, r.chance(0.9));
    ram[0x1B34D64] = u8(r.range(0, 1));
    word(0x3569F8, 0, 1), wr32(ram, 0x3569FC, r.chance(0.2)), word(0x3579C8, 3, 4), wr32(ram, 0x3579CC, r.chance(0.5) ? 9 : 0x13);
    for (u32 at : {0x356020u, 0x356024u, 0x356028u, 0x35602Cu, 0x356054u, 0x356058u}) // held, pressed and repeated buttons
        wr32(ram, at, r.chance(0.3) ? 0 : r.chance(0.1) ? 0x900 : 1u << r.range(4, 15));
    // the films: a place, some of them open
    wr32(ram, rd32(ram, m), u32(r.range(0, 23)));
    wr32(ram, m + 4, u32(r.range(0, 23))), word(m + 0xC, 0, 1);
    for (u32 k = 0x40; k < 0x74; k++)
        ram[0x36C2B8 + k] = u8(r.next());
    // the lists
    const auto list = [&](u32 at, s32 count, s32 window) {
        const s32 cursor = s32(r.range(0, std::max(count - 1, 0))), least = std::clamp(cursor - window + 1, 0, cursor), top = s32(r.range(least, std::max(least, std::min(cursor, count - window))));
        for (const auto& [k, v] : {std::pair<u32, s32>{0, count}, {4, cursor}, {8, s32(r.range(0, 2))}, {0x14, cursor - top}, {0x18, window}, {0x1C, count}, {0x20, window}, {0x24, top}, {0x28, top + window}})
            wr32(ram, at + k, u32(v));
    };
    list(t + 0x2A8, 4, 4);
    list(u + 0x90, 0x16, 0xB);
    word(u + 0x8C, 0, 1), word(u + 0xBC, 0, 1);
    wr32(ram, u + 0x140, rd32(ram, u + 0xBC) != 0 ? u32(r.range(0, 0x14)) : ~0u); // a song only while it plays
    wr32(ram, 0x3579C0, r.chance(0.8) ? rd32(ram, u + 0x140) : 3), word(0x356AEC, 0, 0x37), word(0x356AF0, 0, 1);
    const s32 found = s32(r.range(0, 14));
    list(p + 0x28, found + 1, std::min(found, 10));
    wr32(ram, p + 0x44, u32(found + 1));
    for (u32 k : {0x18u, 0x1Cu, 0x20u, 0x24u, 0x58u})
        word(p + k, 0, 1);
    ram[p + 0x5C] = u8(r.range(0, 4)), ram[p + 0x5D] = u8(r.range(0, 1));
    for (u32 i = 0; i < 16; i++) {
        const u32 at = kFound + 0x40 * i;
        for (u32 k = 0; k < 0x40; k++)
            ram[at + k] = u8(r.range(0, 0x30));
        wr16(ram, at + 6, u16(r.range(2001, 2003)));
        ram[at + 0x10] = u8(r.range(0, 2)), ram[at + 0x12] = u8(r.range(0, 15));
        ram[at + 0x13] = u8(r.range(0, 0x20)), ram[at + 0x14] = u8(r.range(0, 0x20));
        wr32(ram, 0x1B3CEC0 + 4 * i, at);
    }
    for (u32 i = 0; i < 0x40; i++)
        ram[0x1B34A50 + i] = u8(r.chance(0.5) ? r.range(0, 0x18) : r.range(0x60, 0x70));
}

bool theater_dump(DiffContext& ctx) {
    std::vector<u8> st;
    if (!load_fight_state(ctx, st))
        return false;
    if (rd32(ByteSpan(st), 0x357D38) == 13)
        return true;
    ctx.note("skipped: not the Theater (mode 13)");
    return false;
}

} // namespace

DIFF_TEST(theater_parts, "fn_00213CA0, fn_00212ED0, fn_00213468, fn_00210460, fn_00210000, fn_00210EA8, fn_002120C8, fn_00212410, fn_00211AF0 and the Theater's others vs t4r::fight (Theater dump)") {
    if (!theater_dump(ctx))
        return;
    using namespace fight;
    const u32 t = kTheater, m = kTheaterFilms, u = kTheaterMusic, p = kTheaterReplays;
    const std::pair<u32, u32> kParts[] = {{0x213468, t}, {0x213150, t}, {0x212ED0, t + 0x2A8}, {0x212D40, t + 0x278}, {0x210298, m}, {0x210460, m}, {0x2106B8, m}, {0x210DE8, u},
                                          {0x210EA8, u}, {0x210F18, u}, {0x212410, p}, {0x212510, p}, {0x213110, t}, {0x210D98, u}, {0x212020, p}, {0x210120, m}};
    for (const auto& [fn, part] : kParts)
        run_gs(ctx, fn, 40, [part = part](std::span<u8> ram, Rng& r) -> StateArgs {
            shake_theater(ram, r);
            for (u32 k = 0; k < 12; k++) // the fader's: whole numbers and floats
                wr32(ram, kTheater + 0x278 + 4 * k, k < 8 ? u32(r.range(-5, 110)) : fb(float(r.uniform(-10, 140))));
            return {{part}, {}};
        });
    run_gs(ctx, 0x213CA0, 300, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_theater(ram, r);
        const u32 bits = r.chance(0.5) ? 0x4000 : r.chance(0.7) ? 0x1000 : 0;
        return {{r.chance(0.5) ? kTheaterMusic + 0x90 : kTheaterReplays + 0x28, r.chance(0.5) ? bits : 0, bits}, {}};
    });
    run_gs(ctx, 0x212328, 100, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_theater(ram, r);
        return {{u32(r.range(0, 0xFFFF)), u32(r.range(0, 0xFFFF)) & u32(r.next()), u32(r.range(0, 1))}, {}};
    });
    for (u32 order : {0x210F60u, 0x210FD8u, 0x211030u, 0x211060u, 0x2110B8u})
        run_gs(ctx, order, 40, [](std::span<u8> ram, Rng& r) -> StateArgs {
            shake_theater(ram, r);
            return {{kFound + 0x40 * u32(r.range(0, 7)), kFound + 0x40 * u32(r.range(0, 7))}, {}};
        });
    for (u32 fn : {0x2120C8u, 0x211AF0u}) // the card's job over: its byte says how
        run_gs(ctx, fn, 60, [](std::span<u8> ram, Rng& r) -> StateArgs {
            shake_theater(ram, r);
            ram[0x1CD58C1] = r.chance(0.1);
            ram[0x1CD58C2] = u8(r.range(0, 3));
            return {{kTheaterReplays}, {}};
        });
}

DIFF_TEST(theater_draw, "fn_00213930 (the Theater drawn) vs t4r::fight::theater_draw (Theater dump)") {
    if (!theater_dump(ctx))
        return;
    run_gs(ctx, 0x213930, 150, [](std::span<u8> ram, Rng& r) -> StateArgs {
        shake_theater(ram, r);
        wr32(ram, 0x1CD07A0, 0x1CD07A8);
        return {{u32(r.chance(0.6))}, {}};
    }, false);
}

DIFF_TEST(fonts_in_memory, "fn_001EF390, fn_001EF140, fn_001DCF38 and fn_001DCE98 (the fonts' places) vs t4r::fight::fonts_step") {
    const auto shake = [](std::span<u8> ram, Rng& r) {
        if (r.chance(0.7))
            wr16(ram, 0x356888, 0);
        for (u32 i = 0; i < 25; i++)
            wr32(ram, 0x3926C8 + 4 * i, u32(r.next()));
    };
    run_gs(ctx, 0x1EF390, 60, [&](std::span<u8> ram, Rng& r) -> StateArgs { return shake(ram, r), StateArgs{}; }, false);
    run_gs(ctx, 0x1EF140, 20, [&](std::span<u8> ram, Rng& r) -> StateArgs { return shake(ram, r), StateArgs{}; }, false);
}

} // namespace t4r::diff
