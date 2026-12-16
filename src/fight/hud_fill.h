#pragma once

// The fight HUD's per-frame fill (J8.5): the routines that write the HUD's three draw lists (sprites
// 0x49, name plates 0x4A, quads 0x4B of the buffer table) and its state (damage trail, round-win
// pips). Facts: docs/specs/hud.md §3. Callees go through the hook by address (dispatch.h's
// hook_call_f), so ported ones run as their ports. The lists are drawn by the app (hud.md §4).

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x1F0468(pic, flags, x, y, z, sx, sy; f12 alpha): one sprite record on list 0x49.
void hud_sprite_push(std::span<u8> ram, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                     u32 alpha, StepCall call);
// fn @ 0x1F0A80(...): the same record on the name-plate list 0x4A.
void hud_plate_push(std::span<u8> ram, u32 pic, u32 flags, u32 x, u32 y, u32 z, u32 sx, u32 sy,
                    u32 alpha, StepCall call);
// fn @ 0x1F0538(pic, flags, corners*, uvs*; f12 alpha): one quad record on list 0x4B.
void hud_quad_push(std::span<u8> ram, u32 pic, u32 flags, u32 corners, u32 uvs, u32 alpha,
                   StepCall call);
// fn @ 0x1F0700(x, y, z, t): the round timer's two digits, or the infinity cells.
void hud_timer_digits(std::span<u8> ram, u32 x, u32 y, u32 z, s32 t, StepCall call);
// fn @ 0x1F1260(side, quad*, uvs*): starts a damage-trail slot from last frame's bar quad.
void hud_trail_start(std::span<u8> ram, u32 side, u32 quad, u32 uvs);
// fn @ 0x1F13E8(): queues and steps every live damage-trail slot.
void hud_trail_draw(std::span<u8> ram, StepCall call);
// fn @ 0x1F0B50(side, rec): the resting round-win pips.
void hud_pips_rest(std::span<u8> ram, u32 side, u32 rec, StepCall call);
// fn @ 0x1F0F78(): both sides' pip state machines.
void hud_pips(std::span<u8> ram, StepCall call);
// fn @ 0x1F0F50(side): flags a side's pip animation.
void hud_pip_flag(std::span<u8> ram, u32 side);
// fn @ 0x1E2FF8(file): the character file's u32 +4 (the char id), file 0 past the table.
u32 file_entry_word4(std::span<u8> ram, u32 file);
// fn @ 0x24F0C0(char): the name-plate index of a char id.
u32 plate_index(std::span<u8> ram, u32 ch);
// fn @ 0x1F1628(): the whole sprite/quad fill. sp is the original's 0x130-byte frame.
void hud_fill(std::span<u8> ram, u32 sp, StepCall call);

} // namespace t4r::fight
