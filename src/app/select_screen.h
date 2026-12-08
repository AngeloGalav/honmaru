#pragma once

// Character select (mode 6 sub 2, menus.md §8): the 20-cell grid from the table at 0x30F078
// (4 columns x 5 rows, neighbour bytes wrap), the select table at 0x2BA620 (slot -> costume files,
// name file), the per-file table at 0x30E100 (file -> char id, the asset index), faces/portraits/
// plates from records 111/117/110. P1 moves the cursor and decides; the result is the select slot
// and character file. The pixel layout is ours (the 2DL block is not decoded); the grid, slots and
// assets are the game's.

#include <string>
#include <vector>

#include "app/screen.h"
#include "scene/text.h"

namespace t4r {

class Vfs;

class SelectScreen : public Screen {
public:
    struct Pic {
        int w = 0, h = 0;
        Bytes rgba;
    };

    struct Out {
        bool decided = false;
        int slot = -1; // select slot (21 = RANDOM resolved)
        int file = -1; // character file (modes.md §4.2)
    };

    void draw(Engine&, Framebuffer&) override;
    void on_pad(Engine&, uint32_t pressed) override;
    bool init(Engine&, Out&, std::string& err);

    // Ladder building needs these (menus.md §4.1/§4.2).
    bool unlocked(int slot) const;
    int file_at(int slot, int costume = 0) const;
    int story_index(int file) const { return file_story_[size_t(file)]; } // per-file table +0x14
    int char_id_of(int file) const { return file_charid_[size_t(file)]; }
    void set_cursor(int cell) { cursor_ = cell; }
    void reset() { out_->decided = false; out_->slot = out_->file = -1; quit_requested = false; }

private:
    struct Cell {
        int slot, up, down, left, right;
    };

    int cell_of(int slot) const;
    int slot_at(int cell) const { return cells_[size_t(cell)].slot; }
    int char_id_at(int slot) const { return slot_charid_[size_t(slot)]; }
    void move(int dir); // 0 up, 1 down, 2 left, 3 right
    void decide();

    Out* out_ = nullptr;
    TextPrinter text_;
    std::vector<u32> bg_;    // record 118 block 0, 640x448 RGBA8
    std::vector<Cell> cells_;
    std::vector<int> slot_files_[21]; // select slot -> costume files
    int slot_charid_[21] = {};        // select slot -> char id (the asset index)
    bool file_always_[0x70] = {};     // file -> unlock fn is "always" (modes.md §4.2)
    u32 file_fn_[0x70] = {};          // file -> unlock fn (per-file table +0x18)
    int file_charid_[0x70] = {};      // file -> char id (+0x00, the unlock byte index)
    int file_costume_[0x70] = {};     // file -> costume (+0x02, the unlock bit)
    const uint8_t* progress_ = nullptr; // the engine's options/progress block (saves.md §5.2)
    int file_story_[0x70] = {};       // file -> story ladder index (per-file table +0x14)
    // Per-block RGBA8 pictures: faces (rec 111), portraits (rec 117), name plates (rec 110).
    std::vector<Pic> faces_, portraits_, plates_;
    int cursor_ = 9; // the capture's P1 cell: KAZUYA (menus.md §8)
    bool ready_ = false;
};

} // namespace t4r
