// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Track 11C：实时播放平面（Phase 12 Wave 12.2-B2 Std-First 版）。
// 物理拔除 IVideoFrameSink / IAudioMasterClock / IDemuxer 虚基类，
// 改用 std::function / std::tuple 与具体 FfmpegDemuxer。
// Phase 14 (G-5)：MediaPlaybackSession::Impl 扁平化进本类私有区。

#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <ratio>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>
#include <optional>
#include <span>
#include <tuple>
#include <utility>

#include <proxy/proxy.h>

#include "rtx/io.h"
#include "rtx/logger.h"
#include "rtx/nvidia_shim.h"
#include "rtx/status.h"
#include "rtx/telemetry_bus.h"
#include "rtx/time_model.h"
#include "shim/rtx_shim_abi.h"

namespace rtx {

// Video frame sink service: present(frame, deadline_flicks, retire_fence) plus completedFence().
// A completedFence of UINT64_MAX retires frames immediately.
PRO_DEF_MEM_DISPATCH(MemPresentFrame, presentFrame);
PRO_DEF_MEM_DISPATCH(MemCompletedFence, completedFence);

// @rtx-type-justification
// Category: Std-Customization
// Why-Std-Fails: 呈现边界由两个必须成组传递的操作组成，std::function 对只能表达两个生命周期相互绑定的闭包，无法表达一个完整的媒体呈现服务；pro::facade_builder 需要项目自有的 facade 来声明这两个 convention。
// Invariant: presentFrame(frame, deadline, fence) 与旧 .first 语义一致，成功后才允许退役；completedFence() 为 const，返回 UINT64_MAX 表示立即退役；proxy 只是句柄，绝不延长被指对象的生命周期。
struct PlaybackSinkFacade : pro::facade_builder
    ::add_convention<MemPresentFrame, Result<void>(const RtxFrameDesc&, int64_t, uint64_t)>
    ::add_convention<MemCompletedFence, uint64_t() const>
    ::build {};

using VideoFrameSink = pro::proxy<PlaybackSinkFacade>;

// Audio master clock callback: returns hardware masterFlicks() when running, std::nullopt otherwise.
using AudioMasterClockFn = std::function<std::optional<int64_t>()>;

// 成员语义：{audio_master_fn, anchor_steady_tp (nullopt = paused), base_flicks, speed}
using PlaybackClockState = std::tuple<AudioMasterClockFn,
                                      std::optional<std::chrono::steady_clock::time_point>,
                                      Flicks,
                                      double>;

[[nodiscard]] constexpr double clampPlaybackSpeed(double speed) noexcept {
    return speed > 0.0 ? std::clamp(speed, 0.25, 2.0) : 0.25;
}

inline void clockAnchor(PlaybackClockState& clock, Flicks target_flicks, double target_speed) noexcept {
    auto& [audio_fn, anchor_tp, base_flicks, speed] = clock;
    (void)audio_fn;
    anchor_tp = std::chrono::steady_clock::now();
    base_flicks = target_flicks;
    speed = target_speed;
}

[[nodiscard]] inline Flicks clockNow(const PlaybackClockState& clock) noexcept {
    const auto& [audio_fn, anchor_tp, base_flicks, speed] = clock;
    if (audio_fn) {
        if (const auto master = audio_fn(); master.has_value()) {
            return Flicks{*master};
        }
    }
    if (!anchor_tp.has_value()) {
        return base_flicks;
    }
    const auto elapsed = std::chrono::duration_cast<Flicks>(
        std::chrono::steady_clock::now() - *anchor_tp);
    return base_flicks + Flicks{static_cast<int64_t>(static_cast<double>(elapsed.count()) * speed)};
}

enum class FrameVerdict : uint8_t { Present = 0, Wait = 1, Drop = 2 };

[[nodiscard]] constexpr FrameVerdict classifyFrameDeadline(int64_t frame_flicks,
                                                           int64_t now_flicks,
                                                           int64_t tolerance_flicks) noexcept {
    if (now_flicks > frame_flicks + tolerance_flicks) return FrameVerdict::Drop;
    if (now_flicks < frame_flicks) return FrameVerdict::Wait;
    return FrameVerdict::Present;
}

[[nodiscard]] constexpr int64_t dropToleranceFlicks(int64_t frame_interval_flicks) noexcept {
    return frame_interval_flicks > 0 ? std::max<int64_t>(1, frame_interval_flicks / 2) : 1;
}

[[nodiscard]] constexpr int64_t waitDurationFlicks(int64_t frame_flicks,
                                                   int64_t now_flicks) noexcept {
    return frame_flicks > now_flicks ? frame_flicks - now_flicks : 0;
}

using DecodeAheadSlot = std::tuple<RtxFrameDesc, int64_t, uint64_t>;

inline constexpr uint32_t kDecodeAheadMaxSlots = 16;

inline bool pushDecodeSlot(std::deque<DecodeAheadSlot>& queue, uint32_t capacity,
                           const RtxFrameDesc& frame, int64_t deadline_flicks) noexcept {
    if (queue.size() >= capacity) return false;
    queue.emplace_back(frame, deadline_flicks, 0ULL);
    return true;
}

// Phase 12 (Wave 12.2-C): tuple state (seek_fn, time_base, target, skipped, active) + free functions.
using GopSeekScheduler = std::tuple<std::move_only_function<Result<void>(int64_t)>, Rational, int64_t, uint64_t, bool>;

[[nodiscard]] GopSeekScheduler makeGopSeekScheduler(FfmpegDemuxer& demuxer, Rational video_time_base);
[[nodiscard]] GopSeekScheduler makeGopSeekScheduler(std::move_only_function<Result<void>(int64_t)> seek_fn,
                                                    Rational video_time_base) noexcept;
[[nodiscard]] Result<void> gopSeekTo(GopSeekScheduler& sched, int64_t target_flicks);
[[nodiscard]] bool gopSeekAccepting(GopSeekScheduler& sched, int64_t frame_flicks) noexcept;
void gopSeekCancel(GopSeekScheduler& sched) noexcept;
[[nodiscard]] inline bool gopSeekActive(const GopSeekScheduler& sched) noexcept {
    const auto& [fn, tb, tgt, skip, act] = sched;
    (void)fn; (void)tb; (void)tgt; (void)skip;
    return act;
}
[[nodiscard]] inline int64_t gopSeekTarget(const GopSeekScheduler& sched) noexcept {
    const auto& [fn, tb, tgt, skip, act] = sched;
    (void)fn; (void)tb; (void)skip; (void)act;
    return tgt;
}
[[nodiscard]] inline uint64_t gopSeekPrerollSkipped(const GopSeekScheduler& sched) noexcept {
    const auto& [fn, tb, tgt, skip, act] = sched;
    (void)fn; (void)tb; (void)tgt; (void)act;
    return skip;
}

// @rtx-type-justification
// Category: NonTrivial-StateMachine
// Why-Std-Fails: 协调 COM 设备对象、事件句柄、环形缓冲与回调 jthread 的异步生命周期与设备热拔插重连状态机。
// Invariant: 回调线程四条红线（零 I/O、零堆分配、零长锁、零同步 Fence Wait）；析构时先 join 回调线程再释放 COM 接口。
class WasapiAudioOutput final {
public:
    static Result<std::unique_ptr<WasapiAudioOutput>> create();
    ~WasapiAudioOutput();

    WasapiAudioOutput(const WasapiAudioOutput&) = delete;
    WasapiAudioOutput& operator=(const WasapiAudioOutput&) = delete;

    Result<uint32_t> write(std::span<const float> interleaved);

    void anchor(int64_t base_flicks) noexcept;
    void pause() noexcept;
    void resume() noexcept;
    void flush() noexcept;

    [[nodiscard]] int64_t masterFlicks() const noexcept;
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] uint32_t sampleRate() const noexcept;
    [[nodiscard]] uint32_t channels() const noexcept;
    [[nodiscard]] uint64_t writtenFrames() const noexcept;
    [[nodiscard]] uint64_t reconnects() const noexcept;

private:
    WasapiAudioOutput() = default;
    Result<void> openDevice();
    void launch();
    void callbackLoop(std::stop_token st) noexcept;
    void pumpDevice() noexcept;
    void publishClock() noexcept;
    void copyFromRing(float* dst, uint64_t read, uint32_t frames) const noexcept;
    void copyToRing(const float* src, uint64_t write, uint32_t frames) noexcept;
    Result<void> reopen();
    void releaseComHandles() noexcept;

    std::atomic<uint64_t> write_cursor_{0};
    uint8_t pad_write_cursor_[64 - sizeof(std::atomic<uint64_t>)]{};
    std::atomic<uint64_t> read_cursor_{0};
    uint8_t pad_read_cursor_[64 - sizeof(std::atomic<uint64_t>)]{};
    std::atomic<int64_t> anchor_{0};
    uint8_t pad_anchor_[64 - sizeof(std::atomic<int64_t>)]{};
    std::atomic<int64_t> published_flicks_{0};
    uint8_t pad_published_flicks_[64 - sizeof(std::atomic<int64_t>)]{};
    std::atomic<int64_t> published_qpc_{0};
    uint8_t pad_published_qpc_[64 - sizeof(std::atomic<int64_t>)]{};
    std::atomic<uint64_t> written_frames_{0};
    uint8_t pad_written_frames_[64 - sizeof(std::atomic<uint64_t>)]{};
    std::atomic<uint64_t> reconnects_{0};
    uint8_t pad_reconnects_[64 - sizeof(std::atomic<uint64_t>)]{};

    uint32_t sample_rate_ = 0;
    uint32_t channels_ = 0;
    uint32_t buffer_frames_ = 0;
    uint32_t ring_frames_ = 0;
    uint64_t clock_freq_ = 0;
    int64_t qpc_freq_ = 1;

    std::vector<float> ring_;
    std::atomic<bool> started_{false};
    std::atomic<bool> invalidated_{false};

    // Opaque Win32/COM handles owned and released in wasapi_audio_output.cpp (zero Windows header bleed)
    void* enumerator_ = nullptr;
    void* device_ = nullptr;
    void* client_ = nullptr;
    void* render_ = nullptr;
    void* clock_ = nullptr;
    void* buffer_event_ = nullptr;
    void* stop_event_ = nullptr;
    std::mutex control_;
    std::jthread worker_;
};

enum class PlaybackState : uint8_t { Idle = 0, Playing = 1, Paused = 2, Seeking = 3, Ended = 4 };

// Phase 12 (Wave 12.2-C): tuple alias (frame_rate, speed, decode_ahead, device_index, enable_audio).
// Tuple: (fps, speed, prefetch_depth, device_idx, enable_audio, null_sink, audio_gain)
using PlaybackOptions = std::tuple<Rational, double, uint32_t, int, bool, bool, float>;
[[nodiscard]] inline PlaybackOptions defaultPlaybackOptions() noexcept {
    return {Rational{24, 1}, 1.0, 5u, 0, true, false, 1.0f};
}

// Frame interpolation hook (P-3). Called on the video worker with a decoded pair; it writes k-1 frames at temporal
// phases j/k into out[0..k-2] and returns k, the factor it actually produced (1 <= k <= factor). The implementation may
// lower the requested factor, so the return value is authoritative; below 2 means the session presents the source
// frame alone. Frames written to out must stay valid until the next call.
using FrameInterpolator = std::move_only_function<uint32_t(const RtxFrameDesc& prev, const RtxFrameDesc& next,
                                                           uint32_t factor, std::span<RtxFrameDesc> out)>;

// @rtx-type-justification
// Category: NonTrivial-StateMachine
// Why-Std-Fails: 协调 NVDEC 解码器、双 jthread 线程拓扑、音频包队列、控制面条件变量与 WASAPI 主时钟的播放会话状态机；私有区即全部会话状态。
// Invariant: 声明序即析构逆序——两个 worker 最后声明、最先 join；解码器只由 video_worker 建/用/释（cuCtxSetCurrent 线程亲和）；ctl_* 字段仅在持 ctl_mutex 时读写。
class MediaPlaybackSession {
public:
    static Result<std::unique_ptr<MediaPlaybackSession>> create(Logger& logger,
                                                                std::unique_ptr<FfmpegDemuxer> demuxer,
                                                                const MediaInfo& info,
                                                                VideoFrameSink sink,
                                                                PlaybackOptions options);
    ~MediaPlaybackSession();

    MediaPlaybackSession(const MediaPlaybackSession&) = delete;
    MediaPlaybackSession& operator=(const MediaPlaybackSession&) = delete;

    Result<void> play();
    void pause() noexcept;
    // Freezes the clock, audio and frame presentation without touching play/pause, for the video worker while it
    // rebuilds playback resources inside the sink. Releasing resumes only if the session is playing.
    void hold(bool on) noexcept;
    Result<void> seek(int64_t target_flicks);
    Result<void> stepFrame(int direction);
    void setSpeed(double speed) noexcept;
    // Factor 1 disables interpolation. Thread-safe; takes effect at the next decoded frame.
    void setFrameInterpolation(uint32_t factor, FrameInterpolator interpolator);

    [[nodiscard]] PlaybackState state() const noexcept;
    // Error that stopped the session; Ok while healthy. Seek and step requests reset it.
    [[nodiscard]] Error lastError() const;
    [[nodiscard]] int64_t playheadFlicks() const noexcept;
    [[nodiscard]] TelemetrySnapshot telemetry() const noexcept;
    [[nodiscard]] bool audioActive() const noexcept;

private:
    explicit MediaPlaybackSession(Logger& logger) : logger_(logger) {}
    enum class Request : uint8_t { None = 0, Seek = 1, StepForward = 2, StepBackward = 3 };
    static constexpr size_t kAudioQueueCapacity = 64;
    using DecoderPtr = std::unique_ptr<RtxDecoder, std::move_only_function<void(RtxDecoder*)>>;

    uint64_t sinkCompletedFence() const noexcept {
        return sink ? sink->completedFence() : UINT64_MAX;
    }
    void resetTemporalBuffers() noexcept {
        temporal_prev_valid = false;
    }

    static Result<void> dispatchControl(MediaPlaybackSession& session, Request request, int64_t target,
                                        bool resume, const char* timeout_message);
    void fail(ErrorCode code, const std::string& message, const std::string& detail = {});
    void setClockPaused(bool paused) noexcept;
    Result<void> recreateDecoder();
    void releaseAll() noexcept;
    void retirePresented() noexcept;
    void drainDecoder();
    void fillQueue(std::stop_token stop);
    void presentFront(bool allow_interpolation);
    void queueInterpolatedFrames();
    void presentNextSynth();
    void applyPendingInterpolation();
    void presentSynth(std::stop_token stop);
    Result<void> stepForwardFrame(std::stop_token stop);
    void publishTelemetry();
    void waitFor(std::stop_token stop, int64_t flicks);
    void pumpOnce(std::stop_token stop);
    Result<void> performSeek(int64_t target_flicks, bool allow_interpolation, std::stop_token stop);
    void reportSeekDone(uint64_t generation, bool resume);
    void bootstrapDecoder();
    void videoLoop(std::stop_token stop);
    void audioLoop(std::stop_token stop);

    Logger& logger_;
    PlaybackOptions options{};
    MediaInfo info{};
    RtxDecoderConfig decoder_config{};
    std::unique_ptr<FfmpegDemuxer> demuxer;
    // Owns the proxy handle only, never the pointee: the PlaybackPipeline or test sink must outlive the
    // session (the same destruction-order contract the previous capturing callbacks had).
    VideoFrameSink sink{};
    std::unique_ptr<NvidiaShim> shim;
    DecoderPtr decoder;
#if defined(_WIN32)
    std::unique_ptr<WasapiAudioOutput> audio;
    AudioTrackInfo audio_track{};
#endif

    GopSeekScheduler seek_scheduler;
    PlaybackClockState clock{AudioMasterClockFn{}, std::nullopt, Flicks{0}, 1.0};
    AtomicTelemetryBus telemetry_bus;
    int64_t frame_interval = static_cast<int64_t>(kFlicksPerSecond) / 24;
    int64_t drop_tolerance = dropToleranceFlicks(frame_interval);
    uint32_t decode_capacity = 4;
    std::deque<DecodeAheadSlot> decode_queue;
    // Interpolated frames waiting for their deadline; never returned to the decoder.
    std::deque<DecodeAheadSlot> synth_queue;
    std::vector<RtxFrameDesc> synth_out;
    uint32_t interp_factor = 1;
    FrameInterpolator interpolator{};
    uint64_t applied_interp_generation = 0;
    std::atomic<int64_t> playhead{0};
    uint64_t retire_sequence = 0;
    uint64_t frames_decoded = 0;
    uint64_t frames_rendered = 0;
    uint64_t frames_dropped = 0;
    uint64_t epoch = 0;
    bool front_presented = false;
    bool front_synth_queued = false;
    bool end_of_stream = false;
    bool decoder_exhausted = false;
    bool decoder_ready = false;
    double applied_speed = 1.0;
    int64_t last_video_pts90k = std::numeric_limits<int64_t>::min();
    std::chrono::steady_clock::time_point fps_window{};
    uint64_t fps_window_frames = 0;
    uint32_t measured_fps_x100 = 0;
    bool temporal_prev_valid = false;
#if defined(_WIN32)
    std::atomic<bool> audio_ready{false};
#endif

    std::mutex audio_queue_mutex;
    std::condition_variable_any audio_queue_ready;
    std::condition_variable_any audio_queue_space;
    std::deque<std::pair<uint64_t, Packet>> audio_queue;

    // Control plane (all guarded by ctl_mutex).
    mutable std::mutex ctl_mutex;  // const observers (state, lastError, telemetry) take it too
    std::condition_variable_any ctl_cv;
    std::condition_variable_any ctl_done;
    PlaybackState ctl_state = PlaybackState::Idle;
    Request ctl_request = Request::None;
    int64_t ctl_seek_target = 0;
    uint64_t ctl_seek_generation = 0;
    uint64_t ctl_seek_completed = 0;
    bool ctl_resume_after_seek = true;
    double ctl_speed = 1.0;
    uint32_t ctl_interp_factor = 1;
    FrameInterpolator ctl_interpolator{};
    uint64_t ctl_interp_generation = 0;
    Error ctl_last_error{ErrorCode::Ok, {}};
    bool ctl_hold = false;

    std::jthread audio_worker;
    std::jthread video_worker;
};


// Wave C-2 (80_ Task C-2): Compile-time rational 23.976 -> 60.000 fps phase & WASAPI meltdown guard (+0 named types).

}  // namespace rtx
