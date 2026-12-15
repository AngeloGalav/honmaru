#include "app/browser.h"

#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "app/engine.h"
#include "disc/chrmesh.h"
#include "disc/gs_vram.h"
#include "disc/maptk4.h"
#include "disc/texpkt.h"
#include "disc/tim2.h"
#include "input/pad.h"

namespace t4r {

namespace {
constexpr int kRowH = 16;
constexpr int kListX = 8, kListW = 560;
} // namespace

void BrowserScreen::move(int delta) {
    if (recs_.empty())
        return;
    size_t was = sel_;
    sel_ = size_t(std::clamp<ptrdiff_t>(ptrdiff_t(sel_) + delta, 0, ptrdiff_t(recs_.size()) - 1));
    if (sel_ != was) {
        item_ = 0; // new record: restart its texture list at image 0
        preview_dirty_ = true;
    }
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
    int want = eng.options().select_rec;
    for (size_t i = 0; i < recs_.size(); i++)
        if (recs_[i] == want) {
            sel_ = i;
            top_ = i > 10 ? i - 10 : 0;
            item_ = size_t(std::max(0, eng.options().select_item));
            preview_dirty_ = true;
            break;
        }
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
    if (!items_.empty() && (pressed & (kPadL1 | kPadR1))) {
        int n = int(items_.size());
        item_ = size_t((int(item_) + (pressed & kPadL1 ? n - 1 : 1)) % n);
        preview_dirty_ = true;
    }
    if (mesh_ready_ && mesh_kind_ == 1 && chr_sk_ready_ && item_ < items_.size() &&
        items_[item_].kind == 2 && (pressed & (kPadL2 | kPadR2))) {
        if (mbank_ready_) { // cycle motions (L2/R2); the preview animates the chosen one
            int n = int(mbank_.entries());
            motion_ = ((motion_ + (pressed & kPadL2 ? n - 1 : 1)) % n + n) % n;
            mtime_ = 0.f;
            frame_dirty_ = true;
            apply_pose();
        } else {
            pose_ = (pose_ + (pressed & kPadL2 ? 3 : 1)) & 3; // bind / bend7 / bend14 / both
            apply_pose();
        }
    }
    if (pressed & kPadStart) {
        int rec = recs_[sel_];
        u32 sum = 0;
        bool ok = eng.vfs().disc().verify_record(rec, sum);
        char buf[128];
        SDL_snprintf(buf, sizeof(buf), "rec %d checksum %s (%08x)", rec, ok ? "OK" : "MISMATCH", sum);
        status_ = buf;
    }
}

void BrowserScreen::refresh_preview(Engine& eng) {
    int rec = recs_.empty() ? -1 : recs_[sel_];
    if (rec == preview_rec_ && !preview_dirty_)
        return;
    preview_dirty_ = false;
    if (rec != preview_rec_) {
        preview_rec_ = rec;
        items_.clear();
        mesh_.clear();
        mesh_col_.clear();
        mesh_label_.clear();
        mesh_label0_.clear();
        mesh_kind_ = 0;
        mesh_ready_ = false;
        mesh_item_ = size_t(-1);
        chr_tris_.clear();
        chr_col_.clear();
        chr_sk_ready_ = false;
        data_ = rec < 0 ? Bytes() : eng.vfs().read_record(rec);
        blocks_ = rec < 0 ? std::vector<BlockDirEntry>()
                          : block_dir_parse(data_, eng.vfs().index()[rec].size);
        if (rec >= 0 && blocks_.empty())
            blocks_.push_back({0, u32(data_.size())});
        for (size_t b = 0; b < blocks_.size(); b++) {
            ByteSpan blk = data_;
            if (blocks_[b].size && blocks_[b].size < data_.size())
                blk = ByteSpan(data_).subspan(blocks_[b].offset, blocks_[b].size);
            auto images = tim2_parse(blk);
            if (!images.empty()) {
                for (size_t i = 0; i < images.size(); i++)
                    items_.push_back({u32(b), u32(i), 0});
                continue;
            }
            // No TIM2: GIF texture packets, unless the block is itself a mesh container.
            if (blk.size() > 8 && (std::memcmp(blk.data(), "CHRTK4 ", 8) == 0 || maptk4_is(blk)))
                continue;
            for (size_t i = 0, n = texpkt_count(blk); i < n; i++)
                items_.push_back({u32(b), u32(i), 1});
        }
        // One rotating-mesh item per mesh container, first so the record opens on its model
        // (textures follow when browsing): per CHRTK4 block (2-costume records hold two) and per
        // MAPTK4 container (stage records 1002/1006/... hold two or three).
        std::vector<Item> meshes;
        for (size_t b = 0; b < blocks_.size(); b++) {
            ByteSpan blk = data_;
            if (blocks_[b].size && blocks_[b].size < data_.size())
                blk = ByteSpan(data_).subspan(blocks_[b].offset, blocks_[b].size);
            if (blk.size() > 8 && std::memcmp(blk.data(), "CHRTK4 ", 8) == 0)
                meshes.push_back({u32(b), 0, 2});
        }
        // Container size proxy: the gap to the next container (they are laid out back to back),
        // so the main stage — the biggest container — opens first.
        std::vector<u32> offs;
        for (size_t p = 0; p + 8 <= data_.size(); p++)
            if (std::memcmp(data_.data() + p, "MAPTK4 \x00", 8) == 0)
                offs.push_back(u32(p));
        std::vector<std::pair<u32, u32>> maps; // (offset, gap)
        for (size_t i = 0; i < offs.size(); i++)
            maps.push_back({offs[i], (i + 1 < offs.size() ? offs[i + 1] : u32(data_.size())) - offs[i]});
        std::sort(maps.begin(), maps.end(),
                  [](const std::pair<u32, u32>& a, const std::pair<u32, u32>& b) { return a.second > b.second; });
        for (auto [p, gap] : maps)
            meshes.push_back({0, p, 3});
        items_.insert(items_.begin(), meshes.begin(), meshes.end());
    }
    preview_.clear();
    preview_w_ = preview_h_ = 0;
    preview_label_.clear();
    if (items_.empty())
        return; // hex head
    if (item_ >= items_.size())
        item_ = 0;
    const Item& it = items_[item_];
    if (it.kind >= 2) {
        build_mesh(eng, it);
        return;
    }
    ByteSpan container = data_;
    const BlockDirEntry& b = blocks_[it.blk];
    if (b.size && b.size < data_.size())
        container = ByteSpan(data_).subspan(b.offset, b.size);
    char buf[96];
    if (it.kind == 0) {
        auto images = tim2_parse(container);
        if (it.idx >= images.size())
            return;
        const Tim2Image& im = images[it.idx];
        Bytes rgba;
        if (!tim2_decode(container, im, rgba))
            return;
        preview_w_ = im.width;
        preview_h_ = im.height;
        preview_.resize(size_t(preview_w_) * preview_h_);
        std::memcpy(preview_.data(), rgba.data(), rgba.size());
        SDL_snprintf(buf, sizeof(buf), "TIM2 blk %u img %u/%zu  %dx%d  psm %u", it.blk, it.idx, images.size(),
                     preview_w_, preview_h_, im.psm);
    } else {
        Bytes rgba;
        u32 w = 0, h = 0;
        if (!texpkt_decode_nth(container, it.idx, rgba, w, h))
            return;
        preview_w_ = int(w);
        preview_h_ = int(h);
        preview_.resize(size_t(w) * h);
        std::memcpy(preview_.data(), rgba.data(), rgba.size());
        SDL_snprintf(buf, sizeof(buf), "texture blk %u tex %u  %ux%u", it.blk, it.idx, preview_w_, preview_h_);
    }
    preview_label_ = buf;
}

// Build the rotating point cloud for one mesh item: CHRTK4 batch triangles coloured by sampling
// each vertex UV in the record's texture window, or MAPTK4 stage strips in world space with their
// per-vertex colour (docs/formats/chrtk4.md, stage_geometry.md). Rebuilt when the chosen item
// changes; the character keeps its triangles so apply_pose can re-skin without re-parsing.
void BrowserScreen::build_mesh(Engine& eng, const Item& it) {
    if (mesh_ready_ && mesh_item_ == item_)
        return;
    mesh_ready_ = true;
    mesh_item_ = item_;
    mesh_.clear();
    mesh_col_.clear();
    mesh_label_.clear();
    mesh_label0_.clear();
    chr_tris_.clear();
    chr_col_.clear();
    chr_sk_ready_ = false;
    if (pose_ < 0)
        pose_ = eng.options().pose & 3;
    char buf[96];
    if (it.kind == 2) {
        mesh_kind_ = 1;
        ByteSpan blk = data_;
        if (blocks_[it.blk].size && blocks_[it.blk].size < data_.size())
            blk = ByteSpan(data_).subspan(blocks_[it.blk].offset, blocks_[it.blk].size);
        std::vector<ChrTriangle> tris;
        if (chrmesh_parse(blk, tris)) {
            GsVram vram;
            gsvram_load_packets(vram, data_, 0, size_t(blk.data() - data_.data()));
            for (const ChrTriangle& t : tris)
                for (int j = 0; j < 3; j++)
                    chr_col_.push_back(vram.sample_uv(t.tex.tbp0, t.tex.tbw, t.tex.psm, t.tex.cbp, t.tex.tw,
                                                      t.tex.th, t.tex.wms, t.tex.wmt, t.tex.minu, t.tex.maxu,
                                                      t.tex.minv, t.tex.maxv, t.uv[j][0], t.uv[j][1]));
            chr_tris_ = std::move(tris);
            chr_sk_ready_ = chr_sk_.parse(blk);
            if (chr_sk_ready_)
                skeleton_bind_world(chr_sk_, chr_bind_);
            // Motion bank: the record before the model (rec 320 for 321); costume pairs share one
            // bank, so also try two back (rec 320 for 322). §5.1.
            mbank_ready_ = false;
            for (int br = preview_rec_ - 1; br >= preview_rec_ - 2 && !mbank_ready_; br--) {
                if (br < 0 || br >= int(eng.vfs().index().count()))
                    continue;
                mbank_bytes_ = eng.vfs().read_record(br); // kept: MotionBank only borrows it
                ByteSpan span = mbank_bytes_;
                if (auto bs = block_dir_parse(mbank_bytes_, eng.vfs().index()[br].size); !bs.empty())
                    span = ByteSpan(mbank_bytes_).subspan(bs[0].offset, bs[0].size);
                mbank_ready_ = mbank_.parse(span) && mbank_.is_body_bank();
            }
            motion_ = (mbank_ready_ && pose_ == 0)
                          ? std::clamp(std::max(0, eng.options().motion), 0, int(mbank_.entries()) - 1)
                          : -1; // --pose 1..3 keeps the bend tests
            mtime_ = eng.options().mtime >= 0.f ? eng.options().mtime : 0.f; // --mtime freezes the clock
            frame_dirty_ = true;
            SDL_snprintf(buf, sizeof(buf), "CHRTK4 blk %u - %zu triangles, textured (rotating)", it.blk,
                         chr_tris_.size());
            mesh_label0_ = buf;
            apply_pose();
        }
    } else {
        mesh_kind_ = 2;
        Stage st;
        if (maptk4_parse(ByteSpan(data_).subspan(it.idx), st)) {
            // Texture window: the block with +0x04 == 0x20 (texture_packets.md §1).
            GsVram vram;
            const GsVram* pv = nullptr;
            for (size_t b = 0; b < blocks_.size(); b++) {
                ByteSpan cand = data_;
                if (blocks_[b].size && blocks_[b].size < data_.size())
                    cand = ByteSpan(data_).subspan(blocks_[b].offset, blocks_[b].size);
                if (cand.size() >= 8 && rd32(cand, 4) == 0x20) {
                    gsvram_load_packets(vram, cand, 0, cand.size());
                    pv = &vram;
                    break;
                }
            }
            size_t ntri = 0;
            for (const StageInstance& inst : st.instances) {
                if (inst.model < 0)
                    continue;
                for (const StageStrip& s : st.models[size_t(inst.model)].strips) {
                    ntri += s.verts.size() >= 3 ? s.verts.size() - 2 : 0;
                    for (const StageVertex& v : s.verts) {
                        float w[3];
                        stage_xform(inst.world.data(), v.pos.data(), w);
                        for (float x : w)
                            mesh_.push_back(std::isfinite(x) ? x : 0.f);
                        u32 px = 0xFFFFFFFFu;
                        if (pv && s.textured)
                            px = pv->sample_uv(s.tex.tbp0, s.tex.tbw, s.tex.psm, s.tex.cbp, s.tex.tw, s.tex.th,
                                               s.tex.wms, s.tex.wmt, s.tex.minu, s.tex.maxu, s.tex.minv,
                                               s.tex.maxv, v.uv[0], v.uv[1]);
                        mesh_col_.push_back(rgba(u8(std::min(255u, (px & 0xFF) * v.rgba[0] / 128)),
                                                u8(std::min(255u, ((px >> 8) & 0xFF) * v.rgba[1] / 128)),
                                                u8(std::min(255u, ((px >> 16) & 0xFF) * v.rgba[2] / 128))));
                    }
                }
            }
            SDL_snprintf(buf, sizeof(buf), "MAPTK4 +%zx - %zu models, %zu triangles (rotating)", size_t(it.idx),
                         st.models.size(), ntri);
            mesh_label_ = buf;
            frame_mesh();
        }
    }
}

// Frame the point cloud: characters use the plain box (no outliers); a stage's sky dome spans far
// beyond the playable area, so frame on the 1%/99% percentile box there.
void BrowserScreen::frame_mesh() {
    bool percentile = mesh_kind_ == 2;
    for (int c = 0; c < 3; c++) {
        std::vector<float> xs;
        for (size_t i = c; i < mesh_.size(); i += 3)
            xs.push_back(mesh_[i]);
        std::sort(xs.begin(), xs.end());
        size_t n = xs.size();
        if (!n) {
            mesh_lo_[c] = 0.f, mesh_hi_[c] = 1.f;
            continue;
        }
        if (!percentile) {
            mesh_lo_[c] = xs.front(), mesh_hi_[c] = xs.back();
        } else {
            float lo = xs[n / 100], hi = xs[n - 1 - n / 100];
            if (hi - lo < 1e-3f)
                lo = xs.front(), hi = xs.back() + 1.f;
            mesh_lo_[c] = lo, mesh_hi_[c] = hi;
        }
        if (mesh_hi_[c] - mesh_lo_[c] < 1e-3f)
            mesh_hi_[c] = mesh_lo_[c] + 1.f;
    }
}

// Rebuild the character cloud with the current pose. With a motion bank loaded and motion_ >= 0,
// decode motion_ at mtime_ (skeleton.md §5.7) and drive the bones through the §5.8 channel table
// (quaternion -> local rotation), plus root travel (ch 0, z negated) and pelvis height (ch 1 vs
// the 1115 standing baseline). Without a bank, L2/R2 cycle the test bends: 1 = bend bone 7
// (forearm) 1.2 rad, 2 = bend bone 14 (thigh) 0.8 rad, 3 = both.
void BrowserScreen::apply_pose() {
    mesh_.clear();
    std::vector<std::pair<int, float>> bends;
    bool playing = motion_ >= 0 && mbank_ready_ && chr_sk_ready_;
    if (!playing) {
        if (pose_ & 1)
            bends.push_back({7, 1.2f});
        if (pose_ & 2)
            bends.push_back({14, 0.8f});
    }
    std::vector<float> skin;
    std::array<float, 3> root_off = {0.f, 0.f, 0.f};
    std::vector<float> chans;
    if (playing) {
        motion_decode_time(mbank_, u32(motion_), mtime_, chans);
        std::vector<std::pair<int, std::array<float, 9>>> rots;
        for (int c = 3; c < kMotionChannels; c++) {
            int bone = motion_channel_bone(c);
            if (bone < 0)
                continue;
            std::array<float, 9> r9;
            quat_to_rot(chans.data() + 4 * c, r9.data());
            rots.push_back({bone, r9});
        }
        chr_skin_rot_matrices(chr_sk_, chr_bind_, rots, skin);
        // Channels 0/1 are root travel summed into the player's world position and never reach the
        // skeleton (§5.8); channel 2 is a whole-body yaw the browser leaves at zero. Browse in place.
    } else if (chr_sk_ready_ && !bends.empty())
        chr_skin_matrices(chr_sk_, chr_bind_, bends, skin);
    for (const ChrTriangle& t : chr_tris_)
        for (int j = 0; j < 3; j++) {
            std::array<float, 3> p = t.pos[j];
            if (!skin.empty()) {
                std::array<float, 3> p2;
                chr_skin_point(skin.data(), t.w[j], t.bone[j], p, p2);
                p = p2;
            }
            p[0] += root_off[0];
            p[1] += root_off[1];
            p[2] += root_off[2];
            for (float v : p)
                mesh_.push_back(std::isfinite(v) && std::fabs(v) < 5000.f ? v : 0.f);
        }
    mesh_col_ = chr_col_;
    if (!playing || frame_dirty_) { // freeze framing during playback so root travel is visible
        frame_mesh();
        frame_dirty_ = false;
    }
    static const char* pn[] = {"", " - bend7", " - bend14", " - bend7+14"};
    if (playing) {
        char buf[48];
        SDL_snprintf(buf, sizeof(buf), " - motion %d t=%.1f", motion_, double(mtime_));
        mesh_label_ = mesh_label0_ + buf;
    } else
        mesh_label_ = mesh_label0_ + (chr_sk_ready_ ? pn[pose_ & 3] : "");
}

void BrowserScreen::draw(Engine& eng, Framebuffer& fb) {
    ensure_list(eng);
    fb.clear(rgba(14, 16, 26));
    const DataBinIndex& idx = eng.vfs().index();
    fb.text(8, 6, "TEKKEN 4 REVISITED - asset browser", rgba(240, 200, 60), 2);
    char head[128];
    SDL_snprintf(head, sizeof(head), "%zu of %d records   L1/R1: preview   L2/R2: pose   Enter: checksum   Esc: quit",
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

    // Right pane: decoded TIM2 preview if the record holds one, else the hex head.
    int px = kListX + kListW + 24;
    refresh_preview(eng);
    if (!status_.empty())
        fb.text(8, fb.height() - 20, status_, rgba(120, 255, 120));
    if (!preview_.empty()) {
        int max_w = fb.width() - px - 8, max_h = fb.height() - 76;
        int scale = std::max(1, std::min(max_w / preview_w_, max_h / preview_h_));
        int dw = preview_w_ * scale, dh = preview_h_ * scale;
        int ox = px + (max_w - dw) / 2, oy = 60 + (max_h - dh) / 2;
        std::vector<u32> scaled(size_t(dw) * dh);
        u32 bg = rgba(14, 16, 26);
        for (int y = 0; y < dh; y++)
            for (int x = 0; x < dw; x++) {
                u32 p = preview_[size_t(y / scale) * preview_w_ + x / scale];
                u32 a = p >> 24;
                u32 b = bg;
                u32 r = ((p & 0xFF) * a + (b & 0xFF) * (255 - a)) / 255;
                u32 g = (((p >> 8) & 0xFF) * a + ((b >> 8) & 0xFF) * (255 - a)) / 255;
                u32 bl = (((p >> 16) & 0xFF) * a + ((b >> 16) & 0xFF) * (255 - a)) / 255;
                scaled[size_t(y) * dw + x] = rgba(u8(r), u8(g), u8(bl));
            }
        fb.blit(ox, oy, dw, dh, scaled.data());
        fb.text(px, 44, preview_label_, rgba(160, 170, 200));
        return;
    }
    if (!mesh_.empty()) {
        int max_w = fb.width() - px - 8, max_h = fb.height() - 76;
        float cx = (mesh_lo_[0] + mesh_hi_[0]) / 2, cy = (mesh_lo_[1] + mesh_hi_[1]) / 2,
              cz = (mesh_lo_[2] + mesh_hi_[2]) / 2;
        float ext = std::max(mesh_hi_[0] - mesh_lo_[0], mesh_hi_[1] - mesh_lo_[1]);
        ext = std::max(ext, mesh_hi_[2] - mesh_lo_[2]);
        if (!(ext > 1.f))
            ext = 1.f;
        float scale = 0.9f * std::min(float(max_w), float(max_h)) / ext;
        float ang = float(tick_) * 0.02f; // slow turntable about the model's up (y) axis
        float ca = SDL_cosf(ang), sa = SDL_sinf(ang);
        int ox = px + max_w / 2, oy = 60 + max_h / 2;
        for (size_t i = 0; i < mesh_.size(); i += 3) {
            float x = (mesh_[i] - cx) * scale, y = (mesh_[i + 1] - cy) * scale,
                  z = (mesh_[i + 2] - cz) * scale;
            int sx = ox + int(x * ca + z * sa), sy = oy - int(y); // yaw about the model's up (y) axis
            fb.fill_rect(sx, sy, 2, 2, mesh_col_[i / 3]);
        }
        fb.text(px, 44, mesh_label_, rgba(160, 170, 200));
        tick_++;
        if (motion_ >= 0 && mbank_ready_ && eng.options().mtime < 0.f) { // advance the motion clock
            mtime_ += 1.f / 60.f;
            if (mtime_ >= float(mbank_.frame_count(u32(motion_))))
                mtime_ = 0.f;
            apply_pose();
        }
        return;
    }
    fb.text(px, 44, "decoded head", rgba(160, 170, 200));
    if (!recs_.empty()) {
        Bytes h = eng.vfs().read_record(recs_[sel_]);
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
}

} // namespace t4r
