/* SPDX-License-Identifier: MIT OR Apache-2.0
 * Copyright (c) 2026 RTX Transcode Engine contributors
 *
 * VSR -> TrueHDR evaluator on the interop-owned D3D12 queue.  See
 * ngx_d3d12_bridge.h.  The proprietary headers are reached only through the
 * Windows bridge build, which links NVIDIA's nvsdk_ngx_s.lib stub.
 */

#include "ngx_d3d12_bridge.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <format>

#include <d3d12.h>

#include "nvsdk_ngx.h"
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-parameter"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include "nvsdk_ngx_helpers_truehdr.h"
#include "nvsdk_ngx_helpers_vsr.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>

#include "d3d12_interop.h"
#include "sdr_blit_cs.h"
#include "sdr_blit_rs.h"

namespace rtx_ngx {
namespace {

const GUID kIidCommandAllocator = {0x6102dee4,
                                   0xaf59,
                                   0x4b09,
                                   {0xb9, 0x99, 0xb4, 0x4d, 0x73, 0xf0, 0x9b, 0x24}};
const GUID kIidGraphicsCommandList = {0x5b160d0f,
                                      0xac1b,
                                      0x4185,
                                      {0x8b, 0xa8, 0xb3, 0xae, 0x42, 0xa5, 0xa4, 0x55}};
const GUID kIidRootSignature = {0xc54a6b66, 0x72df, 0x4ee8, {0x8b, 0xe5, 0xa9, 0x46, 0xa1, 0x42, 0x92, 0x14}};
const GUID kIidPipelineState = {0x765a30f3, 0xf624, 0x4c6f, {0xa8, 0x28, 0xac, 0xe9, 0x48, 0x62, 0x24, 0x45}};
const GUID kIidDescriptorHeap = {0x8efb471d, 0x616c, 0x4f49, {0x90, 0xf7, 0x12, 0x7b, 0xb7, 0x63, 0xfa, 0x51}};

constexpr auto kFenceTimeout = std::chrono::milliseconds(10000);
constexpr auto kTrueHdrHandoffTimeout = std::chrono::milliseconds(10000);

// Process-wide NGX owner (doc 09 §5.1 item 4).  NGX is initialised once per
// process and admits one live TrueHDR feature; every Init / feature create /
// feature release runs under this mutex, and a TrueHDR creator waits until the
// previous feature was released.  The NGX runtime itself is never shut down
// (see release()), so this owner lives until process exit.
std::mutex g_ngx_process_mutex;
std::condition_variable g_truehdr_released;
int g_truehdr_live = 0;

constexpr double kDefaultSmoothing = 0.92;
constexpr double kDarkY = 0.18;
constexpr double kHighP = 0.05;
constexpr double kHighPSpan = 0.15;

template <typename T>
T* as(void* pointer) {
    return static_cast<T*>(pointer);
}
std::string ngxResultText(const char* call, NVSDK_NGX_Result result) {
    return std::format("{} failed (NVSDK_NGX_Result 0x{:08X})", call, static_cast<unsigned int>(result));
}
bool fileExists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}
std::wstring makeAppDataDirectory(const std::wstring& fallback) {
    auto prepare = [](const wchar_t* base, const wchar_t* suffix) -> std::wstring {
        if (base == nullptr || base[0] == L'\0') {
// NGX wants a writable application-data directory.  Prefer
// %LOCALAPPDATA%\RTXTranscode\ngx, fall back to %TEMP%, and finally to the
// plugin directory the caller deployed the feature DLLs into.
            return std::wstring();
        }
        std::wstring directory(base);
        directory += L"\\RTXTranscode";
        CreateDirectoryW(directory.c_str(), nullptr);
        directory += L"\\";
        directory += suffix;
        CreateDirectoryW(directory.c_str(), nullptr);
        return directory;
    };
    wchar_t buffer[32768] = {};
    const DWORD length = GetTempPathW(32768, buffer);
    if (length > 0 && length < 32768) {
        std::wstring base(buffer, length);
        while (!base.empty() && (base.back() == L'\\' || base.back() == L'/')) {
            base.pop_back();
        }
        std::wstring directory = prepare(base.c_str(), L"ngx");
        if (!directory.empty()) {
            return directory;
        }
    }
    return fallback;
}
}  // namespace

NgxD3D12Bridge::NgxD3D12Bridge() = default;

NgxD3D12Bridge::~NgxD3D12Bridge() { release(); }

bool NgxD3D12Bridge::create(D3D12Interop& interop, const RtxNgxBridgeConfig& config,
                            std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_) {
        *error = "the NGX bridge is already initialized";
        return false;
    }
    if (!interop.valid()) {
        *error = "the D3D12/CUDA interop is not initialized";
        return false;
    }
    input_width_ = config.input_width;
    input_height_ = config.input_height;
    output_width_ = config.output_width;
    output_height_ = config.output_height;
    scaled_width_ = (config.scaled_width > 0 && config.scaled_width <= output_width_)
                        ? config.scaled_width
                        : output_width_;
    scaled_height_ = (config.scaled_height > 0 && config.scaled_height <= output_height_)
                         ? config.scaled_height
                         : output_height_;
    output_offset_x_ = (config.output_offset_x >= 0 &&
                        config.output_offset_x + scaled_width_ <= output_width_)
                           ? config.output_offset_x
                           : 0;
    output_offset_y_ = (config.output_offset_y >= 0 &&
                        config.output_offset_y + scaled_height_ <= output_height_)
                           ? config.output_offset_y
                           : 0;
    vsr_quality_ = std::clamp(config.vsr_quality, 1, 4);
    node_mask_ = config.luid_node_mask != 0 ? config.luid_node_mask : 1u;
    needs_vsr_ = (config.vsr_quality > 0) &&
                 (scaled_width_ > input_width_ || scaled_height_ > input_height_);
    needs_truehdr_ = config.enable_truehdr != 0;
    needs_mid_ = needs_vsr_;
// Phase 6.1 微瑕 3: vsr_quality == 0 is the explicit "VSR disabled" signal;
// a larger output canvas alone no longer silently re-enables VSR.
    if (!needs_vsr_ && !needs_truehdr_) {
        *error = "the NGX configuration requests neither VSR upscaling nor TrueHDR";
        return false;
    }
    if (needs_vsr_ &&
        (scaled_width_ < input_width_ || scaled_height_ < input_height_)) {
        *error = "VSR output subrect (" + std::to_string(scaled_width_) + "x" +
                 std::to_string(scaled_height_) + " on " + std::to_string(output_width_) + "x" +
                 std::to_string(output_height_) + ") is smaller than input (" +
                 std::to_string(input_width_) + "x" + std::to_string(input_height_) + ")";
        return false;
    }
    if (input_width_ <= 0 || input_height_ <= 0 || output_width_ <= 0 ||
        output_height_ <= 0) {
        *error = "the NGX configuration has non-positive geometry";
        return false;
    }
    const bool golden = config.contrast == 0 && config.saturation == 0 &&
                        config.middle_gray == 0;
    base_contrast_ = golden ? 125 : std::clamp(config.contrast, 0, 200);
    base_saturation_ = golden ? 75 : std::clamp(config.saturation, 0, 200);
    base_middle_gray_ = golden ? 44 : std::clamp(config.middle_gray, 10, 100);
    max_luminance_ = config.max_luminance == 0 ? 1000
                                               : std::clamp(config.max_luminance, 400, 4000);
    contrast_ = base_contrast_;
    saturation_ = base_saturation_;
    middle_gray_ = base_middle_gray_;
// Phase 6.1 微瑕 1: the peak-luminance option now flows through, so the
// bridge honours the full 400..4000 cd/m^2 range the ABI contract allows.
    smooth_contrast_ = static_cast<double>(contrast_);
    smooth_saturation_ = static_cast<double>(saturation_);
    smooth_middle_gray_ = static_cast<double>(middle_gray_);
    stats_initialized_ = false;
    has_pending_stats_ = false;

    plugin_dir_ = rtx_ngx::plugin_directory();
    app_data_dir_ = makeAppDataDirectory(plugin_dir_);
    if (needs_vsr_ && !fileExists(plugin_dir_ + L"\\nvngx_vsr.dll")) {
        *error = "nvngx_vsr.dll is missing from the NGX plugin directory";
        return false;
    }
    if (needs_truehdr_ && !fileExists(plugin_dir_ + L"\\nvngx_truehdr.dll")) {
        *error = "nvngx_truehdr.dll is missing from the NGX plugin directory";
        return false;
    }
    ID3D12Device* device = as<ID3D12Device>(interop.device());
    if (device == nullptr) {
        *error = "the interop device is missing";
        return false;
    }
    device_ = device;
    interop_ = &interop;

    auto cleanup = [this]() {
        release_features();
        if (command_list_ != nullptr) {
            as<ID3D12GraphicsCommandList>(command_list_)->Release();
            command_list_ = nullptr;
        }
        if (allocator_ != nullptr) {
            as<ID3D12CommandAllocator>(allocator_)->Release();
            allocator_ = nullptr;
        }
        device_ = nullptr;
        interop_ = nullptr;
        initialized_ = false;
    };
    auto fail = [error, &cleanup](const std::string& text) {
        cleanup();
        *error = text;
        return false;
    };

    ID3D12CommandAllocator* allocator = nullptr;
    HRESULT hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                 kIidCommandAllocator,
                                                 reinterpret_cast<void**>(&allocator));
    if (FAILED(hr) || allocator == nullptr) {
        return fail("CreateCommandAllocator for the NGX command list failed");
    }
    allocator_ = allocator;
    ID3D12GraphicsCommandList* list = nullptr;
    hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator, nullptr,
                                   kIidGraphicsCommandList,
                                   reinterpret_cast<void**>(&list));
    if (FAILED(hr) || list == nullptr) {
        return fail("CreateCommandList for the NGX evaluator failed");
    }
    command_list_ = list;
    if (FAILED(list->Close())) {
        return fail("closing the initial NGX command list failed");
    }
    {
        ID3D12CommandList* lists[] = {list};
        as<ID3D12CommandQueue>(interop.queue())->ExecuteCommandLists(1, lists);
    }
    std::string flush_error;
    if (!interop.flush_queue(&flush_error)) {
// The reference implementation makes sure the queue and allocator are live
// before NGX takes over the device.
        return fail("initial NGX queue submission failed: " + flush_error);
    }
    NVSDK_NGX_FeatureCommonInfo common{};
    wchar_t const* paths[1] = {plugin_dir_.c_str()};
    common.PathListInfo.Path = paths;
    common.PathListInfo.Length = 1;
    common.InternalData = nullptr;
    common.LoggingInfo.LoggingCallback = nullptr;
    common.LoggingInfo.MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_OFF;
    common.LoggingInfo.DisableOtherLoggingSinks = false;

    NVSDK_NGX_Result status{};
    bool features_ready = true;
    std::string owner_error;
    {
        // One owner for the whole Init + feature-create handoff: TrueHDR is a
        // process-wide singleton, so the wait for its predecessor and the new
        // creation must be atomic with respect to other bridges.
        std::unique_lock<std::mutex> owner(g_ngx_process_mutex);
        if (needs_truehdr_ &&
            !g_truehdr_released.wait_for(owner, kTrueHdrHandoffTimeout,
                                         []() { return g_truehdr_live == 0; })) {
            features_ready = false;
            owner_error =
                "timed out waiting for the previous process-wide TrueHDR instance to be released";
        }
        if (features_ready) {
            status = NVSDK_NGX_D3D12_Init(
                static_cast<unsigned long long>(config.project_id), app_data_dir_.c_str(), device,
                &common, NVSDK_NGX_Version_API);
            if (NVSDK_NGX_FAILED(status)) {
                features_ready = false;
                owner_error = ngxResultText("NVSDK_NGX_D3D12_Init", status);
            } else {
                ngx_initialized_ = true;
                NVSDK_NGX_Parameter* params = nullptr;
                status = NVSDK_NGX_D3D12_GetCapabilityParameters(&params);
                if (NVSDK_NGX_FAILED(status) || params == nullptr) {
                    features_ready = false;
                    owner_error = ngxResultText("NVSDK_NGX_D3D12_GetCapabilityParameters", status);
                } else {
                    ngx_params_ = params;
                }
            }
        }
        if (features_ready) {
            if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator, nullptr))) {
                features_ready = false;
                owner_error = "resetting the NGX command list for feature creation failed";
            } else if (!create_features(&owner_error)) {
                features_ready = false;
            }
        }
    }
    if (!features_ready) {
        cleanup();
        *error = owner_error;
        return false;
    }
    if (needs_vsr_ && !needs_truehdr_) {
        if (!create_sdr_blit(error)) {
            cleanup();
            return false;
        }
    }
    if (FAILED(list->Close())) {
        return fail("closing the feature-creation command list failed");
    }
    {
        ID3D12CommandList* lists[] = {list};
        as<ID3D12CommandQueue>(interop.queue())->ExecuteCommandLists(1, lists);
    }
    if (!interop.flush_queue(&flush_error)) {
        return fail("NGX feature creation submission failed: " + flush_error);
    }
    initialized_ = true;
    return true;
}
bool NgxD3D12Bridge::create_features(std::string* error) {
    NVSDK_NGX_Parameter* params = as<NVSDK_NGX_Parameter>(ngx_params_);
    ID3D12GraphicsCommandList* list = as<ID3D12GraphicsCommandList>(command_list_);

    auto feature_ready = [this, error, params, list](bool truehdr) -> bool {
        const char* name = truehdr ? "TrueHDR" : "VSR";
        const char* available_name = truehdr ? NVSDK_NGX_Parameter_TrueHDR_Available
                                             : NVSDK_NGX_Parameter_VSR_Available;
        int available = 0;
        NVSDK_NGX_Result status =
            NVSDK_NGX_Parameter_GetI(params, available_name, &available);
        if (NVSDK_NGX_FAILED(status) || available == 0) {
            *error = std::string("NGX reports ") + name +
                     " as unavailable on this driver/adapter";
            return false;
        }
        size_t scratch = 0;
        status = NVSDK_NGX_D3D12_GetScratchBufferSize(
            truehdr ? NVSDK_NGX_Feature_TrueHDR : NVSDK_NGX_Feature_VSR, params, &scratch);
        if (NVSDK_NGX_FAILED(status)) {
            *error = ngxResultText("NVSDK_NGX_D3D12_GetScratchBufferSize", status);
            return false;
        }
        if (scratch != 0) {
            *error = std::format("{} unexpectedly needs {} scratch bytes", name, static_cast<unsigned long long>(scratch));
            return false;
        }
        NVSDK_NGX_Feature_Create_Params create{};
        if (truehdr) {
            status = NGX_D3D12_CREATE_TRUEHDR_EXT(list, node_mask_, node_mask_,
                                                  reinterpret_cast<NVSDK_NGX_Handle**>(
                                                      &truehdr_handle_),
                                                  params, &create);
        } else {
            status = NGX_D3D12_CREATE_VSR_EXT(list, node_mask_, node_mask_,
                                              reinterpret_cast<NVSDK_NGX_Handle**>(
                                                  &vsr_handle_),
                                              params, &create);
        }
        if (NVSDK_NGX_FAILED(status)) {
            *error = ngxResultText(truehdr ? "NGX_D3D12_CREATE_TRUEHDR_EXT"
                                           : "NGX_D3D12_CREATE_VSR_EXT",
                                   status) +
                     " [" + std::to_string(input_width_) + "x" + std::to_string(input_height_) +
                     " -> " + std::to_string(output_width_) + "x" + std::to_string(output_height_) +
                     ", subrect=" + std::to_string(scaled_width_) + "x" +
                     std::to_string(scaled_height_) + "@" + std::to_string(output_offset_x_) + "," +
                     std::to_string(output_offset_y_) + "]";
            return false;
        }
        // The caller holds g_ngx_process_mutex; release_features() decrements it.
        if (truehdr) ++g_truehdr_live;
        return true;
    };

    if (needs_truehdr_ && !feature_ready(true)) {
        return false;
    }
    if (needs_vsr_ && !feature_ready(false)) {
        return false;
    }
    return true;
}
bool NgxD3D12Bridge::process(uint64_t input_fence_value, std::string* error, bool reset_temporal) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_ || interop_ == nullptr) {
        *error = "the NGX bridge is not initialized";
        return false;
    }
    if (!apply_pending_stats(error)) {
        return false;
    }
    if (interop_->pollDeviceLost(error)) {
        return false;
    }
    if (!interop_->wait_for_fence_value(pending_signal_, kFenceTimeout, error)) {
        return false;
    }
    if (!interop_->wait_for_queue_depth(2, kFenceTimeout, error)) {
        return false;
    }
    if (!interop_->queue_wait_fence(input_fence_value, error)) {
        return false;
    }
    ID3D12CommandAllocator* allocator = as<ID3D12CommandAllocator>(allocator_);
// A single command allocator can only be reset once the GPU retired the
// previous list.  The queue itself is capped at two submissions, but the
// allocator needs the stricter guarantee.
    ID3D12GraphicsCommandList* list = as<ID3D12GraphicsCommandList>(command_list_);
    if (FAILED(allocator->Reset()) || FAILED(list->Reset(allocator, nullptr))) {
        *error = "resetting the NGX command list failed";
        return false;
    }
    ID3D12Resource* input = as<ID3D12Resource>(interop_->input_resource());
    ID3D12Resource* output = as<ID3D12Resource>(interop_->output_resource());
    ID3D12Resource* mid = needs_mid_ ? as<ID3D12Resource>(interop_->mid_resource()) : nullptr;
    const int common = static_cast<int>(D3D12_RESOURCE_STATE_COMMON);
    const int srv = static_cast<int>(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    const int uav = static_cast<int>(D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    int input_state = common;
    int output_state = common;
    int mid_state = common;
    auto move = [this](ID3D12Resource* resource, int& state, int next) {
        if (resource == nullptr || state == next) {
            return;
        }
        transition(resource, state, next);
        state = next;
    };

    bool eval_ok = true;
    std::string eval_error;

    move(input, input_state, srv);
    if (needs_vsr_) {
        if (ngx_params_ != nullptr) {
            NVSDK_NGX_Parameter_SetI(as<NVSDK_NGX_Parameter>(ngx_params_),
                                     NVSDK_NGX_Parameter_Reset,
                                     reset_temporal ? 1 : 0);
        }
        ID3D12Resource* target = needs_mid_ ? mid : output;
        int& target_state = needs_mid_ ? mid_state : output_state;
// The evaluator can fail after some barriers were recorded.  Put every
// touched resource back into COMMON, close the list and keep the queue
// timeline monotonic so a retry or a clean destroy stays valid.
        move(target, target_state, uav);
        NVSDK_NGX_D3D12_VSR_Eval_Params eval{};
        eval.pInput = input;
        eval.pOutput = target;
        eval.InputSubrectBase = {0, 0};
        eval.InputSubrectSize = {static_cast<unsigned int>(input_width_),
                                 static_cast<unsigned int>(input_height_)};
        eval.OutputSubrectBase = {static_cast<unsigned int>(output_offset_x_),
                                  static_cast<unsigned int>(output_offset_y_)};
        eval.OutputSubrectSize = {static_cast<unsigned int>(scaled_width_),
                                  static_cast<unsigned int>(scaled_height_)};
        eval.QualityLevel = static_cast<NVSDK_NGX_VSR_QualityLevel>(vsr_quality_);
        const NVSDK_NGX_Result status = NGX_D3D12_EVALUATE_VSR_EXT(
            list, as<NVSDK_NGX_Handle>(vsr_handle_), as<NVSDK_NGX_Parameter>(ngx_params_),
            &eval);
        if (NVSDK_NGX_FAILED(status)) {
            eval_ok = false;
            eval_error = ngxResultText("NGX_D3D12_EVALUATE_VSR_EXT", status) +
                         " [" + std::to_string(input_width_) + "x" + std::to_string(input_height_) +
                         " -> " + std::to_string(output_width_) + "x" +
                         std::to_string(output_height_) + ", subrect=" +
                         std::to_string(scaled_width_) + "x" + std::to_string(scaled_height_) +
                         "@" + std::to_string(output_offset_x_) + "," +
                         std::to_string(output_offset_y_) + "]";
        } else {
            uav_barrier(target);
            if (needs_mid_) {
                move(mid, mid_state, srv);
            }
        }
    }
    if (eval_ok && needs_vsr_ && !needs_truehdr_ && sdr_pso_ != nullptr) {
        move(mid, mid_state, srv);
        move(output, output_state, uav);
        list->SetComputeRootSignature(as<ID3D12RootSignature>(sdr_root_signature_));
        list->SetPipelineState(as<ID3D12PipelineState>(sdr_pso_));
        ID3D12DescriptorHeap* heaps[] = {as<ID3D12DescriptorHeap>(sdr_descriptor_heap_)};
        list->SetDescriptorHeaps(1, heaps);
        D3D12_GPU_DESCRIPTOR_HANDLE gpu_handle =
            as<ID3D12DescriptorHeap>(sdr_descriptor_heap_)->GetGPUDescriptorHandleForHeapStart();
        const unsigned int inc_size =
            as<ID3D12Device>(device_)->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        list->SetComputeRootDescriptorTable(0, gpu_handle);
        gpu_handle.ptr += inc_size;
        list->SetComputeRootDescriptorTable(1, gpu_handle);
        list->Dispatch((output_width_ + 15) / 16, (output_height_ + 15) / 16, 1);
        uav_barrier(output);
    }
    if (eval_ok && needs_truehdr_) {
        ID3D12Resource* source = needs_mid_ ? mid : input;
        move(output, output_state, uav);
        NVSDK_NGX_D3D12_TRUEHDR_Eval_Params eval{};
        eval.pInput = source;
        eval.pOutput = output;
        eval.InputSubrectTL = {0, 0};
        eval.InputSubrectBR = {
            static_cast<unsigned int>(needs_mid_ ? output_width_ : input_width_),
            static_cast<unsigned int>(needs_mid_ ? output_height_ : input_height_)};
        eval.OutputSubrectTL = {0, 0};
        eval.OutputSubrectBR = {static_cast<unsigned int>(output_width_),
                                static_cast<unsigned int>(output_height_)};
        eval.Contrast = static_cast<unsigned int>(contrast_);
        eval.Saturation = static_cast<unsigned int>(saturation_);
        eval.MiddleGray = static_cast<unsigned int>(middle_gray_);
        eval.MaxLuminance = static_cast<unsigned int>(max_luminance_);
        const NVSDK_NGX_Result status = NGX_D3D12_EVALUATE_TRUEHDR_EXT(
            list, as<NVSDK_NGX_Handle>(truehdr_handle_),
            as<NVSDK_NGX_Parameter>(ngx_params_), &eval);
        if (NVSDK_NGX_FAILED(status)) {
// The helper writes Dimensions.Width/Height into TrueHDR.InRight /
// InBottom, which the SDK treats as absolute bottom-right coordinates.
            eval_ok = false;
            eval_error = ngxResultText("NGX_D3D12_EVALUATE_TRUEHDR_EXT", status);
        } else {
            uav_barrier(output);
        }
    }
    if (eval_ok) {
        move(output, output_state, common);
        if (needs_mid_) {
            move(mid, mid_state, common);
        }
        move(input, input_state, common);
    } else {
        if (needs_mid_ && mid_state != common) {
            move(mid, mid_state, common);
        }
        move(output, output_state, common);
        move(input, input_state, common);
    }
    if (FAILED(list->Close())) {
        *error = "closing the NGX command list failed";
        initialized_ = false;
        return false;
    }
    ID3D12CommandList* lists[] = {list};
    as<ID3D12CommandQueue>(interop_->queue())->ExecuteCommandLists(1, lists);

    uint64_t signal = input_fence_value + 1;
// Reverse order of use so the restored states are valid even though the
// feature never wrote its target.
    if (signal <= interop_->timeline_value()) {
        signal = interop_->timeline_value() + 1;
    }
    interop_->adopt_timeline(signal);
    if (!interop_->queue_signal_fence(signal, error)) {
        initialized_ = false;
        return false;
    }
    pending_signal_ = signal;

    if (!eval_ok) {
        initialized_ = false;
        *error = eval_error;
        return false;
    }
    return true;
}
bool NgxD3D12Bridge::apply_pending_stats(std::string* error) {
    (void)error;
    if (!has_pending_stats_) {
        return true;
    }
    has_pending_stats_ = false;
    const double y =
        std::isfinite(pending_stats_.y_norm) ? std::clamp(pending_stats_.y_norm, 0.0, 1.0) : 0.0;
    const double p =
        std::isfinite(pending_stats_.p_high) ? std::clamp(pending_stats_.p_high, 0.0, 1.0) : 0.0;

    const double base_contrast = static_cast<double>(base_contrast_);
    const double base_saturation = static_cast<double>(base_saturation_);
    const double base_middle = static_cast<double>(base_middle_gray_);
    const double contrast_dark_min = std::max(0.0, base_contrast - 20.0);
    const double contrast_highlight_cap = std::max(0.0, base_contrast - 15.0);
    const double middle_dark_max = std::min(100.0, base_middle + 4.0);
    const double middle_min = std::max(10.0, base_middle - 8.0);
    const double saturation_min = std::max(0.0, base_saturation - 7.0);

    double contrast = y >= kDarkY
                          ? base_contrast
                          : contrast_dark_min +
                                (base_contrast - contrast_dark_min) * (y / kDarkY);
    if (p > kHighP) {
        contrast = std::min(contrast, contrast_highlight_cap);
    }
    double middle_gray = base_middle;
    if (p > kHighP) {
        middle_gray = base_middle - (base_middle - middle_min) *
                                        std::min(1.0, (p - kHighP) / kHighPSpan);
    } else if (y < kDarkY) {
        middle_gray =
            base_middle + (middle_dark_max - base_middle) * (1.0 - y / kDarkY);
    }
    double saturation = base_saturation;
    if (p > kHighP) {
        saturation = base_saturation - (base_saturation - saturation_min) *
                                           std::min(1.0, (p - kHighP) / kHighPSpan);
    }
    if (!stats_initialized_ || pending_stats_.scene_cut != 0) {
        smooth_contrast_ = contrast;
        smooth_middle_gray_ = middle_gray;
        smooth_saturation_ = saturation;
        stats_initialized_ = true;
    } else {
        smooth_contrast_ =
            kDefaultSmoothing * smooth_contrast_ + (1.0 - kDefaultSmoothing) * contrast;
        smooth_middle_gray_ =
            kDefaultSmoothing * smooth_middle_gray_ + (1.0 - kDefaultSmoothing) * middle_gray;
        smooth_saturation_ =
            kDefaultSmoothing * smooth_saturation_ + (1.0 - kDefaultSmoothing) * saturation;
    }
    contrast_ = std::clamp(static_cast<int>(std::lround(smooth_contrast_)), 0, 200);
    middle_gray_ = std::clamp(static_cast<int>(std::lround(smooth_middle_gray_)), 10, 100);
    saturation_ = std::clamp(static_cast<int>(std::lround(smooth_saturation_)), 0, 200);
    return true;
}
bool NgxD3D12Bridge::flush(std::string* error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pending_signal_ == 0 || interop_ == nullptr) {
        return true;
    }
    if (!interop_->wait_for_fence_value(pending_signal_, kFenceTimeout, error)) {
        return false;
    }
    pending_signal_ = 0;
    return true;
}
void NgxD3D12Bridge::set_frame_stats(const RtxNgxFrameStats& stats) {
    std::lock_guard<std::mutex> lock(mutex_);
    pending_stats_ = stats;
    has_pending_stats_ = true;
}
void NgxD3D12Bridge::transition(void* resource, int before, int after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = as<ID3D12Resource>(resource);
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = static_cast<D3D12_RESOURCE_STATES>(before);
    barrier.Transition.StateAfter = static_cast<D3D12_RESOURCE_STATES>(after);
    as<ID3D12GraphicsCommandList>(command_list_)->ResourceBarrier(1, &barrier);
}
void NgxD3D12Bridge::uav_barrier(void* resource) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.UAV.pResource = as<ID3D12Resource>(resource);
    as<ID3D12GraphicsCommandList>(command_list_)->ResourceBarrier(1, &barrier);
}
bool NgxD3D12Bridge::create_sdr_blit(std::string* error) {
    release_sdr_blit();
    ID3D12Device* device = as<ID3D12Device>(device_);
    if (device == nullptr || interop_ == nullptr) {
        *error = "cannot create SDR blit without a D3D12 device and interop";
        return false;
    }
    ID3D12RootSignature* root_sig = nullptr;
    HRESULT hr = device->CreateRootSignature(0, g_sdr_blit_rs, sizeof(g_sdr_blit_rs),
                                             kIidRootSignature, reinterpret_cast<void**>(&root_sig));
    if (FAILED(hr) || root_sig == nullptr) {
        *error = "CreateRootSignature for SDR blit failed";
        return false;
    }
    sdr_root_signature_ = root_sig;

    D3D12_COMPUTE_PIPELINE_STATE_DESC pso_desc{};
    pso_desc.pRootSignature = root_sig;
    pso_desc.CS = {g_sdr_blit_cs, sizeof(g_sdr_blit_cs)};
    ID3D12PipelineState* pso = nullptr;
    hr = device->CreateComputePipelineState(&pso_desc, kIidPipelineState, reinterpret_cast<void**>(&pso));
    if (FAILED(hr) || pso == nullptr) {
        *error = "CreateComputePipelineState for SDR blit failed";
        release_sdr_blit();
        return false;
    }
    sdr_pso_ = pso;

    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap_desc.NumDescriptors = 2;
    heap_desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    ID3D12DescriptorHeap* heap = nullptr;
    hr = device->CreateDescriptorHeap(&heap_desc, kIidDescriptorHeap, reinterpret_cast<void**>(&heap));
    if (FAILED(hr) || heap == nullptr) {
        *error = "CreateDescriptorHeap for SDR blit failed";
        release_sdr_blit();
        return false;
    }
    sdr_descriptor_heap_ = heap;

    D3D12_CPU_DESCRIPTOR_HANDLE cpu_handle = heap->GetCPUDescriptorHandleForHeapStart();
    const unsigned int inc_size =
        device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_SHADER_RESOURCE_VIEW_DESC srv_desc{};
    srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv_desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv_desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv_desc.Texture2D.MipLevels = 1;
    device->CreateShaderResourceView(as<ID3D12Resource>(interop_->mid_resource()), &srv_desc, cpu_handle);

    cpu_handle.ptr += inc_size;
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav_desc{};
    uav_desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    uav_desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    device->CreateUnorderedAccessView(as<ID3D12Resource>(interop_->output_resource()), nullptr, &uav_desc, cpu_handle);

    return true;
}
void NgxD3D12Bridge::release_sdr_blit() {
    if (sdr_pso_ != nullptr) {
        as<ID3D12PipelineState>(sdr_pso_)->Release();
        sdr_pso_ = nullptr;
    }
    if (sdr_root_signature_ != nullptr) {
        as<ID3D12RootSignature>(sdr_root_signature_)->Release();
        sdr_root_signature_ = nullptr;
// Descriptor 0: SRV for mid texture (R8G8B8A8_UNORM)
    }
    if (sdr_descriptor_heap_ != nullptr) {
        as<ID3D12DescriptorHeap>(sdr_descriptor_heap_)->Release();
        sdr_descriptor_heap_ = nullptr;
    }
}
void NgxD3D12Bridge::release_features() {
// Descriptor 1: UAV for output texture (RGBA16F)
    release_sdr_blit();
    bool truehdr_released = false;
    {
        // Same process-wide owner as create: feature handles are process state.
        std::lock_guard<std::mutex> owner(g_ngx_process_mutex);
        if (vsr_handle_ != nullptr) {
            (void)NVSDK_NGX_D3D12_ReleaseFeature(as<NVSDK_NGX_Handle>(vsr_handle_));
            vsr_handle_ = nullptr;
        }
        if (truehdr_handle_ != nullptr) {
            (void)NVSDK_NGX_D3D12_ReleaseFeature(as<NVSDK_NGX_Handle>(truehdr_handle_));
            truehdr_handle_ = nullptr;
            if (g_truehdr_live > 0) --g_truehdr_live;
            truehdr_released = true;
        }
        if (ngx_params_ != nullptr) {
            (void)NVSDK_NGX_D3D12_DestroyParameters(as<NVSDK_NGX_Parameter>(ngx_params_));
            ngx_params_ = nullptr;
        }
        ngx_initialized_ = false;
    }
    if (truehdr_released) g_truehdr_released.notify_all();
}
void NgxD3D12Bridge::release() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (interop_ != nullptr && pending_signal_ != 0) {
        std::string ignored;
        (void)interop_->wait_for_fence_value(pending_signal_, kFenceTimeout, &ignored);
        pending_signal_ = 0;
    }
    release_features();
    if (command_list_ != nullptr) {
        ID3D12GraphicsCommandList* list = as<ID3D12GraphicsCommandList>(command_list_);
        (void)list->Close();
        as<ID3D12GraphicsCommandList>(command_list_)->Release();
// The programming guide requires parameter maps to be destroyed before
// shutdown; doing it afterwards hangs on driver 617.14.
        command_list_ = nullptr;
    }
    if (allocator_ != nullptr) {
        as<ID3D12CommandAllocator>(allocator_)->Release();
        allocator_ = nullptr;
    }
    device_ = nullptr;
// NVSDK_NGX_D3D12_Shutdown1 is deliberately not called.  On driver
// 617.14 with the static stub it never returns: the stack settles in
// _nvngx!Shutdown1 -> nvapi64 -> NvTelemetryAPI64 waiting on a
// telemetry teardown that never signals (reproduced with both the
// device and nullptr, before any evaluation).  Feature handles and
// parameter maps are released above, so the only cost is that the
// NGX runtime stays initialised until process exit.  One bridge lives
// for the whole job, so this does not accumulate per frame.
    interop_ = nullptr;
    initialized_ = false;
}
}  // namespace rtx_ngx
// Never submit a half-recorded command list during teardown; just close it
// if it was left open so D3D12 does not complain on Release().
