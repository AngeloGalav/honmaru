// t4r_chars: render the two skinned fighters of an EE RAM capture in the fight camera, to a PNG
// (docs/specs/character_render.md; module tools/t4r_fightshot/chars.h).
//
//   t4r_chars <iso> <eeMemory.bin> [-o out.png] [--rec P0REC,P1REC] [--find] [--model 0|1] [--slot N]
//             [--flat] [--drawn] [--mask mask.png]
//
// Without --rec the fighters' disc records are found by matching the RAM CHRTK4 header and skeleton
// against every record (--find prints the matches and exits). The output is a 640×448 frame (the GS
// frame size) with the fighters over black; --mask also writes a silhouette image (P0 red, P1 green).
// --drawn poses the fighters from the DMA packet the GS was drawing (one update older; chars.h CharPose).

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "app/png.h"
#include "chars.h"
#include "disc/disc.h"

using namespace t4r;

namespace {

bool load_file(const char* path, Bytes& out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f)
        return false;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(size_t(sz > 0 ? sz : 0));
    bool ok = sz > 0 && std::fread(out.data(), 1, size_t(sz), f) == size_t(sz);
    std::fclose(f);
    return ok;
}

int usage() {
    std::fprintf(stderr, "usage: t4r_chars <iso> <eeMemory.bin> [-o out.png] [--rec P0,P1] [--find] [--model 0|1]"
                         " [--slot N] [--flat] [--drawn] [--mask mask.png]\n");
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3)
        return usage();
    const char* iso = argv[1];
    const char* ram_path = argv[2];
    std::string out = "build/chars.png", mask_out;
    int rec[2] = {-1, -1}, model = 0, slot = 0;
    bool find_only = false, flat = false, drawn = false;
    for (int i = 3; i < argc; i++) {
        std::string_view a(argv[i]);
        auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : nullptr; };
        if (a == "-o") {
            const char* v = next();
            if (!v)
                return usage();
            out = v;
        } else if (a == "--rec") {
            const char* v = next();
            if (!v || std::sscanf(v, "%d,%d", &rec[0], &rec[1]) != 2)
                return usage();
        } else if (a == "--find")
            find_only = true;
        else if (a == "--model") {
            const char* v = next();
            if (!v)
                return usage();
            model = std::atoi(v);
        } else if (a == "--slot") {
            const char* v = next();
            if (!v)
                return usage();
            slot = std::atoi(v);
        } else if (a == "--flat")
            flat = true;
        else if (a == "--drawn")
            drawn = true;
        else if (a == "--mask") {
            const char* v = next();
            if (!v)
                return usage();
            mask_out = v;
        } else
            return usage();
    }

    Disc disc;
    std::string err;
    if (!disc.open(iso, err)) {
        std::fprintf(stderr, "%s: %s\n", iso, err.c_str());
        return 1;
    }
    Bytes ram;
    if (!load_file(ram_path, ram)) {
        std::fprintf(stderr, "cannot read %s\n", ram_path);
        return 1;
    }
    ByteSpan span(ram);

    CharRig rigs[2];
    for (int p = 0; p < 2; p++) {
        if (!chars_rig(span, p, rigs[p], model)) {
            std::fprintf(stderr, "P%d: no rig in the capture\n", p);
            return 1;
        }
        const CharRig& r = rigs[p];
        std::printf("P%d: fighter %#x char id %d rig %#x bones %u container %#x\n", p, r.fighter, r.char_id, r.rig,
                    r.count, r.container);
        if (rec[p] < 0 || find_only) {
            std::vector<float> score;
            std::vector<int> hits = chars_find_records(disc, span, r.container, 0, -1, &score);
            std::printf("P%d: matching records:", p);
            int best = -1;
            for (size_t k = 0; k < hits.size(); k++) {
                std::printf(" %d (%.1f%% words equal)", hits[k], double(score[k]) * 100);
                if (best < 0 || score[k] > score[size_t(best)])
                    best = int(k);
            }
            std::printf("\n");
            if (rec[p] < 0 && best >= 0)
                rec[p] = hits[size_t(best)];
        }
    }
    if (find_only)
        return 0;

    CharCamera cam;
    if (!chars_camera(span, slot, cam)) {
        std::fprintf(stderr, "no camera slot %d\n", slot);
        return 1;
    }
    std::printf("camera slot %d: fx=%.4f fy=%.4f\n", slot, cam.fx, cam.fy);

    const int w = 640, h = 448;
    std::vector<u32> img;
    std::vector<float> depth;
    std::vector<u8> mask;
    const u32 flat_col[2] = {0xff4060e0u, 0xffe0a040u};
    for (int p = 0; p < 2; p++) {
        if (rec[p] < 0) {
            std::fprintf(stderr, "P%d: no disc record found (use --rec)\n", p);
            return 1;
        }
        std::vector<CharTri> tris;
        CharSkinStats st;
        if (!chars_skin(disc, rec[p], span, rigs[p], tris, &st, &err, drawn ? CharPose::Drawn : CharPose::Ram, &cam)) {
            std::fprintf(stderr, "P%d rec %d: %s\n", p, rec[p], err.c_str());
            return 1;
        }
        std::printf("P%d rec %d: %zu batches, %zu triangles, %zu bad indices, %zu bad bones, bind err %.3g, "
                    "%zu bones from the drawn packet\n",
                    p, rec[p], st.batches, st.triangles, st.bad_index, st.bad_bone, double(st.bind_err), st.drawn_bones);
        chars_raster(cam, tris, w, h, img, depth, flat ? flat_col[p] : 0, true, &mask, u8(p + 1));
    }
    // Per-fighter silhouette bounds.
    for (int p = 0; p < 2; p++) {
        int x0 = w, x1 = -1, y0 = h, y1 = -1;
        size_t n = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                if (mask[size_t(y) * w + x] == p + 1) {
                    n++;
                    x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
                }
        std::printf("P%d silhouette: %zu px, x %d..%d, y %d..%d (640x448 frame)\n", p, n, x0, x1, y0, y1);
    }
    if (!write_png(out, w, h, img.data())) {
        std::fprintf(stderr, "cannot write %s\n", out.c_str());
        return 1;
    }
    std::printf("wrote %s\n", out.c_str());
    if (!mask_out.empty()) {
        std::vector<u32> m(mask.size());
        for (size_t i = 0; i < mask.size(); i++)
            m[i] = mask[i] == 1 ? 0xff0000ffu : mask[i] == 2 ? 0xff00ff00u : 0xff000000u;
        if (!write_png(mask_out, w, h, m.data()))
            return 1;
        std::printf("wrote %s\n", mask_out.c_str());
    }
    return 0;
}
