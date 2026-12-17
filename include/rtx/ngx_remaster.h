// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <optional>
#include <tuple>

#include "rtx/playback_session.h"
#include "shim/ngx_bridge_abi.h"

namespace rtx {

struct MediaInfo;
class NgxRemasterBridge;

// Active preview rendezvous shared by the remaster pipeline (publisher) and the preview
// viewport (borrower): (mutex, loader).  The composition root owns it and passes it explicitly
// through HwTranscodeOptions; there is no process-wide instance.
using ActivePreviewMonitor = std::tuple<std::mutex, std::atomic<NgxRemasterBridge*>>;

using PreviewSlotFlags = std::shared_ptr<std::array<std::atomic<std::uint32_t>, 3>>;

// The last element pins COM references on the device and resource (see NgxRemasterBridge::retainPreview).
using PreviewSlotBorrow =
    std::tuple<void*, void*, std::uint32_t, PreviewSlotFlags, std::shared_ptr<void>>;

using BorrowCallback = std::move_only_function<bool(std::uint32_t& slot, PreviewSlotBorrow& borrow)>;

// @rtx-type-justification
// Category: NonTrivial-StateMachine
// Why-Std-Fails: 封装 NGX/D3D12 桥接函数表、嵌入/动态模块句柄与 3 槽预览注册表的有状态装载宿主，std::unique_ptr 无法表达多函数指针表与活动桥接原子发布不变量。
// Invariant: open()/close() 成对管理模块句柄与函数表；preview_slot_flags_ 通过 shared_ptr 共享所有权，避免 GPU 异步退役回调悬空访问。
class NgxRemasterBridge {
public:
    NgxRemasterBridge() = default;
    ~NgxRemasterBridge();
    NgxRemasterBridge(const NgxRemasterBridge&) = delete;
    NgxRemasterBridge& operator=(const NgxRemasterBridge&) = delete;

    bool open(std::string* error = nullptr);
    void close();
    bool loaded() const noexcept { return handle_ != nullptr; }
    const std::string& path() const noexcept { return path_; }
    const std::string& error() const noexcept { return error_; }

    RtxResult queryCaps(RtxNgxBridgeCaps* caps) const;
    RtxResult create(const RtxNgxBridgeConfig* config, RtxNgxBridge** bridge) const;
    void releaseBridge(RtxNgxBridge* bridge) const;
    RtxResult remaster(RtxNgxBridge* bridge, const RtxNgxRemasterInput* input,
                       RtxNgxRemasterOutput* output, RtxNgxRemasterStats* stats) const;
    RtxResult getRemasterStats(RtxNgxBridge* bridge, RtxNgxRemasterStats* stats) const;
    RtxResult setLut3d(RtxNgxBridge* bridge, const uint16_t* lut_half4_data,
                       int32_t grid_size) const;
    RtxResult previewBuffer(RtxNgxBridge* bridge, uint32_t slot, uint64_t* device_ptr,
                            uint32_t* pitch) const;
    RtxResult downloadPreview(RtxNgxBridge* bridge, void* destination,
                              size_t destination_bytes) const;
    int32_t borrowPreview(RtxNgxBridge* bridge, uint32_t slot, void** out_d3d12_device,
                          void** out_d3d12_resource, uint32_t* out_pitch) const;
    // Takes one COM reference on each pointer; the handle releases them. Null on non-Windows or null input.
    [[nodiscard]] std::shared_ptr<void> retainPreview(void* d3d12_device, void* d3d12_resource) const;
    bool hasBorrowPreviewApi() const noexcept { return borrow_preview_ != nullptr; }
    int32_t playbackPack(RtxNgxBridge* bridge, uint64_t y_plane, uint64_t uv_plane,
                         uint32_t y_pitch, uint32_t uv_pitch, uint32_t width, uint32_t height,
                         int32_t format, int32_t full_range, int32_t matrix, uint32_t slot) const;
    bool hasPlaybackPackApi() const noexcept { return playback_pack_ != nullptr; }

    [[nodiscard]] bool acquirePreviewSlot(std::uint32_t* out_slot) noexcept;
    void publishPreviewSlot(std::uint32_t slot) noexcept;
    [[nodiscard]] PreviewSlotFlags previewSlotFlagsArray() noexcept;
    [[nodiscard]] std::uint32_t latestPublishedSlot() const noexcept;
    [[nodiscard]] std::uint64_t previewGeneration() const noexcept;
    [[nodiscard]] bool borrowPreviewSlot(std::uint32_t slot, void** out_d3d12_device,
                                         void** out_d3d12_resource,
                                         std::uint32_t* out_pitch) noexcept;
    static void publishActivePreviewBridge(ActivePreviewMonitor& monitor,
                                           NgxRemasterBridge& loader, RtxNgxBridge* bridge);
    static void clearActivePreviewBridge(ActivePreviewMonitor& monitor,
                                         NgxRemasterBridge* loader) noexcept;
    static bool borrowActivePreview(ActivePreviewMonitor& monitor, std::uint32_t slot,
                                    void** out_d3d12_device,
                                    void** out_d3d12_resource, std::uint32_t* out_pitch);
    // Pins the active bridge's preview ring for a transcode borrow (ISSUE-030 residual 1).
    [[nodiscard]] static std::shared_ptr<void> retainActivePreview(ActivePreviewMonitor& monitor,
                                                                   void* d3d12_device,
                                                                   void* d3d12_resource);
    // One locked operation that resolves the active bridge, borrows the slot, reads its flags and
    // pins device/resource, closing the borrow/retain race (independent audit A-02).
    static bool borrowAndRetainActivePreview(ActivePreviewMonitor& monitor, std::uint32_t slot,
                                             void** out_d3d12_device,
                                             void** out_d3d12_resource, std::uint32_t* out_pitch,
                                             PreviewSlotFlags* out_flags,
                                             std::shared_ptr<void>* out_keepalive);
    [[nodiscard]] static std::uint32_t latestPreviewSlot(ActivePreviewMonitor& monitor);
    [[nodiscard]] static std::uint64_t latestPreviewGeneration(ActivePreviewMonitor& monitor) noexcept;
    [[nodiscard]] static PreviewSlotFlags previewSlotFlags(ActivePreviewMonitor& monitor);
    RtxResult uploadFrame(RtxNgxBridge* bridge, const void* y_plane, const void* uv_plane,
                          uint32_t y_pitch, uint32_t uv_pitch, int32_t width, int32_t height,
                          uint64_t* y_device, uint64_t* uv_device) const;
    RtxResult interpolateNv12(RtxNgxBridge* bridge, uint64_t prev_nv12, uint64_t curr_nv12,
                             uint32_t pitch, float alpha, uint64_t out_nv12) const;
    // ABI v8: explicit temporal-hint control and warp blocking for shot grouping.
    [[nodiscard]] bool hasInterpolateExApi() const noexcept { return interpolate_nv12_ex_ != nullptr; }
    RtxResult interpolateNv12Ex(RtxNgxBridge* bridge, uint64_t prev_nv12, uint64_t curr_nv12,
                                uint32_t pitch, float alpha, uint64_t out_nv12,
                                int32_t temporal_hints, int32_t block_warp) const;
    // ABI v8: 64 8x8 block-SAD values of the last NVOFA interpolation.
    [[nodiscard]] bool hasBlockSadApi() const noexcept { return last_block_sad_ != nullptr; }
    RtxResult lastBlockSad(RtxNgxBridge* bridge, uint32_t* out_block_sad) const;
    // ABI v9: P010 interpolation with explicit geometry (VSR-first pairs at output resolution) and
    // shot-group temporal control.
    [[nodiscard]] bool hasInterpP010ExApi() const noexcept { return interpolate_p010_ex_ != nullptr; }
    RtxResult interpolateP010Ex(RtxNgxBridge* bridge, uint64_t prev_y, uint64_t prev_uv, uint64_t curr_y,
                                uint64_t curr_uv, uint32_t pitch, uint32_t width, uint32_t height,
                                float alpha, uint64_t out_y, uint64_t out_uv,
                                int32_t temporal_hints, int32_t scene_max_sample_val) const;
    uint64_t getInterpBuffer(RtxNgxBridge* bridge, uint32_t width, uint32_t height) const;
    uint64_t getInterpSlot(RtxNgxBridge* bridge, uint32_t slot, uint32_t pitch, uint32_t height) const;
    bool hasInterpSlotApi() const noexcept { return get_interp_slot_ != nullptr; }
    int32_t initRife(RtxNgxBridge* bridge, const char* engine_path, uint32_t width, uint32_t height) const;
    int32_t initRifeEx(RtxNgxBridge* bridge, const char* engine_path,
                       const RtxRifeInitConfig* config, uint64_t* out_trt_peak_bytes) const;
    bool hasRifeExApi() const noexcept { return init_rife_ex_ != nullptr; }
    int32_t interpolateRife(RtxNgxBridge* bridge, uint64_t prev_nv12, uint64_t curr_nv12,
                           uint32_t pitch, float alpha, uint64_t out_nv12, int32_t full_range,
                           int32_t* scene_cut) const;
    int32_t buildRifeEngine(const char* onnx_path, const char* engine_out_path,
                           uint32_t width, uint32_t height, char* err_buf, uint32_t err_cap) const;
    void destroyRife(RtxNgxBridge* bridge) const;
    bool hasRifeApi() const noexcept { return init_rife_ != nullptr; }
    bool hasPhase7Api() const noexcept { return set_lut3d_ != nullptr; }
    const char* lastError(RtxNgxBridge* bridge) const;

private:

    static constexpr std::uint32_t kPreviewSlotCount = 3;

    PreviewSlotFlags preview_slot_flags_ = std::make_shared<std::array<std::atomic<std::uint32_t>, kPreviewSlotCount>>();
    std::atomic<std::uint32_t> preview_latest_slot_{0};
    std::atomic<std::uint64_t> preview_generation_{0};
    std::atomic<RtxNgxBridge*> preview_bridge_{nullptr};

    void* handle_ = nullptr;
    std::string path_;
    std::string error_;

    RtxResult(RTX_SHIM_CALL* query_caps_)(RtxNgxBridgeCaps*) = nullptr;
    RtxResult(RTX_SHIM_CALL* create_)(const RtxNgxBridgeConfig*, RtxNgxBridge**) = nullptr;
    void(RTX_SHIM_CALL* destroy_)(RtxNgxBridge*) = nullptr;
    RtxResult(RTX_SHIM_CALL* remaster_)(RtxNgxBridge*, const RtxNgxRemasterInput*,
                                        RtxNgxRemasterOutput*, RtxNgxRemasterStats*) = nullptr;
    RtxResult(RTX_SHIM_CALL* get_remaster_stats_)(RtxNgxBridge*, RtxNgxRemasterStats*) = nullptr;
    const char*(RTX_SHIM_CALL* last_error_)(RtxNgxBridge*) = nullptr;
    RtxResult(RTX_SHIM_CALL* set_lut3d_)(RtxNgxBridge*, const uint16_t*, int32_t) = nullptr;
    RtxResult(RTX_SHIM_CALL* preview_buffer_)(RtxNgxBridge*, uint32_t, uint64_t*,
                                              uint32_t*) = nullptr;
    RtxResult(RTX_SHIM_CALL* download_preview_)(RtxNgxBridge*, void*, size_t) = nullptr;
    int32_t(RTX_SHIM_CALL* borrow_preview_)(RtxNgxBridge*, uint32_t, void**, void**,
                                            uint32_t*) = nullptr;
    int32_t(RTX_SHIM_CALL* playback_pack_)(RtxNgxBridge*, uint64_t, uint64_t, uint32_t, uint32_t,
                                           uint32_t, uint32_t, int32_t, int32_t, int32_t,
                                           uint32_t) = nullptr;
    RtxResult(RTX_SHIM_CALL* upload_frame_)(RtxNgxBridge*, const void*, const void*, uint32_t,
                                            uint32_t, int32_t, int32_t, uint64_t*,
                                            uint64_t*) = nullptr;
    int32_t(RTX_SHIM_CALL* interpolate_nv12_)(RtxNgxBridge*, uint64_t, uint64_t, uint32_t, float, uint64_t) = nullptr;
    int32_t(RTX_SHIM_CALL* interpolate_nv12_ex_)(RtxNgxBridge*, uint64_t, uint64_t, uint32_t, float, uint64_t,
                                                int32_t, int32_t) = nullptr;
    int32_t(RTX_SHIM_CALL* last_block_sad_)(RtxNgxBridge*, uint32_t*) = nullptr;
    int32_t(RTX_SHIM_CALL* interpolate_p010_ex_)(RtxNgxBridge*, uint64_t, uint64_t, uint64_t, uint64_t, uint32_t,
                                                 uint32_t, uint32_t, float, uint64_t, uint64_t,
                                                 int32_t, int32_t) = nullptr;
    uint64_t(RTX_SHIM_CALL* get_interp_buffer_)(RtxNgxBridge*, uint32_t, uint32_t) = nullptr;
    uint64_t(RTX_SHIM_CALL* get_interp_slot_)(RtxNgxBridge*, uint32_t, uint32_t, uint32_t) = nullptr;
    int32_t(RTX_SHIM_CALL* init_rife_)(RtxNgxBridge*, const char*, uint32_t, uint32_t) = nullptr;
    int32_t(RTX_SHIM_CALL* init_rife_ex_)(RtxNgxBridge*, const char*, const RtxRifeInitConfig*, uint64_t*) = nullptr;
    int32_t(RTX_SHIM_CALL* interpolate_rife_)(RtxNgxBridge*, uint64_t, uint64_t, uint32_t, float, uint64_t, int32_t, int32_t*) = nullptr;
    int32_t(RTX_SHIM_CALL* build_rife_engine_)(const char*, const char*, uint32_t, uint32_t, char*, uint32_t) = nullptr;
    void(RTX_SHIM_CALL* destroy_rife_)(RtxNgxBridge*) = nullptr;
};

}  // namespace rtx
