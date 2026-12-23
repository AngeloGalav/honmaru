// The IPU's IDEC (core/video/ipu_idec.*) against the IPU itself: a front-end capture holds the backdrop
// video's stream, the player's state and the buffer the IPU decoded the current frame into (menus.md §9.15).
// Decode that frame and compare every byte, within 4 per channel: the colour conversion is fitted and the
// IPU's integer IDCT is not reproduced (menus.md §9.15). A wrong code, scan or quantiser is far larger; the
// mean difference is bounded too. Needs a capture in mode 1 or 6 (T4R_FIGHT_STATE; skipped
// otherwise).

#include "harness.h"

#include <cstdlib>
#include <fstream>
#include <vector>

#include "video/ipu_idec.h"

namespace t4r::diff {

DIFF_TEST(ipu_idec, "the backdrop video's current frame vs the IPU's own output (save state)") {
    const char* path = std::getenv("T4R_FIGHT_STATE");
    std::vector<u8> ram(Ee::kRamSize);
    std::ifstream in(path ? path : "", std::ios::binary);
    if (!path || !in.read(reinterpret_cast<char*>(ram.data()), std::streamsize(ram.size()))) {
        ctx.note("skipped: set T4R_FIGHT_STATE to a front-end EE RAM image");
        return;
    }
    const u32 mode = rd32(ram, 0x357D38);
    if ((mode != 1 && mode != 6) || rd32(ram, 0x35697C) < 4) {
        ctx.note("skipped: the capture is not on a screen with a backdrop video");
        return;
    }
    constexpr u32 kStream = 0x1CCAA80; // the player's stream 0
    const u32 mbs = rd32(ram, kStream + 0x28), out_at = rd32(ram, kStream + 0x38) & 0x1FFFFFF;
    const u32 frame = rd32(ram, kStream + 0x40) >> 8, list = rd32(ram, kStream + 0x3C) & 0x1FFFFFF;
    const u32 data = list + rd32(ram, list + 4 + 8 * frame), size = rd32(ram, list + 8 + 8 * frame);
    video::IdecParams p;
    video::idec_default_intra_matrix(p.intra_matrix);
    for (int i = 0; i < 64; i++)
        ctx.check(p.intra_matrix[i] == ram[0x301A40 + i], "the IPU init's intra matrix differs at " + std::to_string(i));
    video::idec_apply_header(p, ram[data]);
    std::vector<u32> px;
    std::string err;
    const bool ok = video::idec_decode(std::span<const u8>(ram).subspan(data + 1, size - 1), p, int(mbs), px, err);
    ctx.check(ok, "decode: " + err);
    if (!ok)
        return;
    constexpr int kTolerance = 4;
    int bad = 0, worst = 0, exact = 0;
    long long sum = 0;
    std::string first;
    for (u32 i = 0; i < mbs * 256; i++) {
        const u32 ref = rd32(ram, out_at + 4 * i);
        for (int c = 0; c < 4; c++) {
            const int d = std::abs(int(px[i] >> (8 * c) & 0xFF) - int(ref >> (8 * c) & 0xFF));
            worst = std::max(worst, d);
            sum += d;
            if (d > kTolerance && first.empty())
                first = "macroblock " + std::to_string(i / 256) + " pixel " + std::to_string(i % 256) + ": ours " +
                        hex32(px[i]) + " IPU " + hex32(ref);
        }
        exact += px[i] == ref;
        bad += [&] {
            for (int c = 0; c < 4; c++)
                if (std::abs(int(px[i] >> (8 * c) & 0xFF) - int(ref >> (8 * c) & 0xFF)) > kTolerance)
                    return true;
            return false;
        }();
    }
    ctx.note("frame " + std::to_string(frame) + ": " + std::to_string(exact) + " of " + std::to_string(mbs * 256) +
             " pixels exact, worst channel difference " + std::to_string(worst) + ", mean " +
             std::to_string(double(sum) / (mbs * 256 * 3)));
    ctx.check(bad == 0, first);
    // The mean too: measured 0.32 (select) and 0.26 (title) on 2026-12-17; small slips in the dequantiser,
    // the DC path or the conversion raise it past this bound while staying inside the tolerance.
    const double mean = double(sum) / (mbs * 256 * 3);
    ctx.check(mean <= 0.35, "mean channel difference " + std::to_string(mean) + " above 0.35");
}

} // namespace t4r::diff
