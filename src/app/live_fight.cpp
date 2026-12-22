#include "app/live_fight.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "disc/data_bin.h"
#include "disc/skeleton.h"
#include "vfs/vfs.h"
#include "fight/dispatch.h"
#include "fight/fighter_pose.h"
#include "fight/stage_fade.h"

namespace t4r {

namespace {

constexpr int kW = 640, kH = 448;
constexpr u32 kFighterSlots = 0x2A9420, kView = 0x2C66A0, kSlot0 = 0x1CC96B0;
constexpr u32 kScratch = 0x01FFE000; // free stack below the frame's, for the ported light set
const char kStamp[8] = {'M', 'A', 'P', 'T', 'K', '4', ' ', 0};

float f32(std::span<const u8> ram, u32 a) {
    float v;
    std::memcpy(&v, ram.data() + a, 4);
    return v;
}
bool inside(std::span<const u8> ram, u32 at, size_t n) { return at != 0 && size_t(at) + n <= ram.size(); }

// S_k = B_k^-1 * W_k over the rig's bones (character_render.md §2.1): model space straight to world.
bool skin_of(std::span<const u8> ram, u32 fighter, std::vector<float>& skin, u32& bones_n) {
    if (!inside(ram, fighter, 0xF20))
        return false;
    const u32 rig = rd32(ram, fighter + 0xF08);
    if (!inside(ram, rig, 0x200))
        return false;
    const u32 n = rd32(ram, rig + 0x178), bones = rd32(ram, rig + 0x18C), bind = rd32(ram, rig + 0x194);
    if (n == 0 || n >= 512 || !inside(ram, bones, size_t(n) * 0x90) || !inside(ram, bind, size_t(n) * 0x40))
        return false;
    skin.resize(size_t(n) * 16);
    for (u32 k = 0; k < n; k++) {
        float b[16], inv[16], w[16];
        std::memcpy(b, ram.data() + bind + 0x40 * k, sizeof b);
        std::memcpy(w, ram.data() + bones + 0x90 * k + 0x40, sizeof w);
        mat4_inv_rigid(b, inv);
        mat4_mul(inv, w, skin.data() + 16 * size_t(k));
    }
    bones_n = n;
    return true;
}

// The fighter's lights this frame, by the ported 0x208D38 (fighter_pose.md §4). It eases the third light in the
// pose block, which the frame has already done: those two quads are put back.
CharLights lights_of(std::span<u8> ram, u32 fighter) {
    CharLights l;
    const u32 pose = rd32(ram, fighter + 0xF0C);
    if (!inside(ram, pose, 0xA0))
        return l;
    u8 keep[0x20];
    std::memcpy(keep, ram.data() + pose + 0x80, sizeof keep);
    fight::fighter_lights(ram, fight::hook_call_f, kScratch, pose, fighter + 0xE00, kScratch + 0x100);
    std::memcpy(ram.data() + pose + 0x80, keep, sizeof keep);
    for (u32 i = 0; i < 3; i++)
        for (u32 k = 0; k < 3; k++) {
            l.dir[i][k] = f32(ram, kScratch + 0x10 * k + 4 * i);
            l.col[i][k] = f32(ram, kScratch + 0x40 + 0x10 * i + 4 * k);
        }
    for (u32 k = 0; k < 3; k++)
        l.amb[k] = f32(ram, kScratch + 0x70 + 4 * k);
    l.valid = true;
    return l;
}

} // namespace

LiveFight::~LiveFight() {
    if (dev_) {
        rend_.destroy(dev_);
        if (window_)
            SDL_ReleaseWindowFromGPUDevice(dev_, static_cast<SDL_Window*>(window_));
    }
    if (window_)
        SDL_DestroyWindow(static_cast<SDL_Window*>(window_));
    if (dev_)
        SDL_DestroyGPUDevice(dev_);
}

LiveFight::Key LiveFight::key_of(std::span<const u8> ram) {
    Key k;
    k.stage = rd32(ram, 0x357D5C);
    for (u32 p = 0; p < 2; p++)
        if (const u32 f = rd32(ram, kFighterSlots + 4 * p); inside(ram, f, 0xF20))
            k.files.push_back(rd16(ram, f + 0x48));
    return k;
}

bool LiveFight::matches(std::span<const u8> ram) const { return ready_ && key_ == key_of(ram); }

// The stage's record (modes.md §5.1): 991 + 4 * stage + 3. Slotted stages hold a texture block and a container
// block of three slots each, slot k of one with slot k of the other (stage_geometry.md §1.7).
bool LiveFight::load_stage(Vfs& vfs, u32 stage, std::string& err) {
    const int rec = 991 + 4 * int(stage) + 3;
    if (rec >= vfs.index().count() || vfs.index()[rec].empty()) {
        err = "stage " + std::to_string(stage) + " has no record";
        return false;
    }
    const Bytes data = vfs.read_record(rec);
    slots_.assign(4, GsVram{});
    const auto add = [&](ByteSpan at, const GsVram* vram) {
        Part p;
        try {
            if (!maptk4_parse(at, p.stage))
                return;
        } catch (const std::exception&) {
            return;
        }
        p.vram = vram;
        parts_.push_back(std::move(p));
    };
    bool shared = false;
    for (const BlockDirEntry& b : block_dir_parse(data, vfs.index()[rec].size)) {
        const ByteSpan blk = ByteSpan(data).subspan(b.offset, b.size);
        if (blk.size() < 0x20 || rd32(blk, 4) != 0x20)
            continue;
        if (!shared) {
            gsvram_load_packets(slots_[3], blk, 0, blk.size());
            shared = true;
        }
        if (rd32(blk, 0) != 3)
            continue;
        for (u32 k = 0; k < 3; k++) {
            const u32 off = rd32(blk, 4 + 8 * k), size = rd32(blk, 8 + 8 * k);
            if (size == 0 || size_t(off) + size > blk.size())
                continue;
            const ByteSpan part = blk.subspan(off, size);
            if (size >= 8 && std::memcmp(part.data(), kStamp, 8) == 0)
                add(part, &slots_[k]);
            else
                gsvram_load_packets(slots_[k], part, 0, part.size());
        }
    }
    if (parts_.empty())
        for (size_t p = 0; p + 8 <= data.size(); p++)
            if (std::memcmp(data.data() + p, kStamp, 8) == 0)
                add(ByteSpan(data).subspan(p), shared ? &slots_[3] : nullptr);
    if (parts_.empty())
        err = "stage record " + std::to_string(rec) + " holds no container";
    return !parts_.empty();
}

// The run-time object of each instance (stage_fade.md §1): its +0x84 points into the container the loader left in
// RAM, found by its stamp and its number of instances.
void LiveFight::find_objects(std::span<const u8> ram) {
    std::vector<u32> at;
    for (size_t a = 0; a + 0x90 <= ram.size() && at.size() < parts_.size(); a += 16)
        if (std::memcmp(ram.data() + a, kStamp, 8) == 0 && rd32(ram, u32(a) + 0x7C) == parts_[at.size()].stage.instances.size())
            at.push_back(u32(a));
    if (at.size() != parts_.size()) {
        std::fprintf(stderr, "fight: %zu of %zu stage containers in RAM: no culling\n", at.size(), parts_.size());
        return;
    }
    for (Part& p : parts_)
        p.objects.assign(p.stage.instances.size(), 0);
    for (size_t a = 0; a + 0xC0 <= ram.size(); a += 16) {
        const u32 inst = rd32(ram, u32(a) + 0x84);
        for (size_t i = 0; i < parts_.size(); i++) {
            const u32 first = at[i] + 0x90, n = u32(parts_[i].objects.size());
            if (inst >= first && inst < first + 0xA0 * n && (inst - first) % 0xA0 == 0)
                parts_[i].objects[(inst - first) / 0xA0] = u32(a);
        }
    }
}

// The draw pass's update of every object (0x181108): in view or not, how faded, and where it stands now.
void LiveFight::update_objects(std::span<u8> ram) {
    const fight::StageFadeHooks hooks{[](std::span<u8>, u32, u32) -> u32 { return 1; }}; // 0x257C20 isn't ported
    for (Part& p : parts_) {
        p.fade.assign(p.objects.size(), 1.0f);
        for (size_t i = 0; i < p.objects.size(); i++) {
            const u32 o = p.objects[i];
            if (o == 0)
                continue;
            fight::stage_object_update(ram, o, s32(s8(ram[o + 0xA5])), hooks);
            p.fade[i] = ram[o + 0xA4] == 0 ? 0.0f : std::min(1.0f, f32(ram, o + 0x74));
            std::memcpy(p.stage.instances[i].world.data(), ram.data() + o, 64);
            p.stage.instances[i].world[15] = 1.0f;
        }
    }
}

// Every batch in the game's order; `all` leaves the cull out, to plan the textures.
void LiveFight::stage_vertices(bool all) {
    StageScene scene;
    for (Part& p : parts_) {
        build_stage_scene(p.stage, cam_, lights_, p.vram, scene, &atlas_, all || p.fade.empty() ? nullptr : &p.fade);
        for (GsDraw d : scene.draws) {
            d.first += verts_.size();
            draws_.push_back(d);
        }
        verts_.insert(verts_.end(), scene.ordered.begin(), scene.ordered.end());
    }
}

bool LiveFight::create_device(std::string& err) {
    if (dev_)
        return true;
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        err = std::string("SDL: ") + SDL_GetError();
        return false;
    }
    window_ = SDL_CreateWindow("honmaru fight (gpu)", kW, kH, SDL_WINDOW_HIDDEN);
    dev_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!dev_ || !window_ || !SDL_ClaimWindowForGPUDevice(dev_, static_cast<SDL_Window*>(window_))) {
        err = std::string("gpu: ") + SDL_GetError();
        return false;
    }
    return true;
}

bool LiveFight::load(Vfs& vfs, std::span<const u8> ram, std::string& err) {
    key_ = key_of(ram);
    ready_ = false;
    parts_.clear();
    fighters_.clear();
    atlas_ = TexAtlas{};
    hud_ = HudLists{};
    if (!create_device(err) || !load_stage(vfs, key_.stage, err))
        return false;
    find_objects(ram);
    for (u32 file : key_.files) {
        auto f = std::make_unique<Fighter>();
        f->file = file;
        std::string cerr;
        if (!f->chr.load(vfs, 321 + 6 * int(file), cerr)) // modes.md §4.2
            std::fprintf(stderr, "fight: file %u: %s\n", file, cerr.c_str());
        fighters_.push_back(std::move(f));
    }
    // Which texels each texture needs: the whole stage seen from above everything, so that nothing is behind the camera.
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (const Part& p : parts_) {
        float c[3], r;
        stage_bounds(p.stage, c, r);
        for (int i = 0; i < 3; i++)
            lo[i] = std::min(lo[i], c[i] - r), hi[i] = std::max(hi[i], c[i] + r);
    }
    const float target[3] = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
    const float far = 10.0f * (hi[0] - lo[0] + hi[1] - lo[1] + hi[2] - lo[2]) + 1e5f;
    const float eye[3] = {target[0], target[1] - 0.3f * far, target[2] - far}, up[3] = {0.f, -1.f, 0.f};
    cam_ = SceneCamera{};
    scene_look_at(cam_, eye, target, up);
    atlas_.set_planning(true);
    stage_vertices(true);
    for (const auto& f : fighters_)
        plan_char_textures(f->chr, atlas_);
    atlas_.set_planning(false);
    verts_.clear();
    draws_.clear();
    stage_vertices(true); // decodes them
    std::vector<FightVertex> warm;
    static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (const auto& f : fighters_) {
        f->chr.set_motion(-1, 0.f);
        build_char_scene(f->chr, cam_, kIdentity, warm, &atlas_);
    }
    if (!created_) {
        if (!rend_.create(dev_, kW, kH, verts_, verts_.size(), 0, err))
            return false;
        created_ = true;
    }
    if (atlas_.height() > 0 && !rend_.set_atlas(dev_, atlas_.width(), atlas_.height(), atlas_.indices().data(),
                                                atlas_.clut_rows(), atlas_.cluts().data(), err))
        return false;
    rend_.set_fog_colour(lights_.fogcol[0], lights_.fogcol[1], lights_.fogcol[2]);
    ready_ = true;
    return true;
}

bool LiveFight::draw(std::span<u8> ram, u32* px, int w, int h, std::string& err) {
    if (!ready_) {
        err = "not loaded";
        return false;
    }
    // The view the culler uses and the focal lengths of slot 0 (camera.md §1, §3).
    std::memcpy(cam_.view.data(), ram.data() + kView, 64);
    if (const float fx = f32(ram, kSlot0 + 0x40), fy = f32(ram, kSlot0 + 0x54); fx > 1.f && fy > 1.f)
        cam_.fx = fx, cam_.fy = fy;
    update_objects(ram);
    verts_.clear();
    draws_.clear();
    stage_vertices(false);
    const size_t first = verts_.size();
    std::vector<float> skin;
    static const float kIdentity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (size_t i = 0; i < fighters_.size(); i++) {
        const u32 f = rd32(ram, kFighterSlots + 4 * u32(i));
        u32 n = 0;
        if (!skin_of(ram, f, skin, n))
            continue;
        fighters_[i]->chr.set_skin(skin, n);
        const CharLights l = lights_of(ram, f);
        build_char_scene(fighters_[i]->chr, cam_, kIdentity, verts_, &atlas_, &l);
    }
    draws_.push_back(GsDraw{first, verts_.size() - first, 0, 0, true});
    if (verts_.empty())
        return true;
    rend_.set_draws(draws_);
    if (!rend_.set_vertices(dev_, verts_, verts_.size(), 0, err) || !rend_.render(dev_, rgba_, err))
        return false;
    const u32* src = reinterpret_cast<const u32*>(rgba_.data());
    for (int i = 0; i < w * h && i < kW * kH; i++)
        px[i] = src[i] | 0xFF000000u;
    hud_.draw_and_reset(ram, px, w, h);
    return true;
}

} // namespace t4r
