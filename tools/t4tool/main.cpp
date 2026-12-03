// t4tool: the disc developer tool (plan J1). Reads the user's own image; extracts only where asked.
//   t4tool info <iso>
//   t4tool ls <iso> [--all]
//   t4tool blocks <iso> <record>
//   t4tool tex <iso> <record> [image] [-o outdir]
//   t4tool model <iso> <record> [-o outdir]   (CHRTK4 character or MAPTK4 stage → glTF)
//   t4tool extract <iso> <record> [--raw] [-o outdir]   (default outdir: build/extract)

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "app/png.h"
#include "disc/chrtk4.h"
#include "disc/disc.h"
#include "disc/lz.h"
#include "disc/maptk4.h"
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

// GIF texture packet container (docs/formats/texture_packets.md): each PSMT4/PSMT8 half is followed// by its own CT32 CLUT half. Decode image [section] of the container to PNG; a section beyond the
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

// MAPTK4 stage → glTF (docs/formats/stage_geometry.md). Each batch is one triangle strip, expanded
// to consecutive triples; positions are model-local and transformed by the instance world matrix.
// Colour and UV ride along (per-vertex RGBA8 and (s,t)).
int cmd_stage(ByteSpan container, int rec, const std::string& outdir, int idx) {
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
                    for (u8 x : v.rgba)
                        col.push_back(x / 255.f);
                    uv.insert(uv.end(), {v.uv[0], v.uv[1]});
                }
        }
    }
    std::string payload(reinterpret_cast<const char*>(pos.data()), pos.size() * 4);
    payload.append(reinterpret_cast<const char*>(col.data()), col.size() * 4);
    payload.append(reinterpret_cast<const char*>(uv.data()), uv.size() * 4);
    payload.append((3 - payload.size() % 3) % 3, '\0');
    std::string out = outdir + "/rec" + std::to_string(rec) + (idx ? "_" + std::to_string(idx) : "") + ".gltf";
    std::FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    size_t pb = pos.size() * 4, cb = col.size() * 4, ub = uv.size() * 4;
    std::fprintf(f,
                 "{\"asset\":{\"generator\":\"t4tool model (T4R)\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
                 "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,"
                 "\"COLOR_0\":1,\"TEXCOORD_0\":2}}]}],"
                 "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,%s\",\"byteLength\":%zu}],"
                 "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu},"
                 "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu},"
                 "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}],"
                 "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\","
                 "\"min\":[%g,%g,%g],\"max\":[%g,%g,%g]},"
                 "{\"bufferView\":1,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC4\"},"
                 "{\"bufferView\":2,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC2\"}]}",
                 bytes_to_b64(payload.data(), payload.size()).c_str(), payload.size(), pb, pb, cb, pb + cb, ub,
                 pos.size() / 3, pmin[0], pmin[1], pmin[2], pmax[0], pmax[1], pmax[2], col.size() / 4,
                 uv.size() / 2);
    std::fclose(f);
    std::printf("rec %d: %s — %zu models, %zu instances, %zu triangles\n", rec, out.c_str(), st.models.size(),
                st.instances.size(), ntri);
    return 0;
}

// CHRTK4 batches → glTF preview (docs/formats/chrtk4.md). Each 0x2c vertex entry is one triangle:
// three xyz triples + two attribute floats. We emit the three triples as an indexed-free TRIANGLES
// list (every three consecutive vertices = one triangle). Display-list UV records are counted but
// not emitted: they index the vertex *entry*, not the triangle corner, so they are not a per-vertex
// attribute (emitting them as TEXCOORD_0 would break the POSITION/TEXCOORD count rule).
int cmd_model(const Disc& disc, int rec, const std::string& outdir) {
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty()) {
        std::fprintf(stderr, "record %d is empty or out of range\n", rec);
        return 1;
    }
    Bytes data = disc.read_record_decoded(rec);
    // Stage records carry one or more MAPTK4 containers (docs/formats/stage.md); character records
    // carry CHRTK4. Export every MAPTK4 found (records 1002/1006/… hold 2–3).
    {
        int n = 0;
        for (size_t p = 0; p + 8 <= data.size(); p++)
            if (std::memcmp(data.data() + p, "MAPTK4 \x00", 8) == 0)
                cmd_stage(ByteSpan(data).subspan(p), rec, outdir, n++);
        if (n)
            return 0;
    }
    ByteSpan container = data;
    int blk = -1;
    if (auto blocks = block_dir_parse(data, disc.index()[rec].size); !blocks.empty()) {
        for (size_t b = 0; b < blocks.size(); b++) {
            ByteSpan cand(data);
            cand = cand.subspan(blocks[b].offset, blocks[b].size);
            if (cand.size() > 8 && std::memcmp(cand.data(), "CHRTK4 ", 8) == 0) {
                container = cand;
                blk = int(b);
                break;
            }
        }
    }
    Chrtk4 chrtk;
    if (!chrtk.parse(container)) {
        std::printf("rec %d: no CHRTK4 container found\n", rec);
        return 1;
    }
    std::string out = outdir + "/rec" + std::to_string(rec) + (blk >= 0 ? "_b" + std::to_string(blk) : "") + ".gltf";
    std::FILE* f = std::fopen(out.c_str(), "wb");
    if (!f) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    // Positions: the three xyz triples of every entry (a triangle list). UV records are counted only.
    std::vector<float> pos;
    float pmin[3] = {1e30f, 1e30f, 1e30f}, pmax[3] = {-1e30f, -1e30f, -1e30f};
    auto sane = [](float x) { return std::isfinite(x) && std::fabs(x) < 5000.f; };
    size_t ntri = 0, nrec = 0;
    for (const Chrtk4Batch& b : chrtk.batches()) {
        for (u32 i = 0; i < b.count; i++)
            for (int t = 0; t < 3; t++)
                for (int c = 0; c < 3; c++) {
                    float x = rdf(container, b.target + 0x24 + i * 0x2c + t * 12 + c * 4);
                    if (!sane(x))
                        x = 0;
                    if (x < pmin[c]) pmin[c] = x;
                    if (x > pmax[c]) pmax[c] = x;
                    pos.push_back(x);
                }
        // Display-list records {f32 u, f32 v, u32 idx, u32 2} after the bone array (counted only).
        for (u32 p = b.target + 0x24 + b.count * 0x34; p + 16 <= b.next; p += 8) {
            float u = rdf(container, p), v = rdf(container, p + 4);
            u32 idx = rd32(container, p + 8), k = rd32(container, p + 12);
            if (k == 2 && idx < b.count && u >= 0.f && u <= 1.f && v >= 0.f && v <= 1.f)
                nrec++;
        }
        ntri += b.count;
    }
    // glTF: VEC3 accessor needs whole vectors (12-byte view, already 4-aligned); the base64 payload
    // also needs a 3-byte tail group.
    while (pos.size() % 3)
        pos.push_back(0);
    // Pad the payload so its length is a multiple of 3 (clean base64, no padding chars).
    std::string payload(reinterpret_cast<const char*>(pos.data()), pos.size() * 4);
    payload.append((3 - payload.size() % 3) % 3, '\0');
    std::string buf_b64 = bytes_to_b64(payload.data(), payload.size());
    std::fprintf(f,
                 "{\"asset\":{\"generator\":\"t4tool model (T4R)\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
                 "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
                 "\"buffers\":[{\"uri\":\"data:application/octet-stream;base64,%s\",\"byteLength\":%zu}],"
                 "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%zu}],"
                 "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":%zu,\"type\":\"VEC3\","
                 "\"min\":[%g,%g,%g],\"max\":[%g,%g,%g]}]}",
                 buf_b64.c_str(), payload.size(), pos.size() * 4, pos.size() / 3, pmin[0], pmin[1], pmin[2],
                 pmax[0], pmax[1], pmax[2]);
    std::fclose(f);
    std::printf("rec %d: %s — %zu batches, %zu triangles, %zu uv records, %zu tex refs\n", rec, out.c_str(),
                chrtk.batches().size(), ntri, nrec, chrtk.tex_indices().size());
    return 0;
}

void usage() {
    std::fprintf(stderr,
                 "usage: t4tool info <iso>\n"
                 "       t4tool ls <iso> [--all]\n"
                 "       t4tool blocks <iso> <record>\n"
                 "       t4tool tex <iso> <record> [image] [-o outdir]\n"
                 "       t4tool model <iso> <record> [-o outdir]  (CHRTK4 character or MAPTK4 stage)\n"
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
    if (!disc.open(iso_path, err)) {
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
    if (cmd == "model") {
        if (argc < 4) {
            usage();
            return 2;
        }
        std::string outdir = "build/extract";
        for (int i = 4; i + 1 < argc; i++)
            if (std::strcmp(argv[i], "-o") == 0)
                outdir = argv[i + 1];
        return cmd_model(disc, std::stoi(argv[3]), outdir);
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
