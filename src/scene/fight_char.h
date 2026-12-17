#pragma once

// Disc-side character assembly for the engine's fight screen: a CHRTK4 record becomes a skinned
// triangle cloud in model space (bind mesh + colours sampled from the record's packet window +
// skeleton + motion bank), and build_char_scene places it with a fighter world matrix (the game's
// fighter+0xE10, character_render.md: the world transform enters as the bone root's parent).
// The lighting is fightshot's calibrated stand-in (docs/specs/j5_fight_frame.md): a view-facing
// wrap term, not the game's VU1 pass.

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "base/bytes.h"
#include "disc/chrmesh.h"
#include "disc/motion.h"
#include "disc/skeleton.h"
#include "disc/gs_vram.h"
#include "render/fight_renderer.h"
#include "scene/tex_atlas.h"

namespace t4r {

class Vfs;
struct SceneCamera;

struct SceneCharacter {
    // Parse the CHRTK4 block of `rec` (mesh, colours, skeleton) and find the motion bank in the
    // record before it (costume pairs share one bank, so also try two back, skeleton.md §5.1).
    bool load(Vfs&, int rec, std::string& err);
    // The shared motion bank (record 18): some characters' stances live there, not in their own
    // bank (motion_entries.md §4: Kazuya/Combot stance = shared entry 415).
    // MotionBank only borrows its bytes, so the character keeps its own copy of each bank.
    bool set_shared_bank(ByteSpan bank) {
        sbank_bytes_.assign(bank.begin(), bank.end());
        sbank_ready_ = sbank_.parse(sbank_bytes_) && sbank_.is_body_bank();
        return sbank_ready_;
    }
    // Re-skin to motion `entry` at time `t` (entry < 0 = bind pose). The browser's path, verified
    // in J3 (skeleton.md §5.7/§5.8): channels 3.. are bone quaternions; 0/1 root travel and 2 body
    // yaw are left to the caller's world matrix. `shared` samples the shared bank instead.
    void set_motion(int entry, float t, bool shared = false);
    // Pose from a capture (J8.0 --from-state): one skinning matrix per rig bone, S_k = B_k^-1 · W_k
    // (row-vector; character_render.md §2.1: W = rig+0x18C record +0x40, B = rig+0x194), so the
    // skinned points are already in world space (draw with an identity fighter matrix). Triangles
    // that name a bone past `nbones` are dropped.
    void set_skin(const std::vector<float>& skin, size_t nbones);
    int motion_entry() const { return motion_; }
    // Frames in `entry` of the own (or shared) bank; 0 when the bank or entry is missing.
    u32 frame_count(int entry, bool shared = false) const {
        const MotionBank& b = shared && sbank_ready_ ? sbank_ : mbank_;
        bool ready = shared ? sbank_ready_ : mbank_ready_;
        return ready && entry >= 0 && u32(entry) < b.entries() ? b.frame_count(u32(entry)) : 0;
    }
    float motion_time() const { return mtime_; }
    size_t triangles() const { return pos_.size() / 3; }
    const std::vector<std::array<float, 3>>& pos() const { return pos_; } // skinned, model space
    const std::vector<std::array<float, 3>>& nrm() const { return nrm_; }
    const std::vector<u32>& col() const { return col_; } // RGBA8888 little-endian (gs_vram.h)
    const std::vector<ChrTriangle>& tris() const { return tris_; }
    const GsVram* vram() const { return vram_.get(); } // the record's texture window
    bool bank_ready() const { return mbank_ready_; }
    uint32_t bank_entries() const { return mbank_ready_ ? mbank_.entries() : 0; }

  private:
    void apply_skin(const std::vector<float>& skin, size_t nbones, bool world);
    void init_pose_ram();
    Bytes data_;
    // A small EE RAM image holding what the ported body writer (fight/body_pose.h, the original's
    // 0x182D28) reads and writes: the channel table, the decoded records, a fighter, its rig, the rest
    // rotations and the node locals. Set up by load(); set_motion runs the writer on it.
    Bytes pose_ram_;
    ChrSkeleton sk_;
    std::vector<float> bind_;
    std::vector<ChrTriangle> tris_;
    Bytes mbank_bytes_, sbank_bytes_; // the banks' storage (MotionBank holds spans into these)
    MotionBank mbank_;
    bool mbank_ready_ = false;
    MotionBank sbank_; // the shared bank (record 18), when the caller set it
    bool sbank_ready_ = false;
    int motion_ = -1;
    float mtime_ = 0.f;
    std::vector<std::array<float, 3>> pos_, nrm_;
    std::vector<u32> col_;
    std::shared_ptr<GsVram> vram_;
};

// Record every texture corner of the character in the atlas plan (bounded decode, tex_atlas.h), before
// its first build_char_scene: the UVs do not depend on the pose.
void plan_char_textures(const SceneCharacter&, TexAtlas&);

// The character light rig the game uploads each frame (character_render.md §2.5, VU1 q6..13), with
// the light directions turned back into world space so any camera can use them.
struct CharLights {
    bool valid = false;
    float dir[3][3] = {};  // light k, world space
    float col[3][3] = {};  // light k colour (q10..12)
    float amb[3] = {};     // ambient (q13)
};

// Append the character to `out`: world = local · X (row-vector 4x4, the fighter matrix), projected
// by `cam`. With a valid rig, each corner is lit as VU1 0x58D/0x654 do:
// min(ambient + Σ colour_k · max(L_k · n̂, 0) · material, 255) (character_render.md §3, §4); without
// one, by fightshot's view-facing term.
void build_char_scene(const SceneCharacter&, const SceneCamera&, const float xform[16],
                      std::vector<FightVertex>& out, TexAtlas* atlas = nullptr, const CharLights* lights = nullptr);

} // namespace t4r
