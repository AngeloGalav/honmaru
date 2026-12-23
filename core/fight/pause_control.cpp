// The pause control driver, ported from the facts in docs/specs/pause_control.md (the original's
// 0x1A9100). The pure accessor callees are inlined; the two sound routines go through the hook.

#include "fight/pause_control.h"

namespace t4r::fight {

namespace {

constexpr u32 kCtl = 0x3580A0;      // the control block base
constexpr u32 kKind = 0x2A8BF8;     // kind word
constexpr u32 kDemoByte = 0x2A8BFC; // the replay-active byte (kKind + 4; the replay director's apply chain writes it)
constexpr u32 kState = 0x357830;    // flow_state (the 0x1BB590 getter)

} // namespace

void pause_control(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    // §1: the entry. The 0x3580E0 clear is the beqz's delay slot — it always runs.
    wr32(ram, kCtl + 0x40, 0);
    u32 s6 = 0, s5 = 0; // P1 / P2 pad pause bits
    const bool demo = rd8(ram, kDemoByte) != 0;
    if (demo) {
        if (rd32(ram, 0x357D84) != 0) // 0x197BF0(0): pause-enable, P1
            s6 = (rd32(ram, 0x356028) & 0x800) != 0;
        if (rd32(ram, 0x357D88) != 0) // 0x197BF0(1): pause-enable, P2
            s5 = (rd32(ram, 0x35602C) & 0x800) != 0;
    }
    const u32 s2 = rd32(ram, kCtl + 0x30); // the replay pause request (the replay director's A9050)
    wr32(ram, kCtl + 0x30, 0);             // the 0x1A9198 delay slot — always runs
    if (demo && rd32(ram, 0x30A288 + rd32(ram, kState) * 4) != 0 && rd32(ram, kCtl + 0x8) == 0)
        wr32(ram, kCtl + 0x8, s2 != 0 ? 4u : s5 != 0 ? 2u : s6 != 0 ? 1u : 0u);

    // §3: the request cancel.
    if (rd32(ram, kCtl + 0x8) == 0 && s2 == 2)
        wr32(ram, kCtl + 0x8, 4);
    if (rd32(ram, kCtl + 0x4) != 0) {
        wr32(ram, kCtl + 0x4, 0);
        wr32(ram, kCtl + 0x8, 0);
    }

    const u32 a8 = rd32(ram, kCtl + 0x8);
    if (a8 != rd32(ram, kCtl + 0x10)) { // the 0x1A923C delay slot copies A8 before the B0 getter
        if (a8 == 0) {
            // §5: the unpause edge.
            wr32(ram, kCtl + 0x14, 0);
            wr32(ram, kCtl + 0x40, 1);
            const u32 snd[3] = {0x80, 0x3C, 0};
            call(ram, 0x00222F80, snd, 3);
            wr32(ram, kCtl + 0x24, 0);
            wr32(ram, kCtl + 0x28, 0);
            wr32(ram, kCtl + 0x1C, 0);
            wr32(ram, 0x2AE638, 0);  // 0x1AB230
            wr32(ram, kCtl + 0x20, 0); // the 0x1A93A8 delay slot
            wr32(ram, 0x1CC9614, 1); // 0x2155E8(0, 1)
            wr32(ram, 0x1CC961C, 1); // 0x2155E8(1, 1)
            if (rd32(ram, kKind) == 8)
                wr32(ram, 0x2B61F4, 1); // 0x1D3F80(1)
        } else {
            // §6: a new pause. The 0x1A9260 delay slot stores 0xFF to +0x14 on every path.
            wr32(ram, kCtl + 0x14, 0xFF);
            if (s2 == 2) {
                wr32(ram, kCtl + 0x1C, 0);
                wr32(ram, kCtl + 0x28, 1);
            } else if (s2 == 0) {
                wr32(ram, kCtl + 0x1C, 0);
                wr32(ram, kCtl + 0x28, 0);
            } else {
                wr32(ram, kCtl + 0x28, 0);
                for (const u32 a : {0x2AF5A8u, 0x2AF260u, 0x2AF264u, 0x2AF268u, 0x2AF278u,
                                    0x2AF27Cu, 0x2AF280u, 0x2AF284u, 0x2AF28Cu})
                    wr32(ram, a, 0); // 0x1AC8F8
                wr32(ram, kCtl + 0x1C, 1); // the 0x1A9284 delay slot, before 0x1AC8F8's effect
                wr32(ram, 0x2AE638, 0);    // 0x1AB230
            }
            const u32 kind = rd32(ram, kKind);
            const u32 state = rd32(ram, kState);
            if (kind != 9 && state != 0x1C && state != 0xA && state != 0x18 &&
                !(kind == 7 && rd32(ram, 0x2AF140) != 0)) {
                wr32(ram, 0x1CC9614, 0); // 0x2155E8(0, 0)
                wr32(ram, 0x1CC961C, 0); // 0x2155E8(1, 0)
            }
            wr32(ram, kCtl + 0x20, 0);
            wr32(ram, kCtl + 0x24, 0); // the 0x1A9338 delay slot — always runs
            // The sound plays unless kind == 8 && C8 != 0 (the a0=1/movn gate), and then always
            // with id 0x20: the 0x1A9348 delay slot of the beqz overwrites a0 on both paths.
            if (kind != 8 || rd32(ram, kCtl + 0x28) == 0) {
                const u32 snd[3] = {0x20, 0x3C, 0};
                call(ram, 0x00222F80, snd, 3);
            }
            if (s6 != 0 || s5 != 0) {
                const u32 snd[3] = {8, 0, 0x100};
                call(ram, 0x002248A0, snd, 3);
            }
        }
    }

    // §7: the tail, reached on every path.
    wr32(ram, kCtl + 0x10, rd32(ram, kCtl + 0x8));
    wr32(ram, kCtl + 0xC, rd32(ram, kCtl + 0x8));
    if (rd32(ram, 0x35606C) == 0)
        wr32(ram, kCtl + 0xC, 0);
}

void paused_frame(std::span<u8> ram, u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const auto c = [&](u32 addr, std::initializer_list<u32> a = {}) { return call(ram, addr, a.begin(), u32(a.size())); };
    constexpr u32 kOver = 0x3580B4, kOpen = 0x3580B8, kList = 0x3580BC, kKeys = 0x3580C0, kPage = 0x3580C4, kQuiet = 0x3580C8;
    const u32 one = rd32(ram, 0x2A9420), two = rd32(ram, 0x2A9424);
    u32 pads = 0; // the edges of the sides people play
    if (ram[one + 0x19D] == 0)
        pads = rd32(ram, 0x356028);
    if (ram[two + 0x19D] == 0)
        pads |= rd32(ram, 0x35602C);
    if (rd32(ram, kOver) == 0xFF)
        wr32(ram, kOver, 0), wr32(ram, kOpen, 2);
    c(0x270260, {rd32(ram, kKeys) != 0});
    c(0x2700A0, {rd32(ram, kPage) != 0});
    const auto opened = [&] { return rd32(ram, kOpen) == 2; };
    // The page slides in, then answers; true once it answers.
    const auto page = [&] { return c(0x2729B0) == 0; };
    if (rd32(ram, kQuiet) != 0) {
    } else if (rd32(ram, kList) != 0) { // the list of moves
        if (ram[one + 0x19D] == 0 && ram[two + 0x19D] == 0) {
            c(0x1AB240, {one, two});
            c(0x1AB240, {rd32(ram, 0x2A9424), rd32(ram, 0x2A9420)});
        } else {
            const s32 p = s32(rd32(ram, 0x3580CC));
            c(0x1AB240, {rd32(ram, 0x2A9420 + 4 * u32(p)), rd32(ram, 0x2A9420 + 4 * u32((p + 1) % 2))});
        }
    } else if (rd32(ram, kKeys) != 0) { // the buttons
        u32 stay = 1;
        if (page()) {
            stay = c(0x1E2A98);
            c(0x2705E0);
        }
        c(0x2702A0, {1});
        if (stay == 0) {
            wr32(ram, kOpen, 2);
            c(0x270260, {rd32(ram, kKeys) == 0});
            c(0x2702B0);
            c(0x2248A0, {8, 0, 0x100});
            c(0x1A9030, {0});
        }
    } else if (rd32(ram, kPage) != 0) {
        if (page())
            c(0x2705E0);
        c(0x2702A0, {1});
        if (pads & 0xF0) {
            wr32(ram, kOpen, 2);
            c(0x1A9040, {0});
            c(0x2700A0, {rd32(ram, kPage) == 0});
            c(0x272990, {1});
            c(0x2702B0);
            wr32(ram, kPage, 0);
            c(0x2248A0, {8, 0, 0x100});
        }
    } else if (rd32(ram, 0x2A8BF8) == 7) { // practice's own menu
        c(0x1BE5D0, {opened()});
        if (opened()) {
            c(0x26F4B0, {1});
            c(0x26D508);
            c(0x26D600, {0});
        } else {
            if (c(0x26F500) == 0)
                c(0x26EB50);
            c(0x26D600, {1});
        }
    } else {
        if (opened()) {
            c(0x272990, {1});
            c(0x2702B0);
            c(0x2702A0, {0});
        } else {
            if (page())
                c(0x2705E0);
            c(0x2702A0, {1});
        }
        c(0x1A9450, {opened(), 1});
    }
    if (const s32 open = s32(rd32(ram, kOpen)); open >= 1) {
        wr32(ram, kOpen, u32(open - 1));
    } else if ((pads & 0x800) && rd32(ram, kQuiet) == 0) { // Start: on with the fight
        if (rd32(ram, 0x2A8BF8) == 7)
            c(0x26F4C0);
        c(0x1A8FF0, {2});
        wr32(ram, kOpen, 2);
        c(0x2248A0, {8, 0, 0x100});
    }
}

} // namespace t4r::fight
