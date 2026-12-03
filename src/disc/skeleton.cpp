#include "disc/skeleton.h"

#include <cmath>
#include <cstring>

namespace t4r {

bool ChrSkeleton::parse(ByteSpan d) {
    bones.clear();
    if (d.size() < 0x100 || std::memcmp(d.data(), "CHRTK4 ", 8) != 0)
        return false;
    u32 n_std = rd32(d, 0x64), n_extra = rd32(d, 0x68);
    if (n_std == 0 || n_std > 1024 || n_extra > 1024)
        return false;
    size_t n = size_t(n_std) + n_extra, table = 0xe0;
    if (table + n * 32 > d.size())
        return false;
    if (rd32(d, 0x70) != 0 && rd32(d, 0x70) != u32(table + n * 32))
        return false; // header end marker disagrees (skeleton.md §1)
    bones.resize(n);
    for (size_t i = 0; i < n; i++) {
        size_t e = table + i * 32;
        ChrBone& b = bones[i];
        b.parent = s32(rd32(d, e));
        for (int c = 0; c < 3; c++) {
            b.t[c] = rdf(d, e + 4 + c * 4);
            b.euler[c] = rdf(d, e + 16 + c * 4);
        }
        b.tag = rd32(d, e + 28);
        if (b.parent >= s32(n))
            b.parent = -1; // out-of-range parent: treat as missing (spec: -1 or absent bone)
    }
    return true;
}

void mat4_mul(const float* a, const float* b, float* out) {
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            out[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c];
    for (int c = 0; c < 3; c++)
        out[12 + c] = a[12] * b[c] + a[13] * b[4 + c] + a[14] * b[8 + c] + b[12 + c];
    out[15] = 1.f;
}

void mat4_inv_rigid(const float* a, float* out) {
    for (int r = 0; r < 3; r++) // R^T
        for (int c = 0; c < 3; c++)
            out[r * 4 + c] = a[c * 4 + r];
    for (int c = 0; c < 3; c++) // -t·R^T
        out[12 + c] = -(a[12] * out[c] + a[13] * out[4 + c] + a[14] * out[8 + c]);
    out[15] = 1.f;
}

namespace {

// R_local = Rx·Ry·Rz with the spec's row-vector axis matrices (skeleton.md §2), optionally
// post-multiplied by Ry(bend) for posing.
void local_rot(const ChrBone& b, float bend, float* r /*9*/) {
    float cx = std::cos(b.euler[0]), sx = std::sin(b.euler[0]);
    float cy = std::cos(b.euler[1] + bend), sy = std::sin(b.euler[1] + bend);
    float cz = std::cos(b.euler[2]), sz = std::sin(b.euler[2]);
    float rx[9] = {1, 0, 0, 0, cx, sx, 0, -sx, cx};
    float ry[9] = {cy, 0, -sy, 0, 1, 0, sy, 0, cy};
    float rz[9] = {cz, sz, 0, -sz, cz, 0, 0, 0, 1};
    float t[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            t[i * 3 + j] = rx[i * 3] * ry[j] + rx[i * 3 + 1] * ry[3 + j] + rx[i * 3 + 2] * ry[6 + j];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r[i * 3 + j] = t[i * 3] * rz[j] + t[i * 3 + 1] * rz[3 + j] + t[i * 3 + 2] * rz[6 + j];
}

// World transforms from locals: R_world = R_local·R_world(parent), t_world = t·R_world(parent)+t_p.
void world_chain(const ChrSkeleton& sk, const std::vector<float>& locals, std::vector<float>& world) {
    size_t n = sk.count();
    world.assign(n * 16, 0.f);
    std::vector<u8> done(n, 0);
    std::vector<size_t> stack;
    for (size_t i = 0; i < n; i++) {
        if (done[i])
            continue;
        // walk up to a resolved ancestor, then resolve back down (the tree is acyclic)
        stack.push_back(i);
        size_t cur = i;
        while (true) {
            const ChrBone& b = sk.bones[cur];
            if (b.parent < 0 || done[size_t(b.parent)])
                break;
            bool seen = false;
            for (size_t s : stack)
                seen |= s == size_t(b.parent);
            if (seen)
                break; // cycle guard: leave it as a root
            cur = size_t(b.parent);
            stack.push_back(cur);
        }
        for (size_t k = stack.size(); k--;) {
            size_t j = stack[k];
            const ChrBone& b = sk.bones[j];
            float* w = world.data() + j * 16;
            const float* l = locals.data() + j * 9;
            w[0] = l[0]; w[1] = l[1]; w[2] = l[2];
            w[4] = l[3]; w[5] = l[4]; w[6] = l[5];
            w[8] = l[6]; w[9] = l[7]; w[10] = l[8];
            w[12] = b.t[0]; w[13] = b.t[1]; w[14] = b.t[2];
            w[15] = 1.f;
            if (b.parent >= 0) {
                const float* pw = world.data() + size_t(b.parent) * 16;
                float tmp[16];
                std::memcpy(tmp, w, sizeof tmp);
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 3; c++)
                        w[r * 4 + c] = tmp[r * 4] * pw[c] + tmp[r * 4 + 1] * pw[4 + c] + tmp[r * 4 + 2] * pw[8 + c];
                for (int c = 0; c < 3; c++)
                    w[12 + c] = tmp[12] * pw[c] + tmp[13] * pw[4 + c] + tmp[14] * pw[8 + c] + pw[12 + c];
            }
            done[j] = 1;
        }
        stack.clear();
    }
}

} // namespace

void skeleton_bind_world(const ChrSkeleton& sk, std::vector<float>& world) {
    std::vector<float> locals(sk.count() * 9);
    for (size_t i = 0; i < sk.count(); i++)
        local_rot(sk.bones[i], 0.f, locals.data() + i * 9);
    world_chain(sk, locals, world);
}

void chr_skin_matrices(const ChrSkeleton& sk, const std::vector<float>& bind,
                       const std::vector<std::pair<int, float>>& bends, std::vector<float>& skin) {
    std::vector<float> locals(sk.count() * 9);
    for (size_t i = 0; i < sk.count(); i++)
        local_rot(sk.bones[i], 0.f, locals.data() + i * 9);
    for (auto [bone, angle] : bends)
        if (bone >= 0 && size_t(bone) < sk.count())
            local_rot(sk.bones[size_t(bone)], angle, locals.data() + size_t(bone) * 9);
    std::vector<float> pose;
    world_chain(sk, locals, pose);
    skin.assign(sk.count() * 16, 0.f);
    for (size_t i = 0; i < sk.count(); i++) {
        float inv[16];
        mat4_inv_rigid(bind.data() + i * 16, inv);
        mat4_mul(inv, pose.data() + i * 16, skin.data() + i * 16);
    }
}

void chr_skin_point(const float* skin, const std::array<float, 4>& w, const std::array<u32, 4>& bone,
                    const std::array<float, 3>& p, std::array<float, 3>& out) {
    out = {0.f, 0.f, 0.f};
    for (int k = 0; k < 4; k++) {
        if (w[k] <= 0.f)
            continue;
        const float* m = skin + size_t(bone[k]) * 16;
        float x = p[0] * m[0] + p[1] * m[4] + p[2] * m[8];
        float y = p[0] * m[1] + p[1] * m[5] + p[2] * m[9];
        float z = p[0] * m[2] + p[1] * m[6] + p[2] * m[10];
        out[0] += w[k] * (x + m[12]);
        out[1] += w[k] * (y + m[13]);
        out[2] += w[k] * (z + m[14]);
    }
}

void chr_skin_rot_matrices(const ChrSkeleton& sk, const std::vector<float>& bind,
                           const std::vector<std::pair<int, std::array<float, 9>>>& rots,
                           std::vector<float>& skin) {
    std::vector<float> locals(sk.count() * 9);
    for (size_t i = 0; i < sk.count(); i++)
        local_rot(sk.bones[i], 0.f, locals.data() + i * 9);
    for (auto& [bone, r] : rots)
        if (bone >= 0 && size_t(bone) < sk.count())
            std::memcpy(locals.data() + size_t(bone) * 9, r.data(), 9 * sizeof(float));
    std::vector<float> pose;
    world_chain(sk, locals, pose);
    skin.assign(sk.count() * 16, 0.f);
    for (size_t i = 0; i < sk.count(); i++) {
        float inv[16];
        mat4_inv_rigid(bind.data() + i * 16, inv);
        mat4_mul(inv, pose.data() + i * 16, skin.data() + i * 16);
    }
}

void quat_to_rot(const float* q, float* r9) {
    float x = q[0], y = q[1], z = q[2], w = q[3];
    r9[0] = 1 - 2 * (y * y + z * z);
    r9[1] = 2 * (x * y - w * z);
    r9[2] = 2 * (x * z + w * y);
    r9[3] = 2 * (x * y + w * z);
    r9[4] = 1 - 2 * (x * x + z * z);
    r9[5] = 2 * (y * z - w * x);
    r9[6] = 2 * (x * z - w * y);
    r9[7] = 2 * (y * z + w * x);
    r9[8] = 1 - 2 * (x * x + y * y);
}

} // namespace t4r
