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

constexpr const char kNvofWarpPtx[] =
    ".version 7.5\n"
    ".target sm_75\n"
    ".address_size 64\n"
    ".visible .entry rtx_nvof_warp_nv12(\n"
    "    .param .u64 prev_ptr,\n"
    "    .param .u64 curr_ptr,\n"
    "    .param .u64 fwd_flow_ptr,\n"
    "    .param .u64 bwd_flow_ptr,\n"
    "    .param .u64 cost_ptr,\n"
    "    .param .u32 pitch,\n"
    "    .param .u32 width,\n"
    "    .param .u32 height,\n"
    "    .param .u32 grid_width,\n"
    "    .param .u32 grid_height,\n"
    "    .param .u32 flow_stride_bytes,\n"
    "    .param .u32 cost_stride_bytes,\n"
    "    .param .f32 alpha,\n"
    "    .param .u64 out_ptr\n"
    ")\n"
    "{\n"
    "    .reg .pred %p<10>;\n"
    "    .reg .b32 %r<44>;\n"
    "    .reg .b64 %rd<26>;\n"
    "    .reg .f32 %f<26>;\n"
    "    ld.param.u32 %r1, [pitch];\n"
    "    ld.param.u32 %r2, [width];\n"
    "    ld.param.u32 %r3, [height];\n"
    "    ld.param.u32 %r4, [grid_width];\n"
    "    ld.param.u32 %r5, [grid_height];\n"
    "    ld.param.u32 %r36, [flow_stride_bytes];\n"
    "    ld.param.u32 %r37, [cost_stride_bytes];\n"
    "    ld.param.f32 %f1, [alpha];\n"
    "    ld.param.u64 %rd1, [prev_ptr];\n"
    "    ld.param.u64 %rd2, [curr_ptr];\n"
    "    ld.param.u64 %rd3, [fwd_flow_ptr];\n"
    "    ld.param.u64 %rd5, [cost_ptr];\n"
    "    ld.param.u64 %rd6, [out_ptr];\n"
    "    mov.u32 %r6, %ctaid.x;\n"
    "    mov.u32 %r7, %ntid.x;\n"
    "    mov.u32 %r8, %tid.x;\n"
    "    mad.lo.u32 %r9, %r6, %r7, %r8;\n"
    "    mov.u32 %r10, %ctaid.y;\n"
    "    mov.u32 %r11, %ntid.y;\n"
    "    mov.u32 %r12, %tid.y;\n"
    "    mad.lo.u32 %r13, %r10, %r11, %r12;\n"
    "    shr.u32 %r14, %r3, 1;\n"
    "    add.u32 %r15, %r3, %r14;\n"
    "    setp.ge.u32 %p1, %r9, %r2;\n"
    "    @%p1 bra L_WARP_DONE;\n"
    "    setp.ge.u32 %p2, %r13, %r15;\n"
    "    @%p2 bra L_WARP_DONE;\n"
    "    mul.wide.u32 %rd7, %r13, %r1;\n"
    "    cvt.u64.u32 %rd8, %r9;\n"
    "    add.u64 %rd9, %rd7, %rd8;\n"
    "    add.u64 %rd10, %rd6, %rd9;\n"
    "    add.u64 %rd11, %rd1, %rd9;\n"
    "    add.u64 %rd12, %rd2, %rd9;\n"
    "    sub.f32 %f8, 0f3F800000, %f1;\n"
    "    setp.eq.u64 %p6, %rd3, 0;\n"
    "    @%p6 bra L_LINEAR_BLEND;\n"
    "    setp.lt.u32 %p3, %r13, %r3;\n"
    "    @!%p3 bra L_UV_GRID;\n"
    "    mov.u32 %r19, %r13;\n"
    "    shr.u32 %r16, %r9, 2;\n"
    "    shr.u32 %r17, %r13, 2;\n"
    "    bra L_CLAMP_GRID;\n"
    "L_UV_GRID:\n"
    "    sub.u32 %r18, %r13, %r3;\n"
    "    shl.b32 %r19, %r18, 1;\n"
    "    shr.u32 %r16, %r9, 2;\n"
    "    shr.u32 %r17, %r19, 2;\n"
    "L_CLAMP_GRID:\n"
    "    sub.u32 %r20, %r4, 1;\n"
    "    min.u32 %r16, %r16, %r20;\n"
    "    sub.u32 %r21, %r5, 1;\n"
    "    min.u32 %r17, %r17, %r21;\n"
    "    add.u32 %r38, %r17, 1;\n"
    "    min.u32 %r38, %r38, %r21;\n"
    "    setp.eq.u64 %p4, %rd5, 0;\n"
    "    @%p4 bra L_WARP_FLOW;\n"
    "    mad.lo.u32 %r22, %r17, %r37, %r16;\n"
    "    cvt.u64.u32 %rd13, %r22;\n"
    "    add.u64 %rd14, %rd5, %rd13;\n"
    "    ld.global.u8 %r23, [%rd14];\n"
    "    setp.gt.u32 %p5, %r23, 140;\n"
    "    @%p5 bra L_LINEAR_BLEND;\n"
    "L_WARP_FLOW:\n"
    "    shl.b32 %r24, %r16, 2;\n"
    "    mad.lo.u32 %r39, %r17, %r36, %r24;\n"
    "    cvt.u64.u32 %rd15, %r39;\n"
    "    add.u64 %rd16, %rd3, %rd15;\n"
    "    ld.global.s16 %r25, [%rd16];\n"
    "    ld.global.s16 %r26, [%rd16+2];\n"
    "    mad.lo.u32 %r40, %r38, %r36, %r24;\n"
    "    cvt.u64.u32 %rd22, %r40;\n"
    "    add.u64 %rd23, %rd3, %rd22;\n"
    "    ld.global.s16 %r30, [%rd23];\n"
    "    ld.global.s16 %r31, [%rd23+2];\n"
    "    and.b32 %r41, %r19, 3;\n"
    "    cvt.rn.f32.u32 %f19, %r41;\n"
    "    mul.f32 %f19, %f19, 0f3E800000;\n"
    "    sub.f32 %f20, 0f3F800000, %f19;\n"
    "    cvt.rn.f32.s32 %f2, %r25;\n"
    "    cvt.rn.f32.s32 %f17, %r30;\n"
    "    mul.f32 %f2, %f2, %f20;\n"
    "    mad.rn.f32 %f2, %f17, %f19, %f2;\n"
    "    mul.f32 %f2, %f2, 0f3D000000;\n"
    "    cvt.rn.f32.s32 %f3, %r26;\n"
    "    cvt.rn.f32.s32 %f18, %r31;\n"
    "    mul.f32 %f3, %f3, %f20;\n"
    "    mad.rn.f32 %f3, %f18, %f19, %f3;\n"
    "    mul.f32 %f3, %f3, 0f3D000000;\n"
    "    @!%p3 mul.f32 %f3, %f3, 0f3F000000;\n"
    "    cvt.rn.f32.u32 %f4, %r9;\n"
    "    cvt.rn.f32.u32 %f5, %r13;\n"
    "    mul.f32 %f6, %f2, %f1;\n"
    "    mul.f32 %f7, %f3, %f1;\n"
    "    mul.f32 %f9, %f2, %f8;\n"
    "    mul.f32 %f10, %f3, %f8;\n"
    "    sub.f32 %f11, %f4, %f6;\n"
    "    sub.f32 %f12, %f5, %f7;\n"
    "    add.f32 %f13, %f4, %f9;\n"
    "    add.f32 %f14, %f5, %f10;\n"
    "    sub.u32 %r20, %r2, 1;\n"
    "    selp.s32 %r32, 0, %r3, %p3;\n"
    "    sub.u32 %r33, %r3, 1;\n"
    "    sub.u32 %r21, %r15, 1;\n"
    "    selp.s32 %r34, %r33, %r21, %p3;\n"
    "    and.b32 %r35, %r9, 1;\n"
    "    cvt.rni.s32.f32 %r27, %f11;\n"
    "    max.s32 %r27, %r27, 0;\n"
    "    min.s32 %r27, %r27, %r20;\n"
    "    @!%p3 and.b32 %r27, %r27, -2;\n"
    "    @!%p3 or.b32 %r27, %r27, %r35;\n"
    "    cvt.rni.s32.f32 %r28, %f12;\n"
    "    max.s32 %r28, %r28, %r32;\n"
    "    min.s32 %r28, %r28, %r34;\n"
    "    mul.wide.u32 %rd17, %r28, %r1;\n"
    "    cvt.u64.u32 %rd18, %r27;\n"
    "    add.u64 %rd19, %rd17, %rd18;\n"
    "    add.u64 %rd20, %rd1, %rd19;\n"
    "    ld.global.u8 %r25, [%rd20];\n"
    "    cvt.rni.s32.f32 %r27, %f13;\n"
    "    max.s32 %r27, %r27, 0;\n"
    "    min.s32 %r27, %r27, %r20;\n"
    "    @!%p3 and.b32 %r27, %r27, -2;\n"
    "    @!%p3 or.b32 %r27, %r27, %r35;\n"
    "    cvt.rni.s32.f32 %r28, %f14;\n"
    "    max.s32 %r28, %r28, %r32;\n"
    "    min.s32 %r28, %r28, %r34;\n"
    "    mul.wide.u32 %rd17, %r28, %r1;\n"
    "    cvt.u64.u32 %rd18, %r27;\n"
    "    add.u64 %rd19, %rd17, %rd18;\n"
    "    add.u64 %rd21, %rd2, %rd19;\n"
    "    ld.global.u8 %r26, [%rd21];\n"
    "    cvt.rn.f32.u32 %f15, %r25;\n"
    "    cvt.rn.f32.u32 %f16, %r26;\n"
    "    mul.f32 %f15, %f15, %f8;\n"
    "    mad.rn.f32 %f15, %f16, %f1, %f15;\n"
    "    cvt.rni.u32.f32 %r23, %f15;\n"
    "    st.global.u8 [%rd10], %r23;\n"
    "    bra L_WARP_DONE;\n"
    "L_LINEAR_BLEND:\n"
    "    ld.global.u8 %r25, [%rd11];\n"
    "    ld.global.u8 %r26, [%rd12];\n"
    "    cvt.rn.f32.u32 %f15, %r25;\n"
    "    cvt.rn.f32.u32 %f16, %r26;\n"
    "    mul.f32 %f15, %f15, %f8;\n"
    "    mad.rn.f32 %f15, %f16, %f1, %f15;\n"
    "    cvt.rni.u32.f32 %r23, %f15;\n"
    "    st.global.u8 [%rd10], %r23;\n"
    "L_WARP_DONE:\n"
    "    ret;\n"
    "}\n"
    ".visible .entry rtx_p010_to_nv12(\n"
    "    .param .u64 src_y,\n"
    "    .param .u64 src_uv,\n"
    "    .param .u64 dst_y,\n"
    "    .param .u64 dst_uv,\n"
    "    .param .u32 src_pitch,\n"
    "    .param .u32 dst_pitch,\n"
    "    .param .u32 width,\n"
    "    .param .u32 height\n"
    ")\n"
    "{\n"
    "    .reg .pred %p<4>;\n"
    "    .reg .b16 %rs<2>;\n"
    "    .reg .b32 %r<18>;\n"
    "    .reg .b64 %rd<12>;\n"
    "    ld.param.u64 %rd1, [src_y];\n"
    "    ld.param.u64 %rd2, [src_uv];\n"
    "    ld.param.u64 %rd3, [dst_y];\n"
    "    ld.param.u64 %rd4, [dst_uv];\n"
    "    ld.param.u32 %r1, [src_pitch];\n"
    "    ld.param.u32 %r2, [dst_pitch];\n"
    "    ld.param.u32 %r3, [width];\n"
    "    ld.param.u32 %r4, [height];\n"
    "    mov.u32 %r5, %ctaid.x;\n"
    "    mov.u32 %r6, %ntid.x;\n"
    "    mov.u32 %r7, %tid.x;\n"
    "    mad.lo.u32 %r8, %r5, %r6, %r7;\n"
    "    mov.u32 %r9, %ctaid.y;\n"
    "    mov.u32 %r10, %ntid.y;\n"
    "    mov.u32 %r11, %tid.y;\n"
    "    mad.lo.u32 %r12, %r9, %r10, %r11;\n"
    "    setp.ge.u32 %p1, %r8, %r3;\n"
    "    @%p1 bra L_CONV_DONE;\n"
    "    shr.u32 %r13, %r4, 1;\n"
    "    add.u32 %r14, %r4, %r13;\n"
    "    setp.ge.u32 %p2, %r12, %r14;\n"
    "    @%p2 bra L_CONV_DONE;\n"
    "    setp.lt.u32 %p3, %r12, %r4;\n"
    "    mov.u64 %rd5, %rd1;\n"
    "    mov.u64 %rd6, %rd3;\n"
    "    mov.u32 %r15, %r12;\n"
    "    @%p3 bra L_CONV_ROW;\n"
    "    sub.u32 %r15, %r12, %r4;\n"
    "    mov.u64 %rd5, %rd2;\n"
    "    mov.u64 %rd6, %rd4;\n"
    "L_CONV_ROW:\n"
    "    mul.wide.u32 %rd7, %r15, %r1;\n"
    "    shl.b32 %r16, %r8, 1;\n"
    "    cvt.u64.u32 %rd8, %r16;\n"
    "    add.u64 %rd9, %rd5, %rd7;\n"
    "    add.u64 %rd9, %rd9, %rd8;\n"
    "    ld.global.u16 %rs1, [%rd9];\n"
    "    cvt.u32.u16 %r16, %rs1;\n"
    "    shr.u32 %r16, %r16, 8;\n"
    "    mul.wide.u32 %rd7, %r15, %r2;\n"
    "    cvt.u64.u32 %rd8, %r8;\n"
    "    add.u64 %rd10, %rd6, %rd7;\n"
    "    add.u64 %rd10, %rd10, %rd8;\n"
    "    st.global.u8 [%rd10], %r16;\n"
    "L_CONV_DONE:\n"
    "    ret;\n"
    "}\n"
    ".visible .entry rtx_nvof_warp_p010(\n"
    "    .param .u64 rtx_nvof_warp_p010_param_0,\n"
    "    .param .u64 rtx_nvof_warp_p010_param_1,\n"
    "    .param .u64 rtx_nvof_warp_p010_param_2,\n"
    "    .param .u64 rtx_nvof_warp_p010_param_3,\n"
    "    .param .u64 rtx_nvof_warp_p010_param_4,\n"
    "    .param .u64 rtx_nvof_warp_p010_param_5,\n"
    "    .param .u32 rtx_nvof_warp_p010_param_6,\n"
    "    .param .u32 rtx_nvof_warp_p010_param_7,\n"
    "    .param .u32 rtx_nvof_warp_p010_param_8,\n"
    "    .param .u32 rtx_nvof_warp_p010_param_9,\n"
    "    .param .u32 rtx_nvof_warp_p010_param_10,\n"
    "    .param .u32 rtx_nvof_warp_p010_param_11,\n"
    "    .param .u32 rtx_nvof_warp_p010_param_12,\n"
    "    .param .f32 rtx_nvof_warp_p010_param_13,\n"
    "    .param .u64 rtx_nvof_warp_p010_param_14,\n"
    "    .param .u64 rtx_nvof_warp_p010_param_15,\n"
    "    .param .u64 rtx_nvof_warp_p010_param_16,\n"
    "    .param .u32 rtx_nvof_warp_p010_param_17\n"
    ")\n"
    "{\n"
    "    .reg .pred     %p<18>;\n"
    "    .reg .b16     %rs<32>;\n"
    "    .reg .f32     %f<96>;\n"
    "    .reg .b32     %r<86>;\n"
    "    .reg .b64     %rd<40>;\n"
    "\n"
    "\n"
    "    ld.param.u64     %rd1, [rtx_nvof_warp_p010_param_0];\n"
    "    ld.param.u64     %rd2, [rtx_nvof_warp_p010_param_1];\n"
    "    ld.param.u64     %rd3, [rtx_nvof_warp_p010_param_2];\n"
    "    ld.param.u64     %rd4, [rtx_nvof_warp_p010_param_3];\n"
    "    ld.param.u64     %rd5, [rtx_nvof_warp_p010_param_4];\n"
    "    ld.param.u64     %rd6, [rtx_nvof_warp_p010_param_5];\n"
    "    ld.param.u32     %r7, [rtx_nvof_warp_p010_param_6];\n"
    "    ld.param.u32     %r8, [rtx_nvof_warp_p010_param_7];\n"
    "    ld.param.u32     %r9, [rtx_nvof_warp_p010_param_8];\n"
    "    ld.param.u32     %r10, [rtx_nvof_warp_p010_param_9];\n"
    "    ld.param.u32     %r11, [rtx_nvof_warp_p010_param_10];\n"
    "    ld.param.u32     %r12, [rtx_nvof_warp_p010_param_11];\n"
    "    ld.param.u32     %r13, [rtx_nvof_warp_p010_param_12];\n"
    "    ld.param.f32     %f16, [rtx_nvof_warp_p010_param_13];\n"
    "    ld.param.u64     %rd7, [rtx_nvof_warp_p010_param_14];\n"
    "    ld.param.u64     %rd8, [rtx_nvof_warp_p010_param_15];\n"
    "    ld.param.u64     %rd32, [rtx_nvof_warp_p010_param_16];\n"
    "    ld.param.u32     %r76, [rtx_nvof_warp_p010_param_17];\n"
    "    mov.u32     %r14, %ntid.x;\n"
    "    mov.u32     %r15, %ctaid.x;\n"
    "    mov.u32     %r16, %tid.x;\n"
    "    mad.lo.s32     %r1, %r15, %r14, %r16;\n"
    "    mov.u32     %r17, %ntid.y;\n"
    "    mov.u32     %r18, %ctaid.y;\n"
    "    mov.u32     %r19, %tid.y;\n"
    "    mad.lo.s32     %r2, %r18, %r17, %r19;\n"
    "    setp.ge.s32     %p1, %r1, %r9;\n"
    "    setp.ge.s32     %p2, %r2, %r10;\n"
    "    or.pred      %p3, %p1, %p2;\n"
    "    @%p3 bra     $L__BB4_6;\n"
    "\n"
    "    setp.ne.s64     %p4, %rd5, 0;\n"
    "    setp.ne.s64     %p5, %rd6, 0;\n"
    "    and.pred      %p6, %p4, %p5;\n"
    "    setp.gt.s32     %p7, %r11, 0;\n"
    "    and.pred      %p8, %p6, %p7;\n"
    "    setp.gt.s32     %p9, %r12, 0;\n"
    "    and.pred      %p10, %p8, %p9;\n"
    "    @%p10 bra     $L__BB4_3;\n"
    "    bra.uni     $L__BB4_2;\n"
    "\n"
    "$L__BB4_3:\n"
    "    cvt.rn.f32.s32     %f21, %r11;\n"
    "    cvt.rn.f32.s32     %f22, %r9;\n"
    "    div.approx.ftz.f32     %f23, %f21, %f22;\n"
    "    cvt.rn.f32.s32     %f24, %r10;\n"
    "    cvt.rn.f32.s32     %f25, %r12;\n"
    "    div.approx.ftz.f32     %f26, %f25, %f24;\n"
    "    cvt.rn.f32.s32     %f75, %r1;\n"
    "    mul.ftz.f32     %f27, %f23, %f75;\n"
    "    cvt.rzi.ftz.s32.f32     %r20, %f27;\n"
    "    add.s32     %r21, %r11, -1;\n"
    "    min.s32     %r22, %r21, %r20;\n"
    "    max.s32     %r23, %r22, 0;\n"
    "    cvt.rn.f32.s32     %f74, %r2;\n"
    "    mul.ftz.f32     %f28, %f26, %f74;\n"
    "    cvt.rzi.ftz.s32.f32     %r24, %f28;\n"
    "    add.s32     %r25, %r12, -1;\n"
    "    min.s32     %r26, %r25, %r24;\n"
    "    max.s32     %r27, %r26, 0;\n"
    "    setp.gt.s32     %p11, %r13, 0;\n"
    "    selp.b32     %r28, %r13, %r11, %p11;\n"
    "    mad.lo.s32     %r29, %r27, %r28, %r23;\n"
    "    cvta.to.global.u64     %rd9, %rd5;\n"
    "    mul.wide.s32     %rd10, %r29, 4;\n"
    "    add.s64     %rd11, %rd9, %rd10;\n"
    "    ld.global.nc.v2.u16     {%rs1, %rs2}, [%rd11];\n"
    "    cvta.to.global.u64     %rd12, %rd6;\n"
    "    add.s64     %rd13, %rd12, %rd10;\n"
    "    ld.global.nc.v2.u16     {%rs5, %rs6}, [%rd13];\n"
    // Occlusion guard, as in the NV12 kernel: a grid cell whose match cost is high has no
    // trustworthy vector, so both samples stay at the pixel itself instead of warping to a
    // wrong side of the edge (the block tearing at occlusions).
    "    setp.ne.s64     %p17, %rd32, 0;\n"
    "    mad.lo.s32     %r75, %r27, %r76, %r23;\n"
    "    cvt.s64.s32     %rd33, %r75;\n"
    "    add.s64     %rd33, %rd32, %rd33;\n"
    "    @%p17 ld.global.u8     %r77, [%rd33];\n"
    "    setp.gt.and.u32     %p0, %r77, 140, %p17;\n"
    "    shl.b32     %r30, %r11, 2;\n"
    "    cvt.rn.f32.s32     %f29, %r30;\n"
    "    div.approx.ftz.f32     %f30, %f22, %f29;\n"
    "    shl.b32     %r31, %r12, 2;\n"
    "    cvt.rn.f32.s32     %f31, %r31;\n"
    "    div.approx.ftz.f32     %f32, %f24, %f31;\n"
    "    cvt.rn.f32.s16     %f33, %rs1;\n"
    "    mul.ftz.f32     %f34, %f33, 0f3D000000;\n"
    "    mul.ftz.f32     %f76, %f30, %f34;\n"
    "    cvt.rn.f32.s16     %f35, %rs2;\n"
    "    mul.ftz.f32     %f36, %f35, 0f3D000000;\n"
    "    mul.ftz.f32     %f77, %f36, %f32;\n"
    "    cvt.rn.f32.s16     %f37, %rs5;\n"
    "    mul.ftz.f32     %f38, %f37, 0f3D000000;\n"
    "    mul.ftz.f32     %f78, %f30, %f38;\n"
    "    cvt.rn.f32.s16     %f39, %rs6;\n"
    "    mul.ftz.f32     %f40, %f39, 0f3D000000;\n"
    "    mul.ftz.f32     %f79, %f32, %f40;\n"
    // The cost guard must run after the displacements exist: a cell whose match cost is high has
    // no trustworthy vector, so both samples stay at the pixel itself.
    "    @%p0 mov.f32     %f76, 0f00000000;\n"
    "    @%p0 mov.f32     %f77, 0f00000000;\n"
    "    @%p0 mov.f32     %f78, 0f00000000;\n"
    "    @%p0 mov.f32     %f79, 0f00000000;\n"
    "    bra.uni     $L__BB4_4;\n"
    "\n"
    "$L__BB4_2:\n"
    "    cvt.rn.f32.s32     %f75, %r1;\n"
    "    cvt.rn.f32.s32     %f74, %r2;\n"
    "    mov.f32     %f76, 0f00000000;\n"
    "    mov.f32     %f77, %f76;\n"
    "    mov.f32     %f78, %f76;\n"
    "    mov.f32     %f79, %f76;\n"
    "\n"
    "$L__BB4_4:\n"
    "    mul.ftz.f32     %f41, %f76, %f16;\n"
    "    sub.ftz.f32     %f42, %f75, %f41;\n"
    "    add.ftz.f32     %f43, %f42, 0f3F000000;\n"
    "    cvt.rzi.ftz.s32.f32     %r32, %f43;\n"
    "    add.s32     %r33, %r9, -1;\n"
    "    min.s32     %r34, %r33, %r32;\n"
    "    max.s32     %r3, %r34, 0;\n"
    "    mul.ftz.f32     %f44, %f77, %f16;\n"
    "    sub.ftz.f32     %f45, %f74, %f44;\n"
    "    add.ftz.f32     %f46, %f45, 0f3F000000;\n"
    "    cvt.rzi.ftz.s32.f32     %r35, %f46;\n"
    "    add.s32     %r36, %r10, -1;\n"
    "    min.s32     %r37, %r36, %r35;\n"
    "    max.s32     %r4, %r37, 0;\n"
    "    mov.f32     %f47, 0f3F800000;\n"
    "    sub.ftz.f32     %f15, %f47, %f16;\n"
    "    mul.ftz.f32     %f48, %f15, %f78;\n"
    "    add.ftz.f32     %f49, %f75, %f48;\n"
    "    add.ftz.f32     %f50, %f49, 0f3F000000;\n"
    "    cvt.rzi.ftz.s32.f32     %r38, %f50;\n"
    "    min.s32     %r39, %r33, %r38;\n"
    "    max.s32     %r5, %r39, 0;\n"
    "    mul.ftz.f32     %f51, %f15, %f79;\n"
    "    add.ftz.f32     %f52, %f74, %f51;\n"
    "    add.ftz.f32     %f53, %f52, 0f3F000000;\n"
    "    cvt.rzi.ftz.s32.f32     %r40, %f53;\n"
    "    min.s32     %r41, %r36, %r40;\n"
    "    max.s32     %r6, %r41, 0;\n"
    "    mad.lo.s32     %r42, %r4, %r7, %r3;\n"
    "    cvta.to.global.u64     %rd14, %rd1;\n"
    "    mul.wide.s32     %rd15, %r42, 2;\n"
    "    add.s64     %rd16, %rd14, %rd15;\n"
    "    ld.global.nc.u16     %rs9, [%rd16];\n"
    "    shr.u16     %rs10, %rs9, 6;\n"
    "    cvt.rn.f32.u16     %f54, %rs10;\n"
    "    mad.lo.s32     %r43, %r6, %r7, %r5;\n"
    "    cvta.to.global.u64     %rd17, %rd3;\n"
    "    mul.wide.s32     %rd18, %r43, 2;\n"
    "    add.s64     %rd19, %rd17, %rd18;\n"
    "    ld.global.nc.u16     %rs11, [%rd19];\n"
    "    shr.u16     %rs12, %rs11, 6;\n"
    "    cvt.rn.f32.u16     %f55, %rs12;\n"
    // A cell whose two warped samples disagree beyond what a real motion blur explains is an
    // occlusion even when the match cost stays low. Ramp an occlusion weight from the
    // disagreement (and the cost guard), then fade continuously between the motion-compensated
    // blend and a plain crossfade at the pixel: no frame is picked, so the weight never jumps
    // at alpha = 0.5 and identical frames stay identical.
    "    sub.ftz.f32     %f33, %f54, %f55;\n"
    "    abs.ftz.f32     %f33, %f33;\n"
    "    add.ftz.f32     %f33, %f33, 0fC2800000;\n"
    "    mul.ftz.f32     %f33, %f33, 0f3C000000;\n"
    "    max.ftz.f32     %f33, %f33, 0f00000000;\n"
    "    min.ftz.f32     %f33, %f33, 0f3F800000;\n"
    "    @%p0 mov.f32     %f33, 0f3F800000;\n"
    "    mad.lo.s32     %r80, %r2, %r7, %r1;\n"
    "    mul.wide.s32     %rd33, %r80, 2;\n"
    "    add.s64     %rd34, %rd14, %rd33;\n"
    "    ld.global.nc.u16     %rs27, [%rd34];\n"
    "    shr.u16     %rs28, %rs27, 6;\n"
    "    cvt.rn.f32.u16     %f35, %rs28;\n"
    "    add.s64     %rd35, %rd17, %rd33;\n"
    "    ld.global.nc.u16     %rs29, [%rd35];\n"
    "    shr.u16     %rs30, %rs29, 6;\n"
    "    cvt.rn.f32.u16     %f36, %rs30;\n"
    "    mul.ftz.f32     %f34, %f55, %f16;\n"
    "    fma.rn.ftz.f32     %f34, %f15, %f54, %f34;\n"
    "    mul.ftz.f32     %f37, %f36, %f16;\n"
    "    fma.rn.ftz.f32     %f37, %f15, %f35, %f37;\n"
    "    sub.ftz.f32     %f38, %f37, %f34;\n"
    "    fma.rn.ftz.f32     %f57, %f33, %f38, %f34;\n"
    "    add.ftz.f32     %f58, %f57, 0f3F000000;\n"
    "    mov.f32     %f59, 0f00000000;\n"
    "    max.ftz.f32     %f60, %f59, %f58;\n"
    "    cvt.rzi.ftz.u32.f32     %r44, %f60;\n"
    "    min.u32     %r45, %r44, 1023;\n"
    "    cvt.u16.u32     %rs13, %r45;\n"
    "    shl.b16     %rs14, %rs13, 6;\n"
    "    mad.lo.s32     %r46, %r2, %r7, %r1;\n"
    "    cvta.to.global.u64     %rd20, %rd7;\n"
    "    mul.wide.s32     %rd21, %r46, 2;\n"
    "    add.s64     %rd22, %rd20, %rd21;\n"
    "    st.global.u16     [%rd22], %rs14;\n"
    "    and.b32      %r47, %r2, 1;\n"
    "    setp.eq.b32     %p12, %r47, 1;\n"
    "    and.b32      %r48, %r1, 1;\n"
    "    setp.eq.b32     %p13, %r48, 1;\n"
    "    or.pred      %p14, %p13, %p12;\n"
    "    mov.pred     %p15, 0;\n"
    "    xor.pred      %p16, %p14, %p15;\n"
    "    @%p16 bra     $L__BB4_6;\n"
    "\n"
    "    shr.s32     %r73, %r2, 1;\n"
    "    mad.lo.s32     %r74, %r73, %r8, %r1;\n"
    "    shr.s32     %r49, %r9, 1;\n"
    "    add.s32     %r50, %r49, -1;\n"
    "    shr.u32     %r51, %r3, 1;\n"
    "    min.s32     %r52, %r50, %r51;\n"
    "    max.s32     %r53, %r52, 0;\n"
    "    shr.s32     %r54, %r10, 1;\n"
    "    add.s32     %r55, %r54, -1;\n"
    "    shr.u32     %r56, %r4, 1;\n"
    "    min.s32     %r57, %r55, %r56;\n"
    "    max.s32     %r58, %r57, 0;\n"
    "    shr.u32     %r59, %r5, 1;\n"
    "    min.s32     %r60, %r50, %r59;\n"
    "    max.s32     %r61, %r60, 0;\n"
    "    shr.u32     %r62, %r6, 1;\n"
    "    min.s32     %r63, %r55, %r62;\n"
    "    max.s32     %r64, %r63, 0;\n"
    "    shl.b32     %r65, %r53, 1;\n"
    "    mad.lo.s32     %r66, %r58, %r8, %r65;\n"
    "    cvta.to.global.u64     %rd23, %rd2;\n"
    "    mul.wide.s32     %rd24, %r66, 2;\n"
    "    add.s64     %rd25, %rd23, %rd24;\n"
    "    ld.global.nc.u16     %rs15, [%rd25];\n"
    "    shr.u16     %rs16, %rs15, 6;\n"
    "    cvt.rn.f32.u16     %f61, %rs16;\n"
    "    shl.b32     %r67, %r61, 1;\n"
    "    mad.lo.s32     %r68, %r64, %r8, %r67;\n"
    "    cvta.to.global.u64     %rd26, %rd4;\n"
    "    mul.wide.s32     %rd27, %r68, 2;\n"
    "    add.s64     %rd28, %rd26, %rd27;\n"
    "    ld.global.nc.u16     %rs17, [%rd28];\n"
    "    shr.u16     %rs18, %rs17, 6;\n"
    "    cvt.rn.f32.u16     %f62, %rs18;\n"
    "    mul.ftz.f32     %f64, %f62, %f16;\n"
    "    fma.rn.ftz.f32     %f64, %f15, %f61, %f64;\n"
    "    ld.global.nc.u16     %rs19, [%rd25+2];\n"
    "    shr.u16     %rs20, %rs19, 6;\n"
    "    cvt.rn.f32.u16     %f65, %rs20;\n"
    "    ld.global.nc.u16     %rs21, [%rd28+2];\n"
    "    shr.u16     %rs22, %rs21, 6;\n"
    "    cvt.rn.f32.u16     %f66, %rs22;\n"
    "    mul.ftz.f32     %f68, %f66, %f16;\n"
    "    fma.rn.ftz.f32     %f68, %f15, %f65, %f68;\n"
    // Chroma takes the same occlusion fade: the motion-compensated blend fades to the pixel pair.
    "    mul.wide.s32     %rd36, %r74, 2;\n"
    "    cvta.to.global.u64     %rd37, %rd2;\n"
    "    add.s64     %rd37, %rd37, %rd36;\n"
    "    cvta.to.global.u64     %rd38, %rd4;\n"
    "    add.s64     %rd38, %rd38, %rd36;\n"
    "    ld.global.nc.u16     %rs27, [%rd37];\n"
    "    shr.u16     %rs27, %rs27, 6;\n"
    "    cvt.rn.f32.u16     %f85, %rs27;\n"
    "    ld.global.nc.u16     %rs28, [%rd38];\n"
    "    shr.u16     %rs28, %rs28, 6;\n"
    "    cvt.rn.f32.u16     %f86, %rs28;\n"
    "    ld.global.nc.u16     %rs27, [%rd37+2];\n"
    "    shr.u16     %rs27, %rs27, 6;\n"
    "    cvt.rn.f32.u16     %f87, %rs27;\n"
    "    ld.global.nc.u16     %rs28, [%rd38+2];\n"
    "    shr.u16     %rs28, %rs28, 6;\n"
    "    cvt.rn.f32.u16     %f88, %rs28;\n"
    "    mul.ftz.f32     %f89, %f86, %f16;\n"
    "    fma.rn.ftz.f32     %f89, %f15, %f85, %f89;\n"
    "    mul.ftz.f32     %f90, %f88, %f16;\n"
    "    fma.rn.ftz.f32     %f90, %f15, %f87, %f90;\n"
    "    sub.ftz.f32     %f91, %f89, %f64;\n"
    "    fma.rn.ftz.f32     %f64, %f33, %f91, %f64;\n"
    "    sub.ftz.f32     %f92, %f90, %f68;\n"
    "    fma.rn.ftz.f32     %f68, %f33, %f92, %f68;\n"
    "    add.ftz.f32     %f69, %f64, 0f3F000000;\n"
    "    max.ftz.f32     %f71, %f59, %f69;\n"
    "    cvt.rzi.ftz.u32.f32     %r69, %f71;\n"
    "    min.u32     %r70, %r69, 1023;\n"
    "    add.ftz.f32     %f72, %f68, 0f3F000000;\n"
    "    max.ftz.f32     %f73, %f59, %f72;\n"
    "    cvt.rzi.ftz.u32.f32     %r71, %f73;\n"
    "    min.u32     %r72, %r71, 1023;\n"
    "    cvt.u16.u32     %rs23, %r70;\n"
    "    shl.b16     %rs24, %rs23, 6;\n"
    "    cvta.to.global.u64     %rd29, %rd8;\n"
    "    mul.wide.s32     %rd30, %r74, 2;\n"
    "    add.s64     %rd31, %rd29, %rd30;\n"
    "    st.global.u16     [%rd31], %rs24;\n"
    "    cvt.u16.u32     %rs25, %r72;\n"
    "    shl.b16     %rs26, %rs25, 6;\n"
    "    st.global.u16     [%rd31+2], %rs26;\n"
    "\n"
    "$L__BB4_6:\n"
    "    ret;\n"
    "\n"
    "}\n";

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
    uint32_t flow_stride_bytes, uint32_t cost_stride_bytes) {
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
    float p_alpha = alpha;
    void* args[] = {&p_prev, &p_curr, &p_fwd, &p_bwd, &p_cost, &p_pitch, &p_width, &p_height,
                    &p_gw, &p_gh, &p_flow_stride, &p_cost_stride, &p_alpha, &p_out};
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
    uint64_t cost_buffer, uint32_t cost_stride_bytes,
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
    unsigned long long p_cost = cost_buffer;
    int p_cstride = static_cast<int>(cost_stride_bytes ? cost_stride_bytes
                                                       : static_cast<uint32_t>(p_gw));
    float p_alpha = alpha;
    void* args[] = {&p_py, &p_puv, &p_cy, &p_cuv, &p_fwd, &p_bwd, &p_pitch, &p_pitch, &p_w, &p_h,
                    &p_gw, &p_gh, &p_fse, &p_alpha, &p_oy, &p_ouv, &p_cost, &p_cstride};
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
