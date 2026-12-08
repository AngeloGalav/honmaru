#pragma once

// The rankings block (saves.md §5.3): 0x2820 bytes at the game's 0x36C5F8, four tables of
// 12-byte entries {char name[4], u32 file, u32 value} in select order c = 0..18. Defaults and
// insert orders from the spec; the survival insert (fn 0x001EA330) keeps a column sorted
// higher-first.

#include <cstdint>
#include <string>

namespace t4r {

class ElfImage;

constexpr int kRankingsSize = 0x2820;
constexpr int kRankingsFileOff = 0x008D; // inside the plain system buffer (saves.md §5.2)

// Fill the block with the per-character defaults (names from the short-name table at 0x31A5C8).
void rankings_init_defaults(const ElfImage& elf, uint8_t* block);
// The short (three-letter) name of select slot / char id c (they coincide for 0..18).
std::string short_name(const ElfImage& elf, int c);
// Insert a survival win count into table 2 (higher first, fn 0x001EA330); returns the slot or -1.
int rankings_insert_survival(uint8_t* block, int cid, const char* name3, int file, int wins);

} // namespace t4r
