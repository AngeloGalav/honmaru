#pragma once

// The game's side of the sound driver, once a frame (docs/specs/sound.md §6.4): the voice lists become command bytes,
// the bytes go to the driver, and its reply comes back into the globals the game reads.

#include <initializer_list>

#include "fight/skeleton_steps.h"

namespace t4r::fight {

// The driver's own calls, outside the ports: 0x281D98(client, function, 0, out, bytes, in, bytes, 0) and its done poll.
inline constexpr u32 kRpcCall = 0x281D98, kRpcBusy = 0x281F88, kSoundClient = 0x1CCA440, kSoundReply = 0x1CCA000;

void sound_say_bytes(std::span<u8> ram, std::initializer_list<u32> bytes); // appended to the frame's command buffer

void voice_set(std::span<u8> ram, u32 voice, u32 pitch, u32 left, u32 right, u32 address); // 0x223540
void voice_volume(std::span<u8> ram, u32 voice, u32 left, u32 right);                      // 0x223640
void voices_key(std::span<u8> ram, u32 command, u32 core, u32 mask);                       // 0x2235F0 (0xB0: off), 0x2236A8 (0xC0: on)
void voices_reverb(std::span<u8> ram, u32 core0, u32 core1);                               // 0x2236F8
void voice_lists_say(std::span<u8> ram, StepCall call);                                    // 0x223820
void sound_frame(std::span<u8> ram, StepCall call);                                        // 0x222958
void sound_driver_start(std::span<u8> ram, StepCall call);                                 // 0x222AD0
void sound_start(std::span<u8> ram, StepCall call);                                        // 0x223B08
void crowd_on_blow(std::span<u8> ram, StepCall call, u32 sound); // 0x221B58: louder on a long move's blow or a wall
void crowd_on_end(std::span<u8> ram, StepCall call, u32 sound);  // 0x221C70: and once at the round's end

} // namespace t4r::fight
