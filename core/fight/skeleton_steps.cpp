#include "fight/skeleton_steps.h"

#include <initializer_list>

#include "base/ee_float.h"
#include "fight/direct.h"

namespace t4r::fight {

namespace {

struct Out {
    std::span<u8> ram;
    StepCall call;
    [[gnu::always_inline]] u32 operator()(u32 addr, std::initializer_list<u32> a, std::initializer_list<u32> f = {}) const {
        return call_near(call, ram, addr, a, f);
    }
};

constexpr u32 kEuler = 0x18D9E0, kMotionDecode = 0x1856B8, kSlerp = 0x252D38, kLerp = 0x1D4ED8,
              kScale = 0x1D4DB8, kQuatMatrix = 0x252C28, kIdentity = 0x1D59D8, kPaused = 0x1A8F70,
              kWrapPi = 0x251940, kRotY = 0x1D68C0, kVecMat3 = 0x18DE08, kAdd4 = 0x1D4CF8,
              kNormalize = 0x1D4E90, kCross = 0x1D4F58, kDot = 0x1D4F78, kVecMat = 0x1D5750,
              kMatMul = 0x1D57C0, kRigidInverse = 0x1D58F0, kBasisA = 0x251D00, kBasisB = 0x251DA0,
              kQuatAxis = 0x252B88, kQuatMul = 0x252F28, kQuatFromMatrix = 0x252FE0, kRotZ = 0x18DCC0,
              kSinFold = 0x1D4498, kCosPoly = 0x1D44E8, kAcos = 0x297CA8, kAtan2 = 0x297EA8,
              kMemSet = 0x2A23C4;
constexpr u32 kOne = 0x3F800000, kMinusOne = 0xBF800000, kHalf = 0x3F000000, kMinusHalf = 0xBF000000,
              kThree = 0x40400000, kSixty = 0x42700000;

void copy_quad(std::span<u8> ram, u32 dst, u32 src) {
    dst &= ~15u, src &= ~15u;
    for (u32 i = 0; i < 16; i += 4)
        wr32(ram, dst + i, rd32(ram, src + i));
}

// 1.0 / from_int(w) (cvt.s.w then div.s).
u32 inv(u32 w) { return ee::div(kOne, ee::from_int(s32(w))); }

// The blend of a decoded channel buffer with the previous frame's (§2 step 4): kinds 5..8 are
// quaternions (slerp), the rest vectors (lerp), walked from the last channel down.
void blend_channels(const Out& c, u32 buf, u32 prev, u32 kinds, s32 n, u32 t) {
    for (s32 i = n - 1; i >= 0; i--) {
        const u16 kind = rd16(c.ram, kinds + 2 * u32(i));
        const u32 b = buf + 16 * u32(i), p = prev + 16 * u32(i);
        if (kind < 9 && kind >= 5)
            c(kSlerp, {b, p, b}, {t});
        else
            c(kLerp, {b, b, p}, {t});
    }
}

// The channel writers shared by §2 and §4: kind 1..20 on the node at `node`.
void apply_channel(const Out& c, u16 kind, u32 node, u32 v, u32 k_row, u32 k_rows, u32 k_all, u32 k_trans) {
    switch (kind) {
    case 1:
        c(kScale, {node, node}, {ee::mul(k_row, rd32(c.ram, v + 0))});
        break;
    case 2:
        c(kScale, {node + 0x10, node + 0x10}, {ee::mul(rd32(c.ram, v + 4), k_rows)});
        break;
    case 3:
        c(kScale, {node + 0x20, node + 0x20}, {ee::mul(rd32(c.ram, v + 8), k_rows)});
        break;
    case 4:
        c(kScale, {node, node}, {ee::mul(rd32(c.ram, v + 0), k_all)});
        c(kScale, {node + 0x10, node + 0x10}, {ee::mul(rd32(c.ram, v + 4), k_all)});
        c(kScale, {node + 0x20, node + 0x20}, {ee::mul(rd32(c.ram, v + 8), k_all)});
        break;
    case 5: case 6: case 7: case 8:
        c(kQuatMatrix, {node, v});
        break;
    case 9: case 10: case 11: case 12: case 17: case 18: case 19: case 20:
        c(kScale, {node + 0x30, v}, {ee::mul(kOne, k_trans)});
        wr32(c.ram, node + 0x3C, kOne);
        break;
    default:
        break;
    }
}

} // namespace

void extra_nodes(std::span<u8> ram, u32 f, StepCall call, const MotionWork& work) {
    const Out c{ram, call};
    const u32 rig = rd32(ram, f + 0xF08);
    u32 anim = (rd16(ram, f + 0xEB8) & 0x4000) ? rd32(ram, f + 0xEB0) : rd32(ram, f + 0xEAC);
    const u32 euler = rd32(ram, rig + 0x1A0), trans = rd32(ram, rig + 0x1A4);
    u32 node = rd32(ram, rig + 0x18C) + 0x55 * 0x90;
    for (u32 k = 0x55; k < 0x6F; k++, node += 0x90) {
        c(kEuler, {node, euler + 0xC * k});
        for (u32 i = 0; i < 0xC; i += 4)
            wr32(ram, node + 0x30 + i, rd32(ram, trans + 0xC * k + i));
    }
    if (anim == 0)
        return;
    const u32 nodes = rd32(ram, rig + 0x18C);
    if (rd16(ram, anim + 4) != 0x26)
        return;
    const u32 kBuf = work.extra;
    if (c(kMotionDecode, {kBuf, anim, rd16(ram, f + 0xEB8) & 0x3FFFu}, {rd32(ram, f + 0xEB4)}) != 0)
        return;
    const u32 kinds = anim + 8 + 4 * u32(rd16(ram, anim + 2));
    const u16 w = rd16(ram, f + 0xEBA);
    if (w != 0)
        blend_channels(c, kBuf, rd32(ram, rd32(ram, f + 0xF08) + 0x1B0), kinds, 0x26, inv(w));
    for (s32 i = 0x25; i >= 0; i--)
        copy_quad(ram, rd32(ram, rd32(ram, f + 0xF08) + 0x1B0) + 16 * u32(i), kBuf + 16 * u32(i));
    const u32 side = u32(s32(s16(rd16(ram, f + 0x3C))));
    wr32(ram, 0x357BB8 + 4 * side, rd32(ram, f + 0xEB4));
    wr32(ram, 0x357BC0 + 4 * side, rd16(ram, f + 0xEB8));
    wr32(ram, 0x357BC8 + 4 * side, rd16(ram, f + 0xEBA));
    const u32 k_row = rd32(ram, 0x355CB8), k_rows = rd32(ram, 0x355CBC), k_all = rd32(ram, 0x355CC0),
              k_trans = rd32(ram, 0x355CC4);
    for (u32 i = 0; i < 0x26; i++) {
        const u16 kind = rd16(ram, kinds + 2 * i);
        const u32 n = nodes + 0x90 * u32(rd16(ram, 0x2DA4E0 + 2 * i));
        apply_channel(c, kind, n, kBuf + 16 * i, k_row, k_rows, k_all, k_trans);
    }
}

void hand_quats(std::span<u8> ram, u32 f, u32 hand, StepCall call, const MotionWork& work) {
    const Out c{ram, call};
    const u32 kBuf = work.hand;
    const u32 ent_at = f + 0xECC + 2 * hand;
    const u32 bank = (rd16(ram, ent_at) & 0x4000) ? rd32(ram, f + 0xEC0) : rd32(ram, f + 0xEBC);
    const u32 slot = 4 * hand + 8 * u32(s32(s16(rd16(ram, f + 0x3C))));
    const u32 t = rd32(ram, f + 0xEC4 + 4 * hand);
    auto prev = [&](u32 i) { return rd32(ram, rd32(ram, f + 0xF08) + 0x1B4) + 16 * (15 * hand + i); };
    if (ee::compare(ee::abs(ee::sub(rd32(ram, 0x1D42AC0 + slot), t)), rd32(ram, 0x355CC8)) < 0 &&
        rd32(ram, 0x1D42AE0 + slot) == rd16(ram, f + 0xED0 + 2 * hand) &&
        rd32(ram, 0x1D42AD0 + slot) == rd16(ram, ent_at)) {
        for (s32 i = 14; i >= 0; i--)
            copy_quad(ram, kBuf + 16 * u32(i), prev(u32(i)));
        return;
    }
    if (c(kMotionDecode, {kBuf, bank, rd16(ram, ent_at) & 0x3FFFu}, {t}) != 0)
        return;
    const u16 n = rd16(ram, f + 0xED0 + 2 * hand);
    if (n != 0) {
        const u32 w = inv(n);
        for (s32 i = 14; i >= 0; i--)
            c(kSlerp, {kBuf + 16 * u32(i), prev(u32(i)), kBuf + 16 * u32(i)}, {w});
    }
    for (s32 i = 14; i >= 0; i--)
        copy_quad(ram, prev(u32(i)), kBuf + 16 * u32(i));
    wr32(ram, 0x1D42AC0 + slot, rd32(ram, f + 0xEC4 + 4 * hand));
    wr32(ram, 0x1D42AE0 + slot, rd16(ram, f + 0xED0 + 2 * hand));
    wr32(ram, 0x1D42AD0 + slot, rd16(ram, ent_at));
}

void hands(std::span<u8> ram, u32 f, u32 sp, StepCall call, const MotionWork& work) {
    const Out c{ram, call};
    const u32 kBuf = work.hand;
    c(kIdentity, {sp});
    c(0x184028, {f, 0});
    u32 node = rd32(ram, rd32(ram, f + 0xF08) + 0x18C) + 0x1EF0;
    for (u32 i = 0; i < 15; i++, node += 0x90)
        c(kQuatMatrix, {node, kBuf + 16 * i});
    c(0x184028, {f, 1});
    node = rd32(ram, rd32(ram, f + 0xF08) + 0x18C) + 0x2760;
    for (u32 i = 0; i < 15; i++, node += 0x90) {
        c(kQuatMatrix, {sp, kBuf + 16 * i});
        auto negate = [&](u32 off) { wr32(ram, sp + off, ee::neg(rd32(ram, sp + off))); };
        if (i % 3 != 0) { // the jump table 0x32A240: entries 1, 2, 4, 5, ... (two of every three)
            negate(0x4), negate(0x8), negate(0x14), negate(0x24), negate(0x18), negate(0x28);
            copy_quad(ram, node, sp);
            c(kScale, {node + 0x10, sp + 0x10}, {kMinusOne});
            c(kScale, {node + 0x20, sp + 0x20}, {kMinusOne});
        } else {
            negate(0x4), negate(0x14), negate(0x24);
            copy_quad(ram, node, sp);
            c(kScale, {node + 0x10, sp + 0x10}, {kMinusOne});
            copy_quad(ram, node + 0x20, sp + 0x20);
        }
    }
}

void costume_nodes(std::span<u8> ram, u32 f, u32 sp, StepCall call, const MotionWork& work) {
    const Out c{ram, call};
    const u32 anim = (rd16(ram, f + 0xEE0) & 0x4000) ? rd32(ram, f + 0xED8) : rd32(ram, f + 0xED4);
    const u32 rig = rd32(ram, f + 0xF08);
    const u32 nodes = rd32(ram, rig + 0x18C);
    const u32 paused = c(kPaused, {});
    const u32 side = u32(s32(s16(rd16(ram, f + 0x3C))));
    const u32 fade = 0x357BE0 + 4 * side;
    if (paused == 0 && s16(rd16(ram, f + 0x40)) == 4) {
        if (rd8(ram, f + 0x271) != 0) {
            const u32 v = ee::sub(rd32(ram, fade), kOne);
            wr32(ram, fade, ee::compare(v, 0) < 0 ? 0u : v);
        } else {
            const u32 v = ee::add(rd32(ram, fade), kOne);
            wr32(ram, fade, ee::compare(kOne, v) < 0 ? kOne : v);
        }
    }
    if (s16(rd16(ram, f + 0x42)) == 0x12) {
        const u32 cnt = rd32(ram, rig + 0x180);
        const u32 a = ee::div(ee::mul(rd32(ram, f + 0xEDC), rd32(ram, 0x355D80)), kSixty);
        const u32 trans = rd32(ram, rd32(ram, f + 0xF08) + 0x1A4);
        u32 rec = rd32(ram, rig + 0x204 + 0xB0 * rd32(ram, rig + 0x1EC)) + 0xDE0 + 32 * cnt;
        const u32 euler = rd32(ram, rd32(ram, f + 0xF08) + 0x1A0);
        u32 node = rd32(ram, rig + 0x19C);
        c(kRotY, {sp}, {c(kWrapPi, {}, {a})});
        const s16 mode = s16(rd16(ram, f + 0x40));
        u32 k = cnt + 0x6F;
        for (s32 i = 0; i < s32(rd32(ram, rig + 0x184)); i++, node += 0x90, k++, rec += 0x20) {
            c(kEuler, {node, euler + 0xC * k});
            for (u32 j = 0; j < 0xC; j += 4)
                wr32(ram, node + 0x30 + j, rd32(ram, trans + 0xC * k + j));
            const s32 kind = s32(rd32(ram, rec + 0x1C));
            auto zero_rows = [&] {
                for (u32 r = 0; r < 0x40; r += 0x10)
                    c(kScale, {node + r, node}, {0});
            };
            if (kind == 0x3E9) {
                if (mode != 4)
                    zero_rows();
            } else if (kind == 0x3E8) {
                if (mode == 4)
                    c(kScale, {node, node}, {rd32(ram, fade)});
                else
                    zero_rows();
            } else if (kind == 0x3EA) {
                if (mode == 4)
                    zero_rows();
            } else if (kind < 0x44C) {
                c(kVecMat3, {node, node, sp});
            }
        }
        if (paused != 0)
            return;
        const u32 t = ee::add(rd32(ram, f + 0xEDC), kOne);
        wr32(ram, f + 0xEDC, ee::compare(kSixty, t) < 0 ? 0u : t);
        return;
    }
    {
        const u32 r = rd32(ram, f + 0xF08);
        const u32 trans = rd32(ram, r + 0x1A4), euler = rd32(ram, r + 0x1A0);
        u32 k = rd32(ram, rig + 0x180) + 0x6F;
        u32 node = rd32(ram, rig + 0x19C);
        for (s32 i = 0; i < s32(rd32(ram, rig + 0x184)); i++, node += 0x90, k++) {
            c(kEuler, {node, euler + 0xC * k});
            for (u32 j = 0; j < 0xC; j += 4)
                wr32(ram, node + 0x30 + j, rd32(ram, trans + 0xC * k + j));
        }
    }
    if (s16(rd16(ram, f + 0x40)) == 4) {
        const u32 n = rd32(ram, 0x2DB2E8 + 0x30 * side);
        c(kScale, {n, n}, {rd32(ram, fade)});
        c(kScale, {n + 0x10, n + 0x10}, {rd32(ram, fade)});
        c(kScale, {n + 0x20, n + 0x20}, {rd32(ram, fade)});
    }
    const u32 count_at = 0x357BD8 + 4 * side;
    if (rd32(ram, count_at) == 0 || rd16(ram, anim + 4) == 0)
        return;
    const u32 kBuf = work.costume;
    c(kMotionDecode, {kBuf, anim, rd16(ram, f + 0xEE0) & 0x3FFFu}, {rd32(ram, f + 0xEDC)});
    const u32 kinds = anim + 8 + 4 * u32(rd16(ram, anim + 2));
    const u16 w = rd16(ram, f + 0xEE2);
    if (w != 0)
        blend_channels(c, kBuf, rd32(ram, rd32(ram, f + 0xF08) + 0x1B8), kinds, s32(rd32(ram, count_at)), inv(w));
    for (s32 i = s32(rd32(ram, count_at)) - 1; i >= 0; i--)
        copy_quad(ram, rd32(ram, rd32(ram, f + 0xF08) + 0x1B8) + 16 * u32(i), kBuf + 16 * u32(i));
    const u32 k_row = rd32(ram, 0x355D84), k_rows = rd32(ram, 0x355D88), k_all = rd32(ram, 0x355D8C);
    for (u32 i = 0; s32(i) < s32(rd32(ram, count_at)); i++) {
        const u32 idx = rd32(ram, 0x1D437B0 + 0x28 * side + 4 * i);
        if (idx == 0)
            continue;
        apply_channel(c, rd16(ram, kinds + 2 * i), nodes + 0x90 * idx, kBuf + 16 * i, k_row, k_rows, k_all, kHalf);
    }
}

void limb_solve(std::span<u8> ram, u32 B, u32 sp, StepCall call) {
    const Out c{ram, call};
    const u32 V = sp, X = sp + 0x10, Y = sp + 0x20, NX = sp + 0x40, Q = sp + 0x60, Q2 = sp + 0x70,
              M = sp + 0x80, A = sp + 0xA0, T = sp + 0xB0, N = sp + 0xC0, E = sp + 0x100, Q3 = sp + 0x110,
              Q4 = sp + 0x120;
    auto f = [&](u32 a) { return rd32(ram, a); };
    auto set = [&](u32 a, u32 v) { wr32(ram, a, v); };
    // Pointers the original keeps in its frame.
    set(sp + 0x14C, Y), set(sp + 0x150, B + 0x360), set(sp + 0x154, T), set(sp + 0x130, X), set(sp + 0x134, NX),
        set(sp + 0x138, Q4), set(sp + 0x13C, E);

    c(kIdentity, {M});
    set(sp + 0x44, 0), set(sp + 0x54, kMinusOne), set(sp + 0x40, kMinusOne), set(sp + 0x48, 0), set(sp + 0x4C, kOne),
        set(sp + 0x50, 0), set(sp + 0x58, 0), set(sp + 0x5C, kOne), set(sp + 0x10, kOne), set(sp + 0x14, 0),
        set(sp + 0x18, 0), set(sp + 0x1C, kOne), set(sp + 0x20, 0), set(sp + 0x24, kOne), set(sp + 0x28, 0),
        set(sp + 0x2C, kOne), set(sp + 0x30, 0), set(sp + 0x34, 0), set(sp + 0x38, kOne), set(sp + 0x3C, kOne);
    c(kVecMat, {V, B + 0x2D0, B + 0x390});

    // The clamp of V's (y, z) direction to the limit angle `lim` (§5.2): `above` picks the side,
    // `neg_z` the sign the cosine takes, `neg_arg` whether atan2 sees −z.
    auto clamp = [&](u32 lim, bool above, bool neg) {
        copy_quad(ram, V, B + (neg ? 0x2D0 : 0x510));
        const u32 r = c(kAtan2, {}, {f(V + 4), neg ? ee::neg(f(V + 8)) : f(V + 8)});
        if (above ? ee::compare(lim, r) < 0 : ee::compare(r, lim) < 0) {
            const u32 d = ee::sqrt(ee::add(ee::mul(f(V + 4), f(V + 4)), ee::mul(f(V + 8), f(V + 8))));
            set(V + 4, ee::mul(c(kSinFold, {}, {lim}), d));
            const u32 cs = c(kCosPoly, {}, {lim});
            set(V + 8, ee::mul(neg ? ee::neg(cs) : cs, d));
        }
    };
    // The aim of quaternion steps (§5.3): Q from M (an euler matrix), the axis-angle from M's row 0
    // to `to`, Q2 = that rotation; returns the dot product.
    auto aim = [&](u32 to) {
        c(kEuler, {M, E});
        c(kQuatFromMatrix, {Q, M});
        const u32 d = c(kDot, {M, to});
        c(kCross, {V, to, M});
        c(kNormalize, {V, V});
        c(kQuatAxis, {Q2, V}, {c(kAcos, {}, {d})});
        return d;
    };
    auto euler_e = [&](u32 x, u32 y, u32 z) { set(E + 0, x), set(E + 4, y), set(E + 8, z), set(E + 0xC, 0); };
    // The twist steps that end on a back-facing aim (§5.4).
    auto twist = [&](u32 d, u32 k, bool negate_dot, u32 out) {
        if (ee::compare(d, 0) < 0) {
            c(kQuatAxis, {Q2, V}, {ee::neg(c(kAcos, {}, {ee::neg(d)}))});
            c(kQuatMul, {Q2, Q, Q2});
            set(Q4 + 0xC, 0), set(Q4 + 0, 0), set(Q4 + 4, 0), set(Q4 + 8, kOne);
            c(kQuatMul, {Q2, Q4, Q2});
            u32 g = c(kDot, {B + 0x360, A});
            if (negate_dot)
                g = ee::neg(g);
            u32 t = ee::add(ee::mul(g, k), k);
            if (ee::compare(kOne, t) < 0)
                t = kOne;
            c(kSlerp, {Q3, Q2, Q3}, {t});
        }
        c(kQuatMatrix, {out, Q3});
    };

    // §5.1 the first limb (B+0x2D0 .. 0x480).
    u32 lim = f(0x355BC8);
    c(kBasisA, {B + 0x13B0, V, Y});
    clamp(lim, true, true);
    const u32 k1 = f(0x355BCC);
    c(kBasisB, {N, V, B + 0x2F0});
    copy_quad(ram, N + 0x30, B + 0x300);
    lim = f(0x355BD0);
    c(kMatMul, {M, N, B + 0x360});
    c(kBasisA, {B + 0x10E0, T, X});
    c(kScale, {V, M}, {ee::div(ee::mul(f(B + 0x420), k1), kThree)});
    c(kAdd4, {V, T, V});
    c(kBasisA, {B + 0x1170, V, NX});
    clamp(lim, false, true);
    c(kBasisB, {N, V, B + 0x2F0});
    copy_quad(ram, N + 0x30, B + 0x300);
    c(kMatMul, {M, N, B + 0x360});
    c(kScale, {V, M}, {ee::div(ee::mul(f(B + 0x420), k1), kThree)});
    c(kAdd4, {V, T, V});
    c(kBasisA, {B + 0x1050, V, Y});
    c(kMemSet, {Q4, 0, 0x10});
    set(E + 0, f(0x355BD4)), set(E + 8, f(0x355BD8)), set(Q4 + 8, kOne), set(E + 4, 0), set(E + 0xC, 0);
    u32 d = aim(B + 0x360);
    c(kQuatMul, {Q3, Q, Q2});
    twist(d, f(0x355BDC), true, B + 0x1440);
    c(kAdd4, {V, B + 0x380, B + 0x1460});
    c(kBasisB, {B + 0x14D0, B + 0x360, V});
    lim = f(0x355BE0);
    c(kRotZ, {B + 0x1680}, {ee::mul(c(kAtan2, {}, {f(B + 0x3F4), f(B + 0x3F0)}), kMinusHalf)});
    euler_e(f(0x355BE4), 0, 0);
    aim(B + 0x480);
    c(kQuatMul, {Q, Q, Q2});
    c(kQuatMatrix, {M, Q});
    c(kRigidInverse, {M, M});
    c(kMatMul, {M, M, B + 0x480});
    set(T + 8, 0), set(T + 4, 0), set(T + 0, 0);
    c(kMatMul, {B + 0x15F0, B + 0x3F0, M});
    c(kAdd4, {V, B + 0x1610, B + 0x410});
    c(kBasisB, {B + 0x1560, B + 0x3F0, V});

    // §5.1 the second limb (B+0x510 .. 0x6C0).
    c(kVecMat, {V, B + 0x510, B + 0x5D0});
    c(kBasisA, {B + 0x1710, V, Y});
    clamp(lim, true, false);
    c(kBasisB, {N, V, B + 0x530});
    copy_quad(ram, N + 0x30, B + 0x540);
    c(kMatMul, {M, N, B + 0x5A0});
    const u32 k2 = f(0x355BE8);
    c(kBasisA, {B + 0x1290, T, NX});
    lim = f(0x355BEC);
    c(kScale, {V, M}, {ee::div(ee::mul(f(B + 0x660), k2), kThree)});
    c(kAdd4, {V, T, V});
    c(kBasisA, {B + 0x1320, V, X});
    clamp(lim, false, false);
    c(kBasisB, {N, V, B + 0x530});
    copy_quad(ram, N + 0x30, B + 0x540);
    c(kMatMul, {M, N, B + 0x5A0});
    c(kScale, {V, M}, {ee::div(ee::mul(f(B + 0x660), k2), kThree)});
    c(kAdd4, {V, T, V});
    c(kBasisA, {B + 0x1200, V, Y});
    c(kMemSet, {Q4, 0, 0x10});
    set(E + 0, f(0x355BF0)), set(E + 8, f(0x355BF4)), set(Q4 + 8, kOne), set(E + 4, 0), set(E + 0xC, 0);
    d = aim(B + 0x5A0);
    c(kQuatMul, {Q3, Q, Q2});
    twist(d, f(0x355BF8), false, B + 0x17A0);
    c(kAdd4, {V, B + 0x5C0, B + 0x17C0});
    c(kBasisB, {B + 0x1830, B + 0x5A0, V});
    c(kRotZ, {B + 0x19E0}, {ee::mul(c(kAtan2, {}, {f(B + 0x634), f(B + 0x630)}), kMinusHalf)});
    euler_e(f(0x355BFC), 0, 0);
    aim(B + 0x6C0);
    c(kQuatMul, {Q, Q, Q2});
    c(kQuatMatrix, {M, Q});
    c(kRigidInverse, {M, M});
    c(kMatMul, {M, M, B + 0x6C0});
    set(T + 0, 0), set(T + 8, 0), set(T + 4, 0);
    c(kMatMul, {B + 0x1950, B + 0x630, M});
    c(kAdd4, {V, B + 0x1970, B + 0x650});
    c(kBasisB, {B + 0x18C0, B + 0x630, V});

    // §5.5 the two end chains (B+0x7E0 and B+0xA20).
    auto chain = [&](u32 dir, u32 out1, u32 out2) {
        c(kMemSet, {Q3, 0, 0x10});
        set(Q3, kOne);
        c(kCross, {Q4, dir, Q3});
        c(kNormalize, {Q4, Q4});
        c(kQuatAxis, {Q, Q4}, {c(kAcos, {}, {c(kDot, {Q3, dir})})});
        c(kQuatMatrix, {out1, Q});
        c(kQuatAxis, {Q, Q4}, {ee::mul(c(kAcos, {}, {c(kDot, {Q3, dir})}), kHalf)});
        c(kQuatMatrix, {out2, Q});
    };
    chain(B + 0x7E0, B + 0x1A70, B + 0x1B90);
    c(kAdd4, {V, B + 0x800, B + 0x1A90});
    c(kBasisB, {B + 0x1B00, B + 0x7E0, V});
    c(kRotZ, {B + 0x1C20}, {ee::mul(c(kAtan2, {}, {f(B + 0x874), f(B + 0x870)}), kMinusHalf)});
    chain(B + 0xA20, B + 0x1CB0, B + 0x1DD0);
    c(kAdd4, {V, B + 0xA40, B + 0x1CD0});
    c(kBasisB, {B + 0x1D40, B + 0xA20, V});
    c(kRotZ, {B + 0x1E60}, {ee::mul(c(kAtan2, {}, {f(B + 0xAB4), f(B + 0xAB0)}), kMinusHalf)});
}

} // namespace t4r::fight
