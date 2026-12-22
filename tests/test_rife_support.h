// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#pragma once

// TensorRT + RIFE interpolation ABI and variant recognition unit tests.

#include "test_framework.h"
#include "rtx/playback_session.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "rife_engine.h"
#include "rife_pack_runtime.h"
// The loader has its own nv_func_tables.h; the bridge's CUDA table is the one the RIFE kernels use.
#include "src/shim/ngx_bridge/nv_func_tables.h"
#include "rtx/ngx_remaster.h"
#include "shim/ngx_bridge_abi.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace {

// The synthetic engine keeps a fixed file name (the loader exempts it by basename),
// so each run needs its own directory or concurrent test processes overwrite each other's engine.
std::filesystem::path uniqueRifeScratchDir(const char* stem) {
    return std::filesystem::temp_directory_path() /
           (std::string(stem) + "_" + std::to_string(std::random_device{}()));
}

/* Phase 9: minimal CUDA driver loader mirroring the rife_pack_runtime.cpp
 * DriverApi pattern, used by the four-phase GPU regression to allocate and
 * fill device NV12 buffers inside the bridge's active CUDA context. */
struct TestCudaDriver {
    using CUresult = int;
    using CUstream = void*;
    using CUdeviceptr = unsigned long long;

#if defined(_WIN32)
    HMODULE library = nullptr;
#else
    void* library = nullptr;
#endif

    CUresult (*init)(unsigned int) = nullptr;
    CUresult (*device_get)(int*, int) = nullptr;
    CUresult (*device_get_luid)(char*, unsigned int*, int) = nullptr;
    CUresult (*ctx_get_current)(void**) = nullptr;
    CUresult (*ctx_set_current)(void*) = nullptr;
    CUresult (*primary_ctx_retain)(void**, int) = nullptr;
    CUresult (*mem_alloc)(CUdeviceptr*, size_t) = nullptr;
    CUresult (*mem_free)(CUdeviceptr) = nullptr;
    CUresult (*memcpy_htod)(CUdeviceptr, const void*, size_t) = nullptr;
    CUresult (*memcpy_dtoh)(void*, CUdeviceptr, size_t) = nullptr;
    CUresult (*memset_d8)(CUdeviceptr, unsigned char, size_t) = nullptr;
    CUresult (*ctx_sync)() = nullptr;

    bool load() {
#if defined(_WIN32)
        library = LoadLibraryExW(L"nvcuda.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (library == nullptr) return false;
        auto resolve = [&](const char* name) {
            return reinterpret_cast<void*>(GetProcAddress(library, name));
        };
#else
        return false;
#endif
#if defined(_WIN32)
        init = reinterpret_cast<decltype(init)>(resolve("cuInit"));
        device_get = reinterpret_cast<decltype(device_get)>(resolve("cuDeviceGet"));
        device_get_luid = reinterpret_cast<decltype(device_get_luid)>(resolve("cuDeviceGetLuid"));
        ctx_get_current = reinterpret_cast<decltype(ctx_get_current)>(resolve("cuCtxGetCurrent"));
        ctx_set_current = reinterpret_cast<decltype(ctx_set_current)>(resolve("cuCtxSetCurrent"));
        primary_ctx_retain = reinterpret_cast<decltype(primary_ctx_retain)>(resolve("cuDevicePrimaryCtxRetain"));
        mem_alloc = reinterpret_cast<decltype(mem_alloc)>(resolve("cuMemAlloc_v2"));
        if (mem_alloc == nullptr) mem_alloc = reinterpret_cast<decltype(mem_alloc)>(resolve("cuMemAlloc"));
        mem_free = reinterpret_cast<decltype(mem_free)>(resolve("cuMemFree_v2"));
        if (mem_free == nullptr) mem_free = reinterpret_cast<decltype(mem_free)>(resolve("cuMemFree"));
        memcpy_htod = reinterpret_cast<decltype(memcpy_htod)>(resolve("cuMemcpyHtoD_v2"));
        if (memcpy_htod == nullptr) memcpy_htod = reinterpret_cast<decltype(memcpy_htod)>(resolve("cuMemcpyHtoD"));
        memcpy_dtoh = reinterpret_cast<decltype(memcpy_dtoh)>(resolve("cuMemcpyDtoH_v2"));
        if (memcpy_dtoh == nullptr) memcpy_dtoh = reinterpret_cast<decltype(memcpy_dtoh)>(resolve("cuMemcpyDtoH"));
        memset_d8 = reinterpret_cast<decltype(memset_d8)>(resolve("cuMemsetD8_v2"));
        if (memset_d8 == nullptr) memset_d8 = reinterpret_cast<decltype(memset_d8)>(resolve("cuMemsetD8"));
        ctx_sync = reinterpret_cast<decltype(ctx_sync)>(resolve("cuCtxSynchronize"));
        return init != nullptr && device_get != nullptr && mem_alloc != nullptr &&
               mem_free != nullptr && memcpy_htod != nullptr && memcpy_dtoh != nullptr;
#endif
    }
};

constexpr uint32_t kProbeFrameSize = 256u;
constexpr uint32_t kProbePitch = kProbeFrameSize;
constexpr size_t kProbeNv12Bytes = static_cast<size_t>(kProbePitch) * kProbeFrameSize * 3u / 2u;
constexpr uint32_t kCgaThreshold = 150u;  // "highlight" Y threshold for the centroid

void fillSyntheticNv12(std::vector<unsigned char>& frame, int bar_start) {
    frame.assign(kProbeNv12Bytes, 128u);
    for (uint32_t row = 0; row < kProbeFrameSize; ++row) {
        unsigned char* y_line = frame.data() + static_cast<size_t>(row) * kProbePitch;
// Background Y=40, moving vertical bar x=[bar_start, bar_start+23] Y=220,
// UV plane neutral 128.
        std::memset(y_line, 40, kProbeFrameSize);
        std::memset(y_line + bar_start, 220, 24);
    }
}
double highlightCentroidX(const std::vector<unsigned char>& nv12) {
    double weighted = 0.0;
    double total = 0.0;
    for (uint32_t row = 0; row < kProbeFrameSize; ++row) {
        const unsigned char* y_line = nv12.data() + static_cast<size_t>(row) * kProbePitch;
        for (uint32_t col = 0; col < kProbeFrameSize; ++col) {
            if (y_line[col] >= kCgaThreshold) {
                weighted += static_cast<double>(col);
                total += 1.0;
            }
        }
    }
    return (total > 0.0) ? (weighted / total) : -1.0;
}
double frameL1(const std::vector<unsigned char>& a, const std::vector<unsigned char>& b) {
    double l1 = 0.0;
    for (size_t i = 0; i < a.size(); ++i) {
        l1 += std::fabs(static_cast<double>(a[i]) - static_cast<double>(b[i]));
    }
    return l1;
}
}  // namespace
