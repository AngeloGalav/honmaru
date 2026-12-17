#include "scene/fight_scene.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace t4r {

void scene_look_at(SceneCamera& cam, const float eye[3], const float target[3], const float up[3]) {
    auto sub = [](const float a[3], const float b[3], float o[3]) {
        for (int i = 0; i < 3; i++)
            o[i] = a[i] - b[i];
    };
    auto cross = [](const float a[3], const float b[3], float o[3]) {
        o[0] = a[1] * b[2] - a[2] * b[1];
        o[1] = a[2] * b[0] - a[0] * b[2];
        o[2] = a[0] * b[1] - a[1] * b[0];
    };
    auto dot = [](const float a[3], const float b[3]) {
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
    };
    auto norm = [&](float v[3]) {
        float n = std::sqrt(dot(v, v));
        for (int i = 0; i < 3; i++)
            v[i] /= n;
    };
    float f[3], r[3], d[3];
    sub(target, eye, f);
    norm(f);
    cross(up, f, r); // the game's view builder (fn_00216BB8): right = up x forward
    norm(r);
    cross(f, r, d); // view-down row
    float* m = cam.view.data();
    // Row-vector convention (camera.md §1): row 0 = right, row 1 = view-down, row 2 = forward,
    // row 3 = -eye·basis.
    m[0] = r[0]; m[4] = r[1]; m[8] = r[2]; m[12] = -dot(r, eye);
    m[1] = d[0]; m[5] = d[1]; m[9] = d[2]; m[13] = -dot(d, eye);
    m[2] = f[0]; m[6] = f[1]; m[10] = f[2]; m[14] = -dot(f, eye);
    m[3] = 0; m[7] = 0; m[11] = 0; m[15] = 1;
}

void scene_view(const SceneCamera& cam, const float p[3], float v[3]) {
    const float* m = cam.view.data();
    v[0] = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
    v[1] = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
    v[2] = p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14];
}

void scene_project_view(const SceneCamera& cam, const float v[3], float& x, float& y, float& depth) {
    const float sx = cam.cx + cam.fx * v[0] / v[2];
    const float sy = cam.cy + cam.fy * v[1] / v[2]; // view +y is DOWN (row 1), like fightshot's ydown path
    x = 2.0f * sx / float(cam.w) - 1.0f;
    y = 1.0f - 2.0f * sy / float(cam.h); // SDL_GPU NDC y is up
    depth = v[2] / cam.far_clip;
}

bool scene_project(const SceneCamera& cam, const float p[3], float& x, float& y, float& depth,
                   float& view_z) {
    float v[3];
    scene_view(cam, p, v);
    if (!(v[2] > cam.near_clip))
        return false;
    scene_project_view(cam, v, x, y, depth);
    view_z = v[2];
    return true;
}

namespace {

// The water/foam floor layers (water.md §4): textured, vertex colour black..(51,51,51). Their textures
// are resident (water.md §8.2), but they only look right with their GS blends (gs_blend.md), so the old
// opaque | transparent split skips them. The rule (textured + every vertex rgb sum < 300) also catches
// ordinary dark batches, such as the airport's floor; the GS-state path keeps every batch.
bool is_water_layer(const StageStrip& strip) {
    if (!strip.textured || strip.verts.empty())
        return false;
    for (const StageVertex& v : strip.verts)
        if (v.rgba[0] + v.rgba[1] + v.rgba[2] >= 300)
            return false;
    return true;
}

// stage_vertex_pipeline.md §2.2/§2.3 for one light: diffuse + colour mode, then fog toward fogcol
// (background batches skip it). Mirrors fightshot's shade_vertex; the grey128 selection and texture
// MODULATE happen per-vertex in build_stage_scene before this runs.
// fog_out != null: return the GS fog factor (255 = none) instead of mixing it into the colour, so the
// GPU applies it after the texture MODULATE as the GS does.
void shade(const StageStrip& strip, const SceneLights& lights, const float n_world[3], float w_view,
           u8 rgba[4], u8* fog_out = nullptr) {
    float c[3];
    for (int j = 0; j < 3; j++)
        c[j] = rgba[j];
    if (strip.lit) {
        float d = lights.dir[0] * n_world[0] + lights.dir[1] * n_world[1] + lights.dir[2] * n_world[2];
        if (d < 0)
            d = 0;
        float out[3];
        if (strip.colmode == 2) // ambient + diff·colour
            for (int j = 0; j < 3; j++)
                out[j] = lights.ambient[j] + lights.colour[j] * d * c[j];
        else // colour += ambient
            for (int j = 0; j < 3; j++)
                out[j] = c[j] + lights.ambient[j];
        for (int j = 0; j < 3; j++)
            c[j] = std::min(out[j], 255.0f);
    }
    if (fog_out)
        *fog_out = 255;
    if (!strip.background && (strip.prim & 0x20)) { // PRIM.FGE: the GS applies F only when set
        float f = lights.fog_base + lights.fog_slope * w_view;
        f = std::min(std::max(f, 0.0f), 255.0f);
        if (fog_out)
            *fog_out = u8(f);
        else
        for (int j = 0; j < 3; j++)
            c[j] = c[j] * (f / 255.0f) + lights.fogcol[j] * (1.0f - f / 255.0f);
    }
    for (int j = 0; j < 3; j++)
        rgba[j] = u8(std::min(std::max(c[j], 0.0f), 255.0f));
}


// The near plane the stage triangles are clipped against (view units).
constexpr float kClipNear = 1.0f;

// A vertex before projection: view position, world normal, texel UV and the vertex colour (0..255 / GS
// alpha), all interpolated linearly by the clipper.
struct ClipVert {
    float v[3], n[3], uv[2], c[4];
};

// Sutherland-Hodgman against view z >= near: a triangle in, 0..4 vertices out (a convex polygon).
int clip_near(const ClipVert in[3], float near, ClipVert out[4]) {
    int n = 0;
    for (int i = 0; i < 3; i++) {
        const ClipVert& a = in[i];
        const ClipVert& b = in[(i + 1) % 3];
        const bool ain = a.v[2] >= near, bin = b.v[2] >= near;
        if (ain)
            out[n++] = a;
        if (ain != bin) {
            const float t = (near - a.v[2]) / (b.v[2] - a.v[2]);
            ClipVert& m = out[n++];
            for (int q = 0; q < 3; q++) {
                m.v[q] = a.v[q] + (b.v[q] - a.v[q]) * t;
                m.n[q] = a.n[q] + (b.n[q] - a.n[q]) * t;
            }
            for (int q = 0; q < 2; q++)
                m.uv[q] = a.uv[q] + (b.uv[q] - a.uv[q]) * t;
            for (int q = 0; q < 4; q++)
                m.c[q] = a.c[q] + (b.c[q] - a.c[q]) * t;
            m.v[2] = near;
        }
    }
    return n;
}

// One clipped vertex: texture, shading and projection (the per-vertex half of build_stage_scene).
FightVertex stage_vertex(const StageStrip& strip, const ClipVert& cv, const SceneCamera& cam,
                         const SceneLights& lights, const GsVram* vram, TexAtlas* atlas) {
    u8 rgba[4];
    for (int q = 0; q < 4; q++)
        rgba[q] = u8(std::min(std::max(cv.c[q] + 0.5f, 0.0f), 255.0f));
    const u8 alpha = rgba[3];
    rgba[3] = 255;
    if (strip.grey128)
        rgba[0] = rgba[1] = rgba[2] = 128; // grey128 batches ignore vertex colour
    FightVertex fv{0, 0, 0, 0, 0, 0, 0};
    // Background batches (sky dome, far backdrop: q0.w != 0) keep the calibrated vertex-colour path:
    // their textures are not found in the record's packet window yet.
    // Background strips (sky, far scenery) sample their textures too, from their own container's slot
    // (stage_geometry.md §1.7). T4R_NO_BG_TEX keeps them vertex-coloured, as before.
    static const bool no_bg_tex = std::getenv("T4R_NO_BG_TEX") != nullptr;
    const bool use_tex = strip.textured && !(no_bg_tex && strip.background);
    const bool per_pixel = atlas && vram && use_tex && atlas->apply(*vram, strip.tex, cv.uv[0], cv.uv[1], fv);
    if (!per_pixel && vram && use_tex) {
        const GsTex& t = strip.tex;
        const u32 texel = vram->sample_uv(t.tbp0, t.tbw, t.psm, t.cbp, t.tw, t.th, t.wms, t.wmt, t.minu,
                                          t.maxu, t.minv, t.maxv, cv.uv[0], cv.uv[1]);
        // A pure-black texel means the upload/CLUT is not in the packet window: keep the vertex colour
        // (same fallback fightshot uses on stale dumps).
        if ((texel & 0x00ffffffu) != 0)
            for (int q = 0; q < 3; q++)
                rgba[q] = u8(float(rgba[q]) * float((texel >> (8 * q)) & 0xff) / 255.0f);
    }
    u8 fog = 255;
    shade(strip, lights, cv.n, cv.v[2], rgba, atlas ? &fog : nullptr);
    scene_project_view(cam, cv.v, fv.x, fv.y, fv.depth);
    // Background batches write Z = 0 (stage_vertex_pipeline.md §2.2), the far end under ZTST GEQUAL: they
    // show only where nothing else is drawn. Our depth grows with distance, so they go to the far end.
    if (strip.background && !std::getenv("T4R_BG_REAL_Z"))
        fv.depth = 0.99999f;
    fv.r = rgba[0];
    fv.g = rgba[1];
    fv.b = rgba[2];
    fv.a = u8(std::min(255, int(alpha) * 255 / 128)); // GS: 0x80 = 1.0
    fv.w = atlas ? cv.v[2] : 1.0f;
    fv.fog = fog;
    return fv;
}

}  // namespace

void stage_bounds(const Stage& stage, float center[3], float& radius) {
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    for (const StageInstance& inst : stage.instances) {
        const float* t = inst.world.data() + 12; // row 3 = translation
        for (int i = 0; i < 3; i++) {
            lo[i] = std::min(lo[i], t[i]);
            hi[i] = std::max(hi[i], t[i]);
        }
    }
    for (int i = 0; i < 3; i++)
        center[i] = 0.5f * (lo[i] + hi[i]);
    radius = 0.5f * std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) +
                              (hi[2] - lo[2]) * (hi[2] - lo[2]));
    if (!(radius > 1.0f))
        radius = 1.0f;
}

void build_stage_scene(const Stage& stage, const SceneCamera& cam, const SceneLights& lights,
                       const GsVram* vram, StageScene& out, TexAtlas* atlas, const std::vector<float>* inst_fade) {
    out.opaque.clear();
    out.transparent.clear();
    out.ordered.clear();
    out.draws.clear();
    out.triangles = 0;
    // T4R_STAGE_LIST=1: one line per batch (debug aid: which GS state draws what).
    static const bool list = std::getenv("T4R_STAGE_LIST") != nullptr;
    float pick[2] = {0, 0};
    const char* pick_env = std::getenv("T4R_STAGE_PICK");
    const bool pick_on = pick_env && std::sscanf(pick_env, "%f,%f", &pick[0], &pick[1]) == 2;
    int inst_i = -1;
    for (const StageInstance& inst : stage.instances) {
        inst_i++;
        if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
            continue;
        const float fade = inst_fade && size_t(inst_i) < inst_fade->size() ? (*inst_fade)[size_t(inst_i)] : 1.0f;
        if (fade <= 0.0f)
            continue;
        const float* W = inst.world.data();
        int strip_i = -1;
        for (const StageStrip& strip : stage.models[inst.model].strips) {
            strip_i++;
            if (list) {
                int lo[4] = {255, 255, 255, 255}, hi[4] = {0, 0, 0, 0};
                for (const StageVertex& v : strip.verts)
                    for (int q = 0; q < 4; q++)
                        lo[q] = std::min(lo[q], int(v.rgba[q])), hi[q] = std::max(hi[q], int(v.rgba[q]));
                std::fprintf(stderr,
                             "batch inst %d strip %d: mscal 0x%X verts %zu tex %d tbp 0x%X psm 0x%X bg %d grey %d "
                             "tcc %u tfx %u cpsm %u csm %u csa %u prim 0x%X alpha 0x%llX test 0x%llX rgba %d..%d %d..%d %d..%d a %d..%d water %d\n",
                             inst_i, strip_i, strip.mscal, strip.verts.size(), int(strip.textured), strip.tex.tbp0,
                             strip.tex.psm, int(strip.background), int(strip.grey128), strip.tex.tcc, strip.tex.tfx, strip.tex.cpsm, strip.tex.csm, strip.tex.csa, strip.prim,
                             (unsigned long long)strip.alpha1, (unsigned long long)strip.test1, lo[0], hi[0],
                             lo[1], hi[1], lo[2], hi[2], lo[3], hi[3], int(is_water_layer(strip)));
            }
            if (const char* sk = std::getenv("T4R_STAGE_SKIP")) { // diagnostic: T4R_STAGE_SKIP="inst:strip,..." leaves those batches out
                char key[32];
                std::snprintf(key, sizeof key, ",%d:%d,", inst_i, strip_i);
                if (std::strstr((std::string(",") + sk + ",").c_str(), key))
                    continue;
            }
            const bool water = is_water_layer(strip);
            const size_t run_start = out.ordered.size();
            for (size_t k = 0; k + 2 < strip.verts.size(); k++) { // sliding strip, as fightshot
                // View space first, so a triangle that crosses the near plane is clipped (the game
                // clips its big floor polygons on the EE, water.md §3) instead of being dropped.
                ClipVert poly[4], tri[3];
                for (int j = 0; j < 3; j++) {
                    const StageVertex& sv = strip.verts[k + size_t(j)];
                    float wp[3];
                    stage_xform(W, sv.pos.data(), wp);
                    ClipVert& cv = tri[j];
                    scene_view(cam, wp, cv.v);
                    const float* n = sv.nrm.data();
                    cv.n[0] = n[0] * W[0] + n[1] * W[4] + n[2] * W[8];
                    cv.n[1] = n[0] * W[1] + n[1] * W[5] + n[2] * W[9];
                    cv.n[2] = n[0] * W[2] + n[1] * W[6] + n[2] * W[10];
                    cv.uv[0] = sv.uv[0], cv.uv[1] = sv.uv[1];
                    for (int q = 0; q < 4; q++)
                        cv.c[q] = float(sv.rgba[q]);
                    cv.c[3] *= fade;
                }
                const int np = clip_near(tri, kClipNear, poly);
                if (np < 3)
                    continue;
                FightVertex fvs[4];
                for (int j = 0; j < np; j++)
                    fvs[j] = stage_vertex(strip, poly[j], cam, lights, vram, atlas);
                if (pick_on) { // T4R_STAGE_PICK=x,y (screen pixels): which batches cover that pixel
                    const float px = 2.0f * pick[0] / float(cam.w) - 1.0f, py = 1.0f - 2.0f * pick[1] / float(cam.h);
                    for (int t = 0; t + 2 < np; t++) {
                        const FightVertex &a = fvs[0], &b = fvs[t + 1], &c = fvs[t + 2];
                        auto e = [&](const FightVertex& p0, const FightVertex& p1) {
                            return (p1.x - p0.x) * (py - p0.y) - (p1.y - p0.y) * (px - p0.x);
                        };
                        const float e0 = e(a, b), e1 = e(b, c), e2 = e(c, a);
                        if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0))
                            std::fprintf(stderr,
                                         "pick inst %d strip %d: depth %.4f rgba %d %d %d %d tex %d tbp 0x%X psm 0x%X "
                                         "bg %d lit %d col %d alpha 0x%llX test 0x%llX mscal 0x%X cbp 0x%X tw %u th %u uv %.3f %.3f\n",
                                         inst_i, strip_i, a.depth, a.r, a.g, a.b, a.a, int(strip.textured),
                                         strip.tex.tbp0, strip.tex.psm, int(strip.background), int(strip.lit),
                                         strip.colmode, (unsigned long long)strip.alpha1,
                                         (unsigned long long)strip.test1, strip.mscal, strip.tex.cbp, strip.tex.tw, strip.tex.th, a.u, a.v);
                    }
                }
                const bool clear = std::any_of(fvs, fvs + np, [](const FightVertex& v) { return v.a < 255; });
                std::vector<FightVertex>* dst = clear ? &out.transparent : &out.opaque;
                for (int t = 0; t + 2 < np; t++) { // a fan: (0, t+1, t+2)
                    for (const FightVertex* v : {&fvs[0], &fvs[t + 1], &fvs[t + 2]}) {
                        out.ordered.push_back(*v);
                        if (!water)
                            dst->push_back(*v);
                    }
                    out.triangles++;
                }
            }
            const size_t n = out.ordered.size() - run_start;
            if (n == 0)
                continue;
            const bool abe = (strip.prim & 0x40) != 0;
            if (!out.draws.empty() && out.draws.back().alpha == strip.alpha1 && out.draws.back().test == strip.test1 &&
                out.draws.back().abe == abe &&
                out.draws.back().first + out.draws.back().count == run_start)
                out.draws.back().count += n;
            else
                out.draws.push_back(GsDraw{run_start, n, strip.alpha1, strip.test1, false, abe});
        }
    }
}

}  // namespace t4r
