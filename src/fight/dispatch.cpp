// The port dispatcher (fight/dispatch.h).

#include "fight/dispatch.h"

#include <algorithm>

namespace t4r::fight {

namespace {
thread_local OutsideFn t_outside = nullptr;
thread_local u32 t_sp = 0x01FFFF00;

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

const Port* find_port(u32 addr) {
    const auto t = port_table();
    const auto it = std::lower_bound(t.begin(), t.end(), addr, [](const Port& p, u32 a) { return p.addr < a; });
    return it != t.end() && it->addr == addr ? &*it : nullptr;
}

void dispatch_set_outside(OutsideFn outside) { t_outside = outside; }
void dispatch_set_sp(u32 sp) { t_sp = sp; }
u32 dispatch_sp() { return t_sp; }

Ret run_port(const Port& p, std::span<u8> ram, const u32 a[8], const u32 f[8], const u32 t[8], u32 frame_base) {
    const u32 saved = t_sp;
    t_sp = frame_base;
    Frame fr{ram, a, f, t, frame_base};
    const Ret r = p.fn(fr);
    t_sp = saved;
    return r;
}

Ret dispatch(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf, const u32 t[8]) {
    u32 aa[8] = {}, ff[8] = {};
    for (u32 i = 0; i < n && i < 8; i++)
        aa[i] = a[i];
    for (u32 i = 0; i < nf && i < 8; i++)
        ff[i] = f[i];
    if (const Port* p = find_port(addr)) {
        const Ret r = run_port(*p, ram, aa, ff, t, t_sp - p->frame);
        if (!r.declined)
            return r;
    }
    return (t_outside ? t_outside : no_outside)(ram, addr, aa, n, ff, nf, t_sp);
}

bool returns_float(u32 addr) {
    return std::find(std::begin(kFloatResults), std::end(kFloatResults), addr) != std::end(kFloatResults);
}

u32 hook_call(std::span<u8> ram, u32 addr, const u32* a, u32 n) {
    const Ret r = dispatch(ram, addr, a, n);
    return u32(returns_float(addr) ? r.f0 : r.v0);
}

u32 hook_call_f(std::span<u8> ram, u32 addr, const u32* a, u32 n, const u32* f, u32 nf) {
    const Ret r = dispatch(ram, addr, a, n, f, nf);
    return u32(returns_float(addr) ? r.f0 : r.v0);
}

u32 hook_call_from(std::span<u8> ram, u32, u32 addr, const u32* a, u32 n) { return hook_call(ram, addr, a, n); }

} // namespace t4r::fight
