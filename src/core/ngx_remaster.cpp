// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Phase 11.3-S（WO-047 任务 3）：恢复 rtx_ngx_bridge.dll 纯 C ABI 动态加载隔离网，
// 彻底切断 GPL 主程序对专有 nvsdk_ngx_s.lib 的静态直链。

#include "rtx/ngx_remaster.h"

#include <cstring>
#include <filesystem>
#include <mutex>
#include <utility>
#include <vector>

#include "rtx/logger.h"
#include "rtx/nvidia_shim.h"
#include "rtx/playback_session.h"
#include "rtx/string_utils.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <unknwn.h>
#include <windows.h>

namespace rtx {
namespace {

std::wstring widen(const std::string& value) { return rtx::str::utf8ToWideStrict(value); }
std::string executableDirectory() { return rtx::str::moduleDirectoryUtf8(); }
void* openSharedLibrary(const std::string& path, bool absolute_path) {
    const std::wstring wide = widen(path);
    if (wide.empty()) return nullptr;
    const DWORD flags = absolute_path
        ? (LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)
        : LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
    HMODULE mod = LoadLibraryExW(wide.c_str(), nullptr, flags);
    return reinterpret_cast<void*>(mod);
}
void* resolveSymbol(void* handle, const char* name) {
    return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(handle), name));
}

template <typename Fn>
bool bindSym(void* handle, Fn& target, const char* name) noexcept {
    void* sym = resolveSymbol(handle, name);
    if (sym == nullptr) return false;
    target = reinterpret_cast<Fn>(sym);
    return true;
}

std::string bridgeFileName() {
    return "rtx_ngx_bridge.dll";
}
// The monitor is owned by the caller (GUI app / composition root): these are pure accessors
// over its tuple, never a process-wide registry.
std::mutex& monitorMutex(ActivePreviewMonitor& monitor) noexcept { return std::get<0>(monitor); }
std::atomic<NgxRemasterBridge*>& monitorLoader(ActivePreviewMonitor& monitor) noexcept {
    return std::get<1>(monitor);
}
}  // namespace

void NgxRemasterBridge::publishActivePreviewBridge(ActivePreviewMonitor& monitor,
                                                   NgxRemasterBridge& loader,
                                                   RtxNgxBridge* bridge) {
    std::lock_guard<std::mutex> lock(monitorMutex(monitor));
    loader.preview_bridge_.store(bridge, std::memory_order_release);
    for (auto& flag : *loader.preview_slot_flags_) {
        flag.store(0, std::memory_order_release);
    }
    loader.preview_latest_slot_.store(0, std::memory_order_release);
    loader.preview_generation_.store(0, std::memory_order_release);
    monitorLoader(monitor).store(&loader, std::memory_order_release);
}
void NgxRemasterBridge::clearActivePreviewBridge(ActivePreviewMonitor& monitor,
                                                 NgxRemasterBridge* loader) noexcept {
    // The monitor mutex already excludes a concurrent borrowActivePreview: it is held for
    // the whole borrow, so clearing here waits for that section to end (doc 09 §5.2).
    std::lock_guard<std::mutex> lock(monitorMutex(monitor));
    NgxRemasterBridge* expected = loader;
    monitorLoader(monitor).compare_exchange_strong(expected, nullptr, std::memory_order_acq_rel);
    if (loader != nullptr) {
        // Also retire the raw bridge pointer: a later borrow through the loader must fail
        // instead of dereferencing a destroyed bridge (doc 09 §4.1 B-5).
        loader->preview_bridge_.store(nullptr, std::memory_order_release);
    }
}
bool NgxRemasterBridge::borrowActivePreview(ActivePreviewMonitor& monitor, std::uint32_t slot,
                                            void** out_d3d12_device, void** out_d3d12_resource,
                                            std::uint32_t* out_pitch) {
    std::lock_guard<std::mutex> lock(monitorMutex(monitor));
    NgxRemasterBridge* loader = monitorLoader(monitor).load(std::memory_order_acquire);
    return loader != nullptr &&
           loader->borrowPreviewSlot(slot, out_d3d12_device, out_d3d12_resource, out_pitch);
}
std::uint32_t NgxRemasterBridge::latestPreviewSlot(ActivePreviewMonitor& monitor) {
    std::lock_guard<std::mutex> lock(monitorMutex(monitor));
    NgxRemasterBridge* loader = monitorLoader(monitor).load(std::memory_order_acquire);
    return loader != nullptr ? loader->latestPublishedSlot() : 0;
}
PreviewSlotFlags NgxRemasterBridge::previewSlotFlags(ActivePreviewMonitor& monitor) {
    std::lock_guard<std::mutex> lock(monitorMutex(monitor));
    NgxRemasterBridge* loader = monitorLoader(monitor).load(std::memory_order_acquire);
    return loader != nullptr ? loader->previewSlotFlagsArray() : PreviewSlotFlags{};
}
bool NgxRemasterBridge::acquirePreviewSlot(std::uint32_t* out_slot) noexcept {
    for (std::uint32_t i = 0; i < kPreviewSlotCount; ++i) {
        std::uint32_t expected = 0;
        if ((*preview_slot_flags_)[i].compare_exchange_strong(expected, 1u,
                                                           std::memory_order_acq_rel)) {
            if (out_slot != nullptr) {
                *out_slot = i;
            }
            return true;
        }
    }
    return false;  // 三槽均忙：调用方跳过本次预览拷贝（零阻塞）
}
void NgxRemasterBridge::publishPreviewSlot(std::uint32_t slot) noexcept {
    if (slot < kPreviewSlotCount) {
        preview_latest_slot_.store(slot, std::memory_order_release);
        preview_generation_.fetch_add(1u, std::memory_order_acq_rel);
    }
}
PreviewSlotFlags NgxRemasterBridge::previewSlotFlagsArray() noexcept {
    return preview_slot_flags_;
}
std::uint32_t NgxRemasterBridge::latestPublishedSlot() const noexcept {
    return preview_latest_slot_.load(std::memory_order_acquire);
}
std::uint64_t NgxRemasterBridge::previewGeneration() const noexcept {
    return preview_generation_.load(std::memory_order_acquire);
}
bool NgxRemasterBridge::borrowPreviewSlot(std::uint32_t slot, void** out_d3d12_device,
                                          void** out_d3d12_resource,
                                          std::uint32_t* out_pitch) noexcept {
    RtxNgxBridge* bridge = preview_bridge_.load(std::memory_order_acquire);
    if (bridge == nullptr || borrow_preview_ == nullptr) {
        return false;
    }
    return borrow_preview_(bridge, slot, out_d3d12_device, out_d3d12_resource, out_pitch) == RTX_OK;
}
std::shared_ptr<void> NgxRemasterBridge::retainActivePreview(ActivePreviewMonitor& monitor,
                                                             void* d3d12_device,
                                                             void* d3d12_resource) {
    std::lock_guard<std::mutex> lock(monitorMutex(monitor));
    NgxRemasterBridge* loader = monitorLoader(monitor).load(std::memory_order_acquire);
    return loader != nullptr ? loader->retainPreview(d3d12_device, d3d12_resource)
                             : std::shared_ptr<void>{};
}
bool NgxRemasterBridge::borrowAndRetainActivePreview(ActivePreviewMonitor& monitor,
                                                     std::uint32_t slot,
                                                     void** out_d3d12_device,
                                                     void** out_d3d12_resource,
                                                     std::uint32_t* out_pitch,
                                                     PreviewSlotFlags* out_flags,
                                                     std::shared_ptr<void>* out_keepalive) {
    std::lock_guard<std::mutex> lock(monitorMutex(monitor));
    NgxRemasterBridge* loader = monitorLoader(monitor).load(std::memory_order_acquire);
    if (loader == nullptr ||
        !loader->borrowPreviewSlot(slot, out_d3d12_device, out_d3d12_resource, out_pitch)) {
        return false;
    }
    if (out_flags != nullptr) *out_flags = loader->previewSlotFlagsArray();
    if (out_keepalive != nullptr) {
        *out_keepalive = loader->retainPreview(*out_d3d12_device, *out_d3d12_resource);
        // A caller that asked for the pin must not receive a usable borrow without one: the
        // resource may otherwise be retired while the caller still reads it (P3N-7).
        if (*out_keepalive == nullptr) {
            return false;
        }
    }
    return true;
}
NgxRemasterBridge::~NgxRemasterBridge() { close(); }

bool NgxRemasterBridge::open(std::string* error) {
    if (loaded()) {
        return true;
    }
    close();

    std::vector<std::pair<std::string, bool>> candidates;
    const std::string exe_dir = executableDirectory();
    const std::string fname = bridgeFileName();
    if (!exe_dir.empty()) {
        candidates.emplace_back((std::filesystem::path(exe_dir) / fname).string(), true);
        candidates.emplace_back((std::filesystem::path(exe_dir) / "plugins" / "nvidia_rtx" / fname).string(), true);
    }
    candidates.emplace_back(fname, false);

    void* mod = nullptr;
    std::string chosen_path;
    for (const auto& [cand_path, is_abs] : candidates) {
        mod = openSharedLibrary(cand_path, is_abs);
        if (mod != nullptr) {
            chosen_path = cand_path;
            break;
        }
    }
    if (mod == nullptr) {
        error_ = "rtx_ngx_bridge dynamic library not found (" + fname + ")";
        if (error != nullptr) *error = error_;
        return false;
    }
    handle_ = mod;

    using AbiVerFn = uint32_t(RTX_SHIM_CALL*)();
    AbiVerFn abi_ver_fn = nullptr;
    if (bindSym(handle_, abi_ver_fn, "rtx_ngx_bridge_abi_version")) {
        const uint32_t ver = abi_ver_fn();
        if (ver < RTX_NGX_BRIDGE_ABI_VERSION) {
            error_ = "rtx_ngx_bridge ABI version " + std::to_string(ver) +
                     " is older than required " + std::to_string(RTX_NGX_BRIDGE_ABI_VERSION);
            close();
            if (error != nullptr) *error = error_;
            return false;
        }
    }

    const bool core_ok =
        bindSym(handle_, query_caps_, "rtx_ngx_bridge_query_caps") &&
        bindSym(handle_, create_, "rtx_ngx_bridge_create") &&
        bindSym(handle_, destroy_, "rtx_ngx_bridge_destroy") &&
        bindSym(handle_, remaster_, "rtx_ngx_bridge_remaster") &&
        bindSym(handle_, last_error_, "rtx_ngx_bridge_last_error");
    if (!core_ok) {
        error_ = "rtx_ngx_bridge is missing required C ABI exports (" + chosen_path + ")";
        close();
        if (error != nullptr) *error = error_;
        return false;
    }

    // 可选扩展导出（Phase 7/8/11 增量 ABI，缺失时优雅降级）。
    (void)bindSym(handle_, set_lut3d_, "rtx_ngx_bridge_set_lut3d");
    (void)bindSym(handle_, preview_buffer_, "rtx_ngx_bridge_preview_buffer");
    (void)bindSym(handle_, download_preview_, "rtx_ngx_bridge_download_preview");
    (void)bindSym(handle_, borrow_preview_, "rtx_ngx_bridge_borrow_preview");
    (void)bindSym(handle_, playback_pack_, "rtx_ngx_bridge_playback_pack");
    (void)bindSym(handle_, upload_frame_, "rtx_ngx_bridge_upload_frame");
    (void)bindSym(handle_, interpolate_nv12_, "rtx_ngx_bridge_interpolate_nv12");
    (void)bindSym(handle_, interpolate_nv12_ex_, "rtx_ngx_bridge_interpolate_nv12_ex");
    (void)bindSym(handle_, last_block_sad_, "rtx_ngx_bridge_last_block_sad");
    (void)bindSym(handle_, interpolate_p010_ex_, "rtx_ngx_bridge_interpolate_p010_ex");
    (void)bindSym(handle_, get_interp_buffer_, "rtx_ngx_bridge_get_interp_buffer");
    (void)bindSym(handle_, get_interp_slot_, "rtx_ngx_bridge_get_interp_slot");
    (void)bindSym(handle_, init_rife_, "rtx_ngx_bridge_init_rife");
    (void)bindSym(handle_, init_rife_ex_, "rtx_ngx_bridge_init_rife_ex");
    (void)bindSym(handle_, interpolate_rife_, "rtx_ngx_bridge_interpolate_rife");
    (void)bindSym(handle_, build_rife_engine_, "rtx_ngx_bridge_build_rife_engine");
    (void)bindSym(handle_, destroy_rife_, "rtx_ngx_bridge_destroy_rife");

    path_ = std::move(chosen_path);
    error_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}
void NgxRemasterBridge::close() {
    // No borrow may dereference a bridge pointer after the module is unloaded.
    preview_bridge_.store(nullptr, std::memory_order_release);
    if (handle_ != nullptr) {
        FreeLibrary(reinterpret_cast<HMODULE>(handle_));
        handle_ = nullptr;
    }
    path_.clear();
    query_caps_ = nullptr;
    create_ = nullptr;
    destroy_ = nullptr;
    remaster_ = nullptr;
    last_error_ = nullptr;
    set_lut3d_ = nullptr;
    preview_buffer_ = nullptr;
    download_preview_ = nullptr;
    borrow_preview_ = nullptr;
    playback_pack_ = nullptr;
    upload_frame_ = nullptr;
    interpolate_nv12_ = nullptr;
    interpolate_nv12_ex_ = nullptr;
    last_block_sad_ = nullptr;
    interpolate_p010_ex_ = nullptr;
    get_interp_buffer_ = nullptr;
    get_interp_slot_ = nullptr;
    init_rife_ = nullptr;
    init_rife_ex_ = nullptr;
    interpolate_rife_ = nullptr;
    build_rife_engine_ = nullptr;
    destroy_rife_ = nullptr;
}
RtxResult NgxRemasterBridge::queryCaps(RtxNgxBridgeCaps* caps) const {
    return query_caps_ != nullptr ? query_caps_(caps) : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::create(const RtxNgxBridgeConfig* config,
                                    RtxNgxBridge** bridge) const {
    if (create_ == nullptr) return RTX_ERR_DLL_MISSING;
    if (config == nullptr) return create_(config, bridge);
    // Hand the GUI busy-flag array to the bridge without changing the ABI layout:
    // reserved[8..15] carries the pointer, and the bridge defers destroying a
    // preview slot while its flag says the GUI may still be reading it.
    RtxNgxBridgeConfig effective = *config;
    const std::uintptr_t busy_flags = reinterpret_cast<std::uintptr_t>(preview_slot_flags_.get());
    std::memcpy(effective.reserved + 8, &busy_flags, sizeof(busy_flags));
    return create_(&effective, bridge);
}
void NgxRemasterBridge::releaseBridge(RtxNgxBridge* bridge) const {
    if (destroy_ != nullptr) {
        destroy_(bridge);
    }
}
RtxResult NgxRemasterBridge::remaster(RtxNgxBridge* bridge, const RtxNgxRemasterInput* input,
                                      RtxNgxRemasterOutput* output,
                                      RtxNgxRemasterStats* stats) const {
    return remaster_ != nullptr ? remaster_(bridge, input, output, stats) : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::setLut3d(RtxNgxBridge* bridge, const uint16_t* lut_half4_data,
                                      int32_t grid_size) const {
    return set_lut3d_ != nullptr ? set_lut3d_(bridge, lut_half4_data, grid_size)
                                 : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::previewBuffer(RtxNgxBridge* bridge, uint32_t slot,
                                           uint64_t* device_ptr, uint32_t* pitch) const {
    return preview_buffer_ != nullptr ? preview_buffer_(bridge, slot, device_ptr, pitch)
                                      : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::downloadPreview(RtxNgxBridge* bridge, void* destination,
                                             size_t destination_bytes) const {
    return download_preview_ != nullptr
               ? download_preview_(bridge, destination, destination_bytes)
               : RTX_ERR_DLL_MISSING;
}
int32_t NgxRemasterBridge::borrowPreview(RtxNgxBridge* bridge, uint32_t slot,
                                         void** out_d3d12_device, void** out_d3d12_resource,
                                         uint32_t* out_pitch) const {
    return borrow_preview_ != nullptr
               ? borrow_preview_(bridge, slot, out_d3d12_device, out_d3d12_resource, out_pitch)
               : RTX_ERR_DLL_MISSING;
}
std::shared_ptr<void> NgxRemasterBridge::retainPreview(void* d3d12_device, void* d3d12_resource) const {
    if (d3d12_device == nullptr || d3d12_resource == nullptr) {
        return nullptr;
    }
    auto* refs = new std::pair<IUnknown*, IUnknown*>(static_cast<IUnknown*>(d3d12_device),
                                                     static_cast<IUnknown*>(d3d12_resource));
    refs->first->AddRef();
    refs->second->AddRef();
    return std::shared_ptr<void>(refs, [](void* p) {
        auto* held = static_cast<std::pair<IUnknown*, IUnknown*>*>(p);
        held->second->Release();
        held->first->Release();
        delete held;
    });
}
int32_t NgxRemasterBridge::playbackPack(RtxNgxBridge* bridge, uint64_t y_plane, uint64_t uv_plane,
                                        uint32_t y_pitch, uint32_t uv_pitch, uint32_t width,
                                        uint32_t height, int32_t format, int32_t full_range,
                                        int32_t matrix, uint32_t slot) const {
    return playback_pack_ != nullptr
               ? playback_pack_(bridge, y_plane, uv_plane, y_pitch, uv_pitch, width, height,
                                format, full_range, matrix, slot)
               : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::uploadFrame(RtxNgxBridge* bridge, const void* y_plane,
                                         const void* uv_plane, uint32_t y_pitch,
                                         uint32_t uv_pitch, int32_t width, int32_t height,
                                         uint64_t* y_device, uint64_t* uv_device) const {
    return upload_frame_ != nullptr
               ? upload_frame_(bridge, y_plane, uv_plane, y_pitch, uv_pitch, width, height,
                               y_device, uv_device)
               : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::interpolateNv12(RtxNgxBridge* bridge, uint64_t prev_nv12,
                                             uint64_t curr_nv12, uint32_t pitch,
                                             float alpha, uint64_t out_nv12) const {
    return interpolate_nv12_ != nullptr
               ? static_cast<RtxResult>(interpolate_nv12_(bridge, prev_nv12, curr_nv12, pitch, alpha, out_nv12))
               : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::interpolateNv12Ex(RtxNgxBridge* bridge, uint64_t prev_nv12,
                                               uint64_t curr_nv12, uint32_t pitch,
                                               float alpha, uint64_t out_nv12,
                                               int32_t temporal_hints, int32_t block_warp) const {
    return interpolate_nv12_ex_ != nullptr
               ? static_cast<RtxResult>(interpolate_nv12_ex_(bridge, prev_nv12, curr_nv12, pitch, alpha,
                                                             out_nv12, temporal_hints, block_warp))
               : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::lastBlockSad(RtxNgxBridge* bridge, uint32_t* out_block_sad) const {
    return last_block_sad_ != nullptr
               ? static_cast<RtxResult>(last_block_sad_(bridge, out_block_sad))
               : RTX_ERR_DLL_MISSING;
}
RtxResult NgxRemasterBridge::interpolateP010Ex(RtxNgxBridge* bridge, uint64_t prev_y, uint64_t prev_uv,
                                               uint64_t curr_y, uint64_t curr_uv, uint32_t pitch,
                                               uint32_t width, uint32_t height, float alpha,
                                               uint64_t out_y, uint64_t out_uv,
                                               int32_t temporal_hints, int32_t scene_max_sample_val) const {
    return interpolate_p010_ex_ != nullptr
               ? static_cast<RtxResult>(interpolate_p010_ex_(bridge, prev_y, prev_uv, curr_y, curr_uv,
                                                             pitch, width, height, alpha, out_y, out_uv,
                                                             temporal_hints, scene_max_sample_val))
               : RTX_ERR_DLL_MISSING;
}
uint64_t NgxRemasterBridge::getInterpBuffer(RtxNgxBridge* bridge, uint32_t width, uint32_t height) const {
    return get_interp_buffer_ != nullptr ? get_interp_buffer_(bridge, width, height) : 0;
}
uint64_t NgxRemasterBridge::getInterpSlot(RtxNgxBridge* bridge, uint32_t slot, uint32_t pitch,
                                          uint32_t height) const {
    return get_interp_slot_ != nullptr ? get_interp_slot_(bridge, slot, pitch, height) : 0;
}
int32_t NgxRemasterBridge::initRife(RtxNgxBridge* bridge, const char* engine_path, uint32_t width, uint32_t height) const {
    return init_rife_ != nullptr ? init_rife_(bridge, engine_path, width, height) : RTX_ERR_DLL_MISSING;
}
int32_t NgxRemasterBridge::initRifeEx(RtxNgxBridge* bridge, const char* engine_path,
                                      const RtxRifeInitConfig* config,
                                      uint64_t* out_trt_peak_bytes) const {
    if (init_rife_ex_ != nullptr) {
        return init_rife_ex_(bridge, engine_path, config, out_trt_peak_bytes);
    }
    if (init_rife_ != nullptr && config != nullptr) {
        if (out_trt_peak_bytes != nullptr) *out_trt_peak_bytes = 0;
        return init_rife_(bridge, engine_path, config->width, config->height);
    }
    return RTX_ERR_DLL_MISSING;
}
int32_t NgxRemasterBridge::interpolateRife(RtxNgxBridge* bridge, uint64_t prev_nv12, uint64_t curr_nv12,
                                         uint32_t pitch, float alpha, uint64_t out_nv12, int32_t full_range,
                                         int32_t* scene_cut) const {
    return interpolate_rife_ != nullptr
               ? interpolate_rife_(bridge, prev_nv12, curr_nv12, pitch, alpha, out_nv12, full_range, scene_cut)
               : RTX_ERR_DLL_MISSING;
}
int32_t NgxRemasterBridge::buildRifeEngine(const char* onnx_path, const char* engine_out_path,
                                         uint32_t width, uint32_t height, char* err_buf, uint32_t err_cap) const {
    return build_rife_engine_ != nullptr
               ? build_rife_engine_(onnx_path, engine_out_path, width, height, err_buf, err_cap)
               : RTX_ERR_DLL_MISSING;
}
void NgxRemasterBridge::destroyRife(RtxNgxBridge* bridge) const {
    if (destroy_rife_ != nullptr) {
        destroy_rife_(bridge);
    }
}
const char* NgxRemasterBridge::lastError(RtxNgxBridge* bridge) const {
    return last_error_ != nullptr ? last_error_(bridge)
                                  : "rtx_ngx_bridge ABI unavailable";
}
}  // namespace rtx
