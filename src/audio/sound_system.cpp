#include "audio/sound_system.h"

#include <chrono>
#include <cstdlib>
#include <ctime>

namespace t4r {

using Lock = std::unique_lock<std::mutex>;

bool SoundSystem::open(const std::string& iso, const Disc& disc, bool live, std::string& err) {
    if (!iso_.open(iso, err) || !driver_.load(disc.boot_elf(), err))
        return false;
    data_bin_ = disc.data_bin().lba;
    ok_ = true;
    debug_ = std::getenv("T4R_SOUND_DEBUG") != nullptr; // each field's command bytes
    live_ = live && out_.open_source(feed, this, err);
    if (live_)
        reader_ = std::thread([this] {
            while (!quit_) {
                while (serve_disc()) {
                }
                Lock l(lock_);
                wake_.wait_for(l, std::chrono::milliseconds(4));
            }
        });
    if (const char* to = std::getenv("T4R_SOUND_WAV"); to && !live_ && (wav_ = std::fopen(to, "wb")))
        std::fwrite(Bytes(44).data(), 1, 44, wav_);
    return !live || live_;
}

void SoundSystem::close() {
    out_.close(); // no more calls to `feed`
    if (reader_.joinable()) {
        {
            Lock l(lock_);
            quit_ = true;
        }
        wake_.notify_all();
        reader_.join();
    }
    if (wav_) {
        Bytes h(44);
        const u32 bytes = 4 * wav_frames_;
        std::memcpy(h.data(), "RIFF", 4), std::memcpy(h.data() + 8, "WAVEfmt ", 8), std::memcpy(h.data() + 36, "data", 4);
        wr32(h, 4, 36 + bytes), wr32(h, 16, 16), wr16(h, 20, 1), wr16(h, 22, 2), wr32(h, 24, 48000), wr32(h, 28, 192000), wr16(h, 32, 4), wr16(h, 34, 16);
        wr32(h, 40, bytes);
        std::fseek(wav_, 0, SEEK_SET);
        std::fwrite(h.data(), 1, 44, wav_);
        std::fclose(wav_);
        wav_ = nullptr;
    }
    ok_ = false;
}

void SoundSystem::feed(void* self, s16* pcm, size_t frames) {
    auto& s = *static_cast<SoundSystem*>(self);
    Lock l(s.lock_);
    s.driver_.render(pcm, frames);
}

bool SoundSystem::serve_disc() {
    std::optional<audio::SoundDriver::Read> r;
    {
        Lock l(lock_);
        r = driver_.take_read(false);
    }
    if (!r)
        return false;
    Bytes data(r->size);
    try {
        iso_.read_at(u64(data_bin_ + r->sector) * Iso9660::kSector, data.data(), data.size());
    } catch (const std::exception& e) { // silence in its place
        std::fprintf(stderr, "sound: sector %u: %s\n", r->sector, e.what());
        data.clear();
    }
    Lock l(lock_);
    driver_.read_done(*r, data);
    return true;
}

void SoundSystem::serve_memory(std::span<const u8> ram) {
    if (!ok_)
        return;
    Lock l(lock_);
    while (const auto r = driver_.take_read(true)) {
        const u32 at = rd32(ram, 0x1CCAC98 + 4 * u32(r->memory)) + (r->sector << 11);
        const bool in = at < ram.size() && r->size <= ram.size() - at;
        driver_.read_done(*r, in ? ByteSpan(ram).subspan(at, r->size) : ByteSpan{});
    }
}

void SoundSystem::call(u32 function, ByteSpan in, std::span<u8> reply) {
    if (!ok_)
        return;
    Lock l(lock_);
    switch (function) {
    case 0x100:
        if (debug_ && in[0] != 0xF0) {
            std::fprintf(stderr, "sound f%u:", field_);
            for (size_t k = 0; k < in.size(); k++)
                std::fprintf(stderr, " %02X", in[k]);
            std::fprintf(stderr, "\n");
        }
        driver_.commands(in, reply);
        if (live_ && reply.size() >= 0x18) { // the console's clock: binary-coded decimal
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

void SoundSystem::load_bank(u32 at, ByteSpan data) {
    if (!ok_ || at >= audio::Spu2::kRamSize)
        return;
    Lock l(lock_);
    std::copy_n(data.begin(), std::min<size_t>(data.size(), audio::Spu2::kRamSize - at), driver_.chip().ram().begin() + at);
}

void SoundSystem::ensure_started(std::span<const u8> ram) {
    if (!ok_ || started_)
        return;
    Lock l(lock_);
    driver_.start();
    started_ = true;
    for (u32 k = 0; k < 3; k++)
        driver_.music_file(k, rd32(ram, 0x3144F0 - 0x10 * k));
}

void SoundSystem::film() {
    if (!ok_)
        return;
    Lock l(lock_);
    driver_.silence_music();
}

void SoundSystem::frame() {
    if (!ok_ || live_)
        return;
    while (serve_disc()) {
    }
    s16 pcm[2 * 801];
    const size_t n = field_++ % 5 < 4 ? 801 : 800; // 59.94 fields a second
    {
        Lock l(lock_);
        driver_.render(pcm, n);
    }
    if (wav_)
        wav_frames_ += u32(std::fwrite(pcm, 4, n, wav_));
}

} // namespace t4r
