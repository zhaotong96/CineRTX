# CineRTX

[English](README.md) | [中文](docs/readme/README_zh.md)

> Engineering entry point: [SPEC.md](docs/SPEC.md) is the current project-wide contract. Older Phase documents are historical records and may describe superseded baselines.

> Next-generation pure-GPU video remastering & NLE engine for NVIDIA RTX (`v0.5.0`). Zero-copy hardware pipeline integrating NVDEC, RTX Video Super Resolution (VSR), TrueHDR inverse tone mapping, dual-path true frame interpolation (NVOFA optical flow + TensorRT RIFE), and NVENC AV1/HEVC 10-bit hardware encoding — delivered through three isomorphic workstations (Win32 native / WebUI / headless CLI) driven by one SSOT parameter contract.

---

## Highlights (`v0.5.0` Phase 13 Architecture)

- **C++23 language baseline**: CMake requests cxx_std_23; the current MSVC preset uses /std:c++latest. CMake audits enforce at most 35 justified named types and Core Engine Pure SLOC at most 23,000; the current checkout must be re-audited before reporting measured counts.
- **Single-EXE Minimal Static System DLL Footprint**:
  - **Unified Executable (`CineRTX.exe`)**: Strictly **2 physical system DLLs** (`kernel32.dll`, `ws2_32.dll` for the WebUI transport) + 1 MSVC STL synchronization API Set (`api-ms-win-core-synch-l1-2-0.dll`) — zero static `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll`, or `advapi32.dll` imports.
  - All GUI/D3D12/Audio/NVOF/NGX APIs are loaded on demand via `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; `--headless` CLI invocations load zero GUI DLLs.
- **Pure-GPU Zero-Copy Pipeline**: Video frames reside 100% in GPU device memory from decoding (`NVDEC`), through D3D12/CUDA zero-copy interop for RTX Video SDK (`VSR` + `TrueHDR`), fused CUDA P010 packing, to hardware encoding (`NVENC`), with zero preview readback (`D2H == 0 B`) via DirectComposition.
- **Dual-Path True Frame Interpolation**: Route A uses driver-native NVOFA hardware optical flow with PTX motion compensation; Route B uses TensorRT 10.13.3.9 + RIFE v4.25 deep-learning inference. Both live inside the isolated `rtx_ngx_bridge.dll` plugin and share one `D3D12Interop` CUDA context, with hard scene-cut duplicate bypass.
- **Default AV1 10-bit Hardware Encoding**: Modern AV1 10-bit HDR10 encoding by default on NVIDIA Ada Lovelace / Blackwell (>= sm_89), with automatic graceful fallback to HEVC Main10 on earlier RTX architectures.
- **Shared parameter schema**: One kParamDescriptors drives Win32, WebUI, and CLI with shared fields, defaults, ranges, and command flags.
- **Win32 "3+1" Four-State Pro Workstation**: NVIDIA Signature Green (`#76B900`) native UI with `[1] Encoder` transcode matrix, `[2] Player` review playback, `[3] NLE` four-track timeline on the **706,305,600,000 Hz Flicks** NTSC-exact lossless timebase, and the `+1` fourth form (double-click video association for borderless fullscreen dynamic-VSR quick playback).
- **18-language switching**: Win32 cycles through the 18-language locale catalogue with Ctrl+L.
- **Self-Contained Single Executable & DebugView Logging**: Surgery-trimmed static FFmpeg (`libavformat`/`libavcodec` bitstream filters) linked statically; live diagnostics stream via `OutputDebugStringW` (`[CineRTX]`) with zero disk log files.

---

## Quick Start

### 1. Win32 Native "3+1" Workstation (Windows)

Run `CineRTX.exe` without arguments to launch the native four-state workstation:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: 20-parameter SSOT transcode matrix with drag & drop.
- `[2] Player`: review playback; `[3] NLE`: four-track editing on the Flicks timeline.
- `+1` fourth form: associate video files with `CineRTX.exe` and double-click to open borderless fullscreen dynamic VSR quick playback.
- **Hot Language Switch**: Press `Ctrl+L` to cycle through the 18 languages in place.

### 2. WebUI v3 Browser Workstation (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
The zero-dependency JSON bridge is embedded in `CineRTX.exe --webui` and serves the same schema and state contract.

### 3. Command Line Interface (Unified Single-EXE CLI)
Use `CineRTX.exe` with `--headless` or transcode arguments (loads zero GUI DLLs in headless mode):

```powershell
# 1. Print version (0.5.0) and export 20-parameter SSOT schema JSON
./CineRTX.exe --version
./CineRTX.exe --headless --schema-json

# 2. Hardware probe and environment diagnostics
./CineRTX.exe --headless --probe

# 3. Default out-of-the-box 4K 60fps HDR10 remaster
# (AV1 10-bit + NVOFA optical flow + VSR 4 + TrueHDR 1000 nits)
./CineRTX.exe --input in.mp4 --output out_4k60_hdr10.mp4

# 4. Custom HDR peak luminance (1500 nits) and VSR tier
./CineRTX.exe --input in.mp4 --output out.mp4 --peak-nits 1500 --vsr-quality 4

# 5. TensorRT RIFE v4.25 deep-learning master interpolation
./CineRTX.exe --input in.mp4 --output out_rife.mp4 --rife-engine models/rife_v4.25_wide.engine

# 6. View full CLI options
./CineRTX.exe --help
```

### 4. DebugView Live Diagnostics
Launch Sysinternals DebugView, enable "Capture Win32 + Global Win32", and filter `[CineRTX]` — every decode/encode/probe event streams there in real time, in both UI languages.

---

## Building from Source

### Requirements
- **OS**: Windows 10/11 64-bit
- **Compiler**: Visual Studio 2026 / 2022 (MSVC 19.51+; current Windows preset uses /std:c++latest, /W4 /WX, and /arch:AVX2 while CMake requests the C++23 language feature level), or the bundled Zig 0.13 toolchain
- **Build System**: CMake 3.25+ and Ninja
- **Hardware**: NVIDIA GeForce RTX 30 / 40 / 50 Series or RTX Professional GPU
- **Driver**: NVIDIA Game Ready / Studio Driver 550.00+ (621.24+ WHQL recommended for RTX 50 Series)

### Build & Audit Steps
```powershell
# 1. Configure (MSVC preset; on machines without VS use the zig-windows preset)
cmake --preset windows-msvc-ninja

# 2. Compile targets (CineRTX.exe, rtx_ngx_bridge.dll, rtx_tests.exe)
cmake --build --preset windows-msvc-ninja

# 3. Run the full unit test suite (rtx_tests.exe --list shows the current cases)
./.vs/build/cmake/windows-msvc-ninja/rtx_tests.exe

# 4. Run native CMake audit gates (CI runs these; .\build.bat runs the pre/post-build subset plus the tests)
cmake -P cmake/AuditTypes.cmake
cmake -P cmake/AuditSloc.cmake
cmake -P cmake/AuditSpdx.cmake
cmake -P cmake/AuditGlobals.cmake
cmake -P cmake/AuditPrivacy.cmake
cmake -P cmake/ContractGuard.cmake
cmake -DTARGET_BIN=.vs/build/cmake/windows-msvc-ninja/CineRTX.exe -P cmake/AuditImports.cmake
```

Binaries land under `.vs/build/cmake/<preset>/` (see `CMakePresets.json`); `build.bat` configures into `.vs/build/cmake/default/` and runs the test suite itself.

---

## Packaging Portable Release

To create a clean, standalone release package:
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Generates `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` with a SHA-256 checksum file and manifest JSON alongside; release notes and `SHA256SUMS.txt` are inside the archive.

---

## Architecture Overview

```
 [ Input Video Container (MP4/MKV) ]
                |
                v  (Static FFmpeg Demuxer)
 [ Compressed Bitstream Packets ] --------> [ Audio Stream Copy ]
                |                                     |
                v                                     |
 [ NVDEC Decoder ] (cuvidMapVideoFrame64)             |
                |                                     |
                v  (Device Memory NV12)               |
 [ Dual-Path True Interpolation ]                     |
   (NVOFA optical flow | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ D3D12 / CUDA Zero-Copy Interop ]                   |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (NGX Bridge)             |
                |                                     |
                v  (RGBA16F Surface)                  |
 [ Fused CUDA P010 Pack Kernel ]                      |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ NVENC Hardware Encoder ]                           |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Static FFmpeg Muxer (av1C / HVCC Extradata + Audio Passthrough) ]
                |
                v
 [ Remastered 4K HDR10 Output (MP4/MKV) ]
```

---

## Licensing & Open-Source Compliance

- Core engine code is licensed under **GPL-3.0-or-later WITH Plugin-Exception** (see [LICENSE](LICENSE) and [COPYING.EXCEPTION](COPYING.EXCEPTION)).
- Header-first third-party libraries vendored as pinned submodules (magic_enum, nlohmann/json, Proxy 4) are MIT-licensed; see [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES.md).
- `rtx_ngx_bridge.dll` (MIT OR Apache-2.0, built from `src/shim/ngx_bridge/`) isolates the NVIDIA proprietary RTX Video SDK runtimes (`nvngx_vsr.dll`, `nvngx_truehdr.dll`) behind a strict dynamic boundary governed by the Plugin-Exception.
