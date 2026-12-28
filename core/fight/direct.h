#pragma once

// The small routines the skeleton's code calls thousands of times a frame, without the way through the table (dispatch.h): the address is known
// where the call is written, so the compiler picks the routine and nothing is left of the choice. Each does what its entry in
// dispatch_table.cpp does. Only for the table's own calls (hook_call_f), and not while a developer aid watches or skips a routine.

#include <initializer_list>

#include "fight/body_pose.h"
#include "fight/demo.h"
#include "fight/dispatch.h"
#include "fight/effect_nodes.h"
#include "fight/frame.h"
#include "fight/input.h"
#include "fight/yaw.h"
#include "sdk/trig.h"
#include "sdk/vu0.h"

namespace t4r::fight {

using AnyCall = u32 (*)(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf);

namespace direct {
void mat_mul(std::span<u8> ram, u32 to, u32 m, u32 a);
void vec_mat3(std::span<u8> ram, u32 to, u32 m, u32 v);
void copy_m(std::span<u8> ram, u32 to, u32 from);
void add4(std::span<u8> ram, u32 to, u32 a, u32 b);
void sub4(std::span<u8> ram, u32 to, u32 a, u32 b);
void cross(std::span<u8> ram, u32 to, u32 a, u32 b);
u32 normalize3(std::span<u8> ram, u32 to, u32 from);
u32 dot3(std::span<u8> ram, u32 a, u32 b);
} // namespace direct

[[gnu::always_inline]] inline u32 call_near(AnyCall call, std::span<u8> ram, u32 addr, std::initializer_list<u32> args, std::initializer_list<u32> reals) {
#if defined(__GNUC__)
    if (__builtin_constant_p(addr) && call == hook_call_f && dispatch_unwatched()) {
        const u32 *const a = args.begin(), *const f = reals.begin();
        const size_t n = args.size(), nf = reals.size();
        if (n == 3 && nf == 0) switch (addr) {
            case 0x1D57C0: return direct::mat_mul(ram, a[0], a[1], a[2]), 0;
            case 0x18DE08: return direct::vec_mat3(ram, a[0], a[1], a[2]), 0;
            case 0x1D4CF8: return direct::add4(ram, a[0], a[1], a[2]), 0;
            case 0x1D4D38: return direct::sub4(ram, a[0], a[1], a[2]), 0;
            case 0x1D4F58: return direct::cross(ram, a[0], a[1], a[2]), 0;
            }
        if (n == 2 && nf == 0) switch (addr) {
            case 0x1D5990: return direct::copy_m(ram, a[0], a[1]), 0;
            case 0x1D4E90: return direct::normalize3(ram, a[0], a[1]);
            case 0x1D4F78: return direct::dot3(ram, a[0], a[1]);
            case 0x252C28: return quat_matrix(ram, a[0], a[1]), 0;
            case 0x22B750: return text_builder_put_byte(ram, a[0], a[1]);
            case 0x18D9E0:
                if (a[0] < ram.size() && a[1] < ram.size())
                    return euler_matrix(ram, a[0], a[1], vu0_vf9()), 0;
            }
        if (n == 2 && nf == 1) switch (addr) {
            case 0x1D4DB8: return sdk::quad_scale(ram, a[0], a[1], f[0]), 0;
            case 0x1D4DD8: return sdk::quad_scale3(ram, a[0], a[1], f[0]), 0;
            case 0x1D5C60: return sdk::rot_y_compose(ram, a[0], a[1], f[0]), 0;
            case 0x252B88: return quat_axis(ram, a[0], a[1], f[0]), 0;
            }
        if (n == 1 && nf == 1 && addr == 0x1D68C0)
            return sdk::rot_y_write(ram, a[0], f[0]), 0;
        if (n == 0 && nf == 1) switch (addr) {
            case 0x297988: return sdk::cosf(f[0]);
            case 0x297B30: return sdk::sinf(f[0]);
            }
        if (n == 1 && nf == 0 && addr == 0x23A6B8)
            return node_show_flat(ram, a[0]), 0;
        if (n == 1 && nf == 0 && addr == 0x1EC678)
            return text_lead_table_byte(ram, a[0]);
        if (n == 0 && nf == 0) switch (addr) {
            case 0x1A8F70: return flow_paused(ram);
            case 0x25C028: return demo_active(ram) ? 1 : 0;
            case 0x197A48: return pad_active_p2(ram);
            }
    }
#endif
    return call(ram, addr, args.begin(), u32(args.size()), reals.begin(), u32(reals.size()));
}

} // namespace t4r::fight
