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

// The original's 0x1A06F0(list, frame, self, other): the sibling walk of 0x1A04C0 for the entries
// whose lists carry the positional ids (requirements.md §5). Same 0x8003 / 0x8004 sub-list call
// and return, but it requires 0x1B4F38 to be non-zero, touches no globals, clears no class cache
// and has no 0x3fff / 0x10 continuation: it returns the first fired entry whose class type
// (e+0x0c & 0x3c00) is not 0x2400, or the 0x8000 end entry when nothing fired.
u32 transition_walk_positional(std::span<u8> ram, u32 list, s32 frame, u32 self, u32 other,
                               const TransitionHooks& hooks);

// The original's 0x1A0840(list, frame, self, other): the third sibling walk (requirements.md §5) —
// it only takes entries whose requirement list holds id 0x76, then the same window, 0x19DD08 and
// 0x1A4460 tests. It returns the first fired entry whose class type (e+0x0c & 0x3c00) is not 0x2400,
// 0 when a 0x2400-class entry fired (the walk keeps scanning after one), and the 0x8000 end entry
// when nothing fired at all.
u32 transition_walk_76(std::span<u8> ram, u32 list, s32 frame, u32 self, u32 other,
                       const TransitionHooks& hooks);

// The original's 0x1A1A90(f, o): apply the 0x76 walk's result (the third sibling of
// transition_queue). Nothing happens when f+0x260 is 0. Else the current record's list (f+0xC0's
// +0x0C) is walked at lh f+0x94 with f+0x58 = lw f+0xB8. Returns 2 when the walk returned 0 (a
// 0x2400-class entry fired, nothing queued), 0 when nothing fired, and 1 when an entry queued:
// f+0x328 = the entry's move id, f+0x334 = its record (0x1A0250), f+0x324 = the reaction class of
// its class bits (0x1A0B68), f+0x331/0x330/0x333 = bits 15/14/17 of the entry's class word,
// f+0x332 = bit 0 of its +0x0E, f+0x178 = 2, f+0x322 = f+0x94 = 1, f+0x32A = bit 15 of the move id.
u32 transition_queue_76(std::span<u8> ram, u32 f, u32 o, const TransitionHooks& hooks);

// The original's 0x1A1948(f, o): apply the positional walk's result (the sibling of
// transition_queue for the positional entries). Nothing happens when f+0x254 is 0. Else the
// current record's list (f+0xC0's +0x0C) is walked at lh f+0x94 with f+0x58 = lw f+0xB8, and
// when an entry fired: f+0x328 = the entry's move id, f+0x334 = its record (0x1A0250), f+0x322 =
// the entry's +0x12, f+0x324 = the reaction class of the entry's class bits (0x1A0B68), f+0x32A
// = bit 15 of the move id; the input latches (+0x254, +0x256, +0x257, +0x2AC, +0x173) and the
// two bytes at +0x56C / +0x59C clear, as do the opponent's +0x258 (before the 0x1A4C18 call) and
// +0x174. When the fired entry's requirement list has no condition id, f+0x288 (0 on entry) gets
// half the opponent's +0x152 rounded toward +inf, plus 0x19. Meaning of +0x288 unknown.
void transition_queue_positional(std::span<u8> ram, u32 f, u32 o, const TransitionHooks& hooks);

// The original's 0x1A61F8(): the positional queue phase (frame_spine.md §5 step 5): nothing
// while a demo plays back; else transition_queue_positional for both fighters (opponent at
// fighter+0x60), P0 first on odd frames of 0x35601C, P1 first on even ones.
void transition_phase_positional(std::span<u8> ram, const TransitionHooks& hooks);

// A call out through the dispatcher (dispatch.h's hook_call_f): what the transition pump uses.
using TransitionCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

// The original's 0x1A6270(): the 0x76 transition pump for the two tracked fighters — the queue
// result applied (0x1A1A90), and on a queued entry the move setup (0x1A25A8), the record worker
// with flag 0 (0x1C2C18) and the fighter movement (0x1B0C90); then, for both the queued and the
// 0x2400-fired outcome, root_motion_step (0x1833D0) when demo_bit(0x40, i) says so. Facts:
// docs/specs/transition_pump.md.
void transition_pump_76(std::span<u8> ram, TransitionCall call);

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
