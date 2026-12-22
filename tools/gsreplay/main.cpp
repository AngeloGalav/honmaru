// t4r_gsreplay: draws the display list a PCSX2 save state holds, through the engine's own VIF1 and GS and
// either the VU1 interpreter (the reference) or the engine's native programs.
//   t4r_gsreplay <dir> [--tag hex] [--out png] [--fb hex] [--time n] [--trace]
// <dir>: the save state's files (eeMemory.bin, Scratchpad.bin, vu1Memory.bin, vu1MicroMem.bin, GS.bin,
// "PCSX2 Internal Structures.dat"), unzipped by the developer into build/.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "app/png.h"
#include "gs/gs.h"
#include "vu1.h"

using namespace t4r;

namespace {
Bytes load(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
// GS.bin: a version word, the registers, local memory (tools/pcsx2_state/gsdump.py).
bool gs_state(gs::Gs& g, const Bytes& b) {
    if (b.size() < 0x1A9 + (4u << 20))
        return false;
    size_t o = 4;
    auto next = [&] { u64 v = rd64(b, o); o += 8; return v; };
    gs::Regs& r = g.regs;
    r.prim = next(), r.prmodecont = next(), r.texclut = next(), r.scanmsk = next(), r.texa = next(), r.fogcol = next(), r.dimx = next(),
    r.dthe = next(), r.colclamp = next(), r.pabe = next(), r.bitbltbuf = next(), r.trxdir = next(), r.trxpos = next(), r.trxreg = next(), next();
    for (gs::Context& c : r.ctx)
        c.xyoffset = next(), c.tex0 = next(), c.tex1 = next(), c.clamp = next(), c.miptbp1 = next(), c.miptbp2 = next(), c.scissor = next(),
        c.alpha = next(), c.test = next(), c.fba = next(), c.frame = next(), c.zbuf = next();
    std::copy_n(b.begin() + 0x1A9, 4u << 20, g.vram().mem.begin());
    g.vram_changed();
    return true;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: t4r_gsreplay <dir> [--tag hex]... [--out png] [--fb hex] [--time n]\n");
        return 2;
    }
    const std::string dir = std::string(argv[1]) + "/";
    std::vector<u32> tags;
    std::string out;
    int fb = -1, reps = 1, threads = 0;
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        if (a == "--tag") tags.push_back(u32(std::strtoul(argv[i + 1], nullptr, 16)));
        if (a == "--out") out = argv[i + 1];
        if (a == "--fb") fb = int(std::strtol(argv[i + 1], nullptr, 16));
        if (a == "--time") reps = std::atoi(argv[i + 1]);
        if (a == "--threads") threads = std::atoi(argv[i + 1]);
    }
    const Bytes ee = load(dir + "eeMemory.bin"), sp = load(dir + "Scratchpad.bin"), vmem = load(dir + "vu1Memory.bin"),
                code = load(dir + "vu1MicroMem.bin"), gsb = load(dir + "GS.bin"), in = load(dir + "PCSX2 Internal Structures.dat"),
                hw = load(dir + "eeHwRegs.bin");
    if (ee.size() != 0x2000000 || in.size() < 0x4000) {
        std::fprintf(stderr, "no save state in %s\n", dir.c_str());
        return 1;
    }
    if (hw.size() >= 0x9040)
        std::printf("D1 chcr %08X madr %08X qwc %X tadr %08X asr0 %08X  D2 chcr %08X tadr %08X\n", rd32(hw, 0x9000), rd32(hw, 0x9010), rd32(hw, 0x9020),
                    rd32(hw, 0x9030), rd32(hw, 0x9040), rd32(hw, 0xA000), rd32(hw, 0xA030));
    double ms = 0;
    for (int k = 0; k < reps; k++) {
        gs::Gs g(threads);
        if (!gs_state(g, gsb)) {
            std::fprintf(stderr, "no GS state\n");
            return 1;
        }
        if (!k)
            for (int c = 0; c < 2; c++) {
                const gs::Context& x = g.regs.ctx[c];
                std::printf("ctx%d frame %llX zbuf %llX xyoff %llX scissor %llX test %llX tex1 %llX alpha %llX\n", c + 1, (unsigned long long)x.frame,
                            (unsigned long long)x.zbuf, (unsigned long long)x.xyoffset, (unsigned long long)x.scissor, (unsigned long long)x.test,
                            (unsigned long long)x.tex1, (unsigned long long)x.alpha);
            }
        Vu1Interp vu(g);
        vu.load(code, vmem, in.data() + 0x3CA0);
        const auto t0 = std::chrono::steady_clock::now();
        for (u32 t : tags) {
            const size_t n = vu.chain(ee, sp, t);
            if (!k)
                std::printf("chain %X: %zu tags\n", t, n);
        }
        const u64 f = g.regs.ctx[0].frame;
        std::vector<u32> px(640 * 448);
        g.read_frame(fb >= 0 ? u32(fb) : u32(f & 0x1FF), 10, 0, 640, 448, px.data());
        ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        if (!k) {
            std::printf("frame %llX: %zu prims, %zu states, %zu flushes, %zu textures (%zu texels), %zu transfers\n", (unsigned long long)f, g.stats.prims,
                        g.stats.states, g.stats.flushes, g.stats.textures, g.stats.texels, g.stats.transfers);
            for (size_t p = 0; p < 2048; p++)
                if (vu.calls[p])
                    std::printf("  program %zX x%zu\n", p, vu.calls[p]);
            if (!out.empty())
                write_png(out, 640, 448, px.data());
        }
    }
    std::printf("%.2f ms\n", ms);
    return 0;
}
