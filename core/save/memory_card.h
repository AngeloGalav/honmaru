#pragma once

// The memory card in slot 1, kept as folders and files in the port's store (docs/specs/saves.md §7.3): what the
// console's card library answers to the game's calls. Each save is a folder, as on the card.

#include <optional>
#include <string>
#include <vector>

#include "base/bytes.h"
#include "platform/platform.h"

namespace t4r {

class MemoryCard {
public:
    // `clock` fixes the time given to the game and to the files (tests); without it, the machine's.
    explicit MemoryCard(SaveStore& store, std::optional<s64> clock = {}) : store_(store), clock_(clock) {}

    // The library's routine at `addr`, or the console's local clock; nothing when it is another routine.
    std::optional<u32> call(std::span<u8> ram, u32 addr, const u32* a);

private:
    struct File {
        bool open = false, write = false;
        std::string path;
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
    static std::string path_of(const std::vector<std::string>& parts);
    u32 free_kilobytes(const std::string& folder = {});

    SaveStore& store_;
    std::optional<s64> clock_;
    std::vector<std::string> folder_; // the current one
    File files_[4];
    u32 pending_ = 0;
    s32 result_ = 0;
    bool known_ = false; // the first question finds a new card
};

} // namespace t4r
