#include "save/sysdata.h"

#include <cstring>

namespace t4r {

bool sys_decode(const uint8_t* file, size_t size, std::vector<uint8_t>& plain, std::string& err) {
    if (size != kSysSize) {
        err = "system file is " + std::to_string(size) + " bytes, expected 0xC400";
        return false;
    }
    plain.resize(kSysSize);
    plain[0] = file[0];
    for (int i = 1; i < kSysSize; i++)
        plain[size_t(i)] = uint8_t(file[i] - 5 * file[size_t(i - 1)] - 1);
    unsigned sum = 0;
    for (int i = 0; i < kSysSize; i++)
        sum += plain[size_t(i)];
    if (sum & 0xFF) {
        err = "checksum byte sum is not 0 mod 256";
        return false;
    }
    uint32_t sz = 0;
    std::memcpy(&sz, &plain[1], 4); // the size field is unaligned
    if (sz != uint32_t(kSysSize)) {
        err = "size field is not 0xC400";
        return false;
    }
    return true;
}

void sys_encode(const uint8_t* plain, uint8_t* file) {
    unsigned sum = 0;
    for (int i = 1; i < kSysSize; i++)
        sum += plain[i];
    file[0] = uint8_t(0 - (sum & 0xFF));
    for (int i = 1; i < kSysSize; i++)
        file[i] = uint8_t(plain[size_t(i)] + 5 * file[size_t(i - 1)] + 1);
}

} // namespace t4r
