#include "linux/video/film_ffmpeg.h"

#include <algorithm>

#include "disc/disc.h"

#ifdef T4R_HAVE_FFMPEG
extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}
#endif

namespace t4r::video {

#ifdef T4R_HAVE_FFMPEG

struct FfmpegFilm::Impl {
    const Disc* disc = nullptr;
    int record = 0;
    u64 off = 0, size = 0; // next block, end of the record's whole blocks
    int shown = 0;         // pictures decoded so far
    int errors = 0;

    Bytes in;          // one block's video plus FFmpeg's zeroed read-ahead padding
    size_t in_pos = 0; // consumed bytes of it
    bool eof = false, parser_flushed = false, decoder_flushed = false;
    std::vector<s16> pcm;
    size_t pcm_pos = 0;
    MovieAudioDecoder audio;

    AVCodecParserContext* parser = nullptr;
    AVCodecContext* ctx = nullptr;
    SwsContext* sws = nullptr;
    AVFrame* frame = nullptr;
    AVPacket* pkt = nullptr;

    ~Impl() {
        sws_freeContext(sws);
        av_frame_free(&frame);
        av_packet_free(&pkt);
        av_parser_close(parser);
        avcodec_free_context(&ctx);
    }

    void read_block() {
        const Bytes b = off < size ? disc->read_record_range(record, off, kMovieBlockBytes) : Bytes{};
        if (b.size() < kMovieBlockBytes) {
            eof = true;
            return;
        }
        off += kMovieBlockBytes;
        std::copy_n(b.begin(), kMovieVideoBytes, in.begin());
        in_pos = 0;
        audio.decode(ByteSpan(b).subspan(kMovieVideoBytes), pcm);
    }

    // Hands the decoder one access unit, or the end-of-stream flush. False when nothing is left to send.
    bool send() {
        for (;;) {
            if (in_pos == kMovieVideoBytes && !eof)
                read_block();
            if (eof && parser_flushed) {
                if (decoder_flushed)
                    return false;
                decoder_flushed = true;
                avcodec_send_packet(ctx, nullptr);
                return true;
            }
            u8* au = nullptr;
            int au_size = 0;
            // At the end, an empty input makes the parser give out its last access unit.
            const int used = av_parser_parse2(parser, ctx, &au, &au_size, eof ? nullptr : in.data() + in_pos,
                                              eof ? 0 : int(kMovieVideoBytes - in_pos), AV_NOPTS_VALUE,
                                              AV_NOPTS_VALUE, 0);
            if (eof)
                parser_flushed = true;
            else
                in_pos += size_t(std::max(used, 0));
            if (au_size == 0) {
                if (!eof && used <= 0)
                    return false; // no progress: give up rather than spin
                continue;
            }
            pkt->data = au;
            pkt->size = au_size;
            if (avcodec_send_packet(ctx, pkt) < 0)
                errors++;
            return true;
        }
    }

    bool decode() {
        for (;;) {
            const int got = avcodec_receive_frame(ctx, frame);
            if (got == 0) {
                if (frame->decode_error_flags != 0 || (frame->flags & AV_FRAME_FLAG_CORRUPT) != 0)
                    errors++;
                return true;
            }
            if (got == AVERROR_EOF)
                return false;
            if (got != AVERROR(EAGAIN))
                errors++;
            if (!send())
                return false;
        }
    }
};

bool FfmpegFilm::open(const Disc& disc, int movie, std::string& err) {
    impl_.reset();
    if (!movie_info(disc, movie, info_, err))
        return false;
    auto im = std::make_unique<Impl>();
    im->disc = &disc;
    im->record = info_.record;
    im->size = disc.index()[info_.record].size / kMovieBlockBytes * kMovieBlockBytes;
    im->in.assign(kMovieVideoBytes + AV_INPUT_BUFFER_PADDING_SIZE, 0);
    im->in_pos = kMovieVideoBytes;
    const AVCodec* dec = avcodec_find_decoder(AV_CODEC_ID_MPEG2VIDEO);
    im->parser = av_parser_init(AV_CODEC_ID_MPEG2VIDEO);
    im->ctx = avcodec_alloc_context3(dec);
    im->frame = av_frame_alloc();
    im->pkt = av_packet_alloc();
    if (!dec || !im->parser || !im->ctx || !im->frame || !im->pkt ||
        avcodec_open2(im->ctx, dec, nullptr) < 0) {
        err = "FFmpeg can't open its MPEG-2 decoder";
        return false;
    }
    impl_ = std::move(im);
    return true;
}

bool FfmpegFilm::next(Picture& out) {
    if (!impl_)
        return false;
    Impl& im = *impl_;
    do {
        if ((info_.end_frame > 0 && im.shown >= info_.end_frame) || !im.decode())
            return false;
    } while (im.shown++ < info_.first_frame);
    const AVFrame* f = im.frame;
    im.sws = sws_getCachedContext(im.sws, f->width, f->height, AVPixelFormat(f->format), f->width, f->height,
                                  AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!im.sws)
        return false;
    out.width = f->width;
    out.height = f->height;
    out.rgba.resize(size_t(f->width) * size_t(f->height));
    u8* dst[4] = {reinterpret_cast<u8*>(out.rgba.data())};
    const int stride[4] = {f->width * 4};
    sws_scale(im.sws, f->data, f->linesize, 0, f->height, dst, stride);
    return true;
}

void FfmpegFilm::read_audio(size_t frames, std::vector<s16>& out) {
    if (!impl_)
        return;
    Impl& im = *impl_;
    const size_t n = std::min(frames * 2, im.pcm.size() - im.pcm_pos);
    out.insert(out.end(), im.pcm.begin() + long(im.pcm_pos), im.pcm.begin() + long(im.pcm_pos + n));
    im.pcm_pos += n;
    if (im.pcm_pos > 1u << 18) { // drop what has been played
        im.pcm.erase(im.pcm.begin(), im.pcm.begin() + long(im.pcm_pos));
        im.pcm_pos = 0;
    }
}

int FfmpegFilm::errors() const { return impl_ ? impl_->errors : 0; }

#else // built without FFmpeg: movies are unavailable, everything else works

struct FfmpegFilm::Impl {};

bool FfmpegFilm::open(const Disc&, int, std::string& err) {
    err = "this build has no FFmpeg, so it can't play movies";
    return false;
}
bool FfmpegFilm::next(Picture&) { return false; }
void FfmpegFilm::read_audio(size_t, std::vector<s16>&) {}
int FfmpegFilm::errors() const { return 0; }

#endif

FfmpegFilm::FfmpegFilm() = default;
FfmpegFilm::~FfmpegFilm() = default;

} // namespace t4r::video
