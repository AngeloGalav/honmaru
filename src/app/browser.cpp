#include "app/browser.h"

#include <SDL3/SDL_stdinc.h>

#include <algorithm>

#include "app/engine.h"
#include "input/pad.h"

namespace t4r {

namespace {
constexpr int kRowH = 16;
constexpr int kListX = 8, kListW = 560;
} // namespace

void BrowserScreen::move(int delta) {
    if (recs_.empty())
        return;
    sel_ = size_t(std::clamp<ptrdiff_t>(ptrdiff_t(sel_) + delta, 0, ptrdiff_t(recs_.size()) - 1));
    if (sel_ < top_)
        top_ = sel_;
    size_t visible = 30;
    if (sel_ >= top_ + visible)
        top_ = sel_ - visible + 1;
}

void BrowserScreen::ensure_list(Engine& eng) {
    if (!recs_.empty())
        return;
    for (int i = 0; i < eng.vfs().index().count(); i++)
        if (!eng.vfs().index()[i].empty())
            recs_.push_back(i);
}

void BrowserScreen::on_pad(Engine& eng, uint32_t pressed) {
    ensure_list(eng);
    if (pressed & kPadCircle)
        quit_requested = true;
    if (pressed & kPadUp)
        move(-1);
    if (pressed & kPadDown)
        move(1);
    if (pressed & kPadLeft)
        move(-30);
    if (pressed & kPadRight)
        move(30);
    if (pressed & kPadSelect)
        status_.clear();
    if (pressed & kPadStart) {
        int rec = recs_[sel_];
        u32 sum = 0;
        bool ok = eng.vfs().disc().verify_record(rec, sum);
        char buf[128];
        SDL_snprintf(buf, sizeof(buf), "rec %d checksum %s (%08x)", rec, ok ? "OK" : "MISMATCH", sum);
        status_ = buf;
    }
}

void BrowserScreen::draw(Engine& eng, Framebuffer& fb) {
    ensure_list(eng);
    fb.clear(rgba(14, 16, 26));
    const DataBinIndex& idx = eng.vfs().index();
    fb.text(8, 6, "TEKKEN 4 REVISITED - asset browser", rgba(240, 200, 60), 2);
    char head[128];
    SDL_snprintf(head, sizeof(head), "%zu of %d records   arrows: move   Enter: checksum   Esc: quit",
                 recs_.size(), idx.count());
    fb.text(8, 30, head, rgba(160, 170, 200));

    size_t rows = size_t((fb.height() - 64) / kRowH) - 1;
    for (size_t row = 0; row < rows && top_ + row < recs_.size(); row++) {
        int rec = recs_[top_ + row];
        const DataBinRecord& r = idx[rec];
        bool sel = top_ + row == sel_;
        int y = 44 + int(row) * kRowH;
        if (sel)
            fb.fill_rect(kListX, y - 2, kListW, kRowH, rgba(40, 60, 120));
        Bytes h = eng.vfs().disc().read_record_head(rec, 4096);
        char line[160];
        SDL_snprintf(line, sizeof(line), "%4d  lba %8u  %10u B  %s%s", rec, r.lba, r.size,
                     data_bin_guess_type(h, r.size), eng.vfs().record_is_modded(rec) ? "  [mod]" : "");
        fb.text(kListX + 4, y, line, sel ? rgba(255, 255, 255) : rgba(190, 195, 210));
    }

    // Right pane: hex + ASCII of the selected record's decoded head.
    int px = kListX + kListW + 24;
    fb.text(px, 44, "decoded head", rgba(160, 170, 200));
    if (!recs_.empty()) {
        Bytes h = eng.vfs().disc().read_record_head(recs_[sel_], 256);
        if (h.size() > 256)
            h.resize(256);
        char line[96];
        for (size_t off = 0; off < h.size(); off += 16) {
            int n = int(std::min<size_t>(16, h.size() - off));
            int len = SDL_snprintf(line, sizeof(line), "%06zx ", off);
            for (int i = 0; i < 16; i++)
                len += SDL_snprintf(line + len, sizeof(line) - size_t(len), i < n ? " %02x" : "   ",
                                    i < n ? h[off + size_t(i)] : 0);
            SDL_snprintf(line + len, sizeof(line) - size_t(len), "  ");
            for (int i = 0; i < n; i++) {
                u8 c = h[off + size_t(i)];
                line[len + 2 + i] = (c >= 32 && c < 127) ? char(c) : '.';
            }
            line[len + 2 + n] = 0;
            fb.text(px, 60 + int(off / 16) * kRowH, line, rgba(150, 220, 150));
        }
    }

    if (!status_.empty())
        fb.text(8, fb.height() - 20, status_, rgba(120, 255, 120));
}

} // namespace t4r
