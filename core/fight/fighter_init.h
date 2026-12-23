#pragma once

// Fighter-object init (J8.1, D18): the kind-9 resource handler's setup 0x1BA088 and the start
// placement 0x259E00. Facts: docs/specs/fighter_setup.md §2.4. Works on a byte image of EE RAM.

#include "base/bytes.h"
#include "fight/moveset_setup.h"

namespace t4r::fight {

// Calls outside the port, by entry point: 0x189D18(&pos) (the floor height, result in f0 bits),
// 0x199D88(f), and the moveset setup's own 0x1B2348 / 0x25C028 (moveset_setup.h). The result is v0,
// or the f0 bits for 0x189D18.
struct FighterInitHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
};

// fn @ 0x259E00(f, start): position f+0x00/+0x08 (and +0xE00/+0xE08, +0x14) from start+0x00/+0x08;
// the height from start+0x04, through the floor in demo mode 6.
void fighter_place(std::span<u8> ram, u32 f, u32 start, const FighterInitHooks& h);

// fn @ 0x1BA088(f, data, data2, ext): set up the record's movesets (block i of data with block i of
// data2, as side i+2; listed at 0x35EE40). When f is a fighter, it also places the 0x3560E0 extra
// fighters from f (stride 0xF20) at the stage descriptor's start entries (0x70 bytes each, from
// u32 (u32@0x1B33B10)+0x4C), each with the moveset its entry's +0x64 selects. Then the mode table
// row 0x2B12B0[u32@0x357D5C] → 0x3560E8 / 0x3560EC / 0x357814 / 0x357818, and 0x357460/4 = 0.
// scratch: 0xF20 bytes the moveset setup uses as the fighter when f is 0 (the original's stack).
void fighter_objects(std::span<u8> ram, u32 f, u32 data, u32 data2, u32 ext, u32 scratch,
                     const FighterInitHooks& h);

} // namespace t4r::fight
