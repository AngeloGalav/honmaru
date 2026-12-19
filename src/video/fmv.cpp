#include "video/fmv.h"

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#include "disc/disc.h"

namespace t4r::video {

namespace {

// Silence FFmpeg's per-macroblock concealment chatter: these streams carry a few damaged
// macroblocks per GOP that the PS2's decoder concealed just the same (mpeg2_fmv.md §3).
void quiet_ffmpeg(void*, int, const char*, va_list) {}

constexpr size_t kBlock = 1u << 16; // disc read granularity

} // namespace

struct FmvPlayer::Impl {
    const Disc* disc = nullptr;
    int record = 0;
    u64 off = 0;      // next disc byte to feed
    u64 size = 0;     // record size

    std::vector<u8> buf;   // pending input (parser input window)
    size_t buf_len = 0;    // valid bytes at buf[0..buf_len)
    bool eof = false;      // the record is fully in `buf` or exhausted
    bool drained = false;  // the flush packet has been sent

    AVCodecParserContext* parser = nullptr;
    AVCodecContext* ctx = nullptr;
    SwsContext* sws = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* pkt = nullptr;

    ~Impl() { cleanup(); }
    void cleanup() {
        if (sws)
            sws_freeContext(sws);
        sws = nullptr;
        av_frame_free(&frame);
        av_packet_free(&pkt);
        if (parser)
            av_parser_close(parser);
        parser = nullptr;
        avcodec_free_context(&ctx);
    }

    // Refill the input window, compacting first. Returns false on disc read failure.
    bool fill() {
        if (eof)
            return true;
        if (buf_len > buf.size() / 2) { // keep the window small: the parser consumed most of it
            std::fprintf(stderr, "fmv: parser window overflow (%zu B held)\n", buf_len);
            return false;
        }
        const size_t want = buf.size() - buf_len;
        const Bytes part = disc->read_record_range(record, off, want);
        if (part.empty()) {
            eof = true;
            return true;
        }
        std::copy(part.begin(), part.end(), buf.begin() + buf_len);
        buf_len += part.size();
        off += part.size();
        if (off >= size)
            eof = true;
        return true;
    }
};

FmvPlayer::FmvPlayer() = default;
FmvPlayer::~FmvPlayer() = default;
FmvPlayer::FmvPlayer(FmvPlayer&&) noexcept = default;
FmvPlayer& FmvPlayer::operator=(FmvPlayer&&) noexcept = default;

bool FmvPlayer::open(const Disc& disc, int movie, std::string& err) {
    if (movie < 0 || movie >= kMovieCount) {
        err = "movie id out of range";
        return false;
    }
    const int rec = record_for(movie);
    const auto& index = disc.index();
    if (rec >= index.count() || index[rec].size == 0) {
        err = "movie " + std::to_string(movie) + " (record " + std::to_string(rec) + ") is empty";
        return false;
    }
    av_log_set_callback(quiet_ffmpeg);

    impl_ = std::make_unique<Impl>();
    impl_->disc = &disc;
    impl_->record = rec;
    impl_->size = index[rec].size;
    impl_->buf.resize(8 * kBlock);
    impl_->parser = av_parser_init(AV_CODEC_ID_MPEG2VIDEO);
    const AVCodec* dec = avcodec_find_decoder(AV_CODEC_ID_MPEG2VIDEO);
    impl_->ctx = avcodec_alloc_context3(dec);
    impl_->frame = av_frame_alloc();
    impl_->pkt = av_packet_alloc();
    if (!impl_->parser || !dec || !impl_->ctx || !impl_->frame || !impl_->pkt) {
        err = "FFmpeg init failed";
        impl_.reset();
        return false;
    }
    if (avcodec_open2(impl_->ctx, dec, nullptr) < 0) {
        err = "FFmpeg mpeg2video open failed";
        impl_.reset();
        return false;
    }
    movie_ = movie;
    frames_done_ = 0;
    return true;
}

bool FmvPlayer::next(FmvFrame& out) {
    if (!impl_)
        return false;
    Impl& in = *impl_;
    uint8_t* data = nullptr;
    int size = 0;
    int stall = 0; // receive-EAGAIN + send-EAGAIN back-to-back is a contradictory decoder state
    while (true) {
        // A frame already decodable from previously fed packets?
        const int got = avcodec_receive_frame(in.ctx, in.frame);
        if (got == 0) {
            const AVFrame* fr = in.frame;
            if (!in.sws)
                in.sws = sws_getContext(fr->width, fr->height, AVPixelFormat(fr->format), fr->width,
                                        fr->height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr,
                                        nullptr);
            if (!in.sws)
                return false;
            out.width = fr->width;
            out.height = fr->height;
            out.rgba.resize(size_t(fr->width) * fr->height);
            uint8_t* dst[4] = {reinterpret_cast<uint8_t*>(out.rgba.data()), nullptr, nullptr, nullptr};
            const int dl[4] = {fr->width * 4, 0, 0, 0};
            sws_scale(in.sws, fr->data, fr->linesize, 0, fr->height, dst, dl);
            frames_done_++;
            return true;
        }
        if (got != AVERROR(EAGAIN) && got != AVERROR_EOF)
            return false;
        // Feed it: refill if the window is empty, split one access unit, send it. An AU the
        // decoder will not take (EAGAIN: its queue is full) stays at the window head and is
        // retried on the next call, after this one has returned a frame.
        if (in.buf_len == 0 && !in.eof && !in.fill())
            return false;
        if (in.buf_len == 0) {
            if (in.drained)
                return false; // flushed and drained: the stream is over
            const int fr = avcodec_send_packet(in.ctx, nullptr); // flush
            if (fr == AVERROR(EAGAIN)) {
                if (++stall >= 2)
                    return false;
                continue;
            }
            in.drained = true;
            continue;
        }
        const int used = av_parser_parse2(in.parser, in.ctx, &data, &size, in.buf.data(),
                                          int(in.buf_len), AV_NOPTS_VALUE, AV_NOPTS_VALUE, 0);
        if (used < 0 || (used == 0 && size == 0))
            return false;
        if (size > 0) {
            // Send before consuming the window: the access unit may point into it.
            in.pkt->data = data;
            in.pkt->size = size;
            const int sr = avcodec_send_packet(in.ctx, in.pkt);
            if (sr == AVERROR(EAGAIN)) {
                if (++stall >= 2)
                    return false;
                continue; // the AU stays at the window head; drain a frame first
            }
            // A damaged AU (the streams carry a few): drop it and keep playing, as the PS2's
            // IPU effectively did. avcodec_send_packet has taken no reference on failure.
        }
        // Compact the window in place (erase would shrink the fixed-size buffer).
        if (used > 0) {
            std::memmove(in.buf.data(), in.buf.data() + used, in.buf_len - size_t(used));
            in.buf_len -= size_t(used);
        }
    }
}

} // namespace t4r::video
