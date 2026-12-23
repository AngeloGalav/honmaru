#include "scene/layout_raster.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace t4r {

namespace {

constexpr int kOffX = 0x6C00, kOffY = 0x7200; // the GS drawing offset, 1/16 px (text.md §5)

using fight::LayoutGsCmd;

// One blend input of the ALPHA register: 0 = Cs, 1 = Cd, 2 = 0.
int pick(int sel, int cs, int cd) { return sel == 0 ? cs : sel == 1 ? cd : 0; }

bool alpha_pass(u64 test, int a) {
    const int aref = int(test >> 4 & 0xFF);
    switch (test >> 1 & 7) {
    case 0: return false;
    case 1: return true;
    case 2: return a < aref;
    case 3: return a <= aref;
    case 4: return a == aref;
    case 5: return a >= aref;
    case 6: return a > aref;
    default: return a != aref;
    }
}

struct State {
    u64 test = 0, alpha = 0x44, tex0 = 0, tex1 = 0;
    u64 scissor = 639ull << 16 | 447ull << 48; // x0, x1, y0, y1, 16 bits each
    u32 picture = 0;
};

} // namespace

void LayoutRaster::begin_frame(int w, int h) {
    z_.assign(size_t(w) * size_t(h), 0);
}

int LayoutRaster::draw(std::span<const u8> ram, const std::vector<LayoutGsCmd>& cmds, const Canvas& cv) {
    u32* const px = cv.px;
    const int w = cv.w, h = cv.h;
    if (z_.size() != size_t(w) * size_t(h) && !cv.painter())
        begin_frame(w, h);
    State st;
    int drawn = 0;
    // On a wide screen: the sprites that are strips of one picture (layout2d.md §2.5, each going on where the one before it ends), when
    // together they go from side to side.
    std::vector<bool> across(cmds.size());
    if (cv.painter() && cv.narrow != 1)
        for (size_t k = 0, end; k < cmds.size(); k = std::max(end, k + 1)) {
            end = k;
            if (cmds[k].kind != LayoutGsCmd::kSprite && cmds[k].kind != LayoutGsCmd::kFlat)
                continue;
            const s32* const first = cmds[k].q;
            int low = std::min(first[8], first[16]), high = std::max(first[8], first[16]);
            for (end = k + 1; end < cmds.size() && cmds[end].kind == cmds[k].kind; end++) {
                const s32* const q = cmds[end].q;
                const int a = std::min(q[8], q[16]), b = std::max(q[8], q[16]);
                if (std::abs(q[9] - first[9]) > 16 || std::abs(q[17] - first[17]) > 16 || (std::abs(a - high) > 16 && std::abs(b - low) > 16))
                    break;
                low = std::min(low, a), high = std::max(high, b);
            }
            if (low - kOffX <= 16 && high - kOffX >= 639 * 16)
                std::fill(across.begin() + std::ptrdiff_t(k), across.begin() + std::ptrdiff_t(end), true);
        }
    // What the console's screen didn't show, at its right or left, isn't to be seen on a wide one either.
    const auto outside = [&](const LayoutGsCmd& c) {
        const bool shape = c.kind == LayoutGsCmd::kShape;
        int low = 0x7FFFFFFF, high = -0x7FFFFFFF;
        for (int k = 0; k < (shape ? c.corners : 2); k++) {
            const int x = (shape ? c.shape[size_t(k)][8] : c.q[8 + 8 * k]) - kOffX;
            low = std::min(low, x), high = std::max(high, x);
        }
        return low >= 639 * 16 || high <= 0;
    };
    for (const LayoutGsCmd& c : cmds) {
        if (c.kind == LayoutGsCmd::kPicture) {
            st.picture = u32(c.value);
            continue;
        }
        if (c.kind == LayoutGsCmd::kReg) {
            switch (c.reg) {
            case 0x48: st.test = c.value; break;
            case 0x43: st.alpha = c.value; break;
            case 0x07: st.tex0 = c.value; break;
            case 0x15: st.tex1 = c.value; break;
            case 0x41: st.scissor = c.value; break;
            default: break; // CLAMP_2 = 0: repeat
            }
            continue;
        }
        if (cv.painter() && cv.narrow != 1 && outside(c))
            continue;
        const bool shape = c.kind == LayoutGsCmd::kShape, flat = shape ? !c.textured : c.kind == LayoutGsCmd::kFlat;
        static const RamPicture none;
        const RamPicture& pic = flat ? none : cache_.get(ram, st.picture);
        if (!flat && pic.w == 0)
            continue;
        ++drawn;
        const int tw = 1 << int(st.tex0 >> 26 & 0xF), th = 1 << int(st.tex0 >> 30 & 0xF);
        const bool rgba = (st.tex0 >> 34 & 1) != 0;
        const int tfx = int(st.tex0 >> 35 & 3);
        const bool bilinear = (st.tex1 >> 5 & 1) != 0;
        const bool ate = (st.test & 1) != 0, zte = (st.test >> 16 & 1) != 0;
        const int afail = int(st.test >> 12 & 3), ztst = int(st.test >> 17 & 3);
        const int sa = int(st.alpha & 3), sb = int(st.alpha >> 2 & 3), sc = int(st.alpha >> 4 & 3),
                  sd = int(st.alpha >> 6 & 3), fix = int(st.alpha >> 32 & 0xFF);
        if (cv.painter()) { // the same state and shape for the GS's painter
            Canvas wide = cv;
            wide.whole = cv.whole || across[size_t(&c - cmds.data())];
            if (cv.bars) { // Tekken Force's panel (tekken_force.md §6.2): the score over the left bar, then the bars
                constexpr int kScore = 375, kLife = 402, kScoreMiddle = 120;
                const auto x = [&](int k) { return shape ? c.shape[size_t(k)][8] : c.q[8 + 8 * k]; };
                const int y = std::min(shape ? c.shape[2][9] : c.q[9], shape ? c.shape[0][9] : c.q[17]) - kOffY, middle = (x(0) + x(1)) / 2 - kOffX;
                if (y >= kLife * 16)
                    wide.way = cv.way_at(middle < 300 * 16 ? 0 : middle / 16.0); // the left bar goes a little further than a match's
                else if (y >= kScore * 16)
                    wide = wide.moved(kScoreMiddle);
            }
            Canvas::Rule rule{.blend = true, .alpha = st.alpha, .linear = bilinear};
            const auto end = [&](int shift) { return int(st.scissor >> shift & 0x7FF); };
            rule.x0 = end(0), rule.x1 = end(16), rule.y0 = end(32), rule.y1 = end(48);
            gs::DrawState d = cv.state(flat ? nullptr : pic.texture(), rule);
            d.u = {0, tw, 0, 0}, d.v = {0, th, 0, 0};
            d.tcc = rgba, d.tfx = u32(tfx);
            d.ate = ate, d.atst = u32(st.test >> 1 & 7), d.aref = u32(st.test >> 4 & 0xFF), d.afail = u32(afail);
            d.ztst = zte ? u32(ztst) : 1, d.zwrite = zte, d.zmax = 0xFFFFFF;
            if (shape) {
                Canvas::Corner p[4];
                bool off[4];
                for (int k = 0; k < c.corners; k++) {
                    const auto& s = c.shape[size_t(k)];
                    const auto real = [&](size_t j) { return double(std::bit_cast<float>(s[j])); };
                    p[k] = {s[8] - kOffX, s[9] - kOffY, real(4) * tw * 16, real(5) * th * 16, real(6) == 0 ? 1 : real(6), {s[0], s[1], s[2], s[3]}, u32(s[10]) >> 4 & 0xFFFFFF};
                    off[k] = u32(s[8]) > 0xFFFF || u32(s[9]) > 0xFFFF || u32(s[10]) > 0xFFFF0;
                }
                for (int k = 2; k < c.corners; k++)
                    if (!off[k - 2] && !off[k - 1] && !off[k])
                        wide.triangle(d, p[k - 2], p[k - 1], p[k], false);
            } else {
                const s32* q = c.q;
                // A light that the console's edge cut (the titles' beam) goes on from there, weaker and weaker to the wide screen's.
                if (const int edge = std::min(q[8], q[16]) - kOffX; cv.narrow != 1 && !wide.whole && !flat && st.alpha == 0x48 && edge <= 0 && edge > -16) {
                    const int far = edge - int(320 * 16 * (1 / cv.narrow - 1)) - 16;
                    const double u = q[8] < q[16] ? q[4] : q[12];
                    const auto corner = [&](bool out, bool low) {
                        return Canvas::Corner{.x = out ? far : 0, .y = (low ? q[17] : q[9]) - kOffY, .u = u + 8, .v = double(low ? q[13] : q[5]), .rgba = {q[0], q[1], q[2], out ? 0 : q[3]}, .z = u32(q[18]) >> 4 & 0xFFFFFF};
                    };
                    cv.triangle(d, corner(true, false), corner(false, false), corner(true, true), false);
                    cv.triangle(d, corner(false, false), corner(true, true), corner(false, true), false);
                }
                wide.sprite(d, {.x = q[8] - kOffX, .y = q[9] - kOffY, .u = double(q[4]), .v = double(q[5])},
                          {.x = q[16] - kOffX, .y = q[17] - kOffY, .u = double(q[12]), .v = double(q[13]), .rgba = {q[0], q[1], q[2], q[3]}, .z = u32(q[18]) >> 4 & 0xFFFFFF});
            }
            continue;
        }
        const auto side = [&](int shift) { return int(st.scissor >> shift & 0x7FF); }; // both ends drawn
        const int left = std::max(side(0), 0), right = std::min(w, side(16) + 1), top = std::max(side(32), 0), bottom = std::min(h, side(48) + 1);
        // REPEAT at TW x TH; texels past the picture inside that square are not in RAM: the nearest edge
        // (inferred, the menus never sample them).
        auto fetch = [&](int u, int v) -> const u8* {
            u &= tw - 1, v &= th - 1;
            u = std::min(u, pic.w - 1), v = std::min(v, pic.h - 1);
            return &pic.rgba[(size_t(v) * size_t(pic.w) + size_t(u)) * 4];
        };
        // One pixel, at a texel in 1/16.
        const auto pixel = [&](int x, int y, int us, int vt, const int vc[3], int va, u32 z) {
            int tx[4] = {0x80, 0x80, 0x80, 0x80};
            if (flat) {
            } else if (!bilinear) {
                const u8* p = fetch(us >> 4, vt >> 4);
                for (int k = 0; k < 4; k++)
                    tx[k] = p[k];
            } else {
                const int su = us - 8, sv = vt - 8, cu = su >> 4, cv = sv >> 4, fu = su & 15, fv = sv & 15;
                const u8* c00 = fetch(cu, cv);
                const u8* c10 = fetch(cu + 1, cv);
                const u8* c01 = fetch(cu, cv + 1);
                const u8* c11 = fetch(cu + 1, cv + 1);
                for (int k = 0; k < 4; k++)
                    tx[k] = (c00[k] * (16 - fu) * (16 - fv) + c10[k] * fu * (16 - fv) + c01[k] * (16 - fu) * fv +
                             c11[k] * fu * fv) >> 8;
            }
            int cs[3], as;
            for (int k = 0; k < 3; k++) {
                int v = flat ? vc[k] : tfx == 1 ? tx[k] : (tx[k] * vc[k] >> 7) + (tfx >= 2 ? va : 0);
                cs[k] = std::clamp(v, 0, 255);
            }
            // TCC: the texel's alpha, MODULATE At·Av >> 7, HIGHLIGHT At + Av, DECAL / HIGHLIGHT2 At; else Av.
            as = flat || !rgba ? va : tfx == 0 ? std::min(255, tx[3] * va >> 7) : tfx == 2 ? std::min(255, tx[3] + va) : tx[3];
            const size_t at = size_t(y) * size_t(w) + size_t(x);
            if (zte && (ztst == 0 || (ztst == 2 && z < z_[at]) || (ztst == 3 && z <= z_[at])))
                return;
            bool write_fb = true, write_z = zte;
            if (ate && !alpha_pass(st.test, as)) {
                write_fb = afail == 1 || afail == 3;
                write_z = write_z && afail == 2;
            }
            if (write_z)
                z_[at] = z;
            if (!write_fb)
                return;
            u32& d = px[at];
            const int cd[3] = {int(d & 0xFF), int(d >> 8 & 0xFF), int(d >> 16 & 0xFF)};
            const int cc = sc == 0 ? as : sc == 1 ? 0x80 : fix; // the frame's alpha reads as 1.0
            u32 o = d & 0xFF000000u;
            for (int k = 0; k < 3; k++) {
                const int v = ((pick(sa, cs[k], cd[k]) - pick(sb, cs[k], cd[k])) * cc >> 7) + pick(sd, cs[k], cd[k]);
                o |= u32(std::clamp(v, 0, 255)) << (8 * k);
            }
            d = o;
        };
        if (shape) { // a strip of one or two triangles; one with a corner off the GS's plane isn't drawn
            struct Corner {
                int x, y;
                double v[8]; // r, g, b, a, s, t, q, z
                bool off;
            } p[4];
            for (int k = 0; k < c.corners; k++) {
                const auto& s = c.shape[size_t(k)];
                const auto real = [&](size_t j) { return double(std::bit_cast<float>(s[j])); };
                p[k] = {s[8] - kOffX, s[9] - kOffY, {double(s[0]), double(s[1]), double(s[2]), double(s[3]), real(4), real(5), real(6), double(u32(s[10]) >> 4)},
                        u32(s[8]) > 0xFFFF || u32(s[9]) > 0xFFFF || u32(s[10]) > 0xFFFF0};
            }
            for (int k = 2; k < c.corners; k++) {
                const Corner &p0 = p[k - 2], &p1 = p[k - 1], &p2 = p[k];
                const double area = double(p1.x - p0.x) * (p2.y - p0.y) - double(p2.x - p0.x) * (p1.y - p0.y);
                if (p0.off || p1.off || p2.off || area == 0)
                    continue;
                // The left and top edges' pixels belong to the triangle, as on the GS.
                const double way = area < 0 ? -1 : 1;
                const auto edge = [&](const Corner& a, const Corner& b, int x, int y) { return way * (double(b.x - a.x) * (y - a.y) - double(b.y - a.y) * (x - a.x)); };
                const auto owns = [&](const Corner& a, const Corner& b) { const double dx = way * (b.x - a.x), dy = way * (b.y - a.y); return dy < 0 || (dy == 0 && dx > 0); };
                const bool own[3] = {owns(p1, p2), owns(p2, p0), owns(p0, p1)};
                const int x0 = std::max(left, (std::min({p0.x, p1.x, p2.x}) + 15) >> 4), x1 = std::min(right, ((std::max({p0.x, p1.x, p2.x}) + 15) >> 4) + 1);
                const int y0 = std::max(top, (std::min({p0.y, p1.y, p2.y}) + 15) >> 4), y1 = std::min(bottom, ((std::max({p0.y, p1.y, p2.y}) + 15) >> 4) + 1);
                for (int y = y0; y < y1; y++)
                    for (int x = x0; x < x1; x++) {
                        const double e[3] = {edge(p1, p2, x * 16, y * 16), edge(p2, p0, x * 16, y * 16), edge(p0, p1, x * 16, y * 16)};
                        bool in = true;
                        for (int j = 0; j < 3; j++)
                            in = in && (e[j] > 0 || (e[j] == 0 && own[j]));
                        if (!in)
                            continue;
                        const double all = way * area;
                        double v[8];
                        for (int j = 0; j < 8; j++)
                            v[j] = (p0.v[j] * e[0] + p1.v[j] * e[1] + p2.v[j] * e[2]) / all;
                        const int vc[3] = {int(v[0]), int(v[1]), int(v[2])};
                        const double q = v[6] == 0 ? 1 : v[6];
                        pixel(x, y, int(std::floor(v[4] / q * tw * 16)), int(std::floor(v[5] / q * th * 16)), vc, int(v[3]), u32(v[7]) & 0xFFFFFF);
                    }
            }
            continue;
        }
        const s32* q = c.q;
        const int vc[3] = {q[0], q[1], q[2]}, va = q[3];
        const int ax = q[8] - kOffX, ay = q[9] - kOffY, bx = q[16] - kOffX, by = q[17] - kOffY;
        const int au = q[4], av = q[5], bu = q[12], bv = q[13];
        const u32 z = u32(q[18]) >> 4 & 0xFFFFFF; // XYZF2 (PACKED): Z in bits 4..27 of word 2
        if (ax == bx || ay == by)
            continue;
        const int x0 = (std::min(ax, bx) + 15) >> 4, x1 = (std::max(ax, bx) + 15) >> 4;
        const int y0 = (std::min(ay, by) + 15) >> 4, y1 = (std::max(ay, by) + 15) >> 4;
        for (int y = std::max(top, y0); y < std::min(bottom, y1); y++) {
            const double fy = double(y * 16 - ay) / double(by - ay);
            const int vt = int(std::floor(double(av) + double(bv - av) * fy));
            for (int x = std::max(left, x0); x < std::min(right, x1); x++) {
                const double fx = double(x * 16 - ax) / double(bx - ax);
                pixel(x, y, int(std::floor(double(au) + double(bu - au) * fx)), vt, vc, va, z);
            }
        }
    }
    return drawn;
}

} // namespace t4r
