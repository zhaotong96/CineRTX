// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "ffmpeg_io_internal.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavcodec/bsf.h>
#include <libavformat/avformat.h>
#include <libavformat/avio.h>
#include <libavutil/avutil.h>
}

#include "bitstream.h"
#include "memory_avio.h"
#include "rtx/rational.h"
#include "rtx/status.h"
#include "rtx/timestamp_guard.h"

namespace rtx {

using ffmpeg_detail::avErrorString;
using ffmpeg_detail::codecFromAv;
using ffmpeg_detail::colorFromAv;
using ffmpeg_detail::detectBitDepth;
using ffmpeg_detail::hdrFromSideData;
using ffmpeg_detail::isMp4TextSubtitleCodec;
using ffmpeg_detail::mergeHevcBitstreamMetadata;
using ffmpeg_detail::pathExtension;

FfmpegDemuxer::FfmpegDemuxer(std::string container_hint)
    : container_hint_(std::move(container_hint)) {}

FfmpegDemuxer::FfmpegDemuxer(std::vector<uint8_t> bytes, std::string container_hint)
    : memory_bytes_(std::move(bytes)),
      container_hint_(std::move(container_hint)),
      memory_source_(true) {}

FfmpegDemuxer::~FfmpegDemuxer() noexcept { close(); }

Result<MediaInfo> FfmpegDemuxer::open(const std::filesystem::path& path) {
    close();
// Filesystem source.  `container_hint` is only used to label the result.
    if (memory_source_) {
        auto avio_ctx = io::makeMemoryAvioRead(std::span<const uint8_t>(memory_bytes_.data(), memory_bytes_.size()));
        memory_avio_ = avio_ctx;
// In-memory source.  The bytes are owned by the demuxer so the AVIOContext
// span stays valid for the whole lifetime of the AVFormatContext.
        if (!io::memoryAvioValid(avio_ctx)) {
            close();
            return err(ErrorCode::OutOfMemory,
                       "cannot allocate the in-memory AVIO context");
        }
        format_ = avformat_alloc_context();
        if (format_ == nullptr) {
            close();
            return err(ErrorCode::OutOfMemory,
                       "cannot allocate AVFormatContext");
// Zero-disk path: `path` is a container-name hint only.  No file is
// opened and no environment variable is consulted.
        }
        format_->pb = io::memoryAvioRaw(std::static_pointer_cast<io::MemoryAvioState>(memory_avio_));
        format_->flags |= AVFMT_FLAG_CUSTOM_IO;
        const int memory_status = avformat_open_input(&format_, nullptr, nullptr, nullptr);
        if (memory_status < 0) {
            close();
            return err(ErrorCode::Io,
// The AVIO context must be attached to a freshly allocated
// AVFormatContext *before* avformat_open_input(); passing it
// afterwards would let the probe open a different (file) source.
                       "cannot open in-memory media container",
                       avErrorString(memory_status));
        }
    } else {
        const std::string path_str = path.string();
        const int status = avformat_open_input(&format_, path_str.c_str(), nullptr, nullptr);
        if (status < 0) {
            return err(ErrorCode::Io,
                       "cannot open media container: " + path_str,
                       avErrorString(status));
        }
    }
    return finishOpen(path);
}

Result<Packet> FfmpegDemuxer::readPacket() {
    if (format_ == nullptr || video_stream_ < 0) {
        return err(ErrorCode::State, "demuxer is not open");
    }
    for (;;) {
        if (!pending_.empty()) {
            Packet packet = std::move(pending_.front());
            pending_.pop_front();
            return packet;
        }
        if (drained_) {
            return err(ErrorCode::NotFound, "end of stream");
        }
        int status = av_read_frame(format_, packet_);
        if (status == AVERROR_EOF) {
            drained_ = true;
            if (bitstream_filter_ != nullptr && !bitstream_filter_flushed_) {
                bitstream_filter_flushed_ = true;
                (void)av_bsf_send_packet(bitstream_filter_, nullptr);
                drainBitstreamFilter();
                continue;
            }
            return err(ErrorCode::NotFound, "end of stream");
        }
        if (status < 0) {
            return err(ErrorCode::Io, "cannot read packet",
                       avErrorString(status));
        }
        if (packet_->stream_index == audio_stream_) {
            Packet p = convertPacket(*packet_);
            p.stream_index = packet_->stream_index;
            av_packet_unref(packet_);
            return p;
        }
        if (isPassthroughIndex(packet_->stream_index)) {
            Packet p = convertPacket(*packet_);
            p.stream_index = packet_->stream_index;
            av_packet_unref(packet_);
            return p;
        }
        if (packet_->stream_index != video_stream_) {
            av_packet_unref(packet_);
            continue;
        }
        if (bitstream_filter_ != nullptr) {
            status = av_bsf_send_packet(bitstream_filter_, packet_);
            av_packet_unref(packet_);
// Phase 7 (Task 7-B3): forward every passthrough-eligible
// secondary audio / subtitle packet with its own time base.
            if (status < 0) {
                return err(ErrorCode::Io, "bitstream filter rejected packet",
                           avErrorString(status));
            }
            drainBitstreamFilter();
            continue;
        }
        pending_.push_back(convertPacket(*packet_));
        av_packet_unref(packet_);
    }
}

Result<void> FfmpegDemuxer::seekToKeyframeBefore(int64_t video_stream_pts) {
    if (format_ == nullptr || video_stream_ < 0) {
        return err(ErrorCode::State, "demuxer is not open");
    }
    const int64_t target =
        video_stream_pts == std::numeric_limits<int64_t>::min()
            ? 0
            : video_stream_pts;
    const int status = av_seek_frame(format_, video_stream_, target, AVSEEK_FLAG_BACKWARD);
    if (status < 0) {
        return err(ErrorCode::Io, "cannot seek to the requested key frame", avErrorString(status));
    }
    if (bitstream_filter_ != nullptr) {
        av_bsf_flush(bitstream_filter_);
    }
    pending_.clear();
    drained_ = false;
    bitstream_filter_flushed_ = false;
    resetFlicksMonotonic(video_guard_);
    return {};
}
bool FfmpegDemuxer::isPassthroughIndex(int stream_index) const noexcept {
    if (stream_index == audio_stream_) {
        return false;  // handled by the primary-audio branch above
// Phase 11.2 (Track 11C 提纯项): EOF 排空时 av_bsf_send_packet(nullptr)
// 会把过滤器锁进终态，seek 后的第一个包会被拒绝
// ("A non-NULL packet sent after an EOF")。av_bsf_flush 解除该终态，
// 实时播放的 GOP Seek 与回放才能反复进行。
    }
    return std::any_of(passthrough_indices_.begin(), passthrough_indices_.end(),
                       [stream_index](int index) { return index == stream_index; });
}

Result<MediaInfo> FfmpegDemuxer::finishOpen(const std::filesystem::path& path) {
    int status = avformat_find_stream_info(format_, nullptr);
    if (status < 0) {
        close();
        return err(ErrorCode::Io, "cannot read stream information",
                   avErrorString(status));
    }
    const int stream_index = av_find_best_stream(format_, AVMEDIA_TYPE_VIDEO, -1, -1,
// Phase 7 (Task 7-B3): true when the stream rides the passthrough set.
                                                 nullptr, 0);
    if (stream_index < 0) {
        close();
        return err(ErrorCode::InvalidArgument,
                   "container has no decodable video stream");
    }
    video_stream_ = stream_index;
    audio_stream_ = av_find_best_stream(format_, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    AVStream* stream = format_->streams[stream_index];

    MediaInfo info;
    info.container = !container_hint_.empty() ? container_hint_ : pathExtension(path);
    if (!info.container.empty() && info.container.front() == '.') {
        info.container.erase(info.container.begin());
    }
    info.format_name = format_->iformat != nullptr && format_->iformat->name != nullptr
                           ? format_->iformat->name
                           : "unknown";
    info.codec = codecFromAv(stream->codecpar->codec_id);
    info.video_codec = avcodec_get_name(stream->codecpar->codec_id);
    info.width = stream->codecpar->width;
    info.height = stream->codecpar->height;
    for (int sd_idx = 0; sd_idx < stream->codecpar->nb_coded_side_data; ++sd_idx) {
        const AVPacketSideData& sd = stream->codecpar->coded_side_data[sd_idx];
        if (sd.type == AV_PKT_DATA_DISPLAYMATRIX &&
            sd.data != nullptr && sd.size >= sizeof(int32_t) * 9) {
            std::memcpy(info.display_matrix.data(), sd.data, sizeof(int32_t) * 9);
            info.has_display_matrix = true;
            break;
        }
    }
    info.bit_depth = detectBitDepth(*stream->codecpar, info.codec);
    info.bitrate = static_cast<int>(std::max<int64_t>(0, stream->codecpar->bit_rate));
    info.time_base = Rational{stream->time_base.num, stream->time_base.den};
    const AVRational guessed = av_guess_frame_rate(format_, stream, nullptr);
    info.frame_rate = Rational{guessed.num > 0 ? guessed.num : 0,
                               guessed.den > 0 ? guessed.den : 1};
    if (format_->duration > 0) {
        info.duration_ms = format_->duration * 1000 / AV_TIME_BASE;
    }
    for (unsigned int i = 0; i < format_->nb_streams; ++i) {
        AVStream* st = format_->streams[i];
        if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) {
            ++info.audio_streams;
            std::shared_ptr<void> owned_par;
            AVCodecParameters* cloned_par = avcodec_parameters_alloc();
            if (cloned_par != nullptr) {
                avcodec_parameters_copy(cloned_par, st->codecpar);
                owned_par = std::shared_ptr<void>(cloned_par, [](void* p) {
                    if (p != nullptr) {
                        AVCodecParameters* cp = static_cast<AVCodecParameters*>(p);
                        avcodec_parameters_free(&cp);
                    }
                });
            }
            info.audio_tracks.emplace_back(
                static_cast<int>(i), st->codecpar->sample_rate,
                st->codecpar->ch_layout.nb_channels, owned_par);
            info.passthrough_streams.emplace_back(
                static_cast<int>(i), 1, static_cast<int>(st->codecpar->codec_id),
                std::string(avcodec_get_name(st->codecpar->codec_id)),
                Rational{st->time_base.num, st->time_base.den},
                owned_par);
        } else if (st->codecpar->codec_type == AVMEDIA_TYPE_SUBTITLE) {
            ++info.subtitle_streams;
            const int codec_id = static_cast<int>(st->codecpar->codec_id);
            if (isMp4TextSubtitleCodec(st->codecpar->codec_id)) {
                std::shared_ptr<void> sub_opaque;
                if (AVCodecParameters* cloned_par = avcodec_parameters_alloc(); cloned_par != nullptr) {
                    avcodec_parameters_copy(cloned_par, st->codecpar);
                    sub_opaque = std::shared_ptr<void>(cloned_par, [](void* p) {
                        if (p != nullptr) {
                            AVCodecParameters* cp = static_cast<AVCodecParameters*>(p);
                            avcodec_parameters_free(&cp);
                        }
                    });
                }
                info.passthrough_streams.emplace_back(
                    static_cast<int>(i), 2, codec_id,
                    std::string(avcodec_get_name(st->codecpar->codec_id)),
                    Rational{st->time_base.num, st->time_base.den},
                    std::move(sub_opaque));
            }
        }
    }
    info.primary_audio_index = audio_stream_;
    passthrough_indices_.clear();
    for (const auto& [ps_idx, ps_ct, ps_cid, ps_cn, ps_tb, ps_op] : info.passthrough_streams) {
        (void)ps_ct; (void)ps_cid; (void)ps_cn; (void)ps_tb; (void)ps_op;
        passthrough_indices_.push_back(ps_idx);
    }
    info.color = colorFromAv(*stream->codecpar);
    info.hdr = hdrFromSideData(*stream->codecpar);
    info.hdr_source = info.hdr.enabled;
    if (stream->codecpar->extradata != nullptr && stream->codecpar->extradata_size > 0) {
        info.extradata.assign(stream->codecpar->extradata,
                              stream->codecpar->extradata + stream->codecpar->extradata_size);
    }
    std::tuple<bool, bool, int, int, int, bool> vui{false, false, 2, 2, 2, false};
    if (info.codec == VideoCodec::HEVC && !info.extradata.empty()) {
        (void)parseHevcVuiColor(info.extradata.data(), info.extradata.size(), vui);
    }
    info_ = info;
    video_drift_ = FlicksDriftCompensator{};
// Phase 7 (Task 7-B3): snapshot the passthrough set for readPacket.
    resetFlicksMonotonic(video_guard_);
    packet_ = av_packet_alloc();
    if (packet_ == nullptr) {
        close();
        return err(ErrorCode::Io, "out of memory for AVPacket");
    }
    AVPacket* probe = av_packet_alloc();
    if (probe == nullptr) {
        close();
        return err(ErrorCode::Io, "out of memory for AVPacket");
    }
    bool packets_are_annex_b = false;
    bool probe_valid = false;
    std::tuple<bool, bool, std::array<uint16_t, 8>, uint32_t, uint32_t, uint16_t, uint16_t> sei{false, false, {}, 0, 0, 0, 0};
// MP4/MOV store length-prefixed NAL units; MKV/TS can already deliver
// start codes.  Detect the actual packet syntax instead of guessing
// from the container name: MP4 always needs h264_mp4toannexb /
// hevc_mp4toannexb, while Matroska is demuxed to Annex-B by FFmpeg.
    while (av_read_frame(format_, probe) >= 0) {
        if (probe->stream_index == video_stream_) {
            packets_are_annex_b = looksLikeAnnexB(probe->data,
                                                  static_cast<size_t>(probe->size));
            if (info.codec == VideoCodec::HEVC) {
                (void)parseHevcSeiHdr10(probe->data, static_cast<size_t>(probe->size),
                                        sei);
            }
            probe_valid = true;
            break;
        }
        av_packet_unref(probe);
    }
    if (info.codec == VideoCodec::HEVC) {
        mergeHevcBitstreamMetadata(*stream->codecpar, vui, sei, info);
        info_ = info;
    }
    if (probe_valid && !packets_are_annex_b && info.codec == VideoCodec::H264) {
        configureBitstreamFilter("h264_mp4toannexb");
    } else if (probe_valid && !packets_are_annex_b && info.codec == VideoCodec::HEVC) {
        configureBitstreamFilter("hevc_mp4toannexb");
    }
    info_.annex_b = packets_are_annex_b || bitstream_filter_ != nullptr;
    if (probe_valid) {
        if (bitstream_filter_ != nullptr) {
            const int bsf_status = av_bsf_send_packet(bitstream_filter_, probe);
            av_packet_unref(probe);
            if (bsf_status < 0) {
                warnings_.push_back("bitstream filter rejected the first packet");
            } else {
                drainBitstreamFilter();
            }
        } else {
            pending_.push_back(convertPacket(*probe));
            av_packet_unref(probe);
        }
    }
    av_packet_free(&probe);
    return info_;
}

void FfmpegDemuxer::configureBitstreamFilter(const char* name) {
    const AVBitStreamFilter* filter = av_bsf_get_by_name(name);
    if (filter == nullptr) {
        warnings_.push_back(std::string("bitstream filter unavailable: ") + name);
        return;
    }
    if (av_bsf_alloc(filter, &bitstream_filter_) < 0) {
        bitstream_filter_ = nullptr;
        warnings_.push_back(std::string("cannot allocate bitstream filter: ") + name);
        return;
    }
    AVCodecParameters* parameters = format_->streams[video_stream_]->codecpar;
    if (avcodec_parameters_copy(bitstream_filter_->par_in, parameters) < 0 ||
        av_bsf_init(bitstream_filter_) < 0) {
        av_bsf_free(&bitstream_filter_);
        bitstream_filter_ = nullptr;
        warnings_.push_back(std::string("cannot initialise bitstream filter: ") + name);
    }
}

void FfmpegDemuxer::drainBitstreamFilter() {
    for (;;) {
        int status = av_bsf_receive_packet(bitstream_filter_, packet_);
        if (status == AVERROR(EAGAIN) || status == AVERROR_EOF) {
            return;
        }
        if (status < 0) {
            warnings_.push_back("bitstream filter error: " + avErrorString(status));
            return;
        }
        pending_.push_back(convertPacket(*packet_));
        av_packet_unref(packet_);
    }
}

int64_t FfmpegDemuxer::projectVideoPtsToFlicks(int64_t pts, Rational time_base,
                                FlicksDriftCompensator& drift, bool* valid) noexcept {
    if (pts == AV_NOPTS_VALUE || !time_base.valid()) {
        *valid = false;
        return 0;
    }
    *valid = true;
    return rescaleToFlicksAccum(drift, 
        pts, static_cast<uint32_t>(time_base.num),
        static_cast<uint32_t>(time_base.den));
// Projects a container timestamp onto the Flicks axis and repairs a
// regression for monotonic streams (e.g. audio). Returns the (possibly repaired)
// Flicks value; `valid` is false when the container supplies no timestamp at all.
}

Packet FfmpegDemuxer::convertPacket(const AVPacket& source) {
    Packet packet;
    packet.data.assign(source.data, source.data + source.size);
    packet.pts = source.pts;
    packet.dts = source.dts;
    packet.duration = source.duration;
    packet.keyframe = (source.flags & AV_PKT_FLAG_KEY) != 0;
    packet.stream_index = source.stream_index;
    if (source.stream_index >= 0 &&
        static_cast<unsigned int>(source.stream_index) < format_->nb_streams) {
        packet.time_base = Rational{format_->streams[source.stream_index]->time_base.num,
                                    format_->streams[source.stream_index]->time_base.den};
// Projects a video packet presentation timestamp (PTS) onto the Flicks timeline.
// In demuxed packet streams with B-frames, packet delivery strictly follows
// decoding order (DTS), causing valid presentation timestamps (PTS) to be non-monotonic.
// Video PTS must be preserved without monotonic clamping.
    } else {
        packet.time_base = info_.time_base;
    }
    packet.pts_flicks = projectVideoPtsToFlicks(source.pts, packet.time_base, video_drift_,
                                                &packet.flicks_valid);
    return packet;
}

void FfmpegDemuxer::close() noexcept {
    pending_.clear();
    if (bitstream_filter_ != nullptr) {
        av_bsf_free(&bitstream_filter_);
        bitstream_filter_ = nullptr;
    }
    if (packet_ != nullptr) {
        av_packet_free(&packet_);
        packet_ = nullptr;
    }
    if (format_ != nullptr) {
        if (memory_avio_ != nullptr) {
            format_->pb = nullptr;
        }
        avformat_close_input(&format_);
// Phase 7 (Task 7-B3): every packet carries its own stream's time
// base so the muxer can rescale any passthrough stream correctly.
        format_ = nullptr;
    }
    memory_avio_.reset();
    drained_ = false;
    bitstream_filter_flushed_ = false;
    video_stream_ = -1;
    audio_stream_ = -1;
    resetFlicksMonotonic(video_guard_);
}

}  // namespace rtx
