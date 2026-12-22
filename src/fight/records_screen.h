#pragma once

// The records (J8.5): main mode 11, the ranking pages and the entry of a name. Facts in docs/specs/records_screen.md.

#include "base/bytes.h"
#include "fight/round_start.h"

namespace t4r::fight {

void records_frame(std::span<u8> ram, StepCall call);                 // 0x1FD6F0, main mode 11
void records_page(std::span<u8> ram, StepCall call, u32 sp);          // 0x1FC420: a page's step and drawing
void records_rows(std::span<u8> ram, StepCall call, s32 kind, u32 sp); // 0x1FD218: a page's rows, sorted
void records_page_start(std::span<u8> ram, StepCall call);            // 0x1FBC38
void records_name_entry(std::span<u8> ram, StepCall call, s32 y);     // 0x1FC108
void records_heading(std::span<u8> ram, StepCall call, u32 scale);    // 0x1FBCE8
bool name_is_refused(std::span<u8> ram, StepCall call, u32 name);     // 0x1FBAD0
void records_load(std::span<u8> ram, StepCall call);                  // 0x1FB0F0
void records_pictures_ready(std::span<u8> ram, StepCall call);        // 0x1FB1C8

s32 use_rows(std::span<u8> ram, StepCall call, u32 rows, u32 sp);              // 0x1EB7F0: how often each character was used
s32 use_pairs(std::span<u8> ram, StepCall call, u32 pairs, u32 count, u32 sp); // 0x1EACE0
u32 per_mille(u32 part, u32 whole);                                            // 0x1EA9D0

// One more entry in one of a screen's lists of sprites: `at` holds how many there are (`most` fit), file `file` the entries.
struct SpriteList {
    u32 at, most, file, kinds;
};
void sprite_add(std::span<u8> ram, StepCall call, const SpriteList& list, const u32* v, u32 scale); // 0x1FAC10, 0x1FACE0, 0x1FADB0, 0x1FAE88
inline constexpr SpriteList kRecordsBack{0x356908, 0x10, 0x8E, 0xB}, kRecordsFront{0x35690C, 0x18, 0x8F, 0xB},
    kRecordsNames{0x356910, 0x30, 0x4A, 0x18}, kRecordsFaces{0x356914, 0x30, 0x86, 0x1B};
void records_bar(std::span<u8> ram, StepCall call, u32 light, u32 corners, u32 color, u32 alpha); // 0x1FAF58

// The memory card's work after a new record.
bool card_save_start(std::span<u8> ram, StepCall call);           // 0x231B00
void card_save_names(std::span<u8> ram, StepCall call, u32 work); // 0x2318E0

u32 card_language(std::span<u8> ram, StepCall call, u32 to);       // 0x231750: the title in the language, into `to`

// Each of the drawn figures' step before its update, and after it.
void figures_place(std::span<u8> ram, StepCall call); // 0x1A6B20
void figures_keep(std::span<u8> ram, StepCall call);  // 0x1A6918

} // namespace t4r::fight
