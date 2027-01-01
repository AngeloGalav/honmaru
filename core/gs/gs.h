#pragma once

// The Graphics Synthesizer as the game drives it: GIF packets in, a frame in local memory out
// (docs/specs/gs_core.md). Written from the public GS documentation. Drawing is deferred: primitives
// queue up with an immutable copy of their state and textures, and flush() rasterises them in
// horizontal bands on the port's threads, each band in the primitives' order, so the result does not
// depend on the number of threads. A Painter (gs/draw.h) can draw in the threads' place.

#include <array>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

#include "base/bytes.h"
#include "base/near_map.h"
#include "gs/draw.h"
#include "gs/material.h"
#include "gs/vram.h"
#include "platform/platform.h"

namespace t4r::gs {

struct Context {
    u64 xyoffset = 0, tex0 = 0, tex1 = 0, clamp = 0, miptbp1 = 0, miptbp2 = 0, scissor = 0, alpha = 0, test = 0, fba = 0,
        frame = 0, zbuf = 0;
};

struct Regs {
    u64 prim = 0, prmodecont = 1, prmode = 0, texclut = 0, scanmsk = 0, texa = 0, fogcol = 0, dimx = 0, dthe = 0,
        colclamp = 1, pabe = 0, bitbltbuf = 0, trxdir = 3, trxpos = 0, trxreg = 0;
    Context ctx[2];
};

class Gs {
  public:
    // No workers: everything on the caller's thread. With a painter it draws and keeps the buffers, which never reach
    // the local memory: reading them back is for the core's own rasteriser only.
    explicit Gs(Workers* workers = nullptr, Painter* painter = nullptr);
    ~Gs();
    Gs(const Gs&) = delete;

    Vram& vram() { sync(); settle(); return vram_; } // direct access: everything drawn is written back first
    Regs regs;

    void gif(const u8* data, size_t qwc, int path = 2); // GIF tags; a packet may continue in the next call
    bool data_stays = false; // the caller's data lies where it is until the next sync()
    void write(u8 reg, u64 value);                      // one A+D register
    bool takes(const std::shared_ptr<const Mesh>& m) { return painter_ && painter_->takes(m); }
    bool moving() { return painter_ && painter_->moving(); }
    bool shades(const MeshShade& s) { return painter_ && painter_->shades(s); }
    bool silhouettes() { return shadow_state_ && painter_ && painter_->silhouettes(); }
    void silhouette(const Mesh& m, const MeshPart& part, const MeshPlace& place); // for a painter that takes it
    void mesh(const Mesh& m, const MeshPart& part, const MeshPlace& place); // for a painter that takes it
    void mesh(const Mesh& m, const MeshPart& part, const MeshPlace& place, const ModelAt& lit); // for any: placed here
    // With a material made without the registers and the memory; the frame, the depth and what is seen of them are the registers'.
    // Something flat: triangles (prim 3, 4) or sprites (6), in the second context's buffers.
    void flat(const std::shared_ptr<const Material>& look, u32 prim, bool linear, std::span<const FlatCorner> corners);
    void keep(u32 page); // the picture so far, for the stage's screens
    void shadow_starts();
    void shadow_ends(u32 strength);
    // The same for a part that the painter takes whole; `at` is in the window's pixels already (`window`), once for all parts of a model.
    void whole(const std::shared_ptr<const Material>& made, const Mesh& m, const MeshPart& part, const MeshPlace& at);
    u64 window() const { return regs.ctx[0].xyoffset; }
    // What a model at `at` shows of itself there, with some pixels to spare: its place is to_window()'s.
    PartSight sight(const MeshPlace& at) const {
        constexpr float room = 16;
        const u64 s = regs.ctx[0].scissor;
        return {at.clip, float(s & 2047) - room, float(s >> 32 & 2047) - room, float(s >> 16 & 2047) + 1 + room, float(s >> 48 & 2047) + 1 + room};
    }
    bool leaves_out() const { return painter_ && painter_->leaves_out(); } // (none: the processor draws)
    bool joins() const { return painter_ && painter_->joins(); }
    void left_out(const std::shared_ptr<const Material>& made, const Mesh& m, const MeshPart& part, const MeshPlace& at) {
        if (made->blend || made->layer)
            if (const DrawState* const s = look_drawn(made).get(); s && s->zwrite && !part.backdrop)
                painter_->left_out(*s, m, part, at);
    }
    static void to_window(MeshPlace& at, u64 xyoffset);
    void mesh(const std::shared_ptr<const Material>& look, const Mesh& m, const MeshPart& part, const MeshPlace& place, const ModelAt& lit, bool taken);
    void sync();                                        // draw what is queued and write the surfaces back
    bool restore(ByteSpan state); // developer aid: a PCSX2 save state's GS.bin
    void vram_changed(); // after writing through vram(): drop every decoded copy

    // The picture at a frame buffer: w x h pixels as 0xFFBBGGRR (DISPFB's base in FRAME's unit of 2048 words).
    void read_frame(u32 fbp, u32 fbw, u32 psm, int w, int h, u32* out);

    struct Stats {
        size_t prims = 0, states = 0, flushes = 0, batches = 0, textures = 0, texels = 0, transfers = 0, remembered = 0;
        double draw_ms = 0, texture_ms = 0, surface_ms = 0, transfer_ms = 0; // where the time went
    } stats;

  private:
    struct Path {
        u64 regs = 0;
        u32 nloop = 0, nreg = 0, flg = 0, reg = 0;
        bool eop = false;
    };
    size_t strip(const u8* data, size_t vertices);
    void packed(u32 reg, const u8* q, Path& p);
    void kick(s32 x, s32 y, u32 z, u32 f, bool draw);
    void emit(const Vertex* v, int n);
    void emit(const Vertex* v, int n, u32 state, u32 type, bool flat);
    bool off_screen(const Vertex* v, int n, u64 scissor) const;
    void place(const Mesh& m, const MeshPart& part, const MeshPlace& place, const ModelAt& lit, u64 offset, const std::function<void(const Vertex*)>& to);
    u32 draw_state();
    void load_clut(u64 tex0);
    std::shared_ptr<const std::array<u32, 256>> palette(u32 csa, u32 entries);
    void start_transfer();
    void image(const u8* data, size_t bytes);
    bool note_image(const u8* data, size_t bytes);
    void copy_image(const u8* data, size_t bytes);
    void settle();
    u32 block_part(u32 block, u32 where, u32 id);
    void pages_changed(u32 page0, u32 page1);
    void local_copy();
    void flush();
    Surface* surface(u32 page, u32 width, u32 psm, int y1);
    void release_overlaps(u32 page0, u32 page1, const Surface* keep, bool drop);
    std::shared_ptr<const Texture> texture(const Context& c);
    void forget_textures();
    void touch(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h);

    Vram vram_;
    Path path_[4];
    std::array<Vertex, 3> queue_{};
    int queued_ = 0;
    u32 strip_ = 0;
    u8 rgba_[4]{};
    u8 fog_ = 0;
    float s_ = 0, t_ = 0, q_ = 1, packed_q_ = 1;
    u16 u_ = 0, v_ = 0;

    // The local memory by content. Every block of 256 bytes has a number for what is in it, the same for the same transfer: a
    // frame that sends what the last one sent finds its textures and palettes made. The transfers themselves are only noted, and
    // done (settle) when something has to read the memory.
    std::vector<u32> block_{std::vector<u32>(16384)}, block_mem_{std::vector<u32>(16384)}; // the content meant, and the memory's
    u32 fresh_ = 0; // for content made any other way: never the same twice
    struct Parts {
        u32 base = 0, count = 0, id = 0;
        std::array<std::array<u32, 2>, 16> part{}; // where, what
    };
    std::unordered_map<u32, Parts> parts_;
    struct Noted {
        const u8* data; // or null: kept_ from `at`
        size_t at, bytes;
        u32 psm, bp, bw, x, y, w, h, what; // what: a sum of its data
    };
    std::vector<Noted> noted_;
    std::vector<u8> noted_skip_; // settle()'s
    std::vector<u8> kept_;
    std::vector<u16> noted_blocks_;
    // For a painter: the last of each place, kept from frame to frame in place of being written, since hardly anything reads the memory. The oldest first.
    struct Held {
        Noted e;
        std::vector<u8> bytes;
    };
    std::vector<Held> held_;
    std::vector<u16> held_blocks_; // each once
    std::vector<bool> held_block_{std::vector<bool>(16384)};
    void hold_noted();
    void skip_covered(); // noted_skip_
    static bool same_place(const Noted& a, const Noted& b) {
        return a.bp == b.bp && a.psm == b.psm && a.bw == b.bw && a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
    }

    std::array<u32, 256> clut_{}; // the CLUT buffer as 32-bit colours (the only layout the game uses)
    std::array<u32, 16> clut_id_{}; // the content of each 16 of them
    using Colours = std::array<u32, 256>;
    bool noted_palette(u32 cbp, u32 n, Colours& to) const;
    std::unordered_map<u64, Colours> loads_; // what was loaded, by the content of its blocks
    std::unordered_map<u64, std::shared_ptr<const Colours>> palettes_; // what was drawn with, by clut_id_
    u32 cbp0_ = ~0u, cbp1_ = ~0u;

    bool state_dirty_ = true;
    struct Batch { // primitives in drawing order, and each band's
        std::vector<std::shared_ptr<DrawState>> states;
        std::vector<Prim> prims;
        std::vector<std::vector<u32>> bands;
        std::vector<int> used;
    };
    std::array<Batch, 2> batch_; // one filled, one drawn by the threads
    Batch* fill_ = &batch_[0];
    std::vector<std::unique_ptr<Surface>> surfaces_;
    std::array<u32, 512> page_stamp_{}; // when each 8 KB page last changed
    u32 stamp_ = 1;
    struct Cached {
        std::array<u64, 2> key;
        std::shared_ptr<const Texture> tex;
        std::vector<u32> pages;
        std::vector<u16> blocks;
        u32 stamp = 0;
    };
    Workers* workers_;
    std::vector<std::vector<Cached>> cache_;
    struct Decoded { // the textures by their content
        std::shared_ptr<const Texture> tex;
        u32 used = 0;
    };
    std::unordered_map<u64, Decoded> decoded_;
    size_t decoded_bytes_ = 0;
    u32 uses_ = 0;

    struct Transfer {
        bool active = false;
        u32 psm = 0, bp = 0, bw = 0, x = 0, y = 0, w = 0, h = 0, px = 0, py = 0;
        u32 carry = 0, bits = 0;
    } xfer_;
    
    // What a mesh's part was drawn with, while the registers and the memory it is made of are the same: its header isn't read again.
    struct Remembered {
        std::shared_ptr<DrawState> state;
        u64 around = 0; // the other registers and the buffers
        u32 stamp = 0, what = 0, palette[4]{};
        std::vector<u16> pages, blocks;
    };
    NearMap<u64, std::vector<Remembered>, 12> remembered_; // by mesh: two for each part
    u64 around_ = 0;
    bool around_changed_ = true;
    std::vector<u64> late_cluts_; // TEX0's loads that nothing has needed yet
    u64 around();
    Remembered* remember(const Mesh& m, const MeshPart& part, bool& good);
    void load_late_cluts();
    // What materials are drawn with, a set for each around() there was lately: the two frames in turn, and the shadows' between them.
    struct Look {
        std::shared_ptr<const Material> of;
        std::shared_ptr<DrawState> state; // null: to be made
        u32 seen = 0; // syncs_, when it was drawn with last
    };
    struct Looks {
        u64 around = 0;
        u32 seen = 0; // 0: nothing is there
        std::vector<Look> all; // Material::slot has the place
        std::vector<u16> changing; // those of the shadow's mask and of the kept picture
    } looks_[std::tuple_size_v<decltype(Material::slot)>];
    u32 looks_now_ = 0, syncs_ = 1;
    const std::shared_ptr<DrawState>& look_drawn(const std::shared_ptr<const Material>& made); // null: nothing to draw to
    std::shared_ptr<DrawState>& look_of(const std::shared_ptr<const Material>& made);
    void looks_forget(bool Material::*of);
    void looks_tidy(); // without what was not drawn with lately: it holds on to textures
    // The last flat thing's, for the next of the same look when nothing was drawn between them: they all see the same picture behind.
    struct {
        std::shared_ptr<const Material> look;
        std::shared_ptr<DrawState> state;
        u32 prim = 0;
        bool linear = false;
        u64 around = 0, drawn = 0;
        Context in;
    } flat_;
    u64 drawn_ = 0; // things drawn so far
    std::shared_ptr<const Texture> drawn_part(const Surface& s, int x0, int y0, int x1, int y1, u32 psm);
    std::shared_ptr<const Texture> last_picture_; // the picture at the last frame's end
    std::shared_ptr<DrawState> look_state(const Material& look, const Context& c);
    std::shared_ptr<DrawState> shadow_state_;  // while the shadow's mask is drawn
    std::shared_ptr<const Texture> shadow_;    // the mask

    Painter* painter_ = nullptr;
    static void raster_band(const Batch& b, int band);
    void submit();
};

} // namespace t4r::gs
