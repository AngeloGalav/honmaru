#pragma once

// The CPU fighter AI decision tick (J8.1): fn @ 0x253FF0 and its private cluster (the state
// writers 0x254EB0/0x254F30/0x254F48/0x254FA8 and the target solvers 0x255000/0x255318/0x255570).
// The facts are in docs/specs/cpu_ai.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x253FF0(ai, m_out, e_out): one AI frame for the fighter ai+0xC0. Writes the held
// button word at m_out and the edge word at e_out; returns the value of ai+0x118 loaded before
// the tail zeroing (the original's v0 at 0x254E54; the caller ignores it). `frame` is the port's
// stack frame (0x500 bytes: the original's 0x120 plus the three solvers' frames as scratch).
u32 cpu_ai_tick(std::span<u8> ram, u32 ai, u32 m_out, u32 e_out, u32 frame);
// From here on nobody behind the fight moves but by cpu_ai_tick, or (false) somebody may again.
void crowd_stands(ByteSpan ram, bool still);
// The next cpu_ai_tick of `ai` looks for walls, by the scene's queries, which others use too: it has gone more than ten from where it last did.
bool cpu_ai_asks_walls(ByteSpan ram, u32 ai);

} // namespace t4r::fight
