// Unit tests for core/disc (plan J1). Disc-dependent tests read the user's image from $T4R_DISC and skip
// without it (docs/REVERSE_ENGINEERING.md rule 4). Run: build/dev/t4r_disc_tests

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "disc/chrmesh.h"
#include "disc/chrtk4.h"
#include "common/files.h"
#include "disc/disc.h"
#include "disc/lz.h"
#include "disc/motion.h"
#include "disc/skeleton.h"
#include "disc/tim2.h"

using namespace t4r;

static int g_fail = 0, g_pass = 0;

#define CHECK(cond)                                                                                              \
    do {                                                                                                         \
        if (cond) {                                                                                              \
            g_pass++;                                                                                            \
        } else {                                                                                                 \
            g_fail++;                                                                                            \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                         \
        }                                                                                                        \
    } while (0)

static void test_flip_synthetic() {
    // The flip is self-inverse and keyed by id_hi (docs/formats/data_bin.md).
    u32 words[3] = {0x11223344, 0xDEADBEEF, 0x00000001};
    u32 orig[3];
    for (int i = 0; i < 3; i++)
        orig[i] = words[i];
    data_bin_flip(words, 3, 7); // flips min(3, 1024) = 3 words
    CHECK(words[0] == (~orig[0] + 7u));
    data_bin_flip(words, 3, 7);
    CHECK(words[0] == orig[0] && words[1] == orig[1] && words[2] == orig[2]);
    u32 raw[1] = {0x55};
    data_bin_flip(raw, 1, DataBinRecord::kRaw);
    CHECK(raw[0] == 0x55); // raw records are never flipped
    CHECK(data_bin_word_sum(ByteSpan{reinterpret_cast<const u8*>(orig), 12}, 12) ==
          (orig[0] + orig[1] + orig[2]));
}

static void test_lz_synthetic() {
    // flag 0x01 = empty; 0x03 = one literal 'A'; 0x02 = one match {dist 1, count 1}; 0 = end.
    Bytes src = {0x01, 0x03, 'A', 0x02, 0x08, 0x01, 0x00}; // token BE: (1<<11)|1 = 0x0801
    Bytes out;
    size_t used = namco_lz_decompress(src, 0, out);
    CHECK(used == src.size());
    CHECK(out == Bytes({'A', 'A'}));
    // flag 0xFF: 7 literals.
    Bytes src2 = {0xFF, 1, 2, 3, 4, 5, 6, 7, 0x00};
    Bytes out2;
    CHECK(namco_lz_decompress(src2, 0, out2) == src2.size());
    CHECK(out2 == Bytes({1, 2, 3, 4, 5, 6, 7}));
    // A match that reaches before the output start reads zeros (the game reads adjacent heap memory).
    Bytes src3 = {0x02, 0x00, 0x00, 0x00}; // token 0: dist 0→2048, count 0→32, no history yet
    Bytes out3;
    namco_lz_decompress(src3, 0, out3);
    CHECK(out3.size() == 32);
    CHECK(out3 == Bytes(32, 0));
}

static void test_blockdir_synthetic() {
    // {count, {off,size}×count}: two blocks at 16 and 48 (sizes 32, 64), file 112 bytes.
    Bytes d(112, 0);
    u32 dir[5] = {2, 16, 32, 48, 64};
    memcpy(d.data(), dir, sizeof(dir));
    auto ents = block_dir_parse(d);
    CHECK(ents.size() == 2);
    CHECK(ents[0].offset == 16 && ents[0].size == 32);
    CHECK(ents[1].offset == 48 && ents[1].size == 64);
    d[0] = 3; // directory (4 + 3*8 bytes) exceeds the truncated buffer
    Bytes small(d.begin(), d.begin() + 20);
    CHECK(block_dir_parse(small).empty());
    d[0] = 2;
    dir[4] = 200; // block past the file
    memcpy(d.data(), dir, sizeof(dir));
    CHECK(block_dir_parse(d).empty());
}

static void test_tim2_synthetic() {
    // One 8bpp image 2x1 (data rounded to 16), 2-entry CLUT; header length 0x30 as on disc.
    Bytes c(16 + 0x30 + 16 + 8, 0);
    memcpy(c.data(), "TIM2\x04\x00\x01\x00", 8);
    u32 sec[5] = {0x30 + 16 + 8, 8, 16, 0x30, 0}; // total, clut, data, hdr(+0xC), ncol(+0xE)
    memcpy(c.data() + 16, sec, sizeof(sec));
    c[16 + 0x13] = 5; // psm
    c[16 + 0x14] = 2; // width
    c[16 + 0x16] = 1; // height
    c[16 + 0x30] = 0;     // pixel 0 -> CLUT[0]
    c[16 + 0x30 + 1] = 1; // pixel 1 -> CLUT[1]
    const u8 clut[8] = {10, 20, 30, 255, 40, 50, 60, 128};
    memcpy(c.data() + 16 + 0x30 + 16, clut, 8);
    auto images = tim2_parse(c);
    CHECK(images.size() == 1);
    CHECK(images[0].width == 2 && images[0].height == 1 && images[0].psm == 5);
    Bytes rgba;
    CHECK(tim2_decode(c, images[0], rgba));
    CHECK(rgba.size() == 8);
    CHECK(rgba[0] == 10 && rgba[1] == 20 && rgba[2] == 30 && rgba[3] == 255);
    CHECK(rgba[4] == 40 && rgba[7] == 128);
    // A bad size relation (total != hdr + data + clut) must not parse.
    c[16] = u32(0x30 + 16);
    CHECK(tim2_parse(c).empty());
}

int main() {
    test_flip_synthetic();
    test_lz_synthetic();
    test_blockdir_synthetic();
    test_tim2_synthetic();

    const char* disc_path = std::getenv("T4R_DISC");
    if (!disc_path || !*disc_path) {
        std::printf("SKIP: T4R_DISC not set (%d synthetic checks passed)\n", g_pass);
        std::printf("%d passed, %d failed\n", g_pass, g_fail);
        return g_fail ? 1 : 0;
    }

    Disc disc;
    std::string err;
    if (!open_disc(disc, disc_path, err)) {
        std::printf("FAIL: open %s: %s\n", disc_path, err.c_str());
        return 1;
    }

    // Disc layout, verified numbers from docs/formats/data_bin.md.
    IsoEntry e;
    CHECK(disc.boot_elf_name() == "SLUS_203.28");
    CHECK(disc.iso().find("SYSTEM.CNF", e) && e.size == 57);
    CHECK(disc.iso().find("SLUS_203.28", e) && e.size == 1956544);
    CHECK(disc.iso().find("IRX/IOPRP243.IMG", e) && e.size == 253201);
    CHECK(disc.data_bin().lba == 401 && disc.data_bin().size == 2695536640ull);

    // The index.
    const DataBinIndex& idx = disc.index();
    CHECK(idx.count() == 1121);
    CHECK(idx.nonempty() == 663);
    CHECK(idx.raw() == 346);
    bool ids_ok = true;
    for (int i = 0; i < idx.count(); i++)
        ids_ok = ids_ok && idx[i].id_lo == u16(i + 1);
    CHECK(ids_ok);
    u64 end_sector = 0;
    CHECK(idx.contiguous(end_sector) && end_sector == 1316180);

    // Decode + checksum: every non-empty record up to 4 MiB, plus the two big unknowns and one video.
    int checked = 0, bad = 0;
    for (int i = 0; i < idx.count(); i++) {
        if (idx[i].empty() || idx[i].size > (4u << 20))
            continue;
        u32 sum = 0;
        if (!disc.verify_record(i, sum))
            bad++;
        checked++;
    }
    for (int i : {0, 47, 1120}) {
        u32 sum = 0;
        if (!disc.verify_record(i, sum))
            bad++;
        checked++;
    }
    CHECK(bad == 0);
    std::printf("checksum: %d records verified, %d bad\n", checked, bad);

    // Namco LZ77: every FF 'TIM2' archive decompresses from offset 0 (the 0xFF flag emits the 7-byte
    // "TIM2 04 00 01" header as literals) and ends exactly at the record's end; the output is a TIM2
    // container whose first image decodes cleanly.
    int lz_ok = 0, lz_bad = 0;
    for (int i = 0; i < idx.count(); i++) {
        Bytes d = disc.read_record_decoded(i);
        if (!is_ff_tim2(d))
            continue;
        Bytes plain;
        try {
            size_t used = namco_lz_decompress(d, 0, plain);
            auto images = tim2_parse(plain);
            Bytes rgba;
            if (used == d.size() && !images.empty() && tim2_decode(plain, images[0], rgba) &&
                rgba.size() == size_t(images[0].width) * images[0].height * 4)
                lz_ok++;
            else
                lz_bad++;
        } catch (const FormatError&) {
            lz_bad++;
        }
    }
    CHECK(lz_bad == 0);
    CHECK(lz_ok == 33);
    std::printf("lz: %d FF 'TIM2' archives decompressed + first image decoded, %d bad\n", lz_ok, lz_bad);

    // d5 streams (character records): LZ from offset 0, ending 0..3 bytes before the record end.
    int d5_ok = 0, d5_bad = 0;
    for (int i = 0; i < idx.count(); i++) {
        Bytes d = disc.read_record_decoded(i);
        if (!is_d5_stream(d))
            continue;
        Bytes plain;
        try {
            size_t used = namco_lz_decompress(d, 0, plain);
            if (used <= d.size() && d.size() - used <= 3 && !plain.empty())
                d5_ok++;
            else
                d5_bad++;
        } catch (const FormatError&) {
            d5_bad++;
        }
    }
    CHECK(d5_bad == 0);
    CHECK(d5_ok == 75);
    std::printf("lz: %d d5 streams decompressed, %d bad\n", d5_ok, d5_bad);

    // Block directories: every blockdir record parses and all blocks fit the record.
    int bd_ok = 0, bd_bad = 0;
    for (int i = 0; i < idx.count(); i++) {
        if (idx[i].empty())
            continue;
        Bytes head = disc.read_record_head(i, 4 + 64 * 8);
        u32 c = rd32(head, 0);
        if (c == 0 || c > 64)
            continue;
        auto ents = block_dir_parse(head, idx[i].size);
        if (ents.empty())
            bd_bad++;
        else
            bd_ok++;
    }
    CHECK(bd_bad == 0);
    CHECK(bd_ok == 386);
    std::printf("blockdir: %d records parsed, %d bad\n", bd_ok, bd_bad);

    // CHRTK4 containers: every record whose blk3 (or any block) starts "CHRTK4 " parses; each
    // batch's vertex + bone arrays fit its region, and rec 321 blk3 has the known shape.
    int chrtk_ok = 0, chrtk_bad = 0;
    for (int i = 0; i < idx.count(); i++) {
        if (idx[i].empty())
            continue;
        Bytes d = disc.read_record_decoded(i);
        ByteSpan cont;
        if (auto blocks = block_dir_parse(d, idx[i].size); !blocks.empty()) {
            for (const auto& b : blocks) {
                ByteSpan cand(d);
                cand = cand.subspan(b.offset, b.size);
                if (cand.size() > 0x100 && has_magic(cand, "CHRTK4 "))
                    cont = cand;
            }
        } else if (d.size() > 0x100 && has_magic(d, "CHRTK4 ")) {
            cont = d;
        }
        if (cont.empty())
            continue;
        Chrtk4 c;
        if (!c.parse(cont)) {
            chrtk_bad++;
            continue;
        }
        bool ok = !c.batches().empty();
        for (const Chrtk4Batch& b : c.batches())
            if (b.target + 0x24 + b.count * 0x34 > b.next)
                ok = false;
        if (i == 321) {
            size_t nbones = 0;
            for (const auto& l : c.bone_lists())
                nbones += l.size();
            ok = ok && c.batches().size() == 28 && c.batches()[1].count == 144 && nbones == 181;
        }
        ok ? chrtk_ok++ : chrtk_bad++;
    }
    CHECK(chrtk_bad == 0);
    CHECK(chrtk_ok >= 100);
    std::printf("chrtk4: %d containers parsed, %d bad\n", chrtk_ok, chrtk_bad);

    // Skeleton + skinning on rec 321 (docs/formats/skeleton.md §2–3): 128 bones, the bind-pose
    // joints match the spec table, the identity pose skins to the identity, and bending bone 7
    // moves only vertices whose influences descend from it.
    {
        Bytes d = disc.read_record_decoded(321);
        ByteSpan cont;
        for (const auto& b : block_dir_parse(d, idx[321].size)) {
            ByteSpan cand(d);
            cand = cand.subspan(b.offset, b.size);
            if (cand.size() > 0x100 && has_magic(cand, "CHRTK4 "))
                cont = cand;
        }
        ChrSkeleton sk;
        CHECK(sk.parse(cont));
        CHECK(sk.count() == 128);
        std::vector<float> bind;
        skeleton_bind_world(sk, bind);
        auto y = [&](int b) { return bind[size_t(b) * 16 + 13]; };
        auto x = [&](int b) { return bind[size_t(b) * 16 + 12]; };
        CHECK(std::fabs(y(2) - 156.f) < 1.f && std::fabs(y(22) - 791.f) < 1.f);
        CHECK(std::fabs(std::fabs(x(8)) - 842.3f) < 1.f && std::fabs(y(16) + 1040.f) < 1.f);
        std::vector<float> skin;
        chr_skin_matrices(sk, bind, {}, skin);
        float err = 0.f;
        for (size_t i = 0; i < sk.count(); i++)
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++)
                    err = std::max(err, std::fabs(skin[i * 16 + r * 4 + c] - (r == c ? 1.f : 0.f)));
        CHECK(err < 1e-3f);
        chr_skin_matrices(sk, bind, {{7, 1.2f}}, skin);
        std::vector<ChrTriangle> tris;
        chrmesh_parse(cont, tris);
        CHECK(tris.size() == 4662);
        auto desc = [&](u32 bone) {
            for (int g = 0; g < 64 && bone < sk.count(); g++) {
                if (bone == 7)
                    return true;
                s32 p = sk.bones[bone].parent;
                if (p < 0)
                    return false;
                bone = u32(p);
            }
            return false;
        };
        long moved = 0, wrong = 0;
        for (const ChrTriangle& t : tris)
            for (int j = 0; j < 3; j++) {
                std::array<float, 3> p2;
                chr_skin_point(skin.data(), t.w[j], t.bone[j], t.pos[j], p2);
                float dx = p2[0] - t.pos[j][0], dy = p2[1] - t.pos[j][1], dz = p2[2] - t.pos[j][2];
                if (dx * dx + dy * dy + dz * dz <= 1.f)
                    continue;
                moved++;
                bool ok = false;
                for (int k = 0; k < 4 && t.w[j][k] > 0.f; k++)
                    ok |= desc(t.bone[j][k]);
                if (!ok)
                    wrong++;
            }
        CHECK(moved > 0);
        CHECK(wrong == 0);
        std::printf("skeleton: 128 bones, bend7 moved %ld verts, %ld wrong\n", moved, wrong);
    }

    // Motion banks (docs/formats/skeleton.md §5.2–5.3, §5.5): the character bank (block 0 of
    // rec 320) and the shared bank (rec 18, no block dir) parse with the spec counts, and the
    // motions the harness decoded have the verified offset / frame count / payload extent.
    {
        Bytes d = disc.read_record_decoded(320);
        auto blocks = block_dir_parse(d, idx[320].size);
        CHECK(!blocks.empty());
        MotionBank mb;
        CHECK(mb.parse(ByteSpan(d).subspan(blocks[0].offset, blocks[0].size)));
        CHECK(mb.entries() == 275 && mb.distinct() == 192);
        CHECK(mb.is_body_bank());
        CHECK(mb.channel_type(0) == 12 && mb.channel_type(2) == 8 && mb.channel_type(6) == 12);
        CHECK(mb.motion_offset(1) == 0x3728 && mb.frame_count(1) == 85);
        CHECK(mb.payload(1).size() == 0x4418 - 0x3728 - 4); // next motion at 0x4418 (§5.5 table)
        MotionBank sh;
        CHECK(sh.parse(disc.read_record_decoded(18)));
        CHECK(sh.entries() == 1665 && sh.distinct() == 683);
        CHECK(sh.motion_offset(0x22) == 0x2ada8 && sh.frame_count(0x22) == 250);
        CHECK(motion_ref_bank(make_motion_ref(2, 0x22)) == 2 && motion_ref_index(make_motion_ref(2, 0x22)) == 0x22);
        std::printf("motion: rec320 %u/%u motions, rec18 %u/%u\n", mb.entries(), mb.distinct(), sh.entries(),
                    sh.distinct());
    }

    // TIM2 sweep (J3): every TIM2 container block in every record parses and every image decodes
    // to width*height*4 RGBA bytes — the decoder covers the whole disc, not just the FF archives.
    int t2_cont = 0, t2_imgs = 0, t2_bad = 0;
    for (int i = 0; i < idx.count(); i++) {
        if (idx[i].empty())
            continue;
        Bytes d = disc.read_record_decoded(i);
        auto blocks = block_dir_parse(d, idx[i].size);
        if (blocks.empty()) {
            if (d.size() > 0x10 && tim2_is_container(d))
                blocks.push_back({0, u32(d.size())});
            else
                continue;
        }
        for (const auto& b : blocks) {
            ByteSpan cand(d);
            cand = cand.subspan(b.offset, b.size);
            if (cand.size() < 0x10 || !tim2_is_container(cand))
                continue;
            auto images = tim2_parse(cand);
            if (images.empty()) {
                t2_bad++;
                continue;
            }
            t2_cont++;
            for (const auto& im : images) {
                Bytes rgba;
                if (!tim2_decode(cand, im, rgba) || rgba.size() != size_t(im.width) * im.height * 4)
                    t2_bad++;
                else
                    t2_imgs++;
            }
        }
    }
    CHECK(t2_bad == 0);
    std::printf("tim2 sweep: %d containers, %d images decoded, %d bad\n", t2_cont, t2_imgs, t2_bad);

    // The IOP driver image embedded in the ELF at 0x002E3B00 (fn_00214678).
    {
        Bytes elf_bytes = disc.boot_elf();
        ElfImage elf;
        std::string eerr;
        if (elf.load(elf_bytes, eerr)) {
            ByteSpan src = elf.at(0x002E3B00, 0x20000);
            Bytes plain;
            size_t used = namco_lz_decompress(src, 0, plain, 1u << 22);
            CHECK(plain.size() == 236096);
            CHECK(used == 0x1C670);
            std::printf("lz: IOP image %zu bytes from %#zx compressed\n", plain.size(), used);
        } else {
            CHECK(false); // boot ELF must map
        }
    }

    // Extract round-trip: decoded bytes of record 1 are stable across reads.
    Bytes a = disc.read_record_decoded(1);
    Bytes b = disc.read_record_decoded(1);
    CHECK(a == b);
    CHECK(a.size() == idx[1].size);

    std::printf("%d passed, %d failed\n", g_pass + 0, g_fail);
    return g_fail ? 1 : 0;
}
