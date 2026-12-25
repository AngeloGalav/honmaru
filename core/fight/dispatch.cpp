// The port dispatcher (fight/dispatch.h).

#include "fight/dispatch.h"

#include "base/rounding.h"

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstdio>
#include <utility>
#include <vector>

namespace t4r::fight {

namespace {
T4R_THREAD_LOCAL OutsideFn t_outside = nullptr;
T4R_THREAD_LOCAL u32 t_sp = 0x01FFFF00;
T4R_THREAD_LOCAL u32 t_skip = 0;
T4R_THREAD_LOCAL u32 t_port = 0; // the port being run
T4R_THREAD_LOCAL u32 t_watch = 0, t_seen = 0; // a word to report the writers of
T4R_THREAD_LOCAL std::vector<std::pair<u32, u32>> t_chain; // the ports being run and their frames, while watching

Ret no_outside(std::span<u8>, u32, const u32*, u32, const u32*, u32, u32) { return {}; }

// Float-result routines (f0). Ported or not: the adapters need it for both.
constexpr u32 kFloatResults[] = {
    0x1844D8, 0x189D18, 0x18A228, 0x18A750, 0x18AC68, 0x1A0D40, 0x1A1558, 0x1AF0F8, 0x1B1AC0, 0x1BAE50, 0x1BAE58,
    0x1D4450, 0x1D4498, 0x1D44E8, 0x1D4520, 0x1D4690, 0x1D4F78, 0x1D5EE0, 0x206AD8, 0x216688, 0x216768, 0x216788, 0x217050,
    0x2185D0,
    0x218670, 0x2481F8, 0x24F148,
    0x217050, 0x21CA58, 0x21CB00, 0x21CB58, 0x21CBC8, 0x21CC70, 0x21CDA8, 0x21CE48, 0x21D850, 0x21D9E0, 0x21E310,
    0x221938, 0x251940, 0x25B2E0, 0x269E78, 0x2976E0,
    0x297988, 0x297A70, 0x297A90, 0x297B30, 0x297C20,
    0x297CA8,
    0x297DA8, 0x297EA8, 0x297FD0, 0x298110, 0x298CE0, 0x299310, 0x29E670, 0x29F1E0,
};
} // namespace

namespace {
// Every routine asked for, by address: its port, what a call of it needs (so that a call reads one place, not the port's entry too), and
// whether its result is a float.
struct Known {
    u32 addr = 0;
    const Port* port = nullptr;
    PortFn fn = nullptr;
    u32 frame : 31 = 0, real : 1 = 0;
};
struct Table {
    static constexpr u32 kBits = 13;
    Known at[1u << kBits];
    static u32 slot(u32 addr) { return (addr >> 2) * 0x9E3779B1u >> (32 - kBits); }
    Known& find(u32 addr) {
        u32 k = slot(addr);
        while (at[k].addr && at[k].addr != addr)
            k = (k + 1) & ((1u << kBits) - 1);
        return at[k];
    }
    Table();
};
Table::Table() {
    const auto t = port_table();
    if (t.size() + std::size(kFloatResults) > std::size(at) / 2)
        std::abort();
    for (size_t i = 1; i < t.size(); i++)
        if (t[i].addr <= t[i - 1].addr) { // in order, so none is there twice
            std::fprintf(stderr, "dispatch table: 0x%X is out of order\n", t[i].addr);
            std::abort();
        }
    for (const Port& p : t)
        find(p.addr) = {p.addr, &p, p.fn, p.frame, p.result == Result::real};
    for (const u32 addr : kFloatResults) {
        Known& k = find(addr);
        k.addr = addr, k.real = 1;
    }
}
const Table& table() {
    static const Table all;
    return all;
}
const Known* s_at = nullptr; // the table once made, so that thousands of calls a frame need not ask
[[gnu::noinline, gnu::cold]] const Known* make_table() {
    const Known* at = table().at;
    std::atomic_ref(s_at).store(at, std::memory_order_release);
    return at;
}
inline const Known& known(u32 addr) {
    // Relaxed: what is read next is found through the pointer itself, which every processor here keeps in order; an acquire is a barrier
    // on a 32-bit ARM, at each call.
    const Known* at = std::atomic_ref(s_at).load(std::memory_order_relaxed);
    if (!at) [[unlikely]]
        at = make_table();
    u32 k = Table::slot(addr);
    while (at[k].addr && at[k].addr != addr)
        k = (k + 1) & ((1u << Table::kBits) - 1);
    return at[k];
}
} // namespace

const Port* find_port(u32 addr) { return known(addr).port; }

void dispatch_set_outside(OutsideFn outside) { t_outside = outside; }
void dispatch_set_sp(u32 sp) { t_sp = sp; }
u32 dispatch_sp() { return t_sp; }
void dispatch_skip(u32 addr) { t_skip = addr; }
bool dispatch_unwatched() { return !t_skip && !t_watch; }
void dispatch_watch(std::span<u8> ram, u32 word) {
    t_watch = word;
    t_seen = word ? rd32(ram, word) : 0;
}

namespace {
[[gnu::noinline]] Ret run_watched(const Port& p, Frame& fr) {
    t_chain.push_back({p.addr, fr.sp});
    const Ret r = p.fn(fr);
    if (t_watch != 0)
        if (const u32 v = rd32(fr.ram, t_watch); v != t_seen) {
            std::fprintf(stderr, "  %X: %08X -> %08X in %X %s(%X, %X, %X)\n", t_watch, t_seen, v, p.addr, p.name, fr.a[0], fr.a[1], fr.a[2]);
            for (const auto& [at, sp] : t_chain)
                std::fprintf(stderr, " %X@%X", at, sp);
            std::fprintf(stderr, "\n");
            t_seen = v;
        }
    t_chain.pop_back();
    return r;
}
} // namespace

Ret run_port(const Port& p, std::span<u8> ram, const u32 a[8], const u32 f[8], const u32 t[8], u32 frame_base) {
    const u32 saved = t_sp, port = t_port;
    t_sp = frame_base;
    t_port = p.addr;
    Frame fr{ram, a, f, t, frame_base};
    const Ret r = t_watch ? run_watched(p, fr) : p.fn(fr);
    t_sp = saved;
    t_port = port;
    return r;
}

namespace {
Ret run_known(const Known& to, std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, const u32 t[8]) {
    static constexpr u32 kNone[8] = {};
    // Filled by hand: thousands of calls a frame, most with a few of the first and none of the second.
    u32 aa[8], ff[8];
    aa[0] = 0, aa[1] = 0, aa[2] = 0, aa[3] = 0, aa[4] = 0, aa[5] = 0, aa[6] = 0, aa[7] = 0; // (a loop or `= {}` is a call of memset to the compiler)
    switch (n) {
    default: aa[7] = a[7]; [[fallthrough]];
    case 7: aa[6] = a[6]; [[fallthrough]];
    case 6: aa[5] = a[5]; [[fallthrough]];
    case 5: aa[4] = a[4]; [[fallthrough]];
    case 4: aa[3] = a[3]; [[fallthrough]];
    case 3: aa[2] = a[2]; [[fallthrough]];
    case 2: aa[1] = a[1]; [[fallthrough]];
    case 1: aa[0] = a[0]; [[fallthrough]];
    case 0: break;
    }
    if (nf)
        for (u32 i = 0; i < 8; i++)
            ff[i] = i < nf ? f[i] : 0;
    const u32* const fs = nf ? ff : kNone;
    if (const Port* p = to.port; p && addr != t_skip) {
        const Ret r = run_port(*p, ram, aa, fs, t, t_sp - p->frame);
        if (!r.declined)
            return r;
    }
    return (t_outside ? t_outside : no_outside)(ram, addr, aa, n, fs, nf, t_sp);
}
} // namespace

Ret dispatch(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, const u32 t[8]) {
    const ee::Chopping chopping; // the way in from outside the game's code
    return run_known(known(addr), ram, addr, a, n, f, nf, t);
}

bool returns_float(u32 addr) { return known(addr).real; }

u32 hook_call(std::span<u8> ram, u32 addr, const u32* a, u32 n) { return hook_call_f(ram, addr, a, n, nullptr, 0); }

u32 hook_call_f(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) {
    const Known& to = known(addr);
    if (to.fn && !nf && n <= 4 && !(t_skip | t_watch)) [[likely]] { // what run_known and run_port do, for nearly every call
        static constexpr u32 kNone[8] = {};
        u32 aa[8];
        aa[0] = n > 0 ? a[0] : 0, aa[1] = n > 1 ? a[1] : 0, aa[2] = n > 2 ? a[2] : 0, aa[3] = n > 3 ? a[3] : 0;
        aa[4] = 0, aa[5] = 0, aa[6] = 0, aa[7] = 0;
        const u32 saved = t_sp, port = t_port;
        Frame fr{ram, aa, kNone, nullptr, saved - to.frame};
        t_sp = fr.sp, t_port = addr;
        const Ret r = to.fn(fr);
        t_sp = saved, t_port = port;
        if (!r.declined) [[likely]]
            return u32(to.real ? r.f0 : r.v0);
        const Ret o = (t_outside ? t_outside : no_outside)(ram, addr, aa, n, kNone, 0, saved);
        return u32(to.real ? o.f0 : o.v0);
    }
    const Ret r = run_known(to, ram, addr, a, n, f, nf, nullptr);
    return u32(to.real ? r.f0 : r.v0);
}

// The frame of a routine that the port of another runs as a plain call (fight_tick's): `from` says whose call this is.
u32 hook_call_from(std::span<u8> ram, u32 from, u32 addr, const u32* a, u32 n) {
    if (from == t_port)
        return hook_call(ram, addr, a, n);
    const u32 saved = t_sp;
    if (t_port == 0x1DFE80 || t_port == 0x19AA48) // 0x1DFE80 -> 0x19AA48 (0x20) -> these
        t_sp -= (t_port == 0x1DFE80 ? 0x20 : 0) +
                (from == 0x19A460 ? 0x80 : from == 0x19A3E8 ? 0x40 : from == 0x19A7B0 ? 0x50 : from == 0x19A790 ? 0x10 : 0);
    const u32 r = hook_call(ram, addr, a, n);
    t_sp = saved;
    return r;
}

} // namespace t4r::fight
