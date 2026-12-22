// t4r_gsreplay: draws the display list a PCSX2 save state holds, through the engine's own VIF1 and GS and
// either the VU1 interpreter (the reference) or the engine's native programs.
//   t4r_gsreplay <dir> [--tag hex] [--out png] [--fb hex] [--time n] [--trace]
// <dir>: the save state's files (eeMemory.bin, Scratchpad.bin, vu1Memory.bin, vu1MicroMem.bin, GS.bin,
// "PCSX2 Internal Structures.dat"), unzipped by the developer into build/.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "app/png.h"
#include "gs/geometry.h"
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

// What a chain sends down PATH1, to compare the engine's programs with the interpreter's: a line per place of a strip, only
// what the GS keeps.
struct Kick {
    u32 pc;
    std::vector<std::array<u32, 8>> v; // s t q, colour, x y z, the last word
    bool operator==(const Kick&) const = default;
};
struct Log {
    std::vector<Kick> all;
    void add(const u8* mem, u32 pc, u32 q) {
        Kick k{pc, {}};
        for (int guard = 0; guard < 1024; guard++) {
            const u8* t = mem + (q & 1023) * 16;
            const u64 lo = rd64(std::span(t, 16), 0), regs = rd64(std::span(t, 16), 8);
            const u32 n = u32(lo & 0x7FFF), flg = u32(lo >> 58 & 3), nreg = u32(lo >> 60) ? u32(lo >> 60) : 16;
            k.v.push_back({u32(lo), u32(lo >> 32), u32(regs), u32(regs >> 32)});
            q++;
            if (flg == 0) {
                std::array<u32, 8> row{};
                const bool fog = lo >> 46 & 1 && lo >> 47 >> 5 & 1;
                u32 place = 0;
                for (u32 j = 0; j < n * nreg; j++, q++) {
                    const u32 r = u32(regs >> (j % nreg * 4) & 15);
                    std::array<u32, 4> x;
                    std::memcpy(x.data(), mem + (q & 1023) * 16, 16);
                    if (r == 2) row[0] = x[0], row[1] = x[1], row[2] = x[2];
                    else if (r == 1) row[3] = (x[0] & 255) | (x[1] & 255) << 8 | (x[2] & 255) << 16 | x[3] << 24;
                    else if (r == 4 || r == 5) {
                        row[4] = x[0] & 0xFFFF, row[5] = x[1] & 0xFFFF, row[6] = r == 4 ? x[2] >> 4 & 0xFFFFFF : x[2];
                        row[7] = (r == 4 && fog ? x[3] & 0xFF0 : 0) | (x[3] & 0x8000);
                        const u32 kind = u32(lo >> 47 & 7);
                        if (((kind == 4 || kind == 5) && place < 2) || (kind == 6 && place % 2 == 0))
                            row[7] &= ~0x8000u; // draws nothing either way
                        place++;
                        k.v.push_back(row);
                    } else k.v.push_back({r, x[0], x[1], x[2], x[3]});
                }
                if (lo >> 46 & 1 && (lo >> 47 & 7) == 4) { // the texture of a place no drawn triangle has
                    const size_t from = k.v.size() - place;
                    for (u32 j = 0; j < place; j++) {
                        bool used = false;
                        for (u32 t = std::max(j, 2u); t < std::min(j + 3, place); t++)
                            used |= !(k.v[from + t][7] & 0x8000);
                        if (!used)
                            k.v[from + j][0] = k.v[from + j][1] = 0;
                    }
                }
            } else {
                for (u32 j = 0; j < (flg == 1 ? (n * nreg + 1) / 2 : n); j++, q++)
                    k.v.push_back({rd32(std::span(mem, 16384), (q & 1023) * 16)});
            }
            if (lo & 0x8000)
                break;
        }
        all.push_back(std::move(k));
    }
};
template <class Base> struct Logged : Base {
    using Base::Base;
    Log* log = nullptr;
    u32 pc = 0;
    size_t samples = 0;
    void run(u32 at) override { pc = at; Base::run(at); }
    void xgkick(u32 q) override {
        if (log)
            log->add(this->mem, pc, q);
        Base::xgkick(q);
    }
};
int compare(const Log& a, const Log& b) {
    size_t bad = 0, shown = 0;
    std::vector<size_t> n(2048), wrong(2048);
    for (size_t k = 0; k < std::min(a.all.size(), b.all.size()); k++) {
        const Kick &x = a.all[k], &y = b.all[k];
        n[x.pc & 2047]++;
        if (x.v == y.v)
            continue;
        bad++, wrong[x.pc & 2047]++;
        if (wrong[x.pc & 2047] > 2 || shown++ > 12)
            continue;
        size_t j = 0;
        while (j < std::min(x.v.size(), y.v.size()) && x.v[j] == y.v[j])
            j++;
        std::printf("kick %zu program %X, line %zu of %zu / %zu:\n", k, x.pc, j, x.v.size(), y.v.size());
        if (j < x.v.size() && j < y.v.size())
            for (const auto* r : {&x.v[j], &y.v[j]})
                std::printf("  %08X %08X %08X  %08X  %04X %04X %06X  %04X\n", (*r)[0], (*r)[1], (*r)[2], (*r)[3], (*r)[4], (*r)[5], (*r)[6], (*r)[7]);
    }
    for (size_t p = 0; p < 2048; p++)
        if (n[p])
            std::printf("  program %zX: %zu packets, %zu differ\n", p, n[p], wrong[p]);
    std::printf("%s: %zu packets (%zu), %zu differ\n", bad || a.all.size() != b.all.size() ? "FAIL" : "PASS", a.all.size(), b.all.size(), bad);
    return bad || a.all.size() != b.all.size();
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: t4r_gsreplay <dir> [--tag hex]... [--out png] [--fb hex] [--time n] [--with interpreter|engine|both]\n");
        return 2;
    }
    const std::string dir = std::string(argv[1]) + "/";
    std::vector<u32> tags;
    std::string out;
    int fb = -1, reps = 1, threads = 0;
    std::string with = "interpreter";
    bool blank = false; // the GS as if nothing had been sent before
    for (int i = 2; i + 1 < argc; i += 2) {
        const std::string a = argv[i];
        if (a == "--tag") tags.push_back(u32(std::strtoul(argv[i + 1], nullptr, 16)));
        if (a == "--out") out = argv[i + 1];
        if (a == "--fb") fb = int(std::strtol(argv[i + 1], nullptr, 16));
        if (a == "--time") reps = std::atoi(argv[i + 1]);
        if (a == "--with") with = argv[i + 1]; // interpreter, engine, or both: the two compared
        if (a == "--blank") blank = std::atoi(argv[i + 1]) != 0;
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
    if (with == "both") {
        Log a, b;
        gs::Gs g(threads);
        gs_state(g, gsb);
        Logged<Vu1Interp> one(g);
        one.load(code, vmem, in.data() + 0x3CA0), one.log = &a;
        Logged<gs::Geometry> two(g);
        std::memcpy(two.mem, vmem.data(), sizeof two.mem), two.log = &b;
        for (u32 t : tags)
            one.chain(ee, sp, t), two.chain(ee, sp, t);
        return compare(a, b);
    }
    double ms = 0;
    for (int k = 0; k < reps; k++) {
        gs::Gs g(threads);
        if (!blank && !gs_state(g, gsb)) {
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
        Vu1Interp interp(g);
        interp.load(code, vmem, in.data() + 0x3CA0);
        gs::Geometry engine(g);
        std::memcpy(engine.mem, vmem.data(), sizeof engine.mem);
        gs::Vif1& vu = with == "engine" ? static_cast<gs::Vif1&>(engine) : interp;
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
                if (interp.calls[p])
                    std::printf("  program %zX x%zu\n", p, interp.calls[p]);
            if (!out.empty())
                write_png(out, 640, 448, px.data());
        }
    }
    std::printf("%.2f ms\n", ms);
    return 0;
}
