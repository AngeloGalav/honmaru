// Unit tests for src/disc (plan J1). Disc-dependent tests read the user's image from $T4R_DISC and skip
// without it (docs/REVERSE_ENGINEERING.md rule 4). Run: build/dev/t4r_disc_tests

#include <cstdio>
#include <cstdlib>
#include <string>

#include "disc/disc.h"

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

int main() {
    test_flip_synthetic();

    const char* disc_path = std::getenv("T4R_DISC");
    if (!disc_path || !*disc_path) {
        std::printf("SKIP: T4R_DISC not set (%d synthetic checks passed)\n", g_pass);
        std::printf("%d passed, %d failed\n", g_pass, g_fail);
        return g_fail ? 1 : 0;
    }

    Disc disc;
    std::string err;
    if (!disc.open(disc_path, err)) {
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

    // Extract round-trip: decoded bytes of record 1 are stable across reads.
    Bytes a = disc.read_record_decoded(1);
    Bytes b = disc.read_record_decoded(1);
    CHECK(a == b);
    CHECK(a.size() == idx[1].size);

    std::printf("%d passed, %d failed\n", g_pass + 0, g_fail);
    return g_fail ? 1 : 0;
}
