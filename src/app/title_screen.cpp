#include "app/title_screen.h"

#include <algorithm>

#include "app/engine.h"
#include "app/framebuffer.h"
#include "disc/data_bin.h"
#include "disc/elf.h"
#include "disc/tim2.h"
#include "input/pad.h"
#include "vfs/vfs.h"

namespace t4r {

namespace {
// Load record `rec`, block `block`, as RGBA; false if absent.
bool load_block(Engine& eng, int rec, int block, std::vector<u32>& out, int& w, int& h) {
    Bytes data = eng.vfs().read_record(rec);
    auto blocks = block_dir_parse(data, eng.vfs().index()[size_t(rec)].size);
    if (block >= int(blocks.size()))
        return false;
    ByteSpan c = ByteSpan(data).subspan(blocks[size_t(block)].offset, blocks[size_t(block)].size);
    auto imgs = tim2_parse(c);
    if (imgs.empty())
        return false;
    Bytes rgba;
    if (!tim2_decode(c, imgs[0], rgba))
        return false;
    w = imgs[0].width;
    h = imgs[0].height;
    out.assign(reinterpret_cast<const u32*>(rgba.data()),
               reinterpret_cast<const u32*>(rgba.data()) + rgba.size() / 4);
    return true;
}
} // namespace

bool TitleScreen::init(Engine& eng, std::string& err) {
    Bytes raw = eng.vfs().disc().boot_elf();
    ElfImage elf;
    if (!elf.load(raw, err))
        return false;
    if (!text_.load_program(elf, err) || !text_.load_record1(eng.vfs().read_record(1), err))
        return false;
    int w = 0, h = 0;
    if (!load_block(eng, 242, 1, sky_, w, h)) // title sky (640x160, stretched)
        return false;
    sky_w_ = w;
    sky_h_ = h;
    if (!load_block(eng, 1098, 0, logo_, logo_w_, logo_h_)) // the TEKKEN 4 logo
        return false;
    ready_ = true;
    return true;
}

void TitleScreen::on_pad(Engine&, uint32_t pressed) {
    if (fade_ < 0 && (pressed & (kPadStart | kPadCircle)))
        start_seen_ = true;
}

void TitleScreen::draw(Engine&, Framebuffer& fb) {
    fb.clear(rgba(0, 0, 0));
    if (!ready_)
        return;
    // Sky stretched to the screen (the TIM2 is 640x160, mapped over the whole 640x448).
    for (int y = 0; y < fb.height(); y++) {
        int sy = std::min(sky_h_ - 1, y * sky_h_ / fb.height());
        for (int x = 0; x < fb.width(); x++) {
            int sx = std::min(sky_w_ - 1, x * sky_w_ / fb.width());
            fb.pixels()[size_t(y) * fb.width() + x] = sky_[size_t(sy) * sky_w_ + sx] | 0xFF000000u;
        }
    }
    // Logo centred on the game's anchor (336, 224), added to the sky (it glows: the TIM2 is fully
    // opaque with black around the letters, so black adds nothing).
    int lx = 336 - logo_w_ / 2, ly = 224 - logo_h_ / 2;
    for (int y = 0; y < logo_h_; y++)
        for (int x = 0; x < logo_w_; x++) {
            int dx = lx + x, dy = ly + y;
            if (dx < 0 || dy < 0 || dx >= fb.width() || dy >= fb.height())
                continue;
            u32 s = logo_[size_t(y) * logo_w_ + x];
            u32& d = fb.pixels()[size_t(dy) * fb.width() + size_t(dx)];
            auto add = [&](int sh) {
                int v = int((d >> sh) & 0xFF) + int((s >> sh) & 0xFF);
                return uint32_t(std::min(255, v)) << sh;
            };
            d = 0xFF000000u | add(16) | add(8) | add(0);
        }
    // The two PRESS START sprites (menus.md §1: items at (0x1480, 0x16E0) and (0x1400, 0x1980) =
    // (328, 366) and (320, 408); the sprite bank record 103 is undecoded, so text stands in).
    if ((frames_ / 32) % 2 == 0) {
        text_.draw({fb.pixels(), fb.width(), fb.height()}, 328, 366, 1, 7, 128, "PRESS START");
        text_.draw({fb.pixels(), fb.width(), fb.height()}, 320, 408, 1, 7, 128, "PRESS START");
    }
    // fn 0x1E1208 state 3: after 0xB4 frames the title leaves; Start goes to the menu, no input
    // would go to the attract loop (not wired: the title loops instead).
    if (fade_ < 0 && ++frames_ > 0xB3) {
        if (start_seen_)
            fade_ = 60; // the game's 0x3C-frame fade before the movie/menu
        else
            frames_ = 0;
    }
    if (fade_ >= 0) {
        int t = fade_--; // darken over the fade
        for (int i = 0; i < fb.width() * fb.height(); i++) {
            u32 p = fb.pixels()[i];
            auto dim = [&](int sh) { return ((p >> sh) & 0xFFu) * uint32_t(t) / 60u << sh; };
            fb.pixels()[i] = 0xFF000000u | dim(16) | dim(8) | dim(0);
        }
        if (fade_ < 0)
            quit_requested = true; // the menu screen underneath takes over
    }
}

} // namespace t4r
