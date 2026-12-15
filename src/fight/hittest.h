#pragma once

// Hit detection (J4): the hitbox-segment / hurtbox-sphere test and the per-frame hit loop.
// The facts are in docs/specs/frame_data.md "Hit and hurt boxes".

#include "base/bytes.h"

namespace t4r::fight {

// The original's 0x1C0C38: does the box segment (six ints at ram+seg: A xyz, B xyz) touch the
// sphere (five ints at ram+sph: centre xyz, r², r)? Integer only: the segment is clipped to the
// sphere's y slab, then the x-z point-to-segment distance is compared against r².
bool seg_sphere(ByteSpan ram, u32 seg, u32 sph);

// The original's 0x1C0FB0: test the attacker's boxes against the defender's 14 spheres; on the
// first touch fill the hit slot (contact point B, the B−A delta, the sphere index) and return 1.
u32 hit_test(std::span<u8> ram, u32 attacker, u32 defender, u32 slot);

// The original's 0x1C1128: hit_test's result truncated to s16 (a no-op for the 0/1 result; the
// port of 0x1A5A48 inlines this wrapper).
u32 hit_test_s16(std::span<u8> ram, u32 attacker, u32 defender, u32 slot);

} // namespace t4r::fight
