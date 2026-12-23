// Main thread only. Original AVI/RNG still controls timing, sound and skipping.
#include "movie.h"
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>

static AVFormatContext *movie;
static AVIOContext *input;
static FILE *fp;

static int read_video(void *stream, uint8_t *buf, int size)
{
    int n = fread(buf, 1, size, stream);
    return n ? n : ferror(stream) ? AVERROR(EIO) : AVERROR_EOF;
}

static int64_t seek_video(void *stream, int64_t offset, int whence)
{
    FILE *file = stream;
    if (whence == AVSEEK_SIZE) {
        off_t pos = ftello(file);
        if (pos < 0 || fseeko(file, 0, SEEK_END)) return AVERROR(EIO);
        off_t length = ftello(file);
        return fseeko(file, pos, SEEK_SET) ? AVERROR(EIO) : length;
    }
    return fseeko(file, offset, whence & ~AVSEEK_FORCE) ? AVERROR(EIO) : ftello(file);
}

static AVCodecContext *decoder;
static AVFrame *frame;
static AVPacket *packet;
static struct SwsContext *scale;
static int stream, next, failed, width, height, format;
static char *current;

void PAL_CloseMovie(void)
{
    av_frame_free(&frame);
    av_packet_free(&packet);
    avcodec_free_context(&decoder);
    avformat_close_input(&movie);
    if (input) {
        av_freep(&input->buffer);
        avio_context_free(&input);
    }
    if (fp) fclose(fp);
    fp = NULL;
    sws_freeContext(scale);
    scale = NULL;
    SDL_free(current);
    current = NULL;
    next = failed = 0;
}

static bool start(const char *path)
{
    const AVInputFormat *mov = av_find_input_format("mov");
    if (!mov) return false;
    fp = fopen(path, "rb");
    if (!fp) return false;
    movie = avformat_alloc_context();
    if (!movie) return false;
    uint8_t *buffer = av_malloc(32768);
    if (!buffer) return false;
    input = avio_alloc_context(buffer, 32768, 0, fp, read_video, NULL, seek_video);
    if (!input) { av_free(buffer); return false; }
    movie->pb = input;
    movie->flags |= AVFMT_FLAG_CUSTOM_IO;
    AVDictionary *options = NULL;
    av_dict_set(&options, "protocol_whitelist", "file", 0);
    int err = avformat_open_input(&movie, path, mov, &options);
    av_dict_free(&options);
    if (err < 0) return false;
    const AVCodec *codec = NULL;
    stream = av_find_best_stream(movie, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (stream < 0 || !codec || (codec->id != AV_CODEC_ID_HEVC && codec->id != AV_CODEC_ID_H264)) return false;
    decoder = avcodec_alloc_context3(codec);
    if (!decoder || avcodec_parameters_to_context(decoder, movie->streams[stream]->codecpar) < 0)
        return false;
    decoder->thread_count = 2;
    decoder->max_pixels = 4096 * 2160;
    frame = av_frame_alloc();
    packet = av_packet_alloc();
    return frame && packet && avcodec_open2(decoder, codec, NULL) == 0;
}

static bool advance(void)
{
    for (;;) {
        int rc = avcodec_receive_frame(decoder, frame);
        if (rc != AVERROR(EAGAIN)) return rc == 0;
        rc = av_read_frame(movie, packet);
        if (rc == AVERROR_EOF) {
            if (avcodec_send_packet(decoder, NULL) < 0) return false;
        } else if (rc < 0) return false;
        else {
            if (packet->stream_index == stream) rc = avcodec_send_packet(decoder, packet);
            av_packet_unref(packet);
            if (rc < 0) return false;
        }
    }
}

SDL_Surface *PAL_MovieFrame(const char *path, int index)
{
    if (index < 0) return NULL;
    // Decode in presentation order. Restart on rewind so VFR and B-frames
    // agree with the original numbered pictures without estimating timestamps.
    if (!current || SDL_strcmp(current, path) || index < next - 1) {
        PAL_CloseMovie();
        current = SDL_strdup(path);
        if (!current || !start(path)) failed = 1;
    }
    if (failed) return NULL;
    while (next <= index) {
        if (!advance()) {
            failed = 1;
            return NULL;
        }
        ++next;
    }
    int w = frame->width, h = frame->height;
    // swscale normalizes full-range YUVJ internally. Comparing its normalized
    // format with the input on every frame would recreate the context.
    if (!scale || w != width || h != height || format != frame->format) {
        sws_freeContext(scale);
        scale = sws_getContext(w, h, frame->format, w, h, AV_PIX_FMT_RGBA,
                               SWS_BILINEAR, NULL, NULL, NULL);
        if (!scale) return NULL;
        width = w;
        height = h;
        format = frame->format;
    }
    SDL_Surface *out = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    if (!out) return NULL;
    uint8_t *planes[4] = {out->pixels};
    int strides[4] = {out->pitch};
    if (sws_scale(scale, (const uint8_t *const *)frame->data, frame->linesize, 0, h, planes, strides) != h) {
        SDL_DestroySurface(out);
        return NULL;
    }
    if (next == 1) SDL_Log("HD movie %s %dx%d", path, w, h);
    return out;
}
