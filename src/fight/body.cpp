#include "fight/body.h"

#include "base/ee_float.h"
#include "fight/stage.h"

namespace t4r::fight {

namespace {

constexpr u32 kState = 0x1CE6630;   // per side 0x310, per bone 0x70
constexpr u32 kRecord = 0x1CE6DA0;  // per side 0x54, per bone 0xC: {flags, floor, ceiling}
constexpr u32 kNearFloor = 0x1CE6D60, kNearCeiling = 0x1CE6D80; // per side 16 bytes, a bit per bone
constexpr u32 kHoldDist2 = 0x357408, kHoldTol = 0x357404;        // f32, set by 0x187808
constexpr u32 kSpringIn = 0xBE99999A;  // -0.3
constexpr u32 kSpringOut = 0x3ECCCCCD; // 0.4 (both pushes)
constexpr u32 kMargin = 0x41E00000;    // 28.0
constexpr u32 kOne = 0x3F800000;

struct V4 {
    u32 v[4];
};

V4 load(ByteSpan ram, u32 a) { return {{rd32(ram, a), rd32(ram, a + 4), rd32(ram, a + 8), rd32(ram, a + 12)}}; }
void store(std::span<u8> ram, u32 a, const V4& x) {
    for (u32 i = 0; i < 4; i++)
        wr32(ram, a + 4 * i, x.v[i]);
}
V4 add4(const V4& a, const V4& b) { // 0x1D4CF8
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::add(a.v[i], b.v[i]);
    return r;
}
V4 add3(const V4& a, const V4& b) { // 0x1D4D18: w from a
    V4 r = a;
    for (u32 i = 0; i < 3; i++)
        r.v[i] = ee::add(a.v[i], b.v[i]);
    return r;
}
V4 sub4(const V4& a, const V4& b) { // 0x1D4D38
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::sub(a.v[i], b.v[i]);
    return r;
}
V4 scale4(const V4& a, u32 f) { // 0x1D4DB8
    V4 r;
    for (u32 i = 0; i < 4; i++)
        r.v[i] = ee::mul(a.v[i], f);
    return r;
}
u32 dot3(const V4& a, const V4& b) { // 0x1D4F78
    return ee::madd(ee::madd(ee::mul(a.v[0], b.v[0]), a.v[1], b.v[1]), a.v[2], b.v[2]);
}
bool lt(u32 a, u32 b) { return ee::compare(a, b) < 0; }

void set_bit(std::span<u8> ram, u32 mask_base, u32 side, u32 bone) {
    const u32 a = mask_base + 16 * side;
    wr32(ram, a, rd32(ram, a) | (1u << (bone & 31)));
}

} // namespace

u32 body_bone_step(std::span<u8> ram, u32 P, u32 A, u32 B, u32 side, u32 bone, u32 flag, u32 r) {
    const u32 S = kState + side * 0x310 + bone * 0x70;
    const u32 R = kRecord + side * 0x54 + bone * 0xC;
    // Scratch vectors (the original's stack): Q the moved point, Q0 before the push, A', B'.
    V4 Q = add3(load(ram, P), load(ram, S + 0x50));
    const V4 Q0 = Q;
    Q = add4(Q, load(ram, S));
    V4 Ap = add4(load(ram, A), load(ram, S));
    V4 Bp{};
    if (B)
        Bp = add4(load(ram, B), load(ram, S));
    if (flag == 0) {
        store(ram, S + 0x10, scale4(load(ram, S), kSpringIn));
        store(ram, S, add4(load(ram, S), load(ram, S + 0x10)));
    }
    bool held = false;

    // The queries take the local vectors by value (they are 16-byte aligned on the original's stack).
    const auto at = [](const V4& v) { return StagePoint{v.v[0], v.v[2], v.v[0], v.v[2]}; };
    u32 h0 = stage_object_height_at(ram, R, at(Ap), 1);
    u32 f20 = ee::add(h0, r);
    wr32(ram, R + 4, h0);
    {
        const V4 D = sub4(Q, load(ram, S + 0x40));
        const u32 d2 = ee::add(ee::mul(D.v[0], D.v[0]), ee::mul(D.v[2], D.v[2]));
        bool store_floor = true;
        if (lt(d2, rd32(ram, kHoldDist2))) {
            held = true;
            const u32 old = rd32(ram, S + 0x44);
            if (lt(rd32(ram, kHoldTol), ee::abs(ee::sub(f20, old)))) {
                f20 = old;
                store_floor = false;
            }
        }
        if (store_floor) {
            wr32(ram, S + 0x40, Q.v[0]);
            wr32(ram, S + 0x48, Q.v[2]);
            wr32(ram, S + 0x44, f20);
        }
    }
    {
        const u32 ay = Ap.v[1];
        if (lt(ay, ee::add(f20, kMargin)))
            set_bit(ram, kNearFloor, side, bone);
        if (lt(ay, f20)) {
            const u32 d = ee::sub(f20, ay);
            Q.v[1] = ee::add(Q.v[1], d);
            if (B)
                Bp.v[1] = ee::add(Bp.v[1], d);
            Ap.v[1] = ee::add(ay, d);
            wr32(ram, S + 0x14, 0);
            store(ram, S, scale4(sub4(Q, Q0), kSpringOut));
        }
    }
    u32 flags;
    if (B) {
        u32 fb = ee::add(stage_floor_height_at(ram, at(Bp)), r);
        if (held && lt(rd32(ram, kHoldTol), ee::abs(ee::sub(fb, rd32(ram, S + 0x44)))))
            fb = rd32(ram, S + 0x4C);
        else
            wr32(ram, S + 0x4C, fb);
        const u32 by = Bp.v[1];
        if (lt(by, ee::add(fb, kMargin)))
            set_bit(ram, kNearFloor, side, bone);
        if (lt(by, fb)) {
            const u32 d = ee::sub(fb, by);
            wr32(ram, S + 0x14, 0);
            Ap.v[1] = ee::add(Ap.v[1], d);
            Q.v[1] = ee::add(Q.v[1], d);
            store(ram, S, scale4(sub4(Q, Q0), kSpringOut));
        }
    }
    flags = rd32(ram, R);
    if (flags & 0x400) {
        const u32 py = rd32(ram, P + 4);
        bool query = true;
        if (held) {
            if (lt(rd32(ram, kHoldTol), ee::abs(ee::sub(py, rd32(ram, S + 0x60)))))
                wr32(ram, S + 0x60, py);
            else
                query = false;
        } else {
            wr32(ram, S + 0x60, py);
        }
        if (query) {
            const u32 c = stage_layer_max_height_at(ram, at(Ap), 1);
            wr32(ram, R + 8, c);
            if (lt(Ap.v[1], ee::add(c, r)))
                set_bit(ram, kNearCeiling, side, bone);
        } else {
            const u32 a = kNearCeiling + 16 * side;
            wr32(ram, a, rd32(ram, a) | (rd32(ram, a + 4) & (1u << (bone & 31))));
        }
    }
    const V4 moved = sub4(load(ram, P), Q);
    if (lt(dot3(moved, moved), kOne))
        return 0;
    store(ram, P, Q);
    return 1;
}

} // namespace t4r::fight
