#pragma once

// Move transitions (J4): the per-frame queueing chain 0x1A6348 -> 0x1A1BF8 -> 0x1A04C0. The facts
// are in docs/specs/transitions.md and docs/specs/requirements.md §5. Like the other ports these
// work on a byte image of EE RAM indexed by EE address.

#include "fight/requirements.h"

namespace t4r::fight {

// One effect pair {id, param} at req for fighter f in the given phase (the original's 0x1C1240,
// requirements.md §5.1), ported as req_effect (fight/effects.h).
using EffectFn = void (*)(std::span<u8> ram, u32 req, u32 fighter, u32 phase);

// The requirement routines the walk calls (callbacks so tests can substitute them).
struct TransitionHooks {
    ReqEval req_eval;  // 0x1B5088
    EffectFn effect;   // 0x1C1240
};

// The ported routines: req_condition_pass and req_effect_default.
const TransitionHooks& transition_default_hooks();

// The original's 0x1A0448(entry, f, _): run every pair of the entry's requirement list through
// the effect routine, phase 1 then phase 0 for each pair.
void transition_effects(std::span<u8> ram, u32 entry, u32 fighter, const TransitionHooks& hooks);

// The original's 0x1A04C0(list, frame, self, other): walk a transition list at a frame and return
// the fired entry, or the 0x8000 end entry when nothing fired (requirements.md §5). Sets the
// globals 0x3577D8 (1 = no window still open or ahead) and 0x3577DC, clears self's class cache,
// follows 0x8003 / 0x8004 sub-list calls through self+0x58 and runs the fired entry's effects.
u32 transition_walk(std::span<u8> ram, u32 list, s32 frame, u32 self, u32 other,
                    const TransitionHooks& hooks);

// The original's 0x1B2378: reset the fighter's pose ring (fighter+0xD84 = 0, the sixteen u16 at
// fighter+0xD88 zeroed).
void pose_ring_reset(std::span<u8> ram, u32 fighter);

// The original's 0x1A1BF8(f, o): walk the current move's transition list and queue what comes next
// (transitions.md §4). Kind 2 = an entry fired, kind 3 = look-ahead (the end entry's follow-up
// already reacts, walked at frame 1 with the fighter turned by the current record's +0x12), kind 4
// = end of move. Nothing happens when a move is already queued (f+0x334) or f+0x2D0 >= 0x1A.
void transition_queue(std::span<u8> ram, u32 fighter, u32 other, const TransitionHooks& hooks);

// The original's 0x1A6348(f): one fighter's transition step in the contact phase
// (transitions.md §3): latch +0x26C, take a registered hit (header, reaction pick), choose the
// opponent and walk the transitions (with the demo target scans), then the KO whiff and the
// throw link of a 0x1800-type queue.
void transition_step(std::span<u8> ram, u32 fighter, const TransitionHooks& hooks);

// The original's 0x1A67B0: the contact phase's transition group (transitions.md §2). Snapshot +0x96 =
// +0x94 and then +0x5C = +0xB8 for P0, P1 and the roster, run transition_step for P0 and P1 (P0
// first on odd frames of 0x35601C), then for the roster. In the special mode of u32@0x2DFBBC only
// the roster steps run, without snapshots.
void transition_phase(std::span<u8> ram, const TransitionHooks& hooks);

// The original's 0x1A6918: the roster only, each fighter's snapshots taken just before its step.
void transition_phase_roster(std::span<u8> ram, const TransitionHooks& hooks);

} // namespace t4r::fight
