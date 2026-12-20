// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
// Phase 12 (Wave 12.2-B2): eliminated all indexed tuple accessors in favor
// of structured bindings and flattened ctl_* control-plane fields.
// Phase 14 (G-5): MediaPlaybackSession::Impl flattened into MediaPlaybackSession.

#include "rtx/playback_session.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <string_view>
#include <thread>
#include <utility>

#include "rtx/flicks.h"
#include "rtx/logger.h"
#include "rtx/rational.h"
#include "rtx/time_model.h"

namespace rtx {

std::atomic<const char*> g_playback_stage{""};

namespace {

[[nodiscard]] int64_t toClock90k(int64_t pts, Rational time_base) noexcept {
    if (pts == std::numeric_limits<int64_t>::min() || !time_base.valid()) {
        return std::numeric_limits<int64_t>::min();
    }
    return rescaleQ(pts, time_base, kTimeBase90k);
}

[[nodiscard]] int64_t steadyMs() noexcept {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace

Result<void> MediaPlaybackSession::recreateDecoder() {
    RtxDecoder* raw = nullptr;
    const RtxResult created = shim->decoderCreate(&decoder_config, &raw);
    if (created != RTX_OK) {
        return err(ErrorCode::Unsupported, "nvdec decoder creation failed",
                   std::to_string(static_cast<int>(created)));
    }
    decoder = DecoderPtr(raw, [sh = shim.get()](RtxDecoder* d) { sh->decoderDestroy(d); });
    return {};
}

void MediaPlaybackSession::releaseAll() noexcept {
    while (!decode_queue.empty()) {
        const auto& [frame, deadline_flicks, retire_fence] = decode_queue.front();
        (void)deadline_flicks; (void)retire_fence;
        shim->decoderReleaseFrame(decoder.get(), frame.slot_index);
        decode_queue.pop_front();
    }
    front_presented = false;
    front_synth_queued = false;
}

void MediaPlaybackSession::retirePresented() noexcept {
    if (!front_presented || decode_queue.empty()) return;
    const auto& [frame, deadline_flicks, retire_fence] = decode_queue.front();
    (void)deadline_flicks;
    if (sinkCompletedFence() < retire_fence) return;
    shim->decoderReleaseFrame(decoder.get(), frame.slot_index);
    decode_queue.pop_front();
    front_presented = false;
    front_synth_queued = false;
}

void MediaPlaybackSession::drainDecoder() {
    for (;;) {
        if (decode_queue.size() >= decode_capacity || !decoder) return;
        RtxFrameDesc frame{};
        g_playback_stage.store("decoder.receive");
        const auto receive_started = std::chrono::steady_clock::now();
        const RtxResult result = shim->decoderReceive(decoder.get(), &frame);
        stage_dec_ms += std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - receive_started).count();
        if (result == RTX_ERR_NOT_FOUND) return;
        if (result != RTX_OK) {
            if (!(decoder_exhausted && result == RTX_ERR_IO)) {
                fail(ErrorCode::Io, "nvdec receive failed", shim->decoderLastError(decoder.get()));
            }
            return;
        }
        ++frames_decoded;
        const int64_t flicks = absoluteTimestampToFlicks(frame.pts, kTimeBase90k);
        if (!gopSeekAccepting(seek_scheduler, flicks) || !pushDecodeSlot(decode_queue, decode_capacity, frame, flicks)) {
            shim->decoderReleaseFrame(decoder.get(), frame.slot_index);
            if (decode_queue.size() >= decode_capacity) return;
        }
    }
}

void MediaPlaybackSession::fillQueue(std::stop_token stop) {
    while (decode_queue.size() < decode_capacity && !end_of_stream && !decoder_exhausted && decoder) {
        if (stop.stop_requested()) return;
        {
            std::lock_guard<std::mutex> lock(ctl_mutex);
            if (ctl_request != Request::None) return;
        }
        g_playback_stage.store("demux.readPacket");
        Result<Packet> packet = demuxer->readPacket();
        if (!packet.has_value()) {
            if (packet.error().code == ErrorCode::NotFound) {
                end_of_stream = true;
                break;
            }
            fail(packet.error().code, packet.error().message, packet.error().detail);
            return;
        }
        const bool is_audio = info.primary_audio_index >= 0 &&
                              packet.value().stream_index == info.primary_audio_index;
        const bool is_passthrough =
            is_audio ||
            std::any_of(info.passthrough_streams.begin(), info.passthrough_streams.end(),
                        [&](const PassthroughStreamInfo& s) {
                            const auto& [idx, ct, cid, cn, tb, op] = s; (void)ct; (void)cid; (void)cn; (void)tb; (void)op; return idx == packet.value().stream_index;
                        });
        if (is_passthrough) {
#if defined(_WIN32)
            if (is_audio && audio_ready.load(std::memory_order_acquire)) {
                // audioLoop drains the queue only while the device runs, so a pause or seek that
                // lands during this wait must release it: otherwise the pending seek never reaches videoLoop.
                std::unique_lock<std::mutex> alock(audio_queue_mutex);
                while (audio_queue.size() >= kAudioQueueCapacity && !stop.stop_requested()) {
                    alock.unlock();
                    bool consumer_paused = false;
                    {
                        std::lock_guard<std::mutex> lock(ctl_mutex);
                        consumer_paused = ctl_state != PlaybackState::Playing;
                    }
                    alock.lock();
                    if (consumer_paused) break;
                    audio_queue_space.wait_for(alock, stop, std::chrono::milliseconds(10), [&] {
                        return audio_queue.size() < kAudioQueueCapacity;
                    });
                }
                if (!stop.stop_requested()) {
                    audio_queue.emplace_back(epoch, std::move(packet.value()));
                    alock.unlock();
                    audio_queue_ready.notify_one();
                }
            }
#endif
            continue;
        }
        const Packet& video = packet.value();
        int64_t pts90k = toClock90k(video.pts, video.time_base);
        if (pts90k == std::numeric_limits<int64_t>::min()) {
            pts90k = last_video_pts90k == std::numeric_limits<int64_t>::min()
                         ? 0
                         : last_video_pts90k + frame_interval * 90000 / static_cast<int64_t>(kFlicksPerSecond);
        }
        last_video_pts90k = pts90k;
        int64_t dts90k = toClock90k(video.dts, video.time_base);
        if (dts90k == std::numeric_limits<int64_t>::min()) dts90k = pts90k;
        const auto submit_started = std::chrono::steady_clock::now();
        const RtxResult submitted =
            shim->decoderSubmit(decoder.get(), video.data.data(), video.data.size(), pts90k, dts90k,
                                video.keyframe ? 1 : 0);
        stage_dec_ms += std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - submit_started).count();
        if (submitted != RTX_OK) {
            fail(ErrorCode::Io, "nvdec submit failed", shim->decoderLastError(decoder.get()));
            return;
        }
        drainDecoder();
    }
    if (end_of_stream && decoder) {
        if (!decoder_exhausted) {
            decoder_exhausted = true;
            shim->decoderFlush(decoder.get());
        }
        drainDecoder();
    }
}

void MediaPlaybackSession::presentFront(bool allow_interpolation) {
    if (decode_queue.empty()) return;
    auto& [frame, deadline_flicks, retire_fence] = decode_queue.front();
    retire_fence = ++retire_sequence;
    const auto present_started = std::chrono::steady_clock::now();
    Result<PresentDisposition> presented = sink->presentFrame(frame, deadline_flicks, retire_fence);
    stage_pres_ms += std::chrono::duration<double, std::milli>(
                         std::chrono::steady_clock::now() - present_started).count();
    if (!presented.has_value()) {
        fail(presented.error().code, presented.error().message, presented.error().detail);
        shim->decoderReleaseFrame(decoder.get(), frame.slot_index);
        decode_queue.pop_front();
        return;
    }
    if (*presented == PresentDisposition::DroppedRecoverable) {
        if (frames_present_dropped++ == 0) {
            rtx::logInfo(logger_, "playback: presenter dropped a frame; not counted as rendered");
        }
        shim->decoderReleaseFrame(decoder.get(), frame.slot_index);
        decode_queue.pop_front();
        front_synth_queued = false;
        return;
    }
    playhead.store(deadline_flicks, std::memory_order_relaxed);
    ++frames_rendered;
    ++fps_window_frames;
    front_presented = true;
    if (allow_interpolation) queueInterpolatedFrames();
    retirePresented();
}

void MediaPlaybackSession::queueInterpolatedFrames() {
    if (interp_factor <= 1u || !interpolator || decode_queue.size() < 2) return;
    const auto& [prev, prev_deadline, prev_fence] = decode_queue[0];
    const auto& [next, next_deadline, next_fence] = decode_queue[1];
    (void)prev_fence; (void)next_fence;
    const int64_t span = next_deadline - prev_deadline;
    if (span <= 0) return;
    synth_out.resize(interp_factor - 1u);
    const auto interp_started = std::chrono::steady_clock::now();
    const std::expected<uint32_t, FrameOutcome> produced =
        interpolator(prev, next, interp_factor, synth_out);
    stage_interp_ms += std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - interp_started).count();
    if (!produced.has_value()) {
        noteInterpOutcome(produced.error());
        return;
    }
    if (*produced < 2u) return;
    stage_interp_frames += *produced - 1u;
    front_synth_queued = true;
    for (uint32_t j = 1; j < *produced; ++j) {
        const int64_t deadline = prev_deadline + span * static_cast<int64_t>(j) / static_cast<int64_t>(*produced);
        synth_queue.emplace_back(synth_out[j - 1u], deadline, 0ULL);
    }
}

// Counts the reason an interpolation request produced nothing and logs the first occurrence of each.
// A fatal engine result (device lost) stops the session through fail().
void MediaPlaybackSession::noteInterpOutcome(FrameOutcome outcome) {
    switch (outcome) {
        case FrameOutcome::Produced:
        case FrameOutcome::Cancelled:
            return;
        case FrameOutcome::SceneBoundary:
            if (interp_scene_boundaries++ == 0) {
                logEvent(logger_, "playback.fail", "sid={} stage=interp err=SceneBoundary n=1 first=1",
                         sid_);
            }
            return;
        case FrameOutcome::CapabilityBypass:
            if (interp_capability_bypasses++ == 0) {
                logEvent(logger_, "playback.fail", "sid={} stage=interp err=CapabilityBypass n=1 first=1",
                         sid_);
            }
            return;
        case FrameOutcome::RecoverableDrop:
            if (interp_recoverable_drops++ == 0) {
                logEvent(logger_, "playback.fail", "sid={} stage=interp err=RecoverableDrop n=1 first=1",
                         sid_);
            }
            return;
        case FrameOutcome::Fatal:
            fail(ErrorCode::DeviceLost, "playback interpolation lost the device");
            return;
    }
}

void MediaPlaybackSession::presentNextSynth() {
    auto& [frame, deadline_flicks, retire_fence] = synth_queue.front();
    (void)retire_fence;
    const auto present_started = std::chrono::steady_clock::now();
    Result<PresentDisposition> presented = sink->presentFrame(frame, deadline_flicks, ++retire_sequence);
    stage_pres_ms += std::chrono::duration<double, std::milli>(
                         std::chrono::steady_clock::now() - present_started).count();
    synth_queue.pop_front();
    if (!presented.has_value()) {
        fail(presented.error().code, presented.error().message, presented.error().detail);
        return;
    }
    if (*presented == PresentDisposition::DroppedRecoverable) {
        if (frames_present_dropped++ == 0) {
            rtx::logInfo(logger_, "playback: presenter dropped a frame; not counted as rendered");
        }
        return;
    }
    playhead.store(deadline_flicks, std::memory_order_relaxed);
    ++frames_rendered;
    ++fps_window_frames;
}

void MediaPlaybackSession::presentSynth(std::stop_token stop) {
    auto& [frame, deadline_flicks, retire_fence] = synth_queue.front();
    (void)frame; (void)retire_fence;
    int64_t now = 0;
    {
        // The clock state is written by the control thread under ctl_mutex; read it consistently.
        std::lock_guard<std::mutex> lock(ctl_mutex);
        now = clockNow(clock).count();
    }
    FrameVerdict verdict = classifyFrameDeadline(deadline_flicks, now, drop_tolerance);
    if (verdict == FrameVerdict::Drop && !(synth_queue.size() >= 2 && std::get<1>(synth_queue[1]) <= now)) {
        verdict = FrameVerdict::Present;
    }
    switch (verdict) {
        case FrameVerdict::Drop:
            synth_queue.pop_front();
            ++frames_dropped;
            break;
        case FrameVerdict::Wait: {
            const int64_t wait_flicks = waitDurationFlicks(deadline_flicks, now);
            if (wait_flicks > kFlicksPerSecond / 2) {
                rtx::logInfo(logger_, std::format("session: synth wait {} ms", wait_flicks * 1000 / static_cast<int64_t>(kFlicksPerSecond)));
            }
            waitFor(stop, wait_flicks);
            break;
        }
        case FrameVerdict::Present:
            presentNextSynth();
            break;
    }
}

// Fast path only: an interpolation-gear change drops queued synthetic frames early. This is not the safety
// guarantee: a bridge rebuild need not bump this generation (the auto-gear governor), so the pipeline's present
// boundary rejects frames whose producing bridge generation is no longer active.
void MediaPlaybackSession::applyPendingInterpolation() {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    if (ctl_interp_generation == applied_interp_generation) return;
    applied_interp_generation = ctl_interp_generation;
    interp_factor = ctl_interp_factor;
    interpolator = std::move(ctl_interpolator);
    synth_queue.clear();
    front_synth_queued = false;
}

// Paused frame step. Interpolation on: each step shows the next synthetic frame between the presented source
// frame and the next source frame, then the next source frame. Interpolation off: shows the next source frame.
// The clock is paused, so no deadline is checked.
Result<void> MediaPlaybackSession::stepForwardFrame(std::stop_token stop) {
    applyPendingInterpolation();
    if (!synth_queue.empty()) {
        presentNextSynth();
        return {};
    }
    if (interp_factor > 1u && front_presented && !front_synth_queued) {
        queueInterpolatedFrames();
        if (!synth_queue.empty()) {
            presentNextSynth();
            return {};
        }
    }
    resetTemporalBuffers();
    retirePresented();
    // The step must not silently drop: wait for the sink to release the presented source frame.
    // The deadline stays below the control dispatcher's 10 s timeout.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (front_presented && !decode_queue.empty() && !stop.stop_requested()) {
        {
            std::lock_guard<std::mutex> lock(ctl_mutex);
            if (ctl_request != Request::None) return {};
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return err(ErrorCode::Timeout, "paused step: the sink did not release the presented frame");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        retirePresented();
    }
    if (stop.stop_requested()) return {};
    fillQueue(stop);
    if (!decode_queue.empty() && !front_presented) presentFront(interp_factor > 1u);
    return {};
}


void MediaPlaybackSession::publishTelemetry() {
    const auto now = std::chrono::steady_clock::now();
    const double window_s = std::chrono::duration<double>(now - fps_window).count();
    if (window_s >= 1.0) {
        measured_fps_x100 = static_cast<uint32_t>(
            std::lround(static_cast<double>(fps_window_frames) * 100.0 / window_s));
        fps_window = now;
        fps_window_frames = 0;
    }
    const int64_t position = playhead.load(std::memory_order_relaxed);
    int64_t audio_flicks = position;
#if defined(_WIN32)
    if (audio && audio->running()) audio_flicks = audio->masterFlicks();
#endif
    TelemetrySnapshot snapshot{};
    telemetrySetU64(snapshot, TelemetrySlot::FramesDecoded, frames_decoded);
    telemetrySetU64(snapshot, TelemetrySlot::FramesRendered, frames_rendered);
    telemetrySetU64(snapshot, TelemetrySlot::FramesDropped, frames_dropped);
    telemetrySetU64(snapshot, TelemetrySlot::FramesPresentDropped, frames_present_dropped);
    telemetrySetU64(snapshot, TelemetrySlot::InterpSceneBoundary, interp_scene_boundaries);
    telemetrySetU64(snapshot, TelemetrySlot::InterpCapabilityBypass, interp_capability_bypasses);
    telemetrySetU64(snapshot, TelemetrySlot::InterpRecoverableDrop, interp_recoverable_drops);
    const auto& [o_fps, o_spd, o_ah, o_dev, o_aud, o_null_sink, o_gain] = options;
    (void)o_null_sink; (void)o_gain;
    (void)o_fps; (void)o_spd; (void)o_ah; (void)o_dev; (void)o_aud;
    telemetrySetU64(snapshot, TelemetrySlot::SequenceEpoch, epoch);
    telemetrySetI64(snapshot, TelemetrySlot::PlayheadFlicks, position);
    telemetrySetU32(snapshot, TelemetrySlot::CurrentFpsX100, measured_fps_x100);
    const int64_t av_drift_us = static_cast<int64_t>(
        static_cast<double>(audio_flicks - position) * 1.0e6 / static_cast<double>(kFlicksPerSecond));
    telemetrySetI64(snapshot, TelemetrySlot::AvDriftUs, av_drift_us);
    telemetryPublish(telemetry_bus, snapshot);
}

void MediaPlaybackSession::waitFor(std::stop_token stop, int64_t flicks) {
    if (flicks > kFlicksPerSecond / 2) {
        rtx::logInfo(logger_, std::format("session: wait {} ms at playhead {}",
                                 flicks * 1000 / static_cast<int64_t>(kFlicksPerSecond),
                                 playhead.load(std::memory_order_relaxed)));
    }
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        Flicks{flicks} / std::max(0.25, applied_speed));
    std::unique_lock<std::mutex> lock(ctl_mutex);
    ctl_cv.wait_for(lock, stop, ns, [&] { return ctl_request != Request::None; });
}

void MediaPlaybackSession::pumpOnce(std::stop_token stop) {
    {
        // 1 Hz playback.stage aggregate (doc 13 §5.2): one line per second on the video worker,
        // carrying per-window deltas so the line is cheap regardless of the frame rate.
        const auto now_tp = std::chrono::steady_clock::now();
        if (now_tp - stage_window >= std::chrono::seconds(1)) {
            const double win_ms =
                std::chrono::duration<double, std::milli>(now_tp - stage_window).count();
            PlaybackState st = PlaybackState::Idle;
            bool hld = false;
            int64_t now_flicks = 0;
            uint64_t fails = 0;
            {
                std::lock_guard<std::mutex> lock(ctl_mutex);
                st = ctl_state;
                hld = ctl_hold;
                now_flicks = clockNow(clock).count();
                fails = fail_count;
            }
            uint32_t aq = 0;
            {
                std::lock_guard<std::mutex> alock(audio_queue_mutex);
                aq = static_cast<uint32_t>(audio_queue.size());
            }
            const int64_t clock_delta = now_flicks - stage_clock;
            const uint64_t dec_n = frames_decoded - stage_decoded;
            const uint64_t pres_n = frames_rendered - stage_rendered;
            const uint64_t interp_n = stage_interp_frames - stage_interp;
            const uint64_t drop_n = frames_dropped + frames_present_dropped - stage_dropped;
            const uint64_t fail_n = fails - stage_fails;
            // fps is taken from this window's own presented count so it always agrees with pres_n;
            // publishTelemetry() keeps a separate window that can lag by up to a second.
            const uint32_t window_fps_x100 = static_cast<uint32_t>(
                std::lround(static_cast<double>(pres_n) * 100000.0 / win_ms));
            const char* at = g_playback_stage.load();
            const std::string_view zero_reason =
                window_fps_x100 == 0
                    ? stageZeroReason(st == PlaybackState::Playing, hld, win_ms, dec_n, pres_n,
                                      interp_n, static_cast<uint32_t>(decode_queue.size()),
                                      static_cast<uint32_t>(synth_queue.size()), front_presented,
                                      clock_delta, at == nullptr ? "" : at)
                    : std::string_view{"none"};
            logEvent(logger_, "playback.stage",
                     "sid={} igen={} win_ms={:.0f} fps={:.2f} dec_n={} dec_ms={:.1f} pres_n={} "
                     "pres_ms={:.1f} interp_n={} interp_ms={:.1f} drop_n={} fail_n={} dq={} sq={} "
                     "aq={} state={} hold={} front={} clk_d={} at={} zero_reason={}",
                     sid_, applied_interp_generation, win_ms,
                     static_cast<double>(window_fps_x100) / 100.0, dec_n, stage_dec_ms, pres_n,
                     stage_pres_ms, interp_n, stage_interp_ms, drop_n, fail_n, decode_queue.size(),
                     synth_queue.size(), aq, static_cast<int>(st), hld ? 1 : 0,
                     front_presented ? 1 : 0, clock_delta, at == nullptr ? "" : at,
                     zero_reason);
            stage_window = now_tp;
            stage_decoded = frames_decoded;
            stage_rendered = frames_rendered;
            stage_interp = stage_interp_frames;
            stage_dropped = frames_dropped + frames_present_dropped;
            stage_fails = fails;
            stage_dec_ms = 0.0;
            stage_pres_ms = 0.0;
            stage_interp_ms = 0.0;
            stage_clock = now_flicks;
        }
    }
    {
        std::lock_guard<std::mutex> lock(ctl_mutex);
        if (ctl_state == PlaybackState::Failed) return;
        if (ctl_state != PlaybackState::Playing || ctl_hold) return;
    }
    applyPendingInterpolation();
    g_playback_stage.store("pump.retire");
    retirePresented();
    if (front_presented) {
        std::this_thread::yield();
        publishTelemetry();
        return;
    }
    g_playback_stage.store("pump.fillQueue");
    fillQueue(stop);
    if (!synth_queue.empty()) {
        g_playback_stage.store("pump.presentSynth");
        presentSynth(stop);
        heartbeat_ms_.store(steadyMs(), std::memory_order_relaxed);
        publishTelemetry();
        return;
    }
    if (decode_queue.empty()) {
        if (end_of_stream && decoder_exhausted) {
            std::lock_guard<std::mutex> lock(ctl_mutex);
            const PlaybackState from = ctl_state;
            if (ctl_state == PlaybackState::Playing) ctl_state = PlaybackState::Ended;
            logTransition(from, ctl_state, "eof", ctl_seek_generation, ctl_last_error.code);
        }
        publishTelemetry();
        return;
    }
    int64_t now = 0;
    {
        // The clock state is written by the control thread under ctl_mutex; read it consistently.
        std::lock_guard<std::mutex> lock(ctl_mutex);
        now = clockNow(clock).count();
    }
    switch (classifyFrameDeadline(std::get<1>(decode_queue.front()), now, drop_tolerance)) {
        case FrameVerdict::Drop:
            // Behind schedule: skip stale frames while a newer one is already due, then show the newest due frame.
            // Showing one late frame per pump keeps playback moving instead of freezing.
            while (decode_queue.size() >= 2 && std::get<1>(decode_queue[1]) <= now) {
                shim->decoderReleaseFrame(decoder.get(), std::get<0>(decode_queue.front()).slot_index);
                decode_queue.pop_front();
                ++frames_dropped;
            }
            presentFront(true);
            heartbeat_ms_.store(steadyMs(), std::memory_order_relaxed);
            break;
        case FrameVerdict::Wait:
            g_playback_stage.store("pump.wait");
            waitFor(stop, waitDurationFlicks(std::get<1>(decode_queue.front()), now));
            break;
        case FrameVerdict::Present:
            g_playback_stage.store("pump.presentFront");
            presentFront(true);
            heartbeat_ms_.store(steadyMs(), std::memory_order_relaxed);
            break;
    }
    publishTelemetry();
}

Result<void> MediaPlaybackSession::performSeek(int64_t target_flicks, bool allow_interpolation,
                                                     std::stop_token stop) {
    if (auto located = gopSeekTo(seek_scheduler, target_flicks); !located.has_value()) return located;
    resetTemporalBuffers();
    releaseAll();
    synth_queue.clear();
    if (shim->decoderReset(decoder.get()) != RTX_OK) {
        if (auto rec = recreateDecoder(); !rec.has_value()) return rec;
    } else {
        for (;;) {
            RtxFrameDesc stale{};
            if (shim->decoderReceive(decoder.get(), &stale) != RTX_OK) break;
            shim->decoderReleaseFrame(decoder.get(), stale.slot_index);
        }
    }
    end_of_stream = false;
    decoder_exhausted = false;
    last_video_pts90k = std::numeric_limits<int64_t>::min();
    ++epoch;
    {
        std::lock_guard<std::mutex> lock(audio_queue_mutex);
        audio_queue.clear();
        audio_queue.emplace_back(epoch, Packet{});
    }
    audio_queue_ready.notify_one();
#if defined(_WIN32)
    if (audio) {
        audio->flush();
        audio->anchor(target_flicks);
    }
#endif
    {
        auto& [audio_clk, anchor_tp, base_flicks, clk_speed] = clock;
        (void)audio_clk; (void)clk_speed;
        anchor_tp = std::chrono::steady_clock::now();
        base_flicks = Flicks{target_flicks};
    }
    playhead.store(target_flicks, std::memory_order_relaxed);
    fillQueue(stop);
    applyPendingInterpolation();
    if (!decode_queue.empty()) presentFront(allow_interpolation);
    publishTelemetry();
    return {};
}

// The video worker owns completion. Only the newest generation may report: a superseded request leaves its
// waiter to observe ctl_seek_superseded. The state restored is the latest user intent, not a dispatch snapshot.
void MediaPlaybackSession::reportSeekDone(uint64_t generation) {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    if (generation != ctl_seek_generation) return;
    const PlaybackState from = ctl_state;
    ctl_seek_completed = generation;
    if (ctl_last_error.code != ErrorCode::Ok) {
        ctl_state = PlaybackState::Failed;
        setClockPaused(true);
    } else {
        ctl_state = ctl_desired_state;
        setClockPaused(ctl_hold || ctl_state != PlaybackState::Playing);
    }
    logTransition(from, ctl_state, ctl_last_error.code == ErrorCode::Ok ? "seek-done" : "seek-failed",
                  generation, ctl_last_error.code);
    ctl_done.notify_all();
}

void MediaPlaybackSession::bootstrapDecoder() {
    if (auto created = recreateDecoder(); !created.has_value()) {
        fail(created.error().code, created.error().message, created.error().detail);
    }
    std::lock_guard<std::mutex> lock(ctl_mutex);
    decoder_ready = true;
    ctl_done.notify_all();
}

void MediaPlaybackSession::videoLoop(std::stop_token stop) {
    bootstrapDecoder();
    fps_window = std::chrono::steady_clock::now();
    stage_window = fps_window;
    {
        std::lock_guard<std::mutex> lock(ctl_mutex);
        stage_clock = clockNow(clock).count();
    }
    heartbeat_ms_.store(steadyMs(), std::memory_order_relaxed);
    std::jthread watchdog([this, stop] {
        constexpr int64_t kHeartbeatStallMs = 3000;
        constexpr int64_t kLockBusyLogMs = 2000;
        bool stall_logged = false;
        bool lock_busy_logged = false;
        int64_t lock_busy_since = 0;
        while (!stop.stop_requested()) {
            for (int i = 0; i < 20 && !stop.stop_requested(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (stop.stop_requested()) break;
            const int64_t now_ms = steadyMs();
            // Never block here: a hang caused by ctl_mutex would freeze the watchdog too.
            std::unique_lock<std::mutex> lock(ctl_mutex, std::try_to_lock);
            if (!lock.owns_lock()) {
                if (lock_busy_since == 0) lock_busy_since = now_ms;
                const int64_t busy_ms = now_ms - lock_busy_since;
                if (busy_ms > kLockBusyLogMs && !lock_busy_logged) {
                    lock_busy_logged = true;
                    rtx::logInfo(logger_, std::format("watchdog: ctl_mutex busy {}ms heartbeat_age={}ms stage={}",
                                                     busy_ms, now_ms - heartbeat_ms_.load(std::memory_order_relaxed),
                                                     g_playback_stage.load()));
                }
                continue;
            }
            lock_busy_since = 0;
            lock_busy_logged = false;
            const PlaybackState state = ctl_state;
            const bool hold = ctl_hold;
            const bool playing = state == PlaybackState::Playing;
            std::array<int64_t, kCommandRingSize> ring_ms = cmd_ring_ms_;
            std::array<const char*, kCommandRingSize> ring_name = cmd_ring_name_;
            std::array<uint8_t, kCommandRingSize> ring_from = cmd_ring_from_;
            std::array<uint8_t, kCommandRingSize> ring_to = cmd_ring_to_;
            std::array<uint8_t, kCommandRingSize> ring_hold = cmd_ring_hold_;
            const std::uint32_t ring_next = cmd_ring_next_;
            lock.unlock();
            rtx::logInfo(logger_, std::format("watchdog: stage={} playhead={} state={}",
                                     g_playback_stage.load(), playhead.load(std::memory_order_relaxed),
                                     static_cast<int>(state)));
            const int64_t heartbeat = heartbeat_ms_.load(std::memory_order_relaxed);
            if (!playbackHeartbeatStalled(now_ms, heartbeat, playing, hold, kHeartbeatStallMs)) {
                stall_logged = false;
                continue;
            }
            if (stall_logged) continue;
            stall_logged = true;
            std::string commands;
            for (std::size_t n = 0; n < kCommandRingSize; ++n) {
                const std::size_t index = (ring_next + kCommandRingSize - 1 - n) % kCommandRingSize;
                if (ring_name[index] == nullptr) continue;
                commands += std::format("cmd ms={} name={} from={} to={} hold={}\n", ring_ms[index],
                                        ring_name[index], static_cast<int>(ring_from[index]),
                                        static_cast<int>(ring_to[index]), static_cast<int>(ring_hold[index]));
            }
            rtx::logEvent(logger_, "playback.hang",
                          "sid={} stalled_ms={} state={} hold={} at={}",
                          sid_, now_ms - heartbeat, static_cast<int>(state), hold ? 1 : 0,
                          g_playback_stage.load());
            if (!commands.empty()) {
                rtx::logInfo(logger_, commands);
            }
        }
    });
    for (;;) {
        Request request = Request::None;
        int64_t target = 0;
        uint64_t generation = 0;
        PlaybackState state = PlaybackState::Idle;
        {
            std::unique_lock<std::mutex> lock(ctl_mutex);
            ctl_cv.wait(lock, stop, [&] {
                return (ctl_request != Request::None || ctl_state == PlaybackState::Playing) && !ctl_hold;
            });
            if (stop.stop_requested() || !decoder) break;
            // Reset after the wait so a resume from pause does not look like a stall.
            heartbeat_ms_.store(steadyMs(), std::memory_order_relaxed);
            request = std::exchange(ctl_request, Request::None);
            target = ctl_seek_target;
            generation = ctl_seek_generation;
            state = ctl_state;
            if (ctl_speed != applied_speed) {
                applied_speed = ctl_speed;
#if defined(_WIN32)
                const bool audio_driven = audio != nullptr && audio->running();
#else
                const bool audio_driven = false;
#endif
                auto& [audio_clk, anchor_tp, base_flicks, clk_speed] = clock;
                (void)audio_clk; (void)base_flicks;
                if (anchor_tp.has_value() && !audio_driven) {
                    clockAnchor(clock, clockNow(clock), applied_speed);
                } else {
                    clk_speed = applied_speed;
                }
            }
        }
        // A failed session is terminal: drop any request posted before the failure and wait for stop.
        if (state == PlaybackState::Failed) continue;
        if (request == Request::Seek || request == Request::StepBackward) {
            const int64_t destination = request == Request::StepBackward
                                            ? playhead.load(std::memory_order_relaxed) - frame_interval
                                            : target;
            const bool allow_interpolation = request == Request::Seek;
            if (auto result = performSeek(std::max<int64_t>(0, destination), allow_interpolation, stop);
                !result.has_value()) {
                fail(result.error().code, result.error().message, result.error().detail);
            }
            reportSeekDone(generation);
            continue;
        }
        if (request == Request::StepForward) {
            if (auto result = stepForwardFrame(stop); !result.has_value()) {
                fail(result.error().code, result.error().message, result.error().detail);
            }
            publishTelemetry();
            reportSeekDone(generation);
            continue;
        }
        if (state != PlaybackState::Playing) {
            synth_queue.clear();
            continue;
        }
        pumpOnce(stop);
    }
    decoder.reset();
}

}  // namespace rtx
