#include "disc/maptk4.h"

#include <cstring>
#include <map>

#include "base/bytes.h"

namespace t4r {

namespace {

// VIF stream walk (docs/formats/stage_geometry.md §1.4). UNPACK codes carry the batch payloads;
// MSCALF/MSCAL end a batch. Sizes follow the game's stream layout (n elements of the code's format).
struct VifFmt {
    u32 bytes; // per component
    u32 comps; // components per element
};

bool unpack_fmt(u32 code, VifFmt& f) {
    switch (code) {
    case 0x0: f = {4, 1}; return true; // S-32
    case 0x1: f = {2, 1}; return true; // S-16
    case 0x2: f = {1, 1}; return true; // S-8
    case 0x4: f = {4, 2}; return true; // V2-32
    case 0x5: f = {2, 2}; return true; // V2-16
    case 0x6: f = {1, 2}; return true; // V2-8
    case 0x8: f = {4, 3}; return true; // V3-32
    case 0x9: f = {2, 3}; return true; // V3-16
    case 0xa: f = {1, 3}; return true; // V3-8
    case 0xc: f = {4, 4}; return true; // V4-32
    case 0xd: f = {2, 4}; return true; // V4-16
    case 0xe: f = {1, 4}; return true; // V4-8
    case 0xf: f = {2, 1}; return true; // V4-5
    default: return false;
    }
}

// Parse one model's VIF stream into strips. Returns false if the stream is inconsistent.
// `abs_tag`: the tag-list offset at +0x14 is an absolute EE address (loader-patched copy) rather
// than model-relative (on-disc container).
bool parse_model(ByteSpan c, size_t m, bool abs_tag, StageModel& out) {
    u32 tag_off = rd32(c, m + 0x14);
    size_t end = abs_tag ? size_t(tag_off) : m + size_t(tag_off);
    if (m + 0x20 > c.size() || end < m || end > c.size())
        return false;
    std::vector<u8> col;
    std::vector<float> vec;
    GsTex cur;
    bool have_tex = false;
    bool s_grey = false, s_lit = false, s_bg = false;
    int s_colmode = 0;
    u64 s_alpha1 = 0, s_test1 = 0;
    u32 s_prim = 0;
    size_t p = m + 0x20;
    while (p + 4 <= end) {
        u32 w = rd32(c, p);
        u32 cmd = (w >> 24) & 0x7F, num = (w >> 16) & 0xFF, imm = w & 0xFFFF;
        size_t q = p + 4;
        p = q; // codes without a payload just advance past the code word
        if (cmd >= 0x60) {
            VifFmt f;
            if (!unpack_fmt(cmd & 0xF, f))
                return false;
            u32 n = num ? num : 256;
            size_t sz = (size_t(n) * f.bytes * f.comps + 3) & ~size_t(3);
            if (q + sz > end)
                return false;
            u32 reg = imm & 0x3FF;
            if ((cmd & 0xF) == 0xC && reg == 0) {
                if (sz >= 56) { // 6-quadword GS state header: q2 CLAMP, q3 TEX0
                    cur = gs_tex_decode(rd64(c, q + 48), rd64(c, q + 32));
                    have_tex = true;
                    // Batch header selectors (stage_vertex_pipeline.md §2.2/§2.3).
                    s_bg = rdf(c, q + 12) != 0.0f;               // q0.w: background (sky dome)
                    s_lit = rdf(c, q + 44) != 0.0f;              // q2.w: lighting on
                    s_grey = rdf(c, q + 52) == 0.0f;             // q3.w == 0: 128 grey, no colour
                    s_colmode = sz >= 96 ? int(rdf(c, q + 92))  // q5.w: colour mode
                                         : 0;
                    s_alpha1 = rd64(c, q + 16);                  // q1: GS ALPHA_1
                    s_test1 = sz >= 72 ? rd64(c, q + 64) : 0;    // q4: GS TEST_1
                    s_prim = sz >= 88 ? u32(rd64(c, q + 80) >> 47) & 0x7FF : 0; // q5: the strip GIFtag's PRIM
                }
            } else if ((cmd & 0xF) == 0xE && reg == 6) {
                col.assign(c.begin() + q, c.begin() + q + sz); // n × RGBA8
            } else if ((cmd & 0xF) == 0x8 && reg == 7) {
                vec.clear();
                for (size_t i = 0; i < sz / 4; i++)
                    vec.push_back(rdf(c, q + i * 4)); // per vertex: (s,t,0), (nx,ny,nz), (x,y,z)
            }
            p = q + sz;
        } else if (cmd == 0x14 || cmd == 0x15) { // MSCAL / MSCALF: batch ends
            size_t nv = vec.size() / 9;
            if (nv > 0 && col.size() >= nv * 4) {
                StageStrip s;
                s.tex = cur;
                s.textured = have_tex;
                s.mscal = imm;
                s.grey128 = s_grey;
                s.lit = s_lit;
                s.colmode = s_colmode;
                s.background = s_bg;
                s.alpha1 = s_alpha1;
                s.test1 = s_test1;
                s.prim = s_prim;
                for (size_t i = 0; i < nv; i++) {
                    StageVertex v;
                    v.uv = {vec[i * 9], vec[i * 9 + 1]};
                    v.nrm = {vec[i * 9 + 3], vec[i * 9 + 4], vec[i * 9 + 5]};
                    v.pos = {vec[i * 9 + 6], vec[i * 9 + 7], vec[i * 9 + 8]};
                    v.rgba = {col[i * 4], col[i * 4 + 1], col[i * 4 + 2], col[i * 4 + 3]};
                    s.verts.push_back(v);
                }
                out.strips.push_back(std::move(s));
            }
            col.clear();
            vec.clear();
            s_grey = s_lit = s_bg = false;
            s_colmode = 0;
        } else if (cmd == 0x50 || cmd == 0x51) { // DIRECT / DIRECTHL
            size_t n = imm ? imm : 65536;
            if (q + n * 16 > end)
                return false;
            p = q + n * 16;
        } else if (cmd == 0x30 || cmd == 0x31) { // STROW / STCOL
            if (q + 16 > end)
                return false;
            p = q + 16;
        } else if (cmd == 0x20) { // STMASK
            if (q + 4 > end)
                return false;
            p = q + 4;
        } else if (cmd == 0x4a) { // MPG
            size_t n = num ? num : 256;
            if (q + n * 8 > end)
                return false;
            p = q + n * 8;
        }
        // other codes (NOP, STCYCL, OFFSET, BASE, ITOP, FLUSH…) carry no payload
    }
    return true;
}

// row-vector composition: apply a, then b.
std::array<float, 16> mul(const float* a, const float* b) {
    std::array<float, 16> r{};
    for (int row = 0; row < 4; row++)
        for (int cc = 0; cc < 4; cc++) {
            float s = 0;
            for (int k = 0; k < 4; k++)
                s += a[row * 4 + k] * b[k * 4 + cc];
            r[row * 4 + cc] = s;
        }
    return r;
}

// base: where the container starts inside the span; abs_tag: model/tag offsets are absolute.
bool parse_impl(ByteSpan c, size_t base, bool abs_tag, Stage& out) {
    if (base + 0x90 > c.size() || std::memcmp(c.data() + base, "MAPTK4 \x00", 8) != 0)
        return false;
    u32 count = rd32(c, base + 0x7c);
    u32 tab_off = rd32(c, base + 0x84); // container-relative (disc) or absolute (EE): an index into c
    if (count == 0 || count > 100000 || size_t(tab_off) + size_t(count) * 4 > c.size())
        return false;
    // Parse the distinct models first (offset → index).
    std::map<u32, int> model_idx;
    for (u32 i = 0; i < count; i++) {
        u32 mo = rd32(c, tab_off + i * 4);
        if (mo == 0 || model_idx.count(mo))
            continue;
        StageModel mdl;
        if (!parse_model(c, mo, abs_tag, mdl))
            return false;
        model_idx[mo] = int(out.models.size());
        out.models.push_back(std::move(mdl));
    }
    // Instances: world = local · world(parent), parent index is always lower (§1.2).
    for (u32 i = 0; i < count; i++) {
        size_t inst = base + 0x90 + size_t(i) * 0xa0;
        if (inst + 0xa0 > c.size())
            return false;
        StageInstance si;
        for (int k = 0; k < 16; k++)
            si.world[k] = rdf(c, inst + 0x10 + k * 4);
        u32 parent = rd32(c, inst + 0x88) >> 16;
        if (parent != 0 && parent != 0xFFFF && parent < i)
            si.world = mul(si.world.data(), out.instances[parent].world.data());
        u32 mo = rd32(c, tab_off + i * 4);
        si.model = mo ? model_idx[mo] : -1;
        out.instances.push_back(std::move(si));
    }
    return true;
}

} // namespace

bool maptk4_is(ByteSpan d) {
    return d.size() > 8 && std::memcmp(d.data(), "MAPTK4 \x00", 8) == 0;
}

bool maptk4_parse(ByteSpan container, Stage& out) {
    if (!maptk4_is(container))
        return false;
    return parse_impl(container, 0, false, out);
}

bool maptk4_parse_ee(ByteSpan ram, u32 container_addr, Stage& out) {
    return parse_impl(ram, container_addr, true, out);
}

void stage_xform(const float* m, const float* p, float* o) {
    for (int cc = 0; cc < 3; cc++)
        o[cc] = p[0] * m[0 + cc] + p[1] * m[4 + cc] + p[2] * m[8 + cc] + m[12 + cc];
}

} // namespace t4r
