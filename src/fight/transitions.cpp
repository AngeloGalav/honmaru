#include "fight/transitions.h"

#include "base/ee_float.h"
#include "fight/conditions.h"
#include "fight/effects.h"
#include "fight/demo.h"
#include "fight/facing.h"
#include "fight/fighters.h"
#include "fight/moveset.h"
#include "fight/pose.h"
#include "fight/reaction.h"
#include "fight/setup.h"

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

u32 transition_walk_positional(std::span<u8> ram, u32 list, s32 frame, u32 self, u32 other,
                               const TransitionHooks& hooks) {
    u32 e = list, ret = 0;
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
        // The window, then the three requirement tests; the positional test is inverted from the
        // 0x1A04C0 walk: these entries are ONLY handled here.
        const s32 first = rd8(ram, e + 0x10), last = rd8(ram, e + 0x11);
        if (frame < first || last < frame || command_match(ram, self, e) == 0 ||
            req_list_positional(ram, e) == 0 || req_list_all(ram, e, self, other, hooks.req_eval) == 0) {
            e += 0x14;
            continue;
        }
        transition_effects(ram, e, self, hooks);
        if ((rd32(ram, e + 0x0C) & 0x3C00) != 0x2400)
            return e;
        e += 0x14;
    }
    return e;
}

u32 transition_walk_76(std::span<u8> ram, u32 list, s32 frame, u32 self, u32 other,
                       const TransitionHooks& hooks) {
    u32 e = list, ret = 0;
    bool fired_2400 = false;  // s5: a 0x2400-class entry fired somewhere in the walk
    while (rd16(ram, e) != kEnd) {
        const u16 dir = rd16(ram, e);
        if (dir == kReturn) {
            e = ret + 0x14;
            continue;
        }
        if (dir == kCall) {
            ret = e;
            e = rd32(ram, rd32(ram, self + 0x58) + 0x10C) + u32(rd16(ram, e + 8)) * 0x14;
        }
        // The id gate first, then the window, then the two requirement tests.
        const s32 first = rd8(ram, e + 0x10), last = rd8(ram, e + 0x11);
        if (req_list_has(ram, e, 0x76) == 0 || frame < first || last < frame ||
            command_match(ram, self, e) == 0 || req_list_all(ram, e, self, other, hooks.req_eval) == 0) {
            e += 0x14;
            continue;
        }
        transition_effects(ram, e, self, hooks);
        if ((rd32(ram, e + 0x0C) & 0x3C00) != 0x2400)
            return e;
        fired_2400 = true;
        e += 0x14;
    }
    return fired_2400 ? 0 : e;
}

void transition_queue_positional(std::span<u8> ram, u32 f, u32 o, const TransitionHooks& hooks) {
    wr16(ram, f + 0x288, 0);
    if (rd8(ram, f + 0x254) == 0)
        return;
    wr32(ram, f + 0x58, rd32(ram, f + 0xB8));
    const u32 e = transition_walk_positional(ram, rd32(ram, rd32(ram, f + 0xC0) + 0xC),
                                             s16(rd16(ram, f + 0x94)), f, o, hooks);
    if (rd16(ram, e) == 0x8000)
        return;  // nothing fired
    wr16(ram, f + 0x328, rd16(ram, e + 8));
    wr32(ram, f + 0x334, moveset_record(ram, f, rd16(ram, e + 8)));
    wr8(ram, f + 0x173, 0);
    wr16(ram, f + 0x322, rd8(ram, e + 0x12));
    wr8(ram, f + 0x254, 0);
    wr8(ram, f + 0x256, 0);
    wr8(ram, f + 0x257, 0);
    wr16(ram, f + 0x2AC, 0);
    wr8(ram, o + 0x258, 0);  // the delay slot of the jal 0x1A4C18 runs before the callee
    setup_clear_104(ram, f);
    wr8(ram, o + 0x174, 0);
    wr16(ram, f + 0x324, reaction_class(ram, f, u16(rd16(ram, e + 0x0C) & 0x3FFF)));
    wr8(ram, f + 0x331, 0);
    wr8(ram, f + 0x330, 0);
    wr8(ram, f + 0x332, 0);
    wr8(ram, f + 0x333, 0);
    wr16(ram, f + 0x32A, u16(rd16(ram, e + 8) >> 15));
    wr8(ram, f + 0x56C, 0);
    wr8(ram, f + 0x59C, 0);  // the two-iteration loop at 0x1A1A20 (stride 0x30)
    if (req_list_has_condition(ram, e))
        return;
    const s32 x = s16(rd16(ram, o + 0x152));
    wr16(ram, f + 0x288, u16(((x + (x >> 15 & 1)) >> 1) + 0x19));
}

u32 transition_queue_76(std::span<u8> ram, u32 f, u32 o, const TransitionHooks& hooks) {
    if (rd8(ram, f + 0x260) == 0)
        return 0;
    wr32(ram, f + 0x58, rd32(ram, f + 0xB8));
    const u32 e = transition_walk_76(ram, rd32(ram, rd32(ram, f + 0xC0) + 0xC),
                                      s16(rd16(ram, f + 0x94)), f, o, hooks);
    if (e == 0)
        return 2;  // a 0x2400-class entry fired: nothing is queued
    if (rd16(ram, e) == 0x8000)
        return 0;  // nothing fired
    wr16(ram, f + 0x328, rd16(ram, e + 8));
    wr32(ram, f + 0x334, moveset_record(ram, f, rd16(ram, e + 8)));
    wr16(ram, f + 0x324, reaction_class(ram, f, u16(rd16(ram, e + 0x0C) & 0x3FFF)));
    const u32 cls = rd32(ram, e + 0x0C);
    wr8(ram, f + 0x331, u8(cls >> 15 & 1));
    wr8(ram, f + 0x330, u8(cls >> 14 & 1));
    wr8(ram, f + 0x332, u8(rd16(ram, e + 0x0E) & 1));
    wr8(ram, f + 0x178, 2);
    wr8(ram, f + 0x333, u8(cls >> 17 & 1));
    wr16(ram, f + 0x322, 1);
    wr16(ram, f + 0x94, 1);
    wr16(ram, f + 0x32A, u16(rd16(ram, e + 8) >> 15));
    return 1;
}

void transition_phase_positional(std::span<u8> ram, const TransitionHooks& hooks) {
    if (demo_active(ram))
        return;
    const bool p0_first = (rd32(ram, 0x35601C) & 1) != 0;
    const u32 a = rd32(ram, p0_first ? 0x2A9420u : 0x2A9424u);
    transition_queue_positional(ram, a, rd32(ram, a + 0x60), hooks);
    const u32 b = rd32(ram, p0_first ? 0x2A9424u : 0x2A9420u);  // read after the first call
    transition_queue_positional(ram, b, rd32(ram, b + 0x60), hooks);
}

void transition_pump_76(std::span<u8> ram, TransitionCall call) {
    // Every argument is read at the moment of its call (the original's delay slots), and the slot
    // pointer is re-read after each callee that could replace the fighter struct (§1).
    for (u32 i = 0; i < 2; i++) {
        const u32 slot = 0x2A9420u + 4 * i;
        const u32 f = rd32(ram, slot);
        const u32 q[2] = {f, rd32(ram, f + 0x60)};
        const u32 v = call(ram, 0x1A1A90, q, 2, nullptr, 0);
        if (v == 1) {
            const u32 m[2] = {f, rd32(ram, f + 0x60)}; // f+0x60 re-read after the queue call
            call(ram, 0x1A25A8, m, 2, nullptr, 0);
            const u32 w[1] = {f};
            call(ram, 0x1C2C18, w, 1, nullptr, 0);
            const u32 mv[1] = {rd32(ram, slot)};
            call(ram, 0x1B0C90, mv, 1, nullptr, 0);
        } else if (v != 2)
            continue;
        const u32 d[2] = {0x40, i};
        if (call(ram, 0x215E60, d, 2, nullptr, 0)) {
            const u32 r[1] = {rd32(ram, slot)};
            call(ram, 0x1833D0, r, 1, nullptr, 0);
        }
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

namespace {
constexpr u32 kP0 = 0x2A9420, kP1 = 0x2A9424;
bool queued_throw(ByteSpan ram, u32 f) {
    return rd32(ram, f + 0x334) != 0 && (rd16(ram, f + 0x324) & 0x3C00) == 0x1800;
}
} // namespace

void transition_step(std::span<u8> ram, u32 f, const TransitionHooks& hooks) {
    const u32 hdr0 = rd32(ram, f + 0xB8);
    wr8(ram, f + 0x26D, rd8(ram, f + 0x26C));
    wr8(ram, f + 0x26C, 0);

    // A hit registered on f this frame.
    if (rd8(ram, f + 0x254) != 0) {
        const u32 a = rd32(ram, rd32(ram, f + 0x5A4));
        facing_update(ram, f, a);
        u32 head;
        if (rd8(ram, f + 0x255) != 0) {
            u32 p = rd32(ram, kP0);
            if (rd8(ram, p + 0x19D) != 0)
                p = rd32(ram, kP1);
            head = rd32(ram, p + 0x54);
        } else {
            head = rd32(ram, a + 0x5C);
        }
        wr32(ram, f + 0xB8, head);
        const u8 how = rd8(ram, a + 0x180);
        if (how == 1) {
            wr32(ram, f + 0xB8, hdr0);
        } else if (how == 0 ||
                   (how == 2 && rd8(ram, f + 0x261) == 0 && (rd32(ram, f + 0xC8) & 4) == 0)) {
            reaction_pick(ram, f, a);
            wr32(ram, f + 0x140, rd32(ram, a + 0x140));
            wr8(ram, f + 0x178, 1);
            if (s16(rd16(ram, f + 0x14C)) > 0)
                wr8(ram, f + 0x180, 1);
        }
    }

    u32 o = demo_active(ram) ? rd32(ram, f + 0x68) : rd32(ram, f + 0x60);
    facing_update(ram, f, o);

    if (rd32(ram, f + 0x334) == 0) {
        auto gate = [&](u8 source) {
            return rd32(ram, f + 0x4C) == 0 && rd8(ram, f + 0x19D) == source &&
                   rd8(ram, f + 0x180) == 1 && s16(rd16(ram, f + 0x14C)) == 0;
        };
        // The gates call 0x25C028 again; they are evaluated in the original's order.
        if (demo_active(ram) && gate(0)) {
            // Pad-driven fighter in a demo: try the other player, then the roster.
            const u32 count = fighter_count(ram);
            u32 r = fighter_at(ram, 0);
            const u32 g = rd32(ram, kP0 + 4 * (u32(rd16(ram, f + 0x3E)) + 1));
            wr32(ram, f + 0xB8, hdr0);
            bool done = false;
            if (rd8(ram, g + 0x19B) != 0) {
                const u32 saved = rd32(ram, f + 0x68);
                wr32(ram, f + 0x68, g);
                facing_update(ram, f, g);
                transition_queue(ram, f, g, hooks);
                if (rd32(ram, f + 0x334) == 0) {
                    wr32(ram, f + 0x68, saved);
                } else if ((rd16(ram, f + 0x324) & 0x3C00) == 0x1800) {
                    o = g;
                    wr32(ram, f + 0x68, g);
                    demo_throw_link(ram, f, g);
                }
                done = rd32(ram, f + 0x334) != 0;
            }
            if (!done) {
                const u32 saved = rd32(ram, f + 0x68);
                bool linked = false;
                for (s32 i = 0; i < s32(count); i++, r += 0xF20) {
                    if (rd32(ram, r + 0x4C) != 6)
                        continue;
                    wr32(ram, f + 0x68, r);
                    facing_update(ram, f, r);
                    if (s32(rd32(ram, r + 0x6BC)) <= 0)
                        continue;
                    transition_queue(ram, f, r, hooks);
                    if (rd32(ram, f + 0x334) == 0)
                        continue;
                    if ((rd16(ram, f + 0x324) & 0x3C00) == 0x1800) {
                        o = r;
                        linked = true;
                        wr32(ram, f + 0x68, o);
                    }
                    break;
                }
                if (linked) {
                    demo_throw_link(ram, f, rd32(ram, f + 0x68));
                } else {
                    wr32(ram, f + 0x68, saved);
                    facing_update(ram, f, saved);
                }
                if (rd32(ram, f + 0x334) == 0)
                    transition_queue(ram, f, o, hooks);
            }
        } else if (demo_active(ram) && gate(1)) {
            // CPU-driven fighter in a demo: the reaction header is kept.
            if (s32(rd32(ram, f + 0x6BC)) > 0) {
                transition_queue(ram, f, o, hooks);
                if (queued_throw(ram, f)) {
                    wr32(ram, o + 0x68, f);
                    demo_throw_link(ram, o, f);
                }
            }
            if (rd32(ram, f + 0x334) == 0)
                transition_queue(ram, f, o, hooks);
        } else {
            wr32(ram, f + 0xB8, hdr0);
            transition_queue(ram, f, o, hooks);
        }
    }

    // KO: a move that cannot be finished turns into the whiff.
    if (rd32(ram, f + 0x6BC) == 0 && rd8(ram, f + 0x257) != 0) {
        const u32 r = moveset_record(ram, f, rd16(ram, f + 0x328));
        if ((rd32(ram, r + 0x28) & 0x800) == 0) {
            const u16 next = rd16(ram, r + 0x10);
            if (next == 0x8001 || next == 0x8002 ||
                ((rd32(ram, r + 0x04) & 4) == 0 && rd8(ram, r + 0x1D) == 0)) {
                reaction_whiff(ram, f);
                wr8(ram, f + 0x180, 1);
            }
        }
    }
    if ((rd16(ram, f + 0x324) & 0x3C00) == 0x1800) {
        wr32(ram, f + 0x64, o);
        wr8(ram, o + 0x19C, 1);
        wr32(ram, o + 0x64, f);
        wr8(ram, f + 0x19C, 1);
    }
}

void transition_phase(std::span<u8> ram, const TransitionHooks& hooks) {
    const s32 count = s32(fighter_count(ram));
    const u32 p0 = rd32(ram, kP0), p1 = rd32(ram, kP1);
    const u32 roster = fighter_at(ram, 0);
    const u32 special = rd32(ram, 0x2DFBBC);
    if (special != 0x2DFC44 && special != 0x2DFC84) {
        wr16(ram, p0 + 0x96, rd16(ram, p0 + 0x94));
        wr16(ram, p1 + 0x96, rd16(ram, p1 + 0x94));
        u32 r = roster;
        for (s32 i = 0; i < count; i++, r += 0xF20)
            wr16(ram, r + 0x96, rd16(ram, r + 0x94));
        wr32(ram, p0 + 0x5C, rd32(ram, p0 + 0xB8));
        wr32(ram, p1 + 0x5C, rd32(ram, p1 + 0xB8));
        r = roster;
        for (s32 i = 0; i < count; i++, r += 0xF20)
            wr32(ram, r + 0x5C, rd32(ram, r + 0xB8));
        if (rd32(ram, 0x35601C) & 1) {
            transition_step(ram, p0, hooks);
            transition_step(ram, p1, hooks);
        } else {
            transition_step(ram, p1, hooks);
            transition_step(ram, p0, hooks);
        }
    }
    u32 r = roster;
    for (s32 i = 0; i < count; i++, r += 0xF20)
        transition_step(ram, r, hooks);
}

void transition_phase_roster(std::span<u8> ram, const TransitionHooks& hooks) {
    const s32 count = s32(fighter_count(ram));
    u32 r = fighter_at(ram, 0);
    for (s32 i = 0; i < count; i++, r += 0xF20) {
        wr16(ram, r + 0x96, rd16(ram, r + 0x94));
        wr32(ram, r + 0x5C, rd32(ram, r + 0xB8));
        transition_step(ram, r, hooks);
    }
}

const TransitionHooks& transition_default_hooks() {
    static const TransitionHooks hooks{req_condition_pass, req_effect_default};
    return hooks;
}

} // namespace t4r::fight
