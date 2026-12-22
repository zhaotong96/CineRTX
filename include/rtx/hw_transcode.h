// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Unified NVIDIA remaster transcode pipeline: libavformat demux -> NVDEC ->
// Dual-Path FRUC (NVOFA / TensorRT RIFE) -> NGX VSR + TrueHDR -> P010 Pack v2
// -> NVENC 10-bit (AV1 / HEVC Main10) -> libavformat mux, with all frames
// remaining in device memory (zero host pixel copies).

#pragma once

#include "rtx/io.h"
#include "rtx/logger.h"
#include "rtx/ngx_remaster.h"
#include "rtx/render_graph.h"
#include "rtx/rational.h"
#include "rtx/status.h"
#include "rtx/types.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <span>
#include <stop_token>
#include <string>
#include <tuple>

namespace rtx {

// Snapshot handed to the optional progress callback after every decoded/encoded frame.
// Invoked from the transcoding thread; consumers must not block.
// Phase 12 (Wave 12.2-C): tuple alias (frames_decoded, frames_encoded, total_frames, elapsed_ms).
using HwTranscodeProgress = std::tuple<int64_t, int64_t, int64_t, double>;

// @rtx-type-justification
// Category: Domain-Model
// Why-Std-Fails: 硬件转码全链路遥测与性能账单聚合（35+ 具名指标，涵盖零拷贝字节统计、重制耗时与音画计数），供 CLI/GUI/JSON 报告消费。
// Invariant: 零拷贝主循环成立时 decoder_host_pixel_copies 与 encoder_host_pixel_copies 严格为 0。
struct HwTranscodeOptions {
    std::filesystem::path input_path;
    std::filesystem::path output_path;

    int frame_limit = 0;  // 0 = consume the whole stream

    VideoCodec codec = VideoCodec::AV1;  // AV1 10-bit (default) or HEVC Main10
    bool use_cpu_encoder = false;        // true = CPU SVT-AV1 / x265 encoder
    int bitrate_kbps = 0;                // 0 = auto
    int preset = 5;                      // 1..7 (NVENC P1..P7, default P5)
    int rate_control = 3;                // 0 = CBR, 1 = VBR, 2 = const-QP, 3 = CQ, 4 = CRF
    int qp = 22;                         // 0..51 (unified default 22 across CLI/GUI/WebUI)
    bool copy_audio = true;
    bool vsr_before_fg = true;           // true = VSR upscale before Frame Gen (vsr-first)
// Phase 7 (Task 7-B2): emit SMPTE ST 2094-40 (HDR10+) dynamic metadata
// per frame (AV1 OBU_METADATA / HEVC prefix SEI).
    bool hdr10plus = false;
// Phase 7 (Task 7-B1): Adobe .cube 3D LUT applied inside the fused pack
// kernel (empty = no LUT).
    std::filesystem::path lut_path;

// Product remaster geometry. Decoded NV12/P010 frames always traverse
// the NGX bridge (preprocess -> VSR -> TrueHDR -> pack v2) before NVENC.
    int target_width = 3840;   // 4K UHD default (0 = native source resolution)
    int target_height = 2160;  // 4K UHD default (0 = native source resolution)
    bool vsr_enabled = true;
    int vsr_quality = 4;    // 1..4, NGX VSR quality level (default 4 Ultra)
    int peak_nits = 1000;   // 400..4000, TrueHDR peak luminance in cd/m^2
    int geometry_mode = 0;  // 0 = AutoDirect (9:16 portrait aware), 1 = Pillarbox

// Explicit GPU binding for the NVDEC/NVENC sessions (0 = default device).
    int device_index = 0;
// GOP-segmented transcode start point. Seek to key frame at/before timestamp (ms).
    int64_t seek_start_ms = -1;

// Frame-rate up-conversion (FRUC) options (defaults to 60fps hardware optical flow).
    bool fruc_enabled = true;
    Rational target_fps = kFps60;  // Default 60 FPS target
    std::filesystem::path rife_engine_path;  // Route B: TensorRT RIFE (.engine)
    bool rife_engine_auto = false;           // true: pick the engine by real source dimensions at run time

// Polled once per frame by the container path. A set flag aborts the
// transcode cleanly (flushing already encoded frames and writing the
// container trailer) and returns ErrorCode::State ("transcode cancelled").
    const std::atomic<bool>* cancel = nullptr;
// Phase 7 realtime monitoring: the GUI publishes the A/B split position
// (0..1) through this atomic; the transcode loop samples it per frame.
    const std::atomic<float>* split_ratio = nullptr;
// Phase 7 realtime monitoring: enables the shared R10G10B10A2 preview output
// (consumed by the GUI viewport / WebUI media route).  The 15 Hz callback form
// is gone; this is an explicit flag, not a no-op function.
    bool preview = false;
// Active preview rendezvous.  The owner of this monitor (the GUI app / caller) keeps it
// alive for the whole transcode; null disables preview publishing (CLI / WebUI).
    ActivePreviewMonitor* preview_monitor = nullptr;
    std::function<void(const HwTranscodeProgress&)> progress;
};

// @rtx-type-justification
// Category: Domain-Model
// Why-Std-Fails: 多字段领域模型：具名字段承载序列化/校验/反射契约，压进 std::tuple 会丢失全部字段语义与默认值契约。
// Invariant: 字段集合与默认值即对外契约（schema/测试逐字段锚定）；只增不删。
struct HwTranscodeReport {
    std::string backend = "nvidia";
    std::string device;
    std::string path;  // "vsr-remaster"

    std::string input_container;
    std::string output_container;
    std::string input_codec;
    std::string output_codec;
    int input_width = 0;
    int input_height = 0;
    int output_width = 0;
    int output_height = 0;
    int output_bit_depth = 10;

    int64_t packets_read = 0;
    int64_t packets_written = 0;
    int64_t frames_decoded = 0;
    int64_t frames_encoded = 0;
    uint64_t bitstream_bytes = 0;

    uint64_t decoder_device_to_device_bytes = 0;
    uint64_t decoder_device_to_host_bytes = 0;
    uint64_t decoder_host_pixel_copies = 0;
    uint64_t encoder_host_to_device_bytes = 0;
    uint64_t encoder_host_pixel_copies = 0;
    // Preview BMP dump for the WebUI media route: synchronous D2H readback of the shared ring.
    uint64_t preview_readback_bytes = 0;
    uint64_t preview_readback_count = 0;

    bool zero_copy_main_loop = false;
    double elapsed_ms = 0.0;
    double main_loop_ms = 0.0;

    double remaster_preprocess_ms = 0.0;
    double remaster_ngx_ms = 0.0;
    double remaster_pack_kernel_ms = 0.0;
    double remaster_frame_ms = 0.0;
    double remaster_pack_kernel_max_ms = 0.0;
    uint64_t remaster_pack_launches = 0;
    int vsr_quality = 0;
    int measured_max_cll_nits = 0;
    int measured_max_fall_nits = 0;

// Phase 8: dual-path FRUC statistics
    int64_t frames_interpolated = 0;
    int64_t fruc_scene_cuts = 0;
    int64_t fruc_failures = 0;
    std::string fruc_backend = "off";

// Emits a machine-readable JSON record.
    std::string toJson() const;
};

Result<HwTranscodeReport> runNvidiaRemasterTranscode(Logger& logger, const HwTranscodeOptions& options);

// Phase 11.3-S (S-1.1): 多段执行图连续导出入口（单 NVENC + 单 Muxer 不断流，硬切点强制 IDR）。
[[nodiscard]] Result<HwTranscodeReport> runNvidiaRemasterRenderGraph(
    Logger& logger,
    const HwTranscodeOptions& options,
    std::span<const RenderGraphSegment> segments,
    std::stop_token stop_tok = {});

// Phase 11.2 (Task 5-1 / C-02): runScrubPreview removed -- the fake-playback
// scrub path performed a 15 Hz D2H readback that the zero-readback monitor
// (MediaPlaybackSession + rtx_ngx_bridge_borrow_preview) replaces entirely.

// Phase 13 (Wave 4-B): Zero-new-type declarative pipeline topology compiler.
enum class PipelineStage : uint8_t {
    Decode  = 0,
    Fruc    = 1,
    Vsr     = 2,
    TrueHdr = 3,
    Lut3D   = 4,
    Encode  = 5,
};

// (ordered_stages, stage_count, estimated_vram_bytes, vsr_first_active)
using PipelinePlan = std::tuple<std::array<PipelineStage, 6>, uint8_t, uint64_t, bool>;

inline constexpr std::size_t kPipelinePlanCapacity = 6;
static_assert(kPipelinePlanCapacity == static_cast<std::size_t>(PipelineStage::Encode) + 1,
              "PipelinePlan capacity must grow with PipelineStage");

// Bounded append: the plan is a fixed array, so a seventh stage must fail
// instead of writing past the end.
[[nodiscard]] constexpr bool appendPipelineStage(
    std::array<PipelineStage, kPipelinePlanCapacity>& stages, uint8_t& count,
    PipelineStage stage) noexcept {
    if (count >= stages.size()) return false;
    stages[count++] = stage;
    return true;
}

namespace detail {

// Shared plan builder.  vsr_first selects the AI order; color_at_remaster puts
// TrueHDR/LUT at the remaster call point (actual execution) instead of after
// both AI stages (the requested card model).
[[nodiscard]] inline PipelinePlan buildPipelinePlan(
    const HwTranscodeOptions& opts, bool vsr_first, bool color_at_remaster,
    int src_w, int src_h, int dst_w, int dst_h) noexcept {
    std::array<PipelineStage, kPipelinePlanCapacity> stages{};
    stages.fill(PipelineStage::Encode);
    uint8_t n = 0u;
    const auto push = [&](PipelineStage stage) noexcept {
        if (!appendPipelineStage(stages, n, stage)) std::abort();
    };
    push(PipelineStage::Decode);
    const bool has_vsr = opts.vsr_enabled && (dst_w > src_w || dst_h > src_h || opts.vsr_quality > 0);
    const bool has_truehdr = opts.peak_nits > 0;
    const bool has_lut = !opts.lut_path.empty();
    if (vsr_first) {
        if (has_vsr) push(PipelineStage::Vsr);
        if (color_at_remaster) {
            if (has_truehdr) push(PipelineStage::TrueHdr);
            if (has_lut) push(PipelineStage::Lut3D);
        }
        if (opts.fruc_enabled) push(PipelineStage::Fruc);
        if (!color_at_remaster) {
            if (has_truehdr) push(PipelineStage::TrueHdr);
            if (has_lut) push(PipelineStage::Lut3D);
        }
    } else {
        if (opts.fruc_enabled) push(PipelineStage::Fruc);
        if (has_vsr) push(PipelineStage::Vsr);
        if (has_truehdr) push(PipelineStage::TrueHdr);
        if (has_lut) push(PipelineStage::Lut3D);
    }
    push(PipelineStage::Encode);
    const uint64_t px = static_cast<uint64_t>(dst_w > 0 ? dst_w : 1920) *
                        static_cast<uint64_t>(dst_h > 0 ? dst_h : 1080);
    const uint64_t est_vram = px * 16ULL + (opts.fruc_enabled ? 512ULL * 1024ULL * 1024ULL : 0ULL);
    return {stages, n, est_vram, vsr_first};
}

}  // namespace detail

// Requested (card-model) plan: the AI stages in the requested order with
// TrueHDR/LUT downstream of both.  This is what the UI validates against the
// card track; it is not the execution authority.
[[nodiscard]] inline PipelinePlan evaluatePipelinePlan(
    const HwTranscodeOptions& opts, int src_w, int src_h, int dst_w, int dst_h) noexcept {
    return detail::buildPipelinePlan(opts, opts.vsr_before_fg, false, src_w, src_h, dst_w, dst_h);
}

// Plan the engine actually executes.  RIFE always interpolates the
// source-resolution NV12 frame before the remaster (FG-first), and in the
// VSR-first branch the remaster -- VSR, TrueHDR, LUT/pack -- runs before
// interpolation.  rife_requested mirrors RemasterPipeline's routing predicate
// (FRUC enabled and a RIFE engine configured); this function only describes
// execution, it never changes it.  The tuple's bool is the effective
// VSR-first routing flag.
[[nodiscard]] inline PipelinePlan effectivePipelinePlan(
    const HwTranscodeOptions& opts, bool rife_requested,
    int src_w, int src_h, int dst_w, int dst_h) noexcept {
    const bool vsr_first = opts.vsr_before_fg && !rife_requested;
    return detail::buildPipelinePlan(opts, vsr_first, true, src_w, src_h, dst_w, dst_h);
}

// Single predicate for "the RIFE route is requested": FRUC enabled with a
// configured TensorRT engine.
[[nodiscard]] inline bool rifeRouteRequested(const HwTranscodeOptions& opts) noexcept {
    return opts.fruc_enabled && !opts.rife_engine_path.empty();
}

// True exactly when the requested VSR-first order is overridden to FG-first.
[[nodiscard]] inline bool rifeOverridesOrder(const HwTranscodeOptions& opts) noexcept {
    return opts.vsr_before_fg && rifeRouteRequested(opts);
}

// Phase 14 (P-13): pipeline card editor model, shared by the Win32 GUI and the
// WebUI (exported through --schema-json).  The track always has six cards;
// only the two AI stages can exchange places, Decode/Encode are endpoints and
// TrueHDR/3D LUT stay downstream of the AI stages (colour-domain rule).
inline constexpr std::size_t kPipelineCardCount = 6;

[[nodiscard]] constexpr const char* pipelineStageName(PipelineStage stage) noexcept {
    switch (stage) {
        case PipelineStage::Decode: return "decode";
        case PipelineStage::Fruc: return "fruc";
        case PipelineStage::Vsr: return "vsr";
        case PipelineStage::TrueHdr: return "truehdr";
        case PipelineStage::Lut3D: return "lut3d";
        case PipelineStage::Encode: return "encode";
    }
    return "unknown";
}

namespace detail {

// Shared card-track builder: vsr_first selects the AI card order.
[[nodiscard]] inline std::array<PipelineStage, kPipelineCardCount> buildPipelineCardTrack(
    bool vsr_first) noexcept {
    const PipelineStage first = vsr_first ? PipelineStage::Vsr : PipelineStage::Fruc;
    const PipelineStage second = vsr_first ? PipelineStage::Fruc : PipelineStage::Vsr;
    return {PipelineStage::Decode, first, second, PipelineStage::TrueHdr,
            PipelineStage::Lut3D, PipelineStage::Encode};
}

}  // namespace detail

// Requested card order: Decode, the AI stages in `vsr_before_fg` order,
// TrueHDR, 3D LUT, Encode.  Disabled stages keep their card; the executable
// plan simply omits them.
[[nodiscard]] inline std::array<PipelineStage, kPipelineCardCount> pipelineCardTrack(
    const HwTranscodeOptions& opts) noexcept {
    return detail::buildPipelineCardTrack(opts.vsr_before_fg);
}

// Executed card order: mirrors effectivePipelinePlan -- the RIFE route forces
// the AI pair to FG-first, so the displayed track follows execution.
[[nodiscard]] inline std::array<PipelineStage, kPipelineCardCount> executedPipelineCardTrack(
    const HwTranscodeOptions& opts) noexcept {
    return detail::buildPipelineCardTrack(opts.vsr_before_fg && !rifeRouteRequested(opts));
}

// Stable reject-reason tokens; the UI layer maps them to localised text.
inline constexpr std::string_view kPipelineRejectEndpoints = "fixed-endpoints";
inline constexpr std::string_view kPipelineRejectAiOrder = "ai-order";
inline constexpr std::string_view kPipelineRejectColorAfterAi = "color-after-ai";
inline constexpr std::string_view kPipelineRejectColorOrder = "color-order";
inline constexpr std::string_view kPipelineRejectUnknownStage = "unknown-stage";

// Structural part of the card-order check: fixed endpoints and exactly one
// card per stage.  It needs neither source geometry nor a session, so callers
// can run it before creating any GPU resource.
[[nodiscard]] inline std::string_view pipelineOrderStructuralReason(
    std::span<const PipelineStage> requested) noexcept {
    if (requested.size() != kPipelineCardCount || requested.front() != PipelineStage::Decode ||
        requested.back() != PipelineStage::Encode) {
        return kPipelineRejectEndpoints;
    }
    std::array<bool, kPipelineCardCount> seen{};
    for (const PipelineStage stage : requested) {
        const auto index = static_cast<std::size_t>(stage);
        if (index >= seen.size() || seen[index]) return kPipelineRejectUnknownStage;
        seen[index] = true;
    }
    return {};
}

// Validates a requested card order against the REQUESTED plan that
// evaluatePipelinePlan() derives from the same options.  Returns an empty view
// when the order is consistent, otherwise the first conflict token.  Stages
// disabled in the plan are ignored, so a VSR/FG swap with VSR disabled is
// accepted (it has no effect).
//
// This is card-model validation, not a request-vs-execution check: the plan and
// the track come from the same options, so it cannot detect the RIFE override.
// The executed topology is effectivePipelinePlan().
[[nodiscard]] inline std::string_view pipelineOrderRejectReason(
    const HwTranscodeOptions& opts, std::span<const PipelineStage> requested,
    int src_w, int src_h, int dst_w, int dst_h) noexcept {
    if (const std::string_view structural = pipelineOrderStructuralReason(requested);
        !structural.empty()) {
        return structural;
    }
    const PipelinePlan plan = evaluatePipelinePlan(opts, src_w, src_h, dst_w, dst_h);
    const auto& stages = std::get<0>(plan);
    const std::size_t count = std::get<1>(plan);
    std::array<PipelineStage, kPipelineCardCount> filtered{};
    std::size_t filtered_count = 0;
    for (const PipelineStage stage : requested) {
        for (std::size_t i = 0; i < count; ++i) {
            if (stages[i] == stage) {
                filtered[filtered_count++] = stage;
                break;
            }
        }
    }
    if (filtered_count != count) return kPipelineRejectUnknownStage;
    for (std::size_t i = 0; i < count; ++i) {
        if (filtered[i] == stages[i]) continue;
        const bool requested_color =
            filtered[i] == PipelineStage::TrueHdr || filtered[i] == PipelineStage::Lut3D;
        const bool planned_ai = stages[i] == PipelineStage::Vsr || stages[i] == PipelineStage::Fruc;
        const bool planned_color = stages[i] == PipelineStage::TrueHdr || stages[i] == PipelineStage::Lut3D;
        if (requested_color && planned_ai) return kPipelineRejectColorAfterAi;
        if (requested_color && planned_color) return kPipelineRejectColorOrder;
        const bool ai_pair =
            (filtered[i] == PipelineStage::Vsr && stages[i] == PipelineStage::Fruc) ||
            (filtered[i] == PipelineStage::Fruc && stages[i] == PipelineStage::Vsr);
        if (ai_pair) return kPipelineRejectAiOrder;
        return kPipelineRejectEndpoints;
    }
    return {};
}

// Canonical single-line topology, used by the engine log and by tests that
// compare the requested card order with the executed plan.
[[nodiscard]] inline std::string formatPipelineTopology(const PipelinePlan& plan) {
    const auto& stages = std::get<0>(plan);
    const std::size_t count = std::get<1>(plan);
    std::string out = "[Pipeline] Topology:";
    for (std::size_t i = 0; i < count; ++i) {
        out += (i == 0) ? " " : " > ";
        out += pipelineStageName(stages[i]);
    }
    return out;
}

}  // namespace rtx
