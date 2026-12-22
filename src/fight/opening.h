#pragma once

// The screens before the title (J8.5): the logo with its moving backdrop (main mode 1) and the notice after it (main mode 5).
// Facts in docs/specs/opening.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

void logo_frame(std::span<u8> ram, StepCall call);   // 0x1E0728, main mode 1
void notice_frame(std::span<u8> ram, StepCall call); // 0x1E1208, main mode 5

void opening_picture(std::span<u8> ram, StepCall call, u32 kind, u32 how, u32 x, u32 y, u32 z); // 0x1F0198: one of the frame's 8
void opening_pictures_ready(std::span<u8> ram, StepCall call);                                  // 0x1F02C0
void logo_pictures(std::span<u8> ram, StepCall call);                                           // 0x1E06C8
void start_prompt(std::span<u8> ram, StepCall call);                                            // 0x1E9DA8

} // namespace t4r::fight
