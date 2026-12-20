// The camera height clamp family (the original's 0x21D118 / 0x21D2B8 / 0x21DDA8): the floor and
// ceiling heights per ground-state code, and the clamp of the camera quad's y between them.
// Facts in docs/specs/camera_height.md.

#include "fight/camera_height.h"

#include "base/ee_float.h"
#include "fight/frame.h"
#include "fight/stage.h"

namespace t4r::fight {
namespace {

constexpr u32 kCollisionOff = 0x356C08; // collision_off_addr()
constexpr u32 kGroundState = 0x357D5C;  // flow_get_357d5c()
constexpr u32 k400 = 0x43C80000u, k500 = 0x43FA0000u, k784 = 0x44430000u;
constexpr u32 k200 = 0x43480000u;

// The c.lt.s/bc1tl max: keeps b when a < b, else a (NaN keeps a).
u32 fmax_(u32 a, u32 b) { return ee::compare(a, b) < 0 ? b : a; }

} // namespace

u32 camera_floor_height(std::span<u8> ram, u32 /*tbl*/, u32 quad) {
    if (rd32(ram, kCollisionOff) == 1 || rd32(ram, kGroundState) >= 0x12)
        return 0; // f20 = 0.0 on both gates
    switch (rd32(ram, kGroundState)) {
    case 0:  return rd32(ram, 0x355754);                    // 4481.0
    case 1:  return stage_max_height_floor_1_4(ram, quad);          // raw height
    case 2:  return fmax_(stage_max_height_floor_1_4(ram, quad), k400);
    case 3:  return ee::add(fmax_(stage_max_height_floor_1_4(ram, quad), k400), k500);
    case 4:  return rd32(ram, 0x355758);                    // 471.0
    case 5:  return rd32(ram, 0x35575C);                    // 487.0
    case 6:  return flow_curve_lookup(ram, 0x318540, 0x318558, 5, rd32(ram, quad));
    case 7:  return fmax_(stage_max_height_floor_1_4(ram, quad), rd32(ram, 0x355760)); // 4100.0
    case 8:  return 0x43680000u;                            // 232.0
    case 9:  return 0x43320000u;                            // 178.0
    case 10: return flow_curve_lookup(ram, 0x356C88, 0x356C90, 2, rd32(ram, quad + 8));
    case 11: return 0x43310000u;                            // 177.5
    default: return stage_max_height_floor_1_4(ram, quad);  // 12..17: raw height
    }
}

u32 camera_ceiling_height(std::span<u8> ram, u32 tbl, u32 quad) {
    if (rd32(ram, kCollisionOff) == 1)
        return rd32(ram, 0x356C54); // +max: the beq lands on the lwc1 at 0x21D3B8
    if (rd32(ram, kGroundState) >= 0x12)
        return 0; // the beqz lands on the mov.s f0, f20 at 0x21D3BC, f20 still 0
    switch (rd32(ram, kGroundState)) {
    case 0:  return rd32(ram, 0x355764); // 8549.0
    case 2:
        if (ee::compare(camera_floor_height(ram, tbl, quad), k784) < 0)
            return rd32(ram, 0x355768); // 4500.0
        return stage_min_height_56(ram, quad);
    case 3:
    case 5:  return stage_min_height_56(ram, quad);
    case 4:  return rd32(ram, 0x35576C); // 4481.0
    case 6:  return rd32(ram, 0x355770); // 5375.0
    case 7:  return rd32(ram, 0x355774); // 7085.0
    case 8:  return rd32(ram, 0x355778); // 2958.0
    case 10: return flow_curve_lookup(ram, 0x356C78, 0x356C80, 2, rd32(ram, quad + 8));
    default: return rd32(ram, 0x356C54); // 1, 9, 11..17: +max
    }
}

void camera_quad_clamp(std::span<u8> ram, u32 tbl, u32 quad) {
    const u32 x = camera_ceiling_height(ram, tbl, quad);
    if (ee::compare(x, rd32(ByteSpan(ram), 0x356C5C)) != 0) { // c.eq.s + bc1t: +max skips
        const u32 y = ee::sub(x, k200);
        if (ee::compare(y, rd32(ram, quad + 4)) < 0)
            wr32(ram, quad + 4, y);
    }
    const u32 z = camera_floor_height(ram, tbl, quad);
    if (ee::compare(z, rd32(ByteSpan(ram), 0x356C60)) != 0) { // −max skips
        const u32 w = ee::add(z, k200);
        if (ee::compare(rd32(ram, quad + 4), w) < 0) // re-read after the first clamp
            wr32(ram, quad + 4, w);
    }
}

} // namespace t4r::fight
