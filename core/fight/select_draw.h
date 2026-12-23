#pragma once

// The character select screen's draw driver 0x1F7288 and its helpers (J8.5), ported from
// docs/specs/menus.md §9.2. Each helper keeps the original's arguments; floats are bit patterns.

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// fn @ 0x1F3BE8(corners*, rgb*; f12 alpha): the 0x1B tile on list 0x83.
void select_frame_tile(std::span<u8> ram, u32 corners, u32 rgb, u32 alpha, u32 sp, StepCall call);
// fn @ 0x1F3AF0(on, kind, pic, corners*; f12 alpha): a portrait quad on list 0x83 (frame 0x20).
void select_portrait_quad(std::span<u8> ram, u32 on, u32 kind, u32 pic, u32 corners, u32 alpha, u32 sp,
                          StepCall call);
// fn @ 0x1F21B8(): the per-player "seen" bits at 0x3578FC.
void select_seen_update(std::span<u8> ram);
// fn @ 0x1F22A8() / 0x1F22B0(i).
void select_seen_clear(std::span<u8> ram);
u32 select_seen(std::span<u8> ram, u32 i);
// fn @ 0x1E2FC0(id): the u32 at +4 of the 0x30E100 entry whose s16 id matches, else 0x12.
u32 select_entry_by_id(std::span<u8> ram, u32 id);
// fn @ 0x1E2F50(a, b).
u32 select_table_word(std::span<u8> ram, u32 a, u32 b);
// fn @ 0x1E2DA0(i, ...): the routine at u32 0x30E100 + 0x1C·i + 0x18, arguments passed through;
// returns its v0.
u32 select_entry_call(std::span<u8> ram, const u32* args, u32 sp, StepCall call);
// fn @ 0x24F148(f).
u32 select_wrap_x(std::span<u8> ram, u32 f);
// fn @ 0x1E50F0().
u32 select_stage_pick(std::span<u8> ram, StepCall call);
// fn @ 0x1F7A50().
u32 select_flag_52(std::span<u8> ram, StepCall call);
// fn @ 0x1FEA20(f): u32 0x39B120 = 0x29F110(f · 128).
void select_set_level(std::span<u8> ram, u32 f, StepCall call);
// fn @ 0x250C78(n, r, g, b).
void front_fade_start(std::span<u8> ram, u32 n, u32 r, u32 g, u32 b);
// fn @ 0x1F42C8(p0*, p1*): the 4x5 grid, its per-cell reveal states and two quads per cell (frame 0x1A0).
void select_grid(std::span<u8> ram, u32 p0, u32 p1, u32 sp, StepCall call);
// fn @ 0x1F3C28(p0*, p1*): the two big portrait panels and their slide / swap states (frame 0x160).
void select_panels(std::span<u8> ram, u32 p0, u32 p1, u32 sp, StepCall call);
// fn @ 0x1F4888(p0*, p1*): the two cursors and their 1P / 2P markers (frame 0x230).
void select_cursors(std::span<u8> ram, u32 p0, u32 p1, u32 sp, StepCall call);
// fn @ 0x1F4DA8(X*, Y*, pic, colour; f12 alpha): a name plate (frame 0x160).
void select_name_plate(std::span<u8> ram, u32 x, u32 y, s32 pic, s32 colour, u32 alpha, u32 sp, StepCall call);
// fn @ 0x1F5228(p0*, p1*): the name plates' states: the shown plate, the swap and the fade-out.
void select_name_plates(std::span<u8> ram, u32 p0, u32 p1, StepCall call);
// fn @ 0x1F57C8(): the three header sprites (fade in on flag 1, out on 0x200).
void select_headers(std::span<u8> ram, StepCall call);
// fn @ 0x1F5B30(p0*, p1*): the stage panel (frame 0x180): picture, name, variant, arrows and the wipe.
void select_stage_panel(std::span<u8> ram, u32 p0, u32 p1, u32 sp, StepCall call);
// fn @ 0x1EF7F0(x, y, w, h, ch, flags; f12 alpha, f13 s): one glyph sprite as a GS packet (frame 0xD0).
void glyph_packet(std::span<u8> ram, u32 x, u32 y, u32 w, u32 h, u32 ch, u32 flags, u32 alpha, u32 s, u32 sp,
                  StepCall call);
// fn @ 0x1EFBB0(x, y, frames; f12 s, f13 alpha): the two seconds digits and their reflections.
extern bool endless_select; // the port's: a sign for no limit in place of the digits; false on the console and in every test
void select_timer_digits(std::span<u8> ram, u32 x, u32 y, s32 frames, u32 s, u32 alpha, StepCall call);
// fn @ 0x1F6800(frames): the select timer's states and its frame sprite.
void select_timer(std::span<u8> ram, s32 frames, StepCall call);
// fn @ 0x1F6A40(): the level fade in and the zoom out (§9.12).
void select_level_fade(std::span<u8> ram, StepCall call);
// fn @ 0x1F3970(): the bar that slides out on flag 0x400 (§9.12).
void select_bar(std::span<u8> ram, StepCall call);
// fn @ 0x1F7288(p0*, p1*, frames): the select screen's draw driver (§9.13).
void select_draw(std::span<u8> ram, u32 p0, u32 p1, u32 frames, StepCall call);
// fn @ 0x1EC0A0(base, id, mask): the unlock bit test (§9.14).
u32 unlock_bit(std::span<u8> ram, u32 base, u32 id, u32 mask);
// fn @ 0x1EC350(k): entry k's unlock bit in the progress block (§9.14).
u32 select_entry_unlocked(std::span<u8> ram, u32 k, StepCall call);
// fn @ 0x1D5A20(dst, src, angles*): src rotated about z, then y, then x.
void mat_rot_zyx_to(std::span<u8> ram, u32 dst, u32 src, u32 angles);
// fn @ 0x1D5D90(dst, m, v, n, int_zw): n vectors transformed by m, divided by w, to fixed point.
void mat_project_to(std::span<u8> ram, u32 dst, u32 m, u32 v, s32 n, bool int_zw);

} // namespace t4r::fight
