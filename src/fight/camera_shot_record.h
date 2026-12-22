#pragma once

// The camera shot record (J8.1): the original's 0x21E678, the director's post-shot routine that
// routes the two fighters into the camera flow table's sub-records. Facts in
// docs/specs/camera_shot_record.md.

#include "base/bytes.h"

namespace t4r::fight {

// fn @ 0x21E678(tbl, A, B): returns early unless pad 2 is active; with flow_state() == 0xC runs
// the 0x21C6C8 record first; then either the three 0x2187B0 sub-record calls and the 0x21F050
// tail (mode 0, table mode in {6, 8, 9, 0xA, 0xC}, or table mode 7 with selector >= 3) or the
// mode switch (1: 0x21BD78; 2: 0x21BFF8, args swapped when flow_state() == 0x15). Ends with
// u32@0x2AA544 = 0 when flow_state() == 8. `call` runs the five unported callees through the
// dispatcher.
void camera_shot_record(std::span<u8> ram, u32 tbl, u32 a, u32 b,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32));

} // namespace t4r::fight
