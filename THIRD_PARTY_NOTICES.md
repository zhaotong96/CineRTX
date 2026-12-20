# Third-Party Notices

CineRTX is licensed under **GPL-3.0-or-later WITH Plugin-Exception** (see
`LICENSE` and `COPYING.EXCEPTION`). The components below are referenced or
redistributed by this repository and remain under their own license terms.
Each component's original copyright and permission notices are retained in
its files.

| Component | Location | License | Notes |
|---|---|---|---|
| FFmpeg | `third_party/ffmpeg` (submodule) | LGPL-2.1-or-later as built; GPL-2.0-or-later or later if configured with `--enable-gpl` | Multimedia framework, copyright the FFmpeg developers. Upstream: https://ffmpeg.org. The package ships `COPYING.LGPLv2.1` (matching the declared LGPL-2.1-or-later) plus `COPYING.GPLv3` and `COPYING.LGPLv3` for the "or later" option. |
| nv-codec-headers | `third_party/nv-codec-headers` (submodule) | MIT | NVIDIA Video Codec SDK headers, Copyright (c) NVIDIA Corporation. Upstream: https://git.videolan.org/?p=ffmpeg/nv-codec-headers |
| magic_enum | `third_party/magic_enum` (submodule, v0.9.8) | MIT | Compile-time enum reflection, Copyright (c) Daniil Goncharov. Upstream: https://github.com/Neargye/magic_enum |
| nlohmann/json | `third_party/json` (submodule, v3.12.0) | MIT | JSON DOM, parsing and serialization, Copyright (c) Niels Lohmann. Upstream: https://github.com/nlohmann/json |
| Proxy 4 | `third_party/proxy` (submodule, v4.1.0) | MIT | Runtime polymorphism without inheritance, Copyright (c) Microsoft Corporation and contributors. Upstream: https://github.com/ngcpp/proxy |
| SVT-AV1 | statically linked into `CineRTX.exe` when the FFmpeg static prefix provides `SvtAv1Enc.lib` (optional) | BSD-3-Clause-Clear | AV1 software encoder, copyright the SVT-AV1 contributors. Upstream: https://gitlab.com/AOMediaCodec/SVT-AV1. The FFmpeg build recipe enables it only when the prefix contains the encoder library. |
| NVIDIA TensorRT headers | `cmake/cuda_headers/` | Apache-2.0 (most headers); MIT (`NvOnnxParser.h`) | Copyright (c) NVIDIA CORPORATION & AFFILIATES. Kept only for host-build header compatibility; no NVIDIA header is distributed in packages. |
| NVIDIA TensorRT runtime | `plugins/nvidia_rtx/nvinfer_10.dll`, `plugins/nvidia_rtx/nvinfer_builder_resource_10.dll`, `plugins/nvidia_rtx/nvonnxparser_10.dll` (optional) | NVIDIA TensorRT License Agreement (proprietary) | TensorRT 10.13.3.9 runtime, Copyright (c) NVIDIA CORPORATION & AFFILIATES. Upstream: https://developer.nvidia.com/tensorrt. Present only when the build host provides the TensorRT SDK; the TensorRT license text is not part of the extracted SDK and redistribution remains subject to NVIDIA's terms. |
| NVIDIA RTX Video SDK runtime | `nvngx_vsr.dll`, `nvngx_truehdr.dll` (shipped unmodified beside `CineRTX.exe`) | NVIDIA RTX Video SDK License (`NVIDIA_RTX_Video_SDK_License.pdf`, shipped in the package) | NVIDIA RTX Video SDK 1.1.0 runtime, Copyright (c) NVIDIA CORPORATION & AFFILIATES. Distributed as separate files under the NVIDIA license terms, not under GPL-3.0-or-later. Upstream: https://developer.nvidia.com/rtx-video-sdk |
| rtx_ngx_bridge.dll | Built from `src/shim/ngx_bridge/` | MIT OR Apache-2.0 | Independent module loaded at run time through its C ABI; see `COPYING.EXCEPTION`. |

The RIFE v4.25 ONNX weights and TensorRT engine plans are downloaded or
generated in the build tree at build time (URL and SHA-256 pinned in
`CMakeLists.txt`); they are not redistributed in this repository or in the
release package.

Build-time toolchains (MSVC, CMake, Ninja, Zig) are provided by the build host
or downloaded by the build scripts and are not redistributed in this
repository.
