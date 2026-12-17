/* SPDX-License-Identifier: MIT OR Apache-2.0
 * Copyright (c) 2026 RTX Transcode Engine contributors
 *
 * Minimal ABI mirrors for the CUDA driver and NVENC entry
 * points.  These are declarations only: every symbol is resolved at runtime, so
 * no proprietary import library is linked into the core or the shim.
 *
 * The CUDA layout mirrors are validated against the CUDA driver ABI by the
 * static_asserts in nv_func_tables.cpp.
 */

#ifndef RTX_SHIM_NV_FUNC_TABLES_H
#define RTX_SHIM_NV_FUNC_TABLES_H

#include <cstddef>
#include <cstdint>
#include <string>

#include "dyn_library.h"

namespace rtx_shim {

// Opens an NVIDIA runtime DLL from RTX_NVIDIA_DIR, the executable directory,
// then (optionally) the system search path.  Implemented in nv_runtime.cpp.
bool openNvidiaLibrary(DynLibrary& library, const char* windows_name, bool system_fallback,
                       std::string* error = nullptr);

}  // namespace rtx_shim

namespace rtx_shim::cuda {

// cuCtxCreate / cuDevicePrimaryCtxSetFlags scheduler flag.  Kept local so this
// header stays independent of the FFmpeg dynlink_cuda.h macro namespace.
inline constexpr unsigned int kCtxSchedBlockingSync = 0x04;

using CUresult = int;
using CUdevice = int;
using CUdeviceptr = unsigned long long;
using CUcontext = void*;
using CUstream = void*;
using CUevent = void*;
using CUexternalMemory = void*;
using CUexternalSemaphore = void*;
using CUmipmappedArray = void*;
using CUarray = void*;
using CUsurfObject = unsigned long long;
using CUmodule = void*;
using CUfunction = void*;

inline constexpr CUresult CUDA_SUCCESS = 0;
inline constexpr CUresult CUDA_ERROR_INVALID_VALUE = 1;
inline constexpr CUresult CUDA_ERROR_OUT_OF_MEMORY = 2;
inline constexpr CUresult CUDA_ERROR_NOT_INITIALIZED = 3;
inline constexpr CUresult CUDA_ERROR_DEINITIALIZED = 4;
inline constexpr CUresult CUDA_ERROR_NO_DEVICE = 100;
inline constexpr CUresult CUDA_ERROR_INVALID_DEVICE = 101;
inline constexpr CUresult CUDA_ERROR_INVALID_CONTEXT = 201;
inline constexpr CUresult CUDA_ERROR_NOT_SUPPORTED = 801;

inline constexpr int CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR = 75;
inline constexpr int CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MINOR = 76;
inline constexpr int CU_DEVICE_ATTRIBUTE_UNIFIED_MEMORY = 83;

inline constexpr int CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD = 1;
inline constexpr int CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32 = 2;
inline constexpr int CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_KMT = 3;
inline constexpr int CU_EXTERNAL_MEMORY_HANDLE_TYPE_D3D12_RESOURCE = 5;
inline constexpr unsigned int CUDA_EXTERNAL_MEMORY_DEDICATED = 0x1;

inline constexpr int CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD = 1;
inline constexpr int CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32 = 2;
inline constexpr int CU_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D12_FENCE = 4;

inline constexpr unsigned int CU_AD_FORMAT_UNSIGNED_INT8 = 0x01;
inline constexpr unsigned int CU_AD_FORMAT_UNSIGNED_INT16 = 0x02;
inline constexpr unsigned int CU_AD_FORMAT_UNSIGNED_INT32 = 0x03;
inline constexpr unsigned int CU_AD_FORMAT_HALF = 0x10;

inline constexpr int CU_MEMORYTYPE_HOST = 1;
inline constexpr int CU_MEMORYTYPE_DEVICE = 2;
inline constexpr int CU_MEMORYTYPE_ARRAY = 3;
inline constexpr int CU_MEMORYTYPE_UNIFIED = 4;

typedef struct CUDA_MEMCPY2D_st {
    size_t srcXInBytes = 0;
    size_t srcY = 0;
    int srcMemoryType = 0;
    const void* srcHost = nullptr;
    CUdeviceptr srcDevice = 0;
    CUarray srcArray = nullptr;
    size_t srcPitch = 0;

    size_t dstXInBytes = 0;
    size_t dstY = 0;
    int dstMemoryType = 0;
    void* dstHost = nullptr;
    CUdeviceptr dstDevice = 0;
    CUarray dstArray = nullptr;
    size_t dstPitch = 0;

    size_t WidthInBytes = 0;
    size_t Height = 0;
} CUDA_MEMCPY2D;

// @rtx-type-justification
// Category: C-ABI
// Why-Std-Fails: 运行期解析的 CUDA 驱动入口表：函数指针字段序即与 NVIDIA 驱动 ABI 的逐项对应关系，同一张表还要以空指针安全的方法形式向内核启动、模块加载与内存管理子系统整体分发；std::tuple 会丢失每个入口的名字与空指针回退语义。
// Invariant: 字段序 append-only 且与 ABI 头逐字对应；resolve()/load() 只填充一次，之后入口指针不再变化；所有方法在对应入口为空时返回 kCudaNotReady，绝不调用空指针；loaded()/moduleApiLoaded() 恒等于各自所需入口子集的与式。
struct DriverTable {
    using PFN_cuInit = CUresult (*)(unsigned int);
    using PFN_cuDriverGetVersion = CUresult (*)(int*);
    using PFN_cuDeviceGetCount = CUresult (*)(int*);
    using PFN_cuDeviceGet = CUresult (*)(CUdevice*, int);
    using PFN_cuDeviceGetName = CUresult (*)(char*, int, CUdevice);
    using PFN_cuDeviceTotalMem = CUresult (*)(size_t*, CUdevice);
    using PFN_cuDeviceGetAttribute = CUresult (*)(int*, int, CUdevice);
    using PFN_cuDeviceGetLuid = CUresult (*)(char*, unsigned int*, CUdevice);
    using PFN_cuMemGetInfo = CUresult (*)(size_t*, size_t*);
    using PFN_cuCtxGetCurrent = CUresult (*)(CUcontext*);
    using PFN_cuCtxSetCurrent = CUresult (*)(CUcontext);
    using PFN_cuDevicePrimaryCtxRetain = CUresult (*)(CUcontext*, CUdevice);
    using PFN_cuDevicePrimaryCtxRelease = CUresult (*)(CUdevice);
    using PFN_cuDevicePrimaryCtxSetFlags = CUresult (*)(CUdevice, unsigned int);
    using PFN_cuDevicePrimaryCtxGetState = CUresult (*)(CUdevice, unsigned int*, int*);
    using PFN_cuGetErrorName = CUresult (*)(CUresult, const char**);
    using PFN_cuGetErrorString = CUresult (*)(CUresult, const char**);
    using PFN_cuMemAlloc = CUresult (*)(CUdeviceptr*, size_t);
    using PFN_cuMemFree = CUresult (*)(CUdeviceptr);
    using PFN_cuMemAllocPitch = CUresult (*)(CUdeviceptr*, size_t*, size_t, size_t, unsigned int);
    using PFN_cuMemcpy2DAsync = CUresult (*)(const CUDA_MEMCPY2D*, CUstream);
    using PFN_cuMemsetD8Async = CUresult (*)(CUdeviceptr, unsigned char, size_t, CUstream);
    using PFN_cuStreamCreate = CUresult (*)(CUstream*, unsigned int);
    using PFN_cuStreamDestroy = CUresult (*)(CUstream);
    using PFN_cuStreamSynchronize = CUresult (*)(CUstream);
    using PFN_cuStreamWaitEvent = CUresult (*)(CUstream, CUevent, unsigned int);
    using PFN_cuEventCreate = CUresult (*)(CUevent*, unsigned int);
    using PFN_cuEventRecord = CUresult (*)(CUevent, CUstream);
    using PFN_cuEventSynchronize = CUresult (*)(CUevent);
    using PFN_cuEventQuery = CUresult (*)(CUevent);
    using PFN_cuEventDestroy = CUresult (*)(CUevent);
    using PFN_cuSurfObjectCreate = CUresult (*)(CUsurfObject*, const void*);
    using PFN_cuSurfObjectDestroy = CUresult (*)(CUsurfObject);
    using PFN_cuCtxGetDevice = CUresult (*)(CUdevice*);
    using PFN_cuModuleLoadData = CUresult (*)(CUmodule*, const void*);
    using PFN_cuModuleGetFunction = CUresult (*)(CUfunction*, CUmodule, const char*);
    using PFN_cuModuleUnload = CUresult (*)(CUmodule);
    using PFN_cuLaunchKernel = CUresult (*)(CUfunction, unsigned int, unsigned int, unsigned int,
                                           unsigned int, unsigned int, unsigned int, unsigned int,
                                           CUstream, void**, void**);
    using PFN_cuMemAllocHost = CUresult (*)(void**, size_t);
    using PFN_cuMemFreeHost = CUresult (*)(void*);
    using PFN_cuMemcpyHtoD = CUresult (*)(CUdeviceptr, const void*, size_t);
    using PFN_cuMemcpyDtoH = CUresult (*)(void*, CUdeviceptr, size_t);
    using PFN_cuMemcpyDtoDAsync = CUresult (*)(CUdeviceptr, CUdeviceptr, size_t, CUstream);
    using PFN_cuMemsetD32Async = CUresult (*)(CUdeviceptr, unsigned int, size_t, CUstream);

    PFN_cuInit cuInit = nullptr;
    PFN_cuDriverGetVersion cuDriverGetVersion = nullptr;
    PFN_cuDeviceGetCount cuDeviceGetCount = nullptr;
    PFN_cuDeviceGet cuDeviceGet = nullptr;
    PFN_cuDeviceGetName cuDeviceGetName = nullptr;
    PFN_cuDeviceTotalMem cuDeviceTotalMem = nullptr;
    PFN_cuDeviceGetAttribute cuDeviceGetAttribute = nullptr;
    PFN_cuDeviceGetLuid cuDeviceGetLuid = nullptr;
    PFN_cuMemGetInfo cuMemGetInfo = nullptr;
    PFN_cuCtxGetCurrent cuCtxGetCurrent = nullptr;
    PFN_cuCtxSetCurrent cuCtxSetCurrent = nullptr;
    PFN_cuDevicePrimaryCtxRetain cuDevicePrimaryCtxRetain = nullptr;
    PFN_cuDevicePrimaryCtxRelease cuDevicePrimaryCtxRelease = nullptr;
    PFN_cuDevicePrimaryCtxSetFlags cuDevicePrimaryCtxSetFlags = nullptr;
    PFN_cuDevicePrimaryCtxGetState cuDevicePrimaryCtxGetState = nullptr;
    PFN_cuGetErrorName cuGetErrorName = nullptr;
    PFN_cuGetErrorString cuGetErrorString = nullptr;
    PFN_cuMemAlloc cuMemAlloc = nullptr;
    PFN_cuMemFree cuMemFree = nullptr;
    PFN_cuMemAllocPitch cuMemAllocPitch = nullptr;
    PFN_cuMemcpy2DAsync cuMemcpy2DAsync = nullptr;
    PFN_cuMemsetD8Async cuMemsetD8Async = nullptr;
    PFN_cuStreamCreate cuStreamCreate = nullptr;
    PFN_cuStreamDestroy cuStreamDestroy = nullptr;
    PFN_cuStreamSynchronize cuStreamSynchronize = nullptr;
    PFN_cuStreamWaitEvent cuStreamWaitEvent = nullptr;
    PFN_cuEventCreate cuEventCreate = nullptr;
    PFN_cuEventRecord cuEventRecord = nullptr;
    PFN_cuEventSynchronize cuEventSynchronize = nullptr;
    PFN_cuEventQuery cuEventQuery = nullptr;
    PFN_cuEventDestroy cuEventDestroy = nullptr;
    void* cuImportExternalMemory = nullptr;
    void* cuExternalMemoryGetMappedMipmappedArray = nullptr;
    void* cuExternalMemoryGetMappedBuffer = nullptr;
    void* cuDestroyExternalMemory = nullptr;
    void* cuImportExternalSemaphore = nullptr;
    void* cuDestroyExternalSemaphore = nullptr;
    void* cuSignalExternalSemaphoresAsync = nullptr;
    void* cuWaitExternalSemaphoresAsync = nullptr;
    void* cuMipmappedArrayGetLevel = nullptr;
    void* cuMipmappedArrayDestroy = nullptr;
    PFN_cuSurfObjectCreate cuSurfObjectCreate = nullptr;
    PFN_cuSurfObjectDestroy cuSurfObjectDestroy = nullptr;
    // Module/kernel and transfer entries used by the NGX bridge dispatch surface.
    PFN_cuCtxGetDevice cuCtxGetDevice = nullptr;
    PFN_cuModuleLoadData cuModuleLoadData = nullptr;
    PFN_cuModuleGetFunction cuModuleGetFunction = nullptr;
    PFN_cuModuleUnload cuModuleUnload = nullptr;
    PFN_cuLaunchKernel cuLaunchKernel = nullptr;
    PFN_cuMemAllocHost cuMemAllocHost = nullptr;
    PFN_cuMemFreeHost cuMemFreeHost = nullptr;
    PFN_cuMemcpyHtoD cuMemcpyHtoD = nullptr;
    PFN_cuMemcpyDtoH cuMemcpyDtoH = nullptr;
    PFN_cuMemcpyDtoDAsync cuMemcpyDtoDAsync = nullptr;
    PFN_cuMemsetD32Async cuMemsetD32Async = nullptr;

    bool resolve(const DynLibrary& library, std::string* error = nullptr);
    bool readyForProbe() const;
    bool readyForInterop() const;

    // Self-loads nvcuda.dll and fills the entries above (idempotent; false when absent).
    bool load() noexcept;
    [[nodiscard]] bool loaded() const noexcept { return loaded_; }
    [[nodiscard]] bool driverAvailable() const noexcept { return driver_available_; }
    [[nodiscard]] bool moduleApiLoaded() const noexcept { return module_api_loaded_; }
    [[nodiscard]] bool hasMemsetD32Async() const noexcept { return cuMemsetD32Async != nullptr; }

    // Null-safe dispatch surface: each method forwards to its entry and returns
    // kCudaNotReady instead of calling a null pointer.
    [[nodiscard]] CUresult init(unsigned int flags) const noexcept;
    [[nodiscard]] CUresult deviceGet(int* device, int ordinal) const noexcept;
    [[nodiscard]] CUresult ctxGetCurrent(CUcontext* ctx) const noexcept;
    [[nodiscard]] CUresult ctxGetDevice(int* device) const noexcept;
    [[nodiscard]] CUresult ctxSetCurrent(CUcontext ctx) const noexcept;
    [[nodiscard]] CUresult primaryCtxRetain(CUcontext* ctx, int device) const noexcept;
    [[nodiscard]] CUresult primaryCtxRelease(CUcontext ctx) const noexcept;
    [[nodiscard]] CUresult moduleLoadData(CUmodule* mod, const void* image) const noexcept;
    [[nodiscard]] CUresult moduleGetFunction(CUfunction* fn, CUmodule mod,
                                            const char* name) const noexcept;
    [[nodiscard]] CUresult moduleUnload(CUmodule mod) const noexcept;
    [[nodiscard]] CUresult launchKernel(CUfunction fn, unsigned int gx, unsigned int gy,
                                       unsigned int gz, unsigned int bx, unsigned int by,
                                       unsigned int bz, unsigned int shared_mem, CUstream stream,
                                       void** params, void** extra) const noexcept;
    [[nodiscard]] std::string formatError(const char* prefix, CUresult code) const;

    [[nodiscard]] CUresult memAlloc(CUdeviceptr* dptr, size_t bytes) const noexcept;
    [[nodiscard]] CUresult memFree(CUdeviceptr dptr) const noexcept;
    [[nodiscard]] CUresult memAllocHost(void** ptr, size_t bytes) const noexcept;
    [[nodiscard]] CUresult memFreeHost(void* ptr) const noexcept;
    [[nodiscard]] CUresult memcpyHtoD(CUdeviceptr dst, const void* src, size_t bytes) const noexcept;
    [[nodiscard]] CUresult memcpyDtoH(void* dst, CUdeviceptr src, size_t bytes) const noexcept;
    [[nodiscard]] CUresult memcpyDtoDAsync(CUdeviceptr dst, CUdeviceptr src, size_t bytes,
                                          CUstream stream) const noexcept;
    [[nodiscard]] CUresult memsetD32Async(CUdeviceptr dst, unsigned int value, size_t count,
                                         CUstream stream) const noexcept;
    [[nodiscard]] CUresult streamCreate(CUstream* stream, unsigned int flags) const noexcept;
    [[nodiscard]] CUresult streamDestroy(CUstream stream) const noexcept;
    [[nodiscard]] CUresult streamSync(CUstream stream) const noexcept;
    [[nodiscard]] CUresult memcpy2DAsync(const void* copy_desc, CUstream stream) const noexcept;

private:
    // Availability flags are a pure function of the populated entries.
    void refreshAvailability() noexcept {
        loaded_ = cuMemAlloc != nullptr && cuMemFree != nullptr && cuMemcpyDtoH != nullptr &&
                  cuMemcpyDtoDAsync != nullptr && cuStreamSynchronize != nullptr;
        module_api_loaded_ = cuModuleLoadData != nullptr && cuModuleGetFunction != nullptr &&
                             cuModuleUnload != nullptr && cuLaunchKernel != nullptr;
    }

    bool driver_available_ = false;
    bool loaded_ = false;
    bool module_api_loaded_ = false;
};

const char* resultName(CUresult result);

}  // namespace rtx_shim::cuda

namespace rtx_shim::nvenc {

using NVENCSTATUS = int;
inline constexpr NVENCSTATUS NV_ENC_SUCCESS = 0;

using PFN_NvEncodeAPICreateInstance = NVENCSTATUS (*)(void*);
using PFN_NvEncodeAPIGetMaxSupportedVersion = NVENCSTATUS (*)(uint32_t*);

}  // namespace rtx_shim::nvenc

namespace rtx_shim::ngx {

// Phase 12 (Wave 12.2-C): free export verifier replaces passive ngx::Table struct.
bool resolveExports(const DynLibrary& library, std::string* error = nullptr);

}  // namespace rtx_shim::ngx

#endif /* RTX_SHIM_NV_FUNC_TABLES_H */
