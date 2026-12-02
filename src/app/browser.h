#pragma once

// The asset browser (plan J2): lists the DATA.BIN records, scrolls with the virtual pad, verifies the
// selected record's checksum, and previews the selection: decoded TIM2 textures (J3, L1/R1 to browse
// the images of a record), a rotating CHRTK4 vertex cloud (J3), or a hex head.

#include <string>
#include <vector>

#include "app/screen.h"
#include "base/bytes.h"
#include "disc/data_bin.h"

namespace t4r {

class BrowserScreen : public Screen {
public:
    void on_pad(Engine&, uint32_t pressed) override;
    void draw(Engine&, Framebuffer&) override;

private:
    void move(int delta);
    void ensure_list(Engine&);
    void refresh_preview(Engine&);

    std::vector<int> recs_; // non-empty record numbers
    size_t sel_ = 0, top_ = 0;
    std::string status_;

    // Decoded preview of the selected record: every TIM2 image across its blocks, one decoded at a
    // time (L1/R1 browse). Cached until the selection or the chosen image changes.
    int preview_rec_ = -1;
    Bytes data_; // decompressed selected record
    std::vector<BlockDirEntry> blocks_; // its blocks; one full-record span when not a blockdir
    struct Item {
        u32 blk, img;
    };
    std::vector<Item> items_;
    size_t item_ = 0;
    bool preview_dirty_ = true;
    std::vector<u32> preview_; // RGBA8, preview_w_ x preview_h_
    int preview_w_ = 0, preview_h_ = 0;
    std::string preview_label_;

    // CHRTK4 records with no TIM2: batch vertices as a slowly rotating point cloud (J3 preview).
    std::vector<float> mesh_; // xyz triples
    std::vector<u32> mesh_col_; // per vertex
    float mesh_lo_[3] = {}, mesh_hi_[3] = {};
    std::string mesh_label_;
    u32 tick_ = 0;
};

} // namespace t4r
