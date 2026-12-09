#include "scene/fight_char.h"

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
    // Motion bank: the record before the model; costume pairs share one bank, so also try two back.
    mbank_ready_ = false;
    for (int br = rec - 1; br >= rec - 2 && !mbank_ready_; br--) {
        if (br < 0 || br >= vfs.index().count() || vfs.index()[br].empty())
            continue;
        Bytes bd = vfs.read_record(br);
        ByteSpan span = bd;
        if (auto bs = block_dir_parse(bd, vfs.index()[br].size); !bs.empty())
            span = ByteSpan(bd).subspan(bs[0].offset, bs[0].size);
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
        for (int c = 3; c < kMotionChannels; c++) {
            int bone = motion_channel_bone(c);
            if (bone < 0)
                continue;
            std::array<float, 9> r9;
            quat_to_rot(chans.data() + 4 * c, r9.data());
            rots.push_back({bone, r9});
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

void build_char_scene(const SceneCharacter& chr, const SceneCamera& cam, const float xform[16],
                      std::vector<FightVertex>& out, TexAtlas* atlas) {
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
            FightVertex fv{nx, ny, dz, 0, 0, 0, 255};
            if (atlas && chr.vram() &&
                atlas->apply(*chr.vram(), tr.tex, tr.uv[j][0], tr.uv[j][1], fv)) {
                u8 g = u8(std::min(255.0f, 128.0f * lit)); // GS MODULATE scale: 128 = texel as is
                fv.r = fv.g = fv.b = g;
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
