#pragma once
// The resource loader (docs/specs/loader.md): the 120 resource slots at 0x2C1148 that screens and the fight
// request DATA.BIN records through, the per-frame servicer 0x203E00 that resolves and issues their reads
// and runs each kind's post-load hook, and the read queue at 0x1CC8800 with its pump 0x214CB8.
//
// Ported from the facts in loader.md. The one piece that is not the original's is below the pump: the
// IOP sector read (0x223360) and its busy poll (0x228E50) stay outside calls, which the engine answers
// with a disc read (src/app) and the diff tests with a scripted one. Every other call goes out through
// `call`, so the dispatcher picks a port when there is one.

#include <span>

#include "base/bytes.h"
#include "fight/skeleton_steps.h"

namespace t4r::fight {

// Slot layer (loader.md §2).
void res_slot_reset(std::span<u8> ram, u32 S);                                  // 0x2019A0
void res_mark_empty(std::span<u8> ram, u32 a, u32 b);                           // 0x2019C8
void res_cancel(std::span<u8> ram, StepCall call, u32 slot);                    // 0x2019F8
void res_set_loaded(std::span<u8> ram, u32 slot);                               // 0x201AB0
void res_request(std::span<u8> ram, u32 slot, u32 file, u32 id, u32 dest);      // 0x201AD0
// 0x20B0C0 (motions, kind 0x19), 0x20B110 (kind 0x1A), 0x20B6D0 (voices, 0x1C and 0x1D): gives back the place a file on its way had; 0: it had none.
u32 res_place_back(std::span<u8> ram, u32 table, u32 owner);
void res_release_slot(std::span<u8> ram, StepCall call, u32 slot, u32 S);       // 0x201BE8
void res_release(std::span<u8> ram, StepCall call, u32 slot, u32 S);            // 0x201CF8
void res_release_all(std::span<u8> ram, StepCall call);                         // 0x201D48
u32 res_deps_ready(std::span<u8> ram, StepCall call, u32 S);                    // 0x201D98
u32 res_deps_loaded(std::span<const u8> ram, u32 S);                            // 0x201E68
u32 res_list_loaded(std::span<const u8> ram, u32 list, u32 base);               // 0x201F18
void res_list_release(std::span<u8> ram, StepCall call, u32 list, u32 base);    // 0x201F88
void res_list_mark_empty(std::span<u8> ram, u32 list, u32 b);                   // 0x202000
void res_list_call_215528(std::span<u8> ram, StepCall call, u32 list, u32 base); // 0x202060
u32 res_list_settled(std::span<const u8> ram, u32 list, u32 base);              // 0x2020C0
void res_list_request(std::span<u8> ram, StepCall call, u32 list, u32 base, u32 file, u32 id); // 0x202130
void res_init(std::span<u8> ram);                                               // 0x203A50

// The servicer and its pieces (§3).
u32 res_record_row(std::span<const u8> ram, u32 file, u32 kind);                // 0x196F98
u32 res_issue(std::span<u8> ram, u32 dest, u32 file, u32 kind);                 // 0x197160
u32 res_read_cap(std::span<u8> ram, StepCall call, u32 kind);                   // 0x205C10
// 0x202D78. Returns false (and does nothing) for the fighter kinds it does not handle (§3.4).
void res_loaded_hook(std::span<u8> ram, StepCall call, u32 S, u32 sp);
void res_reloaded_hook(std::span<u8> ram, StepCall call, u32 S, u32 sp);        // 0x203978
void res_service(std::span<u8> ram, StepCall call);                             // 0x203E00
u32 pair_sort(std::span<u8> ram, u32 pairs, s32 n, u32 ascending);              // 0x22B5D0

// The read queue (§4).
u32 req_issue(std::span<u8> ram, u32 row, u32 dest, u32 cap, u32 size, u32 type); // 0x214A70 (type in t0 = a4)
u32 req_poll(std::span<const u8> ram, u32 r);                                   // 0x2152E0
u32 req_size(std::span<const u8> ram, u32 r);                                   // 0x215358
void req_free(std::span<u8> ram, u32 r);                                        // 0x214B50
void req_cancel(std::span<u8> ram, StepCall call, u32 r);                       // 0x214BA8
void req_init(std::span<u8> ram, StepCall call);                                // 0x214958
void req_pump(std::span<u8> ram, StepCall call);                                // 0x214CB8

} // namespace t4r::fight
