#include "fight/move_setup.h"

#include "base/ee_float.h"
#include "fight/demo.h"
#include "fight/facing.h"
#include "fight/follow.h"
#include "fight/launch.h"
#include "fight/moveset.h"
#include "fight/opponent.h"
#include "fight/pose.h"
#include "fight/setup.h"
#include "fight/speed.h"
#include "fight/stage.h"
#include "fight/view.h"
#include "fight/yaw.h"

namespace t4r::fight {

namespace {

constexpr u32 kPi = 0x40490FDB, kTwoPi = 0x40C90FDB, kMinusPi = 0xC0490FDB;
constexpr u32 k65535 = 0x477FFF00, kOne = 0x3F800000, kInv4096 = 0x39800000;
constexpr u32 kSpeedScale = 0x35609C; // s32 multiplied into the clock speed after a pickup
constexpr u32 kMoveSetupFlag = 0x35778C; // u32 (the original's 0x197DC8)
constexpr u32 kGameFlow = 0x357830;   // u32 (the original's 0x1BB590)

s16 h16(ByteSpan ram, u32 a) { return s16(rd16(ram, a)); }

// One step back into (-pi, pi].
u32 wrap(u32 x) {
    if (ee::compare(kPi, x) < 0)
        return ee::sub(x, kTwoPi);
    if (ee::compare(x, kMinusPi) < 0)
        return ee::add(x, kTwoPi);
    return x;
}

// A radian angle to the u16 turn: wrapped, made positive, scaled by 65535 / 2pi.
u16 to_turn(u32 x) {
    x = wrap(x);
    if (ee::compare(x, 0) < 0)
        x = ee::add(x, kTwoPi);
    return u16(ee::to_int(ee::div(ee::mul(x, k65535), kTwoPi)));
}

// Turn the facing pair back by the record's +0x12 (u16 turn), and the float angle +0x20 with it:
// +0x7E -= turn; +0x20 = wrap(+0x20 - wrap(2pi * s16 turn / 65535)); +0x0E = +0x7E.
void turn_back(std::span<u8> ram, u32 f, u32 rec) {
    wr16(ram, f + 0x7E, u16(rd16(ram, f + 0x7E) - rd16(ram, rec + 0x12)));
    const u32 d = ee::from_int(h16(ram, rec + 0x12)); // s16 % 65535 is the s16 itself
    const u32 a = wrap(ee::div(ee::mul(ee::add(d, d), kPi), k65535));
    wr32(ram, f + 0x20, wrap(ee::sub(rd32(ram, f + 0x20), a)));
    wr16(ram, f + 0x0E, rd16(ram, f + 0x7E));
}

// Half a turn: +0x20 = wrap(+0x20 + pi), +0x7E -= 0x8000.
void half_turn(std::span<u8> ram, u32 f) {
    wr16(ram, f + 0x7E, u16(rd16(ram, f + 0x7E) - 0x8000));
    wr32(ram, f + 0x20, wrap(ee::add(rd32(ram, f + 0x20), kPi)));
}

bool mode_145(u32 mode) { return mode == 1 || mode == 4 || mode == 5; }

// The reaction sub-block at block+slot: its pointer and fields to the fighter, the angle
// +0x2B4/+0x2B2 = +0x7C - (u16 block+turn - 0x8000).
void apply_sub(std::span<u8> ram, u32 f, u32 blk, u32 slot, u32 turn) {
    const u32 sub = rd32(ram, blk + slot);
    wr32(ram, f + 0x314, sub);
    wr32(ram, f + 0x2B8, rd32(ram, sub + 8));
    wr16(ram, f + 0x2AE, rd16(ram, sub + 0));
    wr32(ram, f + 0x2E8, ee::from_int(h16(ram, sub + 2)));
    wr16(ram, f + 0x2B0, rd16(ram, sub + 4));
    const u16 a = u16(rd16(ram, f + 0x7C) - (rd16(ram, blk + turn) - 0x8000));
    wr16(ram, f + 0x2B4, a);
    wr16(ram, f + 0x2B2, a);
}

void face_by(std::span<u8> ram, u32 f, u16 d) {
    const u16 v = u16(rd16(ram, f + 0x7E) - d);
    wr16(ram, f + 0x0E, v);
    wr16(ram, f + 0x7E, v);
}

// The no-pickup path: advance the fixed-point move clock (or hold on the record's +0x1F frame).
void clock_step(std::span<u8> ram, u32 f, u16 frame) {
    s32 speed = s32(rd32(ram, f + 0xCC));
    const s32 spd0 = speed;
    const s32 b4 = s32(rd32(ram, f + 0xB4) + u32(speed));
    const s32 b0 = s32(rd32(ram, f + 0xB0) + u32(speed));
    auto fx = [](s32 v) { return (v >= 0 ? v : s32(u32(v) + 0xFFF)) >> 12; };
    wr16(ram, f + 0x9E, rd16(ram, f + 0x9C));
    const s16 hold = h16(ram, f + 0x148);
    wr16(ram, f + 0x9A, u16(fx(b0)));
    wr16(ram, f + 0x9C, u16(fx(b4)));
    wr16(ram, f + 0xA2, u16(rd16(ram, f + 0xA2) + 1));
    wr8(ram, f + 0x25F, 0);
    wr8(ram, f + 0x260, 0);
    wr32(ram, f + 0xB0, u32(b0));
    wr32(ram, f + 0xB4, u32(b4));
    const u32 rec = rd32(ram, f + 0xC0);
    if (hold > 0 && s16(frame) == s32(rd8(ram, rec + 0x1F))) {
        wr16(ram, f + 0x98, frame);
        wr16(ram, f + 0x148, u16(hold - 1));
        return;
    }
    wr16(ram, f + 0x98, frame);
    if (h16(ram, f + 0x14A) > 0) {
        if (spd0 <= 0) {
            speed = 1;
            wr32(ram, f + 0xCC, 1);
        }
    } else if (spd0 == 0) {
        speed = -1;
        wr32(ram, f + 0xCC, u32(-1));
    }
    const s32 clk = s32(rd32(ram, f + 0xAC) + u32(speed));
    const u32 fl = ee::mul(ee::from_int(clk), kInv4096);
    wr32(ram, f + 0xAC, u32(clk));
    wr16(ram, f + 0x94, u16(fx(clk)));
    wr32(ram, f + 0xA4, fl);
    if (h16(ram, f + 0x94) <= 0)
        wr16(ram, f + 0x94, 1);
    const u8 len = rd8(ram, rec + 0x1C);
    u16 cur = rd16(ram, f + 0x94);
    if (s32(len) < s16(cur)) {
        wr16(ram, f + 0x94, len);
        cur = len;
    }
    u32 a4 = rd32(ram, f + 0xA4);
    const u32 lf = ee::from_int(len);
    if (ee::compare(lf, a4) < 0) {
        wr32(ram, f + 0xA4, lf);
        a4 = lf;
    }
    wr32(ram, f + 0xA8, a4);
    wr16(ram, f + 0xA0, cur);
    wr8(ram, f + 0x266, rd16(ram, f + 0x98) != cur ? 1 : 0);
}

// The +0x324 & 0x3F reaction kind table (the original's jump table at 0x30A0C0): the
// +0x182 state per kind, and whether the +0x2BE/+0x2C0 pair is cleared. 0 = handled in code.
struct Kind {
    u8 state;      // +0x182, or 0 when the kind is special or does nothing
    u8 alt;        // the state when s16 +0x82 (or +0x86) is below 0x4FA4; 0 = none
    u8 high_at;    // 0x82 or 0x86: which facing word picks alt
    bool clear;    // +0x2BE = +0x2C0 = 0
};

} // namespace

const MoveSetupHooks& move_setup_default_hooks() {
    static const MoveSetupHooks h{
        fighter_view_probe, opponent_pending_swap, facing_update, pose_eval, reaction_yaw,
        reaction_follow,    reaction_snap,         launch_arc,    speed_mode_schedule,
        stage_floor_height,
    };
    return h;
}

void move_setup(std::span<u8> ram, u32 f, u32 o, u32 frame, const MoveSetupHooks& hk) {
    const u32 mode0 = rd32(ram, f + 0x4C);
    if (mode0 - 1 < 7 && hk.view_probe(ram, f, frame) != 0)
        return;

    // The pickup gate.
    const u32 q = rd32(ram, f + 0x334);
    bool take;
    u16 t1;
    if (q == 0) {
        take = false;
        t1 = rd16(ram, f + 0x94);
    } else {
        const s16 dir = h16(ram, f + 0x14A);
        const s16 cur = h16(ram, f + 0x94);
        t1 = u16(cur);
        if (dir > 0)
            take = cur >= h16(ram, f + 0x322) || cur >= s32(rd8(ram, rd32(ram, f + 0xC0) + 0x1C));
        else if (dir == 0)
            take = true;
        else
            take = cur <= h16(ram, f + 0x322) || cur <= 0;
    }
    if (!take) {
        clock_step(ram, f, t1);
        return;
    }

    // Pickup: bookkeeping and resets.
    if (rd8(ram, f + 0x178) == 3)
        wr16(ram, f + 0x322, 1);
    wr16(ram, f + 0x31A, rd16(ram, f + 0x15C));
    wr16(ram, f + 0x318, t1);
    wr16(ram, f + 0x31C, rd8(ram, f + 0x333));
    wr8(ram, f + 0x181, 0);
    wr8(ram, f + 0x172, 0);
    wr8(ram, f + 0x182, 0);
    wr16(ram, f + 0x148, 0xFFFF);
    wr32(ram, f + 0xE0, u32(ee::to_int(rd32(ram, o + 0xE00))));
    wr16(ram, f + 0x14A, 1);
    wr16(ram, f + 0x8C, 0);
    wr32(ram, f + 0xE4, u32(ee::to_int(rd32(ram, o + 0xE08))));
    for (u32 b : {0x17Fu, 0x179u, 0x185u, 0x183u})
        wr8(ram, f + b, 0);
    wr32(ram, f + 0xCC, 0x1000);
    setup_clear_104(ram, f);
    wr16(ram, f + 0x160, 0xFFFF);
    wr8(ram, f + 0x188, 1);
    wr32(ram, f + 0xFC, 0);
    wr16(ram, f + 0x162, 0);
    for (u32 b : {0x18Du, 0x189u, 0x18Au})
        wr8(ram, f + b, 0);
    wr16(ram, f + 0x168, 0);
    wr16(ram, f + 0x16A, 0);
    wr8(ram, f + 0x18B, 0);
    wr16(ram, f + 0x164, 0);
    for (u32 b : {0x18Cu, 0x18Eu, 0x18Fu, 0x190u})
        wr8(ram, f + b, 0);
    const u32 qn = rd32(ram, f + 0x334);
    const u32 mode = rd32(ram, f + 0x4C);
    wr8(ram, f + 0x17B, 1);
    wr32(ram, f + 0xE8, 0);
    wr32(ram, f + 0xC4, 0);
    wr8(ram, f + 0x17A, 1);
    wr8(ram, f + 0x191, u8(((rd32(ram, qn + 0x28) & 0x07FFFFFF) >> 10) & 1));
    wr8(ram, f + 0x192, 0);
    wr8(ram, f + 0x193, 0);
    if (mode == 0 || mode == 6)
        setup_clear_118(ram, f);
    wr16(ram, f + 0x14E, rd16(ram, f + 0x14C));
    wr16(ram, f + 0x16C, 0);
    wr16(ram, f + 0x16E, 0);
    wr32(ram, f + 0x100, 0);
    wr32(ram, f + 0x140, 0);
    for (u32 b : {0x194u, 0x196u, 0x197u})
        wr8(ram, f + b, 0);
    wr16(ram, f + 0x2AC, 0);
    if (h16(ram, f + 0x288) != 0) {
        wr16(ram, f + 0x152, rd16(ram, f + 0x288));
    } else {
        const u32 e = move_attr_entry(ram, rd32(ram, f + 0x334));
        const u16 w = rd16(ram, e + 4);
        const u8 kind = u8((w & 0xC000) >> 14);
        wr16(ram, f + 0x152, u16(w & 0x3FFF));
        wr8(ram, f + 0x180, kind);
        if (kind == 1)
            wr16(ram, f + 0x152, 0);
    }

    // The new record's flags.
    const u32 rec = rd32(ram, f + 0x334);
    const u32 flags = rd32(ram, rec + 4);
    wr32(ram, f + 0xC8, flags);
    wr8(ram, f + 0x171, u8((flags >> 11) & 0x1F));
    const u16 w8 = rd16(ram, rec + 8);
    wr8(ram, f + 0x170, u8(w8 >> 8));
    wr16(ram, f + 0x156, u16(flags & 0x18));
    wr16(ram, f + 0x154, w8);
    if ((flags & 0x100) && rd8(ram, f + 0x1A1) == 0) {
        wr16(ram, f + 0x156, 0);
        wr32(ram, f + 0xC8, flags & 0xFFFFFFE7);
    }
    {
        const u32 m = rd32(ram, f + 0x4C);
        if (m - 1 < 7 && m != 6)
            wr32(ram, f + 0xC8, rd32(ram, f + 0xC8) & 0xFFFFFF1F);
    }
    if (rd8(ram, f + 0x170) != 10)
        wr8(ram, f + 0x195, 0);
    wr8(ram, f + 0x175, rd8(ram, f + 0x256) != 0 ? 1 : 0);
    if (rd8(ram, f + 0x254) == 0) {
        wr8(ram, f + 0x173, 0);
        wr16(ram, f + 0x15A, 0);
        wr16(ram, f + 0x166, 0);
    }
    if (rd8(ram, f + 0x258) == 0)
        wr8(ram, f + 0x174, 0);

    // The +0x150 chain counter.
    const u8 b257 = rd8(ram, f + 0x257);
    const u32 old = rd32(ram, f + 0xC0);
    {
        const bool new20 = rd32(ram, rec + 0x28) & 0x20;
        const bool old20 = rd32(ram, old + 0x28) & 0x20;
        bool inc;
        if (b257 != 0 || (old20 && new20) || (h16(ram, f + 0x14C) < 0 && new20))
            inc = true;
        else if (rd8(ram, f + 0x176) == 0 && h16(ram, f + 0x14C) >= 0)
            inc = false;
        else
            inc = (rd16(ram, f + 0x324) & 0x3C00) == 0x1C00;
        wr16(ram, f + 0x150, inc ? u16(rd16(ram, f + 0x150) + 1) : 0);
    }
    wr8(ram, f + 0x176, b257);
    wr8(ram, f + 0x177, (b257 != 0 || rd8(ram, f + 0x27A) != 0) ? 1 : 0);
    {
        const u8 st = rd8(ram, f + 0x178);
        if (st == 3 || st == 1 || rd32(ram, rec) != rd32(ram, old))
            wr8(ram, f + 0x25F, 1);
    }
    wr8(ram, f + 0x260, 1);
    const bool new27 = (rd32(ram, rec + 0x28) >> 27) & 1;
    const bool old27 = (rd32(ram, old + 0x28) >> 27) & 1;
    if (rd8(ram, f + 0x331) != 0) {
        wr8(ram, f + 0x331, 0);
        half_turn(ram, f);
        wr16(ram, f + 0x0E, u16(rd16(ram, f + 0x0E) - 0x8000));
    }
    if (rd8(ram, f + 0x199) != 0 && (rd16(ram, f + 0x324) & 0x3C00) != 0x1C00)
        turn_back(ram, f, old);
    if (demo_active(ram) && rd32(ram, f + 0x4C) == 0 && rd8(ram, f + 0x19D) == 0)
        hk.pending_swap(ram, f);
    hk.facing(ram, f, o);
    hk.pose(ram, f, rd32(ram, f + 0x334));
    if (rd16(ram, f + 0x32A) != 0)
        wr32(ram, f + 0xB8, rd32(ram, f + 0x54));

    // The start frame, by class type.
    const u32 cls = rd16(ram, f + 0x324) & 0x3C00;
    auto start = [&](u16 fr) {
        wr16(ram, f + 0xA0, fr);
        wr32(ram, f + 0xBC, rd32(ram, f + 0x334));
        wr16(ram, f + 0x94, fr);
    };
    switch (cls) {
    case 0x0000:
        start(1);
        wr16(ram, f + 0x14C, 0);
        break;
    case 0x0400: {
        if (reaction_exit_ok(ram, f)) {
            wr16(ram, f + 0x94, u16(rd16(ram, f + 0x94) + 1));
            wr16(ram, f + 0xA0, u16(rd16(ram, f + 0xA0) + 1));
        } else {
            wr16(ram, f + 0xA0, 1);
            wr16(ram, f + 0x94, 1);
        }
        const u32 r = rd32(ram, f + 0x334);
        if (s32(rd8(ram, r + 0x1C)) < h16(ram, f + 0x94)) {
            wr16(ram, f + 0xA0, rd8(ram, r + 0x1C));
            wr16(ram, f + 0x94, rd8(ram, r + 0x1C));
        }
        wr32(ram, f + 0xBC, r);
        wr16(ram, f + 0x14C, 0);
        break;
    }
    case 0x0800: {
        const u16 sel = rd16(ram, f + 0x326);
        const u16 lo = sel & 0xFF;
        u16 v;
        if (sel & 0x1000)
            v = u16(rd16(ram, f + 0x94) + lo);
        else if (sel & 0x2000)
            v = u16(rd16(ram, f + 0x94) - lo);
        else if (sel & 0x4000)
            v = u16(rd16(ram, f + 0x9C) + lo);
        else if (sel & 0x8000)
            v = u16(rd16(ram, f + 0x9C) - lo);
        else
            v = sel;
        wr16(ram, f + 0x94, v);
        const u32 r = rd32(ram, f + 0x334);
        const s32 len = rd8(ram, r + 0x1C);
        s32 fr = s16(v);
        if (len < fr) {
            fr = len == 0 ? fr : fr % len; // R5900 div: a zero divisor leaves hi = the dividend
            wr16(ram, f + 0x94, u16(fr));
        }
        wr16(ram, f + 0xA0, u16(fr));
        wr32(ram, f + 0xBC, r);
        wr16(ram, f + 0x14C, 0);
        break;
    }
    case 0x0C00: {
        const u32 r = rd32(ram, f + 0x334);
        const u8 len = rd8(ram, r + 0x1C);
        wr32(ram, f + 0xBC, r);
        wr16(ram, f + 0xA0, len);
        wr16(ram, f + 0x14A, 0xFFFF);
        wr16(ram, f + 0x94, len);
        wr16(ram, f + 0x14C, 0);
        break;
    }
    case 0x1000:
        wr16(ram, f + 0x94, u16(rd16(ram, f + 0x94) - 1));
        if (h16(ram, f + 0x94) <= 0)
            wr16(ram, f + 0x94, 1);
        wr16(ram, f + 0xA0, rd16(ram, f + 0x94));
        wr32(ram, f + 0xBC, rd32(ram, f + 0x334));
        wr16(ram, f + 0x14A, 0xFFFF);
        wr16(ram, f + 0x14C, 0);
        break;
    case 0x1400: {
        const u32 r = rd32(ram, f + 0x334);
        const u16 v = u16(rd16(ram, f + 0x94) + 1);
        wr16(ram, f + 0x94, v);
        wr16(ram, f + 0xA0, u16(rd16(ram, f + 0xA0) + 1));
        if (s32(rd8(ram, r + 0x1C)) < s16(v)) {
            wr16(ram, f + 0xA0, rd8(ram, r + 0x1C));
            wr16(ram, f + 0x94, rd8(ram, r + 0x1C));
        }
        wr32(ram, f + 0xBC, r);
        wr8(ram, f + 0x17F, 1);
        break;
    }
    case 0x1800:
        start(1);
        break;
    case 0x1C00:
        if (h16(ram, f + 0x14C) >= 0) {
            const u32 rc = rd32(ram, f + 0xC0);
            const bool live = rd32(ram, rc + 0x18) != 0 &&
                              h16(ram, f + 0x94) < s32(rd8(ram, rc + 0x30));
            wr8(ram, f + 0x186, (live || h16(ram, o + 0x2C8) != 0) ? 1 : 0);
        }
        start(1);
        break;
    case 0x2000:
        wr16(ram, f + 0x14C, 0);
        wr32(ram, f + 0xBC, rd32(ram, f + 0x334));
        wr8(ram, f + 0x181, 1);
        wr16(ram, f + 0x15A, u16(rd16(ram, f + 0x15A) + 1));
        wr16(ram, f + 0x2C2, u16(move_clock(ram, f)));
        wr16(ram, f + 0xA0, 1);
        wr16(ram, f + 0x94, 1);
        hk.launch(ram, f);
        break;
    default:
        break;
    }

    // Height: entering a bit-27 record puts the fighter on its recorded height; leaving one puts
    // it back on the stage floor (mode 0 and 6 to 0).
    if (new27) {
        wr32(ram, f + 0x04, rd32(ram, f + 0xE04));
        setup_clear_pad_row(ram, f);
        wr32(ram, f + 0xE80, 0);
    }
    if (old27 && !new27) {
        const u32 m = rd32(ram, f + 0x4C);
        if (m == 0 || m == 6) {
            wr32(ram, f + 0x04, 0);
        } else {
            const u32 y = rd32(ram, f + 0x04);
            const u32 fl = hk.floor(ram, f + 0xE00);
            const u32 d = ee::sub(fl, y);
            wr32(ram, f + 0x04, fl);
            wr32(ram, f + 0xE04, ee::add(rd32(ram, f + 0xE04), d));
        }
    }

    // Facing: the yaw carried over between the two records' keyframes, then the +0x3C0 rule.
    u16 t9 = rd16(ram, f + 0x324);
    {
        const u32 fs = t9 & 0x3C0;
        if (fs != 0x240 && fs != 0x2C0 && rd8(ram, f + 0x199) == 0 &&
            !(rd32(ram, rd32(ram, f + 0x334) + 0x28) & 0x200)) {
            const u32 ya = hk.yaw(ram, f, rd32(ram, rd32(ram, f + 0xC0)),
                                  ee::from_int(s32(rd16(ram, f + 0x318))), frame);
            const u32 tb = ee::sub(ee::from_int(h16(ram, f + 0x94)), kOne);
            const u32 yb = hk.yaw(ram, f, rd32(ram, rd32(ram, f + 0x334)), tb, frame);
            u32 d = wrap(ee::sub(ya, yb));
            if (ee::compare(d, 0) < 0)
                d = ee::add(d, kTwoPi);
            const s32 v = ee::to_int(ee::div(ee::mul(d, k65535), kTwoPi));
            wr16(ram, f + 0x7E, u16(rd16(ram, f + 0x7E) + u32(v)));
            t9 = rd16(ram, f + 0x324);
        }
    }
    auto both = [&](u16 v) {
        wr16(ram, f + 0x0E, v);
        wr16(ram, f + 0x7E, v);
    };
    switch (t9 & 0x3C0) {
    case 0x040:
        wr16(ram, f + 0x0E, rd16(ram, f + 0x7E));
        break;
    case 0x080:
        both(rd16(ram, f + 0x7C));
        break;
    case 0x0C0:
        wr16(ram, f + 0x0E, rd16(ram, f + 0x7C));
        break;
    case 0x100:
        wr16(ram, f + 0x0E, rd16(ram, f + (h16(ram, f + 0x82) < 0x4FA4 ? 0x7C : 0x8A)));
        break;
    case 0x140:
        both(rd16(ram, f + 0x8A));
        break;
    case 0x180:
        wr16(ram, f + 0x0E, rd16(ram, f + 0x8A));
        break;
    case 0x1C0:
        both(to_turn(rd32(ram, f + 0x78)));
        break;
    case 0x200:
        wr16(ram, f + 0x0E, to_turn(rd32(ram, f + 0x78)));
        break;
    case 0x240: {
        const s16 c = h16(ram, f + 0x14C);
        const u32 r = rd32(ram, f + 0x334);
        if (c == 0) {
            const u16 base = rd16(ram, f + 0x7C);
            wr16(ram, f + 0x7E, base);
            switch (h16(ram, o + 0x88)) {
            case 1: wr16(ram, f + 0x7E, u16(base - 0x4000)); break;
            case 2: wr16(ram, f + 0x7E, u16(base - 0x8000)); break;
            case 3: wr16(ram, f + 0x7E, u16(base + 0x4000)); break;
            default: break;
            }
            wr16(ram, f + 0x0E, rd16(ram, f + 0x7E));
            if (rd32(ram, r + 0x28) & 0x80)
                both(rd16(ram, o + 0x0E));
        } else if (c < 0 || (rd32(ram, r + 0x28) & 0x40)) {
            both(rd16(ram, o + 0x0E));
        }
        break;
    }
    case 0x280:
        both(rd16(ram, f + 0x290));
        break;
    case 0x2C0: {
        const s16 c = h16(ram, f + 0x14C);
        if (c == 0 || h16(ram, o + 0x14C) == 0) {
            half_turn(ram, f);
            both(to_turn(rd32(ram, f + 0x20)));
        } else if (c > 0) {
            half_turn(ram, f);
            wr16(ram, f + 0x0E, rd16(ram, f + 0x7E));
        } else if (rd32(ram, rd32(ram, f + 0x334) + 0x28) & 0x40) {
            turn_back(ram, f, rd32(ram, f + 0xC0));
        }
        break;
    }
    case 0x300:
        if (rd32(ram, rd32(ram, f + 0xC0) + 0x28) & 4)
            wr16(ram, f + 0x0E,
                 u16(rd16(ram, f + 0x8A) - rd16(ram, rd32(ram, f + 0x338) + 0x1C)));
        else
            wr16(ram, f + 0x0E, rd16(ram, f + 0x8A));
        break;
    default:
        break;
    }

    // Position: follow the new record's keyframes, snap to the opponent, or copy the source.
    if (rd8(ram, f + 0x332) == 0) {
        const u32 c = t9 & 0x3C00;
        auto follow = [&] {
            const u32 t = ee::sub(ee::from_int(h16(ram, f + 0x94)), kOne);
            hk.follow(ram, f, rd32(ram, rd32(ram, f + 0x334)), rd8(ram, f + 0x333), t, frame);
        };
        const u32 r = rd32(ram, f + 0x334);
        const s16 c14 = h16(ram, f + 0x14C);
        switch (c) {
        case 0x0000:
        case 0x0800:
        case 0x2000:
            follow();
            break;
        case 0x0400:
            if (rd8(ram, f + 0x178) != 3)
                wr8(ram, f + 0x198, 1);
            follow();
            break;
        case 0x0C00:
        case 0x1000:
            wr8(ram, f + 0x198, 1);
            follow();
            break;
        case 0x1800:
            if (c14 <= 0 || (rd32(ram, r + 0x28) & 0x40))
                hk.snap(ram, f, o, rd32(ram, r + 0x28) & 0x80, frame);
            break;
        case 0x1C00:
            if (c14 >= 0 || h16(ram, o + 0x14C) == 0) {
                wr16(ram, f + 0x2BC, 0);
                pos_from_source(ram, f);
            } else if ((rd32(ram, r + 0x28) & 0x40) ||
                       (rd32(ram, rd32(ram, f + 0xC0) + 0x28) & 0x100)) {
                pos_from_source(ram, f);
            }
            break;
        default:
            break;
        }
        t9 = rd16(ram, f + 0x324);
    }

    // The reaction kind (+0x324 & 0x3F).
    static const Kind kKinds[60] = {
        {0, 0, 0, false},    {0xC, 0, 0, false},   {7, 4, 0x82, true},   {7, 3, 0x82, true},
        {7, 2, 0x82, true},  {7, 4, 0x86, true},   {7, 3, 0x86, true},   {7, 2, 0x86, true},
        {4, 0, 0, true},     {3, 0, 0, true},      {2, 0, 0, true},      {1, 0, 0, true},
        {6, 0, 0, true},     {5, 0, 0, true},      {0, 0, 0, false},     {9, 0, 0, false},
        {0, 0, 0, false},    {0xB, 0, 0, true},    {0xA, 0, 0, false},   {0, 0, 0, false},
        {0, 0, 0, false},    {0, 0, 0, false},     {0, 0, 0, false},     {0, 0, 0, false},
        {0, 0, 0, false},    {0, 0, 0, false},     {0, 0, 0, false},     {0, 0, 0, false},
        {0, 0, 0, false},    {0, 0, 0, false},     {0, 0, 0, false},     {0, 0, 0, false},
        {0xE, 0, 0, false},  {0xF, 0, 0, false},   {0x10, 0, 0, false},  {0x11, 0, 0, false},
        {0x12, 0, 0, false}, {0x13, 0, 0, false},  {0x14, 0, 0, false},  {0x15, 0, 0, false},
        {0x16, 0, 0, false}, {0x17, 0, 0, false},  {0x18, 0, 0, false},  {0x19, 0, 0, false},
        {0x1A, 0, 0, true},  {0x1A, 0x1B, 0x82, true}, {0x1A, 0x1C, 0x82, true},
        {0x1A, 0x1D, 0x82, true}, {0x1E, 0, 0, true}, {0x1F, 0, 0, true},
        {0x1F, 0x20, 0x82, true}, {0x1F, 0x21, 0x82, true}, {0x1F, 0x22, 0x82, true},
        {0x23, 0, 0, true},  {0x24, 0, 0, true},   {0x24, 0x25, 0x82, true},
        {0x24, 0x26, 0x82, true}, {0x24, 0x27, 0x82, true}, {0x28, 0, 0, true},
        {0x2E, 0, 0, true},
    };
    const u32 kind = t9 & 0x3F;
    const u32 blk = rd32(ram, f + 0x338);
    auto clear_pair = [&] {
        wr16(ram, f + 0x2BE, 0);
        wr16(ram, f + 0x2C0, 0);
    };
    if (kind < 60) {
        switch (kind) {
        case 14: { // steer toward +0x7C over the reaction's leave frame
            wr8(ram, f + 0x182, 0xC);
            s16 n = s16(rd8(ram, rd32(ram, f + 0x334) + 0x30) - 1);
            wr16(ram, f + 0x2BE, u16(n));
            if (n <= 0) {
                n = 1;
                wr16(ram, f + 0x2BE, 1);
            }
            wr8(ram, f + 0x172, 1);
            wr32(ram, f + 0xD0, 0);
            wr32(ram, f + 0xD4, 0);
            const s32 d = s16(rd16(ram, f + 0x7C) - rd16(ram, f + 0x7E));
            wr16(ram, f + 0x2C0, u16(d / n));
            break;
        }
        case 16:
            wr8(ram, f + 0x182, 0xB);
            wr16(ram, f + 0x2D0, 0x18);
            clear_pair();
            break;
        case 19: { // steer toward +0x8A over the leave frame (or the move length, at most 16)
            const u32 r = rd32(ram, f + 0x334);
            u16 n;
            if (rd8(ram, r + 0x30) != 0) {
                n = u16(rd8(ram, r + 0x30) - 1);
            } else {
                const u8 l = rd8(ram, rd32(ram, f + 0xC0) + 0x1C);
                n = l < 0x10 ? l : 0x10;
            }
            wr16(ram, f + 0x2BE, n);
            if (s16(n) <= 0) {
                n = 1;
                wr16(ram, f + 0x2BE, 1);
            }
            const u16 c = rd16(ram, f + 0x7C);
            wr16(ram, f + 0x8A, rd16(ram, f + 0x82) < 0x4000 ? c : u16(c - 0x8000));
            wr8(ram, f + 0x182, 0xC);
            const s32 d = s16(rd16(ram, f + 0x8A) - rd16(ram, f + 0x7E));
            wr16(ram, f + 0x2C0, u16(d / s16(n)));
            break;
        }
        case 20:
        case 21:
            if (h16(ram, f + 0x14C) == 0) {
                wr16(ram, f + 0x2BE, 0x10);
                const s32 d = s16(rd16(ram, o + 0x7E) - rd16(ram, f + 0x7E));
                wr16(ram, f + 0x2C0, u16(d / 16));
            }
            [[fallthrough]];
        case 22:
            wr16(ram, f + 0x2AE, 0);
            wr32(ram, f + 0x2E8, 0);
            wr16(ram, f + 0x2B0, 0);
            break;
        case 23:
            apply_sub(ram, f, blk, 0x18, 0x1C);
            wr8(ram, f + 0x182, 8);
            clear_pair();
            if (!mode_145(rd32(ram, f + 0x4C)))
                face_by(ram, f, rd16(ram, blk + 0x28));
            break;
        case 24:
            wr16(ram, f + 0x2C2, u16(move_clock(ram, f)));
            wr8(ram, f + 0x182, 0xC);
            clear_pair();
            break;
        case 25:
        case 26: {
            wr16(ram, f + 0x2C2, u16(move_clock(ram, f)));
            const u32 b = rd32(ram, f + 0x338);
            if (kind == 25)
                apply_sub(ram, f, b, 0x14, 0x26);
            else
                apply_sub(ram, f, b, 0x10, 0x1C);
            wr8(ram, f + 0x182, 0xC);
            if (kind == 25)
                wr16(ram, f + 0x2C2, 0);
            clear_pair();
            if (!mode_145(rd32(ram, f + 0x4C)))
                face_by(ram, f, rd16(ram, b + (kind == 25 ? 0x32 : 0x30)));
            break;
        }
        case 27:
        case 28:
        case 29:
        case 30:
            wr16(ram, f + 0x2C2, u16(move_clock(ram, f)));
            reaction_block_apply(ram, f, u32(s32(h16(ram, f + 0x324))));
            reaction_frame_count(ram, f);
            wr8(ram, f + 0x182, 0xC);
            clear_pair();
            break;
        case 31: {
            wr16(ram, f + 0x2C2, u16(move_clock(ram, f)));
            const u32 b = rd32(ram, f + 0x338);
            apply_sub(ram, f, b, 0x00, 0x1C);
            reaction_frame_count(ram, f);
            wr8(ram, f + 0x182, 0xC);
            clear_pair();
            if (!mode_145(rd32(ram, f + 0x4C)))
                face_by(ram, f, rd16(ram, rd32(ram, f + 0x338) + 0x28));
            break;
        }
        default: {
            const Kind& k = kKinds[kind];
            if (k.state == 0)
                break;
            u8 s = k.state;
            if (k.alt != 0 && h16(ram, f + k.high_at) < 0x4FA4)
                s = k.alt;
            wr8(ram, f + 0x182, s);
            if (k.clear)
                clear_pair();
            break;
        }
        }
        t9 = rd16(ram, f + 0x324);
    }

    // The +0x14C chain counter and the clock blend.
    const u32 c2 = t9 & 0x3C00;
    if (c2 == 0x1800) {
        const s16 c = h16(ram, f + 0x14C);
        wr16(ram, f + 0x14C, c < 0 ? 1 : u16(c + 1));
    } else if (c2 == 0x1C00) {
        const s16 c = h16(ram, f + 0x14C);
        wr16(ram, f + 0x14C, c > 0 ? 0xFFFF : u16(c - 1));
        move_clock_blend(ram, f, o);
        t9 = rd16(ram, f + 0x324);
    }
    {
        const u32 c8 = rd32(ram, f + 0xC8);
        wr8(ram, f + 0x187, ((c8 & 0x204) && !(c8 & 0x400) && h16(ram, f + 0x14C) == 0) ? 1 : 0);
    }

    // Tail: the queued move becomes current.
    const u32 nr = rd32(ram, f + 0x334);
    wr32(ram, f + 0xC0, nr);
    wr16(ram, f + 0x15C, rd16(ram, f + 0x328));
    wr32(ram, f + 0x334, 0);
    wr16(ram, f + 0x328, 0);
    u8 b17d = 0;
    if (rd8(ram, nr + 0x30) != 0)
        b17d = rd8(ram, nr + 0x2E) ? 2 : rd8(ram, nr + 0x2C) ? 1 : 0;
    wr8(ram, f + 0x17D, b17d);
    wr16(ram, f + 0x9A, rd8(ram, f + 0x25F) ? 1 : rd16(ram, f + 0x94));
    wr16(ram, f + 0xA2, 1);
    const s16 dir = h16(ram, f + 0x14A);
    wr16(ram, f + 0x15E, t9);
    wr16(ram, f + 0x9C, 1);
    wr16(ram, f + 0x324, 0);
    for (u32 b : {0x331u, 0x330u, 0x332u, 0x333u, 0x199u})
        wr8(ram, f + b, 0);
    wr16(ram, f + 0x32A, 0);
    wr16(ram, f + 0x322, dir > 0 ? 0x100 : 0);
    hk.speed(ram, f);

    // The clock restarts on the start frame.
    wr8(ram, f + 0x19C, h16(ram, f + 0x14C) != 0 ? 1 : 0);
    const s32 clk = s32(u32(s32(h16(ram, f + 0x94))) << 12);
    const u32 fl = ee::mul(ee::from_int(clk), kInv4096);
    const u16 a9c = rd16(ram, f + 0x9C);
    wr32(ram, f + 0xB4, u32(s32(u32(a9c) << 16) >> 4));
    wr16(ram, f + 0x98, rd16(ram, f + 0x94));
    wr32(ram, f + 0xB0, u32(s32(h16(ram, f + 0x9A))) << 12);
    wr32(ram, f + 0xCC, u32(s32(h16(ram, f + 0x14A))) * rd32(ram, kSpeedScale));
    wr32(ram, f + 0xA8, fl);
    wr8(ram, f + 0x266, 1);
    wr32(ram, f + 0xAC, u32(clk));
    wr16(ram, f + 0x9E, a9c);
    wr32(ram, f + 0xA4, fl);
    if (rd32(ram, kMoveSetupFlag) == 0)
        return;
    const u32 flow = rd32(ram, kGameFlow);
    if (rd32(ram, f + 0x4C) != 0 || h16(ram, f + 0x14C) != 0)
        return;
    if (flow - 4 < 3 || flow == 8)
        wr32(ram, f + 0x100, kOne);
}

void move_speed_scale_set(std::span<u8> ram, u32 v) {
    wr32(ram, kSpeedScale, v);  // the original stores v first, then overwrites
    if (v == 0)
        wr32(ram, kSpeedScale, 1);  // bgtz on the 64-bit register; callers pass positive constants
}

void move_speed_scale_reset(std::span<u8> ram) { wr32(ram, kSpeedScale, 0x1000); }

u32 move_speed_scale_f(ByteSpan ram) {
    return ee::mul(ee::from_int(s32(rd32(ram, kSpeedScale))), kInv4096);
}

} // namespace t4r::fight
