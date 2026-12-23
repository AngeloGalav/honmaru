#pragma once

// The core's disc image and saves on the C++ library's files, for any port that has them, and for the tools.

#include <cstdio>
#include <filesystem>
#include <mutex>

#include "disc/disc.h"
#include "platform/platform.h"

namespace t4r {

class FileSource final : public ByteSource {
public:
    static std::shared_ptr<FileSource> open(const std::string& path, std::string& err);
    ~FileSource() override;
    u64 size() const override { return size_; }
    bool read_at(u64 at, void* to, size_t n) override; // from any thread

private:
    std::FILE* f_ = nullptr;
    u64 size_ = 0;
    std::mutex lock_;
};

bool open_disc(Disc& disc, const std::string& path, std::string& err);

// A folder on the disk.
class FolderSaves final : public SaveStore {
public:
    explicit FolderSaves(std::filesystem::path root) : root_(std::move(root)) {}
    const std::filesystem::path& root() const { return root_; }
    bool prepare() override;
    std::optional<Entry> find(const std::string& path) override;
    std::vector<Entry> list(const std::string& folder) override;
    bool read(const std::string& path, Bytes& to) override;
    bool write(const std::string& path, ByteSpan bytes) override;
    bool make_folder(const std::string& path) override;
    bool remove(const std::string& path) override;

private:
    std::filesystem::path root_;
};

} // namespace t4r
