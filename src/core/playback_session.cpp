// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
// Phase 14 (G-5): MediaPlaybackSession::Impl flattened into MediaPlaybackSession.

#include "rtx/playback_session.h"

#include <algorithm>

#include "rtx/flicks.h"
#include "rtx/logger.h"
#include "rtx/status.h"

namespace rtx {

namespace {

int32_t shimCodec(VideoCodec codec) noexcept {
    switch (codec) {
        case VideoCodec::H264: return RTX_CODEC_H264;
        case VideoCodec::HEVC: return RTX_CODEC_HEVC;
        case VideoCodec::AV1: return RTX_CODEC_AV1;
        default: return RTX_CODEC_UNKNOWN;
    }
}

}  // namespace

void MediaPlaybackSession::fail(ErrorCode code, const std::string& message, const std::string& detail) {
    {
        std::lock_guard<std::mutex> lock(ctl_mutex);
        ctl_last_error = Error{code, message, detail};
    }
    logError(logger_, "playback: " + message + (detail.empty() ? "" : " [" + detail + "]"));
}

Result<std::unique_ptr<MediaPlaybackSession>> MediaPlaybackSession::create(
    Logger& logger, std::unique_ptr<FfmpegDemuxer> demuxer, const MediaInfo& info, VideoFrameSink sink,
    PlaybackOptions options) {
    if (!demuxer || !sink) {
        return err(ErrorCode::InvalidArgument, "playback session requires a demuxer and a sink");
    }
    if (info.codec == VideoCodec::Unknown || info.width <= 0 || info.height <= 0) {
        return err(ErrorCode::Unsupported, "playable video stream not found");
    }
    std::unique_ptr<NvidiaShim> shim(new NvidiaShim());
    std::string error;
    if (!shim->open(&error)) {
        return err(ErrorCode::DllMissing, "rtx_shim unavailable", error);
    }
    RtxDecoderConfig config{};
    config.codec = shimCodec(info.codec);
    config.width = info.width;
    config.height = info.height;
    config.bit_depth = info.bit_depth;
    config.output_format = info.bit_depth > 8 ? RTX_PIXEL_P010 : RTX_PIXEL_NV12;
    config.clock_rate = 90000;
    config.max_surfaces = 32;
    config.pool_slots = 16;
    auto& [opt_fps, opt_speed, opt_ahead, opt_dev, opt_audio, opt_null_sink, opt_gain] = options;
    (void)opt_gain;
    config.device_index = opt_dev;

    opt_speed = std::clamp(opt_speed, 0.25, 2.0);
    opt_ahead = std::clamp<uint32_t>(opt_ahead, 2, 8);
    auto session = std::unique_ptr<MediaPlaybackSession>(new MediaPlaybackSession(logger));
    MediaPlaybackSession& impl = *session;
    // Everything the workers touch must be in place before they start.
    impl.options = options;
    impl.info = info;
    impl.demuxer = std::move(demuxer);
    impl.sink = std::move(sink);
    impl.seek_scheduler = makeGopSeekScheduler(*impl.demuxer, info.time_base);
    impl.decoder_config = config;
    impl.shim = std::move(shim);
    impl.decode_capacity = std::min<uint32_t>(4u, opt_ahead);

    const Rational rate =
        info.frame_rate.valid() && info.frame_rate.num > 0 ? info.frame_rate : opt_fps;
    impl.frame_interval = std::max<int64_t>(
        1, static_cast<int64_t>(kFlicksPerSecond) * rate.den / rate.num);
    impl.drop_tolerance = dropToleranceFlicks(impl.frame_interval);
    impl.applied_speed = opt_speed;
    {
        auto& [audio_clk, anchor_tp, base_flicks, clk_speed] = impl.clock;
        (void)audio_clk; (void)anchor_tp; (void)base_flicks;
        clk_speed = opt_speed;
    }
    {
        std::lock_guard<std::mutex> lock(impl.ctl_mutex);
        impl.ctl_speed = opt_speed;
    }
#if defined(_WIN32)
    if (opt_audio && !opt_null_sink && info.primary_audio_index >= 0) {
        const AudioTrackInfo* track = nullptr;
        for (const AudioTrackInfo& candidate : info.audio_tracks) {
            const auto& [cand_idx, cand_sr, cand_ch, cand_par] = candidate; (void)cand_sr; (void)cand_ch; (void)cand_par; if (cand_idx == info.primary_audio_index) { track = &candidate; break; }
        }
        if (track != nullptr) {
            if (auto audio = WasapiAudioOutput::create(); audio.has_value()) {
                impl.audio_track = *track;
                impl.audio = std::move(audio.value());
                auto& [audio_clk, anchor_tp, base_flicks, clk_speed] = impl.clock;
                (void)anchor_tp; (void)base_flicks; (void)clk_speed;
                audio_clk = [a = impl.audio.get()]() -> std::optional<int64_t> {
                    return a->running() ? std::optional<int64_t>(a->masterFlicks()) : std::nullopt;
                };
                impl.audio->anchor(0);
            }
        }
    }
#endif

    impl.audio_worker = std::jthread([&impl](std::stop_token st) { impl.audioLoop(st); });
    impl.video_worker = std::jthread([&impl](std::stop_token st) { impl.videoLoop(st); });
    {
        std::unique_lock<std::mutex> lock(impl.ctl_mutex);
        impl.ctl_done.wait(lock, [&] { return impl.decoder_ready; });
        if (!impl.decoder) return std::unexpected(impl.ctl_last_error);
    }
    return session;
}

MediaPlaybackSession::~MediaPlaybackSession() = default;

void MediaPlaybackSession::setClockPaused(bool paused) noexcept {
    auto& [audio_clk, anchor_tp, base_flicks, clk_speed] = clock;
    (void)audio_clk;
    if (paused) {
        if (anchor_tp.has_value()) {
            base_flicks = clockNow(clock);
            anchor_tp.reset();
        }
    } else if (!anchor_tp.has_value()) {
        clockAnchor(clock, base_flicks, clk_speed);
    }
#if defined(_WIN32)
    if (audio) paused ? audio->pause() : audio->resume();
#endif
}

Result<void> MediaPlaybackSession::dispatchControl(MediaPlaybackSession& session, Request request,
                                                    int64_t target, bool resume,
                                                    const char* timeout_message) {
    std::unique_lock<std::mutex> lock(session.ctl_mutex);
    session.ctl_request = request;
    if (request == Request::Seek) {
        session.ctl_seek_target = std::max<int64_t>(0, target);
        session.ctl_resume_after_seek = (session.ctl_state == PlaybackState::Playing);
    } else {
        session.ctl_resume_after_seek = resume;
    }
    session.ctl_state = PlaybackState::Seeking;
    const uint64_t generation = ++session.ctl_seek_generation;
    session.ctl_last_error = Error{ErrorCode::Ok, {}};
    session.ctl_cv.notify_all();
    if (!session.ctl_done.wait_for(lock, std::chrono::seconds(10),
                                   [&] { return session.ctl_seek_completed >= generation; })) {
        return err(ErrorCode::Timeout, timeout_message);
    }
    if (session.ctl_last_error.code != ErrorCode::Ok) {
        return std::unexpected(session.ctl_last_error);
    }
    return {};
}

Result<void> MediaPlaybackSession::play() {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    if (ctl_state == PlaybackState::Ended) {
        ctl_request = Request::Seek;
        ctl_seek_target = 0;
        ctl_resume_after_seek = true;
        ++ctl_seek_generation;
    }
    ctl_state = PlaybackState::Playing;
    setClockPaused(ctl_hold);
    ctl_cv.notify_all();
    return {};
}

void MediaPlaybackSession::hold(bool on) noexcept {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    if (ctl_hold == on) return;
    ctl_hold = on;
    rtx::logInfo(logger_, std::format("session: hold {} state={}", on ? "on" : "off", static_cast<int>(ctl_state)));
    setClockPaused(on || ctl_state != PlaybackState::Playing);
    ctl_cv.notify_all();
}

void MediaPlaybackSession::pause() noexcept {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    ctl_state = PlaybackState::Paused;
    setClockPaused(true);
    ctl_cv.notify_all();
}

Result<void> MediaPlaybackSession::seek(int64_t target_flicks) {
    return dispatchControl(*this, Request::Seek, target_flicks, true, "playback seek timed out");
}

Result<void> MediaPlaybackSession::stepFrame(int direction) {
    return dispatchControl(*this, direction < 0 ? Request::StepBackward : Request::StepForward,
                           0, false, "playback frame step timed out");
}

void MediaPlaybackSession::setSpeed(double speed) noexcept {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    ctl_speed = clampPlaybackSpeed(speed);
    ctl_cv.notify_all();
}

void MediaPlaybackSession::setFrameInterpolation(uint32_t factor, FrameInterpolator frame_interpolator) {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    ctl_interp_factor = std::max<uint32_t>(1u, factor);
    ctl_interpolator = std::move(frame_interpolator);
    ++ctl_interp_generation;
    ctl_cv.notify_all();
}

PlaybackState MediaPlaybackSession::state() const noexcept {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    return ctl_state;
}

Error MediaPlaybackSession::lastError() const {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    return ctl_last_error;
}

int64_t MediaPlaybackSession::playheadFlicks() const noexcept {
    return playhead.load(std::memory_order_relaxed);
}

TelemetrySnapshot MediaPlaybackSession::telemetry() const noexcept {
    return telemetryRead(telemetry_bus);
}

bool MediaPlaybackSession::audioActive() const noexcept {
#if defined(_WIN32)
    return audio != nullptr;
#else
    return false;
#endif
}

}  // namespace rtx
