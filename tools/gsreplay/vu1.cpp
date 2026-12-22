#include "vu1.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "base/ee_float.h"

namespace t4r {

namespace {
inline float f_of(u32 b) {
    const u32 e = b >> 23 & 255;
    if (e == 0)
        b &= 0x80000000;
    else if (e == 255)
        b = (b & 0x80000000) | 0x7F7FFFFF;
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
inline u32 b_bits(float f) {
    u32 b;
    std::memcpy(&b, &f, 4);
    return b;
}
inline u32 b_of(double x) { // towards zero, no denormals, no infinities
    if (x != x)
        return 0x7F7FFFFF;
    float f = float(x);
    u32 b;
    std::memcpy(&b, &f, 4);
    if ((b & 0x7F800000) == 0x7F800000)
        return (b & 0x80000000) | 0x7F7FFFFF;
    if (std::fabs(double(f)) > std::fabs(x))
        b--;
    if ((b & 0x7F800000) == 0)
        b &= 0x80000000;
    return b;
}
// a + b in double loses bits when the exponents are far apart; the sticky part decides the rounding.
inline u32 add_z(float a, float b) {
    const double x = double(a), y = double(b), s = x + y;
    const double bb = s - x, err = (x - (s - bb)) + (y - bb);
    double r = s;
    if (err != 0 && float(s) == s) // exactly a float after rounding: step towards zero if the error points there
        if ((s > 0) != (err > 0))
            r = std::nextafter(s, 0.0);
    return b_of(r);
}
struct Pend { long t; u32 v; };
} // namespace

void Vu1Interp::load(std::span<const u8> code, std::span<const u8> data, const u8* regs) {
    std::memcpy(code_, code.data(), std::min(code.size(), sizeof code_));
    std::memcpy(mem, data.data(), std::min(data.size(), sizeof mem));
    if (regs) {
        std::memcpy(vf, regs, 512);
        for (int r = 0; r < 16; r++)
            std::memcpy(&vi[r], regs + 512 + 16 * r, 2);
        std::memcpy(&i, regs + 512 + 16 * 21, 4);
    }
    vf[0][0] = vf[0][1] = vf[0][2] = 0, vf[0][3] = 0x3F800000;
}

void Vu1Interp::micro(u32 addr, const u8* code, u32 pairs) {
    for (u32 k = 0; k < pairs; k++)
        std::memcpy(code_ + ((addr + k) & 2047) * 8, code + 8 * k, 8);
}

void Vu1Interp::run(u32 pc) {
    calls[pc & 2047]++;
    long cyc = 0;
    long ready[32][4]{};
    // Flag pipelines: values visible four cycles after their instruction.
    struct Flag { long t; u32 v; };
    Flag mac[8]{}, clips[8]{};
    int nmac = 0, nclip = 0;
    for (auto& f : mac) f.t = -100;
    u32 clip_base = clip;
    Pend qp{-1, 0}, pp{-1, 0};
    auto settle = [&] {
        if (qp.t >= 0 && qp.t <= cyc) q = qp.v, qp.t = -1;
        if (pp.t >= 0 && pp.t <= cyc) p = pp.v, pp.t = -1;
    };
    auto mac_now = [&] {
        u32 v = 0;
        long best = -1000;
        for (const Flag& f : mac)
            if (f.t <= cyc && f.t >= best) best = f.t, v = f.v;
        return v;
    };
    auto clip_now = [&] {
        while (nclip && clips[0].t <= cyc) {
            clip_base = (clip_base << 6 | clips[0].v) & 0xFFFFFF;
            for (int k = 1; k < nclip; k++) clips[k - 1] = clips[k];
            nclip--;
        }
        return clip_base;
    };
    auto need = [&](u32 r, u32 d) {
        if (r)
            for (int k = 0; k < 4; k++)
                if (d >> (3 - k) & 1) cyc = std::max(cyc, ready[r][k]);
    };
    bool end = false;
    int delay = -1;
    for (long guard = 0; guard < 4000000; guard++) {
        u32 lw, uw;
        std::memcpy(&lw, code_ + (pc & 2047) * 8, 4);
        std::memcpy(&uw, code_ + (pc & 2047) * 8 + 4, 4);
        const u32 ud = uw >> 21 & 15, ut = uw >> 16 & 31, us = uw >> 11 & 31, ufd = uw >> 6 & 31, ubc = uw & 3, uop = uw & 63;
        const bool ibit = uw >> 31;
        const u32 ld = lw >> 21 & 15, lt = lw >> 16 & 31, ls = lw >> 11 & 31, lfd = lw >> 6 & 31;
        const s32 imm11 = s32(lw << 21) >> 21;
        const u32 imm15 = (lw >> 10 & 0x7800) | (lw & 0x7FF);
        const u32 lop = lw >> 25;
        const u32 fsf = lw >> 21 & 3, ftf = lw >> 23 & 3;
        const bool nop_u = uop >= 0x3C && ((uw >> 6 & 31) << 2 | ubc) == 0x2F;
        // ---- stalls
        if (!nop_u) {
            const bool special = uop >= 0x3C;
            const u32 sp = (uw >> 6 & 31) << 2 | ubc;
            need(us, 15);
            if (!special) {
                if (uop < 0x1C) need(ut, 8u >> ubc);
                else if (uop >= 0x28) need(ut, 15);
            } else if (sp < 0x10 || (sp >= 0x18 && sp < 0x1C)) need(ut, 8u >> ubc);
            else if (sp == 0x1F) need(ut, 1);
            else if (sp >= 0x28 && sp != 0x2F) need(ut, 15);
        }
        const u32 lsp = (lw >> 6 & 31) << 2 | (lw & 3);
        const bool l40 = !ibit && lop == 0x40, l40sp = l40 && (lw & 63) >= 0x3C;
        const bool lnop = lw == 0x8000033C;
        if (!ibit && !lnop) {
            if (lop == 0x01) need(ls, 15);
            if (l40sp) {
                if (lsp == 0x35 || lsp == 0x37 || lsp == 0x30 || lsp == 0x31 || lsp == 0x3C || (lsp >= 0x70 && lsp <= 0x76)) need(ls, 15);
                if (lsp == 0x38 || lsp == 0x3A) need(ls, 8u >> fsf), need(lt, 8u >> ftf);
                if (lsp == 0x39) need(lt, 8u >> ftf);
                if (lsp >= 0x78 && lsp <= 0x7E && lsp != 0x7B) need(ls, 8u >> fsf);
                if ((lsp >= 0x38 && lsp <= 0x3B) && qp.t >= 0) cyc = std::max(cyc, qp.t);
                if (lsp >= 0x70 && lsp <= 0x7E && pp.t >= 0) cyc = std::max(cyc, pp.t);
            }
        }
        settle();
        // ---- upper
        u32 out[4]{}, dest = 0, dreg = 0;
        bool to_acc = false, wr = false, setmac = false;
        u32 cj = 0;
        bool do_clip = false;
        if (!nop_u) {
            float a[4], b[4];
            for (int k = 0; k < 4; k++) a[k] = f_of(vf[us][k]);
            int op = -1; // 0 add 1 sub 2 madd 3 msub 4 max 5 min 6 mul
            auto bcast = [&](float x) { b[0] = b[1] = b[2] = b[3] = x; };
            auto vec = [&] { for (int k = 0; k < 4; k++) b[k] = f_of(vf[ut][k]); };
            dest = ud;
            const u32 sp = (uw >> 6 & 31) << 2 | ubc;
            bool opm = false, opma = false;
            if (uop < 0x1C) bcast(f_of(vf[ut][ubc])), op = int(uop >> 2), dreg = ufd;
            else if (uop < 0x3C) {
                dreg = ufd;
                static constexpr int k[0x20] = {6, 4, 6, 5, 0, 2, 0, 2, 1, 3, 1, 3, 0, 2, 6, 4, 1, 3, -2, 5};
                op = k[uop - 0x1C];
                if (uop == 0x1C || uop == 0x20 || uop == 0x21 || uop == 0x24 || uop == 0x25) bcast(f_of(q));
                else if (uop < 0x28) bcast(f_of(i));
                else vec();
                if (uop == 0x2E) opm = true;
            } else {
                to_acc = true;
                if (sp < 0x10) bcast(f_of(vf[ut][ubc])), op = int(sp >> 2);
                else if (sp >= 0x18 && sp < 0x1C) bcast(f_of(vf[ut][ubc])), op = 6;
                else if (sp >= 0x10 && sp < 0x18) { // conversions
                    static constexpr int sh[4] = {0, 4, 12, 15};
                    to_acc = false, wr = true, dreg = ut;
                    for (int k = 0; k < 4; k++) {
                        if (sp < 0x14) out[k] = b_of(double(s32(vf[us][k])) / double(1 << sh[sp & 3]));
                        else {
                            const double v = double(a[k]) * double(1 << sh[sp & 3]);
                            out[k] = v >= 2147483647.0 ? 0x7FFFFFFFu : v <= -2147483648.0 ? 0x80000000u : u32(s32(v));
                        }
                    }
                } else if (sp == 0x1D) {
                    to_acc = false, wr = true, dreg = ut;
                    for (int k = 0; k < 4; k++) out[k] = b_of(std::fabs(a[k]));
                } else if (sp == 0x1F) {
                    to_acc = false, do_clip = true;
                    const float w = std::fabs(f_of(vf[ut][3]));
                    for (int k = 0; k < 3; k++) cj |= u32(a[k] > w) << (2 * k) | u32(a[k] < -w) << (2 * k + 1);
                } else if (sp == 0x1C) bcast(f_of(q)), op = 6;
                else if (sp == 0x1E) bcast(f_of(i)), op = 6;
                else if (sp >= 0x20 && sp < 0x28) bcast(f_of((sp & 2) ? i : q)), op = (sp & 4 ? 1 : 0) + (sp & 1 ? 2 : 0);
                else if (sp == 0x28) vec(), op = 0;
                else if (sp == 0x29) vec(), op = 2;
                else if (sp == 0x2A) vec(), op = 6;
                else if (sp == 0x2C) vec(), op = 1;
                else if (sp == 0x2D) vec(), op = 3;
                else if (sp == 0x2E) vec(), opma = true;
            }
            if (opm || opma) {
                setmac = true, wr = !opma;
                for (int k = 0; k < 3; k++) {
                    if (exact) {
                        const u32 x = vf[us][(k + 1) % 3], y = vf[ut][(k + 2) % 3];
                        out[k] = opma ? ee::mul(x, y) : ee::msub(acc[k], x, y);
                        continue;
                    }
                    const u32 m = b_of(double(a[(k + 1) % 3]) * double(b[(k + 2) % 3]));
                    out[k] = opma ? m : add_z(f_of(acc[k]), -f_of(m));
                }
                to_acc = opma;
            } else if (op >= 0) {
                setmac = op != 4 && op != 5, wr = !to_acc;
                for (int k = 0; k < 4; k++) {
                    if (exact && op != 4 && op != 5) {
                        const u32 x = vf[us][k], y = b_bits(b[k]);
                        out[k] = op == 0 ? ee::add(x, y) : op == 1 ? ee::sub(x, y) : op == 2 ? ee::madd(acc[k], x, y) : op == 3 ? ee::msub(acc[k], x, y) : ee::mul(x, y);
                        continue;
                    }
                    switch (op) {
                    case 0: out[k] = add_z(a[k], b[k]); break;
                    case 1: out[k] = add_z(a[k], -b[k]); break;
                    case 2: out[k] = add_z(f_of(acc[k]), f_of(b_of(double(a[k]) * double(b[k])))); break;
                    case 3: out[k] = add_z(f_of(acc[k]), -f_of(b_of(double(a[k]) * double(b[k])))); break;
                    case 4: out[k] = b_of(std::max(a[k], b[k])); break;
                    case 5: out[k] = b_of(std::min(a[k], b[k])); break;
                    default: out[k] = b_of(double(a[k]) * double(b[k])); break;
                    }
                }
            }
        }
        // ---- lower (reads the registers from before the upper's write)
        int branch = -1;
        auto setvi = [&](u32 r, u32 v) { if (r & 15) vi[r & 15] = u16(v); };
        auto store = [&](u32 r, const u32* v, u32 d) {
            if (r)
                for (int k = 0; k < 4; k++)
                    if (d >> (3 - k) & 1) vf[r][k] = v[k], ready[r][k] = cyc + 4;
        };
        auto rd = [&](u32 a, u32* v) { std::memcpy(v, mem + (a & 1023) * 16, 16); };
        auto wt = [&](u32 a, const u32* v, u32 d) {
            for (int k = 0; k < 4; k++)
                if (d >> (3 - k) & 1) std::memcpy(mem + (a & 1023) * 16 + 4 * k, &v[k], 4);
        };
        u32 lv[4];
        const u32 vis = vi[ls & 15], vit = vi[lt & 15];
        if (!ibit && !lnop) {
            const u32 tgt = pc + 1 + u32(imm11);
            const int first = (ld & 8) ? 0 : (ld & 4) ? 1 : (ld & 2) ? 2 : 3;
            if (l40 && !l40sp) {
                switch (lw & 63) {
                case 0x30: setvi(lfd, vis + vit); break;
                case 0x31: setvi(lfd, vis - vit); break;
                case 0x32: setvi(lt, vis + u32(s32(lfd << 27) >> 27)); break;
                case 0x34: setvi(lfd, vis & vit); break;
                case 0x35: setvi(lfd, vis | vit); break;
                default: std::fprintf(stderr, "vu1: lower %08X at %X\n", lw, pc); std::exit(3);
                }
            } else if (l40sp) {
                const u32* s = vf[ls];
                switch (lsp) {
                case 0x30: { const u32 c[4] = {s[0], s[1], s[2], s[3]}; store(lt, c, ld); break; }
                case 0x31: { const u32 c[4] = {s[1], s[2], s[3], s[0]}; store(lt, c, ld); break; }
                case 0x34: rd(vis, lv), store(lt, lv, ld), setvi(ls, vis + 1); break;
                case 0x35: wt(vit, s, ld), setvi(lt, vit + 1); break;
                case 0x36: setvi(ls, vis - 1), rd(vi[ls & 15], lv), store(lt, lv, ld); break;
                case 0x37: setvi(lt, vit - 1), wt(vi[lt & 15], s, ld); break;
                case 0x38: {
                    if (exact) {
                        qp = {cyc + 7, ee::div(s[fsf], vf[lt][ftf])};
                        break;
                    }
                    const float a = f_of(s[fsf]), b = f_of(vf[lt][ftf]);
                    qp = {cyc + 7, b == 0 ? (0x7F7FFFFFu | ((s[fsf] ^ vf[lt][ftf]) & 0x80000000)) : b_of(double(a) / double(b))};
                    break;
                }
                case 0x39: qp = {cyc + 7, b_of(std::sqrt(std::fabs(double(f_of(vf[lt][ftf])))))}; break;
                case 0x3A: {
                    const double b = std::sqrt(std::fabs(double(f_of(vf[lt][ftf]))));
                    qp = {cyc + 13, b == 0 ? 0x7F7FFFFFu : b_of(double(f_of(s[fsf])) / b)};
                    break;
                }
                case 0x3B: case 0x7B: break;
                case 0x3C: setvi(lt, s[fsf]); break;
                case 0x3D: { const u32 x = u32(s32(s16(vis))); const u32 c[4] = {x, x, x, x}; store(lt, c, ld); break; }
                case 0x3E: rd(vis, lv), setvi(lt, lv[first]); break;
                case 0x3F: { const u32 c[4] = {vit, vit, vit, vit}; wt(vis, c, ld); break; }
                case 0x64: { const u32 c[4] = {p, p, p, p}; store(lt, c, ld); break; }
                case 0x68: setvi(lt, top); break;
                case 0x69: setvi(lt, itop); break;
                case 0x6C: xgkick(vis); break;
                default:
                    if (lsp >= 0x70 && lsp <= 0x7E) {
                        const double x = f_of(s[0]), y = f_of(s[1]), z = f_of(s[2]), w = f_of(s[3]), f = f_of(s[fsf]), n2 = x * x + y * y + z * z;
                        double v = 0;
                        int lat = 12;
                        switch (lsp) {
                        case 0x70: v = n2, lat = 11; break;
                        case 0x71: v = n2 ? 1 / n2 : 3.4028234e38, lat = 18; break;
                        case 0x72: v = std::sqrt(n2), lat = 18; break;
                        case 0x73: v = n2 > 0 ? 1 / std::sqrt(n2) : 3.4028234e38, lat = 24; break;
                        case 0x74: v = x ? std::atan(y / x) : std::copysign(1.5707963, y), lat = 54; break;
                        case 0x75: v = x ? std::atan(z / x) : std::copysign(1.5707963, z), lat = 54; break;
                        case 0x76: v = x + y + z + w; break;
                        case 0x78: v = std::sqrt(std::fabs(f)); break;
                        case 0x79: v = f ? 1 / std::sqrt(std::fabs(f)) : 3.4028234e38, lat = 18; break;
                        case 0x7A: v = f ? 1 / f : 3.4028234e38; break;
                        case 0x7C: v = std::sin(f), lat = 29; break;
                        case 0x7D: v = std::atan(f), lat = 54; break;
                        case 0x7E: v = std::exp(-f), lat = 44; break;
                        }
                        pp = {cyc + lat, b_of(v)};
                    } else {
                        std::fprintf(stderr, "vu1: lower %08X at %X\n", lw, pc);
                        std::exit(3);
                    }
                }
            } else {
                switch (lop) {
                case 0x00: rd(vis + u32(imm11), lv), store(lt, lv, ld); break;
                case 0x01: wt(vit + u32(imm11), vf[ls], ld); break;
                case 0x04: rd(vis + u32(imm11), lv), setvi(lt, lv[first]); break;
                case 0x05: { const u32 c[4] = {vit, vit, vit, vit}; wt(vis + u32(imm11), c, ld); break; }
                case 0x08: setvi(lt, vis + imm15); break;
                case 0x09: setvi(lt, vis - imm15); break;
                case 0x10: setvi(1, clip_now() == (lw & 0xFFFFFF)); break;
                case 0x11: clip_base = lw & 0xFFFFFF, nclip = 0; break;
                case 0x12: setvi(1, (clip_now() & lw & 0xFFFFFF) != 0); break;
                case 0x13: setvi(1, ((clip_now() | lw) & 0xFFFFFF) == 0xFFFFFF); break;
                case 0x18: setvi(lt, (mac_now() & 0xFFFF) == vis); break;
                case 0x1A: setvi(lt, mac_now() & vis); break;
                case 0x1B: setvi(lt, mac_now() | vis); break;
                case 0x1C: setvi(lt, clip_now() & 0xFFF); break;
                case 0x20: branch = int(tgt); break;
                case 0x21: setvi(lt, pc + 2), branch = int(tgt); break;
                case 0x24: branch = int(vis); break;
                case 0x25: setvi(lt, pc + 2), branch = int(vis); break;
                case 0x28: if (vit == vis) branch = int(tgt); break;
                case 0x29: if (vit != vis) branch = int(tgt); break;
                case 0x2C: if (s16(vis) < 0) branch = int(tgt); break;
                case 0x2D: if (s16(vis) > 0) branch = int(tgt); break;
                case 0x2E: if (s16(vis) <= 0) branch = int(tgt); break;
                case 0x2F: if (s16(vis) >= 0) branch = int(tgt); break;
                default: std::fprintf(stderr, "vu1: lower %08X at %X\n", lw, pc); std::exit(3);
                }
            }
        }
        // ---- the upper's results
        if (do_clip) {
            clip_now();
            clips[nclip++] = {cyc + 4, cj};
        }
        if (setmac) {
            u32 m = 0;
            for (int k = 0; k < 4; k++)
                if (dest >> (3 - k) & 1) m |= u32((out[k] & 0x7FFFFFFF) == 0) << (3 - k) | (out[k] >> 31) << (7 - k);
            mac[nmac++ & 7] = {cyc + 4, m};
        }
        if (to_acc) {
            for (int k = 0; k < 4; k++)
                if (dest >> (3 - k) & 1) acc[k] = out[k];
        } else if (wr) {
            store(dreg, out, dest);
        }
        if (ibit) i = lw;
        cyc++;
        const int go = delay;
        delay = branch;
        pc = go >= 0 ? u32(go) : pc + 1;
        if (end) {
            if (qp.t >= 0) q = qp.v;
            if (pp.t >= 0) p = pp.v;
            cyc += 10;
            clip = clip_now();
            next_pc_ = pc;
            return;
        }
        end = uw >> 30 & 1;
    }
    std::fprintf(stderr, "vu1: runaway program\n");
    std::exit(3);
}

} // namespace t4r
