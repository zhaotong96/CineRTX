// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Internal declarations shared by the FFmpeg container I/O translation units.
// Never included from include/.

#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <tuple>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libswresample/swresample.h>
}

#include "rtx/io.h"
#include "rtx/timestamp_guard.h"

namespace rtx {
namespace ffmpeg_detail {

// Phase 13 (Wave B-A / 79_): Zero-new-type tuple states for MP4 non-direct-copy audio (SwrContext+AVAudioFifo->AAC-LC)
// and text subtitle (SRT/ASS/SSA/WEBVTT -> mov_text) transcoding.
// AudioTranscodeState: (dec_ctx, enc_ctx, swr_ctx, audio_fifo, next_pts_samples)
using AudioTranscodeState = std::tuple<AVCodecContext*, AVCodecContext*, SwrContext*, AVAudioFifo*, int64_t>;
// SubtitleTranscodeState: (dec_ctx, enc_ctx)
using SubtitleTranscodeState = std::tuple<AVCodecContext*, AVCodecContext*>;

using OpaqueStateOwner = std::unique_ptr<void, void (*)(void*)>;

[[nodiscard]] OpaqueStateOwner createAudioAacTranscoder(const AVCodecParameters* src_par,
                                                       AVStream* out_stream,
                                                       std::string& diag);
[[nodiscard]] OpaqueStateOwner createSubtitleMovTextTranscoder(const AVCodecParameters* src_par,
                                                               AVStream* out_stream,
                                                               std::string& diag);
int encodeAudioFifoFrames(AVFormatContext* format, AVStream* out_stream,
                          AudioTranscodeState& state, AVPacket* pkt,
                          StreamTimestampGuard& guard, bool flush_all);

[[nodiscard]] bool isMp4DirectCopyAudioCodec(AVCodecID id) noexcept;
[[nodiscard]] bool isMp4TextSubtitleCodec(AVCodecID id) noexcept;

std::string avErrorString(int error);
std::string pathExtension(const std::filesystem::path& p);

VideoCodec codecFromAv(AVCodecID id);
AVCodecID codecToAv(VideoCodec codec);
ColorDescription colorFromAv(const AVCodecParameters& parameters);
void colorToAv(const ColorDescription& color, AVCodecParameters& parameters);
Hdr10Metadata hdrFromSideData(const AVCodecParameters& parameters);
void mergeHevcBitstreamMetadata(
    const AVCodecParameters& parameters,
    const std::tuple<bool, bool, int, int, int, bool>& vui,
    const std::tuple<bool, bool, std::array<uint16_t, 8>, uint32_t, uint32_t, uint16_t, uint16_t>& sei,
    MediaInfo& info);
int detectBitDepth(const AVCodecParameters& parameters, VideoCodec codec);

}  // namespace ffmpeg_detail
}  // namespace rtx
