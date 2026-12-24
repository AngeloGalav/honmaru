#pragma once

// The 3D picture as the game draws it (J8.6): each frame the ported drawing code writes the game's display list into its RAM,
// and the engine's GS draws it (docs/specs/draw_pass.md, gs_core.md). The GS's memory stays from frame to frame, as the console's:
// the loader's textures are sent once.

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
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
        bool has(ByteSpan ram, u32 model, bool moving) override;
        bool lit() const override { return !last_->shades.empty(); }
        u32 add(const gs::ModelAt& at) override { return drawn(at), u32(to->size() - 1); }
        bool has_posed(ByteSpan ram, u32 at, u32 bytes, u32 base, u32 offset) override;
        u32 add_posed(const gs::ModelAt& at, const gs::MeshSkin& skin) override {
            const auto copy = std::make_shared<gs::MeshSkin>();
            std::memcpy(static_cast<void*>(copy.get()), &skin, offsetof(gs::MeshSkin, bone) + sizeof skin.bone[0] * std::min(last_->bones, gs::MeshSkin::kBones));
            return drawn(at).skin = copy, u32(to->size() - 1);
        }
        u32 add_jointed(const gs::ModelAt& at, const gs::MeshJoints& joints) override {
            return drawn(at).joints = std::make_shared<gs::MeshJoints>(joints), u32(to->size() - 1);
        }
        u32 add_shadow_start() override {
            to->emplace_back().what = gs::Geometry::Model::kShadowStarts;
            return u32(to->size() - 1);
        }
        u32 add_keep(u32 page) override {
            auto& m = to->emplace_back();
            m.what = gs::Geometry::Model::kKeep, m.strength = page;
            return u32(to->size() - 1);
        }
        u32 add_shadow_end(u32 strength) override {
            auto& m = to->emplace_back();
            m.what = gs::Geometry::Model::kShadowEnds, m.strength = strength;
            return u32(to->size() - 1);
        }
        void image(ByteSpan ram, u32 data, u32 bytes, u32 place, u32 width, u32 format, u32 w, u32 h, u32 x, u32 y) override { now_->images.put_one(ram, data, bytes, place, width, format, w, h, x, y); }
        u32 add_flat(const gs::FlatLook& look, std::span<const gs::FlatCorner> corners) override;
        void owner(u32 of) override { now_ = &sets_[of]; }
        void textures_anew() override { now_->images.clear(); }
        void textures(ByteSpan ram, u32 at, u32 bytes) override { now_->images.put(ram, at, bytes); }
        void frame_done(); // lets go of what was not drawn for long
        std::vector<gs::Geometry::Model>* to = nullptr;

      private:
        struct Known {
            u32 sum = 0;
            std::shared_ptr<const gs::Mesh> mesh;
            u32 made = 0; // when, by the images
            u32 seen = 0; // frames_, when it was drawn last, and found to be what lies there
            std::vector<u16> pages; // of the images its looks are made of
            std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks;
        };
        struct Set { // an owner's
            gs::Images images;
            std::unordered_map<u32, Known> known;
        };
        gs::Geometry::Model& drawn(const gs::ModelAt& at); // the last one, once more
        bool look(Known& k); // its materials; whether it has them all
        std::unordered_map<u32, Set> sets_;
        Set* now_ = &sets_[0];
        u32 frames_ = 1;
        std::vector<u16> pages_;
        std::shared_ptr<const gs::Mesh> last_;
        std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks_;
    } stage_;
    gs::Gs gs_;
    gs::Geometry geometry_;
};

} // namespace t4r
