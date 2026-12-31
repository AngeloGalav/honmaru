#pragma once

// The 2D layout engine's draw (J8.5): the menus' objects of textured primitives and the main menu's driver,
// ported from docs/specs/layout2d.md. The original sends its GS packets straight to the GIF; the port sends
// the same register writes and sprites to a sink, which the front screen rasterizes
// (core/scene/layout_raster.h). Floats are bit patterns, through t4r::ee.

#include <vector>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// One thing the draw sends to the GS (layout2d.md §2.4–2.6), in order.
struct LayoutGsCmd {
    enum Kind : u8 { kPicture, kReg, kSprite, kFlat, kShape };
    Kind kind = kReg;
    u8 reg = 0;     // reg: the GS register (0x48 TEST_2, 0x43 ALPHA_2, 0x09 CLAMP_2, 0x07 TEX0_2, 0x15 TEX1_2)
    u64 value = 0;  // reg: its value; picture: the TIM2 picture header's address
    u8 corners = 0;  // shape: 3 or 4 (a strip)
    bool smooth = false, textured = false;
    std::vector<std::array<s32, 12>> shape{}; // shape: each corner's RGBAQ, STQ (floats' bits) and XYZF2; hardly any is one, and there are hundreds a frame
    s32 q[20] = {}; // sprite: RGBAQ, UV, XYZF2, UV, XYZF2 as the PACKED words (4 each); flat: the same without a picture
};

// Where the draw records (null: nowhere). The front screen sets it around a frame; the tests around a call.
void layout_set_sink(std::vector<LayoutGsCmd>* sink);
// fn @ 0x1D7060(register, value): one register write (0x41 SCISSOR_2 too), into the sink or the display list.
void layout_register(std::span<u8> ram, u8 reg, u64 value);
// fn @ 0x1DCDD0(picture, base) and 0x1DCE38: the picture's levels and palette to the GS's memory from `base` on.
void draw_picture(std::span<u8> ram, u32 picture, u32 base);
// fn @ 0x1DCE98(picture, tcc, a2, a3): its GS descriptors, before it has a place.
void picture_describe(std::span<u8> ram, u32 pic, u32 tcc, u32 a2, u32 a3);
// fn @ 0x1DCF38(picture, pixels, palette, what: 1 pixels, 2 palette): the places it gets in the GS's memory; nothing is sent.
void picture_to_memory(std::span<u8> ram, u32 pic, u32 pixels, u32 palette, u32 what);
void fonts_to_memory(std::span<u8> ram, StepCall call); // 0x1EF140: font 1 and the large fonts' 25 palettes, once a file
void fonts_step(std::span<u8> ram, StepCall call);      // 0x1EF390: every frame, the large fonts' pixels
// fn @ 0x1DC508: the packets that send the pad buttons' five pictures, one after the other from `base` (text.md §6).
void pad_icons_packets(std::span<u8> ram, u32 base);
// fn @ 0x1D9568(a*, b*, colour*): a sprite of one colour; nothing when a corner is out of the GS's range.
void layout_flat(std::span<u8> ram, u32 a, u32 b, u32 colour);

constexpr u32 kLayoutView = 0x1CE5060, kLayoutProj = 0x1CE50A0; // 0x248160(), 0x248170()
constexpr u32 kFrameList = 0x1CE5E90, kPanelList = 0x1CE5ED0;   // §1.1
constexpr u32 kMenuBlock = 0x1E375E0;                           // 0x27FBB0()

// fn @ 0x1D6BD8(dst, proj*): the projection's rows without its x/y scale (§2.2 step 3).
void layout_proj_rows(std::span<u8> ram, u32 dst, u32 proj);
// fn @ 0x1D6C10(dst, m*, a*): rows 0..2 of a, row 3 = a's row 3 times m.
void mat_row3_through(std::span<u8> ram, u32 dst, u32 m, u32 a);
// fn @ 0x1D6A08(dst, m*, s*): rows 0..2 of m times s.x, s.y, s.z; row 3 kept.
void mat_scale_rows3(std::span<u8> ram, u32 dst, u32 m, u32 s);
// fn @ 0x235610(view*, proj*): the layout camera (§2.2).
void layout_camera(std::span<u8> ram, u32 view, u32 proj, StepCall call);
// fn @ 0x2356F0(world*): the three object matrices (§2.2).
void layout_object_matrices(std::span<u8> ram, u32 world, StepCall call);
// fn @ 0x236018(obj, world*; f12 fade): the object's draw (§2.3–2.6). False (nothing done): a projection other
// than 0..2, which the port declines. Types 3..10 go to the display list only.
bool layout_draw(std::span<u8> ram, u32 obj, u32 world, u32 fade, StepCall call);
// fn @ 0x236EB8(obj): the draw with the object's own matrix and fade, when +0x52 is set.
void layout_draw_visible(std::span<u8> ram, u32 obj, StepCall call);
// fn @ 0x2359A0(list): 0x236EB8 on every object.
void layout_draw_list(std::span<u8> ram, u32 list, StepCall call);
// fn @ 0x235968(list; f12): every object's fade.
void layout_set_fade(std::span<u8> ram, u32 list, u32 fade);
// fn @ 0x236980(obj, rgb*): every primitive's r, g, b.
void layout_set_rgb(std::span<u8> ram, u32 obj, u32 rgb);
// fn @ 0x2368E8(obj, rgba*): every primitive's colour.
void layout_set_colour(std::span<u8> ram, u32 obj, u32 rgba);
// fn @ 0x27FBC0(list, id): the object with that id, else the first one.
u32 layout_find(std::span<u8> ram, u32 list, u32 id);
// fn @ 0x27FC10(list, id): 0x236EB8 on the object 0x27FBC0 finds, when non-null.
void layout_draw_id(std::span<u8> ram, u32 list, u32 id, StepCall call);
// fn @ 0x24CA18(): the menu palette (§3.2).
void menu_palette(std::span<u8> ram, StepCall call);
// fn @ 0x24CC60(f12): the menu frame (§3.2).
void menu_frame(std::span<u8> ram, u32 fade, StepCall call);
// fn @ 0x24CDE8(a*, b*; f12): the side panels and their slide-in (frame 0xC0); returns 0x24CDE8's v0.
u32 menu_panels(std::span<u8> ram, u32 a, u32 b, u32 fade, u32 sp, StepCall call);
// fn @ 0x24C6F0(): the fight's menus: the darkened page with its panels and help, and up to three windows of rows (the pause menu,
// the questions). Frame 0x510.
void fight_windows(std::span<u8> ram, u32 sp, StepCall call);
// fn @ 0x248818(font, which): how far help text 0xE0's icon `which` (e, w, f) is from the page's side; -1 without all three.
s32 help_icon_at(std::span<u8> ram, u32 font, u32 which, u32 sp, StepCall call);
// fn @ 0x27CE50(): 1 when the 11 counters at 0x1E37470 are all ≤ 0.
u32 menu_counters_done(std::span<u8> ram);
// fn @ 0x2346E8(box*, x, y, w, h, a, b, c): the text box's seven words; returns box.
u32 text_box_init(std::span<u8> ram, u32 box, const u32* w7);
// fn @ 0x1E05E0(): how many of the two pads 0x221580 does not report as -1.
u32 pads_present(std::span<u8> ram, StepCall call);
// fn @ 0x2481F8(reset): the cursor pulse, (sin φ + 1) / 2, φ advancing once per frame of 0x1CCAF9C.
u32 menu_pulse(std::span<u8> ram, u32 reset, StepCall call);

// fn @ 0x22B258(dst, src, n): copies at most n bytes, a Shift-JIS lead byte with the byte after it, then
// pads with zeros up to n; returns dst (§5.1).
u32 text_copy_n(std::span<u8> ram, u32 dst, u32 src, u32 n);
// fn @ 0x248758(i, buf): the help text i's reveal, two characters a call; buf gets the text so far. Returns
// 1 once all of it is shown (§5.2).
u32 menu_text_reveal(std::span<u8> ram, u32 i, u32 buf);
// fn @ 0x234710(box*, text, font, colour): lays the text out in the box and prints it into the text queue
// (§5.3). The original keeps its lines in the scratchpad (0x2320E0); the port keeps them in host memory
// and writes the strings it measures and prints to its own frame (0x200 bytes).
void text_box_print(std::span<u8> ram, u32 box, u32 text, u32 font, u32 colour, u32 sp, StepCall call);
// fn @ 0x27C550(rec*): a main-menu entry's preview picture: its slide and fade states and its draw (§3.4,
// frame 0xB0). The UV quads' words 2..3 come from stack bytes the original never writes; the port writes 0
// (the tests zero the original's frame on entry).
void menu_preview(std::span<u8> ram, u32 rec, u32 sp, StepCall call);
// fn @ 0x27D310(): the main menu's draw (§3.3, frame 0x500).
void menu_main(std::span<u8> ram, u32 sp, StepCall call);

} // namespace t4r::fight
