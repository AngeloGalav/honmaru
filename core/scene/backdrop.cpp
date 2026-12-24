#include "scene/backdrop.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

#include "scene/gs_sprites.h"
#include "video/ipu_idec.h"

namespace t4r {

namespace {
constexpr u32 kFileTable = 0x1B213C0; // the loaded-file pointers (0x205CE8)
// 0x1FEA70's arguments per mode (0x250988): flags, w, h, cx, cy.
struct DrawArgs {
    u32 flags, w, h, cx, cy;
};
struct Known {
    BackdropPictures all;
    const Known* next;
};
std::atomic<u64> g_last{0};
std::atomic<const Known*> g_known{nullptr}; // never freed: a picture may be on its way to the screen
DrawArgs draw_args(u32 mode) { return mode == 6 ? DrawArgs{0x20, 0xF0, 0xB0, 0x140, 0xE0} : DrawArgs{0, 0x280, 0x1C0, 0x140, 0xE0}; }
} // namespace

bool BackdropVideo::load(std::span<const u8> ram, u32 mode, std::string& err) {
    if (mode != 1 && mode != 6) {
        err = "no backdrop video in mode " + std::to_string(mode);
        return false;
    }
    mode_ = mode;
    return read(ram, rd32(ram, kFileTable + 4 * (mode == 6 ? 0x8A : 0x77)) & 0x1FFFFFF, err);
}

bool BackdropVideo::read(std::span<const u8> ram, u32 file, std::string& err) {
    if (!file || file + 0x40 > ram.size() || rd32(ram, file) == 0) {
        err = "the backdrop stream is not loaded";
        return false;
    }
    const u32 entry = file + rd32(ram, file + 4); // the first (and only) stream
    mbw_ = rd16(ram, entry);
    mbh_ = rd16(ram, entry + 2);
    frames_ = rd16(ram, entry + 4);
    step_ = rd16(ram, entry + 6);
    const u32 list = entry + 0x10;
    if (rd32(ram, list) != frames_ || !mbw_ || !mbh_) {
        err = "the backdrop stream's header is not as expected";
        frames_ = 0;
        return false;
    }
    u32 end = list + 4 + 8 * frames_;
    for (u32 k = 0; k < frames_; k++) {
        const u32 off = rd32(ram, list + 4 + 8 * k), size = rd32(ram, list + 8 + 8 * k);
        index_.emplace_back(list - entry + off, size);
        end = std::max(end, list + off + size);
    }
    if (end > ram.size()) {
        err = "the backdrop stream runs past RAM";
        frames_ = 0;
        return false;
    }
    stream_.assign(ram.begin() + entry, ram.begin() + end);
    limit_ = frames_ << 8;
    sum_ = stream_.size();
    for (size_t k = 0; k + 4 <= stream_.size(); k += 4)
        sum_ = (sum_ ^ rd32(stream_, u32(k))) * 0x100000001B3ull, sum_ ^= sum_ >> 32;
    g_last = sum_;
    start();
    return true;
}

void BackdropVideo::tick() {
    const s32 d = s32(step_ * 0x80);
    pos_ += u32((d < 0 ? d + 0xFF : d) >> 8);
    if (pos_ >= limit_)
        pos_ = 0;
}

void BackdropVideo::know(BackdropPictures all) {
    const size_t pixels = size_t(all.frames) * all.w * all.h;
    if (all.px.size() != pixels && (all.blocks.size() != pixels / 16 || all.w % 4 || all.h % 4))
        return;
    auto* const k = new Known{std::move(all), g_known.load()};
    while (!g_known.compare_exchange_weak(k->next, k)) {}
}

u64 BackdropVideo::last() { return g_last; }

const BackdropPictures* BackdropVideo::known() const {
    for (const Known* k = g_known; k; k = k->next)
        if (k->all.sum == sum_ && k->all.frames == frames_ && k->all.w == mbw_ * 16 && k->all.h == mbh_ * 16)
            return &k->all;
    return nullptr;
}

BackdropPictures BackdropVideo::decoded() {
    BackdropPictures all{sum_, frames_, mbw_ * 16, mbh_ * 16, {}, {}};
    for (u32 k = 0; k < frames_; k++) {
        const u32* const px = frame(k);
        all.px.insert(all.px.end(), px, px + size_t(all.w) * all.h);
    }
    return all;
}

const u32* BackdropVideo::frame(u32 k) {
    const u32 w = mbw_ * 16, h = mbh_ * 16;
    if (k != held_)
        kept_.reset();
    if (const BackdropPictures* const all = known(); all && !all->px.empty()) {
        held_ = k, picture_.clear();
        return all->px.data() + size_t(k) * w * h;
    }
    std::vector<u32>& out = picture_;
    if (k == held_ && !out.empty())
        return out.data();
    held_ = k;
    out.assign(size_t(w) * h, 0);
    const auto [off, size] = index_[k];
    video::IdecParams p;
    video::idec_default_intra_matrix(p.intra_matrix);
    video::idec_apply_header(p, stream_[off]);
    std::vector<u32> mbs;
    std::string err;
    if (!video::idec_decode(ByteSpan(stream_).subspan(off + 1, size - 1), p, int(mbw_ * mbh_), mbs, err)) {
        std::fprintf(stderr, "backdrop: frame %u: %s\n", k, err.c_str());
        return out.data();
    }
    for (u32 m = 0; m < mbw_ * mbh_; m++) // macroblock raster order, as 0x1FE8C0 uploads them
        for (u32 y = 0; y < 16; y++)
            std::copy_n(mbs.begin() + m * 256 + y * 16, 16, out.begin() + ((m / mbw_) * 16 + y) * w + (m % mbw_) * 16);
    return out.data();
}

void BackdropVideo::draw(std::span<const u8> ram, const Canvas& cv) {
    // 0x1FEA70 waits for the reader's first picture; before it the size and the light are not the select's yet.
    if (!loaded() || rd32(ram, 0x35697C) < 4)
        return;
    const DrawArgs a = draw_args(mode_);
    const u32 now = std::min(pos_ >> 8, frames_ - 1);
    const u32 w = mbw_ * 16, h = mbh_ * 16;
    const u32* tex = nullptr;
    if (const BackdropPictures* const all = known(); all && !all->blocks.empty() && cv.painter() && cv.painter()->direct()->blocks()) {
        if (now != held_ || !kept_) {
            auto t = std::make_shared<gs::Texture>();
            t->w = int(w), t->h = int(h), t->opaque = true, t->blocks = all->blocks.data() + size_t(now) * w * h / 16;
            kept_ = std::move(t), held_ = now, picture_.clear();
        }
    } else {
        tex = frame(now);
    }
    const s32 gx = s32(rd32(ram, 0x39B118)), gy = s32(rd32(ram, 0x39B11C)), lv = s32(rd32(ram, 0x39B120));
    const s32 hw = s32(u32(a.w * 16 * gx) >> 9), hh = s32(u32(a.h * 16 * gy) >> 9); // srl: unsigned
    const s32 cx = s32(a.cx << 4), cy = s32(a.cy << 4), tu = s32(a.w * 16 - 8), tv = s32(a.h * 16 - 8);
    GsSprite sp;
    sp.x0 = cx - hw + 0x6C00;
    sp.y0 = cy - hh + 0x7200;
    sp.x1 = cx + hw + 0x6C00;
    sp.y1 = cy + hh + 0x7200;
    sp.u0 = (a.flags & 8) ? tu : 0;
    sp.u1 = (a.flags & 8) ? 0 : tu;
    sp.v0 = (a.flags & 0x10) ? tv : 0;
    sp.v1 = (a.flags & 0x10) ? 0 : tv;
    const u32 l = u32(lv) < 0x100 ? u32(lv) : 0xFF; // sltiu: unsigned
    sp.rgbaq = l | l << 8 | l << 16 | 0x80ull << 24;
    sp.bilinear = a.flags & 0x20;
    sp.blend = false; // flags & 3 = 0 for both modes: PRIM 0x316
    gs_draw_rgba_sprite(tex, int(w), int(h), kept_, sp, cv);
}

} // namespace t4r
