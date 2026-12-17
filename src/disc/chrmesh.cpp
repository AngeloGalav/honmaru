#include "disc/chrmesh.h"

#include "disc/chrtk4.h"

namespace t4r {

namespace {

// VIF UNPACK formats: bytes per component, components per element.
struct VifFmt {
    u32 bytes, comps;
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

bool is_strip_prim(u32 prim) {
    return prim == 0x1c || prim == 0x5c || prim == 0x0c || prim == 0x4c || prim == 0x1b || prim == 0x5b;
}

// One strip record {f32 s, f32 t, u32 idx, u32 material colour index}.
struct StripRec {
    float s, t;
    u32 idx, col;
};

// Walk one batch region [lo, hi) of VIF1 codes (chrtk4.md §Batch VIF stream). False if the
// stream runs off the region or holds an unknown code (stop here, keep what was parsed).
// blist maps local bone s to a skeleton bone (list[s-1], s >= 1); null keeps s.
bool parse_batch(ByteSpan c, size_t lo, size_t hi, const std::vector<u32>* blist,
                 std::vector<ChrTriangle>& out, size_t* bad_index) {
    std::vector<float> P, N, W; // 3n positions, 4n normals (w = 0), 4n skinning weights
    std::vector<u32> B;         // 4n bone slots (s16 on the disc, mapped through blist)
    ChrTexRef tex;
    bool have_tex = false;
    bool in_strip = false;
    u32 cur_prim = 0;
    size_t nl = 0;
    std::vector<StripRec> pending;
    std::vector<std::array<u8, 4>> mats; // the V4-8 block unpacked at 0x29E
    size_t p = lo;
    while (p + 4 <= hi) {
        u32 w = rd32(c, p);
        u32 cmd = (w >> 24) & 0x7F, num = (w >> 16) & 0xFF, imm = w & 0xFFFF;
        size_t q = p + 4;
        if (cmd >= 0x60) {
            VifFmt f;
            if (!unpack_fmt(cmd & 0xF, f) || q + ((size_t(num ? num : 256) * f.bytes * f.comps + 3) & ~size_t(3)) > hi)
                return false;
            u32 n = num ? num : 256;
            size_t sz = (size_t(n) * f.bytes * f.comps + 3) & ~size_t(3);
            u32 reg = imm & 0x3FF, code = cmd & 0xF;
            if (code == 0xE && reg == 0x29E) { // material colours (V4-8)
                mats.resize(n);
                for (u32 i = 0; i < n; i++)
                    for (u32 k = 0; k < 4; k++)
                        mats[i][k] = c[q + 4 * i + k];
            } else if (code == 0x8 && reg == 0x5E) { // positions
                P.resize(size_t(n) * 3);
                for (size_t i = 0; i < size_t(n) * 3; i++)
                    P[i] = rdf(c, q + (i / 3) * 12 + (i % 3) * 4);
            } else if (reg == 0x5F) { // normals
                N.resize(size_t(n) * 4);
                for (size_t i = 0; i < size_t(n) * 4; i++)
                    N[i] = rdf(c, q + (i / 4) * 16 + (i % 4) * 4);
            } else if (reg == 0x60 && code == 0xC) { // 4 skinning weights per vertex
                W.resize(size_t(n) * 4);
                for (size_t i = 0; i < size_t(n) * 4; i++)
                    W[i] = rdf(c, q + (i / 4) * 16 + (i % 4) * 4);
            } else if (reg == 0x61 && code == 0xD) { // 4 bone slots per vertex: local s → list[s-1]
                B.resize(size_t(n) * 4);
                for (size_t i = 0; i < size_t(n) * 4; i++) {
                    s16 s = s16(rd16(c, q + (i / 4) * 8 + (i % 4) * 2));
                    u32 mapped = u32(s);
                    if (s >= 1 && blist && size_t(s) - 1 < blist->size())
                        mapped = (*blist)[size_t(s) - 1];
                    B[i] = mapped;
                }
            } else if (code == 0xC) {
                if (reg == 0 && n == 5) { // segment GS state header (five 16-byte quadwords)
                    tex = gs_tex_decode(rd64(c, q + 48), rd64(c, q + 32)); // q3 TEX0, q2 CLAMP
                    have_tex = true;
                    in_strip = false;
                    pending.clear();
                } else if (n == 1 && have_tex && is_strip_prim(u32((rd64(c, q) >> 47) & 0x7FF))) {
                    // strip GIFtag (a num==1 V4-32 with a strip PRIM; others fall through to records)
                    u64 tag = rd64(c, q);
                    in_strip = true;
                    cur_prim = u32((tag >> 47) & 0x7FF);
                    nl = size_t(tag & 0x7FFF);
                    pending.clear();
                } else if (in_strip) { // strip records
                    for (u32 i = 0; i < n; i++)
                        pending.push_back({rdf(c, q + i * 16), rdf(c, q + i * 16 + 4), rd32(c, q + i * 16 + 8),
                                           rd32(c, q + i * 16 + 12)});
                    if (pending.size() >= nl) { // one strip = consecutive triples, no index buffer
                        size_t np = P.size() / 3;
                        for (size_t k = 0; k + 2 < pending.size(); k++) {
                            bool bad = false;
                            for (int j = 0; j < 3; j++)
                                bad |= pending[k + j].idx >= np;
                            if (bad) {
                                if (bad_index)
                                    (*bad_index)++;
                                continue;
                            }
                            ChrTriangle t;
                            for (int j = 0; j < 3; j++) {
                                const StripRec& r = pending[k + j];
                                t.pos[j] = {P[r.idx * 3], P[r.idx * 3 + 1], P[r.idx * 3 + 2]};
                                t.nrm[j] = r.idx * 4 + 2 < N.size()
                                               ? std::array<float, 3>{N[r.idx * 4], N[r.idx * 4 + 1], N[r.idx * 4 + 2]}
                                               : std::array<float, 3>{0, 0, 0};
                                t.uv[j] = {r.s, r.t};
                                if (r.col < mats.size())
                                    t.mat[j] = mats[r.col];
                                if (r.idx * 4 + 3 < W.size())
                                    t.w[j] = {W[r.idx * 4], W[r.idx * 4 + 1], W[r.idx * 4 + 2], W[r.idx * 4 + 3]};
                                else
                                    t.w[j] = {1, 0, 0, 0}; // rigid: follows bone 0
                                if (r.idx * 4 + 3 < B.size())
                                    t.bone[j] = {B[r.idx * 4], B[r.idx * 4 + 1], B[r.idx * 4 + 2], B[r.idx * 4 + 3]};
                                else
                                    t.bone[j] = {0, 0, 0, 0};
                            }
                            t.tex = tex;
                            t.prim = cur_prim;
                            out.push_back(t);
                        }
                        in_strip = false;
                        pending.clear();
                    }
                }
            }
            p = q + sz;
        } else if (cmd == 0x50 || cmd == 0x51) { // DIRECT / DIRECTHL
            size_t n = imm ? imm : 65536;
            if (q + n * 16 > hi)
                return false;
            p = q + n * 16;
        } else if (cmd == 0x30 || cmd == 0x31) { // STROW / STCOL
            if (q + 16 > hi)
                return false;
            p = q + 16;
        } else if (cmd == 0x20) { // STMASK
            if (q + 4 > hi)
                return false;
            p = q + 4;
        } else if (cmd == 0x4a) { // MPG
            size_t n = num ? num : 256;
            if (q + n * 8 > hi)
                return false;
            p = q + n * 8;
        } else if (cmd <= 0x07 || cmd == 0x10 || cmd == 0x11 || cmd == 0x13 || cmd == 0x14 || cmd == 0x15 ||
                   cmd == 0x17) {
            p = q; // no payload: NOP STCYCL OFFSET BASE ITOP STMOD MSKPATH3 MARK FLUSHE FLUSH FLUSHA MSCAL MSCALF MSCNT
        } else {
            return false; // unknown code: the reference walk stops the region here
        }
    }
    return true;
}

} // namespace

size_t chrmesh_parse(ByteSpan container, std::vector<ChrTriangle>& out, size_t* bad_index) {
    Chrtk4 chrtk;
    if (!chrtk.parse(container))
        return 0;
    size_t nb = 0;
    for (const Chrtk4Batch& b : chrtk.batches()) {
        const std::vector<u32>* blist =
            b.bone_list >= 0 ? &chrtk.bone_lists()[size_t(b.bone_list)] : nullptr;
        parse_batch(container, b.target, b.next, blist, out, bad_index);
        nb++;
    }
    return nb;
}

} // namespace t4r
