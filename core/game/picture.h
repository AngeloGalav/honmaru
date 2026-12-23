#pragma once

// The 3D picture as the game draws it (J8.6): each frame the ported drawing code writes the game's display list into its RAM,
// and the engine's GS draws it (docs/specs/draw_pass.md, gs_core.md). The GS's memory stays from frame to frame, as the console's:
// the loader's textures are sent once.

#include <atomic>
#include <memory>
#include <span>

#include "base/bytes.h"
#include "gs/draw.h"
#include "gs/geometry.h"
#include "gs/gs.h"
#include "scene/canvas.h"

namespace t4r {

class GamePicture {
public:
    GamePicture(Workers& workers, gs::Painter* painter) : gs_(&workers, painter ? painter->direct() : nullptr), geometry_(gs_) {}
    // One frame, 640 by 448, from the RAM the ported code runs on. The caller has set the dispatcher's outside.
    void draw(std::span<u8> ram, const Canvas& cv);
    bool restore(ByteSpan gs_bin) { return gs_.restore(gs_bin); } // developer aid: the GS of the capture the RAM comes from
    bool timed = false; // developer aid: where the time goes, on stderr
    struct {
        u32 lists = 0, rest = 0;
        std::atomic<u32> geometry{0}; // maybe on another thread
    } spent; // microseconds, added up for whoever clears them
    bool wide = true; // what is painted fills a wide screen (Canvas::scene)

private:
    size_t send(ByteSpan ram); // the lists to the GS
    // The frame's lists, kept while the next one is written (gs/later.h): two frames may be on their way.
    struct Lists {
        std::unique_ptr<u8[]> bytes;
        u32 size = 0, room = 0;
    } lists_[3];
    u32 turn_ = 0;
    gs::Gs gs_;
    gs::Geometry geometry_;
};

} // namespace t4r
