#include "game/disc_loads.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <exception>
#include <stdexcept>

#include "audio/spu2.h"
#include "game/sound.h"

namespace t4r {

void DiscLoads::start(std::span<u8> ram, const Disc& disc, GameSound* sound, u32 sector, u32 to, u32 bytes, u32 mode) {
    if (mode == 6 ? !sound || to >= audio::Spu2::kRamSize || bytes > audio::Spu2::kRamSize - to : mode != 0)
        return;
    if (mode == 0 && (to >= ram.size() || bytes > ram.size() - to)) {
        std::fprintf(stderr, "front: read of %u bytes to 0x%X is out of RAM\n", bytes, to);
        return;
    }
    const u64 at = (u64(disc.data_bin().lba) + sector) * Disc::kSector;
    if (!reader_ && mode == 0) {
        reads_++;
        return disc.iso().read_at(at, ram.data() + to, bytes);
    }
    if (on_) { // the game waits for one before the next
        reader_->wait();
        deliver(ram, sound);
    }
    sector_ = sector, to_ = to, mode_ = mode, on_ = wanted_ = true, failed_.clear();
    data_.resize(bytes);
    const auto read = [this, &disc, at] {
        constexpr size_t kPiece = 128 << 10; // the music's reads come between
        try {
            for (size_t k = 0; k < data_.size(); k += kPiece)
                disc.iso().read_at(at + k, data_.data() + k, std::min(kPiece, data_.size() - k));
        } catch (const std::exception& e) {
            failed_ = e.what();
        }
    };
    if (reader_)
        return reader_->start(read);
    read();
    deliver(ram, sound);
}

bool DiscLoads::over(std::span<u8> ram, GameSound* sound) {
    if (!on_)
        return true;
    if (!reader_->done())
        return false;
    deliver(ram, sound);
    return true;
}

void DiscLoads::take_back(u32 sector, u32 mode) {
    if (on_ && sector == sector_ && mode == mode_)
        wanted_ = false;
}

void DiscLoads::forget() {
    if (on_ && reader_)
        reader_->wait();
    on_ = false;
}

void DiscLoads::deliver(std::span<u8> ram, GameSound* sound) {
    on_ = false;
    if (!failed_.empty())
        throw std::runtime_error(failed_);
    if (!wanted_)
        return;
    if (mode_ == 0)
        reads_++, std::memcpy(ram.data() + to_, data_.data(), data_.size());
    else if (sound)
        sound->load_bank(to_, data_);
}

} // namespace t4r
