#pragma once

// A reader for PS2 memory-card images (saves.md §1): Sony's FAT-like format, 512-byte pages with
// or without 16 ECC bytes, superblock in pages 0-1, cluster chains through an indirect FAT. This
// is the C++ port of t4flow.py card_files; it only reads (the engine exports raw system files).

#include <cstdint>
#include <string>
#include <vector>

namespace t4r {

// True if the buffer starts with the card superblock magic.
bool card_is_card(const std::vector<uint8_t>& img);
// Extract one file by its path in the card ("DIR/FILE"); true on success.
bool card_read_file(const std::vector<uint8_t>& img, const std::string& want,
                    std::vector<uint8_t>& out, std::string& err);

} // namespace t4r
