/* SPDX-License-Identifier: MIT OR Apache-2.0
 * Copyright (c) 2026 RTX Transcode Engine contributors
 *
 * Phase 15 (Wave 5): this translation unit fills the shared CUDA driver table
 * (rtx_shim::cuda::DriverTable) from nvcuda.dll and implements its null-safe
 * dispatch surface for the NGX bridge.  The table type itself is defined once
 * in src/shim/loader/nv_func_tables.h.
 */

#include "nv_func_tables.h"

#include <cstdint>
#include <type_traits>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace rtx_shim::cuda {

namespace {

constexpr CUresult kCudaNotReady = 3;

}  // namespace

bool DriverTable::load() noexcept {
    if (loaded_) return true;
#if defined(_WIN32)
    HMODULE h = LoadLibraryExW(L"nvcuda.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!h) return false;
    auto load = [h](auto& fn, const char* primary, const char* fallback = nullptr) noexcept {
        FARPROC p = GetProcAddress(h, primary);
        if (!p && fallback) p = GetProcAddress(h, fallback);
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(p);
    };

    driver_available_ = true;
    load(cuInit, "cuInit");
    load(cuDeviceGet, "cuDeviceGet");
    load(cuCtxGetCurrent, "cuCtxGetCurrent");
    load(cuCtxGetDevice, "cuCtxGetDevice");
    load(cuCtxSetCurrent, "cuCtxSetCurrent");
    load(cuDevicePrimaryCtxRetain, "cuDevicePrimaryCtxRetain");
    load(cuDevicePrimaryCtxRelease, "cuDevicePrimaryCtxRelease_v2", "cuDevicePrimaryCtxRelease");
    load(cuModuleLoadData, "cuModuleLoadData");
    load(cuModuleGetFunction, "cuModuleGetFunction");
    load(cuModuleUnload, "cuModuleUnload");
    load(cuLaunchKernel, "cuLaunchKernel");
    load(cuGetErrorName, "cuGetErrorName");

    load(cuMemAlloc, "cuMemAlloc_v2", "cuMemAlloc");
    load(cuMemFree, "cuMemFree_v2", "cuMemFree");
    load(cuMemAllocHost, "cuMemAllocHost_v2", "cuMemAllocHost");
    load(cuMemFreeHost, "cuMemFreeHost");
    load(cuMemcpyHtoD, "cuMemcpyHtoD_v2", "cuMemcpyHtoD");
    load(cuMemcpyDtoH, "cuMemcpyDtoH_v2", "cuMemcpyDtoH");
    load(cuMemcpyDtoDAsync, "cuMemcpyDtoDAsync_v2", "cuMemcpyDtoDAsync");
    load(cuMemsetD32Async, "cuMemsetD32Async");
    load(cuStreamCreate, "cuStreamCreate");
    load(cuStreamDestroy, "cuStreamDestroy_v2", "cuStreamDestroy");
    load(cuStreamSynchronize, "cuStreamSynchronize");
    load(cuMemcpy2DAsync, "cuMemcpy2DAsync_v2", "cuMemcpy2DAsync");

    refreshAvailability();
    return loaded_;
#else
    return false;
#endif
}

CUresult DriverTable::init(unsigned int flags) const noexcept {
    return cuInit ? cuInit(flags) : kCudaNotReady;
}
CUresult DriverTable::deviceGet(int* device, int ordinal) const noexcept {
    return cuDeviceGet ? cuDeviceGet(device, ordinal) : kCudaNotReady;
}
CUresult DriverTable::ctxGetCurrent(CUcontext* ctx) const noexcept {
    return cuCtxGetCurrent ? cuCtxGetCurrent(ctx) : kCudaNotReady;
}
CUresult DriverTable::ctxGetDevice(int* device) const noexcept {
    return cuCtxGetDevice ? cuCtxGetDevice(device) : kCudaNotReady;
}
CUresult DriverTable::ctxSetCurrent(CUcontext ctx) const noexcept {
    return cuCtxSetCurrent ? cuCtxSetCurrent(ctx) : kCudaNotReady;
}
CUresult DriverTable::primaryCtxRetain(CUcontext* ctx, int device) const noexcept {
    return cuDevicePrimaryCtxRetain ? cuDevicePrimaryCtxRetain(ctx, device) : kCudaNotReady;
}
CUresult DriverTable::primaryCtxRelease(CUcontext ctx) const noexcept {
    // Historical contract: callers pass the retained context handle and the
    // entry point has always received it reinterpreted as a device ordinal.
    // Preserved bit-for-bit so the merge does not change GPU lifecycle.
    return cuDevicePrimaryCtxRelease
               ? cuDevicePrimaryCtxRelease(static_cast<CUdevice>(reinterpret_cast<std::intptr_t>(ctx)))
               : kCudaNotReady;
}
CUresult DriverTable::moduleLoadData(CUmodule* mod, const void* image) const noexcept {
    return cuModuleLoadData ? cuModuleLoadData(mod, image) : kCudaNotReady;
}
CUresult DriverTable::moduleGetFunction(CUfunction* fn, CUmodule mod,
                                        const char* name) const noexcept {
    return cuModuleGetFunction ? cuModuleGetFunction(fn, mod, name) : kCudaNotReady;
}
CUresult DriverTable::moduleUnload(CUmodule mod) const noexcept {
    return cuModuleUnload ? cuModuleUnload(mod) : kCudaNotReady;
}
CUresult DriverTable::launchKernel(CUfunction fn, unsigned int gx, unsigned int gy,
                                   unsigned int gz, unsigned int bx, unsigned int by,
                                   unsigned int bz, unsigned int shared_mem, CUstream stream,
                                   void** params, void** extra) const noexcept {
    return cuLaunchKernel ? cuLaunchKernel(fn, gx, gy, gz, bx, by, bz, shared_mem, stream, params, extra)
                          : kCudaNotReady;
}
std::string DriverTable::formatError(const char* prefix, CUresult code) const {
    std::string text = std::string(prefix) + " " + std::to_string(code);
    const char* name = nullptr;
    if (cuGetErrorName && cuGetErrorName(code, &name) == 0 && name != nullptr) {
        text += std::string(" (") + name + ")";
    }
    return text;
}

CUresult DriverTable::memAlloc(CUdeviceptr* dptr, size_t bytes) const noexcept {
    return cuMemAlloc ? cuMemAlloc(dptr, bytes) : kCudaNotReady;
}
CUresult DriverTable::memFree(CUdeviceptr dptr) const noexcept {
    return cuMemFree ? cuMemFree(dptr) : kCudaNotReady;
}
CUresult DriverTable::memAllocHost(void** ptr, size_t bytes) const noexcept {
    return cuMemAllocHost ? cuMemAllocHost(ptr, bytes) : kCudaNotReady;
}
CUresult DriverTable::memFreeHost(void* ptr) const noexcept {
    return cuMemFreeHost ? cuMemFreeHost(ptr) : kCudaNotReady;
}
CUresult DriverTable::memcpyHtoD(CUdeviceptr dst, const void* src, size_t bytes) const noexcept {
    return cuMemcpyHtoD ? cuMemcpyHtoD(dst, src, bytes) : kCudaNotReady;
}
CUresult DriverTable::memcpyDtoH(void* dst, CUdeviceptr src, size_t bytes) const noexcept {
    return cuMemcpyDtoH ? cuMemcpyDtoH(dst, src, bytes) : kCudaNotReady;
}
CUresult DriverTable::memcpyDtoDAsync(CUdeviceptr dst, CUdeviceptr src, size_t bytes,
                                      CUstream stream) const noexcept {
    return cuMemcpyDtoDAsync ? cuMemcpyDtoDAsync(dst, src, bytes, stream) : kCudaNotReady;
}
CUresult DriverTable::memsetD32Async(CUdeviceptr dst, unsigned int value, size_t count,
                                    CUstream stream) const noexcept {
    return cuMemsetD32Async ? cuMemsetD32Async(dst, value, count, stream) : kCudaNotReady;
}
CUresult DriverTable::streamCreate(CUstream* stream, unsigned int flags) const noexcept {
    return cuStreamCreate ? cuStreamCreate(stream, flags) : kCudaNotReady;
}
CUresult DriverTable::streamDestroy(CUstream stream) const noexcept {
    return cuStreamDestroy ? cuStreamDestroy(stream) : kCudaNotReady;
}
CUresult DriverTable::streamSync(CUstream stream) const noexcept {
    return cuStreamSynchronize ? cuStreamSynchronize(stream) : kCudaNotReady;
}
CUresult DriverTable::memcpy2DAsync(const void* copy_desc, CUstream stream) const noexcept {
    return cuMemcpy2DAsync
               ? cuMemcpy2DAsync(static_cast<const CUDA_MEMCPY2D*>(copy_desc), stream)
               : kCudaNotReady;
}

}  // namespace rtx_shim::cuda
