// The camera focus pass, ported from the facts in docs/specs/camera_focus.md (the originals'
// 0x1BA7A0 and 0x1BA670). The original keeps its probe quad and projected point on its own
// stack (sp+0x00 and sp+0x10); the port uses the frame handed over by the dispatcher at the
// same offsets, plus sp+0x20 for view_point_test's scratch (the original's callee frame).

#include "fight/camera_focus.h"

#include "base/ee_float.h"
#include "fight/demo.h"
#include "fight/fighters.h"
#include "fight/frame.h"
#include "fight/vec4.h"
#include "fight/view.h"

namespace t4r::fight {

namespace {

constexpr u32 kCount = 0x3560E0; // u32 fighter_count()
constexpr u32 kDemoGate = 0x3560E4;
constexpr u32 kLimit = 0x3560E8; // normal-pass focus limit; 0x7FFFFFFF selects the variant
constexpr u32 kDemoLimit = 0x3560EC;
constexpr u32 kViewGate = 0x3560F0;
constexpr u32 kEqConst = 0x3560F4; // the 0x1BA670 equality constant
constexpr u32 kHNormal = 0x35506C; // probe height base, normal pass
constexpr u32 kHDemo = 0x355070; // probe height base, demo pass
constexpr u32 kThreshold = 0x357814; // the projection threshold
constexpr u32 kStride = 0xF20;
constexpr u32 kOne = 0x3F800000u;
constexpr u32 kH1000 = 0x447A0000u; // 1000.0
constexpr u32 kH2000 = 0x44FA0000u; // 2000.0
constexpr u32 kAdd200 = 0x43480000u; // 200.0

// "active" here: 0 < f+0x4C < 3.
bool fighter_active(std::span<u8> ram, u32 f) {
    const u32 mode = rd32(ram, f + 0x4C);
    return mode != 0 && mode < 3;
}

// Loop 1 (§2): view refresh. `only_active` inverts the skip (the demo pass runs it on the
// active fighters only). quad at sp+0x00, projected point at sp+0x10, vpt scratch at sp+0x20.
void view_refresh(std::span<u8> ram, u32 sp, u32 ctx, u32 hbase, bool only_active) {
    const s32 n = s32(rd32(ram, kCount));
    const u32 base = fighter_at(ram, 0);
    for (s32 i = 0; i < n; i++) {
        const u32 f = base + kStride * u32(i);
        if (fighter_active(ram, f) != only_active)
            continue;
        const u32 slot = rd32(ram, f + 0xF0C);
        wr32(ram, slot + 0x04, rd32(ram, slot + 0x08));
        wr32(ram, sp + 0x00, rd32(ram, f + 0x00));
        wr32(ram, sp + 0x08, rd32(ram, f + 0x08));
        wr32(ram, sp + 0x0C, kH1000);
        u32 y = rd32(ram, f + 0x04);
        if (flow_get_357d5c(ram) == 8 && rd32(ram, f + 0x50) == 0xF) {
            y = ee::add(y, hbase); // the adds in the original's order: +hbase, then +200.0
            wr32(ram, sp + 0x0C, kH2000);
            y = ee::add(y, kAdd200);
        } else {
            y = ee::add(y, hbase);
        }
        wr32(ram, sp + 0x04, y);
        if (demo_active(ram))
            wr32(ram, sp + 0x04, ee::add(rd32(ram, sp + 0x04), rd32(ram, slot + 0x58)));
        if (view_point_test(ram, sp, ctx, sp + 0x20) == 0) {
            wr32(ram, slot + 0x08, 0);
            continue;
        }
        wr32(ram, sp + 0x0C, kOne);
        vec::vec_mat_to(ram, sp + 0x10, camera_slot_80_ptr(0), sp);
        wr32(ram, slot + 0x50, rd32(ram, sp + 0x1C));
        wr32(ram, slot + 0x08,
             ee::compare(rd32(ram, sp + 0x1C), rd32(ram, kThreshold)) < 0 ? 1u : 0u);
    }
}

// Loop 2 (§2): count the already-focused.
void count_focused(std::span<u8> ram, u32& c, u32 limit, bool only_active) {
    const s32 n = s32(rd32(ram, kCount));
    const u32 base = fighter_at(ram, 0);
    for (s32 i = 0; i < n; i++) {
        const u32 f = base + kStride * u32(i);
        if (fighter_active(ram, f) != only_active)
            continue;
        if (!(c < limit))
            continue;
        const u32 slot = rd32(ram, f + 0xF0C);
        if (rd32(ram, slot + 0x04) == 0)
            continue;
        if (rd32(ram, slot + 0x08) == 0)
            continue;
        if (rd32(ram, slot + 0x0C) == 0)
            continue;
        wr32(ram, slot + 0x0C, 1);
        c++;
    }
}

// Loop 3 (§2): clear stale focus. The second write is a no-op in the machine code, coded as
// the original codes it.
void clear_stale(std::span<u8> ram, bool only_active) {
    const s32 n = s32(rd32(ram, kCount));
    const u32 base = fighter_at(ram, 0);
    for (s32 i = 0; i < n; i++) {
        const u32 f = base + kStride * u32(i);
        if (fighter_active(ram, f) != only_active)
            continue;
        const u32 slot = rd32(ram, f + 0xF0C);
        if (rd32(ram, slot + 0x08) == 0)
            wr32(ram, slot + 0x0C, 0);
        if (rd32(ram, slot + 0x04) != 0 && rd32(ram, slot + 0x08) != 0 &&
            rd32(ram, slot + 0x0C) == 0)
            wr32(ram, slot + 0x0C, 0);
    }
}

// Loop 4 (§2): assign new focus. When c reaches the limit the loop breaks — to the demo gate
// in the normal pass, to the return in the demo pass (both just exit the loop).
void assign_focus(std::span<u8> ram, u32& c, u32 limit, bool only_active) {
    const s32 n = s32(rd32(ram, kCount));
    const u32 base = fighter_at(ram, 0);
    for (s32 i = 0; i < n; i++) {
        const u32 f = base + kStride * u32(i);
        if (fighter_active(ram, f) != only_active)
            continue;
        if (!(c < limit))
            continue;
        const u32 slot = rd32(ram, f + 0xF0C);
        if (rd32(ram, slot + 0x04) != 0)
            continue;
        if (rd32(ram, slot + 0x08) == 0)
            continue;
        if (rd32(ram, slot + 0x0C) != 0)
            continue;
        c++;
        wr32(ram, slot + 0x0C, 1); // the limit test's delay slot — set even on the break
        if (!(c < limit))
            break;
    }
}

// fn @ 0x1BA670 — the unlimited variant (§3): no view probe, no limit counter.
void focus_unlimited(std::span<u8> ram, u32 sp) {
    const s32 n = s32(rd32(ram, kCount));
    const u32 base = fighter_at(ram, 0);
    for (s32 i = 0; i < n; i++) {
        const u32 f = base + kStride * u32(i);
        if (fighter_active(ram, f))
            continue;
        const u32 thr = rd32(ram, kThreshold);
        const u32 slot = rd32(ram, f + 0xF0C);
        if (ee::compare(thr, rd32(ram, kEqConst)) == 0) {
            wr32(ram, slot + 0x0C, 1);
            continue;
        }
        if (rd32(ram, f + 0x4C) == 6 && rd8(ram, f + 0x19B) == 0) {
            wr32(ram, slot + 0x0C, 0);
            continue;
        }
        for (u32 k = 0; k < 16; k++) // lq f+0xE00 / sq sp
            ram[(sp & ~15u) + k] = ram[((f + 0xE00) & ~15u) + k];
        wr32(ram, sp + 0x0C, kOne);
        vec::vec_mat_to(ram, sp + 0x10, camera_slot_80_ptr(0), sp);
        wr32(ram, slot + 0x50, rd32(ram, sp + 0x1C));
        wr32(ram, slot + 0x0C, ee::compare(rd32(ram, sp + 0x1C), thr) < 0 ? 1u : 0u);
    }
}

} // namespace

bool camera_focus_update(std::span<u8> ram, u32 sp) {
    const s32 n = s32(rd32(ram, kCount));
    // Pointers outside main RAM trap in the original: decline before writing anything.
    const auto fits = [&](u64 a, u64 len) { return a + len <= ram.size(); };
    if (n > 0) {
        const u32 base = phys(fighter_at(ram, 0));
        if (!fits(u64(base) + u64(kStride) * u64(n - 1), 0xF10))
            return false;
        for (s32 i = 0; i < n; i++)
            if (!fits(phys(rd32(ram, base + kStride * u32(i) + 0xF0C)), 0x5C))
                return false;
    }
    wr32(ram, kViewGate, 1); // the early return's delay slot — always stored
    if (n == 0)
        return true;

    const u32 ctx = camera_slot_ptr(1);
    u32 c = 0;
    if (rd32(ram, kLimit) == 0x7FFFFFFFu) {
        focus_unlimited(ram, sp);
    } else {
        view_refresh(ram, sp, ctx, rd32(ram, kHNormal), false);
        count_focused(ram, c, rd32(ram, kLimit), false);
        clear_stale(ram, false);
        assign_focus(ram, c, rd32(ram, kLimit), false);
    }
    if (rd32(ram, kDemoGate) == 0)
        return true;
    u32 dc = 0;
    view_refresh(ram, sp, ctx, rd32(ram, kHDemo), true);
    count_focused(ram, dc, rd32(ram, kDemoLimit), true);
    clear_stale(ram, true);
    assign_focus(ram, dc, rd32(ram, kDemoLimit), true);
    return true;
}

} // namespace t4r::fight
