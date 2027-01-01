// The main loop's own steps (J8.5), ported from docs/specs/main_loop.md.

#include "fight/main_loop.h"

#include <algorithm>
#include <initializer_list>

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "fight/effect_nodes.h"
#include "fight/input.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kFilm = 0x2DFBB8, kLive = 0x3579E0, kParts = 0x3579E4, kHere = 0x1CC9240; // a word per resource

struct Out {
    std::span<u8> ram;
    StepCall call;
    u32 operator()(u32 addr, std::initializer_list<u32> a = {}, std::initializer_list<u32> f = {}) const {
        return call(ram, addr, a.begin(), u32(a.size()), f.begin(), u32(f.size()));
    }
};

s32 half(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }
s32 word(ByteSpan ram, u32 a) { return s32(rd32(ram, a)); }
F real(ByteSpan ram, u32 a) { return F::raw(rd32(ram, a)); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
void raise(std::span<u8> ram, u32 a, u32 bits) { wr32(ram, a, rd32(ram, a) | bits); }
// A routine of the film's present state: its table is at +0x28, the entry is {offset of the object, routine}.
u32 on_state(const Out& out, u32 film, u32 entry, u32 arg) {
    const u32 state = rd32(out.ram, film + 4), table = rd32(out.ram, state + 0x28);
    return out(rd32(out.ram, table + entry + 4), {state + u32(half(out.ram, table + entry)), arg});
}

} // namespace

void parts_wanted(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    wr32(ram, kParts, rd32(ram, kParts) & ~0xEu);
    u32 bits = 0;
    switch (out(0x1978A0)) {
    case 4:
    case 9:
        bits = 0xE;
        break;
    case 6:
        bits = 2;
        break;
    case 11:
        bits = out(0x197A98) == 8 || out(0x197A98) == 1 ? 0xC : 4;
        break;
    }
    raise(ram, kParts, bits);
}

void parts_live(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto here = [&](u32 k) { return out(0x201A88, {k}) != 0 && rd32(ram, kHere + 4 * k) != 0; };
    const auto live = [&](u32 bits) { raise(ram, kLive, bits); };
    for (u32 a : {kLive, kParts, 0x356C10u, 0x356C14u})
        wr32(ram, a, 0);
    if (out(0x1978A0) != 13)
        out(0x212588, {0});
    out(0x215718);
    if ((rd32(ram, kParts) & 0xE) != 0)
        if (const u32 r = out(0x1BB590); r < 5 || (r >= 9 && r < 12) || (r >= 0x16 && r < 0x1C))
            raise(ram, kParts, 0x10);
    for (u32 i = 0; i < 2; i++) {
        const u32 shown = 0x1CC9600 + 8 * i, asked = 0x1CC9610 + 8 * i, own = 13 * i;
        wr32(ram, shown, rd32(ram, shown + 4));
        wr32(ram, asked, rd32(ram, asked + 4));
        if (rd32(ram, asked + 4) != 0) {
            wr32(ram, shown + 4, 1);
            wr32(ram, shown, 1);
        }
        if (rd32(ram, asked) == 0)
            wr32(ram, shown + 4, 0);
        const u32 f = rd32(ram, 0x2A9420 + 4 * i);
        if (out(0x202510, {i}) != 0 && ram[f + 0x19B] == 0)
            continue;
        if (out(0x202510, {i}) != 0 && rd32(ram, kHere + 4 * (own + 0x15)) != 0)
            live(0x40u << i);
        if (here(own + 0x17))
            live(0x1000u << i);
        if (here(own + 0x19) && here(own + 0x18))
            live(0x200000u << i);
        if (here(own + 0x1C) && out(0x233320) != 0)
            live(0x2000000u << i);
    }
    if (out(0x197DB0) != 0) {
        const auto word_of = [&](u32 k) { return rd32(ram, kHere + 4 * k); };
        if (out(0x215E78, {4}) != 0 && out(0x202850) != 0 && word_of(0) != 0 && word_of(2) != 0)
            live(8);
        if (out(0x215E78, {8}) != 0 && out(0x202890) != 0 && word_of(3) != 0 && word_of(15) != 0 && word_of(16) != 0 && s32(out(0x1B9DF8)) > 0)
            live(0x800);
        if (here(0x3E) && out(0x233320) != 0)
            live(0x1000000);
        if (here(0x1C) && here(0x29) && here(0x3E) && out(0x202850) != 0)
            live(0x4000);
        if (here(4))
            live(0x100);
        if (here(5))
            live(0x800000);
        if (out(0x201A88, {4}) != 0 && out(0x2154F0, {4}) == 0)
            live(0x200);
        if (here(6))
            wr32(ram, kLive, 0xF8000);
    }
    if (out(0x197A78) != 0)
        live(0x10);
    live(0x20);
    if (out(0x1978A0) == 4) {
        const u32 stage = out(0x197A98), up = rd32(ram, kLive) & 8;
        wr32(ram, 0x356C10, stage == 9 || stage == 11);
        if (stage != 11 || up != 0)
            wr32(ram, 0x356C14, stage == 9 ? up >> 3 : stage == 11 ? rd32(ram, 0x35601C) >= 0x551 : 0);
    }
    const u32 kind = rd32(ram, 0x2A8BF8);
    bool shadows = false;
    if (out(0x19AAA8) == 0 && !(kind == 7 && out(0x1AD560) != 0) && out(0x197C98) == 0) {
        const u32 mode = out(0x1978A0);
        shadows = mode == 6 || mode == 7 || (mode == 4 && !(kind == 8 && rd32(ram, 0x356C04) != 0) && kind != 1 && kind != 10);
    }
    if (shadows)
        raise(ram, kParts, 1);
    out(0x215710);
    out(0x22A980, {(rd32(ram, kLive) & 8) != 0 && out(0x197A98) == 5 ? 8u : 0u});
}

void parts_drop(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto asked = [&](u32 a) {
        const bool on = rd32(ram, a) != 0;
        if (on)
            wr32(ram, a, 0), nodes_over(); // what goes may be their pictures
        return on;
    };
    for (u32 k = 0; k < 0x78; k++)
        if (asked(0x1CC9060 + 4 * k))
            out(0x2019F8, {k});
    if (asked(0x356BFC))
        out(0x23F660);
    if (asked(0x356C00))
        out(0x2332E8);
    for (u32 i = 0; i < 2; i++)
        if (asked(0x3579E8 + 4 * i))
            out(0x23A4C0, {i});
}

u32 soft_reset_allowed(std::span<u8> ram, StepCall call, u32 mode) {
    const u32 kind = rd32(ram, 0x2A8BF8);
    if (mode == 11)
        return Out{ram, call}(0x1FDB50) == 0;
    return mode == 1 || mode == 5 || mode == 10 || (mode == 4 && (kind == 1 || kind == 10));
}

void pads_reset(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x1DE530, {out(0x1978A0)}) == 0)
        return;
    const u32 second = out(0x1DE4D8, {1, 1}), first = out(0x1DE4D8, {0, 1});
    if ((second | first) == 0)
        return;
    out(0x201D48);
    out(0x1DE768);
    out(0x2024A0, {0});
    out(0x2024A0, {1});
    for (u32 step : {0x2028B8u, 0x24F078u, 0x1FE3C0u, 0x251030u})
        out(step);
    out(0x22A980, {0});
    if (out(0x1DFFD0) == 0) {
        out(0x196F60, {2});
        return;
    }
    out(0x1DFFD8, {0});
    const u32 mode = out(0x1DFFE0), sub = out(0x1DFFE8);
    out(0x197888, {mode, sub});
}

// 0x1DE1E8: whether Start on a pad that doesn't play means something in `mode`.
u32 start_wanted(std::span<u8> ram, StepCall call, u32 mode, u32 pad) {
    const Out out{ram, call};
    switch (mode) {
    case 0: case 2: case 3: case 9: case 12: case 13: return 0;
    case 4: {
        if (out(0x1A8F70) != 0)
            return 0;
        const u32 kind = rd32(ram, 0x2A8BF8);
        return kind == 1 || kind == 10 || out(0x1BB6C8) != 0 || out(0x1E8930, {pad}) != 0;
    }
    case 5: return out(0x197C98) == 0;
    case 6: case 7: { // 0x1E4E58
        if (out(0x1BB6C8) == 0)
            return 0;
        const u32 now = out(0x1978A0);
        return now < 6 || now > 7 || out(0x197A28) == 2;
    }
    case 8: return rd32(ram, 0x1CCAB44) == 0; // the opening film
    default: return 1;
    }
}

void start_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 mode = out(0x1978A0);
    if (out(0x231730) != 0)
        return;
    for (u32 pad = 0; pad < 2; pad++) {
        if (out(0x1DE1E8, {mode, pad}) == 0)
            continue;
        const u32 buttons = out(0x1DFFF0) != 0 ? 0x8F0 : 0x800; // the Theater's fights: any button
        const u32 joined = 0x357870 + 4 * pad;
        if (out(0x197BF0, {pad}) != 0 || (rd32(ram, 0x356028 + 4 * pad) & buttons) == 0 || rd32(ram, joined) != 0)
            continue;
        wr32(ram, joined, 1);
        if (out(0x1DFFF0) == 0)
            out(0x2248A0, {10, 0, 0x100});
        if (mode == 11 && s32(out(0x197A28)) < 2)
            return;
        if (mode == 4 && out(0x197C08, {pad}) != 0 && out(0x197A28) != 13) // a challenger
            return;
        if (mode != 6 && mode != 7)
            out(0x201D48);
        out(0x1DDE80, {1});
        return;
    }
}

// 0x1DDEA8: Start and Select held on a pad that plays, Select last.
bool quit_held(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const bool theater = out(0x1978A0) == 13;
    for (u32 pad = 0; pad < 2; pad++)
        if ((rd32(ram, 0x356020 + 4 * pad) & 0xFFFFFFF3) == 0x900 && (rd32(ram, 0x356028 + 4 * pad) & 0x100) != 0 &&
            (theater || out(0x197BF0, {pad}) != 0))
            return true;
    return false;
}

void quit_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (out(0x231730) != 0 || out(0x215E78, {1}) == 0 || !quit_held(ram, call))
        return;
    out(0x2248A0, {10, 0, 0x100});
    wr32(ram, 0x35786C, 1);
    out(0x201D48);
    out(0x1DDE80, {1});
    wr32(ram, 0x2E0F98, 0);
    wr32(ram, 0x1E346E8, 0);
}

void time_attack_log(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kLog = 0x1E33D40, kAt = 0x357C00, kWritten = 0x3575FC, kCleared = 0x357600;
    if (rd32(ram, 0x2A8BF8) == 5) {
        const u32 g = rd32(ram, 0x3575F8), who = rd32(ram, g + 0x30), log = kLog + 0x68 * who;
        wr32(ram, kAt, who);
        if (rd32(ram, 0x356074) != 1) {
            wr32(ram, kWritten, 0);
        } else if (rd32(ram, kWritten) == 0) {
            ram[log] = ram[g + 0x2B];
            ram[log + 0x14] = u8(out(0x1E5070, {ram[g + 0x2A]}));
            ram[log + 0x15] = u8(out(0x1E5070, {ram[g + 0x29]}));
            const u32 n = ram[log + 1], row = log + 0x18 + 0x10 * n;
            for (u32 k = 0; k < 12; k += 4)
                wr32(ram, row + k, rd32(ram, g + 0x38 + k));
            u32 frames = rd32(ram, row);
            if (n != 0)
                frames -= rd32(ram, row - 0x10);
            else if (rd32(ram, log + 0xC) == 0)
                frames -= rd32(ram, row + 4);
            wr32(ram, row + 12, frames * 100 / 60); // hundredths of a second
            ram[log + 1]++;
            wr32(ram, kWritten, 1);
        }
        if (out(0x197A28) != 0x13) {
            wr32(ram, kCleared, 0);
        } else if (rd32(ram, kCleared) == 0) {
            ram[log] = ram[log + 1] = 0;
            for (u32 k = 0; k < 0x50; k += 4)
                wr32(ram, log + 0x18 + k, 0);
            wr32(ram, log + 0xC, rd32(ram, log + 0xC) + 1);
            wr32(ram, kCleared, 1);
        }
    }
    out(0x26BBB0, {0});
}

void film_step(std::span<u8> ram, StepCall call, u32 film) {
    const Out out{ram, call};
    if (out(0x1A8F70) == 0)
        on_state(out, film, 0x20, film);
}

void film_turn(std::span<u8> ram, StepCall call, u32 film) {
    const Out out{ram, call};
    if (out(0x1A8F70) != 0)
        return;
    out(0x268508, {film});
    on_state(out, film, 0x18, film);
}

void film_request(std::span<u8> ram, StepCall call, u32 film) {
    const Out out{ram, call};
    const u32 how = on_state(out, film, 0x38, rd32(ram, film + 0xF8));
    if (how != 0) {
        if ((how & 2) != 0) {
            const u32 state = rd32(ram, film + 4), table = rd32(ram, state + 0x28);
            out(rd32(ram, table + 0x34), {state + u32(half(ram, table + 0x30))});
        }
        constexpr u32 kStates[] = {0x60, 0x8C, 0x34, 8, 0xCC};
        if (const u32 to = rd32(ram, film + 0xF8); to >= 1 && to <= 5)
            out(0x268638, {film, film + kStates[to - 1], how});
        else if (to == 6)
            out(0x268638, {film, rd32(ram, rd32(ram, film + 4) + 8), how});
    }
    wr32(ram, film + 0xF8, 0);
}

void film_enter(std::span<u8> ram, StepCall call, u32 film, u32 state, u32 how) {
    wr32(ram, state + 8, rd32(ram, film + 4));
    wr32(ram, film + 4, state);
    on_state(Out{ram, call}, film, (how & 4) != 0 ? 8 : 0x10, film);
}

void film_events(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (rd32(ram, kFilm + 4) != kFilm + 0x60)
        return;
    const auto write = [&](u32 rec) {
        const u32 film = rd32(ram, kFilm);
        out(rd32(ram, film + 0x1C), {film + u32(half(ram, film + 0x18)), out(0x267730, {film}), rec});
    };
    if (rd32(ram, 0x2DFD48) != 0)
        write(0x2DFD40);
    if (rd32(ram, 0x2DFD80) != 0)
        write(0x2DFD78);
    write(0x2DFEC0);
}

void banner_draw(std::span<u8> ram, StepCall call, u32 b) {
    const Out out{ram, call};
    const u32 size = rd32(ram, b + 0x14);
    if (size != 2 && size != 3) {
        wr32(ram, b, 0);
        return;
    }
    const s32 step = size == 2 ? 0x1B0 : 0x340, tall = size == 2 ? 0x1E0 : 0x3C0;
    const F s = real(ram, b + 0x58);
    const s32 w = ee::to_int(s * F::raw(size == 2 ? 0x43F00000u : 0x44700000u));
    const s32 h = size == 2 ? w : ee::to_int(s * F::raw(0x44740000u));
    s32 x = word(ram, b + 8) + step / 2 - w / 2;
    const s32 y = word(ram, b + 12) + tall / 2 - h / 2;
    out(0x1EF420, {rd32(ram, b + 0x10)});
    for (u32 at = b + 0x18; ram[at] != 0; at++, x += step)
        out(0x1EF7F0, {u32(x), u32(y), u32(w), u32(h), u32(s32(s8(ram[at]))), 0}, {rd32(ram, b + 0x68), 0x3F800000});
}

void banners(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const F eight = F::raw(0x41000000);
    for (u32 b = 0x392730, k = 0; k < 16; k++, b += 0x74) { // {what, frames, ...}: growing, there, going
        if (out(0x197A48) == 0)
            wr32(ram, b, 0);
        const s32 what = word(ram, b);
        if (what < 1 || what > 3) {
            wr32(ram, b, 0);
            continue;
        }
        out(0x1EFE50, {b});
        const bool runs = out(0x1A8F70) == 0;
        if (what != 2 && runs) {
            put(ram, b + 0x58, real(ram, b + 0x58) + real(ram, b + 0x60));
            put(ram, b + 0x68, real(ram, b + 0x68) + real(ram, b + 0x6C));
        }
        if (runs && (what != 2 || word(ram, b + 0x70) >= 0))
            wr32(ram, b + 4, rd32(ram, b + 4) - 1);
        if (word(ram, b + 4) > 0)
            continue;
        if (what == 1) {
            wr32(ram, b + 4, rd32(ram, b + 0x70));
            wr32(ram, b + 0x58, rd32(ram, b + 0x5C));
            wr32(ram, b + 0x68, 0x3F800000);
            wr32(ram, b, 2);
        } else if (what == 2) {
            const F to = real(ram, b + 0x64);
            wr32(ram, b + 4, 8);
            wr32(ram, b + 0x6C, 0xBE000000);
            put(ram, b + 0x5C, to);
            put(ram, b + 0x60, (to - real(ram, b + 0x58)) / eight);
            wr32(ram, b, 3);
        } else {
            wr32(ram, b, 0);
        }
    }
}

void stage_light_mean(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    if (rd32(ram, 0x35733C) == 0)
        return;
    const F most = real(ram, 0x355944);
    wr32(ram, 0x357340, 0);
    F sum, n;
    for (u32 i = 0; i < 2; i++) {
        const F d = ee::int_to_f(word(ram, rd32(ram, 0x2A9420 + 4 * i) + 0xDAC));
        if (out(0x215E60, {0x40, i}) != 0 && !(d < F()) && !(most < d)) {
            sum = sum + d;
            n = n + F::raw(0x3F800000);
        }
    }
    if (F() < n)
        sum = sum / n;
    put(ram, 0x357344, sum);
    if (out(0x197A48) != 0 && rd32(ram, rd32(ram, kFilm + 4) + 0x20) != 0)
        wr32(ram, 0x357A78, rd32(ram, 0x357A78) + 1);
}

void sound_channels(std::span<u8> ram, StepCall call) {
    if (rd32(ram, 0x1CCA8C8) == ~0u)
        return;
    const u32 busy[2] = {rd32(ram, 0x1CCA8C8), rd32(ram, 0x1CCA8CC)}; // a bit per channel that has ended
    wr32(ram, 0x1CCA8C8, ~0u);
    wr32(ram, 0x1CCA8CC, ~0u);
    constexpr u32 kKept = 1u << 0 | 1u << 3 | 1u << 8 | 1u << 9 | 0xFFu << 11; // 0, 3, 8, 9, 11 to 18
    for (u32 k = 0; k < 36; k++) {
        const u32 c = 0x1CCA6B8 + 12 * k, id = rd16(ram, c);
        const u32 bit = k < 12 ? k : k - 12;
        if (!(id < 19 && (kKept >> id & 1) != 0) && half(ram, c + 10) < 1 && (busy[k <= 11] >> (bit & 31) & 1) != 0)
            wr16(ram, c, 0);
    }
    for (u32 k = 0; k < 36; k++)
        if (const u32 left = 0x1CCA6B8 + 12 * k + 10; half(ram, left) > 0)
            wr16(ram, left, u16(rd16(ram, left) - 1));
    Out{ram, call}(0x2254C0);
}

void nodes_tick(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kFirst = 0x1CD7B64, kLast = 0x1CD7B60, kFree = 0x1CD7C24, kCount = 0x35726C, kMost = 0x357270;
    if (rd32(ram, 0x357274) == 0)
        return;
    if (rd32(ram, 0x357278) != 0) {
        out(0x233548);
        return;
    }
    const auto drop = [&](u32 node, u32 next) { // to the free list
        if (const u32 end = rd32(ram, node + 0x10); end != 0)
            out(end, {node});
        const u32 before = rd32(ram, node);
        wr32(ram, before + 4, next);
        wr32(ram, next == 0 ? kLast : next, before);
        const u32 spare = rd32(ram, kFree);
        wr32(ram, node + 4, spare);
        if (spare != 0)
            wr32(ram, spare, node);
        wr32(ram, node, 0x1CD7C20);
        wr32(ram, kCount, rd32(ram, kCount) - 1);
        wr32(ram, kFree, node);
    };
    for (u32 node = rd32(ram, kFirst), next; node != 0; node = next) {
        next = rd32(ram, node + 4);
        if ((rd32(ram, node + 0x18) & 0x10000) != 0)
            drop(node, next);
    }
    out(0x240530);
    // Too slow a frame (0x356000, the loop's time) gives up nodes, down to 90.
    const s32 most = std::max(word(ram, kCount) - 100 * (word(ram, 0x356000) - 0x61), 0x5A);
    if (word(ram, kCount) >= most)
        for (u32 node = rd32(ram, kFirst), next; node != 0; node = next) {
            next = rd32(ram, node + 4);
            if ((rd32(ram, node + 0x18) & 0x4000000) != 0)
                drop(node, next);
            if (word(ram, kCount) < most)
                break;
        }
    const bool near = call == hook_call_f && dispatch_unwatched(), held = nodes_hold(ram, call);
    s32 runs = -1; // whether the pieces move (running): asked again after any that may change it
    for (u32 node = rd32(ram, kFirst); node != 0; node = rd32(ram, node + 4)) {
        // Hundreds in a splash, one behind the other: the next one is on its way while this one moves.
        // (Of one that is held only its first line is read here.)
        if (const u32 next = rd32(ram, node + 4); next != 0 && next + 0xC0 <= ram.size())
            for (u32 k = 0; k < (held ? 0x20u : 0xC0u); k += 0x20)
                __builtin_prefetch(ram.data() + next + k, 1);
        const u32 how = rd32(ram, node + 8);
        if (held && how == 0x237D48 && rd16(ram, node + 0x1C) == 0) {
            nodes_born(ram, node);
            continue;
        }
        if (held && (how == 0x237D48 || how == 0x237708) && rd16(ram, node + 0x1C) != 0) {
            if (runs < 0)
                runs = out(0x197A48) != 0 && rd32(ram, rd32(ram, 0x2DFBBC) + 0x20) != 0;
            if (runs != 0) {
                nodes_move(node, how == 0x237708);
                continue;
            }
        }
        runs = -1;
        if (near && (how == 0x237D48 || how == 0x2383A8 || how == 0x238D10))
            node_fall(ram, call, node, how == 0x237D48 ? Fall::flat : how == 0x2383A8 ? Fall::solid : Fall::tinted);
        else
            out(how, {node});
    }
    if (held)
        nodes_start();
    wr32(ram, kMost, rd32(ram, kCount));
}

void main_loop_head(std::span<u8> ram, StepCall call, u32 pad1, u32 pad2) {
    const Out out{ram, call};
    out(0x250DA8);
    out(0x251030);
    out(0x269090);
    out(0x2684A8, {kFilm});
    wr32(ram, 0x356018, rd32(ram, 0x356018) + 1);
    out(0x1EF7D0);
    out(0x1FEA50);
    out(0x268458, {kFilm});
    out(0x269078);
    input_frame(ram, pad1, pad2);
    out(0x1DDF80);
    out(0x1DE2C8);
    out(0x1E9E10);
    if (out(0x215E50, {0x200}) != 0)
        out(0x201908, {0});
    for (u32 step : {0x202948u, 0x202638u, 0x203E00u})
        out(step);
}

void main_loop_mode(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    constexpr u32 kModes[14] = {0x229C38, 0x1E0728, 0x1E0AA0, 0x1E1A20, 0x1DEB40, 0x1E1208, 0x1E4A68, 0x1E6BA0, 0, 0x1EB908, 0, 0x1FD6F0, 0x26C178, 0x213518};
    if (const u32 mode = out(0x1978A0); mode < 14 && kModes[mode] != 0) {
        out(kModes[mode]);
        if (mode == 4)
            out(0x26BD88);
    }
}

// Main mode 0: the resident files, the memory card's system data, then the notice.
void boot_frame(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const auto next = [&](u32 state) { out(0x197A18, {state}); };
    switch (out(0x197A28)) {
    case 0:
        out(0x229B90);
        next(1);
        break;
    case 1:
        if (out(0x2291A8) == 0)
            break;
        out(0x231B70);
        next(2);
        break;
    case 2:
        if (out(0x231730) != 0)
            break;
        out(0x1E1F98);
        out(0x229C10);
        out(0x1EDC00);
        next(3);
        break;
    case 3:
        if (out(0x1EDC10) != 0)
            break;
        out(0x197CB8, {out(0x22A0D8)});
        out(0x2210D8);
        out(0x197CA8, {1});
        out(0x197888, {5, 0});
        break;
    default: break;
    }
    out(0x1EDB78);
}

void main_loop_tail(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    out(0x1DE5B8);
    out(0x2315F8);
    out(0x1EFFA8);
    if (out(0x215E50, {8}) != 0)
        out(0x240228);
    for (u32 step : {0x22CAA0u, 0x233768u, 0x1978D0u, 0x215648u, 0x2157D8u, 0x20A1E0u, 0x228D90u, 0x222958u, 0x223EB8u, 0x214CB8u})
        out(step);
    out(0x22E040); // the card's driver
}

void main_loop_frame(std::span<u8> ram, StepCall call, u32 pad1, u32 pad2) {
    main_loop_head(ram, call, pad1, pad2);
    main_loop_mode(ram, call);
    main_loop_tail(ram, call);
}

} // namespace t4r::fight
