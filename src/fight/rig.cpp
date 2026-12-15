// The fighter rig (docs/specs/fighter_setup.md §2).

#include "fight/rig.h"

#include "fight/frame.h"

#include "fight/vec4.h"

namespace t4r::fight {

namespace {
constexpr u32 kSampleA = 0x1D40EA0, kSampleB = 0x1D41B00; // 0x90-byte nodes, parent pointer at +0x80
constexpr u32 kRigGlobal = 0x356988;                       // gp - 0x61E8
} // namespace

void rig_link_sample(std::span<u8> ram, s32 parent, u32 k) {
    if (k >= 22)
        return;
    const bool has = parent >= 0;
    wr32(ram, kSampleA + 0x90 * k + 0x80, has ? kSampleA + 0x90 * u32(parent) : 0);
    wr32(ram, kSampleB + 0x90 * k + 0x80, has ? kSampleB + 0x90 * u32(parent) : 0);
}

void rig_alloc(std::span<u8> ram, u32 rig, u32 heap, u32 n, u32 tag, const RigHooks& h) {
    for (u32 o = 0x1BC; o <= 0x1D0; o += 4)
        wr32(ram, rig + o, 0);
    struct Block {
        u32 field, size, tag, align;
    };
    const Block blocks[] = {
        {0x190, n << 6, 0x40000, 0x40},   {0x194, n << 6, 0x40006, 0x40},  {0x1A0, n * 0xC, 0x4000C, 4},
        {0x1A4, n * 0xC, 0x40012, 4},     {0x18C, n * 0x90, 0x40018, 0x10}, {0x1A8, 0x580, 0x50000, 0x40},
        {0x1AC, 0x580, 0x50006, 0x40},    {0x1B0, 0x260, 0x5000C, 0x10},   {0x1B4, 0x1E0, 0x50012, 0x10},
        {0x1B8, 0xA0, 0x50018, 0x10},
    };
    for (const Block& b : blocks) {
        const u32 args[4] = {heap, b.size, tag + b.tag, b.align};
        wr32(ram, rig + b.field, h.call(ram, 0x213E70, args, 4));
    }
}

u32 rig_attach(std::span<u8> ram, u32 rig, u32 c, const RigHooks& h) {
    const u32 e = rig + 0xB0 * rd32(ram, rig + 0x1EC) + 0x200;
    wr32(ram, e + 4, c + 0xE0);
    wr32(ram, e, c);
    wr32(ram, e + 8, 0);
    const u32 n = rd32(ram, c + 0x64) + rd32(ram, c + 0x68);
    if (rd32(ram, rig + 0x1EC) == 0) {
        wr32(ram, rig + 0x178, n);
        rig_alloc(ram, rig, rd32(ram, rig + 0x1D8), n, 0, h);
    }
    wr32(ram, rig + 0x17C, rd32(ram, c + 0x68));
    wr32(ram, c + 0x70, rd32(ram, c + 0x70) + c);
    // The 2 x 2 x 5 pointer table at c+0x88: non-zero entries are offsets from c.
    for (u32 i = 0; i < 2; i++)
        for (u32 j = 0; j < 2; j++)
            for (u32 k = 0; k < 5; k++) {
                const u32 a = c + 0x88 + 0x28 * i + 0x14 * j + 4 * k;
                if (const u32 v = rd32(ram, a))
                    wr32(ram, a, v + c);
            }
    const u32 base = rd32(ram, rig + 0x1E0);
    for (u32 i = 0; i < 2; i++)
        for (u32 j = 0; j < 2; j++)
            for (u32 k = 0; k < 5; k++)
                if (const u32 p = rd32(ram, c + 0x88 + 0x28 * i + 0x14 * j + 4 * k)) {
                    const u32 args[3] = {p, base, rd32(ram, rig + 0x190)};
                    h.call(ram, 0x2006D8, args, 3);
                }
    return 0;
}

u32 rig_fill(std::span<u8> ram, u32 rig, u32 c) {
    const u32 nodes = rd32(ram, rig + 0x18C), root = rd32(ram, rig + 0x188);
    u32 b = rd32(ram, rig + 0xB0 * rd32(ram, rig + 0x1EC) + 0x204); // the bone table
    wr32(ram, root + 0x80, 0);
    wr32(ram, nodes + 0x80, root);
    const u32 n = rd32(ram, rig + 0x178);
    for (u32 k = 0; k < n; k++, b += 32) {
        const s32 parent = s32(rd32(ram, b));
        const u32 node = nodes + 0x90 * k;
        wr32(ram, node + 0x80, parent < 0 ? root : nodes + 0x90 * u32(parent));
        const u32 t = rd32(ram, rig + 0x1A4) + 12 * k, e = rd32(ram, rig + 0x1A0) + 12 * k;
        for (u32 i = 0; i < 3; i++) {
            wr32(ram, node + 0x30 + 4 * i, rd32(ram, b + 4 + 4 * i));
            wr32(ram, t + 4 * i, rd32(ram, b + 4 + 4 * i));
        }
        for (u32 i = 0; i < 3; i++)
            wr32(ram, e + 4 * i, rd32(ram, b + 16 + 4 * i));
        rig_link_sample(ram, parent, k);
    }
    wr32(ram, kRigGlobal, 0);
    vec::store_m(ram, root, vec::identity());
    return rd32(ram, c + 0x6C);
}

u32 record_block(ByteSpan ram, u32 i, u32 base, u32 data) {
    const u32 k = i + base;
    if (s32(rd32(ram, data + 8 * k + 8)) <= 0)
        return 0;
    if (s32(k) >= s32(rd32(ram, data)))
        return 0;
    return data + rd32(ram, data + 8 * k + 4);
}

namespace {
// 0x22B120 for an ASCII pattern: 0 when s holds exactly the pattern, else non-zero.
bool str_eq(ByteSpan ram, u32 s, const char* pat) {
    for (; *pat; ++pat, ++s)
        if (ram[s] != u8(*pat))
            return false;
    return ram[s] == 0;
}
u32 level_entry(ByteSpan ram, u32 rig) { return rig + 0xB0 * rd32(ram, rig + 0x1EC) + 0x200; }
} // namespace

u32 rig_load(std::span<u8> ram, u32 c, u32 rig, const RigHooks& h) {
    if (!str_eq(ram, c, "CHRTK4 ")) {
        const u32 e = level_entry(ram, rig);
        wr32(ram, e + 4, c + 0xE0);
        wr32(ram, e + 8, 4);
        return 1;
    }
    u32 e = level_entry(ram, rig);
    wr32(ram, e + 4, c + 0xE0);
    wr32(ram, e, c);
    wr32(ram, e + 8, 0);
    if (!str_eq(ram, c + 8, "  0.003")) {
        e = level_entry(ram, rig);
        wr32(ram, e + 4, c + 0xE0);
        wr32(ram, e + 8, 4);
        wr32(ram, e, c);
        return 1;
    }
    const u32 r = rig_attach(ram, rig, c, h);
    wr32(ram, rig + 0x1E4, rig_fill(ram, rig, c));
    return r;
}

void rig_build(std::span<u8> ram, u32 rig, u32 data, const RigHooks& h) {
    for (u32 i = 0; i < 3; i++) {
        const u32 c = record_block(ram, i, 3, data);
        wr32(ram, rig + 0x1EC, i);
        const u32 e = rig + 0xB0 * i + 0x200;
        wr32(ram, e + 4, c + 0xE0);
        wr32(ram, e, c);
        wr32(ram, e + 8, 0);
        if (c)
            rig_load(ram, c, rig, h);
    }
    wr32(ram, rig + 0x1EC, 0);
}

void rig_create(std::span<u8> ram, u32 slot_rig, u32 slot, u32 a2, u32 root, const RigHooks& h) {
    const u32 heap = u32(s32(s8(ram[slot + 8])));
    const u32 side = u32(s32(s16(rd16(ram, slot + 6))));
    const u32 args[4] = {heap, 0x410, 0x4001E, 0x10};
    const u32 rig = h.call(ram, 0x213E70, args, 4);
    wr32(ram, slot_rig, rig);
    wr32(ram, rig + 0x1D8, heap);
    wr32(ram, rig + 0x1DC, a2);
    wr32(ram, rig + 0x174, side);
    wr32(ram, rig + 0x170, side);
    const u32 sarg = side == 99 ? 0 : side;
    wr32(ram, rig + 0x1E0, h.call(ram, 0x214320, &sarg, 1));
    wr32(ram, rig + 0x188, root);
}

void rig_textures(std::span<u8> ram, u32 rig, u32 data, const RigHooks& h) {
    u32 count = 0;
    wr32(ram, rig + 0x1E8, 0);
    for (u32 i = 0; i < 3; i++) {
        const u32 b = record_block(ram, i, 0, data);
        wr32(ram, rig + 0x1EC, i);
        if (!b)
            continue;
        count++;
        const u32 args[3] = {rig + 0xB0 * i + 0x210, rd32(ram, rig + 0x1E0), b};
        h.call(ram, 0x20C570, args, 3);
        const u32 zero = 0;
        h.call(ram, 0x280620, &zero, 1);
    }
    wr32(ram, rig + 0x1E8, count);
}

void rig_extras_split(std::span<u8> ram, u32 rig) {
    const u32 base = rd32(ram, rig + 0x18C) + 0x3E70; // node 111
    const s32 total = s32(rd32(ram, rig + 0x17C));
    u32 e = rd32(ram, rig + 0xB0 * rd32(ram, rig + 0x1EC) + 0x204) + 0xDE0;
    s32 rest = total;
    while (rest > 0 && s32(rd32(ram, e + 0x1C)) < 1000)
        rest--, e += 0x20;
    const u32 lead = u32(total - rest);
    wr32(ram, rig + 0x184, u32(rest));
    wr32(ram, rig + 0x180, lead);
    wr32(ram, rig + 0x198, lead ? base : 0);
    wr32(ram, rig + 0x19C, rd32(ram, rig + 0x184) ? rd32(ram, rig + 0x180) * 0x90 + base : 0);
}

void rig_block9(std::span<u8> ram, u32 rig, u32 data) {
    const u32 b = record_block(ram, 0, 9, data);
    wr32(ram, rig + 0x1CC, b);
    if (s8(ram[b + 0x10]) != 0)
        return;
    const u32 o34 = rd32(ram, b + 0x34), o3c = rd32(ram, b + 0x3C);
    wr32(ram, b + 0x34, o34 ? o34 + b : 0);
    wr32(ram, b + 0x3C, o3c ? o3c + b : 0);
    if (rd32(ram, b + 0x30) == 0)
        wr32(ram, b + 0x34, 0);
    if (rd32(ram, b + 0x38) == 0)
        wr32(ram, b + 0x3C, 0);
    ram[b + 0x10] = 1;
}

void rig_block9_update(std::span<u8> ram, u32 rig) {
    const s32 n = s32(rd32(ram, rd32(ram, rig + 0x1CC) + 0x30));
    for (s32 k = 0; k < n; k++) {
        const u32 rec = rd32(ram, rig + 0x1D0) + u32(k) * 0x130;
        const u32 m1 = rd32(ram, rec + 0x120) & ~15u;
        vec::Mat M1, M2, P;
        for (u32 j = 0; j < 4; j++) {
            M1[j] = vec::load(ByteSpan(ram), m1 + 0x10 * j);
            M2[j] = vec::load(ByteSpan(ram), ((rec + 0xE0) & ~15u) + 0x10 * j);
        }
        for (u32 j = 0; j < 4; j++)
            for (u32 i = 0; i < 4; i++)
                P[j].v[i] = ee::madd(
                    ee::madd(ee::madd(ee::mul(M1[0].v[i], M2[j].v[0]), M1[1].v[i], M2[j].v[1]),
                             M1[2].v[i], M2[j].v[2]),
                    M1[3].v[i], M2[j].v[3]);
        // The four lq/sq pairs: the previous +0x60..0x9F becomes +0xA0..0xDF.
        for (u32 j = 0; j < 4; j++)
            vec::store(ram, ((rec + 0xA0) & ~15u) + 0x10 * j,
                       vec::load(ByteSpan(ram), ((rec + 0x60) & ~15u) + 0x10 * j));
        // The scaled product at +0x20: column j by component j of the quad at rec+0x00.
        const vec::V4 S = vec::load(ByteSpan(ram), rec & ~15u);
        for (u32 j = 0; j < 4; j++) {
            vec::V4 q = P[j];
            if (j < 3)
                for (u32 i = 0; i < 4; i++)
                    q.v[i] = ee::mul(q.v[i], S.v[j]);
            vec::store(ram, ((rec + 0x20) & ~15u) + 0x10 * j, q);
        }
        // The pextl/pextu/pcpy shuffle (qmfc2/qmtc2 move whole quads): the rows of the
        // transposed rotation part, w zero.
        const vec::V4 q0 = {{P[0].v[0], P[1].v[0], P[2].v[0], 0}};
        const vec::V4 q1 = {{P[0].v[1], P[1].v[1], P[2].v[1], 0}};
        const vec::V4 q2 = {{P[0].v[2], P[1].v[2], P[2].v[2], 0}};
        // The vmsub chain: each row dotted (negated) against P3's xyz.
        const vec::V4 q3 = {
            {ee::msub(ee::msub(ee::msub(0, q0.v[0], P[3].v[0]), q1.v[0], P[3].v[1]), q2.v[0],
                      P[3].v[2]),
             ee::msub(ee::msub(ee::msub(0, q0.v[1], P[3].v[0]), q1.v[1], P[3].v[1]), q2.v[1],
                      P[3].v[2]),
             ee::msub(ee::msub(ee::msub(0, q0.v[2], P[3].v[0]), q1.v[2], P[3].v[1]), q2.v[2],
                      P[3].v[2]),
             P[3].v[3]}};
        // Times the quad at rec+0x10 lane-wise (xyz; w kept), stored at +0x60.
        const vec::V4 S2 = vec::load(ByteSpan(ram), (rec + 0x10) & ~15u);
        const vec::V4 qs[4] = {q0, q1, q2, q3};
        for (u32 j = 0; j < 4; j++) {
            vec::V4 q = qs[j];
            for (u32 i = 0; i < 3; i++)
                q.v[i] = ee::mul(q.v[i], S2.v[i]);
            vec::store(ram, ((rec + 0x60) & ~15u) + 0x10 * j, q);
        }
    }
}

namespace {
// The loop of 0x182A28 / 0x258D50: for each of `count` stride-0x90 records at base, the world
// matrix at bone+0x40 becomes [bone+0x0] x [u32@(bone+0x80)+0x40] (0x1D57C0(dst, m1, m2)).
void compose_world_records(std::span<u8> ram, u32 base, u32 count) {
    for (u32 i = 0; i < count; i++) {
        const u32 b = base + 0x90 * i;
        vec::mat_mul_to(ram, b + 0x40, rd32(ram, b + 0x80) + 0x40, b);
    }
}
} // namespace

void rig_compose_world_22(std::span<u8> ram, u32 rig) {
    compose_world_records(ram, rig, 22);  // s1 counts 21 down to -1: 22 passes
}

void rig_compose_extras_tail(std::span<u8> ram, u32 f) {
    const u32 sk = rd32(ram, f + 0xF08);  // the fighter's skeleton
    const u32 count = rd32(ram, sk + 0x184);
    if (count == 0) return;
    compose_world_records(ram, rd32(ram, sk + 0x19C), count);
}

void rig_extras_alloc(std::span<u8> ram, u32 rig, u32 slot, const RigHooks& h) {
    wr32(ram, rig + 0x1C4, slot);
    const u32 n = rd32(ram, rig + 0x180);
    if (!n) {
        wr32(ram, rig + 0x1C8, 0);
        return;
    }
    const u32 args[4] = {rd32(ram, rig + 0x1D8), n * 0x60, 0x70001, 0x10};
    wr32(ram, rig + 0x1C8, h.call(ram, 0x213E70, args, 4));
}

void rig_extra_bind_one(std::span<u8> ram, u32 rig, u32 rec) {
    u32 e = rd32(ram, rig + 0x1C8);
    for (s32 n = s32(rd32(ram, rig + 0x180)); n > 0; n--, e += 0x60)
        if (u32(s32(s16(rd16(ram, rd32(ram, e + 0x50))))) == rd32(ram, rec)) {
            wr32(ram, e + 0x4C, rec);
            return;
        }
}

void rig_extra_param_init(std::span<u8> ram, u32 p, u32 tag) {
    wr16(ram, p + 0x00, u16(tag));
    wr16(ram, p + 0x02, 40);
    wr8(ram, p + 0x04, 80);
    wr8(ram, p + 0x05, 30);
    wr16(ram, p + 0x06, 100);
    wr16(ram, p + 0x08, 0);
    wr16(ram, p + 0x0A, 0);
    wr16(ram, p + 0x0C, 0);
    wr16(ram, p + 0x0E, 0);
    wr8(ram, p + 0x10, 0);
    wr8(ram, p + 0x11, 0);
    wr8(ram, p + 0x12, 30);
    wr8(ram, p + 0x13, 0);
}

u32 rig_extra_param_find_or_add(std::span<u8> ram, u32 list, u32 tag) {
    const s32 count = s32(rd32(ram, list));
    u32 p = list + 4;
    for (s32 i = count; i > 0; i--) {  // the bgtz delay slot advances s0 on every pass
        if (s32(s16(rd16(ram, p))) == s32(tag)) return p;
        p += 0x14;
    }
    rig_extra_param_init(ram, p, u16(tag));  // the jal 0x243D00, a1 still holds the tag
    wr32(ram, list, u32(count + 1));
    return p;
}

void obj_60_record_addr(std::span<u8> ram, u32 d, u32 pi) {
    const u32 i = rd32(ram, pi);
    const u32 n = rd32(ram, d + 0x0C);
    if (s32(i) < s32(n))
        wr32(ram, pi, rd32(ram, d + 0x18) + i * 0x60u);
    else
        wr32(ram, pi, rd32(ram, d + 0x24) + (i - n) * 0x60u);
}

void rig_extras_bind(std::span<u8> ram, u32 rig) {
    const u32 b = rd32(ram, rig + 0x1CC);
    u32 rec = rd32(ram, b + 0x3C);
    for (s32 k = s32(rd32(ram, b + 0x38)); k > 0; k--) {
        rig_extra_bind_one(ram, rig, rec);
        rec += rd32(ram, rec + 4) * 4 + 8;
    }
}

u32 rig_1b348d0_addr(ByteSpan ram, u32 s) {
    if (flow_test_1cc9420(ram, 2) != 0) return 0;
    if (s32(s) >= 4) return 0;  // slti + beql: signed s < 4
    const u32 e = rd32(ram, block_1b348d0_ptr() + 4 * s);
    if (e == 0) return 0;
    const u32 v = rd32(ram, e + 0x80);  // the bnel's delay slot runs only when e ≠ 0
    return v + rd32(ram, v + 0x74);     // v == 0 reads u32@0x74, as the original does
}

} // namespace t4r::fight
