#include "gs/gs.h"

#include "base/probe.h"

#include <algorithm>
#include <atomic>
#include <cfenv>
#include <chrono>
#include <cmath>
#include <cstring>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace t4r::gs {

namespace {
constexpr int kBand = 16;                 // rows per band
constexpr int kMaxRows = 2048, kBands = kMaxRows / kBand;
constexpr size_t kBatch = 1024;           // primitives a batch: the threads draw one while the next is made
constexpr int kSpan = 64;                 // pixels shaded at a time
inline u32 bits(u64 v, int lo, int n) { return u32(v >> lo) & ((1ull << n) - 1); }
inline u64 q64(const u8* p) { u64 v; std::memcpy(&v, p, 8); return v; }
inline u32 q32(const u8* p) { u32 v; std::memcpy(&v, p, 4); return v; }
inline float qf(const u8* p) {
    u32 v = q32(p);
    if ((v & 0x7F800000) == 0x7F800000) // no infinities on this machine
        v = (v & 0x80000000) | 0x7F7FFFFF;
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
struct Clock { // adds its scope's time to a counter
    explicit Clock(double& to) : to_(to), from_(std::chrono::steady_clock::now()) {}
    ~Clock() { to_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from_).count(); }
    double& to_;
    std::chrono::steady_clock::time_point from_;
};
bool is16(u32 psm) { return psm == kCT16 || psm == kCT16S || psm == kZ16 || psm == kZ16S; }
bool is24(u32 psm) { return psm == kCT24 || psm == kZ24; }
bool indexed(u32 psm) { return psm == kT8 || psm == kT4 || psm == kT8H || psm == kT4HL || psm == kT4HH; }
} // namespace

bool Texture::cut_out(const std::vector<u8>& kinds, int w, int h) {
    std::array<size_t, 3> n{};
    for (const u8 k : kinds)
        n[k]++;
    const size_t all = kinds.size();
    if (n[0] * 4 >= all)
        return true;
    if (n[0] == 0 || n[2] * 10 < all * 7)
        return false;
    // Mostly solid. What is faint and has nothing solid within three texels is no edge: the disc under the Mall's fountain has a line of it all round its
    // square, as wide as a strip of the floor in the picture. Drawn as a shape cut out it would leave its depth, unseen, and the water is missing there.
    size_t apart = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (kinds[size_t(y) * size_t(w) + size_t(x)] != 1)
                continue;
            bool near = false;
            for (int v = std::max(0, y - 3); v <= std::min(h - 1, y + 3) && !near; v++)
                for (int u = std::max(0, x - 3); u <= std::min(w - 1, x + 3) && !near; u++)
                    near = kinds[size_t(v) * size_t(w) + size_t(u)] == 2;
            apart += !near;
        }
    return apart * 40 <= all;
}

u64 Texture::next_id() {
    static std::atomic<u64> n{1};
    return n++;
}

u32 Surface::end_page() const {
    const PsmInfo& i = psm_info(psm);
    return page + ((u32(rows) + (1u << i.page_h) - 1) >> i.page_h) * (width >> (i.page_w - 6));
}

namespace {
// Every job draws with the processor's usual rounding: geometry.cpp rounds towards zero, and the thread that builds the lists draws too.
struct UsualRounding {
#if defined(__SSE__)
    UsualRounding() : was_(_mm_getcsr()) { _mm_setcsr(0x1F80); }
    ~UsualRounding() { _mm_setcsr(was_); }
#else
    UsualRounding() : was_(unsigned(std::fegetround())) { std::fesetround(FE_TONEAREST); }
    ~UsualRounding() { std::fesetround(int(was_)); }
#endif
    unsigned was_;
};
NoWorkers g_alone;
} // namespace

Gs::Gs(Workers* workers, Painter* painter) : workers_(workers ? workers : &g_alone), cache_(256), painter_(painter) {
    for (Batch& b : batch_)
        b.bands.resize(size_t(kBands));
}
Gs::~Gs() { workers_->wait(); }

// ---- GIF ------------------------------------------------------------------------------------------

void Gs::gif(const u8* d, size_t qwc, int path) {
    Path& p = path_[path & 3];
    size_t i = 0;
    while (i < qwc) {
        if (p.nloop == 0) {
            const u64 lo = q64(d + 16 * i), hi = q64(d + 16 * i + 8);
            i++;
            p.nloop = bits(lo, 0, 15), p.eop = bits(lo, 15, 1), p.flg = bits(lo, 58, 2), p.nreg = bits(lo, 60, 4), p.regs = hi, p.reg = 0;
            if (p.nreg == 0)
                p.nreg = 16;
            packed_q_ = 1.0f;
            if (p.nloop && bits(lo, 46, 1) && p.flg == 0)
                write(0x00, bits(lo, 47, 11));
            continue;
        }
        if (p.flg == 0 && p.reg == 0 && p.nreg == 3 && (p.regs & 0xFFF) == 0x412 && qwc - i >= 3 && painter_ && bits(regs.prim, 0, 3) == 4) {
            const size_t n = strip(d + 16 * i, std::min<size_t>(p.nloop, (qwc - i) / 3));
            i += 3 * n, p.nloop -= u32(n);
        } else if (p.flg == 0) {
            packed(u32(p.regs >> (4 * p.reg)) & 15, d + 16 * i, p);
            i++;
            if (++p.reg == p.nreg)
                p.reg = 0, p.nloop--;
        } else if (p.flg == 1) {
            for (int h = 0; h < 2 && p.nloop; h++) {
                const u32 r = u32(p.regs >> (4 * p.reg)) & 15;
                if (r < 0xE)
                    write(u8(r), q64(d + 16 * i + 8 * size_t(h)));
                if (++p.reg == p.nreg)
                    p.reg = 0, p.nloop--;
            }
            i++;
        } else {
            const size_t n = std::min<size_t>(p.nloop, qwc - i);
            image(d + 16 * i, n * 16);
            i += n, p.nloop -= u32(n);
        }
    }
}

// A triangle strip of ST, RGBAQ and XYZF2, as nearly everything in three dimensions comes: the same as packed(), kick() and
// emit() one after the other, with what stays the same worked out once.
size_t Gs::strip(const u8* d, size_t n) {
    const u64 pm = bits(regs.prmodecont, 0, 1) ? regs.prim : regs.prmode;
    const Context& c = regs.ctx[bits(pm, 9, 1)];
    const s32 ox = s32(bits(c.xyoffset, 0, 16)), oy = s32(bits(c.xyoffset, 32, 16));
    const s32 left = s32(bits(c.scissor, 0, 11)) * 16, right = s32(bits(c.scissor, 16, 11)) * 16 + 15, top = s32(bits(c.scissor, 32, 11)) * 16, bottom = s32(bits(c.scissor, 48, 11)) * 16 + 15;
    const bool fst = bits(pm, 8, 1), flat = !bits(pm, 3, 1);
    if (queued_ == 3)
        queue_[0] = queue_[1], queue_[1] = queue_[2], queued_ = 2;
    Vertex ring[3] = {queue_[0], queue_[1], {}};
    int have = queued_;
    u32 a = 0, b = 1, v = 2; // the oldest, the one before, the new one
    if (have < 2)
        a = 1, b = have ? 0 : 2, v = have ? 2 : 0;
    const auto done = [&](const u8* last) { // what the registers have after it
        s_ = qf(last), t_ = qf(last + 4), packed_q_ = q_ = qf(last + 8);
        rgba_[0] = last[16], rgba_[1] = last[20], rgba_[2] = last[24], rgba_[3] = last[28];
    };
    if (have == 0 && !fst && !flat && n <= 1024) { // the painter may take it as it is
        u16 drawn[1024];
        size_t count = 0;
        for (size_t k = 2; k < n; k++)
            drawn[count] = u16(k), count += !(d[48 * k + 45] & 0x80);
        bool taken = count == 0;
        if (count) {
            submit();
            if (const u32 st = draw_state(); st != ~0u) {
                const DrawState& s = *fill_->states[st];
                drawn_++, taken = painter_->strip(s, {d, n, ox, oy, {drawn, count}});
                if (taken) {
                    s.fb->dirty = true;
                    if (s.zb && s.zwrite)
                        s.zb->dirty = true;
                    stats.prims += count;
                }
                fill_->states.erase(fill_->states.begin(), fill_->states.end() - 1);
            }
        }
        if (taken) {
            for (size_t k = n - std::min<size_t>(n, 2); k < n; k++) {
                const u8* const e = d + 48 * k;
                Vertex& w = queue_[size_t(queued_++)];
                w.x = s32(q32(e + 32) & 0xFFFF) - ox, w.y = s32(q32(e + 36) & 0xFFFF) - oy, w.z = q32(e + 40) >> 4 & 0xFFFFFF, w.fog = u8(q32(e + 44) >> 4);
                w.rgba[0] = e[16], w.rgba[1] = e[20], w.rgba[2] = e[24], w.rgba[3] = e[28];
                w.s = qf(e), w.t = qf(e + 4), w.q = qf(e + 8);
            }
            done(d + 48 * (n - 1));
            return n;
        }
    }
    const DrawState* state = nullptr;
    for (size_t k = 0; k < n; k++, d += 48) {
        Vertex& w = ring[v];
        const u32 xy0 = q32(d + 32), xy1 = q32(d + 36), fog = q32(d + 44);
        w.x = s32(xy0 & 0xFFFF) - ox, w.y = s32(xy1 & 0xFFFF) - oy, w.z = q32(d + 40) >> 4 & 0xFFFFFF, w.fog = u8(fog >> 4);
        w.rgba[0] = d[16], w.rgba[1] = d[20], w.rgba[2] = d[24], w.rgba[3] = d[28];
        if (fst)
            w.s = float(u_) / 16.0f, w.t = float(v_) / 16.0f, w.q = 1.0f;
        else
            w.s = qf(d), w.t = qf(d + 4), w.q = qf(d + 8);
        if (have >= 2 && !(fog & 0x8000)) {
            const Vertex &p = ring[a], &q = ring[b];
            const bool out = std::max({p.x, q.x, w.x}) < left || std::min({p.x, q.x, w.x}) > right || std::max({p.y, q.y, w.y}) < top || std::min({p.y, q.y, w.y}) > bottom;
            if (!out && s64(q.x - p.x) * (w.y - p.y) != s64(w.x - p.x) * (q.y - p.y)) {
                const u32 st = !state || state_dirty_ ? draw_state() : u32(fill_->states.size()) - 1;
                if (st != ~0u) {
                    if (!state) {
                        state = fill_->states[st].get();
                        state->fb->dirty = true;
                        if (state->zb && state->zwrite)
                            state->zb->dirty = true;
                    }
                    Prim& to = fill_->prims.emplace_back();
                    to.state = st, to.kind = 0, to.flat = flat;
                    to.v[0] = p, to.v[1] = q, to.v[2] = w;
                    stats.prims++;
                    if (fill_->prims.size() >= kBatch)
                        submit();
                }
            }
        }
        if (have < 2)
            have++;
        const u32 oldest = a;
        a = b, b = v, v = oldest;
    }
    done(d - 48);
    if (have == 2)
        queue_[0] = ring[a], queue_[1] = ring[b];
    else
        queue_[0] = ring[b];
    queued_ = have;
    return n;
}

namespace {
constexpr size_t kPalettesKept = 768;
inline u32 mix(u32 h, u32 v) {
    h = (h ^ v) * 0x9E3779B1u;
    return h ^ h >> 15;
}
// Four sums side by side, then one.
u32 content(const u8* d, size_t n) {
    typedef u32 U4 __attribute__((vector_size(16)));
    U4 h{0x811C9DC5u, 0x01000193u, 0x9E3779B1u, 0x85EBCA77u}, v;
    size_t i = 0;
    for (; i + 16 <= n; i += 16) {
        std::memcpy(&v, d + i, 16);
        h = (h ^ v) * 0x9E3779B1u;
        h ^= h >> 15;
    }
    u32 r = u32(n);
    for (int k = 0; k < 4; k++)
        r = mix(r, h[k]);
    for (; i < n; i++)
        r = mix(r, d[i]);
    return r;
}
// The blocks of 256 bytes a rectangle of pixels has something in: f(block, whether it has all of it).
template <class F> void each_block(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h, F f) {
    const PsmInfo& i = psm_info(psm);
    const u32 shift = 11 - i.unit; // of units to a block; 64 blocks' width and height make four pages each way but for the words'
    const u32 wide = i.unit == 5 ? 3 : i.unit == 2 ? 5 : 4, high = i.unit >= 4 ? 3 : 4;
    for (u32 by = y >> high; by <= (y + h - 1) >> high; by++) {
        const Vram::Row row = Vram::row(psm, bp, bw, by << high);
        const bool rows = (by << high) >= y && ((by + 1) << high) <= y + h;
        for (u32 bx = x >> wide; bx <= (x + w - 1) >> wide; bx++)
            f(row.at((bx << wide) & 4095) >> shift & 16383, rows && (bx << wide) >= x && ((bx + 1) << wide) <= x + w);
    }
}
} // namespace

// The sum of what a mesh's header doesn't set.
u64 Gs::around() {
    if (around_changed_) {
        const Context& c = regs.ctx[0];
        u64 a = 0;
        for (const auto& b : surfaces_) // the same ones, where they were
            for (const u64 v : {u64(reinterpret_cast<uintptr_t>(b.get())), u64(b->page) << 40 | u64(b->width) << 24 | u64(b->psm) << 16 | u64(b->rows)})
                a = (a ^ v) * 0x9E3779B97F4A7C15ull, a ^= a >> 32;
        for (const u64 v : {c.tex1, c.miptbp1, c.miptbp2, c.scissor, c.fba, c.frame, c.zbuf, regs.texa, regs.fogcol, regs.colclamp, regs.pabe, regs.scanmsk})
            a = (a ^ v) * 0x9E3779B97F4A7C15ull, a ^= a >> 32;
        around_ = a, around_changed_ = false;
    }
    return around_;
}

// The part's place in what is remembered, null when it can't be: only headers of the usual registers, an indexed texture and a
// palette loaded whole by them. `good`: what is there is what the part would be drawn with now.
Gs::Remembered* Gs::remember(const Mesh& m, const MeshPart& part, bool& good) {
    T4R_PROBE(kRemember);
    good = false;
    const u32(*const h)[4] = part.head;
    const u64 tex0 = h[3][0] | u64(h[3][1]) << 32;
    const u32 psm = bits(tex0, 20, 6), cbp = bits(tex0, 37, 14);
    if ((h[0][2] & 0xFFFF) != 0xE68E || (h[1][2] & 0x7F) != 0x42 || (h[4][2] & 0x7F) != 0x47 || !(part.prim & 0x10) || part.prim >> 9 & 1 || !bits(regs.prmodecont, 0, 1) ||
        !indexed(psm) || bits(tex0, 55, 1) || bits(tex0, 61, 3) != 1)
        return nullptr;
    around();
    if (remembered_.size() > 6000)
        remembered_.clear();
    auto& all = remembered_[m.id];
    if (all.empty())
        all.resize(2 * m.parts.size());
    Remembered* const two = &all[2 * size_t(&part - m.parts.data())];
    const u32 blocks = is16(bits(tex0, 51, 4)) ? (psm == kT8 || psm == kT8H ? 2 : 1) : (psm == kT8 || psm == kT8H ? 4 : 1);
    for (int k = 0; k < 2; k++) {
        Remembered& r = two[k];
        if (!r.state || r.around != around_)
            continue;
        bool same = true;
        for (u32 b = 0; b < blocks; b++)
            same &= r.palette[b] == block_[(cbp + b) & 16383];
        if (!same)
            continue;
        bool stale = false;
        for (const u16 page : r.pages)
            stale |= page_stamp_[page] > r.stamp;
        if (stale) {
            u32 what = 0;
            for (const u16 b : r.blocks)
                what = mix(what, block_[b]);
            if (what != r.what)
                continue;
            r.stamp = stamp_;
        }
        if (k)
            std::swap(two[0], two[1]); // the one used last comes first
        good = true;
        return &two[0];
    }
    std::swap(two[0], two[1]);
    for (u32 b = 0; b < 4; b++)
        two[0].palette[b] = b < blocks ? block_[(cbp + b) & 16383] : 0;
    return &two[0];
}

void Gs::load_late_cluts() {
    if (late_cluts_.empty())
        return;
    std::vector<u64> now;
    now.swap(late_cluts_);
    for (const u64 v : now)
        load_clut(v);
}

void Gs::place(const Mesh& m, const MeshPart& part, const MeshPlace& place, const ModelAt& lit, u64 off, const std::function<void(const Vertex*)>& to) {
    const float ox = float(bits(off, 0, 16)), oy = float(bits(off, 32, 16));
    place_part(m, part, place, lit, [&](const Placed (&p)[3]) {
        Vertex v[3];
        for (int k = 0; k < 3; k++) {
            v[k].x = s32(p[k].x * 16 - ox), v[k].y = s32(p[k].y * 16 - oy), v[k].z = u32(p[k].z), v[k].fog = u8(p[k].fog);
            for (int c = 0; c < 4; c++)
                v[k].rgba[c] = u8(p[k].rgba[c]);
            v[k].s = p[k].s, v[k].t = p[k].t, v[k].q = p[k].q;
        }
        to(v);
    });
}

// ---- The shadow's mask: 256 by 512, one grey with an alpha where a fighter is -------------------------

namespace {
constexpr u32 kShadowPage = 0x1DB, kShadowWide = 4; // the buffer's name among the others
constexpr u64 kShadowOffset = 0x700000007800;       // the picture's middle is 2048, 2048
}

void Gs::shadow_starts() {
    const auto d = std::make_shared<DrawState>();
    d->fb = surface(kShadowPage, kShadowWide, kCT16, 512);
    d->x1 = 255, d->y1 = 511, d->fb16 = true;
    const auto inner = std::make_shared<DrawState>(*d);
    inner->x0 = inner->y0 = 1, inner->x1 = 254, inner->y1 = 510; // the edge stays empty: the floor reads it beyond
    Vertex v[2]{};
    v[1].x = 256 * 16, v[1].y = 512 * 16;
    const u32 st = u32(fill_->states.size());
    fill_->states.push_back(d), state_dirty_ = true;
    emit(v, 2, st, 6, true);
    shadow_state_ = inner;
}

void Gs::shadow_ends(u32 strength) {
    if (!shadow_state_)
        return;
    const Surface& s = *shadow_state_->fb;
    shadow_state_ = nullptr;
    const auto t = std::make_shared<Texture>();
    t->w = 256, t->h = 512;
    if (painter_) {
        t->drawn = true, t->page = s.page, t->psm = s.psm, t->ta1 = strength & 0xFF, t->aem = true;
    } else {
        flush();
        t->rgba.resize(256 * 512);
        for (size_t k = 0; k < t->rgba.size(); k++)
            t->rgba[k] = s.px[k] & 0x8000 ? 0x808080 | strength << 24 : 0;
    }
    shadow_ = t;
    looks_forget(&Material::shadow);
}

void Gs::silhouette(const Mesh& m, const MeshPart& part, const MeshPlace& at) {
    submit(); // what came before
    const std::shared_ptr<DrawState> s = shadow_state_;
    s->fb->dirty = true;
    stats.prims += part.count / 3;
    MeshPlace in = at;
    in.clip[3][0] -= float(bits(kShadowOffset, 0, 16)) / 16, in.clip[3][1] -= float(bits(kShadowOffset, 32, 16)) / 16;
    T4R_PROBE(kPaint);
    drawn_++, painter_->mesh(*s, m, part, in);
}

void Gs::mesh(const Mesh& m, const MeshPart& part, const MeshPlace& at, const ModelAt& lit) {
    if (shadow_state_) { // a silhouette
        const std::shared_ptr<DrawState> s = shadow_state_;
        u32 st = ~0u;
        place(m, part, at, lit, kShadowOffset, [&](const Vertex* v) {
            if (st == ~0u || st >= fill_->states.size() || fill_->states[st] != s)
                st = u32(fill_->states.size()), fill_->states.push_back(s), state_dirty_ = true;
            emit(v, 3, st, 4, true);
        });
        return;
    }
    gif(reinterpret_cast<const u8*>(part.head), 5, 1);
    path_[1] = {};
    write(0x00, part.prim);
    place(m, part, at, lit, regs.ctx[bits(part.prim, 9, 1)].xyoffset, [&](const Vertex* v) { emit(v, 3); });
}

// What a material is drawn with in a context's buffers.
std::shared_ptr<DrawState> Gs::look_state(const Material& look, const Context& c) {
    const auto d = std::make_shared<DrawState>();
    d->x0 = int(bits(c.scissor, 0, 11)), d->x1 = int(bits(c.scissor, 16, 11)), d->y0 = int(bits(c.scissor, 32, 11)), d->y1 = int(bits(c.scissor, 48, 11));
    const u32 fbw = bits(c.frame, 16, 6), fpsm = bits(c.frame, 24, 6), zpsm = bits(c.zbuf, 24, 4) | 0x30;
    d->x1 = std::min(d->x1, int(fbw) * 64 - 1);
    if (!fbw || d->x1 < d->x0 || d->y1 < d->y0)
        return nullptr;
    if (look.kept && !last_picture_) { // the first frame: nothing has been kept yet
        const auto t = std::make_shared<Texture>();
        t->w = t->h = 512, t->rgba.resize(512 * 512);
        last_picture_ = t;
    }
    d->tex = look.shadow ? shadow_ : look.kept ? last_picture_ : look.tex, d->pal = look.colours, d->tme = d->tex != nullptr, d->tcc = look.own_alpha, d->tfx = look.how;
    d->u = look.u, d->v = look.v, d->tw = float(look.u.size), d->th = float(look.v.size), d->linear = bits(c.tex1, 5, 1);
    d->fge = look.fog, d->abe = look.blend, d->layer = look.layer, d->ba = look.a, d->bb = look.b, d->bc = look.c, d->bd = look.d, d->fix = look.fix;
    d->ate = look.tested, d->atst = look.test, d->aref = look.least, d->afail = look.failed, d->ztst = look.depth, d->zwrite = !bits(c.zbuf, 32, 1);
    const int rows = d->y1 + 1;
    d->fb = surface(bits(c.frame, 0, 9), fbw, fpsm, rows);
    d->zb = surface(bits(c.zbuf, 0, 9), fbw, zpsm, rows);
    d->fb = surface(bits(c.frame, 0, 9), fbw, fpsm, rows);
    if (std::none_of(surfaces_.begin(), surfaces_.end(), [&](const auto& s) { return s.get() == d->zb; }))
        d->zb = nullptr, d->zwrite = false, d->ztst = 1;
    d->zmax = is16(zpsm) ? 0xFFFF : is24(zpsm) ? 0xFFFFFF : 0xFFFFFFFF;
    d->fb16 = is16(fpsm), d->fb24 = is24(fpsm), d->fbmsk = u32(c.frame >> 32);
    d->colclamp = bits(regs.colclamp, 0, 1), d->pabe = bits(regs.pabe, 0, 1), d->fba = bits(c.fba, 0, 1);
    for (int i = 0; i < 3; i++)
        d->fog[i] = bits(regs.fogcol, 8 * i, 8);
    return d;
}

// What has been drawn into a buffer, that part of it.
std::shared_ptr<const Texture> Gs::drawn_part(const Surface& s, int x0, int y0, int x1, int y1, u32 psm) {
    const auto t = std::make_shared<Texture>();
    t->x0 = std::clamp(x0, 0, s.stride - 1), t->y0 = std::clamp(y0, 0, s.rows - 1);
    t->w = std::min(x1, s.stride - 1) - t->x0 + 1, t->h = std::min(y1, s.rows - 1) - t->y0 + 1;
    if (painter_) {
        t->drawn = true, t->page = s.page, t->psm = psm;
        return t;
    }
    flush();
    t->rgba.resize(size_t(t->w) * size_t(t->h));
    for (int y = 0; y < t->h; y++)
        for (int x = 0; x < t->w; x++)
            t->rgba[size_t(y) * size_t(t->w) + size_t(x)] = s.px[size_t(t->y0 + y) * size_t(s.stride) + size_t(t->x0 + x)] & (psm == kCT24 ? 0xFFFFFF : 0xFFFFFFFF);
    return t;
}

void Gs::keep(u32 page) {
    const u64 frame = regs.ctx[1].frame;
    const auto d = std::make_shared<DrawState>();
    d->tex = drawn_part(*surface(bits(frame, 0, 9), bits(frame, 16, 6), bits(frame, 24, 6), 448), 0, 0, 639, 447, kCT32);
    d->fb = surface(page, 8, kCT32, 512);
    d->x1 = 511, d->y1 = 511, d->tme = d->fst = d->tcc = true, d->u = {0, 1024}, d->v = {0, 512};
    Vertex v[2]{};
    for (Vertex& a : v)
        std::fill(a.rgba, a.rgba + 4, u8(128));
    v[1].x = v[1].y = 512 * 16, v[1].s = 640, v[1].t = 448;
    const u32 st = u32(fill_->states.size());
    fill_->states.push_back(d), state_dirty_ = true;
    emit(v, 2, st, 6, true);
    last_picture_ = drawn_part(*d->fb, 0, 0, 511, 511, kCT32);
    looks_forget(&Material::kept);
}

void Gs::flat(const std::shared_ptr<const Material>& look, u32 prim, bool linear, std::span<const FlatCorner> corners) {
    const Context& c = regs.ctx[1]; // the flat things' own
    const auto same = [&](const Context& o) { return o.frame == c.frame && o.zbuf == c.zbuf && o.scissor == c.scissor && o.fba == c.fba; };
    if (flat_.look != look || flat_.prim != prim || flat_.linear != linear || flat_.drawn != drawn_ || flat_.around != around() || !same(flat_.in)) {
        const auto made = look_state(*look, c);
        if (!made)
            return;
        made->linear = linear, made->fst = prim & 0x100;
        if (made->fst)
            made->tw = made->th = 1;
        if (look->screen)
            made->tex = drawn_part(*made->fb, made->u.lo, made->v.lo, made->u.hi, made->v.hi, kCT24), made->tme = true;
        flat_ = {look, made, prim, linear, around(), drawn_, c};
    }
    const std::shared_ptr<DrawState> d = flat_.state;
    const u32 type = prim & 7;
    const int n = type == 6 ? 2 : 3;
    if (const size_t shapes = corners.size() / size_t(n); shapes && painter_ && painter_->takes_flats()) { // as they are
        state_dirty_ = true; // as below: the registers' own state is made anew after it
        submit(); // what came before
        if (painter_->flats(*d, {corners.first(shapes * size_t(n)), s32(bits(c.xyoffset, 0, 16)), s32(bits(c.xyoffset, 32, 16)), n == 2, !(prim & 8)})) {
            d->fb->dirty = true;
            if (d->zb && d->zwrite)
                d->zb->dirty = true;
            stats.prims += shapes;
            flat_.drawn = ++drawn_;
            return;
        }
    }
    u32 st = ~0u;
    for (size_t k = 0; k + size_t(n) <= corners.size(); k += size_t(n)) {
        Vertex v[3];
        for (int j = 0; j < n; j++) {
            const FlatCorner& from = corners[k + size_t(j)];
            v[j].x = from.x - s32(bits(c.xyoffset, 0, 16)), v[j].y = from.y - s32(bits(c.xyoffset, 32, 16)), v[j].z = from.z;
            for (int b = 0; b < 4; b++)
                v[j].rgba[b] = u8(from.rgba >> (8 * b));
            v[j].s = from.s, v[j].t = from.t, v[j].q = from.q;
        }
        if (off_screen(v, n, c.scissor))
            continue;
        if (st == ~0u || st >= fill_->states.size() || fill_->states[st] != d)
            st = u32(fill_->states.size()), fill_->states.push_back(d), state_dirty_ = true;
        emit(v, n, st, type, !(prim & 8));
    }
    flat_.drawn = drawn_;
}

std::shared_ptr<DrawState>& Gs::look_of(const std::shared_ptr<const Material>& made) {
    if (const u64 now = around(); now != looks_[looks_now_].around || !looks_[looks_now_].seen) {
        u32 to = 0;
        for (u32 k = 0; k < std::size(looks_); k++) {
            if (looks_[k].seen && looks_[k].around == now) {
                to = k;
                break;
            }
            if (looks_[k].seen < looks_[to].seen)
                to = k;
        }
        looks_now_ = to;
        if (!looks_[to].seen || looks_[to].around != now)
            looks_[to].all.clear(), looks_[to].changing.clear(), looks_[to].around = now;
    }
    Looks& l = looks_[looks_now_];
    l.seen = syncs_;
    u16& slot = made->slot[looks_now_];
    if (slot >= l.all.size() || l.all[slot].of != made) {
        if (l.all.size() >= 4096)
            l.all.clear(), l.changing.clear();
        slot = u16(l.all.size());
        if (made->shadow || made->kept)
            l.changing.push_back(slot);
        l.all.push_back({made, nullptr, 0});
    }
    l.all[slot].seen = syncs_;
    return l.all[slot].state;
}

void Gs::looks_forget(bool Material::*of) {
    for (Looks& l : looks_)
        for (const u16 k : l.changing)
            if ((*l.all[k].of).*of)
                l.all[k].state = nullptr;
}

void Gs::looks_tidy() {
    for (u32 set = 0; set < std::size(looks_); set++) {
        Looks& l = looks_[set];
        if (std::erase_if(l.all, [&](const Look& e) { return syncs_ - e.seen > 60; }) == 0)
            continue;
        l.changing.clear();
        for (u32 k = 0; k < l.all.size(); k++) {
            l.all[k].of->slot[set] = u16(k);
            if (l.all[k].of->shadow || l.all[k].of->kept)
                l.changing.push_back(u16(k));
        }
    }
}

void Gs::to_window(MeshPlace& at, u64 xyoffset) {
    const float ox = float(bits(xyoffset, 0, 16)) / 16, oy = float(bits(xyoffset, 32, 16)) / 16;
    for (auto& row : at.clip)
        row[0] -= ox * row[3], row[1] -= oy * row[3];
}

const std::shared_ptr<DrawState>& Gs::look_drawn(const std::shared_ptr<const Material>& made) {
    if (const std::shared_ptr<DrawState>& known = look_of(made))
        return known;
    std::shared_ptr<DrawState> state = look_state(*made, regs.ctx[0]);
    return look_of(made) = std::move(state); // asked again: the buffers may not have been there yet
}

void Gs::whole(const std::shared_ptr<const Material>& made, const Mesh& m, const MeshPart& part, const MeshPlace& at) {
    submit(); // what came before
    DrawState* const s = look_drawn(made).get(); // the table keeps it
    if (!s)
        return;
    s->fb->dirty = true;
    if (s->zb && s->zwrite)
        s->zb->dirty = true;
    stats.prims += part.count / 3;
    T4R_PROBE(kPaint);
    drawn_++, painter_->mesh(*s, m, part, at);
}

void Gs::mesh(const std::shared_ptr<const Material>& made, const Mesh& m, const MeshPart& part, const MeshPlace& at, const ModelAt& lit, bool taken) {
    if (taken) {
        MeshPlace in = at;
        to_window(in, window());
        return whole(made, m, part, in);
    }
    const Context& c = regs.ctx[0];
    const std::shared_ptr<DrawState> s = look_drawn(made);
    if (!s)
        return;
    u32 st = ~0u;
    place(m, part, at, lit, c.xyoffset, [&](const Vertex* v) {
        if (off_screen(v, 3, c.scissor))
            return;
        if (st == ~0u || st >= fill_->states.size() || fill_->states[st] != s) // the list may have gone on
            st = u32(fill_->states.size()), fill_->states.push_back(s), state_dirty_ = true;
        emit(v, 3, st, 4, !(part.prim & 8));
    });
}

void Gs::mesh(const Mesh& m, const MeshPart& part, const MeshPlace& place) {
    const auto draw = [&](const DrawState& s) {
        s.fb->dirty = true;
        if (s.zb && s.zwrite)
            s.zb->dirty = true;
        stats.prims += part.count / 3;
        MeshPlace at = place; // the window's, in pixels
        const Context& c = regs.ctx[bits(part.prim, 9, 1)];
        const float ox = float(bits(c.xyoffset, 0, 16)) / 16, oy = float(bits(c.xyoffset, 32, 16)) / 16;
        for (auto& row : at.clip)
            row[0] -= ox * row[3], row[1] -= oy * row[3];
        T4R_PROBE(kPaint);
        drawn_++, painter_->mesh(s, m, part, at);
    };
    bool good = false;
    submit(); // what came before
    Remembered* const r = remember(m, part, good);
    if (good) {
        const u32(*const h)[4] = part.head;
        const auto reg = [&](int k) { return h[k][0] | u64(h[k][1]) << 32; };
        Context& c = regs.ctx[0];
        regs.prim = part.prim, c.alpha = reg(1), c.clamp = reg(2), c.tex0 = reg(3), c.test = reg(4);
        queued_ = 0, strip_ = 0, path_[1] = {}, state_dirty_ = true;
        // The palette's buffer is filled when something else needs it.
        const auto where = [](u64 v) { return bits(v, 56, 5) << 8 | bits(v, 20, 6); };
        const bool all = bits(c.tex0, 20, 6) == kT8 || bits(c.tex0, 20, 6) == kT8H;
        std::erase_if(late_cluts_, [&](u64 v) { return all || where(v) == where(c.tex0); });
        late_cluts_.push_back(c.tex0);
        stats.remembered++;
        draw(*r->state);
        return;
    }
    {
        T4R_PROBE(kRegisters);
        gif(reinterpret_cast<const u8*>(part.head), 5, 1);
        path_[1] = {}; // the strip's tag would follow
        write(0x00, part.prim);
    }
    const u32 st = draw_state();
    if (st == ~0u)
        return;
    if (r) {
        r->state = nullptr;
        const DrawState& d = *fill_->states[st];
        if (d.tex && !d.tex->drawn && d.fb) {
            Remembered& e = *r;
            e.state = fill_->states[st], e.around = around(), e.stamp = stamp_, e.what = 0;
            e.pages.clear(), e.blocks.clear();
            const u64 tex0 = regs.ctx[0].tex0;
            const u32 tbp = bits(tex0, 0, 14), tbw = std::max(1u, bits(tex0, 14, 6)), psm = bits(tex0, 20, 6);
            each_block(psm, tbp, tbw, u32(d.tex->x0), u32(d.tex->y0), u32(d.tex->w), u32(d.tex->h), [&](u32 b, bool) {
                e.blocks.push_back(u16(b)), e.what = mix(e.what, block_[b]);
                if (std::find(e.pages.begin(), e.pages.end(), u16(b >> 5)) == e.pages.end())
                    e.pages.push_back(u16(b >> 5));
            });
        }
    }
    draw(*fill_->states[st]);
    fill_->states.erase(fill_->states.begin(), fill_->states.end() - 1);
}

void Gs::packed(u32 reg, const u8* q, Path&) {
    switch (reg) {
    case 0x1:
        rgba_[0] = q[0], rgba_[1] = q[4], rgba_[2] = q[8], rgba_[3] = q[12];
        q_ = packed_q_;
        break;
    case 0x2: s_ = qf(q), t_ = qf(q + 4), packed_q_ = qf(q + 8); break;
    case 0x3: u_ = u16(q32(q) & 0x3FFF), v_ = u16(q32(q + 4) & 0x3FFF); break;
    case 0x4: kick(s32(q32(q) & 0xFFFF), s32(q32(q + 4) & 0xFFFF), q32(q + 8) >> 4 & 0xFFFFFF, q32(q + 12) >> 4 & 0xFF, !(q[13] & 0x80)); break;
    case 0x5: kick(s32(q32(q) & 0xFFFF), s32(q32(q + 4) & 0xFFFF), q32(q + 8), fog_, !(q[13] & 0x80)); break;
    case 0xA: fog_ = u8(q32(q + 12) >> 4); break;
    case 0xE: write(q[8] & 0x7F, q64(q)); break;
    case 0xF: break;
    default: write(u8(reg), q64(q)); break;
    }
}

void Gs::write(u8 r, u64 v) {
    auto set = [&](u64& dst) {
        if (dst != v)
            dst = v, state_dirty_ = around_changed_ = true;
    };
    const int c = r & 1; // most context registers come in pairs, context 1 first
    switch (r) {
    case 0x00:
        set(regs.prim);
        queued_ = 0, strip_ = 0;
        break;
    case 0x01:
        rgba_[0] = u8(v), rgba_[1] = u8(v >> 8), rgba_[2] = u8(v >> 16), rgba_[3] = u8(v >> 24);
        {
            const u32 qb = u32(v >> 32);
            q_ = qf(reinterpret_cast<const u8*>(&qb));
        }
        break;
    case 0x02: {
        const u32 sb = u32(v), tb = u32(v >> 32);
        s_ = qf(reinterpret_cast<const u8*>(&sb)), t_ = qf(reinterpret_cast<const u8*>(&tb));
        break;
    }
    case 0x03: u_ = u16(v & 0x3FFF), v_ = u16((v >> 16) & 0x3FFF); break;
    case 0x04: case 0x0C: kick(s32(v & 0xFFFF), s32(v >> 16 & 0xFFFF), u32(v >> 32) & 0xFFFFFF, u32(v >> 56), r == 0x04); break;
    case 0x05: case 0x0D: kick(s32(v & 0xFFFF), s32(v >> 16 & 0xFFFF), u32(v >> 32), fog_, r == 0x05); break;
    case 0x06: case 0x07:
        load_clut(v);
        set(regs.ctx[c].tex0);
        break;
    case 0x08: case 0x09: set(regs.ctx[c].clamp); break;
    case 0x0A: fog_ = u8(v >> 56); break;
    case 0x14: case 0x15: set(regs.ctx[c].tex1); break;
    case 0x16: case 0x17: { // TEX2: the CLUT half of TEX0
        constexpr u64 kMask = 0xFFFFFFE003F00000ull;
        v = (regs.ctx[c].tex0 & ~kMask) | (v & kMask);
        load_clut(v);
        set(regs.ctx[c].tex0);
        break;
    }
    case 0x18: case 0x19: set(regs.ctx[c].xyoffset); break;
    case 0x1A: set(regs.prmodecont); break;
    case 0x1B: set(regs.prmode); break;
    case 0x1C: regs.texclut = v; break;
    case 0x22: set(regs.scanmsk); break;
    case 0x34: case 0x35: set(regs.ctx[c].miptbp1); break;
    case 0x36: case 0x37: set(regs.ctx[c].miptbp2); break;
    case 0x3B: set(regs.texa); break;
    case 0x3D: set(regs.fogcol); break;
    case 0x40: case 0x41: set(regs.ctx[c].scissor); break;
    case 0x42: case 0x43: set(regs.ctx[c].alpha); break;
    case 0x44: regs.dimx = v; break;
    case 0x45: regs.dthe = v; break;
    case 0x46: set(regs.colclamp); break;
    case 0x47: case 0x48: set(regs.ctx[1 - c].test); break;
    case 0x49: set(regs.pabe); break;
    case 0x4A: case 0x4B: set(regs.ctx[c].fba); break;
    case 0x4C: case 0x4D: set(regs.ctx[c].frame); break;
    case 0x4E: case 0x4F: set(regs.ctx[c].zbuf); break;
    case 0x50: regs.bitbltbuf = v; break;
    case 0x51: regs.trxpos = v; break;
    case 0x52: regs.trxreg = v; break;
    case 0x53: regs.trxdir = v; start_transfer(); break;
    case 0x54: image(reinterpret_cast<const u8*>(&v), 8); break;
    default: break; // TEXFLUSH and the signal registers
    }
}

// ---- Transfers ------------------------------------------------------------------------------------

void Gs::touch(u32 psm, u32 bp, u32 bw, u32 x, u32 y, u32 w, u32 h) {
    if (!w || !h)
        return;
    load_late_cluts(); // what they read is about to change
    const PsmInfo& i = psm_info(psm);
    const u32 span = bw >> (i.page_w - 6);
    stamp_++;
    u32 lo = ~0u, hi = 0;
    for (u32 py = y >> i.page_h; py <= (y + h - 1) >> i.page_h; py++)
        for (u32 px = x >> i.page_w; px <= (x + w - 1) >> i.page_w; px++) {
            const u32 p = (bp >> 5) + py * span + px;
            page_stamp_[p & 511] = stamp_;
            if (bp & 31)
                page_stamp_[(p + 1) & 511] = stamp_;
            lo = std::min(lo, p), hi = std::max(hi, p + 1);
        }
    release_overlaps(lo, hi, nullptr, true);
}

void Gs::start_transfer() {
    const u64 b = regs.bitbltbuf, p = regs.trxpos, r = regs.trxreg;
    xfer_.active = false;
    if (bits(regs.trxdir, 0, 2) == 2)
        return local_copy();
    if (bits(regs.trxdir, 0, 2) != 0)
        return;
    xfer_ = {true, bits(b, 56, 6), bits(b, 32, 14), bits(b, 48, 6), bits(p, 32, 11), bits(p, 48, 11), bits(r, 0, 12), bits(r, 32, 12), 0, 0, 0, 0};
    stats.transfers++;
    if (!xfer_.w || !xfer_.h)
        xfer_.active = false;
    else
        touch(xfer_.psm, xfer_.bp, xfer_.bw, xfer_.x, xfer_.y, xfer_.w, xfer_.h);
}


// A block sent in parts: what it was, then each part in its order. A part sent again takes the place of the one before, so
// the same parts sent every frame make the same number every frame.
u32 Gs::block_part(u32 block, u32 where, u32 id) {
    Parts& p = parts_[block];
    if (p.id != block_[block]) // something else has written it since
        p.base = block_[block], p.count = 0;
    u32 n = 0;
    for (u32 i = 0; i < p.count; i++)
        if (p.part[i][0] != where)
            p.part[n++] = p.part[i];
    if (n == p.part.size()) {
        p.base = mix(mix(p.base, p.part[0][0]), p.part[0][1]);
        std::move(p.part.begin() + 1, p.part.end(), p.part.begin());
        n--;
    }
    p.part[n++] = {where, id};
    p.count = n;
    u32 h = p.base;
    for (u32 i = 0; i < n; i++)
        h = mix(mix(h, p.part[i][0]), p.part[i][1]);
    return p.id = h;
}

// Notes a transfer that comes whole and in a common format; the others are done as they come.
bool Gs::note_image(const u8* d, size_t n) {
    const Transfer& t = xfer_;
    const u32 size = psm_info(t.psm).bits;
    const size_t bytes = size_t(t.w) * t.h * size / 8;
    if (t.px || t.py || t.bits || n < bytes || t.x + t.w > 2048 || t.y + t.h > 2048 || (t.psm != kCT32 && t.psm != kCT16 && t.psm != kT8 && t.psm != kT4) || (size_t(t.w) * size & 7))
        return false;
    if (noted_.size() >= 4096)
        settle();
    const u32 what = mix(mix(content(d, bytes), t.psm), t.w << 12 | t.h);
    u32 k = 0;
    each_block(t.psm, t.bp, t.bw, t.x, t.y, t.w, t.h, [&](u32 b, bool all) {
        const u32 id = mix(what, k);
        block_[b] = all ? id : block_part(b, mix(mix(mix(mix(t.bp, t.bw << 8 | t.psm), t.x << 12 | t.y), t.w << 12 | t.h), k), id);
        k++;
        noted_blocks_.push_back(u16(b));
    });
    Noted e{d, 0, bytes, t.psm, t.bp, t.bw, t.x, t.y, t.w, t.h, what};
    if (!data_stays) {
        e.data = nullptr, e.at = kept_.size();
        kept_.insert(kept_.end(), d, d + bytes);
    }
    noted_.push_back(e);
    xfer_.active = false;
    return true;
}

// The noted transfers, done.
void Gs::settle() {
    if (noted_.empty() && held_.empty())
        return;
    const Clock clock(stats.transfer_ms);
    const Transfer was = xfer_;
    const auto put = [&](const Noted& e, const u8* data) {
        xfer_ = {true, e.psm, e.bp, e.bw, e.x, e.y, e.w, e.h, 0, 0, 0, 0};
        copy_image(data, e.bytes);
    };
    for (const Held& h : held_)
        put(h.e, h.bytes.data());
    skip_covered();
    for (size_t k = 0; k < noted_.size(); k++)
        if (!noted_skip_[k])
            put(noted_[k], noted_[k].data ? noted_[k].data : kept_.data() + noted_[k].at);
    xfer_ = was;
    for (const auto* blocks : {&held_blocks_, &noted_blocks_})
        for (const u16 b : *blocks)
            block_mem_[b] = block_[b];
    noted_.clear(), noted_blocks_.clear(), kept_.clear();
    held_.clear(), held_blocks_.clear(), held_block_.assign(held_block_.size(), false);
}

// One that a later one covers exactly need not be done: often half of them. The last of each place, by a small table.
void Gs::skip_covered() {
    std::array<u16, 1024> last; // index + 1
    last.fill(0);
    noted_skip_.assign(noted_.size(), 0);
    for (size_t k = noted_.size(); k-- > 0;) {
        const Noted& e = noted_[k];
        u16& at = last[mix(mix(e.bp, e.psm << 24 | e.w << 12 | e.h), e.x << 12 | e.y) >> 22];
        if (at && same_place(noted_[at - 1u], e))
            noted_skip_[k] = 1;
        else
            at = u16(k + 1);
    }
}

// The noted ones among those held: the data they point to may go.
void Gs::hold_noted() {
    constexpr size_t kMost = 256, kMostBytes = 2u << 20;
    skip_covered();
    for (size_t k = 0; k < noted_.size(); k++) {
        if (noted_skip_[k])
            continue;
        const Noted& e = noted_[k];
        const u8* const data = e.data ? e.data : kept_.data() + e.at;
        const auto at = std::find_if(held_.begin(), held_.end(), [&](const Held& h) { return same_place(h.e, e); });
        if (at == held_.end()) {
            held_.push_back({e, {data, data + e.bytes}});
            continue;
        }
        if (at->e.what != e.what)
            at->bytes.assign(data, data + e.bytes);
        at->e = e;
        std::rotate(at, at + 1, held_.end()); // now the newest
    }
    for (const u16 b : noted_blocks_)
        if (!held_block_[b])
            held_block_[b] = true, held_blocks_.push_back(b);
    noted_.clear(), noted_blocks_.clear(), kept_.clear();
    size_t bytes = 0;
    for (const Held& h : held_)
        bytes += h.bytes.size();
    if (held_.size() > kMost || bytes > kMostBytes)
        settle();
}

// Pages written in another way.
void Gs::pages_changed(u32 page0, u32 page1) {
    load_late_cluts();
    stamp_++;
    for (u32 p = page0; p < page1; p++) {
        page_stamp_[p & 511] = stamp_;
        for (u32 b = 0; b < 32; b++)
            block_[(p & 511) * 32 + b] = block_mem_[(p & 511) * 32 + b] = mix(0x2545F491u, ++fresh_);
    }
}

void Gs::image(const u8* d, size_t n) {
    T4R_PROBE(kImage);
    if (!xfer_.active || note_image(d, n))
        return;
    settle();
    const Transfer& t = xfer_;
    const Clock clock(stats.transfer_ms);
    each_block(t.psm, t.bp, t.bw, t.x, t.y, t.w, t.h, [&](u32 b, bool) { block_[b] = block_mem_[b] = mix(0x2545F491u, ++fresh_); });
    copy_image(d, n);
}

void Gs::copy_image(const u8* d, size_t n) {
    Transfer& t = xfer_;
    const u32 pb = psm_info(t.psm).bits;
    const u32 mask = pb == 32 ? ~0u : (1u << pb) - 1;
    size_t i = 0;
    Vram::Row row = Vram::row(t.psm, t.bp, t.bw, t.y + t.py);
    u64 acc = t.carry;
    u32 have = t.bits;
    // Whole bytes and halves and words, a row at a time.
    if (t.psm == kT8 || t.psm == kCT32 || t.psm == kCT16) {
        const size_t size = pb / 8;
        while (t.active && have == 0 && n - i >= size) {
            const u32 count = u32(std::min<size_t>(t.w - t.px, (n - i) / size));
            u8* const mem = vram_.mem.data();
            const u32 x0 = t.x + t.px;
            const auto copy = [&]<size_t kSize>() {
                for (u32 x = 0; x < count; x++)
                    std::memcpy(mem + size_t(row.at((x0 + x) & 2047)) * kSize, d + i + x * kSize, kSize);
            };
            size == 1 ? copy.template operator()<1>() : size == 2 ? copy.template operator()<2>() : copy.template operator()<4>();
            i += count * size;
            if ((t.px += count) == t.w) {
                t.px = 0;
                if (++t.py == t.h)
                    t.active = false;
                else
                    row = Vram::row(t.psm, t.bp, t.bw, (t.y + t.py) & 2047);
            }
        }
    }
    while (t.active) {
        while (have < pb) {
            if (i >= n) {
                t.carry = u32(acc), t.bits = have;
                return;
            }
            acc |= u64(d[i++]) << have;
            have += 8;
        }
        vram_.write_at(t.psm, row.at((t.x + t.px) & 2047), u32(acc) & mask);
        acc >>= pb, have -= pb;
        if (++t.px == t.w) {
            t.px = 0;
            if (++t.py == t.h)
                t.active = false;
            else
                row = Vram::row(t.psm, t.bp, t.bw, (t.y + t.py) & 2047);
        }
    }
}

void Gs::local_copy() {
    const u64 b = regs.bitbltbuf, p = regs.trxpos, r = regs.trxreg;
    const u32 w = bits(r, 0, 12), h = bits(r, 32, 12);
    const u32 sp = bits(b, 24, 6), sb = bits(b, 0, 14), sw = bits(b, 16, 6), dp = bits(b, 56, 6), db = bits(b, 32, 14), dw = bits(b, 48, 6);
    const u32 sx = bits(p, 0, 11), sy = bits(p, 16, 11), dx = bits(p, 32, 11), dy = bits(p, 48, 11), dir = bits(p, 59, 2);
    if (!w || !h)
        return;
    sync();
    settle();
    touch(dp, db, dw, dx, dy, w, h);
    each_block(dp, db, dw, dx, dy, w, h, [&](u32 b, bool) { block_[b] = block_mem_[b] = mix(0x2545F491u, ++fresh_); });
    stats.transfers++;
    for (u32 j = 0; j < h; j++) {
        const u32 y = (dir & 1) ? h - 1 - j : j;
        const Vram::Row rs = Vram::row(sp, sb, sw, (sy + y) & 2047), rd = Vram::row(dp, db, dw, (dy + y) & 2047);
        for (u32 i = 0; i < w; i++) {
            const u32 x = (dir & 2) ? w - 1 - i : i;
            vram_.write_at(dp, rd.at((dx + x) & 2047), vram_.read_at(sp, rs.at((sx + x) & 2047)));
        }
    }
}

// ---- CLUT -----------------------------------------------------------------------------------------

// The colours out of the transfer that is to bring them, if it is still to be done: for sixteen of them all the others need not be. A limb's ribbon has a
// palette of its own in every field, and all that came before it went to the memory each time.
bool Gs::noted_palette(u32 cbp, u32 n, Colours& to) const {
    const u32 blocks = n == 256 ? 4 : 1;
    const auto touches = [&](const Noted& e) {
        bool is = false;
        each_block(e.psm, e.bp, e.bw, e.x, e.y, e.w, e.h, [&](u32 b, bool) { is |= ((b - cbp) & 16383) < blocks; });
        return is;
    };
    const Noted* from = nullptr;
    const u8* data = nullptr;
    for (size_t k = noted_.size(); !from && k-- > 0;)
        if (touches(noted_[k]))
            from = &noted_[k], data = from->data ? from->data : kept_.data() + from->at;
    for (size_t k = held_.size(); !from && k-- > 0;) // these came before
        if (touches(held_[k].e))
            from = &held_[k].e, data = held_[k].bytes.data();
    if (!from || from->psm != kCT32 || from->bp != cbp || from->x || from->y || (n == 256 ? from->w != 16 || from->h != 16 : from->w != 8 || from->h != 2))
        return false;
    for (u32 i = 0; i < n; i++) {
        const u32 x = (i & 7) | (n == 256 ? i >> 1 & 8 : 0), y = n == 256 ? (i >> 5) * 2 | (i >> 3 & 1) : i >> 3;
        std::memcpy(&to[i], data + 4 * (size_t(y) * from->w + x), 4);
    }
    return true;
}

void Gs::load_clut(u64 tex0) {
    load_late_cluts();
    T4R_PROBE(kPalette);
    const u32 psm = bits(tex0, 20, 6), cbp = bits(tex0, 37, 14), cpsm = bits(tex0, 51, 4), csm = bits(tex0, 55, 1),
              csa = bits(tex0, 56, 5), cld = bits(tex0, 61, 3);
    if (!indexed(psm))
        return;
    bool load = false;
    switch (cld) {
    case 1: load = true; break;
    case 2: load = true, cbp0_ = cbp; break;
    case 3: load = true, cbp1_ = cbp; break;
    case 4: load = cbp0_ != cbp, cbp0_ = cbp; break;
    case 5: load = cbp1_ != cbp, cbp1_ = cbp; break;
    default: break;
    }
    if (!load)
        return;
    const u32 n = psm == kT8 || psm == kT8H ? 256 : 16;
    const u32 first = csa & 15;
    // A palette may sit where something was drawn.
    release_overlaps(cbp >> 5, (cbp >> 5) + 1, nullptr, false);
    // Loaded before, with the same in its blocks? (csm 1 reads a line of a picture: not kept)
    u64 key = 0;
    Colours* e = nullptr;
    if (csm == 0) {
        const u32 blocks = is16(cpsm) ? (n == 256 ? 2 : 1) : (n == 256 ? 4 : 1);
        u32 a = mix(cpsm, n), b = is16(cpsm) ? mix(u32(regs.texa), u32(regs.texa >> 32)) : 0;
        for (u32 k = 0; k < blocks; k++) {
            const u32 id = block_[(cbp + k) & 16383];
            a = mix(a, id), b = mix(b + 0x1B873593u, id);
        }
        key = (u64(a) << 32 | b) | 1;
        if (const auto it = loads_.find(key); it != loads_.end())
            e = &it->second;
    }
    Colours once;
    if (!e && csm == 0 && cpsm == kCT32 && noted_palette(cbp, n, once)) {
        if (loads_.size() >= kPalettesKept)
            loads_.clear();
        e = &(loads_[key] = once);
    }
    if (!e) {
        settle();
        if (loads_.size() >= kPalettesKept)
            loads_.clear();
        e = csm == 0 ? &loads_[key] : &once;
        if (csm)
            key = u64(++fresh_) << 1;
        Vram::Row row{};
        for (u32 i = 0; i < n; i++) {
            u32 c;
            if (csm == 0) { // rows of 8, in blocks of 16 by 2
                if ((i & 7) == 0)
                    row = Vram::row(cpsm, cbp, 1, n == 256 ? (i >> 5) * 2 | (i >> 3 & 1) : i >> 3);
                const u32 at = row.at((i & 7) | (n == 256 ? i >> 1 & 8 : 0));
                if (cpsm == kCT32)
                    std::memcpy(&c, vram_.mem.data() + size_t(at) * 4, 4);
                else
                    c = vram_.read_at(cpsm, at);
            } else {
                c = vram_.read(cpsm, cbp, bits(regs.texclut, 0, 6), bits(regs.texclut, 6, 6) * 16 + i, bits(regs.texclut, 12, 10));
            }
            if (is16(cpsm))
                c = ct16_to_32(c, bits(regs.texa, 0, 8), bits(regs.texa, 32, 8), bits(regs.texa, 15, 1));
            (*e)[i] = c;
        }
    }
    for (u32 k = 0; k < n / 16; k++) {
        const u32 slot = (first + k) & 15, id = mix(mix(u32(key), u32(key >> 32)), k);
        if (clut_id_[slot] == id)
            continue;
        clut_id_[slot] = id;
        std::copy_n(e->data() + 16 * k, 16, clut_.data() + 16 * slot);
        state_dirty_ = true;
    }
}

// The buffer's colours from `csa` on, as a texture of so many has them.
std::shared_ptr<const std::array<u32, 256>> Gs::palette(u32 csa, u32 entries) {
    load_late_cluts();
    u32 a = mix(0x811C9DC5u, entries), b = 0;
    for (u32 k = 0; k < entries / 16; k++) {
        const u32 id = clut_id_[(csa + k) & 15];
        a = mix(a, id), b = mix(b + 0x1B873593u, id);
    }
    const u64 key = (u64(a) << 32 | b) | 1;
    if (palettes_.size() >= kPalettesKept)
        palettes_.clear();
    std::shared_ptr<const Colours>& e = palettes_[key];
    if (!e) {
        auto p = std::make_shared<Colours>();
        for (u32 i = 0; i < entries; i++)
            (*p)[i] = clut_[(csa * 16 + i) & 255];
        e = std::move(p);
    }
    return e;
}

// ---- Surfaces -------------------------------------------------------------------------------------

namespace {
// Rows [y0, y1) between a surface and the memory; each row's pixels are units of their own, so rows can go on any thread.
template <bool kStore, class Unit> void move_rows(Surface& s, u8* mem, int y0, int y1) {
    const u32 keep = is24(s.psm) ? 0xFF000000 : 0;
    for (int y = y0; y < y1; y++) {
        const Vram::Row r = Vram::row(s.psm, s.page * 32, s.width, u32(y));
        u32* px = s.px.data() + size_t(y) * size_t(s.stride);
        for (int x = 0; x < s.stride; x++) {
            u8* at = mem + size_t(r.at(u32(x))) * sizeof(Unit);
            Unit v;
            if (!kStore || keep)
                std::memcpy(&v, at, sizeof v);
            if constexpr (kStore) {
                v = keep ? Unit((v & keep) | (px[x] & ~keep)) : Unit(px[x]);
                std::memcpy(at, &v, sizeof v);
            } else {
                px[x] = u32(v) & ~keep;
            }
        }
    }
}
template <bool kStore> void move_surface(Surface& s, Vram& m, Workers& w, int y0, int y1) {
    constexpr int kRows = 16;
    w.run(size_t((y1 - y0 + kRows - 1) / kRows), [&](size_t i) {
        const int a = y0 + int(i) * kRows, b = std::min(y1, a + kRows);
        if (is16(s.psm))
            move_rows<kStore, u16>(s, m.mem.data(), a, b);
        else
            move_rows<kStore, u32>(s, m.mem.data(), a, b);
    });
}
void load_surface(Surface& s, Vram& m, Workers& w, int y0, int y1) { move_surface<false>(s, m, w, y0, y1); }
void store_surface(Surface& s, Vram& m, Workers& w) { move_surface<true>(s, m, w, 0, s.rows); }
} // namespace

// The surfaces sharing pages with [page0, page1): written back, and forgotten when `drop`.
void Gs::release_overlaps(u32 page0, u32 page1, const Surface* keep, bool drop) {
    for (size_t i = 0; i < surfaces_.size();) {
        Surface* s = surfaces_[i].get();
        if (s == keep || s->first_page() >= page1 || s->end_page() <= page0) {
            i++;
            continue;
        }
        if (s->dirty && !painter_) {
            flush();
            settle();
            const Clock clock(stats.surface_ms);
            store_surface(*s, vram_, *workers_);
            s->dirty = false;
            pages_changed(s->first_page(), s->end_page());
        }
        if (const u32 across = std::max(1u, s->width >> (psm_info(s->psm).page_w - 6)); drop && painter_ && page0 >= s->first_page() + across) {
            flush(); // the painter still has the rows above
            s->rows = int((page0 - s->first_page()) / across) << psm_info(s->psm).page_h;
            state_dirty_ = around_changed_ = true;
            i++;
            continue;
        }
        if (drop) {
            flush();
            surfaces_.erase(surfaces_.begin() + long(i));
            state_dirty_ = around_changed_ = true;
        } else {
            i++;
        }
    }
}

Surface* Gs::surface(u32 page, u32 width, u32 psm, int rows) {
    const u32 ph = 1u << psm_info(psm).page_h;
    rows = int((u32(rows) + ph - 1) & ~(ph - 1));
    Surface* s = nullptr;
    for (auto& p : surfaces_)
        if (p->page == page && p->width == width && p->psm == psm)
            s = p.get();
    if (!s) {
        around_changed_ = true;
        surfaces_.push_back(std::make_unique<Surface>());
        s = surfaces_.back().get();
        s->page = page, s->width = width, s->psm = psm, s->stride = int(width) * 64;
    }
    if (s->rows < rows) {
        around_changed_ = true;
        flush(); // the pixels move
        const int old = s->rows;
        if (painter_) {
            s->rows = rows;
            release_overlaps(s->first_page(), s->end_page(), s, true);
            return s;
        }
        s->px.resize(size_t(rows) * size_t(s->stride));
        s->rows = rows;
        release_overlaps(s->first_page(), s->end_page(), s, true);
        settle();
        const Clock clock(stats.surface_ms);
        load_surface(*s, vram_, *workers_, old, rows);
    }
    return s;
}

// ---- Textures -------------------------------------------------------------------------------------

namespace {
constexpr size_t kDecodedMost = 12u << 20; // bytes of decoded textures kept
}

std::shared_ptr<const Texture> Gs::texture(const Context& c) {
    const u32 tbp = bits(c.tex0, 0, 14), tbw = std::max(1u, bits(c.tex0, 14, 6)), psm = bits(c.tex0, 20, 6);
    const int tw = 1 << std::min(10u, bits(c.tex0, 26, 4)), th = 1 << std::min(10u, bits(c.tex0, 30, 4));
    // The rectangle the wrap rules can reach.
    auto range = [](u32 mode, int n, int lo, int hi, int& a, int& b) {
        a = 0, b = n - 1;
        if (mode == 2)
            a = std::min(lo, hi), b = std::max(lo, hi);
        else if (mode == 3)
            a = hi, b = hi | lo;
    };
    int x0, x1, y0, y1;
    range(bits(c.clamp, 0, 2), tw, int(bits(c.clamp, 4, 10)), int(bits(c.clamp, 14, 10)), x0, x1);
    range(bits(c.clamp, 2, 2), th, int(bits(c.clamp, 24, 10)), int(bits(c.clamp, 34, 10)), y0, y1);
    const bool idx = indexed(psm);
    const u64 texa = idx || psm == kCT32 || psm == kZ32 ? 0 : (regs.texa & 0x000000FF000080FFull);
    const std::array<u64, 2> key{u64(tbp) | u64(tbw) << 14 | u64(psm) << 20 | u64(texa & 0xFF) << 26 | u64(texa >> 15 & 1) << 34 | u64(texa >> 32) << 35,
                                 u64(x0) | u64(x1) << 16 | u64(y0) << 32 | u64(y1) << 48};
    auto& bucket = cache_[(key[0] * 0x9E3779B97F4A7C15ull ^ key[1] * 0xC2B2AE3D27D4EB4Full) >> 56];
    Cached* hit = nullptr;
    for (Cached& e : bucket)
        if (e.key == key)
            hit = &e;
    if (!hit) {
        bucket.push_back({});
        hit = &bucket.back();
        hit->key = key;
        const PsmInfo& i = psm_info(psm);
        const u32 span = tbw >> (i.page_w - 6);
        for (u32 py = u32(y0) >> i.page_h; py <= u32(y1) >> i.page_h; py++)
            for (u32 px = u32(x0) >> i.page_w; px <= u32(x1) >> i.page_w; px++) {
                const u32 p = (tbp >> 5) + py * span + px;
                hit->pages.push_back(p & 511);
                if (tbp & 31)
                    hit->pages.push_back((p + 1) & 511);
            }
        std::sort(hit->pages.begin(), hit->pages.end());
        hit->pages.erase(std::unique(hit->pages.begin(), hit->pages.end()), hit->pages.end());
        each_block(psm, tbp, tbw, u32(x0), u32(y0), u32(x1 - x0 + 1), u32(y1 - y0 + 1), [&](u32 b, bool) { hit->blocks.push_back(u16(b)); });
    }
    if (painter_) // the painter's own?
        for (const auto& s : surfaces_)
            if (s->dirty && s->page * 32 == tbp && s->width == tbw && is16(s->psm) == is16(psm) && !idx) {
                auto t = std::make_shared<Texture>();
                t->x0 = x0, t->y0 = y0, t->w = x1 - x0 + 1, t->h = y1 - y0 + 1;
                t->drawn = true, t->page = s->page, t->psm = psm;
                t->ta0 = bits(regs.texa, 0, 8), t->ta1 = bits(regs.texa, 32, 8), t->aem = bits(regs.texa, 15, 1);
                return t;
            }
    // Something drawn there and not yet in memory?
    for (size_t i = 0; i < surfaces_.size(); i++) {
        const Surface& s = *surfaces_[i];
        if (!s.dirty || painter_)
            continue;
        auto lo = std::lower_bound(hit->pages.begin(), hit->pages.end(), s.first_page());
        if (lo != hit->pages.end() && *lo < s.end_page())
            release_overlaps(s.first_page(), s.end_page(), nullptr, false);
    }
    bool stale = !hit->tex;
    for (u32 p : hit->pages)
        stale |= page_stamp_[p] > hit->stamp;
    if (!stale)
        return hit->tex;
    hit->stamp = stamp_;
    // Something else was sent to its pages, or the same again.
    // Each number at its own step: two small cut-outs of one picture differ in few bits, which would cancel out in one.
    u32 a = 0x811C9DC5u, b = 0x01000193u;
    for (const u64 k : key)
        for (u32 n = 0; n < 64; n += 16)
            a = mix(a, u32(k >> n) & 0xFFFF), b = mix(b + 0x1B873593u, u32(k >> n) & 0xFFFF);
    for (const u16 at : hit->blocks)
        a = mix(a, block_[at]), b = mix(b + 0x1B873593u, block_[at]);
    if (decoded_bytes_ > kDecodedMost)
        forget_textures();
    Decoded& known = decoded_[u64(a) << 32 | b];
    known.used = ++uses_;
    if (known.tex)
        return hit->tex = known.tex;
    settle();
    const Clock clock(stats.texture_ms);
    auto t = std::make_shared<Texture>();
    t->x0 = x0, t->y0 = y0, t->w = x1 - x0 + 1, t->h = y1 - y0 + 1;
    const size_t n = size_t(t->w) * size_t(t->h);
    stats.textures++, stats.texels += n;
    if (idx)
        t->idx.resize(n);
    else
        t->rgba.resize(n);
    const u32 ta0 = bits(texa, 0, 8), ta1 = bits(texa, 32, 8);
    const bool aem = bits(texa, 15, 1);
    for (int y = 0; y < t->h; y++) {
        const Vram::Row r = Vram::row(psm, tbp, tbw, u32(y0 + y));
        const size_t o = size_t(y) * size_t(t->w);
        if (psm == kT8) {
            for (int x = 0; x < t->w; x++)
                t->idx[o + size_t(x)] = vram_.mem[r.at(u32(x0 + x))];
        } else if (idx) {
            for (int x = 0; x < t->w; x++)
                t->idx[o + size_t(x)] = u8(vram_.read_at(psm, r.at(u32(x0 + x))));
        } else {
            for (int x = 0; x < t->w; x++) {
                u32 c32 = vram_.read_at(psm, r.at(u32(x0 + x)));
                if (is16(psm))
                    c32 = ct16_to_32(c32, ta0, ta1, aem);
                else if (is24(psm))
                    c32 |= (aem && c32 == 0) ? 0 : ta0 << 24;
                t->rgba[o + size_t(x)] = c32;
            }
        }
    }
    decoded_bytes_ += t->idx.size() + t->rgba.size() * 4;
    known.tex = t;
    return hit->tex = t;
}

// The half used longest ago goes.
void Gs::forget_textures() {
    std::vector<u32> used;
    for (const auto& [key, d] : decoded_)
        used.push_back(d.used);
    std::nth_element(used.begin(), used.begin() + long(used.size() / 2), used.end());
    const u32 least = used[used.size() / 2];
    std::erase_if(decoded_, [&](const auto& e) {
        if (e.second.used > least)
            return false;
        decoded_bytes_ -= e.second.tex ? e.second.tex->idx.size() + e.second.tex->rgba.size() * 4 : 0;
        return true;
    });
    for (auto& bucket : cache_)
        for (Cached& c : bucket)
            c.stamp = 0, c.tex = nullptr;
}

// ---- Drawing --------------------------------------------------------------------------------------

void Gs::kick(s32 x, s32 y, u32 z, u32 f, bool draw) {
    const u64 pm = bits(regs.prmodecont, 0, 1) ? regs.prim : regs.prmode;
    const Context& c = regs.ctx[bits(pm, 9, 1)];
    Vertex v;
    v.x = x - s32(bits(c.xyoffset, 0, 16)), v.y = y - s32(bits(c.xyoffset, 32, 16)), v.z = z;
    std::memcpy(v.rgba, rgba_, 4);
    v.fog = u8(f);
    if (bits(pm, 8, 1))
        v.s = float(u_) / 16.0f, v.t = float(v_) / 16.0f, v.q = 1.0f;
    else
        v.s = s_, v.t = t_, v.q = q_;
    const u32 type = bits(regs.prim, 0, 3);
    static constexpr int kNeed[8] = {1, 2, 2, 3, 3, 3, 2, 0};
    const int need = kNeed[type];
    if (!need)
        return;
    if (queued_ == 3)
        queue_[0] = queue_[1], queue_[1] = queue_[2], queued_ = 2;
    queue_[size_t(queued_++)] = v;
    if (queued_ < need)
        return;
    if (draw) {
        if (type == 4 || type == 5 || type == 3)
            emit(queue_.data(), 3);
        else
            emit(queue_.data(), need);
    }
    switch (type) {
    case 2: queue_[0] = queue_[1], queued_ = 1; break;                    // line strip
    case 4: queue_[0] = queue_[1], queue_[1] = queue_[2], queued_ = 2; break; // triangle strip
    case 5: queue_[1] = queue_[2], queued_ = 2; break;                    // fan
    default: queued_ = 0; break;
    }
}

// Whether a primitive has nothing in the scissor, or no pixel at all.
bool Gs::off_screen(const Vertex* v, int n, u64 sc) const {
    s32 lo_x = v[0].x, hi_x = v[0].x, lo_y = v[0].y, hi_y = v[0].y;
    for (int i = 1; i < n; i++) {
        lo_x = std::min(lo_x, v[i].x), hi_x = std::max(hi_x, v[i].x);
        lo_y = std::min(lo_y, v[i].y), hi_y = std::max(hi_y, v[i].y);
    }
    const int sx0 = int(bits(sc, 0, 11)), sx1 = int(bits(sc, 16, 11)), sy0 = int(bits(sc, 32, 11)), sy1 = int(bits(sc, 48, 11));
    if (hi_x < sx0 * 16 || lo_x > sx1 * 16 + 15 || hi_y < sy0 * 16 || lo_y > sy1 * 16 + 15)
        return true;
    if (n != 3)
        return false;
    const s64 area = s64(v[1].x - v[0].x) * (v[2].y - v[0].y) - s64(v[2].x - v[0].x) * (v[1].y - v[0].y);
    return area == 0 || (!painter_ && (((lo_y + 15) >> 4) > ((hi_y + 15) >> 4) - 1 || ((lo_x + 15) >> 4) > ((hi_x + 15) >> 4) - 1)); // covers no pixel centre (a painter may draw finer than the GS: there a small one can)
}

void Gs::emit(const Vertex* v, int n) {
    const u64 pm = bits(regs.prmodecont, 0, 1) ? regs.prim : regs.prmode;
    if (off_screen(v, n, regs.ctx[bits(pm, 9, 1)].scissor))
        return;
    if (const u32 st = draw_state(); st != ~0u)
        emit(v, n, st, bits(regs.prim, 0, 3), !bits(pm, 3, 1));
}

void Gs::emit(const Vertex* v, int n, u32 st, u32 type, bool flat) {
    drawn_++;
    s32 lo_y = v[0].y, hi_y = v[0].y;
    for (int i = 1; i < n; i++)
        lo_y = std::min(lo_y, v[i].y), hi_y = std::max(hi_y, v[i].y);
    const DrawState& d = *fill_->states[st];
    const u8 kind = n == 3 ? 0 : type == 6 ? 1 : n == 2 ? 2 : 3;
    const int y0 = std::max(d.y0, (lo_y + 15) >> 4), y1 = std::min(d.y1, n == 3 || kind == 1 ? ((hi_y + 15) >> 4) - 1 : (hi_y + 15) >> 4);
    if (y0 > y1 && !painter_)
        return;
    const u32 id = u32(fill_->prims.size());
    Prim& p = fill_->prims.emplace_back(); // written once, where it stays
    p.state = st, p.kind = kind, p.flat = flat || kind == 1;
    std::memcpy(p.v, v, sizeof(Vertex) * size_t(n));
    stats.prims++;
    d.fb->dirty = true;
    if (d.zb && d.zwrite)
        d.zb->dirty = true;
    for (int b = y0 / kBand; b <= y1 / kBand && !painter_; b++)
        fill_->bands[size_t(b)].push_back(id);
    if (fill_->prims.size() >= kBatch)
        submit();
}

u32 Gs::draw_state() {
    if (!state_dirty_ && !fill_->states.empty())
        return u32(fill_->states.size()) - 1;
    T4R_PROBE(kState);
    const u64 pm = bits(regs.prmodecont, 0, 1) ? regs.prim : regs.prmode;
    const Context c = regs.ctx[bits(pm, 9, 1)];
    auto d = std::make_shared<DrawState>();
    d->x0 = int(bits(c.scissor, 0, 11)), d->x1 = int(bits(c.scissor, 16, 11)), d->y0 = int(bits(c.scissor, 32, 11)), d->y1 = int(bits(c.scissor, 48, 11));
    const u32 fbw = bits(c.frame, 16, 6), fpsm = bits(c.frame, 24, 6);
    if (!fbw)
        return ~0u;
    d->x1 = std::min(d->x1, int(fbw) * 64 - 1);
    d->ate = bits(c.test, 0, 1), d->atst = bits(c.test, 1, 3), d->aref = bits(c.test, 4, 8), d->afail = bits(c.test, 12, 2);
    d->date = bits(c.test, 14, 1), d->datm = bits(c.test, 15, 1);
    d->ztst = bits(c.test, 16, 1) ? bits(c.test, 17, 2) : 1;
    d->zwrite = !bits(c.zbuf, 32, 1);
    if (d->x1 < d->x0 || d->y1 < d->y0)
        return ~0u;
    d->tme = bits(pm, 4, 1), d->fge = bits(pm, 5, 1), d->abe = bits(pm, 6, 1), d->fst = bits(pm, 8, 1);
    if (d->tme) {
        const u32 psm = bits(c.tex0, 20, 6);
        {
            T4R_PROBE(kTexture);
            d->tex = texture(c);
        } // before the surfaces: it may write them back
        if (indexed(psm)) {
            const bool many = psm == kT8 || psm == kT8H;
            d->pal = palette(many ? 0 : bits(c.tex0, 56, 5) & 15, many ? 256 : 16);
        }
        d->tcc = bits(c.tex0, 34, 1), d->tfx = bits(c.tex0, 35, 2);
        d->u = {bits(c.clamp, 0, 2), 1 << std::min(10u, bits(c.tex0, 26, 4)), int(bits(c.clamp, 4, 10)), int(bits(c.clamp, 14, 10))};
        d->v = {bits(c.clamp, 2, 2), 1 << std::min(10u, bits(c.tex0, 30, 4)), int(bits(c.clamp, 24, 10)), int(bits(c.clamp, 34, 10))};
        d->tw = d->fst ? 1.0f : float(d->u.size), d->th = d->fst ? 1.0f : float(d->v.size);
        d->linear = bits(c.tex1, 5, 1); // MMAG; MMIN differs only for textures with mipmaps
    }
    const u32 rows = u32(d->y1) + 1;
    d->fb = surface(bits(c.frame, 0, 9), fbw, fpsm, int(rows));
    const u32 zpsm = bits(c.zbuf, 24, 4) | 0x30;
    const u32 zpage = bits(c.zbuf, 0, 9);
    if (d->ztst >= 2 || d->zwrite) {
        d->zb = surface(zpage, fbw, zpsm, int(rows));
        d->fb = surface(bits(c.frame, 0, 9), fbw, fpsm, int(rows)); // unchanged, unless the depth buffer overlapped it
        if (std::none_of(surfaces_.begin(), surfaces_.end(), [&](const auto& s) { return s.get() == d->zb; }))
            d->zb = nullptr, d->zwrite = false, d->ztst = 1; // both on the same pages: the colours win
    }
    d->zmax = is16(zpsm) ? 0xFFFF : is24(zpsm) ? 0xFFFFFF : 0xFFFFFFFF;
    d->fb16 = is16(fpsm), d->fb24 = is24(fpsm);
    d->fbmsk = u32(c.frame >> 32);
    d->colclamp = bits(regs.colclamp, 0, 1), d->pabe = bits(regs.pabe, 0, 1), d->fba = bits(c.fba, 0, 1);
    d->ba = bits(c.alpha, 0, 2), d->bb = bits(c.alpha, 2, 2), d->bc = bits(c.alpha, 4, 2), d->bd = bits(c.alpha, 6, 2), d->fix = bits(c.alpha, 32, 8);
    for (int i = 0; i < 3; i++)
        d->fog[i] = bits(regs.fogcol, 8 * i, 8);
    fill_->states.push_back(std::move(d));
    stats.states++;
    state_dirty_ = false;
    return u32(fill_->states.size()) - 1;
}

// The batch being filled goes to the threads, once the one before is done; drawing order is batch order.
void Gs::submit() {
    if (fill_->prims.empty())
        return;
    if (painter_) {
        const Clock clock(stats.draw_ms);
        const std::span<const Prim> all(fill_->prims);
        for (size_t from = 0, to; from < all.size(); from = to) {
            for (to = from + 1; to < all.size() && all[to].state == all[from].state;)
                to++;
            painter_->paint(*fill_->states[all[from].state], all.subspan(from, to - from));
        }
        fill_->prims.clear();
        fill_->states.erase(fill_->states.begin(), state_dirty_ ? fill_->states.end() : fill_->states.end() - 1);
        stats.batches++;
        return;
    }
    {
        const Clock clock(stats.draw_ms);
        workers_->wait();
    }
    Batch* b = fill_;
    fill_ = b == &batch_[0] ? &batch_[1] : &batch_[0];
    for (int band : fill_->used)
        fill_->bands[size_t(band)].clear();
    fill_->used.clear(), fill_->prims.clear(), fill_->states.clear();
    if (!state_dirty_)
        fill_->states.push_back(b->states.back());
    for (int i = 0; i < kBands; i++)
        if (!b->bands[size_t(i)].empty())
            b->used.push_back(i);
    workers_->start(b->used.size(), [b](size_t i) {
        const UsualRounding usual;
        raster_band(*b, b->used[i]);
    });
    stats.batches++;
}

// Everything drawn so far is in the surfaces.
void Gs::flush() {
    submit();
    const Clock clock(stats.draw_ms);
    workers_->wait();
    stats.flushes++;
}

void Gs::sync() {
    flush();
    if (++syncs_ % 32 == 0)
        looks_tidy();
    // What was only noted, and the caller's data may go: where the memory has the same already, there is nothing to do.
    bool same = held_.empty();
    for (const u16 b : noted_blocks_)
        same &= block_[b] == block_mem_[b];
    if (same)
        noted_.clear(), noted_blocks_.clear(), kept_.clear();
    if (painter_)
        return hold_noted();
    settle();
    for (auto& s : surfaces_)
        if (s->dirty) {
            store_surface(*s, vram_, *workers_);
            s->dirty = false;
            pages_changed(s->first_page(), s->end_page());
        }
}

void Gs::vram_changed() {
    flush();
    surfaces_.clear();
    around_changed_ = true;
    settle();
    pages_changed(0, 512);
    state_dirty_ = true;
}

void Gs::read_frame(u32 fbp, u32 fbw, u32 psm, int w, int h, u32* out) {
    flush();
    const Surface* s = nullptr;
    for (auto& p : surfaces_)
        if (p->page == fbp && p->width == fbw && p->psm == psm && p->rows >= h && p->stride >= w)
            s = p.get();
    if (!s)
        sync();
    for (int y = 0; y < h; y++) {
        const Vram::Row r = Vram::row(psm, fbp * 32, fbw, u32(y));
        for (int x = 0; x < w; x++) {
            u32 c = s ? s->px[size_t(y) * size_t(s->stride) + size_t(x)] : vram_.read_at(psm, r.at(u32(x)));
            if (is16(psm))
                c = ct16_to_32(c, 0, 0, false);
            out[size_t(y) * size_t(w) + size_t(x)] = c | 0xFF000000;
        }
    }
}

// ---- Rasteriser -----------------------------------------------------------------------------------

namespace {

struct Grad { // an attribute's plane: value at the first vertex and its steps per pixel
    float at, dx, dy;
};

struct Setup {
    Grad z, r, g, b, a, f, s, t, q;
    float ox, oy; // the first vertex in pixels
    double zat, zdx, zdy;
};

inline int fdiv16(s64 num, s64 den) { // ceil(num / den) with den > 0
    return int(num >= 0 ? (num + den - 1) / den : -((-num) / den));
}

struct Span {
    int n;
    alignas(32) u32 z[kSpan];
    alignas(32) s32 r[kSpan], g[kSpan], b[kSpan], a[kSpan], f[kSpan];
    alignas(32) s32 u[kSpan], v[kSpan];
    alignas(32) s32 tr[kSpan], tg[kSpan], tb[kSpan], ta[kSpan];
    alignas(32) s32 dr[kSpan], dg[kSpan], db[kSpan], da[kSpan];
    alignas(32) s32 cover[kSpan], zpass[kSpan]; // write colour, write depth (0 or -1)
    alignas(32) s32 rgb_only[kSpan];
};

inline s32 clamp255(s32 v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

template <class Fetch> void sample(const DrawState& d, Span& s, Fetch fetch) {
    const Texture& t = *d.tex;
    auto tex = [&](int x, int y) {
        // The decoded rectangle holds everything the wrap rules can reach.
        x = d.u(x) - t.x0, y = d.v(y) - t.y0;
        if (unsigned(x) >= unsigned(t.w) || unsigned(y) >= unsigned(t.h))
            return u32(0);
        return fetch(size_t(y) * size_t(t.w) + size_t(x));
    };
    if (!d.linear) {
        for (int i = 0; i < s.n; i++) {
            if (!s.cover[i] && !s.zpass[i])
                continue;
            const u32 c = tex(s.u[i] >> 4, s.v[i] >> 4);
            s.tr[i] = s32(c & 255), s.tg[i] = s32(c >> 8 & 255), s.tb[i] = s32(c >> 16 & 255), s.ta[i] = s32(c >> 24);
        }
        return;
    }
    for (int i = 0; i < s.n; i++) {
        if (!s.cover[i] && !s.zpass[i])
            continue;
        const int u = s.u[i] - 8, v = s.v[i] - 8;
        const u32 fx = u32(u & 15), fy = u32(v & 15);
        const int x = u >> 4, y = v >> 4;
        const u32 c00 = tex(x, y), c10 = tex(x + 1, y), c01 = tex(x, y + 1), c11 = tex(x + 1, y + 1);
        const u32 w11 = fx * fy, w10 = fx * 16 - w11, w01 = fy * 16 - w11, w00 = 256 - w11 - w10 - w01;
        // Two channels at a time: each product fits 16 bits.
        const u32 rb = (c00 & 0xFF00FF) * w00 + (c10 & 0xFF00FF) * w10 + (c01 & 0xFF00FF) * w01 + (c11 & 0xFF00FF) * w11;
        const u32 ga = (c00 >> 8 & 0xFF00FF) * w00 + (c10 >> 8 & 0xFF00FF) * w10 + (c01 >> 8 & 0xFF00FF) * w01 + (c11 >> 8 & 0xFF00FF) * w11;
        s.tr[i] = s32(rb >> 8 & 255), s.tb[i] = s32(rb >> 24), s.tg[i] = s32(ga >> 8 & 255), s.ta[i] = s32(ga >> 24);
    }
}

// One run of up to kSpan covered pixels of a row.
#if defined(__x86_64__) && defined(__ELF__) && defined(__GNUC__) && !defined(__clang__) && !defined(T4R_NO_CLONES) && !defined(__SANITIZE_THREAD__) // the thread checker is not ready when the version is picked
__attribute__((target_clones("avx2", "default")))
#endif
void shade(const DrawState& d, const Setup& st, bool flat, const u8* flat_rgba, int x, int y, int n) {
    Span s;
    s.n = n;
    const float fx = float(x) - st.ox, fy = float(y) - st.oy;
    u32* zrow = d.zb ? d.zb->px.data() + size_t(y) * size_t(d.zb->stride) + size_t(x) : nullptr;
    u32* crow = d.fb->px.data() + size_t(y) * size_t(d.fb->stride) + size_t(x);

    // Depth.
    const double z0 = st.zat + st.zdx * (double(x) - double(st.ox)) + st.zdy * (double(y) - double(st.oy));
    const double zmax = double(d.zmax);
    for (int i = 0; i < n; i++) {
        double z = z0 + st.zdx * i;
        z = z < 0 ? 0 : z > zmax ? zmax : z;
        s.z[i] = u32(s64(z));
    }
    s32 any = 0;
    if (d.ztst == 1) {
        for (int i = 0; i < n; i++)
            s.cover[i] = -1;
        any = -1;
    } else if (d.ztst == 0) {
        return;
    } else if (d.ztst == 2) {
        for (int i = 0; i < n; i++)
            any |= s.cover[i] = -s32(s.z[i] >= zrow[i]);
    } else {
        for (int i = 0; i < n; i++)
            any |= s.cover[i] = -s32(s.z[i] > zrow[i]);
    }
    if (d.date) { // destination alpha test
        any = 0;
        const u32 bit = d.fb16 ? 0x8000 : 0x80000000;
        for (int i = 0; i < n; i++)
            any |= s.cover[i] &= -s32(((crow[i] & bit) != 0) == d.datm);
    }
    if (!any)
        return;
    for (int i = 0; i < n; i++)
        s.zpass[i] = s.cover[i], s.rgb_only[i] = 0;

    // Colour and fog.
    if (flat) {
        for (int i = 0; i < n; i++)
            s.r[i] = flat_rgba[0], s.g[i] = flat_rgba[1], s.b[i] = flat_rgba[2], s.a[i] = flat_rgba[3];
    } else {
        auto lerp = [&](const Grad& g, s32* out) {
            const float v0 = g.at + g.dx * fx + g.dy * fy;
            for (int i = 0; i < n; i++) {
                const float v = v0 + g.dx * float(i);
                out[i] = clamp255(s32(v));
            }
        };
        lerp(st.r, s.r), lerp(st.g, s.g), lerp(st.b, s.b), lerp(st.a, s.a);
    }

    if (d.tme) {
        const float s0 = st.s.at + st.s.dx * fx + st.s.dy * fy, t0 = st.t.at + st.t.dx * fx + st.t.dy * fy, q0 = st.q.at + st.q.dx * fx + st.q.dy * fy;
        const float su = d.tw * 16.0f, sv = d.th * 16.0f;
        for (int i = 0; i < n; i++) {
            const float fi = float(i);
            float q = q0 + st.q.dx * fi;
            q = q == 0.0f ? 1.0f : q;
            const float iq = 1.0f / q;
            float u = (s0 + st.s.dx * fi) * iq * su, v = (t0 + st.t.dx * fi) * iq * sv;
            u = u < -1e8f ? -1e8f : u > 1e8f ? 1e8f : u;
            v = v < -1e8f ? -1e8f : v > 1e8f ? 1e8f : v;
            const s32 iu = s32(u), iv = s32(v);
            s.u[i] = iu - s32(float(iu) > u), s.v[i] = iv - s32(float(iv) > v); // floor
        }
        if (d.pal) {
            const u8* idx = d.tex->idx.data();
            const u32* pal = d.pal->data();
            sample(d, s, [=](size_t o) { return pal[idx[o]]; });
        } else {
            const u32* px = d.tex->rgba.data();
            sample(d, s, [=](size_t o) { return px[o]; });
        }
        switch (d.tfx) {
        case 0: // MODULATE
            for (int i = 0; i < n; i++) {
                const s32 r = s.tr[i] * s.r[i] >> 7, g = s.tg[i] * s.g[i] >> 7, b = s.tb[i] * s.b[i] >> 7;
                s.r[i] = r > 255 ? 255 : r, s.g[i] = g > 255 ? 255 : g, s.b[i] = b > 255 ? 255 : b;
            }
            if (d.tcc)
                for (int i = 0; i < n; i++) {
                    const s32 a = s.ta[i] * s.a[i] >> 7;
                    s.a[i] = a > 255 ? 255 : a;
                }
            break;
        case 1: // DECAL
            for (int i = 0; i < n; i++)
                s.r[i] = s.tr[i], s.g[i] = s.tg[i], s.b[i] = s.tb[i];
            if (d.tcc)
                for (int i = 0; i < n; i++)
                    s.a[i] = s.ta[i];
            break;
        default: // HIGHLIGHT, HIGHLIGHT2
            for (int i = 0; i < n; i++) {
                const s32 af = s.a[i];
                s.r[i] = clamp255((s.tr[i] * s.r[i] >> 7) + af), s.g[i] = clamp255((s.tg[i] * s.g[i] >> 7) + af),
                s.b[i] = clamp255((s.tb[i] * s.b[i] >> 7) + af);
                if (d.tcc)
                    s.a[i] = d.tfx == 2 ? clamp255(s.ta[i] + af) : s.ta[i];
            }
            break;
        }
    }
    if (d.fge) {
        const float f0 = st.f.at + st.f.dx * fx + st.f.dy * fy;
        const s32 fr = s32(d.fog[0]), fg = s32(d.fog[1]), fb = s32(d.fog[2]);
        for (int i = 0; i < n; i++) {
            const s32 f = clamp255(s32(f0 + st.f.dx * float(i)));
            s.r[i] = (s.r[i] * f + fr * (256 - f)) >> 8, s.g[i] = (s.g[i] * f + fg * (256 - f)) >> 8, s.b[i] = (s.b[i] * f + fb * (256 - f)) >> 8;
        }
    }

    // Alpha test: what a failing pixel still writes.
    if (d.ate && d.atst != 1) {
        const s32 ref = s32(d.aref);
        for (int i = 0; i < n; i++) {
            const s32 a = s.a[i];
            bool pass = false;
            switch (d.atst) {
            case 2: pass = a < ref; break;
            case 3: pass = a <= ref; break;
            case 4: pass = a == ref; break;
            case 5: pass = a >= ref; break;
            case 6: pass = a > ref; break;
            case 7: pass = a != ref; break;
            default: break;
            }
            if (pass)
                continue;
            switch (d.afail) {
            case 0: s.cover[i] = s.zpass[i] = 0; break;
            case 1: s.zpass[i] = 0; break;
            case 2: s.cover[i] = 0; break;
            default: s.zpass[i] = 0, s.rgb_only[i] = -1; break;
            }
        }
    }

    // Destination.
    const bool dst16 = d.fb16;
    if (dst16)
        for (int i = 0; i < n; i++) {
            const u32 c = crow[i];
            s.dr[i] = s32((c & 0x1F) << 3), s.dg[i] = s32((c >> 5 & 0x1F) << 3), s.db[i] = s32((c >> 10 & 0x1F) << 3), s.da[i] = (c & 0x8000) ? 0x80 : 0;
        }
    else
        for (int i = 0; i < n; i++) {
            const u32 c = crow[i];
            s.dr[i] = s32(c & 255), s.dg[i] = s32(c >> 8 & 255), s.db[i] = s32(c >> 16 & 255), s.da[i] = d.fb24 ? 0x80 : s32(c >> 24);
        }

    if (d.abe) {
        alignas(32) s32 k[kSpan];
        for (int i = 0; i < n; i++)
            k[i] = d.bc == 0 ? s.a[i] : d.bc == 1 ? s.da[i] : s32(d.fix);
        alignas(32) s32 on[kSpan];
        for (int i = 0; i < n; i++)
            on[i] = d.pabe ? -s32(s.a[i] >= 128) : -1;
        auto blend = [&](s32* cs, const s32* cd) {
            static constexpr s32 zero[kSpan] = {};
            const s32* A = d.ba == 0 ? cs : d.ba == 1 ? cd : zero;
            const s32* B = d.bb == 0 ? cs : d.bb == 1 ? cd : zero;
            const s32* D = d.bd == 0 ? cs : d.bd == 1 ? cd : zero;
            alignas(32) s32 out[kSpan];
            for (int i = 0; i < n; i++)
                out[i] = ((A[i] - B[i]) * k[i] >> 7) + D[i];
            if (d.colclamp)
                for (int i = 0; i < n; i++)
                    out[i] = clamp255(out[i]);
            else
                for (int i = 0; i < n; i++)
                    out[i] &= 255;
            for (int i = 0; i < n; i++)
                cs[i] = (out[i] & on[i]) | (cs[i] & ~on[i]);
        };
        blend(s.r, s.dr), blend(s.g, s.dg), blend(s.b, s.db);
    }

    // Write.
    const s32 fba = d.fba ? 0x80 : 0;
    if (dst16) {
        const u32 msk = ct32_to_16(d.fbmsk);
        for (int i = 0; i < n; i++) {
            const u32 c = u32(s.r[i] >> 3) | u32(s.g[i] >> 3) << 5 | u32(s.b[i] >> 3) << 10 | u32((s.a[i] | fba) >> 7) << 15;
            const u32 m = msk | u32(s.rgb_only[i] & 0x8000) | ~u32(s.cover[i]);
            crow[i] = (crow[i] & m) | (c & ~m);
        }
    } else {
        const u32 msk = d.fbmsk | (d.fb24 ? 0xFF000000 : 0);
        for (int i = 0; i < n; i++) {
            const u32 c = u32(s.r[i]) | u32(s.g[i]) << 8 | u32(s.b[i]) << 16 | u32(s.a[i] | fba) << 24;
            const u32 m = msk | (u32(s.rgb_only[i]) & 0xFF000000) | ~u32(s.cover[i]);
            crow[i] = (crow[i] & m) | (c & ~m);
        }
    }
    if (d.zwrite && zrow)
        for (int i = 0; i < n; i++)
            zrow[i] = (zrow[i] & ~u32(s.zpass[i])) | (s.z[i] & u32(s.zpass[i]));
}

void run(const DrawState& d, const Setup& st, bool flat, const u8* rgba, int x0, int x1, int y) {
    for (int x = x0; x <= x1; x += kSpan)
        shade(d, st, flat, rgba, x, y, std::min(kSpan, x1 - x + 1));
}

Setup setup(const Vertex* v, double inv) {
    const double x1 = (v[1].x - v[0].x) / 16.0, y1 = (v[1].y - v[0].y) / 16.0, x2 = (v[2].x - v[0].x) / 16.0, y2 = (v[2].y - v[0].y) / 16.0;
    auto grad = [&](double a, double b, double c) {
        const double e1 = b - a, e2 = c - a;
        return Grad{float(a), float((e1 * y2 - e2 * y1) * inv), float((e2 * x1 - e1 * x2) * inv)};
    };
    Setup s;
    s.ox = float(v[0].x) / 16.0f, s.oy = float(v[0].y) / 16.0f;
    const double e1 = double(v[1].z) - double(v[0].z), e2 = double(v[2].z) - double(v[0].z);
    s.zat = double(v[0].z) + 1e-6, s.zdx = (e1 * y2 - e2 * y1) * inv, s.zdy = (e2 * x1 - e1 * x2) * inv;
    // A hair above, so that a constant attribute does not truncate one unit down.
    constexpr double kEps = 1.0 / 1024;
    auto byte = [&](int k) { return grad(v[0].rgba[k] + kEps, v[1].rgba[k] + kEps, v[2].rgba[k] + kEps); };
    s.r = byte(0), s.g = byte(1), s.b = byte(2), s.a = byte(3);
    s.f = grad(v[0].fog + kEps, v[1].fog + kEps, v[2].fog + kEps);
    s.s = grad(v[0].s, v[1].s, v[2].s), s.t = grad(v[0].t, v[1].t, v[2].t), s.q = grad(v[0].q, v[1].q, v[2].q);
    s.z = {};
    return s;
}

void triangle(const DrawState& d, const Vertex* in, bool flat, int by0, int by1) {
    const u8* rgba = in[2].rgba;
    const Vertex* v[3] = {&in[0], &in[1], &in[2]};
    std::sort(v, v + 3, [](const Vertex* a, const Vertex* b) { return a->y < b->y; });
    const s64 area = s64(in[1].x - in[0].x) * (in[2].y - in[0].y) - s64(in[2].x - in[0].x) * (in[1].y - in[0].y);
    const Setup st = setup(in, 256.0 / double(area));
    const s64 dx = v[2]->x - v[0]->x, dy = v[2]->y - v[0]->y; // the long edge
    // Is the middle vertex right of the long edge?
    const bool right = (s64(v[1]->x) - v[0]->x) * dy > (s64(v[1]->y) - v[0]->y) * dx;
    const int y0 = std::max({by0, d.y0, (v[0]->y + 15) >> 4}), y1 = std::min({by1, d.y1, ((v[2]->y + 15) >> 4) - 1});
    auto edge = [](const Vertex* a, const Vertex* b, int y) { // first pixel at or right of the edge on row y
        const s64 h = b->y - a->y;
        return fdiv16(s64(a->x) * h + (s64(y) * 16 - a->y) * (b->x - a->x), h * 16);
    };
    for (int y = y0; y <= y1; y++) {
        const int xl = edge(v[0], v[2], y);
        const int xs = y * 16 < v[1]->y ? edge(v[0], v[1], y) : edge(v[1], v[2], y);
        const int a = std::max(d.x0, right ? xl : xs), b = std::min(d.x1, (right ? xs : xl) - 1);
        if (a <= b)
            run(d, st, flat, rgba, a, b, y);
    }
}

void sprite(const DrawState& d, const Vertex* in, int by0, int by1) {
    Vertex a = in[0], b = in[1];
    Setup st{};
    const u8* rgba = in[1].rgba;
    if (a.x == b.x || a.y == b.y)
        return;
    st.ox = float(a.x) / 16.0f, st.oy = float(a.y) / 16.0f;
    st.zat = double(b.z), st.f = {float(b.fog), 0, 0};
    const float w = float(b.x - a.x) / 16.0f, h = float(b.y - a.y) / 16.0f;
    const float qa = a.q == 0 ? 1 : a.q, qb = b.q == 0 ? 1 : b.q;
    st.s = {a.s / qa, (b.s / qb - a.s / qa) / w, 0};
    st.t = {a.t / qa, 0, (b.t / qb - a.t / qa) / h};
    st.q = {1, 0, 0};
    const int x0 = std::max(d.x0, (std::min(a.x, b.x) + 15) >> 4), x1 = std::min(d.x1, ((std::max(a.x, b.x) + 15) >> 4) - 1);
    const int y0 = std::max({by0, d.y0, (std::min(a.y, b.y) + 15) >> 4}), y1 = std::min({by1, d.y1, ((std::max(a.y, b.y) + 15) >> 4) - 1});
    if (x0 > x1)
        return;
    for (int y = y0; y <= y1; y++)
        run(d, st, true, rgba, x0, x1, y);
}

void line(const DrawState& d, const Vertex* in, bool flat, int by0, int by1) {
    const int dx = in[1].x - in[0].x, dy = in[1].y - in[0].y;
    const bool steep = std::abs(dy) > std::abs(dx);
    const int len = std::max(std::abs(dx), std::abs(dy));
    const int n = std::max(1, (len + 15) >> 4);
    for (int i = 0; i < n; i++) {
        const float k = len ? std::min(1.0f, float(i * 16) / float(len)) : 0.0f;
        const int px = (in[0].x + int(float(dx) * k) + 8) >> 4, py = (in[0].y + int(float(dy) * k) + 8) >> 4;
        (void)steep;
        if (py < std::max(by0, d.y0) || py > std::min(by1, d.y1) || px < d.x0 || px > d.x1)
            continue;
        Setup st{};
        auto mix = [&](float a, float b) { return Grad{a + (b - a) * k, 0, 0}; };
        st.ox = float(px), st.oy = float(py);
        st.zat = double(in[0].z) + (double(in[1].z) - double(in[0].z)) * double(k);
        st.r = mix(in[0].rgba[0], in[1].rgba[0]), st.g = mix(in[0].rgba[1], in[1].rgba[1]);
        st.b = mix(in[0].rgba[2], in[1].rgba[2]), st.a = mix(in[0].rgba[3], in[1].rgba[3]);
        st.f = mix(in[0].fog, in[1].fog), st.s = mix(in[0].s, in[1].s), st.t = mix(in[0].t, in[1].t), st.q = mix(in[0].q, in[1].q);
        shade(d, st, flat, in[1].rgba, px, py, 1);
    }
}

} // namespace

void Gs::raster_band(const Batch& batch, int band) {
    const int y0 = band * kBand, y1 = y0 + kBand - 1;
    for (u32 id : batch.bands[size_t(band)]) {
        const Prim& p = batch.prims[id];
        const DrawState& d = *batch.states[p.state];
        switch (p.kind) {
        case 0: triangle(d, p.v, p.flat, y0, y1); break;
        case 1: sprite(d, p.v, y0, y1); break;
        case 2: line(d, p.v, p.flat, y0, y1); break;
        default: {
            const int px = (p.v[0].x + 8) >> 4, py = (p.v[0].y + 8) >> 4;
            if (py < std::max(y0, d.y0) || py > std::min(y1, d.y1) || px < d.x0 || px > d.x1)
                break;
            Setup st{};
            st.ox = float(px), st.oy = float(py), st.zat = double(p.v[0].z);
            st.f = {float(p.v[0].fog), 0, 0}, st.s = {p.v[0].s, 0, 0}, st.t = {p.v[0].t, 0, 0}, st.q = {p.v[0].q, 0, 0};
            shade(d, st, true, p.v[0].rgba, px, py, 1);
        }
        }
    }
}

// A version word, the registers, local memory (tools/pcsx2_state/gsdump.py).
bool Gs::restore(ByteSpan b) {
    late_cluts_.clear(), around_changed_ = true;
    if (b.size() < 0x1A9 + (4u << 20))
        return false;
    sync();
    size_t o = 4;
    auto next = [&] { const u64 v = rd64(b, o); o += 8; return v; };
    Regs& r = regs;
    r.prim = next(), r.prmodecont = next(), r.texclut = next(), r.scanmsk = next(), r.texa = next(), r.fogcol = next(), r.dimx = next(), r.dthe = next(),
    r.colclamp = next(), r.pabe = next(), r.bitbltbuf = next(), r.trxdir = next(), r.trxpos = next(), r.trxreg = next(), next();
    for (Context& c : r.ctx)
        c.xyoffset = next(), c.tex0 = next(), c.tex1 = next(), c.clamp = next(), c.miptbp1 = next(), c.miptbp2 = next(), c.scissor = next(), c.alpha = next(),
        c.test = next(), c.fba = next(), c.frame = next(), c.zbuf = next();
    std::copy_n(b.begin() + 0x1A9, 4u << 20, vram_.mem.begin());
    vram_changed();
    return true;
}

} // namespace t4r::gs
