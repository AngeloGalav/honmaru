#pragma once

// The stage's objects, as few bytes each: most of a stage is out of view, and to find that out from the objects themselves takes some
// lines of memory each (docs/specs/stage_fade.md §1, §2). For the picture only: what is told here is just what is surely out of view, and
// all the rest goes the game's own way. The words of an object that only that way writes (its places in the view) stay as they were
// while it is out of view; nothing reads them then.

#include <vector>

#include "base/bytes.h"

namespace t4r::fight {

// The stage's objects are new ones, or back at the start: all of this is made anew.
void stage_objects_anew();
void stage_objects_again(); // they were put back to what they were: every list is read again
u32 stage_objects_made();   // another number after each of these and of the next
// The object at `node` was moved, shown or hidden: from now on it goes the game's own way every time.
void stage_object_touched(ByteSpan ram, u32 node);
void stage_object_show(std::span<u8> ram, u32 node, u8 shown); // its word of whether it is there at all, which counts as a touch

// The frame's camera, for spheres in the world that are surely out of view.
struct OutOfView {
    float view[4][3], sides[2][3], size[2], near, shift;
    void look(ByteSpan ram);
    u32 hidden(const float* p) const; // of four, a bit each: p has four x, four y, four z, and how far each reaches
};

// The objects of the list at `root` (draw_nodes.md's), pass 0, that may be in view, in the list's order: `each(node)` for every one of them,
// which has to leave the object's word of whether it is seen. The others have it cleared.
class StageWalk {
  public:
    // Null: too many objects. On the game's thread; what is walked may then be walked on another one, while nobody touches an object.
    static StageWalk* of(std::span<u8> ram, u32 root);
    // Whether `of` would give this one again as it is. It may be asked while others walk it.
    bool still(ByteSpan ram, u32 root) const;
    template <class Each> void run(std::span<u8> ram, Each each) {
        begin(ram);
        run(ram, 0, n_, each);
    }
    // The same in pieces, on more than one thread if need be: `begin` before all of them, then each from a multiple of four on.
    u32 size() const { return n_; }
    void begin(ByteSpan ram); // for this frame's camera
    template <class Each> void run(std::span<u8> ram, u32 from, u32 to, Each each) { run(ram, from, to, each, [](u32) {}); }
    template <class Each, class Gone> void run(std::span<u8> ram, u32 from, u32 to, Each each, Gone gone) { // gone: before the word of one that no longer is seen is cleared
        for (u32 k = from; k < to; k += 4) {
            u32 out = hidden(k);
            for (u32 j = k; j < k + 4 && j < to; j++, out >>= 1) {
                if ((state_[j] & kOff) || ((out & 1) && !(state_[j] & kAlways))) {
                    if (state_[j] & kSeen)
                        gone(node_[j]), ram[node_[j] + 0xA4] = 0, state_[j] &= u8(~kSeen);
                    skipped(ram, j);
                } else {
                    each(node_[j]);
                    state_[j] = u8((state_[j] & ~kSeen) | (ram[node_[j] + 0xA4] ? kSeen : 0));
                }
            }
        }
    }

  private:
    enum : u8 { kAlways = 1, kOff = 2, kSeen = 4 };
    static constexpr u32 kMost = 4096;
    struct Record {
        float at[4]; // the middle, and how far it reaches
        u8 state;
    };
    static Record record(ByteSpan ram, u32 node);
    void make(ByteSpan ram);
    bool always(u32 node) const;
    u32 hidden(u32 k) const { return eye_.hidden(&place_[4 * size_t(k)]); } // of the four from k on
#if defined(T4R_CHECK_WALK)
    void skipped(std::span<u8> ram, u32 k);
#else
    void skipped(std::span<u8>, u32) {}
#endif

    const u8* ram_ = nullptr;
    u32 root_ = 0, first_ = 0, made_ = 0, used_ = 0, n_ = 0, checked_ = 0;
    u32 written_ = 0; // one that was found to be written where nobody said so
    const std::vector<u32>* loose_ = nullptr;
    std::vector<float> place_; // four x, four y, four z, four reaches, and so on
    std::vector<u32> node_;
    std::vector<u8> state_;
    OutOfView eye_{};
};

} // namespace t4r::fight
