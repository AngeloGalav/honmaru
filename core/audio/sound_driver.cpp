#include "audio/sound_driver.h"

#include <algorithm>

#include "disc/elf.h"
#include "disc/lz.h"

namespace t4r::audio {

namespace {

// The I/O processor's modules in the program (§9.1): compressed, every byte inverted.
constexpr u32 kImageAt = 0x2E3B00, kImageInput = 0x1C680, kImageSize = 236096;
constexpr u32 kLibrary = 0x24900 + 0xB0, kDriver = 0x2AC40 + 0xA0; // each module's address 0 in that image
constexpr u32 kPresets = kLibrary + 0x4180, kPresetSizes = kLibrary + 0x4158, kTracks = kDriver + 0x9810;
constexpr int kFirstMusic = 0x2F, kBanks = 0x32;
// Core 1's voices and rings.
constexpr int kVoiceOf[4] = {20, 21, 22, 23}, kMusicVoice[2] = {16, 17};
constexpr u32 kVoiceRing = 0x1B8000, kMusicRing = 0x1BC000;

s32 per_128(s32 v) { return v / 128; } // towards 0, as the driver divides

} // namespace

bool SoundDriver::load(ByteSpan boot, std::string& err) {
    ElfImage elf;
    if (!elf.load(boot, err))
        return false;
    const ByteSpan packed = elf.at(kImageAt, kImageInput);
    try {
        if (packed.empty() || (namco_lz_decompress(packed, 0, image_, kImageSize + 0x1000), image_.size() != kImageSize))
            throw FormatError("the sound driver isn't in this program");
        for (u8& b : image_)
            b = u8(~b);
        if (!has_magic(ByteSpan(image_).subspan(0x2AC40), "\x7F" "ELF") || !has_magic(ByteSpan(image_).subspan(0x24900), "\x7F" "ELF"))
            throw FormatError("the sound driver isn't where it should be");
        for (u32 m = 0; m < 10; m++) {
            const u32 at = kPresets + 0x44 * m + 4;
            const auto v = [&](u32 k) { return s16(rd16(image_, at + 2 * k)); };
            Spu2::Reverb& r = presets_[m];
            r.apf1 = v(0), r.apf2 = v(1), r.iir = v(2), r.wall = v(7), r.apf_gain1 = v(8), r.apf_gain2 = v(9);
            for (u32 k = 0; k < 4; k++)
                r.comb[k] = v(3 + k);
            u16* const pairs[10] = {r.same, r.comb1, r.comb2, r.same_src, r.diff, r.comb3, r.comb4, r.diff_src, r.all1, r.all2};
            for (u32 k = 0; k < 20; k++)
                pairs[k / 2][k % 2] = u16(v(10 + k));
            r.in[0] = v(30), r.in[1] = v(31);
            r.size = 8 * rd32(image_, kPresetSizes + 4 * m);
        }
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return true;
}

void SoundDriver::start() {
    spu_ = Spu2();
    for (int n = 0; n <= kStreams; n++) {
        Stream& s = stream(n);
        s = Stream{};
        if (n == kStreams)
            s.channels = 2, s.half = 0x200, s.most = 0x20000, s.least = 0x10000;
        s.buffer.assign(n == kStreams ? 0x50000 : 0x8000, 0);
    }
    back_bank_ = back_track_ = -1;
    status_ = 0;
    stereo_ = all_changed_ = started_ = true;
    until_tick_ = kFrameTick;
    // Empty rings, then the six voices go for good; voice 20's position paces the rest.
    const auto open_ring = [&](int voice, u32 at, u32 half, u16 pitch) {
        const std::span<u8> ring = spu_.ram(at, 2 * half);
        std::fill(ring.begin(), ring.end(), u8(0));
        ring[1] = 6;
        ring[0x11] = 2;
        ring[2 * half - 0xF] = 3;
        spu_.pitch(1, voice, pitch);
        spu_.start_address(1, voice, at);
    };
    for (int n = 0; n < kStreams; n++)
        open_ring(kVoiceOf[n], kVoiceRing + 0x200 * n, 0x100, 0x759);
    for (int c = 0; c < 2; c++)
        open_ring(kMusicVoice[c], kMusicRing + 0x400 * c, 0x200, 0xEB2);
    half_ = 0;
    spu_.watch(kVoiceRing + 0x100);
    spu_.key_on(1, 0xF30000);
}

SoundDriver::Row SoundDriver::row(int bank, int track) const {
    if (bank < 1 || bank > kBanks || track < 0)
        return {0, 0, 0, -1, 0};
    const u32 at = kDriver + rd32(image_, kTracks + 8 * u32(bank)) + 16 * u32(track);
    const u32 where = rd32(image_, at);
    return {s32(where) >> 28, where & 0xFFFFFFF, rd32(image_, at + 4), s8(image_[at + 8]), s32(rd32(image_, at + 12))};
}

u32 SoundDriver::music_base(int bank) const { return bank >= kFirstMusic && bank < kFirstMusic + 3 ? files_[bank - kFirstMusic] : 0; }

void SoundDriver::music_file(u32 which, u32 sector) {
    if (which < 4)
        files_[which] = sector;
}

u32 SoundDriver::playing() const {
    u32 n = music_.playing;
    for (const Stream& s : voices_)
        n += s.playing;
    return n;
}

void SoundDriver::queue(Stream& s, const Play& p, s32 fade_in) {
    s.next = p;
    s.stop = true;
    if (fade_in >= 0)
        s.fade_in = fade_in;
}

void SoundDriver::silence_music() { queue(music_, Play{}, -1); }

void SoundDriver::fade(Stream& s, s32 to, s32 frames) {
    s.fade_from = std::max(s.fade, 0);
    s.fade_to = to;
    if (frames < 1)
        s.fade = to;
    s.fade_total = s.fade_left = frames < 1 ? -1 : 2 * frames;
    s.fade_in = -1;
}

// An interlude in the music (a last round, the end of a match) and the way back (§9.4).
void SoundDriver::transition(int bank, int track, int back) {
    const bool active = music_.phase != Phase::kIdle || music_.ready || music_.playing;
    if (!active) {
        back_bank_ = back_track_ = -1;
    } else if (bank == 0) {
        if (back_track_ >= 0) {
            fade(music_, 0, 1);
            queue(music_, {back_bank_, back_track_, music_.kind, false}, 5);
            back_bank_ = back_track_ = -1;
        }
    } else if (bank == kFirstMusic && back_track_ < 0) {
        back_track_ = back == 0xFF ? music_.next_track : back;
        back_bank_ = music_.bank;
        if (track != 0xFF) {
            fade(music_, 0, 1);
            queue(music_, {kFirstMusic, track, music_.kind, false}, 5);
        }
    }
}

void SoundDriver::commands(ByteSpan b, std::span<u8> reply) {
    static constexpr u8 kLength[32] = {1, 1, 1, 1, 2, 1, 4, 4, 4, 4, 4, 1, 1, 1, 5, 5, 1, 3, 5, 1, 6, 11, 4, 7, 4, 1, 6, 1, 1, 1, 1, 1};
    const auto s16_at = [&](size_t o) { return s32(s16(rd16(b, o))); };
    const auto u24_at = [&](size_t o) { return u32(b[o] | b[o + 1] << 8 | b[o + 2] << 16); };
    for (size_t at = 0; at < b.size() && b[at] != 0xF0;) {
        const u32 kind = b[at] & 0xF8, n = b[at] & 7;
        const size_t len = kLength[kind >> 3], p = at + 1;
        if (len > b.size() - at)
            break;
        // The driver keeps music for one channel; the voice streams are 8 and up.
        Stream& voice = voices_[n & 3];
        const auto play = [&](bool hold) { return Play{b[p], b[p + 1], b[p + 2], hold}; };
        const auto level = [&](int core, int v, u32 left, u32 right) {
            if (!stereo_)
                left = right = (left + right) * 0x5F / 200;
            spu_.volume(core, v, 0, u16(left));
            spu_.volume(core, v, 1, u16(right));
        };
        switch (kind) {
        case 0x10:
            stereo_ = n != 1;
            all_changed_ = true;
            break;
        case 0x20:
            if (n < 4) {
                category_[n] = b[p];
                all_changed_ = true;
            }
            break;
        case 0x30:
        case 0x40:
            back_bank_ = back_track_ = -1;
            queue(music_, play(kind == 0x30), kind == 0x30 ? -1 : 1);
            break;
        case 0x38:
        case 0x48: queue(voice, play(kind == 0x38), -1); break;
        case 0x50: transition(b[p], b[p + 1], b[p + 2]); break;
        case 0x60: queue(music_, Play{}, -1); break;
        case 0x68: queue(voice, Play{}, -1); break;
        case 0x70: fade(music_, s16_at(p), s16_at(p + 2)); break;
        case 0x78: fade(voice, s16_at(p), s16_at(p + 2)); break;
        case 0x88: voice.changed = true; break;
        case 0x90:
            if (s32(rd32(b, p)) < 0)
                queue(music_, Play{}, -1);
            else
                music_.released = true;
            break;
        case 0xA0: level(b[p] & 1, std::min(b[p] >> 1, 23), rd16(b, p + 1), rd16(b, p + 3)); break;
        case 0xA8: {
            const int core = b[p] & 1, v = std::min(b[p] >> 1, 23);
            level(core, v, rd16(b, p + 3), rd16(b, p + 5));
            spu_.pitch(core, v, rd16(b, p + 1));
            spu_.start_address(core, v, u24_at(p + 7));
            break;
        }
        case 0xB0: spu_.key_off(int(n & 1), u24_at(p)); break;
        case 0xB8:
            spu_.reverb_sends(0, u24_at(p));
            spu_.reverb_sends(1, u24_at(p + 3));
            break;
        case 0xC0: spu_.key_on(int(n & 1), u24_at(p)); break;
        case 0xD0: {
            const u32 mode = b[p];
            if (mode >= 10)
                break;
            Spu2::Reverb r = presets_[mode];
            if (mode == 7 || mode == 8) { // echo and delay take their own length, and a feedback
                const int d = b[p + 3] + 1;
                r.same[0] = u16(d * 0x40 - r.apf1);
                r.same[1] = u16(d * 0x20 - r.apf2);
                r.same_src[0] = u16(r.same_src[1] + d * 0x20);
                r.comb1[0] = u16(r.comb1[1] + d * 0x20);
                r.all1[1] = u16(r.all2[1] + d * 0x20);
                r.all1[0] = u16(r.all2[0] + d * 0x20);
                r.wall = s16(b[p + 4] * 0x102);
            }
            for (int core = 0; core < 2; core++)
                spu_.reverb(core, r, s16(s16_at(p + 1)), s16(s16_at(p + 1)));
            break;
        }
        default: break;
        }
        at += len;
    }
    // The reply: what the voices have ended, and the streams' state.
    if (reply.size() < 0x20)
        return;
    wr32(reply, 4, spu_.ended(0));
    wr32(reply, 8, spu_.ended(1));
    wr32(reply, 0xC, status_ | (music_.phase == Phase::kLoaded ? 0x200 : 0) | (music_.playing ? 0x800 : 0));
    wr32(reply, 0x18, 3); // the disc reader has finished
    wr32(reply, 0x1C, 0);
    status_ = 0;
}

std::optional<SoundDriver::Read> SoundDriver::take_read(bool memory) {
    for (int n = 0; n <= kStreams; n++)
        if (Stream& s = stream(n); s.request == Request::kWanted && s.memory == memory) {
            s.request = Request::kTaken;
            return Read{n, memory ? s.kind & 3 : -1, s.sector, s.request_size};
        }
    return std::nullopt;
}

void SoundDriver::read_done(const Read& r, ByteSpan data) {
    Stream& s = stream(r.stream);
    if (s.request != Request::kTaken || r.size != s.request_size || s.write + r.size > s.buffer.size())
        return;
    const size_t n = std::min<size_t>(data.size(), r.size);
    std::copy_n(data.begin(), n, s.buffer.begin() + s.write);
    std::fill_n(s.buffer.begin() + s.write + std::ptrdiff_t(n), r.size - n, u8(0));
    s.request = Request::kDone;
}

// A queued play takes the stream.
void SoundDriver::begin(Stream& s) {
    const Play p = s.next;
    s.read = s.write = s.fill = 0;
    s.bank = p.bank, s.track = p.track, s.kind = p.kind, s.hold = p.hold;
    s.next = Play{};
    s.phase = Phase::kNew;
    s.released = s.stop = s.ready = s.playing = s.cancel = s.ended = false;
    s.changed = true;
    const Row r = row(p.bank, p.track);
    s.remaining = s32((r.size + (s.channels == 1 ? 0x7FF : 0)) & ~0x7FFu);
    s.buffered = 0;
    s.played = 0;
    s.next_track = r.next;
    s.track_volume = r.volume;
    s.memory = p.bank < kFirstMusic;
    s.category = s.memory ? 0 : 1;
    s.sector = music_base(p.bank) + r.sector;
}

void SoundDriver::silence(Stream& s) {
    s.ready = s.playing = s.stop = false;
    s.ended = true;
    s.fade_left = -1;
    s.fade = 0;
    for (int n = 0; n < kStreams; n++)
        if (&s == &voices_[n])
            status_ |= 0x1000u << n;
}

void SoundDriver::volumes(int n) {
    Stream& s = stream(n);
    if (!all_changed_ && !s.changed && s.fade_total <= 0)
        return;
    if (s.fade_total > 0)
        s.fade = s.fade_from * s.fade_left / s.fade_total + s.fade_to * (s.fade_total - s.fade_left) / s.fade_total;
    s32 v = per_128(per_128(s.track_volume * category_[s.category]) * s.fade);
    if (v < 0) // faded out for good
        s.stop = true;
    v = std::clamp(v, 0, 0x3FFF);
    const u16 mono = u16(2 * v * 0x41 / 200);
    for (int c = 0; c < s.channels; c++) {
        const int voice = n == kStreams ? kMusicVoice[c] : kVoiceOf[n];
        for (int side = 0; side < 2; side++)
            spu_.volume(1, voice, side, !stereo_ ? mono : s.channels == 1 || side == c ? u16(v) : u16(0));
    }
    s.changed = false;
    if (s.fade_left < 1)
        s.fade_total = 0, s.fade_left = -1;
}

// The next ring half of one stream, with the loop flags the ring needs.
void SoundDriver::feed(Stream& s, int n) {
    const u32 bytes = s.half * u32(s.channels);
    if (s.playing && s.fill < bytes) { // the data is late: it stops
        silence(s);
        s.cancel = true;
    }
    for (int c = 0; c < s.channels; c++) {
        const u32 at = (n == kStreams ? kMusicRing + 0x400 * u32(c) : kVoiceRing + 0x200 * u32(n)) + u32(half_) * s.half;
        u8* const to = spu_.ram(at, s.half).data();
        if (s.playing)
            std::copy_n(s.buffer.begin() + s.read + u32(c) * s.half, s.half, to);
        else
            std::fill_n(to, s.half, u8(0));
        to[1] = half_ == 0 ? 6 : 2;
        to[0x11] = 2;
        to[s.half - 0xF] = half_ == 0 ? 2 : 3;
    }
    if (s.playing)
        s.buffered -= s32(bytes);
}

void SoundDriver::step(Stream& s) {
    if (s.playing) {
        const u32 bytes = s.half * u32(s.channels);
        s.fill -= bytes;
        s.read = (s.read + bytes) % u32(s.buffer.size());
        s.played += bytes;
        if (s.buffered < 1)
            s.stop = true;
    }
    if (s.stop && s.phase == Phase::kIdle && s.request == Request::kNone) {
        if (s.next.bank == 0 || s.cancel)
            silence(s);
        else
            begin(s);
    }
    if (s.ready) {
        if (s.channels == 2 && s.fade_in >= 0) {
            const s32 frames = std::min(s.fade_in, 60);
            s.fade_from = std::max(s.fade, 0);
            s.fade_to = 0x80;
            if (frames < 1)
                s.fade = 0x80;
            s.fade_total = s.fade_left = frames < 1 ? -1 : 2 * frames;
            s.fade_in = -1;
        }
        s.playing = true;
        s.ready = false;
    }
}

void SoundDriver::ring_half() {
    for (int n = 0; n <= kStreams; n++)
        volumes(n);
    all_changed_ = false;
    for (int n = 0; n <= kStreams; n++)
        feed(stream(n), n);
    spu_.watch(kVoiceRing + 0x100 * u32(half_));
    half_ ^= 1;
    for (int n = 0; n <= kStreams; n++)
        step(stream(n));
}

// 120 times a second: the fades' clock and the streams' reads.
void SoundDriver::tick() {
    for (int n = 0; n <= kStreams; n++) {
        Stream& s = stream(n);
        if (s.fade_left > 0)
            s.fade_left--;
        const bool busy = s.request == Request::kWanted || s.request == Request::kTaken;
        if (s.cancel) {
            if (!busy) {
                s.cancel = false;
                s.request = Request::kNone;
            }
            continue;
        }
        if (s.phase == Phase::kNew)
            s.phase = Phase::kFilling;
        if (s.phase != Phase::kIdle && s.stop) {
            if (s.request == Request::kNone)
                s.phase = Phase::kIdle;
        } else if (s.phase == Phase::kFilling) {
            if (s.fill >= 0x800)
                s.phase = Phase::kLoaded;
        } else if (s.phase == Phase::kLoaded && (!s.hold || s.released)) {
            s.phase = Phase::kIdle;
            s.ready = true;
        }
        if (busy)
            continue;
        if (s.request == Request::kDone) {
            const u32 got = s.request_size;
            s.request = Request::kNone;
            s.fill += got;
            s.write = (s.write + got) % u32(s.buffer.size());
            s.remaining -= s32(got);
            s.buffered += s32(got);
            s.sector += got >> 11;
            if (s.remaining <= 0) { // the track's end: the next one follows without a gap, or none does
                s.buffered += s.remaining;
                int track = s.remaining == 0 ? s.next_track : -1;
                if (track == -2) {
                    s.bank = back_bank_;
                    track = back_bank_ == kFirstMusic ? back_track_ : -1;
                }
                if (s.channels == 2 && s.remaining == 0)
                    back_bank_ = back_track_ = -1;
                if (track >= 0) {
                    const Row r = row(s.bank, track);
                    s.track = track;
                    s.remaining = s32((r.size + (s.channels == 1 ? 0x7FF : 0)) & ~0x7FFu);
                    s.sector = music_base(s.bank) + r.sector;
                    s.next_track = r.next;
                } else {
                    s.remaining = 0;
                    s.ended = true;
                }
            }
        }
        if (s.ended || s.stop)
            continue;
        const s32 want = std::min({s.remaining, s32(s.buffer.size() - s.fill), s32(s.most)});
        if (want < 1 || (want < s32(s.least) && want < s.remaining))
            continue;
        s.request_size = std::min((u32(want) + 0x7FF) & ~0x7FFu, u32(s.buffer.size()) - s.write);
        s.request = Request::kWanted;
    }
}

void SoundDriver::render(s16* pcm, size_t frames) {
    if (!started_) {
        std::fill_n(pcm, 2 * frames, s16(0));
        return;
    }
    for (size_t k = 0; k < frames;) { // a tick comes before its sample
        if (until_tick_ == 1) {
            until_tick_ = kFrameTick + 1;
            tick();
        }
        const u32 n = spu_.run(pcm + 2 * k, u32(std::min<size_t>(frames - k, size_t(until_tick_ - 1))));
        k += n, until_tick_ -= decltype(until_tick_)(n);
        if (spu_.reached())
            ring_half();
    }
}

} // namespace t4r::audio
