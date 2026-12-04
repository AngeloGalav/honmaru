#include "fight/transitions.h"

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

} // namespace t4r::fight
