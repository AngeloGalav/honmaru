#include "save/rankings.h"

#include <algorithm>
#include <cstring>

#include "disc/elf.h"

namespace t4r {

namespace {
constexpr u32 kShortNames = 0x31A5C8; // 25 char * (text.md §2.1)
constexpr u32 kSelect = 0x002BA620;   // select table: slot -> costume files, name file
constexpr u32 kFiles = 0x0030E100;    // per-file table

// A NUL-terminated string from the ELF image (same rule as scene/text.h's elf_string).
std::string elf_str(const ElfImage& elf, u32 vaddr) {
    std::string out;
    ByteSpan s = elf.at(vaddr, 64);
    for (size_t i = 0; i < s.size() && rd8(s, i); i++)
        out += char(rd8(s, i));
    return out;
}

// One entry: {char name[4], u32 file, u32 value}.
void put_entry(uint8_t* e, const std::string& name, int file, uint32_t value) {
    std::memset(e, 0, 4);
    std::memcpy(e, name.data(), std::min<size_t>(3, name.size()));
    std::memcpy(e + 4, &file, 4);
    std::memcpy(e + 8, &value, 4);
}

int costume0_file(const ElfImage& elf, int slot) {
    ByteSpan sel = elf.at(kSelect + 12 * u32(slot), 12);
    if (sel.size() < 12)
        return 0;
    return int(rd32(elf.at(rd32(sel, 0), 4), 0));
}
} // namespace

std::string short_name(const ElfImage& elf, int slot) {
    ByteSpan sel = elf.at(kSelect + 12 * u32(slot), 12);
    if (sel.size() < 12)
        return {};
    u32 namefile = rd16(sel, 8);
    ByteSpan fe = elf.at(kFiles + 0x1C * namefile, 0x1C);
    if (fe.size() < 0x1C)
        return {};
    u32 nm = rd32(fe, 4);
    u32 sp = rd32(elf.at(kShortNames + 4 * nm, 4), 0);
    return elf_str(elf, sp);
}

void rankings_init_defaults(const ElfImage& elf, uint8_t* block) {
    std::memset(block, 0, kRankingsSize);
    // Tables 1-3: one column of entries per select slot c (19 columns).
    struct Table {
        int off, rows, cols;
        uint32_t dflt;
    } tables[] = {{0x0000, 20, 19, 356400}, {0x11D0, 20, 19, 7}, {0x23A0, 4, 19, 10800}};
    for (const Table& t : tables)
        for (int c = 0; c < t.cols; c++)
            for (int r = 0; r < t.rows; r++)
                put_entry(block + t.off + 0xC * (c * t.rows + r), short_name(elf, c),
                          costume0_file(elf, c), t.dflt);
    // Table 4: one column of 20, cycling the ten starting characters (saves.md §5.3).
    static const int kStart[10] = {0, 1, 3, 4, 6, 7, 8, 14, 16, 17}; // select slots
    for (int r = 0; r < 20; r++) {
        int c = kStart[r % 10];
        put_entry(block + 0x2730 + 0xC * r, short_name(elf, c), costume0_file(elf, c), 30000);
    }
}

int rankings_insert_survival(uint8_t* block, int cid, const char* name3, int file, int wins) {
    // fn 0x001EA330: first entry with value < wins shifts the tail down and the new record lands
    // there; a count that beats nothing is not recorded.
    uint8_t* col = block + 0x11D0 + 0xF0 * cid;
    for (int i = 0; i < 20; i++) {
        uint32_t v = 0;
        std::memcpy(&v, col + 0xC * i + 8, 4);
        if (v < uint32_t(wins)) {
            for (int j = 19; j > i; j--)
                std::memcpy(col + 0xC * j, col + 0xC * (j - 1), 12);
            std::memset(col + 0xC * i, 0, 12);
            std::memcpy(col + 0xC * i, name3, 3);
            std::memcpy(col + 0xC * i + 4, &file, 4);
            uint32_t w = uint32_t(wins);
            std::memcpy(col + 0xC * i + 8, &w, 4);
            return i;
        }
    }
    return -1;
}

} // namespace t4r
