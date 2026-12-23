#pragma once

// The GS's drawing on a GPU, through SDL_GPU (docs/specs/gs_gpu.md): the 3D picture and the 2D layers come as draw states
// and primitives (gs/draw.h), are recorded over the frame, and are drawn at the window's size. Every texture lives in one
// atlas and every state in one buffer, so that only blends, tests and buffers break a draw. Differences with the threads'
// rasteriser: more pixels, blends rounded instead of cut, and no reading back of what was drawn into the GS's memory.

#include <SDL3/SDL_gpu.h>

#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "gs/draw.h"

namespace t4r {

class GpuPainter : public gs::Painter {
  public:
    ~GpuPainter() override;
    // `window` may be null: then only read() sees the pictures. False, with the reason, without a usable GPU.
    bool open(SDL_Window* window, std::string& err);
    const char* driver() const;

    void paint(const gs::DrawState& state, std::span<const gs::Prim> prims) override;

    // How the picture is made and shown; from the next begin() on.
    struct Look {
        float shape = 4.0f / 3; // its width over its height
        int over = 1;           // more pixels each way are drawn than shown; 0: the console's own 640 by 448
        enum Filter { kSmooth, kConsole, kSharp } filter = kSmooth; // textures: all smoothed, as the game asks, none
        enum Film { kFilm43, kFilm169, kFilmCut } film = kFilm43; // the films: the console's shape, drawn out to 16:9, or 16:9 without their top and bottom
    };
    Look look;
    bool vsync(bool on);
    // A frame: begin with the room there is for the picture, paint, end.
    void begin(int room_w, int room_h);
    struct Fade {
        float rgb[3] = {0, 0, 0}, amount = 0;
    };
    void end(const Fade& fade, bool last_again); // last_again: shows the picture before this one, which is dropped
    void end_pixels(const u32* px, int w, int h); // a picture made by the processor instead
    void present();                               // into the window, with black around it
    bool read(std::vector<u32>& px, int& w, int& h); // what end() made

    struct Stats {
        size_t draws = 0, prims = 0, states = 0, uploads = 0, texels = 0, resets = 0;
    } stats;

  private:
    struct Vertex {
        float x, y, z;
        u32 rgba;
        float s, t, q, fog;
        u32 state;
    };
    struct State { // the shader's
        u32 flags, tfx, fog, test;
        s32 place[4], rect[4], u[4], v[4];
        float limit[4], scale[4];
        s32 blend[4], texa[4];
        bool operator==(const State&) const = default;
    };
    struct Target {
        SDL_GPUTexture* tex = nullptr;
        int w = 0, h = 0; // in the GS's pixels
        bool fresh = true;
    };
    struct Draw {
        u64 pipe;
        u32 first, count;
        u32 colour, depth, source; // targets' keys; ~0 none
        s32 pass, fix; // pass: the shader's, 4 with the alpha as the blend's factor
        SDL_Rect scissor;
        bool same(const Draw& o) const {
            return pipe == o.pipe && colour == o.colour && depth == o.depth && source == o.source && pass == o.pass && fix == o.fix && scissor.x == o.scissor.x &&
                   scissor.y == o.scissor.y && scissor.w == o.scissor.w && scissor.h == o.scissor.h;
        }
    };
    struct Spot { // a texture's place in the atlas
        int x = 0, y = 0, layer = 0;
        u8 low = 0, high = 255; // its alphas
    };
    struct Buffer { // grows; written anew each time
        SDL_GPUBuffer* on = nullptr;
        SDL_GPUTransferBuffer* from = nullptr;
        u32 size = 0;
    };

    const Spot* spot(const gs::DrawState& d);
    Target& target(u32 key, int w, int h, bool depth);
    SDL_GPUGraphicsPipeline* pipeline(u64 key);
    bool fill(Buffer& b, SDL_GPUBufferUsageFlags usage, const void* data, u32 bytes, SDL_GPUCopyPass* copy);
    void flush(); // what is recorded goes to the GPU
    void drop_targets();
    void shown_texture(int w, int h);
    void show(SDL_GPUTexture* from, const Fade& fade, float shape = 0, bool cut = false); // shape: its own, or the picture's; cut: over the whole width, what is too high left out
    int across(double x) const { return int(x * scale_x_ + 0.5); }
    int down(double y) const { return int(y * scale_y_ + 0.5); }

    SDL_GPUDevice* dev_ = nullptr;
    SDL_Window* window_ = nullptr;
    SDL_GPUCommandBuffer* cmd_ = nullptr;
    SDL_GPUShader *vs_ = nullptr, *fs_ = nullptr, *show_vs_ = nullptr, *show_fs_ = nullptr;
    SDL_GPUGraphicsPipeline* show_pipe_ = nullptr;
    SDL_GPUSampler *nearest_ = nullptr, *linear_ = nullptr;
    SDL_GPUTexture *atlas_ = nullptr, *none_ = nullptr;
    std::unordered_map<u64, SDL_GPUGraphicsPipeline*> pipes_;
    std::unordered_map<u32, Target> targets_;

    int frames_ = 0;
    float scale_x_ = 1, scale_y_ = 1; // pixels a GS pixel
    int turn_ = 0;    // which of the two screens is drawn
    SDL_GPUTexture* shown_ = nullptr;
    int room_w_ = 0, room_h_ = 0;
    int shown_w_ = 0, shown_h_ = 0;
    SDL_GPUTexture* plain_ = nullptr; // end_pixels()
    int plain_w_ = 0, plain_h_ = 0;

    std::vector<Vertex> verts_;
    std::vector<State> states_;
    std::vector<Draw> draws_;
    std::vector<u32> texels_; // for the atlas, with their places
    struct Upload {
        u32 offset;
        int x, y, layer, w, h;
    };
    std::vector<Upload> uploads_;
    std::unordered_map<u64, Spot> spots_; // by what the texture holds: the game sends the same ones each frame
    std::unordered_map<u64, u64> sums_;   // by the texture's number
    int shelf_x_ = 0, shelf_y_ = 0, shelf_h_ = 0, layer_ = 0;
    Buffer vbuf_, sbuf_;
    SDL_GPUTransferBuffer* tbuf_ = nullptr;
    u32 tbuf_size_ = 0;
    const void* pal_seen_ = nullptr; // the last palette summed
    std::shared_ptr<const std::array<u32, 256>> pal_kept_;
    u64 pal_sum_ = 0;
};

} // namespace t4r
