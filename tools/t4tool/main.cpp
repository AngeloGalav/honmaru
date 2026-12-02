// t4tool: the disc developer tool (plan J1). Reads the user's own image; extracts only where asked.
//   t4tool info <iso>
//   t4tool ls <iso> [--all]
//   t4tool blocks <iso> <record>
//   t4tool tex <iso> <record> [image] [-o outdir]
//   t4tool extract <iso> <record> [--raw] [-o outdir]   (default outdir: build/extract)

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "app/png.h"
#include "disc/disc.h"
#include "disc/lz.h"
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

int cmd_tex(const Disc& disc, int rec, int section, const std::string& outdir) {
    if (rec < 0 || rec >= disc.index().count() || disc.index()[rec].empty()) {
        std::fprintf(stderr, "record %d is empty or out of range\n", rec);
        return 1;
    }
    Bytes data = disc.read_record_decompressed(rec);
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
        std::printf("rec %d: not a TIM2 container\n", rec);
        return 1;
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

void usage() {
    std::fprintf(stderr,
                 "usage: t4tool info <iso>\n"
                 "       t4tool ls <iso> [--all]\n"
                 "       t4tool blocks <iso> <record>\n"
                 "       t4tool tex <iso> <record> [image] [-o outdir]\n"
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
