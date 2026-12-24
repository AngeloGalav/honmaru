#include "game/save_words.h"

#include <algorithm>
#include <regex>
#include <string>
#include <string_view>

namespace t4r {

namespace {

constexpr u32 kSlots = 0x2C1148; // resource slots, 0x54 bytes each: +0x1C the state (3 is in), +0x30 the place, +0x3C the size
constexpr u32 kFirst = 0x40, kLast = 0x49; // the texts' files: a table, then texts ended by 5, each with room after it
constexpr u8 kEnd = 5, kRoom = 0xAB;

std::string reworded(std::string s) {
    static const std::pair<std::regex, const char*> kWords[] = {
        {std::regex(R"((\s+)Do not turn power off or\s+remove Memory\s+Card \(PS2\)\.)"), "$1Please wait."},
        {std::regex(R"(No Memory\s+Card \(PS2\) (found in MEMORY CARD slot 1|inserted)\.\s+(Please insert Memory\s+Card \(PS2\) in MEMORY CARD slot 1)?)"), "The save folder cannot be used.\n"},
        {std::regex(R"(\n\.)"), ""},
        {std::regex(R"((^|\n)Memory\s+Card \(PS2\) required to\s+)"), "$1It is needed to "},
        {std::regex(R"(\n\s*in order to save Tekken 4 Combo Data\.)"), ""},
        {std::regex(R"(Accessing MEMORY CARD slot 1)"), "Looking at the saves"},
        {std::regex(R"(Exit memory card \(PS2\) settings)"), "Leave the save data"},
        {std::regex(R"(^(This )?Memory\s+Card \(PS2\)(\s+(found\s+)?in MEMORY CARD slot 1)?)"), "The save folder"},
        {std::regex(R"(\b(on|onto) (the )?Memory\s+Card \(PS2\)(\s+(found\s+)?in MEMORY CARD slot 1)?)"), "in the save folder"},
        {std::regex(R"((the )?Memory\s+Card \(PS2\)(\s+(found\s+)?in MEMORY CARD slot 1)?)"), "the save folder"},
    };
    for (const auto& [what, by] : kWords)
        s = std::regex_replace(s, what, by);
    return s;
}

} // namespace

void reword_saves(std::span<u8> ram, SaveWords& seen, u32 reads) {
    static_assert(kLast - kFirst + 1 == SaveWords::kFiles);
    SaveWords now;
    now.reads = reads;
    for (u32 k = 0; k < SaveWords::kFiles; k++) {
        const u32 r = kSlots + 0x54 * (kFirst + k);
        now.files[k] = {rd32(ram, r + 0x1C), rd32(ram, r + 0x30), rd32(ram, r + 0x3C)};
    }
    if (now.reads == seen.reads && now.files == seen.files)
        return;
    seen = now;
    static constexpr std::string_view kNames[] = {"(PS2)", "MEMORY CARD slot 1"};
    for (u32 slot = kFirst; slot <= kLast; slot++) {
        const u32 r = kSlots + 0x54 * slot, at = rd32(ram, r + 0x30), size = rd32(ram, r + 0x3C);
        if (rd32(ram, r + 0x1C) != 3 || at == 0 || u64(at) + size > ram.size())
            continue;
        for (const std::string_view name : kNames)
            for (u32 from = at;;) {
                const std::string_view file(reinterpret_cast<const char*>(ram.data()) + from, at + size - from);
                const size_t found = file.find(name);
                if (found == file.npos)
                    break;
                u32 a = from + u32(found), b = a;
                while (a > at && ram[a - 1] != kEnd && ram[a - 1] != 0 && ram[a - 1] != kRoom) // one text, from its start to its end
                    a--;
                while (b < at + size && ram[b] != kEnd && ram[b] != 0)
                    b++;
                from = b;
                std::string s = reworded(std::string(ram.begin() + a, ram.begin() + b));
                if (s.size() >= b - a || b + 3 > at + size)
                    continue;
                s += "\x05\r\n";
                std::fill(ram.begin() + a, ram.begin() + b + (ram[b] == kEnd ? 3 : 1), kRoom);
                std::copy(s.begin(), s.end(), ram.begin() + a);
            }
    }
}

} // namespace t4r
