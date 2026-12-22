// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "playback_cli.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iostream>
#include <thread>
#include <vector>

#include "rtx/io.h"
#include "rtx/json.h"
#include "rtx/logger.h"
#include "rtx/playback_pipeline.h"
#include "rtx/string_utils.h"
#include "rtx/telemetry_bus.h"

namespace rtx {
namespace {

// Writes the readback rows (top row first) as a bottom-up 24-bit BMP.
bool writeBmp(const std::filesystem::path& path, const std::vector<uint8_t>& rows, uint32_t pitch,
              uint32_t width, uint32_t height) {
    // Each source row must fit in one ring row; a smaller pitch would overlap rows and read past `rows`.
    if (width == 0 || height == 0 ||
        static_cast<uint64_t>(pitch) < static_cast<uint64_t>(width) * 4u) {
        return false;
    }
    const uint32_t row_bytes = (width * 3u + 3u) & ~3u;
    const uint32_t image_bytes = row_bytes * height;
    const uint32_t file_bytes = 54u + image_bytes;
    std::vector<uint8_t> bmp(file_bytes, 0);
    bmp[0] = 'B';
    bmp[1] = 'M';
    const uint32_t data_offset = 54u;
    const uint32_t dib_size = 40u;
    const int32_t w_i32 = static_cast<int32_t>(width);
    const int32_t h_i32 = static_cast<int32_t>(height);
    const uint16_t planes = 1u;
    const uint16_t bpp = 24u;
    std::memcpy(&bmp[2], &file_bytes, 4);
    std::memcpy(&bmp[10], &data_offset, 4);
    std::memcpy(&bmp[14], &dib_size, 4);
    std::memcpy(&bmp[18], &w_i32, 4);
    std::memcpy(&bmp[22], &h_i32, 4);
    std::memcpy(&bmp[26], &planes, 2);
    std::memcpy(&bmp[28], &bpp, 2);
    std::memcpy(&bmp[34], &image_bytes, 4);
    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* src = rows.data() + static_cast<size_t>(height - 1u - y) * pitch;
        uint8_t* dst = bmp.data() + 54u + static_cast<size_t>(y) * row_bytes;
        for (uint32_t x = 0; x < width; ++x) {
            uint32_t px = 0;
            std::memcpy(&px, src + static_cast<size_t>(x) * 4u, 4);
            dst[x * 3u + 0u] = static_cast<uint8_t>(((px >> 20) & 0x3FFu) >> 2);
            dst[x * 3u + 1u] = static_cast<uint8_t>(((px >> 10) & 0x3FFu) >> 2);
            dst[x * 3u + 2u] = static_cast<uint8_t>((px & 0x3FFu) >> 2);
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(bmp.data()), static_cast<std::streamsize>(bmp.size()));
    return static_cast<bool>(out);
}

std::string jsonText(std::string_view text) {
    const auto dumped = rtx::json::dumpJson(rtx::json::Json(std::string(text)));
    if (!dumped) return {};
    return dumped->substr(1, dumped->size() - 2);
}

// Writes the pipeline's latest frame through a sibling temp file, so a poller never reads a partial BMP.
bool writePreviewFile(const std::filesystem::path& path, const PlaybackPipeline& pipeline) {
    std::vector<uint8_t> rows;
    uint32_t pitch = 0;
    PlaybackFrameInfo frame{};
    if (!pipeline.readbackLatest(rows, pitch, frame)) return false;
    const auto [frame_w, frame_h, frame_pq, frame_nits] = frame;
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    if (!writeBmp(tmp, rows, pitch, frame_w, frame_h)) return false;
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    return !ec;
}

}  // namespace

int runPlaybackOnce(const std::filesystem::path& media, const PlayerEnhancement& gears, int seconds,
                    const std::filesystem::path& snapshot, const std::filesystem::path& preview,
                    const std::filesystem::path& output, bool json, Logger& logger) {
    auto demuxer = makeFfmpegDemuxer();
    if (!demuxer) {
        logError(logger, "playback: demuxer unavailable");
        return 1;
    }
    auto info = demuxer->open(media);
    if (!info.has_value()) {
        logError(logger, "playback: demuxer open failed: " + info.error().toString());
        return 1;
    }
    auto pipeline_result = PlaybackPipeline::create(logger, info.value(), {}, gears, /*headless=*/true);
    if (!pipeline_result.has_value()) {
        logError(logger, "playback: NVIDIA playback pipeline unavailable: " + pipeline_result.error().toString());
        return 1;
    }
    auto pipeline = std::move(pipeline_result.value());
    pipeline->setOutput(output);
    PlaybackOptions options = defaultPlaybackOptions();
    auto& [o_fps, o_spd, o_ah, o_dev, o_aud, o_null, o_gain] = options;
    (void)o_spd; (void)o_ah; (void)o_dev; (void)o_null; (void)o_gain;
    if (info.value().frame_rate.valid() && info.value().frame_rate.num > 0) {
        o_fps = info.value().frame_rate;
    }
    o_aud = false;
    auto session = MediaPlaybackSession::create(logger, std::move(demuxer), info.value(), pipeline->sink(), options);
    if (!session.has_value()) {
        logError(logger, "playback: session create failed: " + session.error().toString());
        return 1;
    }
    pipeline->setHold([player = session.value().get()](bool on) { player->hold(on); });
    pipeline->setSessionId(session.value()->sessionId());
    const uint32_t factor = PlaybackPipeline::interpolationFactor(gears, info.value());
    if (factor > 1u) session.value()->setFrameInterpolation(factor, pipeline->interpolator());
    (void)session.value()->play();

    const int duration = std::max(1, seconds);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(duration);
    while (std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    session.value()->pause();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const Error session_error = session.value()->lastError();
    // The readback contract allows borrowing/reading only while paused: dump the preview after pause.
    if (!preview.empty()) (void)writePreviewFile(preview, *pipeline);

    const TelemetrySnapshot telemetry = session.value()->telemetry();
    const uint64_t rendered = telemetryU64(telemetry, TelemetrySlot::FramesRendered);
    const uint64_t dropped = telemetryU64(telemetry, TelemetrySlot::FramesDropped);
    const uint64_t present_dropped = telemetryU64(telemetry, TelemetrySlot::FramesPresentDropped);
    const uint64_t interp_scene = telemetryU64(telemetry, TelemetrySlot::InterpSceneBoundary);
    const uint64_t interp_bypass = telemetryU64(telemetry, TelemetrySlot::InterpCapabilityBypass);
    const uint64_t interp_drop = telemetryU64(telemetry, TelemetrySlot::InterpRecoverableDrop);
    const double measured_fps = telemetryU32(telemetry, TelemetrySlot::CurrentFpsX100) / 100.0;
    const uint64_t presented = pipeline->framesPresented();
    const uint64_t interpolated = pipeline->framesInterpolated();
    const uint64_t failed = pipeline->framesFailed();
    const double presented_fps = static_cast<double>(presented) / static_cast<double>(duration);
    const PlayerEnhancement applied = pipeline->applied();
    const int32_t requested_peak = playerBridgePeakNits(gears, pipeline->displayPeakNits());
    const std::string note = pipeline->note();
    PlaybackFrameInfo frame{};
    std::vector<uint8_t> rows;
    uint32_t pitch = 0;
    const bool have_frame = pipeline->readbackLatest(rows, pitch, frame);
    const auto [frame_w, frame_h, frame_pq, frame_nits] = frame;
    if (!snapshot.empty()) {
        if (!have_frame || !writeBmp(snapshot, rows, pitch, frame_w, frame_h)) {
            logError(logger, "playback: snapshot not written: " + snapshot.string());
        }
    }

    if (json) {
        std::cout << std::format(
            "{{\"durationSeconds\": {}, \"requested\": {{\"vsrScale\": \"{}\", \"vsrQuality\": {}, \"truehdr\": {}, "
            "\"interp\": \"{}\", \"interpFactor\": {}, \"peakNits\": {}}}, "
            "\"applied\": {{\"vsrScale\": \"{}\", \"truehdr\": {}, \"interp\": \"{}\"}}, "
            "\"outputWidth\": {}, \"outputHeight\": {}, \"pq\": {}, \"maxNits\": {}, "
            "\"presented\": {}, \"presentedPerSecond\": {:.2f}, \"interpolated\": {}, \"failed\": {}, "
            "\"telemetryRendered\": {}, \"telemetryDropped\": {}, \"telemetryPresentDropped\": {}, "
            "\"interpSceneBoundary\": {}, \"interpCapabilityBypass\": {}, \"interpRecoverableDrop\": {}, "
            "\"measuredFps\": {:.2f}, \"note\": \"{}\"}}\n",
            duration, playerVsrScaleToken(gears.vsr_scale), gears.vsr_quality, gears.truehdr ? "true" : "false",
            playerInterpToken(gears.interp), gears.interp_factor, requested_peak,
            playerVsrScaleToken(applied.vsr_scale), applied.truehdr ? "true" : "false",
            playerInterpToken(applied.interp), have_frame ? frame_w : 0u, have_frame ? frame_h : 0u,
            frame_pq ? "true" : "false", frame_nits, presented, presented_fps, interpolated, failed, rendered,
            dropped, present_dropped, interp_scene, interp_bypass, interp_drop, measured_fps, jsonText(note));
    } else {
        std::cout << std::format(
            "duration: {} s\nrequested: vsr={} quality={} truehdr={} interp={} factor={}\n"
            "applied: vsr={} truehdr={} interp={}\noutput: {}x{} pq={} maxNits={:.0f}\n"
            "presented: {} ({:.2f}/s) interpolated: {} failed: {}\n"
            "telemetry: rendered={} dropped={} presentDropped={} interpScene={} interpBypass={} interpDrop={} "
            "measuredFps={:.2f}\n",
            duration, playerVsrScaleToken(gears.vsr_scale), gears.vsr_quality, gears.truehdr,
            playerInterpToken(gears.interp), gears.interp_factor, playerVsrScaleToken(applied.vsr_scale),
            applied.truehdr, playerInterpToken(applied.interp), have_frame ? frame_w : 0u,
            have_frame ? frame_h : 0u, frame_pq, frame_nits, presented, presented_fps, interpolated, failed,
            rendered, dropped, present_dropped, interp_scene, interp_bypass, interp_drop, measured_fps);
        if (!note.empty()) std::cout << "note: " << note << "\n";
    }
    std::cout << std::flush;
    // The session drives the pipeline's sink, so it must be destroyed before the pipeline.
    session.value().reset();
    const Result<void> output_closed = pipeline->closeOutput();
    pipeline.reset();
    if (session_error.code != ErrorCode::Ok) {
        logError(logger, "playback: session failed: " + session_error.toString());
        return 1;
    }
    if (!output_closed.has_value()) {
        logError(logger, "playback: output finalise failed: " + output_closed.error().toString());
        return 1;
    }
    return 0;
}

}  // namespace rtx
