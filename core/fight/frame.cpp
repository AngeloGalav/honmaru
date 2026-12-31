#include "fight/draw_nodes.h"
#include "fight/fighter_pose.h"
#include "fight/frame.h"

#include <bit>
#include <initializer_list>

#include "base/ee_float.h"
#include "disc/lz.h"
#include "fight/camera_view.h"
#include "fight/demo.h"
#include "fight/dispatch.h"
#include "fight/fighters.h"
#include "fight/hitbox.h"
#include "fight/hitconfirm.h"
#include "fight/hurtbox.h"
#include "fight/input.h"
#include "fight/keyframe.h"
#include "fight/moveset.h"
#include "fight/move_setup.h"
#include "fight/rig_frame.h"
#include "fight/round.h"
#include "fight/real.h"
#include "fight/round_start.h"
#include "fight/second_pose.h"
#include "fight/stage.h"
#include "fight/vec4.h"
#include "fight/yaw.h"
#include "fight/stage_walk.h"
#include "sdk/atan2.h"
#include "sdk/modf.h"
#include "sdk/rand.h"
#include "sdk/sqrt.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

namespace {

constexpr u32 kPlayers = 0x2A9420;  // u32[2]: the two fighters
constexpr u32 kFlow = 0x2A8BF8;     // u32: the game-flow context's first word (round phase)
constexpr u32 kRound = 0x2DFBB8;    // the round object; +4 = its current state record
constexpr u32 kTicks = 0x35601C;    // u32: frames in the current phase, saturating
constexpr u32 kFrameCounter = 0x356018; // u32: the global frame counter
constexpr u32 kHitList = 0x357784;  // u32: cleared at the end of the hit phase
constexpr u32 kAttract = 0x2A8C08;  // u8: set in the attract/replay mode

u32 call(std::span<u8> ram, const FrameHooks& h, u32 from, u32 addr, std::initializer_list<u32> args = {}) {
    return h.call(ram, from, addr, args.begin(), u32(args.size()));
}

// The arithmetic of 0x268CB0 on values: n = cur + x·64, then the signed remainder n % x — n
// itself when x = 0 (hardware div by zero leaves HI at the dividend), 0 for INT32_MIN / -1.
u32 add_scale64_mod_value(u32 x, u32 cur) {
    const s32 n = s32(cur + (x << 6));
    const s32 d = s32(x);
    if (d == 0) return u32(n);
    if (n == INT32_MIN && d == -1) return 0;
    return u32(n % d);
}

// Whether the round object's state record is one of its two end-of-round records (+0x8C, +0xCC).
bool round_closing(std::span<u8> ram) {
    const u32 rec = rd32(ram, kRound + 4);
    return rec == kRound + 0x8C || rec == kRound + 0xCC;
}

// The camera directors' shared shape (0x21D868, 0x21D8D0 and 0x21D938): the table rows of x and y
// (the jal 0x21D770, which the original builds in its stack frame), their distance through one of
// the three distance macros, and the f0 stored at table + off. kind picks the 3D one 0x21CA58, the
// XZ-plane one 0x21CB58 or the y-lane one 0x21CB00; all take the SDK wrapper on a NaN.
u32 dist_table_pair(std::span<u8> ram, u32 table, u32 x, u32 y, u32 off, int kind,
                    u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const auto row = [&](u32 obj) {
        const s32 idx = s16(rd16(ram, obj + 0x3C));
        return vec::load(ByteSpan(ram), (table + 16 * u32(idx) + 0x10) & ~15u);
    };
    const vec::V4 a = row(x), b = row(y);
    const u32 f0 = kind == 1 ? vec::dist_xz(a, b)
                             : kind == 2 ? vec::dist_dy(a, b) : vec::dist_3d(a, b);
    if (ee::compare(f0, f0) != 0) call(ram, 0x298110, nullptr, 0);
    wr32(ram, table + off, f0);
    return f0;
}

} // namespace

u32 frame_counter(ByteSpan ram) { return rd32(ram, kFrameCounter); }

u32 gate_zero() { return 0; }

u32 leaf_zero() { return 0; }

u32 leaf_one() { return 1; }

u32 leaf_minus_one() { return 0xFFFFFFFFu; }

u32 leaf_identity(u32 v) { return v; }

void flow_clear_356888(std::span<u8> ram) { wr16(ram, 0x356888, 0); }

void flow_set_35688c(std::span<u8> ram, u32 v) { wr32(ram, 0x35688C, v); }

u32 flow_get_35796c(ByteSpan ram) { return rd32(ram, 0x35796C); }

void leaf_noop() {}

u32 flow_get_3579b4(ByteSpan ram) { return rd32(ram, 0x3579B4); }

u32 flow_get_3579d8(ByteSpan ram) { return rd32(ram, 0x3579D8); }

u32 flow_get_356c10(ByteSpan ram) { return rd32(ram, 0x356C10); }

void flow_set_356c08(std::span<u8> ram, u32 v) { wr32(ram, 0x356C08, v); }

u32 flow_get_357a10(ByteSpan ram) { return rd32(ram, 0x357A10); }

void sound_cmd_emit_3(std::span<u8> ram, u32 tag, u32 n, u32 b1, u32 b2, u32 b3) {
    const u32 p = rd32(ram, 0x357A00);
    wr8(ram, p, u8(((n | tag) & 0xFF)));
    wr8(ram, p + 1, u8(b1 & 0xFF));
    wr8(ram, p + 2, u8(b2 & 0xFF));
    wr8(ram, p + 3, u8(b3 & 0xFF));
    wr32(ram, 0x357A00, p + 4);
    wr32(ram, 0x357A04, rd32(ram, 0x357A04) + 4);
}

u32 sound_announce_select(std::span<u8> ram, u32 idx, u32 mode, u32 a3, u32 seed) {
    if (idx >= 0x2B || a3 >= 9)
        return 0;  // the original returns the caller's v0; the callers ignore it
    const u32 e = 0x31ACA8 + 24 * idx;
    if (mode == 0) {
        const u32 b1 = rd32(ram, e + 8);
        if (b1 == 0)
            return 0x31ACA8;  // the leftover v0 (the beqz delay slot is the ld ra)
        const u32 gate = rd32(ram, e + 0x10);
        // The bnez delay slot (addiu v0, zero, 3) overwrites the divisor: the modulo is
        // always 3, the word at e+0x10 only gates whether the random offset is used.
        const u32 b3 = gate == 0 ? 0xFFFFFFFFu : u32(rd32(ram, e + 4) + s32(seed) % 3);
        sound_cmd_emit_3(ram, 0x50, 0, b1, rd32(ram, e + 0xC), b3);
        return rd32(ram, 0x357A04);  // the callee's v0: the new stream length
    }
    if (mode == 1) {
        sound_cmd_emit_3(ram, 0x50, 0, 0, 0xFFFFFFFF, 0xFFFFFFFF);
        return rd32(ram, 0x357A04);
    }
    return 1;
}

void sound_cmd_emit_s16_2(std::span<u8> ram, u32 n, u32 v1, u32 v2) {
    const u32 p = rd32(ram, 0x357A00);
    wr8(ram, p, u8((n | 0x70) & 0xFF));
    wr8(ram, p + 1, u8(v1 & 0xFF));
    wr8(ram, p + 2, u8((v1 >> 8) & 0xFF));  // the original's sra 8, low byte stored
    wr8(ram, p + 3, u8(v2 & 0xFF));
    wr8(ram, p + 4, u8((v2 >> 8) & 0xFF));
    wr32(ram, 0x357A00, p + 5);
    wr32(ram, 0x357A04, rd32(ram, 0x357A04) + 5);
}

void sound_70_gate_356efc(std::span<u8> ram, u32 a, u32 b, u32 c) {
    if (rd32(ram, 0x356EFC) == 0) return;
    sound_cmd_emit_s16_2(ram, c, a, b);
    if (s32(a) < 0) wr32(ram, 0x356EFC, 0);  // the bltzl's delay slot, taken only when a < 0
}

s32 sound_channel_index(ByteSpan ram, u32 id) {
    if (u32(rd16(ram, 0x1CCA6B8)) == id) return 0;
    for (s32 i = 1; i < 0x24; i++)
        if (u32(rd16(ram, 0x1CCA6B8 + 0xC * u32(i))) == id) return i;
    return -1;
}

s32 sound_channel_index_10(ByteSpan ram) { return sound_channel_index(ram, 10); }

u32 sound_cmd_kind(ByteSpan ram, u32 id) {
    for (u32 p = 0x1CCA468; p < 0x1CCA4A8; p += 0x10)
        if (rd32(ram, p + 4) == id) return rd32(ram, p + 8);
    return 4;  // the exit branch lands on the slti, skipping the load: the initial a2 = 4
}

s32 sound_channel_find_free(ByteSpan ram) {
    for (u32 k = 0; k < 36; k++) {
        const u32 e = 0x1CCA6B8 + 12 * k;
        if (rd16(ram, e) == 0 && s16(rd16(ram, e + 0xA)) == 0) return s32(k);
    }
    return -1;
}

s32 sound_channel_query(std::span<u8> ram, u32 id, u32 flags) {
    if (id == 6 || id == 8) id += flags & 1;  // the two kinds that take the flag bit
    const u32 idx = id - 1;
    if (idx >= 0x14) return -1;  // the sltiu guard lands past the a0 = v0 move: the answer
                                 // is the prologue's -1
    switch (rd32(ram, 0x31B0B0 + 4 * idx)) {   // the jump table, read as the original does
    case 0x223DE8:  // idx 0 (id 1) ...
    case 0x223E20: {  // ... and idx 1 and 9 (ids 2 and 10): free first
        const s32 free_ch = sound_channel_find_free(ram);
        if (free_ch >= 0) return free_ch;
        const s32 ten = sound_channel_index_10(ram);
        if (ten >= 0) return ten;
        return sound_channel_index(ram, id);
    }
    case 0x223E6C: {  // free then index_10; the static table never picks this block
        const s32 free_ch = sound_channel_find_free(ram);
        if (free_ch >= 0) return free_ch;
        return sound_channel_index_10(ram);
    }
    default:  // 0x223E58: this channel's record first
        break;
    }
    const s32 cur = sound_channel_index(ram, id);
    if (cur >= 0) return cur;
    const s32 free_ch = sound_channel_find_free(ram);
    if (free_ch >= 0) return free_ch;
    return sound_channel_index_10(ram);
}

s32 sound_voice_trigger(std::span<u8> ram, u32, u32 packed, u32 record, u32 flags) {
    const u32 s4 = packed & 0xFF;
    const u32 s1 = (packed >> 8) & 0xFF;  // the sra 8 then andi: byte 1
    const u32 kind = sound_cmd_kind(ram, s1);
    if (flow_eq_0_1_3(ram, 0) == 0) return s32(s1) - 1;  // unreachable: a0 = 0 gives 1
    if (s1 - 1 >= 0x32) return 0;  // the sltiu guard, before the record test
    if (record == 0) return 4;
    if (kind != 4) {
        sound_cmd_emit_s16_2(ram, record + 8, 0x80, 1);
        sound_cmd_emit_3(ram, 0x40, record + 8, s1, s4, kind);
    }
    const u32 bit = 1u << ((record + 0x14) & 31);  // the sllv wraps like the original
    const bool clear = (flags & 1) == 0 || rd32(ram, collision_off_addr()) == 1;
    const u32 field = rd32(ram, 0x1CCA8C4);
    wr32(ram, 0x1CCA8C4, clear ? field & ~bit : field | bit);
    wr32(ram, 0x1CCA8EC, 1);
    return 1;
}

u32 sound_request_queue(std::span<u8> ram, u32 id, u32 a1, u32 mode, u32 mute, u32 f12, u32 f13,
                        u32 kind, u32 quiet) {
    constexpr u32 B = 0x1CCA6B8;
    const u32 n = pass_lt_280(id);
    if (n == 0)
        return 1;
    s32 bank = -1;
    u32 d = 0;
    for (u32 i = 0; i < 5 && bank < 0; i++) {
        const u32 e = 0x1CCA86C + 16 * i;
        const s32 b = s32(rd32(ram, e));
        if (b < 0 || rd32(ram, e + 8) != 0)
            continue;
        const u32 dd = 0x31B190 + 16 * u32(b);
        const s32 lo = s32(rd16(ram, dd + 0xA)), last = lo + s32(rd16(ram, dd + 0xC)) - 1;
        if (s32(n) >= lo && s32(n) <= last) {
            bank = b;
            d = dd;
        }
    }
    if (bank < 0)
        return 0;
    const u32 smp = rd32(ram, d) + 8 * (n - rd16(ram, d + 0xA));
    u32 c = rd8(ram, smp + 7);
    if (c == 6 || c == 8)
        c += a1;
    if (mode == 1 && (c == 6 || c == 7))
        return 1;
    if (mode == 2 && !(c == 8 || c == 9))
        c = 10;
    u32 addr = 1;
    const u32 t = rd16(ram, d + 8);
    if (t == 0 || t == 2) {
        addr = rd32(ram, B + 0x1B8 + 16 * t) + rd32(ram, smp);
    } else if (t == 3) {
        u32 k = 3;
        while (k < 103 && rd32(ram, B + 0x1B4 + 16 * k) != u32(bank))
            k++;
        addr = rd32(ram, B + 0x1B8 + 16 * k) + rd32(ram, smp);
    }
    const s32 ch = sound_channel_query(ram, c, a1);
    if (ch < 0)
        return 0;
    const u32 v8 = u32(rd8(ram, smp + 6)) << 8;
    const u32 fv = ee::from_int(s32(v8 ? v8 - 1 : 0));
    const s32 gain = s32(rd32(ram, 0x2CC790 + 4 * kind));
    const u32 q = rd32(ram, 0x2CC7A0 + 4 * kind);
    auto side = [&](u32 scale) {
        const s32 raw = ee::to_int(ee::mul(fv, scale));
        const s32 prod = s32(u32(gain) * u32(raw)); // mult: the low word
        return ee::to_int(ee::mul(ee::from_int(prod / 128), q)); // the sra 7 after +0x7F: toward zero
    };
    s32 left = side(f12), right = side(f13);
    const u32 r = B + 12 * u32(ch);
    wr16(ram, r + 0xA, 4);
    wr16(ram, r, u16(c));
    wr16(ram, r + 4, u16(a1));
    wr16(ram, r + 2, u16(n));
    wr16(ram, r + 6, u16(left));
    wr16(ram, r + 8, u16(right));
    if (quiet != 0)
        left = right = 0;
    if (s32(rd32(ram, B + 0x21C)) < 12) {
        const u32 p = rd32(ram, B + 0x228);
        wr32(ram, p, u32(ch));
        wr32(ram, p + 4, rd16(ram, smp + 4));
        wr32(ram, p + 8, u32(left));
        wr32(ram, p + 0xC, u32(right));
        wr32(ram, p + 0x10, mute != 0 ? 1u : 0u);
        wr32(ram, p + 0x14, addr);
        wr32(ram, B + 0x234, 1);
        wr32(ram, B + 0x228, p + 0x18);
        wr32(ram, B + 0x21C, rd32(ram, B + 0x21C) + 1);
    }
    return 1;
}

u32 sound_request(std::span<u8> ram, u32 id, u32 a1, u32 flags, u32 a3, u32 f12, u32 f13) {
    const u32 id16 = id & 0xFFFF, n = id16 & 0xFFF;
    const u32 kind = (flags & 0x200) ? 3 : 0;
    if (n == 0)
        return 1;
    if (flow_eq_0_1_3(ram, 0) == 0 && (flags & 2))
        return 1;
    if (n >= 0x2AB || id16 > 0x8FFF)
        return 0;
    if ((flags & 4) && rd32(ram, 0x2DFBBC) == 0x2DFC18)
        obj_push_record20(ram, 0x2DFD40, id16, a1, flags, f12, f13);
    const u32 mute = (flags & 1) && rd32(ram, collision_off_addr()) != 1 ? 1 : 0;
    return sound_request_queue(ram, n, a1, 0, mute, f12, f13, kind, a3);
}

u32 sound_play(std::span<u8> ram, u32 id, u32 a1, u32 flags) {
    return sound_request(ram, id & 0xFFFF, a1, flags, 0, 0x3F800000u, 0x3F800000u);
}

void sound_channels_free(std::span<u8> ram, u32 id) {
    if (id == 0)
        return;  // the beqz after the memset of the two locals
    u32 low = 0, high = 0;
    for (u32 slot = 0, e = 0x1CCA6B8; slot < 36; slot++, e += 0xC) {
        // The bnel's delay slot (slot += 1) runs only on the mismatch; the match path adds the one
        // at 0x224584 instead, so every record costs exactly one slot.
        if (u32(rd16(ram, e)) != id)
            continue;
        wr16(ram, e, 0);  // the sh in the beqz's delay slot
        if (slot < 12)
            high |= 1u << slot;
        else
            low |= 1u << (slot - 12);
    }
    if (low == 0 && high == 0)
        return;
    if (s32(rd32(ram, 0x1CCA8D8)) >= 12)
        return;  // the slti/beqz: the queue holds twelve records
    wr32(ram, rd32(ram, 0x1CCA8E4) + 0, low);
    wr32(ram, rd32(ram, 0x1CCA8E4) + 4, high);
    const u32 wp = rd32(ram, 0x1CCA8E4) + 8, n = rd32(ram, 0x1CCA8D8) + 1;
    wr32(ram, 0x1CCA8E4, wp);
    wr32(ram, 0x1CCA8D8, n);
}

void sound_channels_free_8_9(std::span<u8> ram) {
    sound_channels_free(ram, 8);  // the a0 = 8 in the first jal's delay slot
    sound_channels_free(ram, 9);  // the a0 = 9 in the second's
}

void sound_channels_free_batch(std::span<u8> ram) {
    for (const u32 id : {2u, 3u, 0xBu, 0xCu, 0xDu, 0xEu, 0xFu, 0x10u, 0x11u, 0x12u})
        sound_channels_free(ram, id);
}

void sound_channels_queue_id(std::span<u8> ram, u32 id, u32 f12, u32 f13) {
    constexpr u32 one = 0x3F800000;
    // The four guards each return on their own: 1.0 < f12, 1.0 < f13, f12 < 0.0, f13 < 0.0. A NaN
    // fails all four compares (compare() reports 0) and walks the table.
    if (ee::compare(one, f12) < 0 || ee::compare(one, f13) < 0 || ee::compare(f12, 0) < 0 ||
        ee::compare(f13, 0) < 0)
        return;
    for (u32 k = 0; k < 36; k++) {
        const u32 e = 0x1CCA6B8 + 12 * k;
        if (u32(rd16(ram, e + 2)) != id)
            continue;  // the bnel, whose delay slot is the slot step
        if (rd16(ram, e) == 0)
            continue;  // the beqz on the in-use field
        if (s32(rd32(ram, 0x1CCA8DC)) >= 12)
            continue;  // the beql: twelve entries fill the queue
        const u32 wp = rd32(ram, 0x1CCA8E8);
        wr32(ram, wp + 0x0, k);
        wr32(ram, wp + 0x4, u32(ee::to_int(ee::mul(ee::from_int(s32(rd16(ram, e + 6))), f12))));
        wr32(ram, wp + 0x8, u32(ee::to_int(ee::mul(ee::from_int(s32(rd16(ram, e + 8))), f13))));
        wr32(ram, 0x1CCA8E8, wp + 12);
        wr32(ram, 0x1CCA8DC, rd32(ram, 0x1CCA8DC) + 1);
    }
}

void sound_channels_queue_scaled(std::span<u8> ram, u32 id, u32 f12, u32 f13) {
    if (id == 0)
        return;  // the beqz, whose delay slot only spills ra
    // scale = (float)(int)u32@0x2CC79C * u32@0x2CC7AC * 0.03125, then both factors of the queue
    // call: the incoming f12 in the jal's delay slot, the incoming f13 just before it.
    const u32 scale =
        ee::mul(ee::mul(rd32(ram, 0x2CC7AC), ee::from_int(s32(rd32(ram, 0x2CC79C)))), 0x3C000000u);
    sound_channels_queue_id(ram, id, ee::mul(f12, scale), ee::mul(f13, scale));
}

void sound_channels_queue_at(std::span<u8> ram, u32 p) {
    constexpr u32 one = 0x3F800000;  // lui 0x3F80 + mtc1, then mov.s to f13
    sound_channels_queue_scaled(ram, u32(rd16(ram, p + 4)), one, one);
}

void sound_channels_fade_line_dist(std::span<u8> ram, u32 rec, u32 sp) {
    constexpr u32 zero = 0, one = 0x3F800000;
    camera_slot_10_copy(ram, sp, 0);  // the jal 0x2166C0, with a1 = 0
    // The distance helper keeps its own four vectors one frame below this one (its 0x40 frame), so
    // the point at sp survives the first sub4_to that writes there.
    const u32 d = flow_dist_point_line(ram, rec + 0x10, rec + 0x20, sp, sp - 0x40);
    const u32 lo = rd32(ram, 0x3557D8), mid = rd32(ram, 0x3557DC), hi = rd32(ram, 0x3557E0);
    u32 t;
    if (ee::compare(d, lo) <= 0)
        t = one;
    else if (ee::compare(mid, d) > 0)  // the bc1fl: mid > d takes the ramp
        t = ee::div(ee::sub(hi, ee::sub(d, lo)), hi);  // the delay slot set f0 = d − lo
    else
        t = zero;  // the delay slot's d − lo is dead on this path
    sound_channels_queue_scaled(ram, u32(rd16(ram, rec + 4)), t, zero);
    sound_channels_queue_scaled(ram, u32(rd16(ram, rec + 6)), zero, t);
}

void sort_records_by_48(std::span<u8> ram, u32 list) {
    const s32 n = s32(rd32(ram, list) - 4 - list) >> 3;  // the subu then the sra
    if (n < 2)
        return;  // the slt/beqz with a1 = 1
    const u32 base = list + 4;
    for (s32 i = 1; i < n; i++) {
        const u32 at = base + u32(8 * i);
        const u32 key0 = rd32(ram, at), key1 = rd32(ram, at + 4);  // the ldl/ldr into the frame
        const s32 key = s32(s16(rd16(ram, key0 + 0x48)));  // fn 0x206468 reads through the pointer
        s32 j = i - 1;
        while (j >= 0) {  // the bltz on s1
            const u32 prev = base + u32(8 * j);
            if (s32(s16(rd16(ram, rd32(ram, prev) + 0x48))) - key <= 0)
                break;  // the bgtz on the jalr's result
            wr32(ram, prev + 8, rd32(ram, prev));  // the ldl/ldr/sdl/sdr shift of one record
            wr32(ram, prev + 12, rd32(ram, prev + 4));
            j--;
        }
        wr32(ram, base + u32(8 * (j + 1)), key0);
        wr32(ram, base + u32(8 * (j + 1)) + 4, key1);
    }
}

u64 obj_flag_pack_11(ByteSpan ram, u32 obj, u32 a1, u32 a2, u32 a3, u32 t0, u32 t1, u32 t2) {
    // dsll32/dsrl pairs place each 32-bit argument at its bit offset; the byte − 1 wraps to
    // 0xFFFFFFFF when the byte is 0, so its << 2 spills into the upper half.
    const u64 b = u64(u32(s32(rd8(ram, obj + 0x11)) - 1)) << 2;
    return u64(a1) | (u64(t2) << 32) | b | (u64(t0) << 9) | (u64(a3) << 6) | (u64(a2) << 5) |
           (u64(t1) << 19);
}

u64 obj_pack_descriptor(ByteSpan ram, u32 hdr, u32 a1, u32 a2, u32 a3, u32 t0, u32 t1, u32 t2) {
    const u32 b3 = rd8(ram, 0x356878u + (rd8(ram, hdr + 0x13) & 7));  // the jal 0x1EEF98/0x1EEFD0 block
    const u32 b6 = rd8(ram, 0x356878u + (rd8(ram, hdr + 0x12) & 7));
    const u32 size = rd16(ram, hdr + 0x14);
    // dsll32/dsrl pairs place each 32-bit argument at its bit offset.
    return u64(a1) | (u64(obj_size_blocks64(size, b3)) << 14) | (u64(b3) << 20) |
           (u64(ceil_log2_u32(size)) << 26) |
           (u64(ceil_log2_u32(rd16(ram, hdr + 0x16))) << 30) | (u64(a2) << 34) |
           (u64(a3) << 35) | (u64(t0) << 37) | (u64(b6) << 51) | (u64(t1) << 56) |
           (u64(t2) << 61);
}

void obj_pack_all(std::span<u8> ram, u32 obj) {
    const u64 desc = obj_pack_descriptor(ByteSpan(ram), obj, 0, 1, 0, 0, 0, 1);  // jal 0x1EE580
    const u64 flags = obj_flag_pack_11(ByteSpan(ram), obj, 1, 0, 0, 0, 0, 0);   // jal 0x1EE6B0
    const u64 blocks0 = obj_pack_blocks(ram, obj, 0, 0, 0, 0);                  // jal 0x1EE708
    const u64 blocks1 = obj_pack_blocks(ram, obj, 0, 0, 0, 1);                  // jal 0x1EE708
    wr64(ram, obj + 0x18, desc);
    wr64(ram, obj + 0x20, flags);
    obj_pair_set_if_11_ge2(ram, obj, blocks0, blocks1, 3);  // the jal 0x1EE550
}

u64 obj_pack_descriptor_table(std::span<u8> ram) {
    if (!slot_1c_eq3(ByteSpan(ram), 0x4B)) return 0;  // the beqz at 0x1EF2AC
    const u32 blk = record_block_checked(ByteSpan(ram), 0, 0x371000);  // the jal 0x257D48
    const u32 obj = obj_addr_walk_if_6_gt_i(ByteSpan(ram), blk, 0);  // the jal 0x1EE2C8 + 0x1EE2D0
    u64 s0 = obj_pack_descriptor(ByteSpan(ram), obj, 0, 1, 0, 0, 0, 1);  // the jal 0x1EE580
    const u32 buf = u32(managed_buffer_base(ByteSpan(ram), 0xA));  // the jal 0x2142D0
    s0 = (s0 & 0xFFFFFFFFFFFFC000ull) | (buf & 0x3FFF);  // the low 14 bits come from the buffer
    const u64 a2 = s0 & 0xFFF8001FFFFFFFFFull;           // all but bits 37-50, the entry's own field
    u64 last = 0;
    for (u32 i = 0; i < 25; i++) {  // the loop at 0x1EF350 (plain bnez: the sd always runs)
        last = a2 | (u64(rd32(ram, 0x3926C8 + 4 * i) & 0x3FFF) << 37);  // the dsll32 5 / and
        wr64(ram, 0x392600 + 8 * i, last);
    }
    return last;
}

u32 flow_announce_text(std::span<u8> ram, u32 x, u32 y, u32 colour, u32 font, u32 str, u32 hold,
                       u32 scale_bits) {
    const u32 xs = x << 4, ys = y << 4;  // the sll pairs
    for (u32 i = 0; i < 16; i++) {       // the scan at 0x1EFD90 (t1 counts the same 16)
        const u32 s1 = 0x392730u + i * 0x74;
        if (rd32(ram, s1) != 0) continue;  // the bnez: a used slot
        wr32(ram, s1 + 0x0, 1);            // state 1
        wr32(ram, s1 + 0x8, xs);
        wr32(ram, s1 + 0xC, ys);
        wr32(ram, s1 + 0x10, colour);
        wr32(ram, s1 + 0x14, font);
        text_copy_sjis(ram, s1 + 0x18, str);  // the jal 0x22B1C0
        const u32 len = u32(text_byte_len(ByteSpan(ram), s1 + 0x18));  // the jal 0x22B330
        if (len >= 0x40) return 0;  // the beqz: the slot stays half-set
        wr32(ram, s1 + 0x6C, 0x3E000000u);  // 0.125
        wr32(ram, s1 + 0x70, hold);
        wr32(ram, s1 + 0x4, 8);             // the zoom lasts 8 frames
        const u32 step = ee::div(ee::sub(0x3F800000u, scale_bits), 0x41000000u);  // (1−s)/8
        wr32(ram, s1 + 0x58, scale_bits);
        wr32(ram, s1 + 0x5C, 0x3F800000u);  // 1.0
        wr32(ram, s1 + 0x64, scale_bits);
        wr32(ram, s1 + 0x68, 0);
        wr32(ram, s1 + 0x60, step);
        return 1;
    }
    return 0;
}

namespace {
// One record of the 0x21E040 pair: the flow_copy16_by_3c row of the table at 0x2CA540 when
// mode != 0, else the bone-0 world position of the fighter (bone_world_pos_copy, bone 0);
// with clamp != 0 the second word is raised to flow_f32_by_3c(obj) + 968.0 when below it.
// The original builds both records on its stack frame and clamps them there.
void record_2ca540_pair(std::span<u8> ram, u32 out[4], u32 obj, u32 mode, u32 clamp) {
    constexpr u32 kTable = 0x2CA540;
    if (mode) {
        const s32 idx = s16(rd16(ram, obj + 0x3C));
        const u32 src = (kTable + u32(16 * idx) + 0x10) & ~15u;  // lq masks the low 4 bits
        for (u32 k = 0; k < 4; k++) out[k] = rd32(ram, src + 4 * k);
    } else {
        const u32 skel = rd32(ram, rd32(ram, obj + 0xF08) + 0x18C);
        const u32 src = (skel + 0x70) & ~15u;
        for (u32 k = 0; k < 4; k++) out[k] = rd32(ram, src + 4 * k);
    }
    if (clamp) {
        const u32 v = ee::add(flow_f32_by_3c(ByteSpan(ram), kTable, obj), 0x44720000u);
        if (ee::compare(out[1], v) < 0) out[1] = v;
    }
}
}  // namespace

void flow_copy_pair_and_clamp_968(std::span<u8> ram, u32 dst1, u32 dst2, u32 obj1, u32 obj2,
                                  u32 mode, u32 do_clamp) {
    u32 r1[4], r2[4];
    record_2ca540_pair(ram, r1, obj1, mode, do_clamp);
    record_2ca540_pair(ram, r2, obj2, mode, do_clamp);
    for (u32 k = 0; k < 4; k++) wr32(ram, (dst1 & ~15u) + 4 * k, r1[k]);
    for (u32 k = 0; k < 4; k++) wr32(ram, (dst2 & ~15u) + 4 * k, r2[k]);
}

void flow_midpoint_pair(std::span<u8> ram, u32 dst, u32 obj1, u32 obj2, u32 mode, u32 do_clamp) {
    u32 r1[4], r2[4];
    record_2ca540_pair(ram, r1, obj1, mode, do_clamp);  // the jal 0x21E040 (records on the frame)
    record_2ca540_pair(ram, r2, obj2, mode, do_clamp);
    constexpr u32 kHalf = 0x3F000000u;
    wr32(ram, dst + 0x0, ee::mul(ee::add(r1[0], r2[0]), kHalf));
    wr32(ram, dst + 0x4, ee::mul(ee::add(r1[1], r2[1]), kHalf));
    wr32(ram, dst + 0x8, ee::mul(ee::add(r1[2], r2[2]), kHalf));
    wr32(ram, dst + 0xC, 0x3F800000u);  // 1.0
}

void flow_lerp_pair_by_dist(std::span<u8> ram, u32 dst, u32 target, u32 obj1, u32 obj2, u32 mode,
                            u32 do_clamp,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    u32 r1[4], r2[4];
    record_2ca540_pair(ram, r1, obj1, mode, do_clamp);  // the jal 0x21E040 (records on the frame)
    record_2ca540_pair(ram, r2, obj2, mode, do_clamp);
    const vec::V4 v1{{r1[0], r1[1], r1[2], r1[3]}}, v2{{r2[0], r2[1], r2[2], r2[3]}};
    const vec::V4 vt = vec::load(ByteSpan(ram), target & ~15u);
    u32 d1 = vec::dist_3d(v1, vt);  // the jal 0x21CA58 (sp, s4)
    if (ee::compare(d1, d1) != 0) call(ram, 0x298110, nullptr, 0);
    u32 d2 = vec::dist_3d(v2, vt);  // the jal 0x21CA58 (sp+0x10, s4)
    if (ee::compare(d2, d2) != 0) call(ram, 0x298110, nullptr, 0);
    const u32 t = ee::div(d1, ee::add(d1, d2));  // the add.s / div.s pair
    vec::V4 r3 = vec::sub4(v2, v1);              // the jal 0x1D4D38
    for (u32 i = 0; i < 3; i++) r3.v[i] = ee::mul(r3.v[i], t);  // the jal 0x1D4DD8
    const vec::V4 out = vec::add4(v1, r3);       // the jal 0x1D4CF8
    vec::store(ram, dst & ~15u, out);
    wr32(ram, dst + 0xC, 0x3F800000u);  // 1.0
}

void flow_reset_feet_set_gates(std::span<u8> ram, u32 f) {
    const s32 side = s16(rd16(ram, f + 0x3C));
    const u32 rec = 0x1CE6C80u + u32(0x70 * side);
    for (u32 o = 0; o < 0x68; o += 4) wr32(ram, rec + o, 0);  // the two-iteration clear loop
    const u32 skel = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    const u32 gate = ee::mul(rd32(ram, f + 0xDB0), rd32(ram, 0x355B0Cu));
    wr32(ram, 0x357B10u + 4 * u32(side), gate);
    wr32(ram, 0x357B08u + 4 * u32(side),
         ee::add(ee::add(gate, rd32(ram, skel + 0x150)), rd32(ram, skel + 0x1E0)));
    u32 sink = ee::add(rd32(ram, skel + 0xD20), rd32(ram, skel + 0x930));
    sink = ee::add(sink, rd32(ram, skel + 0x8A0));
    sink = ee::add(sink, rd32(ram, skel + 0x810));
    sink = ee::sub(sink, gate);
    wr32(ram, 0x357B18u + 4 * u32(side), sink);
    if (ee::compare(rd32(ram, skel + 0xC98), 0x41200000u) < 0)
        wr32(ram, skel + 0xC98, 0x43160000u);  // 150.0
}

void flow_efc_pad_set(std::span<u8> ram, u32 f, u32 other, u32 a2) {
    const u32 pad = rd32(ram, 0x356020u + 4 * u32(s16(rd16(ram, f + 0x3C))));
    if (pad & 0x4000u) {
        if (rd8(ram, f + 0x19D) == 0) wr32(ram, f + 0xEFC, 1);
        if (rd8(ram, other + 0x19D) != 0) wr32(ram, other + 0xEFC, 1);
    } else if (pad & 0x1000u) {
        if (rd8(ram, f + 0x19D) == 0) wr32(ram, f + 0xEFC, 0);
        if (rd8(ram, other + 0x19D) != 0) wr32(ram, other + 0xEFC, 0);
    } else if (a2 == 0) {
        wr32(ram, f + 0xEFC, 0);
    }
}

void flow_record_round_result(std::span<u8> ram, u32 a, u32 b, u32 s1, s32 n) {
    if (n > 0 && flow_state(ByteSpan(ram)) != 4) return;  // the blez at 0x2258BC, the bne at 0x2258D0
    if (flow_replay_mode(ByteSpan(ram)) != 0) {  // the bnel at 0x2258E0
        wr32(ram, a + 0xEFC, 0);                 // its delay slot
        wr32(ram, b + 0xEFC, 0);                 // the beqz delay slot at 0x225978
        if (u32(n) < 10) {
            const u32 bits = rd32(ram, 0x357A10);
            if ((bits >> (2 * u32(n))) & 1) wr32(ram, a + 0xEFC, 1);
            if ((bits >> (2 * u32(n) + 1)) & 1) wr32(ram, b + 0xEFC, 1);
        }
        return;
    }
    if (s1 == 0) wr32(ram, 0x357A10, 0);  // the beql at 0x2258E8
    flow_efc_pad_set(ram, a, b, s1);      // the jal 0x225818 (a, b, s1)
    flow_efc_pad_set(ram, b, a, s1);      // the jal 0x225818 (b, a, s1)
    if (s1 == 0 || n < 0) return;         // the beqz at 0x225910, the bltz at 0x225918
    if (n >= 10) return;                  // the beql at 0x225920 (slti n, 10)
    const u32 bits = rd32(ram, 0x357A10);
    if (rd32(ram, a + 0xEFC) != 0) wr32(ram, 0x357A10, bits | u32(u64(1) << (u32(2 * n) & 63)));
    if (rd32(ram, b + 0xEFC) != 0)
        wr32(ram, 0x357A10, rd32(ram, 0x357A10) | u32(u64(1) << ((u32(2 * n) + 1) & 63)));
}

void flow_demo_record_setup(std::span<u8> ram, u32 f, u32 i) {
    const u32 s3 = rd32(ram, f + 0xF0C);
    if (rd16(ram, s3 + 0x14) != 0) {  // the beqz at 0x25B170 falls through to the b at 0x25B178
        wr32(ram, s3 + 0x34, 0);
        return;
    }
    const u32 s4 = flow_get_1d42af0_12_gate(ByteSpan(ram), i);  // the jal 0x256D38
    if (s4 == 0) {  // the bnez at 0x25B18C
        flow_set_1cc9420(ram, 3, 4);  // the jal 0x215510(3, 4)
        wr32(ram, rd32(ram, f + 0xF0C) + 0x34, 0);
        return;
    }
    wr32(ram, s3 + 0x34, s4);  // the delay slot of the jal 0x25C028
    u32 f0;
    if (demo_active(ByteSpan(ram))) {  // the bnel at 0x25B1B0: its taken delay slot loads f0
        f0 = ee::mul(rd32(ram, s4 + 4), rd32(ram, 0x355E00u));
    } else {
        f0 = 0x3F800000u;  // 1.0 (the lui/mtc1 path)
    }
    wr32(ram, f + 0xDB4, f0);  // the b at 0x25B1C0 stores 0xDB4 twice on the 1.0 path
    wr32(ram, f + 0xDB0, f0);
    wr32(ram, f + 0xDB8, f0);
    const u32 base = s4 + 0x70;
    for (u32 k = 0; k < rd16(ram, s3 + 0x18); k++) {  // the loop at 0x25B1EC
        const u32 src = base + 32 * k;
        wr16(ram, rd32(ram, s3 + 0x1C) + 2 * k, rd16(ram, src));
        const u32 dst = rd32(ram, s3 + 0x20) + 64 * k;
        vec::identity_to(ram, dst);  // the jal 0x1D59D8
        wr32(ram, dst + 0x30, rd32(ram, src + 0x4));
        wr32(ram, dst + 0x34, rd32(ram, src + 0x8));
        wr32(ram, dst + 0x38, rd32(ram, src + 0xC));
    }
}

void flow_announce_result(std::span<u8> ram) {
    if (flow_mode(ByteSpan(ram)) == 9) return;  // the beq at 0x1BBA1C jumps to the epilogue
    const u32 colour = rd32(ram, 0x356108);
    const auto centre = [](s32 len) { return u32(s32(0x280 - 52 * len) >> 1); };  // subu + sra
    if (rd32(ram, 0x356104) == 1) {  // the bne at 0x1BBA28: 1 is the one-line path
        flow_announce_text(ram, centre(u32(text_byte_len(ByteSpan(ram), 0x361000))), 194, colour, 3,
                           0x361000, 120, 0x3FA00000u);  // 1.25
        return;
    }
    flow_announce_text(ram, centre(u32(text_byte_len(ByteSpan(ram), 0x361000))), 164, colour, 3,
                       0x361000, 120, 0x3FA00000u);
    flow_announce_text(ram, centre(u32(text_byte_len(ByteSpan(ram), 0x361020))), 224, colour, 3,
                       0x361020, 120, 0x3FA00000u);
}

void flow_record_chain_patch(std::span<u8> ram, u32 rec, u32 block, u32 o) {
    wr16(ram, rec + 0x50, 0);  // the sh zero in the bgez delay slot at 0x236F30
    wr16(ram, rec + 0x52, 1);
    wr32(ram, rec + 0x5C, 0x3F800000u);  // 1.0
    const s32 idx = s32(rd32(ram, rec + 8));
    wr32(ram, rec + 8, idx >= 0 ? rd32(ram, block + 0x30 + 4 * u32(idx)) : 0u);
    s32 a0v = s32(rd32(ram, rec + 0xC));  // the count, and the loop's a0 register
    if (a0v <= 0) return;                 // the blez at 0x236F50
    u32 s2 = rec + 0x60;
    for (;;) {
        const u32 s0 = s2 + 0x10;
        wr32(ram, s2 + 4, s0);
        wr32(ram, s2 + 8, s2 + rd32(ram, s2 + 8));  // the always-run delay slot at 0x236F74
        for (s32 k = 0; k < s32(rd32(ram, s2 + 0xC)); k++) {  // the loop at 0x236F80
            const u32 e = s0 + 0x10 * u32(k);
            const u32 size = (rd32(ram, e) << 5) + 0x10;
            wr32(ram, e + 8, rd32(ram, block + 0x2C) + size);  // the jal delay slot
            wr32(ram, e + 0xC, obj_addr_walk_if_6_gt_i(ByteSpan(ram), o, rd32(ram, e + 4)));
        }
        const s32 s3 = a0v - 1;  // 0x236F78 / 0x236FBC
        u32 walk = rd32(ram, s2 + 8);  // the blez delay slot at 0x236FC8
        for (s32 v1 = s32(rd32(ram, s2)); v1 > 0; v1--)  // the loop at 0x236FD0
            walk += (rd32(ram, walk + 4) << 4) + 0x30;
        s2 = walk;
        if ((a0v = s3) <= 0) return;  // the bgtzl at 0x236FF4
    }
}

void flow_record_block_patch(std::span<u8> ram, u32 block, u32 o) {
    const u32 table = block + 0x30;
    u32 a0 = rd32(ram, block + 0x28);
    for (u32 a1 = 0; a0 != 0;) {  // the beqz at 0x23587C, then the sltu/bnez loop
        wr32(ram, table + 4 * a1, block + rd32(ram, table + 4 * a1));
        a1 += 1;
        a0 = rd32(ram, block + 0x28);  // the count is reloaded every pass
        if (a1 >= a0) break;           // sltu, so unsigned
    }
    wr32(ram, block + 0x2C, block + rd32(ram, block + 0x2C));  // the blez delay slot
    for (s32 s0 = s32(a0); s0 > 0; s0--)  // the bgtz loop at 0x2358C0, s2 walking forward
        flow_record_chain_patch(ram, rd32(ram, table + 4 * (s32(a0) - s0)), block, o);
}

void block_2d6c18_setup(std::span<u8> ram, u32 obj) {
    const u32 first = obj + rd32(ram, obj + 0x4);  // the addu rides the bnez delay slot
    if (obj == 0) {
        wr32(ram, 0x2D6C1C, 0);  // the b at 0x2495EC lands on the epilogue, past the sh
        return;
    }
    wr32(ram, 0x2D6C18, first);  // the sw in the bnez delay slot
    if (first == 0) {
        wr32(ram, 0x2D6C1C, 0);  // the sw zero in the b delay slot, then the epilogue
        return;
    }
    for (u32 i = 0; s32(i) < s32(rd16(ram, first + 6)); i++)  // the count is reloaded
        obj_pack_all(ram, obj_addr_walk_if_6_gt_i(ByteSpan(ram), first, i));
    const u32 blk = obj + rd32(ram, obj + 0xC);
    wr32(ram, 0x2D6C1C, blk);  // the sw in the beqz delay slot
    if (blk == 0)
        return;  // the beqz at 0x249650 also lands on the epilogue, past the sh
    flow_record_block_patch(ram, blk, rd32(ram, 0x2D6C18));
    for (u32 k = 0; k < 4; k++) {
        const u32 e = obj_find_by_54(ByteSpan(ram), blk, k);
        if (e)
            wr16(ram, e + 0x52, 0);  // the bnel delay slot, taken only
    }
    const u32 e11 = obj_find_by_54(ByteSpan(ram), blk, 0xB);
    if (e11) {
        wr32(ram, 0x2D6D04, e11);
        wr32(ram, 0x2D6D08, 0x3E800000u);  // 0.25f
        wr32(ram, 0x2D6D0C, 0);
    }
    const u32 ea = obj_find_by_54(ByteSpan(ram), blk, 0xA);
    wr32(ram, ea + 0x40, ee::sub(rd32(ram, ea + 0x40), 0x41A00000u));  // minus 20.0f
    const u32 eb = obj_find_by_54(ByteSpan(ram), blk, 0xB);
    wr32(ram, eb + 0x40, ee::sub(rd32(ram, eb + 0x40), 0x41A00000u));
    wr16(ram, obj_find_by_54(ByteSpan(ram), blk, 0xC) + 0x52, 0);
}

void flow_set_3579a0_pack(std::span<u8> ram, u32 o) {
    const u32 v = obj_addr_walk_if_6_gt_i(ByteSpan(ram), o, 0);  // the jal 0x1EE2D0
    wr32(ram, 0x3579A0, v);  // the sd... sw v0, -0x51D0(gp) delay slot
    obj_pack_all(ram, v);    // the jal 0x1DCC00
}

u32 flow_sync_357e18(std::span<u8> ram) {
    const u32 v = rd32(ram, 0x357A10);
    wr32(ram, 0x357E18, v);
    return v;
}

void flow_clear_357384(std::span<u8> ram) { wr32(ram, 0x357384, 0); }

void flow_clear_357afc(std::span<u8> ram) { wr32(ram, 0x357AFC, 0); }

void flow_set_1cc9060_58_clear_357afc_3568fc(std::span<u8> ram) {
    flow_set_1cc9060_1(ram, 0x58);
    flow_clear_357afc(ram);
    wr32(ram, 0x3568FC, 0);
}

u32 flow_s8_2c0988(ByteSpan ram, u32 n) {
    if (s32(n) >= 0x6F) return 4;
    return u32(s32(s8(rd8(ram, 0x2C0988 + 2 * n))));
}

u32 flow_s8_2c0989(ByteSpan ram, u32 n) {
    if (s32(n) >= 0x6F) return 4;
    return u32(s32(s8(rd8(ram, 0x2C0989 + 2 * n))));
}

u32 flow_357a54_diff_sh1(std::span<u8> ram, u32 p) {
    const u32 c = rd32(ram, 0x357A54);
    wr32(ram, 0x357A54, c + 1);
    const u32 v0 = (c + 2) & ~1u;
    wr16(ram, p, u16(s32(v0 - p) >> 1));
    return v0;
}

u32 text_font_desc_copy(std::span<u8> ram, u32 dst, u32 font) {
    const u32 src = 0x31F1D8 + 8 * font;  // always 8-byte aligned
    u64 v = 0;                            // the ldl/ldr pair loads all 8 bytes first
    for (u32 i = 0; i < 8; i++)
        v |= u64(rd8(ByteSpan(ram), src + i)) << (8 * i);
    for (u32 i = 0; i < 8; i++)
        wr8(ram, dst + 0xC + i, u8(v >> (8 * i)));
    wr16(ram, dst + 8, u16(font));
    return u32(v);
}

u32 model_record_resolve_ptrs(std::span<u8> ram, u32 r) {
    const u32 v0 = rd32(ram, r + 0x10), v1 = rd32(ram, r + 0x14), a1 = rd32(ram, r + 0x1C);
    wr32(ram, r + 0x10, r + v0);
    wr32(ram, r + 0x14, r + v1);
    wr32(ram, r + 0x1C, r + a1);
    return r + v0;
}

u32 record_key_resolve_list(std::span<u8> ram, u32 list, u32 recs, u32 n) {
    const u32 table = rd32(ram, list + 0x30);
    const s32 count = s32(rd32(ram, table));
    u32 failed = 0;
    for (s32 i = 0; i < count; i++) {
        const u32 entry = rd32(ram, table + 4 + 4 * u32(i));
        const u32 key = rd32(ram, entry);
        const s32 hi = s32(key) >> 16; // sra: the high half, sign-extended
        const u32 lo = key & 0xFFFF;   // andi: the low half
        u32 match = 0;
        if (s32(n) > 0) {
            for (u32 j = 0; j < n; j++) {
                const u32 rec = recs + 0x130 * j;
                if (s32(rd32(ram, rec + 0x124)) == hi && rd32(ram, rec + 0x128) == lo) {
                    match = rec;
                    break;
                }
            }
        }
        wr32(ram, entry, match);
        if (!match)
            failed = 1;
    }
    return failed;
}

// One chain: the word at `field` and each node's first word go from offsets to addresses. `each` sees the nodes.
template <class Each>
static void relocate_chain(std::span<u8> ram, u32 delta, u32 base, u32 field, Each&& each) {
    while (const u32 v = rd32(ram, field)) {
        wr32(ram, field, v + delta);
        field = v + base;
        each(field);
    }
}

void self_rel_lists_relocate(std::span<u8> ram, u32 delta, u32 base, u32 slot) {
    relocate_chain(ram, delta, base, slot, [&](u32 event) {
        for (u32 list : {4u, 8u})
            relocate_chain(ram, delta, base, event + list, [](u32) {});
    });
}

void self_rel_relocate_walk(std::span<u8> ram, u32 delta, u32 base, u32 slot) {
    relocate_chain(ram, delta, base, slot, [&](u32 zone) { self_rel_lists_relocate(ram, delta, base, zone + 8); });
}

void self_rel_relocate_pair(std::span<u8> ram, u32 delta, u32 base, u32 hdr) {
    self_rel_relocate_walk(ram, delta, base, hdr + 0xC);
    self_rel_relocate_walk(ram, delta, base, hdr + 0x10);
}

void self_rel_table_relocate(std::span<u8> ram, u32 obj) {
    const u32 n = rd32(ram, obj + 0x64); // the outer loop compares with sltu
    for (u32 i = 0; i < n; i++) {
        const u32 e = obj + 0x78 + 0x10 * i;
        const u32 r8 = rd32(ram, e + 8), rc = rd32(ram, e + 0xC);
        wr32(ram, e + 8, r8 ? r8 + obj : 0);
        wr32(ram, e + 0xC, rc ? rc + obj : 0);
        const u32 p = rc ? rc + obj : 0; // the walk starts at the relocated relC
        for (u32 j = 0, m = rd32(ram, e + 4); j < m; j++) {
            const u32 w = rd32(ram, p + 4 * j);
            wr32(ram, p + 4 * j, w ? w + obj : 0);
        }
    }
}

u32 self_rel_table_relocate_once(std::span<u8> ram, u32 obj) {
    const s32 flag = s32(s8(rd8(ram, obj + 0x10))); // lb; the bnez skips everything below
    if (flag != 0)
        return u32(flag); // already relocated: return the flag, store nothing
    self_rel_table_relocate(ram, obj); // the jal 0x209788
    wr8(ram, obj + 0x10, 1);
    return 1;
}

u32 dot10_f32(std::span<u8> ram, u32 a, u32 b) {
    u32 acc = ee::mul(rd32(ram, a), rd32(ram, b));
    for (u32 i = 1; i < 10; i++)
        acc = ee::add(acc, ee::mul(rd32(ram, a + 4 * i), rd32(ram, b + 4 * i)));
    return acc;
}

s32 text_tag_cmp(std::span<u8> ram, u32 text, u32 pattern) {
    u32 s1 = pattern, s2 = text;
    u32 s0 = rd8(ram, s1);
    while (s0 != 0) {
        u32 s3 = text_lead_table_byte(ByteSpan(ram), s0) != 0 ? 1u : 0u;
        for (;;) {
            if (s32(s8(rd8(ram, s2))) != s32(s0))
                return -1; // the bne's delay slot; a lead byte (>= 0x80) always lands here
            s1++, s2++;
            if (s3 == 0)
                break;
            s3 = 0; // the lead recheck — unreachable, see above
        }
        s0 = rd8(ram, s1);
    }
    return (s8(rd8(ram, s2)) ^ s8(rd8(ram, s1))) != 0 ? 1 : 0;
}

u32 text_append_sjis(std::span<u8> ram, u32 dst, u32 src) {
    u32 s2 = dst + text_byte_len(ByteSpan(ram), dst); // the jal 0x22B330
    u32 s1 = src;
    u32 s0 = rd8(ram, s1);
    if (s0 != 0) {
        s1++; // the beqz delay slot
        for (;;) {
            u32 s3 = text_lead_table_byte(ByteSpan(ram), s0) != 0 ? 1u : 0u;
            for (;;) {
                wr8(ram, s2, u8(s0));
                s0 = rd8(ram, s1);
                s2++, s1++;
                if (s3 == 0)
                    break;
                s3 = 0; // the trail byte rides through without a lead test
            }
            if (s0 == 0)
                break;
        }
    }
    wr8(ram, s2, 0);
    return dst;
}

u32 self_rel_pair_finalize(std::span<u8> ram, u32 ctx, u32 rec) {
    const u32 g = rd32(ram, 0x357468);
    wr32(ram, g, rec);
    wr32(ram, g + 4, rec + 0xC);
    if (s32(rd32(ram, ctx + 0x3C)) < 3) {
        wr32(ram, rec, 0);
        return 1; // the slti result
    }
    if (rd32(ram, rec) == 0x3F800000u) { // c.eq.s f1, 1.0f
        const u32 h = rd16(ram, rec + 0x18);
        if (h != 0)
            return h;
        self_rel_relocate_pair(ram, rec, rec, rec);
        wr16(ram, rec + 0x18, 1);
        return 1;
    }
    wr32(ram, rec + 0xC, 0);
    const u32 v0 = rd32(ram, g + 4);
    wr32(ram, v0 + 4, 0);
    const u32 v1 = rd32(ram, g + 4);
    wr16(ram, v1 + 8, 0);
    return v0;
}

u32 rig_block9_bind_records(std::span<u8> ram, u32 rig) {
    const u32 block9 = rd32(ram, rig + 0x1CC);
    const u32 v1 = rd32(ram, rig + 0x1BC);
    const u32 recs = rd32(ram, rig + 0x1D0);
    const u32 n = rd32(ram, block9 + 0x30); // the beqz delay slot runs even when v1 = 0
    if (v1 == 0)
        return block9;
    return record_key_resolve_list(ram, rd32(ram, v1 + 0x1C), recs, n);
}

u32 flow_get_1d42af0_12_gate(ByteSpan ram, u32 i) {
    if (s32(i) >= s32(rd32(ram, 0x357BD0))) i = 0;
    return rd32(ram, 0x1D42AF0 + 12 * i);
}

u32 record_block_checked(ByteSpan ram, u32 i, u32 h) {
    if (s32(i) >= s32(rd32(ram, h))) return 0;
    return h + rd32(ram, h + 8 * i + 4);
}

void flow_record_1cca868(std::span<u8> ram, u32 a0, u32 a1, u32 a2) {
    if (a0 == 2) {  // the fixed slot at 0x1CCA888
        wr32(ram, 0x1CCA890, a2);  // the sw riding the first bne delay slot
        wr32(ram, 0x1CCA888, a1);
        if (a1 == 0x64)
            wr32(ram, 0x1CCA88C, 0x1B);
        else if (a1 == 0x65)
            wr32(ram, 0x1CCA88C, 0x1C);
        else if (a1 == 0x67)
            wr32(ram, 0x1CCA88C, 0x1D);
        else if (a1 < 0x1B)
            wr32(ram, 0x1CCA88C, a1 + 1);  // the sw riding the b delay slot
        wr32(ram, 0x1CCA894, 0);           // the sw riding the jr delay slot
        return;
    }
    if (a0 == 0) {  // slot 0, but the b lands past the tail's a1 + 0x1F store
        wr32(ram, 0x1CCA870, a2);
        wr32(ram, 0x1CCA86C, a1);  // the sw riding that b's delay slot
        wr32(ram, 0x1CCA868, a1);
        wr32(ram, 0x1CCA874, 0);
        return;
    }
    if (a0 >= 3 && a0 < 5) {  // the table slot at 0x1CCA868 + 16·a0 (the sll rides a delay slot)
        const u32 a3 = 0x1CCA868 + 16 * a0;
        wr32(ram, a3 + 4, a1 + 0x1F);
        wr32(ram, a3 + 8, a2);
        wr32(ram, a3 + 0, a1);
        wr32(ram, a3 + 0xC, 0);
        return;
    }
    wr32(ram, 0, a1);  // the internal pointer is still 0 on these paths
    wr32(ram, 0xC, 0);
}

void flow_record_1cca468(std::span<u8> ram, u32 a0, u32 a1, u32 a2) {
    if (a0 > 3) {  // the beq/beqz chain misses: the record pointer stays 0
        wr32(ram, 0, a1);
        wr32(ram, 0xC, 0);
        return;
    }
    const u32 slot = 0x1CCA468 + 0x10 * a0;
    const u32 id = a0 == 0    ? rd32(ram, 0x356F00 + 4 * a1)
                  : a0 == 1    ? rd32(ram, 0x31B620 + 8 * a1)
                               : rd32(ram, 0x31B560 + 8 * a1);  // a0 = 2 and 3 share the table
    wr32(ram, slot + 8, a2);
    wr32(ram, slot + 4, id);
    wr32(ram, slot + 0, a1);
    wr32(ram, slot + 0xC, 0);
}

void flow_reset_node_alloc(std::span<u8> ram) {
    const u32 head = 0x1CD7B60, hdr = 0x1CD7C20;
    wr32(ram, hdr, 0);
    wr32(ram, head, head);  // the allocator head points at itself
    wr32(ram, head + 4, 0);
    wr32(ram, head + 8, 0);
    wr32(ram, head + 0xC, 0);
    wr32(ram, hdr + 8, 0);
    wr32(ram, hdr + 0xC, 0);
    const u32 a1 = rd32(ram, 0x357264);
    wr32(ram, hdr + 4, a1);  // the sw riding the beqz's delay slot
    if (a1 != 0) {
        const u32 node1 = a1 + 0xC0;
        wr32(ram, a1 + 0, hdr);
        wr32(ram, a1 + 4, node1);
        wr32(ram, a1 + 8, 0);
        wr32(ram, a1 + 0xC, 0);
        u32 node = node1;
        const s32 limit = s32(rd32(ram, 0x357268)) - 1;  // v1 after the addiu
        if (1 < limit) {  // the slt/beqz pair at 0x2335AC gates the loop entry
            for (s32 a0 = 1;; a0++) {
                wr32(ram, node + 0, node - 0xC0);
                wr32(ram, node + 8, 0);
                const bool more = a0 + 1 < limit;  // the slt at 0x2335CC
                wr32(ram, node + 4, node + 0xC0);  // always written, even on the last pass
                wr32(ram, node + 0xC, 0);
                node += 0xC0;  // the daddu in the bnez's delay slot
                if (!more)
                    break;
            }
        }
        wr32(ram, node + 8, 0);  // the tail block at 0x2335E0: the node past the last one
        wr32(ram, node + 0, node - 0xC0);
        wr32(ram, node + 4, 0);
        wr32(ram, node + 0xC, 0);
    }
    wr32(ram, 0x357A68, 0);
    flow_clear_flagged_records_1cdafa0(ram);  // the jal 0x23A708
    wr32(ram, 0x35726C, 0);                   // the sw in that jal's delay slot
    flow_view_build_357330(ram);              // the jal 0x23E918
    flow_clear_357384(ram);                   // the jal 0x248490
    wr32(ram, 0x357278, 0);
}

void flow_clear_node_pool(std::span<u8> ram) {
    wr32(ram, 0x357274, 0);
    wr32(ram, 0x357264, 0);
    wr32(ram, 0x357268, 0);             // the sw in the jal 0x23E908's delay slot
    flow_set_357330_pair(ram, 0, 0);    // the jal 0x23E908, a0 = a1 = 0
    flow_reset_node_alloc(ram);         // the jal 0x233548
}

u32 flow_catmull_rom_weights(std::span<u8> ram, u32 dst, u32 arr, s32 n) {
    wr32(ram, dst + 0, arr);
    wr32(ram, dst + 4, u32(n));
    if (n <= 0)
        return 0;  // the blez exit; its delay slot still computes the unused t
    const u32 one = 0x3F800000, half = 0x3F000000, two = 0x40000000;
    const u32 step = ee::div(one, ee::from_int(n));  // f7 = 1.0 / (f32)n
    const u32 k = rd32(ram, 0x355A64);
    u32 t = ee::add(step, one);  // f6 = f7 + f1, the add.s in the blez's delay slot
    for (s32 i = 0; i < n; i++) {
        const u32 tm1 = ee::sub(t, one), tm2 = ee::sub(t, two), tp1 = ee::add(t, one);
        const u32 out = rd32(ram, dst) + 16u * u32(i);
        wr32(ram, out + 0, ee::mul(ee::mul(ee::mul(ee::neg(t), tm1), tm2), k));
        wr32(ram, out + 4, ee::mul(ee::mul(ee::mul(tp1, tm1), tm2), half));
        wr32(ram, out + 8, ee::mul(ee::mul(ee::mul(ee::neg(tp1), t), tm2), half));
        wr32(ram, out + 0xC, ee::mul(ee::mul(ee::mul(tp1, t), tm1), k));
        t = ee::add(t, step);  // the add.s in the bnez's delay slot
    }
    return 0;  // v0 = the slt's 0 at the loop exit
}

void flow_build_1ce0470_table(std::span<u8> ram, u32 rec, u32 w1, u32 w2, u32 t0, u32 a3) {
    wr32(ram, rec + 4, w1);
    wr32(ram, rec + 8, w2);
    wr32(ram, rec + 0, t0);
    wr32(ram, rec + 0xC, a3);  // the sw in the jal's delay slot
    flow_catmull_rom_weights(ram, 0x357360, 0x1CE0470, 4);
}

void flow_fill_39b128_records(std::span<u8> ram, u32 p) {    const s32 n = s32(rd32(ram, p));  // the jal 0x257D70 (deref_u32)
    const s32 s2 = (n < 0x40) ? n : 0x3F;
    wr32(ram, 0x39B228, u32(s2));  // the sw rides the blez delay slot, so it always runs
    s32 i = 0;
    if (s2 > 0)  // the blez skips this loop when the count is not positive
        for (; i < s2; i++)        // the jal 0x257D48 (record_block_checked)
            wr32(ram, 0x39B128 + 4 * u32(i), record_block_checked(ram, u32(i), p));
    const u32 filler = rd32(ram, 0x356984);  // read once, before the fill loop
    for (; i < 0x40; i++)
        wr32(ram, 0x39B128 + 4 * u32(i), filler);
}

void flow_record_sample_write(std::span<u8> ram, u32 f) {
    if (const u32 to = flow_record_sample_next(ram, f))
        flow_record_sample_copy(ram, rd32(ram, rd32(ram, rd32(ram, f + 0xF08) + 0x1BC) + 0x1C), to);
}
u32 flow_record_sample_next(std::span<u8> ram, u32 f) {
    const u32 obj = rd32(ram, f + 0xF08);
    if (obj == 0 || rd32(ram, obj + 0x1BC) == 0)
        return 0;
    const u32 side = u32(s32(s16(rd16(ram, f + 0x3C))));
    const u32 slot_addr = 0x2E0748 + 4 * side;
    const u32 slot = (rd32(ram, slot_addr) + 1) % 0x12C;  // the divu keeps the remainder
    wr32(ram, slot_addr, slot);
    return 0x1D840C0 + 0x57E40 * side + 0x4B0 * slot;  // the two mults, low 32 bits
}
void flow_record_sample_copy(std::span<u8> ram, u32 t3, u32 dest) {
    const s32 count = s32(rd32(ram, t3 + 0x1C));
    if (count <= 0)  // the blez; the destination addu rides its delay slot
        return;
    const u32 src = rd32(ram, t3 + 0x24);
    for (s32 i = 0; i < count; i++)  // three lwc1/swc1 pairs per record
        for (u32 k = 0; k < 12; k += 4)
            wr32(ram, dest + 12 * u32(i) + k, rd32(ram, src + 0x60 * u32(i) + k));
}

void flow_set_357468_8_flag(std::span<u8> ram, u32 a, u32 p) {
    wr32(ram, rd32(ram, 0x357468) + 8, p);
    if (s32(rd32(ram, a + 0x3C)) < 3) wr16(ram, p, 0);
    else wr16(ram, p + 2, 0x40);
}

u32 add_scale64_mod(std::span<u8> ram, u32 q, u32 p) {
    const u32 x = rd32(ram, q);
    wr32(ram, p, add_scale64_mod_value(x, rd32(ram, p)));
    return x;  // the original leaves the divisor in $v0, not the remainder
}

u32 add_scale64_mod_slot(std::span<u8> ram, u32 o) {
    add_scale64_mod(ram, o, o + 0xC);
    return rd32(ram, o + 8) + rd32(ram, o + 0xC) * 0x50u;
}

u32 add_scale64_mod_prev_slot(std::span<u8> ram, u32 o) {
    const u32 x = rd32(ram, o);
    const u32 i = add_scale64_mod_value(x, rd32(ram, o + 0xC) - 1);
    return rd32(ram, o + 8) + i * 0x50u;
}

u32 rand_seed_from_counters(std::span<u8> ram, u32 hw,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 c1 = call(ram, 0x197C90, nullptr, 0);
    const u32 c2 = call(ram, 0x197C90, nullptr, 0);
    const u32 seed = c1 * hw + c2 + hw;
    const u32 args[1] = {seed};
    call(ram, 0x2A2528, args, 1);
    return seed;
}

void flow_set_3569e8_gate_356c10(std::span<u8> ram, u32 x, u32 y) {
    wr32(ram, 0x3569E8, 0);
    if (rd32(ram, 0x356C10) == 0) return;
    const s32 v = s16(rd16(ram, x + 0x88));
    if (v != 1) return;
    wr32(ram, 0x3569E8, u32(v));
    wr32(ram, 0x3579BC, y);
}

void obj_0c_records_3c_absolute(std::span<u8> ram, u32 obj) {
    for (u32 i = 0, n = rd32(ram, obj + 0x30); i < n; i++) {
        const u32 r = obj + i * 0xCu;
        const u32 p = rd32(ram, r + 0x3C);
        wr32(ram, r + 0x3C, p == 0 ? 0u : p + obj);
    }
}

s32 obj_0c_records_3c_absolute_once(std::span<u8> ram, u32 obj) {
    const s32 flag = s32(s8(rd8(ram, obj + 0x10)));
    if (flag != 0) return flag;
    obj_0c_records_3c_absolute(ram, obj);
    wr8(ram, obj + 0x10, 1);
    return 1;
}

void obj_list_0c_append(std::span<u8> ram, u32 obj, u32 i, u32 node) {
    const u32 head = obj + 0xC;
    const u32 end = node + i * 0xCu;
    wr32(ram, obj + 0x18, end);
    for (u32 n = node; n != end; n += 0xC) {
        wr32(ram, n + 0x4, head);
        const u32 p = rd32(ram, head + 0x8);
        wr32(ram, n + 0x8, p);
        wr32(ram, p + 0x4, n);
        wr32(ram, head + 0x8, n);
    }
}

void obj_list_130_fixup(std::span<u8> ram, u32 list, u32 base) {
    for (u32 i = 0; i < rd32(ram, list + 4); ++i) {  // the count is re-read before every pass
        const u32 at = list + 8 + 4 * i;
        wr32(ram, at, rd32(ram, at) * 0x130u + base);
    }
}

void obj_lists130_fixup_all(std::span<u8> ram, u32 hdr, u32 base) {
    if (rd32(ram, hdr + 0x38) == 0) return;
    u32 list = rd32(ram, hdr + 0x3C);
    for (u32 n = 1;; n++) {
        obj_list_130_fixup(ram, list, base);
        list += 8 + 4 * rd32(ram, list + 4);  // the delay-slot advance, taken or not
        if (!(n < rd32(ram, hdr + 0x38))) break;  // sltu, count re-read after every call
    }
}

void flow_mat_mul_inv_copy(std::span<u8> ram, u32 p, u32 out, u32 t) {
    const vec::Mat inv = vec::rigid_inverse(vec::load_m(ByteSpan(ram), t & ~15u));  // stack frame
    const vec::Mat m = vec::load_m(ByteSpan(ram), (p + 0x10) & ~15u);
    vec::store_m(ram, out & ~15u, vec::mat_mul(m, inv));  // 0x1D57C0: [p+0x10] x inv
    vec::copy_m(ram, p + 0x10, t);                        // 0x1D5990
}

u32 half_float_decode(ByteSpan ram, u32 p) {
    const u32 h = rd16(ram, p);
    return (h & 0x8000u) << 16 | ((h >> 10 & 0x1Fu) + 0x70u) << 23 | (h & 0x3FFu) << 13;
}

u32 half_float_encode(std::span<u8> ram, u32 p, u32 f) {
    const u32 sign = f >> 31;
    const s32 e = s32((f >> 23) & 0xFF) - 0x70;
    u32 e5, m10;
    if (e < 0) {
        e5 = 0;
        m10 = 0;  // flush to ±0
    } else if (e >= 0x20) {
        e5 = 0x1F;
        m10 = 0x3FF;  // the infinity pattern (NaNs land here too)
    } else {
        e5 = u32(e);
        m10 = (f >> 13) & 0x3FF;
    }
    const u32 h = (sign << 15) | (e5 << 10) | m10;
    wr16(ram, p, u16(h));
    return h;
}

void half_float_decode4(std::span<u8> ram, u32 p, u32 q) {
    for (u32 i = 0; i < 4; i++)
        wr32(ram, q + 4 * i, half_float_decode(ByteSpan(ram), p + 2 * i));
}

void half_float_record_fill(std::span<u8> ram, u32 table, u32 rec) {
    const u32 p = table + 0x14u * u32(s16(rd16(ram, rec + 0x3C))) + 8;
    // The original interleaves the decodes with the stores (the second copy of each value
    // rides a jal delay slot); the order is kept in case rec and the table overlap.
    const u32 a = half_float_decode(ByteSpan(ram), p);
    wr32(ram, rec + 0x14, a);
    const u32 b = half_float_decode(ByteSpan(ram), p + 2);
    wr32(ram, rec + 0x00, a);
    wr32(ram, rec + 0x18, b);
    const u32 c = half_float_decode(ByteSpan(ram), p + 4);
    wr32(ram, rec + 0x04, b);
    wr32(ram, rec + 0x1C, c);
    wr32(ram, rec + 0x08, c);
    wr32(ram, rec + 0xC0, rd32(ram, p + 8));
    wr16(ram, rec + 0x168, rd16(ram, p + 0xC));
    wr16(ram, rec + 0x2DE, rd16(ram, p + 0xE));
    wr16(ram, rec + 0x2C8, rd16(ram, p + 0x10));
}

void obj_xform_record_build(std::span<u8> ram, u32 out, u32 rec, u32 table) {
    const s32 i = s16(rd16(ram, rec + 0x8A));
    if (i < 0)
        vec::copy_m(ram, out, rec + 0x10); // the jal 0x1D5990
    else
        vec::mat_mul_to(ram, out, table + 0xC0 * u32(i), rec + 0x10); // the jal 0x1D57C0
    const vec::Mat m = vec::load_m(ByteSpan(ram), out); // the VU0 block: vf4..vf7
    const vec::V4 p = vec::load(ByteSpan(ram), rec & ~15u); // lqc2 rec+0, masked
    const u32 dst = (out + 0x50) & ~15u; // sqc2, masked
    for (u32 l = 0; l < 3; l++) { // vmulax/vmadday/vmaddaz, then vmaddw with vf0.w = 1.0
        u32 acc = ee::mul(m[0].v[l], p.v[0]);
        acc = ee::madd(acc, m[1].v[l], p.v[1]);
        acc = ee::madd(acc, m[2].v[l], p.v[2]);
        wr32(ram, dst + 4 * l, ee::madd(acc, m[3].v[l], 0x3F800000u));
    }
    wr32(ram, dst + 0xC, p.v[3]); // vf16.w rode through the .xyz ops
    wr32(ram, out + 0x5C, 0x3F800000u); // f0 = 1.0f
}

void mat_from_halfquat_rec(std::span<u8> ram, u32 rec, u32 out) {
    vec::identity_to(ram, out);
    u32 q[4];  // the original decodes into its stack buffer; it never leaves the frame
    for (u32 i = 0; i < 4; i++) q[i] = half_float_decode(ByteSpan(ram), rec + 2 * i);
    quat_matrix_words(ram, out, q);
    for (u32 i = 0; i < 3; i++) wr32(ram, out + 0x30 + 4 * i, rd32(ram, rec + 8 + 4 * i));
}

void fighter_root_mat_from_records(std::span<u8> ram, u32 records, u32 f) {
    // the R5900 mult writes rd too: v0 = (s16 id) * 0x14 (low 32 bits), then +8.
    const s32 id = s16(rd16(ram, f + 0x3C));
    mat_from_halfquat_rec(ram, records + 8 + u32(id * 0x14), f + 0xDD0);
}

u32 round_message_record_fill(std::span<u8> ram, u32 records, u32 f) {
    const u32 rec = records + 8 + u32(s32(s16(rd16(ram, f + 0x3C))) * 0x14);  // the R5900 mult
    const s32 id = s16(rd16(ram, f + 0x42));
    const bool special = id == 8 || id == 0x10 || id == 0x11;
    half_float_encode(ram, rec, rd32(ram, f + (special ? 0x14 : 0x00)));
    half_float_encode(ram, rec + 2, flow_f32_by_3c(ram, 0x2CA540, f));
    half_float_encode(ram, rec + 4, rd32(ram, f + (special ? 0x1C : 0x08)));
    wr32(ram, rec + 8, rd32(ram, f + 0xC0));
    wr16(ram, rec + 0xC, rd16(ram, f + 0x168));
    wr16(ram, rec + 0xE, rd16(ram, f + 0x2DE));
    wr16(ram, rec + 0x10, rd16(ram, f + 0x2C8));
    // The original leaves +6..7 and +0x12..0x13 as stack garbage; T4R zeroes them (§4.1).
    wr16(ram, rec + 0x6, 0);
    wr16(ram, rec + 0x12, 0);
    return rd16(ram, f + 0x2DE);
}

u32 flow_copy_two_field_records(std::span<u8> ram, u32 dst, u32 src0, u32 src1) {
    u32 v0 = 0;
    for (u32 i = 0; i < 2; i++) {  // the original reads the source pointer from its frame
        const u32 src = i ? src1 : src0, d = dst + 32 * i;
        wr32(ram, d + 0x8, rd32(ram, src + 0xEB4));
        wr16(ram, d + 0xC, rd16(ram, src + 0xEB8));
        wr16(ram, d + 0xE, rd16(ram, src + 0xEBA));
        for (u32 j = 0; j < 2; j++) {
            wr32(ram, d + 0x10 + 4 * j, rd32(ram, src + 0xEC4 + 4 * j));
            wr16(ram, d + 0x18 + 2 * j, rd16(ram, src + 0xECC + 2 * j));
            wr16(ram, d + 0x1C + 2 * j, rd16(ram, src + 0xED0 + 2 * j));
        }
        wr32(ram, d + 0x20, rd32(ram, src + 0xEDC));
        wr16(ram, d + 0x24, rd16(ram, src + 0xEE0));
        wr16(ram, d + 0x26, rd16(ram, src + 0xEE2));
        v0 = rd16(ram, src + 0xEE0);  // the last lhu into v0, the return value
    }
    return v0;
}

u32 flow_apply_two_field_records(std::span<u8> ram, u32 records, u32 f0, u32 f1) {
    for (u32 i = 0; i < 2; i++) {
        const u32 r = records + 32 * i, f = i ? f1 : f0;
        wr32(ram, f + 0xEB4, rd32(ram, r + 0x8));
        wr16(ram, f + 0xEB8, rd16(ram, r + 0xC));
        wr16(ram, f + 0xEBA, rd16(ram, r + 0xE));
        for (u32 j = 0; j < 2; j++) {
            wr32(ram, f + 0xEC4 + 4 * j, rd32(ram, r + 0x10 + 4 * j));
            wr16(ram, f + 0xECC + 2 * j, rd16(ram, r + 0x18 + 2 * j));
            wr16(ram, f + 0xED0 + 2 * j, rd16(ram, r + 0x1C + 2 * j));
        }
        wr32(ram, f + 0xEDC, rd32(ram, r + 0x20));
        wr16(ram, f + 0xEE0, rd16(ram, r + 0x24));
        wr16(ram, f + 0xEE2, rd16(ram, r + 0x26));
    }
    return rd16(ram, records + 0x20 + 0x26);  // the last lhu into v0
}

void bone_halfquat_matrices(std::span<u8> ram, u32 table, u32 f) {
    // the R5900 mult writes rd too: v0 = (s16 id) * 0xB0 (low 32 bits), then +8.
    const u32 base = table + u32(s32(s16(rd16(ram, f + 0x3C))) * 0xB0) + 8;
    u32 dst = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    for (u32 i = 0; i < 0x16; i++) {
        const u32 p = base + (i << 3);
        u32 q[4]; // the original decodes into its stack buffer; it never leaves the frame
        for (u32 k = 0; k < 4; k++) q[k] = half_float_decode(ByteSpan(ram), p + 2 * k);
        quat_matrix_words(ram, dst, q);
        dst += 0x90;
    }
}

void half_float_encode4(std::span<u8> ram, u32 p, u32 q) {
    for (u32 i = 0; i < 4; i++) half_float_encode(ram, p + 2 * i, rd32(ram, q + 4 * i));
}

u32 mat_to_halfquat_rec(std::span<u8> ram, u32 out, u32 m, u32 sp) {
    quat_from_matrix(ram, sp, m);      // the quaternion lands in the original's stack local
    half_float_encode4(ram, out, sp);  // the jal 0x269EB8
    for (u32 i = 0; i < 3; ++i)        // the copy loop's lwc1 / swc1 delay slot
        wr32(ram, out + 8 + 4 * i, rd32(ram, m + 0x30 + 4 * i));
    return out + 0x10;  // the loop's final v0 (s0 + 8 + 4·2)
}

u32 fighter_root_mat_to_records(std::span<u8> ram, u32 records, u32 f, u32 sp) {
    const u32 out = records + 8 + 0x14 * u32(s16(rd16(ram, f + 0x3C)));  // the rd-form mult
    return mat_to_halfquat_rec(ram, out, f + 0xDD0, sp);
}

void bone_matrices_to_halfquats(std::span<u8> ram, u32 records, u32 f, u32 sp) {
    const u32 base = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);  // the bone matrix table
    const u32 out0 = records + 8 + 0xB0 * u32(s16(rd16(ram, f + 0x3C)));
    for (u32 i = 0; i < 0x16; ++i) {  // the loop re-reads the same base and id each round
        quat_from_matrix(ram, sp, base + 0x90 * i);
        half_float_encode4(ram, out0 + 8 * i, sp);
    }
}

u32 block_3548b8_ptr() { return 0x3548B8; }

s32 byte_nonzero_or_neg1(ByteSpan ram, u32 p, u32 q) {
    if (p == 0) return 0;
    if (q == 0) return -1;
    return rd8(ram, p) != 0 ? 1 : 0;
}

s32 flow_dec_3577f4_if_3577f0_1_or_3(std::span<u8> ram) {
    const s32 v = s32(rd32(ram, 0x3577F0));
    if (v == 1 || v == 3) {
        const u32 c = rd32(ram, 0x3577F4);
        const u32 n = c - 1;
        if (s32(c) > 0) wr32(ram, 0x3577F4, n);  // the blez skips the store at c <= 0
        return s32(n);
    }
    return v < 2 ? 2 : 3;
}

s32 glyph_index_310430(ByteSpan ram, s32 c) {
    for (s32 i = 0; i < 0x36; i++)
        if (s8(rd8(ram, 0x310430 + i)) == c) return i;
    return -1;
}

u32 atan2_turn_16(ByteSpan ram, u32 a, u32 b) {
    // The callee gets f12 = b, f13 = a (the mov.s pair), so it computes atan2f(b, a).
    const u32 scaled = ee::mul(sdk::atan2f(b, a), rd32(ram, 0x35577C));
    return 0x10000u - u16(ee::to_int(scaled));
}

u32 obj_call_30_gate_20(std::span<u8> ram, u32 o,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const s32 gate = s16(rd16(ram, o + 0x20));
    if (gate == 0) return 0;
    const u32 fn = rd32(ram, o + 0x30);
    if (fn == 0) return u32(gate);
    wr32(ram, o + 0x24, rd32(ram, o + 0x24) + 1);  // the jalr delay slot runs before the call
    const u32 args[1] = {o};
    return call(ram, fn, args, 1);
}

namespace {
// The reset path shared by 0x2433E8 and 0x243568: the four blocks' entries lose +0x20..0x21
// and +0x60..0x67 (the swl/swr pairs are two 4-byte stores). Returns the last loop address
// (the slti there writes a0, not v0).
u32 zero_2d3630_blocks(std::span<u8> ram) {
    for (const u32 base : {0x2D3630u, 0x2D3940u, 0x2D3C50u, 0x2D3F60u})
        for (u32 i = 0; i < 7; i++)
            for (u32 q = 0; q < 2; q++) {
                wr8(ram, base + 0x70 * i + 0x20 + q, 0);
                for (u32 k = 0x60; k < 0x68; k++)
                    wr8(ram, base + 0x70 * i + k, 0);
            }
    return 0x2D4200;
}
}  // namespace

u32 block_2d3630_reset_tick(std::span<u8> ram,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    if (rd32(ram, 0x357354) != 0) {  // the reset
        wr32(ram, 0x357354, 0);
        return zero_2d3630_blocks(ram);
    }
    // The tick: two passes, s1 = 0 and 0x310 (the addiu at 0x24350C overwrites the caller's s2
    // with v1 + 1 before the first check, so the loop runs v1 = 0 then 1 and stops). The gate
    // runs through the dispatcher so its 0x10 frame shifts the nested handler's sp, as the
    // original's jalr did.
    for (const u32 s1 : {0u, 0x310u})
        for (u32 i = 0; i < 7; i++) {
            const u32 o = 0x2D3630 + s1 + 0x70 * i;
            call(ram, 0x2436E8, &o, 1);
        }
    return 0;  // the slti residue
}

u32 block_2d3c50_reset_tick(std::span<u8> ram,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    if (rd32(ram, 0x357350) != 0) {
        wr32(ram, 0x357350, 0);
        return zero_2d3630_blocks(ram);
    }
    for (const u32 s1 : {0u, 0x310u})
        for (u32 i = 0; i < 7; i++) {
            const u32 o = 0x2D3C50 + s1 + 0x70 * i;
            call(ram, 0x2436E8, &o, 1);
        }
    return 0;
}

s32 flow_submode_13_or_1cc9620_lt4(std::span<u8> ram,
                                   u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    if (rd32(ram, 0x2A8BF8) == 9 && call(ram, 0x197A28, nullptr, 0) == 0x13) return 1;
    return s32(rd32(ram, 0x1CC9620)) < 4 ? 1 : 0;
}

u32 ease_sin_lerp(u32 a, u32 b, u32 c) {
    constexpr u32 kPi = 0x40490FDBu;     // the float at 0x355730
    constexpr u32 kHalf = 0x3F000000u;   // lui 0x3F00
    const u32 s = sdk::sinf(ee::mul(ee::mul(a, kPi), kHalf));
    return ee::add(b, ee::mul(ee::sub(c, b), s));
}

u32 progress_ratio(u32 a, u32 b, u32 c) {
    // bc1fl (0x45020000): taken when the c.lt.s flag is clear, and it nullifies its delay slot
    // (the sub.s) when it is not taken.
    if (ee::compare(a, b) < 0) return 0x3F800000u;              // not taken → mtc1 1.0
    if (!(ee::compare(ee::sub(a, c), 0) < 0)) return 0;         // bc1f → mov.s f0, f1 (+0.0)
    return ee::div(ee::sub(c, a), ee::sub(c, b));
}

u32 obj_adjacent_pair_14c(ByteSpan ram, u32 a, u32 b, u32 c) {
    const s32 b14c = s16(rd16(ram, b + 0x14C)), c14c = s16(rd16(ram, c + 0x14C));
    const s32 a38 = s32(rd32(ram, a + 0x38)), a3c = s32(rd32(ram, a + 0x3C));
    if (a38 == b14c - 1 && a3c == c14c + 1) return 1;
    if (a38 == b14c + 1 && a3c == c14c - 1) return 1;
    return 0;
}

u32 obj_sign_pair_14c(ByteSpan ram, u32 a, u32 b, u32 c) {
    const s32 b14c = s16(rd16(ram, b + 0x14C)), c14c = s16(rd16(ram, c + 0x14C));
    const s32 a38 = s32(rd32(ram, a + 0x38)), a3c = s32(rd32(ram, a + 0x3C));
    if (a38 > 0) return b14c < 0 && a3c < 0 && c14c > 0 ? 1u : 0u;
    if (a38 < 0) return b14c > 0 && a3c > 0 && c14c < 0 ? 1u : 0u;
    return 0;
}

u32 obj_flag_xor_eq_21d3d8(ByteSpan ram, u32 o, u32 a2) {
    const bool bit = (rd32(ram, o + 0xC8) & 4) != 0;
    u32 v;
    if (s16(rd16(ram, o + 0x14C)) != 0)
        v = (rd8(ram, o + 0x261) == 0 && !bit) ? 2u : 1u;  // the beql runs its slot when taken
    else if (rd8(ram, o + 0x261) != 0)
        v = 4;  // the bnez delay slot always runs
    else
        v = bit ? 3 : 0;  // movz: v1 = 0 when the bit is clear, else the 3 survives
    return (v ^ a2) == 0 ? 1u : 0u;
}

u32 obj_flag_xor_eq_21d428(ByteSpan ram, u32 a1, u32 a2, u32 a3) {
    if (obj_flag_xor_eq_21d3d8(ram, a1, a3) != 0) return 1;  // a1 reaches the callee untouched
    return obj_flag_xor_eq_21d3d8(ram, a2, a3);              // the second call, a1 = s2 = a2
}

u32 approach_clamp(u32 snap, u32 pass, u32 x, u32 base, u32 lim) {
    if (snap != 0) return base;
    if (pass != 0) return x;
    u32 d = ee::sub(x, base);
    if (ee::compare(lim, d) < 0) d = lim;
    if (ee::compare(d, lim ^ 0x80000000u) < 0) d = lim ^ 0x80000000u;
    return ee::add(base, d);
}

u32 obj_48_advance_wrap(std::span<u8> ram, u32 o, u32 p) {
    const u32 m = rd16(ram, p + 0x2);
    const u32 v = (rd32(ram, o + 0x48) - 1 + m) & (0u - m);
    if ((rd32(ram, o + 0x4C) - (v - rd32(ram, o + 0x44))) < rd32(ram, p + 0x4)) return 0;
    wr32(ram, o + 0x48, v + rd32(ram, p + 0x4));
    return v;
}

void obj_store_0_call_218460_gate(std::span<u8> ram, u32 o, u32 v,
                                  u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    wr32(ram, o, v);
    const u32 args[2] = {o, v};  // a0/a1 still hold them at each jal
    const s32 s = s32(v);
    if (s < 0 || s == 2)
        call(ram, 0x218460, args, 2);
    call(ram, 0x216FC0, args, 2);
    call(ram, 0x216FD0, args, 2);
}

s32 steps_to_one_halve_up(u32 a0) {
    s64 a = s64(s32(a0));
    if (a == 0) return -1;
    if (a == 1) return 0;
    s32 n = 0;
    for (;;) {
        const s64 v0 = a + 1;
        n++;
        a = s64(u32(v0) >> 1);  // srl: the low 32 bits, shifted in zeros
        if (a == 1) return n;
    }
}

void fighter_store_slot_damage(std::span<u8> ram, u32 f, u32 slot) {
    const s32 v = s16(rd16(ram, slot + 0x26));
    const s16 d = v >= 0 ? s16(v) : s16(-v);  // negu + sll/sra: the s16 negation
    wr16(ram, f + 0x286, u16(d));
    wr8(ram, f + 0x25B, rd8(ram, slot + 0x2D));
    wr8(ram, f + 0x256, rd8(ram, slot + 0x29));
    wr8(ram, f + 0x257, rd8(ram, slot + 0x2B));
    wr8(ram, f + 0x25A, rd8(ram, slot + 0x2C));
    wr16(ram, rd32(ram, slot) + 0x164, u16(d));
}

void fighter_push_list_104(std::span<u8> ram, u32 o, u32 v) {
    for (u32 i = 0; i < 3; i++)
        if (rd32(ram, o + 0x104 + 4 * i) == 0) {
            wr32(ram, o + 0x104 + 4 * i, v);
            return;
        }
}

void fighter_reset_2d2_rand(std::span<u8> ram, u32 f) {
    wr16(ram, f + 0xEB8, 0);
    wr16(ram, f + 0xEBA, 0);
    wr32(ram, f + 0xEB4, 0x3F800000u);  // 1.0f
    wr16(ram, f + 0x2D2, u16(s32(sdk::rand_lcg(ram)) % 60));  // the hardware div model
}

u32 deref_u32(ByteSpan ram, u32 p) { return rd32(ram, p); }

u32 flow_mode(ByteSpan ram) { return rd32(ram, 0x357D38); }

void flow_set_submode(std::span<u8> ram, u32 v) { wr32(ram, 0x357D48, v); }

void flow_request_mode_sub(std::span<u8> ram, u32 mode, u32 sub) {
    wr32(ram, 0x357D48, sub);
    wr32(ram, 0x357D3C, mode);
}

u32 flow_submode(ByteSpan ram) { return rd32(ram, 0x357D44); }

void flow_set_play(std::span<u8> ram, u32 v) { wr32(ram, 0x357D90, v); }

u32 flow_get_357d5c(ByteSpan ram) { return rd32(ram, 0x357D5C); }

u32 flow_get_357d60(ByteSpan ram) { return rd32(ram, 0x357D60); }

u32 flow_meter_tiebreak_draw(std::span<u8> ram, const HudDrawHooks& h) {
    const u32 s = flow_get_357864(ByteSpan(ram));  // the meter snapshot
    if (s == 0) return 0;  // the getter's 0 is returned as-is
    u32 a0 = 0x4E;         // no winner: the branch skips the product entirely
    if (flow_get_357d60(ByteSpan(ram)) != 0) {
        const u32 w = s32(s) >= 100 ? 4u : s32(s) >= 10 ? 3u : 2u;  // slti: signed compares
        a0 = 0x254u - 0x22u * w;                          // mult's LO, mod 2^32
    }
    const u32 args[3] = {a0, 0x19Cu, s};
    return h.call(ram, 0x1F2100, args, 3);
}

u32 find_first_failing_record(std::span<u8> ram, u32 ctx, u32 records, u32 count, u32 stride,
                              u32 fn, const RecordPredHooks& h) {
    for (u32 i = 0; i < count; i++) {  // the original walks s0 += stride, count times
        const u32 rec = records + stride * i;
        const u32 args[2] = {rec, ctx};
        if (h.call(ram, fn, args, 2) == 0) return rec;
    }
    return 0;
}

u32 flow_get_357d68(ByteSpan ram) { return rd32(ram, 0x357D68); }

u32 flow_get_357d6c(ByteSpan ram) { return rd32(ram, 0x357D6C); }

u32 flow_rounds_to_win(ByteSpan ram) { return rd32(ram, 0x357D74); }

u32 flow_round_limit(ByteSpan ram) { return rd32(ram, 0x357D78); }

u32 flow_replay_mode(ByteSpan ram) { return rd32(ram, 0x2AC868); }

s32 flow_get_1b34d64(ByteSpan ram) { return s32(s8(rd8(ram, 0x1B34D64))); }

u32 flow_port_is_player(std::span<u8> ram, u32 i) {
    if ((i & ~3u) != 0)  // the and -2 / beqz gate: only ports 0..3 continue, the rest return 0
        return 0;
    u32 s1;
    if (flow_replay_mode(ram) != 0)  // the jal 0x19AAA8
        s1 = (i ^ u32(flow_get_1b34d64(ram))) == 0 ? 1u : 0u;  // the jal 0x2119B0, then sltiu
    else if (pad_active(ram, i) != 0)  // the jal 0x197BF0
        s1 = 1;
    else if (rd32(ram, 0x2A8BF8) == 7)
        s1 = flow_get_2af248(ram) == 10 ? 1u : 0u;  // the jal 0x1AC2E8, then the bne 10
    else
        s1 = 0;
    const u32 f = rd32(ram, 0x2A9420 + 4 * i);
    return rd8(ram, f + 0x19B) == 1 ? s1 : 0;  // the movz on (lbu ^ 1) == 0
}

void flow_record_kind_for_players(std::span<u8> ram, s32 i, u32 v) {
    if (i < 0)
        return;  // the bltz at 0x2206DC
    if (i < 2) {
        if (flow_port_is_player(ram, u32(i)) != 0)  // the jal 0x220600
            record_kind_slot_set(ram, u32(i), v);   // the jal 0x220560
    } else if (i == 2) {
        for (const u32 p : {0u, 1u})
            if (flow_port_is_player(ram, p) != 0)
                record_kind_slot_set(ram, p, v);
    }
}

u32 flow_record_fighter_flag_kinds(std::span<u8> ram, u32 f, s32 i) {
    const auto rec = [&](u32 kind) { flow_record_kind_for_players(ram, i, kind); };
    u32 mask = 0;
    if (rd8(ram, f + 0x256) != 0) {
        rec(0x11);
        mask = 1;
    }
    const s32 t = s16(rd16(ram, f + 0x29A));
    if (t > 0) {  // with t ≤ 0 the original jumps past the 0x25B and 0x25A checks too
        if (t < 0x15) {
            rec(0x12);
            mask |= 2;
        } else {
            rec(0x13);
            mask |= 4;
        }
        if (rd8(ram, f + 0x25B) != 0) {
            rec(0x15);
            mask |= 8;
        }
        if (rd8(ram, f + 0x25A) != 0) {
            rec(0x16);
            mask |= 0x10;
        }
    }
    if (rd8(ram, f + 0x255) != 0) rec(0x14);
    if (rd8(ram, f + 0x263) != 0) rec(0x19);
    if (rd8(ram, f + 0x264) != 0) rec(0x17);
    if (rd8(ram, f + 0x265) != 0) rec(0xB);
    if (rd8(ram, f + 0x277) != 0) rec(0x10);
    if (s16(rd16(ram, f + 0x40)) == 0x10 && rd16(ram, rd32(ram, f + 0xC0) + 0x14) == 0xC12A &&
        s16(rd16(ram, f + 0x9C)) == 1) {
        rec(0x11);
        mask |= 1;
    }
    return mask;  // the original leaves s2 in v0 on every path
}

void flow_record_kinds_by_case(std::span<u8> ram, u32 side, u32 which) {
    if (!(which < 6))  // the sltiu/beqz pair
        return;
    const s32 other = s32(side ^ 1);  // the xori in the gate's delay slot
    switch (which) {                  // the jump table at 0x31A1D0
        case 0:
            flow_record_kind_for_players(ram, s32(side), 0x18);
            flow_record_kind_for_players(ram, other, 0xA);
            break;
        case 1:
            flow_record_kind_for_players(ram, s32(side), 0xF);
            flow_record_kind_for_players(ram, other, 0x1C);
            break;
        case 2: flow_record_kind_for_players(ram, s32(side), 0x1A); break;
        case 3: flow_record_kind_for_players(ram, s32(side), 0xC); break;
        case 4: flow_record_kind_for_players(ram, s32(side), 0xD); break;
        case 5: flow_record_kind_for_players(ram, s32(side), 5); break;
    }
}

void flow_mat_euler_build(std::span<u8> ram, u32 out, u32 angles, u32 trans) {
    const auto [sA, cA] = sdk::vu0_sincos(rd32(ram, angles + 0x00));  // the jal 0x1D4C60
    const auto [sB, cB] = sdk::vu0_sincos(rd32(ram, angles + 0x04));  // the jal 0x1D4C60
    const auto [sC, cC] = sdk::vu0_sincos(rd32(ram, angles + 0x08));  // the jal 0x1D4C60
    // The three rows after the X rotation (vf4..vf6): the vsub/vadd pairs build
    // (1,0,0), (0, cA, sA), (0, -sA, cA) from the first sincos.
    u32 row[3][4] = {
        {0x3F800000, 0, 0, 0},
        {0, ee::add(0, cA), ee::add(0, sA), 0},
        {0, ee::sub(0, sA), ee::add(0, cA), 0},
    };
    const u32 nsB = ee::sub(0, sB), nsC = ee::sub(0, sC);
    for (u32 i = 0; i < 3; i++) {  // the (x,z) composition with Ry(B)
        const u32 x = row[i][0], z = row[i][2];
        row[i][0] = ee::madd(ee::mul(sB, z), cB, x);   // vmulaz.xz + vmaddx.xz
        row[i][2] = ee::madd(ee::mul(cB, z), nsB, x);
    }
    for (u32 i = 0; i < 3; i++) {  // the (x,y) composition with Rz(C)
        const u32 x = row[i][0], y = row[i][1];
        row[i][0] = ee::madd(ee::mul(cC, x), nsC, y);  // vmulax.xy + vmaddy.xy
        row[i][1] = ee::madd(ee::mul(sC, x), cC, y);
    }
    u32 tail[4];  // the lq reads the whole quad before the sq writes it back
    for (u32 k = 0; k < 4; k++) tail[k] = rd32(ram, trans + 4 * k);
    for (u32 i = 0; i < 3; i++)
        for (u32 k = 0; k < 4; k++) wr32(ram, out + 0x10 * i + 4 * k, row[i][k]);
    for (u32 k = 0; k < 4; k++) wr32(ram, out + 0x30 + 4 * k, tail[k]);
    wr32(ram, out + 0x3C, 0x3F800000);  // the lui/sw 1.0
}

void flow_record_all_players(std::span<u8> ram, u32 v) {
    flow_record_kind_for_players(ram, 2, v + 1);
}

void fighter_step_root_push(std::span<u8> ram, u32 f) {
    const s32 state = s32(rd32(ram, f + 0xE74));
    const u32 c = rd32(ram, f + 0xCC);
    const u32 step = s32(c) < 0 ? u32(0) - c : c;  // the bltzl + negu pair
    if (state == 1) {  // the beq at 0x253D58
        const s32 p = s32(rd32(ram, f + 0xE98));
        if (p > 0) {
            wr32(ram, f + 0xE98, u32(p) - step);
            wr32(ram, f + 0xE94, rd32(ram, f + 0xE94) - 1);
        } else if (p < 0) {  // the bgez at 0x253DC8
            wr32(ram, f + 0xE98, 0);
            wr32(ram, f + 0xE94, 0);
        }
        return;
    }
    if (state >= 2) {
        if (state >= 4)  // the beqz at 0x253D78, v0 = (state < 4) in the delay slot
            return;
        const s32 p = s32(rd32(ram, f + 0xE98));  // the lw in the b's delay slot
        const s32 t = s32(rd32(ram, f + 0xE90));
        if (p > t) {
            wr32(ram, f + 0xE98, u32(t));
            wr32(ram, f + 0xE94, rd32(ram, f + 0xE8C));
        } else if (p < t) {
            wr32(ram, f + 0xE98, u32(p) + step);
            wr32(ram, f + 0xE94, rd32(ram, f + 0xE94) + 1);
        }
        return;
    }
    if (state == 0) {  // the beql at 0x253D68, the sw zero to +0xE90 in its delay slot
        wr32(ram, f + 0xE90, 0);
        wr32(ram, f + 0xE94, 0);
        wr32(ram, f + 0xE98, 0);
        wr32(ram, f + 0xE8C, 0);
    }
    // state < 0: the jr at 0x253D70, nothing
}

u32 fighter_arm_root_push(std::span<u8> ram, u32 f) {
    const u32 t0 = rd32(ram, f + 0xC0);
    if (rd32(ram, f + 0xE78) == t0) {  // the bne at 0x25365C, a2 = t0 in its delay slot
        if (rd8(ram, f + 0x178) != 3)
            return 0;  // the jr at 0x253674, v0 = 0 in its delay slot
        if (rd8(ram, f + 0x25F) == 0)
            return rd8(ram, f + 0x26E);  // the beq at 0x253688 lands on the plain jr
    }
    const s32 a0 = s16(rd16(ram, f + 0x94));
    s32 a3 = s32(rd8(ram, t0 + 0x1C)) - a0;
    if (a3 < 0)
        a3 = 0;  // the movz at 0x2536A4: zero unless −1 < a3
    s32 a2 = 0;  // the daddu in the beqz's delay slot at 0x2536A8
    if (a3 != 0) {
        const s32 b = rd8(ram, t0 + 0x30);
        if (b == 0)
            a2 = s16(rd16(ram, f + 0x14C)) > -1 ? 4 : 0x10;  // the block at 0x2536E0
        else if (a0 < b - 1) {
            a2 = b - a0 - 1;
            if (a2 >= 0x11)
                a2 = 0x10;  // the slti/movz pair at 0x2536D4 caps at 0x10
        }
    }
    if (a3 < a2)
        a2 = a3;  // the slt/movn pair at 0x2536F4
    if (a2 >= 2) {  // the slti/bnez at 0x2536FC skips the stores when a2 < 2
        wr8(ram, f + 0x26E, 1);
        wr32(ram, f + 0xE74, 1);
        wr32(ram, f + 0xE70, u32(a2) << 12);
        wr32(ram, f + 0xE6C, u32(a2));
    }
    return rd8(ram, f + 0x26E);  // the lbu in the jr's delay slot
}

u32 flow_hud_kind(std::span<u8> ram, u32 rec, u32 port) {
    u32 kind = 0;
    if (flow_get_3578b4_if(ByteSpan(ram), port) != 0) {  // the jal 0x1E8930
        kind = 1;  // the addiu in the b's delay slot
    } else if (pad_active(ram, port) != 0) {  // the jal 0x197BF0, the bnel at 0x1EB368
        if (port != rd8(ram, rec + 0x29) ||  // the lbu in that delay slot, the bnel at 0x1EB384
            rd8(ram, rec + 0x27) != 1) {  // the bnel at 0x1EB394
            if (rd8(ram, rec + 0x2C) != 0 && rd8(ram, rec + 0x2E) == port) {
                const u32 f = rd32(ram, 0x2A9420 + 4 * port);
                kind = rd8(ram, f + 0x19D) != 0 ? 0 : 2;  // the addiu + movn
            }
        } else {
            kind = 4;  // the addiu in the b's delay slot at 0x1EB3A0
        }
    } else {
        kind = round_human_lost(ByteSpan(ram)) == 0 ? 3 : 1;  // the jal 0x1BB6C8, the movz
    }
    return (flow_submode(ByteSpan(ram)) ^ 0xF) != 0 ? kind : 2;  // the jal 0x197A28, movn
}

void flow_bernstein9_to(std::span<u8> ram, u32 dst, u32 x) {
    constexpr u32 k9 = 0x41100000, k36 = 0x42100000, k84 = 0x42A80000, k126 = 0x42FC0000;
    const u32 y = ee::sub(0x3F800000, x);  // f0 = 1 − x
    const u32 x2 = ee::mul(x, x), y2 = ee::mul(y, y);
    const u32 x3 = ee::mul(x, x2), y3 = ee::mul(y, y2);
    const u32 x4 = ee::mul(x, x3), y4 = ee::mul(y, y3);
    const u32 x5 = ee::mul(x, x4), y5 = ee::mul(y, y4);
    const u32 x6 = ee::mul(x, x5), y6 = ee::mul(y, y5);
    const u32 x7 = ee::mul(x, x6), y7 = ee::mul(y, y6);
    const u32 x8 = ee::mul(x, x7), y8 = ee::mul(y, y7);
    wr32(ram, dst + 0x00, ee::mul(y, y8));           // y⁹
    wr32(ram, dst + 0x04, ee::mul(ee::mul(y8, x), k9));
    wr32(ram, dst + 0x08, ee::mul(ee::mul(y7, x2), k36));
    wr32(ram, dst + 0x0C, ee::mul(ee::mul(y6, x3), k84));
    wr32(ram, dst + 0x10, ee::mul(ee::mul(y5, x4), k126));
    wr32(ram, dst + 0x14, ee::mul(ee::mul(y4, x5), k126));
    wr32(ram, dst + 0x18, ee::mul(ee::mul(y3, x6), k84));
    wr32(ram, dst + 0x1C, ee::mul(ee::mul(y2, x7), k36));
    wr32(ram, dst + 0x20, ee::mul(ee::mul(y, x8), k9));
    wr32(ram, dst + 0x24, ee::mul(x, x8));           // x⁹
}

u32 flow_curve_lookup(std::span<u8> ram, u32 a_arr, u32 b_arr, u32 n, u32 x) {
    if (ee::compare(x, rd32(ram, a_arr)) <= 0)
        return rd32(ram, b_arr);                       // x ≤ A[0]: B[0]
    if (ee::compare(rd32(ram, a_arr + 4u * n - 4), x) <= 0)
        return rd32(ram, b_arr + 4u * n - 4);          // x ≥ A[n−1]: B[n−1]
    u32 lo = 0, hi = n - 1;
    if (hi != 1) {                                     // n = 2 goes straight to the interpolation
        for (;;) {
            const u32 s = lo + hi;
            const u32 mid = u32(s32(s + (s >> 31)) >> 1);
            const u32 am = rd32(ram, a_arr + 4u * mid);
            if (ee::compare(x, am) < 0)
                hi = mid;
            else if (ee::compare(am, x) < 0)
                lo = mid;
            else
                return rd32(ram, b_arr + 4u * mid);   // an exact knot
            if (lo + 1 == hi)
                break;
        }
    }
    const u32 a0 = rd32(ram, a_arr + 4u * lo), a1 = rd32(ram, a_arr + 4u * lo + 4);
    const u32 b0 = rd32(ram, b_arr + 4u * lo), b1 = rd32(ram, b_arr + 4u * lo + 4);
    return ee::add(ee::mul(ee::div(ee::sub(x, a0), ee::sub(a1, a0)), ee::sub(b1, b0)), b0);
}

s32 sext16(u32 v) { return s32(s16(v & 0xFFFF)); }

u32 flow_get_3580a0(ByteSpan ram) { return rd32(ram, 0x3580A0); }

u32 flow_paused(ByteSpan ram) {
    return (rd32(ram, 0x3580AC) != 0 || rd32(ram, 0x3580A0) != 0) ? 1u : 0u;
}

u32 flow_get_3580a8(ByteSpan ram) { return rd32(ram, 0x3580A8); }

void flow_set_pause2(std::span<u8> ram, u32 v) { wr32(ram, 0x3580AC, v); }

u32 flow_get_3580e0(ByteSpan ram) { return rd32(ram, 0x3580E0); }

u32 flow_get_3580b0(ByteSpan ram) { return rd32(ram, 0x3580B0); }

void flow_set_3580b0(std::span<u8> ram, u32 v) { wr32(ram, 0x3580B0, v); }

void flow_set_2ae618(std::span<u8> ram, u32 v) { wr32(ram, 0x2AE618, v); }

u32 flow_get_2ae618(ByteSpan ram) { return rd32(ram, 0x2AE618); }

void flow_set_2ae61c(std::span<u8> ram, u32 v) { wr32(ram, 0x2AE61C, v); }

u32 flow_get_2ae61c(ByteSpan ram) { return rd32(ram, 0x2AE61C); }

u32 flow_get_2af1f8(ByteSpan ram) { return rd32(ram, 0x2AF1F8); }

u32 flow_get_2af248(ByteSpan ram) { return rd32(ram, 0x2AF248); }

u32 flow_get_2af218(ByteSpan ram) { return rd32(ram, 0x2AF218); }

u32 flow_get_2af5ac(ByteSpan ram) { return rd32(ram, 0x2AF5AC); }

u32 flow_get_2af5b0(ByteSpan ram) { return rd32(ram, 0x2AF5B0); }

u32 flow_get_2af140(ByteSpan ram) { return rd32(ram, 0x2AF140); }

u32 flow_counter_gate(ByteSpan ram, u32 defender) {
    if (rd32(ram, 0x2A8BF8) != 7)
        return 0;
    if (flow_get_2ae618(ram) != 0) // the jal 0x1AA0E0
        return 0;
    if (flow_get_2af140(ram) != 0) // the jal 0x1AD4B0
        return 0;
    const u32 v = rd32(ram, 0x2AF1F8);
    if (v != 0 && v != 2)
        return 0;
    if (rd32(ram, 0x2AF214) == 0)
        return 0;
    if (rd16(ram, defender + 0x88) != 0)
        return 0;
    return rd32(ram, 0x2AF254) == 0 ? 1 : 0;
}

u32 flow_classify_hit_slot(std::span<u8> ram, u32 def, u32 att, u32 slot) {
    if (rd16(ram, att + 0x152) == 0) {  // the attacker is not attacking
        wr8(ram, slot + 0x2F, 1);
        return 1;
    }
    if ((rd16(ram, def + 0x156) & rd16(ram, att + 0x154)) != 0 &&
        rd16(ram, def + 0x82) < 0x4000) {  // guarded, attacker in front
        wr8(ram, slot + 0x29, 1);
        const u32 g = flow_get_357d6c(ram);
        if (g != 0) {  // the bnel's delay slot is the sb, so v0 keeps the gate's value
            wr8(ram, slot + 0x2A, 1);
            return g;
        }
        const u32 w = rd32(ram, att + 0x2C8);  // the lwu the beqz tested survives into v0
        if (w != 0) wr8(ram, slot + 0x2A, 1);
        return w;
    }
    wr8(ram, slot + 0x2B, 1);  // clean hit
    bool counter = false;
    if (rd16(ram, def + 0x152) != 0 &&
        s16(rd16(ram, def + 0x94)) < s32(rd8(ram, rd32(ram, def + 0xC0) + 0x30)))
        counter = true;  // the defender is inside its attack's startup
    if (s16(rd16(ram, def + 0x2C8)) != 0) counter = true;
    if (rd32(ram, att + 0x2C8) != 0) counter = true;
    if (rd32(ram, def + 0x6BC) == 0) counter = true;
    if (flow_counter_gate(ram, def) != 0) counter = true;  // runs on every clean path
    if (counter) wr8(ram, slot + 0x2C, 1);
    if (rd8(ram, def + 0x261) != 0 || (rd32(ram, def + 0xC8) & 0x400) != 0)
        wr8(ram, slot + 0x2E, 1);
    return 1;
}

u32 fighter_pick_better_hit_slot(std::span<u8> ram, u32 f) {
    u32 best = f + 0x544;
    const u32 other = f + 0x574;
    if (rd8(ram, other + 0x28) != 0) {  // a free second slot skips the score and keeps the first
        const u32 offs[] = {0x2F, 0x29, 0x2A, 0x2D, 0x2B, 0x2C, 0x2E};  // weights 1..7, in that order
        u32 sa = 0, sb = 0;
        for (u32 i = 0; i < 7; i++) {
            if (rd8(ram, best + offs[i]) != 0) sa += i + 1;
            if (rd8(ram, other + offs[i]) != 0) sb += i + 1;
        }
        if (sa < sb || (sa == sb && s16(rd16(ram, best + 0x26)) < s16(rd16(ram, other + 0x26))))
            best = other;
    }
    return best;
}

u32 flow_wall_gate_2ae618_2af140(ByteSpan ram) {
    if (flow_get_2ae618(ram) != 0 && flow_get_2ae61c(ram) == 0) return 1;
    return flow_get_2af140(ram) != 0 ? 1u : 0u;
}

void flow_set_2c7a24(std::span<u8> ram, u32 v) { wr32(ram, 0x2C7A24, v); }

void move_end_vectors_apply(std::span<u8> ram, u32 id, u32 table1, u32 table2) {
    // The original copies 12 bytes with ld+lw / sd+sw (0x1D5000 and 0x207A70), every address aligned.
    const auto copy12 = [&](u32 dst, u32 src) {
        wr64(ram, dst, rd64(ram, src));
        wr32(ram, dst + 8, rd32(ram, src + 8));
    };
    copy12(0x1B21850 + 16 * id, table2);
    wr32(ram, 0x357970 + 4 * id, 1);
    for (u32 i = 0; i < 3; ++i) {
        wr32(ram, 0x1B21870 + 12 * id + 4 * i, 1);
        copy12(0x1B21890 + 0x30 * id + 16 * i, table1 + 16 * i);
    }
}

void flow_phase7_end_pose(std::span<u8> ram) {
    u32 a = rd32(ram, kPlayers), b = rd32(ram, kPlayers + 4);
    if (rd8(ram, a + 0x19D) != 0) {
        const u32 t = a;
        a = b;
        b = t;
    }
    if (flow_wall_gate_2ae618_2af140(ram) != 0) {
        flow_set_2c7a24(ram, rd16(ram, b + 0x3E) & 1);
        wr16(ram, b + 0x42, 9);  // the original writes +0x42 first, then +0x40 in the branch delay slot
        wr16(ram, b + 0x40, 9);
    } else {
        const u32 id = rd16(ram, b + 0x3E);
        wr16(ram, b + 0x40, rd16(ram, 0x2AEF78 + 0x63C + 2 * id));
        wr16(ram, b + 0x42, rd16(ram, 0x2AEF78 + 0x640 + 2 * id));
    }
    if (rd32(ram, 0x2AF210) == 0) return;
    for (u32 f : {a, b}) {
        // The +0x278 = 0 branch jumps into the second table pair, so only +0x278 ≠ 0 with +0x27B = 0
        // takes the first pair (frame_spine.md §4.2 step 3).
        if (rd8(ram, f + 0x278) != 0 && rd8(ram, f + 0x27B) == 0)
            move_end_vectors_apply(ram, rd16(ram, f + 0x3E), 0x30A450, 0x30A410);
        else
            move_end_vectors_apply(ram, rd16(ram, f + 0x3E), 0x30A420, 0x30A400);
        wr8(ram, f + 0x27B, 0);
    }
}

u32 flow_find_30c950(ByteSpan ram, u32 sel, u32 key) {
    for (u32 i = 0; i < 20; ++i) {
        const u32 rec = 0x30C950 + 12 * i;
        if (rd32(ram, rec) == key) return rd32(ram, rec + (sel != 0 ? 4u : 8u));
    }
    return 0;
}

void flow_set_look_ahead(std::span<u8> ram, u32 flag, u32 entry) {
    wr32(ram, 0x3560CC, flag);
    wr32(ram, 0x3560D0, entry);
}

u32 flow_state_sync(std::span<u8> ram) {
    const u32 v = rd32(ram, 0x357834);
    wr32(ram, 0x357830, v);
    return v;
}

void flow_set_pending_state(std::span<u8> ram, u32 s) { wr32(ram, 0x357834, s); }

u32 flow_result_flags(ByteSpan ram) { return rd32(ram, 0x357838) & 0x1E; }

u32 flow_result_flag_bit(ByteSpan ram, u32 p) {
    // The jump table at 0x30B970 picks one of six blocks, each `andi`s one bit of 0x357838.
    static constexpr u32 kBits[6] = {1, 2, 0x20, 4, 8, 0x10};
    return p < 6 ? rd32(ram, 0x357838) & kBits[p] : 0;
}

u32 options_block_ptr() { return 0x36C2B8; }

u32 flow_get_36c2f1(ByteSpan ram) { return rd8(ram, 0x36C2F1); }

u32 ext_block_ptr() { return 0x39B400; }

u32 staging_buffer_ptr(u32 side) { return 0x71E300 + 0x21980 * side; }

u32 moveset_decompress(std::span<u8> ram, u32 side, u32 h) {
    const u32 src = staging_buffer_ptr(side);     // the jal 0x205FA0 (s0 = h in its delay slot)
    return namco_lz_decompress_ram(ram, src, h);  // the jal 0x197CC8, a0 = v0, a1 = h
}

void copy_float3(std::span<u8> ram, u32 dst, u32 src) {
    for (u32 k = 0; k < 3; k++)
        wr32(ram, dst + 4 * k, rd32(ram, src + 4 * k));
}

u32 block_5cb000_ptr() { return 0x5CB000; }

u32 block_5cd940_ptr() { return 0x5CD940; }

u32 block_645240_ptr() { return 0x645240; }

u32 block_1b21640_ptr() { return 0x1B21640; }

void circle_list_link(std::span<u8> ram, u32 entry, u32 object) {
    wr32(ram, entry, object);
    wr32(ram, object + 0x54, entry);
}

u32 move_2f_in_1_to_3(u32 x) { return (x - 1) < 3 ? 1u : 0u; }

u32 flow_get_1b33ae0(ByteSpan ram) { return rd32(ram, 0x1B33AE0); }

u32 block_1b349d0_ptr() { return 0x1B349D0; }

u32 block_1b348d0_ptr() { return 0x1B348D0; }

u32 block_1b348e0_ptr() { return 0x1B348E0; }

u32 scene_ptr() { return 0x1B3D710; }

void flow_set_1cc9254(std::span<u8> ram, u32 v) { wr32(ram, 0x1CC9254, v); }

void flow_set_1cc9248(std::span<u8> ram, u32 v) { wr32(ram, 0x1CC9248, v); }

u32 collision_off_addr() { return 0x356C08; }

u32 collision_off(ByteSpan ram) { return rd32(ram, 0x356C08) != 0 ? 1u : 0u; }

u32 flow_set_356c0c_1(std::span<u8> ram) { wr32(ram, 0x356C0C, 1); return 1; }

u32 flow_addr_356c18() { return 0x356C18; }

void flow_clear_3579a8_pair_set_flags(std::span<u8> ram) {
    wr32(ram, 0x3579A8, 0);
    wr32(ram, 0x3579AC, 0);
    flow_set_1cc9248(ram, 1);
    flow_set_356c08(ram, 0);
    wr32(ram, flow_addr_356c18(), 1);
}

void flow_set_f_1cc969c(std::span<u8> ram, u32 bits) { wr32(ram, 0x1CC969C, bits); }

u32 flow_addr_1cc969c() { return 0x1CC969C; }

void flow_set_f_1cc96a0(std::span<u8> ram, u32 bits) { wr32(ram, 0x1CC96A0, bits); }

u32 flow_addr_1cc96a0() { return 0x1CC96A0; }

void flow_set_1cc9620(std::span<u8> ram, u32 v) { wr32(ram, 0x1CC9620, v); }

u32 flow_get_1cc9620(ByteSpan ram) { return rd32(ram, 0x1CC9620); }

void flow_clear_1cc98fc(std::span<u8> ram) { wr32(ram, 0x1CC98FC, 0); }

void flow_clear_1cc9900(std::span<u8> ram) { wr32(ram, 0x1CC9900, 0); }

u32 flow_get_1cc98fc(ByteSpan ram) { return rd32(ram, 0x1CC98FC); }

u32 flow_get_1cc9900(ByteSpan ram) { return rd32(ram, 0x1CC9900); }

u32 flow_get_f_1cc98e0(ByteSpan ram) { return rd32(ram, 0x1CC98E0); }

void flow_set_f_2cc7ac(std::span<u8> ram, u32 bits) { wr32(ram, 0x2CC7AC, bits); }

u32 text_builder_reset(std::span<u8> ram, u32 b) {
    wr32(ram, b + 0x10, b + 0x14);
    return b + 0x14;
}

u32 text_builder_flush(std::span<u8> ram, u32 b) {
    const u32 s = b + 0x14;  // the string buffer start
    if (rd32(ram, b + 0x10) == s) return s;  // empty run: the beq leaves v0 = s
    ram[rd32(ram, b + 0x10)] = 0;            // terminate the string at the cursor
    text_record_build(ram, 0x1CD07A0, rd16(ram, b), rd16(ram, b + 2), rd16(ram, b + 4),
                      rd8(ram, b + 6), rd8(ram, b + 7), rd8(ram, b + 8), s);  // the jal 0x22C3D0
    const u32 x = rd16(ram, b) + text_run_width(ram, rd8(ram, b + 6), s);  // the jal 0x22C2B0
    wr16(ram, b, u16(x));  // the sh delay slot of the reset call
    return text_builder_reset(ram, b);  // the jal 0x22B6C0
}

u32 text_builder_flush_set_7(std::span<u8> ram, u32 b, u32 v) {
    const u32 r = text_builder_flush(ram, b);  // the jal 0x22B6D0
    ram[b + 7] = u8(v);
    return r;
}

u32 text_builder_flush_set_font(std::span<u8> ram, u32 b, u32 font) {
    text_builder_flush(ram, b);  // the jal 0x22B6D0
    ram[b + 6] = u8(font);       // the delay slot of that call
    const u32 desc = text_font_desc_addr(font);  // the jal 0x22C210
    ram[b + 9] = u8(rd8(ram, desc + 4) >> 1);
    ram[b + 0xA] = rd8(ram, desc + 5);
    return desc;
}

u32 text_builder_flush_set_4(std::span<u8> ram, u32 b, u32 v) {
    const u32 r = text_builder_flush(ram, b);  // the jal 0x22B6D0
    wr16(ram, b + 4, u16(v));
    return r;
}

u32 text_builder_flush_set_x(std::span<u8> ram, u32 b, u32 v) {
    const u32 r = text_builder_flush(ram, b);  // the jal 0x22B6D0
    wr16(ram, b + 0xC, u16(v));
    wr16(ram, b, u16(v));
    return r;
}

u32 text_builder_flush_set_y(std::span<u8> ram, u32 b, u32 v) {
    const u32 r = text_builder_flush(ram, b);  // the jal 0x22B6D0
    wr16(ram, b + 0xE, u16(v));
    wr16(ram, b + 2, u16(v));
    return r;
}

u32 text_builder_flush_set_8(std::span<u8> ram, u32 b, u32 v) {
    const u32 r = text_builder_flush(ram, b);  // the jal 0x22B6D0
    ram[b + 8] = u8(v);
    return r;
}

u32 text_queue_rewind(std::span<u8> ram, u32 q) {
    wr32(ram, q, q + 8);
    return q + 8;
}

u32 text_queue_terminate(std::span<u8> ram, u32 wp) {
    const u32 p = rd32(ram, wp);
    wr16(ram, p, 0);
    return p;
}

u32 flow_set_357278_1(std::span<u8> ram) { wr32(ram, 0x357278, 1); return 1; }

void flow_set_357330_pair(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, 0x357330, a);
    wr32(ram, 0x357334, b);
}

void flow_view_build_357330(std::span<u8> ram) {
    const u32 base = rd32(ram, 0x357330), n = rd32(ram, 0x357334);
    wr32(ram, 0x1CDE5A0, base); // the store order of the original: +0, +8, +4, +0xC
    wr32(ram, 0x1CDE5A8, 0xC0);
    wr32(ram, 0x1CDE5A4, n);
    wr32(ram, 0x1CDE5AC, 0);
    if (s32(n) > 0)
        for (u32 i = 0; i < n; i++)
            wr32(ram, 0x1CDE5B0 + 4 * i, base + 0xC0 * i);
    wr32(ram, 0x1CDF670, 0x1CDF5B0);
    wr32(ram, 0x1CDF63C, 0);
    if (s32(n) > 0)
        for (u32 i = 0; i < n; i++)
            wr8(ram, base + 0xC0 * i + 0xA6, 0);
}

void rec40_init_from_355a30(std::span<u8> ram, u32 rec, u32 key) {
    u32 f[9]; // the original reads the whole block before any store
    for (u32 i = 0; i < 9; i++)
        f[i] = rd32(ram, 0x355A30 + 4 * i);
    wr32(ram, rec + 0x20, key);
    wr32(ram, rec + 0x38, 0x41200000u); // 10.0f
    wr16(ram, rec + 0x2C, 0x14);
    wr16(ram, rec + 0x2E, 0x1E);
    wr16(ram, rec + 0x30, 5);
    wr16(ram, rec + 0x32, 0x50);
    wr16(ram, rec + 0x34, 0xA);
    wr16(ram, rec + 0x36, 1);
    wr16(ram, rec + 0x3C, 0x32);
    wr32(ram, rec + 0x24, f[0]); // f9
    for (u32 i = 0; i < 8; i++)
        wr32(ram, rec + 4 * i, f[1 + i]); // f8 .. f1
    wr16(ram, rec + 0x28, 0x32);
    wr16(ram, rec + 0x2A, 0x32);
}

u32 rec40_array_claim(std::span<u8> ram, u32 arr, u32 key) {
    const s32 n = s32(rd32(ram, arr));
    u32 s0 = arr + 4;
    for (s32 v1 = n; v1 > 0; v1--) { // the scan of the count records
        if (rd32(ram, s0 + 0x20) == key)
            return s0; // found: the count stays as it was
        s0 += 0x40;    // the bgtz delay slot — also runs on the last, failing check
    }
    rec40_init_from_355a30(ram, s0, key); // the jal 0x245100
    wr32(ram, arr, u32(n + 1));
    return s0;
}

void flow_clear_357338_pair(std::span<u8> ram) {
    wr32(ram, 0x357338, 0);
    wr32(ram, 0x35733C, 0);
}

u32 flow_set_357434_1(std::span<u8> ram) { wr32(ram, 0x357434, 1); return 1; }

void flow_clear_357460_pair(std::span<u8> ram) {
    wr32(ram, 0x357460, 0);
    wr32(ram, 0x357464, 0);
}

void table_357bf8_sample(std::span<u8> ram, u32 id, u32 out, u32 fighter, u32 fbits) {
    const s32 n = s32(rd32(ram, 0x357464));
    u32 s0 = rd32(ram, 0x357BF8);
    bool found = false;
    for (u32 v1 = 0; n > 0;) {  // the blez at 0x259CB4 skips the scan entirely
        if (id == rd32(ram, s0)) {
            found = true;
            break;
        }
        v1 += 1;      // the addiu in the bne delay slot
        s0 += 8;      // the addiu in the loop bnez delay slot
        if (!(s32(v1) < n))
            break;
    }
    if (!found) {
        keyframe_sample(ram, id, out, fighter, fbits);  // the jal 0x1847D0
        return;
    }
    const u32 arr = rd32(ram, s0 + 4);
    const s32 count = s32(rd32(ram, arr));
    s32 idx = ee::to_int(fbits);  // cvt.w.s
    if (!(idx < count))
        idx = count - 1;  // the movz (move-if-zero on the slt)
    const u32 rec = (arr + 4 + u32(idx) * 0x170u) & ~15u;
    first_pose(ram, hook_call_f, id, arr + 4, u32(idx));
    const auto copy_rec = [&] {
        for (u32 q = 0; q < 2; q++)
            vec::store(ram, (out + 0x10 * q) & ~15u, vec::load(ByteSpan(ram), rec + 0x10 * q));
    };
    const u32 mode = rd32(ram, 0x2DFBBC);
    if (mode != 0x2DFC44u && mode != 0x2DFC84u) {
        copy_rec();
        return;
    }
    const u32 frac = sdk::modff(fbits).first;  // the jal 0x297A90, a0 = sp
    if (ee::compare(frac, rd32(ram, 0x355DC8)) < 0) {
        copy_rec();  // the bc1t target
        return;
    }
    if (idx < count - 1) {
        first_pose(ram, hook_call_f, id, arr + 4, u32(idx) + 1);
        vec::lerp4_to(ram, out, (rec + 0x170) & ~15u, rec, frac);
        vec::lerp4_to(ram, out + 0x10, (rec + 0x180) & ~15u, (rec + 0x10) & ~15u, frac);
        return;
    }
    copy_rec();
}

void flow_set_f_2dd7c4(std::span<u8> ram, u32 bits) { wr32(ram, 0x2DD7C4, bits); }

void block_2dcdd0_find4(std::span<u8> ram, u32 list) {
    wr32(ram, 0x2DD6F4, list);
    wr32(ram, 0x2DD6F8, 1);
    for (u32 i = 0; i < 4; i++) {
        const u32 o = rd32(ram, 0x2DD6F4); // the original reloads it each iteration
        const u32 v = obj_find_by_54(ByteSpan(ram), o, rd32(ram, 0x32A9A0 + 4 * i));
        wr32(ram, 0x2DD6FC + 4 * i, v); // the bnez delay slot: always stored
        if (v == 0)
            wr32(ram, 0x2DD6F8, 0);
    }
    flow_set_f_2dd7c4(ram, 0); // f12 = 0.0f
}

void block_2dcdd0_find1_demo(std::span<u8> ram, u32 list) {
    if (!demo_active(ByteSpan(ram))) // the jal 0x25C028
        return;
    wr32(ram, 0x2DD75C, list);
    wr32(ram, 0x2DD760, 1);
    const u32 v = obj_find_by_54(ByteSpan(ram), rd32(ram, 0x2DD75C), rd32(ram, 0x3574F0));
    wr32(ram, 0x2DD764, v); // the bnez delay slot: always stored
    if (v == 0)
        wr32(ram, 0x2DD760, 0);
    flow_set_f_2dd7c4(ram, 0); // f12 = 0.0f
}

u32 flow_addr_357598() { return 0x357598; }

u32 flow_addr_3575a4() { return 0x3575A4; }

u32 byte_at_plus8(ByteSpan ram, u32 base, u32 off) { return rd8(ram, base + off + 8); }

void flow_clear_2e0750(std::span<u8> ram) { wr32(ram, 0x2E0750, 0); }

u32 flow_get_2e0750(ByteSpan ram) { return rd32(ram, 0x2E0750); }

u32 block_1e375e0_ptr() { return 0x1E375E0; }

u32 scene_node_mark(std::span<u8> ram, u32 node, u32 v) {
    wr8(ram, node + 1, u8(v));
    wr8(ram, node, 1);
    return 1;
}

u32 scene_mark_via_1bc(std::span<u8> ram, u32 o, u32 v) {
    const u32 node = rd32(ram, phys(o) + 0x1BC);
    if (node == 0)
        return 0;
    // The jal's delay slot (0x193AA8) loads a0 = *(node + 0x1C): the mark lands at the
    // *pointer* stored there, not at the slot itself.
    return scene_node_mark(ram, rd32(ram, phys(node) + 0x1C), v);
}

u32 ai_scan_1400_test(ByteSpan ram, u32 entry) {
    return rd32(ram, rd32(ram, entry + 8) + 0xC) & 0x1400;
}

u32 ai_scan_10f_test(ByteSpan ram, u32 entry) {
    const u32 w = rd32(ram, rd32(ram, entry + 4) + 8);
    return (w & 0xFFFF) == 0x10F || (w & 0x10000) ? 1u : 0u;
}

u32 block_2c7a34_ptr() { return 0x2C7A34; }

u32 block_2c7a40_ptr() { return 0x2C7A40; }

u32 flow_test_3579e0(ByteSpan ram, u32 mask) { return (rd32(ram, 0x3579E0) & mask) != 0 ? 1 : 0; }

u32 flow_test_3579e4(ByteSpan ram, u32 mask) { return (rd32(ram, 0x3579E4) & mask) != 0 ? 1 : 0; }

u32 flow_test_1d83e28(ByteSpan ram) { return rd32(ram, 0x1D83E28) != 0 ? 1u : 0u; }

void flow_clear_3579f0_pair(std::span<u8> ram) {
    wr32(ram, 0x3579F0, 0);
    wr32(ram, 0x3579F4, 0);
}

void flow_sound_request(std::span<u8> ram, u32 i) {
    const u32 id = rd32(ram, 0x2C9EC8 + 4 * i);
    wr32(ram, 0x3579F4, 0);
    wr32(ram, 0x3579F0, id);  // the store rides the jal delay slot
    flow_record_all_players(ram, i);
}

void flow_reset_block_2186e8(std::span<u8> ram, u32 p) {
    for (u32 off = 0x00; off <= 0x3C; off += 4)  // the sw $zero run, all 16 words
        wr32(ram, p + off, 0);
    for (const u32 off : {0x40u, 0x60u, 0x70u, 0x90u, 0xA0u, 0xC0u})  // the six sq
        for (u32 k = 0; k < 16; k += 4)
            wr32(ram, p + off + k, 0);
    for (const u32 off : {0x50u, 0x54u, 0x58u, 0x80u, 0x84u, 0x88u, 0xB0u, 0xB4u, 0xB8u, 0xD0u,
                          0xD4u})
        wr32(ram, p + off, 0);
    wr32(ram, p + 0x5C, 0xFFFFFB2E);  // addiu -0x4D2
    wr32(ram, p + 0xD8, 1);
}

void flow_reset_block_group(std::span<u8> ram, u32 p) {
    for (const u32 off : {0xB0u, 0x190u, 0x270u})  // the addiu in each jal delay slot sets a0
        flow_reset_block_2186e8(ram, p + off);    // before the callee: the base is not reset
    wr32(ram, p + 0x8, 0);
    wr32(ram, p + 0xC, 0x3C);
}

void flow_advance_3579f0_pair(std::span<u8> ram) {
    for (u32 slot = 0; slot < 2; slot++) {  // t0 counts 0, 1 (bne against 2)
        const u32 cp = 0x3579F0 + 4 * slot;
        const u32 p = rd32(ram, cp);
        if (p == 0) continue;
        const u32 x = u32(s32(s8(rd8(ram, p))));  // the original's lb
        wr32(ram, 0x1CC9694 + 4 * slot, x << 6);  // sll 6 on the sign-extended byte
        const u32 rec = rd32(ram, 0x2DFBBC);      // the round object's state record, re-read
        if (rd32(ram, rec + 0x20) == 0) continue;
        wr32(ram, cp, p + 1);
        if (s8(rd8(ram, p + 1)) == -128) wr32(ram, cp, 0);  // the beql's delay clears the cursor
    }
}

u32 flow_set_1cc98fc_1(std::span<u8> ram) { wr32(ram, 0x1CC98FC, 1); return 1; }

u32 flow_set_1cc9900_5(std::span<u8> ram) { wr32(ram, 0x1CC9900, 5); return 5; }

u32 text_record_str_addr(std::span<u8> ram, u32 rec) {
    wr32(ram, 0x357A54, rec + 0xB);
    return rec;
}

u32 text_record_str_copy(std::span<u8> ram, u32 src) {
    const u32 end = text_copy_sjis(ram, rd32(ram, 0x357A54), src);
    wr32(ram, 0x357A54, end);
    return end;
}

u32 text_record_build(std::span<u8> ram, u32 fp, u32 w2, u32 w4, u32 w6, u32 b8, u32 b9,
                      u32 bA, u32 str) {
    const u32 p = rd32(ram, fp);
    text_record_str_addr(ram, p);  // the jal 0x22C370: the string cursor is p + 0xB
    wr16(ram, p + 2, u16(w2));
    wr16(ram, p + 4, u16(w4));
    wr16(ram, p + 6, u16(w6));
    wr8(ram, p + 8, u8(b8));
    wr8(ram, p + 9, u8(b9));
    wr8(ram, p + 0xA, u8(bA));  // the jal 0x22C3A8 delay slot
    text_record_str_copy(ram, str);  // the jal 0x22C3A8
    const u32 v = flow_357a54_diff_sh1(ram, p);  // the jal 0x22C380
    wr32(ram, fp, v);
    return v;
}

u32 text_builder_put_byte(std::span<u8> ram, u32 b, u32 byte) {
    const u32 cur = rd32(ram, b + 0x10);
    wr8(ram, cur, u8(byte));
    wr32(ram, b + 0x10, cur + 1);
    return cur + 1;
}

u32 text_font_desc_addr(u32 font) { return 0x31F1D8 + 8 * font; }

u32 text_lead_table_byte(ByteSpan ram, u32 b) {
    if ((b & 0x80) == 0) return 0;
    return rd8(ram, 0x30F9D0 + (b & 0x7F));
}

s32 text_byte_len(ByteSpan ram, u32 p) {
    u32 b = rd8(ram, p);
    if (b == 0)
        return 0;
    s32 n = 0;
    bool trail = text_lead_table_byte(ram, b) != 0; // the first byte's test call
    for (;;) {
        p++; n++;
        b = rd8(ram, p);
        if (trail) { trail = false; continue; } // a trail byte skips the test — and a 0 there
        if (b == 0) return n;
        trail = text_lead_table_byte(ram, b) != 0;
    }
}

u32 text_copy_lead_run(std::span<u8> ram, u32 dst, u32 src) {
    u32 cls = u32(byte_class_31faa0(ByteSpan(ram), src)) & 0xFF; // the entry checks first
    for (;;) {
        if (cls != 0) {
            wr8(ram, dst, 0);
            return cls == 1 ? src + 1 : src;
        }
        const u32 b = rd8(ram, src);
        const bool lead = text_lead_table_byte(ByteSpan(ram), b) != 0;
        wr8(ram, dst++, u8(b));
        src++;
        if (lead) { // the trail byte rides along, untested
            wr8(ram, dst++, rd8(ram, src));
            src++;
        }
        cls = u32(byte_class_31faa0(ByteSpan(ram), src)) & 0xFF;
    }
}

u32 text_copy_sjis(std::span<u8> ram, u32 dst, u32 src) {
    u32 d = dst, s = src;
    u8 b = ram[s++];
    if (b) {
        for (;;) {
            const bool lead = text_lead_table_byte(ByteSpan(ram), b) != 0;
            ram[d++] = b;
            b = ram[s++];
            if (lead) { // the trail byte rides along, untested — even a 0
                ram[d++] = b;
                b = ram[s++];
            }
            if (b == 0)
                break;
        }
    }
    ram[d] = 0;
    return d;
}

u32 obj_size_blocks64(u32 size, u32 type) {
    u32 v = (size + 0x3F) >> 6;
    if ((type - 0x13u) < 2) v = (v + 1) & ~1u;
    return v;
}

u64 obj_pack_blocks(std::span<u8> ram, u32 hdr, u32 a1, u32 a2, u32 a3, u32 t0) {
    const u32 kind = rd8(ram, hdr + 0x11);
    if (kind < 2) return 0;  // the sltiu guard
    // The original first calls ceil_log2_u32(size) and discards the answer.
    u32 size = rd16(ram, hdr + 0x14);
    s32 n = s32(kind) - s32(2 * t0 + t0 + 1);  // the sll / addu / addiu triple
    if (n >= 4) n = 3;  // the movz clamp
    const u32 block = rd8(ram, 0x356878 + (rd8(ram, hdr + 0x13) & 7));
    u64 packed = u64(a1) | (u64(a2) << 20) | (u64(a3) << 40);  // the dsll32 sa adds 32
    for (s32 i = 0; i < n; i++) {  // the blez skips the loop when n <= 0
        packed |= u64(obj_size_blocks64(size, block)) << ((20u * u32(i) + 14) & 63);
        size >>= 1;  // the srl after the jal: the next call sees the halved size
    }
    return packed;
}

u32 obj_swizzle_tail_offset(u32 fmt, u32 a1, u32 a2) {
    u32 x, y;  // the per-format rounding pass (0x1EF028 / 3C / 50 / 64)
    switch (fmt) {
        case 2: case 10: x = (a2 + 7) >> 3;  y = (a1 + 15) >> 4; break;
        case 19:         x = (a1 + 15) >> 4; y = (a2 + 15) >> 4; break;
        case 20:         x = (a2 + 15) >> 4; y = (a1 + 31) >> 5; break;
        default:         x = (a1 + 7) >> 3;  y = (a2 + 7) >> 3; break;  // the table default
    }
    const u32 t4 = (x + 7) >> 3, t3 = (y + 3) >> 2, a3 = 8u - x, t0 = 4u - y;
    u32 v;
    if (fmt == 10) {
        u32 m = a3 & 7;
        if (!(1u < m - 2u)) m = 4;  // the sltu + movz: a2 − 2 ≤ 1 unsigned becomes 4
        v = ((t0 & 2) << 3) + (m & 1) + ((m & 2) << 2) + (m & 4) + ((t0 & 1) << 1);
    } else {
        v = ((a3 & 2) << 1) + ((t0 & 2) << 2) + ((a3 & 4) << 2) + (a3 & 1) + ((t0 & 1) << 1);
    }
    return ((t4 * t3) << 5) - v;  // the jr delay slot subu
}

u32 flow_set_1cd58c3_1(std::span<u8> ram) { wr8(ram, 0x1CD58C3, 1); return 1; }

void flow_bump_36ee5c(std::span<u8> ram, u32 i, u32 j,
                      u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 p = 0x36EE5Cu + j * 4u + i * 0x10u;
    const u32 v = rd32(ram, p);
    if (v <= 0xFFFFFFFEu) wr32(ram, p, v + 1);
    const u32 args[1] = {p};  // a0 still holds p at the jal
    call(ram, 0x231AE8, args, 1);
}

void flow_bump_36ee5c_mod19(std::span<u8> ram, u32 s,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    flow_bump_36ee5c(ram, u32(s32(s) % 19), 0, call);  // the div is signed: negative s → row < 0
}

void flow_round_end_entry0(std::span<u8> ram, u32 g,
                           u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 file = flow_player_file(ByteSpan(ram), rd8(ram, g + 0x29));  // the jal 0x1E5070
    const s32 id = file_char_id(ByteSpan(ram), file);  // the jal 0x1E2FA0
    switch (rd8(ram, g + 0x27)) {
        case 1: {
            if (rd8(ram, g + 0x2D) != rd8(ram, g + 0x29)) {  // the player lost
                flow_bump_36ee5c_mod19(ram, u32(id), call);  // the jal 0x1EAB28
                wr32(ram, g + 0x3C, rd32(ram, g + 0x38));
                pad_active_set(ram, rd8(ram, g + 0x2E), 0);  // the jal 0x197BD8
                flow_set_submode(ram, 0x12);  // the jal 0x197A18, delay slot a0 = 0x12
                return;
            }
            wr32(ram, g + 0x40, rd32(ram, g + 0x40) + rd32(ram, g + 0x38));
            const u32 round = rd32(ram, g + 0x30) + 1;
            wr32(ram, g + 0x3C, 0);
            wr32(ram, g + 0x38, 0);
            wr32(ram, g + 0x30, round);  // the bnez delay slot runs either way
            if (round < rd8(ram, g + 0x24)) {
                flow_set_submode(ram, 1);
                return;
            }
            options_unlock_char(ram, file);  // the jal 0x1EC1A0
            flow_bump_36ee5c_mod19(ram, u32(id), call);  // the jal 0x1EAB28
            pad_active_set(ram, rd8(ram, g + 0x2D), 0);  // the jal 0x197BD8
            global_357D58_set(ram, 0);  // the jal 0x197A68
            flow_request_mode_sub(ram, 9, 0);  // the jal 0x197888
            return;
        }
        case 2:
            flow_set_submode(ram, 1);
            return;
        default:
            flow_set_submode(ram, 0xE);
            return;
    }
}

u32 flow_or_u8_set_1cd58c3(std::span<u8> ram, u32 f, u32 idx, u32 mask) {
    const u32 p = f + 0x60 + idx;
    wr8(ram, p, u8(rd8(ram, p) | mask));
    flow_set_1cd58c3_1(ram);
    return 1;
}

u32 flow_or_bit_u64_set_1cd58c3(std::span<u8> ram, u32 f, u32 bit) {
    // sllv sign-extends the 32-bit shift result and the or is 64-bit in the interpreter,
    // so bit 31 sets the whole upper half of the stored u64.
    wr64(ram, f + 0x58, rd64(ram, f + 0x58) | u64(s64(s32(1u << (bit & 31)))));
    return flow_set_1cd58c3_1(ram); // the jal 0x231AE8
}

void unlock_entries_apply(std::span<u8> ram, u32 f, u32 list) {
    const s32 n = s32(rd32(ram, list));
    u32 p = rd32(ram, list + 4);
    for (s32 i = 0; i < n; i++, p += 3) {
        const u32 kind = rd8(ram, p);
        if (kind == 0)
            flow_or_u8_set_1cd58c3(ram, f, rd8(ram, p + 1), rd8(ram, p + 2));
        else if (kind == 1)
            flow_or_bit_u64_set_1cd58c3(ram, f, rd8(ram, p + 1));
    }
}

u32 options_unlock_char(std::span<u8> ram, u32 f) {
    const u32 s1 = options_block_ptr(); // the jal 0x1E2050 → 0x36C2B8
    const s32 id = file_char_id(ByteSpan(ram), f); // the jal 0x1E2FA0
    const u64 bit = u64(s64(s32(u32(1) << (u32(id) & 31)))); // sllv: 32-bit, sign-extends
    const u64 a0 = rd64(ram, s1 + 0x40);
    if ((a0 & bit) != 0)
        return u32(a0 & bit); // already unlocked: return the bit
    wr64(ram, s1 + 0x40, a0 | bit);
    u64 v0 = 0;
    for (u32 a1 = 0; a1 < 9; a1++) { // first free bit of the u64 at s1+0x50
        const u64 v1 = u64(s64(s32(u32(1) << a1)));
        const u64 b = rd64(ram, s1 + 0x50);
        v0 = b & v1;
        if (v0 == 0) {
            wr64(ram, s1 + 0x50, b | v1);
            // the bnel is branch-likely: its a1++ delay slot is discarded when the bit is
            // free, so the list is entry a1 of the stride-8 table at 0x30F7A0
            unlock_entries_apply(ram, s1, 0x30F7A0 + (a1 << 3)); // the jal 0x1EC100
            return flow_set_1cd58c3_1(ram); // the jal 0x231AE8 → 1
        }
    }
    return u32(v0); // all nine bits set: v0 is the last and, 256
}

s32 obj_init_scan_201338(std::span<u8> ram, u32 o, u32 a1) {
    for (u32 off = 0; off < 0x20; off += 4) wr32(ram, o + off, 0); // the two sq stores
    wr32(ram, o + 0x20, 0);
    wr32(ram, o + 0x24, 0);
    wr16(ram, o + 0x28, 0);
    wr8(ram, o + 0x2C, 0);
    wr8(ram, o + 0x2B, 3);
    wr8(ram, o + 0x2A, 3); // the jal 0x197A98 delay slot
    u32 e = rd32(ram, 0x2C0FB8 + 4 * flow_get_357d5c(ram)); // sll set32 on the index
    if (e == 0)
        return -1;
    u32 a0 = rd32(ram, e + 0x10);
    if (s32(a0) == -1)
        return -1;
    for (;;) {
        if (s32(a1) == s32(a0))
            wr32(ram, o + 0x24, e); // the beql delay slot, taken path only
        e += 0x30;
        a0 = rd32(ram, e + 0x10);
        if (s32(a0) != -1)
            continue;
        return -1;
    }
}

u32 obj_list_collect_mats_20ac28(std::span<u8> ram, u32 o) {
    const u32 s1 = rd32(ram, o + 0x70);
    const u32 n = obj_collect_type3_68(ram, rd32(ram, o + 0x58), s1 + 0x40, 3);
    wr32(ram, s1 + 0x4C, n);
    const u32 s1b = rd32(ram, o + 0x70) + 0x40; // the original reloads it
    const u32 s2 = u32(s1b + u32(n) * 4); // sll/addu set32
    for (u32 p = s1b; p != s2; p += 4) {
        const u32 a2 = rd32(ram, p);
        const u32 dst = u32(rd32(ram, 0x2C6EA0) + (rd32(ram, 0x2C6EA4) << 6));
        wr32(ram, a2 + 0x9C, dst); // the jal delay slot: v0 is still the pool slot
        vec::copy_m(ram, dst, a2); // the jal 0x1D5990: item → pool slot
        wr32(ram, 0x2C6EA4, rd32(ram, 0x2C6EA4) + 1); // the bne delay slot
    }
    return n == 0 ? 0u : rd32(ram, 0x2C6EA4);  // 0 (n << 2) or the counter after the walk
}

u32 heap_alloc(std::span<u8> ram, u32 heap, u32 size, u32 align) {
    const u32 mode = flow_mode(ByteSpan(ram)); // the jal 0x1978A0
    const u32 idx = u32(mode - 4);             // addiu + sltiu 10
    if (idx >= 10)
        return 0;
    if (!(idx == 0 || idx == 2 || idx == 3 || idx == 5 || idx == 7 || idx == 9))
        return 0; // the jump table at 0x313180 sends modes 5, 8, 10, 12 to the zero exit
    const u32 s0 = u32(0x1B3D6C0 + 12 * heap); // mult rd=a0: a0 = 12·heap (trap 12)
    const u32 a1 = u32(rd32(ram, s0 + 8) - size);
    wr32(ram, s0 + 8, a1);
    if (align != 0)
        wr32(ram, s0 + 8, u32(a1 & u32(0u - align)));
    const u32 v0 = rd32(ram, s0 + 8);
    return v0 < rd32(ram, s0 + 4) ? 0u : v0;
}

s32 arr20_alloc_clear_20cb60(std::span<u8> ram, u32 rec, u32 n) {
    wr32(ram, rec + 4, n);
    const u32 block = heap_alloc(ram, 2, u32(n) << 5, 0x10); // the jal 0x213E70
    wr32(ram, rec + 0, block);
    arr20_clear_10(ram, rec); // the jal 0x20CBB0
    return s32(n) > 0 ? 0 : s32(n);
}

s32 flow_setup_1b33b20(std::span<u8> ram) {
    // s2 = 0x1B3471C, s3 = 0x1B34730, s4 = 0x1B348B0.
    wr32(ram, 0x1B34724, rd32(ram, 0x1B34720));  // each record's +4 copies to its +8
    wr32(ram, 0x1B348B8, rd32(ram, 0x1B348B4));
    wr32(ram, 0x1B348C0, 0);
    wr32(ram, 0x1B348C4, 0);
    wr32(ram, 0x1B348C8, 0);                     // the jal delay slot, before the callee
    const u32 s5 = flow_get_1b33b08(ram, 2);     // the jal 0x20CAB8(2)
    if (s5 == 0)
        return 0;
    const s32 n = s32(rd32(ram, s5 + 0x50));
    u32 s1 = rd32(ram, s5 + 0x54);               // the beqz delay slot below, always runs
    if (n == 0)
        return s32(s5);
    wr32(ram, 0x1B3471C, 0x1B34710);             // the records point at their inline headers
    wr32(ram, 0x1B348B0, 0x1B348A4);
    wr32(ram, 0x1B348C0, 1);
    wr32(ram, 0x1B34724, 0x1B33B28);
    wr32(ram, 0x1B348B8, 0x1B34730);
    wr32(ram, 0x1B34720, 0x1B33B28);
    wr32(ram, 0x1B348B4, 0x1B34730);             // the jal delay slot, before the callee
    const s32 rc = arr20_alloc_clear_20cb60(ram, 0x1B33B20, u32(n));  // the jal 0x20CB60
    if (n <= 0)
        return rc;
    u32 a0 = rd32(ram, 0x1B33B20);               // the blez delay slot, always runs
    s32 s0 = n;
    for (;;) {
        u32 v1 = rd32(ram, s5 + 0x5C);
        const u32 a2 = rd32(ram, s1 + 0x64);     // the beqz delay slot, always runs
        while (v1 != 0 && rd32(ram, v1) != a2)   // the node walk: key +0, next +8
            v1 = rd32(ram, v1 + 8);
        wr32(ram, s1 + 0x6C, a0);                // every path writes this once
        wr32(ram, s1 + 0x68, v1);
        wr32(ram, a0 + 0x14, v1 + 0xC);
        wr8(ram, a0 + 0x1C, 0);
        wr32(ram, a0 + 0x18, 0);
        wr8(ram, a0 + 0x1D, 0);
        wr8(ram, a0 + 0x1E, 0);
        const u32 key = rd32(ram, v1);           // address 0 when the walk found nothing
        const s32 ret = s32(0x30D3F) < s32(key) ? 1 : 0;  // the slt on the beqz delay slot
        if (s32(key) > 0x1869F && s32(key) <= 0x30D3F)    // the beql at 0xCD34
            wr32(ram, a0 + 0x10, 0x186A0);
        s0 -= 1;                                 // a1 and t0 were computed before the walk
        s1 += 0x70;
        a0 += 0x20;
        if (s0 <= 0)
            return ret;
    }
}

void flow_alloc_1b348d0_3(std::span<u8> ram) {
    wr32(ram, 0x3579BC, 0);
    u32 a1 = heap_alloc(ram, 2, 0x8A0, 0x10); // the jal 0x213E70, tag 0x40000
    for (u32 i = 0; i < 3; i++, a1 += 0x2E0)
        wr32(ram, 0x1B348D0 + 4 * i, a1);
}

u32 store_u16_u32_u16(std::span<u8> ram, u32 p, u32 lo, u32 word, u32 hi) {
    wr16(ram, p, u16(lo));
    wr16(ram, p + 2, u16(hi));
    wr32(ram, p + 4, word);
    return p;
}

u32 flow_u32_by_0(ByteSpan ram, u32 table, u32 obj) {
    return rd32(ram, table + 4 * u32(rd16(ram, obj)) + 4);
}

u32 flow_record_copy_by_0(std::span<u8> ram, u32 table, u32 rec) {
    const u32 p = flow_u32_by_0(ByteSpan(ram), table, rec);  // the jal 0x267530
    if (p == 0)
        return 0;
    if (rd16(ram, rec) == rd16(ram, p))
        mem_copy(ram, rec, p, rd32(ram, p + 4));  // the jal 0x2A2314
    return 1;
}

u32 flow_record_copy_by_0_thunk(std::span<u8> ram, u32, u32 table, u32 rec) {
    return flow_record_copy_by_0(ram, table, rec);  // the jal 0x267608
}

s32 flow_record_place_by_0(std::span<u8> ram, u32 table, u32 rec) {
    const u32 t = flow_u32_by_0(ByteSpan(ram), table, rec);  // the jal 0x267530
    if (t != 0) {
        if (rd16(ram, t) == rd16(ram, rec))
            mem_copy(ram, t, rec, rd32(ram, rec + 4));  // the jal 0x2A2314
        return 1;
    }
    const u32 p = obj_48_advance_wrap(ram, table, rec);  // the jal 0x2674E0
    if (p == 0) return 0;
    const u32 tag = rd16(ram, rec);
    wr16(ram, p, u16(tag));
    mem_copy(ram, p, rec, rd32(ram, rec + 4));  // the jal 0x2A2314
    wr32(ram, table + 4 * tag + 4, p);            // the sll/addu/sw trio
    return 1;
}

s32 flow_record_place_by_0_thunk(std::span<u8> ram, u32, u32 table, u32 rec) {
    return flow_record_place_by_0(ram, table, rec);  // the jal 0x267548
}

u32 flow_event_word_set_if_zero(std::span<u8> ram, u32 p, u32 v) {
    const u32 old = rd32(ram, p + 0xF8);
    if (old == 0)
        wr32(ram, p + 0xF8, v);
    return old;
}

void flow_set_1e34c70_pair(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, 0x1E34C70, a);
    wr32(ram, 0x1E34C74, b);
}

void flow_set_1e34d10_pair(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, 0x1E34D10, a);
    wr32(ram, 0x1E34D14, b);
}

void flow_set_1e34cc0_pair_clear_52(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, 0x1E34CC0, a);
    wr32(ram, 0x1E34CC4, b);
    for (u32 i = 0; i < rd32(ram, b + 0x28); ++i)  // the count is re-read before every pass
        wr16(ram, rd32(ram, b + 0x30 + 4 * i) + 0x52, 0);
}

void flow_set_1e346b0_pair_clear_52(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, 0x1E346B0, a);
    wr32(ram, 0x1E346B4, b);
    if (slot_1c_eq3(ByteSpan(ram), 0x6B) == 0) return;  // resource slot 0x6B must be ready
    for (u32 i = 0; i < rd32(ram, b + 0x28); ++i)  // the count is re-read before every pass
        wr16(ram, rd32(ram, b + 0x30 + 4 * i) + 0x52, 0);
}

void flow_set_1e34db0_pair_clear_52(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, 0x1E34DB0, a);
    wr32(ram, 0x1E34DB4, b);
    if (slot_1c_eq3(ByteSpan(ram), 0x69) == 0) return;  // resource slot 0x69 must be ready
    for (u32 i = 0; i < rd32(ram, b + 0x28); ++i)  // the count is re-read before every pass
        wr16(ram, rd32(ram, b + 0x30 + 4 * i) + 0x52, 0);
}

u32 flow_set_1e34d60_pair_clear_52(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, 0x1E34D60, a);
    wr32(ram, 0x1E34D64, b);  // the jal delay slot
    if (slot_1c_eq3(ByteSpan(ram), 0x67) == 0) return 0;  // resource slot 0x67 must be ready
    for (u32 i = 0; i < rd32(ram, b + 0x28); ++i)  // the count is re-read before every pass
        wr16(ram, rd32(ram, b + 0x30 + 4 * i) + 0x52, 0);
    wr16(ram, 0x1E34D74, 0xFFFF);
    wr8(ram, 0x1E34D6D, 1);
    wr32(ram, 0x3576C4, 1);
    wr32(ram, 0x3576C0, 1);
    wr16(ram, 0x1E34D72, 0xFFFF);
    return 0x1E34D60;
}

void flow_set_1e34c20_pair_clear_52(std::span<u8> ram, u32 a, u32 b) {
    wr32(ram, 0x1E34C20, a);
    wr32(ram, 0x1E34C24, b);
    for (u32 i = 0; i < rd32(ram, b + 0x28); ++i)  // the count is re-read before every pass
        wr16(ram, rd32(ram, b + 0x30 + 4 * i) + 0x52, 0);
    wr8(ram, 0x1E34C2D, 1);
    wr16(ram, 0x1E34C30, 0xFFFF);
}

u32 record_block_size(ByteSpan ram, u32 k, u32 data) { return rd32(ram, data + 8 * k + 8); }

u32 record_block_locate(std::span<u8> ram, u32 out, u32 rec) {
    const u32 T = rd32(ram, 0x39B248 + 4 * u32(s16(rd16(ram, rec + 2))));
    const u32 data = rd32(ram, rec + 0x34);
    if (T == 0xFFFFFFFFu) return data; // the b skips the store
    const u32 S = rd32(ram, 0x2C1148 + 0x54 * rd32(ram, rec + 0x28) + 0x34);
    wr32(ram, out, record_block_size(ByteSpan(ram), T, data)); // the jal 0x257D78
    return rd32(ram, 8 * T + S + 4) + S; // S is the block-directory pointer itself
}

void store_v_v_0(std::span<u8> ram, u32 p, u32 v) {
    wr32(ram, p, v);
    wr32(ram, p + 4, v);
    wr32(ram, p + 8, 0);
}

u32 range_count_16(ByteSpan ram, u32 p) { return (rd32(ram, p) - rd32(ram, p + 4)) >> 4; }

u32 obj_align16_bump_count(std::span<u8> ram, u32 p) {
    u32 a1 = rd32(ram, p);
    const u32 a2 = rd32(ram, p + 8);
    if (a1 & 0xC) {
        do {
            wr32(ram, a1, 0);
            a1 += 4;
        } while (a1 & 0xC);
    }
    if (a2 != 0) {
        const s32 d = s32(a1 - a2) >> 4;  // the original's sra
        wr32(ram, a2, rd32(ram, a2) + u32(d - 1));
        wr32(ram, p + 8, 0);
    }
    wr32(ram, p, a1);
    return a1;
}

namespace {
u32 push_record16(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3, u32 flag) {
    const u32 adv = obj_align16_bump_count(ram, ctl);  // the original calls 0x291CC0 first
    const u32 p = rd32(ram, ctl);                      // the reloaded cursor (= adv)
    // store order as the original's: ctl+8, p+0, p+8, ctl, p+0xC, p+4 (aliases would show)
    wr32(ram, ctl + 8, adv);
    wr32(ram, p + 0x00, a3 | flag);
    wr32(ram, p + 0x08, a1);
    wr32(ram, ctl, p + 0x10);
    wr32(ram, p + 0x0C, a2);
    wr32(ram, p + 0x04, 0);
    return p + 0x10;
}
}  // namespace

u32 obj_push_record16(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3) {
    return push_record16(ram, ctl, a1, a2, a3, 0x10000000u);
}

u32 obj_push_record16_7000(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3) {
    return push_record16(ram, ctl, a1, a2, a3, 0x70000000u);
}

u32 obj_push_record16_3000(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3, u32 t0, u32 t1) {
    obj_align16_bump_count(ram, ctl); // the jal 0x291CC0
    const u32 p = rd32(ram, ctl);
    // store order as the original's: p+0, p+4, ctl, p+8, p+0xC
    wr32(ram, p + 0x00, t1 | a2 | 0x30000000u);
    wr32(ram, p + 0x04, a1 & 0x9FFFFFFFu);
    wr32(ram, ctl, p + 0x10);
    wr32(ram, p + 0x08, a3);
    wr32(ram, p + 0x0C, t0);
    return p + 4;
}

u32 obj_chain_flush_records(std::span<u8> ram, u32 ctl, u32 head, u32 start) {
    const u64 t0 = u64(start) - (rd32(ram, head + 0x14) & 0x3FFF); // the sp+0 scratch
    u64 s5 = 0;
    // The word mask, rebuilt from -0x4000 at the top of every pass: 0xffffc000ffffffff.
    constexpr u64 mask = 0xFFFFC000FFFFFFFFull;
    u32 s1 = 0, s2 = 0, s6 = 0, a3 = head, rec = head;
    for (;;) {
        const u64 word = rd64(ram, rec + 0x10);
        const u32 cnt = rd32(ram, rec + 0x50);
        const u32 v1 = cnt & 0x7FFF;
        s1 = s2;
        s5 = ((word >> 32) & 0x3FFF) + t0;
        s2 = s1 + 6 + v1;
        s6 = v1 << 4;
        // The patch is the beqz delay slot: it runs on EVERY record; only the push is conditional.
        wr64(ram, rec + 0x10, (word & mask) | ((s5 & 0x3FFF) << 32));
        if (s2 > 0xFFFF) { // sltu against 0xffff: flush only when the count passed it
            obj_push_record16_3000(ram, ctl, a3, s1, 0x10000000u, s1 | 0x51000000u, 0);
            s2 -= s1; // the jal delay slot: the count restarts with this record
            a3 = rec;
        }
        if ((cnt & 0x8000) == 0) {
            rec += (v1 << 4) + 0x60;
            continue;
        }
        obj_push_record16_3000(ram, ctl, a3, s2, 0x10000000u, s2 | 0x51000000u, 0);
        break;
    }
    s64 v0 = s64(s5 << 40) >> 32; // dsll32 8 + dsra32
    v0 = s32(u32(v0) + s6);
    if ((u32(v0) & 0xFF) != 0)
        v0 = s32(u32(v0) + 0x100); // bnel delay slot
    return u32(v0) >> 8;
}

u32 obj_chain_flush_end(std::span<u8> ram, u32 ctl, u32 head, u32 start) {
    const u32 ret = obj_chain_flush_records(ram, ctl, head, start);
    obj_push_record16_3000(ram, ctl, 0x2C7540u, 2, 0x10000000u, 0x50000002u, 0);
    return ret;
}

u32 obj_record_flush_build(std::span<u8> ram, u32 out, u32 src, u32 start, u32 sp) {
    store_v_v_0(ram, sp, out);  // ctl = {out, out, 0} on the original's frame
    const u32 fp = obj_chain_flush_end(ram, sp, src, start);
    obj_align16_bump_count(ram, sp);
    const u64 a = rd64(ByteSpan(ram), src + 0x10);
    const u64 b = rd64(ByteSpan(ram), src + 0x30);
    const u64 c = rd64(ByteSpan(ram), src + ((rd32(ram, src + 0x50) & 0x7FFFu) << 4) + 0x70);
    const u64 m1 = 0xFFFCull << 30, m2 = 0xFC00ull << 46;  // bits 32..45 and 56..61
    // dsra32/dsrl32 with sa = 0 shift by 32, so the masked fields drop to bit 0 before the ORs.
    u64 s0 = (a & m1) >> 32;
    u64 s3 = ((a >> 48) & 0x3F) << 14;  // the dsll 14 at 0x233A4C
    s3 |= ((a & m2) >> 56) << 20;
    // The two ceil-log2 residues: steps << 32 (dsll32), then the logical dsrl.
    u64 s2 = (u64(s64(steps_to_one_halve_up(u32(b & 0xFFF)))) << 32) >> 6;
    u64 v0 = (u64(s64(steps_to_one_halve_up(u32((b >> 32) & 0xFFF)))) << 32) >> 2;
    s2 |= 0x8000ull << 19;
    v0 |= ((c & m1) >> 32) << 37;
    s0 |= ((c & m2) >> 56) << 51;
    s0 |= s2;
    s3 |= v0;
    s0 |= s3;
    s0 |= 0x8000ull << 46;
    wr32(ram, out + 0x3C, src);
    wr32(ram, out + 0x38, 0);
    wr64(ram, out + 0x30, s0);
    return fp;
}

u32 obj_record_list_build(std::span<u8> ram, u32 out, u32 list, u32 records, u32 start, u32 sp) {
    const u32 n = rd32(ram, list);
    wr32(ram, out + 4, records);
    wr32(ram, out, n - 1);  // the blez delay slot at 0x233D28 runs on both paths
    u32 rec = records;
    for (u32 i = 1; i < n; i++) {  // s0 = 1..n-1 (blez on the signed n - 1 skips n <= 1)
        obj_record_flush_build(ram, rec, rd32(ram, list + 8 * i + 4), start, sp);
        rec += 0x40;
    }
    wr32(ram, out + 8, rd32(ram, list + 8) != 0 ? rd32(ram, list + 4) : 0u);
    wr32(ram, out + 0xC, 1);
    return rec;
}

u32 obj_chain_build(std::span<u8> ram, u32 buf, u32 head, u32 start, u32 sp) {
    const u32 ctl = sp; // the original's ctl block is its stack frame at sp+0
    store_v_v_0(ram, ctl, buf);
    obj_push_record16_7000(ram, ctl, 0, 0, 0);
    const u32 ret = obj_chain_flush_end(ram, ctl, head, start);
    obj_align16_bump_count(ram, ctl);
    const u32 n = range_count_16(ram, ctl);
    wr32(ram, buf, rd32(ram, buf) | (n - 1));
    return ret;
}

u32 obj_chain_build_swap(std::span<u8> ram, u32 buf, u32 x, u32 y, u32 sp) {
    return obj_chain_build(ram, buf, y, x, sp);
}

u32 obj_chain_build_pair(std::span<u8> ram, u32 head, u32 start, u32 buf, u32 sp) {
    store_v_v_0(ram, sp, buf);
    const u32 ret = obj_chain_flush_end(ram, sp, head, start);
    obj_push_record16_7000(ram, sp, 0, 0, 0);
    obj_align16_bump_count(ram, sp);
    // jal 0x180470(0x1000a000): the GIF CSR spin — reads no fight state, writes nothing.
    obj_chain_build(ram, buf, head, start, sp + 0x60); // the nested call's own ctl frame
    return ret;
}

u32 obj_chain_build_pair_to(std::span<u8> ram, u32 buf, u32 head, u32 start, u32 sp) {
    return obj_chain_build_pair(ram, head, start, buf, sp);
}

u32 flow_build_block_lists(std::span<u8> ram, u32 rec, u32 sp) {
    u32 s2 = u32(managed_buffer_base(ram, 5));
    const s32 n = s32(rd32(ram, rec));
    for (s32 i = 0; i < n; i++) {
        if (record_block_size(ram, u32(i), rec) == 0)
            continue;
        const u32 head = record_block_checked(ram, u32(i), rec);
        // jal 0x180470(0x1000a000): the GIF CSR spin — reads no fight state, writes nothing.
        const u32 buf = rd32(ram, 0x1B348D0u + 4 * u32(i));
        wr32(ram, buf + 0x238, s2);
        s2 = obj_chain_build_pair_to(ram, buf + 0x240, head, s2, sp);
    }
    wr32(ram, 0x3579B0, 0); // the flow_mode call's delay slot
    if (flow_mode(ram) != 9)
        flow_set_356c0c_1(ram);
    return s2;
}

u32 obj_record16_patch_last(std::span<u8> ram, u32 ctl) {
    const u32 p = rd32(ram, ctl + 0xC);   // the last push's a2 (lw, set32)
    const u32 cursor = rd32(ram, ctl + 0); // the write cursor
    const u64 a3 = rd64(ram, p);
    s32 a2 = (s32(u32(cursor) - u32(p)) >> 3) - 2; // subu + sra 3 + addiu −2, all set32
    const u32 flag = u32(a3 >> 58) & 3;            // dsrl32 26 + andi 3
    if (flag != 1)                                 // movn in the beq delay slot: runs unless flag 1
        a2 = s32(u32(a2) >> 1);                    // srl: logical on the low word
    u64 add;
    if (flag == 2)
        add = u32(a2);                             // the beq jumps past the division
    else {
        u32 d = u32(a3 >> 60);                     // dsrl32 28
        if (d == 0)
            d = 0x10;                              // movz
        add = u32(u32(a2) + d - 1) / d;            // addu/addiu/divu on the low words
    }
    wr32(ram, ctl + 0xC, 0);
    const u64 sum = a3 + add;
    wr64(ram, p, sum); // the beqz delay slot: always stored
    u32 a1 = cursor;
    if (a1 & 0xC) {
        while (a1 & 0xC) {
            wr32(ram, a1, 0);
            a1 += 4;
        }
        wr32(ram, ctl + 0, a1);
        return 0; // v0 is the final andi's 0
    }
    wr32(ram, ctl + 0, a1);
    return u32(sum);
}

u32 obj_push_record20(std::span<u8> ram, u32 ctl, u32 a1, u32 a2, u32 a3, u32 f12, u32 f13) {
    const u32 n = rd32(ram, ctl + 8);
    if (n >= 2) return 0;  // the sltiu/beqz gate: the list holds two records
    const u32 e = ctl + n * 0x14u;
    wr16(ram, e + 0xC, u16(a1));  // the andi
    wr32(ram, e + 0x10, a2);
    wr32(ram, e + 0x14, a3);
    wr32(ram, e + 0x18, f12);  // the swc1 float copies, raw bits
    wr32(ram, e + 0x1C, f13);
    wr32(ram, ctl + 8, n + 1);
    return n + 1;  // v0 at the jr: the incremented count
}

u32 cursor_add_words(std::span<u8> ram, u32 p, u32 n) {
    const u32 old = rd32(ram, p);
    wr32(ram, p, old + 4 * n);
    return old;
}

void flow_set_1000_triple(std::span<u8> ram, u32 f) {
    wr32(ram, f + 0x20C, 0x447A0000);  // the f32 1000.0
    wr32(ram, f + 0x210, 0x447A0000);
    wr32(ram, 0x356060, 0x447A0000);
}

void buffer_table_set(std::span<u8> ram, u32 i, u32 v) { wr32(ram, 0x1B213C0 + 4 * i, v); }

u32 buffer_table_get(ByteSpan ram, u32 i) { return rd32(ram, 0x1B213C0 + 4 * i); }

void flow_push_record_3568fc(std::span<u8> ram, u32 a0, u32 a1, u32 a2, u32 a3, u32 t0, u32 t1,
                             u32 t2, u32 f) {
    if (!(s32(rd32(ram, 0x3568FC)) < 8))  // the slti/beqz pair: both gates must pass
        return;
    if (!(a0 < 5))
        return;
    const u32 base = buffer_table_get(ram, 0x64);  // the jal 0x205CE8
    const u32 count = rd32(ram, 0x3568FC);         // reloaded after the call
    const u32 e = base + 0x28 * count;             // the mult + addu
    wr32(ram, e + 0x1C, f);
    const u32 v[7] = {a0, a1, a2, a3, t0, t1, t2};
    for (u32 k = 0; k < 7; k++) wr32(ram, e + 4 * k, v[k]);
    wr32(ram, 0x3568FC, count + 1);
}

u32 flow_39ae40_fade_tick(std::span<u8> ram) {
    // The gate: bump the frame counter while not paused and run only once it reaches 300.
    u32 v0 = rd32(ram, 0x35792C);
    if (flow_paused(ram) == 0) {
        v0 = v0 + 1;
        wr32(ram, 0x35792C, v0);
    }
    if (s32(v0) < 300)  // the slti + bnez: return while the counter is below 300
        return 1;

    const u32 kPi = rd32(ram, 0x35539C);     // π
    const u32 kStep = rd32(ram, 0x3553A0);   // π/45 (4°)
    const ee::F one = ee::F::raw(0x3F800000);
    const ee::F half = ee::F::raw(0x3F000000);
    for (u32 s1 = 0; s1 < 5; ++s1) {
        const u32 rec = 0x39AE40 + s1 * 0x14;
        const u32 tbl = 0x310210 + s1 * 0x10;
        const s32 state = s32(rd32(ram, rec + 4));
        s32 v1;
        if (state == 1) {
            // result = (cosf(angle) + 1) * 0.5, stored before the pause check (the swc1 delay).
            u32 f0 = sdk::cosf(rd32(ram, rec + 0xC));
            f0 = ((ee::F::raw(f0) + one) * half).bits;
            wr32(ram, rec + 0x10, f0);
            if (flow_paused(ram) == 0) {
                wr32(ram, rec + 0xC, (ee::F::raw(rd32(ram, rec + 0xC)) + ee::F::raw(kStep)).bits);
                wr32(ram, rec + 8, rd32(ram, rec + 8) - 1);
            }
            if (s32(rd32(ram, rec + 8)) > 0) {
                v1 = s32(rd32(ram, rec + 4));  // still animating, state unchanged
            } else {
                wr32(ram, rec + 0x10, 0x3F800000);  // 1.0
                const u32 nv = rd32(ram, rec + 4) + 1;
                wr32(ram, rec + 4, nv);
                v1 = s32(nv);
            }
        } else if (state >= 2 || state < 0) {
            v1 = state;  // the beqz/bnez pair jumps straight to the gate with v1 = state
        } else {  // state == 0
            if (flow_paused(ram) == 0)
                wr32(ram, rec + 8, rd32(ram, rec + 8) - 1);
            if (s32(rd32(ram, rec + 8)) > 0) {
                v1 = s32(rd32(ram, rec + 4));  // still 0, waiting to start
            } else {
                const u32 nv = rd32(ram, rec + 4) + 1;
                wr32(ram, rec + 8, 45);
                wr32(ram, rec + 0xC, kPi);
                wr32(ram, rec + 4, nv);
                v1 = s32(nv);
            }
        }
        if (v1 <= 0)  // the blez at 0x1FA97C
            continue;
        flow_push_record_3568fc(ram, rd32(ram, rec + 0), 2, rd32(ram, tbl + 4), rd32(ram, tbl + 8),
                                0x0FFFFFF0, 256, 256, rd32(ram, rec + 0x10));  // lui 0x0FFF + ori 0xFFF0
    }
    return 20;
}

u32 flow_dist_point_line(std::span<u8> ram, u32 pa, u32 pb, u32 pc, u32 sp) {
    vec::sub4_to(ram, sp + 0x00, pa, pc);  // the jal 0x1D4D38, v0 = pa - pc
    vec::sub4_to(ram, sp + 0x10, pb, pc);  // the jal 0x1D4D38, v1 = pb - pc
    vec::sub4_to(ram, sp + 0x20, pb, pa);  // the jal 0x1D4D38, v2 = pb - pa
    wr32(ram, sp + 0x2C, 0x3F800000);      // 1.0 into the fourth components
    wr32(ram, sp + 0x0C, 0x3F800000);
    wr32(ram, sp + 0x1C, 0x3F800000);      // the swc1 riding the cross jal's delay slot
    vec::cross_vu_to(ram, sp + 0x30, sp + 0x00, sp + 0x10);  // the jal 0x1D4F58
    const u32 num = vec::len3(ram, sp + 0x30);  // the jal 0x1D4690, into f20
    const u32 den = vec::len3(ram, sp + 0x20);  // the jal 0x1D4690
    return ee::div(num, den);
}

void fighter_reset_rig_matrices(std::span<u8> ram, u32 f, u32 a2) {
    const u32 s1 = rd32(ram, f + 0xF0C);
    wr16(ram, s1 + 0x16, 0);
    wr32(ram, s1 + 0x34, 0);
    wr16(ram, s1 + 0x18, 0x12);
    wr16(ram, s1 + 0x14, u16(a2));        // the sh riding the identity jal's delay slot
    vec::identity_to(ram, f + 0xDD0);     // the jal 0x1D59D8
    const u32 fa = rd32(ram, f + 0x00), fb = rd32(ram, f + 0x08);
    wr32(ram, f + 0xE00, fa);
    wr32(ram, f + 0xE08, fb);
    wr32(ram, f + 0x14, fa);
    wr32(ram, f + 0x1C, fb);
    for (u32 k = 0; k < rd16(ram, s1 + 0x18); k++) {  // 0x12 rounds (nothing changes it)
        wr16(ram, rd32(ram, s1 + 0x1C) + 2 * k, 0);
        vec::identity_to(ram, rd32(ram, s1 + 0x20) + 0x40 * k);  // the jal 0x1D59D8
    }
    wr32(ram, f + 0xDB0, 0x3F800000);
    wr32(ram, f + 0xDB4, 0x3F800000);
    wr32(ram, f + 0xDB8, 0x3F800000);
    wr32(ram, s1 + 0x8, 0);
    wr32(ram, s1 + 0xC, 0);
}

void fighters_reset_rig_matrices(std::span<u8> ram) {
    u32 f = rd32(ram, 0x2A9428);
    for (u32 i = 0;; i++) {
        if (!(i < fighter_count(ByteSpan(ram))))  // the jal 0x1B9DF8, re-read each round
            break;
        fighter_reset_rig_matrices(ram, f, 0);  // the jal 0x25B078, a1 = i, a2 = 0
        f += 0xF20;                               // the stride rides after each call
    }
}

void fighter_reset_rig_quaternions(std::span<u8> ram, u32 f) {
    wr32(ram, f + 0xE84, 0);  // the swc1 of the zeroed f20
    wr32(ram, f + 0xE80, 0);
    wr32(ram, f + 0xE7C, 0);
    wr32(ram, f + 0x38, 0);
    wr32(ram, f + 0x34, 0);
    wr32(ram, f + 0x30, 0);
    fighter_clear_root_push(ram, f);            // the jal 0x255E08
    const u32 s1 = rd32(ram, f + 0xF0C);        // the lw in that jal's delay slot
    wr32(ram, f + 0xDC0, 0);
    wr32(ram, s1 + 0x5C, 0);
    wr32(ram, s1 + 0x38, 0);
    wr32(ram, s1 + 0x40, 0);
    wr32(ram, s1 + 0x44, 0);
    wr32(ram, s1 + 0x3C, 0);
    wr32(ram, s1 + 0x4C, 0x3F800000);  // 1.0
    for (u32 v0 = rd32(ram, s1 + 0x2C), i = 0; i < 23; i++, v0 += 0x10) {
        wr32(ram, v0 + 0, 0);
        wr32(ram, v0 + 4, 0);
        wr32(ram, v0 + 8, 0);
        wr32(ram, v0 + 0xC, 0x3F800000);
    }
    for (u32 v0 = rd32(ram, s1 + 0x30), i = 0; i < 23; i++, v0 += 0x10) {
        wr32(ram, v0 + 0, 0);
        wr32(ram, v0 + 4, 0);
        wr32(ram, v0 + 8, 0);
        wr32(ram, v0 + 0xC, 0x3F800000);
    }
}

u32 flow_get_1b33b08(ByteSpan ram, u32 i) { return rd32(ram, 0x1B33B08 + 8 * i); }

u32 flow_get_1b3d7a8(ByteSpan ram, u32 i) { return rd32(ram, 0x1B3D7A8 + 4 * i); }

s32 managed_buffer_base(ByteSpan ram, u32 n) {
    const u32 e = rd32(ram, 0x1B3D7A8 + 4 * n);
    return e == 0xFFFFFFFFu ? s32(0xFFFFFFFF) : s32(e << 5);
}

s32 clut_base(ByteSpan ram, u32 charIdx) { return managed_buffer_base(ram, charIdx + 7); }

void managed_buffer_table_clear(std::span<u8> ram) {
    for (u32 i = 0; i < 16; i++) wr32(ram, 0x1B3D7A8 + 4 * i, 0xFFFFFFFFu);
}

s32 pad_record_word_if_30(ByteSpan ram, s32 p) {
    if (p < 0) return -1;
    const u32 r = u32(0x1CC9C80 + u32(s64(p) * 20));
    if (rd32(ram, r) != 0x30) return -1;
    return s32(rd32(ram, r + 4));
}

void rec48_1cdb1b0_clear9(std::span<u8> ram, s32 i) {
    const u32 r = u32(0x1CDB1B0 + u32(s64(i) * 48));
    for (u32 k = 0; k < 3; k++)
        for (const u32 off : {4u, 8u, 0xCu}) wr32(ram, r + 0x10 * k + off, 0);
}

u32 fighter_set_19e_19f_flags(std::span<u8> ram, u32 a, u32 b) {
    u32 flag;
    if (rd32(ram, 0x2CA540) != 0)  // the camera director block (camera.md)
        flag = rd16(ram, a + 0x3C) != 0 ? 1 : 0;
    else
        flag = s32(rd32(ram, a + 0xDA8)) < s32(rd32(ram, b + 0xDA8)) ? 0 : 1;
    wr8(ram, a + 0x19E, u8(flag));
    wr8(ram, a + 0x19F, u8(flag));
    return flag;
}

void flow_clear_1cca948_pair(std::span<u8> ram) {
    for (u32 i = 0; i < 2; i++) {
        wr32(ram, 0x1CCA948 + 0xC * i, 0);
        wr32(ram, 0x1CCA94C + 0xC * i, 0);
        wr16(ram, 0x1CCA950 + 0xC * i, 0);
    }
}

s32 flow_calc_356000_gaps(ByteSpan ram) {
    const u32 v1 = 90 - rd32(ram, 0x356000);
    const u32 v = (v1 << 3) + v1 - (rd32(ram, 0x35726C) - rd32(ram, 0x357270));
    const u32 cap = rd32(ram, 0x357268) - rd32(ram, 0x35726C);
    return s32(v) < s32(cap) ? s32(v) : s32(cap);  // slt + movz: the result is capped at cap
}

u32 flow_node_alloc_1cd7b60(std::span<u8> ram, u32 payload) {
    const u32 n = rd32(ram, 0x1CD7C24);  // the free list's head
    if (n == 0) return 0;
    const u32 next = rd32(ram, n + 4);
    wr32(ram, 0x1CD7C24, next);
    if (next != 0) wr32(ram, next, 0x1CD7C20);  // the bnel's delay slot runs only when taken
    wr32(ram, 0x35726C, rd32(ram, 0x35726C) + 1);
    const u32 tail = rd32(ram, 0x1CD7B60);
    wr32(ram, n + 4, 0);
    wr32(ram, n + 0, tail);
    wr32(ram, tail + 4, n);  // tail 0 (empty list) writes at address 4, as the original does
    wr32(ram, 0x1CD7B60, n);
    wr32(ram, n + 8, payload);
    wr16(ram, n + 0x1C, 0);
    wr32(ram, n + 0x18, 0);
    wr32(ram, n + 0x10, 0);
    wr32(ram, n + 0x14, 0);
    return n;
}

u32 flow_request_357a68(std::span<u8> ram, u32 payload, u32 bit) {
    if ((rd32(ram, 0x357A68) & bit) != 0) return 0;
    const u32 n = flow_node_alloc_1cd7b60(ram, payload);
    if (n != 0) wr32(ram, 0x357A68, rd32(ram, 0x357A68) | bit);
    return n;
}

u32 flow_request_2409f0(std::span<u8> ram) { return flow_request_357a68(ram, 0x2409F0, 1); }

s32 flow_init_record_237090(std::span<u8> ram, u32 p) {
    wr64(ram, p + 0x00, 0);  // sqc2 vf0: vf0 is the hardwired quad {0, 0, 0, 1.0}
    wr64(ram, p + 0x08, u64(0x3F800000) << 32);  // w = 1.0 lands at +0xC
    wr64(ram, p + 0x10, 0);  // the two sq zero
    wr64(ram, p + 0x18, 0);
    wr64(ram, p + 0x20, 0);
    wr64(ram, p + 0x28, 0);
    wr32(ram, p + 0x38, 0);
    wr32(ram, p + 0x3C, 0xFFFFFFFF);
    wr32(ram, p + 0x40, 0);
    wr32(ram, p + 0x44, 0x3F800000);
    wr32(ram, p + 0x48, 0);
    wr32(ram, p + 0x4C, 0);
    wr32(ram, p + 0x50, 0);
    wr32(ram, p + 0x54, 0x3F800000);
    wr32(ram, p + 0x58, 0x3F800000);
    wr32(ram, p + 0x5C, 0);
    wr32(ram, p + 0x60, 0);
    wr32(ram, p + 0x64, 0);
    wr32(ram, p + 0x68, 0x3F800000);
    wr32(ram, p + 0x6C, 0x3F800000);
    return -1;  // v0 = addiu v0, zero, -1 before the +0x3C store
}

u32 flow_init_record_237058(std::span<u8> ram, u32 buf, u32 entry) {
    wr32(ram, buf + 0x34, entry + 0x30);
    wr32(ram, buf + 0x30, rd32(ram, entry + 0x28));  // the jal 0x237090's delay slot
    flow_init_record_237090(ram, buf);
    return buf;
}

u64 flow_request_24de80(std::span<u8> ram, u32 idx, u64 src0, u64 src1, u32 val) {
    if (idx >= 5) return 0;  // the sltiu guard
    const u32 entry = 0x1CE60D0 + 60 * idx;  // the R5900 mult wrote the product into v1 too
    const u32 node = flow_node_alloc_1cd7b60(ram, 0x24DE80);  // a1 (the parameters) is unused
    if (node == 0) return 0;
    const u32 r = node + 0x20;
    flow_init_record_237058(ram, r, entry);  // the original builds on the stack and copies 0xA0
    for (u32 o = 0x74; o < 0xA0; o += 4) wr32(ram, r + o, 0);  // the copied stack bytes: undefined
    wr32(ram, r + 0x70, val);
    wr32(ram, r + 0x3C, 0x3C);
    wr64(ram, r + 0x00, src0);  // the lq/sq pair of the parameter block
    wr64(ram, r + 0x08, src1);
    return src0;  // v0 = the low half of the quad loaded from the parameters
}

u64 flow_move_request(std::span<u8> ram, u32 rec) {
    const u32 g = rd32(ram, 0x2A8BF8) ^ 7;
    if (g != 0) return u64(s64(s32(g)));  // the bnel returns with the xori result in v0
    if (rd32(ram, 0x2AF20C) == 0) return 0x2B0000ull;  // v0 = the lui that addressed the word
    const u32 id = rd16(ram, rd32(ram, rec) + 0x154);
    u32 cat = 1;  // the addiu a0, 1 delay slots cover every other id
    if (id == 0x10F) cat = 3;
    else if (id == 0x31F) cat = 2;
    else if (id == 0x412) cat = 0;
    else if (id == 0x607 || id == 0x706) cat = 4;
    const u32 f0 = ee::from_int(s32(rd32(ram, rec + 0x04)));
    const u32 f1 = ee::from_int(s32(rd32(ram, rec + 0x08)));
    const u32 f2 = ee::from_int(s32(rd32(ram, rec + 0x0C)));
    const u32 flag = rd8(ram, rec + 0x29) != 0 ? 1 : 0;  // sltu v0, zero, a2
    return flow_request_24de80(ram, cat, u64(f0) | (u64(f1) << 32),
                               u64(f2) | (u64(0x3F800000) << 32), flag);
}

void flow_clear_flagged_records_1cdafa0(std::span<u8> ram) {
    for (u32 h = 0x1CDAFA0; h != 0x1CDAFA0 + 0x10 * 0x27; h += 0x10) {
        if (rd32(ram, h + 0xC) != 1) continue;  // the xori/bnel: only flag == 1 falls through
        const s32 count = s32(rd32(ram, h + 0x0));
        if (count <= 0) continue;  // the blez joins the same advance
        for (u32 p = rd32(ram, h + 0x4), k = 0; k < u32(count); k++)
            wr32(ram, p + 0x38 + 0x40 * k, 0);
    }
}

u32 obj_set_50_8000_tail(std::span<u8> ram, u32 a0) {
    const s32 count = s32(rd32(ram, a0));
    if (count - 1 <= 0) return u32(count);  // the blez path: v0 is left at the count
    for (s32 i = 1; i < count; i++) {       // entry 0 is skipped (a2 starts at 1)
        const u32 p = rd32(ram, a0 + 4 + 8 * u32(i));
        const u32 f = rd32(ram, p + 0x50);
        if ((f & 0x8000) == 0) wr32(ram, p + 0x50, f | 0x8000);  // the bnel skips the store
    }
    return 0;  // the loop leaves v0 = 0 (the final slt)
}

u32 flow_match_233da8(ByteSpan ram, u32 a0, u32 q) {
    const u32 rec = rd32(ram, rd32(ram, a0 + 4) + 0x3C);
    if (((rd64(ram, rec + 0x10) >> 56) & 0x3F) != rd16(ram, q + 0xE)) return 1;
    const u64 y = rd64(ram, rec + 0x30);
    if ((y & 0xFFF) != rd16(ram, q + 8)) return 1;
    if (((y >> 32) & 0xFFF) != rd16(ram, q + 0xA)) return 1;
    return (rd32(ram, rec + 0x50) & 0x8000) ? 0u : 1u;
}

void flow_demo_health_reset(std::span<u8> ram, u32 f) {
    if (!demo_active(ByteSpan(ram))) return;             // 0x25C028
    if (rd32(ram, f + 0x4C) != 0) return;                // the bnez: a set word skips
    if (rd8(ram, f + 0x19D) != 1) return;                // the xori/sltiu pair
    const s32 st = s16(rd16(ram, f + 0x40));
    if (st == 0xE)
        for (const u32 o : {0x6BCu, 0x6C4u, 0x6C0u}) wr32(ram, f + o, 0x00C80000u);  // 50.0
    else if (st == 0x00C80000)  // unreachable: an s16 never equals this — kept for fidelity
        for (const u32 o : {0x6BCu, 0x6C4u, 0x6C0u}) wr32(ram, f + o, 0x00E60000u);
}

void round_replay_health(std::span<u8> ram, u32 f) {
    const u32 idx = rd16(ram, f + 0x3E);
    if (idx >= 2) return;  // the sltiu 2
    const u32 e = rd32(ram, 0x3577C0) + 4 * idx;
    wr32(ram, f + 0x6C0, rd32(ram, e + 0x14));  // the max
    wr32(ram, f + 0x6BC, rd32(ram, e + 0xC));
}

void round_next_health(std::span<u8> ram, u32 f) {
    if (flow_replay_mode(ByteSpan(ram)) != 0) {  // the jal 0x19AAA8
        round_replay_health(ram, f);             // the jal 0x19B2A0
    } else if (rd8(ram, 0x2A8C01) == 0) {
        wr32(ram, f + 0x6BC, rd32(ram, f + 0x6C0));  // the max
    } else {
        const u32 c = rd32(ram, f + 0x6C4);          // the carried health
        if (c != 0 && s32(rd32(ram, f + 0x6C0)) < s32(c))
            wr32(ram, f + 0x6BC, rd32(ram, f + 0x6C0));
        else
            wr32(ram, f + 0x6BC, c);  // the beqz delay slot store, kept when no override wins
    }
    flow_demo_health_reset(ram, f);  // the jal 0x1B4090
    wr16(ram, f + 0x6C8, 0);         // the sh
}

void block20_init(std::span<u8> ram, u32 p) {
    const u32 kInit[] = {0x20, 0x20, 0x240, 0x180, 1, 0, 0, 0};
    for (u32 i = 0; i < 8; i++)
        wr32(ram, p + 4 * i, kInit[i]);
}

u32 block20_array_resize_234928(std::span<u8> ram, u32 s0, u32 n) {
    const u32 c = rd32(ram, s0 + 0x10);
    if (c >= n) {
        wr32(ram, s0 + 0x10, n);
        return (c << 5) + 0x20;  // the leftover v0 on the skip path
    }
    u8 tpl[0x20]{};
    block20_init(tpl, 0);  // the jal 0x2346B0: the template lands in the caller's stack slot
    for (u32 i = c; i < n; i++) {
        const u32 p = s0 + 0x20 + 32 * i;
        for (u32 k = 0; k < 8; k++)  // the ldl/ldr pairs: a 32-byte block copy
            wr32(ram, p + 4 * k, rd32(ByteSpan(tpl), 4 * k));
    }
    wr32(ram, s0 + 0x10, n);
    return 0;  // the sltu that ends the loop
}

u32 mem_copy(std::span<u8> ram, u32 dst, u32 src, u32 n) {
    if (n >= 0x20 && ((src | dst) & 0xF) == 0) {  // the lq/sq path needs 16-alignment
        u32 d = dst, s = src, r = n;
        do {  // the 32-byte lq/sq loop
            u8 blk[32];
            for (u32 k = 0; k < 32; k++) blk[k] = rd8(ram, s + k);
            for (u32 k = 0; k < 32; k++) wr8(ram, d + k, blk[k]);
            s += 32, d += 32, r -= 0x20;
        } while (r >= 0x20);
        while (r >= 8) {  // the 8-byte ld/sd loop
            u8 blk[8];
            for (u32 k = 0; k < 8; k++) blk[k] = rd8(ram, s + k);
            for (u32 k = 0; k < 8; k++) wr8(ram, d + k, blk[k]);
            s += 8, d += 8, r -= 8;
        }
        for (u32 i = 0; i < r; i++) wr8(ram, d + i, rd8(ram, s + i));  // the byte loop
        return dst;
    }
    for (u32 i = 0; i < n; i++)  // small or unaligned copies take the byte loop directly
        wr8(ram, dst + i, rd8(ram, src + i));
    return dst;
}

u32 mem_set(std::span<u8> ram, u32 dst, u32 byte, u32 n) {
    for (u32 i = 0; i < n; i++)  // the sq/sd fast paths write the same bytes
        wr8(ram, dst + i, u8(byte));
    return dst;
}

u32 flow_clear_30_records(std::span<u8> ram, u32 a0) {
    for (u32 pass = 0; pass < 2; pass++) {  // the a3 of the original, looped back with bnez
        wr16(ram, a0 + 0xECC + 2 * pass, 0);
        wr32(ram, a0 + 0xEC4 + 4 * pass, 0);
        wr16(ram, a0 + 0xED0 + 2 * pass, 0);
        for (u32 k = 14; k < 32; k--) {  // a2 = 14 down to 0
            const u32 off = (15 * pass + k) << 4;
            for (u32 word = 0; word < 4; word++) {  // the original reloads the pointers per store
                const u32 base = off + rd32(ram, rd32(ram, a0 + 0xF08) + 0x1B4);
                if (word < 3)
                    wr32(ram, base + 4 * word, 0);
                else
                    wr32(ram, base + 0xC, 0x3F800000u);  // the swc1 1.0f in the branch delay slot
            }
        }
        const u32 slot = 4 * pass + 8 * u32(s16(rd16(ram, a0 + 0x3C)));
        wr32(ram, 0x1D42AC0 + slot, 0xBF800000u);  // the swc1 of -1.0
        wr32(ram, 0x1D42AD0 + slot, 0xFFFFFFFFu);  // sw of -1
        wr32(ram, 0x1D42AE0 + slot, 0xFFFFFFFFu);
    }
    return 0x1D42AD0u + 4 + 8 * u32(s16(rd16(ram, a0 + 0x3C)));
}

u32 mem_move(std::span<u8> ram, u32 dst, u32 src, u32 n) {
    if (src < dst && dst < src + n) {  // the overlap test pair: copy backward
        for (u32 i = n; i > 0; i--)
            wr8(ram, dst + i - 1, rd8(ram, src + i - 1));
    } else {  // the forward path: the lq/sq and ld/sd fast paths write the same bytes
        for (u32 i = 0; i < n; i++)
            wr8(ram, dst + i, rd8(ram, src + i));
    }
    return dst;
}

void mat_init_flip_yz(std::span<u8> ram, u32 p, u32 f12) {
    for (u32 k = 0; k < 0x40; k += 4) // the rows are cleared whole: the caller's stack has leftovers
        wr32(ram, p + k, 0);
    wr32(ram, p + 0x00, 0x3F800000);
    wr32(ram, p + 0x14, 0xBF800000);  // 1.0, then -1.0 over it; +0x28 too
    wr32(ram, p + 0x28, 0xBF800000);
    wr32(ram, p + 0x38, f12);
    wr32(ram, p + 0x3C, 0x3F800000);
}

void flow_reset_hit_slots_all(std::span<u8> ram) {
    const u32 n = fighter_count(ByteSpan(ram));        // the jal 0x1B9DF8
    const u32 base = fighter_at(ByteSpan(ram), 0);     // the jal 0x1B9E08(0)
    fighter_reset_hit_slots(ram, rd32(ram, 0x2A9420));
    fighter_reset_hit_slots(ram, rd32(ram, 0x2A9424));
    if (s32(n) <= 0) return;  // the blez
    for (u32 i = 0; i < n; i++) fighter_reset_hit_slots(ram, base + 0xF20 * i);
}

void flow_clear_hit_bytes_all(std::span<u8> ram) {
    const u32 n = fighter_count(ByteSpan(ram));        // the jal 0x1B9DF8
    const u32 base = fighter_at(ByteSpan(ram), 0);     // the jal 0x1B9E08(0)
    fighter_clear_hit_bytes(ram, rd32(ram, 0x2A9420));
    fighter_clear_hit_bytes(ram, rd32(ram, 0x2A9424));
    if (s32(n) <= 0) return;  // the blez
    for (u32 i = 0; i < n; i++) fighter_clear_hit_bytes(ram, base + 0xF20 * i);
}

void flow_pos_delta_all(std::span<u8> ram) {
    const u32 n = fighter_count(ByteSpan(ram));        // the jal 0x1B9DF8
    const u32 base = fighter_at(ByteSpan(ram), 0);     // the jal 0x1B9E08(0)
    fighter_pos_delta_640(ram, rd32(ram, 0x2A9420));
    fighter_pos_delta_640(ram, rd32(ram, 0x2A9424));
    if (s32(n) <= 0) return;  // the blez
    for (u32 i = 0; i < n; i++) fighter_pos_delta_640(ram, base + 0xF20 * i);
}

void flow_diff_33c_348_all(std::span<u8> ram) {
    const u32 n = fighter_count(ByteSpan(ram));        // the jal 0x1B9DF8
    const u32 base = fighter_at(ByteSpan(ram), 0);     // the jal 0x1B9E08(0)
    obj_diff_33c_348_to_680(ram, rd32(ram, 0x2A9420));
    obj_diff_33c_348_to_680(ram, rd32(ram, 0x2A9424));
    if (s32(n) <= 0) return;  // the blez
    for (u32 i = 0; i < n; i++) obj_diff_33c_348_to_680(ram, base + 0xF20 * i);
}

void flow_hitbox_build_all(std::span<u8> ram) {
    const u32 n = fighter_count(ByteSpan(ram));        // the jal 0x1B9DF8
    const u32 base = fighter_at(ByteSpan(ram), 0);     // the jal 0x1B9E08(0)
    hitbox_build(ram, rd32(ram, 0x2A9420));
    hitbox_build(ram, rd32(ram, 0x2A9424));
    if (s32(n) <= 0) return;  // the blez
    for (u32 i = 0; i < n; i++) hitbox_build(ram, base + 0xF20 * i);
}

void flow_hurtbox_build_all(std::span<u8> ram) {
    const u32 n = fighter_count(ByteSpan(ram));        // the jal 0x1B9DF8
    const u32 base = fighter_at(ByteSpan(ram), 0);     // the jal 0x1B9E08(0)
    hurtbox_build(ram, rd32(ram, 0x2A9420));
    hurtbox_build(ram, rd32(ram, 0x2A9424));
    if (s32(n) <= 0) return;  // the blez
    for (u32 i = 0; i < n; i++) hurtbox_build(ram, base + 0xF20 * i);
}

void flow_copy_e00_538_all(std::span<u8> ram) {
    const u32 n = fighter_count(ByteSpan(ram));        // the jal 0x1B9DF8
    const u32 base = fighter_at(ByteSpan(ram), 0);     // the jal 0x1B9E08(0)
    copy_e00_to_538(ram, rd32(ram, 0x2A9420));
    copy_e00_to_538(ram, rd32(ram, 0x2A9424));
    if (s32(n) <= 0) return;  // the blez
    for (u32 i = 0; i < n; i++) copy_e00_to_538(ram, base + 0xF20 * i);
}

void flow_fill_1d83e90(std::span<u8> ram, u32 o) {
    for (u32 i = 0; i < 97; i++)  // the loop runs while (s32)i < 0x61
        wr32(ram, 0x1D83E90u + 4 * i, obj_find_by_54(ByteSpan(ram), o, rd16(ram, 0x32CA80u + 2 * i)));
}

u32 obj_find_by_54(ByteSpan ram, u32 o, u32 key) {
    const s32 n = s32(rd32(ram, o + 0x28));
    for (s32 i = 0; i < n; i++) {
        const u32 e = rd32(ram, o + 0x30 + 4 * i);
        if (rd32(ram, e + 0x54) == key) return e;
    }
    return 0;
}

u32 obj_tag_52_six_keys(std::span<u8> ram, u32 tag) {
    if (!slot_1c_eq3(ByteSpan(ram), 0x6C))
        return 0x1E30000;
    for (u32 row = 0; row < 3; row++)
        for (u32 col = 0; col < 2; col++) {
            const u32 key = rd32(ram, 0x310938 + 8 * row + 4 * col);
            const u32 found = obj_find_by_54(ByteSpan(ram), rd32(ram, 0x1E3410C), key);
            wr16(ram, found + 0x52, u16(tag));
        }
    return 0;
}

u32 fighter_reset_1b0_quats(std::span<u8> ram, u32 F) {
    wr16(ram, F + 0xEB8, 0);
    wr32(ram, F + 0xEB4, 0);
    wr16(ram, F + 0xEBA, 0);
    const u32 arr = rd32(ram, rd32(ram, F + 0xF08) + 0x1B0);
    for (s32 i = 0x25; i >= 0; i--) {  // the loop counts 0x25 down to 0
        const u32 p = arr + 0x10 * u32(i);
        wr32(ram, p + 0x00, 0);
        wr32(ram, p + 0x04, 0);
        wr32(ram, p + 0x08, 0);
        wr32(ram, p + 0x0C, 0x3F800000);  // 1.0f, the swc1 in the bgez delay slot
    }
    const u32 side = u32(s32(s16(rd16(ram, F + 0x3C))));
    wr32(ram, 0x357BB8 + 4 * side, 0xC0000000);  // -2.0f
    wr32(ram, 0x357BC0 + 4 * side, 0xFFFFFFFF);  // -1
    wr32(ram, 0x357BC8 + 4 * side, 0xFFFFFFFF);  // -1
    return 0x357BC8;
}

u64 obj_list_stage_items_20ae10(std::span<u8> ram, u32 n, u32 items, u32 list, u32 out) {
    const u32 total = obj_list_items_collect_type3(ram, n, items, list);  // the jal 0x20AD70
    const u32 alloc = heap_alloc(ram, 2, total << 6, 0x10);  // the jal 0x213E70, tag 0x40058
    wr32(ram, 0x2C6EA0, alloc);  // the blez delay slot: the matrix pool base
    u64 v0 = alloc;
    for (s32 i = 0; i < s32(n); i++) {
        const u32 item = items + 0x80 * u32(i);
        v0 = rd32(ram, item + 0x58);
        if (v0 == 0)
            continue;  // the beql: s1-- rides only when taken
        const s32 r48 = s16(rd16(ram, item + 0x48));
        v0 = u64(s64(r48));  // the lh before the beq
        if (r48 == -1)
            continue;
        const u32 cur = rd32(ram, out);
        wr32(ram, cur, item);
        wr16(ram, cur + 4, 1);
        wr32(ram, out, cur + 8);  // the sw in the jal delay slot
        v0 = obj_list_collect_mats_20ac28(ram, item);  // the jal 0x20AC28 sets v0
    }
    return v0;
}

u64 obj_xform_inverse_20e720(std::span<u8> ram, u32 o, u32 out, u32 p, u32 sp) {
    vec::copy_m(ram, sp, o + 0x10);  // the jal 0x1D5990: the matrix at o+0x10
    for (u32 k = 0; k < 4; k++)      // the sqc2 vf0: the stale VU0 register (0 when fresh)
        wr32(ram, sp + 0x30 + 4 * k, 0);
    vec::rigid_inverse_to(ram, sp, sp);  // the jal 0x1D58F0
    for (u32 k = 0; k < 0x30; k += 4)    // the three sq zero
        wr32(ram, out + k, 0);
    vec::sub4_to(ram, sp + 0x40, o + 0x40, p);  // the jal 0x1D4D38
    vec::vec_mat_to(ram, out + 0x30, sp, sp + 0x40);  // the jal 0x1D5750
    wr32(ram, out + 0x3C, 0x3F800000);  // the four swc1 1.0f: the diagonal and row 3's w
    wr32(ram, out + 0x00, 0x3F800000);
    wr32(ram, out + 0x14, 0x3F800000);
    wr32(ram, out + 0x28, 0x3F800000);
    u8 blk[16];  // the lq/sq pair: o+0x40 takes the quad at p
    for (u32 k = 0; k < 16; k++) blk[k] = rd8(ram, p + k);
    const u64 r = rd64(ByteSpan(blk), 0);
    for (u32 k = 0; k < 16; k++) wr8(ram, o + 0x40 + k, blk[k]);
    return r;
}

u32 obj_find_slot_by_54(ByteSpan ram, u32 o, u32 key) {
    const s32 n = s32(rd32(ram, o + 0x28));
    for (s32 i = 0; i < n; i++) {
        const u32 e = rd32(ram, o + 0x30 + 4 * i);
        if (rd32(ram, e + 0x54) == key) return o + 0x30 + 4 * i;
    }
    return 0;
}

u32 obj_bbd_add10_48(std::span<u8> ram, u32 o) {
    wr32(ram, 0x1E3410C, o);  // the jal delay slot runs before the search
    const u32 e = obj_find_by_54(ram, o, 0xBBD);
    wr32(ram, e + 0x48, ee::add(rd32(ram, e + 0x48), 0x41200000));  // add.s f0, f0, 10.0
    return e;
}

u32 fighter_in_list_104(ByteSpan ram, u32 o, u32 v) {
    for (u32 i = 0; i < 3; i++)
        if (rd32(ram, o + 0x104 + 4 * i) == v) return 1;
    return 0;
}

s32 char_model_index(ByteSpan ram, u32 f) {
    const s32 id = s16(rd16(ram, f + 0x40));
    if (id == 0x12) return 7;
    if (id == 0x13) return 8;
    return id > 0x13 ? 0x13 : id;  // char_clamp (0x1A0378)
}

u32 char_model_record(ByteSpan ram, u32 f) {
    return 0x35B240 + 0x300 * u32(char_model_index(ram, f));
}

void flow_set_1cc9420(std::span<u8> ram, u32 i, u32 v) { wr32(ram, 0x1CC9420 + 4 * i, v); }

u32 flow_test_1cc9420(ByteSpan ram, u32 i) { return rd32(ram, 0x1CC9420 + 4 * i) != 0 ? 1u : 0u; }

void flow_set_1b3d7a8_pages(std::span<u8> ram, u32 a) {
    wr32(ram, 0x1B3D7A8, a >> 13);
    wr32(ram, 0x1B3D7AC, (a + 0x1A4000) >> 13);
    wr32(ram, 0x1B3D7B0, (a + 0x118000) >> 13);
    wr32(ram, 0x1B3D7B4, (a + 0x230000) >> 13);
    wr32(ram, 0x1B3D7B8, (a + 0x234000) >> 13);
}

void flow_init_1b3d7a8_3(std::span<u8> ram, u32 d8, u32 dc) {
    flow_set_1b3d7a8_pages(ram, 0);
    wr32(ram, 0x1B3D7DC, dc);
    wr32(ram, 0x1B3D7D8, d8);
    wr32(ram, 0x1B3D7D0, 0x11B);
}

void flow_init_1b3d7a8_e4(std::span<u8> ram) {
    flow_set_1b3d7a8_pages(ram, 0);
    wr32(ram, 0x1B3D7E4, 0x11B);
    wr32(ram, 0x1B3D7DC, 0x1FB);
    wr32(ram, 0x1B3D7D8, 0x1DB);
    wr32(ram, 0x1B3D7D0, 0x1DB);
}

u32 fighter_set_e6c_e70_e74(std::span<u8> ram, u32 f) {
    const u32 rec = rd32(ram, f + 0xC0);
    const s32 a3 = s32(rd32(ram, f + 0x334));
    const s32 frames = s32(rd8(ram, rec + 0x1C));  // the bnez delay slot, always runs
    const s32 cur = s16(rd16(ram, f + 0x94));
    if (a3 == 0) {
        const s32 d = frames - cur;
        if (d < 16) {
            s32 a = d + 1;  // the beqz delay slot
            if (s16(rd16(ram, f + 0x14A)) <= 0) a = cur;  // the movz, with a3 = 0
            if (a >= 2) {
                wr32(ram, f + 0xE74, 3);
                wr8(ram, f + 0x26E, 1);
                wr32(ram, f + 0xE70, u32(a) << 12);
                wr32(ram, f + 0xE6C, u32(a));
            }
        }
    }
    return rd8(ram, f + 0x26E);
}

u32 fighter_set_e6c_e70_e74_window(std::span<u8> ram, u32 f) {
    if (rd32(ram, f + 0x334) != 0 && rd8(ram, f + 0x178) != 3 &&
        s16(rd16(ram, f + 0x94)) < s16(rd16(ram, f + 0x322))) {
        const u32 rec = moveset_record(ram, f, rd16(ram, f + 0x328));  // the lhu delay slot
        const s32 cur = s16(rd16(ram, f + 0x94));
        const u32 cnt = u32(s16(rd16(ram, f + 0x322)) - cur + 1);
        wr32(ram, f + 0xE6C, cnt);
        wr32(ram, f + 0xE70, cnt << 12);
        const u32 c = rd32(ram, f + 0xC0);
        if (s32(rd8(ram, c + 0x31)) < cur) {  // the beql: the signed slt must hold
            const u32 b30 = rd8(ram, rec + 0x30);
            if (b30 != 0) {  // zero: the record has no slot-0x30 count, keep the window
                const s32 start = flow_reaction_start_frame_thunk(ram, f) + 1;
                if (start >= s32(b30) && s32(rd8(ram, rec + 0x31)) >= start) {
                    wr32(ram, f + 0xE6C, 0);
                    wr32(ram, f + 0xE70, 0);
                }
            }
        } else {
            wr32(ram, f + 0xE6C, 0);
            wr32(ram, f + 0xE70, 0);
        }
        wr32(ram, f + 0xE74, 2);
        wr8(ram, f + 0x26E, 1);
        return 1;
    }
    if (rd32(ram, f + 0xC4) != 0) {  // the shared tail of the three failed guards
        const u32 a = rd8(ram, f + 0x17B);
        wr32(ram, f + 0xE6C, a);
        wr32(ram, f + 0xE70, a << 12);
        wr32(ram, f + 0xE74, 2);
        wr8(ram, f + 0x26E, 1);
        return 1;
    }
    return rd8(ram, f + 0x26E);
}

void flow_init_1b3d7a8_c4(std::span<u8> ram) {
    flow_set_1b3d7a8_pages(ram, 0);
    wr32(ram, 0x1B3D7C4, 0x11B);
    wr32(ram, 0x1B3D7C8, 0x11B);
    wr32(ram, 0x1B3D7DC, 0x13B);
    wr32(ram, 0x1B3D7D8, 0x11B);
    wr32(ram, 0x1B3D7D0, 0x11B);
}

void flow_init_1b3d7a8_14(std::span<u8> ram) {
    flow_set_1b3d7a8_pages(ram, 0);
    wr32(ram, 0x1B3D7BC, 0x11B);
    wr32(ram, 0x1B3D7C0, 0x15B);
    for (const u32 off : {0x1Cu, 0x20u, 0x24u, 0x28u, 0x2Cu, 0x30u, 0x38u})
        wr32(ram, 0x1B3D7A8 + off, 0x1DB);
    wr32(ram, 0x1B3D7DC, 0x1FB);
}

void flow_project_2215c0(std::span<u8> ram, u32 p, u32 out, u32 sp) {
    u32 m = camera_slot_80_ptr(0); // the jal 0x216670(0)
    if (wide_x != 1) { // read by the computer's player: from the console's matrix
        vec::Mat console;
        for (u32 k = 0; k < 16; k++)
            console[k / 4].v[k % 4] = console_screen[k];
        vec::store(ram, sp & ~15u, vec::vec_mat(console, vec::load(ByteSpan(ram), p & ~15u)));
    } else {
        vec::vec_mat_to(ram, sp, m, p); // the jal 0x1D5750(sp, m, p)
    }
    // the jal 0x1D4DF8(sp+0x10, sp, f12 = the 4th word of the product)
    vec::div_w_to(ram, sp + 0x10, sp, rd32(ram, sp + 0xC));
    wr32(ram, out + 0x0, u32(ee::to_int(rd32(ram, sp + 0x10)) - 0x6C0));
    wr32(ram, out + 0x4, u32(ee::to_int(rd32(ram, sp + 0x14)) - 0x720));
    wr32(ram, out + 0x8, u32(ee::to_int(rd32(ram, sp + 0x18))));
    wr32(ram, out + 0xC, 0);
}

u32 flow_lorenz_step(std::span<u8> ram, u32 p) {
    const u32 x = rd32(ram, p + 0x48), y = rd32(ram, p + 0x4C), z = rd32(ram, p + 0x50);
    const u32 dt = rd32(ram, 0x354F68), beta = rd32(ram, 0x354F6C);
    // Every read happens before the first store (0x1B1B24), so each output is a pure
    // expression of the inputs. The (x' + 40)/80 at 0x1B1B38 is the f0 return value:
    // the caller 0x1B1B50 stores that f0 into its history array without reloading it.
    const u32 nx = ee::add(x, ee::mul(ee::mul(ee::sub(y, x), 0x41200000u), dt));
    wr32(ram, p + 0x48, nx);
    wr32(ram, p + 0x4C,
         ee::add(y, ee::mul(ee::sub(ee::mul(x, ee::sub(0x41E00000u, z)), y), dt)));
    wr32(ram, p + 0x50, ee::add(z, ee::mul(ee::sub(ee::mul(x, y), ee::mul(z, beta)), dt)));
    return ee::div(ee::add(nx, 0x42200000u), 0x42A00000u);
}

u32 flow_lorenz_history_tick(std::span<u8> ram, u32 p) {
    const u32 n4 = rd32(ram, p + 4) + 1;  // the bltz delay slot stores this on every path
    wr32(ram, p + 4, n4);
    const s32 n = s32(rd32(ram, p + 0x40));
    const u32 idx = rd32(ram, p + 0x44);
    u32 out = 0;  // f0 starts at 0.0f (the mtc1 $zero, $f0), so n = 0 stores 0.0f
    if (n < 0) {
        const u32 m = u32(-n);
        if (const u32 rem = n4 % m; rem == 0) {  // the idiv + bnel
            wr32(ram, p + 0x58, rd32(ram, p + 0x54));
            out = flow_lorenz_step(ram, p);
            wr32(ram, p + 0x54, out);  // the jal delay slot
        } else {  // the bnel delay slot loaded f3 = p+0x54 before the jump
            const u32 f3 = rd32(ram, p + 0x54);
            const u32 frac = ee::div(ee::from_int(s32(rem)), ee::from_int(s32(m)));
            out = ee::add(f3, ee::mul(ee::sub(f3, rd32(ram, p + 0x58)), frac));
        }
    } else {
        for (u32 i = 0; i < u32(n); i++)  // the loop reloads p+0x40 each pass; the step never writes it
            out = flow_lorenz_step(ram, p);
    }
    wr32(ram, p + 0x5C + 4 * idx, out);
    const s32 nxt = s32(idx) + 1;  // the slti 0x400 wrap
    wr32(ram, p + 0x44, u32(nxt < 0x400 ? u32(nxt) : 0u));
    return u32(nxt < 0x400 ? u32(nxt) : 0u);  // v0 = the final lw p+0x44
}

u32 flow_tick_lorenz_records(std::span<u8> ram) {
    for (u32 i = 0; i < 3; i++) {  // the bnel loop, three passes
        const u32 p = 0x3580F0u + 0x1060 * i;
        if (rd32(ram, p) != 0) flow_lorenz_history_tick(ram, p);
    }
    return 0;  // the bnel is not taken on the last pass, so its mult delay slot is discarded
}

u32 flow_sin_lerp(ByteSpan ram, u32 x, u32 y, u32 z) {
    const u32 half = 0x3F000000u;  // the lui 0x3F00 / mtc1 before the call
    const u32 c = sdk::sinf(ee::add(ee::mul(x, rd32(ram, 0x35573C)), rd32(ram, 0x355740)));
    const u32 d = ee::mul(ee::sub(z, y), half);  // the jal delay slot
    return ee::add(ee::mul(d, ee::sub(0x3F800000u, c)), y);
}

void flow_set_1cc9060_1(std::span<u8> ram, u32 i) { wr32(ram, 0x1CC9060 + 4 * i, 1); }

u32 camera_slot_ptr(u32 slot) { return 0x1CC96B0 + 0x150 * slot; }

u32 camera_slot_focal_ptr(u32 slot) { return 0x1CC96F0 + 0x150 * slot; }

u32 camera_slot_80_ptr(u32 slot) { return 0x1CC9730 + 0x150 * slot; }

void view_record_build(std::span<u8> ram, u32 p) {
    zero_64(ram, p);
    zero_64(ram, p + 0x40);
    for (u32 i = 0; i < 3; i++) { // the table words are re-read on every pass
        const u32 a = rd32(ram, 0x1B21774), b = rd32(ram, 0x1B21778);
        for (u32 k = 0; k < 16; k++)
            ram[((p + 16 * i) & ~15u) + k] = ram[((a + 16 * i) & ~15u) + k];
        for (u32 k = 0; k < 16; k++)
            ram[((p + 0x40 + 16 * i) & ~15u) + k] = ram[((b + 16 * i) & ~15u) + k];
    }
    vec::transpose_to(ram, p, p); // the jal 0x1D58A8
    const u32 c = rd32(ram, 0x1B21780);
    for (u32 k = 0; k < 16; k++) ram[((p + 0x70) & ~15u) + k] = ram[(c & ~15u) + k];
}

u32 camera_result_float(ByteSpan ram, u32 i) { return rd32(ram, 0x1CC9620 + 0x150 * i + 0x70); }

u32 flow_get_1cc9620_34(ByteSpan ram, u32 i) { return rd32(ram, 0x1CC9620 + 0x150 * i + 0x34); }

u32 flow_get_1cc9620_64(ByteSpan ram, u32 i) { return rd32(ram, 0x1CC9620 + 0x150 * i + 0x64); }

void flow_set_1cc9660_pair_word_f(std::span<u8> ram, u32 pa, u32 pb, u32 w, u32 f) {
    for (u32 k = 0; k < 4; k++)
        wr32(ram, 0x1CC9660 + 4 * k, rd32(ByteSpan(ram), (pa & ~15u) + 4 * k));
    for (u32 k = 0; k < 4; k++)
        wr32(ram, 0x1CC9670 + 4 * k, rd32(ByteSpan(ram), (pb & ~15u) + 4 * k));
    wr32(ram, 0x1CC9680, w);
    wr32(ram, 0x1CC9684, f);
}

void camera_slot_10_copy(std::span<u8> ram, u32 dst, u32 i) {
    const u32 src = (0x1CC9630 + 0x150 * i) & ~15u;  // lq/sq ignore the low 4 bits
    for (u32 k = 0; k < 4; k++)
        wr32(ram, (dst & ~15u) + 4 * k, rd32(ram, src + 4 * k));
}

void camera_slot_660_copy(std::span<u8> ram, u32 dst, u32 i) {
    const u32 src = (0x1CC9660 + 0x150 * i) & ~15u;
    for (u32 k = 0; k < 4; k++)
        wr32(ram, (dst & ~15u) + 4 * k, rd32(ram, src + 4 * k));
}

void camera_slot_640_copy(std::span<u8> ram, u32 dst, u32 i) {
    const u32 src = (0x1CC9640 + 0x150 * i) & ~15u;
    for (u32 k = 0; k < 4; k++)
        wr32(ram, (dst & ~15u) + 4 * k, rd32(ram, src + 4 * k));
}

void camera_slot_670_copy(std::span<u8> ram, u32 dst, u32 i) {
    const u32 src = (0x1CC9670 + 0x150 * i) & ~15u;
    for (u32 k = 0; k < 4; k++)
        wr32(ram, (dst & ~15u) + 4 * k, rd32(ram, src + 4 * k));
}

void flow_set_1cc98c0_quads_f(std::span<u8> ram, u32 p, u32 q, u32 f) {
    const u32 a = p & ~15u, b = q & ~15u;  // lq/sq ignore the low 4 bits
    for (u32 k = 0; k < 4; k++) {
        wr32(ram, 0x1CC98C0 + 4 * k, rd32(ram, a + 4 * k));
        wr32(ram, 0x1CC98D0 + 4 * k, rd32(ram, b + 4 * k));
    }
    wr32(ram, 0x1CC98E0, f);
}

void bone_world_pos_copy(std::span<u8> ram, u32 dst, u32 f, u32 bone) {
    const u32 skel = rd32(ram, rd32(ram, f + 0xF08) + 0x18C);
    const u32 src = (skel + 0x90 * bone + 0x70) & ~15u;  // lq/sq ignore the low 4 bits
    for (u32 k = 0; k < 4; k++)
        wr32(ram, (dst & ~15u) + 4 * k, rd32(ram, src + 4 * k));
}

u32 pass_lt_280(u32 v) { return v < 0x280 ? v : 0; }

u32 set_if_unset_14(std::span<u8> ram, u32 p, u32 v) {
    if (rd32(ram, p + 0x14) == 0) {
        wr32(ram, p + 0x18, v);
        wr32(ram, p + 0x1C, 0);  // sd stores the full register; the hook's u32 zero-extends
        wr32(ram, p + 0x14, 1);
    }
    return 1;
}

u32 flow_tag_entries_3180b(std::span<u8> ram, u32 T) {
    const s32 n = s32(rd32(ram, T + 0xC));
    if (n <= 0)
        return u32(n);  // the early exit returns the count
    u32 block = T + 0x60;
    s32 v0 = n;
    for (;;) {
        const s32 cnt = s32(rd32(ram, block + 0xC));
        const s32 s3 = v0 - 1;  // the blez delay slot
        for (s32 j = 0; j < cnt; j++)  // the entries, fed through the jal 0x236D98
            set_if_unset_14(ram, rd32(ram, block + 0x18 + 0x10 * u32(j)), 0x0003180B);
        s32 v1 = s32(rd32(ram, block));
        u32 a0 = rd32(ram, block + 8);  // the blez v1 delay slot
        for (; v1 > 0; v1--)  // the chain walk; its end is the next block
            a0 = a0 + 16 * rd32(ram, a0 + 4) + 0x30;
        v0 = s3;
        if (s3 <= 0)
            return 0;
        block = a0;
    }
}

s32 flow_reaction_start_frame(std::span<u8> ram, u32 f) {
    const u32 c = rd16(ram, f + 0x324) & 0x3C00;
    if (c == 0x400)
        return s32(s16(rd16(ram, f + 0x322)));
    if (c != 0x800)
        return 0;
    const u32 s = rd16(ram, f + 0x326), lo = s & 0xFF;
    const s32 fr = s16(rd16(ram, f + 0x322));
    if (s & 0x1000)
        return s32(s16(fr + s32(lo)));
    if (s & 0x2000)
        return s32(s16(fr - s32(lo)));
    const s32 d = s32(rd16(ram, f + 0x9C)) - s32(rd16(ram, f + 0x94));
    if (s & 0x4000)
        return s32(s16(fr + d + s32(lo)));
    if (s & 0x8000)
        return s32(s16(fr + d - s32(lo)));
    return s32(lo);
}

s32 flow_reaction_start_frame_thunk(std::span<u8> ram, u32 f) {
    return flow_reaction_start_frame(ram, f);  // the jal 0x1A0A10
}

u32 flow_set_2e0f60_pair_tag_54_7(std::span<u8> ram, u32 a0, u32 a1) {
    wr32(ram, 0x2E0F60, a0);
    wr32(ram, 0x2E0F64, a1);
    const u32 found = obj_find_by_54(ByteSpan(ram), a1, 7);  // the jal 0x2358F8
    flow_tag_entries_3180b(ram, found);  // the jal 0x236CD8
    return slot_1c_eq3(ByteSpan(ram), 0x6B);  // the jal 0x201A88
}

void flow_recip_58_after_adds(std::span<u8> ram, u32 a) {
    const s32 n = s32(rd32(ram, a + 0x1C));
    const u32 base = rd32(ram, a + 0x24);  // the blez delay slot
    for (s32 i = 0; i < n; i++)  // the zeroing pass
        wr32(ram, base + 0x60 * u32(i) + 0x58, 0);
    const s32 m = s32(rd32(ram, a + 0x28));
    u32 list = rd32(ram, a + 0x2C);  // the blez delay slot
    for (s32 j = 0; j < m; j++) {
        const u32 add = rd32(ram, rd32(ram, a + 4) + 8);  // the float, re-read per entry
        for (u32 k : {0u, 4u}) {  // the two objects of the entry
            const u32 p = rd32(ram, list + k);
            wr32(ram, p + 0x58, ee::add(rd32(ram, p + 0x58), add));
        }
        list += 0x10;
    }
    for (s32 i = 0; i < n; i++) {  // 0.5f / x
        const u32 at = base + 0x60 * u32(i) + 0x58;
        wr32(ram, at, ee::div(0x3F000000, rd32(ram, at)));
    }
}

void flow_round_close_2693f0(std::span<u8> ram, u32 p0, u32 p1, u32 sp,
                             const RoundCloseHooks& h) {
    const u32 rec = rd32(ram, 0x2DFBBC);  // the round object's current state record
    if (rec != 0x2DFC44 && rec != 0x2DFC84)
        return;  // the gate at 0x269438 exits; the return is residue
    store_u16_u32_u16(ram, sp, 4, 0x30, 0x10);  // the jal 0x267498: the stack record
    const u32 o = rd32(ram, 0x2DFBB8);  // s0, re-read after the call
    const u32 slot = add_scale64_mod_slot(ram, o);  // the jal 0x267730
    const u32 args[3] = {o + u32(s32(s16(rd16(ram, o + 0x20)))), slot, sp};
    h.call(ram, rd32(ram, o + 0x24), args, 3);  // the jalr: the state handler
    half_float_record_fill(ram, sp, p0);  // the jal 0x26A9C0 pair
    half_float_record_fill(ram, sp, p1);
}

void flow_round_message(std::span<u8> ram, u32 p0, u32 p1, u32 sp, const RoundCloseHooks& h) {
    if (rd32(ram, 0x2DFBBC) != 0x2DFC18)
        return;  // the gate: no message unless the state record is R+0x60
    store_u16_u32_u16(ram, sp, 4, 0x30, 0x10);  // the jal 0x267498: the header record
    round_message_record_fill(ram, sp, p0);     // the jal 0x26A8C8 pair
    round_message_record_fill(ram, sp, p1);
    const u32 o = rd32(ram, 0x2DFBB8);  // s0, re-read after the fills
    const u32 slot = add_scale64_mod_slot(ram, o);  // the jal 0x267730
    const u32 args[3] = {o + u32(s32(s16(rd16(ram, o + 0x18)))), slot, sp};
    h.call(ram, rd32(ram, o + 0x1C), args, 3);  // the jalr: the state handler
}

void flow_angle16_rot_matrix(std::span<u8> ram, u32 angle, u32 out) {
    const u32 a = angle & 0xFFFF;
    const bool small = a <= 0x7FFF;  // the sltu/bnez pair, twice
    const u32 sin_in = small ? ee::mul(rd32(ram, 0x355510), ee::from_int(s32(a)))
                             : ee::mul(ee::from_int(s32(a) - 0x10000), rd32(ram, 0x355514));
    const u32 cos_in = small ? ee::mul(rd32(ram, 0x355518), ee::from_int(s32(a)))
                             : ee::mul(ee::from_int(s32(a) - 0x10000), rd32(ram, 0x35551C));
    const u32 s = sdk::sinf(sin_in);  // the jal 0x297B30
    const u32 c = sdk::cosf(cos_in);  // the jal 0x297988
    wr32(ram, out + 0x04, s);
    wr32(ram, out + 0x3C, 0x3F800000u);  // 1.0f
    wr32(ram, out + 0x10, ee::neg(s));
    wr32(ram, out + 0x14, c);
    wr32(ram, out + 0x00, c);
    for (const u32 off : {0x08u, 0x0Cu, 0x18u, 0x1Cu, 0x20u, 0x24u, 0x2Cu, 0x30u, 0x34u, 0x38u})
        wr32(ram, out + off, 0);
    wr32(ram, out + 0x28, 0x3F800000u);  // 1.0f
}

void zero3_set_one_f(std::span<u8> ram, u32 p) {
    wr32(ram, p, 0);
    wr32(ram, p + 0xC, 0x3F800000);  // 1.0f
    wr32(ram, p + 4, 0);
    wr32(ram, p + 8, 0);
}

u32 flow_addr_31cc00(u32 i) { return 0x31CC00 + 0x28 * i; }

u32 flow_addr_31d1e4(u32 i, u32 j) { return 0x31D1E4 + 0x14 * i + 8 * j; }

u32 flow_rand_u16_pick(std::span<u8> ram, u32 i, u32 j) {
    const u32 idx = s32(i) < 7 ? i : rd32(ram, rd32(ram, 0x1CCA8D0) + 0x10);
    const u32 p = flow_addr_31d1e4(idx, j != 0 ? 1u : 0u);  // the jal 0x226E10
    const u32 r = sdk::rand_lcg(ram);                       // the jal 0x2A2538
    const s32 scaled = (s32(rd32(ram, p)) * (r & 0xFF)) >> 8;  // the mult, then the sra
    return rd16(ram, rd32(ram, p + 4) + u32(scaled) * 2);
}

u32 flow_eq_0_1_3(ByteSpan ram, u32 a0) {
    if (a0 == 1) return 1;
    if (s32(a0) < 2) {
        if (a0 != 0) return 0;  // negative a0
        if (flow_mode(ram) == 6) return 1;
        flow_mode(ram);         // the second read, result ignored
        return 1;
    }
    return a0 == 3 ? 1u : 0u;
}

u32 flow_rand_u16_row(std::span<u8> ram, u32 group) {
    const u32 pick = (sdk::rand_lcg(ram) & 0xFF) >> 6;  // the andi, then the delay-slot srl
    const u32 row = s32(group) < 7 ? group : rd32(ram, rd32(ram, 0x1CCA8D0) + 0x10);
    return rd16(ram, 0x31B6D0u + row * 12u + pick * 2u);
}

void quad40_set_word1_f(std::span<u8> ram, u32 p, u32 f) {
    wr32(ram, ((p + 0x40) & ~15u) + 4, f);  // lq/sq ignore the low 4 bits
}

u32 flow_get_1d40e80(ByteSpan ram, u32 i) {
    return rd32(ram, 0x1D40E80 + 4 * (i < 3 ? i : 0));  // movz zeroes i ≥ 3
}

void flow_set_1d40e80_if_lt(std::span<u8> ram, u32 p, u32 i) {
    i = i < 3 ? i : 0;  // the same movz clamp
    // The three compared bases, built as lui/addiu then or 0x20000000 (the uncached mirror).
    static constexpr u32 kBase[3] = {0x21CF6E80u, 0x21D00E80u, 0x21D40E80u};
    if (p < kBase[i]) wr32(ram, 0x1D40E80 + 4 * i, p);  // the store goes through the mirror
}

u32 scene_transform_addr(ByteSpan ram, u32 side) {
    return rd32(ram, rd32(ram, 0x2A9420 + 4 * side) + 0xF10) + 0x1010;
}

void fighter_copy_e00_630_pos_674(std::span<u8> ram, u32 f) {
    const u32 src = (f + 0xE00) & ~15u, dst = (f + 0x630) & ~15u;  // lq/sq ignore the low 4 bits
    for (u32 k = 0; k < 4; k++)
        wr32(ram, dst + 4 * k, rd32(ram, src + 4 * k));
    wr32(ram, f + 0x67C, rd32(ram, f + 0x8));
    wr32(ram, f + 0x674, rd32(ram, f + 0x0));
    wr32(ram, f + 0x678, rd32(ram, f + 0x4));
}

void fighter_pos_delta_640(std::span<u8> ram, u32 f) {
    vec::sub4_to(ram, f + 0x640, f + 0xE00, f + 0x630);
    fighter_copy_e00_630_pos_674(ram, f);
}

void copy_e00_to_538(std::span<u8> ram, u32 f) {
    wr32(ram, f + 0x538, rd32(ram, f + 0xE00));
    wr32(ram, f + 0x53C, rd32(ram, f + 0xE04));
    wr32(ram, f + 0x540, rd32(ram, f + 0xE08));
}

void copy_e00_to_4b4_points(std::span<u8> ram, u32 f) {
    wr32(ram, f + 0x534, 0x42C80000u);  // 100.0f
    for (u32 k = 0; k < 8; k++)
        for (u32 j = 0; j < 3; j++)
            wr32(ram, f + 0x4B4 + 0x10 * k + 4 * j, rd32(ram, f + 0xE00 + 4 * j));
    wr32(ram, 0x35784C, 0);
}

void fighter_reset_e00_copies(std::span<u8> ram, u32 f) {
    for (const u32 o : {0x650u, 0x658u, 0x654u}) wr32(ram, f + o, 0);  // mtc1 $zero: +0.0f
    const u32 src = (f + 0xE00) & ~15u;  // lq/sq ignore the low 4 address bits
    for (u32 k = 0; k < 4; k++)
        wr32(ram, ((f + 0x630) & ~15u) + 4 * k, rd32(ram, src + 4 * k));
    for (u32 s = 0; s < 6; s++)  // the six slots at f+0x5B0, source re-read every pass
        for (u32 k = 0; k < 4; k++)
            wr32(ram, ((f + 0x5B0 + 16 * s) & ~15u) + 4 * k, rd32(ram, src + 4 * k));
    for (const u32 o : {0x6B0u, 0x6B8u, 0x6B4u}) wr32(ram, f + o, 0);
    copy_e00_to_4b4_points(ram, f);
    copy_e00_to_538(ram, f);
}

u32 obj_word_by_index_or_8(ByteSpan ram, u32 o, u32 i) {
    return rd8(ram, o + 0x11) == 1 ? rd32(ram, o + 8) : rd32(ram, o + 4 * i + 0x40);
}

u32 obj_addr_if_4_set(ByteSpan ram, u32 o) {
    return rd32(ram, o + 4) == 0 ? 0 : o + rd16(ram, o + 0xC) + rd32(ram, o + 8);
}

u32 obj_addr_sum_if_11_gt_i(ByteSpan ram, u32 o, u32 i) {
    const s32 b = s32(rd8(ram, o + 0x11));
    if (b < s32(i) + 1) return 0;  // the original's slt against i + 1
    u32 a = o + rd16(ram, o + 0xC);
    if (b == 1 || s32(i) <= 0) return a;
    for (u32 k = 0; k < i; k++) a += rd32(ram, o + 0x40 + 4 * k);
    return a;
}

u32 obj_addr_walk_if_6_gt_i(ByteSpan ram, u32 o, u32 i) {
    const s32 n = s32(i);
    if (s64(rd16(ram, o + 6)) < s64(n) + 1) return 0;  // the original's slt against i + 1
    u32 a = rd8(ram, o + 5) ? ((o + 0x8F) & ~0x7Fu) : ((o + 0x1F) & ~0xFu);
    for (s32 k = 0; k < n; k++) a += rd32(ram, a);
    return a;
}

u32 obj_collect_type3_68(std::span<u8> ram, u32 x, u32 dst, u32 cap) {
    u32 n = 0;
    for (u32 blk = rd32(ram, x + 0x68) + 0xC; blk != 0; blk = rd32(ram, blk + 4)) {
        const s32 count = s32(rd32(ram, blk));  // blez: a non-positive count skips the block
        if (count <= 0) continue;
        for (s32 i = 0; i < count; i++) {  // every path through the entry loop drops a3 by 1
            const u32 e = blk + 8 + 8 * u32(i);
            if (rd32(ram, e) != 3) continue;  // the bnel against t2 = 3
            const u32 v = rd32(ram, e + 4);
            if (v != 0 && s32(n) < s32(cap)) wr32(ram, dst + 4 * n++, v);  // slt + beql
        }
    }
    return n;
}

u32 obj_resolve_self_rel_34_64(std::span<u8> ram, u32 o) {
    // All seven fields are read before any is written back.
    const u32 f34 = rd32(ram, o + 0x34), f3c = rd32(ram, o + 0x3C), f44 = rd32(ram, o + 0x44),
            f4c = rd32(ram, o + 0x4C), f54 = rd32(ram, o + 0x54), f5c = rd32(ram, o + 0x5C),
            f64 = rd32(ram, o + 0x64);
    const auto rel = [&](u32 f) { return f != 0 ? o + f : 0u; };  // the addu + movz pair
    wr32(ram, o + 0x3C, rel(f3c));  // the store order of the original
    wr32(ram, o + 0x34, rel(f34));
    wr32(ram, o + 0x64, rel(f64));
    wr32(ram, o + 0x44, rel(f44));
    wr32(ram, o + 0x4C, rel(f4c));
    wr32(ram, o + 0x54, rel(f54));
    wr32(ram, o + 0x5C, rel(f5c));
    return rel(f64);  // v0 = the +0x64 temporary
}

void obj_load_rig_list(std::span<u8> ram, u32 dst) {
    const u32 blk = block_1b348e0_ptr();  // the jal 0x20F908 → 0x1B348E0
    const u32 count = rd32(ram, blk);
    u32 src = rd32(ram, blk + 0x10);
    wr32(ram, dst + 0x80, count);
    wr32(ram, dst + 0x84, 0);        // the blez delay slot: runs even when the branch is taken
    if (s32(count) <= 0) return;     // the blez
    for (u32 i = 0;; i++) {
        const u32 p = rd32(ram, src);            // the source element pointer
        wr32(ram, dst + 4 * i, rd32(ram, p));    // its first word, copied over
        wr32(ram, dst + 0x40 + 4 * i, 0);        // the rig array slot, cleared
        src += 4;
        if (s32(i + 1) >= s32(rd32(ram, dst + 0x80))) break;  // the count is re-read
    }
    obj_set_byte_in_rig_slots(ram, dst, rd32(ram, 0x3569DC));  // the jal 0x20E3E8
}

void rig_list_append(std::span<u8> ram, u32 dst, u32 v) {
    const u32 n = rd32(ram, dst + 0x84);
    if (s32(n) < s32(rd32(ram, dst + 0x80))) {  // the slt
        wr32(ram, dst + 0x40 + 4 * n, v);
        wr32(ram, dst + 0x84, n + 1);
    }
}

void obj_set_byte_in_rig_slots(std::span<u8> ram, u32 arr, u32 byte) {
    u32 count = rd32(ram, arr + 0x80);
    if (s32(count) <= 0) return;  // the blez
    for (u32 i = 0; s32(i) < s32(count); i++) {  // the slt against the (reloaded) count
        const u32 entry = rd32(ram, arr + 0x40 + 4 * i);
        if (entry == 0) continue;
        const u32 n0 = rd16(ram, rd32(ram, entry + 0xF0C) + 0x18);
        if (n0 == 0) continue;
        // The store base comes from the arr+0x00 array (the addu $v1, $t2, $v1 without the
        // +0x40) and advances by 0xC0 per round; it is never re-derived.
        u32 a3 = rd32(ram, arr + 4 * i);
        for (u32 k = 0;;) {
            stage_object_show(ram, a3, u8(byte));
            k++;
            // The loop condition re-reads the entry pointer and the rig count each round.
            const u32 e = rd32(ram, arr + 0x40 + 4 * i);
            if (s32(k) >= s32(rd16(ram, rd32(ram, e + 0xF0C) + 0x18))) break;  // the slt
            a3 += 0xC0;
        }
        count = rd32(ram, arr + 0x80);  // reloaded in the branch delay slot after the inner loop
    }
}

u32 slot_1c_eq3(ByteSpan ram, u32 i) { return rd32(ram, 0x2C1148 + 0x54 * i + 0x1C) == 3; }

u32 flow_progress_357c34(std::span<u8> ram, s32 a0) {
    const auto decode = [](s32 v) {  // the bltz/mtc1/cvt pattern, as in body.cpp's progress
        if (v >= 0) return ee::from_int(v);
        const u32 x = ee::from_int(s32((u32(v) >> 1) | (u32(v) & 1)));  // the srl + andi + or
        return ee::add(x, x);
    };
    const u32 f0 = decode(a0);
    const u32 f1 = ee::sub(f0, decode(s32(rd32(ram, 0x1E346FC))));
    const u32 res = ee::div(ee::mul(rd32(ram, 0x1E346F8), f1), f0);
    wr32(ram, 0x357C34, res);  // the swc1 riding the jal delay slot
    return slot_1c_eq3(ram, 0x6B);  // the jal 0x201A88
}

u32 slot_48_zero_1c_in_3_4(ByteSpan ram, u32 i) {
    const u32 s = 0x2C1148 + 0x54 * i;  // the mult by 0x54
    if (rd32(ram, s + 0x48) != 0) return 0;
    return rd32(ram, s + 0x1C) - 3 < 2;  // the addiu -3 + sltiu: state 3 or 4
}

u32 slots_all_48_zero_1c_in_3_4(ByteSpan ram) {
    for (u32 i = 0; i < 120; i++)  // the slti 0x78
        if (slot_48_zero_1c_in_3_4(ram, i) == 0) return 0;
    return 1;
}

u32 slot_107_eq3(ByteSpan ram) { return slot_1c_eq3(ram, 107); }

void slot_set_10_30_and_1c_20_3(std::span<u8> ram, u32 i, u32 a1, u32 a2) {
    const u32 s = 0x2C1148 + 0x54 * i;
    wr32(ram, s + 0x1C, 3);
    wr32(ram, s + 0x10, a1);
    wr32(ram, s + 0x30, a2);
    wr32(ram, s + 0x20, 3);
}

void obj_list_find_60_set_58(std::span<u8> ram, u32 o, u32 list) {
    const s32 key = s32(rd32(ram, o + 0x58));
    if (key == -1) {
        wr32(ram, o + 0x58, 0);
        return;
    }
    const s32 count = s32(rd32(ram, list + 0x50));
    u32 p = rd32(ram, list + 0x54);
    for (s32 n = count; n > 0; n--, p += 0x70)
        if (s32(rd32(ram, p + 0x60)) == key) {
            wr32(ram, o + 0x58, p);
            return;
        }
    wr32(ram, o + 0x58, 0);
}

void obj_list_60_collect_8(std::span<u8> ram, u32 count, u32 items, u32 list, u32 out) {
    if (s32(count) <= 0)
        return;
    u32 o = items;
    for (u32 n = count;;) {
        obj_list_find_60_set_58(ram, o, list); // the jal 0x20ABE0
        if (rd32(ram, o + 0x58) != 0 && s16(rd16(ram, o + 0x48)) != -1) {
            const u32 p = rd32(ram, out);
            wr32(ram, p, o);
            wr16(ram, p + 4, 0);
            wr32(ram, out, rd32(ram, out) + 8);
        }
        if (--n == 0)
            break;
        o += 0x60;
    }
}

u32 obj_list_items_collect_type3(std::span<u8> ram, u32 count, u32 items, u32 list) {
    if (s32(count) <= 0)
        return 0;
    u32 total = 0, o = items;
    for (;;) {
        obj_list_find_60_set_58(ram, o, list); // the jal 0x20ABE0
        const u32 a0 = rd32(ram, o + 0x58);
        // The beql delay slot (the counter drop) runs on the taken path; the not-taken
        // paths drop it at 0x20ADDC — every path consumes exactly one count.
        if (a0 != 0 && s16(rd16(ram, o + 0x48)) != -1)
            total += obj_collect_type3_68(ram, a0, rd32(ram, o + 0x70) + 0x40, 3);
        count--;
        if (s32(count) <= 0) // the bgtz
            break;
        o += 0x80; // the bgtz delay slot
    }
    return total;
}

void record_kind_slot_set(std::span<u8> ram, u32 which, u32 index) {
    if (s32(which) < 0)
        return; // the bltz returns the caller's v0
    const u32 kind = rd32(ram, 0x31A1E8 + 16 * index + 8);
    if (kind >= 4)
        return; // the slti/beqz gate returns 1
    switch (which) {
    case 0:
        wr32(ram, 0x1CC9A28 + 4 * kind, index);
        break;
    case 1:
        wr32(ram, 0x1CC9A38 + 4 * kind, index);
        break;
    case 2:
        wr32(ram, 0x1CC9A28 + 4 * kind, index); // the sw at 0x2205F0
        wr32(ram, 0x1CC9A38 + 4 * kind, index); // its jr delay slot
        break;
    default:
        break; // which >= 3 stores nothing
    }
}

u32 flow_walk_link_236848(std::span<u8> ram, u32 nodes, u32 list) {
    s32 outer = s32(rd32(ram, nodes + 0xC));
    u32 a1 = list + 0x60, a0 = nodes + 0x60;
    if (outer <= 0)
        return 0; // the bltz returns the caller's v0
    u32 v0 = 0;
    for (;;) {
        v0 = a1 + 0x10;
        const s32 cnt = s32(rd32(ram, a0));
        wr32(ram, a0 + 4, v0);
        a0 = rd32(ram, a0 + 8);
        u32 p = rd32(ram, a1 + 8);
        outer--;
        a1 = rd32(ram, a1);
        for (s32 i = cnt; i > 0; i--) { // the node walk
            v0 = (rd32(ram, a0 + 4) << 4) + 0x30;
            a0 += v0;
        }
        for (s32 m = s32(a1); m > 0; m--) { // the p walk
            const u32 s = (rd32(ram, p + 4) << 4) + 0x30;
            p += s;
            v0 = s;
        }
        if (outer <= 0)
            break;
        a1 = p;
    }
    return v0;
}

void obj_list_collect_sort_apply(std::span<u8> ram) {
    const u32 s1 = rd32(ram, 0x2C6E88);
    const u32 s2 = flow_get_1b33b08(ram, 2);
    const u32 s0 = block_1b21640_ptr();
    if (s1 == 0 || s2 == 0)
        return;
    wr32(ram, s0, s0 + 4);  // an empty list: the cursor starts at the record area
    obj_list_60_collect_8(ram, rd32(ram, s1 + 0x34), rd32(ram, s1 + 0x38), s2, s0);
    obj_list_stage_items_20ae10(ram, rd32(ram, s1 + 0x3C), rd32(ram, s1 + 0x40), s2, s0);
    sort_records_by_48(ram, s0);
    obj_list_set_5d_1d(ram, s0);
}

void obj_list_set_5d_1d(std::span<u8> ram, u32 a) {
    const u32 end = rd32(ram, a);
    for (u32 e = a + 4; e != end; e += 8) {
        const u32 o = rd32(ram, e);
        wr8(ram, o + 0x5D, 3);
        const u32 q = rd32(ram, rd32(ram, o + 0x58) + 0x6C);
        wr8(ram, q + 0x1D, s16(rd16(ram, e + 4)) == 1 ? 1 : 0);  // the beq $a1, 1 path
    }
}

void obj_list_copy_50(std::span<u8> ram, u32 dst, u32 src) {
    const u32 count = rd32(ram, src);
    wr32(ram, dst, count);
    const u32 bytes = count * 0x50;  // the mult; 0 copies nothing
    for (u32 o = 0; o < bytes; o++) wr8(ram, dst + 0x10 + o, rd8(ram, src + 0x10 + o));
}

void obj_50_bit7_set(std::span<u8> ram, u32 o, u32 on) {
    const u32 v = rd32(ram, o + 0x50);
    wr32(ram, o + 0x50, on != 0 ? v | 0x80u : v & ~0x80u);
}

void obj_50_bit11_set(std::span<u8> ram, u32 o, u32 on) {
    const u32 v = rd32(ram, o + 0x50);
    wr32(ram, o + 0x50, on != 0 ? v | 0x800u : v & ~0x800u);
}

void obj_50_bit1_set(std::span<u8> ram, u32 o, u32 on) {
    const u32 v = rd32(ram, o + 0x50);
    wr32(ram, o + 0x50, on != 0 ? v | 2u : v & ~2u);
}

void obj_50_bit8_set_f2(std::span<u8> ram, u32 o, u32 on, u32 f12, u32 f13) {
    const u32 v = rd32(ram, o + 0x50);
    wr32(ram, o + 0x50, on != 0 ? v | 0x100u : v & ~0x100u);
    wr32(ram, o + 0x54, f12);
    wr32(ram, o + 0x58, f13);
}

void obj_50_bit9_set_f2(std::span<u8> ram, u32 o, u32 on, u32 f12, u32 f13) {
    const u32 v = rd32(ram, o + 0x50);
    wr32(ram, o + 0x50, on != 0 ? v | 0x200u : v & ~0x200u);
    wr32(ram, o + 0x5C, f12);
    wr32(ram, o + 0x60, f13);
}

void obj_50_bit5_set_f2(std::span<u8> ram, u32 o, u32 on, u32 f12, u32 f13) {
    const u32 v = rd32(ram, o + 0x50);
    wr32(ram, o + 0x50, on != 0 ? v | 0x20u : v & ~0x20u);
    wr32(ram, o + 0x74, f12);
    wr32(ram, o + 0x78, f13);
}

void obj_50_bit4_set_f4(std::span<u8> ram, u32 o, u32 on, u32 f12, u32 f13, u32 f14, u32 f15) {
    const u32 v = rd32(ram, o + 0x50);
    wr32(ram, o + 0x50, on != 0 ? v | 0x10u : v & ~0x10u);
    wr32(ram, o + 0x64, f12);
    wr32(ram, o + 0x68, f13);
    wr32(ram, o + 0x6C, f14);
    wr32(ram, o + 0x70, f15);
}

void obj_clear_32_at_840(std::span<u8> ram, u32 o) {
    const u32 base = rd32(ram, rd32(ram, o + 0x34) + 0x14);
    for (u32 i = 0x840; i < 0x860; i++)
        wr8(ram, base + i, 0);
}

u32 block_645240_list_build(std::span<u8> ram, u32 sp) {
    const u32 s3 = block_645240_ptr();
    const u32 n = rd32(ram, s3);
    u32 a2 = 0;
    for (u32 i = 0; i < n; i++)  // the sltu loop is unsigned
        a2 += rd32(ram, rd32(ram, s3 + 8 * i + 4)) - 1;
    if (a2 >= 0xCF)
        return 0;  // the sltiu residue v0 = 0
    obj_clear_32_at_840(ram, s3);
    if (rd32(ram, s3) == 0)
        return 0x1CE0000;  // the beqz at 0x23A36C skips the loop with v0 = the lui residue
    u32 records = 0x1CDB210;
    for (u32 s1 = 0; s1 < rd32(ram, s3); s1++) {  // the count is re-read every step
        // The lw at 0x23A388 is the jal 0x2142D0's delay slot, so the list is read from the s3
        // entry and the managed-buffer base only becomes the start.
        const u32 list = rd32(ram, s3 + 8 * s1 + 4);
        const u32 base = u32(managed_buffer_base(ByteSpan(ram), 9));
        records = obj_record_list_build(ram, 0x1CDAFA0 + 0x10 * s1, list, records, base, sp);
        if (records == 0)
            return 0;
    }
    return 0;
}

u32 block_list_relocate_build(std::span<u8> ram, u32 list, u32 sp) {
    if (s32(rd32(ram, list)) > 0) {  // the blez at 0x23A3F4 is signed
        const u32 n = rd32(ram, list);
        for (u32 i = 0; i < n; i++)
            wr32(ram, list + 8 * i + 4, rd32(ram, list + 8 * i + 4) + list);
    }
    for (u32 a2 = 0; a2 < rd32(ram, list); a2++) {  // the count is re-read every step
        const u32 p = rd32(ram, list + 8 * a2 + 4);
        if (s32(rd32(ram, p)) <= 0)
            continue;
        const u32 m = rd32(ram, p);
        for (u32 j = 0; j < m; j++)
            wr32(ram, p + 8 * j + 4, rd32(ram, p + 8 * j + 4) + p);
    }
    for (u32 k = 0; k < 33; k++)  // words +4..+C of each 16-byte block, the +0 words stay
        for (u32 q = 4; q < 0x10; q += 4)
            wr32(ram, 0x1CDAFA0 + 0x10 * k + q, 0);
    return block_645240_list_build(ram, sp);
}

void flow_ring_357dc0_pair(std::span<u8> ram, u32 x, u32 y) {
    const s32 i = s32(rd32(ram, 0x3577B8));
    wr32(ram, 0x3577B8, u32(i + 1));
    const u32 slot = 0x357DC0 + 4 * u32(i % 31);  // div's mfhi: sign follows i
    wr32(ram, slot + 0x1CC, x);
    wr32(ram, slot + 0x248, y);
}

u32 ceil_log2_u32(u32 a) {
    if (a <= 1) return 0;
    u32 v1 = 1;
    u32 a1 = 1;
    while (v1 < 32) {
        a1 <<= 1;
        // sltu compares the 64-bit registers and sll sign-extends, so a doubled value with
        // bit 31 set compares above any zero-extended a0 (callers pass lhu/addiu values).
        if (u64(s64(s32(a1))) >= u64(a)) break;
        ++v1;
    }
    return v1;
}

u32 text_hex_digit_count(u32 v) {
    u32 n = 0;
    while (v != 0) { n++; v >>= 4; }
    return n;
}

u32 text_dec_bcd(ByteSpan ram, u32 v) {
    if (99999999u < v) return 0x99999999u;  // the sltu/bnez on 10⁸−1
    u32 acc = 0;
    u32 div = rd32(ram, 0x31F030);
    if (div != 0) {
        u32 p = 0x31F030;
        s32 shift = 28;
        for (;;) {
            if (div <= v) {  // the sltu/bnez: skip the digit when v < div
                const u32 q = v / div;
                v %= div;
                acc |= q << (shift & 31);  // sllv uses the low 5 bits of the shift
            }
            p += 4;  // the addiu in the branch's delay slot — always runs
            shift -= 4;
            div = rd32(ram, p);
            if (div == 0) break;
        }
    }
    return acc + v;  // the ones digit
}

u32 table_7f8_contains_key(ByteSpan ram, u32 base, u32 key) {
    const u32 end = rd32(ram, base + 0x7F8);
    for (u32 p = base; p != end; p += 8)
        if (rd32(ram, p) == key) return 1;
    return 0;
}

u32 circle_list_add(std::span<u8> ram, u32 obj, u32 val) {
    if (table_7f8_contains_key(ram, obj, val) != 0) return 1;  // the jal 0x2065B0
    const s32 old = s32(rd32(ram, obj + 0x814));
    if (s32(rd32(ram, obj + 0x814)) >= 255) return 0;  // slti against 0xFF, so signed
    circle_list_link(ram, rd32(ram, obj + 0x7F8), val);  // the jal 0x2065A0(end, val)
    const u32 n = rd32(ram, obj + 0x814) + 1;  // the count is reloaded after the link
    wr32(ram, obj + 0x814, n);
    wr32(ram, obj + 0x7F8, obj + 8 * n);
    return n;
}

u32 circle_list_add_word(std::span<u8> ram, u32 obj, u32 val, u32 word) {
    if (table_7f8_contains_key(ram, obj, val) != 0) return 1;  // the jal 0x2065B0
    if (s32(rd32(ram, obj + 0x814)) >= 255) return 0;          // slti against 0xFF, so signed
    const u32 entry = rd32(ram, obj + 0x7F8);                  // read before the link
    circle_list_link(ram, entry, val);                         // the jal 0x2065A0(end, val)
    wr32(ram, entry + 4, word);                                // the entry's second word
    const u32 n = rd32(ram, obj + 0x814) + 1;  // the count is reloaded after the link
    wr32(ram, obj + 0x814, n);
    wr32(ram, obj + 0x7F8, obj + 8 * n);
    return n;
}

u32 scene_add_if_5c_bit(std::span<u8> ram, u32 obj) {
    if ((rd8(ram, obj + 0x5C) & 1) == 0) return 0;
    return circle_list_add(ram, 0x2C5600, obj);  // the jal 0x206618
}

u32 scene_add_if_5c_bit_word(std::span<u8> ram, u32 obj, u32 ctx) {
    if ((rd8(ram, obj + 0x5C) & 1) == 0) return 0;
    return circle_list_add_word(ram, 0x2C5600, obj, rd32(ram, ctx + 0x48));  // the jal 0x206688
}

s32 copy_38_3c_from_14c_swap(std::span<u8> ram, u32 o, u32 f1, u32 f2) {
    const bool swap = s16(rd16(ram, f1 + 0x3C)) != 0;
    const s32 lo = s16(rd16(ram, (swap ? f2 : f1) + 0x14C));
    wr32(ram, o + 0x38, u32(lo));
    const s32 hi = s16(rd16(ram, (swap ? f1 : f2) + 0x14C));
    wr32(ram, o + 0x3C, u32(hi));
    return lo;
}

s32 text_glyph_y_offset(ByteSpan ram, u32 desc, u32 code) {
    if (code & 0xFF00) return 0;
    const u32 t = rd32(ram, desc);
    if (t == 0) return 0;
    return s8(rd8(ram, t + code + 0x100));
}

s32 text_icon_width(ByteSpan ram, u32 code) {
    const u32 c = code & 0xFF;
    u32 table;
    if (c - 0x54 < 0x10) table = 0x30CEB0;
    else if (c - 0x40 < 0x10 || c - 0x74 < 2) table = 0x30CEC0;
    else if (c - 0x64 < 4) table = 0x30CED0;
    else if (c == 0x76) table = 0x30CEE0;
    else if (c == 0x77) table = 0x30CEF0;
    else table = 0x30CF00;
    return s16(rd16(ram, table));
}

s32 text_char_advance(ByteSpan ram, u32 desc, u32 code) {
    if (code & 0xFF00) {
        if ((code & 0xFF00) == 0xF000) return text_icon_width(ram, code & 0xFF);
        return s32(rd8(ram, desc + 4));
    }
    const u32 t = rd32(ram, desc);  // the bnez tests this before the addu delay slot
    if (t != 0) return s8(rd8(ram, t + code));
    return s32(rd8(ram, desc + 4) >> 1);
}

u32 text_run_width(std::span<u8> ram, u32 font, u32 text) {
    const u32 desc = text_font_desc_addr(font);  // the jal 0x22C210
    u32 total = 0, p = text;
    for (u32 b = ram[p++]; b != 0;) {
        u32 code = b;
        if (text_lead_table_byte(ByteSpan(ram), b) != 0) {  // the jal 0x1EC678
            code = (b << 8) | ram[p];
            p++;  // the trail byte, taken with the pair even when it is zero
        }
        total += u32(text_char_advance(ByteSpan(ram), desc, code));  // the jal 0x22C228
        b = ram[p++];
    }
    return total;
}

s32 flow_text_spacing_div(std::span<u8> ram, u32 r, u32 total) {
    const u32 width = text_run_width(ram, rd32(ram, r + 0x14), r + 0x18);  // the jal 0x22C2B0
    const s32 slack = s32(total) - s32(width);                            // the blez delay slot
    const s32 n = s32(rd32(ram, r + 0x10));
    if (n <= 0) return slack;  // the blez leaves v0 = slack
    const s32 q = slack / n;   // n >= 1, so plain C++ division matches the R5900
    wr32(ram, r + 8, u32(q));
    const s32 rem = s32(u32(slack) - u32(n) * u32(q));  // the mult/subu pair
    wr32(ram, r + 0xC, u32(rem));
    return rem;
}

s32 byte_class_31faa0(ByteSpan ram, u32 o) {
    static const u8 kClass[0x18] = {4, 0, 0, 1, 0, 4, 0, 0, 0, 0, 2, 0,
                                    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3};
    const s32 k = s8(rd8(ram, o));
    return k >= 0 && k < 0x18 ? kClass[k] : 0;
}

u32 flow_text_count_stats(std::span<u8> ram, u32 o3, u32 o5, u32 o4, u32 str) {
    u32 s3 = 0, s4 = 0, s5 = 0;  // the counters written to o3, o4, o5
    u32 s2 = 0, s1 = 4, p = str;  // s2 = "skip this byte", s1 = the previous class
    for (;;) {
        if (s2 != 0) { s2 = 0; s1 = 0; p++; continue; }  // the bnel at 0x235268
        if (text_lead_table_byte(ram, rd8(ram, p)) != 0) { s2 = 1; s1 = 0; p++; continue; }
        const u32 cls = u32(byte_class_31faa0(ram, p));  // the jump table at 0x31FB10
        switch (cls) {
            case 0: s1 = 0; break;
            case 1: case 2: s4++; s1 = cls; break;
            case 3: s5++; if (s1 < 2) s4++; s1 = 3; break;
            default: s3++; if (s1 < 3) s5++; if (s1 < 2) s4++; s1 = 4; break;
        }
        if (cls >= 4) break;  // class 4 ends the scan (≥ 5 is unreachable)
        p++;
    }
    wr32(ram, o3, s3);
    wr32(ram, o5, s5);
    wr32(ram, o4, s4);
    return 12 * s3 + 8 * s5 + 152 * s4;  // the mult / mult1 (rd = LO1) / addu chain
}

u32 fighter_bone_code(std::span<u8> ram, u32 f, u32 bone) {
    const u32 flag = rd32(ram, 0x356C08);  // the jal 0x2155C0 derefs its answer
    if (flag == 1) return 1;
    if (s32(rd32(ram, f + 0x44)) >= 0x17) return 7;  // the beql's delay clears v1 → check → 7
    const u32 t = rd32(ram, f + 0x4C);
    if (t != 0 && t != 6) return 7;  // v0 = t ^ 6 ≠ 0 → v1 = 1 then 0 → check → 7
    if (t == 0 && rd32(ram, rd32(ram, f + 0xF08) + 0x170) == 0x63) return 7;  // the movn
    const u32 block = 0x1CE6DA0u + 0x54u * (u32(s16(rd16(ram, f + 0x3C))) & 1u);  // jal 0x186C68
    const u32 v1 = rd32(ram, block + 12 * bone);
    // The chain's delay slots set a0 unconditionally, so each answer holds even when the
    // branch is not taken: 0x20 → 2, 0x40 → 0, 0x100 → 1, 0x400 → 4, 0x800 → 3, default 3.
    if (v1 & 0x4) return 1;
    if (v1 & 0x8) return 2;
    if (v1 & 0x10) return 0;
    if (v1 & 0x20) return 2;
    if (v1 & 0x40) return 0;
    if (v1 & 0x80) return 0;  // a0 = 0 from the 0x40 delay slot
    if (v1 & 0x100) return 1;
    if (v1 & 0x200) return 1;  // a0 = 1 from the 0x100 delay slot
    if (v1 & 0x400) return 4;
    if (v1 & 0x800) return 3;
    return (v1 & 0x20000) ? 5 : 7;  // a0 = 7 at 0x225630, the movn makes it 5
}

u32 grid_cell_test(ByteSpan ram, u32 p, u32 grid, u32 centre, u32 rho_addr) {
    u32 dx = ee::sub(rd32(ram, centre), rd32(ram, p));       // the two sub.s / c.lt.s / neg.s
    u32 dz = ee::sub(rd32(ram, centre + 8), rd32(ram, p + 8));
    if (ee::compare(dx, 0u) < 0) dx ^= 0x80000000u;          // abs via the FPU compare + neg.s
    if (ee::compare(dz, 0u) < 0) dz ^= 0x80000000u;
    const u32 h = ee::mul(rd32(ram, grid + 0x20), 0x3F000000u);  // side · 0.5
    const u32 hr = ee::add(h, rd32(ram, rho_addr));  // f0 = h + rho, always computed
    if (ee::compare(dx, h) <= 0) return ee::compare(dz, hr) <= 0;
    // The bc1fl not-taken path discards its delay slot (h·h), so f0 is still h + rho here.
    if (ee::compare(dz, h) <= 0) return ee::compare(dx, hr) <= 0;
    // Both sqrt.s around the sqrtf wrapper calls are dead (their NaN tests never branch);
    // the wrapper calls __ieee754_sqrtf. The first root is the cell's half-diagonal.
    const u32 diag = sdk::ieee754_sqrtf(ee::add(ee::mul(h, h), ee::mul(h, h)));  // sqrt(2h²)
    const u32 d = sdk::ieee754_sqrtf(ee::add(ee::mul(dx, dx), ee::mul(dz, dz)));
    return ee::compare(d, ee::add(rd32(ram, rho_addr), diag)) <= 0;
}

u32 rec_is_42eq4_or_40eq120004(ByteSpan ram, u32 o) {
    return s16(rd16(ram, o + 0x42)) == 4 || rd32(ram, o + 0x40) == 0x120004u ? 1u : 0u;
}

void obj_diff_33c_348_to_680(std::span<u8> ram, u32 o) {
    for (u32 i = 0; i < 3; ++i)
        wr32(ram, o + 0x680 + 4 * i, rd32(ram, o + 0x348 + 4 * i) - rd32(ram, o + 0x33C + 4 * i));
}

s32 magic_tim2_clt2(ByteSpan ram, u32 p) {
    const u32 w = rd32(ram, p);
    return w == 0x324D4954u || w == 0x32544C43u ? s32(w) : s32(0xFFFFFFFF);
}

void flow_clear_392730_heads(std::span<u8> ram) {
    for (u32 i = 0; i < 16; i++)
        wr32(ram, 0x392730 + 0x74 * i, 0);
}

void flow_dec_357978_if_p2_pad(std::span<u8> ram) {
    if (s16(rd16(ram, 0x357978)) <= 0) return;
    if (rd32(ram, 0x357D8C) == 0) return;  // 0x197A48: the P2 pad getter
    wr16(ram, 0x357978, u16(rd16(ram, 0x357978) - 1));
}

void flow_set_357978_36_207550(std::span<u8> ram, u32 a0, u32 a1) {
    for (u32 i = 0; i < 16; i++) ram[0x1B21920 + i] = ram[a0 + i]; // the lq/sq copy
    // The stack block is cvt.s.w(lbu a1+0..2) plus the untouched 4th word at sp+0xC
    // (stack garbage in the original, dead data: the port writes 0).
    const u32 words[4] = {ee::from_int(s32(rd8(ram, a1))), ee::from_int(s32(rd8(ram, a1 + 1))),
                          ee::from_int(s32(rd8(ram, a1 + 2))), 0};
    // The loop runs twice with mult v1 = i * 0x50 (i = 0, 1), so the block lands at
    // 0x1B217D0 and again 0x50 past it.
    for (const u32 off : {0u, 0x50u})
        for (u32 k = 0; k < 4; k++) wr32(ram, 0x1B217D0 + off + 4 * k, words[k]);
    wr16(ram, 0x357978, 0x36);
}

void arr20_clear_10(std::span<u8> ram, u32 rec) {
    const s32 n = s32(rd32(ram, rec + 4));
    if (n <= 0) return;
    u32 p = rd32(ram, rec);
    for (s32 i = 0; i < n; i++, p += 0x20)
        wr32(ram, p + 0x10, 0);
}

void obj_pair_set_if_11_ge2(std::span<u8> ram, u32 o, u64 a1, u64 a2, u32 a3) {
    if (rd8(ram, o + 0x11) < 2) return;
    if (a3 & 1) wr64(ram, o + 0x30, a1);
    if (a3 & 2) wr64(ram, o + 0x38, a2);
}

u32 copy_14_10_34_30_set_1c_20_3(std::span<u8> ram, u32 o) {
    const u32 v14 = rd32(ram, o + 0x14), v34 = rd32(ram, o + 0x34);
    wr32(ram, o + 0x1C, 3);
    wr32(ram, o + 0x30, v34);
    wr32(ram, o + 0x10, v14);
    wr32(ram, o + 0x18, 0);
    wr32(ram, o + 0x20, 3);
    return v34;
}

u32 flow_set_1b348c8_1(std::span<u8> ram) {
    if (rd32(ram, 0x1B348C8) != 0) wr32(ram, 0x1B348C4, 1);
    wr32(ram, 0x1B348C8, 1);
    return 1;
}

u32 flow_addr_320180(u32 i) { return i < 0x43 ? 0x320180 + 0x40 * i : 0; }

u32 flow_set_2d5530_1c_1(std::span<u8> ram, u32 f) {
    wr32(ram, 0x2D5530 + 0x54 * u32(s16(rd16(ByteSpan(ram), f + 0x3C))) + 0x1C, 1);
    return 0x2D5530;
}

u32 flow_set_1ce3220_c_1(std::span<u8> ram, u32 f) {
    wr32(ram, 0x1CE3220 + 0xF20 * u32(s16(rd16(ByteSpan(ram), f + 0x3C))) + 0xC, 1);
    return 0x1CE3220;
}

void flow_track_rec_state(std::span<u8> ram, u32 rec, u32 f) {
    if (rd32(ram, rec) == 0 || rd8(ram, f + 0x19B) == 0) return;  // the two beqz gates
    const u32 old8 = rd32(ram, rec + 0x08), oldC = rd32(ram, rec + 0x0C);  // the lw at 0x247028/0x247098
    const u32 old = rd32(ram, rec + 0x18);
    const u32 s = rd16(ram, f + 0x2DE) != 0 ? 1 : 0;
    wr32(ram, rec + 0x18, s);  // the sw at 0x247054/0x247058
    if (s != old) {  // the beq at 0x247060; its b at 0x24706C skips the decrement
        wr32(ram, rec + 0x1C, old);
        wr32(ram, rec + 0x20, 0x1E);
    } else {
        const u32 t = rd32(ram, rec + 0x20) - 1;  // the bgez floor at 0x24707C
        wr32(ram, rec + 0x20, s32(t) < 0 ? 0 : t);
    }
    const u32 c = rd32(ram, f + 0xC0);  // the core record
    u32 found = 0;  // the loop at 0x2470A8: any byte c+0x2C..0x2F is 0x70 or 0x71
    for (u32 k = 0; k < 4; ++k)
        found = found || rd8(ram, c + 0x2C + k) == 0x70 || rd8(ram, c + 0x2C + k) == 0x71;
    const u32 flags = rd32(ram, c + 0x28);
    const u32 a3 = (flags & 0x8000) || (rd8(ram, c + 0x30) && !(flags & 0x4000) && found) ? 1 : 0;
    wr32(ram, rec + 0x08, a3);  // the sw pair at 0x24710C/0x247110
    wr32(ram, rec + 0x04, 1);
    // the bne/beq/beql at 0x24711C..0x247134: only the rec+0x04 clear is gated on mode and state
    if (s16(rd16(ram, f + 0x48)) == 0x11 && s == 0 && rd32(ram, rec + 0x20) == 0)
        wr32(ram, rec + 0x04, 0);
    wr32(ram, rec + 0x0C, oldC != 0 || (a3 != 0 && old8 == 0) ? 1 : 0);  // 0x247138..0x247154
}

void flow_track_fighter_rec(std::span<u8> ram, u32 f) {
    flow_track_rec_state(ram, 0x1CE3220 + 0xF20 * u32(s16(rd16(ByteSpan(ram), f + 0x3C))), f);
}

void flow_track_rec_pair(std::span<u8> ram, u32 p0, u32 p1) {
    flow_track_rec_state(ram, 0x1CE3220, p0);  // the two-iteration loop at 0x247F04
    flow_track_rec_state(ram, 0x1CE3220 + 0xF20, p1);
}

void flow_init_rec(std::span<u8> ram, u32 rec, u32 f) {
    if (rec_is_42eq4_or_40eq120004(ByteSpan(ram), f) == 0) {  // the bnel at 0x246F00
        wr32(ram, rec, 0);  // the sw in the b's delay slot at 0x246F0C
        return;
    }
    switch (s16(rd16(ram, f + 0x48))) {  // the dispatch at 0x246F10..0x246F8C
    case 0x10:
        wr32(ram, rec + 0x14, 0); wr32(ram, rec + 0x04, 1); wr32(ram, rec + 0x08, 1); break;
    case 0x11:
        wr32(ram, rec + 0x04, 0); wr32(ram, rec + 0x08, 1); wr32(ram, rec + 0x14, 1); break;
    case 0x48:
        wr32(ram, rec + 0x14, 2); wr32(ram, rec + 0x04, 1); wr32(ram, rec + 0x08, 1); break;
    case 0x49:
        wr32(ram, rec + 0x14, 3); wr32(ram, rec + 0x04, 1); wr32(ram, rec + 0x08, 1); break;
    default: wr32(ram, rec + 0x14, 0); break;
    }
    const u32 slot = u32(s16(rd16(ByteSpan(ram), f + 0x3C)));  // the lh at 0x246EF8
    for (u32 i = 0; i < 3; ++i)  // the copy loop at 0x246FA8
        wr32(ram, rec + 0xF00 + 4 * i, rd32(ram, 0x2DB2E8 + 0x30 * slot + 4 * i));
    flow_catmull_rom_weights(ram, 0x357368, 0x1CE31D0, 5);  // the jal at 0x246FD8
    const u32 s = rd16(ram, f + 0x2DE) != 0 ? 1 : 0;  // 0x246FE4..0x247000
    wr32(ram, rec + 0x20, 0);
    wr32(ram, rec + 0x18, s);
    wr32(ram, rec, 1);      // v0 is 1 on both paths (the delay slot at 0x246FEC always runs)
    wr32(ram, rec + 0x0C, 1);
}

void flow_init_fighter_rec(std::span<u8> ram, u32 f) {
    const u32 rec = 0x1CE3220 + 0xF20 * u32(s16(rd16(ByteSpan(ram), f + 0x3C)));
    flow_init_rec(ram, rec, f);
    wr32(ram, rec + 0x10, 1);  // the sw at 0x247EC8
}

void flow_init_rec_pair(std::span<u8> ram, u32 a, u32 b) {
    for (int k = 0; k < 2; ++k) {  // the two-iteration loop at 0x247E20
        const u32 rec = 0x1CE3220 + 0xF20u * u32(k);
        flow_init_rec(ram, rec, k ? b : a);
        wr32(ram, rec + 0x10, 1);  // the sw in the bnez delay slot at 0x247E48
    }
}

namespace {
// The u16-angle → float of 0x2163A8: float(v) · lo when v ≤ 0x7FFF, float(v − 0x10000) · hi
// when larger (the sltu/bnez pair, the lui 0xFFFF in the delay slot). The operand order rides
// the original's mul.s: ps2f::mul's "one below" quirk is not commutative.
u32 angle16_scaled(ByteSpan ram, u32 v, u32 lo, u32 hi, bool scale_first) {
    return v <= 0x7FFF
               ? (scale_first ? ee::mul(rd32(ram, lo), ee::from_int(s32(v)))
                              : ee::mul(ee::from_int(s32(v)), rd32(ram, lo)))
               : ee::mul(ee::from_int(s32(v) - 0x10000), rd32(ram, hi));
}
}  // namespace

void flow_rot_offset_xyz(std::span<u8> ram, u32 xo, u32 yo, u32 zo, u32 ax, u32 ay, u32 facing,
                         u32 h, u32 sp) {
    const u32 m = sp + 0x20;  // s1 = the frame matrix
    flow_angle16_rot_matrix(ram, 0u - facing, m);  // the jal 0x2162A8, a0 = negu $t1
    sdk::rot_x_compose(ram, m, m,
                       angle16_scaled(ByteSpan(ram), ax & 0xFFFF, 0x355520, 0x355524, true));
    sdk::rot_y_compose(
        ram, m, m, ee::neg(angle16_scaled(ByteSpan(ram), ay & 0xFFFF, 0x355528, 0x35552C, false)));
    wr32(ram, sp, 0);
    wr32(ram, sp + 4, 0);  // the sw pair at 0x216400/0x216408
    wr32(ram, sp + 8, h);
    wr32(ram, sp + 0xC, 0x3F800000u);  // the swc1 pair: (0, 0, h, 1.0)
    vec::vec_mat_to(ram, sp + 0x10, m, sp);  // the jal 0x1D5750
    wr32(ram, xo, rd32(ram, sp + 0x10));  // the swc1 trio at 0x2164B8..0x2164C8
    wr32(ram, yo, rd32(ram, sp + 0x14));
    wr32(ram, zo, rd32(ram, sp + 0x18));
}

u32 copy_30f_e60_c0_e78(std::span<u8> ram, u32 f) {
    const u32 v = rd32(ram, f + 0xC0);
    const u32 f1 = rd32(ram, f + 0x34), f2 = rd32(ram, f + 0x30), f0 = rd32(ram, f + 0x38);
    wr32(ram, f + 0xE78, v);
    wr32(ram, f + 0xE68, f0);
    wr32(ram, f + 0xE64, f1);
    wr32(ram, f + 0xE60, f2);
    return v;
}

void fighter_clear_root_push(std::span<u8> ram, u32 f) {
    wr32(ram, f + 0x30, 0);
    wr32(ram, f + 0x38, 0);  // the jal's delay slot — runs before the call
    copy_30f_e60_c0_e78(ram, f);
    ram[f + 0x26E] = 0;
    wr32(ram, f + 0xE74, 0);
    for (const u32 off : {0xE8Cu, 0xE90u, 0xE94u, 0xE98u, 0xE88u, 0xE7Cu, 0xE80u, 0xE84u})
        wr32(ram, f + off, 0);
}

void fighter_stage_motion_bones(std::span<u8> ram, u32 f) {
    copy_30f_e60_c0_e78(ram, f);  // the jal 0x2532C8
    ram[f + 0x26E] = 0;
    wr32(ram, f + 0xE74, 0);
    for (const u32 off : {0xE8Cu, 0xE90u, 0xE94u, 0xE98u, 0xE88u, 0xE7Cu, 0xE80u, 0xE84u})
        wr32(ram, f + off, 0);
    for (u32 i = 0; i < 0x16; i++)  // the 22 bone nodes, 64 bytes each
        vec::copy_m(ram, 0x1D40EA0 + 0x90 * i,
                    rd32(ram, rd32(ram, f + 0xF08) + 0x18C) + 0x90 * i);
}

void fighter_stage_bones_20_356088(std::span<u8> ram, u32 f) {
    wr32(ram, 0x356088, 20);  // the sw in the jal delay slot — runs before the call
    fighter_stage_motion_bones(ram, f);
}

void fighters_stage_bones_20_356088(std::span<u8> ram) {
    wr32(ram, 0x356088, 20);
    for (u32 i = 0; i < 2; i++)  // the delay-slot lw feeds each fighter to the jal
        fighter_stage_motion_bones(ram, rd32(ram, 0x2A9420 + 4 * i));
}

void flow_set_1d84080_pair(std::span<u8> ram, u32 a, u32 b) {
    const u32 objs[2] = {a, b};  // the stack pair the loop walks, a first
    for (u32 i = 0; i < 2; i++) {
        const u32 o = objs[i], e = 0x1D84080 + 0xC * i;
        wr16(ram, e + 0x0, rd16(ram, o + 0x2DE));
        wr32(ram, e + 0x4, rd32(ram, o + 0xEDC));  // the lwc1/swc1 float copy, raw bits
        wr16(ram, e + 0x8, rd16(ram, o + 0xEE0));
        wr16(ram, e + 0xA, rd16(ram, o + 0xEE2));
    }
}

void flow_restore_1d84080_pair(std::span<u8> ram, u32 a, u32 b) {
    const u32 objs[2] = {a, b};  // the stack pair the loop walks, a first
    for (u32 i = 0; i < 2; i++) {
        const u32 o = objs[i], e = 0x1D84080 + 0xC * i;
        wr16(ram, o + 0x2DE, rd16(ram, e + 0x0));
        wr32(ram, o + 0xEDC, rd32(ram, e + 0x4));  // the lwc1/swc1 float copy, raw bits
        wr16(ram, o + 0xEE0, rd16(ram, e + 0x8));
        wr16(ram, o + 0xEE2, rd16(ram, e + 0xA));
    }
}

u32 flow_get_31fb88(ByteSpan ram, u32 i) { return rd32(ram, 0x31FB88 + 4 * i); }

u32 motion_sample_ptr(u32 i) { return 0x1D40EA0 + 0x90 * i; }

u32 or_f0_and_set_one(std::span<u8> ram, u32 p, u32 q) {
    const u32 v = rd32(ram, q) | 0xF0;
    wr32(ram, q, v);
    wr32(ram, p, 1);
    return v;
}

u32 flow_addr_2dafe4(u32 i) { return 0x2DAFE4 + 0x48 * i; }

void flow_init_2dae30_pair(std::span<u8> ram) {
    const u32 w = rd32(ram, 0x1B3D7A8 + 4 * 11);  // the two jal 0x214308(11)
    wr64(ram, 0x2DAE40, u64(w | 0x3A000000) | (u64(1) << 32));
    wr64(ram, 0x2DAE50, u64(w | 0x02040000));
}

u32 near_floor_mask(ByteSpan ram, u32 side) { return rd32(ram, 0x1CE6D60 + 16 * (side & 1)); }

u32 near_floor_gained(ByteSpan ram, u32 side) { return rd32(ram, 0x1CE6D68 + 16 * (side & 1)); }

u32 near_ceiling_mask(ByteSpan ram, u32 side) { return rd32(ram, 0x1CE6D80 + 16 * (side & 1)); }

u32 near_ceiling_gained(ByteSpan ram, u32 side) { return rd32(ram, 0x1CE6D88 + 16 * (side & 1)); }

u32 near_ceiling_lost(ByteSpan ram, u32 side) { return rd32(ram, 0x1CE6D8C + 16 * (side & 1)); }

void flow_clear_357ac8_set_357ad0(std::span<u8> ram, u32 i, u32 v) {
    wr32(ram, 0x357AC8 + 4 * i, 0);
    wr32(ram, 0x357AD0 + 4 * i, v);
}

void fighter_clear_ec4_set_ed0_ed2(std::span<u8> ram, u32 f, u32 n) {
    const u16 v = u16(n & 0xFFFF);  // andi $a1, $a1, 0xFFFF
    wr16(ram, f + 0xECC, 0);
    wr16(ram, f + 0xED2, v);
    wr16(ram, f + 0xECE, 0);
    wr32(ram, f + 0xEC4, 0);
    wr32(ram, f + 0xEC8, 0);
    wr16(ram, f + 0xED0, v);
}

void fighter_set_ec4_ed2_if_not_state3(std::span<u8> ram, u32 f, u32 v) {
    if (flow_state(ByteSpan(ram)) == 3) return;  // the jal 0x1BB590 + beq $v0, 3
    const u16 w = u16(v & 0xFFFF);
    wr32(ram, f + 0xEC4, 0x40000000u);  // 2.0f
    wr32(ram, f + 0xEC8, 0x3F800000u);  // 1.0f
    wr16(ram, f + 0xECC, 0);
    wr16(ram, f + 0xECE, 0);
    wr16(ram, f + 0xED0, w);
    wr16(ram, f + 0xED2, w);
}

u32 fighter_ec4_timer_tick(std::span<u8> ram, u32 f) {
    const u32 st = rd32(ram, f + 0x4C);
    if (st != 0) return st;  // the bne's delay slot loads ra; the target is mid-epilogue
    for (u32 i = 0; i < 2; i++) {
        const u32 gate_a = f + 0xECC + 2 * i, acc_a = f + 0xEC4 + 4 * i;
        if (rd16(ram, gate_a) != 0)  // the jal 0x1A1558 only runs when the gate word is set
            wr32(ram, acc_a, ee::add(rd32(ram, acc_a), move_speed_scale_f(ram)));
        const u32 gate = rd16(ram, gate_a);  // reloaded, as the original does
        const u32 bank = (gate & 0x4000) != 0 ? rd32(ram, f + 0xEC0) : rd32(ram, f + 0xEBC);
        const u32 idx = (gate & 0x4000) != 0 ? gate & 0x3FFF : gate;  // the and runs only on that path
        const u32 v = bank_entry_u16(ram, bank, idx);  // the jal 0x185650
        if (ee::compare(ee::from_int(s32(v)), rd32(ram, acc_a)) < 0)  // c.lt.s f1, f0
            wr32(ram, acc_a, 0);
        if (rd16(ram, f + 0xED0 + 2 * i) != 0)  // the beqz skips the sh, the addiu still runs
            wr16(ram, f + 0xED0 + 2 * i, u16(rd16(ram, f + 0xED0 + 2 * i) - 1));
    }
    return 0;  // v0 = the slti that ends the loop
}

void fighter_set3_ec4_set_ed0_ed2(std::span<u8> ram, u32 f, u32 n) {
    const u16 v = u16(n & 0xFFFF);  // andi $a1, $a1, 0xFFFF
    wr16(ram, f + 0xECC, 0);
    wr16(ram, f + 0xED2, v);
    wr32(ram, f + 0xEC8, 0x40400000);  // 3.0f
    wr16(ram, f + 0xECE, 0);
    wr32(ram, f + 0xEC4, 0x40400000);  // 3.0f
    wr16(ram, f + 0xED0, v);
}

u32 flow_addr_1ce6da0(u32 side) { return 0x1CE6DA0 + 0x54 * (side & 1); }

u32 flow_addr_1ce6630_step(u32 side, u32 bone) {
    return 0x1CE6630 + 0x310 * (side & 1) + 0x70 * bone + 0x30;
}

u32 body_state_50_addr(u32 side, u32 bone) {
    return 0x1CE6630 + 0x310 * side + 0x70 * bone + 0x50;
}

void fighters_set_6d0(std::span<u8> ram, u32 v) {
    wr32(ram, rd32(ram, 0x2A9420) + 0x6D0, v);
    wr32(ram, rd32(ram, 0x2A9424) + 0x6D0, v);
}

void fighter_clear_hit_bytes(std::span<u8> ram, u32 f) {
    wr8(ram, f + 0x264, 0);
    wr16(ram, f + 0x286, 0);
    wr8(ram, f + 0x25B, 0);
    wr8(ram, f + 0x256, 0);
    wr8(ram, f + 0x257, 0);
    wr8(ram, f + 0x25A, 0);
}

void copy_680_to_68c(std::span<u8> ram, u32 dst, u32 src) {
    wr32(ram, dst + 0x68C, rd32(ram, src + 0x680));
    wr32(ram, dst + 0x690, rd32(ram, src + 0x684));
    wr32(ram, dst + 0x694, rd32(ram, src + 0x688));
}

void zero_64(std::span<u8> ram, u32 p) {
    for (u32 k = 0; k < 4; k++)
        for (u32 b = 0; b < 16; b++)
            wr8(ram, (p & ~15u) + 16 * k + b, 0);
}

u32 flow_set_357278_1_thunk(std::span<u8> ram) { return flow_set_357278_1(ram); }

void flow_state_1d_body(std::span<u8> ram) {
    flow_set_357278_1(ram);
    round_clear_19b_pair_set_357780(ram);
    flow_clear_392730_heads(ram);
    flow_set_1cc9060_58_clear_357afc_3568fc(ram);
    flow_set_pending_state(ram, 0x1E);  // the addiu a0 = 0x1E in the jal's delay slot
    sound_channels_free_batch(ram);
}

void table_310ab0_normalize(std::span<u8> ram, u32 dst, u32 f12, u32 f13, u32 f14) {
    constexpr u32 half = 0x3F000000, one = 0x3F800000;
    // The two replacement z lanes: f12 × 0.5 ÷ f14, and f13 × 0.5 ÷ f14 ÷ f32@0x3553C0.
    const u32 z01 = ee::div(ee::mul(f12, wide_x == 1 ? half : std::bit_cast<u32>(0.5f / wide_x)), f14);
    const u32 z23 = ee::div(ee::div(ee::mul(f13, half), f14), rd32(ram, 0x3553C0));
    for (u32 i = 0; i < 4; i++) {
        vec::V4 q = vec::load(ByteSpan(ram), (0x310AB0u + 0x10u * i) & ~15u);
        q.v[2] = i < 2 ? z01 : z23;  // the swc1 overwrites in the stack copy
        // The mula/madda/madd squared length, rsqrt(1.0, ·), then vmulx.xyz on the quad.
        const u32 len = ee::madd(ee::madd(ee::mul(q.v[0], q.v[0]), q.v[1], q.v[1]), q.v[2], q.v[2]);
        const u32 r = ee::rsqrt(one, len);
        for (u32 l = 0; l < 3; l++)
            q.v[l] = ee::mul(q.v[l], r);
        vec::store(ram, (dst + 0x10u * i) & ~15u, q);
    }
}

u32 flow_build_1d42af0_table(std::span<u8> ram, u32 h, u32 sp) {
    u32 s3 = flow_get_35796c(ram);
    const s32 s6 = s32(rd32(ram, h));  // deref_u32(h)
    wr32(ram, 0x1D43670u, 0x1D42C70u);  // the sw in the blez delay slot
    u32 s4 = 0x1D42C70u;
    u32 s0 = 0;
    if (s6 > 0) {  // the blez at 0x256A14 skips the whole loop
        for (;;) {
            if (!(s32(s0) < 0x20)) {  // the slti/bnez at the loop head
                flow_set_1cc9420(ram, 3, 5);
                return 0x1CC9420u;  // the v0 flow_set_1cc9420 leaves (the table base)
            }
            const u32 s1 = s0 * 0xCu;
            if (s32(record_block_size(ram, s0, h)) > 0) {
                const u32 s2 = record_block_checked(ram, s0, h);
                wr32(ram, 0x1D42AF8u + s1, s3);  // the sw in the flow_test_1cc9420 delay slot
                if (flow_test_1cc9420(ram, 1) == 0) {
                    s3 = obj_chain_build(ram, s4, s2, s3, sp);
                    s4 += 0x50;  // the addiu in the jal delay slot
                }
                wr32(ram, 0x1D42AF4u + s1, s2);  // the store both branches share
            } else {
                wr32(ram, 0x1D42AF8u + s1, 0);
                wr32(ram, 0x1D42AF4u + s1, 0);
            }
            s0 += 1;
            if (!(s32(s0) < s6))
                break;
        }
    }
    wr32(ram, 0x357BD0u, s0);
    wr32(ram, 0x1D43670u, s4);  // the end of the chains built, for the next caller
    const u32 b4 = flow_get_3579b4(ram);
    if (b4 != 0)
        return b4;
    const u32 mode = flow_mode(ram);
    if (mode == 9)
        return mode;
    flow_set_357434_1(ram);
    return 1;
}

void block_2c67f0_normalize(std::span<u8> ram) {
    const u32 f20 = rd32(ram, 0x2C6870);  // the lwc1 into the saved f20
    table_310ab0_normalize(ram, 0x2C67F0, 0x44200000u, 0x43E00000u, f20);
    table_310ab0_normalize(ram, 0x2C6830, 0x45800000u, 0x45800000u, f20);
}

void flow_lookat_matrix(std::span<u8> ram, u32 dst, u32 p, u32 dir, u32 up) {
    constexpr u32 zero = 0, one = 0x3F800000;
    u32 d[4], u[4], v[4];
    for (u32 i = 0; i < 4; i++) {
        d[i] = rd32(ram, dir + 4 * i);
        u[i] = rd32(ram, up + 4 * i);
        v[i] = rd32(ram, p + 4 * i);
    }
    // f = dir / |dir|: the mula/madda/madd squared length, then rsqrt(1.0, ·) and vmulx.
    const u32 dl = ee::madd(ee::madd(ee::mul(d[0], d[0]), d[1], d[1]), d[2], d[2]);
    const u32 dn = ee::rsqrt(one, dl);
    const u32 f[3] = {ee::mul(d[0], dn), ee::mul(d[1], dn), ee::mul(d[2], dn)};
    // c = (up × dir) normalized: vopmula.xyz puts one product in ACC (clamped, not rounded away),
    // vopmsub.xyz subtracts the other from it, so each lane is a mul and then a msub.
    u32 x[3];
    x[0] = ee::msub(ee::mul(u[1], d[2]), d[1], u[2]);
    x[1] = ee::msub(ee::mul(u[2], d[0]), d[2], u[0]);
    x[2] = ee::msub(ee::mul(u[0], d[1]), d[0], u[1]);
    const u32 xl = ee::madd(ee::madd(ee::mul(x[0], x[0]), x[1], x[1]), x[2], x[2]);
    const u32 xn = ee::rsqrt(one, xl);
    const u32 c[3] = {ee::mul(x[0], xn), ee::mul(x[1], xn), ee::mul(x[2], xn)};
    // g = c × (0 − f): the same cross pair on vf16 = c and vf17 = −f.
    const u32 nf[3] = {ee::sub(zero, f[0]), ee::sub(zero, f[1]), ee::sub(zero, f[2])};
    const u32 g[3] = {ee::msub(ee::mul(c[1], nf[2]), nf[1], c[2]),
                      ee::msub(ee::mul(c[2], nf[0]), nf[2], c[0]),
                      ee::msub(ee::mul(c[0], nf[1]), nf[0], c[1])};
    // The pextl/pextu/pcpy assembly hands the three columns to vf4/vf5/vf6, so the rows stored are
    // the transpose; the last row is the three vmsub lanes, −p.xyz against each column.
    wr32(ram, dst + 0x00, c[0]); wr32(ram, dst + 0x04, g[0]); wr32(ram, dst + 0x08, f[0]);
    wr32(ram, dst + 0x0C, zero);
    wr32(ram, dst + 0x10, c[1]); wr32(ram, dst + 0x14, g[1]); wr32(ram, dst + 0x18, f[1]);
    wr32(ram, dst + 0x1C, zero);
    wr32(ram, dst + 0x20, c[2]); wr32(ram, dst + 0x24, g[2]); wr32(ram, dst + 0x28, f[2]);
    wr32(ram, dst + 0x2C, zero);
    const auto dot = [&](u32 k0, u32 k1, u32 k2) {
        return ee::msub(ee::msub(ee::msub(zero, k0, v[0]), k1, v[1]), k2, v[2]);
    };
    wr32(ram, dst + 0x30, dot(c[0], c[1], c[2]));
    wr32(ram, dst + 0x34, dot(g[0], g[1], g[2]));
    wr32(ram, dst + 0x38, dot(f[0], f[1], f[2]));
    wr32(ram, dst + 0x3C, one);  // vmsubz writes .xyz only; the w is the 1.0 stored with p
}

u32 store_u16_flag_u8(std::span<u8> ram, u32 p, u32 v, u32 w) {
    wr16(ram, p, u16(v));
    wr8(ram, p + 2, 1);
    wr8(ram, p + 3, u8(w));
    return 1;
}

void flow_clear_3577fc_quad(std::span<u8> ram) {
    wr32(ram, 0x3577FC, 0);
    wr32(ram, 0x357800, 0);
    wr32(ram, 0x357804, 0);
    wr32(ram, 0x357808, 0);
}

u32 flow_call_1ac228_pair(std::span<u8> ram,
                          u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 gate = rd32(ram, 0x2A8BF8) ^ 7;
    if (gate != 0) return gate;
    const u32 args0[2] = {rd32(ram, 0x2A9420), rd32(ram, 0x2AF250)};
    call(ram, 0x1AC228, args0, 2);
    const u32 args1[2] = {rd32(ram, 0x2A9424), rd32(ram, 0x2AF250)};
    return call(ram, 0x1AC228, args1, 2);
}

u32 obj_init_floats_40(std::span<u8> ram, u32 a, u32 s, const u32* f) {
    const u32 f12 = f[0], f13 = f[1], f14 = f[2], f15 = f[3], f16 = f[4], f17 = f[5],
              f18 = f[6], f19 = f[7];
    const u32 acc = ee::mul(f17, s);            // the original's mula.s
    const u32 d = ee::sub(s, f19);              // f0 on exit
    const u32 v2 = ee::div(ee::msub(acc, f18, f19), d);  // the msub.s into f2
    const u32 v1 = ee::div(ee::mul(ee::mul(s, f19), ee::sub(f18, f17)), d);  // the f1 chain
    for (const u32 q : {0u, 0x10u, 0x30u})      // the three sq $zero
        for (u32 k = 0; k < 4; k++)
            wr32(ram, a + q + 4 * k, 0);
    wr32(ram, a + 0x00, ee::mul(f13, f12));
    wr32(ram, a + 0x14, ee::mul(f14, f12));
    wr32(ram, a + 0x20, f15);
    wr32(ram, a + 0x24, f16);
    wr32(ram, a + 0x28, v2);
    wr32(ram, a + 0x2C, 0x3F800000u);           // 1.0f
    wr32(ram, a + 0x38, v1);
    return d;
}

void obj_lerp_quad_w0(std::span<u8> ram, u32 dst, u32 pa, u32 pb, u32 t) {
    const u32 u = ee::sub(0x3F800000u, t);  // the original's sub.s
    for (u32 l = 0; l < 4; l++)
        wr32(ram, (dst & ~15u) + 4 * l,
             ee::add(ee::mul(rd32(ram, (pa & ~15u) + 4 * l), t),
                     ee::mul(rd32(ram, (pb & ~15u) + 4 * l), u)));
    wr32(ram, dst + 0xC, 0);  // the plain sw after the sqc2 — unmasked
}

u32 flow_dist_xz(std::span<u8> ram, u32 pa, u32 pb,
                 u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 f0 = vec::dist_xz(vec::load(ByteSpan(ram), pa & ~15u),
                                vec::load(ByteSpan(ram), pb & ~15u));  // the jal 0x1D4D38/0x1D4D78
    if (ee::compare(f0, f0) != 0)  // c.eq.s f0, f0 + bc1t: falls through only on NaN
        call(ram, 0x298110, nullptr, 0);
    return f0;
}

u32 flow_dist_3d(std::span<u8> ram, u32 pa, u32 pb,
                 u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 f0 = vec::dist_3d(vec::load(ByteSpan(ram), pa & ~15u),
                                vec::load(ByteSpan(ram), pb & ~15u));  // the jal 0x1D4D38/0x1D4D78
    if (ee::compare(f0, f0) != 0)  // c.eq.s f0, f0 + bc1t: falls through only on NaN
        call(ram, 0x298110, nullptr, 0);
    return f0;
}

u32 flow_fighter_distance(std::span<u8> ram, const FlowDistanceHooks& h) {
    const u32 p0 = rd32(ram, 0x2A9420), p1 = rd32(ram, 0x2A9424);
    const u32 dx = ee::sub(rd32(ram, p0 + 0xE00), rd32(ram, p1 + 0xE00));
    const u32 dz = ee::sub(rd32(ram, p0 + 0xE08), rd32(ram, p1 + 0xE08));
    const u32 sq = ee::add(ee::mul(dx, dx), ee::mul(dz, dz));  // f12 of the jal 0x298110
    u32 dist = ee::sqrt(sq);  // sqrt.s $f2, $f12
    // c.eq.s f2, f2 + bc1tl: the branch over the call is taken whenever f2 is not NaN, so the SDK
    // wrapper runs only to report a NaN (the same shape as flow_dist_3d).
    if (ee::compare(dist, dist) != 0)
        dist = h.call(ram, 0x298110, nullptr, 0, &sq, 1);
    // The two fighters' 40.0 each when their character id +0x42 is 0xB (the xori/sltiu/movz).
    const s32 k = s32(s16(rd16(ram, p0 + 0x42)) == 0xB) + s32(s16(rd16(ram, p1 + 0x42)) == 0xB);
    u32 excess = ee::sub(dist, ee::mul(ee::from_int(k), 0x42200000u));  // 40.0f
    wr32(ram, 0x356060, dist);  // the branch's delay slot: this store always runs
    if (ee::compare(excess, 0u) < 0)  // c.lt.s f0, 0.0 + bc1f: the excess is clamped at 0
        excess = 0u;
    wr32(ram, p0 + 0x20C, dist);
    wr32(ram, p1 + 0x20C, dist);
    wr32(ram, p0 + 0x1C4, excess);
    wr32(ram, p0 + 0x1C8, excess);
    wr32(ram, p1 + 0x1C4, excess);
    wr32(ram, p1 + 0x1C8, excess);
    return p1;
}

void flow_line_dist_quad(std::span<u8> ram, u32 s0, u32 dst, u32 pt, const FlowDistanceHooks& h) {
    const u32 slope = rd32(ram, s0 + 0x38);
    const u32 x0 = rd32(ram, s0 + 0x20), z0 = rd32(ram, s0 + 0x28);  // a point on the line
    const u32 x = rd32(ram, pt), z = rd32(ram, pt + 8);              // the query point
    const u32 num = ee::add(ee::sub(ee::mul(slope, x0), z0),
                            ee::add(ee::mul(ee::neg(slope), x), z));
    const u32 sq = ee::add(ee::mul(slope, slope), 0x3F800000u);  // slope² + 1.0
    u32 den = ee::sqrt(sq);
    if (ee::compare(den, den) != 0)  // c.eq.s f2, f2 + bc1t: the wrapper only runs on NaN
        den = h.call(ram, 0x298110, nullptr, 0, &sq, 1);
    // The scaled distance as an int, the index bias, then the remainder modulo 1024: the sra/sll
    // rounds down to a multiple of 1024, and of (index + 0x3FF) when the index is negative.
    const s32 index = ee::to_int(ee::mul(ee::div(ee::abs(num), den), rd32(ram, s0 + 0x3C))) +
                      s32(rd32(ram, s0 + 0x44));
    const s32 base = ((index < 0 ? index + 0x3FF : index) >> 10) << 10;
    const u32 scale = ee::mul(rd32(ram, s0 + 0x30), rd32(ram, s0 + 0x5C + 4 * u32(index - base)));
    sdk::quad_scale3(ram, dst, s0 + 0x10, scale);  // the jal; its a2 is the sign flag, unused
}

void flow_stage_lines_quad(std::span<u8> ram, u32 out, u32 x, u32 y, u32 z, u32 sp,
                           const FlowDistanceHooks& h) {
    // The original's stack: the result quad at sp (the jal 0x2A23C4 zeroes it, then w = 1.0), the
    // per-record quad at sp+0x10 and the query point at sp+0x20.
    mem_set(ram, sp, 0, 0x10);
    wr32(ram, sp + 0x0C, 0x3F800000u);
    wr32(ram, sp + 0x20, x);
    wr32(ram, sp + 0x24, y);
    wr32(ram, sp + 0x28, z);
    wr32(ram, sp + 0x2C, 0x3F800000u);
    for (u32 i = 0; i < 3; i++) {
        const u32 slot = 0x3580F0 + 0x1060 * i;
        if (rd32(ram, slot) == 0)
            continue;  // an empty slot: neither the query nor the add runs
        flow_line_dist_quad(ram, slot, sp + 0x10, sp + 0x20, h);
        vec::add4_to(ram, sp, sp, sp + 0x10);  // the jal 0x1D4CF8
    }
    for (u32 a = 0; a < 16; a += 4)  // the lq/sq pair, which ignore the low 4 bits like the port
        wr32(ram, (out & ~15u) + a, rd32(ram, (sp & ~15u) + a));
}

u32 flow_set_38_dist_3d(std::span<u8> ram, u32 table, u32 x, u32 y,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    return dist_table_pair(ram, table, x, y, 0x38, 0, call);
}

u32 flow_set_3c_dist_xz(std::span<u8> ram, u32 table, u32 x, u32 y,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    return dist_table_pair(ram, table, x, y, 0x3C, 1, call);
}

u32 flow_dist_dy(std::span<u8> ram, u32 pa, u32 pb,
                 u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 f0 = vec::dist_dy(vec::load(ByteSpan(ram), pa & ~15u),
                                vec::load(ByteSpan(ram), pb & ~15u));  // the jal 0x1D4D38/0x1D4D78
    if (ee::compare(f0, f0) != 0)  // c.eq.s f0, f0 + bc1t: falls through only on NaN
        call(ram, 0x298110, nullptr, 0);
    return f0;
}

u32 flow_set_40_abs_dy(std::span<u8> ram, u32 table, u32 x, u32 y,
                       u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    return dist_table_pair(ram, table, x, y, 0x40, 2, call);
}

u32 flow_cam_floor_by_side(std::span<u8> ram, u32 cam, u32 f, u32 sp,
                           u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const s32 side = s32(s16(rd16(ram, f + 0x3C)));  // the lh at 0x21D824 (and the jal delay slot)
    u32 fl;
    if (rd16(ram, f + 0x168) == 0x73) {
        // The lwc1 at 0x21D7EC reads f32@(0x73 + 0x4C) with the stale 0x73: dead, the mov.s
        // after the floor query (0x21D80C) overwrites it.
        const u32 a[4] = {0x2CA540, sp, f, 0};
        call(ram, 0x21D528, a, 4);  // the bone-0 world position to the frame scratch
        const u32 p[1] = {sp};
        fl = call(ram, 0x189D18, p, 1);  // the stage floor height under it (f0)
    } else if (const u32 rec = rd32(ram, 0x2DFBBC);
               rec == 0x2DFC44 || rec == 0x2DFC84) {
        fl = rd32(ram, f + 4);  // the round-close gate: the fighter's own f32
    } else {
        const u32 a[2] = {u32(side), 0};
        fl = rd32(ram, call(ram, 0x186C68, a, 2) + 0x4C);  // the side block's floor height
    }
    if (ee::compare(fl, rd32(ram, 0x356C58)) == 0)  // c.eq.s: the -max "no floor" sentinel
        fl = 0;
    wr32(ram, cam + 4 * u32(side) + 0x30, fl);
    return cam + 4 * u32(side);  // the residue v0 at the jr
}

u32 flow_cam_record_write(std::span<u8> ram, u32 cam, u32 f) {
    const u32 idx = u32(s32(s16(rd16(ram, f + 0x3C))));
    const u32 rec = cam + 0x10 * idx;
    bone_world_pos_copy(ram, rec + 0x10, f, 0);  // the jal 0x21D528, bone 0
    const u32 f20 = flow_f32_by_3c(ByteSpan(ram), 0x2CA540, f);
    const s32 mode = s32(s16(rd16(ram, f + 0x40)));
    if (mode == 8 || mode == 0x10 || mode == 0x11) {
        wr32(ram, rec + 0x10, rd32(ram, f + 0x14));
        wr32(ram, rec + 0x18, rd32(ram, f + 0x1C));
    }
    if (rd32(ram, f + 0xC0) == moveset_record(ByteSpan(ram), f, 0x8001) && mode != 8) {
        if (mode != 0x10 && mode != 0x11) {  // the second switch's fallthrough
            wr32(ram, rec + 0x10, rd32(ram, f));
            wr32(ram, rec + 0x18, rd32(ram, f + 8));
        }
        // The table index is (u16(f+0x40) << 16) >> 14 = 4 * s16(f+0x40).
        const u32 table = s16(rd16(ram, f + 0x42)) == 0x12 ? 0x317CD8u : 0x317C88u;
        wr32(ram, rec + 0x14, ee::add(f20, rd32(ram, table + 4 * u32(mode))));
    }
    wr32(ram, rec + 0x1C, 0x3F800000u);  // the lui 0x3F80 / mtc1 1.0f at the jr
    return rec;
}

u32 flow_cam_record_min_1008(std::span<u8> ram, u32 cam, u32 f) {
    flow_cam_record_write(ram, cam, f);
    const u32 idx = u32(s32(s16(rd16(ram, f + 0x3C))));
    if (s32(s16(rd16(ram, f + 0x40))) != 4)
        return 4;  // the addiu 4 that fed the bne at 0x21D6F4 survives as the return value
    const u32 row = cam + 0x10 * idx;
    // The bc1f at 0x21D72C is not a likely branch, so its delay slot (a0 = cam) always runs and
    // the second 0x21D850 call re-reads the same word: the store value equals the compared v.
    const u32 v = ee::add(flow_f32_by_3c(ByteSpan(ram), cam, f), 0x447A0000u);  // + 1008.0
    if (!vec::lt(v, rd32(ram, row + 0x14)))
        return 4u * idx;  // the residue v0 of the jal 0x21D850: s16(f+0x3C) << 2
    wr32(ram, row + 0x14, v);
    return row;
}

void flow_clear_2b61ec_pair(std::span<u8> ram) {
    wr32(ram, 0x2B61EC, 0);
    wr32(ram, 0x2B61F4, 0);
}

u32 flow_player_file(ByteSpan ram, u32 n) { return rd32(ram, 0x3578A0 + 4 * n); }

s32 file_char_id(ByteSpan ram, u32 i) { return s16(rd16(ram, 0x30E100 + 0x1C * i)); }

u32 file_id_10(ByteSpan ram, u32 f) {
    return rd32(ram, 0x30E100 + 0x1C * u32(s32(s16(rd16(ram, f + 0x48)))) + 0x10);
}

u32 fighter_record_31fc40(ByteSpan ram, u32 i) {
    const u32 n = file_id_10(ram, rd32(ram, 0x2A9420 + 4 * i));
    return n < 21 ? 0x31FC40u + 64u * n : 0u;
}

u32 obj_add_f32_14_pair(std::span<u8> ram, u32 x, u32 f) {
    const u32 b = rd32(ram, x + 0x68);  // read twice by the original, nothing writes it between
    wr32(ram, b + 0x14, ee::add(rd32(ram, b + 0x14), f));
    const u32 y = b + 0x30 + 16u * rd32(ram, b + 4);
    wr32(ram, y + 0x14, ee::add(rd32(ram, y + 0x14), f));
    return y + 0x10;
}

u32 flow_3577f0_gate_call_250cd8(std::span<u8> ram,
                                 u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    if (rd32(ram, 0x3577F0) != 1) return 0;
    if (s32(rd32(ram, 0x3577F4)) > 0) return 0;
    const u32 args[4] = {8, 0, 0, 0};
    call(ram, 0x250CD8, args, 4);
    wr32(ram, 0x3577F0, 2);
    return 1;
}

u32 options_theater_flag(ByteSpan ram) { return rd8(ram, options_block_ptr() + 0x75); }

u32 flow_get_3579a8_if7(ByteSpan ram) { return rd32(ram, 0x2A8BF8) == 7 ? rd32(ram, 0x3579A8) : 0; }

s32 flow_get_3578b4_if(ByteSpan ram, u32 v) {
    // bne compares the full registers: the lbu result (≤ 0xFF) only matches v itself.
    return rd8(ram, 0x2A8C26) == v ? s32(s16(rd16(ram, 0x3578B4))) : 0;
}

void flow_clear_3578b4(std::span<u8> ram) { wr16(ram, 0x3578B4, 0); }  // the sh

u32 flow_clear_357870_slot(std::span<u8> ram, u32 i) {
    wr32(ram, 0x357870 + 4 * i, 0);  // the sll 2 + sw in the delay slot
    return 0x357870;                  // v0 = the addiu, unchanged by the addu
}

u32 flow_enable_port(std::span<u8> ram, u32 i, u32 force) {
    if (rd32(ram, 0x357870 + 4 * i) == 0) return 0;  // nothing pending for this port
    // The bnez at 0x1DE48C joins the forced path at the jal 0x1E8870, so 0x3578B4 is cleared
    // on every enable.
    if (slots_all_48_zero_1c_in_3_4(ByteSpan(ram)) == 0 && force == 0) return 0;
    flow_clear_3578b4(ram);
    pad_active_set(ram, i, 1);
    flow_clear_357870_slot(ram, i);
    return 1;
}

u32 flow_set_1b3d6c0_4(std::span<u8> ram, u32 i, u32 v) {
    wr32(ram, 0x1B3D6C0 + 12 * i + 4, v);
    return 0x1B3D6C0;
}

void flow_copy_1b3d6c0_0_8(std::span<u8> ram, u32 i) {
    const u32 e = 0x1B3D6C0 + 12 * i;
    const u32 k = rd32(ram, 0x357D38) - 4;  // the jal 0x1978A0, switch on mode − 4
    if (k >= 10) return;
    if (((0x2ADu >> k) & 1u) == 0) return;  // the jump table at 0x313150: cases 0, 2, 3, 5, 7, 9
    wr32(ram, e + 8, rd32(ram, e));
}

u32 flow_setup_once_39b230(std::span<u8> ram, u32 rec) {
    const s32 type = s8(rd8(ram, rec + 8));  // s1
    if (type == -1) return 0xFFFFFFFFu;      // the v0 = −1 set before the entry test
    const u32 flag = 0x39B230u + 4u * u32(type);
    if (rd32(ram, flag) != 0) return flag;   // this type was already applied
    if (u32(type) >= 6) {                    // the sltiu test: negatives land here too
        wr32(ram, flag, 1);
        return flag;
    }
    const u32 kind = rd16(ram, rec + 2);
    const u32 want = type == 2 ? 4u : type == 3 ? 0x3Du : type == 5 ? 0x44u : 0x13u;
    if (kind == want) {  // the buffer pointer plus the record's offset lands in the heap entry
        const u32 buf = buffer_table_get(ByteSpan(ram), u32(s16(rd16(ram, rec + 4))));
        flow_set_1b3d6c0_4(ram, u32(type), buf + rd32(ram, rec + 0x3C));
    }
    flow_copy_1b3d6c0_0_8(ram, u32(type));
    if (type <= 1) rec48_1cdb1b0_clear9(ram, s32(s16(rd16(ram, rec + 6))));
    if (type == 2) {
        flow_clear_357338_pair(ram);
        flow_clear_node_pool(ram);
    }
    wr32(ram, flag, 1);
    return flag;
}

void flow_copy_1cc98c0(std::span<u8> ram, u32 p) {
    u8 buf[16];
    for (u32 k = 0; k < 16; ++k)
        buf[k] = ram[0x1CC98C0 + k];  // lq reads the whole quad before sq stores it
    for (u32 k = 0; k < 16; ++k)
        ram[p + k] = buf[k];
}

void flow_copy_1cc98d0(std::span<u8> ram, u32 p) {
    u8 buf[16];
    for (u32 k = 0; k < 16; ++k)
        buf[k] = ram[0x1CC98D0 + k];
    for (u32 k = 0; k < 16; ++k)
        ram[p + k] = buf[k];
}

u32 flow_f32_by_3c(ByteSpan ram, u32 table, u32 obj) {
    const s32 idx = s16(rd16(ram, obj + 0x3C));
    return rd32(ram, table + u32(4 * idx) + 0x30);
}

void flow_copy16_by_3c(std::span<u8> ram, u32 dst, u32 table, u32 obj) {
    const s32 idx = s16(rd16(ram, obj + 0x3C));
    // lq/sq mask the low 4 bits of the address.
    const u32 src = (table + u32(16 * idx) + 0x10) & ~15u;
    const u32 d = dst & ~15u;
    u8 buf[16];
    for (u32 k = 0; k < 16; ++k)
        buf[k] = ram[src + k];  // lq reads the whole quad before sq stores it
    for (u32 k = 0; k < 16; ++k)
        ram[d + k] = buf[k];
}

u32 flow_box_test_xz(ByteSpan ram, u32 p, u32 a, u32 b, u32 c, u32 d) {
    u32 lo1, hi1, lo2, hi2;
    if (vec::lt(c, a)) lo1 = c, hi1 = a; else lo1 = a, hi1 = c;  // the c.lt.s / bc1f pair at 0x21CF30
    if (vec::lt(d, b)) lo2 = d, hi2 = b; else lo2 = b, hi2 = d;  // the pair at 0x21CF4C
    const u32 x = rd32(ram, p), z = rd32(ram, p + 8);
    if (!vec::le(lo1, x) || !vec::le(x, hi1)) return 0;  // the c.le.s / bc1f pair at 0x21CF6C
    if (!vec::le(lo2, z)) return 0;                      // the pair at 0x21CF8C
    return vec::le(z, hi2) ? 1 : 0;                      // the bc1tl at 0x21CFA0
}

u32 flow_box_floor_test(std::span<u8> ram, u32 table, u32 objA, u32 objB, u32 sp) {
    if (rd32(ByteSpan(ram), collision_off_addr()) == 1) return 0;
    if (flow_get_357d5c(ByteSpan(ram)) != 5) return 0;
    const u32 b0 = rd32(ram, 0x355744), b1 = rd32(ram, 0x355748), b2 = rd32(ram, 0x35574C),
            b3 = rd32(ram, 0x355750);  // f23..f20, read before the copies
    flow_copy16_by_3c(ram, sp, table, objA);         // the jal 0x21D770, the row on the frame
    flow_copy16_by_3c(ram, sp + 0x10, table, objB);  // the second row at sp + 0x10
    if (flow_box_test_xz(ByteSpan(ram), sp, b0, b1, b2, b3) == 0 &&
        flow_box_test_xz(ByteSpan(ram), sp + 0x10, b0, b1, b2, b3) == 0)
        return 0;
    const u32 sentinel = rd32(ram, 0x356C50);
    if (stage_layer_max_height(ByteSpan(ram), sp, 1) == sentinel) return 0;
    return stage_layer_max_height(ByteSpan(ram), sp + 0x10, 1) != sentinel ? 1 : 0;
}

void flow_blend_dir_to_state(std::span<u8> ram, u32 i, u32 a1, u32 sp) {
    const s32 t = s16(rd16(ram, 0x357978));
    if (t <= 0) return;  // the blez at 0x207648
    const u32 s0 = 0x1B21790u + 0x50u * i;  // the mult's LO in its rd, then the addu
    const u32 tf = ee::from_int(t);         // sll/sra 16 then cvt.s.w
    const u32 state = rd32(ram, 0x2DFBBC);
    u32 f20;
    if (state == 0x2DFC44u || state == 0x2DFC84u)  // the beq/bne pair at 0x207674
        f20 = ee::mul(ee::sub(tf, rd32(ram, state + 0x18)), rd32(ram, 0x3553D4));
    else
        f20 = ee::mul(tf, rd32(ram, 0x3553D8));
    const vec::V4 d = vec::sub4(vec::load(ByteSpan(ram), 0x1B21920u),
                                vec::load(ByteSpan(ram), a1 & ~15u));
    vec::store(ram, sp, d);  // the lqc2/sqc2 through the frame
    const u32 len = ee::sqrt(  // the mula/madda/madd pair and the sqrt.s at 0x460C0304
        ee::madd(ee::madd(ee::mul(d.v[0], d.v[0]), d.v[1], d.v[1]), d.v[2], d.v[2]));
    f20 = ee::mul(f20, progress_ratio(len, 0x447A0000u, rd32(ram, 0x3553DC)));  // the jal 0x206AD8
    vec::normalize3_to(ram, sp, sp);  // the jal 0x1D4E90
    obj_lerp_quad_w0(ram, rd32(ram, s0 + 4) + 0x70, sp, rd32(ram, s0 + 4) + 0x70, f20);  // the jal 0x206A78
    obj_lerp_quad_w0(ram, rd32(ram, s0 + 4) + 0x60, s0 + 0x40, rd32(ram, s0 + 4) + 0x60, f20);
}

void flow_clear_1cc9cb4_pair(std::span<u8> ram) {
    wr32(ram, 0x1CC9CB4, 0);
    wr32(ram, 0x1CC9CB8, 0);
}

u32 flow_get_357784(ByteSpan ram) { return rd32(ram, kHitList); }

u32 flow_get_357788(ByteSpan ram) { return rd32(ram, 0x357788); }

u32 flow_get_3577e0(ByteSpan ram) { return rd32(ram, 0x3577E0); }

u32 flow_get_357864(ByteSpan ram) { return rd32(ram, 0x357864); }

s32 flow_get_3564b8(ByteSpan ram) { return s32(s8(rd8(ram, 0x3564B8))); }

u32 flow_get_356710(ByteSpan ram) { return rd32(ram, 0x356710); }

void flow_set_3560f0(std::span<u8> ram, u32 v) { wr32(ram, 0x3560F0, v); }

u32 flow_get_357814(ByteSpan ram) { return rd32(ram, 0x357814); }

u32 flow_get_357818(ByteSpan ram) { return rd32(ram, 0x357818); }

u32 flow_state(ByteSpan ram) { return rd32(ram, 0x357830); }

u32 flow_gate_one(ByteSpan) { return 1; }

void flow_set_1e375e0_pair(std::span<u8> ram, u32 a, u32 b, u32 word) {
    wr32(ram, 0x1E375E0 + 0x10, a);
    wr32(ram, 0x1E375E0 + 0x14, b);
    if (a == 0 || b == 0)
        flow_set_1cc9420(ram, word, 1);  // the original's jal 0x215510(word, 1)
    else
        wr32(ram, 0x1E375E0 + 8, 0);
}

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
            people_may(true); // what is only drawn of them, beside the hits
            call(ram, h, 0x19A7B0, 0x25B330, {0});
            people_may(false);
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
            people_over(ram);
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
    constexpr u32 kRoundState = 0x357830, kRoundPending = 0x357834, kLive = 5; // round_flow.md
    if (rd32(ram, kRoundState) != kLive || rd32(ram, kRoundPending) != kLive)
        cloth_older_over(); // the last frame's cloth: the round's other states set the fighters anew
    const u32 play = frame_head(ram, h);
    if (play == 0 || round_closing(ram))
        cloth_older_over(); // here others than the motion step may set the fighters
    cloth_may();
    frame_movement(ram, play, h);
    if (play == 0 || round_closing(ram))
        first_chains_over();
    call(ram, h, 0x19A790, 0x216BB8); // 0x19A790 is only this call
    stage_ahead(ram); // the camera is where the drawing will have it
    frame_hits(ram, play, h);
    const s32 r = s16(call(ram, h, 0x19AA48, 0x1BB590));
    cloth_done(); // what frame_movement left to the helper
    if (!exact_picture) // before the round is on, a few of those that will be read: then the round has fewer to do
        first_poses_some(ram, hook_call_f, rd32(ram, kRoundState) == kLive ? 0 : 4);
    return r;
}

u32 fight_tick(std::span<u8> ram, u32 ctx, const FrameHooks& h) {
    if (fight_frame(ram, h) < 0x1D)
        return 0;
    first_chains_over(), cloth_over(); // what comes now may set the fighters anew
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

// The static tables of the animation command processor (anim_cmd.md §1). gp = 0x35CB70.
namespace anim {
// The command jump table u32[9] @ 0x31CB10, indexed by cmd >> 12.
static constexpr u32 kOps[9] = {0x225F00, 0x225C34, 0x225B34, 0x225BA4, 0x225C10,
                                0x225C1C, 0x225F00, 0x225C34, 0x225EC8};
// The 0x2256B0 id tables picked by rand_pick(4) (0x356F30) and rand_pick(2) (0x356F38); the
// bone-count tables 0x31CB38 and 0x356F28; the impact tables 0x356F40..0x356F78.
constexpr u32 kId4 = 0x356F30, kId2 = 0x356F38, kBone31 = 0x31CB38, kBone35 = 0x356F28;
} // namespace anim

// The impact-sound block of anim_cmd.md §3 (the 0x225D30 shape): X is the fighter whose
// lbu(u32 f+0xC0 + 0x2C) gate, lh+0x152 move id and u32+0xEF4 bit 3 drive the choice, and the
// sound plays on X's own side. The same shape returns three times in 0x226370.
static void impact_sound(std::span<u8> ram, u32 X,
                         u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 ten[1] = {0xA};
    call(ram, 0x20E038, ten, 1);  // 0x225D30: the result goes to the frame, unread
    const u32 gate[1] = {rd8(ram, rd32(ram, X + 0xC0) + 0x2C)};
    const u32 r = call(ram, 0x2001A0, gate, 1);
    const s32 v = s32(s16(rd16(ram, X + 0x152)));
    u32 id;
    if (r != 0) {  // 0x225D50: the fixed ids; the movz leaves 0x7013 when 0x20 < v, else 0x7011
        id = v < 0xD ? 0x700Fu : (v < 0x17 ? 0x7012u : (0x20 < v ? 0x7013u : 0x7011u));
    } else if (rd32(ram, X + 0xEF4) & 8) {  // 0x225D94: the rand tables 0x356F40..0x356F58
        const u32 rn = call(ram, 0x2A2538, nullptr, 0);
        if (v < 0xD)
            id = rd16(ram, 0x356F40 + ((rn >> 6) & 2));
        else if (v < 0x17)
            id = rd16(ram, 0x356F48);
        else if (v < 0x21)
            id = rd16(ram, 0x356F50);
        else
            id = rd16(ram, 0x356F58);
    } else {  // 0x225DF4: the rand tables 0x356F60..0x356F78
        const u32 rn = call(ram, 0x2A2538, nullptr, 0);
        if (v < 0xD)
            id = rd16(ram, 0x356F60 + ((rn >> 6) & 2));
        else if (v < 0x17)
            id = rd16(ram, 0x356F68);
        else if (v < 0x21)
            id = rd16(ram, 0x356F70);
        else
            id = rd16(ram, 0x356F78);
    }
    const u32 sargs[3] = {id, u32(s32(s16(rd16(ram, X + 0x3C)))), 0x10F};
    call(ram, 0x2248A0, sargs, 3);
}

// The 0x2240B8/0x2248A0 pair of the tail (anim_cmd.md §2.7): the bone code 0x225530(f, 6) picks
// a move id through 0x2240B8(f, code, (s32(f+0xEF4) >> 3) & 1), and the result plays on f's side.
static void tail_pair_sound(std::span<u8> ram, u32 f,
                            u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    const u32 bone[2] = {f, 6};
    const u32 code = call(ram, 0x225530, bone, 2);
    const u32 pick[3] = {f, code, (u32(s32(rd32(ram, f + 0xEF4)) >> 3)) & 1};
    const u32 id = call(ram, 0x2240B8, pick, 3);
    const u32 sargs[3] = {id, u32(s32(s16(rd16(ram, f + 0x3C)))), 0x10F};
    call(ram, 0x2248A0, sargs, 3);
}

void anim_cmd_step(std::span<u8> ram, u32 f, u32 other, u32 flag,
                   u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    // The registers the original keeps live across its control flow, as locals (anim_cmd.md §2).
    u32 s5 = 0;        // the played flag of gate A, cases 2/3 and the first rand block
    u32 sp10 = 0;      // the played flag of gate B, checked by cases 1/7
    const u32 side = u32(s32(s16(rd16(ram, f + 0x3C))));  // s6
    const u32 st = rd32(ram, f + 0x44);                   // s0
    u32 stream = rd32(ram, rd32(ram, f + 0xC0) + 0x20);   // s3, read before the 0x186BC8 call
    u32 w186 = 0;      // the 0x186BC8 result, kept at sp+0x14
    auto sound = [&](u32 id, u32 a1) {
        const u32 a[3] = {id, a1, 0x10F};
        call(ram, 0x2248A0, a, 3);
    };
    auto side16 = [&](u32 fighter) { return u32(s32(s16(rd16(ram, fighter + 0x3C)))); };
    auto rand_pick = [&](u32 n) { return call(ram, 0x20E038, &n, 1); };
    auto rand_lcg = [&]() { return call(ram, 0x2A2538, nullptr, 0); };
    auto mode = [&]() { return rd32(ram, 0x2A8BF8); };  // the lw -0x7408($fp) of the original
    // The gate of the two rand blocks (anim_cmd.md §2.8): the f+0x4C state must be 6, or 0 with
    // the u32@(u32 f+0xF08 + 0x170) word not 0x63 (0x22608C jumps to the beqz at 0x2260A0 with
    // v1 = x != 0x63, and v1 != 0 falls through to the rand).
    auto state_gate = [&]() {
        const u32 c = rd32(ram, f + 0x4C);
        return c != 0 ? c == 6 : (rd32(ram, rd32(ram, f + 0xF08) + 0x170) ^ 0x63u) != 0;
    };
    // The first rand block 0x225F64 (anim_cmd.md §2.8): the 0x225F70 delay slot zeroes s3, the
    // stream cursor, so the s5 = s3 handoffs below are s5 = 0. The gate v1 is set when the state
    // is 6, or 0 with the u32@(u32 f+0xF08 + 0x170) word not 0x63 (0x225F90 sltu); only with v1
    // set does the block read the 0x35601C global (the 0x225FA4 delay slot) and maybe queue a
    // move with a2 = 6, which leaves s3 = 1 (0x225FF4) so s5 = 1 (0x22601C).
    auto first_block = [&]() {
        if (s32(rd32(ram, f + 0x44)) >= 0x17) {  // 0x225F6C: v1 = 0
            s5 = 0;
            return;
        }
        const u32 c = rd32(ram, f + 0x4C);
        const bool v1 = c != 0 ? c == 6 : (rd32(ram, rd32(ram, f + 0xF08) + 0x170) ^ 0x63u) != 0;
        if (!v1) {  // 0x225FA0 falls through to the 0x225FA8 branch
            s5 = 0;
            return;
        }
        if ((rd32(ram, 0x35601C) & 3) == 0) {  // 0x225FB4: s5 = s3 = 0
            s5 = 0;
            return;
        }
        const u32 st_now = rd32(ram, f + 0x44);  // the delay slot at 0x225FC0
        const u32 r = call(ram, 0x226DE0, &st_now, 1);
        s32 n;
        u32 base;
        if (s32(s16(rd16(ram, other + 0x152))) < 0x14) {
            n = s32(s16(rd16(ram, r + 0x18)));
            base = rd32(ram, r + 0x20);
        } else {
            n = s32(s16(rd16(ram, r + 0x1A)));
            base = rd32(ram, r + 0x24);
        }
        if (n <= 0) {  // 0x225FE8: s5 = s3 = 0
            s5 = 0;
            return;
        }
        const u32 idx = u32((s32(rand_lcg() & 0xFF) * n) >> 8) << 1;
        const u32 q[3] = {f, rd16(ram, base + idx), 6};
        call(ram, 0x2256B0, q, 3);
        s5 = 1;  // 0x22601C: s5 = s3 = 1 (0x225FF4)
    };
    // The bone-count check 0x226244: f's bone id must be one below the record's bone count.
    auto bone_check = [&]() {
        const u32 v1 = rd8(ram, rd32(ram, f + 0xC0) + 0x30);
        if (s32(s16(rd16(ram, f + 0x94))) != s32(v1) - 1)
            return;
        if (rd8(ram, f + 0x266) == 0)
            return;
        u32 ef4;
        if (flag != 0) {
            const u32 one[1] = {3};
            if (call(ram, 0x2254F8, one, 1) == 0)
                return;
            ef4 = rd32(ram, f + 0xEF4);
        } else {
            ef4 = rd32(ram, f + 0xEF4);
        }
        u32 id;
        if ((ef4 & 8) != 0 && s32(s16(rd16(ram, f + 0x94))) < 9) {
            id = rd16(ram, anim::kBone31 + ((rand_lcg() >> 5) & 6));
        } else {
            const u32 rn = rand_lcg() & 0xFF;
            id = rd16(ram, anim::kBone35 + 2 * u32((rn * 3) >> 8));
        }
        sound(id, side16(f));
    };
    // The final 0x2262FC: the blez skips the store, so f+0xF00 decrements only while it is positive.
    auto final_dec = [&]() {
        const u32 v = rd32(ram, f + 0xF00);
        if (s32(v) > 0)
            wr32(ram, f + 0xF00, v - 1);
    };
    // The 0x224038 looping sound of 0x226224.
    auto sound_224038 = [&]() {
        const u32 bone[2] = {f, 6};
        const u32 code = call(ram, 0x225530, bone, 2);
        const u32 two[2] = {f, code};
        const u32 id = call(ram, 0x224038, two, 2);
        sound(id, side16(f));
    };
    // The seven gates of cases 2 and 3 (0x225B34/0x225BA4).
    auto case_gates = [&]() {
        return s32(s16(rd16(ram, f + 0x94))) == 1 && rd8(ram, f + 0x266) != 0 &&
               rd32(ram, f + 0x6BC) != 0 && rd32(ram, f + 0xF00) == 0 && s5 == 0 && flag == 0 &&
               rd32(ram, f + 0xEF8) == 0;
    };

    {  // 0x225A20: the stream is read, F04 cleared, then the 0x186BC8 call feeds the 0x18B block
        wr32(ram, f + 0xF04, 0);  // the jal delay slot
        const u32 a[1] = {side};
        w186 = call(ram, 0x186BC8, a, 1);
    }
    if (s32(mode()) != 7) {  // 0x225A3C: both gates are skipped in mode 7
        if (rd8(ram, f + 0x264) != 0 && flag == 0) {  // gate A (0x225A44)
            const u32 r = call(ram, 0x226DE0, &st, 1);
            const s32 n = s32(s16(rd16(ram, r + 6)));
            if (n > 0) {
                s5 = 1;  // the delay slot of the 0x20E038 call
                const u32 id = (rand_pick(u32(n)) | 0x4000) & 0xFFFF;
                const u32 q[3] = {f, id, 0};
                call(ram, 0x2256B0, q, 3);
                wr32(ram, f + 0xEF8, 1);
            }
        }
        // gate B (0x225AA0): the 0x7010/0x7013 sound, and the sp+0x10 flag cases 1/7 check
        if (flag == 0 && other != 0 && rd32(ram, other + 0x6BC) == 0 &&
            rd8(ram, other + 0x257) != 0) {
            sp10 = 1;
            const u32 gate[1] = {rd8(ram, rd32(ram, f + 0xC0) + 0x2C)};
            const u32 r = call(ram, 0x2001A0, gate, 1);
            sound(r != 0 ? 0x7013u : 0x7010u, side);
        }
    }
    // 0x225AF0: no stream, or a stream that starts with the terminator, goes straight to the tail.
    if (stream == 0 || rd16(ram, stream) == 0xFFFF)
        goto tail;
    for (u32 s7 = 0;;) {  // the command loop, at most three commands (0x225B04)
        const u32 cmd = rd16(ram, stream);
        const u32 op = cmd >> 12;
        const u32 a1 = cmd & 0xFFF;
        if (op < 9) {
            switch (anim::kOps[op]) {
            case 0x225C34: {  // cases 1 and 7
                if (rd8(ram, f + 0x258) == 0 || sp10 != 0)
                    break;
                if (flag == 0 && s32(mode()) == 9) {  // the reaction record {1, 1, cmd}
                    const u32 rec = 0x1CCA948 + side * 12;
                    wr32(ram, rec, 1);
                    wr32(ram, rec + 4, 1);
                    wr16(ram, rec + 8, u16(cmd));
                    break;
                }
                if (rd8(ram, other + 0x256) == 0) {  // 0x225CD8: the EF4/EFC gate, then the ids
                    if ((rd32(ram, other + 0xEF4) & 2) != 0 && rd32(ram, other + 0xEFC) != 0) {
                        const u32 id = rd16(ram, anim::kId2 + 2 * rand_pick(2));
                        sound(id, side16(other));
                        break;
                    }
                    if (cmd == 0x7000 || cmd == 0x700C || cmd == 0x700D || cmd == 0x700F) {
                        impact_sound(ram, f, call);
                        break;
                    }
                    rand_pick(0xA);  // 0x225E64: the result goes to the frame, unread
                    sound(cmd, side16(other));
                    break;
                }
                if (rd32(ram, other + 0xEFC) != 0 && (rd32(ram, other + 0xEF4) & 2) != 0) {
                    const u32 id = rd16(ram, anim::kId4 + 2 * rand_pick(4));
                    const u32 q[3] = {other, id, 0xA};
                    call(ram, 0x2256B0, q, 3);
                    break;
                }
                rand_pick(0xA);  // 0x225CB4: both calls are dead, the sound is 0x7016
                {
                    const u32 gate[1] = {rd8(ram, rd32(ram, f + 0xC0) + 0x2C)};
                    call(ram, 0x2001A0, gate, 1);
                }
                sound(0x7016, side16(other));
                break;
            }
            case 0x225B34:  // case 2: the seven gates, then the move and the 0x226DE0 into F00
                if (case_gates()) {
                    const u32 q[3] = {f, cmd, 1};
                    call(ram, 0x2256B0, q, 3);
                    const u32 r = call(ram, 0x226DE0, &side, 1);
                    // 0x225BA0 loads v1 = lh(r+0x14) and the b lands on 0x225EFC: F00 = v1.
                    wr32(ram, f + 0xF00, u32(s32(s16(rd16(ram, r + 0x14)))));
                }
                break;  // 0x225F00: the s7++ and the loop continue, like every other case
            case 0x225BA4:  // case 3: the same gates, then the move with a2 = 2
                if (case_gates()) {
                    const u32 q[3] = {f, cmd, 2};
                    call(ram, 0x2256B0, q, 3);
                    s5 = 1;  // the delay slot of the call
                }
                break;
            case 0x225C10:  // case 4: the command is the sound id
                sound(cmd, side);
                break;
            case 0x225C1C: {  // case 5
                const u32 q[3] = {f, cmd, 3};
                call(ram, 0x2256B0, q, 3);
                break;
            }
            case 0x225EC8:  // case 8: the F04/F00 flags by a1, always counted
                if (a1 == 0)
                    wr32(ram, f + 0xF04, 1);
                else if (a1 == 2)
                    wr32(ram, f + 0xF00, 1);
                break;
            default:  // ops 0 and 6: counted only
                break;
            }
        }
        if (++s7 >= 3)
            goto tail;
        stream += 2;
        if (rd16(ram, stream) == 0xFFFF)
            goto tail;
    }

tail:  // 0x225F20: the tail after the loop
    if (rd8(ram, f + 0x254) != 0)
        call(ram, 0x224BA8, nullptr, 0);
    if (flag != 0 || s5 != 0)
        goto f04_check;
    if (rd32(ram, f + 0xEF8) == 0 && rd8(ram, f + 0x257) != 0 && other != 0)
        first_block();  // 0x225F44–0x225F5C
    // 0x226020: every gate failure lands on the 0x226114/0x226118 F04 check (the delay slots and
    // the 0x226114 lw all leave v0 = f+0xF04), so the block just falls through to f04_check.
    if (s5 == 0 && rd32(ram, f + 0xF00) == 0 && rd16(ram, f + 0x152) != 0 &&
        rd8(ram, f + 0x170) != 0x0A && rd16(ram, f + 0x14C) == 0 && rd8(ram, f + 0x25F) != 0) {
        if (s32(rd32(ram, f + 0x44)) >= 0x17 || !state_gate()) {  // 0x2260A4 zeroes v0: F00 = 0
            wr32(ram, f + 0xF00, 0);
        } else {
            const u32 rv = rand_lcg();
            if ((rv & 1) == 0) {
                wr32(ram, f + 0xF00, 0);  // 0x2260B4 jumps to 0x226114, F00 stays 0
            } else {
                const u32 st_now = rd32(ram, f + 0x44);  // re-read at 0x2260C0
                const u32 r = call(ram, 0x226DE0, &st_now, 1);
                const s32 n = s32(s16(rd16(ram, r + 0x16)));
                if (n <= 0) {
                    wr32(ram, f + 0xF00, 0);
                } else {
                    const u32 idx = u32((s32(rand_lcg() & 0xFF) * n) >> 8) << 1;
                    const u32 q[3] = {f, rd16(ram, rd32(ram, r + 0x1C) + idx), 7};
                    call(ram, 0x2256B0, q, 3);
                    wr32(ram, f + 0xF00, u32(s32(s16(rd16(ram, r + 0x14)))));  // 0x226108
                }
            }
        }
    }
f04_check:  // 0x226114
    if (rd32(ram, f + 0xF04) != 0) {
        bone_check();
        final_dec();
        return;
    }
    if (s32(s16(rd16(ram, f + 0x94))) == s32(rd8(ram, rd32(ram, f + 0xC0) + 0x1D))) {
        if (s32(s16(rd16(ram, f + 0x94))) == 1) {  // 0x226134: the beql to the 0x18B block
            if (rd8(ram, f + 0x262) == 0)
                goto block_18b;
            tail_pair_sound(ram, f, call);  // 0x226170
            bone_check();
            final_dec();
            return;
        }
        goto flag_d;
    }
    if (rd8(ram, f + 0x262) != 0) {
        tail_pair_sound(ram, f, call);
        bone_check();
        final_dec();
        return;
    }
    goto block_18b;
flag_d:  // 0x22613C
    if (flag == 0) {
        sound(0x1017, side);
        bone_check();
        final_dec();
        return;
    }
    {
        const u32 a[2] = {0xD, side};
        if (call(ram, 0x2254F8, a, 2) == 0) {
            bone_check();
            final_dec();
            return;
        }
    }
    sound(0x1017, side);
    bone_check();
    final_dec();
    return;

block_18b:  // 0x2261A4, a1 = lbu(f+0x18B)
    if ((rd8(ram, f + 0x18B) & 2) != 0 && (w186 & 3) != 0) {
        tail_pair_sound(ram, f, call);
        bone_check();
        final_dec();
        return;
    }
    u32 a1_18b = rd8(ram, f + 0x18B);  // the a1 the 0x2254F8 call gets
    if (rd8(ram, f + 0x263) == 0) {    // 0x2261EC
        if ((a1_18b & 4) == 0) {
            bone_check();
            final_dec();
            return;
        }
        if ((w186 & 0x40) == 0) {  // 0x226204: the jump into the bone check
            bone_check();
            final_dec();
            return;
        }
        a1_18b = w186;  // 0x2261FC: a1 becomes the 0x186BC8 result
    }
    if (flag != 0) {  // 0x22620C
        const u32 a[2] = {0, a1_18b};
        if (call(ram, 0x2254F8, a, 2) == 0) {
            bone_check();
            final_dec();
            return;
        }
    }
    sound_224038();
    bone_check();
    final_dec();
}

// The reaction processor 0x226370 (anim_cmd.md §4): the two reaction queues 0x1CCA948 and 0x1CCA954,
// then one pass over the fighters in state 6 that runs the command processor with flag 1 and plays
// what the side of s3 queued. The unported callees go through `call` as in anim_cmd_step.
u32 reaction_step(std::span<u8> ram, u32 a0, u32 a1,
                  u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    auto side16 = [&](u32 x) { return u32(s32(s16(rd16(ram, x + 0x3C)))); };
    auto sound = [&](u32 id, u32 a1v) {
        const u32 a[3] = {id, a1v, 0x10F};
        call(ram, 0x2248A0, a, 3);
    };
    auto rand_pick = [&](u32 n) { return call(ram, 0x20E038, &n, 1); };
    auto dead_rand = [&]() {  // the rand_pick(0xA) whose result the original stores unread
        const u32 ten[1] = {0xA};
        call(ram, 0x20E038, ten, 1);
    };
    auto dead_gate = [&](u32 x) {  // the 0x2001A0 call whose result only feeds the movn the path skips
        const u32 g[1] = {rd8(ram, rd32(ram, x + 0xC0) + 0x2C)};
        call(ram, 0x2001A0, g, 1);
    };
    const auto in_set = [](u32 v) { return v == 0x7000 || v == 0x700C || v == 0x700D || v == 0x700F; };
    // One queue: X is the fighter whose 0x256/0x257 bytes and EFC/EF4 words gate the two halves,
    // Y the one whose record feeds the dead 0x2001A0 gate and whose side the impact block plays on.
    // A half that ran jumps past the other: sub2 only runs when sub1 was skipped (0x22643C/0x226474).
    auto queue_pair = [&](u32 base, u32 X, u32 Y) {
        if (s32(rd32(ram, base)) > 0 && rd8(ram, X + 0x256) != 0) {  // 0x2263E4 / 0x22666C
            if (rd32(ram, X + 0xEFC) != 0 && (rd32(ram, X + 0xEF4) & 2) != 0) {
                const u32 q[3] = {X, rd16(ram, anim::kId4 + 2 * rand_pick(4)), 0xA};
                call(ram, 0x2256B0, q, 3);
            } else {
                dead_rand();
                dead_gate(Y);
                sound(0x7016, side16(X));
            }
            wr32(ram, base, rd32(ram, base) - 1);
            return;
        }
        if (s32(rd32(ram, base + 4)) > 0 && rd8(ram, X + 0x257) != 0) {  // 0x22647C / 0x226700
            const u32 cmd = rd16(ram, base + 8);
            if ((rd32(ram, X + 0xEF4) & 2) != 0 && rd32(ram, X + 0xEFC) != 0) {
                sound(rd16(ram, anim::kId2 + 2 * rand_pick(2)), side16(X));
            } else if (in_set(cmd)) {
                impact_sound(ram, Y, call);
            } else {
                dead_rand();
                sound(cmd, side16(X));
            }
            wr32(ram, base + 4, rd32(ram, base + 4) - 1);
        }
    };
    if (s32(rd32(ram, 0x2A8BF8)) != 9) {  // 0x2263A4: mode 9 only, but the tail still clears
        call(ram, 0x226338, nullptr, 0);
        return 0;
    }
    u32 s3 = a0;  // 0x2263AC: flow state 0x15 with the 0x2A8C21 byte unset picks a1
    if (call(ram, 0x1BB590, nullptr, 0) == 0x15 && rd8(ram, 0x2A8C21) == 0)
        s3 = a1;
    if (rd8(ram, a0 + 0x19B) != 0)  // 0x2263D8
        queue_pair(0x1CCA948, a1, a0);
    if (rd8(ram, a1 + 0x19B) != 0)  // 0x22665C
        queue_pair(0x1CCA954, a0, a1);
    const u32 s4 = 0x1CCA948 + 12 * u32(s32(s16(rd16(ram, s3 + 0x3C))));  // 0x2268E0
    for (u32 i = 0; i < call(ram, 0x1B9DF8, nullptr, 0);) {  // 0x226BA8: the count is re-read
        const u32 g = call(ram, 0x1B9E08, &i, 1);
        if (rd32(ram, g + 0x4C) != 6) {
            ++i;
            continue;
        }
        wr32(ram, g + 0xEF4, 0);  // 0x22691C
        const u32 step[3] = {g, s3, 1};
        call(ram, 0x2259D0, step, 3);
        if (s32(rd32(ram, s4 + 4)) > 0 && rd8(ram, g + 0x256) != 0) {  // 0x226930
            if (rd32(ram, g + 0xEFC) != 0 && (rd32(ram, g + 0xEF4) & 2) != 0) {
                const u32 q[3] = {g, rd16(ram, anim::kId4 + 2 * rand_pick(4)), 0xA};
                call(ram, 0x2256B0, q, 3);
            } else {
                dead_rand();
                dead_gate(s3);
                sound(0x7016, side16(g));
            }
            wr32(ram, s4 + 4, rd32(ram, s4 + 4) - 1);
        } else if (s32(rd32(ram, s4)) > 0 && rd8(ram, g + 0x257) != 0) {  // 0x2269C8 / 0x2269D0
            const u32 cmd = rd16(ram, s4 + 8);
            if ((rd32(ram, g + 0xEF4) & 2) != 0 && rd32(ram, g + 0xEFC) != 0) {
                sound(rd16(ram, anim::kId2 + 2 * rand_pick(2)), side16(g));
            } else if (in_set(cmd)) {
                impact_sound(ram, s3, call);
            } else {
                dead_rand();
                sound(cmd, side16(g));
            }
            wr32(ram, s4, rd32(ram, s4) - 1);
        }
        ++i;
    }
    call(ram, 0x226338, nullptr, 0);  // 0x226BBC
    return 0;
}

// fn @ 0x207B80(id, quad): the render-side end-pose apply (anim_cmd.md §5). The port follows the
// original register by register where its residues are observable: the blend loop's second scale
// multiplies bone + 0x10 (the 0x208148 delay slot runs before the callee reads a1), and the
// 0x1D4DB8/0x1D4CF8 pairs run through stack temps the port keeps in locals (the temps' addresses
// are never observable: they are the original's frame).
void end_pose_apply(std::span<u8> ram, u32 id, u32 quad,
                    u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    if (flow_mode(ram) == 6)  // 0x207BC4
        return;
    const u32 B = 0x1B21790u + u32(u64(id) * 0x50);  // the mult's low word, then the addu
    const u32 q0 = rd32(ram, quad), q1 = rd32(ram, quad + 4), q2 = rd32(ram, quad + 8);
    const u32 A = rd32(ram, B + 0x08);
    constexpr u32 one = 0x3F800000u;  // 1.0f

    // §5.1: the rsqrt pass over the A array; f4 sums the stored words (re-read, delay slot).
    u32 f4 = 0;
    if (s32(rd32(ram, B + 0x14)) > 0) {
        for (u32 i = 0;;) {
            const u32 p = A + i * 0x30 + 0x10;
            const u32 dx = ee::sub(q0, rd32(ram, p));
            u32 acc = ee::mul(dx, dx);  // mula.s
            const u32 dy = ee::sub(q1, rd32(ram, p + 4));
            acc = ee::madd(acc, dy, dy);  // madda.s
            const u32 dz = ee::sub(q2, rd32(ram, p + 8));
            const u32 r = ee::rsqrt(one, ee::madd(acc, dz, dz));  // madd.s f1,f0,f0; rsqrt.s
            wr32(ram, A + i * 0x30 + 0x20, r);
            f4 = ee::add(f4, rd32(ram, A + i * 0x30 + 0x20));
            ++i;
            if (!(s32(i) < s32(rd32(ram, B + 0x14))))
                break;
        }
    }

    if (ee::compare(f4, 0) == 0) {  // c.eq.s f4, 0 at 0x207CAC
        // The zero-sum pass: A+0x30i+0x24 = 1.0 / float(n) for every i (the bc1t delay slot at
        // 0x207CB8 leaves v1 = n, and the loop reloads it from B+0x14 each step).
        const u32 n = rd32(ram, B + 0x14);
        if (s32(n) > 0) {
            for (u32 i = 0;;) {
                wr32(ram, A + i * 0x30 + 0x24, ee::div(one, ee::from_int(s32(n))));
                ++i;
                if (!(s32(i) < s32(rd32(ram, B + 0x14))))
                    break;
            }
        }
    } else if (s32(rd32(ram, B + 0x14)) > 0) {
        u32 f1 = 0;
        for (u32 i = 0;;) {
            const u32 p = A + i * 0x30;
            wr32(ram, p + 0x28, ee::div(rd32(ram, p + 0x20), f4));
            f1 = ee::add(f1, rd32(ram, p + 0x28));
            ++i;
            if (!(s32(i) < s32(rd32(ram, B + 0x14))))
                break;
        }
        for (u32 i = 0;;) {
            const u32 p = A + i * 0x30;
            wr32(ram, p + 0x24, ee::div(rd32(ram, p + 0x28), f1));
            ++i;
            if (!(s32(i) < s32(rd32(ram, B + 0x14))))
                break;
        }
    }

    // §5.3: zero the 16 bytes at n1, then n1 += (A + 0x30i) · (A+0x30i+0x24) for i < n.
    {
        const u32 n1 = rd32(ram, B);
        for (u32 k = 0; k < 4; ++k)
            wr32(ram, n1 + 4 * k, 0);
        if (s32(rd32(ram, B + 0x14)) > 0) {
            for (u32 i = 0;;) {
                const u32 p = A + i * 0x30;
                const u32 f = rd32(ram, p + 0x24);
                const u32 d = rd32(ram, B) & ~15u;  // the add4_to's lqc2/sqc2 mask
                for (u32 k = 0; k < 4; ++k)
                    wr32(ram, d + 4 * k,
                         ee::add(rd32(ram, d + 4 * k), ee::mul(rd32(ram, p + 4 * k), f)));
                ++i;
                if (!(s32(i) < s32(rd32(ram, B + 0x14))))
                    break;
            }
        }
        wr32(ram, rd32(ram, B) + 0xC, one);  // 0x207E44: n1+0xC = 1.0
    }

    // §5.4: the fp loop. The bc1t delay slot at 0x207F1C always reloads v1 from sp+0x38 = B+0x18,
    // so every count read in the loop is at B+0x18+2fp whatever the previous pass left behind.
    for (u32 fp = 0; fp < 3;) {
        const u32 a3 = fp << 1;
        u32 t0 = 0;
        u32 f4f = 0;  // f4, reset at the loop top (0x207E58)
        const u32 IDX = rd32(ram, B + 0x20 + 4 * fp);
        const u32 bone_base = rd32(ram, B + 0x0C);
        const u32 cnt_addr0 = B + 0x18 + a3;  // 0x207E48/0x2081A8 both load sp+0x38 = B+0x18
        if (rd16(ram, cnt_addr0) != 0) {
            for (u32 j = 0;;) {
                const u32 bone = bone_base + rd16(ram, IDX + 2 * j) * 0x40;
                const u32 dx = ee::sub(q0, rd32(ram, bone + 0x20));
                u32 acc = ee::mul(dx, dx);
                const u32 dy = ee::sub(q1, rd32(ram, bone + 0x24));
                acc = ee::madd(acc, dy, dy);
                const u32 dz = ee::sub(q2, rd32(ram, bone + 0x28));
                wr32(ram, bone + 0x30, ee::rsqrt(one, ee::madd(acc, dz, dz)));
                ++j;
                ++t0;
                f4f = ee::add(f4f, rd32(ram, bone + 0x30));
                if (!(s32(j) < s32(rd16(ram, cnt_addr0))))
                    break;
            }
        }
        if (ee::compare(f4f, 0) != 0) {
            u32 f1 = 0;
            const u32 cnt_addr = cnt_addr0;
            if (rd16(ram, cnt_addr) != 0) {
                for (u32 j = 0;;) {
                    const u32 bone = bone_base + rd16(ram, IDX + 2 * j) * 0x40;
                    wr32(ram, bone + 0x34, ee::div(rd32(ram, bone + 0x30), f4f));
                    f1 = ee::add(f1, rd32(ram, bone + 0x34));
                    ++j;
                    if (!(s32(j) < s32(rd16(ram, cnt_addr))))
                        break;
                }
                if (rd16(ram, cnt_addr) != 0) {
                    for (u32 j = 0;;) {
                        const u32 bone = bone_base + rd16(ram, IDX + 2 * j) * 0x40;
                        if (u32(rd16(ram, bone + 0x3E) - 1) == fp)
                            wr32(ram, bone + 0x38, ee::div(rd32(ram, bone + 0x34), f1));
                        ++j;
                        if (!(s32(j) < s32(rd16(ram, cnt_addr))))
                            break;
                    }
                }
            }
        } else {
            // The zero-sum pass: bone+0x38 = 1.0 / float(t0) for every j, t0 = the loop-1 count.
            const u32 cnt_addr = cnt_addr0;  // v1 = B+0x18 from the bc1t delay slot (0x207F1C)
            if (rd16(ram, cnt_addr) != 0) {
                const u32 q = ee::div(one, ee::from_int(s32(t0)));
                for (u32 j = 0;;) {
                    const u32 bone = bone_base + rd16(ram, IDX + 2 * j) * 0x40;
                    wr32(ram, bone + 0x38, q);
                    ++j;
                    if (!(s32(j) < s32(rd16(ram, cnt_addr))))
                        break;
                }
            }
        }

        // The blend tail: zero the two output quads, add bone[0..3] · bone+0x38 into both,
        // then normalize the second in place.
        const u32 n2 = rd32(ram, B + 0x04);
        for (u32 k = 0; k < 4; ++k) {
            wr32(ram, n2 + fp * 0x30 + 4 * k, 0);
            wr32(ram, n2 + fp * 0x30 + 0x10 + 4 * k, 0);
        }
        const u32 cnt_addr = B + 0x18 + a3;
        if (rd16(ram, cnt_addr) != 0) {
            const u32 d1 = (n2 + fp * 0x30) & ~15u, d2 = (n2 + fp * 0x30 + 0x10) & ~15u;
            for (u32 j = 0;;) {
                const u32 bone = bone_base + rd16(ram, IDX + 2 * j) * 0x40;
                const u32 f = rd32(ram, bone + 0x38);
                for (u32 k = 0; k < 4; ++k) {
                    wr32(ram, d1 + 4 * k,
                         ee::add(rd32(ram, d1 + 4 * k), ee::mul(rd32(ram, bone + 4 * k), f)));
                    // The 0x208148 delay slot runs before the callee reads a1, so the second
                    // scale multiplies bone + 0x10, not bone: d2 += bone[0x10+k] * f.
                    wr32(ram, d2 + 4 * k,
                         ee::add(rd32(ram, d2 + 4 * k),
                                 ee::mul(rd32(ram, ((bone + 0x10) & ~15u) + 4 * k), f)));
                }
                ++j;
                if (!(s32(j) < s32(rd16(ram, cnt_addr))))
                    break;
            }
        }
        vec::normalize3_to(ram, n2 + fp * 0x30 + 0x10, n2 + fp * 0x30 + 0x10);
        ++fp;
    }

    // §5.5: the flag/vector overrides (12 bytes each, the flag word cleared).
    for (u32 i = 0; i < 3; ++i) {
        const u32 flag = 0x1B21870u + 12 * id + 4 * i;
        if (rd32(ram, flag) == 0)
            continue;
        const u32 src = 0x1B21890u + 0x30 * id + 0x10 * i;
        const u32 dst = rd32(ram, B + 0x04) + 0x30 * i;
        for (u32 k = 0; k < 3; ++k)
            wr32(ram, dst + 4 * k, rd32(ram, src + 4 * k));
        wr32(ram, flag, 0);
    }

    // §5.6: the n1 override from 0x1B21850 (clearing the apply flag) or from the A array.
    {
        const u32 apply = 0x357970u + 4 * id;
        const u32 n1 = rd32(ram, B);
        const u32 src = rd32(ram, apply) != 0 ? 0x1B21850u + 16 * id : rd32(ram, B + 0x08);
        for (u32 k = 0; k < 3; ++k)
            wr32(ram, n1 + 4 * k, rd32(ram, src + 4 * k));
        if (rd32(ram, apply) != 0)
            wr32(ram, apply, 0);
    }

    const u32 tail[3] = {id, quad, 2};  // §5.7
    call(ram, 0x207630, tail, 3);
}

void flow_frames_to_time(std::span<u8> ram, u32 p) {
    const s32 n = s32(rd32(ram, p));
    const s32 q1 = n / 60, r1 = n % 60;       // the first div: frames into seconds + remainder
    const s32 q2 = q1 / 60, r2 = q1 % 60;     // seconds into minutes + seconds
    const s32 parts = (r1 * 100) / 60;        // the mult, then the third div
    wr32(ram, p + 8, u32(r2));
    wr32(ram, p + 4, u32(q2));
    if (q2 < 100) {
        wr32(ram, p + 0xC, u32(parts));
        return;
    }
    wr32(ram, p + 4, 99);
    wr32(ram, p + 8, 59);
    wr32(ram, p + 0xC, 99);
}

void secondary_anim_step(std::span<u8> ram, u32 f) {
    // The speed scale is captured first: the mov.s f20, f0 is the delay slot of the +0x4C gate
    // (secondary_anim.md §2.1).
    const u32 speed = move_speed_scale_f(ram);  // raw f32 bits
    if (rd32(ram, f + 0x4C) != 0)
        return;
    if (flow_mode(ram) == 6)
        return;
    if (const u32 e = rd16(ram, f + 0xEE2); e != 0)  // §2.2: the beqz targets the store itself
        wr16(ram, f + 0xEE2, u16(e - 1));
    const s32 m = s16(rd16(ram, f + 0x42));
    if (m != 4 && m != 9)
        return;

    const u32 rec = rd32(ram, f + 0xC0);
    const s32 frame = s16(rd16(ram, f + 0x94));
    // §2 step 4: outside when frame < u8 rec+0x1D or u8 rec+0x1E < frame (both signed slt).
    const bool outside = frame < s32(rd8(ram, rec + 0x1D)) || s32(rd8(ram, rec + 0x1E)) < frame;
    const bool stance = (rd32(ram, f + 0xC8) & 0x400) != 0;

    // §B the blend: time += speed (the original's operand order), then the bank entry's frame
    // count compared with c.lt.s float(n) < time — true only strictly past the last frame.
    auto blend = [&](u32 idx) {
        wr32(ram, f + 0xEDC, ee::add(rd32(ram, f + 0xEDC), speed));
        const u32 n = bank_entry_u16(ram, rd32(ram, f + 0xED4), idx & 0x3FFF);
        return ee::compare(ee::from_int(s32(n)), rd32(ram, f + 0xEDC)) < 0;
    };

    if (m == 4) {
        if (!outside || stance) {
            // §2a step 6, the phase block at 0x1B1278.
            const u32 p = rd16(ram, f + 0xEE0);
            if (p == 3) {
                if (blend(3))
                    wr32(ram, f + 0xEDC, 0);
                if ((rd32(ram, rec + 0x28) & 0x1000) == 0)
                    return;
                wr16(ram, f + 0xEE2, 0xF);
                wr16(ram, f + 0xEE0, 2);
                wr32(ram, f + 0xEDC, 0);  // the b at 0x1B12DC lands on 0x1B152C
                return;
            }
            if (p == 2) {
                if (blend(p))
                    wr32(ram, f + 0xEDC, 0);
                if (rd32(ram, rec + 0x28) & 0x1000)
                    return;
                wr16(ram, f + 0xEE2, 2);  // sh $s1 at 0x1B1338
                wr16(ram, f + 0xEE0, 3);  // the delay slot sh $s2 at 0x1B1340
                wr32(ram, f + 0xEDC, 0);
                return;
            }
            if (p == 1) {
                if (!blend(p))
                    return;
                wr16(ram, f + 0xEE0, (rd32(ram, rec + 0x28) & 0x1000) ? 2 : 3);
                wr32(ram, f + 0xEDC, 0);
                wr16(ram, f + 0xEE2, 2);
                return;
            }
            // p == 0 or p > 3 (0x1B13AC). Both get EE2 = 2: the sh $s1 at 0x1B13B0 is the delay
            // slot of the bnez, and a plain branch's delay slot runs whether or not it is taken.
            wr16(ram, f + 0xEE0, 1);
            wr16(ram, f + 0xEE2, 2);
            wr32(ram, f + 0xEDC, 0);
            return;
        }
        // §2c: outside with the stance bit clear; p = u16 f+0xEE0 (the beql delay slot).
        const u32 p = rd16(ram, f + 0xEE0);
        if (p == 0) {
            wr32(ram, f + 0xEDC, 0);
            wr16(ram, f + 0xEE2, 0);
            return;
        }
        if (p == 1) {
            wr16(ram, f + 0xEE0, 0);
            wr16(ram, f + 0xEE2, 5);
            wr32(ram, f + 0xEDC, 0);
            return;
        }
        if (p == 2 || p == 3) {
            wr16(ram, f + 0xEE0, u16(m));  // the sh $a1 — the mode, 4 here
            wr16(ram, f + 0xEE2, 2);
            wr32(ram, f + 0xEDC, 0);
            return;
        }
        if (p != u32(m))
            return;
        if (!blend(p))
            return;
        wr16(ram, f + 0xEE0, 0);
        wr16(ram, f + 0xEE2, 2);
        wr32(ram, f + 0xEDC, 0);
        return;
    }

    // m == 9 (§2b). The 0x204 gate (bnel 0x1B1464) lands on the same block as the inside-window
    // and stance-set outcomes; only "outside with the stance bit clear" takes the other block.
    if ((rd32(ram, f + 0xC8) & 0x204) == 4 && outside && !stance) {
        // The block at 0x1B14A4.
        const u32 p = rd16(ram, f + 0xEE0);
        if (p == 0) {
            wr16(ram, f + 0xEE0, 2);
            wr16(ram, f + 0xEE2, 2);
            wr32(ram, f + 0xEDC, 0);
            return;
        }
        if (p == 1) {
            wr16(ram, f + 0xEE2, 0);
            wr32(ram, f + 0xEDC, 0);
            return;
        }
        if (!blend(p))
            return;
        wr16(ram, f + 0xEE0, 1);
        wr16(ram, f + 0xEE2, 2);
        wr32(ram, f + 0xEDC, 0);
        return;
    }
    // The block at 0x1B14D0 (gate taken, inside the window, or outside with the stance bit set).
    {
        const u32 p = rd16(ram, f + 0xEE0);
        if (p <= 1) {
            wr16(ram, f + 0xEE2, 0);
            wr32(ram, f + 0xEDC, 0);
            return;
        }
        if (!blend(p))
            return;
        wr16(ram, f + 0xEE0, 1);
        wr16(ram, f + 0xEE2, 2);
        wr32(ram, f + 0xEDC, 0);
    }
}

} // namespace t4r::fight
