#include "game/sound.h"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <optional>

namespace t4r {

using Lock = std::lock_guard<std::mutex>;

bool GameSound::load(const Disc& disc, std::string& err) {
    if (!driver_.load(disc.boot_elf(), err))
        return false;
    disc_ = &disc;
    return true;
}

void GameSound::render(s16* pcm, size_t frames) {
    Lock l(lock_);
    driver_.render(pcm, frames);
}

bool GameSound::serve_disc() {
    if (!ok())
        return false;
    std::optional<audio::SoundDriver::Read> r;
    {
        Lock l(lock_);
        r = driver_.take_read(false);
    }
    if (!r)
        return false;
    Bytes data(r->size);
    try {
        disc_->iso().read_at(u64(disc_->data_bin().lba + r->sector) * Disc::kSector, data.data(), data.size());
    } catch (const std::exception& e) { // silence in its place
        std::fprintf(stderr, "sound: sector %u: %s\n", r->sector, e.what());
        data.clear();
    }
    Lock l(lock_);
    driver_.read_done(*r, data);
    return true;
}

void GameSound::serve_memory(std::span<const u8> ram) {
    if (!ok())
        return;
    Lock l(lock_);
    while (const auto r = driver_.take_read(true)) {
        const u32 at = rd32(ram, 0x1CCAC98 + 4 * u32(r->memory)) + (r->sector << 11);
        const bool in = at < ram.size() && r->size <= ram.size() - at;
        driver_.read_done(*r, in ? ByteSpan(ram).subspan(at, r->size) : ByteSpan{});
    }
}

void GameSound::call(u32 function, ByteSpan in, std::span<u8> reply) {
    if (!ok())
        return;
    Lock l(lock_);
    switch (function) {
    case 0x100:
        if (debug && in[0] != 0xF0) {
            std::fprintf(stderr, "sound f%u:", field_);
            for (size_t k = 0; k < in.size(); k++)
                std::fprintf(stderr, " %02X", in[k]);
            std::fprintf(stderr, "\n");
        }
        driver_.commands(in, reply);
        if (clock && reply.size() >= 0x18) { // the console's clock: binary-coded decimal
            const std::time_t now = std::time(nullptr);
            const std::tm t = *std::localtime(&now);
            const auto bcd = [](int v) { return u8(v / 10 << 4 | v % 10); };
            const u8 clock[8] = {0, bcd(t.tm_sec), bcd(t.tm_min), bcd(t.tm_hour), 0, bcd(t.tm_mday), bcd(t.tm_mon + 1), bcd(t.tm_year % 100)};
            std::copy_n(clock, 8, reply.begin() + 0x10);
        }
        break;
    case 0x2100: driver_.music_file(rd32(in, 0), rd32(in, 4)); break;
    case 0x8000:
        driver_.start();
        started_ = true;
        break;
    default: break;
    }
}

void GameSound::load_bank(u32 at, ByteSpan data) {
    if (!ok() || at >= audio::Spu2::kRamSize)
        return;
    Lock l(lock_);
    const size_t n = std::min<size_t>(data.size(), audio::Spu2::kRamSize - at);
    std::copy_n(data.begin(), n, driver_.chip().ram(at, u32(n)).begin());
}

void GameSound::ensure_started(std::span<const u8> ram) {
    if (!ok() || started_)
        return;
    Lock l(lock_);
    driver_.start();
    started_ = true;
    for (u32 k = 0; k < 3; k++)
        driver_.music_file(k, rd32(ram, 0x3144F0 - 0x10 * k));
}

bool GameSound::speaking(int n) {
    if (!ok())
        return false;
    Lock l(lock_);
    return driver_.speaking(n);
}

void GameSound::film() {
    if (!ok())
        return;
    Lock l(lock_);
    driver_.silence_music();
}

} // namespace t4r
