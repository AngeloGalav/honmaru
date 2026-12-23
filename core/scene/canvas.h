#pragma once

// Where the 2D layers draw: pixels of 640 by 448 in memory, or a GS painter (gs/draw.h), which keeps the picture on the
// GPU at the window's size. Each layer's lowest routine asks painter() first and hands its shape over with sprite() or
// triangle(); the software way below it stays the reference.

#include <memory>

#include "gs/draw.h"

namespace t4r {

class Canvas {
public:
    static constexpr u32 kScreen = 0x10000, kScreenDepth = 0x10001; // pages no GS buffer has

    Canvas(u32* px, int w, int h) : px(px), w(w), h(h) {}
    explicit Canvas(gs::Painter& painter, int w = 640, int h = 448) : w(w), h(h), painter_(&painter) {}

    u32* px = nullptr;
    int w = 0, h = 0;
    // On a wide screen the 2D keeps its shape: `narrow` is its width over what the console gives it, around the middle. What goes from
    // side to side of the console's screen goes from side to side of the wide one, unless `middle`; and so does all when `whole`.
    float narrow = 1;
    bool whole = false, middle = false;
    // The fight's bars reach the sides of a wide screen: the bars are drawn longer, over(x) says where, and what is with them keeps
    // its shape and goes along (moved()). docs/WIDESCREEN.md.
    static constexpr int kBarsLeft = 283, kBarsRight = 354, kBarsLow = 80; // the timer is between them; the rows above the last
    bool bars = false;
    struct Way { float scale = 0, shift = 0; } way; // a place of its own when the scale isn't 0
    Way way_at(double x) const; // the bars' at x
    Canvas moved(double centre) const;
    int top = 0; // the rows from top to h may be drawn (the painter's, and the texts')
    gs::Painter* painter() const { return painter_; }

    // A corner: 1/16 pixels from the screen's corner, texels in 1/16 (over q), the colour with 0x80 as one.
    struct Corner {
        int x = 0, y = 0;
        double u = 0, v = 0, q = 1;
        int rgba[4] = {0x80, 0x80, 0x80, 0x80};
        u32 z = 0;
    };
    // The ALPHA register, or none; the texture's function; the rows and columns that may be drawn.
    struct Rule {
        bool blend = false;
        u64 alpha = 0x44;
        bool linear = false;
        int x0 = 0, y0 = 0, x1 = 0x7FF, y1 = 0x7FF;
        static Rule blended(u64 alpha) { return {.blend = true, .alpha = alpha}; }
    };
    gs::DrawState state(const std::shared_ptr<const gs::Texture>& tex, const Rule& rule) const;
    void sprite(const gs::DrawState& s, const Corner& a, const Corner& b) const; // the colour is b's
    void triangle(const gs::DrawState& s, const Corner& a, const Corner& b, const Corner& c, bool flat = true) const;
    void rect(int x0, int y0, int x1, int y1, u32 rgba, const Rule& rule) const; // whole pixels
    void scene(bool wide = true) const; // the 3D picture, over everything; not wide: it was made for the console's screen

private:
    void place(gs::DrawState& d, int from, int to) const;
    gs::Painter* painter_ = nullptr;
};

// A picture of w by h RGBA texels as a texture (its alpha on the GS's scale).
std::shared_ptr<const gs::Texture> rgba_texture(const void* rgba, int w, int h);

} // namespace t4r
