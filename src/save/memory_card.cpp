#include "save/memory_card.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <system_error>

#include "fight/card.h"

namespace t4r {

namespace fs = std::filesystem;

namespace {

constexpr s32 kNoEntry = -4, kDenied = -5, kNotEmpty = -6, kNoCard = -10;
constexpr u32 kCardKilobytes = 8000;

// A replay's name can hold characters a PC's file name can't: %XX for those.
std::string escaped(const std::string& name) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string to;
    for (const char ch : name) {
        const u8 c = u8(ch);
        if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || (c == '.' && !to.empty()))
            to += ch;
        else
            to += '%', to += kHex[c >> 4], to += kHex[c & 15];
    }
    return to;
}

std::string unescaped(const std::string& name) {
    const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    std::string to;
    for (size_t i = 0; i < name.size(); i++) {
        if (name[i] == '%' && i + 2 < name.size() && digit(name[i + 1]) >= 0 && digit(name[i + 2]) >= 0)
            to += char(digit(name[i + 1]) * 16 + digit(name[i + 2])), i += 2;
        else
            to += name[i];
    }
    return to;
}

std::string text(std::span<const u8> ram, u32 at) {
    std::string s;
    while (at < ram.size() && ram[at] != 0 && s.size() < 1024)
        s += char(ram[at++]);
    return s;
}

std::tm local(s64 when) {
    const std::time_t t = std::time_t(when);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

s64 seconds(fs::file_time_type t) {
    using namespace std::chrono;
    return s64(duration_cast<std::chrono::seconds>(file_clock::to_sys(t).time_since_epoch()).count());
}

} // namespace

std::vector<std::string> MemoryCard::parts(const std::string& name) const {
    std::vector<std::string> to = !name.empty() && name[0] == '/' ? std::vector<std::string>{} : folder_;
    for (size_t i = 0; i < name.size();) {
        const size_t end = std::min(name.find('/', i), name.size());
        const std::string part = name.substr(i, end - i);
        i = end + 1;
        if (part.empty() || part == ".")
            continue;
        if (part == "..") {
            if (!to.empty())
                to.pop_back();
        } else {
            to.push_back(part);
        }
    }
    return to;
}

fs::path MemoryCard::path_of(const std::vector<std::string>& parts) const {
    fs::path to = root_;
    for (const std::string& part : parts)
        to /= escaped(part);
    return to;
}

u32 MemoryCard::free_kilobytes() const {
    u32 used = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(root_, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        used += 1 + (it->is_regular_file(e) ? u32((it->file_size(e) + 1023) / 1024) : 1);
    }
    return used < kCardKilobytes ? kCardKilobytes - used : 0;
}

s32 MemoryCard::open(const std::string& name, u32 mode) {
    const fs::path path = path_of(parts(name));
    std::error_code ec;
    for (u32 fd = 0; fd < std::size(files_); fd++) {
        if (files_[fd].open)
            continue;
        File f{.open = true, .write = (mode & 2) != 0, .path = path};
        const bool there = fs::is_regular_file(path, ec);
        if (!there && (mode & 0x200) == 0)
            return kNoEntry;
        if (!fs::is_directory(path.parent_path(), ec))
            return kNoEntry;
        if (there) {
            std::ifstream in(path, std::ios::binary);
            f.bytes.assign(std::istreambuf_iterator<char>(in), {});
            if (!in)
                return kDenied;
        }
        files_[fd] = std::move(f);
        return s32(fd);
    }
    return kDenied;
}

s32 MemoryCard::close(u32 fd) {
    if (fd >= std::size(files_) || !files_[fd].open)
        return kNoEntry;
    const File f = std::move(files_[fd]);
    files_[fd] = {};
    if (!f.write)
        return 0;
    // To a file beside it first: a write cut short leaves the old save whole.
    fs::path part = f.path;
    part += ".part";
    {
        std::ofstream to(part, std::ios::binary | std::ios::trunc);
        to.write(reinterpret_cast<const char*>(f.bytes.data()), std::streamsize(f.bytes.size()));
        to.close();
        if (!to)
            return kDenied;
    }
    std::error_code ec;
    fs::rename(part, f.path, ec);
    return ec ? kDenied : 0;
}

s32 MemoryCard::read(std::span<u8> ram, u32 fd, u32 to, u32 bytes) {
    if (fd >= std::size(files_) || !files_[fd].open)
        return kNoEntry;
    File& f = files_[fd];
    const size_t n = std::min<size_t>(bytes, f.bytes.size() - std::min(f.at, f.bytes.size()));
    if (u64(to) + n > ram.size())
        return kDenied;
    std::copy_n(f.bytes.begin() + s64(f.at), n, ram.begin() + to);
    f.at += n;
    return s32(n);
}

s32 MemoryCard::write(std::span<u8> ram, u32 fd, u32 from, u32 bytes) {
    if (fd >= std::size(files_) || !files_[fd].open || !files_[fd].write)
        return kNoEntry;
    if (u64(from) + bytes > ram.size())
        return kDenied;
    File& f = files_[fd];
    f.bytes.resize(std::max(f.bytes.size(), f.at + bytes));
    std::copy_n(ram.begin() + from, bytes, f.bytes.begin() + s64(f.at));
    f.at += bytes;
    return s32(bytes);
}

s32 MemoryCard::remove(const std::string& name) {
    const auto of = parts(name);
    if (of.empty())
        return kDenied;
    const fs::path path = path_of(of);
    std::error_code ec;
    if (!fs::exists(path, ec))
        return kNoEntry;
    if (fs::is_directory(path, ec) && !fs::is_empty(path, ec))
        return kNotEmpty;
    return fs::remove(path, ec) ? 0 : kDenied;
}

s32 MemoryCard::list(std::span<u8> ram, const std::string& name, s32 most, u32 to) {
    auto of = parts(name);
    if (of.empty())
        return kNoEntry;
    std::string want = of.back();
    of.pop_back();
    const bool any = want.ends_with('*');
    if (any)
        want.pop_back();
    const auto fits = [&](const std::string& n) { return any ? n.starts_with(want) : n == want; };
    const fs::path folder = path_of(of);
    std::error_code ec;
    if (!fs::is_directory(folder, ec))
        return of.empty() ? 0 : kNoEntry;
    struct Row {
        std::string name;
        fs::path path;
        bool folder;
    };
    std::vector<Row> rows;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e;
        const std::string n = unescaped(it->path().filename().string());
        const bool sub = it->is_directory(e);
        if (fits(n) && n.size() < 32 && (sub || (it->is_regular_file(e) && !n.ends_with(".part"))))
            rows.push_back({n, it->path(), sub});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.name < b.name; });
    if (!of.empty())
        for (const char* dots : {"..", "."})
            if (fits(dots))
                rows.insert(rows.begin(), {dots, folder, true});
    const s32 n = std::min(s32(rows.size()), most);
    for (s32 i = 0; i < n; i++) {
        const u32 at = to + 0x40 * u32(i);
        if (at + 0x40 > ram.size())
            return kDenied;
        std::fill_n(ram.begin() + at, 0x40, u8(0));
        const Row& row = rows[size_t(i)];
        std::error_code e;
        const std::tm tm = local(clock_ ? *clock_ : seconds(fs::last_write_time(row.path, e)));
        for (u32 k : {0u, 8u}) { // made, changed
            const int values[5] = {tm.tm_sec, tm.tm_min, tm.tm_hour, tm.tm_mday, tm.tm_mon + 1};
            for (u32 b = 0; b < 5; b++)
                ram[at + k + 1 + b] = u8(values[b]);
            wr16(ram, at + k + 6, u16(tm.tm_year + 1900));
        }
        wr32(ram, at + 0x10, row.folder ? 0 : u32(fs::file_size(row.path, e)));
        wr16(ram, at + 0x14, row.folder ? 0x8427 : 0x8497);
        std::copy(row.name.begin(), row.name.end(), ram.begin() + at + 0x20);
    }
    return n;
}

std::optional<u32> MemoryCard::call(std::span<u8> ram, u32 addr, const u32* a) {
    using namespace fight;
    if (addr == kMcInit)
        return 0;
    if (addr == kLocalClock) { // eight bytes: a status, then the time in BCD
        const std::tm tm = local(clock_ ? *clock_ : s64(std::time(nullptr)));
        const int values[8] = {0, tm.tm_sec, tm.tm_min, tm.tm_hour, 0, tm.tm_mday, tm.tm_mon + 1, tm.tm_year % 100};
        for (u32 k = 0; k < 8; k++)
            ram[a[0] + k] = u8(values[k] / 10 * 16 + values[k] % 10);
        return 0;
    }
    if (addr == kMcSync) { // the work is done at once: the next question finds it over
        if (pending_ == 0)
            return ~0u;
        if (a[1] != 0)
            wr32(ram, a[1], pending_);
        if (a[2] != 0)
            wr32(ram, a[2], u32(result_));
        pending_ = 0;
        return 1;
    }
    static constexpr struct {
        u32 addr, function;
        bool by_file;
    } kCalls[] = {{kMcGetInfo, 1, false}, {kMcOpen, 2, false}, {kMcClose, 3, true}, {kMcRead, 5, true}, {kMcWrite, 6, true}, {kMcMkdir, 0xB, false},
                  {kMcChdir, 0xC, false}, {kMcGetDir, 0xD, false}, {kMcDelete, 0xF, false}, {kMcFormat, 0x10, false}, {kMcUnformat, 0x11, false}};
    const auto* which = std::find_if(std::begin(kCalls), std::end(kCalls), [&](const auto& c) { return c.addr == addr; });
    if (which == std::end(kCalls))
        return {};
    if (pending_ != 0) // still at the last one
        return u32(-1);
    pending_ = which->function;
    result_ = kNoCard;
    if (!which->by_file && a[0] != 0) { // the second port is empty
        if (addr == kMcGetInfo && a[2] != 0)
            wr32(ram, a[2], 0);
        return 0;
    }
    std::error_code ec;
    switch (which->function) {
    case 1:
        fs::create_directories(root_, ec);
        if (!fs::is_directory(root_, ec)) {
            if (a[2] != 0)
                wr32(ram, a[2], 0);
            break;
        }
        for (const auto& [to, v] : {std::pair<u32, u32>{a[2], 2}, {a[3], free_kilobytes()}, {a[4], 1}})
            if (to != 0)
                wr32(ram, to, v);
        result_ = known_ ? 0 : -1;
        known_ = true;
        break;
    case 2: result_ = open(text(ram, a[2]), a[3]); break;
    case 3: result_ = close(a[0]); break;
    case 5: result_ = read(ram, a[0], a[1], a[2]); break;
    case 6: result_ = write(ram, a[0], a[1], a[2]); break;
    case 0xB: {
        const fs::path path = path_of(parts(text(ram, a[2])));
        result_ = fs::create_directory(path, ec) ? 0 : ec ? kDenied : kNoEntry;
        break;
    }
    case 0xC: {
        const auto to = parts(text(ram, a[2]));
        const bool there = fs::is_directory(path_of(to), ec);
        if (there)
            folder_ = to;
        result_ = there ? 0 : kNoEntry;
        break;
    }
    case 0xD: result_ = list(ram, text(ram, a[2]), s32(a[4]), a[5]); break;
    case 0xF: result_ = remove(text(ram, a[2])); break;
    default: result_ = kDenied; break; // a folder needs no format, and it isn't erased from here
    }
    return 0;
}

} // namespace t4r
