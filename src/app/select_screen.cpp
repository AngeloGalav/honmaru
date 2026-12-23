#include "app/select_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "app/engine.h"
#include "app/framebuffer.h"
#include "disc/data_bin.h"
#include "disc/elf.h"
#include "disc/tim2.h"
#include "vfs/vfs.h"

namespace t4r {

namespace {
constexpr u32 kGrid = 0x0030F078;   // 20 x {u16 slot, u8 up, down, left, right} (menus.md §8)
constexpr u32 kSelect = 0x002BA620; // 21 x {u32 files, s16 count, u16, u16 name file, u16}
constexpr u32 kFiles = 0x0030E100;  // per-file table (modes.md §4.2)
constexpr u32 kShortNames = 0x31A5C8;
constexpr u32 kUnlockAlways = 0x001E2C88; // per-file table +0x18: the "always available" fn
constexpr u32 kUnlockProgress = 0x001EC350; // +0x18: unlocked by the progress bit (fn 0x1EC350)
constexpr int kRandomSlot = 21;
constexpr size_t kQuestionFace = 24; // the "?" face tile (rec 111 block 24; 25 is the red variant)

void decode_pics(Vfs& vfs, int rec, std::vector<SelectScreen::Pic>& out) {
    out.clear();
    Bytes r = vfs.read_record(rec);
    auto blocks = block_dir_parse(r, vfs.index()[rec].size);
    ByteSpan whole(r);
    for (const BlockDirEntry& b : blocks) {
        ByteSpan c = whole.subspan(b.offset, b.size);
        auto imgs = tim2_parse(c);
        if (imgs.empty() || imgs[0].width == 0)
            continue;
        Bytes rgba;
        if (!tim2_decode(c, imgs[0], rgba))
            continue;
        for (size_t i = 3; i < rgba.size(); i += 4)
            rgba[i] = rgba[i] ? 255 : 0;
        SelectScreen::Pic p;
        p.w = imgs[0].width;
        p.h = imgs[0].height;
        p.rgba = std::move(rgba);
        out.push_back(std::move(p));
    }
}

void blit_pic(u32* px, int fw, int fh, const SelectScreen::Pic& p, int x0, int y0) {
    for (int dy = 0; dy < p.h; dy++)
        for (int dx = 0; dx < p.w; dx++) {
            int x = x0 + dx, y = y0 + dy;
            if (x < 0 || x >= fw || y < 0 || y >= fh)
                continue;
            const u8* s = p.rgba.data() + (size_t(dy) * p.w + dx) * 4;
            if (!s[3])
                continue;
            px[size_t(y) * fw + x] = s[0] | (u32(s[1]) << 8) | (u32(s[2]) << 16) | (255u << 24);
        }
}

void rect(u32* px, int fw, int fh, int x0, int y0, int x1, int y1, u32 col) {
    for (int x = x0; x <= x1; x++)
        for (int y : {y0, y1})
            if (x >= 0 && x < fw && y >= 0 && y < fh)
                px[size_t(y) * fw + x] = col;
    for (int y = y0; y <= y1; y++)
        for (int x : {x0, x1})
            if (x >= 0 && x < fw && y >= 0 && y < fh)
                px[size_t(y) * fw + x] = col;
}
} // namespace

bool SelectScreen::init(Engine& eng, Out& out, std::string& err) {
    out_ = &out;
    Bytes raw = eng.vfs().disc().boot_elf();
    ElfImage elf;
    if (!elf.load(raw, err))
        return false;
    if (!text_.load_program(elf, err) || !text_.load_record1(eng.vfs().read_record(1), err))
        return false;
    for (int i = 0; i < 20; i++) {
        ByteSpan e = elf.at(kGrid + 6 * u32(i), 6);
        if (e.size() < 6)
            break;
        cells_.push_back({rd16(e, 0), rd8(e, 2), rd8(e, 3), rd8(e, 4), rd8(e, 5)});
    }
    if (int(cells_.size()) < 20) {
        err = "select grid table too short";
        return false;
    }
    progress_ = eng.progress();
    for (int f = 0; f < 0x70; f++) { // unlock state and story index from the per-file table
        ByteSpan fe = elf.at(kFiles + 0x1C * u32(f), 0x1C);
        file_always_[f] = fe.size() >= 0x1C && rd32(fe, 0x18) == kUnlockAlways;
        file_fn_[f] = fe.size() >= 0x1C ? rd32(fe, 0x18) : 0;
        file_charid_[f] = fe.size() >= 0x1C ? int(rd16(fe, 0)) : -1;
        file_costume_[f] = fe.size() >= 0x1C ? int(rd16(fe, 2)) : 0;
        file_story_[f] = fe.size() >= 0x1C ? int(rd32(fe, 0x14)) : -1;
    }
    for (int i = 0; i < 21; i++) { // remember each slot's file list and char id
        ByteSpan e = elf.at(kSelect + 12 * u32(i), 12);
        if (e.size() < 12)
            break;
        slot_files_[i].clear();
        int count = s16(rd16(e, 4));
        ByteSpan fl = elf.at(rd32(e, 0), 4 * u32(std::max(count, 0)));
        for (int k = 0; k < count && fl.size() >= 4 * size_t(k + 1); k++)
            slot_files_[i].push_back(int(rd32(fl, 4 * size_t(k))));
        int f = file_at(i);
        ByteSpan fe = f >= 0 ? elf.at(kFiles + 0x1C * u32(f), 0x1C) : ByteSpan();
        slot_charid_[i] = fe.size() >= 2 ? int(rd16(fe, 0)) : -1;
    }
    if (auto blocks = block_dir_parse(eng.vfs().read_record(118), eng.vfs().index()[118].size);
        !blocks.empty()) {
        Bytes rec = eng.vfs().read_record(118);
        ByteSpan c = ByteSpan(rec).subspan(blocks[0].offset, blocks[0].size);
        if (auto imgs = tim2_parse(c); !imgs.empty()) {
            Bytes rgba;
            if (tim2_decode(c, imgs[0], rgba))
                bg_.assign(reinterpret_cast<const u32*>(rgba.data()),
                           reinterpret_cast<const u32*>(rgba.data()) + rgba.size() / 4);
        }
    }
    decode_pics(eng.vfs(), 111, faces_);
    decode_pics(eng.vfs(), 117, portraits_);
    decode_pics(eng.vfs(), 110, plates_);
    if (faces_.empty() || portraits_.empty() || plates_.empty()) {
        err = "select assets did not decode";
        return false;
    }
    ready_ = true;
    return true;
}

int SelectScreen::cell_of(int slot) const {
    for (size_t i = 0; i < cells_.size(); i++)
        if (cells_[i].slot == slot)
            return int(i);
    return -1;
}

bool SelectScreen::unlocked(int slot) const {
    if (slot == kRandomSlot)
        return true;
    for (int f : slot_files_[size_t(slot)]) {
        if (file_fn_[size_t(f)] == kUnlockAlways)
            return true;
        // Progress unlock: byte +0x60+char id, bit = costume (fn 0x001EC350, saves.md §5.2).
        if (file_fn_[size_t(f)] == kUnlockProgress && progress_ &&
            file_charid_[size_t(f)] >= 0 && file_charid_[size_t(f)] < 0x28 &&
            (progress_[0x60 + size_t(file_charid_[size_t(f)])] >> file_costume_[size_t(f)]) & 1)
            return true;
    }
    return false;
}

int SelectScreen::file_at(int slot, int costume) const {
    const auto& v = slot_files_[size_t(slot)];
    if (v.empty())
        return -1;
    // The first unlocked costume (progress bits included).
    for (int f : v)
        if (file_always_[size_t(f)] ||
            (file_fn_[size_t(f)] == kUnlockProgress && progress_ &&
             ((progress_[0x60 + size_t(file_charid_[size_t(f)])] >>
               file_costume_[size_t(f)]) & 1)))
            return f;
    return v[size_t(std::min(costume, int(v.size()) - 1))];
}

void SelectScreen::move(int dir) {
    const Cell& c = cells_[size_t(cursor_)];
    cursor_ = dir == 0 ? c.up : dir == 1 ? c.down : dir == 2 ? c.left : c.right;
}

void SelectScreen::decide() {
    int slot = slot_at(cursor_);
    if (slot == kRandomSlot) {
        do
            slot = int(std::rand() % 19);
        while (!unlocked(slot));
    }
    out_->decided = true;
    out_->slot = slot;
    out_->file = file_at(slot);
    quit_requested = true;
}

void SelectScreen::draw(Engine&, Framebuffer& fb) {
    if (!ready_)
        return;
    fb.clear(rgba(8, 8, 24));
    u32* px = fb.pixels();
    const int fw = fb.width(), fh = fb.height();
    for (int y = 0; y < std::min(448, fh); y++)
        for (int x = 0; x < std::min(640, fw); x++)
            px[size_t(y) * fw + x] = bg_[size_t(y) * 640 + x];
    // The grid: 4 columns x 5 rows of 56x57 faces at a 60x61 pitch.
    const int ox = 368, oy = 66, pw = 60, ph = 61;
    for (size_t i = 0; i < cells_.size(); i++) {
        const int slot = int(cells_[i].slot);
        const int x = ox + int(i % 4) * pw, y = oy + int(i / 4) * ph;
        const int id = unlocked(slot) ? char_id_at(slot) : -1;
        const Pic& face =
            id >= 0 && id < int(faces_.size()) ? faces_[size_t(id)] : faces_[kQuestionFace];
        blit_pic(px, fw, fh, face, x, y);
        if (int(i) == cursor_)
            rect(px, fw, fh, x - 2, y - 2, x + face.w + 1, y + face.h + 1, rgba(255, 255, 255));
    }
    // The big portrait and name plate of the cursor's character.
    const int slot = slot_at(cursor_);
    const int id = unlocked(slot) ? char_id_at(slot) : -1;
    if (id >= 0 && id < int(portraits_.size()))
        blit_pic(px, fw, fh, portraits_[size_t(id)], 60, 60);
    if (id >= 0 && id < int(plates_.size()))
        blit_pic(px, fw, fh, plates_[size_t(id)], 60 + (248 - plates_[size_t(id)].w) / 2, 380);
    text_.draw({px, fw, fh}, 368, 24, 1, 4, 128, "SELECT YOUR FIGHTER");
    if (slot == kRandomSlot)
        text_.draw({px, fw, fh}, 60, 412, 2, 10, 128, "RANDOM");
}

void SelectScreen::on_pad(Engine&, uint32_t pressed) {
    if (!ready_ || out_->decided)
        return;
    if (pressed & kPadUp)
        move(0);
    if (pressed & kPadDown)
        move(1);
    if (pressed & kPadLeft)
        move(2);
    if (pressed & kPadRight)
        move(3);
    if (pressed & (kPadCircle | kPadStart))
        decide();
    if (pressed & kPadSelect)
        quit_requested = true;
}

} // namespace t4r
