#pragma once

// Reaction selection (J4). The facts are in docs/specs/frame_data.md "Reactions": the hit-condition
// walk leaves a reaction block pointer at defender+0x338 (0x50 bytes, fourteen u16 move ids at
// +0x34..+0x4e); the picker below chooses one by the defender's state, stores it at +0x328 and
// queues its record at +0x334 through the moveset map. Routines read and write a byte image of EE
// RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The reaction class of a key (the original's 0x1A0B68 with its helper 0x1A0B28). The class goes
// to defender+0x324 in the picker; & 0x3c00 == 0x400 marks throw-type reactions.
u16 reaction_class(std::span<u8> ram, u32 fighter, u16 key);

// fn @ 0x1A0B28(fighter): the queued move (fighter+0x334) is a real attack whose active window
// the defender is inside — record+0x30 set, fighter+0x322 + 1 < record+0x31, record+0x1c >= +0x31.
bool queued_in_window(ByteSpan ram, u32 fighter);

// The indirect reaction id (the original's 0x1B19B8): picks a sidestep/dodge id from the six-entry
// table at 0x30A6B0 by the defender's direction state (+0xc8 bit 9, +0x88 direction, +0x15a),
// stores the class id at +0x158 (and +0x331 = 1 when +0x15a is 0 in the bit-9 path) and the move
// id at +0x328.
void reaction_indirect(std::span<u8> ram, u32 defender);

// The reaction move picker (the original's 0x1A21D0). Clears fighter+0x330..0x333; picks the id
// from the reaction block at fighter+0x338 (docs/specs/frame_data.md table), writes the class to
// +0x324 where a key was taken, then stores the id at +0x328, id >> 15 at +0x32a, the frame
// (+0x94) at +0x322, and queues the record moveset_record(fighter, id) at +0x334.
void reaction_pick(std::span<u8> ram, u32 defender, u32 attacker);

// The original's 0x1A18C8: queue move 0x8019 with frame 1 — its record at +0x334, the class of
// key 0x40 at +0x324, flag +0x257 = 1, and the reaction bookkeeping bytes (+0x32a, +0x330..0x333,
// +0x256, +0x156) reset.
void reaction_whiff(std::span<u8> ram, u32 fighter);

} // namespace t4r::fight
