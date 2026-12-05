#include "fight/tracking.h"

#include <climits>

#include "base/ee_float.h"
#include "sdk/atan2.h"

namespace t4r::fight {

s32 ee_idiv(s32 n, s32 d) {
    if (d == 0)
        return n < 0 ? 1 : -1;
    if (n == INT32_MIN && d == -1)
        return INT32_MIN;
    return n / d;
}

s16 turn_clamp(s32 a, s32 lim) {
    const s32 x = s16(a);
    if (x >= 0)
        return s16(lim < x ? lim : x);
    return s16(x < -lim ? -lim : x);
}

s32 turn_overshoot(s32 a, s32 b, s32 lim) {
    const s32 x = s16(a);
    s32 y = s16(b);
    if (y < 0)
        y = -y;
    const s32 ax = x < 0 ? -x : x;
    if (!(lim < y + ax))
        return 0;
    const s32 v = s16(lim - y);
    return x >= 0 ? v : -v;
}

s16 track_back_angle(ByteSpan ram, u32 f) {
    const u32 a = ee::mul(sdk::atan2f(rd32(ram, f + 0x6C), rd32(ram, f + 0x74)), 0x4622F983); // 65536/2pi
    const s32 v = s16(ee::to_int(a));
    return s16(rd16(ram, f + 0x7C) - (v > -1 ? 0x71C : -0x71C));
}

s16 turn_toward(s32 a, s32 b, s32 div) {
    const s32 to = s16(a), from = s16(b), d = s16(div);
    s32 fwd = to - from, back = from - to; // s16 values, so the 65536 remainders are themselves
    if (fwd < 0)
        fwd += 0x10000;
    if (back < 0)
        back += 0x10000;
    const s32 arc = fwd < back ? fwd : -back;
    return s16(from + ee_idiv(arc, d));
}

u32 track_start(std::span<u8> ram, u32 f, u32 o) {
    if (rd16(ram, o + 0x2C6) == 0 || ram[f + 0x17D] == 0)
        return 0;
    const u32 rec = rd32(ram, f + 0xC0);
    const u16 left = u16(ram[rec + 0x30] - rd16(ram, f + 0x94));
    wr16(ram, f + 0x2BE, left);
    if (s16(left) <= 0)
        wr16(ram, f + 0x2BE, 1);
    const s32 step = ee_idiv(s16(u16(rd16(ram, f + 0x7C) - rd16(ram, f + 0x7E))), s16(rd16(ram, f + 0x2BE)));
    wr16(ram, f + 0x2C0, u16(step));
    wr16(ram, f + 0x2C0, u16(turn_clamp(s16(step), 0x9F4)));
    ram[f + 0x182] = 0xD;
    return 1;
}

void track_step(std::span<u8> ram, u32 f, s32 lim, s32 lim2, u32 flag) {
    s32 t = s16(lim);
    const s32 l2 = s16(lim2);
    const u32 rec = rd32(ram, f + 0xC0);
    s32 left = s16(u16(ram[rec + 0x30] + 1 - rd16(ram, f + 0x94)));
    if (!(0 < left))
        left = 1;
    if (ram[f + 0x261] != 0)
        t = 0xB6;
    else if (s16(rd16(ram, f + 0x9A)) >= 9)
        t = t / 2; // the original's (t + sign) >> 1
    const s32 want = ee_idiv(s16(u16(rd16(ram, f + 0x7C) - rd16(ram, f + 0x7E))), left);
    s32 step = turn_clamp(s16(want), t);
    const s32 over = s16(turn_overshoot(step, s16(rd16(ram, f + 0x8C)), l2));
    if (over != 0) {
        step = over;
        ram[f + 0x182] = 7;
    }
    wr16(ram, f + 0x8C, u16(step + rd16(ram, f + 0x8C)));
    const u16 yaw = u16(step + rd16(ram, f + 0x7E));
    wr16(ram, f + 0x7E, yaw);
    if (flag != 0 && ram[f + 0x25F] == 0) {
        wr16(ram, f + 0xE, yaw);
        ram[f + 0x198] = 1;
    }
    if (!(s16(rd16(ram, f + 0x94)) < s32(ram[rd32(ram, f + 0xC0) + 0x30]) + 3))
        ram[f + 0x182] = 0xD;
}

void move_state_flag(std::span<u8> ram, u32 f) {
    if (ram[f + 0x171] != 14)
        return;
    const u8 at = ram[rd32(ram, f + 0xC0) + 0x1D];
    if (at == 0 || s16(rd16(ram, f + 0x94)) < s32(at))
        return;
    wr32(ram, f + 0xC8, rd32(ram, f + 0xC8) | 4);
}

} // namespace t4r::fight
