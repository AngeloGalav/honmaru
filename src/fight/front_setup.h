#pragma once
// The front end's setup after a load (J8.5): the 2D layout record builder that the loader's post-load hook
// calls for kinds 0x28 / 0x3F-0x41, its camera and relocation helpers, the options pages' list builder, and
// the small setters and requests of the screens' sub 0. Facts in docs/specs/loader.md §5. Every call to
// another routine goes out through `call`, so the dispatch picks a port when there is one.

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

void layout_build_camera(std::span<u8> ram, StepCall call, u32 sp);            // 0x2480C8 (sp: its frame)
void layout_relocate(std::span<u8> ram, StepCall call, u32 L, u32 tim2);       // 0x235850
void layout_object_build(std::span<u8> ram, StepCall call, u32 obj, u32 L, u32 tim2); // 0x236EE8
void layout_record_build(std::span<u8> ram, StepCall call, u32 S, u32 data);   // 0x248298
void options_page6_lists(std::span<u8> ram, u32 tim2, u32 L);                  // 0x277F10

void set_35600c(std::span<u8> ram, u32 v);   // 0x197550
void set_1ccafb6(std::span<u8> ram, u32 v);  // 0x22A980
void clear_357724(std::span<u8> ram);        // 0x27CF70
void clear_2d8790(std::span<u8> ram);        // 0x251690
void clear_1ce6610(std::span<u8> ram, StepCall call); // 0x250C38

void menu_request_layout(std::span<u8> ram, StepCall call);    // 0x27D7B0
void menu_block_reset(std::span<u8> ram, StepCall call);       // 0x27D800
void options_request_hub(std::span<u8> ram, StepCall call);    // 0x27DCA0
void options_request_pages(std::span<u8> ram, StepCall call);  // 0x27DCF0
bool options_pages_loaded(std::span<u8> ram, StepCall call);   // 0x27DDB0

} // namespace t4r::fight
