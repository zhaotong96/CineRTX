/* SPDX-License-Identifier: MIT OR Apache-2.0
 * Copyright (c) 2026 RTX Transcode Engine contributors
 *
 * Phase 15 (Wave 5): the CUDA Driver API table is one type shared with the
 * shim loader (rtx_shim::cuda::DriverTable, resolved from nvcuda.dll).  This
 * header only keeps the bridge-side spellings as aliases; there is no second
 * table definition.
 */

#pragma once

#include "src/shim/loader/nv_func_tables.h"

namespace rtx_ngx {

using NvCuResult = rtx_shim::cuda::CUresult;
using NvCuDevicePtr = rtx_shim::cuda::CUdeviceptr;
using NvCuStream = rtx_shim::cuda::CUstream;
using NvCuModule = rtx_shim::cuda::CUmodule;
using NvCuFunction = rtx_shim::cuda::CUfunction;
using NvCuContext = rtx_shim::cuda::CUcontext;

namespace nv_cuda {

using NvCudaDriver = rtx_shim::cuda::DriverTable;

}  // namespace nv_cuda

}  // namespace rtx_ngx
