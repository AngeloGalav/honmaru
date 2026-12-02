#pragma once

// The software framebuffer the engine draws into (the GS memory model of J3 will sit behind the same
// interface). Pixels are RGBA8 in memory order (u32 little-endian 0xAABBGGRR), which is SDL_PIXELFORMAT_RGBA32.

#include <string>

#include "base/bytes.h"

namespace t4r {

class Framebuffer {
public:
    void resize(int w, int h);
    int width() const { return w_; }
    int height() const { return h_; }
    const u32* pixels() const { return px_.data(); }
    u32* pixels() { return px_.data(); }
    size_t pitch() const { return size_t(w_) * 4; }

    void clear(u32 rgba);
    void fill_rect(int x, int y, int w, int h, u32 rgba);
    void hline(int x0, int x1, int y, u32 rgba);
    void text(int x, int y, const std::string& s, u32 rgba, int scale = 1);
    // Blit an RGBA8 image (same memory order) at (x, y).
    void blit(int x, int y, int w, int h, const u32* src);

private:
    void set(int x, int y, u32 rgba) {
        if (x >= 0 && x < w_ && y >= 0 && y < h_)
            px_[size_t(y) * w_ + x] = rgba;
    }

    int w_ = 0, h_ = 0;
    std::vector<u32> px_;
};

// Pack components the way the framebuffer stores them (R in the low byte).
inline constexpr u32 rgba(u8 r, u8 g, u8 b, u8 a = 255) { return u32(r) | (u32(g) << 8) | (u32(b) << 16) | (u32(a) << 24); }

} // namespace t4r
