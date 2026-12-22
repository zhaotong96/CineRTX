// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "ffmpeg_io_internal.h"

#include <algorithm>
#include <memory>
#include <string>
#include <tuple>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/error.h>
#include <libswresample/swresample.h>
}

namespace rtx {
namespace ffmpeg_detail {
namespace {

// Static deleters for the opaque owners stored in FfmpegMuxer: the unique_ptr's
// deleter type is a plain function pointer, not a type-erased std::function.
void releaseAudioTranscodeState(void* raw) noexcept {
    auto* st = static_cast<AudioTranscodeState*>(raw);
    if (st == nullptr) return;
    auto& [d, e, s, f, pts] = *st;
    (void)pts;
    if (f != nullptr) av_audio_fifo_free(f);
    if (s != nullptr) swr_free(&s);
    if (e != nullptr) avcodec_free_context(&e);
    if (d != nullptr) avcodec_free_context(&d);
    delete st;
}
void releaseSubtitleTranscodeState(void* raw) noexcept {
    auto* st = static_cast<SubtitleTranscodeState*>(raw);
    if (st == nullptr) return;
    auto& [d, e] = *st;
    if (e != nullptr) avcodec_free_context(&e);
    if (d != nullptr) avcodec_free_context(&d);
    delete st;
}

int drainEncodedAudioPackets(AVFormatContext* format, AVStream* out_stream,
                             AVCodecContext* enc_ctx, AVPacket* pkt,
                             StreamTimestampGuard& guard) {
    for (;;) {
        av_packet_unref(pkt);
        const int rc = avcodec_receive_packet(enc_ctx, pkt);
        if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) return 0;
        if (rc < 0) return rc;
        pkt->stream_index = out_stream->index;
        av_packet_rescale_ts(pkt, enc_ctx->time_base, out_stream->time_base);
        sanitizeTimestamp(guard, pkt->pts, pkt->dts, 1);
        const int wr = av_interleaved_write_frame(format, pkt);
        av_packet_unref(pkt);
        if (wr < 0) return wr;
    }
}

}  // namespace

[[nodiscard]] OpaqueStateOwner createAudioAacTranscoder(const AVCodecParameters* src_par,
                                                        AVStream* out_stream,
                                                        std::string& diag) {
    const AVCodec* dec = avcodec_find_decoder(src_par->codec_id);
    if (dec == nullptr) {
        diag = "decoder unavailable in static FFmpeg build";
        return {nullptr, &releaseAudioTranscodeState};
    }
    const AVCodec* enc = avcodec_find_encoder(AV_CODEC_ID_AAC);
    if (enc == nullptr) {
        diag = "AAC encoder unavailable in static FFmpeg build";
        return {nullptr, &releaseAudioTranscodeState};
    }
    AVCodecContext* dec_ctx = avcodec_alloc_context3(dec);
    AVCodecContext* enc_ctx = avcodec_alloc_context3(enc);
    SwrContext* swr = nullptr;
    AVAudioFifo* fifo = nullptr;
    auto cleanup = [&]() noexcept {
        if (fifo != nullptr) av_audio_fifo_free(fifo);
        if (swr != nullptr) swr_free(&swr);
        if (enc_ctx != nullptr) avcodec_free_context(&enc_ctx);
        if (dec_ctx != nullptr) avcodec_free_context(&dec_ctx);
    };
    if (dec_ctx == nullptr || enc_ctx == nullptr) {
        cleanup();
        diag = "cannot allocate codec contexts";
        return {nullptr, &releaseAudioTranscodeState};
    }
    if (avcodec_parameters_to_context(dec_ctx, src_par) < 0 ||
        avcodec_open2(dec_ctx, dec, nullptr) < 0) {
        cleanup();
        diag = "cannot open audio decoder";
        return {nullptr, &releaseAudioTranscodeState};
    }
    enc_ctx->sample_fmt = AV_SAMPLE_FMT_FLTP;
    enc_ctx->sample_rate = (dec_ctx->sample_rate > 0) ? dec_ctx->sample_rate : 48000;
    enc_ctx->bit_rate = 192000;
    const int ch = (dec_ctx->ch_layout.nb_channels > 0 && dec_ctx->ch_layout.nb_channels <= 2)
                       ? dec_ctx->ch_layout.nb_channels
                       : 2;
    av_channel_layout_default(&enc_ctx->ch_layout, ch);
    enc_ctx->time_base = AVRational{1, enc_ctx->sample_rate};
    enc_ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(enc_ctx, enc, nullptr) < 0) {
        cleanup();
        diag = "cannot open AAC-LC encoder";
        return {nullptr, &releaseAudioTranscodeState};
    }
    if (swr_alloc_set_opts2(&swr, &enc_ctx->ch_layout, enc_ctx->sample_fmt, enc_ctx->sample_rate,
                            &dec_ctx->ch_layout, dec_ctx->sample_fmt,
                            dec_ctx->sample_rate > 0 ? dec_ctx->sample_rate : 48000,
                            0, nullptr) < 0 ||
        swr == nullptr || swr_init(swr) < 0) {
        cleanup();
        diag = "cannot initialize SwrContext";
        return {nullptr, &releaseAudioTranscodeState};
    }
    const int frame_sz = (enc_ctx->frame_size > 0) ? enc_ctx->frame_size : 1024;
    fifo = av_audio_fifo_alloc(enc_ctx->sample_fmt, enc_ctx->ch_layout.nb_channels, frame_sz * 4);
    if (fifo == nullptr) {
        cleanup();
        diag = "cannot allocate AVAudioFifo";
        return {nullptr, &releaseAudioTranscodeState};
    }
    if (avcodec_parameters_from_context(out_stream->codecpar, enc_ctx) < 0) {
        cleanup();
        diag = "cannot copy AAC encoder parameters";
        return {nullptr, &releaseAudioTranscodeState};
    }
    out_stream->codecpar->codec_tag = 0;
    out_stream->time_base = enc_ctx->time_base;
    auto* state = new AudioTranscodeState{dec_ctx, enc_ctx, swr, fifo, 0LL};
    return OpaqueStateOwner(state, &releaseAudioTranscodeState);
}

[[nodiscard]] OpaqueStateOwner createSubtitleMovTextTranscoder(const AVCodecParameters* src_par,
                                                               AVStream* out_stream,
                                                               std::string& diag) {
    const AVCodec* dec = avcodec_find_decoder(src_par->codec_id);
    const AVCodec* enc = avcodec_find_encoder(AV_CODEC_ID_MOV_TEXT);
    if (dec == nullptr || enc == nullptr) {
        diag = "subtitle decoder or mov_text encoder unavailable";
        return {nullptr, &releaseSubtitleTranscodeState};
    }
    AVCodecContext* dec_ctx = avcodec_alloc_context3(dec);
    AVCodecContext* enc_ctx = avcodec_alloc_context3(enc);
    auto cleanup = [&]() noexcept {
        if (enc_ctx != nullptr) avcodec_free_context(&enc_ctx);
        if (dec_ctx != nullptr) avcodec_free_context(&dec_ctx);
    };
    if (dec_ctx == nullptr || enc_ctx == nullptr) {
        cleanup();
        diag = "cannot allocate subtitle codec contexts";
        return {nullptr, &releaseSubtitleTranscodeState};
    }
    if (avcodec_parameters_to_context(dec_ctx, src_par) < 0 ||
        avcodec_open2(dec_ctx, dec, nullptr) < 0) {
        cleanup();
        diag = "cannot open subtitle decoder";
        return {nullptr, &releaseSubtitleTranscodeState};
    }
    enc_ctx->time_base = AVRational{1, 1000};
    enc_ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2(enc_ctx, enc, nullptr) < 0) {
        cleanup();
        diag = "cannot open mov_text encoder";
        return {nullptr, &releaseSubtitleTranscodeState};
    }
    if (avcodec_parameters_from_context(out_stream->codecpar, enc_ctx) < 0) {
        cleanup();
        diag = "cannot copy mov_text parameters";
        return {nullptr, &releaseSubtitleTranscodeState};
    }
    out_stream->codecpar->codec_tag = 0;
    out_stream->time_base = enc_ctx->time_base;
    auto* state = new SubtitleTranscodeState{dec_ctx, enc_ctx};
    return OpaqueStateOwner(state, &releaseSubtitleTranscodeState);
}

int encodeAudioFifoFrames(AVFormatContext* format, AVStream* out_stream,
                          AudioTranscodeState& state, AVPacket* pkt,
                          StreamTimestampGuard& guard, bool flush_all) {
    auto& [dec_ctx, enc_ctx, swr, fifo, next_pts] = state;
    (void)dec_ctx;
    (void)swr;
    const int frame_sz = (enc_ctx->frame_size > 0) ? enc_ctx->frame_size : 1024;
    while (av_audio_fifo_size(fifo) >= frame_sz || (flush_all && av_audio_fifo_size(fifo) > 0)) {
        const int n = std::min(av_audio_fifo_size(fifo), frame_sz);
        AVFrame* out_f = av_frame_alloc();
        if (out_f == nullptr) return AVERROR(ENOMEM);
        out_f->nb_samples = n;
        out_f->format = enc_ctx->sample_fmt;
        out_f->sample_rate = enc_ctx->sample_rate;
        av_channel_layout_copy(&out_f->ch_layout, &enc_ctx->ch_layout);
        if (av_frame_get_buffer(out_f, 0) < 0) {
            av_frame_free(&out_f);
            return AVERROR(ENOMEM);
        }
        const int got = av_audio_fifo_read(fifo, reinterpret_cast<void**>(out_f->data), n);
        if (got < 0) {
            av_frame_free(&out_f);
            return got;
        }
        out_f->nb_samples = got;
        out_f->pts = next_pts;
        next_pts += got;
        const int send_rc = avcodec_send_frame(enc_ctx, out_f);
        av_frame_free(&out_f);
        if (send_rc < 0) return send_rc;
        const int drain_rc = drainEncodedAudioPackets(format, out_stream, enc_ctx, pkt, guard);
        if (drain_rc < 0) return drain_rc;
    }
    if (flush_all) {
        const int flush_rc = avcodec_send_frame(enc_ctx, nullptr);
        if (flush_rc < 0 && flush_rc != AVERROR_EOF) return flush_rc;
        return drainEncodedAudioPackets(format, out_stream, enc_ctx, pkt, guard);
    }
    return 0;
}

}  // namespace ffmpeg_detail
}  // namespace rtx
