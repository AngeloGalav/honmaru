#pragma once

// The turning and tracking leaves of the per-frame movement routine 0x1AF168 (J4, job 8). Angles
// are 16-bit (65536 to the turn). Facts in docs/specs/juggle_walls.md §6.1. Fighter fields are read
// from a byte image of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The EE's signed division (div): a zero divisor gives n < 0 ? 1 : -1, INT32_MIN / -1 gives INT32_MIN.
s32 ee_idiv(s32 n, s32 d);

// 0x1AECD8(a, lim): s16(a) clamped to [-lim, lim], as s16.
s16 turn_clamp(s32 a, s32 lim);
// 0x1AED10(a, b, lim): when |s16 a| + |s16 b| > lim, the part of a that still fits, lim - |b|, with
// a's sign; otherwise 0.
s32 turn_overshoot(s32 a, s32 b, s32 lim);
// 0x1AED68(f): f+0x7C moved by 0x71C away from the side of atan2(f+0x6C, f+0x74).
s16 track_back_angle(ByteSpan ram, u32 f);
// 0x1AEDD0(a, b, div): b plus the shorter signed arc from b to a, divided by div.
s16 turn_toward(s32 a, s32 b, s32 div);
// 0x1AEE98(f, o): start a tracking turn (state 0xD) when the opponent tracks (+0x2C6) and f may
// (+0x17D). Returns 1 when started.
u32 track_start(std::span<u8> ram, u32 f, u32 o);
// 0x1AEF40(f, lim, lim2, flag): one tracking step of the yaw +0x7E (and +0x8C, +0xE).
void track_step(std::span<u8> ram, u32 f, s32 lim, s32 lim2, u32 flag);
// 0x1AF090(f): in move state 14 (+0x171), bit 4 of +0xC8 from the record's frame +0x1D on.
void move_state_flag(std::span<u8> ram, u32 f);

} // namespace t4r::fight
