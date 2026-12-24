// Differential test harness entry point. Adapted from GT3 Revisited's tools/diffharness/main.cpp (MIT, see
// THIRD-PARTY-NOTICES.md): GT3's program versions, locator and disc classes replaced by program.h.

#include "asm.h"
#include "fight/real.h"
#include "harness.h"
#include "program.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>

using namespace t4r;
using namespace t4r::diff;

namespace {

std::string hex32(u32 v) {
    char b[12];
    std::snprintf(b, sizeof b, "%08X", v);
    return b;
}

int probe(Ee& ee, const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "r");
    if (!f) {
        std::fprintf(stderr, "cannot open %s\n", path.c_str());
        return 2;
    }
    std::map<std::string, int> tally;
    std::map<std::string, std::string> example;
    char line[512];
    int total = 0;
    while (std::fgets(line, sizeof line, f)) {
        unsigned start = 0, end = 0, size = 0, ncallers = 0, ncalls = 0;
        char name[256], lib[64];
        if (std::sscanf(line, "%x\t%x\t%u\t%255s\t", &start, &end, &size, name) != 4) continue;
        // columns 5-7: lib (may be empty), ncallers, ncalls
        const char* p = line;
        for (int col = 0; col < 4 && p; ++col) p = std::strchr(p, '\t') ? std::strchr(p, '\t') + 1 : nullptr;
        if (!p) continue;
        lib[0] = 0;
        if (*p != '\t') std::sscanf(p, "%63[^\t]", lib);
        p = std::strchr(p, '\t');
        if (!p || std::sscanf(p + 1, "%u\t%u", &ncallers, &ncalls) != 2 || ncalls != 0 || size > 8192) continue;
        ee.reset();
        u32 buf = ee.alloc(0x10000);
        std::vector<Arg> args;
        for (int i = 0; i < 8; ++i) args.push_back(Arg::ptr(buf + 0x1000 * u32(i)));
        for (int i = 0; i < 8; ++i) args.push_back(Arg::flt(1.0f));
        std::string key;
        try {
            ee.call(start, args, 200000);
            key = "returned";
        } catch (const EeTrap& e) {
            std::string w = e.what();
            if (e.kind == TrapKind::Unimplemented) key = "unimplemented " + w.substr(w.find(": ") + 2, 40);
            else key = w.substr(0, w.find(" at pc"));
            if (!example.count(key)) example[key] = std::string(name) + " " + hex32(e.pc);
        } catch (const std::exception& e) {
            key = std::string("exception ") + e.what();
        }
        ++tally[key];
        ++total;
    }
    std::fclose(f);
    std::printf("%d leaf functions probed\n", total);
    for (auto& [k, n] : tally) std::printf("%6d  %s%s\n", n, k.c_str(), example.count(k) ? ("   e.g. " + example[k]).c_str() : "");
    return 0;
}

void usage() {
    std::fprintf(stderr,
                 "usage: t4r_diffharness <disc.iso | SLUS_203.28> [filter] [--iters N] [--seed S] [--verbose]\n"
                 "       t4r_diffharness <disc> --call <hexaddr> [i:N | f:X | s:TEXT]... [--trace]\n"
                 "             [--load <file>@<hexaddr>]... [--dump <hexaddr>:<len>[@<file>]]... [--watch <hexaddr>]\n"
                 "             [--stub <hexaddr>[=<v0>]]... [--stop <hexaddr>]... [--hits <hexaddr>]... [--budget N]\n"
                 "         --stub: the function at hexaddr returns v0 (default 0) without running; v0,v1,... picks by $a0;\n"
                 "         --stop: the call ends cleanly when execution reaches hexaddr;\n"
                 "         --hits: print each time execution reaches hexaddr (pc, $ra, a0, a1);\n"
                 "         --budget: instruction limit (default 10000000); --syscall-nop: syscalls return 0\n"
                 "       t4r_diffharness <disc> --probe <functions.tsv>   (tools/re output)\n"
                 "       t4r_diffharness --selftest [filter]\n"
                 "       t4r_diffharness --list\n");
}

// --load file@addr / --dump addr:len[@file] payloads for --call.
struct LoadSpec {
    std::string path;
    u32 addr;
};
struct DumpSpec {
    u32 addr, len;
    std::string path; // empty: hex dump to stdout
};

} // namespace

namespace t4r::diff {
int float_check(const char* library, long millions); // float_check.cpp
}

int main(int argc, char** argv) {
    fight::exact_picture = true; // the original is what the ports are compared with
    if ((argc == 3 || argc == 4) && std::string(argv[1]) == "--float-check")
        return t4r::diff::float_check(argv[2], argc == 4 ? std::atol(argv[3]) : 100);
    std::string disc, filter, call_addr, probe_file;
    std::vector<std::string> call_args;
    std::vector<LoadSpec> loads;
    std::vector<DumpSpec> dumps;
    u32 watch_addr = 0;
    std::vector<std::pair<u32, std::vector<u64>>> stubs;
    std::vector<u32> stops, hits;
    u64 budget = 10'000'000;
    bool syscall_nop = false;
    double iter_scale = 1.0;
    u64 seed = 12345;
    bool selftest = false, list = false, verbose = false, trace = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--iters" && i + 1 < argc) iter_scale = std::atof(argv[++i]);
        else if (a == "--seed" && i + 1 < argc) seed = std::strtoull(argv[++i], nullptr, 0);
        else if (a == "--selftest") selftest = true;
        else if (a == "--list") list = true;
        else if (a == "--verbose" || a == "-v") verbose = true;
        else if (a == "--trace") trace = true;
        else if (a == "--call" && i + 1 < argc) call_addr = argv[++i];
        else if (a == "--probe" && i + 1 < argc) probe_file = argv[++i];
        else if (a == "--load" && i + 1 < argc) {
            std::string spec = argv[++i];
            size_t at = spec.rfind('@');
            if (at == std::string::npos) { std::fprintf(stderr, "--load wants file@addr\n"); return 2; }
            loads.push_back({spec.substr(0, at), u32(std::strtoul(spec.c_str() + at + 1, nullptr, 16))});
        } else if (a == "--dump" && i + 1 < argc) {
            std::string spec = argv[++i];
            DumpSpec d;
            size_t colon = spec.find(':');
            size_t at = spec.rfind('@');
            if (colon == std::string::npos) { std::fprintf(stderr, "--dump wants addr:len[@file]\n"); return 2; }
            d.addr = u32(std::strtoul(spec.c_str(), nullptr, 16));
            d.len = u32(std::strtoul(spec.c_str() + colon + 1, nullptr, 16));
            if (at != std::string::npos && at > colon) d.path = spec.substr(at + 1);
            dumps.push_back(d);
        } else if (a == "--stub" && i + 1 < argc) {
            std::string spec = argv[++i];
            size_t eq = spec.find('=');
            std::vector<u64> vals;
            for (size_t at = eq; at != std::string::npos; at = spec.find(',', at + 1))
                vals.push_back(u64(std::strtoll(spec.c_str() + at + 1, nullptr, 0)));
            if (vals.empty()) vals.push_back(0);
            stubs.push_back({u32(std::strtoul(spec.c_str(), nullptr, 16)), vals});
        } else if (a == "--stop" && i + 1 < argc) stops.push_back(u32(std::strtoul(argv[++i], nullptr, 16)));
        else if (a == "--hits" && i + 1 < argc) hits.push_back(u32(std::strtoul(argv[++i], nullptr, 16)));
        else if (a == "--syscall-nop") syscall_nop = true;
        else if (a == "--budget" && i + 1 < argc) budget = std::strtoull(argv[++i], nullptr, 0);
        else if (a == "--watch" && i + 1 < argc) watch_addr = u32(std::strtoul(argv[++i], nullptr, 16));
        else if (!call_addr.empty()) call_args.push_back(a);
        else if (a == "-h" || a == "--help") { usage(); return 0; }
        else if (disc.empty() && !selftest) disc = a;
        else filter = a;
    }
    if (list) {
        for (const DiffTest& t : registry())
            std::printf("%-28s %s%s\n", t.name, t.description, t.needs_disc ? "" : " [no disc]");
        return 0;
    }
    if (!selftest && disc.empty()) { usage(); return 2; }
    if (!disc.empty())
        setenv("T4R_DISC", disc.c_str(), 0); // for the tests that read files of the disc

    LoadedProgram prog;
    if (!selftest) {
        try {
            prog = load_program_file(disc);
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s: %s\n", disc.c_str(), e.what());
            return 2;
        }
        const ProgramInfo& p = prog.info;
        std::printf("program: %s load %08X entry %08X text_end %08X bss %08X-%08X gp %08X\n", p.source.c_str(), p.load,
                    p.entry, p.text_end, p.bss_start, p.bss_end, p.gp);
    }
    auto ee = std::make_unique<Ee>();
    auto load = [&] {
        const ProgramInfo& p = prog.info;
        ee->load_program(prog.image, p.load, p.text_end, p.bss_start, p.bss_end, p.gp);
    };
    if (!probe_file.empty()) {
        load();
        return probe(*ee, probe_file);
    }
    if (!call_addr.empty()) {
        load();
        ee->trace = trace;
        ee->watch = watch_addr;
        ee->syscall_nop = syscall_nop;
        for (const LoadSpec& l : loads) {
            std::FILE* f = std::fopen(l.path.c_str(), "rb");
            if (!f) {
                std::fprintf(stderr, "cannot open %s\n", l.path.c_str());
                return 2;
            }
            std::fseek(f, 0, SEEK_END);
            long n = std::ftell(f);
            std::fseek(f, 0, SEEK_SET);
            std::vector<u8> buf;
            buf.resize(size_t(n)); // not buf{n}: that is a one-element initializer_list
            if (n > 0 && std::fread(buf.data(), 1, size_t(n), f) != size_t(n)) {
                std::fprintf(stderr, "short read %s\n", l.path.c_str());
                std::fclose(f);
                return 2;
            }
            std::fclose(f);
            ee->write_bytes(l.addr, ByteSpan(buf.data(), size_t(n)));
            std::printf("loaded %s (%ld bytes) at %08X\n", l.path.c_str(), n, l.addr);
        }
        std::vector<Arg> args;
        for (const std::string& a : call_args) {
            if (a.rfind("i:", 0) == 0) args.push_back(Arg::integer(std::strtoll(a.c_str() + 2, nullptr, 0)));
            else if (a.rfind("f:", 0) == 0) args.push_back(Arg::flt(std::strtof(a.c_str() + 2, nullptr)));
            else if (a.rfind("b:", 0) == 0) args.push_back(Arg::fbits(u32(std::strtoul(a.c_str() + 2, nullptr, 16))));
            else if (a.rfind("s:", 0) == 0) args.push_back(Arg::ptr(ee->alloc_cstr(a.substr(2))));
            else { std::fprintf(stderr, "bad argument %s (use i:N, f:X, b:HEXBITS or s:TEXT)\n", a.c_str()); return 2; }
        }
        for (auto& [at, vals] : stubs)
            ee->hle(at, [vals = vals](Ee& e) { e.set_v0(vals[e.a(0) < vals.size() ? e.a(0) : 0]); }, "stub");
        for (u32 at : stops)
            ee->hle(at, [](Ee& e) {
                std::printf("stop at %08X ($ra %08X)\n", e.cur_pc, e.g32(31));
                e.gpr[31].lo = Ee::kReturnAddr; // the HLE return lands on the call's sentinel
            }, "stop");
        for (u32 at : hits)
            ee->add_probe(at, [](Ee& e) {
                std::printf("hit %08X ($ra %08X) a0=%08X a1=%08X icount=%llu\n", e.cur_pc, e.g32(31), e.g32(4),
                            e.g32(5), (unsigned long long)e.icount);
            });
        bool call_ok = true;
        try {
            CallResult r = ee->call(u32(std::strtoul(call_addr.c_str(), nullptr, 16)), args, budget);
            std::printf("v0=%s v1=%s f0=%s (%llu instructions)\n", hex128(r.v0).c_str(), hex128(r.v1).c_str(),
                        hexf(r.f0).c_str(), (unsigned long long)r.instructions);
        } catch (const std::exception& e) {
            std::printf("%s\n", e.what());
            std::printf("call stack:");
            for (u32 f : ee->call_stack) std::printf(" %08X", f);
            std::printf("\n");
            call_ok = false; // dump what we got anyway
        }
        for (const DumpSpec& d : dumps) {
            std::vector<u8> buf;
            buf.resize(size_t(d.len));
            ee->read_bytes(d.addr, buf.data(), d.len);
            if (d.path.empty()) {
                std::printf("dump %08X:%X\n", d.addr, d.len);
                for (u32 o = 0; o + 16 <= d.len; o += 16) {
                    std::printf("%08X", d.addr + o);
                    for (u32 j = 0; j < 16; j++) std::printf(" %02x", buf[o + j]);
                    std::printf("\n");
                }
            } else {
                std::FILE* f = std::fopen(d.path.c_str(), "wb");
                std::fwrite(buf.data(), 1, buf.size(), f);
                std::fclose(f);
                std::printf("dumped %08X:%X -> %s\n", d.addr, d.len, d.path.c_str());
            }
        }
        return call_ok ? 0 : 1;
    }
    bool program_loaded = false;
    int failed = 0, passed = 0;
    for (const DiffTest& t : registry()) {
        if (selftest == t.needs_disc) continue; // --selftest runs only self tests, a disc run only diff tests
        if (!filter.empty()) { // substrings, comma-separated: any one selects the test
            bool hit = false;
            for (size_t at = 0; at <= filter.size() && !hit;) {
                const size_t end = std::min(filter.find(',', at), filter.size());
                hit = std::string(t.name).find(filter.substr(at, end - at)) != std::string::npos;
                at = end + 1;
            }
            if (!hit) continue;
        }
        ee->clear_hle(); // hooks a previous test installed may capture its locals
        DiffContext ctx(*ee, seed);
        ctx.iterations = std::max(1, int(1000 * iter_scale));
        ctx.verbose = verbose;
        if (t.needs_disc) {
            ctx.program = &prog.info;
            if (!program_loaded) { load(); program_loaded = true; }
            ee->protect_text = true;
            ee->clear_allowed_calls();
            ee->reset();
        } else {
            self_test_setup(*ee);
            program_loaded = false;
        }
        auto t0 = std::chrono::steady_clock::now();
        std::string trap;
        try {
            t.fn(ctx);
        } catch (const EeTrap& e) {
            trap = e.what();
        } catch (const std::exception& e) {
            trap = std::string("exception: ") + e.what();
        }
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        bool ok = trap.empty() && ctx.stats.mismatches == 0;
        ok ? ++passed : ++failed;
        std::printf("%-4s %-30s %7llu samples %5llu mismatches  max_abs %-10.4g max_rel %-10.4g %7.1f ms\n",
                    ok ? "PASS" : "FAIL", t.name, (unsigned long long)ctx.stats.samples,
                    (unsigned long long)ctx.stats.mismatches, ctx.stats.max_abs, ctx.stats.max_rel, ms);
        if (!trap.empty()) std::printf("     TRAP: %s\n", trap.c_str());
        for (const std::string& n : ctx.notes) std::printf("     note: %s\n", n.c_str());
        for (const std::string& ex : ctx.stats.examples) std::printf("     %s\n", ex.c_str());
        if (!ctx.stats.worst.empty() && (verbose || !ok)) std::printf("     worst: %s\n", ctx.stats.worst.c_str());
    }
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
