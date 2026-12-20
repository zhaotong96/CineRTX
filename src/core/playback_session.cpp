// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
// Phase 14 (G-5): MediaPlaybackSession::Impl flattened into MediaPlaybackSession.

#include "rtx/playback_session.h"

#include <algorithm>
#include <atomic>
#include <format>

#include "rtx/flicks.h"
#include "rtx/logger.h"
#include "rtx/status.h"
#include "rtx/time_model.h"

#include "hw_transcode_internal.h"

namespace rtx {

namespace {

// Stable wire names of PlaybackState: the transition event carries them, so a
// filter never depends on the numeric enumerator values.
const char* playbackStateName(PlaybackState state) noexcept {
    switch (state) {
        case PlaybackState::Idle: return "Idle";
        case PlaybackState::Playing: return "Playing";
        case PlaybackState::Paused: return "Paused";
        case PlaybackState::Seeking: return "Seeking";
        case PlaybackState::Ended: return "Ended";
        case PlaybackState::Failed: return "Failed";
    }
    return "Unknown";
}

[[nodiscard]] int64_t steadyMs() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace

uint64_t MediaPlaybackSession::nextSessionId() noexcept {
    // Function-local counter: the only mutable process state this file owns.
    static std::atomic<uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}

// One playback.transition line per real state change (doc 13 §5.2).
void MediaPlaybackSession::logTransition(PlaybackState from, PlaybackState to, const char* reason,
                                         uint64_t generation, ErrorCode code) noexcept {
    if (from == to) return;
    const std::thread::id self = std::this_thread::get_id();
    const char* role = self == video_worker.get_id() ? "video"
                     : (self == audio_worker.get_id() ? "audio" : "control");
    logEvent(logger_, "playback.transition",
             "sid={} thr={} from={} to={} reason={} sgen={} err={}",
             sid_, role, playbackStateName(from), playbackStateName(to), reason, generation,
             errorCodeName(code));
}

void MediaPlaybackSession::recordCommand(const char* name, PlaybackState from, PlaybackState to,
                                         bool hold) noexcept {
    const std::size_t index = cmd_ring_next_++ % kCommandRingSize;
    cmd_ring_ms_[index] = steadyMs();
    cmd_ring_name_[index] = name;
    cmd_ring_from_[index] = static_cast<uint8_t>(from);
    cmd_ring_to_[index] = static_cast<uint8_t>(to);
    cmd_ring_hold_[index] = hold ? 1u : 0u;
}

void MediaPlaybackSession::fail(ErrorCode code, const std::string& message, const std::string& detail) {
    PlaybackState from = PlaybackState::Idle;
    uint64_t generation = 0;
    uint64_t fails = 0;
    {
        std::lock_guard<std::mutex> lock(ctl_mutex);
        from = ctl_state;
        generation = ctl_seek_generation;
        fails = ++fail_count;
        ctl_last_error = Error{code, message, detail};
        ctl_state = PlaybackState::Failed;
    }
    const std::string text = detail.empty() ? message : message + " [" + detail + "]";
    logError(logger_, std::format(
        "ev=playback.fail sid={} stage=session err={} n={} first={} detail=\"{}\"",
        sid_, errorCodeName(code), fails, fails == 1 ? 1 : 0, logEventText(text)));
    logTransition(from, PlaybackState::Failed, "fatal", generation, code);
    ctl_cv.notify_all();
    ctl_done.notify_all();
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
    config.clock_rate = kClockRate90k;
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
                                                    int64_t target, const char* timeout_message) {
    std::unique_lock<std::mutex> lock(session.ctl_mutex);
    if (session.ctl_state == PlaybackState::Failed) {
        return std::unexpected(session.ctl_last_error);
    }
    const PlaybackState from = session.ctl_state;
    // A newer request supersedes an older one; the older waiter must not receive the newer result.
    if (session.ctl_seek_completed < session.ctl_seek_generation) {
        session.ctl_seek_superseded = session.ctl_seek_generation;
    }
    session.ctl_request = request;
    if (request == Request::Seek) {
        session.ctl_seek_target = std::max<int64_t>(0, target);
    } else {
        // A step is a paused operation; a later play() still wins through ctl_desired_state.
        session.ctl_desired_state = PlaybackState::Paused;
    }
    session.ctl_state = PlaybackState::Seeking;
    session.recordCommand(request == Request::Seek ? "seek" : "step", from, PlaybackState::Seeking,
                          session.ctl_hold);
    const uint64_t generation = ++session.ctl_seek_generation;
    session.logTransition(from, PlaybackState::Seeking, request == Request::Seek ? "seek" : "step",
                          generation, session.ctl_last_error.code);
    session.ctl_cv.notify_all();
    if (!session.ctl_done.wait_for(lock, std::chrono::seconds(10), [&] {
            return session.ctl_seek_completed == generation ||
                   session.ctl_seek_superseded >= generation ||
                   session.ctl_state == PlaybackState::Failed;
        })) {
        return err(ErrorCode::Timeout, timeout_message);
    }
    if (session.ctl_seek_superseded >= generation) {
        return err(ErrorCode::State, "playback request superseded by a newer one");
    }
    if (session.ctl_last_error.code != ErrorCode::Ok) {
        return std::unexpected(session.ctl_last_error);
    }
    return {};
}

// Non-blocking control for UI threads: post and return. The GUI observes completion through state()/lastError().
void MediaPlaybackSession::postControl(Request request, int64_t target) noexcept {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    if (ctl_state == PlaybackState::Failed) return;
    if (ctl_seek_completed < ctl_seek_generation) {
        ctl_seek_superseded = ctl_seek_generation;
    }
    ctl_request = request;
    if (request == Request::Seek) {
        ctl_seek_target = std::max<int64_t>(0, target);
    } else {
        ctl_desired_state = PlaybackState::Paused;
    }
    const PlaybackState from = ctl_state;
    ctl_state = PlaybackState::Seeking;
    recordCommand(request == Request::Seek ? "seek-post" : "step-post", from, PlaybackState::Seeking,
                  ctl_hold);
    const uint64_t generation = ++ctl_seek_generation;
    logTransition(from, PlaybackState::Seeking, request == Request::Seek ? "seek-posted" : "step-posted",
                  generation, ctl_last_error.code);
    ctl_cv.notify_all();
}

Result<void> MediaPlaybackSession::play() {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    if (ctl_state == PlaybackState::Failed) {
        return std::unexpected(ctl_last_error);
    }
    const PlaybackState from = ctl_state;
    ctl_desired_state = PlaybackState::Playing;
    if (ctl_state == PlaybackState::Ended) {
        ctl_request = Request::Seek;
        ctl_seek_target = 0;
        ++ctl_seek_generation;
    }
    if (ctl_state != PlaybackState::Seeking) {
        ctl_state = PlaybackState::Playing;
    }
    logTransition(from, ctl_state, "play", ctl_seek_generation, ctl_last_error.code);
    recordCommand("play", from, ctl_state, ctl_hold);
    setClockPaused(ctl_hold);
    ctl_cv.notify_all();
    return {};
}

void MediaPlaybackSession::hold(bool on) noexcept {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    if (ctl_hold == on) return;
    ctl_hold = on;
    recordCommand(on ? "hold on" : "hold off", ctl_state, ctl_state, on);
    rtx::logInfo(logger_, std::format("session: hold {} state={}", on ? "on" : "off", static_cast<int>(ctl_state)));
    setClockPaused(on || ctl_state != PlaybackState::Playing);
    ctl_cv.notify_all();
}

void MediaPlaybackSession::pause() noexcept {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    if (ctl_state == PlaybackState::Failed) return;
    const PlaybackState from = ctl_state;
    ctl_desired_state = PlaybackState::Paused;
    if (ctl_state != PlaybackState::Seeking) {
        ctl_state = PlaybackState::Paused;
    }
    logTransition(from, ctl_state, "pause", ctl_seek_generation, ctl_last_error.code);
    recordCommand("pause", from, ctl_state, ctl_hold);
    setClockPaused(true);
    ctl_cv.notify_all();
}

Result<void> MediaPlaybackSession::seek(int64_t target_flicks) {
    return dispatchControl(*this, Request::Seek, target_flicks, "playback seek timed out");
}

Result<void> MediaPlaybackSession::stepFrame(int direction) {
    return dispatchControl(*this, direction < 0 ? Request::StepBackward : Request::StepForward,
                           0, "playback frame step timed out");
}

void MediaPlaybackSession::requestSeek(int64_t target_flicks) noexcept {
    postControl(Request::Seek, target_flicks);
}

void MediaPlaybackSession::requestStep(int direction) noexcept {
    postControl(direction < 0 ? Request::StepBackward : Request::StepForward, 0);
}

void MediaPlaybackSession::setSpeed(double speed) noexcept {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    ctl_speed = clampPlaybackSpeed(speed);
    recordCommand("setSpeed", ctl_state, ctl_state, ctl_hold);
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
