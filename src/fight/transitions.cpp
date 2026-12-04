#include "fight/transitions.h"

#include "base/ee_float.h"
#include "fight/facing.h"
#include "fight/moveset.h"
#include "fight/pose.h"
#include "fight/reaction.h"

namespace t4r::fight {

namespace {
constexpr u32 kNoWindowOpen = 0x3577D8; // u32: 1 = no examined entry had its window open or ahead
constexpr u32 kNoLatchEntry = 0x3577DC; // u32: cleared in mode 7 by entries with input or latch ids
constexpr u32 kGameMode = 0x2A8BF8;
constexpr u16 kEnd = 0x8000, kCall = 0x8003, kReturn = 0x8004;
} // namespace

void transition_effects(std::span<u8> ram, u32 entry, u32 fighter, const TransitionHooks& hooks) {
    for (u32 r = rd32(ram, entry + 4); rd16(ram, r) != 0x107; r += 4) {
        hooks.effect(ram, r, fighter, 1);
        hooks.effect(ram, r, fighter, 0);
    }
}

u32 transition_walk(std::span<u8> ram, u32 list, s32 frame, u32 self, u32 other,
                    const TransitionHooks& hooks) {
    wr32(ram, kNoLatchEntry, 1);
    wr32(ram, kNoWindowOpen, 1);
    req_class_cache_clear(ram, self);
    u32 e = list, ret = 0;
    for (;;) {
        // Scan for the next entry that fires (or the end of the list).
        while (rd16(ram, e) != kEnd) {
            const u16 dir = rd16(ram, e);
            if (dir == kReturn) {
                e = ret + 0x14;
                continue;
            }
            if (dir == kCall) {
                // The sub-list's first entry is evaluated as an ordinary entry, whatever it holds.
                ret = e;
                e = rd32(ram, rd32(ram, self + 0x58) + 0x10C) + u32(rd16(ram, e + 8)) * 0x14;
            }
            const s32 first = rd8(ram, e + 0x10), last = rd8(ram, e + 0x11);
            if (frame <= last)
                wr32(ram, kNoWindowOpen, 0);
            if (frame < first || frame > last) {
                e += 0x14;
                continue;
            }
            if (rd32(ram, kGameMode) == 7) {
                if (rd32(ram, e) != 0 || req_list_has(ram, e, 0x5A) || req_list_has(ram, e, 0x5B) ||
                    req_list_has(ram, e, 0x5C))
                    wr32(ram, kNoLatchEntry, 0);
            }
            if (command_match(ram, self, e) == 0 || req_list_positional(ram, e) != 0 ||
                req_list_all(ram, e, self, other, hooks.req_eval) == 0) {
                e += 0x14;
                continue;
            }
            transition_effects(ram, e, self, hooks);
            if ((rd32(ram, e + 0x0C) & 0x3C00) != 0x2400) {
                break;
            }
            e += 0x14;
        }
        u32 flags = rd32(ram, e + 0x0C);
        if (flags == 0x3FFF && rd16(ram, e) != kEnd) {
            do
                e += 0x14;
            while (rd16(ram, e) != kEnd);
            flags = rd32(ram, e + 0x0C);
        }
        if ((flags & 0x3F) == 0x10 && rd16(ram, e) != kEnd && s16(rd16(ram, self + 0x2D0)) != 0) {
            e += 0x14; // keep scanning after this entry
            continue;
        }
        return e;
    }
}

void pose_ring_reset(std::span<u8> ram, u32 fighter) {
    wr32(ram, fighter + 0xD84, 0);
    for (u32 i = 0; i < 16; i++)
        wr16(ram, fighter + 0xD88 + 2 * i, 0);
}

namespace {

constexpr u32 kLookAheadFlag = 0x3560CC, kLookAheadEntry = 0x3560D0; // the original's 0x1B4C50
constexpr u32 kPi = 0x40490FDB, kTwoPi = 0x40C90FDB, kMinusPi = 0xC0490FDB, k65535 = 0x477FFF00;

// One wrap step of an angle in radians: above pi subtract 2 pi, else below -pi add 2 pi.
u32 wrap_angle(u32 x) {
    if (ee::compare(kPi, x) < 0)
        return ee::sub(x, kTwoPi);
    if (ee::compare(x, kMinusPi) < 0)
        return ee::add(x, kTwoPi);
    return x;
}

u8 bit(u32 v, int n) { return u8((v >> n) & 1); }

} // namespace

void transition_queue(std::span<u8> ram, u32 f, u32 o, const TransitionHooks& hooks) {
    wr8(ram, f + 0x278, 0);
    wr8(ram, f + 0x279, 0);
    if (rd32(ram, f + 0x334) != 0 || s16(rd16(ram, f + 0x2D0)) >= 0x1A)
        return;
    wr32(ram, f + 0x58, rd32(ram, f + 0xB8));
    const u32 e = transition_walk(ram, rd32(ram, rd32(ram, f + 0xC0) + 0x0C), s16(rd16(ram, f + 0x94)),
                                  f, o, hooks);
    if (rd32(ram, kNoWindowOpen) != 0)
        pose_eval(ram, f, 0);
    if (rd32(ram, kNoLatchEntry) == 0)
        wr8(ram, f + 0x278, 1);

    if (rd16(ram, e) != kEnd) {
        // Kind 2: an entry fired.
        wr16(ram, f + 0x328, rd16(ram, e + 8));
        wr32(ram, f + 0x334, moveset_record(ram, f, rd16(ram, e + 8)));
        const u8 sw = s16(rd16(ram, f + 0x14A)) >= 0 ? rd8(ram, e + 0x12) : rd8(ram, e + 0x11);
        wr16(ram, f + 0x322, sw);
        if (s16(rd16(ram, f + 0x322)) == 0xFF)
            wr16(ram, f + 0x322, rd8(ram, rd32(ram, f + 0xC0) + 0x1C));
        wr16(ram, f + 0x324, reaction_class(ram, f, u16(rd16(ram, e + 0x0C) & 0x3FFF)));
        const u32 fl = rd32(ram, e + 0x0C);
        wr8(ram, f + 0x331, bit(fl, 15));
        wr8(ram, f + 0x330, bit(fl, 14));
        wr8(ram, f + 0x332, bit(fl, 16));
        wr8(ram, f + 0x178, 2);
        wr8(ram, f + 0x333, bit(rd32(ram, e + 0x0C), 17));
        wr16(ram, f + 0x32A, u16(rd16(ram, e + 8) >> 15));
        return;
    }

    // The end entry: look ahead into the follow-up move, or check for the end of the move.
    const s32 frame = s16(rd16(ram, f + 0x94));
    const s32 start = rd8(ram, e + 0x10);
    const s32 h = s16(rd16(ram, f + 0x14A));
    bool look = false;
    if (frame >= start - 5) {
        if (frame < start)
            look = h > 0 && (rd16(ram, f + 0x6CA) & 0xF) != 0;
        else
            look = frame <= s32(rd8(ram, e + 0x11)) && h > 0;
    }
    if (look) {
        // Kind 3: look-ahead.
        wr8(ram, f + 0x279, 1);
        wr8(ram, f + 0x278, 1);
        const u32 list2 = rd32(ram, moveset_record(ram, f, rd16(ram, e + 8)) + 0x0C);
        const u32 rec = rd32(ram, f + 0xC0);
        const u16 saved_turn = rd16(ram, f + 0x7E);
        wr16(ram, f + 0x7E, u16(saved_turn - rd16(ram, rec + 0x12)));
        const u32 saved_angle = rd32(ram, f + 0x20);
        // (a + a) * pi / 65535 (the game first takes a % 65535, which changes no s16 value).
        const s32 a = s16(u16(s32(s16(rd16(ram, rec + 0x12))) % 65535));
        const u32 af = ee::from_int(a);
        const u32 d = wrap_angle(ee::div(ee::mul(ee::add(af, af), kPi), k65535));
        u32 angle = wrap_angle(ee::sub(saved_angle, d));
        wr32(ram, f + 0x20, angle);
        if (rd32(ram, e + 0x0C) & 0x8000) {
            angle = wrap_angle(ee::add(angle, kPi));
            wr16(ram, f + 0x7E, u16(rd16(ram, f + 0x7E) + 0x7FFF));
            wr32(ram, f + 0x20, angle);
        }
        facing_update(ram, f, o);
        const bool own = (rd16(ram, e + 8) & 0x8000) != 0;
        wr32(ram, f + 0x58, own ? rd32(ram, f + 0x54) : rd32(ram, f + 0xB8));
        wr32(ram, kLookAheadFlag, 1);
        wr32(ram, kLookAheadEntry, e);
        const u32 e2 = transition_walk(ram, list2, 1, f, o, hooks);
        wr32(ram, kLookAheadFlag, 0);
        wr32(ram, kLookAheadEntry, e);
        wr16(ram, f + 0x7E, saved_turn);
        wr32(ram, f + 0x20, saved_angle);
        facing_update(ram, f, o);
        pose_eval(ram, f, 0);
        pose_ring_reset(ram, f);
        if (rd16(ram, e2) != kEnd) {
            wr16(ram, f + 0x328, rd16(ram, e2 + 8));
            transition_effects(ram, e2, f, hooks);
            transition_effects(ram, e, f, hooks);
            const u16 id = rd16(ram, f + 0x328);
            wr32(ram, f + 0x334, own ? moveset_record_alt(ram, f, id) : moveset_record(ram, f, id));
            wr16(ram, f + 0x322, rd8(ram, e + 0x10));
            const u16 c = reaction_class(ram, f, u16(rd16(ram, e2 + 0x0C) & 0x3FFF));
            wr16(ram, f + 0x324, c);
            wr8(ram, f + 0x331, u8(bit(rd32(ram, e + 0x0C), 15) ^ bit(rd32(ram, e2 + 0x0C), 15)));
            wr8(ram, f + 0x330, bit(rd32(ram, e + 0x0C), 14));
            wr8(ram, f + 0x332, bit(rd32(ram, e + 0x0C), 16));
            wr8(ram, f + 0x333, bit(rd32(ram, e + 0x0C), 17));
            const u32 type2 = rd32(ram, e2 + 0x0C) & 0x3C00;
            if ((type2 == 0x400 || type2 == 0x800) && (rd32(ram, e + 0x0C) & 0x3C00) == 0x800)
                wr16(ram, f + 0x324, u16((c & 0x3FF) | 0x800));
            wr16(ram, f + 0x32A, own ? 1 : 0);
            wr8(ram, f + 0x178, 3);
            wr8(ram, f + 0x199, bit(rd32(ram, rd32(ram, f + 0xC0) + 0x28), 30));
            return;
        }
    }

    // End-of-move check.
    const u16 cur = rd16(ram, f + 0x94);
    const s32 next = s32(s16(cur)) + s16(rd16(ram, f + 0x14A));
    if (!(s32(rd8(ram, rd32(ram, f + 0xC0) + 0x1C)) < next) && next > 0)
        return;
    // Kind 4: end of move.
    wr16(ram, f + 0x322, cur);
    wr16(ram, f + 0x328, rd16(ram, e + 8));
    transition_effects(ram, e, f, hooks);
    wr32(ram, f + 0x334, moveset_record(ram, f, rd16(ram, f + 0x328)));
    wr16(ram, f + 0x324, reaction_class(ram, f, u16(rd16(ram, e + 0x0C) & 0x3FFF)));
    const u32 fl = rd32(ram, e + 0x0C);
    wr8(ram, f + 0x331, bit(fl, 15));
    wr8(ram, f + 0x330, bit(rd32(ram, e + 0x0C), 14));
    wr8(ram, f + 0x332, bit(rd32(ram, e + 0x0C), 16));
    wr8(ram, f + 0x333, bit(rd32(ram, e + 0x0C), 17));
    wr8(ram, f + 0x178, 4);
    wr8(ram, f + 0x199, bit(rd32(ram, rd32(ram, f + 0xC0) + 0x28), 30));
    wr16(ram, f + 0x32A, u16(rd16(ram, e + 8) >> 15));
}

} // namespace t4r::fight
