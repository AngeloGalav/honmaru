#pragma once

// Move transitions (J4): the per-frame queueing chain 0x1A6348 -> 0x1A1BF8 -> 0x1A04C0. The facts
// are in docs/specs/transitions.md and docs/specs/requirements.md §5. Like the other ports these
// work on a byte image of EE RAM indexed by EE address.

#include "fight/requirements.h"

namespace t4r::fight {

// One effect pair {id, param} at req for fighter f in the given phase (the original's 0x1C1240,
// requirements.md §5.1). Taken as a callback until the effect table is ported.
using EffectFn = void (*)(std::span<u8> ram, u32 req, u32 fighter, u32 phase);

// The evaluators the walk needs that are not ported yet.
struct TransitionHooks {
    ReqEval req_eval;  // 0x1B5088
    EffectFn effect;   // 0x1C1240
};

// The original's 0x1A0448(entry, f, _): run every pair of the entry's requirement list through
// the effect routine, phase 1 then phase 0 for each pair.
void transition_effects(std::span<u8> ram, u32 entry, u32 fighter, const TransitionHooks& hooks);

// The original's 0x1A04C0(list, frame, self, other): walk a transition list at a frame and return
// the fired entry, or the 0x8000 end entry when nothing fired (requirements.md §5). Sets the
// globals 0x3577D8 (1 = no window still open or ahead) and 0x3577DC, clears self's class cache,
// follows 0x8003 / 0x8004 sub-list calls through self+0x58 and runs the fired entry's effects.
u32 transition_walk(std::span<u8> ram, u32 list, s32 frame, u32 self, u32 other,
                    const TransitionHooks& hooks);

} // namespace t4r::fight
