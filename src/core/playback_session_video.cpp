// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
// Phase 12 (Wave 12.2-B2): eliminated all indexed tuple accessors in favor
// of structured bindings and flattened ctl_* control-plane fields.
// Phase 14 (G-5): MediaPlaybackSession::Impl flattened into MediaPlaybackSession.

#include "rtx/playback_session.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <thread>
#include <utility>

#include "rtx/flicks.h"
#include "rtx/logger.h"
#include "rtx/rational.h"

namespace rtx {

std::atomic<const char*> g_playback_stage{""};

namespace {

[[nodiscard]] int64_t toClock90k(int64_t pts, Rational time_base) noexcept {
    if (pts == std::numeric_limits<int64_t>::min() || !time_base.valid()) {
        return std::numeric_limits<int64_t>::min();
    }
    return rescaleQ(pts, time_base, Rational{1, 90000});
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
        const RtxResult result = shim->decoderReceive(decoder.get(), &frame);
        if (result == RTX_ERR_NOT_FOUND) return;
        if (result != RTX_OK) {
            if (!(decoder_exhausted && result == RTX_ERR_IO)) {
                fail(ErrorCode::Io, "nvdec receive failed", shim->decoderLastError(decoder.get()));
            }
            return;
        }
        ++frames_decoded;
        const int64_t flicks = absoluteTimestampToFlicks(frame.pts, Rational{1, 90000});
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
        const RtxResult submitted =
            shim->decoderSubmit(decoder.get(), video.data.data(), video.data.size(), pts90k, dts90k,
                                video.keyframe ? 1 : 0);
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
    Result<void> presented = sink->presentFrame(frame, deadline_flicks, retire_fence);
    if (!presented.has_value()) {
        fail(presented.error().code, presented.error().message, presented.error().detail);
        shim->decoderReleaseFrame(decoder.get(), frame.slot_index);
        decode_queue.pop_front();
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
    const uint32_t produced = interpolator(prev, next, interp_factor, synth_out);
    if (produced < 2u) return;
    front_synth_queued = true;
    for (uint32_t j = 1; j < produced; ++j) {
        const int64_t deadline = prev_deadline + span * static_cast<int64_t>(j) / static_cast<int64_t>(produced);
        synth_queue.emplace_back(synth_out[j - 1u], deadline, 0ULL);
    }
}

void MediaPlaybackSession::presentNextSynth() {
    auto& [frame, deadline_flicks, retire_fence] = synth_queue.front();
    (void)retire_fence;
    Result<void> presented = sink->presentFrame(frame, deadline_flicks, ++retire_sequence);
    playhead.store(deadline_flicks, std::memory_order_relaxed);
    synth_queue.pop_front();
    if (!presented.has_value()) {
        fail(presented.error().code, presented.error().message, presented.error().detail);
        return;
    }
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
        static std::chrono::steady_clock::time_point last_hb{};
        const auto now_tp = std::chrono::steady_clock::now();
        if (now_tp - last_hb >= std::chrono::seconds(1)) {
            last_hb = now_tp;
            PlaybackState st = PlaybackState::Idle;
            bool hld = false;
            int64_t now_flicks = 0;
            {
                std::lock_guard<std::mutex> lock(ctl_mutex);
                st = ctl_state;
                hld = ctl_hold;
                now_flicks = clockNow(clock).count();
            }
            rtx::logInfo(logger_, std::format("hb: state={} hold={} front={} dq={} sq={} eos={} exh={} ph={} clk={}",
                                     static_cast<int>(st), hld, front_presented, decode_queue.size(),
                                     synth_queue.size(), end_of_stream, decoder_exhausted,
                                     playhead.load(std::memory_order_relaxed), now_flicks));
        }
    }
    {
        std::lock_guard<std::mutex> lock(ctl_mutex);
        if (ctl_last_error.code != ErrorCode::Ok) {
            ctl_state = PlaybackState::Ended;
            return;
        }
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
        publishTelemetry();
        return;
    }
    if (decode_queue.empty()) {
        if (end_of_stream && decoder_exhausted) {
            std::lock_guard<std::mutex> lock(ctl_mutex);
            ctl_state = PlaybackState::Ended;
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
            break;
        case FrameVerdict::Wait:
            g_playback_stage.store("pump.wait");
            waitFor(stop, waitDurationFlicks(std::get<1>(decode_queue.front()), now));
            break;
        case FrameVerdict::Present:
            g_playback_stage.store("pump.presentFront");
            presentFront(true);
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

void MediaPlaybackSession::reportSeekDone(uint64_t generation, bool resume) {
    std::lock_guard<std::mutex> lock(ctl_mutex);
    ctl_seek_completed = generation;
    ctl_state = resume ? PlaybackState::Playing : PlaybackState::Paused;
    setClockPaused(ctl_hold || !resume);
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
    std::jthread watchdog([this, stop] {
        while (!stop.stop_requested()) {
            for (int i = 0; i < 20 && !stop.stop_requested(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (!stop.stop_requested()) {
                rtx::logInfo(logger_, std::format("watchdog: stage={} playhead={} state={}",
                                         g_playback_stage.load(), playhead.load(std::memory_order_relaxed),
                                         static_cast<int>(state())));
            }
        }
    });
    for (;;) {
        Request request = Request::None;
        int64_t target = 0;
        bool resume = true;
        uint64_t generation = 0;
        PlaybackState state = PlaybackState::Idle;
        {
            std::unique_lock<std::mutex> lock(ctl_mutex);
            ctl_cv.wait(lock, stop, [&] {
                return (ctl_request != Request::None || ctl_state == PlaybackState::Playing) && !ctl_hold;
            });
            if (stop.stop_requested() || !decoder) break;
            request = std::exchange(ctl_request, Request::None);
            target = ctl_seek_target;
            resume = ctl_resume_after_seek;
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
        if (request == Request::Seek || request == Request::StepBackward) {
            const int64_t destination = request == Request::StepBackward
                                            ? playhead.load(std::memory_order_relaxed) - frame_interval
                                            : target;
            const bool allow_interpolation = request == Request::Seek;
            if (auto result = performSeek(std::max<int64_t>(0, destination), allow_interpolation, stop);
                !result.has_value()) {
                fail(result.error().code, result.error().message, result.error().detail);
            }
            reportSeekDone(generation, request == Request::Seek && resume);
            continue;
        }
        if (request == Request::StepForward) {
            if (auto result = stepForwardFrame(stop); !result.has_value()) {
                std::lock_guard<std::mutex> lock(ctl_mutex);
                ctl_last_error = result.error();
            }
            publishTelemetry();
            reportSeekDone(generation, false);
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
