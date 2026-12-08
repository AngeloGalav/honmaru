#pragma once

// The system data file (saves.md §5): the 0xC400-byte block the game keeps on the memory card.
// Byte 0 is a checksum (all bytes sum to 0 mod 256); bytes 1.. are a running scramble
// c[i] = p[i] + 5*c[i-1] + 1 (fn 0x0022D108 save, fn 0x0022D5C0 load). The options/progress
// block (0x88 bytes, the game's 0x36C2B8) lives at +0x05.

#include <cstdint>
#include <string>
#include <vector>

namespace t4r {

constexpr int kSysSize = 0xC400;
constexpr int kProgressOff = 0x05; // options/progress block inside the plain buffer
constexpr int kProgressSize = 0x88;

// Unscramble a card file into the plain buffer; false if the checksum or size field is wrong.
bool sys_decode(const uint8_t* file, size_t size, std::vector<uint8_t>& plain, std::string& err);
// Fill a card file from the plain buffer: set the checksum byte and scramble.
void sys_encode(const uint8_t* plain, uint8_t* file);

} // namespace t4r
