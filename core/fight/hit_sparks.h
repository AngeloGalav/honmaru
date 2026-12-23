#pragma once

// The sparks a hit throws out (J8.5). Facts in docs/specs/hit_sparks.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// fn @ 0x23BFF8(kind, at): the three sheets of a big spark; 0x23C178(kind, at): one of the other 0x43.
void big_spark(std::span<u8> ram, StepCall call, u32 kind, u32 at, u32 sp);
void spark(std::span<u8> ram, StepCall call, u32 kind, u32 at, u32 sp);
// fn @ 0x23BA70(rec, place, turn, side): the nodes a spark record asks for.
void spark_nodes(std::span<u8> ram, StepCall call, u32 rec, u32 place, u32 turn, s32 side, u32 sp);
void spark_sound(std::span<u8> ram, StepCall call, u32 k); // 0x226D98
// fn @ 0x269180(kind, at, how): the spark remembered for the replay; 0x269AC8(list, kind, at, how) -> 1 when stored.
void spark_remember(std::span<u8> ram, StepCall call, u32 kind, u32 at, u32 how, u32 sp);
u32 spark_list_put(std::span<u8> ram, StepCall call, u32 list, u32 kind, u32 at, s32 how);
// fn @ 0x241AD8(_, place): six splashes around a place on the floor.
void floor_splashes(std::span<u8> ram, StepCall call, u32 place, u32 sp);
// The limb effects, run each frame by the object list until they clear their +0x20: 0x241640 what a moving limb
// raises from the ground, 0x241448 and 0x241278 what flies off a blow, 0x240F30 the ring under a landing.
void effect_skid(std::span<u8> ram, StepCall call, u32 o, u32 sp);
void effect_trail(std::span<u8> ram, StepCall call, u32 o, u32 sp);
void effect_scrape(std::span<u8> ram, StepCall call, u32 o, u32 sp);
void effect_flick(std::span<u8> ram, StepCall call, u32 o, u32 sp);
void effect_ring(std::span<u8> ram, StepCall call, u32 o, u32 sp);

} // namespace t4r::fight
