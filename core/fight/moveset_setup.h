#pragma once

// The fighter's moveset setup (J8.1, D18): the original's 0x19FA08(f, side, h, data, ext), run by the
// kind-0x19 resource handler (and the kind-9 path) once the moveset record h has been decompressed.
// It points the fighter at the record (f+0x54, f+0x58, f+0xB8), turns the record's offsets into
// pointers on first use, publishes the hand-bank pointers at f+0xEAC..0xEE8 and, in demo mode, gives
// the throw-type moves the 0x8020 record's motion. Facts: docs/specs/fighter_setup.md §2.3.

#include "base/bytes.h"

namespace t4r::fight {

// The calls outside the port: 0x1B2348(f) (a per-mode 0x300-byte table entry) and 0x25C028() (the
// demo-mode test), by entry point; the result is v0.
struct MovesetSetupHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
};

void moveset_setup(std::span<u8> ram, u32 f, u32 h, u32 data, u32 ext, const MovesetSetupHooks& hk);

// fn @ 0x20B160(i, ms): gives the fighter at u32@(0x2A9420 + 4·i) the moveset ms — its +0x54,
// +0x58 and +0xB8 become ms, and its eight hand-bank fields take the moveset header's words
// +0x17C..+0x198 in order (EBC ← 17C, EC0 ← 180, EAC ← 184, EB0 ← 188, ED4 ← 18C, ED8 ← 190,
// EE4 ← 194, EE8 ← 198; fighter_setup.md's hand-bank table).
void player_set_moveset(std::span<u8> ram, u32 i, u32 ms);

// fn @ 0x20B1C8(): when u32@0x1B33A90 is set: the buffer-0x25 pointer (the jal 0x205CE8(0x25))
// becomes the moveset of the fighter at u32@0x2A9424 (the jal 0x20B160(1, ·)), and slot 0x1F
// takes +0x10 = s16@(that fighter + 0x40) and +0x30 = the same pointer (the jal 0x201E38).
// Returns 1, or 0 with nothing done when the flag is clear (the caller branches on it).
u32 flow_set_moveset_25_slot_1f(std::span<u8> ram);

} // namespace t4r::fight
