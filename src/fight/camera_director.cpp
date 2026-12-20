// The camera director, ported from the facts in docs/specs/camera_director.md (the original's
// 0x216928). The ported callees are called directly; the four unported ones (0x216880, 0x2172E0,
// 0x21E678, 0x21DDA8) go through the dispatcher hook, as the original jal'd them.

#include "fight/camera_director.h"

#include "fight/frame.h"
#include "fight/input.h"

namespace t4r::fight {

namespace {

constexpr u32 kTbl = 0x2CA540;   // the camera flow table (camera.md §6)
constexpr u32 kModeWord = 0x2A8BF8; // the demo mode word
constexpr u32 kPos = 0x1CC9660;  // the camera position quad
constexpr u32 kTailM = kTbl + 0x270; // tail gate m (table field, meaning unknown)
constexpr u32 kTailQ = kTbl + 0x274; // tail gate q (gates the m == 7 writes)

} // namespace

void camera_director(std::span<u8> ram, u32 a, u32 b, u32 sp,
                     u32 (*call)(std::span<u8>, u32, const u32*, u32)) {
    // §1.1: s3 = flow_mode() == 6 ? 1 : the demo mode word, as signed.
    const s32 mode_word = s32(rd32(ram, kModeWord));
    const s32 s3 = (flow_mode(ram) ^ 6) ? mode_word : 1;

    // §1.2–1.4. flow_cam_floor_by_side's frame (0x40) sits below the director's, as on the
    // original's stack.
    const u32 callee_sp = sp - 0x40;
    flow_cam_floor_by_side(ram, kTbl, a, callee_sp, call);
    flow_cam_floor_by_side(ram, kTbl, b, callee_sp, call);
    flow_cam_record_write(ram, kTbl, a);
    flow_cam_record_write(ram, kTbl, b);
    flow_set_38_dist_3d(ram, kTbl, a, b, call);
    flow_set_3c_dist_xz(ram, kTbl, a, b, call);
    flow_set_40_abs_dy(ram, kTbl, a, b, call);

    // §2: shot selection, only for 0 ≤ s3 ≤ 10 (s3 < 0 and s3 > 10 go straight to the tail).
    if (s3 >= 0 && s3 < 11) {
        const s32 g = s32(flow_get_1cc9620(ram));
        if (g == 0 || g == 1 || g == 2) {
            const u32 ab[2] = {a, b};
            call(ram, 0x00216880, ab, 2);
            // The 0x21F500(tbl, 0) the original jal's here (spec §2): it clears the camera mode
            // word tbl+0 (and runs the two 0x1CC98FC/0x1CC9900 clearers). Invisible on captures
            // where tbl+0 is already 0; tekken_force enters with 2 and the shot record's own
            // mode==0 tail gate depends on the clear.
            obj_store_0_call_218460_gate(ram, kTbl, 0, call);
            flow_set_1cc9620(ram, u32(g) + 1);
            const u32 ab1[3] = {a, b, 1};
            call(ram, 0x002172E0, ab1, 3);
            const u32 tab[3] = {kTbl, a, b};
            call(ram, 0x0021E678, tab, 3);
        } else if (g == 3) {
            if (pad_active_p2(ram) != 0) {
                const u32 ab0[3] = {a, b, 0};
                call(ram, 0x002172E0, ab0, 3);
            }
            const u32 tab[3] = {kTbl, a, b};
            call(ram, 0x0021E678, tab, 3);
        }
    }

    // §3: the tail. m is a camera flow table field (tbl + 0x270), reloaded here — a prologue
    // callee may have rewritten it — and the original holds it in $s0 (callee-saved) across the
    // flow_get_357d5c call, so it is read first. q (tbl + 0x274) gates the m == 7 paths. The
    // flag nest is the literal port of 0x216B0C–0x216B64 ($v1 = flag, $v0 = scratch): the
    // m == 9/10 exits land on flag 0; every m ≠ 7 path keeps the v1 = 10 residue unless
    // F ∈ {12..15} (the 0x216B58 beqz, whose delay slot sets 1 on the other exit); the m == 7
    // paths zero v1 through the 0x216B38/0x216B48 delay slots except as noted.
    const u32 m = rd32(ram, kTailM);
    const u32 f = flow_get_357d5c(ram);
    const u32 q = rd32(ram, kTailQ);
    const u32 w = rd32(ram, collision_off_addr());
    bool write = false;
    if (w != 1 && m != 9 && m != 10) {
        const bool f_win = (f - 0xCu) < 4; // the (F − 0xC) < 4 test: F ∈ {12..15}
        if (m != 7)
            write = !f_win;
        else if (q == 1)
            write = f == 10; // the bne F,10 exit zeroes the flag; F == 10 reaches the 0x216B5C set
        else if (q == 0)
            write = f != 6 && !f_win;
        else if (q != 7)
            write = !f_win;
    }
    if (write) {
        camera_slot_660_copy(ram, sp, 0);
        const u32 args[2] = {kTbl, sp};
        call(ram, 0x0021DDA8, args, 2);
        for (u32 k = 0; k < 16; k++) // the lq/sq pair
            ram[kPos + k] = ram[sp + k];
    }
}

} // namespace t4r::fight
