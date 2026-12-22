#pragma once

// Stage objects (J8): which instances are drawn this frame and how faded. The facts are in
// docs/specs/stage_fade.md. Works on a byte image of EE RAM indexed by EE address, like the other ports.

#include "base/bytes.h"

namespace t4r::fight {

struct StageFadeHooks {
    // The original's 0x257C20(centre, f12 = radius): the pass-1 test; non-zero culls the object.
    u32 (*pass1_test)(std::span<u8> ram, u32 centre, u32 radius_bits);
};

// The original's 0x181108(obj, pass): the view cull, the fade and the UV scroll of one 0xC0-byte stage
// object (stage_fade.md §2). Writes obj+0x40, +0x60, +0x74 (fade), +0x78/+0x7C (scroll) and the result
// byte +0xA4 (0 = not drawn, 1 = inside, 2 = crossing a side).
void stage_object_update(std::span<u8> ram, u32 obj, s32 pass, const StageFadeHooks& hooks);

// A sphere (its middle in view space) against the near plane and the sides at p1, p2: 0 out, 1 in, 2 across (§2 step 4).
u32 view_sphere(ByteSpan ram, const u32* c, u32 r, u32 p1, u32 p2);

} // namespace t4r::fight
