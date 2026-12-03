#include "fight/facing.h"

#include "base/ee_float.h"
#include "sdk/atan2.h"

namespace t4r::fight {
namespace {

// The original's fn_0025C028: "just left mode 4 through mode 9" (the replay path).
bool replay_mode(ByteSpan ram) { return rd32(ram, 0x2a8bf8) == 9 && rd32(ram, 0x357d38) == 4; }

// The facing constants at gp-0x7e68 (docs/specs/frame_data.md "Facing").
constexpr u32 kConst = 0x354D08;

} // namespace

void facing_update(std::span<u8> ram, u32 fighter, u32 other) {
    // The fighter's facing angle, wrapped into range and scaled to a 16-bit turn value.
    u32 f = rd32(ram, fighter + 0x20);
    u32 zone = rd32(ram, fighter + 0xb8) + u32(rd8(ram, fighter + 0x18c)) * 8 + 0x98;
    u32 f2 = f;
    if (ee::compare(rd32(ram, kConst + 0x00), f) < 0)
        f2 = ee::sub(f, rd32(ram, kConst + 0x04));
    else if (ee::compare(f, rd32(ram, kConst + 0x08)) < 0)
        f2 = ee::add(f, rd32(ram, kConst + 0x0C));
    f = f2;
    if (ee::compare(f, 0u) < 0)
        f = ee::add(f, rd32(ram, kConst + 0x10));
    u32 ang = ee::div(ee::mul(f, rd32(ram, kConst + 0x14)), rd32(ram, kConst + 0x18));
    s32 s4 = s32(s16(ee::to_int(ang)));

    // The vector to the opponent: the raw other fighter, or the stored opponent (+0x68) in a
    // replay unless the fighter flag +0x19d is 1. The differences truncate to integers first.
    u32 src = other;
    if (replay_mode(ram) && rd8(ram, fighter + 0x19d) != 1)
        src = rd32(ram, fighter + 0x68);
    s32 dy = ee::to_int(ee::sub(rd32(ram, src + 0xe00), rd32(ram, fighter + 0xe00)));
    s32 dz = ee::to_int(ee::sub(rd32(ram, src + 0xe08), rd32(ram, fighter + 0xe08)));
    u32 scaled = ee::mul(sdk::atan2f(ee::from_int(dy), ee::from_int(dz)), rd32(ram, kConst + 0x24));
    s32 v0 = ee::to_int(scaled);

    wr16(ram, fighter + 0x80, u16(s4 - v0));
    wr16(ram, fighter + 0x84, u16(rd16(ram, fighter + 0x7e) - u16(v0)));
    wr16(ram, fighter + 0x7c, u16(v0));

    // The direction zone table (four u16 entries behind the moveset header).
    u32 z0 = rd16(ram, zone + 0), z1 = rd16(ram, zone + 2), z2 = rd16(ram, zone + 4),
       z3 = rd16(ram, zone + 6);
    u32 u4 = (z1 + z2) & 0xFFFF;
    u32 u7 = (u32(s4 - v0) + z0) & 0xFFFF;
    u16 dir;
    if (z1 >= u7)
        dir = 0;
    else if (u4 >= u7)
        dir = 1;
    else
        dir = ((u4 + z3) & 0xFFFF) < u7 ? 3 : 2;
    wr16(ram, fighter + 0x88, dir);

    s32 t = s16(rd16(ram, fighter + 0x80));
    wr16(ram, fighter + 0x82, u16(t < 0 ? ~t : t));
    t = s16(rd16(ram, fighter + 0x84));
    wr16(ram, fighter + 0x86, u16(t < 0 ? ~t : t));

    if (ee::compare(0x44000000u, rd32(ram, fighter + 0x20c)) < 0) { // 512.0 < +0x20c
        if (rd16(ram, fighter + 0x82) < 0x4000)
            wr16(ram, fighter + 0x8a, rd16(ram, fighter + 0x7c));
        else
            wr16(ram, fighter + 0x8a, u16(rd16(ram, fighter + 0x7c) - 0x8000));
    }

    dir = s16(rd16(ram, fighter + 0x88));
    if (dir == 1)
        wr16(ram, fighter + 0x88, 3);
    else if (dir == 3)
        wr16(ram, fighter + 0x88, 1);
}

} // namespace t4r::fight
