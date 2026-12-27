#include "fight/hurtbox.h"

#include "base/ee_float.h"
#include "fight/bones.h"

namespace t4r::fight {
namespace {

struct Mat {
    u32 m[16];
};

// The original's fn_001D59D8: the identity matrix (sqc2 stores vf0 = (0,0,0,1)).
void vu0_identity(Mat& a) {
    for (u32& x : a.m)
        x = 0;
    a.m[0] = a.m[5] = a.m[10] = a.m[15] = 0x3F800000;
}

// The original's fn_001D5958: copy src, add the four floats at ram+vec's xyz to the translation
// row's xyz (w copied). The VU0 add takes (vec, row) and the shared float model is operand-order
// sensitive, so the order is kept.
void vu0_copy_add(ByteSpan ram, Mat& dst, const Mat& src, u32 vec) {
    dst = src;
    for (u32 i = 0; i < 3; i++)
        dst.m[12 + i] = ee::add(rd32(ram, vec + 4 * i), src.m[12 + i]);
}

// The original's fn_001D57C0: out = m2 * m1 (row-major 4x4, VU0 arithmetic: one mul then three
// madds per output lane, each with the m1 element as the first operand — the VU0 accumulator is
// modelled by the shared float model, whose multiply is operand-order sensitive).
void vu0_mat_mul(Mat& out, const Mat& m1, const Mat& m2) {
    Mat t;
    for (int r = 0; r < 4; r++)
        for (int i = 0; i < 4; i++) {
            u32 acc = ee::mul(m1.m[0 * 4 + i], m2.m[r * 4 + 0]);
            acc = ee::madd(acc, m1.m[1 * 4 + i], m2.m[r * 4 + 1]);
            acc = ee::madd(acc, m1.m[2 * 4 + i], m2.m[r * 4 + 2]);
            acc = ee::madd(acc, m1.m[3 * 4 + i], m2.m[r * 4 + 3]);
            t.m[r * 4 + i] = acc;
        }
    out = t;
}

// The 14 hurtbox sphere centres at fighter+0x39c (stride 0x14), y nudged on spheres 8 and 11.
template <class F>
void sphere_centres(std::span<u8> ram, u32 fighter, F bone_src) {
    for (u32 j = 0; j < 14; j++) {
        u32 src = bone_src(rd32(ram, 0x2AFD08 + 4 * j));
        u32 y = u32(ee::to_int(rd32(ram, src + 0x04)));
        if (j == 8)
            y += 0x78;
        if (j == 0xB)
            y += 0x3C;
        wr32(ram, fighter + 0x39C + 0x14 * j + 0x00, u32(ee::to_int(rd32(ram, src + 0x00))));
        wr32(ram, fighter + 0x39C + 0x14 * j + 0x04, y);
        wr32(ram, fighter + 0x39C + 0x14 * j + 0x08, u32(ee::to_int(rd32(ram, src + 0x08))));
    }
}

// The eight radius-source points at fighter+0x4b4 (stride 0x10), raw float bits.
template <class F>
void radius_sources(std::span<u8> ram, u32 fighter, F bone_src) {
    for (u32 j = 0; j < 8; j++) {
        u32 src = bone_src(rd32(ram, 0x2AFC90 + 4 * j));
        wr32(ram, fighter + 0x4B4 + 0x10 * j + 0x00, rd32(ram, src + 0x00));
        wr32(ram, fighter + 0x4B4 + 0x10 * j + 0x04, rd32(ram, src + 0x04));
        wr32(ram, fighter + 0x4B4 + 0x10 * j + 0x08, rd32(ram, src + 0x08));
    }
}

} // namespace

void hurtbox_build(std::span<u8> ram, u32 fighter) {
    u32 mode = rd32(ram, fighter + 0x4C);
    u32 list = rd32(ram, fighter + 0xC0) + 0x2C;
    u32 count = rd8(ram, fighter + 0x17D);
    if (mode == 0) {
        u32 skel = rd32(ram, rd32(ram, fighter + 0xF08) + 0x18C);
        if (rd16(ram, fighter + 0x40) == 4) {
            // The two special bones (+0x610, +0x620): a constant translation through the
            // skeleton's +0x700 matrix, by VU0 matrix multiply.
            Mat m;
            for (int i = 0; i < 16; i++)
                m.m[i] = rd32(ram, skel + 0x700 + 4 * i);
            Mat a, b;
            vu0_identity(a);
            vu0_identity(b);
            vu0_copy_add(ram, a, a, 0x30B1F0);
            vu0_copy_add(ram, b, b, 0x30B200);
            vu0_mat_mul(a, m, a);
            vu0_mat_mul(b, m, b);
            for (int i = 0; i < 4; i++) {
                wr32(ram, fighter + 0x610 + 4 * i, a.m[12 + i]);
                wr32(ram, fighter + 0x620 + 4 * i, b.m[12 + i]);
            }
        }
        // Box points: byte 0 of the list entry gives B (+0xc), byte 1 (if nonzero) gives A.
        u32 bone = skel + 0x70; // ids >= 0x6f other than 0x70/0x71 keep the previous bone
        for (u32 i = 0; i < count; i++) {
            u32 out = fighter + i * 0x18 + 0x33C;
            for (int half = 0; half < 2; half++) {
                u32 id = rd8(ram, list + 2 * i + half);
                if (half == 1 && id == 0)
                    break; // no second point
                if (id < 0x6F)
                    bone = id * 0x90 + skel + 0x70;
                else if (id == 0x70)
                    bone = fighter + 0x610;
                else if (id == 0x71)
                    bone = fighter + 0x620;
                u32 px = rd32(ram, bone + 0x00);
                u32 py = rd32(ram, bone + 0x04);
                u32 pz = rd32(ram, bone + 0x08);
                bone_adjust(ram, fighter, id, px, pz);
                u32 dst = out + (half ? 0x00 : 0x0C);
                wr32(ram, dst + 0x00, u32(ee::to_int(px)));
                wr32(ram, dst + 0x04, u32(ee::to_int(py)));
                wr32(ram, dst + 0x08, u32(ee::to_int(pz)));
            }
            count = rd8(ram, fighter + 0x17D);
        }
        sphere_centres(ram, fighter, [&](u32 id) { return id * 0x90 + skel + 0x70; });
        radius_sources(ram, fighter, [&](u32 id) { return id * 0x90 + skel + 0x70; });
    } else if (mode == 6) {
        u32 nodes = rd32(ram, rd32(ram, fighter + 0xF0C) + 0x24);
        u32 src = fighter + 0xE00; // ids >= 0x6f reuse the previous source
        for (u32 i = 0; i < count; i++) {
            u32 out = fighter + i * 0x18 + 0x33C;
            for (int half = 0; half < 2; half++) {
                u32 id = rd8(ram, list + 2 * i + half);
                if (half == 1 && id == 0)
                    break;
                if (id < 0x6F)
                    src = nodes + (node_index(ram, id) << 6) + 0x30;
                u32 dst = out + (half ? 0x00 : 0x0C);
                wr32(ram, dst + 0x00, u32(ee::to_int(rd32(ram, src + 0x00))));
                wr32(ram, dst + 0x04, u32(ee::to_int(rd32(ram, src + 0x04))));
                wr32(ram, dst + 0x08, u32(ee::to_int(rd32(ram, src + 0x08))));
            }
            count = rd8(ram, fighter + 0x17D);
        }
        sphere_centres(ram, fighter,
                       [&](u32 id) { return nodes + (node_index(ram, id) << 6) + 0x30; });
        radius_sources(ram, fighter,
                       [&](u32 id) { return nodes + (node_index(ram, id) << 6) + 0x30; });
    } else if (mode < 8) {
        // Everything collapses onto the fighter's own position (+0xe00).
        const u32 x = u32(ee::to_int(rd32(ram, fighter + 0xE00))), y = u32(ee::to_int(rd32(ram, fighter + 0xE04))),
                  z = u32(ee::to_int(rd32(ram, fighter + 0xE08)));
        for (u32 j = 0; j < 14; j++) {
            wr32(ram, fighter + 0x39C + 0x14 * j + 0x00, x);
            wr32(ram, fighter + 0x39C + 0x14 * j + 0x04, j == 0 ? y - 600 : y);
            wr32(ram, fighter + 0x39C + 0x14 * j + 0x08, z);
        }
        for (u32 j = 0; j < 8; j++) // all eight slots get the same three floats (fighter+0x00!)
            for (u32 k = 0; k < 3; k++)
                wr32(ram, fighter + 0x4B4 + 0x10 * j + 4 * k, rd32(ram, fighter + 0x00 + 4 * k));
    }
}

} // namespace t4r::fight
