#pragma once

// The fighter rig built from its CHRTK4 container (J8.1.3, D18): the original's fighter-setup routines
// for resource kind 0x12. Facts in docs/specs/fighter_setup.md §2. Works on a byte image of EE RAM
// indexed by EE address; float values are PS2 float bits.

#include "base/bytes.h"

namespace t4r::fight {

// The calls outside the ported code, by the original's entry point, integer arguments in order; the
// result is v0. 0x213E70(heap, size, tag, align) allocates; 0x2006D8(list, base, palette) patches a
// display list for VU1 (presentation: the engine renders its own way, so it may do nothing).
struct RigHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
};

// fn @ 0x1FFBC8(rig, heap, n, tag): clear rig+0x1BC..0x1D0 and allocate the bone arrays (sizes,
// tags and alignments in fighter_setup.md §2) into rig+0x190, 0x194, 0x1A0, 0x1A4, 0x18C, 0x1A8,
// 0x1AC, 0x1B0, 0x1B4, 0x1B8, in that order.
void rig_alloc(std::span<u8> ram, u32 rig, u32 heap, u32 n, u32 tag, const RigHooks& h);

// fn @ 0x1FFEC8(rig, c) -> 0: attach the CHRTK4 container c (rig+0xB0*(rig+0x1EC)+0x200..0x208),
// size and allocate the rig when rig+0x1EC is 0, set rig+0x17C, relocate the container's pointers
// in place and patch its display lists.
u32 rig_attach(std::span<u8> ram, u32 rig, u32 c, const RigHooks& h);

// fn @ 0x253F50(parent, k): for bone k < 22, link the two motion-sample node arrays (0x1D40EA0 and
// 0x1D41B00, 0x90 bytes per node): node k's parent pointer (+0x80) = the parent's node, or 0 for a
// negative parent.
void rig_link_sample(std::span<u8> ram, s32 parent, u32 k);

// fn @ 0x1FFD78(rig, c) -> f0 = the float bits at c+0x6C: fill the rig's bone arrays from the container's bone table
// (rig+0xB0·(rig+0x1EC)+0x204, 32 bytes per bone: s32 parent, f32 t[3], f32 euler[3], tag). Per bone:
// node parent pointer, node translation row, rig+0x1A4 (t) and rig+0x1A0 (euler) entries. Then the
// global 0x356988 = 0 and the root's parent matrix (rig+0x188) = identity.
u32 rig_fill(std::span<u8> ram, u32 rig, u32 c);

// fn @ 0x2000A0(i, base, data): block base+i of a record with a block directory (u32 count, then
// {u32 offset, u32 size} per block): data + offset when the size is above zero and the index is below
// the count, else 0 (0x257D78 / 0x257D48). The size reader itself, fn @ 0x257D78(k, data), returns
// the u32 at data + 8·k + 8 — the size of block k (ported: `record_block_size`, diff test
// `record_block_size`).
u32 record_block(ByteSpan ram, u32 i, u32 base, u32 data);

// fn @ 0x200530(c, rig) -> 0 built, 1 rejected: check c's magic "CHRTK4 " and version "  0.003"
// (the string compare 0x22B120; both patterns are ASCII). On a match set the current level entry
// (rig+0xB0*(rig+0x1EC)+0x200) to {c, c+0xE0, 0}, attach and fill the rig and store the fill's float
// (c+0x6C) at rig+0x1E4; otherwise mark the entry {.., c+0xE0, 4}.
u32 rig_load(std::span<u8> ram, u32 c, u32 rig, const RigHooks& h);

// fn @ 0x200298(rig, data): the kind-0x12 handler's rig step. For levels i = 0..2, the CHRTK4 block
// 3+i of the record: the level entry gets {c, c+0xE0, 0} and rig_load runs on each block present.
// rig+0x1EC is the level while it runs, 0 after.
void rig_build(std::span<u8> ram, u32 rig, u32 data, const RigHooks& h);

// fn @ 0x2000F8(&slot_rig, slot, a2, root): the kind-0x13 handler's rig creation. Allocates the
// 0x410-byte rig from heap s8 slot+8 (0x213E70, tag 0x4001E, align 0x10), stores it at slot_rig and
// sets +0x1D8 heap, +0x1DC a2, +0x170/+0x174 side (s16 slot+6), +0x1E0 = 0x214320(side, or 0 for
// side 99), +0x188 root (fighter+0xDD0).
void rig_create(std::span<u8> ram, u32 slot_rig, u32 slot, u32 a2, u32 root, const RigHooks& h);

// fn @ 0x2001F0(rig, data): texture levels, blocks 0..2 of the record. For each present block: rig+0x1EC
// = level, 0x20C570(rig+0xB0*level+0x210, rig+0x1E0, block) and 0x280620(0). rig+0x1E8 = the count;
// rig+0x1EC is left at 2.
void rig_textures(std::span<u8> ram, u32 rig, u32 data, const RigHooks& h);

// fn @ 0x243C18(rig): split the extra bones (from bone 111, table entry +0xDE0): the leading run whose
// tag (+0x1C) is below 1000 -> rig+0x180 (nodes from node 111 at rig+0x198), the rest -> rig+0x184
// (nodes at rig+0x19C); a pointer is 0 when its count is.
void rig_extras_split(std::span<u8> ram, u32 rig);

// fn @ 0x1FF438(rig, data): block 9 of the record -> rig+0x1CC; on first use (s8 +0x10 == 0) its
// offsets +0x34 and +0x3C become pointers (0 stays 0; 0 when the count +0x30 / +0x38 is 0), +0x10 = 1.
void rig_block9(std::span<u8> ram, u32 rig, u32 data);

// fn @ 0x243728(rig): the per-frame block-9 extra-bone update (fighter_setup.md). With
// arr = u32@(rig+0x1D0) and n = u32@(u32@(rig+0x1CC)+0x30), for each of the n stride-0x130
// records rec, with M1 the matrix at u32@(rec+0x120), M2 the one at rec+0xE0 and P = M1·M2
// (column j: mul + three fused madds, P_j[i] = ((M1[0][i]·M2_j[0] + M1[1][i]·M2_j[1]) +
// M1[2][i]·M2_j[2]) + M1[3][i]·M2_j[3]):
//  - rec+0xA0..0xDF := the record's previous rec+0x60..0x9F (four lq/sq pairs, read first);
//  - rec+0x20..0x50 := P's columns scaled by the quad at rec+0x00 — column j by component j
//    (the fourth column unscaled);
//  - rec+0x60..0x90 := the rows of the transposed rotation part r0 = (P0.x, P1.x, P2.x, 0),
//    r1 = (P0.y, P1.y, P2.y, 0), r2 = (P0.z, P1.z, P2.z, 0) and r3 = (−r0·P3.xyz, −r1·P3.xyz,
//    −r2·P3.xyz, P3.w) — the pextl/pextu/pcpy shuffle and the vmsub chain — each times the quad
//    at rec+0x10 lane-wise (xyz only, w kept).
void rig_block9_update(std::span<u8> ram, u32 rig);

// fn @ 0x182A28(f, rig): composes the world matrices of bones 0–21 (character_render.md §2.2;
// the f argument is unused). For each of the 22 stride-0x90 records at rig the world matrix at
// bone+0x40 becomes the local matrix at bone+0x0 times the parent's world at u32@(bone+0x80)+0x40
// (0x1D57C0, so W(i) = L(i) × W(parent)).
void rig_compose_world_22(std::span<u8> ram, u32 rig);

// fn @ 0x258D50(f): the same composition for the trailing extra bones — count u32@(sk+0x184) and
// node array u32@(sk+0x19C) of the skeleton sk = u32@(f+0xF08) (the rig+0x184/+0x19C pair of
// rig_extras_split, fighter_setup.md); nothing when the count is 0. Meaning beyond that unknown.
void rig_compose_extras_tail(std::span<u8> ram, u32 f);

// fn @ 0x243CA8(rig, unused, slot): rig+0x1C4 = slot; rig+0x1C8 = 0x60 bytes per leading extra bone
// (0x213E70, tag 0x70001, align 0x10), or 0 without any.
void rig_extras_alloc(std::span<u8> ram, u32 rig, u32 slot, const RigHooks& h);

// fn @ 0x243B80(rig) with 0x243B48: walk block 9's +0x38 records from +0x3C (each u32 id, u32 n, then
// n words); for each, the first of the rig+0x180 extra entries (rig+0x1C8, 0x60 bytes) whose s16 at
// *(+0x50) equals the id gets +0x4C = the record.
void rig_extras_bind(std::span<u8> ram, u32 rig);

// fn @ 0x243B48(rig, rec): the search above on its own — the first extra entry whose s16 at
// u32@(e+0x50) equals u32@rec gets +0x4C = rec.
void rig_extra_bind_one(std::span<u8> ram, u32 rig, u32 rec);

// fn @ 0x243D00(p, tag): fills a 0x14-byte extra-bone parameter entry: s16@+0 = tag, s16@+2 = 40,
// u8@+4 = 80, u8@+5 = 30, s16@+6 = 100, u8@+0x12 = 30, everything else zero. 0x243D48 finds or
// adds these by tag (fighter_setup.md, key 0x17).
void rig_extra_param_init(std::span<u8> ram, u32 p, u32 tag);

// fn @ 0x243D48(list, tag): the find-or-add over the entry list — u32@list is the count, entries
// of 0x14 bytes start at list+4 and carry their s16 tag at +0 (compared signed). Returns the
// entry whose tag matches; if none, initializes a new entry after the last (the jal 0x243D00),
// raises the count by 1 and returns it.
u32 rig_extra_param_find_or_add(std::span<u8> ram, u32 list, u32 tag);

// fn @ 0x245428 / 0x245470 (d, pi): turns the index at u32@pi into the address of a 0x60-byte
// record — u32@(d+0x18) + i·0x60 while i < s32@(d+0xC), else u32@(d+0x24) + (i − u32@(d+0xC))·0x60
// — and stores it back at u32@pi. The two entries are the same code. The return value is left
// undefined by the original.
void obj_60_record_addr(std::span<u8> ram, u32 d, u32 pi);

// fn @ 0x1FEF68(s): with flow_test_1cc9420(2) clear and s < 4 (signed), walks the rig block at
// 0x1B348D0 (fighter_setup.md §1): e = u32@(0x1B348D0 + 4·s), v = u32@(e + 0x80), and the result
// is v + u32@(v + 0x74) — a v of 0 is not special-cased, the original then reads u32@0x74.
// Returns 0 when the test is set, s ≥ 4, or e is 0. Meaning unknown.
u32 rig_1b348d0_addr(ByteSpan ram, u32 s);

// fn @ 0x1A0378(id): min(id, 0x13) on the s16.
inline s32 char_clamp(s16 id) { return id > 0x13 ? 0x13 : id; }

} // namespace t4r::fight
