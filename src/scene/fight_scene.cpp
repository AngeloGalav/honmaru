#include "scene/fight_scene.h"

#include <algorithm>
#include <cmath>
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

bool scene_project(const SceneCamera& cam, const float p[3], float& x, float& y, float& depth,
                   float& view_z) {
    const float* m = cam.view.data();
    float vx = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
    float vy = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
    float vz = p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14];
    if (!(vz > cam.near_clip))
        return false;
    float sx = cam.cx + cam.fx * vx / vz;
    float sy = cam.cy + cam.fy * vy / vz; // view +y is DOWN (row 1), like fightshot's ydown path
    x = 2.0f * sx / float(cam.w) - 1.0f;
    y = 1.0f - 2.0f * sy / float(cam.h); // SDL_GPU NDC y is up
    depth = vz / cam.far_clip;
    view_z = vz;
    return true;
}

namespace {

// The water/foam floor layers (water.md §4): textured, vertex colour black..(51,51,51); their textures
// are re-uploaded every frame, so a disc-driven renderer can only paint a dark mosaic with them. Same
// data rule t4r_fightshot applies (textured + every vertex rgb sum < 300).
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
    if (!strip.background) {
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
                       const GsVram* vram, StageScene& out, TexAtlas* atlas) {
    out.opaque.clear();
    out.transparent.clear();
    out.triangles = 0;
    for (const StageInstance& inst : stage.instances) {
        if (inst.model < 0 || size_t(inst.model) >= stage.models.size())
            continue;
        const float* W = inst.world.data();
        for (const StageStrip& strip : stage.models[inst.model].strips) {
            if (is_water_layer(strip))
                continue;
            for (size_t k = 0; k + 2 < strip.verts.size(); k++) { // sliding strip, as fightshot
                FightVertex tri[3];
                bool ok = true;
                for (int j = 0; j < 3; j++) {
                    const StageVertex& sv = strip.verts[k + size_t(j)];
                    float wp[3];
                    stage_xform(W, sv.pos.data(), wp);
                    float nx, ny, dz, vz;
                    if (!scene_project(cam, wp, nx, ny, dz, vz)) {
                        ok = false;
                        break;
                    }
                    const float* n = sv.nrm.data();
                    float nw[3] = {n[0] * W[0] + n[1] * W[4] + n[2] * W[8],
                                   n[0] * W[1] + n[1] * W[5] + n[2] * W[9],
                                   n[0] * W[2] + n[1] * W[6] + n[2] * W[10]};
                    u8 rgba[4] = {sv.rgba[0], sv.rgba[1], sv.rgba[2], 255};
                    if (strip.grey128)
                        rgba[0] = rgba[1] = rgba[2] = 128; // grey128 batches ignore vertex colour
                    FightVertex fv{0, 0, 0, 0, 0, 0, 0};
                    // Background batches (sky dome, far backdrop: q0.w != 0) sample textures the game
                    // re-uploads every frame (water.md, j5_fight_frame.md); the disc window holds
                    // other data at those DBPs, so they keep the calibrated vertex-colour path.
                    bool per_pixel = atlas && vram && strip.textured && !strip.background &&
                                     atlas->apply(*vram, strip.tex, sv.uv[0], sv.uv[1], fv);
                    if (!per_pixel && vram && strip.textured && !strip.background) {
                        const GsTex& t = strip.tex;
                        u32 texel = vram->sample_uv(t.tbp0, t.tbw, t.psm, t.cbp, t.tw, t.th, t.wms,
                                                   t.wmt, t.minu, t.maxu, t.minv, t.maxv, sv.uv[0],
                                                   sv.uv[1]);
                        // A pure-black texel means the upload/CLUT is not in the packet window: keep
                        // the vertex colour (same fallback fightshot uses on stale dumps).
                        if ((texel & 0x00ffffffu) != 0)
                            for (int q = 0; q < 3; q++)
                                rgba[q] = u8(float(rgba[q]) * float((texel >> (8 * q)) & 0xff) / 255.0f);
                    }
                    u8 fog = 255;
                    shade(strip, lights, nw, vz, rgba, atlas ? &fog : nullptr);
                    fv.x = nx;
                    fv.y = ny;
                    fv.depth = dz;
                    fv.r = rgba[0];
                    fv.g = rgba[1];
                    fv.b = rgba[2];
                    fv.a = u8(std::min(255, int(sv.rgba[3]) * 255 / 128)); // GS: 0x80 = 1.0
                    fv.w = atlas ? vz : 1.0f;
                    fv.fog = fog;
                    tri[j] = fv;
                }
                if (!ok)
                    continue;
                std::vector<FightVertex>* dst = &out.opaque;
                for (const FightVertex& v : tri)
                    if (v.a < 255)
                        dst = &out.transparent;
                dst->insert(dst->end(), tri, tri + 3);
                out.triangles++;
            }
        }
    }
}

}  // namespace t4r
