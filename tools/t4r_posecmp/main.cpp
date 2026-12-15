// t4r_posecmp (J8.1): compare the engine's body pose with a capture's.
//   t4r_posecmp <refframes dir> <player 0|1> <bank address hex> <entry> [time]
// Reads the capture's EE RAM (tools/refframes export): the fighter (u32 0x2A9420 + 4p), its rig
// (+0xF08) and node records (rig+0x18C, stride 0x90: local 4x4 at +0x00, world at +0x40), and its
// motion clock (+0xA4, f32 frames). Decodes `entry` of the bank found in RAM at `bank address`
// (header {1, n, 23, 23}) at t = clock - 1 (skeleton.md §5.8) unless `time` is given, and prints, for
// every quaternion channel, the bone it drives and the largest difference between the capture's local
// rotation and quat_to_rot (as is, and transposed).

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <array>
#include <utility>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "base/bytes.h"
#include "disc/motion.h"
#include "disc/motiondec.h"
#include "disc/skeleton.h"
#include "base/ee_float.h"
#include "fight/body_pose.h"

using namespace t4r;

int main(int argc, char** argv) {
    if (argc < 5) {
        std::fprintf(stderr, "usage: t4r_posecmp <refframes dir> <player> <bank addr hex> <entry> [time]\n");
        return 2;
    }
    std::ifstream f(std::string(argv[1]) + "/ee.bin", std::ios::binary);
    Bytes ram((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (ram.size() < (32u << 20)) {
        std::fprintf(stderr, "no ee.bin in %s\n", argv[1]);
        return 1;
    }
    ByteSpan r(ram);
    const int player = std::atoi(argv[2]);
    const u32 bank_addr = u32(std::strtoul(argv[3], nullptr, 16));
    const u32 entry = u32(std::atoi(argv[4]));
    const u32 fighter = rd32(r, 0x2A9420 + 4 * u32(player));
    const u32 rig = rd32(r, fighter + 0xF08);
    const u32 nodes = rd32(r, rig + 0x18C), count = rd32(r, rig + 0x178);
    float clock;
    std::memcpy(&clock, ram.data() + fighter + 0xA4, 4);
    const float t = argc > 5 ? std::strtof(argv[5], nullptr) : clock - 1.f;

    // T4R_POSECMP_NODES=<file>: a dump of the node records (from the node base) to compare against
    // instead of the capture's own, e.g. the original's output after a pass, run in the diffharness.
    if (const char* nf = std::getenv("T4R_POSECMP_NODES")) {
        std::ifstream g(nf, std::ios::binary);
        Bytes d((std::istreambuf_iterator<char>(g)), std::istreambuf_iterator<char>());
        std::copy(d.begin(), d.end(), ram.begin() + nodes);
    }
    MotionBank bank;
    if (!bank.parse(r.subspan(bank_addr)) || entry >= bank.entries()) {
        std::fprintf(stderr, "no body bank at %#x (or entry out of range)\n", bank_addr);
        return 1;
    }
    std::vector<float> ch;
    motion_decode_time(bank, entry, t, ch);
    std::printf("fighter %#x rig %#x nodes %#x count %u clock %.3f decode t %.3f, entry %u (%u frames)\n",
                fighter, rig, nodes, count, clock, t, entry, bank.frame_count(entry));
    float worst_as = 0, worst_tr = 0;
    for (int c = 0; c < kMotionChannels; c++) {
        const int bone = motion_channel_bone(c);
        const float* q = ch.data() + 4 * c;
        if (bone < 0 || u32(bone) >= count) {
            std::printf("  ch %2d  -> (none)  q/t = %9.4f %9.4f %9.4f %9.4f\n", c, q[0], q[1], q[2], q[3]);
            continue;
        }
        float r9[9], L[16];
        quat_to_rot(q, r9);
        std::memcpy(L, ram.data() + nodes + 0x90 * u32(bone), sizeof L);
        float d_as = 0, d_tr = 0;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) {
                d_as = std::max(d_as, std::fabs(L[4 * i + j] - r9[3 * i + j]));
                d_tr = std::max(d_tr, std::fabs(L[4 * i + j] - r9[3 * j + i]));
            }
        worst_as = std::max(worst_as, d_as);
        worst_tr = std::max(worst_tr, d_tr);
        std::printf("  ch %2d  -> bone %3d  |L - R| %.5f  |L - R^T| %.5f   L row0 %7.4f %7.4f %7.4f\n", c, bone,
                    d_as, d_tr, L[0], L[1], L[2]);
    }
    std::printf("worst: as-is %.5f, transposed %.5f\n", worst_as, worst_tr);

    // End to end: the engine's pose (skeleton from the capture's own CHRTK4 copy at rig+0x200, locals
    // from the decoded channels, chained, placed by the fighter matrix +0xE10) against the capture's
    // bone world matrices. Position error per bone, in world units (a fighter is ~1900 tall).
    ChrSkeleton sk;
    const u32 container = rd32(r, rig + 0x200);
    // The loader rewrites the header's end marker (+0x70) in RAM; parse a copy with it cleared.
    Bytes head(ram.begin() + container, ram.begin() + container + 0xe0 + 32 * size_t(std::min<u32>(count, 1024)));
    wr32(head, 0x70, 0);
    if (!sk.parse(head) || sk.count() != count) {
        std::printf("skeleton: cannot parse the RAM container at %#x (%zu bones vs %u)\n", container,
                    sk.count(), count);
        return 0;
    }
    std::vector<float> bind, skin;
    skeleton_bind_world(sk, bind);
    std::vector<std::pair<int, std::array<float, 9>>> rots;
    for (int c = 3; c < kMotionChannels; c++) {
        int bone = motion_channel_bone(c);
        if (bone < 0)
            continue;
        std::array<float, 9> r9;
        quat_to_rot(ch.data() + 4 * c, r9.data());
        rots.push_back({bone, r9});
    }
    chr_skin_rot_matrices(sk, bind, rots, skin);
    float X[16];
    std::memcpy(X, ram.data() + fighter + 0xE10, sizeof X);
    double sum = 0;
    float worst = 0;
    int worst_bone = -1;
    std::vector<std::pair<float, u32>> errs;
    for (u32 k = 0; k < count; k++) {
        float pose[16], world[16], W[16];
        mat4_mul(bind.data() + 16 * k, skin.data() + 16 * k, pose); // B · (B^-1 · P) = P
        mat4_mul(pose, X, world);
        std::memcpy(W, ram.data() + nodes + 0x90 * k + 0x40, sizeof W);
        float d = std::sqrt((world[12] - W[12]) * (world[12] - W[12]) + (world[13] - W[13]) * (world[13] - W[13]) +
                            (world[14] - W[14]) * (world[14] - W[14]));
        errs.push_back({d, k});
        sum += d;
        if (d > worst)
            worst = d, worst_bone = int(k);
    }
    std::sort(errs.begin(), errs.end());
    // Which bone groups explain the error: replace our locals with the capture's for a group of bones
    // (rotation part of the node local, rig+0x18C +0x00) and report the mean error left per group.
    auto run = [&](const char* label, auto take_capture) {
        auto rr = rots;
        for (u32 k = 0; k < count; k++)
            if (take_capture(k)) {
                std::array<float, 9> m;
                for (int i = 0; i < 3; i++)
                    for (int j = 0; j < 3; j++)
                        m[3 * i + j] = rdf(r, nodes + 0x90 * k + 16 * i + 4 * j);
                rr.push_back({int(k), m});
            }
        std::vector<float> sk2;
        chr_skin_rot_matrices(sk, bind, rr, sk2);
        double g[5] = {}; int n[5] = {};
        for (u32 k = 0; k < count; k++) {
            float pose[16], world[16];
            mat4_mul(bind.data() + 16 * k, sk2.data() + 16 * k, pose);
            mat4_mul(pose, X, world);
            const float* W = reinterpret_cast<const float*>(ram.data() + nodes + 0x90 * k + 0x40);
            float d = std::sqrt((world[12] - W[12]) * (world[12] - W[12]) + (world[13] - W[13]) * (world[13] - W[13]) +
                                (world[14] - W[14]) * (world[14] - W[14]));
            int gi = k <= 22 ? 0 : k < 55 ? 1 : k < 85 ? 2 : k < 111 ? 3 : 4;
            g[gi] += d, n[gi]++;
        }
        std::printf("  %-28s body0-22 %6.1f  23-54 %6.1f  hands55-84 %6.1f  face85-110 %6.1f  extra111+ %6.1f\n",
                    label, n[0] ? g[0] / n[0] : 0, n[1] ? g[1] / n[1] : 0, n[2] ? g[2] / n[2] : 0, n[3] ? g[3] / n[3] : 0,
                    n[4] ? g[4] / n[4] : 0);
    };
    run("ours", [](u32) { return false; });
    {
        // The ported body writer (0x182D28) on a copy of the capture with our decoded channels.
        Bytes w = ram;
        std::span<u8> wr(w);
        for (u32 c = 0; c < 23; c++)
            for (u32 l = 0; l < 4; l++)
                wr32(wr, 0x2DBA50 + 0x10 * c + 4 * l, ee::from_host(ch[4 * c + l]));
        fight::body_write(wr, fighter, 0x2DBA50, nodes);
        auto saved = rots;
        rots.clear();
        for (u32 b = 0; b <= 21; b++) {
            std::array<float, 9> m;
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    m[3 * i + j] = rdf(ByteSpan(w), nodes + 0x90 * b + 16 * i + 4 * j);
            rots.push_back({int(b), m});
        }
        run("ours + body_write (0x182D28)", [](u32) { return false; });
        run("  + capture 0,3,4 (look-at)", [](u32 k) { return k == 0 || k == 3 || k == 4; });
        run("  + capture legs 14-21", [](u32 k) { return k >= 14 && k <= 21; });
        rots = saved;
    }
    run("capture bone 1 (spine solve)", [](u32 k) { return k == 1 || k == 2; });
    run("capture 0-4 (spine+look-at)", [](u32 k) { return k <= 4; });
    run("capture legs 14-21", [](u32 k) { return k >= 14 && k <= 21; });
    run("capture body 0-22", [](u32 k) { return k <= 22; });
    run("capture body+hands", [](u32 k) { return k <= 22 || (k >= 55 && k < 85); });
    run("capture all but extras", [](u32 k) { return k < 111; });
    run("capture all", [](u32) { return true; });
    std::printf("worst bones:");
    for (size_t i = errs.size(); i-- > 0 && i + 12 >= errs.size();)
        std::printf(" %u(%.0f, parent %d)", errs[i].second, errs[i].first, sk.bones[errs[i].second].parent);
    std::printf("\nbones 21+ (beyond the 23 body channels) mean error: ");
    {
        double s2 = 0;
        int n2 = 0;
        for (auto& [d, k] : errs)
            if (k > 20)
                s2 += d, n2++;
        std::printf("%.1f over %d; bones 0-20: ", n2 ? s2 / n2 : 0.0, n2);
        s2 = 0, n2 = 0;
        for (auto& [d, k] : errs)
            if (k <= 20)
                s2 += d, n2++;
        std::printf("%.1f over %d\n", n2 ? s2 / n2 : 0.0, n2);
    }
    std::printf("world position error over %u bones: mean %.1f, median %.1f, worst %.1f (bone %d)\n", count,
                sum / count, errs[count / 2].first, worst, worst_bone);
    for (u32 k : {0u, 1u, 3u, 5u, 9u, 13u, 15u, 19u})
        if (k < count) {
            float pose[16], world[16], W[16];
            mat4_mul(bind.data() + 16 * k, skin.data() + 16 * k, pose);
            mat4_mul(pose, X, world);
            std::memcpy(W, ram.data() + nodes + 0x90 * k + 0x40, sizeof W);
            std::printf("  bone %3u ours (%8.1f %8.1f %8.1f) capture (%8.1f %8.1f %8.1f)\n", k, world[12],
                        world[13], world[14], W[12], W[13], W[14]);
        }
    return 0;
}
