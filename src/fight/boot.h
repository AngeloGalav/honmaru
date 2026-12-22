#pragma once
// The game's start (docs/specs/boot.md): the RAM the program sets up before its first screen, so that the
// front end runs from the disc alone. Ported from the facts in boot.md; every call to another routine goes
// out through `call`, so the dispatch picks a port when there is one.

#include <span>
#include <string>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// Resets of one system each (boot.md §2). The name says what the words belong to where that is known.
void fighters_boot_reset(std::span<u8> ram);                        // 0x198A68
void block_35b240_clear(std::span<u8> ram);                         // 0x1B2280
void pads_words_clear(std::span<u8> ram);                           // 0x1977B8
void records_20b028_reset(std::span<u8> ram);                       // 0x20B028
void records_20b668_reset(std::span<u8> ram);                       // 0x20B668
void pause_reset(std::span<u8> ram);                                // 0x1A8F30
void rankings_defaults(std::span<u8> ram, StepCall call);           // 0x1E9F30
void rankings_cursor_reset(std::span<u8> ram);                      // 0x1E9F08
u32 slot_name_ptr(std::span<const u8> ram, u32 slot);               // 0x1E2EE0
void packet_buffers_reset(std::span<u8> ram);                       // 0x251030
void front_packets_reset(std::span<u8> ram, StepCall call);         // 0x250FE8
void text_queue_init(std::span<u8> ram, StepCall call, u32 queue, u32 size); // 0x22C7F0
void film_buffers_table(std::span<u8> ram);                         // 0x205A48
void options_boot_defaults(std::span<u8> ram, StepCall call);       // 0x1E1E88
void options_page_apply(std::span<u8> ram, StepCall call, u32 page); // 0x1E1F10
void options_buttons_apply(std::span<u8> ram, u32 player, u32 alt); // 0x1E2570
void unlocks_count(std::span<u8> ram, StepCall call);               // 0x1E2CC0
void select_lists_init(std::span<u8> ram);                          // 0x1E6F80
void sound_channels_reset(std::span<u8> ram);                       // 0x224FE8
void sound_slots_reset(std::span<u8> ram);                          // 0x225480
void camera_boot_reset(std::span<u8> ram, StepCall call);           // 0x21F440
void camera_shake_order(std::span<u8> ram);                         // 0x218460

// The resident resources (boot.md §3).
u32 sound_buffer(u32 bank, u32 mode);                               // 0x224DB0
void boot_request_first(std::span<u8> ram, StepCall call);          // 0x229248
void boot_request_rest(std::span<u8> ram, StepCall call);           // 0x228EB8
void boot_request_list(std::span<u8> ram, StepCall call);           // 0x202BD8
u32 boot_list_loaded(std::span<u8> ram, StepCall call);             // 0x202C70
u32 boot_first_loaded(std::span<u8> ram, StepCall call);            // 0x2291A8
u32 boot_all_loaded(std::span<u8> ram, StepCall call);              // 0x229058

// The program's static constructors (boot.md §4), run before anything else: the first eleven of the list at
// 0x2A8BB4. The twelfth, 0x196EF8, registers the C++ exception tables and has no meaning here.
void init_1fe098(std::span<u8> ram);                                // 0x1FE098
void init_209208(std::span<u8> ram);                                // 0x209208
void init_23d420(std::span<u8> ram);                                // 0x23D420
void init_help_texts(std::span<u8> ram);                            // 0x248960
void init_menu_boxes(std::span<u8> ram, StepCall call);             // 0x24D090
void init_film_modes(std::span<u8> ram, StepCall call);             // 0x269678
void init_26d4b0(std::span<u8> ram);                                // 0x26D4B0
void init_text_boxes(std::span<u8> ram, StepCall call, u32 ctor);   // 0x26FF40, 0x273650, 0x279748, 0x27C2F0
void static_init(std::span<u8> ram, StepCall call);                 // the list, in order

// The three steps of the start.
void boot_globals(std::span<u8> ram, StepCall call);                // 0x229A48
void boot_systems(std::span<u8> ram, StepCall call);                // 0x229B90
void boot_options_apply(std::span<u8> ram, StepCall call);          // 0x1E1F98

// Native: lays the program's image into `ram` (cleared), then runs the start up to where the original's
// mode 0 hands over, with `mode` pending. Leaves out the hardware setup and the memory card (boot.md §1).
bool boot_ram(std::span<u8> ram, ByteSpan elf, StepCall call, u32 mode, std::string& err);

} // namespace t4r::fight
