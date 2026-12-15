#pragma once

// The requirement condition ids (J4): the original's 0x1B5088, one {u16 id, u16 param} pair tested
// for fighters a and b. The facts are in docs/specs/requirements.md §3. Like the other ports it
// works on a byte image of EE RAM indexed by EE address.

#include "base/bytes.h"

namespace t4r::fight {

// The callees with their own worlds. facing is 0x1A54A0 (the demo swap of the hit-direction
// class); stage_query is 0x18A750(point, 5) (id 0xDE). The defaults are the ports.
struct ConditionHooks {
    void (*facing)(std::span<u8> ram, u32 fighter, u32 other);
    u32 (*stage_query)(ByteSpan ram, u32 point, u32 arg);
};

const ConditionHooks& condition_default_hooks();

// The original's 0x1B5088(req, a, b). Returns the original's raw v0: 1/0 for most ids, the tested
// byte or word itself for a few (0x01 is 0/1, 0x1F/0x20 a byte, 0x5A..0x5C a byte, 0x83/0x88/0x89
// a word). Ids 0x5A..0x5C set a+0x179 = 1; id 0xBB advances the game's random generator.
u32 req_condition(std::span<u8> ram, u32 req, u32 a, u32 b,
                  const ConditionHooks& hooks = condition_default_hooks());

// req_condition with the default hooks, as a ReqEval / HitRequirement callback.
bool req_condition_pass(std::span<u8> ram, u32 req, u32 a, u32 b);

// The original's 0x1B4C60(bytes, p): 1 if p is 0 or one of the four bytes at bytes is in the bone
// group of p (requirements.md §3.7).
u32 bone_group_match(ByteSpan ram, u32 bytes, u16 p);

// The original's 0x1AF0F8(f): the height correction of the bone-height ids (float bits).
u32 height_correction(ByteSpan ram, u32 fighter);

// fn @ 0x1B4EC0(a, id, p): 1 when id occurs in the 0-terminated u16 list at
// u32@(u32@(a+0xB8)+0x13C) starting at index p (requirements.md §3.3).
bool move_group_has(ByteSpan ram, u32 a, u16 id, u16 p);

} // namespace t4r::fight
