// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "rtx/playback_pipeline.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <limits>
#include <string_view>

#include "bitstream.h"
#include "hw_transcode_internal.h"
#include "rtx/logger.h"
#include "rtx/nvidia_shim.h"
#include "rtx/param_schema.h"
#include "rtx/string_utils.h"
#if defined(_WIN32)
#include <dxgi.h>
#include <dxgi1_6.h>

#include "rtx/raii_owners.h"
#include "rtx/sys_dynload.h"
#endif

namespace rtx {

extern std::atomic<const char*> g_playback_stage;

namespace {

constexpr uint32_t kSlotCount = 3;
constexpr uint32_t kNoSlot = 0xFFFFFFFFu;
constexpr float kSdrNits = 100.0f;

// "vsr2x/q4/hdr1/interp:rife/k2": the stable gear token of playback.gear and
// playback.bridge (doc 13 §5.2).
std::string formatGear(const PlayerEnhancement& gear) {
    return std::format("vsr{}/q{}/hdr{}/interp:{}/k{}", playerVsrScaleToken(gear.vsr_scale),
                       gear.vsr_quality, gear.truehdr ? 1 : 0, playerInterpToken(gear.interp),
                       gear.interp_factor);
}

std::string gearDiff(const PlayerEnhancement& a, const PlayerEnhancement& b) {
    std::string diff;
    const auto add = [&diff](const char* name) {
        if (!diff.empty()) diff += ',';
        diff += name;
    };
    if (a.vsr_scale != b.vsr_scale || a.vsr_quality != b.vsr_quality) add("vsr");
    if (a.truehdr != b.truehdr) add("hdr");
    if (a.interp != b.interp || a.interp_factor != b.interp_factor) add("interp");
    return diff.empty() ? "none" : diff;
}

// The sid field is omitted until the composition root has handed the session id over.
std::string sidField(uint64_t sid) {
    return sid == 0 ? std::string{} : std::format("sid={} ", sid);
}

double elapsedMs(std::chrono::steady_clock::time_point started) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
}

#if defined(_WIN32)
// DXGI is reached through COM interfaces only; the factory entry point is resolved at run time, so the executable
// keeps no static dxgi import (AuditImports).
std::optional<double> detectDisplayPeakNitsWin32(Logger& logger, const std::uint8_t* luid, const void* monitor) noexcept {
    const auto unavailable = [&logger]() -> std::optional<double> {
        rtx::logWarn(logger, "playback: display peak luminance unavailable; gears fall back to 1000 nits");
        return std::nullopt;
    };
    IDXGIFactory1* raw_factory = nullptr;
    if (FAILED(rtx::sys::createDxgiFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&raw_factory))) ||
        raw_factory == nullptr) {
        return unavailable();
    }
    rtx::ComPtr<IDXGIFactory1> factory{raw_factory};
    for (UINT adapter_index = 0;; ++adapter_index) {
        IDXGIAdapter1* raw_adapter = nullptr;
        if (factory->EnumAdapters1(adapter_index, &raw_adapter) != S_OK) break;
        rtx::ComPtr<IDXGIAdapter1> adapter{raw_adapter};
        DXGI_ADAPTER_DESC1 adapter_desc{};
        if (luid != nullptr &&
            (FAILED(adapter->GetDesc1(&adapter_desc)) || std::memcmp(&adapter_desc.AdapterLuid, luid, 8u) != 0)) {
            continue;
        }
        for (UINT output_index = 0;; ++output_index) {
            IDXGIOutput* raw_output = nullptr;
            if (adapter->EnumOutputs(output_index, &raw_output) != S_OK) break;
            rtx::ComPtr<IDXGIOutput> output{raw_output};
            DXGI_OUTPUT_DESC output_desc{};
            const bool selected = SUCCEEDED(output->GetDesc(&output_desc)) &&
                                  (monitor != nullptr ? static_cast<const void*>(output_desc.Monitor) == monitor
                                                      : output_desc.AttachedToDesktop);
            if (!selected) continue;
            IDXGIOutput6* raw_output6 = nullptr;
            DXGI_OUTPUT_DESC1 desc{};
            if (SUCCEEDED(output->QueryInterface(__uuidof(IDXGIOutput6), reinterpret_cast<void**>(&raw_output6))) &&
                raw_output6 != nullptr) {
                rtx::ComPtr<IDXGIOutput6> output6{raw_output6};
                if (SUCCEEDED(output6->GetDesc1(&desc))) {
                    return rtx::playerPeakNitsFromDisplay(desc.MaxFullFrameLuminance, desc.MaxLuminance)
                        .or_else(unavailable);
                }
            }
            return unavailable();
        }
        if (luid != nullptr) break;
    }
    return unavailable();
}
#endif

// Creates the bridge for the requested shape, then initialises RIFE on it. A failed build is reported, never
// degraded: SPEC 3.3 forbids retrying without the requested gears. Touches no pipeline state.
BridgeBuild buildBridge(NgxRemasterBridge& loader, const RtxNgxBridgeConfig& config,
                        bool want_rife, const std::string& rife_request, uint32_t src_w, uint32_t src_h) {
    std::string notes;
    const bool enhanced = config.output_width != config.input_width || config.output_height != config.input_height ||
                          config.enable_truehdr != 0;
    RtxNgxBridge* raw = nullptr;
    if (loader.create(&config, &raw) != RTX_OK || raw == nullptr) {
        notes += (enhanced ? "super-resolution/TrueHDR unavailable: " : "playback bridge unavailable: ") +
                 std::string(loader.lastError(nullptr)) + "; ";
        return {nullptr, config, false, notes};
    }
    bool rife_ready = false;
    if (want_rife) {
        if (!loader.hasRifeExApi()) {
            notes += "RIFE unavailable: RIFE API unavailable; ";
        } else {
            const std::string engine = str::pathToUtf8(resolveDefaultRifeEnginePath(rife_request, src_w, src_h));
            const bool large = src_w >= 2560u || src_h >= 2160u || src_w * src_h >= 2560u * 1440u;
            RtxRifeInitConfig cfg{};
            cfg.struct_size = sizeof(RtxRifeInitConfig);
            cfg.width = src_w;
            cfg.height = src_h;
            cfg.scale = large ? 0.5f : 1.0f;
            cfg.align_mod = 128u;
            cfg.reflect_padding = 1;
            uint64_t trt_peak_bytes = 0;
            if (loader.initRifeEx(raw, engine.c_str(), &cfg, &trt_peak_bytes) != RTX_OK) {
                notes += "RIFE unavailable: " + std::string(loader.lastError(raw)) + "; ";
            } else {
                rife_ready = true;
            }
        }
    }
    return {raw, config, rife_ready, notes};
}

}  // namespace

Result<std::shared_ptr<PlaybackPipeline>> PlaybackPipeline::create(Logger& logger,
                                                                   const MediaInfo& info,
                                                                   std::move_only_function<void()> on_frame,
                                                                   PlayerEnhancement initial, bool headless,
                                                                   const void* monitor) {
    NvidiaShim shim;
    std::string shim_error;
    if (!shim.open(&shim_error)) {
        return err(ErrorCode::DllMissing, "rtx_shim unavailable: " + shim_error);
    }
    RtxDiagnostics diagnostics{};
    if (shim.probe(&diagnostics) != RTX_OK) {
        return err(ErrorCode::Unsupported, "rtx_shim probe failed");
    }
    auto loader = std::make_shared<NgxRemasterBridge>();
    std::string bridge_error;
    if (!loader->open(&bridge_error) || !loader->hasPlaybackPackApi()) {
        return err(ErrorCode::DllMissing, "rtx_ngx_bridge.dll unavailable: " + bridge_error);
    }
    auto pipeline = std::shared_ptr<PlaybackPipeline>(new PlaybackPipeline(logger));
    std::memcpy(pipeline->luid_.data(), diagnostics.device.luid, pipeline->luid_.size());
    pipeline->luid_node_mask_ = diagnostics.device.luid_node_mask;
    pipeline->loader_ = std::move(loader);
    pipeline->src_w_ = static_cast<int32_t>(info.width);
    pipeline->src_h_ = static_cast<int32_t>(info.height);
    const auto& color = info.color;
    const TransferFunction transfer = std::get<1>(color);
    const MatrixCoefficients matrix = std::get<2>(color);
    const ColorRange range = std::get<3>(color);
    pipeline->full_range_ = range == ColorRange::Full ? 1 : 0;
    pipeline->matrix_ = matrix == MatrixCoefficients::BT2020NC ? 1 : 0;
    pipeline->source_pq_ = transfer == TransferFunction::SMPTE2084;
    pipeline->source_nits_ = info.hdr.cll.first > 0 ? static_cast<float>(info.hdr.cll.first) : kSdrNits;
    if (info.frame_rate.valid() && info.frame_rate.num > 0) {
        pipeline->frame_step_90k_ = 90000 * info.frame_rate.den / info.frame_rate.num;
        pipeline->source_fps_ = static_cast<double>(info.frame_rate.num) / static_cast<double>(info.frame_rate.den);
    }
    pipeline->source_10bit_ = info.bit_depth > 8;
    pipeline->source_codec_ = info.codec;
    pipeline->source_frame_rate_ = info.frame_rate;
    pipeline->source_color_ = info.color;
    pipeline->source_hdr_ = info.hdr;
    pipeline->on_frame_ = std::move(on_frame);
    pipeline->requested_ = std::move(initial);
    pipeline->headless_ = headless;
    pipeline->display_peak_nits_ = detectDisplayPeakNits(logger, pipeline->luid_.data(), monitor);
    // Build the bridge before the session starts its audio clock; a first-frame build stalls video while audio runs.
    pipeline->applyRequest(RtxFrameDesc{});
    if (pipeline->fatal_) return std::unexpected(*pipeline->fatal_);
    return pipeline;
}

PlaybackPipeline::~PlaybackPipeline() = default;

Result<PresentDisposition> PlaybackPipeline::presentFrame(const RtxFrameDesc& frame, int64_t, uint64_t) {
    return presentFrame(frame);
}

VideoFrameSink PlaybackPipeline::sink() {
    // Non-owning proxy: the handle stores this raw pointer, so the session must be destroyed before the
    // pipeline (same contract as the previous capturing closures). No allocation or ownership transfer.
    return this;
}

FrameInterpolator PlaybackPipeline::interpolator() {
    return [this](const RtxFrameDesc& prev, const RtxFrameDesc& next, uint32_t factor,
                  std::span<RtxFrameDesc> out) -> std::expected<uint32_t, FrameOutcome> {
        return interpolateFrames(prev, next, factor, out);
    };
}

PlaybackFrameBorrow PlaybackPipeline::borrow() {
    return [this](std::uint32_t& slot, PreviewSlotBorrow& borrow, PlaybackFrameInfo& frame) -> bool {
        std::shared_ptr<RtxNgxBridge> bridge;
        PreviewSlotFlags flags;
        uint32_t latest = 0;
        PlaybackFrameInfo info{};
        {
            std::lock_guard<std::mutex> lock(publish_mutex_);
            // Dedupe by "already handed this publication", not by slot number: the ring wraps and
            // re-publishes the same slot with new content (handed_ is reset on publish).
            if (!published_ || (latest_slot_ == slot && handed_[latest_slot_])) {
                return false;
            }
            bridge = published_bridge_;
            flags = published_flags_;
            latest = latest_slot_;
            info = frame_info_[latest];
            handed_[latest] = true;
        }
        void* device = nullptr;
        void* resource = nullptr;
        std::uint32_t pitch = 0;
        std::shared_ptr<void> keepalive;
        // Pinned while the local bridge copy still keeps the NGX bridge alive; the GUI drops it after its own AddRef.
        if (loader_->borrowPreview(bridge.get(), latest, &device, &resource, &pitch) == RTX_OK && resource != nullptr) {
            keepalive = loader_->retainPreview(device, resource);
        }
        if (!keepalive) {
            std::lock_guard<std::mutex> lock(publish_mutex_);
            handed_[latest] = false;
            if (latest_slot_ != latest) (*flags)[latest].store(0, std::memory_order_release);
            return false;
        }
        slot = latest;
        borrow = {device, resource, pitch, flags, std::move(keepalive)};
        frame = info;
        return true;
    };
}

void PlaybackPipeline::setHold(std::function<void(bool)> hold) {
    std::lock_guard<std::mutex> lock(control_mutex_);
    hold_ = std::move(hold);
}

void PlaybackPipeline::setOutput(std::filesystem::path path) {
    output_path_ = std::move(path);
}

// Video worker (first presented frame): opens the NVENC session for the source codec and bit depth, then the
// fragmented muxer with the encoder's sequence header. The frame's format is authoritative for all later frames:
// without VSR/TrueHDR the geometry and pixel format never change.
Result<void> PlaybackPipeline::openOutputEncoder(const RtxFrameDesc& frame) {
    output_shim_ = std::make_unique<NvidiaShim>();
    std::string shim_error;
    if (!output_shim_->open(&shim_error)) {
        return err(ErrorCode::DllMissing, "play-output: rtx_shim unavailable", shim_error);
    }
    const int32_t codec = encoderCodec(source_codec_);
    if (codec < 0) return err(ErrorCode::Unsupported, "play-output: source codec has no encoder");
    RtxEncoderConfig config{};
    config.codec = codec;
    config.width = frame.width;
    config.height = frame.height;
    config.fps_num = source_frame_rate_.valid() && source_frame_rate_.num > 0
                         ? static_cast<int32_t>(source_frame_rate_.num)
                         : 30;
    config.fps_den = source_frame_rate_.valid() && source_frame_rate_.den > 0
                         ? static_cast<int32_t>(source_frame_rate_.den)
                         : 1;
    config.preset = 5;
    config.input_format = frame.format;
    config.gop_length = std::max(1, config.fps_num / std::max(1, config.fps_den));
    config.rate_control = RTX_RC_CQ;
    config.qp = 22;
    config.spatial_aq = 1;
    config.aq_strength = 8;
    config.hdr = toShimHdr(source_hdr_);
    RtxEncoder* raw = nullptr;
    const RtxResult created = output_shim_->encoderCreate(&config, &raw);
    if (created != RTX_OK || raw == nullptr) {
        const char* detail = output_shim_->encoderLastError(nullptr);
        output_shim_.reset();
        return err(mapShimResult(created), "play-output: cannot open the encoder", detail ? detail : "");
    }
    output_encoder_ = {raw, [shim = output_shim_.get()](RtxEncoder* encoder) { shim->encoderDestroy(encoder); }};

    size_t header_size = 0;
    if (output_shim_->encoderSequenceHeader(raw, nullptr, 0, &header_size) != RTX_OK || header_size == 0) {
        return err(ErrorCode::Internal, "play-output: encoder sequence header missing",
                   output_shim_->encoderLastError(raw));
    }
    std::vector<uint8_t> header(header_size);
    if (output_shim_->encoderSequenceHeader(raw, header.data(), header.size(), &header_size) != RTX_OK) {
        return err(ErrorCode::Internal, "play-output: cannot fetch the encoder sequence header",
                   output_shim_->encoderLastError(raw));
    }
    header.resize(header_size);

    MediaInfo output_info;
    output_info.codec = source_codec_;
    output_info.video_codec = videoCodecName(source_codec_);
    output_info.width = frame.width;
    output_info.height = frame.height;
    output_info.bit_depth = frame.format == RTX_PIXEL_P010 ? 10 : 8;
    output_info.frame_rate = source_frame_rate_;
    output_info.time_base = kTimeBase90k;
    output_info.color = source_color_;
    output_info.annex_b = source_codec_ != VideoCodec::AV1;
    output_info.extradata =
        source_codec_ == VideoCodec::AV1
            ? makeAv1ConfigRecord(header.data(), header.size(), output_info.bit_depth > 8)
            : (source_codec_ == VideoCodec::HEVC ? makeHevcConfigRecord(header.data(), header.size())
                                                : makeAvcConfigRecord(header.data(), header.size()));
    if (output_info.extradata.empty()) return err(ErrorCode::Internal, "play-output: cannot build the codec record");
    output_muxer_ = makeFfmpegMuxer();
    return output_muxer_->open(output_path_, output_info, source_hdr_, /*fragmented=*/true);
}

Result<void> PlaybackPipeline::writeOutput(const RtxFrameDesc& frame) {
    if (output_path_.empty()) return {};
    if (!output_encoder_) {
        const Result<void> opened = openOutputEncoder(frame);
        if (!opened.has_value()) return opened;
    }
    RtxPacketDesc packet{};
    const RtxResult encoded = output_shim_->encoderEncode(output_encoder_.get(), &frame, &packet);
    if (encoded == RTX_ERR_NOT_FOUND) return {};  // the encoder buffered the frame; no bitstream yet
    if (encoded != RTX_OK) {
        return err(mapShimResult(encoded), "play-output: encode failed",
                   output_shim_->encoderLastError(output_encoder_.get()));
    }
    if (packet.size == 0) return {};
    Packet out;
    out.data.assign(packet.data, packet.data + packet.size);
    out.pts = packet.pts;
    out.dts = packet.dts;
    out.duration = packet.duration;
    out.keyframe = packet.keyframe != 0;
    out.time_base = kTimeBase90k;
    return output_muxer_->writePacket(out);
}

Result<void> PlaybackPipeline::closeOutput() {
    Result<void> result;
    if (output_encoder_) {
        for (int attempt = 0; attempt < 8 && output_muxer_; ++attempt) {
            RtxPacketDesc packet{};
            const RtxResult flushed = output_shim_->encoderFlush(output_encoder_.get(), &packet);
            if (flushed == RTX_ERR_NOT_FOUND) break;
            if (flushed != RTX_OK) {
                result = err(mapShimResult(flushed), "play-output: encoder flush failed",
                             output_shim_->encoderLastError(output_encoder_.get()));
                break;
            }
            if (packet.size == 0) continue;
            Packet out;
            out.data.assign(packet.data, packet.data + packet.size);
            out.pts = packet.pts;
            out.dts = packet.dts;
            out.duration = packet.duration;
            out.keyframe = packet.keyframe != 0;
            out.time_base = kTimeBase90k;
            const Result<void> written = output_muxer_->writePacket(out);
            if (!written.has_value()) {
                result = written;
                break;
            }
        }
        output_encoder_.reset();
    }
    if (output_muxer_) {
        const Result<void> finalized = output_muxer_->finalize();
        if (result.has_value()) result = finalized;
        output_muxer_.reset();
    }
    output_shim_.reset();
    output_path_.clear();
    return result;
}

void PlaybackPipeline::request(const PlayerEnhancement& enhancement) {
    std::lock_guard<std::mutex> lock(control_mutex_);
    requested_ = enhancement;
    requested_dirty_ = true;
    if (enhancement.target_fps <= 0) governor_note_.clear();
}

PlayerEnhancement PlaybackPipeline::applied() const {
    std::lock_guard<std::mutex> lock(control_mutex_);
    return applied_;
}

std::string PlaybackPipeline::note() const {
    std::lock_guard<std::mutex> lock(control_mutex_);
    return note_;
}

#if defined(_WIN32)
std::optional<double> PlaybackPipeline::detectDisplayPeakNits(Logger& logger, const std::uint8_t* luid,
                                                              const void* monitor) noexcept {
    return detectDisplayPeakNitsWin32(logger, luid, monitor);
}
#else
std::optional<double> PlaybackPipeline::detectDisplayPeakNits(Logger&, const std::uint8_t*,
                                                              const void*) noexcept {
    return std::nullopt;
}
#endif

// Video worker: resolves the request into a bridge shape and rebuilds synchronously when it differs from the active
// bridge. Playback is held around the rebuild (SPEC 3.3): the session freezes its clock, audio and presentation
// until the new bridge is ready, so audio and video stay in sync across the pause.
// Video worker: runs the work with the session held (SPEC 3.3): clock, audio and presentation stay frozen until
// the new bridge is built and warmed.
void PlaybackPipeline::underHold(std::move_only_function<void()> work) {
    std::function<void(bool)> hold;
    {
        std::lock_guard<std::mutex> lock(control_mutex_);
        hold = hold_;
    }
    rtx::logInfo(logger_, "playback: hold on");
    if (hold) hold(true);
    try {
        work();
    } catch (...) {
        if (hold) hold(false);
        rtx::logInfo(logger_, "playback: hold off (exception)");
        throw;
    }
    if (hold) hold(false);
    rtx::logInfo(logger_, "playback: hold off");
}

void PlaybackPipeline::applyRequest(const RtxFrameDesc& frame) {
    PlayerEnhancement want;
    {
        std::lock_guard<std::mutex> lock(control_mutex_);
        if (!requested_dirty_) return;
        requested_dirty_ = false;
        want = requested_;
    }
    if (want.target_fps != target_fps_) {
        target_fps_ = want.target_fps;
        auto_gear_ = playerStartAutoGear(src_h_);
        // RIFE takes 8-bit NV12 input: 10-bit sources start auto gears on NVOFA, the method they can run.
        if (source_10bit_) std::get<2>(auto_gear_) = true;
    }
    auto_request_ = want;
    const PlayerEnhancement requested_gear = want;
    const int32_t bridge_peak = playerBridgePeakNits(want, display_peak_nits_);
    want.peak_nits = static_cast<double>(bridge_peak);
    want = resolvePlayerGears(want, source_fps_, auto_gear_);
    if (want.interp == PlayerInterp::Rife && source_10bit_) {
        // Manual RIFE on a 10-bit source is reported, never swapped for NVOFA (SPEC 3.3).
        fatal_ = Error{ErrorCode::NgxFailure, "RIFE bridge build failed", "RIFE needs an 8-bit source; "};
        return;
    }
    goal_fps_ = want.target_fps > 0 ? playerGoalFps(want, source_fps_) : 0.0;
    window_frames_ = 0;
    window_media_90k_ = 0;
    int32_t out_w = src_w_;
    int32_t out_h = src_h_;
    const bool vsr_wanted = want.vsr_scale != PlayerVsrScale::Off;
    if (vsr_wanted) std::tie(out_w, out_h) = playerOutputSize(src_w_, src_h_, want.vsr_scale);
    const bool vsr = vsr_wanted && (out_w > src_w_ || out_h > src_h_);
    const bool truehdr = want.truehdr && !source_pq_;
    const uint32_t quality = vsr ? static_cast<uint32_t>(want.vsr_quality) : 0u;
    const bool want_rife = want.interp == PlayerInterp::Rife;
    const int32_t peak = bridge_peak;
    const bool same_shape = bridge_ && vsr == vsr_ && truehdr == truehdr_ && quality == quality_ &&
                            (!truehdr || peak == bridge_peak_nits_) &&
                            static_cast<uint32_t>(out_w) == out_w_ && static_cast<uint32_t>(out_h) == out_h_ &&
                            (!want_rife || rife_ready_);
    if (same_shape) {
        active_gear_ = auto_gear_;
        PlayerInterp running = PlayerInterp::Off;
        {
            std::lock_guard<std::mutex> lock(control_mutex_);
            running = applied_.interp;
        }
        publishApplied(want, "");
        // Interpolation switched on without a rebuild: its first pass is still unpaid.
        if (want.interp != PlayerInterp::Off && want.interp != running) warm_ = false;
        return;
    }
    RtxNgxBridgeConfig config{};
    std::memcpy(config.luid, luid_.data(), sizeof(config.luid));
    config.luid_node_mask = luid_node_mask_;
    config.input_width = src_w_;
    config.input_height = src_h_;
    config.output_width = out_w;
    config.output_height = out_h;
    config.vsr_quality = vsr ? want.vsr_quality : 0;
    config.enable_truehdr = truehdr ? 1 : 0;
    config.max_luminance = peak;
    config.reserved[0] = 1u;
    logEvent(logger_, "playback.bridge", "op=build phase=begin {}bgen={} reason={} req={} old={}",
             sidField(sid_), bridge_generation_,
             requested_gear.target_fps > 0 ? "auto_gear" : "gear",
             formatGear(requested_gear), formatGear(applied()));
    const auto build_started = std::chrono::steady_clock::now();
    // The running bridge stays alive through the build, so a failed VSR build keeps the running gears.
    underHold([&] {
        // NGX admits one live TrueHDR feature per process, so a bridge that hands TrueHDR over (on either side)
        // must be released before its successor is created (ISSUE-029).
        if (truehdr || truehdr_) releaseActiveBridge();
        adoptBuild(buildBridge(*loader_, config, want.interp == PlayerInterp::Rife,
                               str::pathToUtf8(want.rife_engine), static_cast<uint32_t>(src_w_),
                               static_cast<uint32_t>(src_h_)), want);
        // warmBridge reads only pitches/format (never frame.planes), so it is safe even when the generation
        // check in presentFrame rejects this frame after the rebuild.
        if (bridge_ && frame.pitches[0] > 0) warmBridge(frame);
    });
    const bool built = bridge_ != nullptr && !fatal_;
    logEvent(logger_, "playback.bridge", "op=build phase=end {}bgen={} app={} ms={:.1f} result={} err={}",
             sidField(sid_), bridge_generation_, formatGear(applied()), elapsedMs(build_started),
             built ? "ok" : "fail",
             built ? "Ok" : errorCodeName(fatal_ ? fatal_->code : ErrorCode::NgxFailure));
}

// Video worker: takes over a finished build. A failed VSR build keeps the running bridge and reports the gears it
// still runs. With no bridge left to present through the failure is fatal; TrueHDR and RIFE never degrade (SPEC 3.3).
void PlaybackPipeline::adoptBuild(const BridgeBuild& built, const PlayerEnhancement& want) {
    auto [raw, config, rife_ready, notes] = built;
    if (raw == nullptr) {
        if (!bridge_) {
            fatal_ = Error{ErrorCode::NgxFailure,
                           config.enable_truehdr != 0 ? "TrueHDR bridge build failed" : "playback bridge unavailable",
                           notes};
        }
        publishApplied(applied(), notes);
        return;
    }
    retired_bridge_ = std::move(bridge_);
    bridge_ = std::shared_ptr<RtxNgxBridge>(raw, [loader = loader_](RtxNgxBridge* b) { loader->releaseBridge(b); });
    bumpBridgeGeneration();
    flags_ = std::make_shared<std::array<std::atomic<std::uint32_t>, kSlotCount>>();
    out_w_ = static_cast<uint32_t>(config.output_width);
    out_h_ = static_cast<uint32_t>(config.output_height);
    vsr_ = config.output_width > config.input_width || config.output_height > config.input_height;
    quality_ = static_cast<uint32_t>(config.vsr_quality);
    truehdr_ = config.enable_truehdr != 0;
    bridge_peak_nits_ = config.max_luminance != 0 ? config.max_luminance : 1000;
    enhanced_ = vsr_ || truehdr_;
    rife_ready_ = rife_ready;
    force_reset_ = true;
    rtx::resetShotSegmenter(interpSegmenter_);
    warm_ = false;
    active_gear_ = auto_gear_;
    if (want.interp == PlayerInterp::Rife && !rife_ready) {
        if (want.target_fps > 0 && !std::get<2>(auto_gear_)) {
            // Auto gears start on RIFE but select NVOFA when no RIFE engine loads (SPEC 3.3); the notes carry the reason.
            auto_gear_ = {std::get<0>(auto_gear_), std::get<1>(auto_gear_), true};
            active_gear_ = auto_gear_;
            publishApplied(resolvePlayerGears(want, source_fps_, auto_gear_), notes);
            return;
        }
        fatal_ = Error{ErrorCode::NgxFailure, "RIFE bridge build failed", notes};
    }
    publishApplied(want, notes);
}

// Video worker: drops every reference to the active bridge so its NGX features are destroyed before a successor is
// created. Nothing is published until the next build is adopted.
void PlaybackPipeline::releaseActiveBridge() {
    logEvent(logger_, "playback.bridge", "op=retire phase=begin {}bgen={}", sidField(sid_),
             bridge_generation_);
    const auto retire_started = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(publish_mutex_);
        published_ = false;
        published_bridge_.reset();
    }
    retired_bridge_.reset();
    bridge_.reset();
    bumpBridgeGeneration();
    enhanced_ = false;
    vsr_ = false;
    truehdr_ = false;
    rife_ready_ = false;
    logEvent(logger_, "playback.bridge", "op=retire phase=end {}bgen={} ms={:.1f}", sidField(sid_),
             bridge_generation_, elapsedMs(retire_started));
}

// Video worker: a bridge identity change invalidates every synthetic frame that views the old interp slots.
void PlaybackPipeline::bumpBridgeGeneration() noexcept { ++bridge_generation_; }

// Video worker: records the gears actually running and the reason for any fallback.
void PlaybackPipeline::publishApplied(const PlayerEnhancement& want, const std::string& notes) {
    peak_nits_ = static_cast<float>(want.peak_nits.value_or(playerPeakNits(display_peak_nits_)));
    PlayerEnhancement eff = want;
    std::string text = notes;
    if (bridge_) {
        if (!vsr_) eff.vsr_scale = PlayerVsrScale::Off;
        eff.truehdr = truehdr_;
        if (eff.interp == PlayerInterp::Rife && !rife_ready_) eff.interp = PlayerInterp::Off;
    } else {
        eff.vsr_scale = PlayerVsrScale::Off;
        eff.truehdr = false;
        eff.interp = PlayerInterp::Off;
    }
    PlayerEnhancement requested{};
    {
        std::lock_guard<std::mutex> lock(control_mutex_);
        requested = requested_;
        applied_ = eff;
        note_ = text.empty() ? governor_note_ : std::move(text);
    }
    logEvent(logger_, "playback.gear", "{}bgen={} req={} app={} diff={} reason={}{}", sidField(sid_),
             bridge_generation_, formatGear(requested), formatGear(eff),
             gearDiff(requested, eff), requested.target_fps > 0 ? "auto_gear" : "gear",
             notes.empty() ? std::string{} : std::format(" note=\"{}\"", logEventText(notes)));
}

// Video worker: the first remaster and the first interpolation on a new bridge pay for NGX, NVOFA and RIFE warm-up
// (module and kernel loads). One discarded pass over the interp slots, inside a hold, moves that cost out of the
// first presented frame (ISSUE-026 d).
void PlaybackPipeline::warmBridge(const RtxFrameDesc& frame) {
    warm_ = true;
    logEvent(logger_, "playback.bridge", "op=warm phase=begin {}bgen={}", sidField(sid_),
             bridge_generation_);
    const auto warm_started = std::chrono::steady_clock::now();
    const std::shared_ptr<RtxNgxBridge> bridge = bridge_;
    const uint32_t pitch = frame.pitches[0];
    const uint32_t height = static_cast<uint32_t>(src_h_);
    const uint64_t first = loader_->getInterpSlot(bridge.get(), 0u, pitch, height);
    const uint64_t second = loader_->getInterpSlot(bridge.get(), 1u, pitch, height);
    const uint64_t out = loader_->getInterpSlot(bridge.get(), 2u, pitch, height);
    if (first != 0 && second != 0) {
        if (enhanced_) {
            RtxNgxRemasterInput input{};
            input.y_plane = first;
            input.uv_plane = first + static_cast<uint64_t>(pitch) * height;
            input.y_pitch = pitch;
            input.uv_pitch = pitch;
            input.format = frame.format;
            input.full_range = full_range_;
            input.matrix = matrix_;
            input.split_x_norm = -1.0f;
            input.reset_temporal = 1;
            input.width = static_cast<uint32_t>(src_w_);
            input.height = static_cast<uint32_t>(src_h_);
            RtxNgxRemasterOutput output{};
            (void)loader_->remaster(bridge.get(), &input, &output, nullptr);
        }
        PlayerInterp method = PlayerInterp::Off;
        {
            std::lock_guard<std::mutex> lock(control_mutex_);
            method = applied_.interp;
        }
        const uint64_t plane = static_cast<uint64_t>(pitch) * height;
        if (method == PlayerInterp::Nvofa) {
            if (frame.format == static_cast<int32_t>(RTX_PIXEL_P010)) {
                (void)loader_->interpolateP010Ex(bridge.get(), first, first + plane, second, second + plane, pitch,
                                                static_cast<uint32_t>(src_w_), static_cast<uint32_t>(src_h_),
                                                0.5f, out, out + plane, /*temporal_hints=*/1,
                                                source_pq_ ? rtx::kPqSceneMaxSampleVal : 255);
            } else {
                (void)loader_->interpolateNv12Ex(bridge.get(), first, second, pitch, 0.5f, out, /*temporal_hints=*/1, /*block_warp=*/0);
            }
        } else if (method == PlayerInterp::Rife && frame.format != static_cast<int32_t>(RTX_PIXEL_P010)) {
            int32_t scene_cut = 0;
            (void)loader_->interpolateRife(bridge.get(), first, second, pitch, 0.5f, out, full_range_, &scene_cut);
        }
    }
    logEvent(logger_, "playback.bridge", "op=warm phase=end {}bgen={} ms={:.1f}", sidField(sid_),
             bridge_generation_, elapsedMs(warm_started));
}

void PlaybackPipeline::publish(uint32_t slot, const PlaybackFrameInfo& info) {
    std::lock_guard<std::mutex> lock(publish_mutex_);
    // A superseded slot the GUI never borrowed has no owner left. Without this release the ring runs dry after
    // kSlotCount frames and the picture freezes. Headless sessions never lend slots, so they always release.
    if (published_ && published_flags_ == flags_ && (headless_ || !handed_[latest_slot_])) {
        (*flags_)[latest_slot_].store(0, std::memory_order_release);
    }
    published_bridge_ = bridge_;
    published_flags_ = flags_;
    published_out_h_ = out_h_;
    frame_info_[slot] = info;
    handed_[slot] = false;
    latest_slot_ = slot;
    published_ = true;
}

bool PlaybackPipeline::readbackLatest(std::vector<uint8_t>& rows, uint32_t& pitch, PlaybackFrameInfo& frame) const {
    std::shared_ptr<RtxNgxBridge> bridge;
    uint32_t latest = 0;
    uint32_t ring_h = 0;
    {
        std::lock_guard<std::mutex> lock(publish_mutex_);
        if (!published_) return false;
        bridge = published_bridge_;
        latest = latest_slot_;
        ring_h = published_out_h_;
        frame = frame_info_[latest];
    }
    uint64_t device = 0;
    if (loader_->previewBuffer(bridge.get(), latest, &device, &pitch) != RTX_OK) return false;
    rows.resize(static_cast<size_t>(pitch) * ring_h);
    return loader_->downloadPreview(bridge.get(), rows.data(), rows.size()) == RTX_OK;
}

// Video worker: auto-gear governor. Counts presented frames over 2 s of presented media time and steps the ladder
// down when the measured rate is below the goal. Frames the session dropped while late still advance the window
// through the gap they leave; a pause or a rebuild hold presents nothing and so costs nothing.
void PlaybackPipeline::observeOutput(const RtxFrameDesc& frame) {
    if (goal_fps_ <= 0.0 || active_gear_ != auto_gear_) {
        window_frames_ = 0;
        window_media_90k_ = 0;
        return;
    }
    if (window_frames_ > 0) {
        // A backward jump (restart) adds nothing; a forward seek counts as at most three frames.
        window_media_90k_ += std::clamp<int64_t>(frame.pts - window_last_pts_90k_, 0, 3 * frame_step_90k_);
    }
    window_last_pts_90k_ = frame.pts;
    ++window_frames_;
    if (window_media_90k_ < 2 * 90000) return;

    const double measured =
        static_cast<double>(window_frames_ - 1u) * 90000.0 / static_cast<double>(window_media_90k_);
    window_frames_ = 0;
    window_media_90k_ = 0;
    const auto next = nextPlayerAutoGear(auto_request_, source_fps_, src_h_, auto_gear_, measured);
    rtx::logInfo(logger_, std::format("playback: auto gears measured {:.1f} fps of goal {:.0f}: {}", measured, goal_fps_,
                             next == auto_gear_ ? "holding" : "stepping down"));
    if (next == auto_gear_) return;
    const PlayerEnhancement before = resolvePlayerGears(auto_request_, source_fps_, auto_gear_);
    auto_gear_ = next;
    const PlayerEnhancement after = resolvePlayerGears(auto_request_, source_fps_, auto_gear_);
    std::string change = "gears changed";
    if (after.interp_factor != before.interp_factor) {
        change = std::format("interpolation {} -> {}", before.interp_factor, after.interp_factor);
    } else if (after.vsr_scale != before.vsr_scale) {
        change = std::format("vsr scale {} -> {}",
                             static_cast<int>(before.vsr_scale), static_cast<int>(after.vsr_scale));
    }
    std::lock_guard<std::mutex> lock(control_mutex_);
    governor_note_ = std::format("auto gears stepped down: measured {:.1f} fps of goal {:.0f}; {}",
                                 measured, goal_fps_, change);
    requested_dirty_ = true;
}

// Video worker: remasters (when VSR or TrueHDR is active) and packs one decoded or interpolated frame into a
// preview slot. Recoverable failures drop the frame and keep the session running; device loss and a failing
// TrueHDR remaster are fatal and reach the session through the error channel.
Result<PresentDisposition> PlaybackPipeline::presentFrame(const RtxFrameDesc& frame) {
    const uint64_t generation_before = bridge_generation_;
    g_playback_stage.store("present.applyRequest");
    applyRequest(frame);
    if (fatal_) return std::unexpected(*fatal_);
    if (!bridge_) return std::unexpected(Error{ErrorCode::Internal, "playback bridge missing"});
    // A synthetic frame is a raw view of the bridge's interp slot. applyRequest above may have replaced or
    // released that bridge (TrueHDR hands over before building), and an earlier rebuild may have gone unnoticed
    // by the session (the auto-gear governor does not bump the interpolation generation): never hand such a
    // frame's planes to the bridge.
    if (!acceptFrameGeneration(frame.fence_value, generation_before, bridge_generation_,
                               frame.slot_index == kSyntheticSlot)) {
        if (stale_.fetch_add(1, std::memory_order_relaxed) == 0) {
            logEvent(logger_, "playback.fail",
                     "{}bgen={} stage=present err=StaleGeneration n=1 first=1", sidField(sid_),
                     bridge_generation_);
        }
        return PresentDisposition::DroppedRecoverable;
    }
    // The first frame on a new bridge, or after interpolation switched on without a rebuild.
    if (!warm_ && frame.pitches[0] > 0) underHold([&] { warmBridge(frame); });

    bool reset = force_reset_;
    if (have_last_pts_) {
        const int64_t delta = frame.pts - last_pts_90k_;
        if (delta < -frame_step_90k_ / 2 || delta > 3 * frame_step_90k_) reset = true;
    }
    have_last_pts_ = true;
    last_pts_90k_ = frame.pts;
    force_reset_ = false;

    const std::shared_ptr<RtxNgxBridge> bridge = bridge_;
    uint32_t slot = kNoSlot;
    for (uint32_t i = 0; i < kSlotCount; ++i) {
        std::uint32_t expected = 0;
        if ((*flags_)[i].compare_exchange_strong(expected, 1u, std::memory_order_acq_rel)) {
            slot = i;
            break;
        }
    }
    if (slot == kNoSlot) {
        if (dropped_.fetch_add(1, std::memory_order_relaxed) == 0) {
            logEvent(logger_, "playback.fail",
                     "{}bgen={} stage=present err=NoFreeSlot n=1 first=1", sidField(sid_),
                     bridge_generation_);
        }
        return PresentDisposition::DroppedRecoverable;
    }

    int32_t status = RTX_OK;
    PlaybackFrameInfo info{};
    g_playback_stage.store(enhanced_ ? "present.remaster" : "present.pack");
    if (!enhanced_) {
        status = loader_->playbackPack(bridge.get(), frame.planes[0], frame.planes[1], frame.pitches[0],
                                       frame.pitches[1], static_cast<uint32_t>(frame.width),
                                       static_cast<uint32_t>(frame.height), frame.format, full_range_, matrix_, slot);
        info = {static_cast<uint32_t>(frame.width), static_cast<uint32_t>(frame.height), source_pq_,
                source_pq_ ? source_nits_ : kSdrNits};
    } else {
        RtxNgxRemasterInput input{};
        input.y_plane = frame.planes[0];
        input.uv_plane = frame.planes[1];
        input.y_pitch = frame.pitches[0];
        input.uv_pitch = frame.pitches[1];
        input.format = frame.format;
        input.full_range = full_range_;
        input.matrix = matrix_;
        input.split_x_norm = -1.0f;
        input.reset_temporal = reset ? 1 : 0;
        input.width = static_cast<uint32_t>(frame.width);
        input.height = static_cast<uint32_t>(frame.height);
        RtxNgxRemasterOutput output{};
        if (frame.width != src_w_ || frame.height != src_h_) {
            status = RTX_ERR_INVALID_ARGUMENT;
        } else {
            status = loader_->remaster(bridge.get(), &input, &output, nullptr);
            if (status == RTX_OK) {
                status = loader_->playbackPack(bridge.get(), output.y_plane, output.uv_plane, output.y_pitch,
                                               output.uv_pitch, static_cast<uint32_t>(output.width),
                                               static_cast<uint32_t>(output.height), output.format, 0, 1, slot);
            }
        }
        // TrueHDR produces PQ at the peak; otherwise the VSR output keeps the source transfer.
        const bool out_pq = truehdr_ || source_pq_;
        const float nits = truehdr_ ? peak_nits_ : (source_pq_ ? source_nits_ : kSdrNits);
        info = {static_cast<uint32_t>(output.width), static_cast<uint32_t>(output.height), out_pq, nits};
    }
    if (status != RTX_OK) {
        (*flags_)[slot].store(0, std::memory_order_release);
        const std::string detail = loader_->lastError(bridge.get());
        const uint64_t failures = failed_.fetch_add(1, std::memory_order_relaxed) + 1;
        // First failure always; after that one line per 100 keeps a broken bridge quiet.
        if (failures == 1 || failures % 100 == 0) {
            logError(logger_, std::format(
                "ev=playback.fail {}bgen={} stage={} err={} n={} first={} detail=\"{}\"",
                sidField(sid_), bridge_generation_, enhanced_ ? "remaster" : "pack",
                status == RTX_ERR_DEVICE_LOST ? "DeviceLost" : "NgxFailure", failures,
                failures == 1 ? 1 : 0, logEventText(detail)));
        }
        if (status == RTX_ERR_DEVICE_LOST) {
            fatal_ = Error{ErrorCode::DeviceLost, "playback enhancement lost the device", detail};
            return std::unexpected(*fatal_);
        }
        if (truehdr_) {
            fatal_ = Error{ErrorCode::NgxFailure, "TrueHDR remaster failed", detail};
            return std::unexpected(*fatal_);
        }
        dropped_.fetch_add(1, std::memory_order_relaxed);
        if (failures == 1) {
            std::lock_guard<std::mutex> lock(control_mutex_);
            note_ = "enhancement failed; frames are being dropped: " + detail;
        }
        return PresentDisposition::DroppedRecoverable;
    }
    publish(slot, info);
    presented_.fetch_add(1, std::memory_order_relaxed);
    observeOutput(frame);
    if (on_frame_) on_frame_();
    g_playback_stage.store("present.writeOutput");
    if (auto written = writeOutput(frame); !written.has_value()) {
        return std::unexpected(written.error());
    }
    return PresentDisposition::Presented;
}

// Video worker: NVOFA or RIFE interpolation at source resolution into per-frame slots (8-bit NV12 and 10-bit P010;
// RIFE takes NV12 only). Returns the factor produced: the requested factor capped by the applied interpolation gear.
// An error names why no frames were produced (scene boundary, capability bypass, recoverable drop or fatal), so the
// session presents only the source frame for that pair.
std::expected<uint32_t, FrameOutcome> PlaybackPipeline::interpolateFrames(const RtxFrameDesc& prev,
                                                                         const RtxFrameDesc& next, uint32_t factor,
                                                                         std::span<RtxFrameDesc> out) {
    PlayerInterp method = PlayerInterp::Off;
    uint32_t applied_factor = 1u;
    {
        std::lock_guard<std::mutex> lock(control_mutex_);
        method = applied_.interp;
        applied_factor = static_cast<uint32_t>(applied_.interp_factor);
    }
    factor = std::min(factor, applied_factor);
    if (!bridge_ || method == PlayerInterp::Off || factor < 2u || out.size() < factor - 1u) {
        return std::unexpected(FrameOutcome::CapabilityBypass);
    }
    const int32_t nv12 = static_cast<int32_t>(RTX_PIXEL_NV12);
    const int32_t p010 = static_cast<int32_t>(RTX_PIXEL_P010);
    if ((prev.format != nv12 && prev.format != p010) || prev.format != next.format) {
        return std::unexpected(FrameOutcome::CapabilityBypass);
    }
    const bool ten_bit = prev.format == p010;
    if (prev.width != src_w_ || prev.height != src_h_ || next.width != src_w_ || next.height != src_h_) {
        return std::unexpected(FrameOutcome::CapabilityBypass);
    }
    const uint32_t pitch = prev.pitches[0];
    if (pitch < static_cast<uint32_t>(src_w_) || next.pitches[0] != pitch) {
        return std::unexpected(FrameOutcome::CapabilityBypass);
    }

    // A backward jump or a gap wider than a few frames is a seek/discontinuity: the next pair is the
    // first of a new shot, so the group state restarts and its first pair drops temporal hints.
    if (prev.pts >= next.pts || next.pts - prev.pts > 3 * frame_step_90k_) {
        rtx::resetShotSegmenter(interpSegmenter_);
    }
    const int32_t temporal_hints = std::get<1>(interpSegmenter_) <= 1u ? 1 : 0;
    // PQ luma compresses the block-SAD distance; the detector normalizes with the calibrated ceiling.
    const int32_t scene_max_sample_val = source_pq_ ? rtx::kPqSceneMaxSampleVal : 255;

    for (uint32_t j = 1; j < factor; ++j) {
        const uint64_t dst = loader_->getInterpSlot(bridge_.get(), j - 1u, pitch, static_cast<uint32_t>(src_h_));
        if (dst == 0) return std::unexpected(FrameOutcome::RecoverableDrop);
        const float alpha = static_cast<float>(j) / static_cast<float>(factor);
        if (method == PlayerInterp::Rife) {
            if (ten_bit) return std::unexpected(FrameOutcome::CapabilityBypass);
            int32_t scene_cut = 0;
            const int32_t rife = loader_->interpolateRife(bridge_.get(), prev.planes[0], next.planes[0], pitch,
                                                          alpha, dst, full_range_, &scene_cut);
            if (rife != RTX_OK) {
                if (rife != RTX_ERR_DEVICE_LOST &&
                    !interp_drop_noted_.exchange(true, std::memory_order_relaxed)) {
                    const std::string detail = loader_->lastError(bridge_.get());
                    std::lock_guard<std::mutex> lock(control_mutex_);
                    note_ = "interpolation failed; frames are being dropped: " + detail;
                }
                return std::unexpected(rife == RTX_ERR_DEVICE_LOST ? FrameOutcome::Fatal
                                                                   : FrameOutcome::RecoverableDrop);
            }
            if (scene_cut != 0) return std::unexpected(FrameOutcome::SceneBoundary);
        } else {
            const uint64_t plane = static_cast<uint64_t>(pitch) * static_cast<uint64_t>(src_h_);
            const RtxResult interpolated =
                ten_bit ? loader_->interpolateP010Ex(bridge_.get(), prev.planes[0], prev.planes[1], next.planes[0],
                                                     next.planes[1], pitch, static_cast<uint32_t>(src_w_),
                                                     static_cast<uint32_t>(src_h_), alpha, dst, dst + plane,
                                                     temporal_hints, scene_max_sample_val)
                        : loader_->interpolateNv12Ex(bridge_.get(), prev.planes[0], next.planes[0], pitch, alpha, dst,
                                                     temporal_hints, /*block_warp=*/0);
            std::array<uint32_t, 64> block_sad{};
            bool core_cut = false;
            if (interpolated == RTX_OK &&
                loader_->lastBlockSad(bridge_.get(), block_sad.data()) == RTX_OK) {
                core_cut = std::get<0>(
                    rtx::evaluateShot(interpSegmenter_, block_sad, src_w_, src_h_, scene_max_sample_val));
            }
            // The core ShotGroupSegmenter is the only scene-cut decision for the pair.
            if (interpolated != RTX_OK) {
                return std::unexpected(interpolated == RTX_ERR_DEVICE_LOST ? FrameOutcome::Fatal
                                                                           : FrameOutcome::RecoverableDrop);
            }
            if (core_cut) return std::unexpected(FrameOutcome::SceneBoundary);
        }
        RtxFrameDesc generated = prev;
        generated.planes[0] = dst;
        generated.planes[1] = dst + static_cast<uint64_t>(pitch) * static_cast<uint64_t>(src_h_);
        generated.pitches[0] = pitch;
        generated.pitches[1] = pitch;
        generated.format = prev.format;
        generated.bit_depth = prev.bit_depth;
        generated.pts = prev.pts + (next.pts - prev.pts) * static_cast<int64_t>(j) / static_cast<int64_t>(factor);
        generated.slot_index = kSyntheticSlot;
        generated.fence_value = bridge_generation_;
        out[j - 1u] = generated;
    }
    interpolated_.fetch_add(factor - 1u, std::memory_order_relaxed);
    return factor;
}

}  // namespace rtx
