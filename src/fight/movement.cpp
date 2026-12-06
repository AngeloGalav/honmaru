#include "fight/movement.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "fight/body.h"
#include "fight/demo.h"
#include "fight/facing.h"
#include "fight/tracking.h"
#include "sdk/atan2.h"
#include "sdk/cvt.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

constexpr u32 kAngle = 0x38C90FDB;   // 2pi / 65536 (every factor f32@0x354ED4..0x354F44)
constexpr u32 kToUnits = 0x4622F983; // 65536 / 2pi (f32@0x354F48..0x354F50)
constexpr u32 kPi = 0x40490FDB, kNegPi = 0xC0490FDB, kTwoPi = 0x40C90FDB, kUnits = 0x477FFF00; // 65535.0
constexpr u32 kRate = 0x356060; // f32, a global the routine reads (gp-relative)
constexpr u32 kInv256 = 0x3B800000, kSix = 0x40C00000, kHalf = 0x3F000000, kOne = 0x3F800000;
constexpr u32 k3072 = 0x45400000, k1200 = 0x44960000;

bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }
bool le(u32 a, u32 b) { return ee::compare(a, b) <= 0; }
bool is_zero(u32 a) { return ee::compare(a, 0) == 0; }

s32 h16(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }

// The u16 angle a in radians: a * k, or (a - 0x10000) * k above 0x7FFF.
u32 radians(u32 a) {
    a &= 0xFFFF;
    return a > 0x7FFF ? ee::mul(ee::from_int(s32(a) - 0x10000), kAngle) : ee::mul(kAngle, ee::from_int(s32(a)));
}

// An angle in (-pi, pi]: x - 2pi above pi, x + 2pi below -pi.
u32 wrap(u32 x) {
    if (lt(kPi, x))
        return ee::sub(x, kTwoPi);
    if (lt(x, kNegPi))
        return ee::add(x, kTwoPi);
    return x;
}

// A s16 angle difference as radians: s16(d % 65535) * 2 * pi / 65535, wrapped.
u32 delta_radians(s32 d) {
    const u32 r = ee::from_int(s16(d % 65535));
    return wrap(ee::div(ee::mul(ee::add(r, r), kPi), kUnits));
}

s32 mul32(s32 a, s32 b) { return s32(u32(a) * u32(b)); }

void add_xz(std::span<u8> ram, u32 a, u32 dx, u32 dz) {
    wr32(ram, a, ee::add(rd32(ram, a), dx));
    wr32(ram, a + 8, ee::add(rd32(ram, a + 8), dz));
}
void sub_xz(std::span<u8> ram, u32 a, u32 dx, u32 dz) {
    wr32(ram, a, ee::sub(rd32(ram, a), dx));
    wr32(ram, a + 8, ee::sub(rd32(ram, a + 8), dz));
}

// The turn limit k * 65535 / 360 (k degrees in 16-bit angle units).
s32 degrees(s32 k) { return s16((k * 65535) / 360); }

struct Mover {
    std::span<u8> ram;
    u32 f, o;
    const MovementHooks& h;

    u32 call(u32 addr, std::initializer_list<u32> args, std::initializer_list<u32> fargs = {}) {
        return h.call(ram, addr, args.begin(), u32(args.size()), fargs.begin(), u32(fargs.size()));
    }
    u32 rec() const { return rd32(ram, f + 0xC0); }
    s32 frame() const { return h16(ram, f + 0x94); }
    // s16(rec+0x30 + 1 - frame): the move's frames left, 1 when none.
    s32 left() const {
        const s32 v = s16(u16(ram[rec() + 0x30] + 1 - rd16(ram, f + 0x94)));
        return v > 0 ? v : 1;
    }
    s32 diff(u32 a, u32 b, u32 bias = 0) const { return s16(u16(rd16(ram, f + a) - bias - rd16(ram, f + b))); }

    // 0x1AFE78..0x1AFED0: s0 against the overshoot limit, then +0x8C and +0x7E (and +0xE) moved by it;
    // state 7 once the move's frame +0x30 is reached.
    void apply(s32 s0, s32 lim2, bool also_e) {
        const s32 over = s16(turn_overshoot(s0, h16(ram, f + 0x8C), lim2));
        if (over != 0) {
            s0 = over;
            ram[f + 0x182] = 7;
        }
        wr16(ram, f + 0x8C, u16(s0 + rd16(ram, f + 0x8C)));
        const u16 y = u16(s0 + rd16(ram, f + 0x7E));
        if (also_e)
            wr16(ram, f + 0xE, y);
        wr16(ram, f + 0x7E, y);
        if (!(frame() < s32(ram[rec() + 0x30])))
            ram[f + 0x182] = 7;
    }
    void face(s32 v) { // 0x1B03E4..0x1B0404
        const u16 y = u16(v);
        wr16(ram, f + 0xE, y);
        wr16(ram, f + 0x7E, y);
        if (ram[f + 0x25F] == 0)
            ram[f + 0x198] = 1;
    }
    s32 rate_divisor() const { // 50000 / (fptoui(rate) + 5000), unsigned
        const u32 d = sdk::fptoui_sat(rd32(ram, kRate)) + 0x1388;
        return s16(d ? 50000u / d : 0xFFFFFFFFu);
    }

    void state_switch();
    void tail(s16 yaw0, const u32 (&old)[4]);
};

void Mover::state_switch() {
    const u8 st = ram[f + 0x182];
    switch (st) {
    case 0:
        wr16(ram, f + 0x7E, rd16(ram, f + 0xE));
        return;
    case 1: {
        const s32 s0 = turn_clamp(s16(ee_idiv(diff(0x8A, 0x7E), left())), 0x1555);
        apply(s0, 0x7FFF, true);
        return;
    }
    case 2:
    case 3:
    case 5:
    case 6: {
        const bool back = st == 5 || st == 6;
        if (h16(ram, o + 0x2C6) != 0 && ram[f + 0x17D] != 0 && h16(ram, f + 0x9A) < 9) {
            // 0x1AEE98 inlined, with the target turned around in states 5 and 6.
            wr16(ram, f + 0x2BE, u16(ram[rec() + 0x30] - rd16(ram, f + 0x94)));
            if (h16(ram, f + 0x2BE) <= 0)
                wr16(ram, f + 0x2BE, 1);
            wr16(ram, f + 0x2C0, u16(ee_idiv(diff(0x7C, 0x7E, back ? 0x8000 : 0), h16(ram, f + 0x2BE))));
            wr16(ram, f + 0x2C0, u16(turn_clamp(h16(ram, f + 0x2C0), 0x9F4)));
            ram[f + 0x182] = 0xD;
            return;
        }
        const s32 n = left();
        s32 lim = degrees(ram[f + 0x261] ? 1 : h16(ram, f + 0x9A) < 8 ? 3 : 14);
        if (st == 3 || st == 6)
            lim >>= 1;
        const s32 s0 = turn_clamp(s16(ee_idiv(diff(0x7C, 0x7E, back ? 0x8000 : 0), n)), lim);
        apply(s0, 0x5555, false);
        return;
    }
    case 4: {
        if (h16(ram, f + 0x2BE) != 0)
            return;
        if (h16(ram, o + 0x2C6) != 0 && ram[f + 0x17D] != 0)
            return;
        const s32 s0 = s16(ee_idiv(diff(0x7C, 0x7E), left()));
        const s32 lim = degrees(ram[f + 0x261] ? 1 : h16(ram, f + 0x9A) < 8 ? 2 : 3);
        apply(turn_clamp(s0, lim), 0xE38, false);
        return;
    }
    case 7: {
        const u32 r = rec();
        const bool hold = h16(ram, f + 0x152) != 0 && ram[r + 0x1D] != 0 && ram[f + 0x261] == 0;
        if (hold && !(frame() < s32(ram[r + 0x31]))) {
            wr16(ram, f + 0x2BE, 0);
            wr16(ram, f + 0x2C0, 0);
            return;
        }
        const s32 a0 = frame(), a2 = ram[r + 0x30];
        if (!(a2 < a0) || (a0 - a2) % 5 != 0 || !(h16(ram, f + 0x82) < 0x5556))
            return;
        if (s32(ram[r + 0x1C]) - a0 < 6)
            wr16(ram, f + 0x2BE, 5);
        else
            wr16(ram, f + 0x2BE, u16(ram[r + 0x1C] - rd16(ram, f + 0x94)));
        const s32 n = h16(ram, f + 0x2BE);
        if (n < 0) {
            wr16(ram, f + 0x2BE, 0);
            return;
        }
        const s32 v = ee_idiv(diff(0x8A, 0x7E), n);
        wr16(ram, f + 0x2C0, u16(v));
        wr16(ram, f + 0x2C0, u16(turn_clamp(s16(v), 0x222)));
        return;
    }
    case 8: {
        const u32 r = rec();
        s32 end = ram[r + 0x1E] ? ram[r + 0x1E] : ram[r + 0x1C];
        const s32 at = frame();
        if (end < at)
            return;
        if (end == 0)
            end = 1;
        const s32 v = turn_clamp(s16(ee_idiv(mul32(diff(0x8A, 0x7E), at), end)), 0x38E);
        wr16(ram, f + 0x7E, u16(rd16(ram, f + 0x7E) + v));
        return;
    }
    case 9: {
        s32 lim = 0x71C;
        if (demo_active(ram) && rd32(ram, f + 0x4C) == 0 && ram[f + 0x19D] == 0)
            lim = degrees(call(0x1B2DE8, {f}) ? 10 : 5);
        s32 w = h16(ram, f + 0x9A);
        if (!(w < 9))
            w = 8;
        if (8 < w)
            return;
        const s32 v = turn_clamp(s16(ee_idiv(mul32(diff(0x8A, 0x7E), w), 8)), lim);
        wr16(ram, f + 0x7E, u16(rd16(ram, f + 0x7E) + v));
        return;
    }
    case 10: {
        if (lt(rd32(ram, kRate), k1200))
            return;
        const s32 dx = s32(rd32(ram, f + 0xE0)) - ee::to_int(rd32(ram, f + 0xE00));
        const s32 dz = s32(rd32(ram, f + 0xE4)) - ee::to_int(rd32(ram, f + 0xE08));
        const u32 ang = sdk::atan2f(ee::from_int(dx), ee::from_int(dz));
        const u32 e = rd16(ram, f + 0xE);
        const s32 a0 = s16(ee::to_int(ee::mul(ang, kToUnits)));
        s32 v1 = s16(u16(e - a0));
        if (v1 < 0)
            v1 = s16(u16(0xFFFF - v1));
        const s32 aim = u16(v1) < 0x4000 ? a0 : s16(a0 - 0x8000);
        const s32 t = s16(u16(aim - s32(e)));
        const s32 v = turn_clamp(s16(ee_idiv(mul32(t, frame()), ram[rec() + 0x1C])), 0x5B0);
        ram[f + 0x198] = 1;
        const u16 y = u16(rd16(ram, f + 0xE) + v);
        wr16(ram, f + 0x7E, y);
        wr16(ram, f + 0xE, y);
        return;
    }
    case 11: {
        const s32 at = frame();
        const u32 r = rec();
        if (s32(ram[r + 0x1C]) < at)
            return;
        const s32 side = s16(ee::to_int(ee::mul(sdk::atan2f(rd32(ram, f + 0x6C), rd32(ram, f + 0x74)), kToUnits)));
        s32 t = 0x11C7;
        if (h16(ram, f + 0x42) == 7 && h16(ram, f + 0x88) == 2)
            t = -0x71C;
        if (side < 0)
            t = s16(-t);
        t = s16(ee_idiv(mul32(t, at), ram[r + 0x1C]));
        const u16 e = u16(rd16(ram, f + 0x8A) - t);
        wr16(ram, f + 0xE, e);
        wr16(ram, f + 0x7E, u16(turn_toward(s16(e), h16(ram, f + 0x7E), 5)));
        ram[f + 0x198] = 1;
        return;
    }
    case 14:
    case 15:
    case 16:
    case 17:
    case 18: {
        static constexpr s32 kDiv[] = {0x28, 0x1E, 0x14, 0xA, 5};
        face(turn_toward(h16(ram, f + 0x7C), h16(ram, f + 0xE), kDiv[st - 14]));
        return;
    }
    case 19: {
        const s32 d = rate_divisor();
        face(turn_toward(h16(ram, f + 0x7C), h16(ram, f + 0xE), d));
        return;
    }
    case 20:
    case 21:
    case 22:
    case 23:
    case 24: {
        static constexpr s32 kDiv[] = {0x28, 0x1E, 0x14, 0xA, 5};
        const s32 a = track_back_angle(ram, f);
        face(turn_toward(a, h16(ram, f + 0xE), kDiv[st - 20]));
        return;
    }
    case 25: {
        const s32 d = rate_divisor();
        const s32 a = track_back_angle(ram, f);
        face(turn_toward(a, h16(ram, f + 0xE), d));
        return;
    }
    case 26:
    case 27:
    case 28:
    case 29:
    case 30:
    case 36:
    case 37:
    case 38:
    case 39:
    case 40:
        if (track_start(ram, f, o))
            return;
        [[fallthrough]];
    case 31:
    case 32:
    case 33:
    case 34:
    case 35:
    case 41:
    case 42:
    case 43:
    case 44:
    case 45: {
        // (state - base) picks the limit: 0x222, 0x2D8, 0x4FA, 0x9F4, then 0x105A with the wide lim2.
        static constexpr s32 kLim[] = {0x222, 0x2D8, 0x4FA, 0x9F4, 0x105A};
        const bool flag = st >= 36;
        const u32 k = st == 35 || st == 45 ? 4 : (st - (flag ? (st >= 41 ? 41 : 36) : (st >= 31 ? 31 : 26)));
        track_step(ram, f, kLim[k], k == 4 ? 0x7FFF : 0x5555, flag ? 1 : 0);
        return;
    }
    case 46: {
        const u32 x = ee::from_int(ee::to_int(ee::sub(0, rd32(ram, f + 0xE00))));
        const u32 z = ee::from_int(ee::to_int(ee::sub(0, rd32(ram, f + 0xE08))));
        const s32 a = s16(ee::to_int(ee::mul(sdk::atan2f(x, z), kToUnits)));
        const u16 y = u16(turn_toward(a, h16(ram, f + 0xE), 5));
        wr16(ram, f + 0xE, y);
        wr16(ram, f + 0x7E, y);
        return;
    }
    default: // 12, 13 and 47 up
        return;
    }
}

void Mover::tail(s16 yaw0, const u32 (&old)[4]) {
    // The root offset: entry +0x160 of the table at (f+0xF08)+0x18C turned with the yaw change.
    const s32 idx = h16(ram, f + 0x160);
    if (idx != -1 && ram[f + 0x25F] == 0) {
        const u32 a = delta_radians(s16(u16(yaw0 - rd16(ram, f + 0x7E))));
        const u32 e = rd32(ram, rd32(ram, f + 0xF08) + 0x18C) + u32(mul32(idx, 0x90));
        const u32 d[4] = {ee::sub(rd32(ram, e + 0x70), rd32(ram, f + 0xE00)), 0,
                          ee::sub(rd32(ram, e + 0x78), rd32(ram, f + 0xE08)), kOne};
        u32 r[4];
        rot_y_offset(a, d, r);
        add_xz(ram, f + 0x0, r[0], r[2]);
        add_xz(ram, f + 0xE00, r[0], r[2]);
        add_xz(ram, f + 0x14, r[0], r[2]);
    }
    auto count_down = [&](u32 a) { // to zero, not below
        const u16 v = u16(rd16(ram, f + a) - 1);
        wr16(ram, f + a, s16(v) < 0 ? 0 : v);
    };
    auto tick_down = [&](u32 a) { // when positive
        if (h16(ram, f + a) > 0)
            wr16(ram, f + a, u16(rd16(ram, f + a) - 1));
    };
    auto count_up_sat = [&](u32 a) {
        const u16 v = rd16(ram, f + a);
        wr16(ram, f + a, v > 0xFFFE ? 0xFFFF : u16(v + 1));
    };
    auto count_down_sat = [&](u32 a) {
        const u16 v = rd16(ram, f + a);
        wr16(ram, f + a, v == 0 ? 0 : u16(v - 1));
    };
    auto step_down = [&](u32 a) { // when non-zero, to zero, not below
        if (h16(ram, f + a) != 0)
            count_down(a);
    };
    count_down(0x2D0);
    tick_down(0x2C6);
    tick_down(0x2AC);
    count_up_sat(0x2D6);
    count_up_sat(0x2E0);
    count_down_sat(0x2D8);
    count_down_sat(0x2DA);
    wr16(ram, f + 0x2E4, u16(rd16(ram, f + 0x2E4) + 1));

    const u32 r = rec();
    const s32 at = frame();
    if (at < s32(ram[r + 0x30]) || s32(ram[r + 0x31]) < at)
        ram[f + 0x26B] = 0;
    else
        ram[f + 0x26B] = ram[r + 0x2E] ? 2 : 1;
    if (h16(ram, f + 0x15A) != 0)
        ram[f + 0x261] = 1;
    else
        ram[f + 0x261] = (at < s32(ram[r + 0x1D]) || s32(ram[r + 0x1E]) < at) ? 0 : 1;

    if (at == s32(ram[r + 0x1E]) && h16(ram, f + 0x148) == -1 && at != 1 && ram[f + 0x181] != 2) {
        if (ram[f + 0x173] == 0 || h16(ram, f + 0x158) == 5)
            ram[f + 0x262] = 1;
        else if (ram[f + 0x171] == 14 || (rd32(ram, f + 0xC8) & 4))
            ram[f + 0x263] = 1;
        else
            ram[f + 0x262] = 1;
    }
    if (h16(ram, f + 0x2C4) != 0) {
        count_down(0x2C4);
        if (ram[f + 0x257])
            wr16(ram, f + 0x2C4, 0);
    }
    if (h16(ram, f + 0x2C4) < 0x1F)
        step_down(0x2C2);
    if (h16(ram, f + 0x152) != 0) {
        s32 lo = s32(ram[r + 0x30]) - 3;
        if (!(-1 < lo))
            lo = 1;
        if (!(at < lo) && !(s32(ram[r + 0x30]) < at))
            ram[f + 0x267] = 1;
    }
    if (ram[f + 0x18A])
        ram[f + 0x267] = 1;

    // The guard flags +0xC8 and +0x156.
    const u8 kind = ram[f + 0x17F];
    const u16 input = rd16(ram, f + 0x6CC);
    s32 set = -1; // the value +0xC8 takes at 0x1B0960, or -1
    bool own = false;
    if (kind == 3) {
        const u8 os = ram[o + 0x170];
        set = (os != 4 && os < 5 && !(os < 2)) ? 0x1052 : 0x2821;
    } else if (kind != 0) {
        if (input & 0x10)
            set = 0x4072;
        else if (input & 2)
            set = ram[o + 0x170] == 1 ? 0x5029 : 0x4832;
        else if (input & 0xC)
            set = 0x5822;
        else
            own = true;
    } else if (rd32(ram, r + 0x28) & 8) {
        if (ram[f + 0x1A1] != 0)
            set = (input & 0x30) ? 0x1052 : (input & 6) ? 0x3029 : -1;
        else
            set = (input & 0x10) ? 0x1052 : (input & 2) ? 0x3029 : -1;
    }
    if (own) {
        const s32 v = h16(ram, r + 4);
        wr32(ram, f + 0xC8, u32(v));
        wr16(ram, f + 0x156, u16(rd16(ram, f + 0xC8) & 0x18));
        if ((v & 0x100) && ram[f + 0x1A1] == 0) {
            wr16(ram, f + 0x156, 0);
            wr32(ram, f + 0xC8, u32(v) & 0xFFFFFFE7u);
        }
    } else if (set >= 0) {
        wr32(ram, f + 0xC8, u32(set));
        wr16(ram, f + 0x156, u16(rd16(ram, f + 0xC8) & 0x18));
    }
    if (ram[f + 0x261] != 0 || !(h16(ram, f + 0x82) < 0x4000))
        wr16(ram, f + 0x156, 0);
    else
        wr16(ram, f + 0x156, u16(rd16(ram, f + 0xC8) & 0x18));
    move_state_flag(ram, f);

    if (ram[f + 0x257]) {
        call(0x1A7200, {f, 0xA});
    } else if (ram[f + 0x185] == 0) {
        // 0x1BB4A8() returns 1 on every path, so that test always passes.
        if (ram[f + 0x25F] != 0 && h16(ram, f + 0x152) == 0 && ram[f + 0x176] == 0) {
            if (h16(ram, f + 0x14C) < 0)
                call(0x1A7200, {f, 0xA});
            else
                call(0x1A7180, {f, 0xA});
        }
        if (rd16(ram, f + 0x152) != 0) {
            const u32 r2 = rec();
            if (!(s32(ram[r2 + 0x30]) - frame() < 9)) {
                // 0x2001C8(n): the s8 at 0x2C0989 + 2n below 0x6F, else 4.
                const u8 n = ram[r2 + 0x2C];
                const s32 kind2 = n < 0x6F ? s32(s8(ram[0x2C0989 + 2 * n])) : 4;
                if (kind2 == 2)
                    call(0x1A71E0, {f, 8});
            }
        }
    }
    call(0x1A7060, {f});
    call(0x1B0EC0, {f});
    call(0x1B11E0, {f});

    if (ram[f + 0x257] != 0 || ram[o + 0x257] != 0) {
        wr16(ram, f + 0x2C8, 0);
    } else if (h16(ram, f + 0x2C8) != 0) {
        const u16 v = u16(rd16(ram, f + 0x2C8) - 1);
        wr16(ram, f + 0x2C8, v);
        wr16(ram, f + 0x156, u16(rd16(ram, f + 0x156) & 0xFFE7));
        if (s16(v) < 0)
            wr16(ram, f + 0x2C8, 0);
    }
    step_down(0x2CA);
    if (ram[f + 0x261])
        wr16(ram, f + 0x2CE, 0);
    if (h16(ram, f + 0x2CE) > 0)
        wr16(ram, f + 0x2CE, u16(rd16(ram, f + 0x2CE) - 1));
    else
        wr16(ram, f + 0x2CE, 0);
    if (h16(ram, f + 0x2CE) == 0)
        wr16(ram, f + 0x2CC, 0);

    if (demo_bit(ram, 0x40, h16(ram, f + 0x3C)) && ram[f + 0x263] != 0) {
        call(0x241AD8, {u32(h16(ram, f + 0x3C)), f + 0xE00});
        call(0x216538, {0});
    }
    if (rd32(ram, f + 0x4C) == 0) {
        call(0x1B2118, {f + 0x660}, {rd32(ram, f + 0x14), rd32(ram, f + 0x18), rd32(ram, f + 0x1C)});
        sdk::quad_scale3(ram, f + 0x660, f + 0x660, rd32(ram, f + 0x670));
    }
    const u32 m = rd32(ram, f + 0x4C);
    if (m == 1 || m == 4 || m == 5) { // these modes keep the position of the frame's start
        wr32(ram, f + 0x8, old[3]);
        wr32(ram, f + 0xE00, old[0]);
        wr32(ram, f + 0xE08, old[1]);
        wr32(ram, f + 0x0, old[2]);
    }
}

} // namespace

void fighter_movement(std::span<u8> ram, u32 f, const MovementHooks& h) {
    const s16 yaw0 = s16(rd16(ram, f + 0x7E));
    const u32 o = demo_active(ram) ? rd32(ram, f + 0x68) : rd32(ram, f + 0x60);
    Mover m{ram, f, o, h};
    ram[f + 0x262] = 0;
    ram[f + 0x263] = 0;
    ram[f + 0x267] = 0;
    const u32 old[4] = {rd32(ram, f + 0xE00), rd32(ram, f + 0xE08), rd32(ram, f + 0x0), rd32(ram, f + 0x8)};
    facing_update(ram, f, o);

    // The move-state drift (+0x172): 1 sets a per-frame step from the move's other record (+0xBC)
    // once its frame +0x1D is reached, 2 applies it until the frame +0x1E.
    const u8 drift = ram[f + 0x172];
    if (drift == 1) {
        const u32 r2 = rd32(ram, f + 0xBC);
        const s32 at = m.frame();
        if (!(at < s32(ram[r2 + 0x1D]))) {
            ram[f + 0x172] = 2;
            s32 n = s32(ram[r2 + 0x1E]) - at;
            if (n == 0)
                n = 1;
            const u32 rate = rd32(ram, kRate);
            const s32 cap = lt(k3072, rate) ? 0xC00 : ee::to_int(rate);
            const u32 s = ee::from_int(ee_idiv(cap - 0x1F4, n));
            wr32(ram, f + 0xD0, u32(ee::to_int(ee::mul(s, sdk::sinf(radians(rd16(ram, f + 0x7C)))))));
            wr32(ram, f + 0xD4, u32(ee::to_int(ee::mul(s, sdk::cosf(radians(rd16(ram, f + 0x7C)))))));
            ram[f + 0x181] = 2;
        }
    } else if (drift == 2) {
        add_xz(ram, f, ee::from_int(s32(rd32(ram, f + 0xD0))), ee::from_int(s32(rd32(ram, f + 0xD4))));
        if (!(m.frame() < s32(ram[rd32(ram, f + 0xBC) + 0x1E]))) {
            wr32(ram, f + 0x0, rd32(ram, f + 0xE00));
            wr32(ram, f + 0x8, rd32(ram, f + 0xE08));
            ram[f + 0x172] = 0;
            wr32(ram, f + 0xD0, 0);
            wr32(ram, f + 0xD4, 0);
        }
    }

    // The move's push (s16 rec+0x16, 1/256 units) along +0xE inside the frames +0x1D - 1 .. +0x1E.
    const u32 r = m.rec();
    const s32 push = h16(ram, r + 0x16);
    if (push != 0 && ram[r + 0x1D] != 0) {
        const s32 at = m.frame();
        if (!(at < s32(ram[r + 0x1D]) - 1) && !(s32(ram[r + 0x1E]) < at)) {
            const u32 p = ee::from_int(push);
            const u32 dx = ee::mul(p, sdk::sinf(radians(rd16(ram, f + 0xE))));
            const u32 dz = ee::mul(p, sdk::cosf(radians(rd16(ram, f + 0xE))));
            sub_xz(ram, f, ee::mul(dx, kInv256), ee::mul(dz, kInv256));
        }
    }

    // The knock-back +0xFC (1/256 units) along +0x162, or +0xE + +0x162.
    const u32 kb = rd32(ram, f + 0xFC);
    if (!is_zero(kb)) {
        const u32 s = ee::mul(kb, kInv256);
        const u32 a = ram[f + 0x18D] ? rd16(ram, f + 0x162) : u16(h16(ram, f + 0xE) + h16(ram, f + 0x162));
        const u32 dx = ee::mul(s, sdk::sinf(radians(a)));
        const u32 dz = ee::mul(s, sdk::cosf(radians(a)));
        sub_xz(ram, f + 0xE00, dx, dz);
        sub_xz(ram, f, dx, dz);
    }

    // The slide (+0x30C/+0x310 for +0x2BC frames), else in a demo the pull toward the partner.
    const u16 slide = rd16(ram, f + 0x2BC);
    if (slide != 0) {
        add_xz(ram, f + 0xE00, rd32(ram, f + 0x30C), rd32(ram, f + 0x310));
        add_xz(ram, f, rd32(ram, f + 0x30C), rd32(ram, f + 0x310));
        wr16(ram, f + 0x2BC, u16(slide - 1));
    } else if (demo_active(ram) && h16(ram, f + 0x14C) > 0) {
        const u32 p = rd32(ram, f + 0x68);
        if (h16(ram, p + 0x14C) != 0) {
            wr32(ram, f + 0x0, ee::add(rd32(ram, f + 0x0), ee::mul(ee::sub(rd32(ram, p + 0x0), rd32(ram, f + 0x0)), kHalf)));
            wr32(ram, f + 0x8, ee::add(rd32(ram, f + 0x8), ee::mul(ee::sub(rd32(ram, p + 0x8), rd32(ram, f + 0x8)), kHalf)));
        }
    }

    // The yaw steps: +0x2C0 for +0x2BE frames; +0x16E for +0x16C frames (and the angle +0x20).
    if (h16(ram, f + 0x2BE) != 0) {
        wr16(ram, f + 0x2BE, u16(rd16(ram, f + 0x2BE) - 1));
        const u16 y = u16(rd16(ram, f + 0x7E) + rd16(ram, f + 0x2C0));
        wr16(ram, f + 0x7E, y);
        if (h16(ram, f + 0x14C) == 1)
            wr16(ram, f + 0xE, y);
    }
    const u16 spin = rd16(ram, f + 0x16C);
    if (spin != 0) {
        const u16 step = rd16(ram, f + 0x16E);
        wr16(ram, f + 0x16C, u16(spin - 1));
        const u16 y = u16(rd16(ram, f + 0x7E) + step);
        wr16(ram, f + 0xE, y);
        const u32 a = delta_radians(s16(step));
        wr16(ram, f + 0x7E, y);
        wr32(ram, f + 0x20, wrap(ee::add(rd32(ram, f + 0x20), a)));
    }

    // The drift table (spec §6 step 1).
    u32 s = 0;
    if (h16(ram, f + 0x2AE) > 0) {
        wr16(ram, f + 0x2AE, u16(rd16(ram, f + 0x2AE) - 1));
        s = ee::add(rd32(ram, f + 0x2E8), s);
    }
    if (h16(ram, f + 0x2B0) > 0) {
        wr16(ram, f + 0x2B0, u16(rd16(ram, f + 0x2B0) - 1));
        const u32 p = rd32(ram, f + 0x2B8);
        const s32 n = h16(ram, f + 0x2CC);
        const s32 v = s16(rd16(ram, p));
        wr32(ram, f + 0x2B8, p + 2);
        s = ee::add(s, ee::from_int(v));
        if (n > 0)
            s = ee::add(s, ee::from_int(mul32(n, 50) - mul32(n - 1, 10)));
    }
    if (!is_zero(s)) {
        const u32 dx = ee::mul(s, sdk::sinf(radians(rd16(ram, f + 0x2B2))));
        const u32 dz = ee::mul(s, sdk::cosf(radians(rd16(ram, f + 0x2B2))));
        add_xz(ram, f + 0xE00, dx, dz);
        add_xz(ram, f, dx, dz);
    }

    // The air step (spec §6 step 2).
    if (ram[f + 0x26F] != 0) {
        if (ram[f + 0x270] != 0) {
            const u32 v = ee::sub(rd32(ram, f + 0x2F0), kSix);
            const u32 hgt = ee::add(rd32(ram, f + 0x304), v);
            wr32(ram, f + 0x2F0, v);
            wr32(ram, f + 0x304, hgt);
            if (lt(hgt, 0))
                wr32(ram, f + 0x304, 0);
            wr32(ram, f + 0x308, 0);
            wr32(ram, f + 0x4, ee::add(rd32(ram, f + 0x304), 0));
        } else {
            const u32 g = ee::add(rd32(ram, f + 0x2EC), kSix);
            wr32(ram, f + 0x2EC, g);
            wr32(ram, f + 0x4, ee::sub(rd32(ram, f + 0x4), ee::add(ee::neg(rd32(ram, f + 0x2F0)), g)));
        }
        if (le(rd32(ram, f + 0x4), 0)) {
            wr32(ram, f + 0x4, 0);
            ram[f + 0x26F] = 0;
            ram[f + 0x270] = 0;
        }
    }

    m.state_switch();
    m.tail(yaw0, old);
}

} // namespace t4r::fight
