#pragma once

// The per-frame movement of one fighter (J4, job 8): the original's 0x1AF168(f). Facts in
// docs/specs/juggle_walls.md §6. Works on a byte image of EE RAM indexed by EE address; float
// values are PS2 float bits.

#include "base/bytes.h"

namespace t4r::fight {

// The calls the movement makes into other subsystems (not ported here), by the original's entry
// point: 0x1B2DE8(f) (its v0 is used), 0x1A7200(f, n), 0x1A7180(f, n), 0x1A71E0(f, n),
// 0x1A7060(f), 0x1B0EC0(f), 0x1B11E0(f), 0x241AD8(id, pos), 0x216538(0) and
// 0x1B2118(dst, f12, f13, f14). Integer arguments in args, float ones (bits) in fargs.
struct MovementHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n, const u32* fargs, u32 nf);
};

// The original's 0x1AF168(f): the move-state drift (+0x172), the move's push (+0x16 of the move
// record), the knock-back (+0xFC), the slide (+0x2BC), the yaw steps (+0x2BE, +0x16C), the drift
// table (+0x2B8), the air step (+0x26F/+0x270), the 47-way turning switch on +0x182, the root
// offset (+0x160), the frame counters and the move-state flags (+0x261/+0x262/+0x263/+0x267,
// +0xC8/+0x156), then the outside calls.
void fighter_movement(std::span<u8> ram, u32 f, const MovementHooks& h);

} // namespace t4r::fight
