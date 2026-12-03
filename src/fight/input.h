#pragma once

// The per-frame input pipeline (J4). The facts are in docs/specs/input.md: the pad read is
// external (the caller passes the raw values), everything else reads and writes a byte image of
// EE RAM indexed by EE address, exactly like the originals at 0x197590/0x197668/0x197770/0x197800.

#include "base/bytes.h"

namespace t4r::fight {

// The button remap (the original's 0x197590): OR the port's table entries for the set raw bits,
// cancel opposite direction pairs, store the mapped state at 0x356040 + 4p and its press edge at
// 0x356048 + 4p.
void input_remap(std::span<u8> ram, u32 port, u32 raw);

// The raw-button update (the original's 0x197668): store raw at 0x356020 + 4p, the (demo-masked)
// press edge at 0x356028 + 4p, then walk the sixteen hold counters at 0x357D18 + 0x10p and store
// the pulse bits at 0x356030 + 4p and the on bits at 0x356038 + 4p.
void input_buttons(std::span<u8> ram, u32 port, u32 raw);

// The either-player merge (the original's 0x197770): raw|raw, edge|edge, pulse|pulse, on|on at
// 0x356050..0x35605C.
void input_merge(std::span<u8> ram);

// The per-frame pump (the original's 0x197800) without the pad read and without the demo/menu
// handlers it also runs: decrement the countdown, both ports (remap then buttons), merge.
void input_frame(std::span<u8> ram, u32 raw0, u32 raw1);

// Pad state accessors (the originals' 0x197BF0/0x197A48/0x197A68/0x197C08). The block at
// 0x357D84..0x357D94 holds one word per port, written by the pad read (fn @ 0x221540, not
// ported); callers treat nonzero as "pad present" (**inferred**).
u32 pad_active(std::span<u8> ram, u32 port);
u32 pad_active_p2(std::span<u8> ram); // the original's 0x197A48: rd32(0x357D8C)
void global_357D58_set(std::span<u8> ram, u32 v);
// 1 if word 1 or word 0 (checked in that order, skipping the one whose index equals `stop`) is
// nonzero — i.e. a pad is present in one of the other slots; 0 otherwise.
u32 pad_present_scan(std::span<u8> ram, s32 stop);

} // namespace t4r::fight
