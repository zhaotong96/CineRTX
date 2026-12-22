// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "ffmpeg_io_internal.h"

#include <climits>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavutil/dict.h>
#include <libavutil/mastering_display_metadata.h>
#include <libavutil/mem.h>
}

#include "bitstream.h"
#include "memory_avio.h"
#include "rtx/rational.h"
#include "rtx/status.h"
#include "rtx/timestamp_guard.h"

namespace rtx {

using ffmpeg_detail::AudioTranscodeState;
using ffmpeg_detail::avErrorString;
using ffmpeg_detail::codecToAv;
using ffmpeg_detail::colorToAv;
using ffmpeg_detail::createAudioAacTranscoder;
using ffmpeg_detail::createSubtitleMovTextTranscoder;
using ffmpeg_detail::encodeAudioFifoFrames;
using ffmpeg_detail::isMp4DirectCopyAudioCodec;
using ffmpeg_detail::isMp4TextSubtitleCodec;
using ffmpeg_detail::pathExtension;
using ffmpeg_detail::SubtitleTranscodeState;

FfmpegMuxer::FfmpegMuxer(std::vector<uint8_t>* memory_target, std::string format)
    : memory_target_(memory_target), memory_format_(std::move(format)) {}

FfmpegMuxer::~FfmpegMuxer() noexcept { (void)finalize(); }

Result<void> FfmpegMuxer::open(const std::filesystem::path& path, const MediaInfo& info,
                  const Hdr10Metadata& hdr, bool fragmented) {
    const std::string path_str = path.string();
    if (format_ != nullptr) {
        return err(ErrorCode::State, "muxer is already open", path_str);
    }
    const AVCodecID codec = codecToAv(info.codec);
    if (codec == AV_CODEC_ID_NONE) {
        return err(ErrorCode::InvalidArgument,
// Phase 7 (Task 7-B3): secondary audio + subtitle indices forwarded to
// the caller (subset of info_.passthrough_streams).
                   "unsupported output video codec", path_str);
    }
    const bool in_memory = memory_target_ != nullptr;
    int status = in_memory
                     ? avformat_alloc_output_context2(
                           &format_, nullptr,
                           memory_format_.empty() ? "matroska" : memory_format_.c_str(),
                           nullptr)
                     : avformat_alloc_output_context2(&format_, nullptr, nullptr,
                                                      path_str.c_str());
    if (format_ == nullptr) {
        return err(ErrorCode::Io, "cannot create output context",
                   avErrorString(status));
    }
    stream_ = avformat_new_stream(format_, nullptr);
    if (stream_ == nullptr) {
        close();
        return err(ErrorCode::Io, "cannot create output stream");
    }
    AVCodecParameters* parameters = stream_->codecpar;
    parameters->codec_type = AVMEDIA_TYPE_VIDEO;
    parameters->codec_id = codec;
    parameters->width = info.width;
    parameters->height = info.height;
    parameters->format = info.bit_depth > 8 ? AV_PIX_FMT_YUV420P10LE : AV_PIX_FMT_YUV420P;
    parameters->bit_rate = info.bitrate;
    colorToAv(info.color, *parameters);
    if (info.extradata.empty()) {
        close();
        return err(ErrorCode::InvalidArgument,
                   "muxer requires a codec configuration record", path_str);
    }
    parameters->extradata = static_cast<uint8_t*>(
        av_mallocz(info.extradata.size() + AV_INPUT_BUFFER_PADDING_SIZE));
    if (parameters->extradata == nullptr) {
        close();
        return err(ErrorCode::OutOfMemory, "cannot allocate codec extradata");
    }
    std::memcpy(parameters->extradata, info.extradata.data(), info.extradata.size());
    parameters->extradata_size = static_cast<int>(info.extradata.size());

    const AVRational frame_rate{info.frame_rate.num > 0
                                    ? static_cast<int>(info.frame_rate.num)
                                    : 25,
                                info.frame_rate.den > 0
                                    ? static_cast<int>(info.frame_rate.den)
                                    : 1};
    stream_->avg_frame_rate = frame_rate;
    stream_->r_frame_rate = frame_rate;
    stream_->time_base =
        AVRational{info.time_base.num > 0 ? static_cast<int>(info.time_base.num) : 1,
                   info.time_base.den > 0 ? static_cast<int>(info.time_base.den) : 90000};

    if (hdr.enabled) {
        const Result<void> side = applyHdrSideData(hdr);
        if (!side.has_value()) {
            close();
            return side;
        }
    }
    if (info.has_display_matrix) {
        constexpr size_t kMatrixBytes = sizeof(int32_t) * 9;
        auto* matrix_buf = static_cast<int32_t*>(av_malloc(kMatrixBytes));
        if (matrix_buf == nullptr) {
            close();
            return err(ErrorCode::OutOfMemory, "cannot allocate display-matrix side data");
        }
        std::memcpy(matrix_buf, info.display_matrix.data(), kMatrixBytes);
        if (av_packet_side_data_add(&parameters->coded_side_data,
                                    &parameters->nb_coded_side_data,
                                    AV_PKT_DATA_DISPLAYMATRIX, matrix_buf, kMatrixBytes,
                                    0) == nullptr) {
            av_free(matrix_buf);
            close();
            return err(ErrorCode::OutOfMemory, "cannot attach display-matrix side data");
        }
    }
    container_ = info.format_name.empty()
                     ? (in_memory ? memory_format_ : pathExtension(path))
                     : info.format_name;

    const bool matroska_output =
        container_.find("matroska") != std::string::npos ||
        container_.find("webm") != std::string::npos;
    const bool mp4_output = container_.find("mp4") != std::string::npos ||
                            container_.find("mov") != std::string::npos;
    for (const auto& [ps_idx, ps_ct, ps_cid, ps_cn, ps_tb, ps_op] : info.passthrough_streams) {
        (void)ps_cid; (void)ps_cn;
        if (ps_op == nullptr || ps_idx < 0) continue;
        AVCodecParameters* src_par = static_cast<AVCodecParameters*>(ps_op.get());
        if (ps_ct == 1 && mp4_output && !isMp4DirectCopyAudioCodec(src_par->codec_id)) {
            AVStream* out_stream = avformat_new_stream(format_, nullptr);
            if (out_stream == nullptr) {
                close();
                return err(ErrorCode::Io, "cannot create AAC transcode output stream");
            }
            std::string tc_diag;
            auto tc_state = createAudioAacTranscoder(src_par, out_stream, tc_diag);
            if (tc_state != nullptr) {
                audio_transcoders_.push_back(
                    std::make_tuple(ps_idx, out_stream, std::move(tc_state), makeTimestampGuard()));
                continue;
            }
            continue;
        }
        if (ps_ct == 2) {
            const int codec_id = static_cast<int>(src_par->codec_id);
            const bool direct_supported =
                (matroska_output &&
                 (codec_id == AV_CODEC_ID_SUBRIP || codec_id == AV_CODEC_ID_ASS ||
                  codec_id == AV_CODEC_ID_SSA || codec_id == AV_CODEC_ID_WEBVTT)) ||
                (mp4_output && codec_id == AV_CODEC_ID_MOV_TEXT);
            if (!direct_supported && mp4_output && isMp4TextSubtitleCodec(src_par->codec_id)) {
                AVStream* out_stream = avformat_new_stream(format_, nullptr);
                if (out_stream == nullptr) {
                    close();
                    return err(ErrorCode::Io, "cannot create mov_text output stream");
                }
                std::string tc_diag;
                auto sub_state = createSubtitleMovTextTranscoder(src_par, out_stream, tc_diag);
                if (sub_state != nullptr) {
                    subtitle_transcoders_.push_back(
                        std::make_tuple(ps_idx, out_stream, std::move(sub_state), makeTimestampGuard()));
                    continue;
                }
                continue;
            }
            if (!direct_supported) {
                continue;
            }
        }
        AVStream* out_stream = avformat_new_stream(format_, nullptr);
        if (out_stream == nullptr) {
            close();
            return err(ErrorCode::Io, "cannot create passthrough output stream");
        }
        avcodec_parameters_copy(out_stream->codecpar, src_par);
        out_stream->codecpar->codec_tag = 0;
        out_stream->time_base = AVRational{
            ps_tb.num > 0 ? static_cast<int>(ps_tb.num) : 1,
            ps_tb.den > 0 ? static_cast<int>(ps_tb.den) : (ps_ct == 1 ? 48000 : 1000)};
        passthrough_streams_.push_back(std::make_tuple(ps_idx, out_stream, makeTimestampGuard()));
    }
    if (in_memory) {
        auto avio_ctx = io::makeMemoryAvioWrite(memory_target_);
        memory_avio_ = avio_ctx;
        if (!io::memoryAvioValid(avio_ctx)) {
            close();
            return err(ErrorCode::OutOfMemory,
                       "cannot allocate the in-memory AVIO context");
        }
        format_->pb = io::memoryAvioRaw(std::static_pointer_cast<io::MemoryAvioState>(memory_avio_));
        format_->flags |= AVFMT_FLAG_CUSTOM_IO;
    } else {
        status = avio_open(&format_->pb, path_str.c_str(), AVIO_FLAG_WRITE);
        if (status < 0) {
            close();
            return err(ErrorCode::Io, "cannot open output file",
                       path_str + ": " + avErrorString(status));
        }
    }
    AVDictionary* mux_opts = nullptr;
    if ((format_->flags & AVFMT_FLAG_CUSTOM_IO) == 0 &&
        format_->oformat && format_->oformat->name &&
        (std::strstr(format_->oformat->name, "mp4") != nullptr ||
         std::strstr(format_->oformat->name, "mov") != nullptr)) {
        av_dict_set(&mux_opts, "movflags", fragmented ? "+empty_moov+frag_keyframe" : "+faststart", 0);
    }
    status = avformat_write_header(format_, &mux_opts);
    av_dict_free(&mux_opts);
    if (status < 0) {
        close();
        return err(ErrorCode::Io, "cannot write container header",
                   avErrorString(status));
    }
    packet_ = av_packet_alloc();
    if (packet_ == nullptr) {
        close();
        return err(ErrorCode::OutOfMemory, "cannot allocate output packet");
    }
    annex_b_ = info.annex_b;
    opened_ = true;
    return {};
}

Result<void> FfmpegMuxer::writePacket(const Packet& packet) {
    std::lock_guard<std::mutex> lock(muxer_mutex_);
    if (!opened_ || format_ == nullptr) {
        return err(ErrorCode::State, "muxer is not open");
    }
    for (auto& [src_index, out_stream, opaque_st, tc_guard] : audio_transcoders_) {
        if (packet.stream_index != src_index) continue;
        auto* state = static_cast<AudioTranscodeState*>(opaque_st.get());
        auto& [dec_ctx, enc_ctx, swr, fifo, next_pts] = *state;
        (void)next_pts;
        av_packet_unref(packet_);
        if (av_new_packet(packet_, static_cast<int>(packet.data.size())) < 0) {
            return err(ErrorCode::OutOfMemory, "cannot allocate audio decode packet");
        }
        if (!packet.data.empty()) {
            std::memcpy(packet_->data, packet.data.data(), packet.data.size());
        }
        packet_->pts = packet.pts;
        packet_->dts = packet.dts;
        const int send_rc = avcodec_send_packet(dec_ctx, packet_);
        av_packet_unref(packet_);
        if (send_rc < 0) {
            return err(ErrorCode::Io, "audio decode send_packet failed", avErrorString(send_rc));
        }
        AVFrame* dec_frame = av_frame_alloc();
        if (dec_frame == nullptr) return err(ErrorCode::OutOfMemory, "cannot allocate audio frame");
        while (avcodec_receive_frame(dec_ctx, dec_frame) == 0) {
            const int out_samples = static_cast<int>(av_rescale_rnd(
                swr_get_delay(swr, dec_ctx->sample_rate > 0 ? dec_ctx->sample_rate : 48000) +
                    dec_frame->nb_samples,
                enc_ctx->sample_rate,
                dec_ctx->sample_rate > 0 ? dec_ctx->sample_rate : 48000,
                AV_ROUND_UP));
            uint8_t** conv_data = nullptr;
            if (av_samples_alloc_array_and_samples(&conv_data, nullptr,
                                                   enc_ctx->ch_layout.nb_channels,
                                                   std::max(1, out_samples),
                                                   enc_ctx->sample_fmt, 0) < 0) {
                av_frame_free(&dec_frame);
                return err(ErrorCode::OutOfMemory, "cannot allocate resampled audio buffer");
            }
            const int converted = swr_convert(swr, conv_data, std::max(1, out_samples),
                                              const_cast<const uint8_t**>(dec_frame->extended_data),
                                              dec_frame->nb_samples);
            if (converted > 0) {
                const int need = av_audio_fifo_size(fifo) + converted;
                if (av_audio_fifo_realloc(fifo, need) >= 0) {
                    (void)av_audio_fifo_write(fifo, reinterpret_cast<void**>(conv_data), converted);
                }
            }
            av_freep(&conv_data[0]);
            av_freep(&conv_data);
            av_frame_unref(dec_frame);
            const int enc_rc = encodeAudioFifoFrames(format_, out_stream, *state, packet_, tc_guard, false);
            if (enc_rc < 0) {
                av_frame_free(&dec_frame);
                return err(ErrorCode::Io, "AAC-LC encode failed", avErrorString(enc_rc));
            }
        }
        av_frame_free(&dec_frame);
        return {};
    }
    for (auto& [src_index, out_stream, opaque_st, sub_guard] : subtitle_transcoders_) {
        if (packet.stream_index != src_index) continue;
        auto* state = static_cast<SubtitleTranscodeState*>(opaque_st.get());
        auto& [dec_ctx, enc_ctx] = *state;
        AVPacket* in_pkt = av_packet_alloc();
        if (in_pkt == nullptr) return err(ErrorCode::OutOfMemory, "cannot allocate subtitle packet");
        if (av_new_packet(in_pkt, static_cast<int>(packet.data.size())) < 0) {
            av_packet_free(&in_pkt);
            return err(ErrorCode::OutOfMemory, "cannot fill subtitle packet");
        }
        if (!packet.data.empty()) std::memcpy(in_pkt->data, packet.data.data(), packet.data.size());
        in_pkt->pts = packet.pts;
        in_pkt->dts = packet.dts;
        in_pkt->duration = packet.duration;
        AVSubtitle sub{};
        int got_sub = 0;
        const int dec_rc = avcodec_decode_subtitle2(dec_ctx, &sub, &got_sub, in_pkt);
        av_packet_free(&in_pkt);
        if (dec_rc < 0 || !got_sub) {
            if (got_sub) avsubtitle_free(&sub);
            return {};
        }
        std::unique_ptr<AVSubtitle, decltype([](AVSubtitle* s) noexcept { avsubtitle_free(s); })>
            sub_owner(&sub);
        std::vector<uint8_t> out_buf(65536u, 0);
        const int enc_len = avcodec_encode_subtitle(enc_ctx, out_buf.data(),
                                                    static_cast<int>(out_buf.size()), &sub);
        if (enc_len <= 0) return {};
        av_packet_unref(packet_);
        if (av_new_packet(packet_, enc_len) < 0) {
            return err(ErrorCode::OutOfMemory, "cannot allocate mov_text packet");
        }
        std::memcpy(packet_->data, out_buf.data(), static_cast<size_t>(enc_len));
        packet_->stream_index = out_stream->index;
        const AVRational src_tb{
            packet.time_base.num > 0 ? static_cast<int>(packet.time_base.num) : 1,
            packet.time_base.den > 0 ? static_cast<int>(packet.time_base.den) : 1000};
        packet_->pts = av_rescale_q(packet.pts, src_tb, out_stream->time_base);
        packet_->dts = av_rescale_q(packet.dts, src_tb, out_stream->time_base);
        packet_->duration = av_rescale_q(packet.duration, src_tb, out_stream->time_base);
        sanitizeTimestamp(sub_guard, packet_->pts, packet_->dts, 1);
        const int wr = av_interleaved_write_frame(format_, packet_);
        av_packet_unref(packet_);
        if (wr < 0) {
            return err(ErrorCode::Io, "cannot write mov_text subtitle packet", avErrorString(wr));
        }
        return {};
    }
    for (auto& [src_index, out_stream, pt_guard] : passthrough_streams_) {
        if (packet.stream_index != src_index) {
            continue;
        }
        if (packet.data.size() > static_cast<size_t>(INT_MAX)) {
            return err(ErrorCode::InvalidArgument, "passthrough packet is too large");
        }
        av_packet_unref(packet_);
        int status = av_new_packet(packet_, static_cast<int>(packet.data.size()));
        if (status < 0) {
            return err(ErrorCode::OutOfMemory, "cannot allocate output passthrough packet");
        }
        std::memcpy(packet_->data, packet.data.data(), packet.data.size());
        packet_->stream_index = out_stream->index;
        const AVRational source_base{
            packet.time_base.num > 0 ? static_cast<int>(packet.time_base.num) : 1,
            packet.time_base.den > 0 ? static_cast<int>(packet.time_base.den)
                                     : (out_stream->codecpar->codec_type == AVMEDIA_TYPE_AUDIO
                                            ? 48000
                                            : 1000)};
        packet_->pts = av_rescale_q(packet.pts, source_base, out_stream->time_base);
        packet_->dts = av_rescale_q(packet.dts, source_base, out_stream->time_base);
        packet_->duration = av_rescale_q(packet.duration, source_base, out_stream->time_base);
        packet_->flags = packet.keyframe ? AV_PKT_FLAG_KEY : 0;
        sanitizeTimestamp(pt_guard, packet_->pts, packet_->dts, 1);
        status = av_interleaved_write_frame(format_, packet_);
        av_packet_unref(packet_);
// Phase 7 (Task 7-B3): route any passthrough stream (multi-audio +
// subtitles) by source stream index, rescaling from the packet's own
// time base to the output stream's.
        if (status < 0) {
            return err(ErrorCode::Io, "cannot write passthrough packet",
                       avErrorString(status));
        }
        return {};
    }
    if (stream_ == nullptr) {
        return err(ErrorCode::State, "video stream is not open");
    }
    const bool native_annexb = container_.find("mpegts") != std::string::npos ||
                               container_.find("m2ts") != std::string::npos ||
                               container_.find("h264") != std::string::npos ||
                               container_.find("hevc") != std::string::npos;
    std::vector<uint8_t> converted;
    const uint8_t* data = packet.data.data();
    size_t size = packet.data.size();
    if (annex_b_ && !native_annexb) {
        converted = annexBToLengthPrefixed(data, size);
        data = converted.data();
        size = converted.size();
    } else if (!annex_b_ && native_annexb) {
        converted = lengthPrefixedToAnnexB(data, size);
        data = converted.data();
        size = converted.size();
    }
// Phase 8 (Task 8-B2): strictly monotonic DTS per output stream,
// so a VFR / damaged source can never trip the interleaver.
    if (size > static_cast<size_t>(INT_MAX)) {
        return err(ErrorCode::InvalidArgument, "packet is too large");
    }
    av_packet_unref(packet_);
    int status = av_new_packet(packet_, static_cast<int>(size));
    if (status < 0) {
        return err(ErrorCode::OutOfMemory, "cannot allocate output packet");
    }
    std::memcpy(packet_->data, data, size);
    packet_->stream_index = stream_->index;
    const AVRational source_base{
        packet.time_base.num > 0 ? static_cast<int>(packet.time_base.num) : 1,
        packet.time_base.den > 0 ? static_cast<int>(packet.time_base.den) : 90000};
    packet_->pts = av_rescale_q(packet.pts, source_base, stream_->time_base);
    packet_->dts = av_rescale_q(packet.dts, source_base, stream_->time_base);
    packet_->duration = av_rescale_q(packet.duration, source_base, stream_->time_base);
    packet_->flags = packet.keyframe ? AV_PKT_FLAG_KEY : 0;
    sanitizeTimestamp(video_guard_, packet_->pts, packet_->dts, 1);
    status = av_interleaved_write_frame(format_, packet_);
    av_packet_unref(packet_);
    if (status < 0) {
        return err(ErrorCode::Io, "cannot write video packet",
                   avErrorString(status));
    }
    return {};
}

Result<void> FfmpegMuxer::finalize() {
    Result<void> result;
    if (format_ != nullptr && opened_) {
        for (auto& [src_index, out_stream, opaque_st, tc_guard] : audio_transcoders_) {
            (void)src_index;
            auto* state = static_cast<AudioTranscodeState*>(opaque_st.get());
            (void)encodeAudioFifoFrames(format_, out_stream, *state, packet_, tc_guard, true);
        }
        const int status = av_write_trailer(format_);
        if (status < 0) {
            result = err(ErrorCode::Io, "cannot finalise container",
                         avErrorString(status));
        }
        if (memory_avio_ != nullptr) {
            avio_flush(io::memoryAvioRaw(std::static_pointer_cast<io::MemoryAvioState>(memory_avio_)));
        }
    }
    close();
    return result;
}

Result<void> FfmpegMuxer::applyHdrSideData(const Hdr10Metadata& hdr) {
    AVCodecParameters* parameters = stream_->codecpar;
    size_t size = 0;
// Phase 8 (Task 8-B2): strictly monotonic DTS on the video stream too.
    AVMasteringDisplayMetadata* mastering =
        av_mastering_display_metadata_alloc_size(&size);
    if (mastering == nullptr) {
        return err(ErrorCode::OutOfMemory,
                   "cannot allocate mastering-display side data");
    }
    const auto& [m_rx, m_ry, m_gx, m_gy, m_bx, m_by, m_wx, m_wy, m_max, m_min] = hdr.mastering;
    mastering->display_primaries[0][0] = av_make_q(m_rx, 50000);
    mastering->display_primaries[0][1] = av_make_q(m_ry, 50000);
    mastering->display_primaries[1][0] = av_make_q(m_gx, 50000);
    mastering->display_primaries[1][1] = av_make_q(m_gy, 50000);
    mastering->display_primaries[2][0] = av_make_q(m_bx, 50000);
    mastering->display_primaries[2][1] = av_make_q(m_by, 50000);
    mastering->white_point[0] = av_make_q(m_wx, 50000);
    mastering->white_point[1] = av_make_q(m_wy, 50000);
    mastering->max_luminance = av_make_q(static_cast<int>(m_max), 10000);
    mastering->min_luminance = av_make_q(static_cast<int>(m_min), 10000);
    mastering->has_primaries = m_rx != 0 ? 1 : 0;
    mastering->has_luminance = m_max != 0 ? 1 : 0;
    if (av_packet_side_data_add(&parameters->coded_side_data,
                                &parameters->nb_coded_side_data,
                                AV_PKT_DATA_MASTERING_DISPLAY_METADATA, mastering, size,
                                0) == nullptr) {
        av_free(mastering);
        return err(ErrorCode::OutOfMemory,
                   "cannot attach mastering-display side data");
    }
    AVContentLightMetadata* light = av_content_light_metadata_alloc(&size);
    if (light == nullptr) {
        return err(ErrorCode::OutOfMemory,
                   "cannot allocate content-light side data");
    }
    light->MaxCLL = hdr.cll.first;
    light->MaxFALL = hdr.cll.second;
    if (av_packet_side_data_add(&parameters->coded_side_data,
                                &parameters->nb_coded_side_data,
                                AV_PKT_DATA_CONTENT_LIGHT_LEVEL, light, size, 0) ==
        nullptr) {
        av_free(light);
        return err(ErrorCode::OutOfMemory,
                   "cannot attach content-light side data");
    }
    return {};
}

void FfmpegMuxer::close() noexcept {
    opened_ = false;
    if (packet_ != nullptr) {
        av_packet_free(&packet_);
        packet_ = nullptr;
    }
    if (format_ != nullptr) {
        if (format_->pb != nullptr) {
            if (memory_avio_ != nullptr) {
                format_->pb = nullptr;  // custom I/O: owned by memory_avio_
            } else {
                avio_closep(&format_->pb);
            }
        }
        avformat_free_context(format_);
        format_ = nullptr;
    }
    memory_avio_.reset();
    stream_ = nullptr;
    audio_transcoders_.clear();
    subtitle_transcoders_.clear();
    passthrough_streams_.clear();
    resetTimestampGuard(video_guard_);
}

}  // namespace rtx
