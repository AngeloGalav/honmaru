#include "common/files.h"

#include <chrono>
#include <fstream>
#include <sys/types.h> // off_t
#include <system_error>

namespace t4r {

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
int seek(std::FILE* f, u64 at, int from) { return _fseeki64(f, s64(at), from); }
u64 tell(std::FILE* f) { return u64(_ftelli64(f)); }
#else
int seek(std::FILE* f, u64 at, int from) { return fseeko(f, off_t(at), from); }
u64 tell(std::FILE* f) { return u64(ftello(f)); }
#endif

s64 seconds(fs::file_time_type t) {
    using namespace std::chrono;
    return s64(duration_cast<std::chrono::seconds>(file_clock::to_sys(t).time_since_epoch()).count());
}

constexpr const char* kPart = ".part"; // a file being written

} // namespace

std::shared_ptr<FileSource> FileSource::open(const std::string& path, std::string& err) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) {
        err = "cannot open " + path;
        return nullptr;
    }
    auto s = std::make_shared<FileSource>();
    s->f_ = f;
    seek(f, 0, SEEK_END);
    s->size_ = tell(f);
    return s;
}

FileSource::~FileSource() {
    if (f_)
        std::fclose(f_);
}

bool FileSource::read_at(u64 at, void* to, size_t n) {
    const std::lock_guard l(lock_);
    return seek(f_, at, SEEK_SET) == 0 && std::fread(to, 1, n, f_) == n;
}

bool open_disc(Disc& disc, const std::string& path, std::string& err) {
    auto image = FileSource::open(path, err);
    return image && disc.open(std::move(image), err);
}

bool FolderSaves::prepare() {
    std::error_code ec;
    fs::create_directories(root_, ec);
    return fs::is_directory(root_, ec);
}

std::optional<SaveStore::Entry> FolderSaves::find(const std::string& path) {
    const fs::path at = path.empty() ? root_ : root_ / path;
    std::error_code ec;
    if (!fs::exists(at, ec))
        return {};
    Entry e{.name = at.filename().string(), .folder = fs::is_directory(at, ec)};
    e.size = e.folder ? 0 : fs::file_size(at, ec);
    const auto changed = fs::last_write_time(at, ec);
    e.changed = ec ? 0 : seconds(changed);
    return e;
}

std::vector<SaveStore::Entry> FolderSaves::list(const std::string& folder) {
    std::vector<Entry> all;
    std::error_code ec;
    for (fs::directory_iterator it(folder.empty() ? root_ : root_ / folder, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = it->path().filename().string();
        std::error_code e;
        if (name.ends_with(kPart) || !(it->is_directory(e) || it->is_regular_file(e)))
            continue;
        if (auto entry = find(folder.empty() ? name : folder + "/" + name))
            all.push_back(std::move(*entry));
    }
    return all;
}

bool FolderSaves::read(const std::string& path, Bytes& to) {
    std::ifstream in(root_ / path, std::ios::binary);
    to.assign(std::istreambuf_iterator<char>(in), {});
    return bool(in);
}

bool FolderSaves::write(const std::string& path, ByteSpan bytes) {
    // To a file beside it first: a write cut short leaves the old save whole.
    const fs::path at = root_ / path;
    fs::path part = at;
    part += kPart;
    {
        std::ofstream to(part, std::ios::binary | std::ios::trunc);
        to.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        to.close();
        if (!to)
            return false;
    }
    std::error_code ec;
    fs::rename(part, at, ec);
    return !ec;
}

bool FolderSaves::make_folder(const std::string& path) {
    std::error_code ec;
    return fs::create_directory(root_ / path, ec);
}

bool FolderSaves::remove(const std::string& path) {
    std::error_code ec;
    return fs::remove(root_ / path, ec);
}

} // namespace t4r
