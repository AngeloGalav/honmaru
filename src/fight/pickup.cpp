#include "fight/pickup.h"

#include <vector>

#include "fight/conditions.h"
#include "fight/fighters.h"
#include "fight/move_setup.h"
#include "fight/reaction.h"
#include "fight/transitions.h"

namespace t4r::fight {

namespace {

constexpr u32 kSkipFrame = 0x3560A0;    // non-zero: the next pickup phase is skipped
constexpr u32 kFrameCount = 0x35601C;   // the frame counter
constexpr u32 kFighters = 0x2A9420;     // P0, P1, then the roster
constexpr u32 kSpecialMode = 0x2DFBBC;  // the special-mode pointer (transitions.md §2)
constexpr u32 kGameMode = 0x2A8BF8;
// The setup override (transitions.md §8): enabled, blocked, the fighter it applies to, the case.
constexpr u32 kOverOn = 0x2AE618, kOverOff = 0x2AE61C, kOverFighter = 0x2AE620,
              kOverCase = 0x2AE610;

bool special_mode(ByteSpan ram) {
    const u32 m = rd32(ram, kSpecialMode);
    return m == 0x2DFC44 || m == 0x2DFC84;
}

} // namespace

void pickup_default_step(std::span<u8> ram, u32 fighter, u32 other, u32 frame) {
    move_setup(ram, fighter, other, frame);
}

void throw_pickup(std::span<u8> ram, u32 p, u32 t, HitRequirement hit_req) {
    wr32(ram, p + 0xB8, rd32(ram, t + (rd16(ram, t + 0x32A) != 0 ? 0x54 : 0x5C)));
    const u32 entry = move_hit_condition(ram, t, p, rd32(ram, t + 0x334), hit_req);
    const u16 id = rd16(ram, rd32(ram, entry + 8) + 0x34);
    wr16(ram, p + 0x328, id);
    wr32(ram, p + 0x334, moveset_record(ram, p, id));
    wr16(ram, p + 0x322, 1);
    wr16(ram, p + 0x94, 1);
    wr16(ram, p + 0x324, reaction_class(ram, p, 0x1ED6));
    wr8(ram, p + 0x331, rd8(ram, t + 0x331));
    wr8(ram, t + 0x331, 0);
    wr16(ram, p + 0x32A, 0);
    wr8(ram, p + 0x330, 0);
    wr8(ram, p + 0x332, 0);
    wr8(ram, p + 0x333, 0);
}

void pickup_phase(std::span<u8> ram, u32 frame, const PickupHooks& hooks) {
    const u32 n = fighter_count(ram);
    if (rd32(ram, kSkipFrame) != 0) {
        wr32(ram, kSkipFrame, 0);
        return;
    }
    const s32 end = s32(n + 2);
    std::vector<u32> pending;
    for (s32 i = special_mode(ram) ? 2 : 0; i < end; i++) {
        const u32 f = rd32(ram, kFighters + 4 * u32(i));
        if (rd32(ram, f + 0x334) == 0 || s16(rd16(ram, f + 0x94)) < s16(rd16(ram, f + 0x322)))
            continue;
        if ((rd16(ram, f + 0x324) & 0x3C00) == 0x1800)
            pending.push_back(f);
    }
    u32 t = 0, p = 0;
    if (!pending.empty()) {
        t = pending[rd32(ram, kFrameCount) % u32(pending.size())];
        p = rd32(ram, t + 0x64);
        throw_pickup(ram, p, t, hooks.hit_req);
        hooks.step(ram, p, t, frame);
        hooks.step(ram, t, p, frame);
    }
    // The rest, always from index 0 (also in the special mode).
    for (s32 i = 0; i < end; i++) {
        const u32 f = rd32(ram, kFighters + 4 * u32(i));
        if (f == t || f == p)
            continue;
        hooks.step(ram, f, rd32(ram, f + 0x60), frame);
    }
}

void pickup_skip_set(std::span<u8> ram, u32 v) { wr32(ram, kSkipFrame, v); }

void fighter_setup(std::span<u8> ram, u32 f, u32 o, u32 frame, const PickupHooks& hooks) {
    wr8(ram, f + 0x19B, 0);
    wr16(ram, f + 0x328, u16(moveset_indirect(ram, rd32(ram, f + 0x54), 0)));
    if (rd32(ram, kOverOn) != 0 && rd32(ram, kOverOff) == 0 && rd32(ram, kOverFighter) == f) {
        static constexpr u16 kIds[6] = {0x8004, 0x1DC, 0x1FB, 0x220, 0x20A, 0x231};
        const u32 c = u32(rd16(ram, kOverCase)) - 2;
        if (c < 6)
            wr16(ram, f + 0x328, kIds[c]);
    }
    const u32 r = moveset_record(ram, f, rd16(ram, f + 0x328));
    wr32(ram, f + 0x334, r);
    wr16(ram, f + 0x322, 1);
    wr32(ram, f + 0xC0, r);
    wr32(ram, f + 0xBC, r);
    wr16(ram, f + 0x94, 1);
    wr16(ram, f + 0x324, reaction_class(ram, f, rd32(ram, kGameMode) == 9 ? 0x40 : 0x80));
    wr8(ram, f + 0x331, 0);
    wr8(ram, f + 0x330, 0);
    wr8(ram, f + 0x333, 0);
    wr16(ram, f + 0x32A, 0);
    wr8(ram, f + 0x199, 0);
    wr16(ram, f + 0x14A, 1);
    wr8(ram, f + 0x332, 1);
    hooks.step(ram, f, o, frame);
    hooks.queue(ram, f, rd32(ram, f + 0x60));
    const u32 mode = rd32(ram, f + 0x4C);
    if (mode == 0 || mode >= 8) {
        wr32(ram, f + 0x64, o);
        wr8(ram, o + 0x19C, 1);
        wr32(ram, o + 0x64, f);
        wr8(ram, f + 0x19C, 1);
    }
}

void pickup_default_queue(std::span<u8> ram, u32 fighter, u32 other) {
    transition_queue(ram, fighter, other, transition_default_hooks());
}

const PickupHooks& pickup_default_hooks() {
    static const PickupHooks hooks{pickup_default_step, pickup_default_queue, req_condition_pass};
    return hooks;
}

} // namespace t4r::fight
