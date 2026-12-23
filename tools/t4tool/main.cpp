// t4tool: the disc developer tool (plan J1). Reads the user's own image; extracts only where asked.
//   t4tool info <iso>
//   t4tool ls <iso> [--all]
//   t4tool blocks <iso> <record>
//   t4tool tex <iso> <record> [image] [-o outdir]
//   t4tool model <iso> <record> [-o outdir]   (CHRTK4 character or MAPTK4 stage → glTF)
//   t4tool extract <iso> <record> [--raw] [-o outdir]   (default outdir: build/extract)

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "common/png.h"
#include "disc/chrtk4.h"
#include "disc/chrmesh.h"
#include "common/files.h"
#include "disc/disc.h"
#include "disc/lz.h"
#include "disc/gs_vram.h"
#include "disc/maptk4.h"
#include "disc/motion.h"
#include "disc/skeleton.h"
#include "disc/texpkt.h"
#include "disc/tim2.h"
#include "sha256.h"

using namespace t4r;

namespace {

int cmd_info(const Disc& disc) {
    u64 end_sector = 0;
    bool contig = disc.index().contiguous(end_sector);
    std::printf("image: %llu bytes\n", static_cast<unsigned long long>(disc.iso().image_size()));
    std::printf("boot:  %s\n", disc.boot_elf_name().c_str());
    for (const auto& e : disc.iso().entries())
        std::printf("  %-24s lba=%9u size=%11llu%s\n", e.path.c_str(), e.lba,
                    static_cast<unsigned long long>(e.size), e.dir ? " (dir)" : "");
    std::printf("DATA.BIN: lba=%u size=%llu sectors=%llu\n", disc.data_bin().lba,
                static_cast<unsigned long long>(disc.data_bin().size),
                static_cast<unsigned long long>(disc.data_bin().size / Disc::kSector));
    std::printf("index: %d records, %d non-empty, %d raw; contiguous=%s ends at sector %llu\n",
                disc.index().count(), disc.index().nonempty(), disc.index().raw(),
                contig ? "yes" : "no", static_cast<unsigned long long>(end_sector));
    return 0;
}

int cmd_ls(const Disc& disc, bool all) {
    std::printf("%4s %9s %11s %6s %-8s %s\n", "rec", "lba", "size", "id_hi", "type", "note");
    for (int i = 0; i < disc.index().count(); i++) {
        const DataBinRecord& r = disc.index()[i];
        if (r.empty() && !all)
            continue;
        std::printf("%4d %9u %11u %6u %-8s", i, r.lba, r.size, r.id_hi,
                    data_bin_guess_type(disc.read_record_head(i, 1u << 16), r.size));
        if (r.empty())
            std::printf(" (empty)");
        std::printf("\n");
    }
    return 0;
}

int cmd_extract(const Disc& disc, int rec, bool raw, const std::string& outdir) {
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty()) {
        std::fprintf(stderr, "record %d is empty or out of range\n", rec);
        return 1;
    }
    Bytes data = raw ? disc.read_record_raw(rec) : disc.read_record_decoded(rec);
    // The record's checksum covers the decoded bytes, so verify before any LZ decompression.
    u32 sum = raw ? 0 : data_bin_word_sum(data, disc.index()[rec].size);
    size_t lz_start = SIZE_MAX;
    if (!raw && (is_ff_tim2(data) || is_d5_stream(data)))
        lz_start = 0;
    bool lz = lz_start != SIZE_MAX;
    if (lz) {
        Bytes plain;
        namco_lz_decompress(data, lz_start, plain);
        data = std::move(plain);
    }
    std::string out = outdir + "/rec" + std::to_string(rec) + (raw ? ".raw.bin" : lz ? ".lz.bin" : ".bin");
    std::FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    std::printf("rec %d: %s size=%zu sha256=%s\n", rec, out.c_str(), data.size(),
                Sha256::hex(Sha256::hash(data)).c_str());
    if (!raw && !disc.index()[rec].raw()) {
        if (sum == disc.index()[rec].check)
            std::printf("  checksum OK (%08x)\n", sum);
        else {
            std::printf("  checksum MISMATCH: got %08x want %08x\n", sum, disc.index()[rec].check);
            return 1;
        }
    }
    return 0;
}

int cmd_blocks(const Disc& disc, int rec) {
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty()) {
        std::fprintf(stderr, "record %d is empty or out of range\n", rec);
        return 1;
    }
    Bytes head = disc.read_record_head(rec, 4 + 64 * 8);
    auto blocks = block_dir_parse(head, disc.index()[rec].size);
    if (blocks.empty()) {
        std::printf("rec %d: not a block directory\n", rec);
        return 1;
    }
    std::printf("rec %d: %zu blocks\n", rec, blocks.size());
    for (size_t i = 0; i < blocks.size(); i++)
        std::printf("  [%2zu] off=%8u size=%9u\n", i, blocks[i].offset, blocks[i].size);
    return 0;
}

std::string bytes_to_b64(const void* p, size_t n) {
    static const char* tab = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const u8* b = static_cast<const u8*>(p);
    std::string s;
    for (size_t i = 0; i < n; i += 3) {
        u32 w = u32(b[i]) << 16;
        if (i + 1 < n)
            w |= u32(b[i + 1]) << 8;
        if (i + 2 < n)
            w |= u32(b[i + 2]);
        s += tab[w >> 18];
        s += tab[w >> 12 & 63];
        s += i + 1 < n ? tab[w >> 6 & 63] : '=';
        s += i + 2 < n ? tab[w & 63] : '=';
    }
    return s;
}

// GIF texture packet container (docs/formats/texture_packets.md): each PSMT4/PSMT8 half is followed
// by its own CT32 CLUT half. Decode image [section] of the container to PNG; a section beyond the
// last decodable texture prints the inventory instead.
int cmd_tex_packets(ByteSpan c, int rec, int blk, int section, const std::string& outdir) {
    std::vector<Texpkt> pkts = texpkt_scan(c, 0, c.size());
    std::vector<std::pair<size_t, std::vector<u32>>> decodable; // texture index + CLUT
    int skipped = 0;
    for (size_t k = 0; k < pkts.size(); k++) {
        const Texpkt& t = pkts[k];
        if (t.psm != 0x14 && t.psm != 0x13)
            continue;
        size_t want = size_t(t.psm == 0x14 ? 16 : 256);
        std::vector<u32> clut;
        if (k + 1 < pkts.size())
            texpkt_clut(c, pkts[k + 1], clut); // the CLUT half follows the texture half in the walk
        if (clut.size() != want) {
            skipped++; // large PSMT8 atlases keep their CLUT elsewhere (open)
            continue;
        }
        decodable.emplace_back(k, std::move(clut));
    }
    if (section >= int(decodable.size())) {
        std::printf("rec %d: %zu packets, %zu decodable textures (%d skipped, CLUT not adjacent at matching depth)\n",
                    rec, pkts.size(), decodable.size(), skipped);
        return decodable.empty() ? 1 : 2;
    }
    const Texpkt& t = pkts[decodable[size_t(section)].first];
    const std::vector<u32>& clut = decodable[size_t(section)].second;
    Bytes rgba;
    if (!texpkt_decode(c, t, clut.data(), clut.size(), rgba)) {
        std::printf("rec %d: texture %d failed to decode\n", rec, section);
        return 1;
    }
    std::string out = outdir + "/rec" + std::to_string(rec) + (blk >= 0 ? "_b" + std::to_string(blk) : "") +
                      "_t" + std::to_string(section) + ".png";
    if (!write_png(out, int(t.width), int(t.height), reinterpret_cast<const u32*>(rgba.data()))) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    std::printf("rec %d: %s %ux%u psm=%#x (%zu decodable textures, %d skipped)\n", rec, out.c_str(), t.width,
                t.height, t.psm, decodable.size(), skipped);
    return 0;
}

int cmd_tex(const Disc& disc, int rec, int section, const std::string& outdir) {
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty()) {
        std::fprintf(stderr, "record %d is empty or out of range\n", rec);
        return 1;
    }
    Bytes data = disc.read_record_decompressed(rec);
    const int arg = section; // keep the CLI number: for packet containers it indexes textures
    // Block-directory records hold TIM2 containers in their blocks; plain records may be containers.
    ByteSpan container = data;
    int blk = -1;
    if (auto blocks = block_dir_parse(data, disc.index()[rec].size); !blocks.empty()) {
        blk = section < int(blocks.size()) ? section : int(blocks.size()) - 1;
        ByteSpan head(data);
        container = head.subspan(blocks[blk].offset, blocks[blk].size);
        section = 0;
    }
    auto images = tim2_parse(container);
    if (images.empty()) {
        // GIF texture packet container: the block whose +0x04 == 0x20 (docs/formats/texture_packets.md).
        if (container.size() < 8 || rd32(container, 4) != 0x20) {
            ByteSpan whole(data);
            auto blocks = block_dir_parse(data, disc.index()[rec].size);
            for (size_t b = 0; b < blocks.size(); b++) {
                ByteSpan cand = whole.subspan(blocks[b].offset, blocks[b].size);
                if (cand.size() >= 8 && rd32(cand, 4) == 0x20) {
                    container = cand;
                    blk = int(b);
                    section = arg; // the CLI number indexes textures in this container
                    break;
                }
            }
        }
        return cmd_tex_packets(container, rec, blk, section, outdir);
    }
    if (section < 0 || section >= int(images.size())) {
        std::fprintf(stderr, "rec %d has %zu images\n", rec, images.size());
        return 1;
    }
    Bytes rgba;
    if (!tim2_decode(container, images[size_t(section)], rgba)) {
        std::printf("rec %d: image %d failed to decode\n", rec, section);
        return 1;
    }
    const Tim2Image& im = images[size_t(section)];
    std::string out = outdir + "/rec" + std::to_string(rec) + (blk >= 0 ? "_b" + std::to_string(blk) : "") +
                      "_i" + std::to_string(section) + ".png";
    if (!write_png(out, im.width, im.height, reinterpret_cast<const u32*>(rgba.data()))) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    std::printf("rec %d: %s %ux%u psm=%u (%zu images)\n", rec, out.c_str(), im.width, im.height, im.psm,
                images.size());
    return 0;
}

// Every block of a block-directory record that is a one-picture TIM2 container, as PNGs
// (front-end asset records: faces, portraits, plates).
int cmd_pics(const Disc& disc, int rec, const std::string& outdir) {
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty()) {
        std::fprintf(stderr, "record %d is empty or out of range\n", rec);
        return 1;
    }
    Bytes data = disc.read_record_decompressed(rec);
    auto blocks = block_dir_parse(data, disc.index()[rec].size);
    if (blocks.empty()) {
        std::fprintf(stderr, "rec %d is not a block directory\n", rec);
        return 1;
    }
    std::error_code ec;
    std::filesystem::create_directories(outdir, ec);
    ByteSpan whole(data);
    int ok = 0;
    for (size_t b = 0; b < blocks.size(); b++) {
        ByteSpan c = whole.subspan(blocks[b].offset, blocks[b].size);
        auto imgs = tim2_parse(c);
        if (imgs.empty() || imgs[0].width == 0)
            continue;
        Bytes rgba;
        if (!tim2_decode(c, imgs[0], rgba))
            continue;
        char name[160];
        std::snprintf(name, sizeof name, "%s/rec%d_%02zu.png", outdir.c_str(), rec, b);
        if (write_png(name, imgs[0].width, imgs[0].height, reinterpret_cast<const u32*>(rgba.data())))
            std::printf("%s %ux%u\n", name, imgs[0].width, imgs[0].height);
        ok++;
    }
    return ok ? 0 : 1;
}

// Write a glTF triangle list: POSITION, then NORMAL / COLOR_0 / TEXCOORD_0 for whichever vectors
// are non-empty (in that order). pos needs min/max; the base64 payload is padded to whole groups.
int gltf_write(const std::string& out, const std::vector<float>& pos, const std::vector<float>& nrm,
               const std::vector<float>& col, const std::vector<float>& uv, const float pmin[3],
               const float pmax[3]) {
    struct Attr {
        const char* name;
        const std::vector<float>* v;
        const char* type;
        int comps;
    };
    std::vector<Attr> attrs = {{"POSITION", &pos, "VEC3", 3}};
    if (!nrm.empty())
        attrs.push_back({"NORMAL", &nrm, "VEC3", 3});
    if (!col.empty())
        attrs.push_back({"COLOR_0", &col, "VEC4", 4});
    if (!uv.empty())
        attrs.push_back({"TEXCOORD_0", &uv, "VEC2", 2});
    std::string payload;
    for (const Attr& a : attrs)
        payload.append(reinterpret_cast<const char*>(a.v->data()), a.v->size() * 4);
    payload.append((3 - payload.size() % 3) % 3, '\0');
    std::string s = "{\"asset\":{\"generator\":\"t4tool model (T4R)\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
                    "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{";
    for (size_t i = 0; i < attrs.size(); i++) {
        s += "\"";
        s += attrs[i].name;
        s += "\":" + std::to_string(i) + (i + 1 < attrs.size() ? "," : "");
    }
    s += "}}]}],\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,";
    s += bytes_to_b64(payload.data(), payload.size());
    s += "\",\"byteLength\":" + std::to_string(payload.size()) + "}],\"bufferViews\":[";
    size_t off = 0;
    for (size_t i = 0; i < attrs.size(); i++) {
        size_t len = attrs[i].v->size() * 4;
        s += "{\"buffer\":0,\"byteOffset\":" + std::to_string(off) + ",\"byteLength\":" + std::to_string(len) +
             "}" + (i + 1 < attrs.size() ? "," : "");
        off += len;
    }
    s += "],\"accessors\":[";
    for (size_t i = 0; i < attrs.size(); i++) {
        s += "{\"bufferView\":" + std::to_string(i) + ",\"componentType\":5126,\"count\":" +
             std::to_string(attrs[i].v->size() / size_t(attrs[i].comps)) + ",\"type\":\"";
        s += attrs[i].type;
        s += "\"";
        if (i == 0) {
            char mm[128];
            std::snprintf(mm, sizeof mm, ",\"min\":[%g,%g,%g],\"max\":[%g,%g,%g]}", pmin[0], pmin[1], pmin[2],
                          pmax[0], pmax[1], pmax[2]);
            s += mm;
        } else
            s += "}";
        s += i + 1 < attrs.size() ? "," : "";
    }
    s += "]}";
    std::FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    std::fwrite(s.data(), 1, s.size(), f);
    std::fclose(f);
    return 0;
}

// MAPTK4 stage → glTF (docs/formats/stage_geometry.md). Each batch is one triangle strip, expanded
// to consecutive triples; positions are model-local and transformed by the instance world matrix.
// Colour is the per-vertex RGBA8 (0x80 = 1.0) modulated by the batch's texture (§1.5) when vram
// holds the record's packet window; UVs ride along.
int cmd_stage(ByteSpan container, int rec, const std::string& outdir, int idx, const GsVram* vram) {
    Stage st;
    if (!maptk4_parse(container, st)) {
        std::printf("rec %d: MAPTK4 container failed to parse\n", rec);
        return 1;
    }
    std::vector<float> pos, col, uv;
    float pmin[3] = {1e30f, 1e30f, 1e30f}, pmax[3] = {-1e30f, -1e30f, -1e30f};
    size_t ntri = 0;
    for (const StageInstance& inst : st.instances) {
        if (inst.model < 0)
            continue;
        for (const StageStrip& s : st.models[size_t(inst.model)].strips) {
            if (s.verts.size() < 3)
                continue;
            ntri += s.verts.size() - 2;
            for (size_t k = 0; k + 2 < s.verts.size(); k++)
                for (int j = 0; j < 3; j++) {
                    const StageVertex& v = s.verts[k + j];
                    float w[3];
                    stage_xform(inst.world.data(), v.pos.data(), w);
                    for (int c = 0; c < 3; c++) {
                        if (!std::isfinite(w[c]))
                            w[c] = 0;
                        if (w[c] < pmin[c])
                            pmin[c] = w[c];
                        if (w[c] > pmax[c])
                            pmax[c] = w[c];
                        pos.push_back(w[c]);
                    }
                    u32 px = 0xFFFFFFFFu;
                    if (vram && s.textured)
                        px = vram->sample_uv(s.tex.tbp0, s.tex.tbw, s.tex.psm, s.tex.cbp, s.tex.tw, s.tex.th,
                                             s.tex.wms, s.tex.wmt, s.tex.minu, s.tex.maxu, s.tex.minv, s.tex.maxv,
                                             v.uv[0], v.uv[1]);
                    for (int c = 0; c < 3; c++) {
                        u32 tl = (px >> (c * 8)) & 0xFF; // sample() returns R,G,B,A little-endian
                        col.push_back(std::min(255u, tl * v.rgba[c] / 128) / 255.f);
                    }
                    col.push_back(std::min(255u, u32(v.rgba[3]) * 2) / 255.f);
                    uv.insert(uv.end(), {v.uv[0], v.uv[1]});
                }
        }
    }
    std::string out = outdir + "/rec" + std::to_string(rec) + (idx ? "_" + std::to_string(idx) : "") + ".gltf";
    int r = gltf_write(out, pos, {}, col, uv, pmin, pmax);
    if (!r)
        std::printf("rec %d: %s — %zu models, %zu instances, %zu triangles\n", rec, out.c_str(), st.models.size(),
                    st.instances.size(), ntri);
    return r;
}

// CHRTK4 character → glTF (docs/formats/chrtk4.md §Batch VIF stream, §Texture binding). The batch
// VIF streams give bind-pose triangles with per-corner UVs; each segment's TEX0 samples the
// record's block-0 texture window (the packets before the container, uploaded through the GS
// swizzle), so COLOR_0 carries the texture colour sampled at each vertex UV.
int cmd_chr(ByteSpan record, ByteSpan container, int rec, const std::string& outdir, int blk,
            const std::vector<std::pair<int, float>>& bends = {}) {
    std::vector<ChrTriangle> tris;
    size_t bad = 0;
    size_t nb = chrmesh_parse(container, tris, &bad);
    if (!nb) {
        std::printf("rec %d: no CHRTK4 batches found\n", rec);
        return 1;
    }
    if (!bends.empty()) {
        // Pose: skin every vertex with M = inverse(bind)·pose (skeleton.md §2–3).
        ChrSkeleton sk;
        std::vector<float> bind, skin;
        if (!sk.parse(container)) {
            std::fprintf(stderr, "rec %d: no skeleton\n", rec);
            return 1;
        }
        skeleton_bind_world(sk, bind);
        chr_skin_matrices(sk, bind, bends, skin);
        for (auto& t : tris)
            for (int j = 0; j < 3; j++) {
                std::array<float, 3> p2;
                chr_skin_point(skin.data(), t.w[j], t.bone[j], t.pos[j], p2);
                t.pos[j] = p2;
                std::array<float, 3> n2{0, 0, 0};
                for (int k = 0; k < 4 && t.w[j][k] > 0.f; k++) {
                    const float* m = skin.data() + size_t(t.bone[j][k]) * 16;
                    const float* n = t.nrm[j].data();
                    n2[0] += t.w[j][k] * (n[0] * m[0] + n[1] * m[4] + n[2] * m[8]);
                    n2[1] += t.w[j][k] * (n[0] * m[1] + n[1] * m[5] + n[2] * m[9]);
                    n2[2] += t.w[j][k] * (n[0] * m[2] + n[1] * m[6] + n[2] * m[10]);
                }
                t.nrm[j] = n2;
            }
    }
    GsVram vram;
    gsvram_load_packets(vram, record, 0, size_t(container.data() - record.data()));
    std::vector<float> pos, nrm, col, uv;
    float pmin[3] = {1e30f, 1e30f, 1e30f}, pmax[3] = {-1e30f, -1e30f, -1e30f};
    auto sane = [](float x) { return std::isfinite(x) && std::fabs(x) < 5000.f; };
    for (const ChrTriangle& t : tris)
        for (int j = 0; j < 3; j++) {
            for (int c = 0; c < 3; c++) {
                float x = t.pos[j][c];
                if (!sane(x))
                    x = 0;
                if (x < pmin[c])
                    pmin[c] = x;
                if (x > pmax[c])
                    pmax[c] = x;
                pos.push_back(x);
                nrm.push_back(std::isfinite(t.nrm[j][c]) ? t.nrm[j][c] : 0.f);
            }
            u32 px = vram.sample_uv(t.tex.tbp0, t.tex.tbw, t.tex.psm, t.tex.cbp, t.tex.tw, t.tex.th, t.tex.wms,
                                    t.tex.wmt, t.tex.minu, t.tex.maxu, t.tex.minv, t.tex.maxv, t.uv[j][0],
                                    t.uv[j][1]);
            for (int sh = 0; sh < 4; sh++)
                col.push_back(((px >> (sh * 8)) & 0xFF) / 255.f);
            uv.insert(uv.end(), {t.uv[j][0], t.uv[j][1]});
        }
    std::string out = outdir + "/rec" + std::to_string(rec) + (blk >= 0 ? "_b" + std::to_string(blk) : "") + ".gltf";
    int r = gltf_write(out, pos, nrm, col, uv, pmin, pmax);
    if (!r)
        std::printf("rec %d: %s — %zu batches, %zu triangles, %zu bad indices\n", rec, out.c_str(), nb,
                    tris.size(), bad);
    return r;
}

int cmd_model(const Disc& disc, int rec, const std::string& outdir,
              const std::vector<std::pair<int, float>>& bends = {}) {
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty()) {
        std::fprintf(stderr, "record %d is empty or out of range\n", rec);
        return 1;
    }
    Bytes data = disc.read_record_decoded(rec);
    // Stage records carry one or more MAPTK4 containers (docs/formats/stage.md); character records
    // carry CHRTK4. Export every MAPTK4 found (records 1002/1006/… hold 2–3).
    {
        std::vector<size_t> maps;
        for (size_t p = 0; p + 8 <= data.size(); p++)
            if (std::memcmp(data.data() + p, "MAPTK4 \x00", 8) == 0)
                maps.push_back(p);
        if (!maps.empty()) {
            // The stage texture window: the block with +0x04 == 0x20 (texture_packets.md §1).
            GsVram vram;
            const GsVram* pv = nullptr;
            if (auto blocks = block_dir_parse(data, disc.index()[rec].size); !blocks.empty())
                for (const BlockDirEntry& b : blocks) {
                    ByteSpan cand = ByteSpan(data).subspan(b.offset, b.size);
                    if (cand.size() >= 8 && rd32(cand, 4) == 0x20) {
                        gsvram_load_packets(vram, cand, 0, cand.size());
                        pv = &vram;
                        break;
                    }
                }
            for (size_t i = 0; i < maps.size(); i++)
                cmd_stage(ByteSpan(data).subspan(maps[i]), rec, outdir, int(i), pv);
            return 0;
        }
    }
    ByteSpan container = data;
    int blk = -1;
    if (auto blocks = block_dir_parse(data, disc.index()[rec].size); !blocks.empty())
        for (size_t b = 0; b < blocks.size(); b++) {
            ByteSpan cand = ByteSpan(data).subspan(blocks[b].offset, blocks[b].size);
            if (cand.size() > 8 && std::memcmp(cand.data(), "CHRTK4 ", 8) == 0) {
                container = cand;
                blk = int(b);
                break;
            }
        }
    return cmd_chr(ByteSpan(data), container, rec, outdir, blk, bends);
}

// Motion bank listing (docs/formats/skeleton.md §5.2): the bank is block 0 of a 5-block record
// or the whole record (shared bank rec 18). Lists each distinct motion with its payload size —
// the bytes/frame column is what the open codec (§5.5) must consume exactly.
int cmd_motion(const Disc& disc, int rec) {
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty()) {
        std::fprintf(stderr, "record %d is empty or out of range\n", rec);
        return 1;
    }
    Bytes data = disc.read_record_decoded(rec);
    ByteSpan span = data;
    if (auto blocks = block_dir_parse(data, disc.index()[rec].size); !blocks.empty())
        span = ByteSpan(data).subspan(blocks[0].offset, blocks[0].size);
    MotionBank mb;
    if (!mb.parse(span)) {
        std::fprintf(stderr, "rec %d: block 0 is not a motion bank\n", rec);
        return 1;
    }
    std::printf("rec %d: %u entries, %u distinct motions, %s\n", rec, mb.entries(), mb.distinct(),
                mb.is_body_bank() ? "body bank (23 ch: 12=translation, 8=quaternion, bones 0..22)"
                                  : "non-standard channel table");
    std::printf("types:");
    for (int c = 0; c < kMotionChannels; c++)
        std::printf(" %u", mb.channel_type(c));
    std::printf("\nbones:");
    for (int c = 0; c < kMotionChannels; c++)
        std::printf(" %u", mb.channel_bone(c));
    std::printf("\n  offset  frames   s16  payload  B/frame\n");
    std::vector<u32> seen;
    for (u32 e = 0; e < mb.entries(); e++) {
        u32 off = mb.motion_offset(e);
        if (std::find(seen.begin(), seen.end(), off) != seen.end())
            continue;
        seen.push_back(off);
        u32 fr = mb.frame_count(e);
        size_t pay = mb.payload(e).size();
        std::printf("  %6x  %5u  %5d  %7zu  %6.2f\n", off, fr, mb.second_field(e), pay,
                    fr ? double(pay) / fr : 0.0);
    }
    return 0;
}

void usage() {
    std::fprintf(stderr,
                 "usage: t4tool info <iso>\n"
                 "       t4tool ls <iso> [--all]\n"
                 "       t4tool blocks <iso> <record>\n"
                 "       t4tool tex <iso> <record> [image] [-o outdir]\n"
                 "       t4tool model <iso> <record> [-o outdir] [--bend bone:rad[,...]]  (CHRTK4 character or MAPTK4 stage)\n"
                 "       t4tool motion <iso> <record>   (motion bank listing)\n"
                 "       t4tool extract <iso> <record> [--raw] [-o outdir]\n");
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        usage();
        return 2;
    }
    std::string cmd = argv[1], iso_path = argv[2];
    Disc disc;
    std::string err;
    if (!open_disc(disc, iso_path, err)) {
        std::fprintf(stderr, "%s: %s\n", iso_path.c_str(), err.c_str());
        return 1;
    }
    if (cmd == "info")
        return cmd_info(disc);
    if (cmd == "ls")
        return cmd_ls(disc, argc > 3 && std::strcmp(argv[3], "--all") == 0);
    if (cmd == "blocks") {
        if (argc < 4) {
            usage();
            return 2;
        }
        return cmd_blocks(disc, std::stoi(argv[3]));
    }
    if (cmd == "tex") {
        if (argc < 4) {
            usage();
            return 2;
        }
        int section = argc > 4 && std::isdigit(argv[4][0]) ? std::stoi(argv[4]) : 0;
        std::string outdir = "build/extract";
        for (int i = 4; i + 1 < argc; i++)
            if (std::strcmp(argv[i], "-o") == 0)
                outdir = argv[i + 1];
        return cmd_tex(disc, std::stoi(argv[3]), section, outdir);
    }
    if (cmd == "pics") {
        if (argc < 4) {
            usage();
            return 2;
        }
        std::string outdir = "build/extract";
        for (int i = 4; i + 1 < argc; i++)
            if (std::strcmp(argv[i], "-o") == 0)
                outdir = argv[i + 1];
        return cmd_pics(disc, std::stoi(argv[3]), outdir);
    }
    if (cmd == "model") {
        if (argc < 4) {
            usage();
            return 2;
        }
        std::string outdir = "build/extract";
        std::vector<std::pair<int, float>> bends;
        for (int i = 4; i < argc; i++) {
            if (std::strcmp(argv[i], "-o") == 0 && i + 1 < argc)
                outdir = argv[++i];
            else if (std::strcmp(argv[i], "--bend") == 0 && i + 1 < argc) {
                // --bend 7:1.2,14:0.8 — bone:yaw-bend-radians, comma separated
                std::string s = argv[++i];
                for (size_t p = 0; p < s.size();) {
                    size_t c = s.find(',', p);
                    std::string one = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    size_t col = one.find(':');
                    if (col != std::string::npos)
                        bends.push_back({std::stoi(one.substr(0, col)), std::stof(one.substr(col + 1))});
                    if (c == std::string::npos)
                        break;
                    p = c + 1;
                }
            }
        }
        return cmd_model(disc, std::stoi(argv[3]), outdir, bends);
    }
    if (cmd == "motion") {
        if (argc < 4) {
            usage();
            return 2;
        }
        return cmd_motion(disc, std::stoi(argv[3]));
    }
    if (cmd == "extract") {
        if (argc < 4) {
            usage();
            return 2;
        }
        bool raw = false;
        std::string outdir = "build/extract";
        int rec = -1;
        for (int i = 3; i < argc; i++) {
            std::string a = argv[i];
            if (a == "--raw")
                raw = true;
            else if (a == "-o" && i + 1 < argc)
                outdir = argv[++i];
            else
                rec = std::stoi(a);
        }
        if (rec < 0) {
            usage();
            return 2;
        }
        return cmd_extract(disc, rec, raw, outdir);
    }
    usage();
    return 2;
}
