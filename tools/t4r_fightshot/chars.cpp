// Skinned fighters for the fight-shot renderer. See chars.h and docs/specs/character_render.md.

#include "chars.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "disc/chrmesh.h"
#include "disc/data_bin.h"
#include "disc/disc.h"
#include "disc/gs_vram.h"
#include "disc/skeleton.h"

namespace t4r {

namespace {

constexpr u32 kFighters = 0x2a9420; // u32 P0, P1 (round_flow.md §1)
constexpr u32 kCamSlots = 0x1cc96b0; // camera slot table, stride 0x150 (camera.md §1)

bool in_ram(ByteSpan ram, u32 addr, size_t n) { return addr != 0 && size_t(addr) + n <= ram.size(); }

void load_mat(ByteSpan ram, u32 addr, float* m) {
    for (int k = 0; k < 16; k++)
        m[k] = rdf(ram, addr + 4 * k);
}

// The CHRTK4 container of a decoded record: the block that starts with the magic, else the record.
ByteSpan find_container(const Disc& disc, int rec, const Bytes& data) {
    if (auto blocks = block_dir_parse(data, disc.index()[rec].size); !blocks.empty())
        for (const BlockDirEntry& b : blocks) {
            if (size_t(b.offset) + b.size > data.size())
                continue;
            ByteSpan cand = ByteSpan(data).subspan(b.offset, b.size);
            if (cand.size() > 8 && std::memcmp(cand.data(), "CHRTK4 ", 8) == 0)
                return cand;
        }
    if (data.size() > 8 && std::memcmp(data.data(), "CHRTK4 ", 8) == 0)
        return ByteSpan(data);
    return {};
}

} // namespace

bool chars_camera(ByteSpan ram, int slot, CharCamera& cam) {
    u32 base = kCamSlots + u32(slot) * 0x150;
    if (!in_ram(ram, base, 0xf0))
        return false;
    load_mat(ram, base, cam.m);
    cam.fx = rdf(ram, base + 0x40);
    cam.fy = rdf(ram, base + 0x54);
    return true;
}

bool chars_rig(ByteSpan ram, int player, CharRig& r, int model_slot) {
    if (!in_ram(ram, kFighters, 8))
        return false;
    r.fighter = rd32(ram, kFighters + 4 * u32(player));
    if (!in_ram(ram, r.fighter, 0x1000))
        return false;
    r.char_id = s16(rd16(ram, r.fighter + 0x42));
    r.rig = rd32(ram, r.fighter + 0xf08);
    if (!in_ram(ram, r.rig, 0x300))
        return false;
    r.count = rd32(ram, r.rig + 0x178);
    r.bones = rd32(ram, r.rig + 0x18c);
    r.bind = rd32(ram, r.rig + 0x194);
    r.container = rd32(ram, r.rig + (model_slot ? 0x2b0 : 0x200));
    return r.count > 0 && r.count < 512 && in_ram(ram, r.bones, size_t(r.count) * 0x90) &&
           in_ram(ram, r.bind, size_t(r.count) * 0x40) && in_ram(ram, r.container, 0x100);
}

std::vector<int> chars_find_records(const Disc& disc, ByteSpan ram, u32 container, int first, int last,
                                    std::vector<float>* score) {
    std::vector<int> hits;
    if (!in_ram(ram, container, 0x100))
        return hits;
    u32 nbones = rd32(ram, container + 0x64) + rd32(ram, container + 0x68);
    size_t cmp_hi = 0xe0 + size_t(nbones) * 32; // header + skeleton table must be readable
    if (!in_ram(ram, container, cmp_hi))
        return hits;
    ByteSpan want = ram.subspan(container, cmp_hi);
    int n = disc.index().count();
    if (last < 0 || last >= n)
        last = n - 1;
    for (int rec = first; rec <= last; rec++) {
        if (disc.index()[rec].empty())
            continue;
        Bytes data = disc.read_record_decoded(rec);
        ByteSpan c = find_container(disc, rec, data);
        if (c.size() < cmp_hi)
            continue;
        // Header counts (+0x64 bones, +0x68 extra bones, +0x74..+0x7C strip/triangle totals) must agree; the
        // loader rewrites parts of the RAM copy, so the skeleton table is compared with a tolerance.
        static const u32 kFields[] = {0x64, 0x68, 0x74, 0x78, 0x7c};
        bool same = true;
        for (u32 f : kFields)
            same = same && rd32(c, f) == rd32(want, f);
        if (!same)
            continue;
        // Score: the fraction of identical 32-bit words over the whole container (the loader patches only
        // tag/index words; costume variants share the skeleton but not the mesh).
        size_t len = std::min(c.size(), ram.size() - container) & ~size_t(3), same_words = 0;
        for (size_t o = 0; o < len; o += 4)
            same_words += std::memcmp(c.data() + o, ram.data() + container + o, 4) == 0;
        if (score)
            score->push_back(len ? float(same_words) / float(len / 4) : 0.f);
        hits.push_back(rec);
    }
    return hits;
}

bool chars_skin(const Disc& disc, int rec, ByteSpan ram, const CharRig& rig, std::vector<CharTri>& out,
                CharSkinStats* stats, std::string* err, CharPose pose, const CharCamera* cam) {
    auto fail = [&](const char* m) {
        if (err)
            *err = m;
        return false;
    };
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty())
        return fail("record out of range");
    Bytes data = disc.read_record_decoded(rec);
    ByteSpan container = find_container(disc, rec, data);
    if (container.empty())
        return fail("no CHRTK4 container in the record");

    std::vector<ChrTriangle> tris;
    CharSkinStats st;
    st.batches = chrmesh_parse(container, tris, &st.bad_index);
    if (!st.batches)
        return fail("no CHRTK4 batches");

    // Skinning matrices S_k = inverse(B_k) · W_k (row-vector), from RAM.
    std::vector<float> skin(size_t(rig.count) * 16);
    for (u32 k = 0; k < rig.count; k++) {
        float b[16], bi[16], w[16];
        load_mat(ram, rig.bind + 0x40 * k, b);
        load_mat(ram, rig.bones + 0x90 * k + 0x40, w);
        mat4_inv_rigid(b, bi);
        mat4_mul(bi, w, skin.data() + 16 * k);
    }
    if (pose == CharPose::Drawn) {
        if (!cam)
            return fail("the drawn pose needs the camera");
        // Packet copies of palette entries: per bone, the most frequent inline matrix in 0x100000..0x1FFFFF.
        u32 pal = rd32(ram, rig.rig + 0x190);
        std::vector<std::vector<u32>> copies(rig.count);
        size_t hi = std::min<size_t>(ram.size(), 0x200000) - 0x50;
        for (size_t a = 0x100000; a < hi; a += 16) {
            u32 w0 = rd32(ram, a), w1 = rd32(ram, a + 4), w3 = rd32(ram, a + 12);
            if (w0 == 0x10000004u && w1 >= pal && w1 < pal + 64 * rig.count && (w1 - pal) % 64 == 0 &&
                (w3 >> 24) == 0x6c)
                copies[(w1 - pal) / 64].push_back(u32(a + 16));
        }
        float vinv[16];
        mat4_inv_rigid(cam->m, vinv);
        for (u32 k = 0; k < rig.count; k++) {
            if (copies[k].empty())
                continue;
            u32 best = copies[k][0];
            size_t best_n = 0;
            for (u32 a : copies[k]) {
                size_t n = 0;
                for (u32 b : copies[k])
                    n += std::memcmp(ram.data() + a, ram.data() + b, 64) == 0;
                if (n > best_n)
                    best_n = n, best = a;
            }
            float p[16];
            load_mat(ram, best, p);
            mat4_mul(p, vinv, skin.data() + 16 * k);
            st.drawn_bones++;
        }
    }
    // Cross-check the RAM bind pose against the container's own skeleton (skeleton.md §2).
    ChrSkeleton sk;
    if (sk.parse(container) && sk.count() == rig.count) {
        std::vector<float> bw;
        skeleton_bind_world(sk, bw);
        for (u32 k = 0; k < rig.count; k++)
            for (int e = 0; e < 16; e++)
                st.bind_err = std::max(st.bind_err, std::fabs(bw[16 * k + e] - rdf(ram, rig.bind + 0x40 * k + 4 * e)));
    }

    GsVram vram;
    gsvram_load_packets(vram, ByteSpan(data), 0, size_t(container.data() - data.data()));

    for (const ChrTriangle& t : tris) {
        CharTri o;
        bool ok = true;
        for (int j = 0; j < 3 && ok; j++) {
            std::array<float, 3> p{0, 0, 0}, nn{0, 0, 0};
            for (int k = 0; k < 4; k++) {
                float wk = t.w[j][k];
                if (!(wk > 0.f))
                    continue;
                u32 b = t.bone[j][k];
                if (b >= rig.count) {
                    ok = false;
                    break;
                }
                const float* m = skin.data() + 16 * size_t(b);
                const float* v = t.pos[j].data();
                const float* n = t.nrm[j].data();
                for (int c = 0; c < 3; c++) {
                    p[c] += wk * (v[0] * m[c] + v[1] * m[4 + c] + v[2] * m[8 + c] + m[12 + c]);
                    nn[c] += wk * (n[0] * m[c] + n[1] * m[4 + c] + n[2] * m[8 + c]);
                }
            }
            o.p[j] = p;
            o.n[j] = nn;
            o.rgba[j] = vram.sample_uv(t.tex.tbp0, t.tex.tbw, t.tex.psm, t.tex.cbp, t.tex.tw, t.tex.th, t.tex.wms,
                                       t.tex.wmt, t.tex.minu, t.tex.maxu, t.tex.minv, t.tex.maxv, t.uv[j][0],
                                       t.uv[j][1]);
        }
        if (!ok) {
            st.bad_bone++;
            continue;
        }
        out.push_back(o);
        st.triangles++;
    }
    if (stats)
        *stats = st;
    return true;
}

void chars_raster(const CharCamera& cam, const std::vector<CharTri>& tris, int w, int h, std::vector<u32>& rgba,
                  std::vector<float>& depth, u32 flat, bool shade, std::vector<u8>* mask, u8 mask_value) {
    rgba.resize(size_t(w) * h, 0xff000000u);
    depth.resize(size_t(w) * h, 1e30f);
    if (mask)
        mask->resize(size_t(w) * h, 0);
    const float* m = cam.m;
    for (const CharTri& t : tris) {
        float sx[3], sy[3], vz[3], lit[3];
        bool ok = true;
        for (int j = 0; j < 3; j++) {
            const float* p = t.p[j].data();
            float x = p[0] * m[0] + p[1] * m[4] + p[2] * m[8] + m[12];
            float y = p[0] * m[1] + p[1] * m[5] + p[2] * m[9] + m[13];
            float z = p[0] * m[2] + p[1] * m[6] + p[2] * m[10] + m[14];
            if (!(z > 1.f)) {
                ok = false;
                break;
            }
            sx[j] = cam.cx + cam.fx * x / z;
            sy[j] = cam.cy + cam.fy * y / z;
            vz[j] = z;
            // Head light: |n_view.z| with the normal rotated into view space.
            const float* n = t.n[j].data();
            float nz = n[0] * m[2] + n[1] * m[6] + n[2] * m[10];
            float nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            lit[j] = shade ? 0.35f + 0.65f * (nl > 0 ? std::fabs(nz) / nl : 1.f) : 1.f;
        }
        if (!ok)
            continue;
        float area = (sx[1] - sx[0]) * (sy[2] - sy[0]) - (sx[2] - sx[0]) * (sy[1] - sy[0]);
        if (std::fabs(area) < 1e-6f)
            continue;
        int x0 = std::max(0, int(std::floor(std::min({sx[0], sx[1], sx[2]}))));
        int x1 = std::min(w - 1, int(std::ceil(std::max({sx[0], sx[1], sx[2]}))));
        int y0 = std::max(0, int(std::floor(std::min({sy[0], sy[1], sy[2]}))));
        int y1 = std::min(h - 1, int(std::ceil(std::max({sy[0], sy[1], sy[2]}))));
        if (x0 > x1 || y0 > y1)
            continue;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                float px = x + 0.5f, py = y + 0.5f;
                float b0 = ((sx[1] - px) * (sy[2] - py) - (sx[2] - px) * (sy[1] - py)) / area;
                float b1 = ((sx[2] - px) * (sy[0] - py) - (sx[0] - px) * (sy[2] - py)) / area;
                float b2 = 1.f - b0 - b1;
                if (b0 < 0 || b1 < 0 || b2 < 0)
                    continue;
                // Perspective-correct depth: interpolate 1/z.
                float iz = b0 / vz[0] + b1 / vz[1] + b2 / vz[2];
                float z = 1.f / iz;
                size_t i = size_t(y) * w + x;
                if (z >= depth[i])
                    continue;
                depth[i] = z;
                float l = b0 * lit[0] + b1 * lit[1] + b2 * lit[2];
                u32 c[3] = {flat ? flat : t.rgba[0], flat ? flat : t.rgba[1], flat ? flat : t.rgba[2]};
                u32 px_out = 0xff000000u;
                for (int ch = 0; ch < 3; ch++) {
                    float v = b0 * float((c[0] >> (8 * ch)) & 0xff) + b1 * float((c[1] >> (8 * ch)) & 0xff) +
                              b2 * float((c[2] >> (8 * ch)) & 0xff);
                    px_out |= u32(std::clamp(v * l, 0.f, 255.f)) << (8 * ch);
                }
                rgba[i] = px_out;
                if (mask)
                    (*mask)[i] = mask_value;
            }
    }
}

} // namespace t4r
