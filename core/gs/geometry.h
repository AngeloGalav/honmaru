#pragma once

// The game's geometry programs, the engine's own versions: what VU1 does with the batches of a display list
// (docs/specs/vu1_programs.md). They read and write the same data memory as the original, so a packet sent by a later
// call, or a word the original leaves from an earlier batch, comes out the same.

#include <memory>

#include "base/near_map.h"
#include "gs/material.h"
#include "gs/mesh.h"
#include "gs/scene.h"
#include "gs/vif.h"

namespace t4r::gs {

typedef float F4 __attribute__((vector_size(16)));
typedef s32 I4 __attribute__((vector_size(16)));

class Runs;

class Geometry : public Vif1 {
  public:
    explicit Geometry(Gs& gs);
    ~Geometry();
    struct Model { // of the scene's, in place of its packets. What every one needs comes first, and the lit ones' matrices are last, in `at`: the
                   // list is new to the caches each frame, so what is not touched costs nothing.
        Model() {} // written out, or it would be cleared first
        std::shared_ptr<const Mesh> mesh;
        std::shared_ptr<const std::vector<std::shared_ptr<const Material>>> looks; // of its parts; null among them: by its header
        u64 row = 0; // what it can be drawn in a row with (gs/runs.h); 0: nothing
        enum { kDraw, kShadowStarts, kShadowEnds, kFlat, kKeep, kGroup, kOneOf, kNothing } what = kDraw;
        bool plain = false; // kDraw, and of the rest only what stands above and `at` was ever set (ModelList)
        u32 prim = 0;
        std::shared_ptr<const MeshSkin> skin; // of a fighter's
        std::shared_ptr<const MeshJoints> joints; // of a thing of two bones
        ModelAt at;
        std::shared_ptr<const Material> look; // of something flat
        std::vector<FlatCorner> corners;
        bool linear = false;
        u32 strength = 0; // of the shadow; or the kept picture's page; or the group's number (and `prim` which of it, for one alone)
    };
    // A picture's models. A stage's are nearly the same ones each time: what was there stays when the list is begun anew, so that one that comes to its old
    // place takes no mesh and no look (their counts come from the memory), and writes nothing but where it is.
    class ModelList {
      public:
        size_t size() const { return n_; }
        Model* begin() { return all_.data(); }
        Model* end() { return all_.data() + n_; }
        const Model* begin() const { return all_.data(); }
        const Model* end() const { return all_.data() + n_; }
        Model& operator[](size_t k) { return all_[k]; }
        Model& back() { return all_[n_ - 1]; }
        Model& emplace_back() { // a new one
            if (n_ == all_.size())
                all_.emplace_back();
            else
                std::destroy_at(&all_[n_]), std::construct_at(&all_[n_]);
            return all_[n_++];
        }
        Model& plain() { // one whose mesh, looks, row and place are all still to be set: they are another one's
            if (n_ < all_.size() && all_[n_].plain)
                return all_[n_++];
            Model& m = emplace_back();
            return m.plain = true, m;
        }
        void resize(size_t n) { // fewer
            all_.resize(n_ = n);
        }
        void clear() { // what this time did not come to is let go of; all of it when nothing came for a while
            if (n_)
                all_.resize(n_), idle_ = 0;
            else if (!all_.empty() && ++idle_ > 8)
                all_.clear();
            n_ = 0;
        }
        void drop() { all_.clear(), n_ = 0; }

      private:
        std::vector<Model> all_;
        size_t n_ = 0;
        u32 idle_ = 0;
    };
    std::span<const Model> models; // the frame's
    std::span<const Model> groups[ModelSink::kGroups]; // and those that stand for one mark
    void frame_done(); // lets go of the blocks that were not drawn for long
    Runs& runs() { return *runs_; } // for Runs::take

  protected:
    void run(u32 pc) override;
    bool block(u32 at, ByteSpan data) override;
    void marked(u32 number) override;

  private:
    void draw(const Model& m);
    size_t row(std::span<const Model> list, size_t k); // how many from there on are drawn as one (gs/runs.h)
    void beside(const Model& m, const MeshPlace& p, const MeshPlace& in, const PartSight& sight, bool all);
    enum class Stage { plain, scroll, lit };
    void stage(Stage kind);              // 0x295, 0x456, 0x65
    void light_strip(u32 in, u32 out, u32 n); // the second pass of 0x65
    void reflection();                   // 0x3ED
    void projected(bool cull);           // 0x37D, 0x780
    void skin(u32 at);                   // 0x58D, 0x588
    void segment();                      // 0x654
    void two_bones();                    // 0x318
    void silhouette();                   // 0x3B9
    void particles();                    // 0x4D5, 0x560
    void load_instance();                // 0x53

    F4 f(u32 q) const { return *reinterpret_cast<const F4*>(mem + (q & 1023) * 16); }
    I4 i(u32 q) const { return *reinterpret_cast<const I4*>(mem + (q & 1023) * 16); }
    s32 w(u32 q, u32 k) const { return reinterpret_cast<const s32*>(mem + (q & 1023) * 16)[k]; }
    void set(u32 q, F4 v) { *reinterpret_cast<F4*>(mem + (q & 1023) * 16) = v; }
    void set(u32 q, I4 v) { *reinterpret_cast<I4*>(mem + (q & 1023) * 16) = v; }
    void set(u32 q, u32 k, s32 v) { reinterpret_cast<s32*>(mem + (q & 1023) * 16)[k] = v; }
    void copy(u32 to, u32 from, u32 n);
    void judge(F4 v); // the guard band: one more judgement
    bool turned(F4 p); // the sign of the triangle's area over the last three places, and the next history

    struct Known { // a static block of the lists, by its address
        u32 size = 0, sum = 0; // the sum of some of its words: another model may have been loaded there
        std::shared_ptr<const Mesh> mesh;
        u32 seen = 0; // frames_, when it was drawn last
        u32 heads = 0; // heads_sum
    };
    NearMap<u32, Known, 12> known_;
    std::unique_ptr<Runs> runs_;
    u32 frames_ = 0;
    u32 instance_ = 0; // counts them
    F4 clip_from_model_[4]{}, lights_[3]{}, colours_[4]{}, view_[4]{}, light0_{};
    F4 last_[2]{};       // the previous two places (stage and two-bone strips)
    F4 last_char_[2]{};  // the same of the fighters' strips
    u32 history_ = 0;    // the clip judgements, six bits each
    u32 kick_ = 0;       // the packet a later call sends
    u32 segment_header_ = 0;
    struct {
        F4 tag[5], rgb, fade, origin, box, slope, st;
        s32 mask, time;
    } dust_{};
};

} // namespace t4r::gs
