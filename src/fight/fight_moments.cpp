// The moments of a fight outside its plain frames (J8.5), ported from docs/specs/fight_moments.md.

#include "fight/fight_moments.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

using ee::F;

constexpr u32 kOne = 0x3F800000, kStride = 0xF20, kCrowd = 0x3560E0;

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
F num(s32 v) { return ee::int_to_f(v); }
void put(std::span<u8> ram, u32 a, F v) { wr32(ram, a, v.bits); }
s32 over(s32 a, s32 b) { return b == 0 ? (a < 0 ? 1 : -1) : b == -1 ? s32(0u - u32(a)) : a / b; } // the R5900's, for 0 too

// An angle in radians as the fighters keep it, 65535 a turn from 0 up.
u16 turn_of(F a) {
    const F pi = F::raw(0x40490FDB), round = F::raw(0x40C90FDB);
    if (pi < a)
        a = a - round;
    else if (a < -pi)
        a = a + round;
    if (a < F())
        a = a + round;
    return u16(ee::to_int(a * F::raw(0x477FFF00) / round));
}
bool of_crowd(ByteSpan ram, u32 f) { return rd32(ram, f + 0x4C) == 1 || rd32(ram, f + 0x4C) == 2; }

} // namespace

void ko_place(std::span<u8> ram, StepCall call, u32 a, u32 b, u32 action) {
    const Out out{ram, call};
    constexpr u32 kPlace = 0x3577E0; // which of the stage's places the round goes on in
    const u32 set = out(0x20CAB8, {0}), was = rd32(ram, kPlace);
    const u32 who = ram[a + 0x19B] == 0 ? b : a, move = rd16(ram, rd32(ram, who + 0xC0) + 0x14);
    const auto stage = [&] { return out(0x197A98); };
    u32 now = was;
    if (action == 8) {
        if ((move == 0x3C6E || move == 0x546E || move == 0x786E) && stage() == 1 && was == 2)
            now = 1;
    } else if (action == 7) {
        const s32 character = half(ram, who + 0x40);
        if (move == 0x63DC && character == 8) {
            if (stage() == 3 && was == 0)
                now = 1;
        } else if (move == 0x63DC && character == 0x14) {
            if (stage() == 5 && was == 3)
                now = 0;
        } else if (move == 0x63DD) {
            if ((stage() == 3 && (was == 2 || was == 3)) || (stage() == 4 && was == 2))
                now = 0;
        } else if (move == 0x8772 || move == 0xCFB2) {
            if (stage() == 4 && (was == 1 || was == 2))
                now = 0;
        } else if (move == 0x3D0) {
            if (stage() == 4 && was < 3)
                now = 3;
        } else if (move == 0x3D3) {
            if (stage() == 1 && out(0x1E2F80, {u32(half(ram, a + 0x48))}) == 1 && was == 1)
                now = 2;
        }
    }
    wr32(ram, kPlace, now);
    if (now == was)
        return;
    const u32 count = set != 0 ? rd32(ram, set + 0x38) : 0, list = set != 0 ? rd32(ram, set + 0x3C) : 0;
    if (count == 0)
        wr32(ram, kPlace, 0);
    const u32 at = count == 0 ? 0 : list + 0x70 * (now % count);
    for (u32 f : {a, b}) {
        const u32 turn = at != 0 ? turn_of(real(ram, at + 0x44)) : 0;
        wr32(ram, f, at != 0 ? rd32(ram, at + 0x30) : 0);
        wr32(ram, f + 8, at != 0 ? rd32(ram, at + 0x38) : 0);
        wr16(ram, f + 0xE, u16(turn));
        wr16(ram, f + 0x7E, u16(turn));
        wr32(ram, f + 0x20, at != 0 ? rd32(ram, at + 0x44) : 0);
    }
    for (u32 k = 0; k < 6; k++)
        for (u32 f : {a, b}) {
            wr32(ram, f + 0x5B0 + 16 * k, rd32(ram, f));
            wr32(ram, f + 0x5B8 + 16 * k, rd32(ram, f + 8));
        }
}

void mark_place(std::span<u8> ram, StepCall call, u32 f, u32 mark, u32 list, u32 sp) {
    const Out out{ram, call};
    const u32 was = sp, moved = sp + 0x10;
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, was + k, rd32(ram, f + 0xE00 + k));
    u32 count = 0, at = 0;
    if (list >= 1 && list <= 3)
        if (const u32 set = out(0x20CAB8, {list == 3 ? 1u : 0u})) {
            count = rd32(ram, set + (list == 1 ? 0x38 : 0x40));
            at = rd32(ram, set + (list == 1 ? 0x3C : 0x44));
        }
    for (u32 i = 0; i < count; i++, at += 0x70) {
        if (rd32(ram, at + 0x60) != mark)
            continue;
        const u32 x = rd32(ram, at + 0x30), z = rd32(ram, at + 0x38);
        for (u32 k : {0u, 0x14u, 0xE00u})
            wr32(ram, f + k, x), wr32(ram, f + k + 8, z);
        const u16 turn = turn_of(real(ram, at + 0x44));
        wr16(ram, f + 0xE, turn);
        wr16(ram, f + 0x7E, turn);
        break;
    }
    out(0x1D4D38, {moved, f + 0xE00, was}); // the feet follow
    for (u32 k = 0; k < 6; k++)
        out(0x1D4CF8, {f + 0x5B0 + 16 * k, f + 0x5B0 + 16 * k, moved});
    out(0x186810, {f});
}

void crowd_stand(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const s32 n = s32(out(0x1B9DF8));
    u32 f = out(0x1B9E08, {0});
    const u32 set = out(0x20CAB8, {1});
    u32 at = set != 0 ? rd32(ram, set + 0x4C) : 0;
    for (s32 k = 0; k < n; k++, f += kStride, at += 0x70) {
        if (of_crowd(ram, f))
            continue;
        out(0x259E00, {f, at + 0x30});
        wr16(ram, f + 0xC, turn_of(real(ram, at + 0x40)));
        const u16 turn = turn_of(real(ram, at + 0x44));
        wr16(ram, f + 0xE, turn);
        wr16(ram, f + 0x7E, turn);
        wr16(ram, f + 0x10, turn_of(real(ram, at + 0x48)));
        wr32(ram, f + 0x20, rd32(ram, at + 0x44));
    }
}

void crowd_hide(std::span<u8> ram, StepCall call) {
    const Out out{ram, call};
    const u32 f = out(0x1B9E08, {0});
    if (out(0x197A98) == 1)
        for (s32 k = 0; k < word(ram, kCrowd); k++)
            ram[f + kStride * u32(k) + 0x19B] = 0;
}

void crowd_clear_near(std::span<u8> ram, StepCall call) {
    u32 f = Out{ram, call}(0x1B9E08, {0});
    const u32 a = rd32(ram, 0x2A9420), b = rd32(ram, 0x2A9424);
    const F a_half = F::raw(0x3F000000);
    const F z = (real(ram, a + 0xE08) + real(ram, b + 0xE08)) * a_half, x = (real(ram, a + 0xE00) + real(ram, b + 0xE00)) * a_half;
    for (s32 k = 0; k < word(ram, kCrowd); k++, f += kStride) {
        if (!of_crowd(ram, f))
            continue;
        const F dx = real(ram, f) - x, dz = real(ram, f + 8) - z;
        if (ee::sqrt(dx * dx + dz * dz) < real(ram, 0x355074)) {
            const u32 body = rd32(ram, f + 0xF0C);
            ram[f + 0x19B] = 0;
            wr32(ram, body + 0xC, 0);
        }
    }
}

void film_roots(std::span<u8> ram, StepCall call, u32 a, u32 b, u32 sp) {
    const Out out{ram, call};
    out(0x267498, {sp, 3, 0x30, 0x10});
    const u32 film = rd32(ram, 0x2DFBB8), self = film + u32(half(ram, film + 0x20));
    const u32 slot = out(0x267730, {film});
    if (out(rd32(ram, film + 0x24), {self, slot, sp}) == 0)
        return;
    out(0x26A198, {sp, a});
    out(0x26A198, {sp, b});
    for (u32 f : {a, b})
        for (u32 to : {f, f + 0x14}) {
            wr32(ram, to, rd32(ram, f + 0xE00));
            wr32(ram, to + 8, rd32(ram, f + 0xE08));
        }
}

void throw_meet(std::span<u8> ram, StepCall call, u32 a, u32 b, bool stay, u32 sp) {
    const Out out{ram, call};
    const u32 kind = rd32(ram, a + 0x4C);
    if (kind != 0 && kind != 6) {
        if (kind < 8) {
            wr32(ram, a, rd32(ram, b + 0xE00));
            wr32(ram, a + 8, rd32(ram, b + 0xE08));
        }
        return;
    }
    if (stay) {
        wr32(ram, a, rd32(ram, b + 0x14));
        wr32(ram, a + 8, rd32(ram, b + 0x1C));
        return;
    }
    const u32 motion = rd32(ram, rd32(ram, a + 0x334));
    out(0x182820, {a});
    out(0x1847D0, {motion, sp, a}, {0});
    out(0x182CC8, {sp, a});
    const F turn = num(s16(0u - rd16(ram, b + 0xE))) * real(ram, 0x354BC4);
    const F x = real(ram, sp), z = real(ram, sp + 8);
    const F c = F::raw(sdk::cosf(turn.bits)), s = F::raw(sdk::sinf(turn.bits));
    const F bx = real(ram, b), bz = real(ram, b + 8), step = F::raw(0x3D800000); // over 16 frames
    const F ax = bx - (bx + (x * c + z * s) - real(ram, a + 0x14));
    put(ram, a, ax);
    wr16(ram, a + 0x2BC, 0x10);
    const F az = bz - (bz + (x * s - z * c) - real(ram, a + 0x1C));
    put(ram, a + 8, az);
    put(ram, a + 0x30C, (bx - ax) * step);
    put(ram, a + 0x310, (bz - az) * step);
}

void turn_matrix_y(std::span<u8> ram, StepCall, u32 turn, u32 to) {
    const u32 angle = (num(s16(turn)) * real(ram, s16(turn) < 0 ? 0x355504 : 0x355500)).bits;
    const F s = F::raw(sdk::sinf(angle)), c = F::raw(sdk::cosf(angle));
    for (u32 k = 0; k < 16; k++)
        wr32(ram, to + 4 * k, k % 5 == 0 ? kOne : 0);
    put(ram, to, c);
    put(ram, to + 8, s);
    put(ram, to + 0x20, -s);
    put(ram, to + 0x28, c);
}

void history_side(std::span<u8> ram, u32 list, u32 a, u32 b, s32 k) {
    const u32 f = half(ram, a + 0x90) == 1 ? a : half(ram, b + 0x90) == 1 ? b : 0;
    const u32 v = f == 0 ? 0x2400 : ((0x8000u - rd16(ram, f + 0xE)) & 0xFFFE) | ram[f + 0x19F];
    wr32(ram, list + 0x44 + 4 * u32(k % 26), v);
}

void wall_sparks(std::span<u8> ram, StepCall call, u32 who, u32 place, s32 turn, u32 sp) {
    const Out out{ram, call};
    for (u32 k = 0; k < 0x20; k += 4) // the rest of the record holds what the stack did
        wr32(ram, sp + k, 0);
    const auto [s, c] = sdk::vu0_sincos((num(s16(turn)) * real(ram, 0x35599C)).bits);
    const F zero, sn = F::raw(s), cs = F::raw(c), one = F::raw(kOne);
    const F m[4][3] = {{zero + cs, zero, zero - sn}, {zero, zero + one, zero}, {zero + sn, zero, zero + cs}, {zero, zero, zero}};
    const auto turned = [&](F x, F y, u32 lane) {
        return ee::madd(ee::madd(ee::madd(m[0][lane] * x, m[1][lane], y), m[2][lane], zero), m[3][lane], one);
    };
    const F low = real(ram, rd32(ram, 0x2A9420 + 4 * who) + 0xDB0) * F::raw(0xC3660000);
    for (s32 k = 0; k < 6; k++) { // each within its sixth of the circle
        const s32 at = s16(k * 0x2AAA + s32(out(0x2A2538)) % 0x2AAA - 0x8000);
        const u32 angle = (num(at) * real(ram, 0x3559A4)).bits;
        const F x = F::raw(sdk::cosf(angle)), y = F::raw(sdk::sinf(angle));
        for (u32 lane = 0; lane < 3; lane++) {
            const F way = turned(x, y, lane), from = turned(zero, low, lane);
            wr16(ram, sp + 0x10 + 2 * lane, u16(ee::to_int(way * real(ram, 0x3559B0))));
            wr32(ram, sp + 4 * lane, u32(ee::to_int(real(ram, place + 4 * lane) + from + way * real(ram, 0x3559A8) * real(ram, 0x3559AC))));
        }
        out(0x197A98);
        out(0x23C178, {0x35, sp});
    }
}

void jump_aim(std::span<u8> ram, StepCall call, u32 f) {
    const Out out{ram, call};
    const F spare = num(half(ram, f + 0x15A)) - F::raw(kOne), lean = num(half(ram, f + 0x286)), seven = spare * F::raw(0x40E00000);
    const F hundred = F::raw(0x42C80000);
    F ahead = lean + F::raw(0x41200000) + seven;
    F up = (real(ram, f + 0x644) + num(word(ram, f + 0x690))) * F::raw(0x3E000000) + lean * F::raw(0x40800000) + F::raw(0x42200000) - seven;
    if (ahead < F())
        ahead = F();
    else if (hundred < ahead)
        ahead = hundred;
    if (hundred < up)
        up = hundred;
    else if (up < -hundred)
        up = -hundred;
    // Twelve bytes a table, the second four bytes after the first on the original's stack.
    const u32 kind = u32(half(ram, f + 0x158));
    const auto table = [&](u32 k) -> s32 { return k < 6 ? rd16(ram, 0x30A690 + 2 * k) : k >= 8 && k < 14 ? rd16(ram, 0x30A6A0 + 2 * (k - 8)) : 0; };
    s32 frames = table(kind + 8);
    if (frames <= 0)
        frames = ram[rd32(ram, f + 0x334) + 0x1C];
    const s32 speed = ee::to_int(up), height = ee::to_int(real(ram, f + 0xE04));
    const s32 goal = table(kind) + ee::to_int(F::raw(out(0x189D18, {f + 0xE00}))), gap = goal - height;
    s32 square = speed * speed + (gap < 0 ? -gap : gap) * 12;
    if (square < 0)
        square = -square;
    const auto at_least_one = [](s32 v) { return v > 0 ? v : 1; };
    s32 flight = at_least_one((speed + ee::to_int(ee::sqrt(num(square)))) / 6);
    s32 from = at_least_one(frames - flight + 1);
    if ((rd32(ram, f + 0xC8) & 4) == 0 && from != 1) {
        flight = flight - 1 + from;
        from = 1;
    }
    if (spare == F()) {
        flight += 10;
        from = at_least_one(frames - flight + 1);
    }
    if (rd32(ram, rd32(ram, f + 0xC0)) == rd32(ram, rd32(ram, f + 0x334))) { // the same motion: no jump back in it
        const s32 now = half(ram, f + 0x94), d = now - from < 0 ? from - now : now - from;
        if (d < 10) {
            const s32 at = at_least_one(now - 10);
            flight += from - at;
            from = at;
        }
    }
    const s32 n = flight + 1;
    if (ee::to_int(up) * n - n * (3 * n) + height < goal)
        up = num(over(gap + n * (3 * n), n));
    if (const s32 left = frames - from + 4; left < flight)
        up = num(over(left * (3 * left) + gap, left));
    put(ram, f + 0x2F0, up);
    ram[f + 0x26F] = 1;
    wr32(ram, f + 0x2EC, 0);
    put(ram, f + 0x2F4, up);
    put(ram, f + 0x2F8, ahead);
    wr16(ram, f + 0x148, 0xFF);
    if (rd16(ram, f + 0x32C) == 0) {
        const u16 way = u16(rd16(ram, f + 0x7C) - 0x8000);
        ram[f + 0x270] = 1;
        wr16(ram, f + 0x2B0, 8);
        wr32(ram, f + 0x300, 0x429C0000);
        wr32(ram, f + 0x304, rd32(ram, f + 0xE04));
        wr16(ram, f + 0x2AE, 0xFF);
        put(ram, f + 0x2E8, ahead);
        wr16(ram, f + 0x2B4, way);
        wr32(ram, f + 0x2B8, 0x30A680);
        wr32(ram, f + 0x2FC, 0);
        wr32(ram, f + 0x308, 0);
        wr16(ram, f + 0x2B2, way);
        return;
    }
    ram[f + 0x270] = 0;
    for (u32 at : {0x2FCu, 0x300u, 0x308u})
        wr32(ram, f + at, 0);
    const u32 hit = rd32(ram, f + 0x338), push = rd32(ram, hit);
    wr32(ram, f + 0x314, push);
    wr32(ram, f + 0x2B8, rd32(ram, push + 8));
    wr16(ram, f + 0x2AE, rd16(ram, push));
    put(ram, f + 0x2E8, num(half(ram, push + 2)));
    wr16(ram, f + 0x2B0, rd16(ram, push + 4));
    const u16 way = u16(rd16(ram, f + 0x7C) - (rd16(ram, hit + 0x1C) - 0x8000)), side = u16(rd16(ram, f + 0x7E) - rd16(ram, hit + 0x28));
    wr16(ram, f + 0x2B4, way);
    wr16(ram, f + 0x2B2, way);
    wr16(ram, f + 0xE, side);
    wr16(ram, f + 0x7E, side);
}

u32 continue_start(std::span<u8> ram, StepCall call, u32 fight) {
    const Out out{ram, call};
    out(0x197BD8, {ram[fight + 0x2E], 0});
    out(0x1E8860, {ram[fight + 0x2E]});
    out(0x197A18, {19});
    out(0x224A48, {0, 0x11A, 1, 0x100});
    out(0x1BB6C0, {0});
    out(0x222EF0, {0x10});
    out(0x198DD0, {out(0x25C028) != 0 ? 0x15u : 8u});
    return 1;
}

} // namespace t4r::fight
