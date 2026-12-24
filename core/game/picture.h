#pragma once

// The 3D picture as the game draws it (J8.6): each frame the ported drawing code writes the game's display list into its RAM,
// and the engine's GS draws it (docs/specs/draw_pass.md, gs_core.md). The GS's memory stays from frame to frame, as the console's:
// the loader's textures are sent once.

#include <atomic>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#include "base/bytes.h"
#include "gs/draw.h"
#include "gs/geometry.h"
#include "gs/gs.h"
#include "gs/scene.h"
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
    bool models = true; // the stage's models from its file; false: through the display list, to compare
    bool wide = true; // what is painted fills a wide screen (Canvas::scene)

private:
    size_t send(ByteSpan ram); // the lists to the GS
    // The frame's lists, kept while the next one is written (gs/later.h): two frames may be on their way.
    struct Lists {
        std::unique_ptr<u8[]> bytes;
        u32 size = 0, room = 0;
        std::vector<gs::Geometry::Model> models;
    } lists_[3];
    u32 turn_ = 0;
    // The stage's models, by where the loader put them (gs/scene.h).
    class Models final : public gs::ModelSink {
      public:
        bool has(ByteSpan ram, u32 model) override;
        u32 add(const gs::ModelAt& at) override { return to->push_back({last_, at, looks_}), u32(to->size() - 1); }
        void textures_anew() override { images_.clear(); }
        void textures(ByteSpan ram, u32 at, u32 bytes) override { images_.put(ram, at, bytes); }
        std::vector<gs::Geometry::Model>* to = nullptr;

      private:
        struct Known {
            u32 sum = 0;
            std::shared_ptr<const gs::Mesh> mesh;
            u32 made = 0; // when, by the images
            std::vector<u16> pages; // of the images its looks are made of
            std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks;
        };
        std::unordered_map<u32, Known> known_;
        std::shared_ptr<const gs::Mesh> last_;
        std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks_;
        gs::Images images_;
    } stage_;
    gs::Gs gs_;
    gs::Geometry geometry_;
};

} // namespace t4r
