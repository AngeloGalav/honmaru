#include "scene/fight_char.h"

#include "base/ee_float.h"
#include "fight/body_pose.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "disc/data_bin.h"
#include "disc/gs_vram.h"
#include "disc/motiondec.h"
#include "disc/motion.h"
#include "scene/fight_scene.h"
#include "vfs/vfs.h"

namespace t4r {

bool SceneCharacter::load(Vfs& vfs, int rec, std::string& err) {
    if (rec < 0 || rec >= vfs.index().count() || vfs.index()[rec].empty()) {
        err = "character record " + std::to_string(rec) + " is empty or out of range";
        return false;
    }
    data_ = vfs.read_record(rec);
    ByteSpan blk = data_;
    if (auto blocks = block_dir_parse(data_, vfs.index()[rec].size); !blocks.empty())
        for (const BlockDirEntry& b : blocks) {
            ByteSpan cand = ByteSpan(data_).subspan(b.offset, b.size);
            if (cand.size() > 8 && std::memcmp(cand.data(), "CHRTK4 ", 7) == 0) {
                blk = cand;
                break;
            }
        }
    if (!chrmesh_parse(blk, tris_) || tris_.empty()) {
        err = "record " + std::to_string(rec) + ": no CHRTK4 mesh";
        return false;
    }
    // Colours: each vertex's UV sampled in the packet window before the mesh block (browser path).
    vram_ = std::make_shared<GsVram>();
    GsVram& vram = *vram_;
    gsvram_load_packets(vram, data_, 0, size_t(blk.data() - data_.data()));
    col_.reserve(tris_.size() * 3);
    for (const ChrTriangle& t : tris_)
        for (int j = 0; j < 3; j++)
            col_.push_back(vram.sample_uv(t.tex.tbp0, t.tex.tbw, t.tex.psm, t.tex.cbp, t.tex.tw, t.tex.th,
                                          t.tex.wms, t.tex.wmt, t.tex.minu, t.tex.maxu, t.tex.minv,
                                          t.tex.maxv, t.uv[j][0], t.uv[j][1]));
    if (!sk_.parse(blk)) {
        err = "record " + std::to_string(rec) + ": skeleton parse failed";
        return false;
    }
    skeleton_bind_world(sk_, bind_);
    init_pose_ram();
    // Motion bank: the record before the model; costume pairs share one bank, so also try two back.
    mbank_ready_ = false;
    for (int br = rec - 1; br >= rec - 2 && !mbank_ready_; br--) {
        if (br < 0 || br >= vfs.index().count() || vfs.index()[br].empty())
            continue;
        mbank_bytes_ = vfs.read_record(br); // kept: MotionBank only borrows it
        ByteSpan span = mbank_bytes_;
        if (auto bs = block_dir_parse(mbank_bytes_, vfs.index()[br].size); !bs.empty())
            span = ByteSpan(mbank_bytes_).subspan(bs[0].offset, bs[0].size);
        mbank_ready_ = mbank_.parse(span) && mbank_.is_body_bank();
    }
    set_motion(mbank_ready_ ? 0 : -1, 0.f);
    return true;
}

namespace {
// Blend the bone rotations onto a normal the way chr_skin_point does points (rotations only).
void skin_normal(const float* skin, size_t nbones, const std::array<float, 4>& w,
                 const std::array<u32, 4>& bone, const std::array<float, 3>& n,
                 std::array<float, 3>& out) {
    float o[3] = {0.f, 0.f, 0.f};
    for (int k = 0; k < 4; k++) {
        if (w[k] > 0.f && bone[k] < nbones) {
            const float* M = skin + size_t(bone[k]) * 16;
            for (int i = 0; i < 3; i++)
                o[i] += w[k] * (n[0] * M[i] + n[1] * M[4 + i] + n[2] * M[8 + i]);
        }
    }
    float len = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
    if (len > 1e-6f)
        for (int i = 0; i < 3; i++)
            o[i] /= len;
    out = {o[0], o[1], o[2]};
}
} // namespace

// Pose image layout (addresses of our choosing, except the two the writer hard-codes: the channel
// table 0x2DBA00 and, by convention, the record buffer 0x2DBA50).
namespace {
constexpr u32 kPoseRamSize = 0x380000;
constexpr u32 kPoseTable = 0x2DBA00, kPoseRecs = 0x2DBA50;
constexpr u32 kPoseFighter = 0x300000, kPoseRig = 0x301000, kPoseEuler = 0x302000, kPoseNodes = 0x310000;
// s16[23] at 0x2DBA00 in the game (verified in every capture): body channel -> node.
constexpr s16 kChannelNode[23] = {0, 0, 0, 0, 1, 13, 0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 18, 19, 20};
} // namespace

void SceneCharacter::init_pose_ram() {
    pose_ram_.clear();
    const u32 n = u32(sk_.count());
    if (n < 22 || 12 * n > kPoseNodes - kPoseEuler || kPoseNodes + 0x90 * n > kPoseRamSize)
        return;
    pose_ram_.assign(kPoseRamSize, 0);
    std::span<u8> ram(pose_ram_);
    for (u32 c = 0; c < 23; c++)
        wr16(ram, kPoseTable + 2 * c, u16(kChannelNode[c]));
    wr32(ram, kPoseFighter + 0xF08, kPoseRig);
    wr32(ram, kPoseRig + 0x18C, kPoseNodes);
    wr32(ram, kPoseRig + 0x1A0, kPoseEuler);
    for (u32 i = 0; i < 4; i++) // the fighter matrix and its pending copy: identity (unused here)
        for (u32 off : {0xDD0u, 0xE10u})
            wr32(ram, kPoseFighter + off + 0x14 * i, ee::from_host(1.0f));
    // The rest rotations (rig+0x1A0, 12 bytes per node) are the skeleton's euler angles and the node
    // translations its bone offsets (verified against stance_a / mid_swing RAM, face bones aside).
    for (u32 b = 0; b < n; b++) {
        for (u32 k = 0; k < 3; k++) {
            wr32(ram, kPoseEuler + 12 * b + 4 * k, ee::from_host(sk_.bones[b].euler[k]));
            wr32(ram, kPoseNodes + 0x90 * b + 0x30 + 4 * k, ee::from_host(sk_.bones[b].t[k]));
        }
        wr32(ram, kPoseNodes + 0x90 * b + 0x3C, ee::from_host(1.0f));
    }
}

void SceneCharacter::set_motion(int entry, float t, bool shared) {
    motion_ = entry;
    mtime_ = t;
    const MotionBank& bank = shared && sbank_ready_ ? sbank_ : mbank_;
    const bool bank_ready = shared ? (sbank_ready_ || entry < 0) : mbank_ready_;
    std::vector<float> skin;
    if (entry >= 0 && bank_ready) {
        std::vector<float> chans;
        motion_decode_time(bank, u32(entry), t, chans);
        std::vector<std::pair<int, std::array<float, 9>>> rots;
        if (!pose_ram_.empty()) {
            // The original's body writer (0x182D28, ported and diff-tested): channel quaternions into
            // the nodes, the spine solve from channel 6 (nodes 1, 2), the toes at rest (17, 21).
            std::span<u8> ram(pose_ram_);
            for (u32 c = 0; c < u32(kMotionChannels); c++)
                for (u32 l = 0; l < 4; l++)
                    wr32(ram, kPoseRecs + 0x10 * c + 4 * l, ee::from_host(chans[4 * c + l]));
            fight::body_write(ram, kPoseFighter, kPoseRecs, kPoseNodes);
            for (u32 b = 0; b <= 21 && b < sk_.count(); b++) {
                std::array<float, 9> r9;
                for (u32 i = 0; i < 3; i++)
                    for (u32 j = 0; j < 3; j++)
                        r9[3 * i + j] = ee::to_host(rd32(ram, kPoseNodes + 0x90 * b + 0x10 * i + 4 * j));
                rots.push_back({int(b), r9});
            }
        } else {
            for (int c = 3; c < kMotionChannels; c++) {
                int bone = motion_channel_bone(c);
                if (bone < 0)
                    continue;
                std::array<float, 9> r9;
                quat_to_rot(chans.data() + 4 * c, r9.data());
                rots.push_back({bone, r9});
            }
        }
        chr_skin_rot_matrices(sk_, bind_, rots, skin);
    }
    apply_skin(skin, sk_.count(), false);
}

void SceneCharacter::set_skin(const std::vector<float>& skin, size_t nbones) {
    motion_ = -1;
    apply_skin(skin, nbones, true);
}

void SceneCharacter::apply_skin(const std::vector<float>& skin, size_t nbones, bool world) {
    const size_t n = tris_.size() * 3;
    pos_.resize(n);
    nrm_.resize(n);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    size_t k = 0;
    for (const ChrTriangle& tr : tris_) {
        bool ok = true;
        for (int j = 0; j < 3; j++)
            for (int q = 0; q < 4; q++)
                ok = ok && (!(tr.w[j][q] > 0.f) || tr.bone[j][q] < nbones || skin.empty());
        for (int j = 0; j < 3; j++, k++) {
            std::array<float, 3> p = tr.pos[j], nn = tr.nrm[j];
            if (!ok) {
                pos_[k] = {nan, nan, nan}; // projection rejects it: the triangle is dropped
                nrm_[k] = nn;
                continue;
            }
            if (!skin.empty()) {
                std::array<float, 3> p2;
                chr_skin_point(skin.data(), tr.w[j], tr.bone[j], p, p2); // not alias-safe
                p = p2;
                std::array<float, 3> n2;
                skin_normal(skin.data(), nbones, tr.w[j], tr.bone[j], nn, n2);
                nn = n2;
            }
            if (!world) // the browser's guard against stray model-space points
                for (float& v : p)
                    v = std::isfinite(v) && std::fabs(v) < 5000.f ? v : 0.f;
            pos_[k] = p;
            nrm_[k] = nn;
        }
    }
}

void plan_char_textures(const SceneCharacter& chr, TexAtlas& atlas) {
    if (!chr.vram())
        return;
    for (const ChrTriangle& tr : chr.tris())
        for (int j = 0; j < 3; j++)
            atlas.plan(*chr.vram(), tr.tex, tr.uv[j][0], tr.uv[j][1]);
}

void build_char_scene(const SceneCharacter& chr, const SceneCamera& cam, const float xform[16],
                      std::vector<FightVertex>& out, TexAtlas* atlas, const CharLights* lights) {
    const float* cm = cam.view.data();
    const auto& pos = chr.pos();
    const auto& nrm = chr.nrm();
    const auto& col = chr.col();
    for (size_t k = 0; k + 2 < pos.size(); k += 3) {
        FightVertex tri[3];
        bool ok = true;
        for (int j = 0; j < 3 && ok; j++) {
            // The CHRTK4 mesh is y-down like the world (origin at the waist: head at local -1150,
            // feet at +728, so the fighter matrix's y is the waist height, not the feet).
            const float* p = pos[k + j].data();
            float wp[3] = {p[0] * xform[0] + p[1] * xform[4] + p[2] * xform[8] + xform[12],
                           p[0] * xform[1] + p[1] * xform[5] + p[2] * xform[9] + xform[13],
                           p[0] * xform[2] + p[1] * xform[6] + p[2] * xform[10] + xform[14]};
            float nx, ny, dz, vz;
            if (!scene_project(cam, wp, nx, ny, dz, vz)) {
                ok = false;
                break;
            }
            const float* n = nrm[k + j].data();
            float nw[3] = {n[0] * xform[0] + n[1] * xform[4] + n[2] * xform[8],
                           n[0] * xform[1] + n[1] * xform[5] + n[2] * xform[9],
                           n[0] * xform[2] + n[1] * xform[6] + n[2] * xform[10]};
            float nl = std::sqrt(nw[0] * nw[0] + nw[1] * nw[1] + nw[2] * nw[2]);
            float nz = nw[0] * cm[2] + nw[1] * cm[6] + nw[2] * cm[10];
            float lit = 0.35f + 0.65f * (nl > 0 ? std::fabs(nz) / nl : 1.f); // fightshot's stand-in
            u32 c = col[k + j];
            const ChrTriangle& tr = chr.tris()[k / 3];
            // The game's vertex colour (VU1 0x58D diffuse, 0x654 ambient + diffuse · material).
            float rgb[3] = {128.f * lit, 128.f * lit, 128.f * lit};
            if (lights && lights->valid) {
                float d[3];
                for (int l = 0; l < 3; l++) {
                    const float* L = lights->dir[l];
                    const float dot = nl > 0 ? (L[0] * nw[0] + L[1] * nw[1] + L[2] * nw[2]) / nl : 0.f;
                    d[l] = std::max(dot, 0.f);
                }
                for (int q = 0; q < 3; q++) {
                    const float diff = lights->col[0][q] * d[0] + lights->col[1][q] * d[1] + lights->col[2][q] * d[2];
                    rgb[q] = std::min(255.f, lights->amb[q] + diff * float(tr.mat[j][size_t(q)]));
                }
            }
            FightVertex fv{nx, ny, dz, 0, 0, 0, 255};
            if (atlas && chr.vram() &&
                atlas->apply(*chr.vram(), tr.tex, tr.uv[j][0], tr.uv[j][1], fv)) {
                // GS MODULATE: 128 = texel as is (the shader scales by vertex colour / 128)
                fv.r = u8(std::min(255.0f, rgb[0]));
                fv.g = u8(std::min(255.0f, rgb[1]));
                fv.b = u8(std::min(255.0f, rgb[2]));
            } else if (lights && lights->valid) {
                fv.r = u8(std::min(255.0f, float(c & 0xff) * rgb[0] / 128.f));
                fv.g = u8(std::min(255.0f, float((c >> 8) & 0xff) * rgb[1] / 128.f));
                fv.b = u8(std::min(255.0f, float((c >> 16) & 0xff) * rgb[2] / 128.f));
            } else {
                fv.r = u8(std::min(255.0f, float(c & 0xff) * lit));
                fv.g = u8(std::min(255.0f, float((c >> 8) & 0xff) * lit));
                fv.b = u8(std::min(255.0f, float((c >> 16) & 0xff) * lit));
            }
            fv.w = atlas ? vz : 1.0f;
            tri[j] = fv;
        }
        if (ok)
            out.insert(out.end(), tri, tri + 3);
    }
}

} // namespace t4r
