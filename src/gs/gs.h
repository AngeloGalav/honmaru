#pragma once

// The Graphics Synthesizer as the game drives it: GIF packets in, a frame in local memory out
// (docs/specs/gs_core.md). Written from the public GS documentation. Drawing is deferred: primitives
// queue up with an immutable copy of their state and textures, and flush() rasterises them in
// horizontal bands on several threads, each band in the primitives' order, so the result does not
// depend on the number of threads.

#include <array>
#include <memory>
#include <vector>

#include "base/bytes.h"
#include "gs/vram.h"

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

struct Vertex {
    s32 x = 0, y = 0; // window position in 1/16 pixel (XYOFFSET taken off)
    u32 z = 0;
    u8 rgba[4]{};
    u8 fog = 0;
    float s = 0, t = 0, q = 1; // ST and Q, or U and V in texels with q = 1
};

struct Texture; // decoded texels (gs.cpp)
struct Surface; // a colour or depth buffer in raster order (gs.cpp)
struct DrawState;
class Workers;

class Gs {
  public:
    explicit Gs(int threads = 0); // 0: as many as the machine has, up to 12
    ~Gs();
    Gs(const Gs&) = delete;

    Vram& vram() { sync(); return vram_; } // direct access: everything drawn is written back first
    Regs regs;

    void gif(const u8* data, size_t qwc, int path = 2); // GIF tags; a packet may continue in the next call
    void write(u8 reg, u64 value);                      // one A+D register
    void sync();                                        // draw what is queued and write the surfaces back
    bool restore(ByteSpan state); // developer aid: a PCSX2 save state's GS.bin
    void vram_changed(); // after writing through vram(): drop every decoded copy

    // The picture at a frame buffer: w x h pixels as 0xFFBBGGRR (DISPFB's base in FRAME's unit of 2048 words).
    void read_frame(u32 fbp, u32 fbw, u32 psm, int w, int h, u32* out);

    struct Stats {
        size_t prims = 0, states = 0, flushes = 0, batches = 0, textures = 0, texels = 0, transfers = 0;
        double draw_ms = 0, texture_ms = 0, surface_ms = 0, transfer_ms = 0; // where the time went
    } stats;

  private:
    struct Path {
        u64 regs = 0;
        u32 nloop = 0, nreg = 0, flg = 0, reg = 0;
        bool eop = false;
    };
    struct Prim {
        u32 state;
        u8 kind; // 0 triangle, 1 sprite, 2 line, 3 point
        bool flat;
        Vertex v[3];
    };
    void packed(u32 reg, const u8* q, Path& p);
    void kick(s32 x, s32 y, u32 z, u32 f, bool draw);
    void emit(const Vertex* v, int n);
    u32 draw_state();
    void load_clut(u64 tex0);
    void start_transfer();
    void image(const u8* data, size_t bytes);
    void local_copy();
    void flush();
    Surface* surface(u32 page, u32 width, u32 psm, int y1);
    void release_overlaps(u32 page0, u32 page1, const Surface* keep, bool drop);
    std::shared_ptr<const Texture> texture(const Context& c);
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

    std::array<u32, 512> clut_{}; // the CLUT buffer as 32-bit colours (the only layout the game uses)
    std::shared_ptr<const std::array<u32, 256>> palette_;
    u64 palette_key_ = ~0ull;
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
        u32 stamp = 0, used = 0;
    };
    std::vector<std::vector<Cached>> cache_;
    size_t cached_ = 0;

    struct Transfer {
        bool active = false;
        u32 psm = 0, bp = 0, bw = 0, x = 0, y = 0, w = 0, h = 0, px = 0, py = 0;
        u32 carry = 0, bits = 0;
    } xfer_;
    std::unique_ptr<Workers> workers_;
    static void raster_band(const Batch& b, int band);
    void submit();
};

} // namespace t4r::gs
