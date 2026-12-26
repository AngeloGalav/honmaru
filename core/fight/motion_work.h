#pragma once

// Where the motion step's routines work: the original's globals, or, for the second fighter's part that is worked out beside the first's
// (second_motion.h), copies of its own.

#include "base/bytes.h"

namespace t4r::fight {

struct MotionWork {
    u32 rows = 0x2D96A0, next_rows = 0x2D96A0 + 0x600; // a frame's values and the next one's
    u32 layout = 0x357BAC;                             // where a bank's motions have what (3 words)
    u32 root = 0x2DBA30, pose = 0x2DBA50;              // the root's sample; the 23 channels
    u32 extra = 0x1D42770, hand = 0x1D429D0, costume = 0x1D43710; // decoded channels
};
inline constexpr MotionWork kMotionWork;

} // namespace t4r::fight
