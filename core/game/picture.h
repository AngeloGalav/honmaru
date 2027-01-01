#pragma once

// The 3D picture as the game draws it (J8.6): each frame the ported drawing code writes the game's display list into its RAM,
// and the engine's GS draws it (docs/specs/draw_pass.md, gs_core.md). The GS's memory stays from frame to frame, as the console's:
// the loader's textures are sent once.

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <memory>
#include <mutex>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <deque>

#include "base/bytes.h"
#include "fight/draw_nodes.h"
#include "fight/draw_prepare.h"
#include "gs/draw.h"
#include "gs/geometry.h"
#include "gs/gs.h"
#include "gs/join.h"
#include "gs/runs.h"
#include "gs/sheet.h"
#include "gs/scene.h"
#include "gs/solid.h"
#include "platform/platform.h"
#include "scene/canvas.h"

namespace t4r {

class GamePicture {
public:
    GamePicture(Workers& workers, gs::Painter* painter) : gs_(&workers, painter ? painter->direct() : nullptr), geometry_(gs_) {
        for (gs::ModelSink*& to : pieces_to_)
            to = &pieces_.emplace_back(stock_);
        for (Models& m : pieces_)
            m.groups = ahead_, m.again = true;
    }
    ~GamePicture();
    GamePicture(const GamePicture&) = delete;
    // One frame, 640 by 448, from the RAM the ported code runs on. The caller has set the dispatcher's outside.
    void draw(std::span<u8> ram, const Canvas& cv);
    // The same for one nobody sees: what the drawing leaves in the RAM, and nothing for the painter. Not every frame can be: false, and nothing is done.
    bool pass(std::span<u8> ram);
    // The next fight's models and textures, while the VS screen is up: called once in each of its pictures. A helper makes them; without one, or while it
    // does not get to run, some are made here, for a few milliseconds.
    void prepare(ByteSpan ram, const Canvas& cv, bool all = false); // all: what is left of it, at once
    bool preparing() const { return prepare_.begun() && !(prepared_ && news_.empty()); } // not all is made yet, or told to the painter
    void prepare_none();  // no such fight comes, or it is there
    void prepare_pause(); // no helper is in the middle of it, until the next picture
    bool restore(ByteSpan gs_bin) { return gs_.restore(gs_bin); } // developer aid: the GS of the capture the RAM comes from
    bool timed = false; // developer aid: where the time goes, on stderr
    struct {
        u32 lists = 0, rest = 0;
        std::atomic<u32> geometry{0}; // maybe on another thread
    } spent; // microseconds, added up for whoever clears them
    bool helped = false; // there is a helper (platform/side.h)
    bool models = true; // the stage's models from its file; false: through the display list, to compare
    bool wide = true; // what is painted fills a wide screen (Canvas::scene)

private:
    size_t send(ByteSpan ram); // the lists to the GS
    void let_go(gs::Geometry::ModelList (&groups)[gs::ModelSink::kGroups]); // empties them, on a helper if there is one
    // The frame's lists, kept while the next one is written (gs/later.h): two frames may be on their way.
    struct Lists {
        std::unique_ptr<u8[]> bytes;
        u32 size = 0, room = 0;
        gs::Geometry::ModelList models, groups[gs::ModelSink::kGroups];
    } lists_[3];
    u32 turn_ = 0;
    // The stage's models, by where the loader put them (gs/scene.h).
    struct Stock;
    class Models final : public gs::ModelSink {
      public:
        explicit Models(Stock& stock) : stock_(stock), stage_(&stock.sets[0]), now_(stage_) {}
        bool has(ByteSpan ram, u32 model, bool fades) override;
        bool asked(ByteSpan ram, const gs::StillModel& still, gs::Geometry::Model& to); // as it will be drawn while it shows whole; false: it cannot be
        bool has_moving(ByteSpan ram, u32 model, gs::MovingModel& from, u32 which, bool last) override;
        bool lit() const override { return lit_; }
        u32 add(const gs::ModelAt& at) override { return placed(to->plain(), at, false), u32(to->size() - 1); }
        u32 add_later(const gs::ModelAt& at) override {
            auto& m = to->emplace_back();
            std::memcpy(static_cast<void*>(&m.at), &at, sizeof at);
            return m.what = gs::Geometry::Model::kNothing, u32(to->size() - 1);
        }
        void came(u32 number, bool is) override {
            if (auto& m = (*to)[number]; is)
                give(m), m.what = gs::Geometry::Model::kDraw;
        }
        bool has_posed(ByteSpan ram, u32 at, u32 bytes, u32 base, u32 offset) override;
        u32 add_posed(const gs::ModelAt& at, const gs::MeshSkin& skin) override {
            const auto copy = std::make_shared<gs::MeshSkin>();
            std::memcpy(static_cast<void*>(copy.get()), &skin, offsetof(gs::MeshSkin, bone) + sizeof skin.bone[0] * std::min(bones_, gs::MeshSkin::kBones));
            return drawn(at).skin = copy, u32(to->size() - 1);
        }
        u32 add_rig(ByteSpan ram, const gs::ModelAt& at, const gs::MeshSkin& lights, std::span<const gs::RigBatch> batches, u32& first) override;
        u32 add_jointed(const gs::ModelAt& at, const gs::MeshJoints& joints) override {
            return drawn(at).joints = std::make_shared<gs::MeshJoints>(joints), u32(to->size() - 1);
        }
        u32 add_shadow_start() override {
            to->emplace_back().what = gs::Geometry::Model::kShadowStarts;
            return u32(to->size() - 1);
        }
        bool keeps_unseen() override { return !stock_.leaves; }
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
        void image(ByteSpan ram, u32 data, u32 bytes, u32 place, u32 width, u32 format, u32 w, u32 h, u32 x, u32 y) override { const auto held = hold(); now_->images.put_one(ram, data, bytes, place, width, format, w, h, x, y); }
        u32 add_group(u32 k) override {
            auto& m = to->emplace_back();
            m.what = gs::Geometry::Model::kGroup, m.strength = k;
            return u32(to->size() - 1);
        }
        u32 add_one_of(u32 k, u32 number) override {
            auto& m = to->emplace_back();
            m.what = gs::Geometry::Model::kOneOf, m.strength = k, m.prim = number;
            return u32(to->size() - 1);
        }
        void group(u32 k) override { flats_rest(), to = &groups[k], to->clear(), asked_.clear(), when_ = again ? images_now() : 0; }
        void look_again() override;
        bool again = false; // what was asked for is remembered, for that
        u32 add_flat(const gs::FlatLook& look, std::span<const gs::FlatCorner> corners) override;
        bool more_flat(u32 number, const gs::FlatLook& look, std::span<const gs::FlatCorner> corners) override;
        void owner(u32 of) override { flats_rest(), now_ = of == 0 ? stage_ : &stock_.of(of); }
        void textures_anew() override {
            const auto held = hold();
            if (!std::exchange(stock_.ready, false))
                stock_.anew++, now_->images.again();
        }
        void textures(ByteSpan ram, u32 at, u32 bytes) override { const auto held = hold(); now_->images.put(ram, at, bytes); }
        // The materials that the one asked about last is drawn with when it shows whole, once.
        std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> take_looks() {
            const auto held = hold();
            if (!from_)
                return std::exchange(looks_, nullptr);
            return looks_ = nullptr, [](const Known& k) { return k.joined.mesh ? k.joined.looks : k.looks; }(*std::exchange(from_, nullptr));
        }
        void keep_places() { now_->images.keep_places(); }
        u32 made = 0; // lists of materials so far
        gs::Geometry::ModelList* to = nullptr;
        gs::Geometry::ModelList* groups = nullptr;

        struct Known {
            // (What every picture asks each of them about comes first.)
            u32 sum = 0;
            std::shared_ptr<const gs::Mesh> mesh;
            u32 seen = 0; // Stock::frames, when it was drawn last, and found to be what lies there
            u32 anew = 0; // Stock::anew when all its words were looked at
            u32 end = 0;  // of the model, by its header; of a posed block, how it was asked for
            std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks;
            gs::Images::Under under;  // these looks
            gs::Solid joined; // what is drawn of them when it shows whole and is not turned (gs/join.h)
            gs::Solid solid;  // and when it is turned
            gs::Solid faded;  // and when it has an alpha of its own, either way round: only of those that fade
            u64 row = 0;      // of the whole one (gs/runs.h)
            bool fades = false, tried = false; // whether it ever may; whether `faded` is what comes of these looks
            bool all = false; // the looks are all there
            u32 heads = 0, head = 0; // gs::heads_sum, of all and of the first
            struct Made {
                std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks;
                gs::Solid solid, joined, faded;
                bool tried = false;
            };
            std::vector<Made> before; // of each set of looks so far, also where nothing came of it: images that take turns find theirs again. Up to kSplits
        };
        struct Rig { // a fighter's pass, joined (gs/join.h)
            struct Batch {
                u32 at = 0;
                u64 mesh = 0; // its id
                u32 bone[gs::MeshSkin::kBones];
            };
            std::vector<Batch> of; // what it was made of
            std::vector<Known> meshes; // none: it cannot be
            std::vector<std::vector<u32>> bones; // of each, where they are
            u32 seen = 0;
            u8 times = 0; // it was made so often shortly after another time: one that keeps changing is left as it is
            u32 made = 0; // Stock::frames then
        };
        struct Moving { // its materials the last time, which hold as long as its headers and the images do
            std::vector<gs::MeshPart> parts;
            gs::Images::Under under;
            std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks;
        };
        struct Set { // an owner's
            gs::Images images;
            gs::SolidTexels texels;
            gs::Sheets sheets;
            std::unordered_map<u32, Known> known;
            struct Near {
                u32 model = 0;
                Known* it = nullptr;
            };
            std::array<Near, 1024> near{}; // those of `known` asked for last, each at its place by the model: most are found here. Empty whenever one goes
            static constexpr u32 near_of(u32 model) { return (model >> 4 ^ model >> 14) % 1024; }
            std::unordered_map<u64, Moving> moving; // by the model and which
            std::unordered_map<u32, Rig> rigs; // by the first batch
            std::mutex lock;
        };

      private:
        static constexpr u32 kLooked = 32; // pictures in a row until all that tells a model from another is read again, each model's in another one
        u32 images_now() { const auto held = hold(); return now_->images.now(); }
        std::vector<Known*> asked_; // for each of `to`; they stay where they are until the frame is done
        Known* known_ = nullptr;    // the last one
        u32 when_ = 0;              // the images' count when the first was asked for
        // The stage's set has two users while there is a helper; the others have one.
        std::unique_lock<std::mutex> hold() { 
            if (!stock_.shared || now_ != stage_)
                return {};
            for (u32 k = 0; k < 200; k++) // it is never held for long: to sleep and be woken takes longer
                if (std::unique_lock<std::mutex> held(now_->lock, std::try_to_lock); held)
                    return held;
            return std::unique_lock(now_->lock);
        }
        Known* posed(ByteSpan ram, u32 at, u32 bytes, u32 base, u32 offset); // the block's mesh, if it has one
        gs::Geometry::Model& placed(gs::Geometry::Model& m, const gs::ModelAt& at, bool held); // the last one, once more; held: `hold` is
        gs::Geometry::Model& drawn(const gs::ModelAt& at, bool held = false) { return placed(to->emplace_back(), at, held); }
        bool look(Known& k); // its materials; whether it has them all
        Stock& stock_;
        Set* const stage_;
        Set* now_;
        struct Flat { // a flat thing's look, whose material holds as long as no other image comes to its places
            gs::FlatLook look;
            std::shared_ptr<const gs::Material> made; // none: to be looked up
            Set* of = nullptr;
            gs::Images::Under under;
            u32 top = 0; // of a look that is only added: the most of any colour in its texture
        };
        // The looks of late: a broken pane's splinters go through a dozen strengths in turn. Each has its place by what it is, those of one texture side by side by
        // their strength.
        static constexpr u32 kFlats = 128, kFlatsKept = 60; // pictures without one, then all are let go of
        std::vector<Flat> flats_; // none before the first
        u32 flats_seen_ = 0;      // Stock::frames then
        Flat& flat_of(const gs::FlatLook& look) {
            if (flats_.empty())
                flats_.resize(kFlats);
            flats_seen_ = stock_.frames;
            const u64 all = look.texture ^ look.edges << 7 ^ look.test << 21 ^ (look.blend & 0xFFFFFFFF) << 13 ^ u64(look.prim) << 40;
            return flats_[(((u32(all) ^ u32(all >> 32)) * 0x9E3779B1u >> 25) + u32(look.blend >> 32)) % kFlats];
        }
        void flats_rest() {
            if (!flats_.empty() && stock_.frames - flats_seen_ > kFlatsKept)
                flats_.clear();
        }
        std::shared_ptr<const gs::Material> flat_look(const gs::FlatLook& look, std::span<const gs::FlatCorner> corners);
        static bool fits(const Flat& flat, std::span<const gs::FlatCorner> corners);
        u32 put_flat(std::shared_ptr<const gs::Material> made, const gs::FlatLook& look, std::span<const gs::FlatCorner> corners, u32 by);
        bool same_flat(Flat& flat, const gs::FlatLook& look) { return flat.made && flat.of == now_ && flat.look == look && now_->images.still(flat.under); }
        // The last one: one that is known, or one of this frame's own. Of the first only what is drawn is copied: to count the holders of all it has costs more than the rest.
        const Known* from_ = nullptr;
        std::shared_ptr<const gs::Mesh> last_;
        std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks_;
        bool lit_ = false;
        u32 bones_ = 0;
        void own(const std::shared_ptr<const gs::Mesh>& mesh, std::shared_ptr<const std::vector<std::shared_ptr<const gs::Material>>> looks) {
            from_ = nullptr, last_ = mesh, looks_ = std::move(looks), lit_ = !mesh->shades.empty(), bones_ = mesh->bones;
        }
        void give(gs::Geometry::Model& m) { // the last one, to one that knows where it is
            if (from_) {
                const auto held = hold();
                give_held(m);
            } else
                give_held(m);
        }
        void give_held(gs::Geometry::Model& m) {
            const auto give = [&m](const auto& mesh, const auto& looks, u64 row) { // it may have them from the last time
                if (m.mesh != mesh)
                    m.mesh = mesh;
                if (m.looks != looks)
                    m.looks = looks;
                m.row = row;
            };
            if (!from_)
                return give(last_, looks_, 0);
            const Known& k = *from_;
            const bool whole = m.at.alpha == 1;
            if (!whole && k.faded.mesh)
                give(k.faded.mesh, k.faded.looks, k.faded.row);
            else if (const gs::Solid& to = whole && k.joined.mesh && (k.joined.turned || !m.at.turned) ? k.joined : k.solid; whole && to.mesh)
                give(to.mesh, to.looks, to.row);
            else
                give(k.mesh, k.looks, k.row);
        }
    };
    // Of a frame nobody sees: it says yes to all, and only takes the images that come to the stage and stay there.
    class Unseen final : public gs::ModelSink {
      public:
        explicit Unseen(Models& images) : images_(images) {}
        void owner(u32 of) override { of_ = of; }
        void textures_anew() override { images_.owner(of_), images_.textures_anew(), images_.owner(0); }
        void textures(ByteSpan ram, u32 at, u32 bytes) override { if (of_ == 0 || of_ == kPeople) images_.owner(of_), images_.textures(ram, at, bytes), images_.owner(0); }
        void image(ByteSpan, u32, u32, u32, u32, u32, u32, u32, u32, u32) override {}
        u32 add_flat(const gs::FlatLook&, std::span<const gs::FlatCorner>) override { return 0; }
        bool more_flat(u32, const gs::FlatLook&, std::span<const gs::FlatCorner>) override { return true; }
        bool has(ByteSpan, u32, bool) override { return true; }
        bool has_moving(ByteSpan, u32, gs::MovingModel&, u32, bool) override { return true; }
        bool lit() const override { return false; }
        u32 add(const gs::ModelAt&) override { return 0; }
        u32 add_later(const gs::ModelAt&) override { return 0; }
        void came(u32, bool) override {}
        bool has_posed(ByteSpan, u32, u32, u32, u32) override { return true; }
        u32 add_posed(const gs::ModelAt&, const gs::MeshSkin&) override { return 0; }
        u32 add_shadow_start() override { return 0; }
        u32 add_keep(u32) override { return 0; }
        u32 add_shadow_end(u32) override { return 0; }
        u32 add_jointed(const gs::ModelAt&, const gs::MeshJoints&) override { return 0; }
        u32 add_group(u32) override { return 0; }
        void group(u32) override {}

      private:
        Models& images_;
        u32 of_ = 0; // set by the game's thread alone: a helper draws the stage's own
    };
    // What both sinks of a frame draw from. Those beside the game's thread keep to sets nobody else has in hand, or to the stage's, which has a lock.
    struct Stock {
        std::unordered_map<u32, Models::Set> sets; // each stays where it is
        std::mutex finding; // two threads may ask for a new one
        Models::Set& of(u32 owner) {
            const auto held = shared ? std::unique_lock(finding) : std::unique_lock<std::mutex>();
            return sets[owner];
        }
        u32 frames = 1;
        u32 stage_since = 0; // the frame in which this stage's images came: its models seen since then stay as long as it does
        bool shared = false; // there is a helper
        bool solids = false; // the painter takes them (gs/solid.h)
        bool joins = true; // it takes parts joined (gs/join.h)
        bool sheets = true; // also those of several textures (gs/sheet.h)
        bool packs = false; // and in full colour (gs/pack.h)
        bool rows = false; // a stage's neighbours in one (gs/runs.h)
        bool leaves = false; // it wants nothing that is beside the picture
        void made_for(gs::Painter* p) {
            set(solids, !p || p->direct()->solids());
            set(joins, !p || p->direct()->joins());
            set(sheets, !p || p->direct()->sheets());
            set(packs, p && p->direct()->packs());
            leaves = p && p->direct()->leaves_out();
            rows = leaves && p->direct()->joins() && p->direct()->rows();
        }
        static void set(bool& now, bool to) { // a helper that is ahead with the stage reads both: it is not to be there when one changes
            if (now != to)
                fight::stage_ahead_drop(), now = to;
        }
        bool ready = false; // the stage's textures were made anew already, by prepare()
        std::atomic<u32> anew{1}; // counts the times they were: nothing known from before is taken for what it was without a look
        void put_back() { // (a helper may be ahead with the stage)
            for (auto& [of, set] : sets) {
                const auto held = shared ? std::unique_lock(set.lock) : std::unique_lock<std::mutex>();
                set.images.put_back();
            }
        }
        void frame_done(); // lets go of what was not drawn for long
    } stock_;
    Models stage_{stock_}, flocks_{stock_}, broken_{stock_}, rigs_[2]{Models(stock_), Models(stock_)}; // the last four on a helper
    gs::ModelSink* const rigs_to_[2] = {&rigs_[0], &rigs_[1]};
    std::deque<Models> pieces_; // the stage's, one for each piece, on a helper or not
    gs::ModelSink* pieces_to_[gs::ModelSink::kPieces];
    gs::Geometry::ModelList ahead_[gs::ModelSink::kGroups]; // theirs, changed for the list's own once the frame is written
    fight::DrawPrepare prepare_;
    std::unordered_set<const gs::Material*> told_; // of this fight's
    std::unique_ptr<gs::Runs::Still> still_;       // the stage's rows, while they are made
    struct Told;
    void make(); // some of what is listed, on a helper or not
    void made(); // it is in nobody's hands any more
    enum Pace : u32 { kAsLong, kShort, kStop }; // as it takes; a few milliseconds; not one more
    std::atomic<u32> pace_{kAsLong};
    bool making_ = false, prepared_ = false; // begun, on whichever thread; all is made
    ByteSpan making_from_;
    gs::Geometry::ModelList unseen_; // nothing is drawn
    std::vector<std::shared_ptr<const gs::Material>> news_, news_made_; // not told to the painter yet; those a helper adds to
    std::mutex news_lock_;                                              // the second's
    gs::Gs gs_;
    gs::Geometry geometry_;
};

} // namespace t4r
