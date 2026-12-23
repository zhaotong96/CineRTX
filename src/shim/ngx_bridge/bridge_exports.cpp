/* SPDX-License-Identifier: MIT OR Apache-2.0
 * Copyright (C) 2026 RTX Transcode Engine contributors
 *
 * C ABI exports for the isolated NGX bridge.
 * Phase 12 (Wave 12.2-B1): eliminated SdkComponents and BridgeImpl (merged
 * directly into opaque C-ABI handle struct RtxNgxBridge).
 * Phase 14 (G-5): NvofEngine merged the same way; its session lives in the
 * nvof_* members and the nvofInit/nvofExecute/nvofRelease helpers.
 */

#if !defined(RTX_SHIM_STATIC)
#define RTX_SHIM_EXPORTS 1
#endif

#include "ngx_bridge_abi.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <utility>
#include <string>
#include <tuple>

#include "d3d12_interop.h"
#include "nv_func_tables.h"
#include "p010_pack_runtime.h"
#include "rife_engine.h"
#include "rife_pack_runtime.h"
#if defined(RTX_HAVE_NGX_SDK)
#include "ngx_d3d12_bridge.h"
#endif

namespace rtx_ngx {

// NVIDIA Optical Flow Accelerator C ABI subset (nvOFApi.h), bound from nvofapi64.dll at run time by nvofInit and
// never imported, so the bridge keeps no static dependency on the SDK.
typedef enum _NV_OF_STATUS {
    NV_OF_SUCCESS = 0,
    NV_OF_ERR_OF_NOT_AVAILABLE = 1,
    NV_OF_ERR_UNSUPPORTED_DEVICE = 2,
    NV_OF_ERR_DEVICE_DOES_NOT_EXIST = 3,
    NV_OF_ERR_INVALID_PTR = 4,
    NV_OF_ERR_INVALID_PARAM = 5,
    NV_OF_ERR_INVALID_CALL = 6,
    NV_OF_ERR_INVALID_VERSION = 7,
    NV_OF_ERR_OUT_OF_MEMORY = 8,
    NV_OF_ERR_NOT_INITIALIZED = 9,
    NV_OF_ERR_UNSUPPORTED_FEATURE = 10,
    NV_OF_ERR_GENERIC = 11,
} NV_OF_STATUS;

typedef enum _NV_OF_OUTPUT_VECTOR_GRID_SIZE {
    NV_OF_OUTPUT_VECTOR_GRID_SIZE_UNDEFINED = 0,
    NV_OF_OUTPUT_VECTOR_GRID_SIZE_1 = 1,
    NV_OF_OUTPUT_VECTOR_GRID_SIZE_2 = 2,
    NV_OF_OUTPUT_VECTOR_GRID_SIZE_4 = 4,
} NV_OF_OUTPUT_VECTOR_GRID_SIZE;

typedef enum _NV_OF_HINT_VECTOR_GRID_SIZE {
    NV_OF_HINT_VECTOR_GRID_SIZE_UNDEFINED = 0,
    NV_OF_HINT_VECTOR_GRID_SIZE_1 = 1,
    NV_OF_HINT_VECTOR_GRID_SIZE_2 = 2,
    NV_OF_HINT_VECTOR_GRID_SIZE_4 = 4,
    NV_OF_HINT_VECTOR_GRID_SIZE_8 = 8,
} NV_OF_HINT_VECTOR_GRID_SIZE;

typedef enum _NV_OF_MODE {
    NV_OF_MODE_UNDEFINED = 0,
    NV_OF_MODE_OPTICALFLOW = 1,
    NV_OF_MODE_STEREODISPARITY = 2,
} NV_OF_MODE;

typedef enum _NV_OF_PERF_LEVEL {
    NV_OF_PERF_LEVEL_UNDEFINED = 0,
    NV_OF_PERF_LEVEL_SLOW = 5,
    NV_OF_PERF_LEVEL_MEDIUM = 10,
    NV_OF_PERF_LEVEL_FAST = 20,
} NV_OF_PERF_LEVEL;

typedef enum _NV_OF_BUFFER_USAGE {
    NV_OF_BUFFER_USAGE_UNDEFINED = 0,
    NV_OF_BUFFER_USAGE_INPUT = 1,
    NV_OF_BUFFER_USAGE_OUTPUT = 2,
    NV_OF_BUFFER_USAGE_HINT = 3,
    NV_OF_BUFFER_USAGE_COST = 4,
    NV_OF_BUFFER_USAGE_GLOBAL_FLOW = 5,
} NV_OF_BUFFER_USAGE;

typedef enum _NV_OF_BUFFER_FORMAT {
    NV_OF_BUFFER_FORMAT_UNDEFINED = 0,
    NV_OF_BUFFER_FORMAT_GRAYSCALE8 = 1,
    NV_OF_BUFFER_FORMAT_NV12 = 2,
    NV_OF_BUFFER_FORMAT_ABGR8 = 3,
    NV_OF_BUFFER_FORMAT_SHORT = 4,
    NV_OF_BUFFER_FORMAT_SHORT2 = 5,
    NV_OF_BUFFER_FORMAT_UINT = 6,
    NV_OF_BUFFER_FORMAT_UINT8 = 7,
} NV_OF_BUFFER_FORMAT;

typedef enum _NV_OF_CUDA_BUFFER_TYPE {
    NV_OF_CUDA_BUFFER_TYPE_UNDEFINED = 0,
    NV_OF_CUDA_BUFFER_TYPE_CUARRAY = 1,
    NV_OF_CUDA_BUFFER_TYPE_CUDEVICEPTR = 2,
} NV_OF_CUDA_BUFFER_TYPE;

typedef enum _NV_OF_PRED_DIRECTION {
    NV_OF_PRED_DIRECTION_FORWARD = 0,
    NV_OF_PRED_DIRECTION_BOTH = 2,
} NV_OF_PRED_DIRECTION;

#pragma pack(push, 1)
typedef struct _NV_OF_FLOW_VECTOR {
    int16_t flowx;
    int16_t flowy;
} NV_OF_FLOW_VECTOR;
#pragma pack(pop)

using NV_OF_BOOL = uint32_t;
using NvOFHandle = void*;
using NvOFGPUBufferHandle = void*;
using NvOFPrivDataHandle = void*;

typedef struct _NV_OF_BUFFER_DESCRIPTOR {
    uint32_t width;
    uint32_t height;
    NV_OF_BUFFER_USAGE bufferUsage;
    NV_OF_BUFFER_FORMAT bufferFormat;
} NV_OF_BUFFER_DESCRIPTOR;

typedef struct _NV_OF_INIT_PARAMS {
    uint32_t width;
    uint32_t height;
    NV_OF_OUTPUT_VECTOR_GRID_SIZE outGridSize;
    NV_OF_HINT_VECTOR_GRID_SIZE hintGridSize;
    NV_OF_MODE mode;
    NV_OF_PERF_LEVEL perfLevel;
    NV_OF_BOOL enableExternalHints;
    NV_OF_BOOL enableOutputCost;
    NvOFPrivDataHandle hPrivData;
    uint32_t disparityRange;
    NV_OF_BOOL enableRoi;
    NV_OF_PRED_DIRECTION predDirection;
    NV_OF_BOOL enableGlobalFlow;
    NV_OF_BUFFER_FORMAT inputBufferFormat;
} NV_OF_INIT_PARAMS;

typedef struct _NV_OF_EXECUTE_INPUT_PARAMS {
    NvOFGPUBufferHandle inputFrame;
    NvOFGPUBufferHandle referenceFrame;
    NvOFGPUBufferHandle externalHints;
    NV_OF_BOOL disableTemporalHints;
    uint32_t padding;
    NvOFPrivDataHandle hPrivData;
    uint32_t numRois;
    void* roiData;
} NV_OF_EXECUTE_INPUT_PARAMS;

typedef struct _NV_OF_EXECUTE_OUTPUT_PARAMS {
    NvOFGPUBufferHandle outputBuffer;
    NvOFGPUBufferHandle outputCostBuffer;
    NvOFPrivDataHandle hPrivData;
    NvOFGPUBufferHandle bwdOutputBuffer;
    NvOFGPUBufferHandle bwdOutputCostBuffer;
    NvOFGPUBufferHandle globalFlowBuffer;
} NV_OF_EXECUTE_OUTPUT_PARAMS;

typedef struct _NV_OF_CUDA_BUFFER_STRIDE_INFO {
    struct {
        uint32_t strideXInBytes;
        uint32_t strideYInBytes;
    } strideInfo[3];
    uint32_t numPlanes;
} NV_OF_CUDA_BUFFER_STRIDE_INFO;

typedef struct _NV_OF_CUDA_API_FUNCTION_LIST {
    NV_OF_STATUS(__stdcall* nvCreateOpticalFlowCuda)(void* cuContext, NvOFHandle* hOf);
    NV_OF_STATUS(__stdcall* nvOFInit)(NvOFHandle hOf, const NV_OF_INIT_PARAMS* initParams);
    NV_OF_STATUS(__stdcall* nvOFCreateGPUBufferCuda)(
        NvOFHandle hOf, const NV_OF_BUFFER_DESCRIPTOR* bufferDesc,
        NV_OF_CUDA_BUFFER_TYPE bufferType, NvOFGPUBufferHandle* ofGpuBuffer);
    void* nvOFGPUBufferGetCUarray;
    uint64_t(__stdcall* nvOFGPUBufferGetCUdeviceptr)(NvOFGPUBufferHandle ofGpuBuffer);
    NV_OF_STATUS(__stdcall* nvOFGPUBufferGetStrideInfo)(
        NvOFGPUBufferHandle ofGpuBuffer, NV_OF_CUDA_BUFFER_STRIDE_INFO* strideInfo);
    NV_OF_STATUS(__stdcall* nvOFSetIOCudaStreams)(NvOFHandle hOf, void* inputStream, void* outputStream);
    NV_OF_STATUS(__stdcall* nvOFExecute)(
        NvOFHandle hOf, const NV_OF_EXECUTE_INPUT_PARAMS* executeInParams,
        NV_OF_EXECUTE_OUTPUT_PARAMS* executeOutParams);
    NV_OF_STATUS(__stdcall* nvOFDestroyGPUBufferCuda)(NvOFGPUBufferHandle buffer);
    NV_OF_STATUS(__stdcall* nvOFDestroy)(NvOFHandle hOf);
    NV_OF_STATUS(__stdcall* nvOFGetLastError)(NvOFHandle hOf, char lastError[], uint32_t* size);
    NV_OF_STATUS(__stdcall* nvOFGetCaps)(NvOFHandle hOf, uint32_t capsParam, uint32_t* capsVal, uint32_t* size);
} NV_OF_CUDA_API_FUNCTION_LIST;

typedef NV_OF_STATUS(__stdcall* PFNNvOFAPICreateInstanceCuda)(
    uint32_t apiVer, NV_OF_CUDA_API_FUNCTION_LIST* functionList);

}  // namespace rtx_ngx

namespace {
void nvofRelease(RtxNgxBridge& bridge) noexcept;
}

// @rtx-type-justification
// Category: C-ABI
// Why-Std-Fails: ngx_bridge_abi.h 导出的不透明 C ABI 句柄 struct RtxNgxBridge 的唯一实体定义，由 extern "C" create/destroy 跨越 DLL 边界持有并析构。
// Invariant: 所有成员变更与销毁受 remaster_mutex、metadata_mutex（error 与预览元数据）或独占销毁周期保护；锁序恒为 remaster_mutex -> metadata_mutex；析构顺序先 flush NGX 再释放 CUDA 设备缓冲、事件与 NVOFA 会话。
struct RtxNgxBridge {
    RtxNgxBridgeConfig config{};
    std::unique_ptr<rtx_ngx::D3D12Interop> interop;
#if defined(RTX_HAVE_NGX_SDK)
    std::unique_ptr<rtx_ngx::NgxD3D12Bridge> ngx;
#endif
    std::string error;
    /* (vsr_dll_present, truehdr_dll_present, host_stub_linked) */
    std::tuple<bool, bool, bool> sdk{false, false, false};

    // CUDA Driver API table owned by this Bridge handle: every CUDA consumer in the bridge
    // borrows it instead of reaching for process-wide module-load state.
    rtx_ngx::nv_cuda::NvCudaDriver cuda;

    std::mutex remaster_mutex;
    // Guards error plus the preview publication metadata (preview_ring, preview_pitch,
    // preview_ready, last_preview_ptr).  Acquired only after remaster_mutex, never before.
    std::mutex metadata_mutex;
    uint64_t p010_ring[3] = {0, 0, 0};
    size_t p010_pitch = 0;
    uint64_t p010_bytes = 0;
    uint64_t remaster_frames_issued = 0;
    void* remaster_event[4] = {nullptr, nullptr, nullptr, nullptr};
    bool remaster_events_ready = false;
    RtxNgxRemasterStats remaster_stats{};
    uint64_t stats_devptr = 0;
    uint64_t preview_ring[RTX_PREVIEW_BUSY_FLAG_SLOTS] = {};
    uint32_t preview_pitch = 0;
    bool preview_ready = false;
    uint64_t last_preview_ptr = 0;
    bool headless_playback = false;
    void* lut_tex = nullptr;
    void* lut_array = nullptr;
    int32_t lut_dim = 0;
    uint64_t upload_buffer = 0;
    size_t upload_bytes = 0;
    uint64_t interp_buffer = 0;
    size_t interp_bytes = 0;
    uint64_t interp_slot[4] = {0, 0, 0, 0};
    size_t interp_slot_bytes[4] = {0, 0, 0, 0};
    uint64_t nvof_d_block_sad = 0;
    uint32_t last_block_sad[64] = {};
    bool last_block_sad_valid = false;
    // NVOFA optical-flow session, bound lazily by nvofInit for the source size; nvof_buffer is
    // (input, reference, forward flow, forward cost, backward flow, backward cost).
    void* nvof_module = nullptr;
    rtx_ngx::NV_OF_CUDA_API_FUNCTION_LIST nvof_api{};
    rtx_ngx::NvOFHandle nvof_handle = nullptr;
    rtx_ngx::NvOFGPUBufferHandle nvof_buffer[6] = {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    uint64_t nvof_input_devptr = 0;
    uint64_t nvof_ref_devptr = 0;
    uint64_t nvof_flow_devptr = 0;
    uint64_t nvof_cost_devptr = 0;
    uint64_t nvof_bwd_flow_devptr = 0;
    rtx_ngx::NV_OF_CUDA_BUFFER_STRIDE_INFO nvof_input_stride{};
    uint32_t nvof_input_pitch = 0;  // bytes per luma row of the NVOFA input buffers
    uint32_t nvof_input_rows = 0;   // luma rows before the chroma plane of the NVOFA input buffers
    rtx_ngx::NV_OF_CUDA_BUFFER_STRIDE_INFO nvof_flow_stride{};
    rtx_ngx::NV_OF_CUDA_BUFFER_STRIDE_INFO nvof_cost_stride{};
    rtx_ngx::NV_OF_CUDA_BUFFER_STRIDE_INFO nvof_bwd_flow_stride{};
    uint32_t nvof_width = 0;
    uint32_t nvof_height = 0;
    uint32_t nvof_grid_width = 0;
    uint32_t nvof_grid_height = 0;
    uint32_t nvof_flow_stride_bytes = 0;
    uint32_t nvof_cost_stride_bytes = 0;
    uint32_t nvof_bwd_flow_stride_bytes = 0;
    std::unique_ptr<rtx_ngx::RifeEngine> rife_engine;

    ~RtxNgxBridge() {
        rife_engine.reset();
#if defined(RTX_HAVE_NGX_SDK)
        if (ngx) {
            std::string ignored;
            // Destructors cannot propagate errors, and the NGX context is torn down right after this flush.
            (void)ngx->flush(&ignored);
        }
#endif
        if (interop) {
            std::string ignored;
            for (uint64_t& buffer : p010_ring) {
                // Teardown cleanup: a failed free only leaks memory that the process reclaims on exit.
                if (buffer != 0) { (void)interop->free_device(buffer, &ignored); buffer = 0; }
            }
            for (uint64_t* dev : {&stats_devptr, &upload_buffer, &interp_buffer, &nvof_d_block_sad}) {
                // Teardown cleanup: no caller can observe a free failure here.
                if (*dev != 0) { (void)interop->free_device(*dev, &ignored); *dev = 0; }
            }
            for (uint64_t& slot : interp_slot) {
                // Teardown cleanup: no caller can observe a free failure here.
                if (slot != 0) { (void)interop->free_device(slot, &ignored); slot = 0; }
            }
            for (uint64_t& buffer : preview_ring) buffer = 0;
            interop->destroy_lut_texture(&lut_tex, &lut_array);
            for (void*& event : remaster_event) { interop->event_destroy(event); event = nullptr; }
        }
        remaster_events_ready = false;
        nvofRelease(*this);
    }
};

static_assert(sizeof(RtxNgxBridge::preview_ring) / sizeof(RtxNgxBridge::preview_ring[0]) ==
                  RTX_PREVIEW_BUSY_FLAG_SLOTS,
              "preview ring must match the busy-flag slot count");

namespace {

// Callers outside metadata_mutex use these helpers.  Code already inside the guard writes
// `error` directly: calling a helper there would re-lock the non-recursive mutex (doc 09 §5.1).
// Callers may already hold remaster_mutex.
void setBridgeError(RtxNgxBridge& bridge, std::string text) {
    std::lock_guard<std::mutex> lock(bridge.metadata_mutex);
    bridge.error = std::move(text);
}

void clearBridgeError(RtxNgxBridge& bridge) {
    std::lock_guard<std::mutex> lock(bridge.metadata_mutex);
    bridge.error.clear();
}

// Layout of the driver API's CUDA_MEMCPY2D, spelled out so no CUDA header is needed.
typedef struct CUDA_MEMCPY2D_st {
    size_t srcXInBytes;
    size_t srcY;
    int srcMemoryType;
    const void* srcHost;
    uint64_t srcDevice;
    void* srcArray;
    size_t srcPitch;
    size_t dstXInBytes;
    size_t dstY;
    int dstMemoryType;
    void* dstHost;
    uint64_t dstDevice;
    void* dstArray;
    size_t dstPitch;
    size_t WidthInBytes;
    size_t Height;
} CUDA_MEMCPY2D_V2;

// Drops the NVOFA buffers, then the session, then nvofapi64.dll. Safe on a never-bound bridge.
void nvofRelease(RtxNgxBridge& bridge) noexcept {
    if (bridge.nvof_api.nvOFDestroyGPUBufferCuda) {
        for (rtx_ngx::NvOFGPUBufferHandle& buffer : bridge.nvof_buffer) {
            if (buffer) {
                bridge.nvof_api.nvOFDestroyGPUBufferCuda(buffer);
                buffer = nullptr;
            }
        }
    }
    if (bridge.nvof_handle && bridge.nvof_api.nvOFDestroy) {
        bridge.nvof_api.nvOFDestroy(bridge.nvof_handle);
        bridge.nvof_handle = nullptr;
    }
    bridge.nvof_input_devptr = bridge.nvof_ref_devptr = bridge.nvof_flow_devptr = bridge.nvof_cost_devptr =
        bridge.nvof_bwd_flow_devptr = 0;
    bridge.nvof_width = bridge.nvof_height = 0;
    if (bridge.nvof_module) {
        FreeLibrary(static_cast<HMODULE>(bridge.nvof_module));
        bridge.nvof_module = nullptr;
    }
}

// Binds nvofapi64.dll and creates the optical-flow session for `width` x `height` NV12 frames: bidirectional flow
// (forward and backward) on a 4x4 vector grid at the SLOW perf level, with cost buffers. The caller must hold
// remaster_mutex.
bool nvofInit(RtxNgxBridge& bridge, uint32_t width, uint32_t height, std::string* error) {
    void* const cuContext = bridge.interop->context();
    void* const stream = bridge.interop->pack_stream();
    if (!cuContext || width == 0 || height == 0) {
        if (error) *error = "Invalid NVOFA parameters or CUDA context";
        return false;
    }
    if (!bridge.cuda.loaded()) {
        if (error) *error = "Failed to bind CUDA driver functions for NVOFA";
        return false;
    }
    rtx_ngx::NV_OF_CUDA_API_FUNCTION_LIST& api = bridge.nvof_api;
    rtx_ngx::PFNNvOFAPICreateInstanceCuda pfnCreate = nullptr;
    bridge.nvof_module = LoadLibraryExW(L"nvofapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!bridge.nvof_module) {
        if (error) *error = "Cannot load C:\\Windows\\System32\\nvofapi64.dll";
        return false;
    }
    pfnCreate = reinterpret_cast<rtx_ngx::PFNNvOFAPICreateInstanceCuda>(
        GetProcAddress(static_cast<HMODULE>(bridge.nvof_module), "NvOFAPICreateInstanceCuda"));

    if (!pfnCreate) {
        if (error) *error = "NvOFAPICreateInstanceCuda entry point not found in nvofapi64.dll";
        nvofRelease(bridge);
        return false;
    }
    constexpr uint32_t kApiVer = (5 << 4) | 0;
    rtx_ngx::NV_OF_STATUS st = pfnCreate(kApiVer, &api);
    if (st != rtx_ngx::NV_OF_SUCCESS) {
        if (error) *error = "NvOFAPICreateInstanceCuda failed with status " + std::to_string(st);
        nvofRelease(bridge);
        return false;
    }
    st = api.nvCreateOpticalFlowCuda(cuContext, &bridge.nvof_handle);
    if (st != rtx_ngx::NV_OF_SUCCESS || !bridge.nvof_handle) {
        if (error) *error = "nvCreateOpticalFlowCuda failed with status " + std::to_string(st);
        nvofRelease(bridge);
        return false;
    }
    rtx_ngx::NV_OF_INIT_PARAMS initParams{};
    initParams.width = width;
    initParams.height = height;
    initParams.outGridSize = rtx_ngx::NV_OF_OUTPUT_VECTOR_GRID_SIZE_4;
    initParams.mode = rtx_ngx::NV_OF_MODE_OPTICALFLOW;
    initParams.perfLevel = rtx_ngx::NV_OF_PERF_LEVEL_SLOW;
    initParams.predDirection = rtx_ngx::NV_OF_PRED_DIRECTION_BOTH;
    initParams.enableOutputCost = 1;
    initParams.inputBufferFormat = rtx_ngx::NV_OF_BUFFER_FORMAT_NV12;

    st = api.nvOFInit(bridge.nvof_handle, &initParams);
    if (st != rtx_ngx::NV_OF_SUCCESS) {
        if (error) *error = "nvOFInit failed with status " + std::to_string(st);
        nvofRelease(bridge);
        return false;
    }
    const rtx_ngx::NV_OF_STATUS stream_status = api.nvOFSetIOCudaStreams(bridge.nvof_handle, stream, stream);
    if (stream_status != rtx_ngx::NV_OF_SUCCESS) {
        if (error) *error = "nvOFSetIOCudaStreams failed with status " + std::to_string(stream_status);
        nvofRelease(bridge);
        return false;
    }

    bridge.nvof_width = width;
    bridge.nvof_height = height;
    bridge.nvof_grid_width = (width + 3u) / 4u;
    bridge.nvof_grid_height = (height + 3u) / 4u;

    auto allocBuf = [&](uint32_t w, uint32_t h, rtx_ngx::NV_OF_BUFFER_USAGE usage, rtx_ngx::NV_OF_BUFFER_FORMAT fmt,
                        rtx_ngx::NvOFGPUBufferHandle* out_h, uint64_t* out_ptr,
                        rtx_ngx::NV_OF_CUDA_BUFFER_STRIDE_INFO* out_stride, const char* label) -> bool {
        rtx_ngx::NV_OF_BUFFER_DESCRIPTOR desc{};
        desc.width = w;
        desc.height = h;
        desc.bufferUsage = usage;
        desc.bufferFormat = fmt;
        const rtx_ngx::NV_OF_STATUS r = api.nvOFCreateGPUBufferCuda(bridge.nvof_handle, &desc,
                                                                    rtx_ngx::NV_OF_CUDA_BUFFER_TYPE_CUDEVICEPTR, out_h);
        if (r != rtx_ngx::NV_OF_SUCCESS) {
            if (error) *error = std::string("nvOFCreateGPUBufferCuda for ") + label + " failed: " + std::to_string(r);
            return false;
        }
        *out_ptr = api.nvOFGPUBufferGetCUdeviceptr(*out_h);
        if (out_stride) {
            const rtx_ngx::NV_OF_STATUS stride_status = api.nvOFGPUBufferGetStrideInfo(*out_h, out_stride);
            if (stride_status != rtx_ngx::NV_OF_SUCCESS) {
                if (error) *error = std::string("nvOFGPUBufferGetStrideInfo for ") + label + " failed: " + std::to_string(stride_status);
                return false;
            }
        }
        return true;
    };

    uint64_t bwd_cost_devptr = 0;
    if (!allocBuf(width, height, rtx_ngx::NV_OF_BUFFER_USAGE_INPUT, rtx_ngx::NV_OF_BUFFER_FORMAT_NV12,
                  &bridge.nvof_buffer[0], &bridge.nvof_input_devptr, &bridge.nvof_input_stride, "input buffer") ||
        !allocBuf(width, height, rtx_ngx::NV_OF_BUFFER_USAGE_INPUT, rtx_ngx::NV_OF_BUFFER_FORMAT_NV12,
                  &bridge.nvof_buffer[1], &bridge.nvof_ref_devptr, nullptr, "reference buffer") ||
        !allocBuf(bridge.nvof_grid_width, bridge.nvof_grid_height, rtx_ngx::NV_OF_BUFFER_USAGE_OUTPUT,
                  rtx_ngx::NV_OF_BUFFER_FORMAT_SHORT2,
                  &bridge.nvof_buffer[2], &bridge.nvof_flow_devptr, &bridge.nvof_flow_stride, "forward flow buffer") ||
        !allocBuf(bridge.nvof_grid_width, bridge.nvof_grid_height, rtx_ngx::NV_OF_BUFFER_USAGE_COST,
                  rtx_ngx::NV_OF_BUFFER_FORMAT_UINT8,
                  &bridge.nvof_buffer[3], &bridge.nvof_cost_devptr, &bridge.nvof_cost_stride, "forward cost buffer") ||
        !allocBuf(bridge.nvof_grid_width, bridge.nvof_grid_height, rtx_ngx::NV_OF_BUFFER_USAGE_OUTPUT,
                  rtx_ngx::NV_OF_BUFFER_FORMAT_SHORT2,
                  &bridge.nvof_buffer[4], &bridge.nvof_bwd_flow_devptr, &bridge.nvof_bwd_flow_stride,
                  "backward flow buffer") ||
        !allocBuf(bridge.nvof_grid_width, bridge.nvof_grid_height, rtx_ngx::NV_OF_BUFFER_USAGE_COST,
                  rtx_ngx::NV_OF_BUFFER_FORMAT_UINT8,
                  &bridge.nvof_buffer[5], &bwd_cost_devptr, nullptr, "backward cost buffer")) {
        nvofRelease(bridge);
        return false;
    }
    bridge.nvof_input_pitch = (bridge.nvof_input_stride.numPlanes > 0 &&
                                bridge.nvof_input_stride.strideInfo[0].strideXInBytes >= width)
                                   ? bridge.nvof_input_stride.strideInfo[0].strideXInBytes
                                   : width;
    bridge.nvof_input_rows = (bridge.nvof_input_stride.numPlanes > 1 &&
                              bridge.nvof_input_stride.strideInfo[0].strideYInBytes >= height)
                                 ? bridge.nvof_input_stride.strideInfo[0].strideYInBytes
                                 : height;
    bridge.nvof_flow_stride_bytes = (bridge.nvof_flow_stride.numPlanes > 0 &&
                                     bridge.nvof_flow_stride.strideInfo[0].strideXInBytes >= bridge.nvof_grid_width * 4u)
                                        ? bridge.nvof_flow_stride.strideInfo[0].strideXInBytes
                                        : bridge.nvof_grid_width * 4u;
    bridge.nvof_cost_stride_bytes = (bridge.nvof_cost_stride.numPlanes > 0 &&
                                     bridge.nvof_cost_stride.strideInfo[0].strideXInBytes >= bridge.nvof_grid_width)
                                        ? bridge.nvof_cost_stride.strideInfo[0].strideXInBytes
                                        : bridge.nvof_grid_width;
    // The backward flow is its own NVOFA buffer: its row stride may carry padding independently of the
    // forward flow, so it is read from that buffer and never reused from the forward one.
    bridge.nvof_bwd_flow_stride_bytes = (bridge.nvof_bwd_flow_stride.numPlanes > 0 &&
                                        bridge.nvof_bwd_flow_stride.strideInfo[0].strideXInBytes >=
                                            bridge.nvof_grid_width * 4u)
                                           ? bridge.nvof_bwd_flow_stride.strideInfo[0].strideXInBytes
                                           : bridge.nvof_grid_width * 4u;
    return true;
}

// Runs optical flow on the staged input and reference frames. The caller must hold remaster_mutex.
bool nvofRun(RtxNgxBridge& bridge, void* stream, uint64_t* out_fwd_flow, uint64_t* out_bwd_flow,
             uint64_t* out_cost, std::string* error, bool disable_temporal_hints = true);

// Runs optical flow between two NV12 device frames and returns the forward-flow, backward-flow and cost device
// pointers. Temporal hints stay disabled. The caller must hold remaster_mutex.
bool nvofExecute(RtxNgxBridge& bridge, uint64_t prev_nv12, uint64_t curr_nv12, uint32_t pitch, void* stream,
                 uint64_t* out_fwd_flow, uint64_t* out_bwd_flow, uint64_t* out_cost, std::string* error,
                 bool disable_temporal_hints = true) {
    if (!bridge.nvof_handle) {
        if (error) *error = "NVOFA engine is not initialized";
        return false;
    }
    const uint32_t width = bridge.nvof_width;
    const uint32_t height = bridge.nvof_height;
    const uint32_t dst_pitch = bridge.nvof_input_pitch;
    const uint32_t dst_y_rows = bridge.nvof_input_rows;

    auto copyNv12 = [&](uint64_t src, uint64_t dst) -> bool {
        CUDA_MEMCPY2D_V2 copy{};
        copy.srcMemoryType = 2;
        copy.dstMemoryType = 2;
        copy.WidthInBytes = width;
        copy.Height = height;
        copy.srcDevice = src;
        copy.srcPitch = pitch;
        copy.dstDevice = dst;
        copy.dstPitch = dst_pitch;
        if (bridge.cuda.memcpy2DAsync(&copy, stream) != 0) return false;
        copy.Height = height / 2;
        copy.srcDevice = src + static_cast<uint64_t>(pitch) * height;
        copy.dstDevice = dst + static_cast<uint64_t>(dst_pitch) * dst_y_rows;
        return bridge.cuda.memcpy2DAsync(&copy, stream) == 0;
    };
    if (!copyNv12(prev_nv12, bridge.nvof_input_devptr) ||
        !copyNv12(curr_nv12, bridge.nvof_ref_devptr)) {
        if (error) *error = "Failed to stage the NVOFA input frames";
        return false;
    }
    return nvofRun(bridge, stream, out_fwd_flow, out_bwd_flow, out_cost, error, disable_temporal_hints);
}

// Runs optical flow on the staged input and reference frames. The caller must hold remaster_mutex.
bool nvofRun(RtxNgxBridge& bridge, void* stream, uint64_t* out_fwd_flow, uint64_t* out_bwd_flow,
             uint64_t* out_cost, std::string* error, bool disable_temporal_hints) {
    if (!bridge.nvof_handle) {
        if (error) *error = "NVOFA engine is not initialized";
        return false;
    }
    // NVOFA executes on the streams bound by nvOFSetIOCudaStreams during nvofInit; this parameter is kept for the
    // caller's symmetry with the other launch helpers and has no use here.
    (void)stream;
    rtx_ngx::NV_OF_EXECUTE_INPUT_PARAMS inParams{};
    inParams.inputFrame = bridge.nvof_buffer[0];
    inParams.referenceFrame = bridge.nvof_buffer[1];
    // Temporal hints carry flow history across pairs; they must be dropped on the
    // first pair of a shot or after a seek/discontinuity (SPEC §3.3).
    inParams.disableTemporalHints = disable_temporal_hints ? 1 : 0;

    rtx_ngx::NV_OF_EXECUTE_OUTPUT_PARAMS outParams{};
    outParams.outputBuffer = bridge.nvof_buffer[2];
    outParams.outputCostBuffer = bridge.nvof_buffer[3];
    // predDirection is BOTH: the driver requires the backward outputs alongside the forward ones.
    outParams.bwdOutputBuffer = bridge.nvof_buffer[4];
    outParams.bwdOutputCostBuffer = bridge.nvof_buffer[5];

    const rtx_ngx::NV_OF_STATUS st = bridge.nvof_api.nvOFExecute(bridge.nvof_handle, &inParams, &outParams);
    if (st != rtx_ngx::NV_OF_SUCCESS) {
        if (error) *error = "nvOFExecute failed with status " + std::to_string(st);
        return false;
    }
    if (out_fwd_flow) *out_fwd_flow = bridge.nvof_flow_devptr;
    if (out_bwd_flow) *out_bwd_flow = bridge.nvof_bwd_flow_devptr;
    if (out_cost) *out_cost = bridge.nvof_cost_devptr;
    return true;
}

}  // namespace

namespace {

// Bridge creation can run on several threads at once (GUI playback, job workers, WebUI
// playback), and the RTX Video SDK reports its last create error process-wide. The text is
// guarded, and the C ABI's const char* points at a per-thread copy.
std::mutex g_bridge_error_mutex;
std::string g_last_bridge_create_error;
thread_local std::string g_bridge_error_text;

// Records a failed rtx_ngx_bridge_create in the process-wide channel that
// rtx_ngx_bridge_last_error(nullptr) reports.  The bridge instance is discarded on failure,
// so an instance-only error would never reach the caller.
void setBridgeCreateError(std::string text) {
    std::lock_guard<std::mutex> lock(g_bridge_error_mutex);
    g_last_bridge_create_error = std::move(text);
}

// Publishes the error already recorded on a bridge that is about to be destroyed.
void publishBridgeCreateError(RtxNgxBridge& impl) {
    std::string text;
    {
        std::lock_guard<std::mutex> lock(impl.metadata_mutex);
        text = impl.error;
    }
    if (text.empty()) text = "rtx_ngx_bridge: creation failed without a recorded reason";
    setBridgeCreateError(std::move(text));
}

constexpr const char* kSdkMissingDiagnostic =
    "rtx_ngx_bridge: the RTX Video SDK (linked nvsdk_ngx_s.lib plus "
    "nvngx_vsr.dll / nvngx_truehdr.dll) is not available, so VSR and TrueHDR cannot run.";

constexpr const char* kInteropOnlyDiagnostic =
    "rtx_ngx_bridge: the D3D12/CUDA interop layer is available, but the RTX "
    "Video SDK feature libraries are not installed, so VSR and TrueHDR cannot run (RTX_ERR_NGX).";

std::tuple<bool, bool, bool> probeSdk() {
    bool vsr = false;
    bool truehdr = false;
    bool host = false;
#if defined(RTX_HAVE_NGX_SDK)
    host = true;
#endif
    const std::wstring directory = rtx_ngx::plugin_directory();
    auto present = [&directory](const wchar_t* name) {
        const std::wstring path = directory + L"\\" + name;
        const DWORD attributes = GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
    };
    vsr = present(L"nvngx_vsr.dll");
    truehdr = present(L"nvngx_truehdr.dll");
    return {vsr, truehdr, host};
}

std::string missingComponents(const std::tuple<bool, bool, bool>& sdk, bool need_vsr, bool need_truehdr) {
    const auto [vsr, truehdr, host] = sdk;
    std::string missing;
    auto append = [&missing](const char* name) {
        if (!missing.empty()) missing += ", ";
        missing += name;
    };
    if ((need_vsr || need_truehdr) && !host) {
        append("nvsdk_ngx_s.lib (RTX Video SDK bridge not compiled on this platform)");
    }
    if (need_vsr && !vsr) append("nvngx_vsr.dll");
    if (need_truehdr && !truehdr) append("nvngx_truehdr.dll");
    return missing;
}

// Returns true when the configuration is usable; otherwise false with the concrete reason
// in `reason` (when provided), so the create path can report it instead of a generic text.
bool validConfig(const RtxNgxBridgeConfig* config, std::string* reason = nullptr) {
    auto reject = [reason](std::string text) {
        if (reason) *reason = std::move(text);
        return false;
    };
    if (!config) return reject("the configuration pointer is null");
    if (config->input_width <= 0 || config->input_height <= 0 ||
        config->output_width <= 0 || config->output_height <= 0) {
        return reject("the input/output geometry must be positive (input " +
                      std::to_string(config->input_width) + "x" + std::to_string(config->input_height) +
                      ", output " + std::to_string(config->output_width) + "x" +
                      std::to_string(config->output_height) + ")");
    }
    if (config->vsr_quality < 0 || config->vsr_quality > 4) {
        return reject("vsr_quality " + std::to_string(config->vsr_quality) +
                      " is outside the supported range 0..4");
    }
    if (config->output_width < config->input_width || config->output_height < config->input_height) {
        return reject("the output geometry " + std::to_string(config->output_width) + "x" +
                      std::to_string(config->output_height) + " is smaller than the input " +
                      std::to_string(config->input_width) + "x" + std::to_string(config->input_height));
    }
    if (config->enable_truehdr != 0 && config->enable_truehdr != 1) {
        return reject("enable_truehdr must be 0 or 1, got " + std::to_string(config->enable_truehdr));
    }
    return true;
}

bool ensurePlaybackRing(RtxNgxBridge* impl) {
    rtx_ngx::D3D12Interop& interop = *impl->interop;
    std::string error;
    // Held across ring creation: the ring is published once and never rebuilt, so a
    // concurrent borrow either sees the old complete ring or the new complete ring.
    std::lock_guard<std::mutex> lock(impl->metadata_mutex);
    if (!interop.create_shared_buffer_ring(RTX_PREVIEW_BUSY_FLAG_SLOTS, static_cast<uint32_t>(impl->config.output_width),
                                           static_cast<uint32_t>(impl->config.output_height), 4u, &error)) {
        impl->error = "rtx_ngx_bridge_create(playback): " + error;
        return false;
    }
    for (uint32_t i = 0; i < RTX_PREVIEW_BUSY_FLAG_SLOTS && i < interop.previewRingSize(); ++i) {
        impl->preview_ring[i] = interop.previewRingDevicePtr(i);
    }
    impl->preview_pitch = interop.previewRingRowBytes();
    impl->preview_ready = true;
    return true;
}

void copyText(char* destination, size_t capacity, const std::string& text) {
    if (!destination || capacity == 0) return;
    strncpy_s(destination, capacity, text.c_str(), _TRUNCATE);
}

#if defined(RTX_HAVE_NGX_SDK)
bool ensureRemasterResources(RtxNgxBridge* impl) {
    if (impl->p010_ring[0] != 0 && impl->p010_ring[1] != 0 && impl->p010_ring[2] != 0 &&
        impl->remaster_events_ready) {
        return true;
    }
    rtx_ngx::D3D12Interop& interop = *impl->interop;
    std::string error;
    if (impl->p010_ring[0] == 0 || impl->p010_ring[1] == 0 || impl->p010_ring[2] == 0) {
        const size_t width_bytes = static_cast<size_t>(impl->config.output_width) * 2u;
        const size_t rows = static_cast<size_t>(impl->config.output_height) * 3u / 2u + 1u;
        for (uint64_t& buffer : impl->p010_ring) {
            if (buffer != 0) continue;
            uint64_t pointer = 0;
            size_t pitch = 0;
            if (!interop.alloc_pitched(&pointer, &pitch, width_bytes, rows, &error)) {
                for (uint64_t& allocated : impl->p010_ring) {
                    if (allocated != 0) {
                        std::string ignored;
                        // Cleanup after a failed allocation: the error below is the one that matters; a failed
                        // free only leaks memory that the bridge teardown reclaims.
                        (void)interop.free_device(allocated, &ignored);
                        allocated = 0;
                    }
                }
                setBridgeError(*impl, "rtx_ngx_bridge_remaster: " + error);
                return false;
            }
            buffer = pointer;
            impl->p010_pitch = pitch;
            std::string clear_err;
            interop.clear_p010_black(buffer, pitch, impl->config.output_width, impl->config.output_height, &clear_err);
        }
        impl->p010_bytes = impl->p010_pitch * static_cast<size_t>(impl->config.output_height) * 3u / 2u;
    }
    if (impl->stats_devptr == 0) {
        uint64_t pointer = 0;
        size_t pitch = 0;
        if (!interop.alloc_pitched(&pointer, &pitch, 4u * sizeof(uint32_t), 1, &error)) {
            setBridgeError(*impl, "rtx_ngx_bridge_remaster: " + error);
            return false;
        }
        impl->stats_devptr = pointer;
    }
    if (!impl->remaster_events_ready) {
        for (void*& event : impl->remaster_event) {
            if (event != nullptr) continue;
            if (!interop.event_create(&event, &error)) {
                for (void*& created : impl->remaster_event) {
                    if (created != nullptr) { interop.event_destroy(created); created = nullptr; }
                }
                setBridgeError(*impl, "rtx_ngx_bridge_remaster: " + error);
                return false;
            }
        }
        impl->remaster_events_ready = true;
    }
    return true;
}
#endif

// Caller holds remaster_mutex.  The metadata guard is the inner lock (doc 09 §5.1):
// it keeps borrow_preview from observing a half-published ring.
bool ensurePreviewResources(RtxNgxBridge* impl) {
    std::lock_guard<std::mutex> lock(impl->metadata_mutex);
    if (impl->preview_ready) return true;
    rtx_ngx::D3D12Interop& interop = *impl->interop;
    std::string error;
    constexpr uint32_t kPreviewSlots = RTX_PREVIEW_BUSY_FLAG_SLOTS;
    if (!interop.create_shared_buffer_ring(kPreviewSlots, RTX_PREVIEW_ENVELOPE, RTX_PREVIEW_ENVELOPE, 4u, &error)) {
        impl->error = "rtx_ngx_bridge_remaster: " + error;
        return false;
    }
    for (uint32_t i = 0; i < kPreviewSlots && i < interop.previewRingSize(); ++i) {
        impl->preview_ring[i] = interop.previewRingDevicePtr(i);
    }
    impl->preview_pitch = interop.previewRingRowBytes();
    impl->preview_ready = true;
    return true;
}

bool validRemasterInput(const RtxNgxRemasterInput* input) {
    return input != nullptr && input->y_plane != 0 && input->uv_plane != 0 &&
           input->y_pitch != 0 && input->uv_pitch != 0 &&
           input->width != 0 && input->height != 0 &&
           (input->format == RTX_PIXEL_NV12 || input->format == RTX_PIXEL_P010) &&
           (input->full_range == 0 || input->full_range == 1) &&
           (input->matrix >= 0 && input->matrix <= 2);
}

bool ensureInterpBuffer(RtxNgxBridge* impl, size_t needed) {
    if (impl->interp_buffer != 0 && impl->interp_bytes >= needed) return true;
    if (impl->interp_buffer != 0) {
        std::string ignored;
        // Reallocation path: the old buffer is being replaced; a failed free only leaks memory that the bridge
        // teardown reclaims, while the new allocation error below is the one that matters.
        (void)impl->interop->free_device(impl->interp_buffer, &ignored);
        impl->interp_buffer = 0;
        impl->interp_bytes = 0;
    }
    uint64_t pointer = 0;
    size_t p = 0;
    std::string error;
    if (!impl->interop->alloc_pitched(&pointer, &p, needed, 1, &error)) return false;
    impl->interp_buffer = pointer;
    impl->interp_bytes = needed;
    // Neutral content before first use: a frame presented from an unwritten region must show
    // gray, never the green of zeroed chroma (YUV 0,0,0) - and 0x80 bytes are neutral in both
    // 8-bit NV12 (128/128) and P010 (0x8080 >> 6 = 514).
    if (impl->cuda.hasMemsetD32Async() && impl->interop->pack_stream() != nullptr) {
        if (impl->cuda.memsetD32Async(pointer, 0x80808080u, needed / 4u, impl->interop->pack_stream()) != 0) {
            setBridgeError(*impl, "rtx_ngx_bridge_interp_buffer: cannot initialise the interpolation buffer");
            return false;
        }
    }
    return true;
}

bool ensureInterpSlot(RtxNgxBridge* impl, uint32_t slot, size_t needed) {
    if (impl->interp_slot[slot] != 0 && impl->interp_slot_bytes[slot] >= needed) return true;
    if (impl->interp_slot[slot] != 0) {
        std::string ignored;
        // Reallocation path: see ensureInterpBuffer; the failed free is not the error that matters.
        (void)impl->interop->free_device(impl->interp_slot[slot], &ignored);
        impl->interp_slot[slot] = 0;
        impl->interp_slot_bytes[slot] = 0;
    }
    uint64_t pointer = 0;
    size_t p = 0;
    std::string error;
    if (!impl->interop->alloc_pitched(&pointer, &p, needed, 1, &error)) return false;
    impl->interp_slot[slot] = pointer;
    impl->interp_slot_bytes[slot] = needed;
    // Neutral content before first use (see ensureInterpBuffer): gray, never the green of zeroed chroma.
    if (impl->cuda.hasMemsetD32Async() && impl->interop->pack_stream() != nullptr) {
        if (impl->cuda.memsetD32Async(pointer, 0x80808080u, needed / 4u, impl->interop->pack_stream()) != 0) {
            setBridgeError(*impl, "rtx_ngx_bridge_interp_slot: cannot initialise the interpolation slot");
            return false;
        }
    }
    return true;
}

}  // namespace

extern "C" {

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_bridge_query_caps(RtxNgxBridgeCaps* caps) {
    if (!caps) return RTX_ERR_INVALID_ARGUMENT;
    std::memset(caps, 0, sizeof(*caps));
    const auto sdk = probeSdk();
    const auto [vsr, truehdr, host] = sdk;
    caps->vsr_available = (host && vsr) ? 1 : 0;
    caps->truehdr_available = (host && truehdr) ? 1 : 0;
    caps->d3d12_device_created = 0;
    caps->cuda_interop_available = rtx_ngx::interopPrerequisitesAvailable() ? 1 : 0;
    const std::string missing = missingComponents(sdk, true, true);
    if (missing.empty()) {
        copyText(caps->diagnostics, sizeof(caps->diagnostics),
                 "RTX Video SDK ready; D3D12/CUDA interop available");
    } else {
        std::string text = (caps->cuda_interop_available != 0) ? kInteropOnlyDiagnostic : kSdkMissingDiagnostic;
        text += " Missing: " + missing + ".";
        copyText(caps->diagnostics, sizeof(caps->diagnostics), text);
    }
    return RTX_OK;
}

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_bridge_create(const RtxNgxBridgeConfig* config,
                                                           RtxNgxBridge** bridge) {
    if (!bridge) {
        setBridgeCreateError("rtx_ngx_bridge_create: the bridge output pointer is null");
        return RTX_ERR_INVALID_ARGUMENT;
    }
    *bridge = nullptr;
    std::string config_error;
    if (!validConfig(config, &config_error)) {
        setBridgeCreateError("rtx_ngx_bridge_create: " + config_error);
        return RTX_ERR_INVALID_ARGUMENT;
    }

    auto impl = std::make_unique<RtxNgxBridge>();
    impl->config = *config;
    impl->cuda.load();
    impl->sdk = probeSdk();
    impl->interop = std::make_unique<rtx_ngx::D3D12Interop>();
    std::string error;
    if (!impl->interop->create(*config, &error)) {
        if (impl->interop->valid()) {
            std::string lost_error;
            if (impl->interop->pollDeviceLost(&lost_error) && !lost_error.empty()) error = lost_error;
        }
        const std::string text =
            error.empty() ? "D3D12/CUDA interop initialisation failed" : error;
        setBridgeError(*impl, text);
        setBridgeCreateError("rtx_ngx_bridge_create: " + text);
        return impl->interop->deviceLost() ? RTX_ERR_DEVICE_LOST : RTX_ERR_ARCH_UNSUPPORTED;
    }
    // Headless playback bridges skip the NGX evaluator unless the player asks for VSR or TrueHDR.
    const bool headless = config->reserved[0] == 1u;
    const bool need_vsr = config->output_width > config->input_width ||
                          config->output_height > config->input_height;
    const bool need_truehdr = config->enable_truehdr != 0;
    const bool require_vsr = need_vsr && (!headless || config->vsr_quality > 0);
    const bool needs_ngx = !headless || require_vsr || need_truehdr;
    impl->headless_playback = headless;
    if (!needs_ngx) {
        if (!ensurePlaybackRing(impl.get())) {
            publishBridgeCreateError(*impl);
            return RTX_ERR_OUT_OF_MEMORY;
        }
        clearBridgeError(*impl);
        *bridge = impl.release();
        return RTX_OK;
    }
    if (const std::string missing = missingComponents(impl->sdk, require_vsr, need_truehdr); !missing.empty()) {
        const std::string text =
            "rtx_ngx_bridge: the RTX Video SDK is incomplete for this configuration; missing: " +
            missing + ".";
        setBridgeError(*impl, text);
        setBridgeCreateError(text);
        return RTX_ERR_NGX;
    }
#if defined(RTX_HAVE_NGX_SDK)
    impl->ngx = std::make_unique<rtx_ngx::NgxD3D12Bridge>();
    std::string ngx_error;
    if (!impl->ngx->create(*impl->interop, *config, &ngx_error)) {
        const std::string create_error = "rtx_ngx_bridge: NGX evaluator creation failed: " + ngx_error;
        setBridgeError(*impl, create_error);
        {
            std::lock_guard<std::mutex> lock(g_bridge_error_mutex);
            g_last_bridge_create_error = create_error;
        }
        return impl->interop->pollDeviceLost(nullptr) ? RTX_ERR_DEVICE_LOST : RTX_ERR_NGX;
    }
#endif
    if (headless && !ensurePlaybackRing(impl.get())) {
        publishBridgeCreateError(*impl);
        return RTX_ERR_OUT_OF_MEMORY;
    }
    clearBridgeError(*impl);
    *bridge = impl.release();
    return RTX_OK;
}

RTX_SHIM_API void RTX_SHIM_CALL rtx_ngx_bridge_destroy(RtxNgxBridge* bridge) {
    if (!bridge) return;
    // The destructor releases TensorRT, NGX and CUDA objects; several of those steps do
    // not bind the context themselves (doc 09 §2.5).  Make the bridge's CUDA context
    // current on the retiring thread before any of them runs.  A bind failure is not
    // fatal: teardown continues and the process reclaims whatever leaks.
    if (bridge->interop && bridge->interop->valid()) {
        std::string ignored;
        (void)bridge->interop->bind_context(&ignored);
    }
    delete bridge;
}

RTX_SHIM_API const char* RTX_SHIM_CALL rtx_ngx_bridge_last_error(RtxNgxBridge* bridge) {
    if (!bridge) {
        std::lock_guard<std::mutex> lock(g_bridge_error_mutex);
        g_bridge_error_text =
            g_last_bridge_create_error.empty() ? kSdkMissingDiagnostic : g_last_bridge_create_error;
        return g_bridge_error_text.c_str();
    }
    // Copy under the guard: the returned pointer is a thread-local buffer valid until the
    // next last_error call on this thread (the bridge error may change meanwhile).
    std::lock_guard<std::mutex> lock(bridge->metadata_mutex);
    g_bridge_error_text = bridge->error;
    return g_bridge_error_text.c_str();
}

RTX_SHIM_API uint32_t RTX_SHIM_CALL rtx_ngx_bridge_abi_version(void) { return RTX_NGX_BRIDGE_ABI_VERSION; }

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_bridge_get_remaster_stats(
    RtxNgxBridge* bridge, RtxNgxRemasterStats* stats) {
    if (!bridge || !stats) return RTX_ERR_INVALID_ARGUMENT;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    *stats = bridge->remaster_stats;
    return RTX_OK;
}

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_bridge_remaster(
    RtxNgxBridge* bridge, const RtxNgxRemasterInput* input, RtxNgxRemasterOutput* output,
    RtxNgxRemasterStats* stats) {
    // stats is an optional out-parameter (null is accepted, written back at the end); no value is ignored.
    (void)stats;
    if (!bridge || !validRemasterInput(input) || !output) return RTX_ERR_INVALID_ARGUMENT;
    if (input->width != static_cast<uint32_t>(bridge->config.input_width) ||
        input->height != static_cast<uint32_t>(bridge->config.input_height)) {
        setBridgeError(*bridge,
                       "rtx_ngx_bridge_remaster: input geometry does not match the bridge configuration");
        return RTX_ERR_INVALID_ARGUMENT;
    }
    // FD-3: the input pitch must cover the configured input width that the
    // preprocess kernel consumes.
    if (!rtxPitchCoversWidth(input->format, bridge->config.input_width, input->y_pitch) ||
        !rtxPitchCoversWidth(input->format, bridge->config.input_width, input->uv_pitch)) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    if (!bridge->interop || !bridge->interop->valid()) return RTX_ERR_INVALID_ARGUMENT;
    if (!bridge->ngx) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: the NGX evaluator is not initialised");
        return RTX_ERR_NGX;
    }
    rtx_ngx::D3D12Interop& interop = *bridge->interop;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);

    std::string error;
    if (!interop.bind_context(&error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return interop.pollDeviceLost(nullptr) ? RTX_ERR_DEVICE_LOST : RTX_ERR_INTERNAL;
    }
    if (!ensureRemasterResources(bridge)) return RTX_ERR_OUT_OF_MEMORY;
    if (input->preview_rgba10_ptr != 0 && !ensurePreviewResources(bridge)) return RTX_ERR_OUT_OF_MEMORY;
    void* const stream = interop.pack_stream();
    if (!stream) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: the pack stream is unavailable");
        return RTX_ERR_INTERNAL;
    }
    const uint64_t v = interop.advance_timeline();

    if (bridge->stats_devptr != 0 && !interop.memset_d32_async(bridge->stats_devptr, 0, 4, stream, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return RTX_ERR_INTERNAL;
    }
    if (!interop.event_record(bridge->remaster_event[0], stream, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return RTX_ERR_INTERNAL;
    }
    RtxResult launched = rtx_ngx::launchPreprocess(
        bridge->cuda,
        std::make_tuple(input->y_plane, input->uv_plane, interop.input_surface(),
                        bridge->config.input_width, bridge->config.input_height,
                        static_cast<int32_t>(input->y_pitch), static_cast<int32_t>(input->uv_pitch),
                        input->format, input->full_range, input->matrix),
        stream);
    if (launched != RTX_OK) {
        setBridgeError(*bridge, std::string("rtx_ngx_bridge_remaster: ") + rtx_ngx::packLastError());
        return launched;
    }
    if (!interop.event_record(bridge->remaster_event[1], stream, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return RTX_ERR_INTERNAL;
    }
    const bool semaphore = interop.semaphore_ready();
    if (semaphore) {
        if (!interop.fence_signal_cuda(stream, v, &error)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
            return RTX_ERR_INTERNAL;
        }
    } else {
        if (!interop.stream_synchronize(stream, &error) || !interop.queue_signal_fence(v, &error)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
            return RTX_ERR_INTERNAL;
        }
    }
    const auto ngx_started = std::chrono::steady_clock::now();
    if (!bridge->ngx->process(v, &error, input->reset_temporal != 0)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return interop.pollDeviceLost(nullptr) ? RTX_ERR_DEVICE_LOST : RTX_ERR_NGX;
    }
    if (semaphore) {
        if (!interop.fence_wait_cuda(stream, v + 1, &error)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
            return RTX_ERR_INTERNAL;
        }
    } else if (!interop.wait_for_fence_value(v + 1, std::chrono::milliseconds(10000), &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return RTX_ERR_INTERNAL;
    }
    if (!interop.event_record(bridge->remaster_event[2], stream, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return RTX_ERR_INTERNAL;
    }
    const uint64_t p010_buffer = bridge->p010_ring[bridge->remaster_frames_issued % 3u];
    const uint32_t pitch_samples = static_cast<uint32_t>(bridge->p010_pitch / 2u);
    const int32_t input_is_pq = (bridge->config.enable_truehdr != 0) ? 0 : 1;
    const int32_t input_is_scrgb = (bridge->config.enable_truehdr != 0) ? 1 : 0;
    const float linear_scale_nits = (bridge->config.enable_truehdr != 0) ? 80.0f : 1.0f;
    const uint64_t preview_ptr = input->preview_rgba10_ptr;
    const int32_t preview_w = preview_ptr ? static_cast<int32_t>(bridge->interop->previewRingWidth()) : 0;
    const int32_t preview_h = preview_ptr ? static_cast<int32_t>(bridge->interop->previewRingHeight()) : 0;
    int32_t preview_pitch_px = 0;
    if (preview_ptr) {
        std::lock_guard<std::mutex> metadata(bridge->metadata_mutex);
        preview_pitch_px = static_cast<int32_t>(bridge->preview_pitch / 4u);
    }
    const float split_x = preview_ptr ? input->split_x_norm : -1.0f;
    const uint64_t src_surface =
        (preview_ptr && bridge->config.input_width == bridge->config.output_width &&
         bridge->config.input_height == bridge->config.output_height)
            ? interop.input_surface()
            : 0;

    launched = rtx_ngx::launchPackV2(
        bridge->cuda,
        std::make_tuple(interop.output_surface(), p010_buffer,
                        p010_buffer + bridge->p010_pitch * static_cast<size_t>(bridge->config.output_height),
                        pitch_samples, pitch_samples,
                        bridge->config.output_width, bridge->config.output_height,
                        input_is_pq, input_is_scrgb, linear_scale_nits,
                        reinterpret_cast<uint64_t>(bridge->lut_tex), bridge->lut_dim,
                        bridge->stats_devptr, preview_ptr, preview_w, preview_h,
                        preview_pitch_px, split_x, src_surface),
        stream);
    if (launched != RTX_OK) {
        setBridgeError(*bridge, std::string("rtx_ngx_bridge_remaster: ") + rtx_ngx::packLastError());
        return launched;
    }
    if (!interop.event_record(bridge->remaster_event[3], stream, &error) ||
        !interop.stream_synchronize(stream, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return RTX_ERR_INTERNAL;
    }
    double preprocess_ms = 0.0, ngx_ms = 0.0, pack_ms = 0.0, frame_ms = 0.0;
    if (!interop.event_elapsed(&preprocess_ms, bridge->remaster_event[0], bridge->remaster_event[1], &error) ||
        !interop.event_elapsed(&pack_ms, bridge->remaster_event[2], bridge->remaster_event[3], &error) ||
        !interop.event_elapsed(&frame_ms, bridge->remaster_event[0], bridge->remaster_event[3], &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
        return RTX_ERR_INTERNAL;
    }
    if (semaphore) {
        if (!interop.event_elapsed(&ngx_ms, bridge->remaster_event[1], bridge->remaster_event[2], &error)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_remaster: " + error);
            return RTX_ERR_INTERNAL;
        }
    } else {
        ngx_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ngx_started).count();
    }
    std::memset(output, 0, sizeof(*output));
    output->y_plane = p010_buffer;
    output->uv_plane = p010_buffer + bridge->p010_pitch * static_cast<size_t>(bridge->config.output_height);
    output->y_pitch = static_cast<uint32_t>(bridge->p010_pitch);
    output->uv_pitch = static_cast<uint32_t>(bridge->p010_pitch);
    output->width = bridge->config.output_width;
    output->height = bridge->config.output_height;
    output->format = RTX_PIXEL_P010;
    output->ring_slot_index = static_cast<uint32_t>(bridge->remaster_frames_issued % 3u);

    uint32_t stats_host[4] = {0, 0, 0, 0};
    if (bridge->stats_devptr != 0 &&
        interop.memcpy_dtoh(stats_host, bridge->stats_devptr, sizeof(stats_host), &error)) {
        const float frame_max = std::bit_cast<float>(stats_host[0]);
        const float frame_sum = std::bit_cast<float>(stats_host[1]);
        const uint32_t samples = static_cast<uint32_t>(bridge->config.output_width) *
                                 static_cast<uint32_t>(bridge->config.output_height);
        const float frame_avg = samples > 0 ? frame_sum / static_cast<float>(samples) : 0.0f;
        output->frame_max_nits = static_cast<uint32_t>(fmaxf(0.0f, frame_max) + 0.5f);
        output->frame_avg_nits = static_cast<uint32_t>(fmaxf(0.0f, frame_avg) + 0.5f);
        if (bridge->ngx && samples > 0) {
            RtxNgxFrameStats adaptive{};
            adaptive.y_norm = std::clamp<double>(
                static_cast<double>(frame_avg) / static_cast<double>(std::max<uint32_t>(1u, bridge->config.max_luminance)),
                0.0, 1.0);
            adaptive.p_high = std::clamp<double>(static_cast<double>(stats_host[2]) / static_cast<double>(samples), 0.0, 1.0);
            bridge->ngx->set_frame_stats(adaptive);
        }
        {
            std::lock_guard<std::mutex> metadata(bridge->metadata_mutex);
            bridge->last_preview_ptr = input->preview_rgba10_ptr;
        }
    } else if (bridge->stats_devptr != 0) {
        setBridgeError(*bridge, "rtx_ngx_bridge_remaster: statistic readback failed: " + error);
        return RTX_ERR_INTERNAL;
    }
    bridge->remaster_stats.preprocess_ms += preprocess_ms;
    bridge->remaster_stats.ngx_ms += ngx_ms;
    bridge->remaster_stats.pack_kernel_ms += pack_ms;
    bridge->remaster_stats.frame_ms += frame_ms;
    bridge->remaster_stats.frames += 1;
    bridge->remaster_stats.pack_launches += 1;
    bridge->remaster_frames_issued += 1;
    if (stats) *stats = bridge->remaster_stats;
    clearBridgeError(*bridge);
    return RTX_OK;
}

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_bridge_set_lut3d(
    RtxNgxBridge* bridge, const uint16_t* lut_half4_data, int32_t grid_size) {
    if (!bridge || !bridge->interop || !bridge->interop->valid()) return RTX_ERR_INVALID_ARGUMENT;
    if (!lut_half4_data || grid_size <= 1) {
        std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
        bridge->interop->destroy_lut_texture(&bridge->lut_tex, &bridge->lut_array);
        bridge->lut_dim = 0;
        return RTX_OK;
    }
    if (grid_size < 2 || grid_size > 256) return RTX_ERR_INVALID_ARGUMENT;
    if (static_cast<size_t>(grid_size) * grid_size * grid_size * 4u > (1ull << 30)) return RTX_ERR_INVALID_ARGUMENT;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    void* texture_object = nullptr;
    void* array = nullptr;
    std::string error;
    if (!bridge->interop->create_lut_texture(lut_half4_data, grid_size, &texture_object, &array, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_set_lut3d: " + error);
        return RTX_ERR_NGX;
    }
    void* old_tex = bridge->lut_tex;
    void* old_array = bridge->lut_array;
    bridge->lut_tex = texture_object;
    bridge->lut_array = array;
    bridge->lut_dim = grid_size;
    if (old_tex || old_array) bridge->interop->destroy_lut_texture(&old_tex, &old_array);
    return RTX_OK;
}

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_bridge_preview_buffer(
    RtxNgxBridge* bridge, uint32_t slot, uint64_t* device_ptr, uint32_t* pitch) {
    if (!bridge || !device_ptr || !pitch || slot > 2) return RTX_ERR_INVALID_ARGUMENT;
    *device_ptr = 0; *pitch = 0;
    if (!bridge->interop || !bridge->interop->valid()) return RTX_ERR_INVALID_ARGUMENT;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    if (!ensurePreviewResources(bridge)) return RTX_ERR_OUT_OF_MEMORY;
    {
        std::lock_guard<std::mutex> metadata(bridge->metadata_mutex);
        *device_ptr = bridge->preview_ring[slot];
        *pitch = bridge->preview_pitch;
    }
    return RTX_OK;
}

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_bridge_download_preview(
    RtxNgxBridge* bridge, void* destination, size_t destination_bytes) {
    if (!bridge || !destination || !bridge->interop || !bridge->interop->valid()) return RTX_ERR_INVALID_ARGUMENT;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    uint64_t preview_ptr = 0;
    uint32_t preview_pitch = 0;
    {
        std::lock_guard<std::mutex> metadata(bridge->metadata_mutex);
        preview_ptr = bridge->last_preview_ptr;
        preview_pitch = bridge->preview_pitch;
    }
    if (preview_ptr == 0 || preview_pitch == 0) {
        setBridgeError(*bridge, "rtx_ngx_bridge_download_preview: no preview frame was produced yet");
        return RTX_ERR_UNSUPPORTED;
    }
    const uint32_t ring_h = bridge->interop->previewRingHeight() > 0u
        ? bridge->interop->previewRingHeight()
        : RTX_PREVIEW_ENVELOPE;
    const size_t needed = static_cast<size_t>(preview_pitch) * static_cast<size_t>(ring_h);
    if (destination_bytes < needed) {
        setBridgeError(*bridge, "rtx_ngx_bridge_download_preview: destination is too small");
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::string error;
    if (!bridge->interop->memcpy_dtoh(destination, preview_ptr, needed, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_download_preview: " + error);
        return RTX_ERR_INTERNAL;
    }
    clearBridgeError(*bridge);
    return RTX_OK;
}

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_bridge_upload_frame(
    RtxNgxBridge* bridge, const void* y_plane, const void* uv_plane, uint32_t y_pitch,
    uint32_t uv_pitch, int32_t width, int32_t height, uint64_t* y_device, uint64_t* uv_device) {
    if (!bridge || !y_plane || !uv_plane || !y_device || !uv_device ||
        y_pitch == 0 || uv_pitch == 0 || width <= 0 || height <= 0) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    *y_device = 0; *uv_device = 0;
    if (!bridge->interop || !bridge->interop->valid()) return RTX_ERR_INVALID_ARGUMENT;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    rtx_ngx::D3D12Interop& interop = *bridge->interop;
    const size_t y_bytes = static_cast<size_t>(y_pitch) * static_cast<size_t>(height);
    const size_t uv_bytes = static_cast<size_t>(uv_pitch) * static_cast<size_t>(height) / 2u;
    const size_t needed = y_bytes + uv_bytes;
    if (needed > bridge->upload_bytes) {
        if (bridge->upload_buffer != 0) {
            std::string ignored;
            // Reallocation path: a failed free only leaks memory reclaimed at bridge teardown.
            (void)interop.free_device(bridge->upload_buffer, &ignored);
            bridge->upload_buffer = 0;
            bridge->upload_bytes = 0;
        }
        uint64_t pointer = 0; size_t pitch = 0; std::string error;
        if (!interop.alloc_pitched(&pointer, &pitch, needed, 1, &error)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_upload_frame: " + error);
            return RTX_ERR_OUT_OF_MEMORY;
        }
        bridge->upload_buffer = pointer;
        bridge->upload_bytes = needed;
    }
    std::string error;
    if (!interop.memcpy_htod(bridge->upload_buffer, y_plane, y_bytes, &error) ||
        !interop.memcpy_htod(bridge->upload_buffer + y_bytes, uv_plane, uv_bytes, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_upload_frame: " + error);
        return RTX_ERR_INTERNAL;
    }
    *y_device = bridge->upload_buffer;
    *uv_device = bridge->upload_buffer + y_bytes;
    clearBridgeError(*bridge);
    return RTX_OK;
}

RTX_SHIM_API uint64_t RTX_SHIM_CALL rtx_ngx_bridge_get_interp_buffer(
    RtxNgxBridge* bridge, uint32_t width, uint32_t height) {
    if (!bridge || !bridge->interop || !bridge->interop->valid()) return 0;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    const uint32_t aligned_width = std::max<uint32_t>(width, (width + 511u) & ~511u);
    const size_t needed = static_cast<size_t>(aligned_width) * height * 3u / 2u;
    return ensureInterpBuffer(bridge, needed) ? bridge->interp_buffer : 0;
}

RTX_SHIM_API uint64_t RTX_SHIM_CALL rtx_ngx_bridge_get_interp_slot(
    RtxNgxBridge* bridge, uint32_t slot, uint32_t pitch, uint32_t height) {
    if (!bridge || !bridge->interop || !bridge->interop->valid() || slot >= 4u || pitch == 0 || height == 0) {
        return 0;
    }
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    const size_t needed = static_cast<size_t>(pitch) * height * 3u / 2u;
    return ensureInterpSlot(bridge, slot, needed) ? bridge->interp_slot[slot] : 0;
}

// Shared NVOFA NV12 interpolation body: shot-boundary block-SAD guard, optional
// warp blocking for the strobe/black guards, and temporal-hint control (P-4).
static int32_t interpolateNv12Bridge(RtxNgxBridge* bridge, uint64_t prev_nv12, uint64_t curr_nv12,
                                    uint32_t pitch, float alpha, uint64_t out_nv12,
                                    bool disable_temporal_hints, bool block_warp) {
    if (!bridge || prev_nv12 == 0 || curr_nv12 == 0 || pitch == 0 ||
        !bridge->interop || !bridge->interop->valid()) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    std::string ctx_err;
    if (!bridge->interop->bind_context(&ctx_err)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_nvof: " + ctx_err);
        return RTX_ERR_INTERNAL;
    }
    const uint32_t width = bridge->config.input_width ? static_cast<uint32_t>(bridge->config.input_width) : pitch;
    const uint32_t height = (bridge->rife_engine && bridge->rife_engine->height() > 0)
                                ? bridge->rife_engine->height()
                                : (bridge->config.input_height ? static_cast<uint32_t>(bridge->config.input_height) : 1080u);
    if (out_nv12 == 0) {
        if (!ensureInterpBuffer(bridge, static_cast<size_t>(pitch) * height * 3u / 2u)) return RTX_ERR_OUT_OF_MEMORY;
        out_nv12 = bridge->interp_buffer;
    }
    if (!bridge->nvof_handle || bridge->nvof_width != width || bridge->nvof_height != height) {
        nvofRelease(*bridge);
        std::string of_err;
        if (!nvofInit(*bridge, width, height, &of_err)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_nv12_ex: " + of_err);
            return RTX_ERR_NGX;
        }
    }
    bridge->last_block_sad_valid = false;
    // Phase 13 (Wave A-1): GPU 8x8 block-SAD detector.  The bridge publishes only the raw
    // motion grid; ShotGroupSegmenter (Core) owns the scene-cut decision (SPEC §3.2).
    if (width >= 16u && height >= 16u && bridge->cuda.loaded()) {
        if (bridge->nvof_d_block_sad == 0) {
            if (bridge->cuda.memAlloc(&bridge->nvof_d_block_sad, 64u * sizeof(uint32_t)) != 0) {
                setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_nv12_ex: cannot allocate the block-SAD buffer");
                return RTX_ERR_OUT_OF_MEMORY;
            }
        }
        if (bridge->nvof_d_block_sad != 0) {
            void* stream = bridge->interop->pack_stream();
            if (bridge->cuda.memsetD32Async(bridge->nvof_d_block_sad, 0, 64u, stream) != 0 ||
                rtx_ngx::launchEvalBlockSad8x8(bridge->cuda, prev_nv12, curr_nv12, pitch, width, height,
                                              bridge->nvof_d_block_sad, stream) != RTX_OK) {
                setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_nv12_ex: block-SAD detection failed");
                return RTX_ERR_INTERNAL;
            }
            std::string sync_err;
            if (!bridge->interop->stream_synchronize(stream, &sync_err)) {
                setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_nv12_ex: " + sync_err);
                return RTX_ERR_INTERNAL;
            }
            std::array<uint32_t, 64> block_sad{};
            if (bridge->cuda.memcpyDtoH(block_sad.data(), bridge->nvof_d_block_sad, sizeof(block_sad)) == 0) {
                std::memcpy(bridge->last_block_sad, block_sad.data(), sizeof(block_sad));
                bridge->last_block_sad_valid = true;
            }
            if (block_warp) {
                const uint64_t clean_src = (alpha < 0.5f) ? prev_nv12 : curr_nv12;
                const size_t nv12_bytes = static_cast<size_t>(pitch) * height * 3u / 2u;
                if (bridge->cuda.memcpyDtoDAsync(out_nv12, clean_src, nv12_bytes, stream) != 0 ||
                    !bridge->interop->stream_synchronize(stream, &sync_err)) {
                    setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_nv12_ex: endpoint copy failed");
                    return RTX_ERR_INTERNAL;
                }
                return RTX_OK;
            }
        }
    }
    uint64_t fwd_flow = 0, bwd_flow = 0, cost_buffer = 0;
    std::string exec_err;
    if (!nvofExecute(*bridge, prev_nv12, curr_nv12, pitch, bridge->interop->pack_stream(),
                     &fwd_flow, &bwd_flow, &cost_buffer, &exec_err, disable_temporal_hints)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_nv12_ex: " + exec_err);
        return RTX_ERR_NGX;
    }
    const RtxResult res = rtx_ngx::launchNvofWarpNv12(bridge->cuda, prev_nv12, curr_nv12, fwd_flow, bwd_flow, cost_buffer, pitch, width, height,
                                      bridge->nvof_grid_width, bridge->nvof_grid_height,
                                      alpha, out_nv12, bridge->interop->pack_stream(),
                                      bridge->nvof_flow_stride_bytes, bridge->nvof_cost_stride_bytes,
                                      bridge->nvof_bwd_flow_stride_bytes);
    if (res == RTX_OK) {
        std::string sync_err;
        if (!bridge->interop->stream_synchronize(bridge->interop->pack_stream(), &sync_err)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_nv12_ex: " + sync_err);
            return RTX_ERR_INTERNAL;
        }
    }
    return res;
}

RTX_SHIM_API int32_t RTX_SHIM_CALL rtx_ngx_bridge_interpolate_nv12_ex(
    RtxNgxBridge* bridge, uint64_t prev_nv12, uint64_t curr_nv12,
    uint32_t pitch, float alpha, uint64_t out_nv12,
    int32_t temporal_hints, int32_t block_warp) {
    return interpolateNv12Bridge(bridge, prev_nv12, curr_nv12, pitch, alpha, out_nv12,
                                 /*disable_temporal_hints=*/temporal_hints != 0,
                                 /*block_warp=*/block_warp != 0);
}

RTX_SHIM_API int32_t RTX_SHIM_CALL rtx_ngx_bridge_last_block_sad(
    RtxNgxBridge* bridge, uint32_t* out_block_sad) {
    if (!bridge || !out_block_sad) return RTX_ERR_INVALID_ARGUMENT;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    if (!bridge->last_block_sad_valid) return RTX_ERR_NOT_FOUND;
    std::memcpy(out_block_sad, bridge->last_block_sad, sizeof(bridge->last_block_sad));
    return RTX_OK;
}

// Shared 10-bit interpolation body.  NVOFA estimates the flow on the top 8 bits, which it accepts
// as NV12; the warp blends the 10-bit samples.  width/height describe the P010 frames, which may
// live at the upscaled output resolution instead of the source resolution.  temporal_hints follows
// the P-4 shot-group contract.
static int32_t interpolateP010Bridge(RtxNgxBridge* bridge, uint64_t prev_y, uint64_t prev_uv,
                                     uint64_t curr_y, uint64_t curr_uv, uint32_t pitch,
                                     uint32_t width, uint32_t height, float alpha,
                                     uint64_t out_y, uint64_t out_uv,
                                     bool disable_temporal_hints) {
    if (!bridge || prev_y == 0 || prev_uv == 0 || curr_y == 0 || curr_uv == 0 || out_y == 0 ||
        out_uv == 0 || pitch == 0 || width == 0 || height == 0 || !bridge->interop ||
        !bridge->interop->valid()) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    std::string ctx_err;
    if (!bridge->interop->bind_context(&ctx_err)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_nvof_p010: " + ctx_err);
        return RTX_ERR_INTERNAL;
    }
    if (!bridge->nvof_handle || bridge->nvof_width != width || bridge->nvof_height != height) {
        nvofRelease(*bridge);
        std::string of_err;
        if (!nvofInit(*bridge, width, height, &of_err)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_nvof_p010: " + of_err);
            return RTX_ERR_NGX;
        }
    }
    bridge->last_block_sad_valid = false;
    void* stream = bridge->interop->pack_stream();
    const uint32_t dst_pitch = bridge->nvof_input_pitch;
    const uint64_t in_y = bridge->nvof_input_devptr;
    const uint64_t ref_y = bridge->nvof_ref_devptr;
    const uint64_t in_uv = in_y + static_cast<uint64_t>(dst_pitch) * bridge->nvof_input_rows;
    const uint64_t ref_uv = ref_y + static_cast<uint64_t>(dst_pitch) * bridge->nvof_input_rows;
    RtxResult res = rtx_ngx::launchP010ToNv12(bridge->cuda, prev_y, prev_uv, in_y, in_uv, pitch, dst_pitch, width, height,
                                              stream);
    if (res == RTX_OK) {
        res = rtx_ngx::launchP010ToNv12(bridge->cuda, curr_y, curr_uv, ref_y, ref_uv, pitch, dst_pitch, width, height, stream);
    }
    if (res != RTX_OK) {
        setBridgeError(*bridge, std::string("rtx_ngx_bridge_nvof_p010: ") + rtx_ngx::interpLastError());
        return res;
    }
    // Phase 13 (Wave A-1): GPU 8x8 block-SAD detector on the staged 8-bit views.  The bridge
    // publishes only the raw motion grid; ShotGroupSegmenter (Core) owns the decision (SPEC §3.2).
    if (width >= 16u && height >= 16u && bridge->cuda.loaded()) {
        if (bridge->nvof_d_block_sad == 0) {
            if (bridge->cuda.memAlloc(&bridge->nvof_d_block_sad, 64u * sizeof(uint32_t)) != 0) {
                setBridgeError(*bridge, "rtx_ngx_bridge_nvof_p010: cannot allocate the block-SAD buffer");
                return RTX_ERR_OUT_OF_MEMORY;
            }
        }
        if (bridge->nvof_d_block_sad != 0) {
            if (bridge->cuda.memsetD32Async(bridge->nvof_d_block_sad, 0, 64u, stream) != 0 ||
                rtx_ngx::launchEvalBlockSad8x8(bridge->cuda, in_y, ref_y, dst_pitch, width, height,
                                              bridge->nvof_d_block_sad, stream) != RTX_OK) {
                setBridgeError(*bridge, "rtx_ngx_bridge_nvof_p010: block-SAD detection failed");
                return RTX_ERR_INTERNAL;
            }
            std::string sync_err;
            if (!bridge->interop->stream_synchronize(stream, &sync_err)) {
                setBridgeError(*bridge, "rtx_ngx_bridge_nvof_p010: " + sync_err);
                return RTX_ERR_INTERNAL;
            }
            std::array<uint32_t, 64> block_sad{};
            if (bridge->cuda.memcpyDtoH(block_sad.data(), bridge->nvof_d_block_sad, sizeof(block_sad)) == 0) {
                std::memcpy(bridge->last_block_sad, block_sad.data(), sizeof(block_sad));
                bridge->last_block_sad_valid = true;
            }
        }
    }
    uint64_t fwd_flow = 0, bwd_flow = 0, cost_buffer = 0;
    std::string exec_err;
    if (!nvofRun(*bridge, stream, &fwd_flow, &bwd_flow, &cost_buffer, &exec_err, disable_temporal_hints)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_nvof_p010: " + exec_err);
        return RTX_ERR_NGX;
    }
    // Both flows are estimated (predDirection BOTH): the forward flow warps prev toward the
    // output time, the backward flow warps curr.
    res = rtx_ngx::launchNvofWarpP010(bridge->cuda, prev_y, prev_uv, curr_y, curr_uv, fwd_flow, bwd_flow, pitch, width, height,
                                      bridge->nvof_grid_width, bridge->nvof_grid_height,
                                      bridge->nvof_flow_stride_bytes, bridge->nvof_bwd_flow_stride_bytes,
                                      bridge->nvof_cost_devptr, bridge->nvof_cost_stride_bytes,
                                      alpha, out_y, out_uv, stream);
    if (res != RTX_OK) {
        setBridgeError(*bridge, std::string("rtx_ngx_bridge_nvof_p010: ") + rtx_ngx::interpLastError());
        return res;
    }
    std::string sync_err;
    if (!bridge->interop->stream_synchronize(stream, &sync_err)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_nvof_p010: " + sync_err);
        return RTX_ERR_INTERNAL;
    }
    return RTX_OK;
}

RTX_SHIM_API int32_t RTX_SHIM_CALL rtx_ngx_bridge_interpolate_p010_ex(
    RtxNgxBridge* bridge, uint64_t prev_y, uint64_t prev_uv, uint64_t curr_y, uint64_t curr_uv,
    uint32_t pitch, uint32_t width, uint32_t height, float alpha, uint64_t out_y, uint64_t out_uv,
    int32_t temporal_hints, int32_t scene_max_sample_val) {
    // scene_max_sample_val stays in the ABI for callers that still calibrate Core-side shot detection.
    if (scene_max_sample_val <= 0) return RTX_ERR_INVALID_ARGUMENT;
    return interpolateP010Bridge(bridge, prev_y, prev_uv, curr_y, curr_uv, pitch, width, height,
                                 alpha, out_y, out_uv, temporal_hints != 0);
}

RTX_SHIM_API int32_t RTX_SHIM_CALL rtx_ngx_bridge_init_rife(
    RtxNgxBridge* bridge, const char* engine_path, uint32_t width, uint32_t height) {
    if (!bridge || !engine_path || width == 0 || height == 0 || !bridge->interop || !bridge->interop->valid()) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    std::string err;
    if (!bridge->interop->bind_context(&err)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_init_rife: " + err);
        return RTX_ERR_INTERNAL;
    }
    if (!bridge->rife_engine) bridge->rife_engine = std::make_unique<rtx_ngx::RifeEngine>();
    bridge->rife_engine->bindCuda(bridge->cuda);
    if (!bridge->rife_engine->loadEngine(engine_path, width, height, &err)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_init_rife: " + err);
        return RTX_ERR_DLL_MISSING;
    }
    clearBridgeError(*bridge);
    return RTX_OK;
}

RTX_SHIM_API int32_t RTX_SHIM_CALL rtx_ngx_bridge_init_rife_ex(
    RtxNgxBridge* bridge, const char* engine_path, const RtxRifeInitConfig* config, uint64_t* out_trt_peak_bytes) {
    if (!bridge || !engine_path || !config || config->width == 0 || config->height == 0 ||
        !bridge->interop || !bridge->interop->valid()) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    std::string err;
    if (!bridge->interop->bind_context(&err)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_init_rife_ex: " + err);
        return RTX_ERR_INTERNAL;
    }
    if (!bridge->rife_engine) bridge->rife_engine = std::make_unique<rtx_ngx::RifeEngine>();
    bridge->rife_engine->bindCuda(bridge->cuda);
    const float scale = (config->scale > 0.0f && config->scale <= 1.0f) ? config->scale : 1.0f;
    const uint32_t align_mod = (config->align_mod > 0u) ? config->align_mod : 128u;
    if (!bridge->rife_engine->loadEngineEx(engine_path, config->width, config->height, scale, align_mod,
                                           config->reflect_padding != 0, out_trt_peak_bytes, &err)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_init_rife_ex: " + err);
        return RTX_ERR_DLL_MISSING;
    }
    clearBridgeError(*bridge);
    return RTX_OK;
}

RTX_SHIM_API int32_t RTX_SHIM_CALL rtx_ngx_bridge_interpolate_rife(
    RtxNgxBridge* bridge, uint64_t prev_nv12, uint64_t curr_nv12, uint32_t pitch,
    float alpha, uint64_t out_nv12, int32_t full_range, int32_t* scene_cut) {
    if (!bridge || prev_nv12 == 0 || curr_nv12 == 0 || pitch == 0 ||
        !bridge->interop || !bridge->interop->valid() || !bridge->rife_engine || !bridge->rife_engine->isLoaded()) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    std::string ctx_err;
    if (!bridge->interop->bind_context(&ctx_err)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_rife: " + ctx_err);
        return RTX_ERR_INTERNAL;
    }
    // Doc 57 (Task 1): Fail-fast geometry & pitch guard against initialized RIFE engine dimensions.
    const uint32_t engine_w = bridge->rife_engine->width();
    const uint32_t engine_h = bridge->rife_engine->height();
    if (engine_w == 0u || engine_h == 0u || pitch < engine_w || (pitch & 1u) != 0u) {
        setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_rife: geometry/pitch mismatch with initialized RIFE engine");
        return RTX_ERR_INVALID_ARGUMENT;
    }
    const size_t needed = static_cast<size_t>(pitch) * engine_h * 3u / 2u;
    if (out_nv12 == 0 || (bridge->interp_bytes < needed && out_nv12 == bridge->interp_buffer)) {
        if (!ensureInterpBuffer(bridge, needed)) return RTX_ERR_OUT_OF_MEMORY;
        out_nv12 = bridge->interp_buffer;
    }
    int32_t local_scene_cut = 0;
    const int32_t rife_res = bridge->rife_engine->interpolate(
        prev_nv12, curr_nv12, pitch, alpha, out_nv12, full_range, &local_scene_cut, bridge->interop->pack_stream());
    if (scene_cut) *scene_cut = local_scene_cut;
    if (rife_res == RTX_OK) {
        std::string sync_err;
        if (!bridge->interop->stream_synchronize(bridge->interop->pack_stream(), &sync_err)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_rife: " + sync_err);
            return RTX_ERR_INTERNAL;
        }
    } else {
        setBridgeError(*bridge, "rtx_ngx_bridge_interpolate_rife: TensorRT RIFE inference failed");
    }
    return rife_res;
}

RTX_SHIM_API void RTX_SHIM_CALL rtx_ngx_bridge_destroy_rife(RtxNgxBridge* bridge) {
    if (!bridge) return;
    std::lock_guard<std::mutex> lock(bridge->remaster_mutex);
    bridge->rife_engine.reset();
}

RTX_SHIM_API int32_t RTX_SHIM_CALL rtx_ngx_bridge_borrow_preview(
    RtxNgxBridge* bridge, uint32_t slot, void** out_d3d12_device, void** out_d3d12_resource, uint32_t* out_pitch) {
    if (!bridge || !out_d3d12_device || !out_d3d12_resource || !out_pitch || slot > 2u) return RTX_ERR_INVALID_ARGUMENT;
    *out_d3d12_device = nullptr; *out_d3d12_resource = nullptr; *out_pitch = 0;
    if (!bridge->interop || !bridge->interop->valid()) return RTX_ERR_INVALID_ARGUMENT;
    void* resource = nullptr;
    {
        // Held while reading the published ring so a first-time ring creation on the
        // remaster thread cannot replace it mid-borrow.  After that the ring is immutable.
        std::lock_guard<std::mutex> metadata(bridge->metadata_mutex);
        resource = bridge->interop->previewRingResource(slot);
        if (resource) {
            *out_d3d12_device = bridge->interop->device();
            *out_d3d12_resource = resource;
            *out_pitch = bridge->interop->previewRingRowBytes();
            bridge->error.clear();
        }
    }
    if (!resource) {
        setBridgeError(*bridge, "rtx_ngx_bridge_borrow_preview: the preview ring is unavailable");
        return RTX_ERR_UNSUPPORTED;
    }
    return RTX_OK;
}

RTX_SHIM_API int32_t RTX_SHIM_CALL rtx_ngx_bridge_playback_pack(
    RtxNgxBridge* bridge, uint64_t y_plane, uint64_t uv_plane, uint32_t y_pitch,
    uint32_t uv_pitch, uint32_t width, uint32_t height, int32_t format, int32_t full_range,
    int32_t matrix, uint32_t slot) {
    if (!bridge || y_plane == 0 || uv_plane == 0 || y_pitch == 0 || uv_pitch == 0 ||
        width == 0 || height == 0 || slot > 2u || !bridge->interop || !bridge->interop->valid()) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    if (!bridge->headless_playback) {
        setBridgeError(*bridge, "rtx_ngx_bridge_playback_pack: requires the headless playback bridge");
        return RTX_ERR_UNSUPPORTED;
    }
    void* stream = bridge->interop->pack_stream();
    if (!stream) {
        setBridgeError(*bridge, "rtx_ngx_bridge_playback_pack: the pack stream is unavailable");
        return RTX_ERR_INTERNAL;
    }
    std::string error;
    if (!bridge->interop->bind_context(&error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_playback_pack: " + error);
        return bridge->interop->pollDeviceLost(nullptr) ? RTX_ERR_DEVICE_LOST : RTX_ERR_INTERNAL;
    }
    if (bridge->interop->previewRingWidth() < width ||
        bridge->interop->previewRingHeight() < height ||
        bridge->interop->previewRingRowBytes() < width * 4u) {
        // Guarded rebuild (doc 09 §5.1 item 3): borrow_preview takes the same
        // metadata guard, so it never observes a half-replaced ring.  The GPU
        // synchronisation stays outside the guard.
        if (!bridge->interop->stream_synchronize(stream, &error)) {
            setBridgeError(*bridge, "rtx_ngx_bridge_playback_pack: " + error);
            return RTX_ERR_INTERNAL;
        }
        std::lock_guard<std::mutex> metadata(bridge->metadata_mutex);
        if (!bridge->interop->create_shared_buffer_ring(RTX_PREVIEW_BUSY_FLAG_SLOTS, width, height, 4u, &error)) {
            bridge->error = "rtx_ngx_bridge_playback_pack: " + error;
            return RTX_ERR_INTERNAL;
        }
        for (uint32_t i = 0; i < RTX_PREVIEW_BUSY_FLAG_SLOTS && i < bridge->interop->previewRingSize(); ++i) {
            bridge->preview_ring[i] = bridge->interop->previewRingDevicePtr(i);
        }
        bridge->preview_pitch = bridge->interop->previewRingRowBytes();
        bridge->preview_ready = true;
    }
    const uint64_t out_ptr = bridge->interop->previewRingDevicePtr(slot);
    if (out_ptr == 0) {
        setBridgeError(*bridge, "rtx_ngx_bridge_playback_pack: the preview ring is unavailable");
        return RTX_ERR_UNSUPPORTED;
    }
    const RtxResult packed = rtx_ngx::launchPreprocessBuffer(
        bridge->cuda,
        std::make_tuple(y_plane, uv_plane, out_ptr, static_cast<int32_t>(bridge->interop->previewRingRowBytes()),
                        static_cast<int32_t>(width), static_cast<int32_t>(height),
                        static_cast<int32_t>(y_pitch), static_cast<int32_t>(uv_pitch),
                        format, full_range, matrix),
        stream);
    if (packed != RTX_OK) {
        setBridgeError(*bridge, "rtx_ngx_bridge_playback_pack: " + std::string(rtx_ngx::packLastError()));
        return packed;
    }
    if (!bridge->interop->stream_synchronize(stream, &error)) {
        setBridgeError(*bridge, "rtx_ngx_bridge_playback_pack: " + error);
        return RTX_ERR_INTERNAL;
    }
    {
        std::lock_guard<std::mutex> metadata(bridge->metadata_mutex);
        bridge->last_preview_ptr = out_ptr;
    }
    clearBridgeError(*bridge);
    return RTX_OK;
}

}  // extern "C"
