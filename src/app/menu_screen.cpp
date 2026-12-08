#include "app/menu_screen.h"

#include <algorithm>

#include "app/engine.h"
#include "app/mode_screen.h"
#include "app/options_screen.h"
#include "app/framebuffer.h"
#include "disc/data_bin.h"
#include "disc/elf.h"
#include "disc/tim2.h"
#include "vfs/vfs.h"

namespace t4r {

namespace {
constexpr u32 kMenuTable = 0x0030D4C8; // 11 x 0x1C: {char *name, u8 kind, ...} (menus.md §2)
constexpr int kMenuStride = 0x1C;
constexpr int kMenuRows = 10; // TIME ATTACK (row 10) is reached from ARCADE, not a menu row
} // namespace

bool MenuScreen::init(Engine& eng, std::string& err) {
    Bytes raw = eng.vfs().disc().boot_elf(); // must outlive the ElfImage
    ElfImage elf;
    if (!elf.load(raw, err))
        return false;
    if (!text_.load_program(elf, err))
        return false;
    if (!text_.load_record1(eng.vfs().read_record(1), err))
        return false;
    for (int i = 0; i < kMenuRows; i++) {
        ByteSpan e = elf.at(kMenuTable + kMenuStride * i, kMenuStride);
        if (e.size() < kMenuStride)
            break;
        Entry en;
        en.name = elf_string(elf, rd32(e, 0));
        en.kind = rd8(e, 4);
        entries_.push_back(std::move(en));
    }
    if (entries_.empty()) {
        err = "no menu entries read from 0x30D4C8";
        return false;
    }
    // Background: record 118 block 0 (640x448 TIM2).
    Bytes rec = eng.vfs().read_record(118);
    if (auto blocks = block_dir_parse(rec, eng.vfs().index()[118].size); !blocks.empty()) {
        ByteSpan c = ByteSpan(rec).subspan(blocks[0].offset, blocks[0].size);
        if (auto imgs = tim2_parse(c); !imgs.empty()) {
            Bytes rgba;
            if (tim2_decode(c, imgs[0], rgba))
                bg_.assign(reinterpret_cast<const u32*>(rgba.data()),
                           reinterpret_cast<const u32*>(rgba.data()) + rgba.size() / 4);
        }
    }
    ready_ = true;
    return true;
}

void MenuScreen::draw(Engine&, Framebuffer& fb) {
    fb.clear(rgba(8, 8, 24));
    if (!ready_)
        return;
    // Background 1:1 (the menu runs at the game's 640x448).
    int bw = 640, bh = 448;
    for (int y = 0; y < std::min(bh, fb.height()); y++)
        for (int x = 0; x < std::min(bw, fb.width()); x++)
            fb.pixels()[size_t(y) * fb.width() + x] = bg_[size_t(y) * bw + x];
    // Mode list (menus.md §2 order). The selected row is white with a marker; others grey.
    int x = 60, y = 150;
    for (size_t i = 0; i < entries_.size(); i++) {
        bool sel = int(i) == cursor_;
        text_.draw(fb.pixels(), fb.width(), fb.height(), x, y, 1, sel ? 7 : 6, 128, entries_[i].name);
        if (sel)
            text_.draw(fb.pixels(), fb.width(), fb.height(), x - 20, y, 1, 4, 128, ">");
        y += 24;
    }
}

void MenuScreen::on_pad(Engine& eng, uint32_t pressed) {
    if (pressed & kPadUp)
        cursor_ = (cursor_ + int(entries_.size()) - 1) % int(entries_.size());
    if (pressed & kPadDown)
        cursor_ = (cursor_ + 1) % int(entries_.size());
    // Confirm: the game's menu accepts the whole face-button + Start group (fn 0x1E0AA0 state 3
    // tests the press-edge word & 0x8F0; input.md's bit map).
    if (pressed & (kPadStart | kPadCross | kPadCircle)) {
        int kind = entries_[size_t(cursor_)].kind;
        if (kind == 0 || kind == 2 || kind == 3 || kind == 4 || kind == 6 || kind == 7 ||
            kind == 8) {
            // Arcade, Story, VS, Team, Survival, Practice, Training: select then fight
            // (modes.md §5).
            auto s = std::make_unique<ModeScreen>();
            std::string err;
            if (s->init(eng, kind, err))
                eng.push_screen(std::move(s));
        } else if (kind == 11) { // OPTIONS -> the option pages (menus.md §3)
            auto s = std::make_unique<OptionsScreen>();
            std::string err;
            if (s->init(eng, err))
                eng.push_screen(std::move(s));
        } else {
            quit_requested = true; // Tekken Force and Theater are not wired yet
        }
    }
}

} // namespace t4r
