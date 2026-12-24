#pragma once

// The front end's backdrop video (menus.md §9.15): the looping IPU stream behind the select screen (mode 6,
// file 0x8A) and the title (mode 1, file 0x77). It reads the stream from the game's RAM, keeps the player's
// position as 0x2272A0 does, decodes frames with the IPU's IDEC (core/video) and draws the picture as
// 0x1FEA70 / 0x24F758 do: one sprite, scaled by the level fade's G and modulated by its L, before the lists.

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "base/bytes.h"
#include "scene/canvas.h"

namespace t4r {

// A stream's pictures decoded beforehand, for a port on a slow machine: they never change. `sum` is the stream's, BackdropVideo::sum().
struct BackdropPictures {
    u64 sum = 0;
    u32 frames = 0, w = 0, h = 0;
    std::vector<u32> px;     // one picture after the other
    std::vector<u64> blocks; // or in blocks of 4 by 4 pixels (gs::Texture::blocks), for a big one: a little off, and only for a painter that takes them
};

class BackdropVideo {
public:
    // Finds the stream of `mode` (1 or 6) in ram (the loaded-file table 0x1B213C0) and reads its container.
    bool load(std::span<const u8> ram, u32 mode, std::string& err);
    bool read(std::span<const u8> ram, u32 file, std::string& err); // the same of a file at that place
    bool loaded() const { return frames_ > 0; }

    // Decoded beforehand, from any thread, for the rest of the program's life; one for each stream.
    static void know(BackdropPictures all);
    BackdropPictures decoded(); // all of them now, for know()
    u64 sum() const { return sum_; }
    static u64 last(); // the sum of the stream read last, by whichever: what a port may have the pictures of; 0: none yet

    // The player's position (8.8 frames). start() is where 0x226E88 leaves it: the first tick shows frame 0.
    void start() { pos_ = limit_; }
    void set_position(u32 pos) { pos_ = pos; }
    // One game frame of 0x2272A0(0x80): position += (step·0x80) >> 8, back to 0 at frames << 8.
    void tick();

    // Draws the current frame over the canvas (640x448) as 0x1FEA70 does for the loaded mode, with the
    // scales s32 0x39B118 / 0x39B11C and the level s32 0x39B120 read from ram.
    void draw(std::span<const u8> ram, const Canvas& cv);

private:
    const BackdropPictures* known() const;
    const u32* frame(u32 k); // decoded, row-major w x h RGBA

    Bytes stream_; // the stream's entry (from its header to the end of its last frame)
    u64 sum_ = 0;
    u32 mode_ = 0, mbw_ = 0, mbh_ = 0, frames_ = 0, step_ = 0, pos_ = 0, limit_ = 0;
    std::vector<std::pair<u32, u32>> index_; // per frame: (offset in stream_, size)
    // Only the picture shown is kept: a whole loop of them is over 100 MB, more than a small console has.
    std::vector<u32> picture_;
    u32 held_ = ~0u;                          // which one it is
    std::shared_ptr<const gs::Texture> kept_; // the same for a painter
};

} // namespace t4r
