#pragma once

// The GS side of the 2D layout engine (docs/specs/layout2d.md §2.4–2.6): the register writes and sprites that
// t4r::fight::layout_draw sends, drawn in software. Pictures come from their TIM2 headers in RAM. The GS's
// integer rules are those of src/scene/gs_sprites (CoreGS, facts only):
// - sprite coverage: pixel n is covered when n·16 is in [min, max);
// - UV in 10.4 fixed point, rounded down; nearest or bilinear texels, the texture repeating at TW, TH;
// - MODULATE, DECAL, HIGHLIGHT and HIGHLIGHT2;
// - the ALPHA blend and COLCLAMP;
// - the alpha test (ATE, ATST, AREF, AFAIL) and the depth test (ZTE, ZTST) against a 24-bit depth buffer.
//   Depth comes from the second vertex. The buffer is cleared to 0 per frame and written when both tests
//   pass (inferred: ZBUF_2 is not read).
//
// The depth buffer and the decoded pictures persist between frames; call begin_frame() first.

#include <unordered_map>
#include <vector>

#include "fight/layout2d.h"
#include "scene/hud_lists.h"

namespace t4r {

class LayoutRaster {
public:
    void begin_frame(int w, int h);
    // Draws the commands over px (w × h, 0xAABBGGRR); returns the number of sprites drawn.
    int draw(std::span<const u8> ram, const std::vector<fight::LayoutGsCmd>& cmds, u32* px, int w, int h);

private:
    std::vector<u32> z_;
    struct Tex {
        u64 tex0 = 0;
        RamPicture pic;
        bool ok = false;
    };
    std::unordered_map<u32, Tex> cache_; // by picture header
};

} // namespace t4r
