// Differential test: the motion codec port (src/disc/motiondec.cpp) against the original routine
// at 0x1856B8, on the user's disc at test time (docs/formats/skeleton.md §5.5–§5.7). The bank is
// read from record 320 block 0 (rec 321's body bank), copied into emulated RAM, and random
// entries/times are decoded by both sides. Facts only — no original code or data here.

#include "harness.h"

#include <cstring>

#include "disc/motion.h"
#include "disc/motiondec.h"
#include "vfs/vfs.h"

namespace t4r::diff {

namespace {
u32 fb(float f) {
    u32 b;
    std::memcpy(&b, &f, 4);
    return b;
}
float bf(u32 b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
} // namespace

// The SDK libm routines the slerp calls, swept deterministically so every branch is hit.
DIFF_TEST(motion_libm, "sinf/cosf/acosf/sqrt (0x297B30/0x297988/0x298228/0x299310) vs t4r::sdk_*") {
    auto sweep = [&](u32 addr, u32 (*ours)(u32), float lo, float hi, const char* what) {
        int bad = 0;
        float worst_x = 0;
        u32 worst_o = 0, worst_u = 0;
        const int n = 4000;
        for (int i = 0; i <= n; i++) {
            float x = lo + (hi - lo) * (float(i) / float(n));
            u32 b = fb(x);
            for (u32 t : {b - 1, b, b + 1}) { // bit neighbours: also lands in the pi/2 special band
                if (!(bf(t) >= lo && bf(t) <= hi))
                    continue; // bit neighbours at the ends leave the routine's domain (NaN, |x|>1)
                ctx.ee.reset();
                u32 orig = ctx.ee.call(addr, {Arg::flt(bf(t))}).f0;
                u32 our = ours(t);
                if (orig != our) {
                    if (!bad || std::abs(bf(orig) - bf(our)) > std::abs(bf(worst_o) - bf(worst_u))) {
                        worst_x = bf(t);
                        worst_o = orig;
                        worst_u = our;
                    }
                    bad++;
                }
            }
        }
        if (bad)
            ctx.note(std::string(what) + ": " + std::to_string(bad) + "/" + std::to_string(3 * (n + 1)) +
                     " differ, worst x=" + std::to_string(worst_x) + " orig=" + std::to_string(bf(worst_o)) +
                     " ours=" + std::to_string(bf(worst_u)));
        else
            ctx.note(std::string(what) + ": exact");
    };
    sweep(0x00297B30, sdk_sin, -2.3f, 2.3f, "sinf");
    sweep(0x00297988, sdk_cos, -1.6f, 1.6f, "cosf");
    sweep(0x00298228, sdk_acos, -1.f, 1.f, "acosf");
    sweep(0x00299310, sdk_sqrt, 1e-6f, 4.f, "sqrt");
}

// fn_1D4C60 as reached through fn_1D68C0: the axis-angle (cos, sin) pair, VU0 polynomial + vsqrt.
DIFF_TEST(motion_axis, "fn_001D68C0 (VU0 sincos) vs t4r::ee_sincos_axis") {
    int bad = 0, n = 2000;
    double worst = 0;
    float worst_x = 0;
    for (int i = 0; i <= n; i++) {
        float x = -3.15f + 6.3f * (float(i) / float(n));
        ctx.ee.reset();
        u32 dest = ctx.ee.alloc(64, 16);
        ctx.ee.call(0x001D68C0, {Arg::ptr(dest), Arg::flt(x)});
        u32 oc = fb(ctx.ee.rf(dest + 0x14)), os = fb(ctx.ee.rf(dest + 0x18));
        auto [s, c] = ee_sincos_axis(fb(x));
        if (oc != c || os != s) {
            double d = std::abs(ctx.ee.rf(dest + 0x14) - bf(c)) + std::abs(ctx.ee.rf(dest + 0x18) - bf(s));
            if (d > worst) {
                worst = d;
                worst_x = x;
            }
            bad++;
        }
    }
    ctx.note(std::to_string(bad) + "/" + std::to_string(n + 1) + " differ" +
             (bad ? " worst at x=" + std::to_string(worst_x) : ""));
}

DIFF_TEST(motion_codec, "fn_001856B8 vs t4r::motion_decode_time (rec 320 body bank)") {
    const std::string src = ctx.program ? ctx.program->source : "";
    const std::string iso = src.substr(0, src.find(':'));
    Vfs vfs;
    std::string err;
    if (!vfs.open(iso, "", err)) {
        ctx.note("cannot open disc: " + err);
        return;
    }
    Bytes rec = vfs.read_record(320);
    auto blocks = block_dir_parse(rec, vfs.index()[320].size);
    if (blocks.empty()) {
        ctx.note("rec 320 has no block directory");
        return;
    }
    ByteSpan bank = ByteSpan(rec).subspan(blocks[0].offset, blocks[0].size);
    MotionBank mb;
    if (!mb.parse(bank) || !mb.is_body_bank()) {
        ctx.note("rec 320 block 0 is not a body bank");
        return;
    }
    const u32 n = mb.entries();
    const int iters = ctx.iterations < 300 ? ctx.iterations : 300; // each sample re-copies the bank
    for (int i = 0; i < iters; i++) {
        u32 entry = u32(ctx.rng.range(0, s64(n) - 1));
        u32 frames = mb.frame_count(entry);
        if (frames < 2)
            continue;
        float t = ctx.rng.uniform(0.f, float(frames - 1));
        if (i & 1)
            t = std::floor(t); // half the samples: integer frames exercise the construction alone
        ctx.ee.reset();
        u32 bank_at = ctx.ee.alloc_bytes(bank, 16);
        u32 dest = ctx.ee.alloc(kMotionChannels * 16, 16);
        ctx.ee.call(0x001856B8,
                    {Arg::ptr(dest), Arg::ptr(bank_at), Arg::integer(s64(entry)), Arg::flt(t)});
        std::vector<float> ours;
        motion_decode_time(mb, entry, t, ours);
        for (u32 c = 0; c < kMotionChannels; c++)
            for (u32 k = 0; k < 4; k++) {
                float orig = ctx.ee.rf(dest + c * 16 + k * 4);
                float our = ours[size_t(c) * 4 + k];
                ctx.expect_eq(fb(orig), fb(our), [&] {
                    return "entry=" + std::to_string(entry) + " t=" + std::to_string(t) + " ch=" +
                           std::to_string(c) + " comp=" + std::to_string(k);
                });
            }
    }
}

} // namespace t4r::diff
