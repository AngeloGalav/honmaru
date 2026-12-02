#pragma once

// The asset browser (plan J2): lists the DATA.BIN records, scrolls with the virtual pad, verifies the
// selected record's checksum, and shows its decoded head. J3 adds texture and model previews here.

#include <string>
#include <vector>

#include "app/screen.h"

namespace t4r {

class BrowserScreen : public Screen {
public:
    void on_pad(Engine&, uint32_t pressed) override;
    void draw(Engine&, Framebuffer&) override;

private:
    void move(int delta);

    std::vector<int> recs_; // non-empty record numbers
    size_t sel_ = 0, top_ = 0;
    std::string status_;
    void ensure_list(Engine&);
};

} // namespace t4r
