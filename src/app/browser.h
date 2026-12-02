#pragma once

// The asset browser (plan J2): lists the DATA.BIN records, scrolls with the virtual pad, verifies the
// selected record's checksum, and previews the selection: decoded TIM2 textures (J3) or a hex head.

#include <string>
#include <vector>

#include "app/screen.h"
#include "base/bytes.h"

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

    // Decoded preview of the selected record (image 0 of its TIM2 container), cached per record.
    int preview_rec_ = -1;
    std::vector<u32> preview_; // RGBA8, preview_w_ x preview_h_
    int preview_w_ = 0, preview_h_ = 0;
    std::string preview_label_;
};

} // namespace t4r
