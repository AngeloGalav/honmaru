#include "app/options_screen.h"

#include <algorithm>
#include <cstdio>

#include "app/engine.h"
#include "app/framebuffer.h"
#include "disc/elf.h"
#include "vfs/vfs.h"

namespace t4r {

namespace {
constexpr u32 kPages = 0x002B9DF0; // 15 x 0x18 (menus.md §3)
constexpr u32 kOptionsBlock = 0x0036C2B8; // the game's options/progress block (RAM)
constexpr int kBlockSize = 0x88; // its size (saves.md §5.2)
} // namespace

bool OptionsScreen::init(Engine& eng, std::string& err) {
    Bytes raw = eng.vfs().disc().boot_elf();
    ElfImage elf;
    if (!elf.load(raw, err))
        return false;
    if (!text_.load_program(elf, err) || !text_.load_record1(eng.vfs().read_record(1), err))
        return false;
    prog_ = eng.progress();
    for (int pg = 0; pg < 15; pg++) {
        ByteSpan p = elf.at(kPages + 0x18 * u32(pg), 0x18);
        if (p.size() < 0x18)
            break;
        int count = rd8(p, 4);
        u32 items = rd32(p, 0);
        titles_.push_back(elf_string(elf, rd32(p, 0x14)));
        std::vector<Item> page;
        for (int i = 0; i < count && i < 16; i++) {
            ByteSpan it = elf.at(items + 0x18 * u32(i), 0x18);
            if (it.size() < 0x18)
                break;
            Item en;
            u32 tgt = rd32(it, 0);
            en.off = tgt >= kOptionsBlock && tgt < kOptionsBlock + kBlockSize
                         ? int(tgt - kOptionsBlock)
                         : -1;
            en.dflt = int(rd32(it, 8));
            en.fn = int(rd32(it, 4)); // LOAD 0x1E2C60 / SAVE 0x1E2C40 on the memcard page
            en.label = elf_string(elf, rd32(it, 0xC));
            en.type = int(rd16(it, 0x10) & 0xFF);
            en.nchoices = int(rd16(it, 0x10) >> 8);
            u32 names = rd32(it, 0x14);
            for (int k = 0; k < en.nchoices && k < 32; k++) {
                u32 s = rd32(elf.at(names + 4 * u32(k), 4), 0);
                en.choices.push_back(s ? elf_string(elf, s) : std::string());
            }
            page.push_back(std::move(en));
            if (en.off >= 0 && !eng.progress_imported())
                prog_[size_t(en.off)] = uint8_t(en.dflt); // fresh game: item defaults
        }
        pages_.push_back(std::move(page));
    }
    if (pages_.empty()) {
        err = "no option pages read from 0x2B9DF0";
        return false;
    }
    ready_ = true;
    return true;
}

std::string OptionsScreen::value_text(const Item& it) const {
    if (it.off < 0)
        return "";
    int v = prog_[size_t(it.off)];
    if (v < int(it.choices.size()) && !it.choices[size_t(v)].empty())
        return it.choices[size_t(v)];
    return std::to_string(v);
}

void OptionsScreen::draw(Engine&, Framebuffer& fb) {
    fb.clear(rgba(8, 8, 24));
    if (!ready_)
        return;
    u32* px = fb.pixels();
    const int fw = fb.width(), fh = fb.height();
    // Page titles are SJIS in the program; only the ASCII ones render with our font.
    const std::string& title = titles_[size_t(page_)];
    if (!title.empty() &&
        std::all_of(title.begin(), title.end(), [](char c) { return c >= 0x20 && c < 0x7F; }))
        text_.draw(px, fw, fh, 60, 30, 1, 4, 128, title);
    char pagebuf[24];
    std::snprintf(pagebuf, sizeof pagebuf, "%d/15", page_ + 1);
    text_.draw(px, fw, fh, 540, 30, 1, 6, 128, pagebuf);
    int y = 80;
    const auto& items = page_items();
    for (size_t i = 0; i < items.size(); i++) {
        bool sel = int(i) == cursor_;
        text_.draw(px, fw, fh, 60, y, 1, sel ? 7 : 6, 128, items[i].label);
        if (sel)
            text_.draw(px, fw, fh, 40, y, 1, 4, 128, ">");
        std::string v = value_text(items[i]);
        if (!v.empty())
            text_.draw(px, fw, fh, 360, y, 1, sel ? 7 : 6, 128, v);
        y += 24;
    }
    if (saved_ > 0) {
        saved_--;
        text_.draw_centred(px, fw, fh, fw / 2, fh - 40, 1, 7, 128, saved_msg_, 1.0f);
    }
}

void OptionsScreen::on_pad(Engine& eng, uint32_t pressed) {
    if (!ready_)
        return;
    const auto& items = page_items();
    int n = int(items.size());
    if (pressed & kPadUp)
        cursor_ = (cursor_ + n - 1) % n;
    if (pressed & kPadDown)
        cursor_ = (cursor_ + 1) % n;
    const Item& cur = items[size_t(cursor_)];
    int span = cur.nchoices > 0 ? cur.nchoices : 2;
    if (cur.off >= 0 && (cur.type == 3 || cur.type == 4 || cur.type == 6)) {
        int v = prog_[size_t(cur.off)];
        if (pressed & kPadLeft)
            prog_[size_t(cur.off)] = uint8_t((v + span - 1) % span);
        if (pressed & kPadRight)
            prog_[size_t(cur.off)] = uint8_t((v + 1) % span);
    }
    if (pressed & (kPadCircle | kPadCross)) {
        if (cur.type == 10) // EXIT
            quit_requested = true;
        else if (cur.type == 9) { // DEFAULT: reset this page's bytes
            for (const Item& it : items)
                if (it.off >= 0)
                    prog_[size_t(it.off)] = uint8_t(it.dflt);
        } else if (cur.type == 1 && cur.dflt >= 2 && cur.dflt - 2 < int(pages_.size())) {
            page_ = cur.dflt - 2; // submenu: the target page is default - 2 (verified on page 0)
            cursor_ = 0;
        } else if (cur.type == 8 && page_ + 2 < int(pages_.size())) { // page link (inferred)
            page_ += 2;
            cursor_ = 0;
        } else if (cur.type == 5) { // memory-card page: LOAD (fn 0x1E2C60) or SAVE (0x1E2C40)
            const std::string& p = eng.options().export_sys;
            std::string path = p.empty() ? "t4r_sysdata.bin" : p;
            bool is_load = cur.fn == 0x001E2C60;
            if (is_load ? eng.load_sys_file(path) : eng.write_sys_file(path)) {
                saved_ = 120;
                saved_msg_ = is_load ? "LOADED" : "SAVED";
            }
        }
    }
    if (pressed & kPadSelect)
        quit_requested = true;
}

} // namespace t4r
