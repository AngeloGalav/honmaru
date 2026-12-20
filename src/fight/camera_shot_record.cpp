// The camera shot record (the original's 0x21E678): routes the two fighters into the camera
// flow table's sub-records, or into the mode-switch callees. Facts in
// docs/specs/camera_shot_record.md.

#include "fight/camera_shot_record.h"

#include "fight/frame.h"
#include "fight/input.h"

namespace t4r::fight {
namespace {

constexpr u32 kMode = 0x2CA540;      // the camera mode word: tbl + 0x0 (lui 0x2D, addiu -0x5AC0)
constexpr u32 kModeClear = 0x2CA544; // tbl + 0x4: cleared when the flow state is 8 at the end
constexpr u32 kRec0xC = 0x2CA7B0;    // the 0x21C6C8 record: the tbl + 0x270 sub-record (lui 0x2D, addiu -0x5850)

} // namespace

void camera_shot_record(std::span<u8> ram, u32 tbl, u32 a, u32 b,
                        u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    if (pad_active_p2(ram) == 0)
        return;
    if (flow_state(ram) == 0xC) {
        const u32 args[3] = {kRec0xC, a, b};
        call(ram, 0x0021C6C8, args, 3);
    }
    const u32 mode = rd32(ram, kMode);
    const u32 v1 = rd32(ram, tbl + 0x270), sel = rd32(ram, tbl + 0x274);
    if (mode == 0 || v1 == 6 || v1 == 8 || v1 == 9 || v1 == 0xA || v1 == 0xC ||
        (v1 == 7 && sel >= 3)) {
        // The tail: one 0x2187B0 per sub-record, then 0x21F050 unless a sub-record's +0x1C
        // gate is clear while the sub-record word is set.
        const u32 s5 = tbl + 0xB0, s4 = tbl + 0x190, s3 = tbl + 0x270;
        const u32 c1[3] = {s5, a, b}, c2[3] = {s4, a, b}, c3[3] = {s3, a, b};
        call(ram, 0x002187B0, c1, 3);
        call(ram, 0x002187B0, c2, 3);
        call(ram, 0x002187B0, c3, 3);
        const bool skip = (rd32(ram, tbl + 0xB0) != 0 && rd32(ram, tbl + 0xCC) == 0) ||
                          (rd32(ram, tbl + 0x190) != 0 && rd32(ram, tbl + 0x1AC) == 0) ||
                          (rd32(ram, tbl + 0x270) != 0 && rd32(ram, tbl + 0x28C) == 0);
        if (!skip) {
            const u32 c4[3] = {tbl, a, b};
            call(ram, 0x0021F050, c4, 3);
        }
    } else if (mode == 1) {
        const u32 args[3] = {tbl + 0x270, a, b};
        call(ram, 0x0021BD78, args, 3);
    } else if (mode == 2) {
        if (flow_state(ram) == 0x15) {
            const u32 args[3] = {tbl + 0x270, b, a}; // swapped
            call(ram, 0x0021BFF8, args, 3);
        } else {
            const u32 args[3] = {tbl + 0x270, a, b};
            call(ram, 0x0021BFF8, args, 3);
        }
    }
    if (flow_state(ram) == 8)
        wr32(ram, kModeClear, 0);
}

} // namespace t4r::fight
