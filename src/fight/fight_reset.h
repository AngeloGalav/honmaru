#pragma once

// What a round's end and start set aside and put back, and the soft reset (J8.5). Facts in
// docs/specs/fight_reset.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

// fn @ 0x1DE0E8() -> 1: both pads' reset buttons, when they are allowed: back to mode 2.
u32 soft_reset(std::span<u8> ram, StepCall call);
void fight_stop_all(std::span<u8> ram, StepCall call);  // 0x1DE050
void fight_stop_draw(std::span<u8> ram, StepCall call); // 0x1DDFF8
// fn @ 0x1A9060(), 0x19AD60(), 0x1AC798(): the practice, the replay and the VS counters to nothing.
void practice_clear(std::span<u8> ram, StepCall call);
void replay_pair_clear(std::span<u8> ram);
void versus_clear(std::span<u8> ram, StepCall call);

// fn @ 0x19B2E0(first): the round's opening state in the record at u32[0x3577C0], 0x19B490(k): that
// record, its fighters and its stage flags copied to number k (at most 9).
void round_record_open(std::span<u8> ram, StepCall call, u32 first);
void round_record_copy(std::span<u8> ram, u32 k);

// fn @ 0x222E08(channel, value), 0x222C60(on): bytes for the sound program.
void sound_say_volume(std::span<u8> ram, s32 channel, u32 value);
void sound_say_mono(std::span<u8> ram, u32 on);
void sound_volumes(std::span<u8> ram, StepCall call); // 0x2251F8

void stage_area_nearest(std::span<u8> ram, StepCall call, u32 fold);       // 0x1A72E8
void stage_objects_at_break(std::span<u8> ram, StepCall call, u32 film);   // 0x20D420
void screen_offset(std::span<u8> ram, s32 x, s32 y);                       // 0x22A040
void round_result_text(std::span<u8> ram, StepCall call);                  // 0x1BB7B0
void move_shares(std::span<u8> ram, StepCall call, u32 f, u32 to);         // 0x1AA600
void stage8_objects_find(std::span<u8> ram, StepCall call, u32 model);     // 0x24E338
void stage5_group_tag(std::span<u8> ram, StepCall call, u32 k, u32 tag);   // 0x26B450

// fn @ 0x2A2A00(to, format, args…) -> the length; `ok` false for what the port does not know.
u32 ram_sprintf(std::span<u8> ram, u32 to, u32 format, const u32* args, u32 n, bool& ok);
// fn @ 0x1FA9E0(): the demo's "GAME OVER", steady for 300 frames, then pulsing for 60.
void demo_game_over(std::span<u8> ram, StepCall call);
// fn @ 0x221AD0(source): a sound source that a fighter carries, as loud as it is near.
void stage_sound_carried(std::span<u8> ram, StepCall call, u32 source, u32 sp);

} // namespace t4r::fight
