// t4r_fightshot: render one fight frame from an EE RAM capture to a PNG (J5 renderer comparison).
//
//   t4r_fightshot <eeMemory.bin> <out.png> [--w N] [--h N] [--cx F] [--cy F] [--yup]
//                 [--slot N] [--stage ADDR]... [--far F]  (--stage may repeat: containers are merged)
//                 [--chars <iso>] [--crec P0,P1] [--drawn]  (also draw the skinned fighters)
//                 [--nofog] [--nolight] [--fogcol r,g,b] [--tex] [--water] [--skip N] [--instcolor]
//
// Reads the camera from the slot table (docs/specs/camera.md §1) and the stage from the
// loader-patched MAPTK4 in the capture (docs/formats/stage_geometry.md). Everything is projected on
// the CPU with the camera spec's projection so the render tests that projection directly; the GPU
// only rasterises screen-space triangles with depth. Lighting/fog follow the VU1 colour path
// (stage_vertex_pipeline.md §2); the per-frame water layers are skipped by default (water.md §4).
//
// Headless: SDL_VIDEODRIVER=offscreen (the dummy driver has no Vulkan in this SDL build) and
// VK_DRIVER_FILES=/usr/share/vulkan/icd.d/lvp_icd.json for lavapipe inside Docker. See
// docs/dev/PCSX2_CAPTURE.md for the reference captures.

#include <SDL3/SDL.h>
#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string_view>
#include <vector>

#include "base/bytes.h"
#include "chars.h"
#include "disc/disc.h"
#include "disc/gs_vram.h"
#include "disc/maptk4.h"
#include "app/png.h"
#include "fight_spv.h"

using namespace t4r;

namespace {

struct Options {
    const char* ram_path = nullptr;
    const char* out_path = nullptr;
    int w = 640, h = 448;
    float cx = 320, cy = 224; // inferred screen centre (camera.md §4)
    bool ydown = true;        // view-space +y maps to screen-down (row 1 of the view matrix)
    bool mirrorx = false;     // view-space +x maps to screen-left (right-handed y-down view space)
    bool reverse = false;     // look from the target back toward the camera position (debug)
    int slot = 0;             // camera slot index (camera.md §1)
    std::vector<u32> stage_addrs;  // MAPTK4 containers to merge (default 0xc84970)
    float far_clip = 2000000; // depth normaliser; must exceed the sky-dome (~1e6) or it depth-clips
                              // away to the clear colour (verified on ko_match1, 2026-12-08)
    float near_clip = 1.0f;   // skip triangles with any vertex closer than this (the game culls < fx)
    bool test_tri = false;    // draw one green screen-covering triangle (pipeline smoke test)
    bool stats = false;       // print stage world-space stats
    bool top = false;         // ortho top-down (x right, z up) centred on the look-at point
    float top_scale = 0.001f; // NDC units per world unit for --top
    int only_inst = -1;       // draw only this instance (debug)
    u32 mat = 0;              // raw view matrix address in RAM (overrides the slot)
    float fx = 0, fy = 0;     // projection scales override (0 = read from the block)
    int npos = 0;             // --campos/--camtgt override count (3 each)
    float campos[3] = {0, 0, 0}, camtgt[3] = {0, 0, 0};
    bool nofog = false;       // skip the fog blend (stage_vertex_pipeline.md §2.2)
    bool nolight = false;     // skip the lit-batch lighting (keep raw vertex colour)
    float fogcol[3] = {102, 110, 143}; // GS FOGCOL; not saved in .p2s states - fitted per stage
    bool tex = false;          // --tex: modulate strips by their texture (VRAM replayed from the dump)
    bool water = false;        // --water: draw the black/grey water floor layers (0x456/0x3ED) too.
                               // Default off: their textures are re-uploaded per frame (water.md §4),
                               // so in a static capture they only paint dark grey over the sand.
    bool shadows = true;       // --noshadows: skip the ground shadows (mesh projected along the
                               // light direction onto --ground, the static equivalent of 0x37D)
    float shadowk = 6.0f;      // --shadowk K: shadow light = normalise(L0.x, L0.y*K, L0.z). The scene
                               // light L0 is ~15 deg up, but the 0x37D shadow map blob sits ~0.5x the
                               // fighter height from the feet, so the shadow light is much steeper.
                               // K=6 fits the ko_match1 reference; the real matrix is in VU1 dm (unknown).
    float shadowa = 55.0f;     // --shadowa A: shadow blob alpha, SDL 0..255 scale (55 darkens sand
                               // by ~55/255, matching the reference blob depth)
    float ground = 400.0f;     // --ground Y: arena floor height (beach 400, city 0)
    bool instcolor = false;    // --instcolor: colour = instance index (r = idx&255, g = idx>>8) for debugging
    std::vector<int> skip;     // --skip N (repeatable): drop those instances (debugging overlaps)
    const char* chars_iso = nullptr;   // --chars <iso>: also draw the two skinned fighters
    int crec[2] = {-1, -1};   // --crec P0,P1 disc records (default: find by container match)
    bool drawn = false;       // --drawn: pose the fighters from the drawn DMA packet (chars.h)
};

// Stage lighting globals read from RAM (stage_vertex_pipeline.md §1.1: the xf colour rows are
// filled from these). All per-instance overrides are ignored: one global light rig.
struct LightRig {
    float dir[3][3];   // world light directions at 0x2C67B0 (rows)
    float col[3][3];   // light colours at 0x2C6770/80/90 (0..1), .w of the first two = fog slope/base
    float ambient[3];  // ambient colour at 0x2C67A0 (0..255 scale)
    float fog_slope, fog_base;
};

// One rasterisable vertex: NDC position (SDL_GPU convention: y up), depth [0,1], colour. 16 bytes.
struct Vertex {
    float x, y, depth;
    u8 r, g, b, a;
};

struct Camera {
    float m[16]; // rows at +0x00..+0x30 (row-vector convention, camera.md §1)
    float fx, fy;
    float target[3]; // +0xE0 (look-at point)
};

bool load_ram(const char* path, Bytes& out) {
    FILE* f = std::fopen(path, "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(size_t(sz));
    bool ok = sz > 0 && std::fread(out.data(), 1, size_t(sz), f) == size_t(sz);
    std::fclose(f);
    return ok;
}

// p_world -> view space (p_v = p·M + row3), then sx = cx + fx·x/z, sy = cy ± fy·y/z (camera.md §4).
// vw receives the view depth (the VU's c.w, the fog's input).
bool project(const Camera& cam, const Options& opt, const float* p_world, float& ndc_x, float& ndc_y,
             float& depth, float& vw) {
    if (opt.top) {
        ndc_x = (p_world[0] - cam.target[0]) * opt.top_scale;
        ndc_y = (p_world[2] - cam.target[2]) * opt.top_scale;
        depth = 0.5f;
        vw = 1.0f;
        return true;
    }
    float vx = p_world[0] * cam.m[0] + p_world[1] * cam.m[4] + p_world[2] * cam.m[8] + cam.m[12];
    float vy = p_world[0] * cam.m[1] + p_world[1] * cam.m[5] + p_world[2] * cam.m[9] + cam.m[13];
    float vz = p_world[0] * cam.m[2] + p_world[1] * cam.m[6] + p_world[2] * cam.m[10] + cam.m[14];
    if (!(vz > opt.near_clip))
        return false;
    float sx = (opt.mirrorx ? opt.cx - cam.fx * vx / vz : opt.cx + cam.fx * vx / vz);
    float sy = opt.cy + (opt.ydown ? 1.0f : -1.0f) * cam.fy * vy / vz;
    ndc_x = 2.0f * sx / float(opt.w) - 1.0f;
    // SDL_GPU's NDC is y-up (+1 = top of the target), unlike raw Vulkan; verified against the
    // ko_match1 screenshot (sand at sy 289..448 must land at the frame bottom).
    ndc_y = 1.0f - 2.0f * sy / float(opt.h);
    depth = vz / opt.far_clip;
    vw = vz;
    return true;
}

// The VU1 pass-1/2 colour path for one vertex (stage_vertex_pipeline.md §2.2/§2.3):
// grey128 batches ignore the vertex colour; lit batches apply d_k = max(L_k·N, 0) and the colour
// mode; then fog F = clamp(base + slope·w) blends toward fogcol (background batches skip it).
// has_tex/texel (RGBA8888 little-endian, gs_vram.h): the batch's texture sampled at the vertex;
// applied as GS MODULATE (colour × texel) after the grey128/vertex-colour selection.
void shade_vertex(const StageStrip& strip, const LightRig& rig, const Options& opt,
                  const float n_world[3], float w_view, u8 in_rgba[4], bool has_tex = false,
                  u32 texel = 0) {
    float c[3];
    if (strip.grey128)
        c[0] = c[1] = c[2] = 128.0f;
    else
        c[0] = in_rgba[0], c[1] = in_rgba[1], c[2] = in_rgba[2];
    if (has_tex)
        for (int j = 0; j < 3; j++)
            c[j] = c[j] * float((texel >> (8 * j)) & 0xff) / 255.0f;
    if (strip.lit && !opt.nolight) {
        float diff[3] = {0, 0, 0};
        for (int k = 0; k < 3; k++) {
            float d = rig.dir[k][0] * n_world[0] + rig.dir[k][1] * n_world[1] +
                      rig.dir[k][2] * n_world[2];
            if (d < 0)
                d = 0;
            for (int j = 0; j < 3; j++)
                diff[j] += rig.col[k][j] * d;
        }
        float out[3];
        if (strip.colmode == 2) // ambient + diff·colour
            for (int j = 0; j < 3; j++)
                out[j] = rig.ambient[j] + diff[j] * c[j];
        else // mode 1 (and default): colour += ambient
            for (int j = 0; j < 3; j++)
                out[j] = c[j] + rig.ambient[j];
        for (int j = 0; j < 3; j++)
            c[j] = std::min(out[j], 255.0f);
    }
    if (!opt.nofog && !strip.background) {
        float f = rig.fog_base + rig.fog_slope * w_view;
        f = std::min(std::max(f, 0.0f), 255.0f);
        for (int j = 0; j < 3; j++)
            c[j] = c[j] * (f / 255.0f) + opt.fogcol[j] * (1.0f - f / 255.0f);
    }
    for (int j = 0; j < 3; j++)
        in_rgba[j] = u8(std::min(std::max(c[j], 0.0f), 255.0f));
}

} // namespace

int main(int argc, char** argv) {
    Options opt;
    if (argc < 3) {
        std::fprintf(stderr, "usage: t4r_fightshot <eeMemory.bin> <out.png> [--w N] [--h N]"
                             " [--cx F] [--cy F] [--yup] [--slot N] [--stage ADDR]... [--far F]\n");
        return 2;
    }
    opt.ram_path = argv[1];
    opt.out_path = argv[2];
    for (int i = 3; i < argc; i++) {
        std::string_view a(argv[i]);
        auto next_num = [&](const char* what) -> double {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s needs a value\n", what);
                std::exit(2);
            }
            return std::atof(argv[++i]);
        };
        if (a == "--w") opt.w = int(next_num("--w"));
        else if (a == "--h") opt.h = int(next_num("--h"));
        else if (a == "--cx") opt.cx = float(next_num("--cx"));
        else if (a == "--cy") opt.cy = float(next_num("--cy"));
        else if (a == "--yup") opt.ydown = false;
        else if (a == "--mirrorx") opt.mirrorx = true;
        else if (a == "--reverse") opt.reverse = true;
        else if (a == "--slot") opt.slot = int(next_num("--slot"));
        else if (a == "--stage") opt.stage_addrs.push_back(u32(std::strtoul(argv[++i], nullptr, 0)));
        else if (a == "--far") opt.far_clip = float(next_num("--far"));
        else if (a == "--nearclip") opt.near_clip = float(next_num("--nearclip"));
        else if (a == "--only") opt.only_inst = int(next_num("--only"));
        else if (a == "--mat") opt.mat = u32(std::strtoul(argv[++i], nullptr, 0));
        else if (a == "--fx") opt.fx = float(next_num("--fx"));
        else if (a == "--fy") opt.fy = float(next_num("--fy"));
        else if (a == "--campos") {
            opt.npos |= 1;
            for (int k = 0; k < 3; k++) opt.campos[k] = float(next_num("--campos"));
        } else if (a == "--camtgt") {
            opt.npos |= 2;
            for (int k = 0; k < 3; k++) opt.camtgt[k] = float(next_num("--camtgt"));
        }
        else if (a == "--top") opt.top = true;
        else if (a == "--topscale") opt.top_scale = float(next_num("--topscale"));
        else if (a == "--test") opt.test_tri = true;
        else if (a == "--stats") opt.stats = true;
        else if (a == "--nofog") opt.nofog = true;
        else if (a == "--nolight") opt.nolight = true;
        else if (a == "--tex") opt.tex = true;
        else if (a == "--water") opt.water = true;
        else if (a == "--noshadows") opt.shadows = false;
        else if (a == "--shadowk") opt.shadowk = float(next_num("--shadowk"));
        else if (a == "--shadowa") opt.shadowa = float(next_num("--shadowa"));
        else if (a == "--ground") opt.ground = float(next_num("--ground"));
        else if (a == "--instcolor") opt.instcolor = true;
        else if (a == "--skip") opt.skip.push_back(int(next_num("--skip")));
        else if (a == "--fogcol")
            for (int k = 0; k < 3; k++) opt.fogcol[k] = float(next_num("--fogcol"));
        else if (a == "--chars") opt.chars_iso = argv[++i];
        else if (a == "--drawn") opt.drawn = true;
        else if (a == "--crec") {
            // --crec 657,399: disc records for P0 and P1.
            std::string_view v = argv[++i];
            size_t comma = v.find(',');
            opt.crec[0] = int(std::strtol(std::string(v.substr(0, comma)).c_str(), nullptr, 10));
            if (comma != std::string_view::npos)
                opt.crec[1] = int(std::strtol(std::string(v.substr(comma + 1)).c_str(), nullptr, 10));
        }
        else {
            std::fprintf(stderr, "unknown option %s\n", argv[i]);
            return 2;
        }
    }

    Bytes ram;
    if (!load_ram(opt.ram_path, ram)) {
        std::fprintf(stderr, "cannot read %s\n", opt.ram_path);
        return 1;
    }
    ByteSpan span(ram);

    // Camera (camera.md §1): slot base 0x1CC96B0 + slot*0x150.
    size_t cam_base = 0x1cc96b0 + size_t(opt.slot) * 0x150;
    if (cam_base + 0xf0 > ram.size()) {
        std::fprintf(stderr, "capture too small for camera slot\n");
        return 1;
    }
    Camera cam;
    for (int k = 0; k < 16; k++)
        cam.m[k] = rdf(span, cam_base + k * 4);
    cam.fx = rdf(span, cam_base + 0x40);
    cam.fy = rdf(span, cam_base + 0x54);
    for (int k = 0; k < 3; k++)
        cam.target[k] = rdf(span, cam_base + 0xe0 + k * 4);
    if (opt.npos == 3) {
        // Look-at camera from --campos toward --camtgt, no roll, matching the slot convention:
        // row2 = forward, row1 = view-down, row0 = row1 × row2 (view +x left, +y down).
        float f[3], d2 = 0;
        for (int k = 0; k < 3; k++) {
            f[k] = opt.camtgt[k] - opt.campos[k];
            d2 += f[k] * f[k];
        }
        float inv = 1.0f / std::sqrt(d2);
        for (int k = 0; k < 3; k++)
            f[k] *= inv;
        // down = -(up - (up·f)f), up = (0,1,0)
        float dn[3] = {f[0] * f[1], -(1.0f - f[1] * f[1]), f[2] * f[1]};
        float dl = 1.0f / std::sqrt(dn[0] * dn[0] + dn[1] * dn[1] + dn[2] * dn[2]);
        for (int k = 0; k < 3; k++)
            dn[k] *= dl;
        float r[3] = {dn[1] * f[2] - dn[2] * f[1], dn[2] * f[0] - dn[0] * f[2], dn[0] * f[1] - dn[1] * f[0]};
        for (int k = 0; k < 3; k++) {
            cam.m[0 * 4 + k] = r[k];
            cam.m[1 * 4 + k] = dn[k];
            cam.m[2 * 4 + k] = f[k];
        }
        for (int j = 0; j < 3; j++)
            cam.m[12 + j] = -(opt.campos[0] * cam.m[0 + j] + opt.campos[1] * cam.m[4 + j] +
                              opt.campos[2] * cam.m[8 + j]);
        cam.m[3] = cam.m[7] = cam.m[11] = 0;
        cam.m[15] = 1;
        for (int k = 0; k < 3; k++)
            cam.target[k] = opt.camtgt[k];
        if (opt.fx > 0)
            cam.fx = opt.fx;
        if (opt.fy > 0)
            cam.fy = opt.fy;
    }
    if (opt.mat) {
        // Raw row-vector view matrix at --mat; fx/fy default to the VU1 live values.
        for (int k = 0; k < 16; k++)
            cam.m[k] = rdf(span, size_t(opt.mat) + k * 4);
        cam.fx = opt.fx > 0 ? opt.fx : 686.2422f;
        cam.fy = opt.fx > 0 ? opt.fy : 640.4927f;
        // target = camera position + 5000·forward
        float C0[3] = {0, 0, 0};
        for (int j = 0; j < 3; j++)
            C0[j] = -(rdf(span, opt.mat + 0x30) * cam.m[0 + j] + rdf(span, opt.mat + 0x34) * cam.m[4 + j] +
                      rdf(span, opt.mat + 0x38) * cam.m[8 + j]);
        for (int k = 0; k < 3; k++)
            cam.target[k] = C0[k] + 5000.0f * cam.m[8 + k];
    }
    if (opt.reverse) {
        // rows = (right, down, forward) looking from the target toward the camera position.
        float C0[3] = {rdf(span, cam_base + 0xd0), rdf(span, cam_base + 0xd4), rdf(span, cam_base + 0xd8)};
        float f[3];
        float d2 = 0;
        for (int k = 0; k < 3; k++) {
            f[k] = C0[k] - cam.target[k];
            d2 += f[k] * f[k];
        }
        float inv = 1.0f / std::sqrt(d2);
        for (int k = 0; k < 3; k++)
            f[k] *= inv;
        float r[3] = {-f[2], 0, f[0]}; // f × (0,1,0) = camera right
        float rl = 1.0f / std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
        for (int k = 0; k < 3; k++)
            r[k] *= rl;
        float dn[3] = {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]};
        for (int k = 0; k < 3; k++) {
            cam.m[0 * 4 + k] = r[k];
            cam.m[1 * 4 + k] = dn[k];
            cam.m[2 * 4 + k] = f[k];
        }
        // translation = -T·M
        for (int j = 0; j < 3; j++)
            cam.m[12 + j] = -(cam.target[0] * cam.m[0 + j] + cam.target[1] * cam.m[4 + j] +
                              cam.target[2] * cam.m[8 + j]);
        cam.m[3] = cam.m[7] = cam.m[11] = 0;
        cam.m[15] = 1;
    }
    std::printf("camera slot %d @ %#x: fx=%.4f fy=%.4f\n", opt.slot, unsigned(cam_base), cam.fx, cam.fy);
    if (opt.stats)
        std::printf("  pos=(%.1f,%.1f,%.1f) target=(%.1f,%.1f,%.1f)\n", rdf(span, cam_base + 0xd0),
                    rdf(span, cam_base + 0xd4), rdf(span, cam_base + 0xd8), rdf(span, cam_base + 0xe0),
                    rdf(span, cam_base + 0xe4), rdf(span, cam_base + 0xe8));

    Stage stage;
    if (opt.stage_addrs.empty())
        opt.stage_addrs.push_back(0xc84970);
    for (u32 addr : opt.stage_addrs) {
        Stage one;
        if (!maptk4_parse_ee(span, addr, one)) {
            std::fprintf(stderr, "MAPTK4 parse failed at %#x\n", addr);
            return 1;
        }
        // Merge: instances keep their model index relative to the growing model list.
        const size_t base = stage.models.size();
        stage.models.insert(stage.models.end(), one.models.begin(), one.models.end());
        for (StageInstance& inst : one.instances) {
            if (inst.model >= 0)
                inst.model += int(base);
            stage.instances.push_back(inst);
        }
        std::printf("stage @ %#x: %zu models, %zu instances\n", addr, one.models.size(),
                    one.instances.size());
    }
    std::printf("stage: %zu models, %zu instances total\n", stage.models.size(), stage.instances.size());

    // Stage lighting globals (stage_vertex_pipeline.md §1.1: the xf colour rows are filled from
    // these per-instance; we use the globals directly).
    LightRig rig{};
    float light0[3] = {0, 1, 0}; // rig.dir[0] copy: the char loop shadows `rig` with a CharRig
    {
        auto rq = [&](u32 a, float* out) {
            for (int k = 0; k < 3; k++)
                out[k] = rdf(span, a + 4 * k);
        };
        for (int k = 0; k < 3; k++)
            rq(0x2C67B0 + 16 * k, rig.dir[k]);
        light0[0] = rig.dir[0][0];
        light0[1] = rig.dir[0][1];
        light0[2] = rig.dir[0][2];
        rq(0x2C6770, rig.col[0]);
        rq(0x2C6780, rig.col[1]);
        rq(0x2C6790, rig.col[2]);
        rq(0x2C67A0, rig.ambient);
        rig.fog_slope = rdf(span, 0x2C6770 + 12);
        rig.fog_base = rdf(span, 0x2C6780 + 12);
        if (!(rig.fog_base > 0.0f && rig.fog_base < 10000.0f && rig.fog_slope < 0.0f)) {
            std::printf("fog params implausible (%g..%g) - fog disabled\n", rig.fog_base, rig.fog_slope);
            opt.nofog = true;
        }
        std::printf("lights: L0=(%.3f,%.3f,%.3f) c0=(%.2f,%.2f,%.2f) fog=%.4f..%.1f amb=(%.1f,%.1f,%.1f)\n",
                    rig.dir[0][0], rig.dir[0][1], rig.dir[0][2], rig.col[0][0], rig.col[0][1],
                    rig.col[0][2], rig.fog_base, rig.fog_slope, rig.ambient[0], rig.ambient[1],
                    rig.ambient[2]);
    }

    if (opt.stats) {
        // World-space extent of all stage vertices, and how much geometry sits near the look-at point.
        float T[3];
        for (int k = 0; k < 3; k++)
            T[k] = rdf(span, cam_base + 0xe0 + k * 4);
        double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
        size_t near_t = 0, total_v = 0;
        for (const StageInstance& inst : stage.instances) {
            if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                continue;
            for (const StageStrip& strip : stage.models[inst.model].strips)
                for (const StageVertex& v : strip.verts) {
                    float wp[3];
                    stage_xform(inst.world.data(), v.pos.data(), wp);
                    for (int k = 0; k < 3; k++) {
                        lo[k] = std::min(lo[k], double(wp[k]));
                        hi[k] = std::max(hi[k], double(wp[k]));
                    }
                    double d = 0;
                    for (int k = 0; k < 3; k++)
                        d += (wp[k] - T[k]) * (wp[k] - T[k]);
                    if (d < 1500.0 * 1500.0)
                        near_t++;
                    total_v++;
                }
        }
        std::printf("stage world bbox: (%.0f,%.0f,%.0f)..(%.0f,%.0f,%.0f), %zu verts, %zu within 1500 of target\n",
                    lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], total_v, near_t);
        double C[3];
        for (int k = 0; k < 3; k++)
            C[k] = rdf(span, cam_base + 0xd0 + k * 4);
        double dmin_c = 1e30, dmin_t = 1e30;
        for (const StageInstance& inst : stage.instances) {
            if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                continue;
            for (const StageStrip& strip : stage.models[inst.model].strips)
                for (const StageVertex& v : strip.verts) {
                    float wp[3];
                    stage_xform(inst.world.data(), v.pos.data(), wp);
                    double dc = 0, dt = 0;
                    for (int k = 0; k < 3; k++) {
                        dc += (wp[k] - C[k]) * (wp[k] - C[k]);
                        dt += (wp[k] - T[k]) * (wp[k] - T[k]);
                    }
                    dmin_c = std::min(dmin_c, dc);
                    dmin_t = std::min(dmin_t, dt);
                }
        }
        std::printf("nearest stage vertex: %.1f from camera, %.1f from target\n", std::sqrt(dmin_c),
                    std::sqrt(dmin_t));
        // Brightest stage vertices (the fluorescent light fixture is the brightest object in the frame).
        {
            float best = -1;
            float bw[3] = {0, 0, 0};
            int bi = -1, bc = 0;
            for (size_t ii = 0; ii < stage.instances.size(); ii++) {
                const StageInstance& inst = stage.instances[ii];
                if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                    continue;
                for (const StageStrip& strip : stage.models[inst.model].strips)
                    for (const StageVertex& v : strip.verts) {
                        float s = float(v.rgba[0]) + v.rgba[1] + v.rgba[2];
                        if (s > best) {
                            best = s;
                            stage_xform(inst.world.data(), v.pos.data(), bw);
                            bi = int(ii);
                            bc = s;
                        }
                    }
            }
            std::printf("brightest vertex: sum=%d inst %d at (%.0f,%.0f,%.0f)\n", bc, bi, bw[0], bw[1], bw[2]);
            // Same, restricted to the stage area the fighters stand in (within 15000 of P0).
            float P0f[3] = {rdf(span, 0x2a95b0 + 0xe00), rdf(span, 0x2a95b0 + 0xe04), rdf(span, 0x2a95b0 + 0xe08)};
            best = -1;
            bi = -1;
            for (size_t ii = 0; ii < stage.instances.size(); ii++) {
                const StageInstance& inst = stage.instances[ii];
                if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                    continue;
                for (const StageStrip& strip : stage.models[inst.model].strips)
                    for (const StageVertex& v : strip.verts) {
                        float wp[3];
                        stage_xform(inst.world.data(), v.pos.data(), wp);
                        float d = 0;
                        for (int k = 0; k < 3; k++)
                            d += (wp[k] - P0f[k]) * (wp[k] - P0f[k]);
                        float s = float(v.rgba[0]) + v.rgba[1] + v.rgba[2];
                        if (d < 15000.0f * 15000.0f && s > best) {
                            best = s;
                            bw[0] = wp[0];
                            bw[1] = wp[1];
                            bw[2] = wp[2];
                            bi = int(ii);
                            bc = int(s);
                        }
                    }
            }
            std::printf("brightest vertex near P0: sum=%d inst %d at (%.0f,%.0f,%.0f)\n", bc, bi, bw[0], bw[1],
                        bw[2]);
        }
        // Same, measured from each fighter's world position (P0/P1 globals, fighter+0xE00).
        for (u32 glob : {0x2A9420u, 0x2A9424u}) {
            u32 obj = rd32(span, glob);
            if (!obj || size_t(obj) + 0xE0C > span.size())
                continue;
            float F[3] = {rdf(span, obj + 0xe00), rdf(span, obj + 0xe04), rdf(span, obj + 0xe08)};
            double dmin_f = 1e30;
            for (const StageInstance& inst : stage.instances) {
                if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                    continue;
                for (const StageStrip& strip : stage.models[inst.model].strips)
                    for (const StageVertex& v : strip.verts) {
                        float wp[3];
                        stage_xform(inst.world.data(), v.pos.data(), wp);
                        double d = 0;
                        for (int k = 0; k < 3; k++)
                            d += (wp[k] - F[k]) * (wp[k] - F[k]);
                        dmin_f = std::min(dmin_f, d);
                    }
            }
            std::printf("fighter @ %#x = (%.0f,%.0f,%.0f): nearest stage vertex %.1f\n", obj, F[0], F[1], F[2],
                        std::sqrt(dmin_f));
        }
        // Which instance owns the vertex nearest the target?
        {
            double best = 1e30;
            size_t best_i = 0;
            for (size_t ii = 0; ii < stage.instances.size(); ii++) {
                const StageInstance& inst = stage.instances[ii];
                if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                    continue;
                for (const StageStrip& strip : stage.models[inst.model].strips)
                    for (const StageVertex& v : strip.verts) {
                        float wp[3];
                        stage_xform(inst.world.data(), v.pos.data(), wp);
                        double d = 0;
                        for (int k = 0; k < 3; k++)
                            d += (wp[k] - T[k]) * (wp[k] - T[k]);
                        if (d < best) {
                            best = d;
                            best_i = ii;
                        }
                    }
            }
            std::printf("instance owning the vertex nearest the target: %zu\n", best_i);
        }
        // The 12 instances whose centroid is nearest the camera, with their triangle fate.
        struct Inst { size_t idx; double d; double cx, cy, cz; size_t tris; };
        std::vector<Inst> near_inst;
        for (size_t ii = 0; ii < stage.instances.size(); ii++) {
            const StageInstance& inst = stage.instances[ii];
            if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                continue;
            double sx = 0, sy = 0, sz = 0;
            size_t n = 0, tris = 0;
            for (const StageStrip& strip : stage.models[inst.model].strips) {
                tris += strip.verts.size() > 2 ? strip.verts.size() - 2 : 0;
                for (const StageVertex& v : strip.verts) {
                    float wp[3];
                    stage_xform(inst.world.data(), v.pos.data(), wp);
                    sx += wp[0];
                    sy += wp[1];
                    sz += wp[2];
                    n++;
                }
            }
            if (!n)
                continue;
            Inst ni{ii, 0, sx / n, sy / n, sz / n, tris};
            double d = 0;
            for (int k = 0; k < 3; k++) {
                double p3[3] = {ni.cx, ni.cy, ni.cz};
                d += (p3[k] - T[k]) * (p3[k] - T[k]);
            }
            ni.d = std::sqrt(d);
            near_inst.push_back(ni);
        }
        std::sort(near_inst.begin(), near_inst.end(),
                  [](const Inst& a, const Inst& b) { return a.d < b.d; });
        for (size_t i = 0; i < 12 && i < near_inst.size(); i++)
            std::printf("  inst %4zu d_t=%9.1f centroid=(%.0f,%.0f,%.0f) tris=%zu\n", near_inst[i].idx,
                        near_inst[i].d, near_inst[i].cx, near_inst[i].cy, near_inst[i].cz,
                        near_inst[i].tris);
        // The 10 instances with the largest world XZ footprint (the sand, if it is in here).
        struct Big { size_t idx; double area, x0, x1, y0, y1, z0, z1; size_t tris; };
        std::vector<Big> bigs;
        for (size_t ii = 0; ii < stage.instances.size(); ii++) {
            const StageInstance& inst = stage.instances[ii];
            if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                continue;
            double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
            size_t n = 0, tris = 0;
            for (const StageStrip& strip : stage.models[inst.model].strips) {
                tris += strip.verts.size() > 2 ? strip.verts.size() - 2 : 0;
                for (const StageVertex& v : strip.verts) {
                    float wp[3];
                    stage_xform(inst.world.data(), v.pos.data(), wp);
                    for (int k = 0; k < 3; k++) {
                        lo[k] = std::min(lo[k], double(wp[k]));
                        hi[k] = std::max(hi[k], double(wp[k]));
                    }
                    n++;
                }
            }
            if (!n)
                continue;
            bigs.push_back({ii, (hi[0] - lo[0]) * (hi[2] - lo[2]), lo[0], hi[0], lo[1], hi[1], lo[2],
                            hi[2], tris});
        }
        std::sort(bigs.begin(), bigs.end(), [](const Big& a, const Big& b) { return a.area > b.area; });
        for (size_t i = 0; i < 10 && i < bigs.size(); i++)
            std::printf("  big inst %4zu xz=%8.0f x[%.0f..%.0f] y[%.0f..%.0f] z[%.0f..%.0f] tris=%zu\n",
                        bigs[i].idx, bigs[i].area, bigs[i].x0, bigs[i].x1, bigs[i].y0, bigs[i].y1,
                        bigs[i].z0, bigs[i].z1, bigs[i].tris);
        // All vertices within 2500 of the camera, by instance (what is actually near the view?).
        {
            std::map<size_t, std::pair<size_t, double>> nearc;
            for (size_t ii = 0; ii < stage.instances.size(); ii++) {
                const StageInstance& inst = stage.instances[ii];
                if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                    continue;
                for (const StageStrip& strip : stage.models[inst.model].strips)
                    for (const StageVertex& v : strip.verts) {
                        float wp[3];
                        stage_xform(inst.world.data(), v.pos.data(), wp);
                        double d = 0;
                        for (int k = 0; k < 3; k++)
                            d += (wp[k] - C[k]) * (wp[k] - C[k]);
                        d = std::sqrt(d);
                        if (d > 2500.0)
                            continue;
                        auto& e = nearc[ii];
                        e.first++;
                        if (e.second == 0.0 || d < e.second)
                            e.second = d;
                    }
            }
            std::printf("verts within 2500 of camera, by instance:\n");
            for (auto& [ii, e] : nearc)
                std::printf("  inst %4zu n=%5zu dmin=%.0f\n", ii, e.first, e.second);
        }
        // --only N also dumps that instance's strips (world positions + colours) for inspection.
        if (opt.only_inst >= 0) {
            const StageInstance& inst = stage.instances[size_t(opt.only_inst)];
            std::printf("inst %d model %d world:", opt.only_inst, inst.model);
            for (int k = 0; k < 16; k++)
                std::printf(" %g", inst.world[k]);
            std::printf("\n");
            for (const StageStrip& strip : stage.models[inst.model].strips) {
                float ulo = 1e30, uhi = -1e30, vlo = 1e30, vhi = -1e30;
                for (const StageVertex& v : strip.verts) {
                    ulo = std::min(ulo, v.uv[0]);
                    uhi = std::max(uhi, v.uv[0]);
                    vlo = std::min(vlo, v.uv[1]);
                    vhi = std::max(vhi, v.uv[1]);
                }
                std::printf(" strip n=%zu tex=%d tbp0=%#x tw=%u th=%u psm=%#x uv[%.2f..%.2f]x[%.2f..%.2f] a1=%#llx t1=%#llx\n",
                            strip.verts.size(), int(strip.textured), strip.tex.tbp0, strip.tex.tw, strip.tex.th,
                            strip.tex.psm, ulo, uhi, vlo, vhi,
                            (unsigned long long)strip.alpha1, (unsigned long long)strip.test1);
                for (const StageVertex& v : strip.verts) {
                    float wp[3];
                    stage_xform(inst.world.data(), v.pos.data(), wp);
                    std::printf("   (%9.1f,%9.1f,%9.1f) rgba=%d,%d,%d,%d\n", wp[0], wp[1], wp[2],
                                v.rgba[0], v.rgba[1], v.rgba[2], v.rgba[3]);
                }
            }
        }
        // Vertices near ground level (|y-1420| < 60) within 3000 of P0, by instance: is the sand
        // under the fighters in these containers at all?
        {
            float P0g[3] = {rdf(span, 0x2a95b0 + 0xe00), rdf(span, 0x2a95b0 + 0xe04),
                            rdf(span, 0x2a95b0 + 0xe08)};
            std::map<size_t, std::pair<size_t, double>> ground;  // inst -> (count, min dist)
            for (size_t ii = 0; ii < stage.instances.size(); ii++) {
                const StageInstance& inst = stage.instances[ii];
                if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
                    continue;
                for (const StageStrip& strip : stage.models[inst.model].strips)
                    for (const StageVertex& v : strip.verts) {
                        float wp[3];
                        stage_xform(inst.world.data(), v.pos.data(), wp);
                        if (std::abs(wp[1] - 1420.0f) > 60.0f)
                            continue;
                        double d = 0;
                        for (int k = 0; k < 3; k++)
                            d += (wp[k] - P0g[k]) * (wp[k] - P0g[k]);
                        d = std::sqrt(d);
                        if (d > 3000.0)
                            continue;
                        auto& e = ground[ii];
                        e.first++;
                        if (e.second == 0.0 || d < e.second)
                            e.second = d;
                    }
            }
            std::printf("ground-level (y 1360..1480) verts within 3000 of P0:\n");
            for (auto& [ii, e] : ground)
                std::printf("  inst %4zu n=%5zu dmin=%.0f\n", ii, e.first, e.second);
        }
        // Batch-header histogram: validates the q0/q2/q3/q5 flag decode against the MSCAL programs.
        {
            std::map<std::pair<u32, int>, size_t> hist;  // (mscal, flags) -> strips
            for (const StageModel& m : stage.models)
                for (const StageStrip& s : m.strips) {
                    int flags = (s.grey128 ? 1 : 0) | (s.lit ? 2 : 0) | (s.background ? 4 : 0) |
                                (s.colmode << 3);
                    hist[{s.mscal, flags}]++;
                }
            std::printf("batch headers (mscal, grey|lit|bg|colmode<<3): strips\n");
            for (auto& [k, n] : hist)
                std::printf("  mscal %#06x flags %c%c%c col%d: %zu\n", k.first, (k.second & 1) ? 'G' : '-',
                            (k.second & 2) ? 'L' : '-', (k.second & 4) ? 'B' : '-', (k.second >> 3) & 7, n);
        }
        // Where are the background batches? Which models own them, and who references them.
        {
            std::vector<size_t> bg_models;
            for (size_t mi = 0; mi < stage.models.size(); mi++) {
                bool has = false;
                for (const StageStrip& s : stage.models[mi].strips)
                    has = has || s.background;
                if (has)
                    bg_models.push_back(mi);
            }
            std::printf("models with background batches: %zu of %zu\n", bg_models.size(),
                        stage.models.size());
            for (size_t mi : bg_models) {
                std::string users;
                for (size_t ii = 0; ii < stage.instances.size(); ii++)
                    if (stage.instances[ii].model == int(mi))
                        users += std::to_string(ii) + " ";
                // world bbox of the first user (or local if none)
                const StageModel& m = stage.models[mi];
                double lo[3] = {1e30, 1e30, 1e30}, hi[3] = {-1e30, -1e30, -1e30};
                const float* W = nullptr;
                for (size_t ii = 0; ii < stage.instances.size(); ii++)
                    if (stage.instances[ii].model == int(mi)) {
                        W = stage.instances[ii].world.data();
                        break;
                    }
                float ident[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
                for (const StageStrip& s : m.strips)
                    for (const StageVertex& v : s.verts) {
                        float wp[3];
                        stage_xform(W ? W : ident, v.pos.data(), wp);
                        for (int k = 0; k < 3; k++) {
                            lo[k] = std::min(lo[k], double(wp[k]));
                            hi[k] = std::max(hi[k], double(wp[k]));
                        }
                    }
                std::printf("  model %4zu (%zu strips) users: %s bbox x[%.0f..%.0f] y[%.0f..%.0f] z[%.0f..%.0f]\n",
                            mi, m.strips.size(), users.empty() ? "NONE" : users.c_str(), lo[0], hi[0], lo[1],
                            hi[1], lo[2], hi[2]);
            }
        }
    }

    // --tex: replay the GS texture-upload packets found in the RAM dump into a VRAM window so
    // textured strips can be sampled (same path as chars.cpp). Last upload to an address wins,
    // which is the closest we get to the live VRAM at the save instant.
    GsVram vram;
    if (opt.tex) {
        gsvram_load_packets(vram, span, 0, span.size());
        std::printf("vram: replayed texture packets over the whole %zu-byte dump\n", ram.size());
        if (opt.stats) { // fill ratio of every distinct strip texture region (tbp0 space)
            std::map<u32, std::pair<u32, size_t>> seen; // tbp0 -> (tw/th hint, count)
            for (const StageModel& m : stage.models)
                for (const StageStrip& s : m.strips)
                    if (s.textured)
                        seen[s.tex.tbp0].first = s.tex.tw;
            for (auto& [tbp0, e] : seen) {
                size_t lo = size_t(tbp0) * 256, nz = 0, n = std::min<size_t>(0x80000, vram.mem.size() - lo);
                for (size_t i = 0; i < n; i++)
                    nz += vram.mem[lo + i] != 0;
                std::printf("  tex tbp0 %#08x (tw %u): %zu/%zu nonzero\n", tbp0, e.first, nz, n);
            }
        }
    }

    // Build screen-space triangles (CPU projection).
    std::vector<Vertex> verts;
    std::vector<Vertex> verts_t; // transparent strips (vertex alpha < 0x80): drawn last, no depth write
    std::vector<Vertex> verts_s; // ground shadows: blended, but depth-write so coplanar duplicates do not stack
    size_t tris_total = 0, tris_drawn = 0, tris_near = 0;
    double ndc_min_x = 1e30, ndc_max_x = -1e30, ndc_min_y = 1e30, ndc_max_y = -1e30;
    unsigned long col_sum = 0;
    size_t col_n = 0;
    for (const StageInstance& inst : stage.instances) {
        if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
            continue;
        if (opt.only_inst >= 0 && &inst - stage.instances.data() != opt.only_inst)
            continue;
        { // --skip N: drop those instances (debugging overlaps).
            int idx = int(&inst - stage.instances.data());
            bool drop = false;
            for (int s : opt.skip)
                drop = drop || s == idx;
            if (drop)
                continue;
        }
        for (const StageStrip& strip : stage.models[inst.model].strips) {
            const auto& sv = strip.verts;
            if (!opt.water && strip.textured) {
                // The water/foam floor layers (0x456/0x3ED, vertex colour black to (51,51,51), water.md
                // §4) get their look from textures re-uploaded every frame - unrecoverable from a
                // static save, so drop them instead of painting dark grey over the sand. The sand
                // base layer (0x295, vertex (128,128,128)) and the sand grid stay.
                bool water_layer = true;
                for (const StageVertex& v : sv)
                    if (v.rgba[0] + v.rgba[1] + v.rgba[2] >= 300) {
                        water_layer = false;
                        break;
                    }
                if (water_layer)
                    continue;
            }
            for (size_t k = 0; k + 2 < sv.size(); k++) {
                tris_total++;
                Vertex out[3];
                bool ok = true;
                for (int j = 0; j < 3; j++) {
                    size_t idx = k + size_t(j);
                    float wp[3];
                    stage_xform(inst.world.data(), sv[idx].pos.data(), wp);
                    float nx, ny, dz, vw;
                    if (!project(cam, opt, wp, nx, ny, dz, vw)) {
                        ok = false;
                        break;
                    }
                    u8 rgba[4] = {sv[idx].rgba[0], sv[idx].rgba[1], sv[idx].rgba[2], 255};
                    bool has_tex = opt.tex && strip.textured;
                    u32 texel = 0;
                    if (has_tex) {
                        texel = vram.sample_uv(strip.tex.tbp0, strip.tex.tbw, strip.tex.psm, strip.tex.cbp,
                                               strip.tex.tw, strip.tex.th, strip.tex.wms, strip.tex.wmt,
                                               strip.tex.minu, strip.tex.maxu, strip.tex.minv, strip.tex.maxv,
                                               sv[idx].uv[0], sv[idx].uv[1]);
                        // A pure-black texel almost always means the upload/CLUT is not in the dump
                        // (the packet buffer was reused before the save) - keep the vertex colour.
                        if ((texel & 0x00ffffffu) == 0)
                            has_tex = false;
                    }
                    {
                        const float* W = inst.world.data();
                        const float* n = sv[idx].nrm.data();
                        float nw[3] = {n[0] * W[0] + n[1] * W[4] + n[2] * W[8],
                                       n[0] * W[1] + n[1] * W[5] + n[2] * W[9],
                                       n[0] * W[2] + n[1] * W[6] + n[2] * W[10]};
                        shade_vertex(strip, rig, opt, nw, vw, rgba, has_tex, texel);
                    }
                    out[j] = {nx, ny, dz, rgba[0], rgba[1], rgba[2],
                              u8(std::min(255, int(sv[idx].rgba[3]) * 255 / 128))}; // GS: 0x80 = 1.0
                    if (opt.instcolor) {
                        int idx = int(&inst - stage.instances.data());
                        out[j].r = u8(idx & 0xff);
                        out[j].g = u8((idx >> 8) & 0xff);
                        out[j].b = 64;
                    }
                }
                if (!ok) {
                    tris_near++;
                    continue;
                }
                if (out[0].a < 255 || out[1].a < 255 || out[2].a < 255)
                    verts_t.insert(verts_t.end(), out, out + 3); // glass/reflection: ALPHA_1 0x44 blend
                else
                    verts.insert(verts.end(), out, out + 3);
                tris_drawn++;
                for (const Vertex& v : out) {
                    ndc_min_x = std::min(ndc_min_x, double(v.x));
                    ndc_max_x = std::max(ndc_max_x, double(v.x));
                    ndc_min_y = std::min(ndc_min_y, double(v.y));
                    ndc_max_y = std::max(ndc_max_y, double(v.y));
                    col_sum += v.r + v.g + v.b;
                    col_n += 3;
                }
            }
        }
    }
    std::printf("triangles: %zu total, %zu drawn, %zu skipped (near/behind)\n", tris_total, tris_drawn,
                tris_near);
    if (tris_drawn)
        std::printf("ndc bounds x [%.3f, %.3f] y [%.3f, %.3f], mean vertex colour %.1f/255\n",
                    ndc_min_x, ndc_max_x, ndc_min_y, ndc_max_y, double(col_sum) / double(col_n));
    { // on-screen triangle count + first vertices, for debugging the projection
        size_t onscreen = 0;
        for (size_t i = 0; i + 2 < verts.size(); i += 3) {
            bool ok = true;
            for (int j = 0; j < 3; j++)
                ok = ok && std::abs(verts[i + j].x) < 1.0f && std::abs(verts[i + j].y) < 1.0f;
            if (ok)
                onscreen++;
        }
        std::printf("fully on-screen triangles: %zu\n", onscreen);
        for (size_t i = 0; i < 3 && i < verts.size(); i++) {
            const Vertex& v = verts[i];
            std::printf("  v%zu: x=%.4f y=%.4f d=%.4f rgba=%d,%d,%d\n", i, v.x, v.y, v.depth, v.r, v.g,
                        v.b);
        }
    }

    // --chars <iso>: skin the two fighters from the disc + RAM pose and add them to the same
    // draw (tools/t4r_fightshot/chars.h; the head-light term matches chars_raster's).
    if (opt.chars_iso) {
        Disc disc;
        std::string derr;
        if (!disc.open(opt.chars_iso, derr)) {
            std::fprintf(stderr, "%s: %s\n", opt.chars_iso, derr.c_str());
            return 1;
        }
        CharCamera ccam;
        for (int k = 0; k < 16; k++)
            ccam.m[k] = cam.m[k];
        ccam.fx = cam.fx;
        ccam.fy = cam.fy;
        ccam.cx = opt.cx;
        ccam.cy = opt.cy;
        for (int p = 0; p < 2; p++) {
            CharRig rig;
            if (!chars_rig(span, p, rig)) {
                std::printf("P%d: no rig in the capture, skipped\n", p);
                continue;
            }
            int rec = opt.crec[p];
            if (rec < 0) {
                std::vector<float> score;
                std::vector<int> hits = chars_find_records(disc, span, rig.container, 0, -1, &score);
                int best = -1;
                for (size_t k = 0; k < hits.size(); k++)
                    if (best < 0 || score[k] > score[size_t(best)])
                        best = int(k);
                if (best < 0) {
                    std::printf("P%d: no matching disc record (use --crec)\n", p);
                    continue;
                }
                rec = hits[size_t(best)];
            }
            std::vector<CharTri> tris;
            CharSkinStats st;
            std::string err;
            if (!chars_skin(disc, rec, span, rig, tris, &st, &err,
                            opt.drawn ? CharPose::Drawn : CharPose::Ram, &ccam)) {
                std::printf("P%d rec %d: skin failed: %s\n", p, rec, err.c_str());
                continue;
            }
            size_t added = 0;
            for (const CharTri& t : tris) {
                Vertex out[3];
                bool ok = true;
                for (int j = 0; j < 3; j++) {
                    float nx, ny, dz, vw;
                    if (!project(cam, opt, t.p[j].data(), nx, ny, dz, vw)) {
                        ok = false;
                        break;
                    }
                    const float* n = t.n[j].data();
                    float nz = n[0] * cam.m[2] + n[1] * cam.m[6] + n[2] * cam.m[10];
                    float nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                    float lit = 0.35f + 0.65f * (nl > 0 ? std::fabs(nz) / nl : 1.f);
                    u32 c = t.rgba[j]; // RGBA8888 little-endian (gs_vram.h)
                    out[j] = {nx, ny, dz, u8(std::min(255.0f, float(c & 0xff) * lit)),
                              u8(std::min(255.0f, float((c >> 8) & 0xff) * lit)),
                              u8(std::min(255.0f, float((c >> 16) & 0xff) * lit)), 255};
                }
                if (!ok)
                    continue;
                verts.insert(verts.end(), out, out + 3);
                added++;
            }
            std::printf("P%d rec %d: %zu skinned triangles, %zu projected in\n", p, rec, tris.size(), added);
            if (opt.shadows) {
                // Ground shadow: the mesh projected along a steepened light travel direction onto
                // y = --ground + 2 (the game's 0x37D pass projectively textures the ground with a
                // shadow map, water.md §3; the map matrix is not in the save). The scene light is
                // ~15 deg up, which would stretch the blob to 3x the fighter height; the
                // reference blob sits ~0.5x height from the feet, so the shadow light is steeper:
                // normalise(L0.x, L0.y*--shadowk, L0.z), fitted to ko_match1. Own pass with depth
                // write so the self-overlapping triangles do not blend repeatedly to black.
                float L[3] = {light0[0], light0[1] * opt.shadowk, light0[2]};
                float ln = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
                L[0] /= ln;
                L[1] /= ln;
                L[2] /= ln;
                u8 sa = u8(std::max(0.0f, std::min(255.0f, opt.shadowa)));
                float gy = opt.ground + 2.0f;
                size_t sh = 0;
                float bmin[3] = {1e30f, 1e30f, 1e30f}, bmax[3] = {-1e30f, -1e30f, -1e30f};
                for (const CharTri& t : tris) {
                    Vertex out[3];
                    bool ok = L[1] > 1e-4f;
                    for (int j = 0; ok && j < 3; j++) {
                        const float* q0 = t.p[j].data();
                        float s = (q0[1] - gy) / L[1];
                        float q[3] = {q0[0] - s * L[0], gy, q0[2] - s * L[2]};
                        for (int kk = 0; kk < 3; kk++) {
                            bmin[kk] = std::min(bmin[kk], q[kk]);
                            bmax[kk] = std::max(bmax[kk], q[kk]);
                        }
                        float nx, ny, dz, vw;
                        if (!project(cam, opt, q, nx, ny, dz, vw))
                            ok = false;
                        else
                            out[j] = {nx, ny, dz, 0, 0, 0, sa};
                    }
                    if (!ok)
                        continue;
                    verts_s.insert(verts_s.end(), out, out + 3);
                    sh++;
                }
                std::printf("P%d: %zu shadow triangles, projected bbox x %.0f..%.0f z %.0f..%.0f\n", p, sh,
                            bmin[0], bmax[0], bmin[2], bmax[2]);
            }
        }
    }
    // Draw order: opaque, then ground shadows (blend + depth write so coplanar shadow triangles
    // do not stack), then transparent strips last (painter order; the game draws blends last).
    size_t opaque_n = verts.size();
    size_t shadow_n = verts_s.size();
    verts.insert(verts.end(), verts_s.begin(), verts_s.end());
    verts.insert(verts.end(), verts_t.begin(), verts_t.end());
    if (!verts_s.empty())
        std::printf("shadows: %zu triangles\n", shadow_n / 3);
    if (!verts_t.empty())
        std::printf("transparent: %zu triangles (vertex alpha < 0x80), drawn last\n", verts_t.size() / 3);
    if (verts.empty()) {
        std::fprintf(stderr, "nothing to draw\n");
        return 1;
    }
    if (opt.test_tri) {
        verts.clear();
        verts.push_back({-0.9f, -0.9f, 0.5f, 0, 255, 0, 255});
        verts.push_back({0.9f, -0.9f, 0.5f, 0, 255, 0, 255});
        verts.push_back({0.0f, 0.9f, 0.5f, 0, 255, 0, 255});
        opaque_n = 3;
        shadow_n = 0;
    }

    // --- SDL_GPU ---
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    int rc = 1;
    SDL_GPUDevice* device = nullptr;
    SDL_Window* window = nullptr;
    SDL_GPUShader* vs = nullptr;
    SDL_GPUShader* fs = nullptr;
    SDL_GPUTexture* color_tex = nullptr;
    SDL_GPUTexture* depth_tex = nullptr;
    SDL_GPUBuffer* vbo = nullptr;
    SDL_GPUTransferBuffer* upload = nullptr;
    SDL_GPUTransferBuffer* readback = nullptr;
    SDL_GPUGraphicsPipeline* pipeline = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_t = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_s = nullptr;
    SDL_GPUGraphicsPipeline* pipeline_s2 = nullptr;
    do {
        device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, true, nullptr);
        if (!device) {
            std::fprintf(stderr, "SDL_CreateGPUDevice: %s\n", SDL_GetError());
            break;
        }
        window = SDL_CreateWindow("t4r_fightshot", opt.w, opt.h, SDL_WINDOW_HIDDEN);
        if (!window || !SDL_ClaimWindowForGPUDevice(device, window)) {
            std::fprintf(stderr, "window/claim: %s\n", SDL_GetError());
            break;
        }

        SDL_GPUTextureCreateInfo tex_ci = {};
        tex_ci.type = SDL_GPU_TEXTURETYPE_2D;
        tex_ci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        tex_ci.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        tex_ci.width = Uint32(opt.w);
        tex_ci.height = Uint32(opt.h);
        tex_ci.layer_count_or_depth = 1;
        tex_ci.num_levels = 1;
        tex_ci.sample_count = SDL_GPU_SAMPLECOUNT_1;
        color_tex = SDL_CreateGPUTexture(device, &tex_ci);

        tex_ci.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
        tex_ci.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
        depth_tex = SDL_CreateGPUTexture(device, &tex_ci);
        if (!color_tex || !depth_tex) {
            std::fprintf(stderr, "textures: %s\n", SDL_GetError());
            break;
        }

        SDL_GPUShaderCreateInfo sh_ci = {};
        sh_ci.entrypoint = "main";
        sh_ci.format = SDL_GPU_SHADERFORMAT_SPIRV;
        sh_ci.code_size = kFightVertSpvWords * 4;
        sh_ci.code = reinterpret_cast<const Uint8*>(kFightVertSpv);
        sh_ci.stage = SDL_GPU_SHADERSTAGE_VERTEX;
        vs = SDL_CreateGPUShader(device, &sh_ci);
        sh_ci.code_size = kFightFragSpvWords * 4;
        sh_ci.code = reinterpret_cast<const Uint8*>(kFightFragSpv);
        sh_ci.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
        fs = SDL_CreateGPUShader(device, &sh_ci);
        if (!vs || !fs) {
            std::fprintf(stderr, "shaders: %s\n", SDL_GetError());
            break;
        }

        size_t vbytes = verts.size() * sizeof(Vertex);
        SDL_GPUTransferBufferCreateInfo tb_ci = {};
        tb_ci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tb_ci.size = Uint32(vbytes);
        upload = SDL_CreateGPUTransferBuffer(device, &tb_ci);
        tb_ci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
        tb_ci.size = Uint32(opt.w) * Uint32(opt.h) * 4;
        readback = SDL_CreateGPUTransferBuffer(device, &tb_ci);
        SDL_GPUBufferCreateInfo buf_ci = {};
        buf_ci.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
        buf_ci.size = Uint32(vbytes);
        vbo = SDL_CreateGPUBuffer(device, &buf_ci);
        if (!upload || !readback || !vbo) {
            std::fprintf(stderr, "buffers: %s\n", SDL_GetError());
            break;
        }
        void* up = SDL_MapGPUTransferBuffer(device, upload, true);
        std::memcpy(up, verts.data(), vbytes);
        SDL_UnmapGPUTransferBuffer(device, upload);

        SDL_GPUCommandBuffer* cmdbuf = SDL_AcquireGPUCommandBuffer(device);

        SDL_GPUBufferRegion dst_region = {};
        dst_region.buffer = vbo;
        dst_region.size = Uint32(vbytes);
        SDL_GPUTransferBufferLocation src_loc = {};
        src_loc.transfer_buffer = upload;
        SDL_GPUCopyPass* upload_pass = SDL_BeginGPUCopyPass(cmdbuf);
        SDL_UploadToGPUBuffer(upload_pass, &src_loc, &dst_region, false);
        SDL_EndGPUCopyPass(upload_pass);

        SDL_GPUDepthStencilTargetInfo di = {};
        di.texture = depth_tex;
        di.load_op = SDL_GPU_LOADOP_CLEAR;
        di.store_op = SDL_GPU_STOREOP_DONT_CARE;
        di.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
        di.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
        di.clear_depth = 1;

        SDL_GPUColorTargetInfo ct = {};
        ct.texture = color_tex;
        ct.load_op = SDL_GPU_LOADOP_CLEAR;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        ct.clear_color = {0, 0, 0, 1};

        SDL_GPUDepthStencilState ds = {};
        // LESS: nearer wins; coplanar ties go to the first drawn. The game uses ZTST GEQUAL (later
        // coplanar layers win, water.md §4.1) but its top floor layers are dynamic-texture water
        // we cannot reproduce; with the water layers skipped the sand grid (drawn first) winning
        // the tie is the closest static match. (LEQUAL was tried: it lets the fighters' own inner
        // surfaces win.)
        ds.compare_op = SDL_GPU_COMPAREOP_LESS;
        ds.enable_depth_test = true;
        ds.enable_depth_write = true;
        for (SDL_GPUStencilOpState* so : {&ds.front_stencil_state, &ds.back_stencil_state}) {
            so->fail_op = so->pass_op = so->depth_fail_op = SDL_GPU_STENCILOP_KEEP;
            so->compare_op = SDL_GPU_COMPAREOP_ALWAYS;
        }
        ds.compare_mask = ds.write_mask = 0xFF;

        SDL_GPUColorTargetBlendState blend = {};
        blend.color_write_mask = SDL_GPUColorComponentFlags(SDL_GPU_COLORCOMPONENT_R |
                                                           SDL_GPU_COLORCOMPONENT_G |
                                                           SDL_GPU_COLORCOMPONENT_B |
                                                           SDL_GPU_COLORCOMPONENT_A);

        SDL_GPUVertexBufferDescription vbd = {};
        vbd.slot = 0;
        vbd.pitch = sizeof(Vertex);
        vbd.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
        SDL_GPUVertexAttribute attrs[3] = {};
        for (int j = 0; j < 3; j++)
            attrs[j].buffer_slot = 0;
        attrs[0].location = 0;
        attrs[0].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2;
        attrs[0].offset = 0;
        attrs[1].location = 1;
        attrs[1].format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT;
        attrs[1].offset = 8;
        attrs[2].location = 2;
        attrs[2].format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM;
        attrs[2].offset = 12;
        SDL_GPUVertexInputState vis = {};
        vis.vertex_buffer_descriptions = &vbd;
        vis.num_vertex_buffers = 1;
        vis.vertex_attributes = attrs;
        vis.num_vertex_attributes = 3;

        SDL_GPUColorTargetDescription ctd = {};
        ctd.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        ctd.blend_state = blend;

        SDL_GPUGraphicsPipelineCreateInfo pi = {};
        pi.vertex_shader = vs;
        pi.fragment_shader = fs;
        pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        pi.vertex_input_state = vis;
        pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        pi.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
        pi.depth_stencil_state = ds;
        pi.target_info.color_target_descriptions = &ctd;
        pi.target_info.num_color_targets = 1;
        pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT_S8_UINT;
        pi.target_info.has_depth_stencil_target = true;
        pipeline = SDL_CreateGPUGraphicsPipeline(device, &pi);
        if (!pipeline) {
            std::fprintf(stderr, "pipeline: %s\n", SDL_GetError());
            SDL_CancelGPUCommandBuffer(cmdbuf);
            break;
        }
        // Second pipeline: ALPHA_1 0x44 blend ((Cs-Cd)·As+Cd), depth-tested but no depth write,
        // drawn after the opaque pass (glass, reflections).
        {
            SDL_GPUColorTargetBlendState tb = {};
            tb.color_write_mask = blend.color_write_mask;
            tb.enable_blend = true;
            tb.color_blend_op = SDL_GPU_BLENDOP_ADD;
            tb.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            tb.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            tb.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            tb.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            tb.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            SDL_GPUColorTargetDescription ctd2 = ctd;
            ctd2.blend_state = tb;
            SDL_GPUGraphicsPipelineCreateInfo pi2 = pi;
            pi2.depth_stencil_state.enable_depth_write = false;
            pi2.target_info.color_target_descriptions = &ctd2;
            pipeline_t = SDL_CreateGPUGraphicsPipeline(device, &pi2);
            if (!pipeline_t) {
                std::fprintf(stderr, "pipeline_t: %s\n", SDL_GetError());
                SDL_CancelGPUCommandBuffer(cmdbuf);
                break;
            }
        }
        // Shadow passes. The projected mesh is a pile of coplanar triangles at y = ground+2, and
        // coplanar depth ties are an epsilon coin flip, so a plain blend pass stacks 2-3 blends
        // per pixel. Instead: (s) write the shadow plane into the depth buffer with colour writes
        // off, then (s2) re-draw it blended with depth test EQUAL: only the exact depth winner
        // passes, so every shadow pixel darkens exactly once (and shadow behind opaque geometry
        // fails EQUAL and is dropped, as the real 0x37D pass would).
        {
            SDL_GPUColorTargetDescription ctd3 = ctd;
            SDL_GPUColorTargetBlendState zb = {};
            zb.color_write_mask = blend.color_write_mask;
            zb.enable_blend = true;
            zb.color_blend_op = SDL_GPU_BLENDOP_ADD;
            zb.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            zb.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO; // 0*Cs + 1*Cd = Cd: colour untouched,
            zb.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE; // depth still written.
            zb.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            zb.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            ctd3.blend_state = zb;
            SDL_GPUGraphicsPipelineCreateInfo pi3 = pi;
            pi3.target_info.color_target_descriptions = &ctd3;
            pipeline_s = SDL_CreateGPUGraphicsPipeline(device, &pi3);
            if (!pipeline_s) {
                std::fprintf(stderr, "pipeline_s: %s\n", SDL_GetError());
                SDL_CancelGPUCommandBuffer(cmdbuf);
                break;
            }
            SDL_GPUColorTargetBlendState sb = {};
            sb.color_write_mask = blend.color_write_mask;
            sb.enable_blend = true;
            sb.color_blend_op = SDL_GPU_BLENDOP_ADD;
            sb.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            sb.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            sb.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            sb.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            sb.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            SDL_GPUColorTargetDescription ctd4 = ctd;
            ctd4.blend_state = sb;
            SDL_GPUGraphicsPipelineCreateInfo pi4 = pi;
            pi4.depth_stencil_state.enable_depth_write = false;
            pi4.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_EQUAL;
            pi4.target_info.color_target_descriptions = &ctd4;
            pipeline_s2 = SDL_CreateGPUGraphicsPipeline(device, &pi4);
            if (!pipeline_s2) {
                std::fprintf(stderr, "pipeline_s2: %s\n", SDL_GetError());
                SDL_CancelGPUCommandBuffer(cmdbuf);
                break;
            }
        }

        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmdbuf, &ct, 1, &di);
        SDL_BindGPUGraphicsPipeline(pass, pipeline);
        SDL_GPUBufferBinding binding = {};
        binding.buffer = vbo;
        SDL_BindGPUVertexBuffers(pass, 0, &binding, 1);
        SDL_DrawGPUPrimitives(pass, Uint32(opaque_n), 1, 0, 0);
        if (shadow_n) {
            SDL_BindGPUGraphicsPipeline(pass, pipeline_s);
            SDL_DrawGPUPrimitives(pass, Uint32(shadow_n), 1, Uint32(opaque_n), 0);
            SDL_BindGPUGraphicsPipeline(pass, pipeline_s2);
            SDL_DrawGPUPrimitives(pass, Uint32(shadow_n), 1, Uint32(opaque_n), 0);
        }
        if (verts.size() > opaque_n + shadow_n) {
            SDL_BindGPUGraphicsPipeline(pass, pipeline_t);
            SDL_DrawGPUPrimitives(pass, Uint32(verts.size() - opaque_n - shadow_n), 1,
                                   Uint32(opaque_n + shadow_n), 0);
        }
        SDL_EndGPURenderPass(pass);

        SDL_GPUTextureRegion region = {};
        region.texture = color_tex;
        region.w = Uint32(opt.w);
        region.h = Uint32(opt.h);
        region.d = 1;
        SDL_GPUTextureTransferInfo dst = {};
        dst.transfer_buffer = readback;
        dst.pixels_per_row = Uint32(opt.w);
        dst.rows_per_layer = Uint32(opt.h);
        SDL_GPUCopyPass* copypass = SDL_BeginGPUCopyPass(cmdbuf);
        SDL_DownloadFromGPUTexture(copypass, &region, &dst);
        SDL_EndGPUCopyPass(copypass);

        SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmdbuf);
        if (!fence || !SDL_WaitForGPUFences(device, true, &fence, 1)) {
            std::fprintf(stderr, "submit: %s\n", SDL_GetError());
            if (fence)
                SDL_ReleaseGPUFence(device, fence);
            break;
        }
        SDL_ReleaseGPUFence(device, fence);

        size_t pbytes = size_t(opt.w) * opt.h * 4;
        std::vector<u32> pixels(size_t(opt.w) * opt.h);
        void* px = SDL_MapGPUTransferBuffer(device, readback, false);
        std::memcpy(pixels.data(), px, pbytes);
        SDL_UnmapGPUTransferBuffer(device, readback);

        if (!write_png(opt.out_path, opt.w, opt.h, pixels.data())) {
            std::fprintf(stderr, "cannot write %s\n", opt.out_path);
            break;
        }
        std::printf("wrote %s %dx%d\n", opt.out_path, opt.w, opt.h);
        rc = 0;
    } while (false);

    if (pipeline) SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
    if (pipeline_t) SDL_ReleaseGPUGraphicsPipeline(device, pipeline_t);
    if (pipeline_s) SDL_ReleaseGPUGraphicsPipeline(device, pipeline_s);
    if (pipeline_s2) SDL_ReleaseGPUGraphicsPipeline(device, pipeline_s2);
    if (readback) SDL_ReleaseGPUTransferBuffer(device, readback);
    if (upload) SDL_ReleaseGPUTransferBuffer(device, upload);
    if (vbo) SDL_ReleaseGPUBuffer(device, vbo);
    if (depth_tex) SDL_ReleaseGPUTexture(device, depth_tex);
    if (color_tex) SDL_ReleaseGPUTexture(device, color_tex);
    if (fs) SDL_ReleaseGPUShader(device, fs);
    if (vs) SDL_ReleaseGPUShader(device, vs);
    if (device && window) SDL_ReleaseWindowFromGPUDevice(device, window);
    if (window) SDL_DestroyWindow(window);
    if (device) SDL_DestroyGPUDevice(device);
    SDL_Quit();
    return rc;
}
