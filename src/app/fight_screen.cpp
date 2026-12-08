#include "app/fight_screen.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/engine.h"
#include "base/bytes.h"
#include "disc/data_bin.h"
#include "scene/fight_char.h"

namespace t4r {

bool FightScreen::init(Engine& eng, std::string& err) {
    const int rec = eng.options().stage_rec;
    if (rec < 0 || rec >= eng.vfs().index().count() || eng.vfs().index()[rec].empty()) {
        err = "stage record " + std::to_string(rec) + " is empty or out of range";
        return false;
    }
    Bytes data = eng.vfs().read_record(rec);

    // The stage texture window: the block with +0x04 == 0x20 (texture_packets.md §1), replayed into a
    // GsVram so strips sample their disc DBPs (stage_geometry.md §1.5). Same recipe as t4tool model.
    GsVram vram;
    bool have_vram = false;
    if (auto blocks = block_dir_parse(data, eng.vfs().index()[rec].size); !blocks.empty())
        for (const BlockDirEntry& b : blocks) {
            ByteSpan cand = ByteSpan(data).subspan(b.offset, b.size);
            if (cand.size() >= 8 && rd32(cand, 4) == 0x20) {
                gsvram_load_packets(vram, cand, 0, cand.size());
                have_vram = true;
                break;
            }
        }

    // Every MAPTK4 container in the record (the beach holds two, stage.md); stray matches that fail to
    // parse are skipped, as in t4tool.
    std::vector<Stage> stages;
    for (size_t p = 0; p + 8 <= data.size(); p++) {
        if (std::memcmp(data.data() + p, "MAPTK4 \x00", 8) != 0)
            continue;
        Stage stage;
        try {
            if (!maptk4_parse(ByteSpan(data).subspan(p), stage))
                continue;
        } catch (const std::exception&) {
            continue;
        }
        stages.push_back(std::move(stage));
    }
    if (stages.empty()) {
        err = "record " + std::to_string(rec) + " holds no MAPTK4 container";
        return false;
    }

    // Overview camera over the union of the containers' bounds (world +Y is down, so the eye sits at
    // lower Y than the centre and looks with up = (0,-1,0)).
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (const Stage& stage : stages) {
        float c[3], r;
        stage_bounds(stage, c, r);
        for (int i = 0; i < 3; i++) {
            lo[i] = std::min(lo[i], c[i] - r);
            hi[i] = std::max(hi[i], c[i] + r);
        }
    }
    float center[3] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, (lo[2] + hi[2]) * 0.5f};
    float dx = hi[0] - lo[0], dy = hi[1] - lo[1], dz = hi[2] - lo[2];
    float radius = 0.5f * std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(radius > 1.f))
        radius = 1.f;
    // Camera. For the beach we use the calibrated ko_match1 slot-0 camera (camera.md §1: the slot
    // table at 0x1CC96B0 in the capture - C = -1955.82,1393.14,-10679.51, T = -1364.74,1414.91,
    // -14635.54, fx 686.2422 / fy 640.4927); other stages fall back to an overview of the bounds.
    SceneCamera cam;
    float eye[3], target[3], up[3] = {0.f, -1.f, 0.f};
    if (rec == 1014) {
        eye[0] = -1955.8181f; eye[1] = 1393.1431f; eye[2] = -10679.5088f;
        target[0] = -1364.7397f; target[1] = 1414.9095f; target[2] = -14635.5420f;
    } else {
        eye[0] = center[0] + radius; eye[1] = center[1] - radius; eye[2] = center[2] + radius;
        target[0] = center[0]; target[1] = center[1]; target[2] = center[2];
    }
    scene_look_at(cam, eye, target, up);

    // One scene per container; the renderer wants [all opaque | all transparent].
    SceneLights lights; // beach rig (stage.md §LIGHT); other stages: open
    std::vector<FightVertex> trans;
    size_t tris = 0;
    for (const Stage& stage : stages) {
        StageScene scene;
        build_stage_scene(stage, cam, lights, have_vram ? &vram : nullptr, scene);
        verts_.insert(verts_.end(), scene.opaque.begin(), scene.opaque.end());
        trans.insert(trans.end(), scene.transparent.begin(), scene.transparent.end());
        tris += scene.triangles;
    }
    // Fighters. For the beach, the ko_match1 pair at their capture spawn (fighter+0xE10 matrices,
    // character_render.md; P1's y corrected from its knocked-down 959.68 to the ground 1421.0).
    // Idle = bank entry 0 at t = 0. Records: 657 Kazuya c0, 399 King c0 (modes.md select table).
    if (rec == 1014) {
        struct Spawn { int crec; float x[16]; } spawns[] = {
            {657, {0.32485694f, 0.f, -0.94576311f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.94576311f, 0.f,
                   0.32485694f, 0.f, -2048.2227f, 1421.0f, -15019.412f, 1.f}},
            {399, {-0.44772625f, 0.f, 0.89417064f, 0.f, 0.f, 1.f, 0.f, 0.f, -0.89417064f, 0.f,
                   -0.44772625f, 0.f, -1116.1898f, 1421.0f, -14487.621f, 1.f}},
        };
        for (const Spawn& s : spawns) {
            SceneCharacter chr;
            std::string cerr;
            if (!chr.load(eng.vfs(), s.crec, cerr)) {
                std::fprintf(stderr, "fight: P%zu: %s\n", size_t(&s - spawns), cerr.c_str());
                continue;
            }
            chr.set_motion(eng.options().idle_motion, 0.9f); // guard stance by default (J3-verified
                                                             // on rec 321; entries differ per character)
            build_char_scene(chr, cam, s.x, verts_);
        }
    }
    opaque_n_ = verts_.size();
    verts_.insert(verts_.end(), trans.begin(), trans.end());
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    window_ = SDL_CreateWindow("t4r fight (gpu)", rw_, rh_, SDL_WINDOW_HIDDEN);
    dev_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!dev_ || !window_ || !SDL_ClaimWindowForGPUDevice(dev_, (SDL_Window*)window_)) {
        err = std::string("gpu: ") + SDL_GetError();
        return false;
    }
    if (!rend_.create(dev_, rw_, rh_, verts_, opaque_n_, 0, err))
        return false;
    char buf[128];
    std::snprintf(buf, sizeof(buf), "stage rec %d, %zu tris, %s textures", rec, tris,
                  have_vram ? "with" : "no");
    info_ = buf;
    ready_ = true;
    return true;
}

void FightScreen::draw(Engine&, Framebuffer& fb) {
    if (!ready_)
        return;
    std::string err;
    if (!rend_.render(dev_, rgba_, err)) {
        fb.clear(rgba(0, 0, 0));
        fb.text(8, 8, "fight: " + err, rgba(255, 80, 80));
        return;
    }
    // Nearest-neighbour scale from rw_ x rh_ into the framebuffer (stretch, no letterbox, first cut).
    const u32* src = reinterpret_cast<const u32*>(rgba_.data());
    u32* dst = fb.pixels();
    for (int y = 0; y < fb.height(); y++) {
        const u32* srow = src + size_t(y * rh_ / fb.height()) * rw_;
        u32* drow = dst + size_t(y) * fb.width();
        for (int x = 0; x < fb.width(); x++)
            drow[x] = srow[size_t(x) * rw_ / fb.width()];
    }
    fb.text(8, 8, info_, rgba(255, 255, 255));
}

void FightScreen::on_pad(Engine&, uint32_t pressed) {
    if (pressed & kPadStart)
        quit_requested = true;
}

FightScreen::~FightScreen() {
    if (dev_)
        rend_.destroy(dev_);
    if (dev_ && window_)
        SDL_ReleaseWindowFromGPUDevice(dev_, (SDL_Window*)window_);
    if (window_)
        SDL_DestroyWindow((SDL_Window*)window_);
    if (dev_)
        SDL_DestroyGPUDevice(dev_);
}

} // namespace t4r
