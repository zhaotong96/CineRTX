// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// P-3 playback enhancement pipeline: one source of truth for the preview sink, the interpolation hook and
// the preview borrow used by Win32, CLI and WebUI playback.

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "rtx/io.h"
#include "rtx/logger.h"
#include "rtx/ngx_remaster.h"
#include "rtx/playback_enhance.h"
#include "rtx/shot_segmenter.h"
#include "rtx/playback_session.h"

namespace rtx {

// Viewport view of a borrowed preview slot: width, height, PQ-coded values, tone-map peak in nits.
using PlaybackFrameInfo = std::tuple<uint32_t, uint32_t, bool, float>;

// slot_index tag of an interpolated frame: its planes view the bridge's interpolation slot, not a decoder slot.
inline constexpr uint64_t kSyntheticSlot = 0xFFFFFFFFull;

using PlaybackFrameBorrow =
    std::move_only_function<bool(std::uint32_t& slot, PreviewSlotBorrow& borrow, PlaybackFrameInfo& frame)>;

// Background bridge build: the new bridge, the config it was created with, RIFE readiness and user-visible notes.
using BridgeBuild = std::tuple<RtxNgxBridge*, RtxNgxBridgeConfig, bool, std::string>;

// Synthetic frames are raw views of a bridge's interpolation slot: one may be presented only while the bridge
// generation that produced it is still active at the present boundary. Source frames are decoder-owned and are
// not gated here.
[[nodiscard]] constexpr bool acceptFrameGeneration(uint64_t frame_generation, uint64_t generation_before,
                                                   uint64_t current_generation, bool synthetic) noexcept {
    return !synthetic || (frame_generation == generation_before && current_generation == generation_before);
}

// @rtx-type-justification
// Category: NonTrivial-StateMachine
// Why-Std-Fails: 协调 NGX 桥接（按增强形状在视频线程同步重建、会话保持期间不呈现）、3 槽预览环的 GUI 借用快照、视频工作线程上的插帧与呈现回调；std::function 闭包无法表达旧桥接的退役顺序。
// Invariant: 桥接、插帧与呈现状态只由视频工作线程修改；借用快照只在 publish_mutex 下读写；旧桥接保留到下一次形状切换；会话须先于流水线析构。
class PlaybackPipeline {
public:
    // on_frame runs on the video worker after every published frame. headless: no viewport returns slots, so the
    // pipeline releases the previous slot itself when a new frame is published. monitor: the display the player
    // window is on, for the display-derived peak luminance of auto gears (null: the adapter's first output).
    [[nodiscard]] static Result<std::shared_ptr<PlaybackPipeline>> create(Logger& logger,
                                                                          const MediaInfo& info,
                                                                          std::move_only_function<void()> on_frame,
                                                                          PlayerEnhancement initial,
                                                                          bool headless = false,
                                                                          const void* monitor = nullptr);
    ~PlaybackPipeline();

    PlaybackPipeline(const PlaybackPipeline&) = delete;
    PlaybackPipeline& operator=(const PlaybackPipeline&) = delete;

    // The returned proxy references this pipeline; destroy the session before the pipeline.
    [[nodiscard]] VideoFrameSink sink();
    // VideoFrameSink implementation used through the proxy: forwards to the private single-argument
    // presentFrame; the pipeline never owns GPU work past a completed present, so the fence retires immediately.
    Result<PresentDisposition> presentFrame(const RtxFrameDesc& frame, int64_t deadline_flicks, uint64_t retire_fence);
    [[nodiscard]] uint64_t completedFence() const noexcept { return UINT64_MAX; }
    [[nodiscard]] FrameInterpolator interpolator();
    [[nodiscard]] PlaybackFrameBorrow borrow();

    // Runs on the video worker with true before and false after every synchronous gear rebuild, so the session can
    // freeze its clock, audio and presentation meanwhile. Set it once the session exists.
    void setHold(std::function<void(bool)> hold);
    // Tags the bridge/gear events of this pipeline with the playback session id, so both
    // sides of one session share one correlation key. 0 (default) omits the field.
    void setSessionId(uint64_t sid) noexcept { sid_ = sid; }

    // Records the presented frames to a fragmented MP4 (empty_moov + frag_keyframe) while it grows, so a browser can
    // play the file at its live edge. The output carries the interpolated stream at source geometry: VSR and TrueHDR
    // must stay off (the WebUI playback contract). An empty path disables recording.
    void setOutput(std::filesystem::path path);
    // Stops recording: flushes the encoder and finalises the container. Call after the session is destroyed.
    [[nodiscard]] Result<void> closeOutput();

    // Thread-safe: only stores the request. The video worker rebuilds synchronously at the next presented frame
    // while the session is held.
    // Callers must also pass interpolationFactor(enhancement, info) to MediaPlaybackSession::setFrameInterpolation.
    void request(const PlayerEnhancement& enhancement);
    [[nodiscard]] PlayerEnhancement applied() const;
    [[nodiscard]] std::string note() const;  // user-visible reason a requested gear is not running; empty otherwise
    [[nodiscard]] uint64_t framesPresented() const noexcept { return presented_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint64_t framesInterpolated() const noexcept { return interpolated_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint64_t framesFailed() const noexcept { return failed_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint64_t framesStale() const noexcept { return stale_.load(std::memory_order_relaxed); }

    // Copies the latest published preview as packed R10G10B10A2 rows (top row first). Call while paused; the
    // copy reads the bridge's last packed slot, which is the published one once playback has stopped.
    [[nodiscard]] bool readbackLatest(std::vector<uint8_t>& rows, uint32_t& pitch, PlaybackFrameInfo& frame) const;

    [[nodiscard]] static double sourceFps(const MediaInfo& info) noexcept {
        if (!info.frame_rate.valid()) return 0.0;
        return static_cast<double>(info.frame_rate.num) / static_cast<double>(info.frame_rate.den);
    }

    // Display peak luminance in nits, or nullopt when the output reports no usable value (then the gears keep the
    // default). luid: the 8-byte adapter LUID the bridge renders on (null: the first adapter with an output);
    // monitor: an HMONITOR selecting the output (null: the adapter's first attached output).
    [[nodiscard]] static std::optional<double> detectDisplayPeakNits(Logger& logger,
                                                                    const std::uint8_t* luid,
                                                                    const void* monitor) noexcept;
    // The detected display peak this pipeline's gears default to when no user peak is entered (nullopt: no usable
    // value was reported). Fixed at creation, so it is safe to read from any thread.
    [[nodiscard]] std::optional<double> displayPeakNits() const noexcept { return display_peak_nits_; }

    // Interpolation factor the session must use for this request. Auto gears depend on the source rate.
    [[nodiscard]] static uint32_t interpolationFactor(const PlayerEnhancement& enhancement,
                                                      const MediaInfo& info) noexcept {
        const PlayerEnhancement resolved = resolvePlayerGears(enhancement, sourceFps(info), {0, 0, false});
        return resolved.interp == PlayerInterp::Off ? 1u : static_cast<uint32_t>(resolved.interp_factor);
    }

private:
    explicit PlaybackPipeline(Logger& logger) : logger_(logger) {}

    void applyRequest(const RtxFrameDesc& frame);
    Result<void> writeOutput(const RtxFrameDesc& frame);
    Result<void> openOutputEncoder(const RtxFrameDesc& frame);
    void underHold(std::move_only_function<void()> work);
    void adoptBuild(const BridgeBuild& built, const PlayerEnhancement& want);
    void releaseActiveBridge();
    void bumpBridgeGeneration() noexcept;
    void publishApplied(const PlayerEnhancement& want, const std::string& notes);
    void warmBridge(const RtxFrameDesc& frame);
    void observeOutput(const RtxFrameDesc& frame);
    Result<PresentDisposition> presentFrame(const RtxFrameDesc& frame);
    std::expected<uint32_t, FrameOutcome> interpolateFrames(const RtxFrameDesc& prev, const RtxFrameDesc& next,
                                                            uint32_t factor, std::span<RtxFrameDesc> out);
    void publish(uint32_t slot, const PlaybackFrameInfo& info);

    Logger& logger_;
    uint64_t sid_ = 0;
    // Shared so a bridge deleter can keep the loader (and the module it owns) alive even
    // when the last RtxNgxBridge reference outlives this pipeline (doc 09 §5.2 Retiring).
    std::shared_ptr<NgxRemasterBridge> loader_;
    std::array<uint8_t, 8> luid_{};
    uint32_t luid_node_mask_ = 0;
    int32_t src_w_ = 0;
    int32_t src_h_ = 0;
    int32_t full_range_ = 0;
    int32_t matrix_ = 0;
    bool source_pq_ = false;
    float source_nits_ = 100.0f;
    float peak_nits_ = 1000.0f;
    int64_t frame_step_90k_ = 3750;
    double source_fps_ = 0.0;
    bool source_10bit_ = false;  // RIFE takes 8-bit NV12 input: 10-bit sources run NVOFA only
    std::move_only_function<void()> on_frame_;
    std::function<void(bool)> hold_;
    std::optional<double> display_peak_nits_;

    mutable std::mutex control_mutex_;  // guards requested_, requested_dirty_, applied_, note_, governor_note_
    PlayerEnhancement requested_;
    bool requested_dirty_ = true;
    PlayerEnhancement applied_;
    std::string note_;
    std::string governor_note_;  // last governor step-down text; publishApplied shows it when it has no note

    std::atomic<uint64_t> presented_{0};
    std::atomic<uint64_t> interpolated_{0};
    std::atomic<uint64_t> failed_{0};
    std::atomic<uint64_t> dropped_{0};
    std::atomic<bool> interp_drop_noted_{false};
    std::atomic<uint64_t> stale_{0};

    // Video-worker state: the active bridge generation and its VSR/TrueHDR/RIFE shape.
    std::shared_ptr<RtxNgxBridge> bridge_;
    std::shared_ptr<RtxNgxBridge> retired_bridge_;
    uint64_t bridge_generation_ = 0;  // bumped on every bridge replacement/release; tags synthetic frames
    PreviewSlotFlags flags_;
    bool enhanced_ = false;
    bool vsr_ = false;
    uint32_t quality_ = 0;
    bool truehdr_ = false;
    int32_t bridge_peak_nits_ = 1000;  // HDR peak the active bridge's TrueHDR feature was created with
    bool rife_ready_ = false;
    uint32_t out_w_ = 0;
    uint32_t out_h_ = 0;
    bool force_reset_ = true;
    bool warm_ = false;  // the bridge has run one discarded remaster and interpolation since it was built
    bool have_last_pts_ = false;
    int64_t last_pts_90k_ = 0;
    // NVOFA shot grouping for the P010/NV12 interpolation path (SPEC §3.3, P-4): the first pair of a
    // shot drops temporal hints; a seek or rebuild resets the group.
    rtx::ShotGroupSegmenter interpSegmenter_ = rtx::makeShotSegmenter();

    // Sticky failure of a fatal build (TrueHDR, RIFE, or no bridge left to present through): presentFrame reports
    // it and the session stops.
    std::optional<Error> fatal_;

    // Auto gears (target_fps > 0): the governor steps auto_gear_ (VSR first, then the interpolation factor) when
    // output falls behind goal_fps_. Observation runs only while active_gear_ == auto_gear_. The window advances
    // with the media time of the presented frames, so a pause, a seek or a rebuild hold is not read as a low rate.
    // auto_request_ is the request the gears resolve from.
    int32_t target_fps_ = 0;
    PlayerAutoGear auto_gear_{};
    PlayerAutoGear active_gear_{};
    PlayerEnhancement auto_request_;
    double goal_fps_ = 0.0;
    int64_t window_last_pts_90k_ = 0;
    int64_t window_media_90k_ = 0;
    uint32_t window_frames_ = 0;

    // Borrow snapshot: the bridge, flags and frame info of the latest published slot.
    mutable std::mutex publish_mutex_;
    std::shared_ptr<RtxNgxBridge> published_bridge_;
    PreviewSlotFlags published_flags_;
    uint32_t latest_slot_ = 0;
    // Slots lent to the GUI: their flag is released by the GUI ticket, so publish must not reclaim them.
    std::array<bool, 3> handed_{};
    uint32_t published_out_h_ = 0;
    bool published_ = false;
    bool headless_ = false;
    std::array<PlaybackFrameInfo, 3> frame_info_{};

    // --play-output: fragmented MP4 of the presented frames. The encoder is created on the video worker on the
    // first presented frame (the CUDA context is current there); the muxer opens once its sequence header exists.
    std::filesystem::path output_path_;
    std::unique_ptr<NvidiaShim> output_shim_;
    std::unique_ptr<RtxEncoder, std::move_only_function<void(RtxEncoder*)>> output_encoder_;
    std::unique_ptr<FfmpegMuxer> output_muxer_;
    VideoCodec source_codec_ = VideoCodec::Unknown;
    Rational source_frame_rate_{0, 1};
    ColorDescription source_color_{};
    Hdr10Metadata source_hdr_{};
};

}  // namespace rtx
