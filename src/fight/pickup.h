#pragma once

// The pickup driver and the fighter setup (J4): the two callers of the move-setup step. The facts
// are in docs/specs/transitions.md §6 and §8. Like the other ports they work on a byte image of
// EE RAM indexed by EE address.

#include "base/bytes.h"
#include "fight/moveset.h"

namespace t4r::fight {

// The callees with their own worlds. step is the move-setup step (0x1A25A8, default:
// move_setup with its default hooks); queue is the transition queue (0x1A1BF8), and hit_req the
// requirement evaluator under the hit-condition walk (0x1B5088 under 0x1A4298).
struct PickupHooks {
    void (*step)(std::span<u8> ram, u32 fighter, u32 other, u32 frame);
    void (*queue)(std::span<u8> ram, u32 fighter, u32 other);
    HitRequirement hit_req;
};

// The default step: move_setup(ram, fighter, other, frame) with the ported callees.
void pickup_default_step(std::span<u8> ram, u32 fighter, u32 other, u32 frame);

// The default queue: transition_queue with the ported requirement routines.
void pickup_default_queue(std::span<u8> ram, u32 fighter, u32 other);

// The ported routines: pickup_default_step, pickup_default_queue and req_condition_pass.
const PickupHooks& pickup_default_hooks();

// The original's 0x1A1820(partner, thrower): put the throw partner into the reaction its thrower's
// queued move names (transitions.md §6.1).
void throw_pickup(std::span<u8> ram, u32 partner, u32 thrower, HitRequirement hit_req);

// The original's 0x1A6990(): once per frame in the movement phase, pick one pending throw pair
// and step it first, then step every other fighter (transitions.md §6). frame is scratch for the
// step's callees.
void pickup_phase(std::span<u8> ram, u32 frame, const PickupHooks& hooks);

// fn @ 0x1A6988(v): u32@0x3560A0 = v; non-zero makes the next pickup_phase skip its frame
// (transitions.md §6).
void pickup_skip_set(std::span<u8> ram, u32 v);

// The original's 0x1A16F8(fighter, other): put a fighter into its first move (transitions.md §8).
void fighter_setup(std::span<u8> ram, u32 fighter, u32 other, u32 frame, const PickupHooks& hooks);

} // namespace t4r::fight
