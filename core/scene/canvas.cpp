#include "scene/canvas.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace t4r {

namespace {

gs::Surface& screen() {
    static gs::Surface s{.page = Canvas::kScreen, .width = 10, .stride = 640, .rows = 448};
    return s;
}
gs::Surface& depth() {
    static gs::Surface s{.page = Canvas::kScreenDepth, .width = 10, .psm = 0x3A, .stride = 640, .rows = 448};
    return s;
}

gs::Vertex vertex(const Canvas::Corner& c) {
    gs::Vertex v{.x = c.x, .y = c.y, .z = c.z};
    for (int k = 0; k < 4; k++)
        v.rgba[k] = u8(std::clamp(c.rgba[k], 0, 255));
    v.s = float(c.u / 16), v.t = float(c.v / 16), v.q = float(c.q);
    return v;
}

} // namespace

std::shared_ptr<const gs::Texture> rgba_texture(const void* rgba, int w, int h) {
    auto t = std::make_shared<gs::Texture>();
    t->w = w, t->h = h;
    t->rgba.resize(size_t(w) * size_t(h));
    std::memcpy(t->rgba.data(), rgba, t->rgba.size() * 4);
    return t;
}

gs::DrawState Canvas::state(const std::shared_ptr<const gs::Texture>& tex, const Rule& r) const {
    gs::DrawState d;
    d.fb = &screen();
    d.x0 = std::max(r.x0, 0), d.y0 = std::max(r.y0, top), d.x1 = std::min(r.x1, w - 1), d.y1 = std::min(r.y1, h - 1);
    d.fbmsk = 0xFF000000; // the screen's alpha stays one
    if (tex) {
        d.tme = d.tcc = d.fst = true;
        d.tex = tex;
        d.u = {1, tex->w, 0, 0}, d.v = {1, tex->h, 0, 0};
        d.linear = r.linear, d.smooth = true;
    }
    d.abe = r.blend;
    d.ba = u32(r.alpha & 3), d.bb = u32(r.alpha >> 2 & 3), d.bc = u32(r.alpha >> 4 & 3), d.bd = u32(r.alpha >> 6 & 3), d.fix = u32(r.alpha >> 32 & 0xFF);
    return d;
}

Canvas::Way Canvas::way_at(double x) const {
    const float aside = 320 * (1 - narrow);
    if (x < kBarsLeft)
        return {(kBarsLeft * narrow + aside) / kBarsLeft, 0};
    if (x < kBarsRight)
        return {narrow, aside};
    const float scale = (640 - kBarsRight * narrow - aside) / (640 - kBarsRight);
    return {scale, 640 - 640 * scale};
}

Canvas Canvas::moved(double centre) const {
    Canvas c = *this;
    const Way w = way_at(centre);
    c.way = {narrow, float((w.scale - narrow) * centre + w.shift)};
    return c;
}

void Canvas::place(gs::DrawState& d, int from, int to) const {
    if (way.scale != 0) {
        d.narrow = way.scale, d.aside = way.shift;
        return;
    }
    if (narrow == 1 || whole || (!middle && std::min(from, to) <= 0 && std::max(from, to) >= 640 * 16))
        return;
    d.narrow = narrow, d.aside = 320 * (1 - narrow);
}

void Canvas::sprite(const gs::DrawState& s, const Corner& a, const Corner& b) const {
    gs::Prim p;
    p.kind = 1, p.flat = true;
    p.v[0] = vertex(a), p.v[1] = vertex(b);
    gs::DrawState d = s;
    place(d, a.x, b.x);
    if (d.zwrite || d.ztst > 1)
        d.zb = &depth();
    painter_->paint(d, {&p, 1});
}

void Canvas::triangle(const gs::DrawState& s, const Corner& a, const Corner& b, const Corner& c, bool flat) const {
    gs::Prim p;
    p.kind = 0, p.flat = flat;
    p.v[0] = vertex(a), p.v[1] = vertex(b), p.v[2] = vertex(c);
    gs::DrawState d = s;
    place(d, std::min({a.x, b.x, c.x}), std::max({a.x, b.x, c.x}));
    if (d.zwrite || d.ztst > 1)
        d.zb = &depth();
    painter_->paint(d, {&p, 1});
}

void Canvas::rect(int x0, int y0, int x1, int y1, u32 rgba, const Rule& rule) const {
    Corner a{.x = x0 * 16, .y = y0 * 16}, b{.x = x1 * 16, .y = y1 * 16};
    for (int k = 0; k < 4; k++)
        b.rgba[k] = int(rgba >> (8 * k) & 0xFF);
    sprite(state(nullptr, rule), a, b);
}

void Canvas::scene(bool wide) const {
    static const auto frame = [] {
        auto t = std::make_shared<gs::Texture>();
        t->w = 640, t->h = 448, t->drawn = true;
        return t;
    }();
    gs::DrawState d = state(frame, {});
    d.copy = wide || narrow == 1, d.tfx = 1;
    if (!d.copy)
        d.linear = true, d.narrow = narrow, d.aside = 320 * (1 - narrow);
    sprite(d, {}, {.x = 640 * 16, .y = 448 * 16, .u = 640 * 16, .v = 448 * 16});
}

} // namespace t4r
