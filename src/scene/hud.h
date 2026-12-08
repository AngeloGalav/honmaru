#pragma once

// The fight HUD sprite layer (docs/specs/hud.md): record 1096 (19 pictures: timer box/digits,
// health-bar frame/background/gradient, round-win pips) and record 1097 (24 name plates), decoded
// from the disc and blitted onto the RGBA8 framebuffer in the game's 640x448 fight coordinates.
// Sprite (x, y) is the centre (hud.md §3); alpha 0x80 = opaque. The text pieces (top line,
// announcements) come from TextPrinter; this covers the sprite/quad pieces.

#include <string>
#include <vector>

#include "base/bytes.h"

namespace t4r {

class Vfs;
class TextPrinter;

class HudSprites {
public:
    struct Pic {
        int w = 0, h = 0;
        Bytes rgba; // RGBA8, alpha 0 or 255
    };

    bool load(Vfs&, std::string& err); // records 1096 + 1097
    bool ready() const { return !pics_.empty() && !plates_.empty(); }

    int picture_count() const { return int(pics_.size()); }
    int plate_count() const { return int(plates_.size()); }
    const Pic& pic(int i) const { return pics_[size_t(i)]; }
    const Pic& plate(int i) const { return plates_[size_t(i)]; }

    // Blit source rect (sx, sy, sw, sh) of `p` centred at (cx, cy) at 1:1, alpha-blended.
    // alpha 0x80 = opaque; mirror flips U.
    void blit(u32* px, int fw, int fh, const Pic& p, int sx, int sy, int sw, int sh, int cx, int cy,
              int alpha, bool mirror = false) const;
    void blit_center(u32* px, int fw, int fh, const Pic& p, int cx, int cy, int alpha,
                     bool mirror = false) const {
        blit(px, fw, fh, p, 0, 0, p.w, p.h, cx, cy, alpha, mirror);
    }

private:
    std::vector<Pic> pics_;   // record 1096, 19 pictures
    std::vector<Pic> plates_; // record 1097, 24 name plates
};

// The values the HUD shows. The engine fills these from the fight state (for now, capture facts).
struct HudState {
    int timer = 99;         // seconds shown (frames / 60, clamped 0-99)
    int hp[2] = {0, 0};     // fighter +0x6BC
    int maxhp[2] = {1, 1};  // fighter +0x6C0
    int wins[2] = {0, 0};   // round-win pips lit (fighter +0x8E)
    int rounds_to_win = 2;  // 0x357D74
    int plate[2] = {0, 0};  // record-1097 plate index per side
};

// Draw the persistent arcade HUD sprites (timer box/digits, bar frames/backgrounds/gradient,
// round-win pips, name plates) onto px (w x h RGBA8). Text is the caller's (TextPrinter).
void draw_fight_hud(const HudSprites&, const HudState&, u32* px, int w, int h);

} // namespace t4r
