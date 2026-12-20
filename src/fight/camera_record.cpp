// The camera view record build (the original's 0x180498): record A at 0x2C66A0 gets the input
// quads, the focal-matrix products, the view record and the demo fighter entry; the non-demo
// path also fills the two-entry record B at 0x2C6890. Facts in docs/specs/camera_record.md.

#include "fight/camera_record.h"

#include "base/ee_float.h"
#include "fight/demo.h"
#include "fight/frame.h"
#include "fight/input.h"
#include "fight/vec4.h"
#include "sdk/vu0.h"

namespace t4r::fight {
namespace {

constexpr u32 kA = 0x2C66A0;      // record A
constexpr u32 kB = 0x2C6890;      // record B (A + 0x1F0)
constexpr u32 kFighters = 0x2A9420; // fighter table, one pointer per port
constexpr u32 kFlowWord = 0x357988;
constexpr u32 kOne = 0x3F800000u;

void copy_quad(std::span<u8> ram, u32 dst, u32 src) { // lq/sq ignore the low 4 address bits
    for (u32 k = 0; k < 4; k++)
        wr32(ram, (dst & ~15u) + 4 * k, rd32(ram, (src & ~15u) + 4 * k));
}

// The demo fighter entry at `dst` (0x180610..0x180648 / 0x1807CC..0x180800): the two quads and
// the two words of the fighter's animation block. The original re-reads [g+0xF08] before each.
void fighter_entry(std::span<u8> ram, u32 dst, u32 g) {
    copy_quad(ram, dst, rd32(ram, rd32(ram, g + 0xF08) + 0x18C) + 0x7C0);
    copy_quad(ram, dst + 0x10, rd32(ram, g + 0xF08) + 0x160);
    wr32(ram, dst + 0x20, rd32(ram, g + 0xDA8));
    wr32(ram, dst + 0x24, rd32(ram, g + 0xDAC));
}

} // namespace

u32 camera_view_record_build(std::span<u8> ram, u32 a0, u32 sp) {
    // §1 head: the input quads, then each of them times the focal matrix (the VU0 macro at
    // 0x1804F8, the 0x1D5750 order); the input and matrix quads are all read before any store.
    for (u32 j = 0; j < 4; j++)
        copy_quad(ram, kA + 0x10 * j, a0 + 0x10 * j);
    const vec::Mat m = vec::load_m(ByteSpan(ram), camera_slot_focal_ptr(0) & ~15u);
    vec::V4 in[4];
    for (u32 j = 0; j < 4; j++)
        in[j] = vec::load(ByteSpan(ram), (a0 + 0x10 * j) & ~15u);
    for (u32 j = 0; j < 4; j++)
        vec::store(ram, (kA + 0x40 + 0x10 * j) & ~15u, vec::vec_mat(m, in[j]));
    camera_slot_10_copy(ram, kA + 0x80, 0);
    view_record_build(ram, kA + 0x90);
    vec::transpose_to(ram, kA + 0x110, kA + 0x90);
    u32 s2 = 0, s3 = 0; // entries written / ports that passed the demo bit
    wr32(ram, kA + 0xDC, rd32(ram, 0x35741C));
    wr32(ram, kA + 0xEC, rd32(ram, 0x357420)); // the jal delay slot
    const u32 focal = camera_result_float(ram, 1);
    wr32(ram, kA + 0x1D0, focal);
    wr32(ram, kFlowWord, 0);
    const u32 neg_max = rd32(ram, 0x3569C8);
    const bool demo = demo_active(ram);
    wr32(ram, kA + 0x1D4, neg_max); // the demo_active delay slot

    if (demo && demo_replay_gate(ram) == 0) {
        // §2 demo path: one entry for the pad fighter at A + 0x1F0, then the McInvM44-style
        // shuffle of the slot matrix and the projection of the entry's position quad.
        const u32 f = demo_pad_fighters(ram);
        const s32 port = s16(rd16(ByteSpan(ram), f + 0x3C));
        if (demo_bit(ram, 0x40, port)) {
            s2 = 1;
            const u32 g = rd32(ram, kFighters + 4 * u32(port));
            fighter_entry(ram, kA + 0x1F0, g);
            wr32(ram, kA + 0x1D4, rd32(ram, rd32(ram, g + 0xF08) + 0x168));
            // The shuffle (0x180654..0x1806B8). vf0 is 0: no EE code in the program ever
            // writes it (the qmfc2 at 0x18066C is its only read), so the pext/pcpy lanes that
            // take vf0 words are 0. The result is the transpose of the slot matrix's first
            // three columns, and a fourth row of the negated dot products of rows m0..m2 with
            // m3.xyz (each lane a vadda 0 then three vmsub: product rounded first, then the
            // subtract). PCPYLD d, S, T = (T.w0, T.w1, S.w0, S.w1); PCPYUD d, S, T =
            // (S.w2, S.w3, T.w2, T.w3) (ee_mmi.cpp).
            const u32 p = camera_slot_ptr(0);
            const vec::V4 m0 = vec::load(ByteSpan(ram), p), m1 = vec::load(ByteSpan(ram), p + 0x10),
                      m2 = vec::load(ByteSpan(ram), p + 0x20), m3 = vec::load(ByteSpan(ram), p + 0x30);
            vec::store(ram, sp + 0x00, vec::V4{{m0.v[0], m1.v[0], m2.v[0], 0}});
            vec::store(ram, sp + 0x10, vec::V4{{m0.v[1], m1.v[1], m2.v[1], 0}});
            vec::store(ram, sp + 0x20, vec::V4{{m0.v[2], m1.v[2], m2.v[2], 0}});
            const u32 c0 = ee::msub(ee::msub(ee::msub(0u, m0.v[0], m3.v[0]), m0.v[1], m3.v[1]),
                                    m0.v[2], m3.v[2]);
            const u32 c1 = ee::msub(ee::msub(ee::msub(0u, m1.v[0], m3.v[0]), m1.v[1], m3.v[1]),
                                    m1.v[2], m3.v[2]);
            const u32 c2 = ee::msub(ee::msub(ee::msub(0u, m2.v[0], m3.v[0]), m2.v[1], m3.v[1]),
                                    m2.v[2], m3.v[2]);
            vec::store(ram, sp + 0x30, vec::V4{{c0, c1, c2, m3.v[3]}});
            // The entry's position quad, moved to s0 + 0x10, the focal float shifted by +-750,
            // projected by the focal matrix and divided by w; the projected x and z go back to
            // s0 + 0x20/0x24 as cvt.w.s bits, and the quad is finally turned by the shuffle.
            const u32 g2 = rd32(ram, kFighters + 4 * u32(port)); // re-read at 0x1806E4
            const u32 s0 = 0x30 * s2 + kA + 0x1F0;
            copy_quad(ram, s0 + 0x10, 0x30 * s2 + kA + 0x1D0);
            wr32(ram, s0 + 0x24, rd32(ram, 0x30 * s2 + kA + 0x1E4)); // the beqz delay slot
            const u32 w2 = rd32(ram, g2 + 0xF08);
            const u32 f1 = rd32(ByteSpan(ram), w2 + 0x174) == 0 ? rd32(ram, 0x355438)
                                                                : rd32(ram, 0x35543C);
            wr32(ram, s0 + 0x10, ee::add(rd32(ram, s0 + 0x10), f1)); // before the callee reads it
            vec::vec_mat_to(ram, sp + 0x40, camera_slot_focal_ptr(0), s0 + 0x10);
            sdk::quad_scale(ram, sp + 0x40, sp + 0x40, ee::div(kOne, rd32(ram, sp + 0x4C)));
            wr32(ram, s0 + 0x20, u32(ee::to_int(rd32(ram, sp + 0x40))));
            wr32(ram, s0 + 0x24, u32(ee::to_int(rd32(ram, sp + 0x48))));
            vec::vec_mat_to(ram, s0, sp, s0 + 0x10);
            s2 = 2;
        }
    } else {
        // §3 non-demo path: one 0x30-byte entry per demo-bit port in record B, and the max of
        // the fighters' +0x168 floats into A + 0x1D4. A port that fails the demo bit sets the
        // flow word (the store at 0x18082C, which the passing path branches past); the passing
        // path leaves it alone.
        for (u32 port = 0; port < 2; port++) {
            if (!demo_bit(ram, 0x40, s32(port))) {
                wr32(ram, kFlowWord, 1);
                continue;
            }
            const u32 g = rd32(ram, kFighters + 4 * port);
            fighter_entry(ram, 0x30 * s2 + kB, g);
            const u32 a = rd32(ByteSpan(ram), rd32(ram, g + 0xF08) + 0x168);
            const u32 b = rd32(ByteSpan(ram), kA + 0x1D4);
            wr32(ram, kA + 0x1D4, ee::compare(a, b) < 0 ? b : a); // c.lt.s + mov: the max
            s2++;
            s3++;
        }
        // The clear sits in the bgtzl s3 delay slot at 0x180854: it runs only when the branch
        // is taken (s3 > 0); with s3 == 0 the likely branch nullifies it and the flow word stays.
        if (flow_test_3579e4(ram, 0x10) != 0 && s3 > 0)
            wr32(ram, kFlowWord, 0);
    }

    // §4 tail, with s0 = A on every path.
    const u32 inv = ee::div(kOne, rd32(ram, kA + 0x1D4)); // div.s, not a multiply
    wr32(ram, kA + 0x250, 0x30 * s2 + kA + 0x1F0);
    wr32(ram, kA + 0x1D8, inv);
    wr32(ram, kA + 0x1E0, flow_get_1cc9900(ram) > 0 ? 1u : 0u);
    if (pad_active_p2(ram) == 0) {
        wr32(ram, kA + 0x1E4, 0);
        return 0x2E0000;
    }
    wr32(ram, kA + 0x1E4, rd32(ram, rd32(ram, 0x2DFBBC) + 0x1C));
    return 0x2E0000;
}

} // namespace t4r::fight
