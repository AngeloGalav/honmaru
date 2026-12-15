#pragma once

// The asset browser (plan J2): lists the DATA.BIN records, scrolls with the virtual pad, verifies the
// selected record's checksum, and previews the selection: decoded TIM2 textures and GIF texture
// packets (J3, L1/R1 to browse), a rotating character/stage point cloud (J3), or a hex head.

#include <string>
#include <vector>

#include "app/screen.h"
#include "base/bytes.h"
#include "disc/chrmesh.h"
#include "disc/data_bin.h"
#include "disc/motiondec.h"
#include "disc/skeleton.h"

namespace t4r {

class BrowserScreen : public Screen {
public:
    void on_pad(Engine&, uint32_t pressed) override;
    void draw(Engine&, Framebuffer&) override;

private:
    struct Item {
        u32 blk, idx;
        u8 kind; // 0 TIM2 image, 1 GIF texture packet, 2 character mesh (blk), 3 stage mesh (idx)
    };

    void move(int delta);
    void ensure_list(Engine&);
    void refresh_preview(Engine&);
    void build_mesh(Engine&, const Item&);

    std::vector<int> recs_; // non-empty record numbers
    size_t sel_ = 0, top_ = 0;
    std::string status_;

    // Decoded preview of the selected record: TIM2 images and GIF texture packets across its
    // blocks, plus a mesh item when the record holds a CHRTK4 character or MAPTK4 stage; one is
    // decoded at a time (L1/R1 browse). Cached until the selection or the chosen item changes.
    int preview_rec_ = -1;
    Bytes data_; // decompressed selected record
    std::vector<BlockDirEntry> blocks_; // its blocks; one full-record span when not a blockdir
    std::vector<Item> items_;
    size_t item_ = 0;
    bool preview_dirty_ = true;
    std::vector<u32> preview_; // RGBA8, preview_w_ x preview_h_
    int preview_w_ = 0, preview_h_ = 0;
    std::string preview_label_;

    // Mesh preview: batch vertices as a slowly rotating point cloud (J3). Built once per record
    // when its mesh item is selected (mesh_ready_). Characters keep their triangles + skeleton so
    // L2/R2 can cycle test poses (bind, bend7, bend14, both).
    int mesh_kind_ = 0; // 0 none, 1 CHRTK4 character, 2 MAPTK4 stage
    size_t mesh_item_ = size_t(-1); // items_ index the current mesh was built from
    bool mesh_ready_ = false;
    std::vector<float> mesh_; // xyz triples
    std::vector<u32> mesh_col_; // per vertex
    float mesh_lo_[3] = {}, mesh_hi_[3] = {};
    std::string mesh_label_;
    std::string mesh_label0_; // without the pose suffix
    u32 tick_ = 0;
    void apply_pose();
    void frame_mesh();
    int pose_ = -1; // -1 until options are read; then 0..3
    Bytes mbank_bytes_; // the bank's storage (MotionBank holds spans into it)
    MotionBank mbank_; // the character's motion bank (record before the model, §5.1)
    bool mbank_ready_ = false;
    int motion_ = -1; // -1 = bind/bend poses (L2/R2), >= 0 = playing this motion entry
    float mtime_ = 0.f; // motion clock in frames, advances 1/60 s per browser frame
    bool frame_dirty_ = true; // reframe on next apply_pose (motion changed / mesh rebuilt)
    std::vector<ChrTriangle> chr_tris_;
    std::vector<u32> chr_col_; // per-vertex texture colours (pose independent)
    ChrSkeleton chr_sk_;
    bool chr_sk_ready_ = false;
    std::vector<float> chr_bind_;
};

} // namespace t4r
