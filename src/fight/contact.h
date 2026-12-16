#pragma once

// The contact phase's hit steps (J8.1): the hitbox x hurtbox test driver, the damage driver, the
// per-fighter damage step and its hit effects. Facts: docs/specs/contact.md. Callees go through
// the hook by address (dispatch.h's hook_call_f), so ported ones run as their ports.

#include "base/bytes.h"

namespace t4r::fight {

using ContactCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

// fn @ 0x1A6DC0(): hit_confirm for P0/P1 and the roster (contact.md §1).
void contact_hit_tests(std::span<u8> ram, ContactCall call);

// fn @ 0x1A6CA0(): clear the per-frame hit fields, then fighter_damage per fighter (contact.md §2).
void contact_damage(std::span<u8> ram, ContactCall call);

// fn @ 0x1A5DA8(f): the fighter's hit slots into damage, KO flags and effects (contact.md §3).
// sp is the original's 0xD0-byte frame (an effect record at sp+0).
void fighter_damage(std::span<u8> ram, u32 f, u32 sp, ContactCall call);

// fn @ 0x1A4510(f, slot, d): the effect requests of the chosen hit slot (contact.md §4).
// sp is the original's 0xC0-byte frame (a vector at sp+0, a matrix at +0x10, a record at +0x50).
void hit_effects(std::span<u8> ram, u32 f, u32 slot, u32 d, u32 sp, ContactCall call);

} // namespace t4r::fight

namespace t4r::fight {

// fn @ 0x1B0C00(): the movement phase's per-fighter step (attachments.md §1).
void fighter_step(std::span<u8> ram, ContactCall call);

// fn @ 0x1B94E8(): P0/P1's attachment entries at f+0x110 fire on their trigger frame (attachments.md §2).
// sp is the original's 0xB0-byte frame.
void attachment_triggers(std::span<u8> ram, u32 sp, ContactCall call);

} // namespace t4r::fight
