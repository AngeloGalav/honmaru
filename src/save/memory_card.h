#pragma once

// The memory card in slot 1, kept as folders and files on the PC (docs/specs/saves.md §7.3): what the
// console's card library answers to the game's calls. Each save is a folder, as on the card.

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include "base/bytes.h"

namespace t4r {

class MemoryCard {
public:
    // `clock` fixes the time given to the game and to the files (tests); without it, the PC's.
    explicit MemoryCard(std::filesystem::path root, std::optional<s64> clock = {}) : root_(std::move(root)), clock_(clock) {}

    // The library's routine at `addr`, or the console's local clock; nothing when it is another routine.
    std::optional<u32> call(std::span<u8> ram, u32 addr, const u32* a);

private:
    struct File {
        bool open = false, write = false;
        std::filesystem::path path;
        Bytes bytes;
        size_t at = 0;
    };
    s32 open(const std::string& name, u32 mode);
    s32 close(u32 fd);
    s32 read(std::span<u8> ram, u32 fd, u32 to, u32 bytes);
    s32 write(std::span<u8> ram, u32 fd, u32 from, u32 bytes);
    s32 remove(const std::string& name);
    s32 list(std::span<u8> ram, const std::string& name, s32 most, u32 to);
    std::vector<std::string> parts(const std::string& name) const;
    std::filesystem::path path_of(const std::vector<std::string>& parts) const;
    u32 free_kilobytes() const;

    std::filesystem::path root_;
    std::optional<s64> clock_;
    std::vector<std::string> folder_; // the current one
    File files_[4];
    u32 pending_ = 0;
    s32 result_ = 0;
    bool known_ = false; // the first question finds a new card
};

} // namespace t4r
