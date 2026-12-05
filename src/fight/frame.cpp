#include "fight/frame.h"

#include <initializer_list>

namespace t4r::fight {

namespace {

constexpr u32 kPlayers = 0x2A9420;  // u32[2]: the two fighters
constexpr u32 kFlow = 0x2A8BF8;     // u32: the game-flow context's first word (round phase)
constexpr u32 kRound = 0x2DFBB8;    // the round object; +4 = its current state record
constexpr u32 kTicks = 0x35601C;    // u32: frames in the current phase, saturating
constexpr u32 kHitList = 0x357784;  // u32: cleared at the end of the hit phase
constexpr u32 kAttract = 0x2A8C08;  // u8: set in the attract/replay mode

u32 call(std::span<u8> ram, const FrameHooks& h, u32 from, u32 addr, std::initializer_list<u32> args = {}) {
    return h.call(ram, from, addr, args.begin(), u32(args.size()));
}

// Whether the round object's state record is one of its two end-of-round records (+0x8C, +0xCC).
bool round_closing(std::span<u8> ram) {
    const u32 rec = rd32(ram, kRound + 4);
    return rec == kRound + 0x8C || rec == kRound + 0xCC;
}

} // namespace

u32 frame_head(std::span<u8> ram, const FrameHooks& h) {
    const u32 p0 = rd32(ram, kPlayers), p1 = rd32(ram, kPlayers + 4);
    call(ram, h, 0x19A3E8, 0x1A9100);
    const u32 obj = rd32(ram, rd32(ram, kRound + 4) + 0x20);
    wr32(ram, 0x35607C, obj);
    const u32 play = call(ram, h, 0x19A3E8, 0x1A8F70, {obj}) == 0 ? 1 : 0;
    call(ram, h, 0x19A3E8, 0x197A58, {play});
    call(ram, h, 0x19A3E8, 0x222420, {p0, p1});
    call(ram, h, 0x19A3E8, 0x1BE1D0);
    return play;
}

void frame_movement(std::span<u8> ram, u32 play, const FrameHooks& h) {
    const u32 p0 = rd32(ram, kPlayers), p1 = rd32(ram, kPlayers + 4);
    // The human-controlled fighter first: (a, b) = (p0, p1) unless p0 is CPU-driven (+0x19D).
    const u32 a = ram[p0 + 0x19D] == 0 ? p0 : p1, b = a == p0 ? p1 : p0;
    if (rd32(ram, kFlow) == 7) {
        call(ram, h, 0x19A460, 0x1AE4A0);
        call(ram, h, 0x19A460, 0x20DE20);
    }
    auto pair_tail = [&] {
        call(ram, h, 0x19A460, 0x216928, {p0, p1});
        call(ram, h, 0x19A460, 0x2164F0, {a, b});
        call(ram, h, 0x19A460, 0x2164F0, {b, a});
    };
    if (play == 0) {
        if (call(ram, h, 0x19A460, 0x25C028) != 0)
            call(ram, h, 0x19A460, 0x2602C0, {a});
        pair_tail();
        call(ram, h, 0x19A460, 0x1C2BD0);
        if (round_closing(ram))
            call(ram, h, 0x19A460, 0x198130, {0});
        return;
    }
    if (round_closing(ram)) {
        call(ram, h, 0x19A460, 0x2693F0, {p0, p1});
        if (rd32(ram, rd32(ram, kRound + 4) + 0x20) != 0)
            call(ram, h, 0x19A460, 0x1A6990);
        call(ram, h, 0x19A460, 0x198130, {0});
        call(ram, h, 0x19A460, 0x2433C0);
        pair_tail();
        return;
    }
    const u32 t = rd32(ram, kTicks);
    if (!(0xFFFFFFFEu < t))
        wr32(ram, kTicks, t + 1);
    if (call(ram, h, 0x19A460, 0x25C028) != 0) {
        call(ram, h, 0x19A460, 0x2602C0, {a});
        call(ram, h, 0x19A460, 0x1B4198);
    } else if (rd32(ram, kFlow) == 0xA) {
        // The round-call fade: on one frame of phase 0xA (which one depends on 0x197CC0 and the byte
        // at kFlow+0x1E), a fade request through 0x250C78.
        const u32 n = rd32(ram, kTicks);
        const u8 k = ram[kFlow + 0x1E];
        const bool alt = call(ram, h, 0x19A460, 0x197CC0) != 0;
        const u32 at0 = alt ? 0x5A6 : 0x6C9, at1 = alt ? 0x718 : 0x884;
        if ((k == 0 && n == at0) || (k == 1 && n == at1)) {
            if (call(ram, h, 0x19A460, 0x1DFFF0, {p0}) != 0)
                call(ram, h, 0x19A460, 0x250C78, {0xB, 0, 0, 0});
            else
                call(ram, h, 0x19A460, 0x250C78, {0xB, 0xFF, 0xFF, 0xFF});
        }
    }
    call(ram, h, 0x19A460, 0x269248, {p0, p1});
    call(ram, h, 0x19A460, 0x19C1B0);
    pair_tail();
    call(ram, h, 0x19A460, 0x2165A8);
    call(ram, h, 0x19A460, 0x1B4B40);
    call(ram, h, 0x19A460, 0x1A6990);
    call(ram, h, 0x19A460, 0x1A5720);
    call(ram, h, 0x19A460, 0x1C2B08, {0});
    call(ram, h, 0x19A460, 0x1A4CE8);
    call(ram, h, 0x19A460, 0x1B0C00);
    call(ram, h, 0x19A460, 0x1BFB28);
    call(ram, h, 0x19A460, 0x197EE0, {rd32(ram, kHitList)});
    call(ram, h, 0x19A460, 0x220D00);
}

void frame_hits(std::span<u8> ram, u32 play, const FrameHooks& h) {
    const u32 p0 = rd32(ram, kPlayers), p1 = rd32(ram, kPlayers + 4);
    if (play == 0) {
        if (call(ram, h, 0x19A7B0, 0x25C028) != 0)
            call(ram, h, 0x19A7B0, 0x260A20);
        call(ram, h, 0x19A7B0, 0x1BA7A0);
        call(ram, h, 0x19A7B0, 0x25B330, {0});
        if (ram[kAttract] == 0)
            call(ram, h, 0x19A7B0, 0x1A9B60, {p0});
    } else {
        if (round_closing(ram)) {
            call(ram, h, 0x19A7B0, 0x1BA7A0);
            call(ram, h, 0x19A7B0, 0x25B330, {0});
            if (rd32(ram, rd32(ram, kRound + 4) + 0x20) != 0) {
                call(ram, h, 0x19A7B0, 0x197E18);
                call(ram, h, 0x19A7B0, 0x1A67B0);
            }
            call(ram, h, 0x19A7B0, 0x2692E8);
        } else {
            call(ram, h, 0x19A7B0, 0x1BA7A0);
            call(ram, h, 0x19A7B0, 0x25B330, {0});
            if (call(ram, h, 0x19A7B0, 0x25C028) != 0)
                call(ram, h, 0x19A7B0, 0x260A20);
            if (call(ram, h, 0x19A7B0, 0x25C028) != 0)
                call(ram, h, 0x19A7B0, 0x1B90B8, {rd32(ram, kPlayers), rd32(ram, kPlayers + 4)});
            call(ram, h, 0x19A7B0, 0x1A4DE0);
            call(ram, h, 0x19A7B0, 0x1C2B08, {1});
            call(ram, h, 0x19A7B0, 0x1B0D68);
            call(ram, h, 0x19A7B0, 0x1B4BC8);
            call(ram, h, 0x19A7B0, 0x1AEC50);
            if (call(ram, h, 0x19A7B0, 0x216830) != 0)
                call(ram, h, 0x19A7B0, 0x1A57E0);
            for (u32 f : {0x242040u, 0x1A6B90u, 0x1A6DC0u, 0x1B0DF0u, 0x1A61F8u, 0x1A6C18u, 0x1A6CA0u, 0x197E18u,
                          0x1A67B0u})
                call(ram, h, 0x19A7B0, f);
            wr32(ram, 0x356070, rd32(ram, 0x35606C));
            call(ram, h, 0x19A7B0, 0x226338);
            if (call(ram, h, 0x19A7B0, 0x215E60, {0x40, 0}) != 0)
                call(ram, h, 0x19A7B0, 0x2259D0, {p0, p1, 0});
            if (call(ram, h, 0x19A7B0, 0x215E60, {0x40, 1}) != 0)
                call(ram, h, 0x19A7B0, 0x2259D0, {p1, p0, 0});
            call(ram, h, 0x19A7B0, 0x226370, {p0, p1});
        }
        if (ram[kAttract] == 0)
            call(ram, h, 0x19A7B0, 0x1A9ED0, {p0});
    }
    call(ram, h, 0x19A7B0, 0x247ED8, {p0, p1});
    wr32(ram, kHitList, 0);
}

s32 fight_frame(std::span<u8> ram, const FrameHooks& h) {
    const u32 play = frame_head(ram, h);
    frame_movement(ram, play, h);
    call(ram, h, 0x19A790, 0x216BB8); // 0x19A790 is only this call
    frame_hits(ram, play, h);
    return s16(call(ram, h, 0x19AA48, 0x1BB590));
}

u32 fight_tick(std::span<u8> ram, u32 ctx, const FrameHooks& h) {
    if (fight_frame(ram, h) < 0x1D)
        return 0;
    // The round-end handlers by u32 ctx+0 (table 0x30D2A0); 1 and 10 request sub-mode 0x14.
    static constexpr u32 kEnd[11] = {0x1E8B08, 0, 0x1E95D8, 0x1E8E80, 0x1E91B0, 0x1E8C38,
                                     0x1E99E8, 0x1E8DE8, 0x1E8D70, 0x1E9808, 0};
    const u32 s = rd32(ram, ctx);
    if (s < 11) {
        if (kEnd[s] != 0)
            call(ram, h, 0x1DFE80, kEnd[s], {ctx});
        else
            call(ram, h, 0x1DFE80, 0x197A18, {0x14});
    }
    return 0;
}

} // namespace t4r::fight
