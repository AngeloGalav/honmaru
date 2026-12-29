// The CPU fighter AI decision tick (J8.1): fn @ 0x253FF0 and its private cluster. The facts are
// in docs/specs/cpu_ai.md; every step below follows the raw disassembly's order of operations.
// The guarded sqrt sites are written as a bare ee::sqrt because the libm wrapper branch is
// provably dead (spec §0x298110): the input is always a sum of squares and the EE sqrt always
// returns a finite value, so the NaN `bc1t` always skips the `jal 0x298110`. lqc2/sqc2 sites mask
// their addresses with & ~15 like the interpreter does.

#include "fight/cpu_ai.h"

#include <algorithm>
#include <bit>


#include "base/certain.h"
#include "base/ee_float.h"
#include "fight/ai.h"
#include "fight/demo.h"
#include "fight/dispatch.h"
#include "fight/frame.h"
#include "fight/stage.h"
#include "fight/vec4.h"
#include "sdk/acos.h"
#include "sdk/atan2.h"
#include "sdk/trig.h"

namespace t4r::fight {
namespace {

using vec::V4;
using vec::add3;
using vec::add4;
using vec::load;
using vec::store;
using vec::sub3;
using vec::sub4;

// Constants, all read out of the capture at the gp slots the original loads them from (spec
// §Constants). The angle scale π/32768 = 0x38C90FDB and its inverse 32768/π = 0x4622F983.
constexpr u32 kOne = 0x3F800000;   // 1.0
constexpr u32 kPiOver32768 = 0x38C90FDB;
constexpr u32 k32768OverPi = 0x4622F983;
constexpr u32 kPiOver4 = 0x3F490FDB;     // 0x355CDC
constexpr u32 kMinusPiOver4 = 0xBF490FDB; // 0x355CE0
constexpr u32 k2000 = 0x44FA0000;
constexpr u32 k2500 = 0x451C4000; // 0x355CCC / 0x355CD8
constexpr u32 k3500 = 0x455AC000; // 0x355CD0
constexpr u32 k5000 = 0x459C4000; // 0x355CD4
constexpr u32 k8000 = 0x45FA0000;
constexpr u32 k900 = 0x44610000;
constexpr u32 k6 = 0x40C00000;    // 6.0
constexpr u32 k100 = 0x42C80000;  // 100.0
constexpr u32 k0p96 = 0x3F75C28F; // 0x355CF4
constexpr u32 k0p7 = 0x3F333333;  // 0x355D18
constexpr u32 k0p3 = 0x3E99999A;  // 0x355D1C
constexpr u32 k16 = 0x41800000;   // 16.0
constexpr u32 k9 = 0x41100000;    // 9.0
constexpr u32 k3 = 0x40400000;    // 3.0

bool flt(u32 a, u32 b) { return ee::compare(a, b) < 0; }  // c.lt.s
bool fle(u32 a, u32 b) { return ee::compare(a, b) <= 0; } // c.le.s
bool feq(u32 a, u32 b) { return ee::compare(a, b) == 0; } // c.eq.s (no NaN reaches these sites)

// The `s16 → float · π/32768` angle pattern (the `lui 0xFFFF; addu` wrap at > 0x7FFF).
u32 angle_rad(u32 u16v) {
    s32 v = s32(u16v);
    if (v > 0x7FFF)
        v -= 65536;
    return ee::mul(ee::from_int(v), kPiOver32768);
}

// The `sll 16; sra 16` truncation to s16 the original applies to the turn-decision angles.
s32 trunc16(u32 v) { return s32(v << 16) >> 16; }

// hw√(x² + z²) — the mula.s/madd.s/sqrt.s shape the cluster uses everywhere.
u32 sqrt_xz(u32 x, u32 z) { return ee::sqrt(ee::madd(ee::mul(x, x), z, z)); }

// The keep-radius interpolation over the {near, mid, far} parameter triple (spec §The solvers):
// r ≤ p3[0] → p3[1]; p3[0] < r < p4[0] → lerp p3→p4; p4[0] ≤ r < p5[0] → lerp p4→p5; r ≥ p5[0]
// → p5[1]. All three solvers gate this way (the solver-3 "quirk" the first spec draft suspected
// is not there — the raw code lerps standardly on every path). Solver 1 clamps r up to p3[0]
// before calling this; solvers 2 and 3 do not.
u32 interp_radius(std::span<u8> ram, u32 p3, u32 p4, u32 p5, u32 r) {
    if (fle(rd32(ram, p5), r))
        return rd32(ram, p5 + 4);
    if (fle(r, rd32(ram, p3)))
        return rd32(ram, p3 + 4);
    if (flt(r, rd32(ram, p4)))
        return ee::add(rd32(ram, p3 + 4),
                       ee::div(ee::mul(ee::sub(rd32(ram, p4 + 4), rd32(ram, p3 + 4)),
                                       ee::sub(r, rd32(ram, p3))),
                               ee::sub(rd32(ram, p4), rd32(ram, p3))));
    return ee::add(rd32(ram, p4 + 4),
                   ee::div(ee::mul(ee::sub(rd32(ram, p5 + 4), rd32(ram, p4 + 4)),
                                   ee::sub(r, rd32(ram, p4))),
                           ee::sub(rd32(ram, p5), rd32(ram, p4))));
}

// fn @ 0x254F48 (state 2): timer += 6; *M |= 0x4040 (always — the store rides the bc1f delay
// slot); f1 = [ai+0x100]: > 16 → state 3, 9 < f1 ≤ 16 → stay, ≤ 9 → state 1.
void ai_state2_254F48(std::span<u8> ram, u32 ai, u32 m_out) {
    wr32(ram, ai + 0x118, rd32(ram, ai + 0x118) + 6);
    wr32(ram, m_out, rd32(ram, m_out) | 0x4040u);
    const u32 f1 = rd32(ram, ai + 0x100);
    if (flt(k16, f1))
        wr32(ram, ai, 3);
    else if (!flt(k9, f1))
        wr32(ram, ai, 1);
}

// fn @ 0x254FA8 (state 3): timer += 6 (always — the store rides the bc1f delay slot);
// f1 > 9: *M |= 0x8020, stay (the second `3.0 < f1` test is always true there); else state 1,
// *M untouched.
void ai_state3_254FA8(std::span<u8> ram, u32 ai, u32 m_out) {
    const u32 f1 = rd32(ram, ai + 0x100);
    wr32(ram, ai + 0x118, rd32(ram, ai + 0x118) + 6);
    if (flt(k9, f1)) {
        if (flt(k3, f1))
            wr32(ram, m_out, rd32(ram, m_out) | 0x8020u);
    } else {
        wr32(ram, ai, 1);
    }
}

// The `mul.s/mul.s/add.s` squared x-z sum (the shape solver 1's first loop and solver 2's loop
// use, as opposed to the mula.s/madd.s sites elsewhere; the two can differ in the last bit).
u32 sumsq_xz_plain(u32 x, u32 z) { return ee::add(ee::mul(x, x), ee::mul(z, z)); }


// fn @ 0x255000(ai, out, p3, p4, p5) → f0: opponent avoidance. `sp` is the port's frame for the
// two position slots (+0/+0x10) and the difference slot (+0x20). The first loop (0x25508C–0x25510C)
// runs the bc1fl at 0x2550F0 as the interpreter does: taken → the delay slot at 0x2550F4 adds 1;
// not taken → the slot is nullified and 0x255100 adds 1 — so both fighters are examined and s4
// keeps the strictly-nearest. Returns the nearest distance.
u32 solver1_255000(std::span<u8> ram, u32 ai, u32 out, u32 p3, u32 p4, u32 p5, u32 sp) {
    wr32(ram, out, 0);
    wr32(ram, out + 4, 0);
    wr32(ram, out + 8, 0);
    wr32(ram, out + 12, kOne); // f0 = 1.0 set at the entry (0x255004), not the caller's f0
    const V4 self = load(ByteSpan(ram), (ai + 0x30) & ~15u);
    u32 best = rd32(ram, 0x357428); // FLT_MAX
    s32 s4 = -1;
    for (u32 s0 = 0; s0 < 2;) {
        const u32 pi = rd32(ram, 0x2A9420 + 4 * s0);
        const V4 pos = load(ByteSpan(ram), (pi + 0xE40) & ~15u);
        store(ram, sp + 0x10 * s0, pos);
        wr32(ram, sp + 0x10 * s0 + 12, kOne); // swc1 f20 (1.0) over the slot's w
        const V4 d = sub3(pos, self);
        store(ram, sp + 0x20, d);
        const u32 dist = ee::sqrt(sumsq_xz_plain(d.v[0], d.v[2])); // c1 0xC0004 = sqrt.s f0,f12
        // bc1fl at 0x2550F0: taken (dist ≥ best) → the delay slot at 0x2550F4 adds 1; not taken →
        // the slot is nullified and 0x255100 adds 1. Both paths advance s0 by exactly one.
        if (flt(dist, best)) {
            best = dist;
            s4 = s32(s0);
        }
        s0 += 1;
    }
    if (!flt(best, rd32(ram, p3)))
        s4 = -1;
    // movz: s0 = (s4 < 0) ? 0 : s4.
    u32 s0 = s4 < 0 ? 0 : u32(s4);
    for (;;) {
        const V4 pos = load(ByteSpan(ram), sp + 0x10 * s0);
        const V4 d = sub3(pos, self);
        store(ram, sp + 0x20, d);
        const u32 dist = sqrt_xz(d.v[0], d.v[2]);
        const u32 ps = rd32(ram, 0x2A9420 + 4 * s0);
        const u32 rad = sqrt_xz(rd32(ram, ps + 0x640), rd32(ram, ps + 0x648));
        u32 r = ee::sub(dist, rad);
        if (flt(r, rd32(ram, p5))) {
            if (flt(r, rd32(ram, p3)))
                r = rd32(ram, p3); // the bc1tl at 0x2551EC: taken runs the delay mov → r = max(r, p3[0])
            const u32 k = interp_radius(ram, p3, p4, p5, r);
            wr32(ram, out, ee::sub(rd32(ram, out), ee::div(ee::mul(k, d.v[0]), r)));
            wr32(ram, out + 8, ee::sub(rd32(ram, out + 8), ee::div(ee::mul(k, d.v[2]), r)));
        }
        s0 += 1; // the plain bltz delay slot — always
        if (s4 >= 0) {
            // The nearest fighter's push is doubled and the loop returns after one iteration.
            wr32(ram, out, ee::add(rd32(ram, out), rd32(ram, out)));
            wr32(ram, out + 8, ee::add(rd32(ram, out + 8), rd32(ram, out + 8)));
            break;
        }
        if (s0 >= 2)
            break;
    }
    return best;
}

// Where all those behind the fight stand, once for all who ask within one round of input_fighters_tick. What the others read of one is its own
// ai + 0x30, so each one's tick moves it for those after it: `moved`.
struct Standing {
    static constexpr u32 kMost = 80;
    u32 n = 0; // 0: not known
    u32 at[kMost];
    float x[kMost], z[kMost];
    u16 side[kMost];
    u32 next = 0; // likely the next to move
    void moved(ByteSpan ram, u32 to) {
        for (u32 left = n; left; left--) {
            const u32 k = next < n ? next : 0;
            next = k + 1;
            if (at[k] == to) // one place may be two's
                x[k] = rdf(ram, to), z[k] = rdf(ram, to + 8), left = shared ? left : 1;
        }
    }
    bool shared = false;
};
T4R_THREAD_LOCAL Standing s_standing;

// fn @ 0x255318(ai, out, p3, p4, p5): other-objects avoidance. `sp` is the port's frame for the
// difference slot (+0).
void solver2_255318(std::span<u8> ram, u32 ai, u32 out, u32 p3, u32 p4, u32 p5, u32 sp) {
    wr32(ram, out, 0);
    wr32(ram, out + 4, 0);
    wr32(ram, out + 8, 0);
    wr32(ram, out + 12, kOne);
    u32 best = rd32(ram, 0x35742C); // FLT_MAX
    s32 found = -1;
    u32 past = ee::kLargest; // a square whose root is certainly not below `best`: the root's last place is off by one at most, this by 64
    const u32 n = rd32(ram, 0x357418);
    if (n != 0) {
        const u32 self = rd32(ram, ai + 0xC0);
        const V4 from = load(ByteSpan(ram), (ai + 0x30) & ~15u);
        u32 s0 = 0, left = 0; // left: the one whose difference the frame would hold, had it been worked out
        // As ee::square_distance, with what stays the same over the forty kept ready: a square above `beyond` is not nearer.
        const float from_x = std::bit_cast<float>(from.v[0]), from_z = std::bit_cast<float>(from.v[2]);
        const u16 side = rd16(ram, self + 0x3E);
        float beyond = 1e30f;
        const Standing& all = s_standing;
        const bool known = all.n == n;
        do {
            if (known) { // the same as below, over those that are not nearer
                while (s0 < n) {
                    if (all.side[s0] != side) {
                        const float x = all.x[s0] - from_x, z = all.z[s0] - from_z, d2 = x * x + z * z;
                        if (!(d2 > beyond && d2 < 1e30f))
                            break;
                        left = all.at[s0];
                    }
                    s0++;
                }
                if (s0 == n)
                    break;
            }
            const u32 other = rd32(ram, 0x2A9420 + 4 * (s0 + 2));
            if (rd16(ram, other + 0x3E) != side) {
                const u32 at = (rd32(ram, other + 0xF10) + 0x1040) & ~15u;
                const float x = rdf(ram, at) - from_x, z = rdf(ram, at + 8) - from_z, d2 = x * x + z * z;
                if (d2 > beyond && d2 < 1e30f) {
                    left = at;
                    s0 = (s0 + 1) & 0xFF;
                    continue;
                }
                const V4 d = sub3(load(ByteSpan(ram), at), from);
                store(ram, sp, d), left = 0;
                const u32 square = sumsq_xz_plain(d.v[0], d.v[2]);
                const u32 dist = square > past ? best : ee::sqrt(square);
                if (flt(dist, best)) {
                    best = dist;
                    past = square >= 0x00800000 && square < 0x7F000000 ? square + 64 : ee::kLargest;
                    beyond = std::max(std::min(std::bit_cast<float>(past), 9e29f) * 1.0001f, 1e-30f);
                    found = s32(s0);
                }
            }
            s0 = (s0 + 1) & 0xFF;
        } while (s0 < n);
        if (left)
            store(ram, sp, sub3(load(ByteSpan(ram), left), from));
    }
    if (found < 0 || !flt(best, rd32(ram, p5)))
        return;
    const u32 k = interp_radius(ram, p3, p4, p5, best);
    const u32 other = rd32(ram, 0x2A9420 + 4 * (u32(found) + 2));
    const V4 pos = load(ByteSpan(ram), (rd32(ram, other + 0xF10) + 0x1040) & ~15u);
    const V4 d = sub3(load(ByteSpan(ram), (ai + 0x30) & ~15u), pos); // reversed: the push goes away
    store(ram, sp, d);
    wr32(ram, out, ee::add(rd32(ram, out), ee::div(ee::mul(k, d.v[0]), best)));
    wr32(ram, out + 8, ee::add(rd32(ram, out + 8), ee::div(ee::mul(k, d.v[2]), best)));
}

// fn @ 0x255570(ai, out, p3, p4, p5): the wall solver. `sp` is the port's frame (0x1D0): the
// query matrix is built at +0 (identity, row 3 patched) and copied to +0x40, which is what the
// unported 0x1952B0 (called through dispatch) fills the object list from.
void solver3_255570(std::span<u8> ram, u32 ai, u32 out, u32 p3, u32 p4, u32 p5, u32 sp) {
    wr32(ram, out, 0);
    wr32(ram, out + 4, 0);
    wr32(ram, out + 8, 0);
    wr32(ram, out + 12, kOne);
    vec::identity_to(ram, sp);
    wr32(ram, sp + 0x108, 0x2C5600); // the wall-node list head
    const V4 a30 = load(ByteSpan(ram), (ai + 0x30) & ~15u);
    store(ram, (sp + 0x30) & ~15u, a30); // the sq of the lq at ai+0x30
    wr32(ram, sp + 0x34, 0);             // row 3 = {ai30.x, 0, ai30.z, 1.0}
    vec::copy_m(ram, sp + 0x40, sp);
    wr32(ram, sp + 0x104, 0);            // best node
    wr32(ram, sp + 0x80, rd32(ram, p5)); // query radius = p5[0]
    wr32(ram, sp + 0xB0, 2);             // the circle query type
    {
        const u32 q[2] = {1, sp + 0x40};
        dispatch(ram, 0x1952B0, q, 2);
    }
    const u32 f21 = rd32(ram, 0x357430); // FLT_MAX; never updated (the store never runs)
    u32 p = 0x2C5600;
    if (rd32(ram, 0x2C5DF8) != p) {
        do {
            const u32 node = rd32(ram, p);
            u32 base = 0;
            const u32 ty = rd32(ram, node + 0x40);
            if (ty == 3)
                base = rd32(ram, node + 0x44) + 0x10;
            else if (ty == 9)
                base = rd32(ram, node + 0x44);
            if (base != 0) {
                const s32 count = s32(rd32(ram, base));
                for (s32 idx = 0; idx < count; idx++) {
                    const u32 e = base + 0x10 + 0x50 * u32(idx);
                    const u32 ey = rd32(ram, e + 0x04);
                    const u32 sel = flt(ee::abs(ee::sub(ey, rd32(ram, e + 0x34))),
                                       ee::abs(ee::sub(ey, rd32(ram, e + 0x14))))
                                      ? 0x30u
                                      : 0x10u;
                    if (flt(ee::abs(ee::sub(ey, rd32(ram, e + 0x24))), k100))
                        continue; // too close to the wall plane
                    const V4 e0 = load(ByteSpan(ram), e & ~15u);
                    const V4 es = load(ByteSpan(ram), (e + sel) & ~15u);
                    const V4 sum = add4(e0, es);
                    const V4 two = {{ee::add(a30.v[0], a30.v[0]), ee::add(a30.v[1], a30.v[1]),
                                     ee::add(a30.v[2], a30.v[2]), a30.v[3]}};
                    const V4 p_ = {{ee::sub(sum.v[0], two.v[0]), ee::sub(sum.v[1], two.v[1]),
                                    ee::sub(sum.v[2], two.v[2]), sum.v[3]}};
                    const V4 d0 = sub4(e0, a30);
                    const V4 d1 = sub4(es, a30);
                    const u32 e40 = rd32(ram, e + 0x40), e48 = rd32(ram, e + 0x48);
                    const u32 f2 = ee::madd(ee::mul(e40, p_.v[0]), e48, p_.v[2]);
                    // The plane test. f2 < 0 runs the block as is; f2 ≥ 0 runs it only for the
                    // last wall node (ai+0x11C), with v un-negated. Both: the angle between the
                    // two edge vectors through acos of the x-z cosine, times the interpolated
                    // keep-radius at v, pushed along the plane normal (e+0x40, e+0x48).
                    if (!flt(f2, 0) && rd32(ram, ai + 0x11C) != node)
                        continue;
                    const u32 num = ee::madd(ee::mul(d0.v[0], d1.v[0]), d0.v[2], d1.v[2]);
                    const u32 f7 = ee::madd(ee::mul(d0.v[0], d0.v[0]), d0.v[2], d0.v[2]);
                    const u32 f6 = ee::madd(ee::mul(d1.v[0], d1.v[0]), d1.v[2], d1.v[2]);
                    const u32 acos_ = sdk::acosf_errno(ram, ee::div(num, ee::sqrt(ee::mul(f7, f6))));
                    const u32 proj = ee::madd(ee::mul(e40, d0.v[0]), e48, d0.v[2]);
                    const u32 v = flt(f2, 0) ? ee::neg(proj) : proj;
                    const u32 f3 = ee::mul(acos_, interp_radius(ram, p3, p4, p5, v));
                    if (flt(f3, f21))
                        wr32(ram, sp + 0x104, node); // always taken for finite f3 (f21 never moves)
                    wr32(ram, out, ee::add(rd32(ram, out), ee::mul(e40, f3)));
                    wr32(ram, out + 8, ee::add(rd32(ram, out + 8), ee::mul(e48, f3)));
                }
            }
            p += 8;
        } while (p != rd32(ram, 0x2C5DF8));
    }
    wr32(ram, ai + 0x11C, rd32(ram, sp + 0x104)); // rides the flow_get_357d5c jal delay slot
    const u32 mode = flow_get_357d5c(ram);
    const u32 table = mode == 2 ? 0x2DA6C0u : mode == 4 ? 0x2DA750u : 0u;
    if (table == 0 || feq(rd32(ram, table), 0))
        return; // empty table
    for (u32 i = 0;; i++) {
        const V4 d = sub3(load(ByteSpan(ram), (table + 0x30 * i + 0x10) & ~15u), a30);
        if (flt(ee::madd(ee::mul(d.v[0], d.v[0]), d.v[2], d.v[2]),
                ee::mul(rd32(ram, table + 0x30 * i), rd32(ram, table + 0x30 * i))))
            store(ram, out & ~15u,
                  add3(load(ByteSpan(ram), out & ~15u),
                       load(ByteSpan(ram), (table + 0x30 * i + 0x20) & ~15u)));
        if (feq(rd32(ram, table + 0x30 * (i + 1)), 0))
            break;
        if (i + 1 >= 100)
            break;
    }
}

} // namespace

bool cpu_ai_asks_walls(ByteSpan ram, u32 ai) {
    if (rd32(ram, ai + 0xB4) + 1 < 3)
        return false;
    const u32 f = rd32(ram, ai + 0xC0), rec = rd32(ram, f + 0xF0C);
    const V4 to = vec::vec_mat(vec::load_m(ram, (f + 0xDD0) & ~15u), load(ram, (rd32(ram, rec + 0x20) & ~15u) + 0x30));
    const V4 d = sub3(load(ram, (ai + 0xA0) & ~15u), to);
    return flt(k100, ee::madd(ee::mul(d.v[0], d.v[0]), d.v[2], d.v[2]));
}

void crowd_stands(ByteSpan ram, bool still) {
    Standing& all = s_standing;
    const u32 n = rd32(ram, 0x357418);
    all.next = 0, all.shared = false;
    all.n = still && n <= Standing::kMost ? n : 0;
    for (u32 k = 0; k < all.n; k++) {
        const u32 other = rd32(ram, 0x2A9420 + 4 * (k + 2));
        if (other > ram.size() - 0xF20 || rd32(ram, other + 0xF10) > ram.size() - 0x1100)
            return void(all.n = 0);
        all.side[k] = rd16(ram, other + 0x3E);
        all.at[k] = (rd32(ram, other + 0xF10) + 0x1040) & ~15u;
        for (u32 j = 0; j < k; j++)
            all.shared |= all.at[j] == all.at[k];
        all.x[k] = rdf(ram, all.at[k]), all.z[k] = rdf(ram, all.at[k] + 8);
    }
}

u32 cpu_ai_tick(std::span<u8> ram, u32 ai, u32 m_out, u32 e_out, u32 frame) {
    // 1. Counters and the cleared outputs.
    wr32(ram, ai + 0xB4, rd32(ram, ai + 0xB4) + 1);
    wr32(ram, ai + 0xB8, rd32(ram, ai + 0xB8) + 1);
    wr32(ram, m_out, 0);
    wr32(ram, e_out, 0);
    const u32 f = rd32(ram, ai + 0xC0);
    const u32 rec = rd32(ram, f + 0xF0C);

    // 2. The no-camera-cutscene flag: a0 = 0 only when rec+0x10 ≠ 0 && rec+0xC ≠ 0 && rec+0 == 0
    //    (any other combination lands on the `addiu a0, 1` at 0x254090 or its beql delays);
    //    stored to ai+0x112 always (the beqz delay slot).
    u32 flag = 1;
    if (rd32(ram, rec + 0x10) != 0)
        flag = rd32(ram, rec + 0xC) == 0 || rd32(ram, rec + 0x0) != 0 ? 1u : 0u;
    wr16(ram, ai + 0x112, u16(flag));

    // 3. Position seed: the fighter position on the first two ticks, else row 3 of the
    //    camera-cut matrix product [rec+0x20] × [f+0xDD0].
    if (rd32(ram, ai + 0xB4) < 2) {
        for (u32 i = 0; i < 3; i++) {
            const u32 x = rd32(ram, f + 4 * i);
            wr32(ram, ai + 0xD0 + 4 * i, x);
            wr32(ram, ai + 0x30 + 4 * i, x);
        }
        wr32(ram, ai + 0xDC, kOne);
        wr32(ram, ai + 0x3C, kOne); // the jal delay slot runs before the callee
        wr32(ram, ai + 0xB0, stage_floor_height(ram, ai + 0x30));
        wr32(ram, ai + 0x118, 0);
    } else {
        const vec::Mat m1 = vec::load_m(ByteSpan(ram), (f + 0xDD0) & ~15u);
        store(ram, (ai + 0x30) & ~15u, vec::vec_mat(m1, load(ByteSpan(ram), (rd32(ram, rec + 0x20) & ~15u) + 0x30)));
        wr32(ram, ai + 0x3C, kOne);
    }
    s_standing.moved(ram, (ai + 0x30) & ~15u);
    // Both paths: +0xE0 = +0x30 − +0xD0; +0x108 = √(E.x² + E.z²);
    // +0x10C = √(((+0xD0 + +0xF0) − +0x30).x² + (…).z²).
    const V4 a30 = load(ByteSpan(ram), (ai + 0x30) & ~15u);
    const V4 d0 = load(ByteSpan(ram), (ai + 0xD0) & ~15u);
    const V4 e0 = sub3(a30, d0);
    store(ram, (ai + 0xE0) & ~15u, e0);
    wr32(ram, ai + 0x108, sqrt_xz(e0.v[0], e0.v[2]));
    const V4 t = sub4(add4(d0, load(ByteSpan(ram), (ai + 0xF0) & ~15u)), a30);
    wr32(ram, ai + 0x10C, sqrt_xz(t.v[0], t.v[2]));

    // 4. Facing, the screen-space projection (0x2215C0, ported) and its clamps; ai+0x90 = {0,0,0,1}.
    wr16(ram, ai + 0x110, rd16(ram, f + 0xE));
    // The original stages {f.x, f.y, f.z, 1.0} at sp+0 and sp+0x20 (the sd pair at 0x254258);
    // the gate in §6 later reads sp+4 back as a pointer, so the port mirrors both slots.
    for (u32 k = 0; k < 3; k++) {
        wr32(ram, frame + 0x00 + 4 * k, rd32(ram, f + 4 * k));
        wr32(ram, frame + 0x20 + 4 * k, rd32(ram, f + 4 * k));
    }
    wr32(ram, frame + 0x0C, kOne);
    wr32(ram, frame + 0x2C, kOne);
    {
        const u32 args[2] = {frame + 0x20, ai + 0x10};
        if (dispatch_unwatched()) // the same, on any thread
            flow_project_2215c0(ram, args[0], args[1], frame - 0x50);
        else
            dispatch(ram, 0x2215C0, args, 2);
    }
    if (s32(rd32(ram, ai + 0x10)) < 0)
        wr32(ram, ai + 0x10, 0);
    if (s32(rd32(ram, ai + 0x14)) < 0)
        wr32(ram, ai + 0x14, 0);
    if (!(s32(rd32(ram, ai + 0x10)) < 0x278))
        wr32(ram, ai + 0x10, 0x26E);
    if (!(s32(rd32(ram, ai + 0x14)) < 0x1AF))
        wr32(ram, ai + 0x14, 0x19C);
    wr32(ram, ai + 0x90, 0);
    wr32(ram, ai + 0x94, 0);
    wr32(ram, ai + 0x98, 0);
    wr32(ram, ai + 0x9C, kOne);

    // 5. f20: the demo-gated camera-mode base distance minus the state timer, floored at 0.
    u32 f20 = 0; // the first demo_bit jal delay slot loads [ai+0x94] = 0
    if (demo_bit(ram, 0x40, 0) && demo_bit(ram, 0x40, 1)) {
        const u32 mode = flow_get_357d5c(ram);
        f20 = mode == 0 ? k2500 : mode == 2 ? k900 : mode == 4 ? k900 : mode == 5 ? k2500 : 0u;
        const u32 diff = ee::sub(f20, ee::from_int(s32(rd32(ram, ai + 0x118))));
        f20 = flt(diff, 0) ? 0u : diff;
    }

    // 6. The solver parameter triple on the frame. The gate (0x25439C–0x2543D0) checks P0's +0x261
    //    and +0x14C; when both are 0 the bnel at 0x2543B0 nullifies its delay slot (a0 = sp), so a0
    //    stays 0x2A9420 and the same two checks run on P1 = [0x2A9424] instead. All four zero →
    //    path A (distances 2000/2500); anything else → path B (3500/5000). Both paths mem_set all
    //    three blocks (path A's first mem_set at 0x254424 takes a0 = sp from the bnez delay).
    //    Each [0] store rides the next jal's delay slot (spec §flow 6).
    const u32 p0 = rd32(ram, 0x2A9420);
    bool path_a = false;
    if (rd8(ram, p0 + 0x261) == 0 && s16(rd16(ram, p0 + 0x14C)) == 0) {
        const u32 p1 = rd32(ram, 0x2A9424); // the nullified bnel delay leaves a0 = 0x2A9420
        path_a = rd8(ram, p1 + 0x261) == 0 && s16(rd16(ram, p1 + 0x14C)) == 0;
    }
    const u32 d3 = path_a ? k2000 : k3500, d4 = path_a ? k2500 : k5000;
    mem_set(ram, frame + 0x00, 0, 0x10);
    mem_set(ram, frame + 0x10, 0, 0x10);
    mem_set(ram, frame + 0x20, 0, 0x10);
    wr32(ram, frame + 0x00, ee::add(f20, d3));
    wr32(ram, frame + 0x04, k6);
    wr32(ram, frame + 0x10, ee::add(f20, d4));
    wr32(ram, frame + 0x14, kOne);
    const u32 p5_0 = ee::add(f20, k8000);
    wr32(ram, frame + 0x20, p5_0);

    // 7. Solver 1: opponent avoidance. +0x100 is the mula.s/madd.s sum of squares of the push —
    //    no sqrt (the state writers compare it against 16.0 and 9.0, i.e. 4² and 3²).
    const u32 best1 =
        solver1_255000(ram, ai, ai + 0x40, frame + 0x00, frame + 0x10, frame + 0x20, frame + 0x120);
    wr32(ram, ai + 0x104, best1);
    store(ram, (ai + 0x90) & ~15u,
          add4(load(ByteSpan(ram), (ai + 0x90) & ~15u), load(ByteSpan(ram), (ai + 0x40) & ~15u)));
    wr32(ram, ai + 0x100, ee::madd(ee::mul(rd32(ram, ai + 0x40), rd32(ram, ai + 0x40)),
                                   rd32(ram, ai + 0x48), rd32(ram, ai + 0x48)));
    wr16(ram, ai + 0x114, flt(rd32(ram, ai + 0x104), k2000) ? 1u : 0u);

    // 8. Solver 2: other-objects avoidance, with the static {600,4.2} {700,2.4} {8000,0} blocks.
    for (u32 i = 0; i < 4; i++) {
        wr32(ram, frame + 0x00 + 4 * i, rd32(ram, 0x32A280 + 4 * i));
        wr32(ram, frame + 0x10 + 4 * i, rd32(ram, 0x32A290 + 4 * i));
        wr32(ram, frame + 0x20 + 4 * i, rd32(ram, 0x32A2A0 + 4 * i));
    }
    solver2_255318(ram, ai, ai + 0x50, frame + 0x00, frame + 0x10, frame + 0x20, frame + 0x200);
    store(ram, (ai + 0x90) & ~15u,
          add4(load(ByteSpan(ram), (ai + 0x90) & ~15u), load(ByteSpan(ram), (ai + 0x50) & ~15u)));

    // 9. Solver 3 (wall avoidance) when the fighter left its target, then the rotation block and
    //    the dot test. counter < 3 copies +0x30 to +0xA0 (the sq in the b delay at 0x254590) and
    //    jumps straight to the state select, skipping all of it.
    if (rd32(ram, ai + 0xB4) >= 3) {
        const V4 d = sub3(load(ByteSpan(ram), (ai + 0xA0) & ~15u),
                          load(ByteSpan(ram), (ai + 0x30) & ~15u));
        if (flt(k100, ee::madd(ee::mul(d.v[0], d.v[0]), d.v[2], d.v[2]))) {
            for (u32 i = 0; i < 4; i++) {
                wr32(ram, frame + 0x10 + 4 * i, rd32(ram, 0x32A2B0 + 4 * i));
                wr32(ram, frame + 0x20 + 4 * i, rd32(ram, 0x32A2C0 + 4 * i));
                wr32(ram, frame + 0x30 + 4 * i, rd32(ram, 0x32A2A0 + 4 * i));
            }
            solver3_255570(ram, ai, ai + 0x60, frame + 0x10, frame + 0x20, frame + 0x30,
                           frame + 0x300);
            store(ram, (ai + 0xA0) & ~15u,
                  load(ByteSpan(ram), (ai + 0x30) & ~15u)); // rides the first cosf jal delay
            // The rotation block: eight interleaved sinf/cosf calls of ±π/4 (spec §flow 9).
            const u32 x = rd32(ram, ai + 0x60), z = rd32(ram, ai + 0x68);
            const u32 cp = sdk::cosf(kPiOver4), sp_ = sdk::sinf(kPiOver4);
            const u32 cn = sdk::cosf(kMinusPiOver4), sn = sdk::sinf(kMinusPiOver4);
            wr32(ram, ai + 0x70, ee::sub(ee::mul(x, cp), ee::mul(z, sp_)));
            wr32(ram, ai + 0x78, ee::add(ee::mul(x, sp_), ee::mul(z, cp)));
            wr32(ram, ai + 0x80, ee::sub(ee::mul(x, cn), ee::mul(z, sn)));
            wr32(ram, ai + 0x88, ee::add(ee::mul(x, sn), ee::mul(z, cn)));
        }
        // The dot test runs on both branches. n = ai+0x60.xyz (y and z through s0 = ai+0x60).
        const u32 ang = angle_rad(rd16(ram, f + 0xE));
        const u32 sa = sdk::sinf(ang), ca = sdk::cosf(ang);
        const V4 n = load(ByteSpan(ram), (ai + 0x60) & ~15u);
        const u32 k = ee::rsqrt(kOne, ee::madd(ee::madd(ee::mul(n.v[0], n.v[0]), n.v[1], n.v[1]),
                                                n.v[2], n.v[2]));
        const u32 dot = ee::madd(ee::mul(sa, ee::mul(n.v[0], k)), ca, ee::mul(n.v[2], k));
        if (flt(dot, k0p96)) {
            const u32 lhs = ee::madd(ee::mul(sa, rd32(ram, ai + 0x70)), ca, rd32(ram, ai + 0x78));
            const u32 rhs = ee::madd(ee::mul(sa, rd32(ram, ai + 0x80)), ca, rd32(ram, ai + 0x88));
            wr32(ram, ai + 0xBC, flt(lhs, rhs) ? 1u : 0u);
        }
        const u32 src = rd32(ram, ai + 0xBC) == 0 ? ai + 0x80 : ai + 0x70;
        store(ram, (ai + 0x90) & ~15u,
              add3(load(ByteSpan(ram), (ai + 0x90) & ~15u),
                   load(ByteSpan(ram), src & ~15u)));
    } else {
        store(ram, (ai + 0xA0) & ~15u,
              load(ByteSpan(ram), (ai + 0x30) & ~15u)); // the sq at 0x254590 (b delay slot)
    }

    // 10. State select: the cutscene flag forces 2/0 from the solver-1 distance; then counter < 3
    //     forces state 0 on BOTH paths (the beqz at 0x254864 lands on the bnel at 0x254888, it
    //     does not skip it; flag ≠ 0 && counter < 3 ends at state 0).
    if (s16(rd16(ram, ai + 0x112)) != 0)
        wr32(ram, ai, s16(rd16(ram, ai + 0x114)) != 0 ? 2u : 0u);
    if (rd32(ram, ai + 0xB4) < 3)
        wr32(ram, ai, 0);
    const u32 s6 = rd32(ram, ai);

    // 11. State dispatch (0x254F30 / 0x254EB0 are ported already; 0x254F48 / 0x254FA8 are the
    //     helpers above).
    switch (s32(s6)) {
    case 0: or_f0_and_set_one(ram, ai, m_out); break;
    case 1: ai_speed_state(ram, ai, m_out); break;
    case 2: ai_state2_254F48(ram, ai, m_out); break;
    case 3: ai_state3_254FA8(ram, ai, m_out); break;
    default: break;
    }

    // 12. The turn decision, two big branches on [ai+0x108] == 0.
    if (feq(rd32(ram, ai + 0x108), 0)) {
        // [sp] briefly holds (P0 + P1) · 0.5, but 0x254994 overwrites it with [P0] − [fp]
        // (fp = ai + 0x30): the midpoint is dead code. f21 = d.x, f22 = d.z.
        const V4 d = sub4(load(ByteSpan(ram), rd32(ram, 0x2A9420) & ~15u), a30);
        const u32 f21 = d.v[0], f22 = d.v[2];
        const u32 f23 = ee::mul(f21, f21), f24 = ee::mul(f22, f22);
        const s32 s4 = s16(rd16(ram, f + 0xE));
        const u32 dist = ee::sqrt(ee::add(f24, f23));
        u32 v0 = u32(s4);
        if (!feq(dist, 0)) {
            const u32 a = angle_rad(u32(s4) & 0xFFFF);
            const u32 g = ee::sub(ee::mul(f22, sdk::sinf(a)), ee::mul(f21, sdk::cosf(a)));
            v0 = flt(0, g) ? u32(s4 - 0x200) : u32(s4 + 0x200);
        }
        const s32 s2 = trunc16(v0); // rides the NaN bc1t delay slot — always
        if (!feq(dist, 0)) {
            const u32 a = angle_rad(u32(s2) & 0xFFFF);
            const u32 g = ee::sub(ee::mul(f22, sdk::sinf(a)), ee::mul(f21, sdk::cosf(a)));
            v0 = flt(0, g) ? u32(s2 - 0x200) : u32(s2 + 0x200);
        }
        if (trunc16(v0) != s4) {
            wr16(ram, ai + 0x110, u16(s2));
        } else {
            wr16(ram, ai + 0x110,
                  u16(ee::to_int(ee::mul(sdk::atan2f(f21, f22), k32768OverPi))));
        }
    } else {
        const V4 push = load(ByteSpan(ram), ai + 0x90);
        const V4 w = load(ByteSpan(ram), ai + 0x60);
        const u32 q = ee::add(
            ee::mul(ee::add(ee::mul(push.v[0], push.v[0]), ee::mul(push.v[2], push.v[2])), k0p7),
            ee::mul(ee::add(ee::mul(w.v[0], w.v[0]), ee::mul(w.v[2], w.v[2])), k0p3));
        const u32 f22 = ee::add(rd32(ram, ai + 0x10C), k100); // rides the sqrt bc1t delay slot
        const s32 s2 = trunc16(u32(ee::to_int(ee::mul(f22, ee::sqrt(q)))));
        const s32 s5 = s16(rd16(ram, f + 0xE));
        const u32 f20 = ee::neg(push.v[0]), f21 = ee::neg(push.v[2]);
        const u32 r = ee::sqrt(ee::add(ee::mul(f21, f21), ee::mul(f20, f20)));
        s32 step = s2;
        if (!(step < 0x801))
            step = 0x800; // the movz clamp: s2 ≥ 0x801 → s2 = 0x800 (a maximum)
        u32 v0 = u32(s5);
        if (!feq(r, 0)) {
            const u32 a = angle_rad(u32(s5) & 0xFFFF);
            const u32 g = ee::sub(ee::mul(f21, sdk::sinf(a)), ee::mul(f20, sdk::cosf(a)));
            v0 = flt(0, g) ? u32(s5 - step) : u32(s5 + step); // 0x254CF0/CF4: 0 < g → −step
        }
        const s32 s3 = trunc16(v0); // rides the NaN bc1t delay slot — always
        if (!feq(r, 0)) {
            const u32 a = angle_rad(u32(s3) & 0xFFFF);
            const u32 g = ee::sub(ee::mul(f21, sdk::sinf(a)), ee::mul(f20, sdk::cosf(a)));
            v0 = flt(0, g) ? u32(s3 - step) : u32(s3 + step);
        }
        if (trunc16(v0) != s5) {
            wr16(ram, ai + 0x110, u16(s3));
        } else {
            wr16(ram, ai + 0x110,
                  u16(ee::to_int(ee::mul(sdk::atan2f(f20, f21), k32768OverPi))));
        }
    }

    // 13. Tail: the counter reset on a state change, the edge word, the position copy, the timer
    //     floor. The return is [ai+0x118] as loaded before the zeroing.
    if (s6 != rd32(ram, ai))
        wr32(ram, ai + 0xB8, 0);
    const u32 m = rd32(ram, m_out);
    wr32(ram, e_out, (m ^ rd32(ram, f + 0x6D4)) & m);
    wr32(ram, f + 0x6D4, m);
    store(ram, (ai + 0xD0) & ~15u,
          load(ByteSpan(ram), (ai + 0x30) & ~15u)); // rides the bgez delay slot — always
    const u32 ret = rd32(ram, ai + 0x118);
    if (s32(ret) < 0)
        wr32(ram, ai + 0x118, 0);
    return ret;
}

} // namespace t4r::fight
