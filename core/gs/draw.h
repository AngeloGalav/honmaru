#pragma once

// What the GS draws, as its two painters get it: the threads' rasteriser (gs.cpp) and a GPU (ports/linux/render/gpu_painter.h).

#include <array>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "base/bytes.h"
#include "gs/mesh.h"

namespace t4r::gs {

struct Vertex {
    s32 x = 0, y = 0; // window position in 1/16 pixel (XYOFFSET taken off)
    u32 z = 0;
    u8 rgba[4]{};
    u8 fog = 0;
    float s = 0, t = 0, q = 1; // ST and Q, or U and V in texels with q = 1
};

struct Surface { // a colour or depth buffer in raster order
    u32 page = 0, width = 0, psm = 0; // base in 8 KB pages, width in 64-pixel units
    int stride = 0, rows = 0;
    std::vector<u32> px; // empty when a painter keeps the pixels
    bool dirty = false;
    u32 first_page() const { return page; }
    u32 end_page() const;
};

// A texture level decoded into raster order: 8-bit indices (with a palette per draw state) or colours.
struct Texture {
    int x0 = 0, y0 = 0, w = 0, h = 0; // the decoded rectangle
    std::vector<u8> idx;
    std::vector<u32> rgba;
    u64 id = next_id(); // never used twice
    // What a painter keeps, in place of texels: the buffer at `page`.
    bool drawn = false;
    u32 page = 0, psm = 0, ta0 = 0, ta1 = 0;
    bool aem = false;
    bool opaque = false; // the alphas of `rgba` are all 255
    const u64* blocks = nullptr; // in place of `rgba`, only for a painter that takes them (Painter::blocks): 4 by 4 pixels in each (BC1). They last.
    // In place of both, only for a painter that takes them (Painter::packs): BC3, 4 by 4 texels in two words, rows of blocks, each level after the one before. The
    // alphas are the GS's: 128 is one.
    struct Packed {
        std::vector<u64> blocks;
        int levels = 1;         // each half as wide and high
        u8 low = 255, high = 0; // the least and the most alpha of the first level
    };
    std::shared_ptr<const Packed> packed;
    // Whether it is a shape cut out, hardly soft at its edge, or not: of one made of several textures (gs/sheet.h), what each of them is by cut_out(); -1: count.
    s8 cut = -1;
    static bool cut_out(size_t clear, size_t solid, size_t all) { return clear * 4 >= all || (clear > 0 && solid * 10 >= all * 7); } // texels of alpha 2 or less, of 128 or more
    static u64 next_id();
};

struct Axis { // one coordinate's wrap rule
    u32 mode = 0;
    int size = 1, lo = 0, hi = 0;
    int operator()(int u) const {
        switch (mode) {
        case 0: return u & (size - 1);
        case 1: return u < 0 ? 0 : u >= size ? size - 1 : u;
        case 2: return u < lo ? lo : u > hi ? hi : u;
        default: return (u & lo) | hi;
        }
    }
};

struct DrawState {
    Surface *fb = nullptr, *zb = nullptr;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0; // scissor, inclusive
    bool tme = false, fge = false, abe = false, fst = false, linear = false, tcc = false, zwrite = false;
    u32 tfx = 0;
    std::shared_ptr<const Texture> tex;
    std::shared_ptr<const std::array<u32, 256>> pal;
    Axis u, v;
    float tw = 1, th = 1;
    bool ate = false, date = false, datm = false, colclamp = true, pabe = false, fba = false;
    u32 atst = 1, aref = 0, afail = 0, ztst = 1;
    u32 ba = 0, bb = 0, bc = 0, bd = 0, fix = 0;
    u32 fog[3]{};
    u32 fbmsk = 0, zmax = 0xFFFFFFFF;
    bool fb16 = false, fb24 = false;
    bool smooth = false; // the 2D layers: filtered where the picture is larger than the GS's
    float narrow = 1, aside = 0; // where it goes: x times the one plus the other, in the GS's pixels (docs/WIDESCREEN.md)
    bool layer = false;  // the game blends it over what is there, but it is solid (gs/solid.h): where the depths are as good as the same it is as near as a blended one
    bool copy = false;   // the texture is a buffer of the same size: pixel for pixel
    mutable u64 noted = 0; // a painter's own: where it has what it made of this
};

struct FlatCorner; // gs/scene.h
struct Prim {
    u32 state = 0;
    u8 kind = 0; // 0 triangle, 1 sprite, 2 line, 3 point
    bool flat = false;
    Vertex v[3];
};

// Draws in the threads' place, in the calls' order, and keeps the buffers.
class Painter {
  public:
    virtual ~Painter() = default;
    virtual void paint(const DrawState& state, std::span<const Prim> prims) = 0;
    // A shaded triangle strip straight from the packet: ST, RGBAQ and XYZF2 of `n` places, 48 bytes each, as the GIF has them. `last`:
    // the place that ends each triangle there is to draw. False: it is wanted as triangles, by paint(). A painter that takes them gets
    // the ones outside the scissor too.
    struct Strip {
        const u8* places;
        size_t n;
        s32 ox, oy; // XYOFFSET
        std::span<const u16> last;
    };
    virtual bool strip(const DrawState& state, const Strip& s) { return (void)state, (void)s, false; }
    // Flat things straight from the scene (droplets, dust, sparks): every two corners a sprite, or every three a triangle, in their order, blended or not by
    // `state`. Without fog. `flat`: all of a triangle has its last corner's colour. A sprite always has its second one's colour and depth. s, t and q are as in Vertex: with
    // DrawState::fst texels, and q is 1. Only asked where takes_flats() says yes. False: these are wanted by paint(). It gets the ones outside the scissor too.
    struct Flats {
        std::span<const FlatCorner> corners; // whole shapes only, at least one
        s32 ox, oy; // XYOFFSET, still to be taken off
        bool sprites, flat;
    };
    virtual bool takes_flats() { return false; }
    virtual bool flats(const DrawState& state, const Flats& f) { return (void)state, (void)f, false; }
    // Whether it takes this mesh (gs/mesh.h; null: any at all), then draws of parts of it, by triangles that nobody has clipped or turned away.
    virtual bool takes(const std::shared_ptr<const Mesh>& mesh) { return (void)mesh, false; }
    // Whether takes() is asked for a mesh of one frame too (Mesh::moving: a skirt), whose corners are other ones in each. Nothing is written to it after that and its
    // id does not come again, so it stays as it is for as long as the painter holds the pointer. It has no boxes.
    virtual bool moving() { return false; }
    // Whether it lights and mirrors such a part of a mesh it takes by itself, and draws the shadow's silhouettes.
    virtual bool shades(const MeshShade& shade) { return (void)shade, false; }
    virtual bool silhouettes() { return false; }
    virtual bool joins() { return true; } // whether what is drawn alike may come joined (gs/join.h): a fighter in few meshes, a stage's model in fewer parts; else as the game has them
    virtual bool sheets() { return true; } // with joins(): whether parts of a stage's model that differ in their textures alone may come joined, those on one texture (gs/sheet.h)
    virtual bool solids() { return false; } // whether it knows DrawState::layer: without it a stage's models come as the game draws them
    // Whether the parts of a stage's models that lie wholly beside the picture (gs/mesh.h, PartSight) may be left out: mesh() does not get them. Of those that
    // would have left a depth and been blended, left_out() tells in their place among the others, for a painter that counts what lies over what.
    virtual bool leaves_out() { return false; }
    virtual void left_out(const DrawState& state, const Mesh& mesh, const MeshPart& part, const MeshPlace& place) { (void)state, (void)mesh, (void)part, (void)place; }
    virtual bool blocks() { return false; } // whether it takes Texture::blocks
    // With joins() and leaves_out(): whether a stage's neighbours of different looks may come as one mesh, made before the fight (gs/runs.h, Runs::Still).
    virtual bool rows() { return true; }
    virtual bool packs() { return false; } // with sheets(): whether it takes Texture::packed, for those that have more than 256 colours; else they are not made
    virtual void mesh(const DrawState& state, const Mesh& mesh, const MeshPart& part, const MeshPlace& place) { (void)state, (void)mesh, (void)part, (void)place; }
    // A texture and its palette that a later picture will draw with, told while there is time (a fight's, during the VS screen): the same objects as
    // DrawState::tex and pal will be. Each pair once a fight; it may still turn out not to be drawn.
    virtual void prepare(const std::shared_ptr<const Texture>& tex, const std::shared_ptr<const std::array<u32, 256>>& pal) { (void)tex, (void)pal; }
    // Work of this picture's that can wait for its turn among what is painted (gs/later.h); false: do it now. What it draws goes to direct().
    virtual bool later(std::function<void()> work) { return (void)work, false; }
    virtual Painter* direct() { return this; }
};

} // namespace t4r::gs
