#include "scene/hud.h"

#include <algorithm>

#include "disc/data_bin.h"
#include "disc/tim2.h"
#include "scene/text.h"
#include "vfs/vfs.h"

namespace t4r {

namespace {
// Decode one block-directory record of one-picture TIM2 containers into Pics.
bool decode_pics(ByteSpan rec, u64 rec_size, std::vector<HudSprites::Pic>& out, std::string& err) {
    std::vector<BlockDirEntry> blocks = block_dir_parse(rec, rec_size);
    if (blocks.empty()) {
        err = "record is not a block directory";
        return false;
    }
    out.clear();
    for (const BlockDirEntry& b : blocks) {
        ByteSpan c = rec.subspan(b.offset, b.size);
        std::vector<Tim2Image> imgs = tim2_parse(c);
        if (imgs.empty()) {
            err = "a HUD block is not a TIM2 container";
            return false;
        }
        Bytes rgba;
        if (!tim2_decode(c, imgs[0], rgba)) {
            err = "a HUD picture failed to decode";
            return false;
        }
        // The alpha stays the GS texel alpha (0x80 = opaque): the frames and plates are partly
        // translucent (hud.md §4, blend 1).
        HudSprites::Pic p;
        p.w = imgs[0].width;
        p.h = imgs[0].height;
        p.rgba = std::move(rgba);
        out.push_back(std::move(p));
    }
    return true;
}
} // namespace

bool HudSprites::load(Vfs& vfs, std::string& err) {
    Bytes r96 = vfs.read_record(1096), r97 = vfs.read_record(1097);
    if (!decode_pics(r96, vfs.index()[1096].size, pics_, err))
        return false;
    if (!decode_pics(r97, vfs.index()[1097].size, plates_, err))
        return false;
    return true;
}

void HudSprites::blit(u32* px, int fw, int fh, const Pic& p, int sx, int sy, int sw, int sh, int cx,
                      int cy, int alpha, bool mirror) const {
    if (sw <= 0 || sh <= 0 || alpha <= 0)
        return;
    int a = std::min(alpha, 128);
    int x0 = cx - sw / 2, y0 = cy - sh / 2;
    for (int dy = 0; dy < sh; dy++) {
        int py = y0 + dy;
        if (py < 0 || py >= fh)
            continue;
        int syy = sy + dy;
        if (syy < 0 || syy >= p.h)
            continue;
        for (int dx = 0; dx < sw; dx++) {
            int pxx = x0 + dx;
            if (pxx < 0 || pxx >= fw)
                continue;
            int sxx = sx + (mirror ? sw - 1 - dx : dx);
            if (sxx < 0 || sxx >= p.w)
                continue;
            const u8* s = p.rgba.data() + (size_t(syy) * p.w + sxx) * 4;
            // GS ALPHA (Cs - Cd) * As >> 7 + Cd with As = texel alpha * vertex alpha >> 7.
            const int as = s[3] * a >> 7;
            if (!as)
                continue;
            u32* d = px + size_t(py) * fw + pxx;
            u32 dv = *d;
            int dr = dv & 0xFF, dg = (dv >> 8) & 0xFF, db = (dv >> 16) & 0xFF;
            auto mix = [&](int c, int dc) { return u32(std::clamp(dc + ((c - dc) * as >> 7), 0, 255)); };
            u32 r = mix(s[0], dr), g = mix(s[1], dg), b = mix(s[2], db);
            *d = r | (g << 8) | (b << 16) | (255u << 24);
        }
    }
}

void draw_fight_hud(const HudSprites& hud, const HudState& st, u32* px, int w, int h) {
    if (!hud.ready())
        return;
    const int A = 128; // opaque
    // Static frame (hud.md §3): timer box, both bar frames and backgrounds.
    hud.blit_center(px, w, h, hud.pic(5), 322, 34, A); // timer box
    hud.blit_center(px, w, h, hud.pic(1), 171, 35, A); // P0 frame
    hud.blit_center(px, w, h, hud.pic(1), 466, 35, A, true); // P1 frame (mirrored)
    hud.blit_center(px, w, h, hud.pic(2), 155, 36, A); // P0 bar background
    hud.blit_center(px, w, h, hud.pic(2), 482, 36, A, true); // P1 bar background

    // Health bars (hud.md §3.1): picture 4 cropped to the health length. P0 grows left from the
    // fixed right edge x = 283; P1 grows right from x = 354. (The 14 px slant is a later refinement.)
    auto bar_px = [&](int side) {
        double hp = st.hp[side], m = st.maxhp[side] > 0 ? st.maxhp[side] : 1;
        if (hp >= m)
            return 256;
        if (hp <= 0)
            return 0;
        return int(hp * 3808.0 / m + 288) / 16; // trunc(h*3808/m) + 288, in 1/16 px -> px
    };
    int l0 = bar_px(0), l1 = bar_px(1);
    if (l0 > 0)
        hud.blit(px, w, h, hud.pic(4), 256 - l0, 0, l0, 21, 283 - l0 / 2, 36, A, true);
    if (l1 > 0)
        hud.blit(px, w, h, hud.pic(4), 0, 0, l1, 21, 354 + l1 / 2, 36, A);

    // Timer digits (hud.md §3.6): picture 0, cells 30x32, always two digits (5 s shows 05), step 29 px
    // from x 304.
    int t = std::clamp(st.timer, 0, 99);
    hud.blit(px, w, h, hud.pic(0), t / 10 * 30, 0, 30, 32, 304, 34, A);
    hud.blit(px, w, h, hud.pic(0), t % 10 * 30, 0, 30, 32, 333, 34, A);

    // Round-win pips (hud.md §3.3): N = rounds to win, lit = wins. P0 x 255-23i, P1 x 382+23i.
    for (int i = 0; i < st.rounds_to_win; i++) {
        int y = 59 - i;
        hud.blit_center(px, w, h, hud.pic(st.wins[0] > i ? 7 : 6), 255 - 23 * i, y, A);
        hud.blit_center(px, w, h, hud.pic(st.wins[1] > i ? 7 : 6), 382 + 23 * i, y, A);
    }

    // Name plates (hud.md §3.4): record-1097 plate at (86, 57) P0 and (557, 57) P1.
    if (st.plate[0] >= 0 && st.plate[0] < hud.plate_count())
        hud.blit_center(px, w, h, hud.plate(st.plate[0]), 86, 57, A);
    if (st.plate[1] >= 0 && st.plate[1] < hud.plate_count())
        hud.blit_center(px, w, h, hud.plate(st.plate[1]), 557, 57, A);
}

} // namespace t4r
