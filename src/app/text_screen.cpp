#include "app/text_screen.h"

#include <algorithm>
#include <cstdlib>

#include "app/engine.h"
#include "app/framebuffer.h"
#include "app/png.h"
#include "disc/elf.h"

namespace t4r {

bool TextScreen::init(Engine& eng, std::string& err) {
    Bytes raw = eng.vfs().disc().boot_elf(); // must outlive the ElfImage (it borrows these bytes)
    ElfImage elf;
    if (!elf.load(raw, err))
        return false;
    if (!text_.load_program(elf, err))
        return false;
    if (!text_.load_record1(eng.vfs().read_record(1), err))
        return false;
    names_ = text_.short_names(elf);
    if (getenv("T4R_TEXT_DUMP")) { // debug: dump the decoded atlases for comparison
        int w25, h25, w1, h1;
        Bytes pal6, font1;
        text_.debug_dump_atlases(w25, h25, pal6, w1, h1, font1);
        write_png("build/my_fonts25.png", w25, h25, reinterpret_cast<const u32*>(pal6.data()));
        write_png("build/my_font1.png", w1, h1, reinterpret_cast<const u32*>(font1.data()));
    }
    ready_ = true;
    return true;
}

void TextScreen::draw(Engine&, Framebuffer& fb) {
    fb.clear(rgba(0, 0, 0));
    if (!ready_)
        return;
    // The three capture records of text.md §3.1, at their queued positions.
    text_.draw(fb.pixels(), fb.width(), fb.height(), 225, 44, 2, 6, 128, "STAGE 2");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 133, 4, 1, 4, 128, "  00:27:38");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 198, 209, 2, 16, 64, "GAME OVER");
    // One line per font family, plus the announcement style of hud.md §6.
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 90, 1, 7, 128, "font1 abc XYZ 0123456789 %&!?");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 112, 3, 7, 128, "font3");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 160, 4, 7, 128, "font4");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 210, 5, 7, 128, "font5");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 240, 6, 7, 128, "font6 abc 0123456789");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 264, 7, 7, 128, "font7 abc 0123456789");
    text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 292, 8, 7, 128, "font8 abc 0123456789");
    text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 344, 2, 10, 128, "ROUND 1", 1.0f);
    text_.draw_centred(fb.pixels(), fb.width(), fb.height(), 320, 392, 3, 7, 128, "FIGHT!", 1.5f);
    if (names_.size() == 25)
        text_.draw(fb.pixels(), fb.width(), fb.height(), 8, 424, 1, 7, 128,
                   names_[8] + " vs " + names_[9]);
}

} // namespace t4r
