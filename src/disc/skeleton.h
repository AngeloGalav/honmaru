#pragma once

// Character skeleton and skinning (docs/formats/skeleton.md). The skeleton is a bone table inside the
// CHRTK4 container at +0xe0 (32 B per bone); the bind pose composes parent-child with row-vector
// transforms (p' = p·R + t, R = Rx·Ry·Rz). Skinning matrices are M = inverse(bind)·pose and the
// vertex result is Σ w·(p·M.R + M.t); the batch bone slots carry local indices mapped through the
// node group's f2=1 list (chrtk4.md §Node lists).

#include <array>
#include <vector>

#include "base/bytes.h"

namespace t4r {

struct ChrBone {
    s32 parent = -1; // -1 = root (bone 0) or a bone this character lacks
    std::array<float, 3> t{}, euler{}; // translation in the parent frame; Euler radians (x, y, z)
    u32 tag = 0;
};

struct ChrSkeleton {
    std::vector<ChrBone> bones;

    // Read header counts (+0x64 standard, +0x68 extra) and the table at +0xe0 of a CHRTK4 container.
    bool parse(ByteSpan chrtk4);
    size_t count() const { return bones.size(); }
};

// Row-vector 4x4 as 16 floats: rows R0 R1 R2 then translation (m[12..14]), m[15] = 1.
// mul(A, B) applies A then B: R = Ra·Rb, t = ta·Rb + tb. inv_rigid inverts a rotation+translation.
void mat4_mul(const float* a, const float* b, float* out);
void mat4_inv_rigid(const float* a, float* out);

// World bind transform per bone (16 floats each), resolving parents in any order (the tree is
// acyclic but a few extra bones point to later ones — resolve recursively).
void skeleton_bind_world(const ChrSkeleton& sk, std::vector<float>& world);

// Skinning matrix per bone: M = inverse(bind)·pose, where pose is the bind with the bone's y Euler
// angle increased by the bend for each (bone, angle) pair — the elbow/knee-style bends of §3.
void chr_skin_matrices(const ChrSkeleton& sk, const std::vector<float>& bind,
                       const std::vector<std::pair<int, float>>& bends, std::vector<float>& skin);

// Skin one vertex: p' = Σ w·(p·M.R + M.t) over the four influences (bone indices already mapped to
// skeleton bones; zero-weight slots are ignored).
void chr_skin_point(const float* skin, const std::array<float, 4>& w, const std::array<u32, 4>& bone,
                    const std::array<float, 3>& p, std::array<float, 3>& out);

// Unit quaternion (x, y, z, w) -> row-vector rotation (9 floats) — matches the routine at 0x252C28
// (skeleton.md §5.5): rows [1-2(y²+z²), 2(xy-wz), 2(xz+wy)], [2(xy+wz), 1-2(x²+z²), 2(yz-wx)],
// [2(xz-wy), 2(yz+wx), 1-2(x²+y²)].
void quat_to_rot(const float* q, float* r9);

// Like chr_skin_matrices, but the listed bones get an explicit local rotation (row-vector 3x3)
// instead of a y-Euler bend; translations stay bind (motion drives rotations, §5.6).
void chr_skin_rot_matrices(const ChrSkeleton& sk, const std::vector<float>& bind,
                           const std::vector<std::pair<int, std::array<float, 9>>>& rots,
                           std::vector<float>& skin);

} // namespace t4r
