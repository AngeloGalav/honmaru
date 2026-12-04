#include "fight/launch.h"

#include "base/ee_float.h"
#include "fight/stage.h"

namespace t4r::fight {

namespace {

constexpr u32 kTableFloor = 0x30A690;  // u16[6]: arc base heights by class
constexpr u32 kTableFrames = 0x30A6A0; // u16[6]: arc frame counts by class (0 = the move's length)
constexpr u32 kDefaultBlock = 0x30A680;

// The R5900 signed divide's quotient, division by zero included (LO = n < 0 ? 1 : -1).
s32 ee_div(s32 n, s32 d) {
    if (d == 0)
        return n < 0 ? 1 : -1;
    if (n == INT32_MIN && d == -1)
        return INT32_MIN;
    return n / d;
}

u32 f(float v) { return ee::from_host(v); }

} // namespace

void launch_arc(std::span<u8> ram, u32 fr) {
    const s32 a = s16(rd16(ram, fr + 0x15A)), b = s16(rd16(ram, fr + 0x286));
    // Height: ((+0x644 + +0x690) / 8 + 4b + 40) - 7(a - 1); speed: (b + 10) + 7(a - 1).
    u32 h = ee::mul(ee::add(rd32(ram, fr + 0x644), ee::from_int(s32(rd32(ram, fr + 0x690)))), f(0.125f));
    const u32 a1 = ee::sub(ee::from_int(a), f(1.0f));
    const u32 bf = ee::from_int(b);
    const u32 seven = ee::mul(a1, f(7.0f));
    h = ee::add(ee::add(h, ee::mul(bf, f(4.0f))), f(40.0f));
    u32 speed = ee::add(ee::add(bf, f(10.0f)), seven);
    h = ee::sub(h, seven);
    if (ee::compare(speed, 0) < 0)
        speed = 0;
    else if (ee::compare(f(100.0f), speed) < 0)
        speed = f(100.0f);
    if (ee::compare(f(100.0f), h) < 0)
        h = f(100.0f);
    else if (ee::compare(h, f(-100.0f)) < 0)
        h = f(-100.0f);

    const s32 idx = s16(rd16(ram, fr + 0x158));
    s32 frames = rd16(ram, kTableFrames + 2 * u32(idx));
    if (frames <= 0)
        frames = rd8(ram, rd32(ram, fr + 0x334) + 0x1C);
    const s32 rise = ee::to_int(h);
    const s32 height = ee::to_int(rd32(ram, fr + 0xE04));
    const s32 floor = ee::to_int(stage_floor_height(ram, fr + 0xE00));
    // 32-bit wrapping arithmetic, as the original's addu/subu/mult.
    const s32 top = s32(u32(rd16(ram, kTableFloor + 2 * u32(idx))) + u32(floor));
    const s32 drop = s32(u32(top) - u32(height));
    const u32 adrop = drop < 0 ? 0u - u32(drop) : u32(drop);
    s32 sq = s32(u32(rise) * u32(rise) + adrop * 12u);
    if (sq < 0)
        sq = s32(0u - u32(sq));
    const s32 root = ee::to_int(ee::sqrt(ee::from_int(sq)));

    // Frame schedule: up frames, then down frames.
    s32 up = ee_div(s32(u32(rise) + u32(root)), 6);
    if (up <= 0)
        up = 1;
    s32 down = frames - up + 1;
    if (down <= 0)
        down = 1;
    if ((rd32(ram, fr + 0xC8) & 4) == 0 && down != 1) {
        up = up - 1 + down;
        down = 1;
    }
    if (ee::compare(a1, 0) == 0) {
        up += 10;
        down = frames - up + 1;
        if (down <= 0)
            down = 1;
    }
    if (rd32(ram, rd32(ram, fr + 0xC0)) == rd32(ram, rd32(ram, fr + 0x334))) {
        const s32 cur = s16(rd16(ram, fr + 0x94));
        const s32 gap = cur - down;
        if ((gap < 0 ? -gap : gap) < 10) {
            s32 v = cur - 10;
            if (v <= 0)
                v = 1;
            up += down - v;
            down = v;
        }
    }
    // Refine the height so the arc lands on time.
    const s32 k = up + 1;
    const u32 k3k = u32(k) * (3u * u32(k));
    if (s32(u32(rise) * u32(k) - k3k + u32(height)) < top)
        h = ee::from_int(ee_div(s32(u32(drop) + k3k), k));
    const s32 k2 = frames - down + 4;
    if (k2 < up)
        h = ee::from_int(ee_div(s32(u32(k2) * (3u * u32(k2)) + u32(drop)), k2));

    wr32(ram, fr + 0x2F0, h);
    wr8(ram, fr + 0x26F, 1);
    wr32(ram, fr + 0x2EC, 0);
    wr32(ram, fr + 0x2F4, h);
    wr32(ram, fr + 0x2F8, speed);
    wr16(ram, fr + 0x148, 0xFF);
    if (rd16(ram, fr + 0x32C) == 0) {
        const u16 turn = u16(rd16(ram, fr + 0x7C) - 0x8000);
        wr8(ram, fr + 0x270, 1);
        wr16(ram, fr + 0x2B0, 8);
        wr32(ram, fr + 0x300, f(78.0f));
        wr32(ram, fr + 0x304, rd32(ram, fr + 0xE04));
        wr16(ram, fr + 0x2AE, 0xFF);
        wr32(ram, fr + 0x2E8, speed);
        wr16(ram, fr + 0x2B4, turn);
        wr32(ram, fr + 0x2B8, kDefaultBlock);
        wr32(ram, fr + 0x2FC, 0);
        wr32(ram, fr + 0x308, 0);
        wr16(ram, fr + 0x2B2, turn);
        return;
    }
    wr8(ram, fr + 0x270, 0);
    wr32(ram, fr + 0x2FC, 0);
    wr32(ram, fr + 0x300, 0);
    wr32(ram, fr + 0x308, 0);
    const u32 blk = rd32(ram, fr + 0x338);
    const u16 face = rd16(ram, fr + 0x7C), turn0 = rd16(ram, fr + 0x7E);
    wr32(ram, fr + 0x314, rd32(ram, blk));
    wr32(ram, fr + 0x2B8, rd32(ram, rd32(ram, blk) + 8));
    wr16(ram, fr + 0x2AE, rd16(ram, rd32(ram, blk) + 0));
    wr32(ram, fr + 0x2E8, ee::from_int(s16(rd16(ram, rd32(ram, blk) + 2))));
    wr16(ram, fr + 0x2B0, rd16(ram, rd32(ram, blk) + 4));
    const u16 t = u16(face - u16(rd16(ram, blk + 0x1C) - 0x8000));
    wr16(ram, fr + 0x2B4, t);
    wr16(ram, fr + 0x2B2, t);
    const u16 t2 = u16(turn0 - rd16(ram, blk + 0x28));
    wr16(ram, fr + 0x0E, t2);
    wr16(ram, fr + 0x7E, t2);
}

} // namespace t4r::fight
