// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Real libavformat/libavcodec demuxer and muxer.
//
// The translation unit has no conditional compilation and no degraded stub:
// libavformat, libavcodec, libavutil and libswresample are statically linked
// into rtx_core in every configuration (Gate 3.0,
// SPEC-FFMPEG-STATIC-CONSOLIDATION-20261026).  A build that cannot resolve the
// surgical static archives fails at configure time, so this file can never be
// compiled into a binary that lacks container I/O.
//
// Two source kinds are supported by the same classes:
//   * a filesystem path (production), and
//   * an in-memory buffer through rtx::io::MemoryAvioContext (hermetic tests).
//
// Every packet is also projected onto the Flicks integer timeline
// (706,305,600,000 Hz, 1001-extended) with a remainder-carrying 128-bit rescale and a strict
// monotonicity repair, so a VFR or B-frame-reordered source can never make the
// muxer's interleaver step backwards (W7-2).

#include "rtx/io.h"

#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace rtx {

std::unique_ptr<FfmpegDemuxer> makeFfmpegDemuxer() { return std::make_unique<FfmpegDemuxer>(); }

std::unique_ptr<FfmpegMuxer> makeFfmpegMuxer() { return std::make_unique<FfmpegMuxer>(); }

std::unique_ptr<FfmpegDemuxer> makeMemoryDemuxer(std::vector<uint8_t> bytes) {
    return std::make_unique<FfmpegDemuxer>(std::move(bytes), std::string{"memory"});
}

std::unique_ptr<FfmpegMuxer> makeMemoryMuxer(std::vector<uint8_t>* output,
                                             std::string container_format) {
    return std::make_unique<FfmpegMuxer>(output, std::move(container_format));
}


std::string buildSafeConcatList(const std::vector<std::filesystem::path>& inputs) {
    std::string out = "ffconcat version 1.0\n";
    for (const auto& p : inputs) {
        const auto u8 = p.u8string();
        std::string s(reinterpret_cast<const char*>(u8.data()), u8.size());
        std::string escaped;
        escaped.reserve(s.size() + 8u);
        for (char c : s) {
            if (c == '\'') escaped += "'\\''";
            else escaped.push_back(c);
        }
        out += "file '" + escaped + "'\n";
    }
    return out;
}

}  // namespace rtx
