/* SPDX-License-Identifier: MIT OR Apache-2.0
 * Copyright (c) 2026 RTX Transcode Engine contributors
 *
 * Runtime loader and launcher for the RGBA16F -> P010 pack kernel.
 * Phase 12 (Wave 12.2-B1): zero named wrapper structs; reuses cuda.*
 * free-function driver dispatch and structured bindings.
 */

#include "ngx_bridge_abi.h"
#include "nv_func_tables.h"

#include <cstring>
#include <mutex>
#include <string>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Woverlength-strings"
#endif
#include "p010_pack_ptx.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif
#include "p010_pack_runtime.h"
#include "nvof_warp_ptx.h"

namespace {

using namespace rtx_ngx;
constexpr NvCuResult kSuccess = 0;

std::mutex g_mutex;
NvCuModule g_module = nullptr;
NvCuFunction g_kernel = nullptr;
NvCuFunction g_preprocess_kernel = nullptr;
NvCuFunction g_preprocess_buffer_kernel = nullptr;
NvCuFunction g_pack_v2_kernel = nullptr;
NvCuFunction g_fused_remaster_kernel = nullptr;
NvCuModule g_interp_module = nullptr;
NvCuFunction g_interp_kernel = nullptr;
NvCuFunction g_p010_warp_kernel = nullptr;
NvCuFunction g_p010_to_nv12_kernel = nullptr;
NvCuContext g_primary_context = nullptr;
bool g_attempted = false;
bool g_ready = false;
std::string g_error;

bool bindPrimaryContext(const nv_cuda::NvCudaDriver& cuda) {
    if (g_primary_context == nullptr) {
        g_error = "the CUDA driver lacks the context API needed to bind the pack kernel";
        return false;
    }
    const NvCuResult bound = cuda.ctxSetCurrent(g_primary_context);
    if (bound != kSuccess) {
        g_error = cuda.formatError("cuCtxSetCurrent failed before the pack launch:", bound);
        return false;
    }
    return true;
}

// Resolves a kernel of a loaded module; a missing kernel leaves the handle null.
void getKernel(const nv_cuda::NvCudaDriver& cuda, NvCuFunction& out, NvCuModule module, const char* name) {
    NvCuFunction fn = nullptr;
    out = (cuda.moduleGetFunction(&fn, module, name) == kSuccess) ? fn : nullptr;
}

bool ensureLoaded(const nv_cuda::NvCudaDriver& cuda) {
    if (g_attempted) return g_ready;
    g_attempted = true;
    if (!cuda.driverAvailable()) {
        g_error = "nvcuda.dll is not available";
        return false;
    }
    if (!cuda.moduleApiLoaded()) {
        g_error = "CUDA driver is missing the module API (cuModuleLoadData)";
        return false;
    }
    if (const NvCuResult initialised = cuda.init(0); initialised != kSuccess) {
        g_error = "cuInit failed with CUDA error " + std::to_string(initialised);
        return false;
    }
    NvCuContext current = nullptr;
    (void)cuda.ctxGetCurrent(&current);
    if (current == nullptr) {
        int device = 0;
        NvCuContext primary = nullptr;
        if (cuda.deviceGet(&device, 0) == kSuccess &&
            cuda.primaryCtxRetain(&primary, device) == kSuccess) {
            (void)cuda.ctxSetCurrent(primary);
            g_primary_context = primary;
        }
    } else {
        g_primary_context = current;
        // The kernel cache lives for the process, so it must keep its context alive itself: the bridge or decoder
        // whose context happened to be current releases its primary-context reference long before (ISSUE-031).
        NvCuContext primary = nullptr;
        int device = 0;
        if (cuda.ctxGetDevice(&device) == kSuccess &&
            cuda.primaryCtxRetain(&primary, device) == kSuccess) {
            if (primary == current) {
                g_primary_context = primary;
            } else {
                // The current context is not the device primary context; the retained reference would leak.
                (void)cuda.primaryCtxRelease(primary);
            }
        }
    }
    const NvCuResult loaded = cuda.moduleLoadData(&g_module, static_cast<const void*>(kP010PackPtx));
    if (loaded != kSuccess) {
        g_error = "cuModuleLoadData failed with CUDA error " + std::to_string(loaded) +
                  " (PTX JIT rejected the embedded kernel)";
        return false;
    }
    if (cuda.moduleGetFunction(&g_kernel, g_module, "rtx_rgba16f_to_p010_bt2020nc") != kSuccess ||
        g_kernel == nullptr) {
        g_error = "kernel rtx_rgba16f_to_p010_bt2020nc is missing from the PTX module";
        (void)cuda.moduleUnload(g_module);
        g_module = nullptr;
        return false;
    }
    getKernel(cuda, g_preprocess_kernel, g_module, "rtx_yuv_to_rgb10");
    getKernel(cuda, g_pack_v2_kernel, g_module, "rtx_rgba16f_to_p010_bt2020nc_v2");
    getKernel(cuda, g_preprocess_buffer_kernel, g_module, "rtx_yuv_to_rgb10_buf");
    getKernel(cuda, g_fused_remaster_kernel, g_module, "rtx_cuda_remaster_fused_p010");
    g_ready = true;
    return true;
}

RtxResult launchChecked(const nv_cuda::NvCudaDriver& cuda, NvCuFunction fn, const char* name,
                        unsigned gx, unsigned gy, unsigned bx, unsigned by,
                        void* stream, void** args) {
    const NvCuResult res = cuda.launchKernel(fn, gx, gy, 1, bx, by, 1, 0, stream, args, nullptr);
    if (res != kSuccess) {
        g_error = cuda.formatError((std::string("cuLaunchKernel failed for ") + name + ":").c_str(), res);
        return RTX_ERR_INTERNAL;
    }
    return RTX_OK;
}

// Loads the NVOFA warp module once. The caller holds g_mutex with the primary context current.
bool ensureInterpModule(const nv_cuda::NvCudaDriver& cuda) {
    if (g_interp_module != nullptr) return g_interp_kernel != nullptr;
    if (const NvCuResult res = cuda.moduleLoadData(&g_interp_module, kNvofWarpPtx); res != kSuccess) {
        g_error = "cuModuleLoadData failed for NVOFA warp PTX: " + std::to_string(res);
        return false;
    }
    getKernel(cuda, g_interp_kernel, g_interp_module, "rtx_nvof_warp_nv12");
    getKernel(cuda, g_p010_warp_kernel, g_interp_module, "rtx_nvof_warp_p010");
    getKernel(cuda, g_p010_to_nv12_kernel, g_interp_module, "rtx_p010_to_nv12");
    if (g_interp_kernel == nullptr) {
        g_error = "cuModuleGetFunction failed for rtx_nvof_warp_nv12";
        return false;
    }
    return true;
}

}  // namespace

namespace rtx_ngx {

// The C ABI returns a const char*; a thread-local copy keeps it valid until the
// next call on the same thread instead of aliasing the shared mutating string.
static const char* threadLocalErrorCopy(const std::string& text) {
    thread_local std::string copy;
    copy = text;
    return copy.c_str();
}

const char* packLastError() { return rtx_ngx_pack_last_error(); }
const char* interpLastError() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return threadLocalErrorCopy(g_error);
}

RtxResult launchPreprocess(
    const nv_cuda::NvCudaDriver& cuda,
    const std::tuple<uint64_t, uint64_t, uint64_t, int32_t, int32_t,
                     int32_t, int32_t, int32_t, int32_t, int32_t>& launch,
    void* stream) {
    const auto& [in_y, in_uv, in_surf, in_w, in_h, in_yp, in_uvp, in_fmt, in_fr, in_mat] = launch;
    if (in_y == 0 || in_uv == 0 || in_surf == 0 || in_w <= 0 || in_h <= 0 ||
        in_yp <= 0 || in_uvp <= 0 || (in_fmt != RTX_PIXEL_NV12 && in_fmt != RTX_PIXEL_P010)) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    // FD-3: the source row pitch must cover the active width, not merely be non-zero.
    if (!rtxPitchCoversWidth(in_fmt, in_w, static_cast<uint32_t>(in_yp)) ||
        !rtxPitchCoversWidth(in_fmt, in_w, static_cast<uint32_t>(in_uvp))) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!ensureLoaded(cuda)) return RTX_ERR_NGX;
    if (g_preprocess_kernel == nullptr) {
        g_error = "kernel rtx_yuv_to_rgb10 is missing from the PTX module";
        return RTX_ERR_UNSUPPORTED;
    }
    if (!bindPrimaryContext(cuda)) return RTX_ERR_INTERNAL;
    unsigned long long y_plane = in_y, uv_plane = in_uv, surface = in_surf;
    int width = in_w, height = in_h, y_pitch = in_yp, uv_pitch = in_uvp;
    int format = (in_fmt == RTX_PIXEL_P010) ? 2 : 1;
    int full_range = (in_fr != 0) ? 1 : 0;
    int matrix = in_mat;
    void* args[] = {&y_plane, &uv_plane, &surface, &width, &height,
                    &y_pitch, &uv_pitch, &format, &full_range, &matrix};
    const unsigned gx = (static_cast<unsigned>(width) + 15u) / 16u;
    const unsigned gy = (static_cast<unsigned>(height) + 15u) / 16u;
    return launchChecked(cuda, g_preprocess_kernel, "rtx_yuv_to_rgb10", gx, gy, 16, 16, stream, args);
}

RtxResult launchPreprocessBuffer(
    const nv_cuda::NvCudaDriver& cuda,
    const std::tuple<uint64_t, uint64_t, uint64_t, int32_t, int32_t, int32_t,
                     int32_t, int32_t, int32_t, int32_t, int32_t>& launch,
    void* stream) {
    const auto& [in_y, in_uv, in_out, in_op, in_w, in_h, in_yp, in_uvp, in_fmt, in_fr, in_mat] = launch;
    if (in_y == 0 || in_uv == 0 || in_out == 0 || in_op <= 0 || in_w <= 0 || in_h <= 0 ||
        in_yp <= 0 || in_uvp <= 0 || (in_fmt != RTX_PIXEL_NV12 && in_fmt != RTX_PIXEL_P010)) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!ensureLoaded(cuda)) return RTX_ERR_NGX;
    if (g_preprocess_buffer_kernel == nullptr) {
        g_error = "kernel rtx_yuv_to_rgb10_buf is missing from the PTX module";
        return RTX_ERR_UNSUPPORTED;
    }
    if (!bindPrimaryContext(cuda)) return RTX_ERR_INTERNAL;
    unsigned long long y_plane = in_y, uv_plane = in_uv, out_ptr = in_out;
    int out_pitch = in_op, width = in_w, height = in_h, y_pitch = in_yp, uv_pitch = in_uvp;
    int format = (in_fmt == RTX_PIXEL_P010) ? 2 : 1;
    int full_range = (in_fr != 0) ? 1 : 0;
    int matrix = in_mat;
    // Doc 47 (Defect 1): PTX rtx_yuv_to_rgb10_buf parameter order is
    // (y, uv, out, width, height, y_pitch, uv_pitch, format, full_range, matrix, out_pitch).
    void* args[] = {&y_plane, &uv_plane, &out_ptr, &width, &height,
                    &y_pitch, &uv_pitch, &format, &full_range, &matrix, &out_pitch};
    const unsigned gx = (static_cast<unsigned>(width) + 15u) / 16u;
    const unsigned gy = (static_cast<unsigned>(height) + 15u) / 16u;
    return launchChecked(cuda, g_preprocess_buffer_kernel, "rtx_yuv_to_rgb10_buf", gx, gy, 16, 16, stream, args);
}

RtxResult launchPackV2(
    const nv_cuda::NvCudaDriver& cuda,
    const std::tuple<uint64_t, uint64_t, uint64_t, uint32_t, uint32_t,
                     int32_t, int32_t, int32_t, int32_t, float,
                     uint64_t, int32_t, uint64_t, uint64_t, int32_t,
                     int32_t, int32_t, float, uint64_t>& launch,
    void* stream) {
    const auto& [in_surf, in_y, in_uv, in_yp, in_uvp, in_w, in_h, in_pq, in_scrgb, in_nits,
                 in_lut, in_lut_dim, in_stats, in_prev, in_pw, in_ph, in_ppitch, in_split, in_src_surf] = launch;
    if (in_surf == 0 || in_y == 0 || in_uv == 0 || in_w <= 0 || in_h <= 0 ||
        (in_w & 1) != 0 || (in_h & 1) != 0 || in_yp == 0 || in_uvp == 0) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!ensureLoaded(cuda)) return RTX_ERR_NGX;
    if (g_pack_v2_kernel == nullptr) {
        g_error = "kernel rtx_rgba16f_to_p010_bt2020nc_v2 is missing from the PTX module";
        return RTX_ERR_UNSUPPORTED;
    }
    if (!bindPrimaryContext(cuda)) return RTX_ERR_INTERNAL;
    unsigned long long surface = in_surf, y_plane = in_y, uv_plane = in_uv;
    int width = in_w, height = in_h;
    int y_pitch = static_cast<int>(in_yp), uv_pitch = static_cast<int>(in_uvp);
    int input_is_pq = (in_pq != 0) ? 1 : 0, input_is_scrgb = (in_scrgb != 0) ? 1 : 0;
    float nits = (in_nits > 0.0f) ? in_nits : 80.0f;
    unsigned long long lut_tex = in_lut, stats_devptr = in_stats, preview_ptr = in_prev, src_surface = in_src_surf;
    int lut_dim = in_lut_dim, preview_width = in_pw, preview_height = in_ph, preview_pitch_px = in_ppitch;
    float split_x_norm = in_split;
    void* args[] = {&surface, &y_plane, &uv_plane, &width, &height, &y_pitch, &uv_pitch,
                    &input_is_pq, &input_is_scrgb, &nits, &lut_tex, &lut_dim, &stats_devptr,
                    &preview_ptr, &preview_width, &preview_height, &preview_pitch_px,
                    &split_x_norm, &src_surface};
    const unsigned gx = (static_cast<unsigned>(width) / 2u + 15u) / 16u;
    const unsigned gy = (static_cast<unsigned>(height) / 2u + 15u) / 16u;
    return launchChecked(cuda, g_pack_v2_kernel, "rtx_rgba16f_to_p010_bt2020nc_v2", gx, gy, 16, 16, stream, args);
}

RtxResult launchNvofWarpNv12(
    const nv_cuda::NvCudaDriver& cuda,
    uint64_t prev_nv12, uint64_t curr_nv12,
    uint64_t fwd_flow, uint64_t bwd_flow, uint64_t cost_buffer,
    uint32_t pitch, uint32_t width, uint32_t height,
    uint32_t grid_width, uint32_t grid_height,
    float alpha, uint64_t out_nv12, void* stream,
    uint32_t flow_stride_bytes, uint32_t cost_stride_bytes, uint32_t bwd_flow_stride_bytes) {
    if (prev_nv12 == 0 || curr_nv12 == 0 || out_nv12 == 0 || pitch == 0 || width == 0 || height == 0) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!ensureLoaded(cuda)) return RTX_ERR_NGX;
    if (!bindPrimaryContext(cuda)) return RTX_ERR_INTERNAL;
    if (!ensureInterpModule(cuda)) return RTX_ERR_NGX;
    unsigned long long p_prev = prev_nv12, p_curr = curr_nv12, p_fwd = fwd_flow, p_bwd = bwd_flow;
    unsigned long long p_cost = cost_buffer, p_out = out_nv12;
    unsigned int p_pitch = pitch, p_width = width, p_height = height;
    unsigned int p_gw = grid_width ? grid_width : (width + 3u) / 4u;
    unsigned int p_gh = grid_height ? grid_height : (height + 3u) / 4u;
    unsigned int p_flow_stride = flow_stride_bytes ? flow_stride_bytes : (p_gw * 4u);
    unsigned int p_cost_stride = cost_stride_bytes ? cost_stride_bytes : p_gw;
    unsigned int p_bwd_flow_stride = bwd_flow_stride_bytes ? bwd_flow_stride_bytes : (p_gw * 4u);
    float p_alpha = alpha;
    void* args[] = {&p_prev, &p_curr, &p_fwd, &p_bwd, &p_cost, &p_pitch, &p_width, &p_height,
                    &p_gw, &p_gh, &p_flow_stride, &p_cost_stride, &p_alpha, &p_out, &p_bwd_flow_stride};
    const unsigned gx = (width + 15u) / 16u;
    const unsigned gy = (height + height / 2u + 15u) / 16u;
    return launchChecked(cuda, g_interp_kernel, "rtx_nvof_warp_nv12", gx, gy, 16, 16, stream, args);
}

// Top 8 bits of a P010 frame into an NV12 buffer: the optical-flow estimator takes NV12 input only. The
// destination planes take the luma and the chroma rows separately, so a pitched NVOFA buffer can be the target.
RtxResult launchP010ToNv12(const nv_cuda::NvCudaDriver& cuda,
                           uint64_t src_y, uint64_t src_uv, uint64_t dst_y, uint64_t dst_uv,
                           uint32_t src_pitch, uint32_t dst_pitch, uint32_t width, uint32_t height,
                           void* stream) {
    if (src_y == 0 || src_uv == 0 || dst_y == 0 || dst_uv == 0 || src_pitch < width * 2u ||
        dst_pitch < width || width == 0 || height == 0) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!ensureLoaded(cuda)) return RTX_ERR_NGX;
    if (!bindPrimaryContext(cuda)) return RTX_ERR_INTERNAL;
    if (!ensureInterpModule(cuda)) return RTX_ERR_NGX;
    if (g_p010_to_nv12_kernel == nullptr) {
        g_error = "kernel rtx_p010_to_nv12 is missing from the NVOFA warp PTX";
        return RTX_ERR_NGX;
    }
    unsigned long long p_sy = src_y, p_suv = src_uv, p_dy = dst_y, p_duv = dst_uv;
    unsigned int p_sp = src_pitch, p_dp = dst_pitch, p_w = width, p_h = height;
    void* args[] = {&p_sy, &p_suv, &p_dy, &p_duv, &p_sp, &p_dp, &p_w, &p_h};
    const unsigned gx = (width + 15u) / 16u;
    const unsigned gy = (height + height / 2u + 15u) / 16u;
    return launchChecked(cuda, g_p010_to_nv12_kernel, "rtx_p010_to_nv12", gx, gy, 16, 16, stream, args);
}

// 10-bit counterpart of launchNvofWarpNv12: blends two P010 frames along the optical flow. The pitch is in bytes.
RtxResult launchNvofWarpP010(
    const nv_cuda::NvCudaDriver& cuda,
    uint64_t prev_y, uint64_t prev_uv, uint64_t curr_y, uint64_t curr_uv,
    uint64_t fwd_flow, uint64_t bwd_flow, uint32_t pitch, uint32_t width, uint32_t height,
    uint32_t grid_width, uint32_t grid_height, uint32_t flow_stride_bytes,
    uint32_t bwd_flow_stride_bytes, uint64_t cost_buffer, uint32_t cost_stride_bytes,
    float alpha, uint64_t out_y, uint64_t out_uv, void* stream) {
    if (prev_y == 0 || prev_uv == 0 || curr_y == 0 || curr_uv == 0 || out_y == 0 || out_uv == 0 ||
        pitch < width * 2u || (pitch & 1u) != 0u || width == 0 || height == 0) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!ensureLoaded(cuda)) return RTX_ERR_NGX;
    if (!bindPrimaryContext(cuda)) return RTX_ERR_INTERNAL;
    if (!ensureInterpModule(cuda)) return RTX_ERR_NGX;
    if (g_p010_warp_kernel == nullptr) {
        g_error = "kernel rtx_nvof_warp_p010 is missing from the NVOFA warp PTX";
        return RTX_ERR_NGX;
    }
    unsigned long long p_py = prev_y, p_puv = prev_uv, p_cy = curr_y, p_cuv = curr_uv;
    unsigned long long p_fwd = fwd_flow, p_bwd = bwd_flow, p_oy = out_y, p_ouv = out_uv;
    int p_pitch = static_cast<int>(pitch / 2u);  // 16-bit samples
    int p_w = static_cast<int>(width), p_h = static_cast<int>(height);
    int p_gw = static_cast<int>(grid_width ? grid_width : (width + 3u) / 4u);
    int p_gh = static_cast<int>(grid_height ? grid_height : (height + 3u) / 4u);
    int p_fse = static_cast<int>((flow_stride_bytes ? flow_stride_bytes
                                                    : static_cast<uint32_t>(p_gw) * 4u) / 4u);
    int p_bfse = static_cast<int>((bwd_flow_stride_bytes ? bwd_flow_stride_bytes
                                                        : static_cast<uint32_t>(p_gw) * 4u) / 4u);
    unsigned long long p_cost = cost_buffer;
    int p_cstride = static_cast<int>(cost_stride_bytes ? cost_stride_bytes
                                                       : static_cast<uint32_t>(p_gw));
    float p_alpha = alpha;
    void* args[] = {&p_py, &p_puv, &p_cy, &p_cuv, &p_fwd, &p_bwd, &p_pitch, &p_pitch, &p_w, &p_h,
                    &p_gw, &p_gh, &p_fse, &p_alpha, &p_oy, &p_ouv, &p_cost, &p_cstride, &p_bfse};
    const unsigned gx = (width + 15u) / 16u;
    const unsigned gy = (height + 15u) / 16u;
    return launchChecked(cuda, g_p010_warp_kernel, "rtx_nvof_warp_p010", gx, gy, 16, 16, stream, args);
}

}  // namespace rtx_ngx

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_pack_available(void) {
    // Parameterless C ABI entry: it has no Bridge handle, so it resolves a local driver table
    // for the call and leaves nvcuda.dll loaded for the process (unchanged boundary behaviour).
    nv_cuda::NvCudaDriver cuda;
    cuda.load();
    std::lock_guard<std::mutex> lock(g_mutex);
    return ensureLoaded(cuda) ? RTX_OK : RTX_ERR_NGX;
}

RTX_SHIM_API RtxResult RTX_SHIM_CALL rtx_ngx_pack_launch(
    const RtxNgxPackSurfaces* surfaces, const RtxNgxPackConfig* config, uint64_t cuda_stream) {
    if (surfaces == nullptr || config == nullptr || surfaces->input_surface == 0 ||
        surfaces->y_plane == 0 || surfaces->uv_plane == 0 ||
        config->width <= 0 || config->height <= 0 ||
        (config->width & 1) != 0 || (config->height & 1) != 0) {
        return RTX_ERR_INVALID_ARGUMENT;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    // Parameterless C ABI entry: it has no Bridge handle, so it resolves a local driver table
    // for the call and leaves nvcuda.dll loaded for the process (unchanged boundary behaviour).
    nv_cuda::NvCudaDriver cuda;
    cuda.load();
    if (!ensureLoaded(cuda)) return RTX_ERR_NGX;
    if (!bindPrimaryContext(cuda)) return RTX_ERR_INTERNAL;
    unsigned long long surface = surfaces->input_surface, y_plane = surfaces->y_plane, uv_plane = surfaces->uv_plane;
    int width = config->width, height = config->height;
    int y_pitch = static_cast<int>(surfaces->y_pitch_samples);
    int uv_pitch = static_cast<int>(surfaces->uv_pitch_samples);
    int input_is_pq = (config->input_is_pq != 0) ? 1 : 0;
    void* args[] = {&surface, &y_plane, &uv_plane, &width, &height, &y_pitch, &uv_pitch, &input_is_pq};
    const unsigned gx = (static_cast<unsigned>(width) / 2u + 15u) / 16u;
    const unsigned gy = (static_cast<unsigned>(height) / 2u + 15u) / 16u;
    return launchChecked(cuda, g_kernel, "rtx_rgba16f_to_p010_bt2020nc", gx, gy, 16, 16,
                         reinterpret_cast<void*>(static_cast<uintptr_t>(cuda_stream)), args);
}

RTX_SHIM_API const char* RTX_SHIM_CALL rtx_ngx_pack_last_error(void) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return threadLocalErrorCopy(g_error);
}
