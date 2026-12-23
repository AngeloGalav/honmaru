#pragma once

// The texts the game queued over a frame, with the pads' buttons in them, and the message boxes under them (text.md §3.1, §6; saves.md §7.2).

#include <span>

#include "scene/canvas.h"
#include "scene/text.h"

namespace t4r {

void draw_panels(std::span<const u8> ram, const Canvas& cv);
void draw_text_queue(std::span<const u8> ram, const TextPrinter& text, const Canvas& cv, u32 end, bool drawn_out = false); // drawn_out: what is under it goes from side to side, and the buttons with it // up to `end`, 0x1CD07A0's pointer

} // namespace t4r
