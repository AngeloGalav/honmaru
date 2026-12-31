// The game-flow actions (J4 job 7, part 4): 0x198DD0, the per-fighter reset 0x199E08 and
// 0x199C78. Facts in docs/specs/round_flow.md section 7.

#include "fight/round.h"

#include "base/ee_float.h"
#include "fight/dispatch.h"
#include "fight/fighters.h"
#include "fight/frame.h"
#include "fight/hitconfirm.h"
#include "fight/round_start.h"

namespace t4r::fight {

namespace {

constexpr u32 kP0 = 0x2A9420, kG = 0x2A8BF8, kMainMode = 0x357D38;
constexpr u32 kReplayMode = 0x2AC868;  // getter 0x19AAA8
constexpr u32 kRoundsPlayed = 0x356078;
constexpr u32 kTimer = 0x356064;
constexpr u32 kFloat1 = 0x3F800000, kFloat2 = 0x40000000, kFloat100 = 0x42C80000, kFloat1000 = 0x447A0000;
constexpr u32 kPi = 0x40490FDB, kTwoPi = 0x40C90FDB, kMinusPi = 0xC0490FDB, kFloat65535 = 0x477FFF00;

u32 call(const RoundHooks& h, std::span<u8> ram, u32 addr, std::initializer_list<u32> args) {
    return h.call(ram, addr, args.begin(), u32(args.size()));
}

u32 p(ByteSpan ram, u32 i) { return rd32(ram, kP0 + 4 * i); }
void inc32(std::span<u8> ram, u32 a) { wr32(ram, a, rd32(ram, a) + 1); }
bool replay(ByteSpan ram) { return rd32(ram, kReplayMode) != 0; }
// The fighter a pad drives: P1 when P0 is CPU-driven.
u32 pad_fighter(ByteSpan ram) { return rd8(ram, p(ram, 0) + 0x19D) ? p(ram, 1) : p(ram, 0); }

// 0x19B030: a ring of 31 (value, value) pairs.
void log_pair(std::span<u8> ram, u32 a, u32 b) {
    const s32 i = s32(rd32(ram, 0x3577B8));
    const u32 slot = 0x357DC0 + 4 * u32(i % 31);
    wr32(ram, 0x3577B8, u32(i + 1));
    wr32(ram, slot + 0x1CC, a);
    wr32(ram, slot + 0x248, b);
}

void copy3(std::span<u8> ram, u32 dst, u32 src) {
    for (u32 k = 0; k < 12; k += 4)
        wr32(ram, dst + k, rd32(ram, src + k));
}
void copy4(std::span<u8> ram, u32 dst, u32 src) {
    for (u32 k = 0; k < 16; k += 4)
        wr32(ram, dst + k, rd32(ram, src + k));
}

// 0x1BF2A8: the eight trail points start at the position; 0x35784C = 0.
void trail_reset(std::span<u8> ram, u32 f) {
    wr32(ram, f + 0x534, kFloat100);
    for (u32 i = 0; i < 8; i++)
        copy3(ram, f + 0x4B4 + 16 * i, f + 0xE00);
    wr32(ram, 0x35784C, 0);
}

// 0x199D88.
void pose_reset(std::span<u8> ram, u32 f) {
    wr32(ram, f + 0x650, 0);
    wr32(ram, f + 0x658, 0);
    copy4(ram, f + 0x630, f + 0xE00);
    wr32(ram, f + 0x654, 0);
    for (u32 i = 0; i < 6; i++)
        copy4(ram, f + 0x5B0 + 16 * i, f + 0xE00);
    wr32(ram, f + 0x6B0, 0);
    wr32(ram, f + 0x6B8, 0);
    wr32(ram, f + 0x6B4, 0);
    trail_reset(ram, f);
    copy3(ram, f + 0x538, f + 0xE00); // 0x1BF2F0
}

// 0x1AC3F8.
u32 story_flag(ByteSpan ram) {
    if (rd32(ram, kG) != 7 || rd32(ram, 0x2AF1F8) != 0)
        return 0;
    const u32 v = rd32(ram, 0x2AF248);
    return v == 5 || v == 10;
}

// The yaw from the 16-bit angle at +0x7C (action 0xF).
void face(std::span<u8> ram, u32 f) {
    const u16 a = rd16(ram, f + 0x7C);
    wr16(ram, f + 0x7E, a);
    const s32 v = s16(a);
    u32 x = ee::from_int(s16(v % 0xFFFF));
    x = ee::div(ee::mul(ee::add(x, x), kPi), kFloat65535);
    wr16(ram, f + 0xE, a);
    if (ee::compare(kPi, x) < 0)
        x = ee::sub(x, kTwoPi);
    else if (ee::compare(x, kMinusPi) < 0)
        x = ee::add(x, kTwoPi);
    wr32(ram, f + 0x20, x);
}

bool in(u32 v, std::initializer_list<u32> s) {
    for (u32 x : s)
        if (x == v)
            return true;
    return false;
}

// The 0x198F18 part of 0x198DD0 (the timer, 0x199C78 and the announcer for most actions).
void timer_setup(std::span<u8> ram, u32 act, const RoundHooks& h) {
    if (in(act, {0x12, 0x17, 0x18, 0x19}))
        inc32(ram, kRoundsPlayed);
    if (replay(ram))
        wr32(ram, kTimer, rd32(ram, 0x357E08));
    else
        wr32(ram, kTimer, call(h, ram, 0x1DDE30, {rd32(ram, 0x357D70)}));
    wr32(ram, 0x356074, 0);
    round_set_6d0(ram, in(act, {0x12, 0x14, 0x17, 0x18, 0x19}) ? 2 : 0);
    call(h, ram, 0x1BB3A0, {act});
    if (act == 0x17)
        call(h, ram, 0x1A8F30, {});
    else if (act == 0x18 && s16(rd16(ram, pad_fighter(ram) + 0x42)) != 0x12)
        wr32(ram, 0x357D58, 0);
}

void one_fighter(std::span<u8> ram, u32 f, const RoundHooks& h) {
    call(h, ram, 0x182430, {f});
    call(h, ram, 0x253420, {f});
    trail_reset(ram, f);
    call(h, ram, 0x253400, {f});
}

} // namespace

void round_set_357780(std::span<u8> ram, u32 v) { wr32(ram, 0x357780, v); }

void round_clear_19b_pair_set_357780(std::span<u8> ram) {
    for (const u32 side : {1u, 0u})  // the original counts a0 down from 1
        wr8(ram, rd32(ram, 0x2A9420 + 4 * side) + 0x19B, 0);
    round_set_357780(ram, 0);  // 0x197DA8
}

void flow_set_3577c8_call_pair(std::span<u8> ram, u32 which, u32 n,
                               u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    wr32(ram, 0x2AC860, 0);
    wr32(ram, 0x3577C8, which);
    if (which == 1) {
        const u32 args[2] = {n, n};  // the jal delay slot moves a1 into a0
        call(ram, 0x19B2E0, args, 2);
    } else if (which == 2) {
        const u32 args[2] = {which, n};
        call(ram, 0x19BCA8, args, 2);
    }
}

void flow_set_2af21c_1_1ac478(std::span<u8> ram, u32 a0) {
    wr32(ram, 0x2AF21C, 1);
    wr16(ram, 0x2AF228, 0);  // the sh rides the beqz delay slot
    if (a0 != 0)
        wr16(ram, 0x2AF22A, 0xC8);
}

u32 flow_record_push_19bed0(std::span<u8> ram, u32 ctl, u32 v, u32 w) {
    const u32 n = rd32(ram, ctl + 8) + 1;
    if (n < 0x1734) {
        wr32(ram, ctl + 8, n);  // the bnez delay slot
    } else {
        wr32(ram, ctl + 8, 0x1734);
        flow_set_3577c8_call_pair(ram, 0, rd32(ram, 0x356078),  // the jal 0x19BE08
                                  [](std::span<u8> r, u32 addr, const u32* a, u32 c) {
                                      return u32(dispatch(r, addr, a, c).v0);
                                  });
        wr32(ram, 0x357794, 0);  // the jal delay slot
        if (rd32(ram, 0x2A8BF8) == 7)  // bnel: only mode 7 reaches the call
            flow_set_2af21c_1_1ac478(ram, 1);
    }
    const u32 counter = rd32(ram, ctl + 8);
    store_u16_flag_u8(ram, rd32(ram, ctl + 0xC) + 4 * counter - 4, v, w);  // the jal 0x19BEB8
    return counter;
}

u32 flow_record_run_push_19bf80(std::span<u8> ram, u32 f, u32 sub, u32 raw) {
    const u32 key = raw & 0xF0FC;  // andi
    const u32 ctl = rd32(ram, f + 0xD80);
    const u32 table = rd32(ram, ctl + 0xC);  // the bnez delay slot
    const u32 counter = rd32(ram, ctl + 8);
    if (counter == 0) {
        store_u16_flag_u8(ram, table, key, sub);  // the jal 0x19BEB8
        wr32(ram, ctl + 8, 1);  // the jal delay slot
        return 1;
    }
    const u32 last = table + 4 * counter - 4;
    if (rd16(ram, last) != key)
        return flow_record_push_19bed0(ram, ctl, key, sub);  // the jal 0x19BED0
    if (rd8(ram, last + 3) == (sub & 0xFF)) {
        const u32 count = rd8(ram, last + 2);  // the beql delay slot (taken path)
        const u32 v1 = count + 1;
        wr8(ram, last + 2, u8(v1));  // the bnez delay slot
        if ((v1 & 0xFF) < 0xFF)
            return 1;  // v0 from the sltiu
        wr8(ram, last + 2, u8(count));  // put 0xFE back
        return flow_record_push_19bed0(ram, ctl, key, sub);  // a0 reloaded by the delay slot
    }
    return flow_record_push_19bed0(ram, ctl, key, sub);  // the jal 0x19BED0
}

u32 round_prompt_shown(ByteSpan ram) { return rd32(ram, 0x357798); }

u32 round_human_lost(ByteSpan ram) { return rd32(ram, 0x357828); }

u32 round_frames(ByteSpan ram) { return rd32(ram, 0x356100); }

void round_set_6d0(std::span<u8> ram, u32 v) {
    const s32 n = s32(fighter_count(ram));
    u32 f = fighter_at(ram, 0);
    wr32(ram, p(ram, 0) + 0x6D0, v);
    wr32(ram, p(ram, 1) + 0x6D0, v);
    for (s32 i = 0; i < n; i++, f += 0xF20)
        wr32(ram, f + 0x6D0, v);
    if (v == 0) {
        wr32(ram, p(ram, 0) + 0x6D4, 0);
        wr32(ram, p(ram, 1) + 0x6D4, 0);
    }
}

void round_fighter_reset(std::span<u8> ram, u32 f, u32 o, u32 act, const RoundHooks& h) {
    wr32(ram, f + 0x60, o);
    wr32(ram, f + 0x68, o);
    const u16 side = rd16(ram, f + 0x3E);
    wr32(ram, f + 0x20C, kFloat1000); // 0x1A4CD0
    wr32(ram, f + 0x210, kFloat1000);
    wr32(ram, 0x356060, kFloat1000);
    wr16(ram, f + 0xEB8, 0); // 0x1B0E78
    wr16(ram, f + 0xEBA, 0);
    wr32(ram, f + 0xEB4, kFloat1);
    wr16(ram, f + 0x2D2, u16(s32(call(h, ram, 0x2A2538, {})) % 60));
    if (act == 0xF)
        call(h, ram, 0x1A7228, {f});
    else
        call(h, ram, 0x1A7180, {f, 0xA});
    call(h, ram, 0x1B2208, {f, act});
    call(h, ram, 0x1B1188, {f, in(act, {2, 3, 4, 0x12, 0x16, 0x18}) ? 1u : 0u});
    const u32 r = call(h, ram, 0x2A2538, {});
    const u32 w54 = rd32(ram, f + 0x54);
    const u32 x = rd32(ram, f + 0xE00), z = rd32(ram, f + 0xE08);
    const u16 yaw = rd16(ram, f + 0xE), yaw2 = rd16(ram, f + 0x7E);
    wr16(ram, f + 0x2D0, 0);
    wr16(ram, f + 0x2E2, u16(r));
    wr32(ram, f + 0xB8, w54);
    wr32(ram, f + 0x5C, w54);
    wr32(ram, f + 0x58, w54);
    call(h, ram, 0x1B2378, {f, 1});
    call(h, ram, 0x19B0D8, {f, act});
    call(h, ram, 0x19E700, {f});
    if (rd8(ram, f + 0x19D) == 0 && !in(act, {4, 5, 0x10}))
        call(h, ram, 0x19F200, {f});
    if (act == 0xF) {
        wr32(ram, 0x2AE618, 1); // 0x1AA0D0
        call(h, ram, 0x1A16F8, {f, o});
        wr32(ram, 0x2AE618, 0);
    } else {
        call(h, ram, 0x1A16F8, {f, o});
    }
    call(h, ram, 0x19E700, {f});
    wr32(ram, f + 0x0, x);
    wr32(ram, f + 0x8, z);
    wr32(ram, f + 0x14, x);
    wr32(ram, f + 0xE00, x);
    wr32(ram, f + 0x1C, z);
    wr32(ram, f + 0xE08, z);
    const u32 kind = rd32(ram, f + 0x4C);
    if (in(act, {7, 8, 0x15}) || (kind != 0 && kind < 8)) {
        wr16(ram, f + 0xE, yaw);
        wr16(ram, f + 0x7E, yaw2);
    }
    call(h, ram, 0x1A7F58, {f});
    wr32(ram, f + 0xDA8, side ? 100u : u32(-100));
    pose_reset(ram, f);
    if (rd32(ram, f + 0x4C) == 0) {
        round_reset_health(ram, f, h);
    } else {
        wr32(ram, f + 0x6BC, 0x500000);
        wr32(ram, f + 0x6C0, 0x500000);
    }
    wr8(ram, f + 0x172, 0);
    wr16(ram, f + 0x148, 0xFFFF);
    wr16(ram, f + 0x15A, 0);
    for (u32 o8 : {0x17E, 0x173, 0x175, 0x176, 0x180, 0x179, 0x183, 0x184, 0x186, 0x181, 0x191})
        wr8(ram, f + o8, 0);
    wr16(ram, f + 0x158, 0);
    if (in(act, {2, 3, 4, 0x16, 0x17, 0x18})) {
        wr16(ram, f + 0x2DE, 0);
        wr16(ram, f + 0x90, 0);
        wr16(ram, f + 0x92, 0);
    }
    wr16(ram, f + 0x2C6, 0);
    for (u32 o16 : {0x2AC, 0x2AE, 0x2B0})
        wr16(ram, f + o16, 0);
    wr8(ram, f + 0x26F, 0);
    wr8(ram, f + 0x270, 0);
    for (u32 o32 : {0x2EC, 0x2F0, 0x2FC, 0x300})
        wr32(ram, f + o32, 0);
    for (u32 o16 : {0x2BE, 0x2C0, 0x2C2, 0x2C4, 0x2CC, 0x2CE, 0x2C8, 0x2CA, 0x2D6, 0x2D8, 0x2DA, 0x2DC, 0x2E0, 0x2BC})
        wr16(ram, f + o16, 0);
    for (u32 o8 = 0x271; o8 <= 0x276; o8++)
        wr8(ram, f + o8, 0);
    wr16(ram, f + 0x27E, 0);
    wr8(ram, f + 0x27C, 0);
    wr16(ram, f + 0x2E4, 0);
    wr16(ram, f + 0x2E6, 0);
    for (u32 o8 : {0x27D, 0x25A, 0x25B, 0x256, 0x257, 0x264})
        wr8(ram, f + o8, 0);
    wr16(ram, f + 0x286, 0);
    wr8(ram, f + 0x261, 0);
    wr16(ram, f + 0x28A, 0);
    wr8(ram, f + 0x26C, 0);
    wr8(ram, f + 0x26D, 0);
    wr16(ram, f + 0x288, 0);
    wr8(ram, f + 0x265, 0);
    wr16(ram, f + 0x298, 0);
    wr16(ram, f + 0x29A, 0);
    for (u32 o8 : {0x277, 0x278, 0x279, 0x27B, 0x198, 0x199})
        wr8(ram, f + o8, 0);
    wr8(ram, f + 0x19B, 1);
    wr8(ram, f + 0x19C, 0);
    wr8(ram, f + 0x1A0, 0);
    for (u32 o32 : {0x314, 0xE8C, 0xE94, 0xE88, 0xE7C, 0xE80, 0xE84})
        wr32(ram, f + o32, 0);
    // 0x1A59E0: the two hit slots.
    fighter_reset_hit_slots(ram, f);
    wr32(ram, f + 0x5A4, f + 0x544);
    call(h, ram, 0x1AEB38, {f});
    { // 0x1B0CB0
        const u32 px = rd32(ram, f + 0x0), py = rd32(ram, f + 0x4), pz = rd32(ram, f + 0x8);
        copy4(ram, f + 0x630, f + 0xE00);
        wr32(ram, f + 0x67C, pz);
        wr32(ram, f + 0x674, px);
        wr32(ram, f + 0x678, py);
    }
    // 0x1B9478
    wr16(ram, f + 0x292, 0);
    wr32(ram, f + 0x208, 0);
    for (u32 k = 0; k < 6; k++)
        wr8(ram, f + 0x280 + k, 0);
    wr8(ram, f + 0x277, 0);
    const u8 src = rd8(ram, f + 0x19D);
    wr8(ram, f + 0x1A1, 1);
    if (src == 1)
        wr8(ram, f + 0x1A1, u8(rd32(ram, kG) == 7 ? story_flag(ram) : 0));
    else if (src == 4 || act == 0x15)
        wr8(ram, f + 0x1A1, 0);
}

void round_action(std::span<u8> ram, u32 act, const RoundHooks& h) {
    const u32 a = p(ram, 0), b = p(ram, 1);
    const bool own = in(act, {2, 3, 4}) && h.game; // the entrances' and the round's, in the game itself: each skeleton starts twice
    const auto reset = [&](u32 f, u32 o) { round_fighter_reset(ram, f, o, act, h); };
    // Both fighters, the first one given first; that one ends with +0x19B = 0, the other with 1.
    const auto pair = [&](bool a_first) {
        if (a_first) {
            reset(a, b);
            reset(b, a);
        } else {
            reset(b, a);
            reset(a, b);
        }
        wr8(ram, a + 0x19B, a_first ? 0 : 1);
        wr8(ram, b + 0x19B, a_first ? 1 : 0);
    };

    if (replay(ram)) {
        call(h, ram, 0x19B068, {});
    } else {
        const u32 v = call(h, ram, 0x20E090, {});
        if (act != 9)
            log_pair(ram, v, rd32(ram, 0x3569D8));
    }
    call(h, ram, 0x19BE08, {0, 0});
    wr32(ram, 0x2AE618, 0); // 0x1AA0D0
    call(h, ram, 0x1AA0F0, {0});
    wr32(ram, 0x35601C, 0);
    call(h, ram, 0x1D3F10, {});
    call(h, ram, 0x1AA9F0, {});

    switch (act) {
    case 0: case 1: case 0x1D: case 0x20:
        call(h, ram, 0x1BB3A0, {act});
        round_set_6d0(ram, 2);
        break;
    case 5:
        call(h, ram, 0x1A72B8, {});
        [[fallthrough]];
    case 4: {
        inc32(ram, kRoundsPlayed);
        const u32 n = rd32(ram, kRoundsPlayed);
        if (replay(ram)) {
            call(h, ram, 0x19B908, {n});
            call(h, ram, 0x19BC88, {});
            call(h, ram, 0x19BE08, {2, n});
        } else {
            call(h, ram, 0x19BE08, {1, n});
        }
        timer_setup(ram, act, h);
        break;
    }
    case 6:
        call(h, ram, 0x1A72E8, {0});
        [[fallthrough]];
    case 7:
        call(h, ram, 0x1A72E8, {1});
        break;
    case 8: case 0xA: case 0x13:
        break;
    case 0xF: case 0x10: case 0x21:
        wr32(ram, kTimer, call(h, ram, 0x1DDE30, {rd32(ram, 0x357D70)}));
        wr32(ram, 0x356074, 0);
        round_set_6d0(ram, act == 0x10 ? 0 : 2);
        call(h, ram, 0x1BB3A0, {act});
        inc32(ram, kRoundsPlayed);
        call(h, ram, 0x19BE08, {act == 0x21 ? 1u : 2u, rd32(ram, kRoundsPlayed)});
        break;
    case 0x15:
        round_set_6d0(ram, 2);
        call(h, ram, 0x20F8A0, {});
        break;
    default:
        if (act < 0x22)
            timer_setup(ram, act, h);
        break;
    }

    wr32(ram, 0x35606C, 0);
    wr32(ram, 0x356070, 0);
    wr32(ram, 0x357784, 1);
    if (act == 1 || act == 0xD) {
        one_fighter(ram, b, h);
    } else if (act == 0 || act == 0xC) {
        one_fighter(ram, a, h);
    } else {
        const SkeletonStarts starts(own ? SkeletonStarts::kAgain : SkeletonStarts::kWhole); // both start again below
        for (u32 i = 0; i < 2; i++) {
            const u32 f = p(ram, 0) + 0xF20 * i;
            call(h, ram, 0x182430, {f});
            call(h, ram, 0x253400, {f});
            trail_reset(ram, f);
            call(h, ram, 0x1A7180, {f, 1});
        }
        call(h, ram, 0x2533A8, {});
        call(h, ram, 0x233548, {});
        call(h, ram, 0x20D3F8, {});
    }
    call(h, ram, 0x216528, {});
    if (act - 0x11 < 2)
        call(h, ram, 0x25DBE8, {});
    call(h, ram, 0x1A74C0, {act});
    call(h, ram, 0x1A1530, {}); // also when 0x197CC0 (always 0) is consulted

    bool tail_fight = true; // 0x1BA508 after the resets
    const s16 a40 = s16(rd16(ram, a + 0x40));
    switch (act) {
    case 0: case 0xC:
        reset(a, b);
        wr8(ram, a + 0x19B, 1);
        tail_fight = false;
        break;
    case 1: case 0xD:
        reset(b, a);
        wr8(ram, b + 0x19B, 1);
        tail_fight = false;
        break;
    case 2: pair(false); break;
    case 3: pair(true); break;
    case 7: case 0xE: pair(rd8(ram, kG + 0x2D) != 0); break;
    case 8: pair(rd8(ram, kG + 0x2E) != 0); break;
    case 0x15:
        pair(rd8(ram, kG + 0x2E) != 0);
        call(h, ram, 0x1BA508, {});
        call(h, ram, 0x25CED8, {});
        call(h, ram, 0x25FAC8, {5});
        tail_fight = false;
        break;
    case 0x14:
        reset(b, a);
        reset(a, b);
        wr8(ram, a + 0x19D, rd8(ram, a + 0x19D) == 0);
        wr8(ram, b + 0x19D, rd8(ram, b + 0x19D) == 0);
        wr8(ram, a + 0x19B, rd8(ram, a + 0x19D) == 0);
        break;
    case 0x16: pair(rd8(ram, a + 0x19D) != 0); break;
    case 0x1A: pair(a40 != 9); break;
    case 0x1B: pair(a40 != 0xE); break;
    case 0x1E: pair(a40 == 9); break;
    case 0x1C: case 0x1D: case 0x1F: case 0x20:
        if (a40 == (act < 0x1F ? 0xE : 0xD)) {
            reset(b, a);
            reset(a, b);
        } else {
            reset(a, b);
            reset(b, a);
        }
        wr8(ram, a + 0x19B, 1);
        wr8(ram, b + 0x19B, 1);
        break;
    case 0xF: case 0x21: {
        call(h, ram, 0x1A54A0, {a, b});
        call(h, ram, 0x1A54A0, {b, a});
        face(ram, a);
        face(ram, b);
        reset(b, a);
        reset(a, b);
        const u16 d = rd16(ram, 0x2AE60C); // getter 0x1AA130
        u32 f = rd8(ram, p(ram, 0) + 0x19D) == 1 ? p(ram, 0) : p(ram, 1);
        wr16(ram, f + 0xE, u16(rd16(ram, f + 0xE) + d));
        f = rd8(ram, p(ram, 0) + 0x19D) == 1 ? p(ram, 0) : p(ram, 1);
        wr16(ram, f + 0x7E, u16(rd16(ram, f + 0x7E) + rd16(ram, 0x2AE60C)));
        call(h, ram, 0x1AA198, {pad_fighter(ram)});
        break;
    }
    default:
        reset(b, a);
        reset(a, b);
        break;
    }
    if (tail_fight)
        call(h, ram, 0x1BA508, {});

    round_set_357780(ram, 1); // 0x197DA8
    if (act == 0 || act == 1) {
        const u32 f = act ? b : a, o = act ? a : b;
        call(h, ram, 0x1A25A8, {f, o});
        call(h, ram, 0x225658, {f});
        call(h, ram, 0x182430, {f});
        call(h, ram, 0x216810, {2});
    } else {
        call(h, ram, 0x1A4DE0, {});
        call(h, ram, 0x1A6990, {});
        call(h, ram, 0x1A6988, {1});
        if (act == 7 || act == 8)
            call(h, ram, 0x1A8A78, {a, b, act});
        call(h, ram, 0x1A8320, {});
        call(h, ram, 0x2598F8, {});
        const u32 cur = rd32(ram, 0x2DFBBC);
        const bool other = cur == 0x2DFC44 || cur == 0x2DFC84;
        const bool moved = own && !other;
        if (!moved || !skeletons_start_beside(ram, p(ram, 0), p(ram, 0) + 0xF20)) {
            const SkeletonStarts starts(moved ? SkeletonStarts::kMoved : SkeletonStarts::kWhole);
            for (u32 i = 0; i < 2; i++) {
                const u32 f = p(ram, 0) + 0xF20 * i;
                call(h, ram, 0x182430, {f});
                call(h, ram, 0x1A7180, {f, 1});
            }
        }
        if (other)
            call(h, ram, 0x198130, {1});
        else
            call(h, ram, 0x197EE0, {1});
        call(h, ram, 0x216810, {act - 0x18 < 2 || act == 0xF ? 0u : 2u});
        call(h, ram, 0x216928, {a, b});
        call(h, ram, 0x21E890, {0x2CA540, 7, a, b, act, 0});
        call(h, ram, 0x216BB8, {});
        call(h, ram, 0x1BA7A0, {});
        call(h, ram, 0x25B330, {1});
        call(h, ram, 0x225898, {a, b, 1, rd32(ram, kRoundsPlayed)});
        call(h, ram, 0x222408, {});
        call(h, ram, 0x225658, {a});
        call(h, ram, 0x225658, {b});
        call(h, ram, 0x1C3920, {});
        call(h, ram, 0x1BAE60, {});
        if (act == 0xF)
            call(h, ram, 0x18CAF8, {1});
    }

    if (rd32(ram, kMainMode) != 6) {
        for (u32 i = 0; i < 2; i++) {
            const u32 f = p(ram, 0) + 0xF20 * i;
            call(h, ram, 0x18DE48, {u32(s32(s16(rd16(ram, f + 0x3C)))), 1});
            call(h, ram, 0x193A90, {rd32(ram, f + 0xF08), 1});
        }
        call(h, ram, 0x247DE8, {a, b});
        call(h, ram, 0x247ED8, {a, b});
        call(h, ram, 0x246CD8, {a, b});
    }
    if (act == 0x11)
        call(h, ram, 0x25DCA0, {});
    if (act == 0x12) {
        call(h, ram, 0x25DCA0, {});
        if (rd32(ram, 0x357D5C) == 0xD) {
            call(h, ram, 0x25CED8, {});
            call(h, ram, 0x18CAF8, {1});
        }
    }
    if (act == 0x18)
        call(h, ram, 0x1AC5B0, {});
    call(h, ram, 0x1AC738, {});
    call(h, ram, 0x1B4108, {});
}

void round_reset_action6(std::span<u8> ram, const RoundHooks& h) {
    round_set_6d0(ram, 0);
    flow_set_pending_state(ram, 0xB);
    round_action(ram, 6, h);
}

} // namespace t4r::fight
