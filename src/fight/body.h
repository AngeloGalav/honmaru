#pragma once

// The fighter body against the stage (J4, job 8): the per-bone floor and ceiling step of the
// body collision. Facts in docs/specs/juggle_walls.md. Like the other ports these work on a byte
// image of EE RAM indexed by EE address; float values are PS2 float bits.

#include "base/bytes.h"

namespace t4r::fight {

// A call the wall push makes outside itself (the broad phase 0x1952B0, given as (0, x, z, radius);
// the wall-hit reaction 0x1B7838(f, hook)). addr is the original's entry point.
struct WallHooks {
    u32 (*call)(std::span<u8> ram, u32 addr, const u32* args, u32 n);
};

// The original's 0x1873B8(P, A, B, side, bone, flag, r): one bone's floor/ceiling step. P, A and
// B are 16-byte vectors (B may be 0); r is a height offset (float bits). Keeps its state in the
// per-side, per-bone tables at 0x1CE6630 (0x70 bytes) and 0x1CE6DA0 (0xC bytes) and sets the bone's
// bit in the near-floor (0x1CE6D60) and near-ceiling (0x1CE6D80) masks. Returns 1 when P moved
// (and P = the corrected point), else 0.
u32 body_bone_step(std::span<u8> ram, u32 P, u32 A, u32 B, u32 side, u32 bone, u32 flag, u32 r);

// The original's 0x186D78(X, M, N, T, flag, f12 = a, f13 = b): two-bone IK. X, M and N are 4x4
// row matrices (the parent, the upper and the lower bone), T a 16-byte target, a and b the bone
// lengths, flag the bend side. Rewrites M (rows 0..3) and N (rows 0..2, then rows 0..3 when the
// target is reachable).
void body_two_bone_ik(std::span<u8> ram, u32 X, u32 M, u32 N, u32 T, u32 flag, u32 a, u32 b);

// The original's 0x1B9398(P0, P1), with 0x1B8C18 and 0x1AC4F0 inlined: each fighter's anchor
// height against the stage's collision layer 5, then the corrections at +0x654 added to +0xE04
// (both fighters by the smaller one when they are linked through +0x14C / +0x188).
void body_layer_clamp(std::span<u8> ram, u32 p0, u32 p1);

// The original's 0x1B7BB0(f, wall, out, i): body point i (the 16-byte point at out, last frame's at
// f+0x5B0+16i, radius f32[i]@0x2AFD58) against one wall quad (four corners, normal at +0x40). When
// the point crossed the wall's plane inside the quad, out = the point pushed back out, the wall-hit
// fields f+0x208/0x280/0x290/0x292/0x294 are updated when the fighter faces the wall, and 1 is
// returned; otherwise 0.
u32 wall_segment_push(std::span<u8> ram, u32 f, u32 rec, u32 out, u32 i);

// The original's 0x1B8450(f, p, out, i, f12 = r), with 0x1B7B58 inlined: body point i (p now,
// f+0x5B0+16i last frame) pushed out of every wall of the broad phase's list, pass after pass until
// none moves it (at most 100); out = the result. Then f+0x290 = the wall angle. Returns 1 when any
// pass moved the point.
u32 wall_point_push(std::span<u8> ram, u32 f, u32 p, u32 out, u32 i, u32 r, const WallHooks& h);

// The original's 0x1B7838(f, hook): the wall-hit reaction (juggle_walls.md §5.7). The wall-push
// step calls it when a quad pushed and lw hook+0x6C != 0; lw hook+0x60 is the wall id. Its own
// outside calls (the wall sound 0x226BE8 and the effect accumulator 0x19AFA8) go through h like
// the other wall outside calls.
u32 wall_hit_reaction(std::span<u8> ram, u32 f, u32 hook, const WallHooks& h);

// The original's 0x1B8798(f), with 0x1B9478 and 0x1AD788 inlined: the wall push of the body. Six
// skeleton points (bones u32[6]@0x2AFD40) pushed out of the walls point after point, every point
// following each push, pass after pass (at most 100); f+0x5B0 = the six points, f+0x650 = the x-z
// push of the first.
void body_wall_push(std::span<u8> ram, u32 f, const WallHooks& h);

// The original's 0x1B8C88(P0, P1): each fighter's wall push (+0x650) applied to its anchor
// (+0xE00, height kept) and position (+0x0/+0x8); a linked pair moves together by the longer push.
void body_apply_wall_push(std::span<u8> ram, u32 p0, u32 p1);

// The original's 0x1952B0(scene, q) for a circle query (q+0x70 = 2, the only type its callers use):
// the list at 0x2C5600 (8-byte entries {object, word}, end pointer u32@0x2C5DF8, count
// u32@0x2C5E14, centre at 0x2C5E00) refilled with the scene's objects whose x-z extent meets the
// circle of centre t (q+0x30, a 16-byte vector) and radius rho (q+0x40), each object's +0x54 = its
// entry. Scene s is the 12-byte entry 0x2C6E88 + 12s.
void scene_circle_query(std::span<u8> ram, u32 scene, const u32 (&t)[4], u32 rho);

// The originals' 0x1D6918 (the Y rotation by a radians), 0x1D5750 (v times it) and 0x1D4D38 (minus
// v) in a row: out = v rotated about y by a, minus v.
void rot_y_offset(u32 a, const u32 (&v)[4], u32 (&out)[4]);

// The original's 0x1B96E8(pos, center, entry): 1 when the wall entry is seen from `center`
// as the line from `pos`, else 0. Both positions are first raised to height 100.0, so the
// line is level. The entry is a 0x50-byte record: plane point +0x00 (corner 0), corners
// +0x10..0x30, normal data +0x40 (x and z, negated, y dropped). The two half-space products
// of the plane point from pos and from center must have opposite signs, and the line must
// meet the plane inside the entry's quad; a line exactly square to the normal counts as not
// seen.
u32 wall_entry_test(std::span<u8> ram, u32 pos, u32 center, u32 entry);

// The original's 0x1B9898(self, ai): the AI's wall scan. Clears AI+0x3CC..0x408 and
// AI+0x414, runs the broad phase as a circle of radius 4000 at the fighter's position
// (SELF+0xE00), then for two radii (1500 and 4000) and eight directions 45 degrees apart
// from the facing (float SELF+0x20) walks the listed records: entries of records of type 3
// and 9 (stride 0x50) are tested from the direction point, the first hit stored at
// AI+0x3CC + s7*0x20 + s5*4; while a slot stays empty the walk moves to the next record.
// A hit in the first direction of the first radius also writes 1 to AI+0x414 when the
// record's +0x58 owner has a non-zero +0x6C. Returns 0.
u32 ai_wall_scan(std::span<u8> ram, u32 self, u32 ai);

} // namespace t4r::fight
