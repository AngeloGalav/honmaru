#pragma once

// The main loop's own steps around the mode's handler, without those that only drive the hardware (J8.5).
// Facts in docs/specs/main_loop.md, "The steps a port needs".

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// One pass of the loop's game steps, from 0x250DA8 to 0x214CB8, with the pads' raw words (libpad layout).
// Its three parts: up to the mode's handler, the handler, and after it (0x1978D0 is where the mode changes).
void main_loop_head(std::span<u8> ram, StepCall call, u32 pad1, u32 pad2);
void main_loop_mode(std::span<u8> ram, StepCall call);
void boot_frame(std::span<u8> ram, StepCall call); // 0x229C38
void main_loop_tail(std::span<u8> ram, StepCall call);
void main_loop_frame(std::span<u8> ram, StepCall call, u32 pad1, u32 pad2);

void parts_live(std::span<u8> ram, StepCall call);          // 0x2157D8: which parts are loaded and may run
void parts_wanted(std::span<u8> ram, StepCall call);        // 0x215718
void parts_drop(std::span<u8> ram, StepCall call);          // 0x215648
// Read with the pads (0x197800): Start on a pad that doesn't play ends the attract mode's screens and films or joins a fight
// (0x1DE2C8, asking 0x1DE1E8); Start + Select on one that plays quits (0x1DDF80).
u32 start_wanted(std::span<u8> ram, StepCall call, u32 mode, u32 pad);
void start_frame(std::span<u8> ram, StepCall call);
void quit_frame(std::span<u8> ram, StepCall call);
void pads_reset(std::span<u8> ram, StepCall call);          // 0x1DE5B8: the pads' reset
u32 soft_reset_allowed(std::span<u8> ram, StepCall call, u32 mode); // 0x1DE530
void time_attack_log(std::span<u8> ram, StepCall call);     // 0x26BD88
void film_step(std::span<u8> ram, StepCall call, u32 film); // 0x2684A8
void film_turn(std::span<u8> ram, StepCall call, u32 film); // 0x268458
void film_request(std::span<u8> ram, StepCall call, u32 film);                   // 0x268508
void film_enter(std::span<u8> ram, StepCall call, u32 film, u32 state, u32 how); // 0x268638
void film_events(std::span<u8> ram, StepCall call);         // 0x269090
void banners(std::span<u8> ram, StepCall call);             // 0x1EFFA8
void banner_draw(std::span<u8> ram, StepCall call, u32 b);  // 0x1EFE50
void stage_light_mean(std::span<u8> ram, StepCall call);    // 0x240228
void sound_channels(std::span<u8> ram, StepCall call);      // 0x223EB8
void nodes_tick(std::span<u8> ram, StepCall call);          // 0x233768

} // namespace t4r::fight
