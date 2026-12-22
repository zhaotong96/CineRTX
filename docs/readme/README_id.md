# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Titik masuk rekayasa: [SPEC.md](../SPEC.md) adalah kontrak saat ini untuk seluruh proyek. Dokumen Phase lama adalah catatan historis dan dapat menjelaskan baseline yang sudah digantikan.

> Mesin remastering video dan NLE generasi berikutnya yang sepenuhnya berbasis GPU untuk NVIDIA RTX (`v0.5.0`). Pipeline perangkat keras zero-copy yang mengintegrasikan NVDEC, RTX Video Super Resolution (VSR), pemetaan nada terbalik TrueHDR, interpolasi frame sejati dua jalur (aliran optik NVOFA + TensorRT RIFE), dan enkode perangkat keras NVENC AV1/HEVC 10-bit — dihadirkan melalui tiga workstation isomorfik (Win32 native / WebUI / CLI headless) yang digerakkan oleh satu kontrak parameter SSOT.

---

## Sorotan (Arsitektur Phase 13 `v0.5.0`)

- **Baseline bahasa C++23**: CMake meminta cxx_std_23; preset MSVC saat ini menggunakan /std:c++latest. Audit CMake memberlakukan batas maksimal 35 tipe bernama yang beralasan dan Core Engine Pure SLOC maksimal 23,000; checkout saat ini harus diaudit ulang sebelum melaporkan jumlah terukur.
- **Jejak impor DLL sistem statis minimal satu EXE**:
  - **Executable tunggal (`CineRTX.exe`)**: Secara ketat **2 DLL sistem fisik** (`kernel32.dll`, `ws2_32.dll`) + 1 API Set sinkronisasi STL MSVC (`api-ms-win-core-synch-l1-2-0.dll`) — nol impor statis `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll`, atau `advapi32.dll`.
  - Semua API GUI/D3D12/Audio/NVOF/NGX dimuat sesuai permintaan melalui `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; pemanggilan CLI `--headless` memuat nol DLL GUI.
- **Pipeline zero-copy pure-GPU**: Frame video berada 100% di memori perangkat GPU dari decoding (`NVDEC`), melalui interop zero-copy D3D12/CUDA untuk RTX Video SDK (`VSR` + `TrueHDR`), packing P010 terfusi CUDA, hingga enkode perangkat keras (`NVENC`), dengan nol readback pratinjau (`D2H == 0 B`) melalui DirectComposition.
- **Interpolasi frame sejati dua jalur**: Rute A menggunakan aliran optik perangkat keras NVOFA native driver dengan kompensasi gerak PTX; Rute B menggunakan inferensi deep learning TensorRT 10.13.3.9 + RIFE v4.25. Keduanya berada di dalam plugin `rtx_ngx_bridge.dll` yang terisolasi dan berbagi satu konteks CUDA `D3D12Interop`, dengan bypass duplikat hard scene-cut.
- **Enkode perangkat keras AV1 10-bit sebagai default**: Enkode AV1 10-bit HDR10 modern secara default pada NVIDIA Ada Lovelace / Blackwell (>= sm_89), dengan fallback otomatis yang mulus ke HEVC Main10 pada arsitektur RTX sebelumnya.
- **Skema parameter bersama**: Satu kParamDescriptors menggerakkan Win32, WebUI, dan CLI dengan field, default, rentang, dan flag perintah bersama.
- **Workstation Pro empat keadaan "3+1" native Win32**: UI native NVIDIA Signature Green (`#76B900`) dengan matriks transcode `[1] Encoder`, playback tinjauan `[2] Player`, timeline empat trek `[3] NLE` pada timebase lossless presisi NTSC **706,305,600,000 Hz Flicks**, dan bentuk keempat `+1` (asosiasi file video dengan klik ganda untuk playback cepat VSR dinamis layar penuh tanpa bingkai).
- **Pergantian bahasa dwibahasa**: Win32 beralih antara Inggris dan Tionghoa dengan Ctrl+L.
- **Executable tunggal mandiri dan logging DebugView**: FFmpeg statis yang dipangkas secara bedah (bitstream filter `libavformat`/`libavcodec`) ditautkan secara statis; diagnostik langsung mengalir melalui `OutputDebugStringW` (`[CineRTX]`) tanpa file log di disk.

---

## Mulai cepat

### 1. Workstation "3+1" native Win32 (Windows)

Jalankan `CineRTX.exe` tanpa argumen untuk meluncurkan workstation empat keadaan native:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: matriks transcode SSOT 20 parameter dengan drag & drop.
- `[2] Player`: playback tinjauan; `[3] NLE`: editing empat trek pada timeline Flicks.
- Bentuk keempat `+1`: asosiasikan file video dengan `CineRTX.exe` dan klik ganda untuk membuka playback cepat VSR dinamis layar penuh tanpa bingkai.
- **Pergantian bahasa cepat**: Tekan `Ctrl+L` untuk beralih antara Inggris dan Tionghoa secara langsung.

### 2. Workstation browser WebUI v3 (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
Jembatan JSON tanpa dependensi berbicara dengan `CineRTX.exe` melalui `--schema-json` dan `--session-stdio` — parameter identik, keadaan identik.

### 3. Antarmuka baris perintah (CLI satu-EXE terpadu)
Gunakan `CineRTX.exe` dengan `--headless` atau argumen transcode (memuat nol DLL GUI dalam mode headless):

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

### 4. Diagnostik langsung DebugView
Luncurkan Sysinternals DebugView, aktifkan "Capture Win32 + Global Win32", dan filter `[CineRTX]` — setiap peristiwa decode/encode/probe mengalir ke sana secara real time, dalam kedua bahasa UI.

---

## Membangun dari sumber

### Persyaratan
- **OS**: Windows 10/11 64-bit
- **Compiler**: Visual Studio 2026 / 2022 (MSVC 19.51+; preset Windows saat ini menggunakan /std:c++latest, /W4 /WX, dan /arch:AVX2 sementara CMake meminta tingkat fitur bahasa C++23), atau toolchain Zig 0.13 yang disertakan
- **Sistem build**: CMake 3.25+ dan Ninja
- **Perangkat keras**: NVIDIA GeForce RTX 30 / 40 / 50 Series atau GPU RTX Professional
- **Driver**: NVIDIA Game Ready / Studio Driver 550.00+ (621.24+ WHQL direkomendasikan untuk RTX 50 Series)

### Langkah build dan audit
```powershell
# 1. Configure (MSVC preset; on machines without VS use the zig-windows preset)
cmake --preset windows-msvc-ninja

# 2. Compile targets (CineRTX.exe, rtx_ngx_bridge.dll, rtx_tests.exe)
cmake --build --preset windows-msvc-ninja

# 3. Run full unit test suite (199 tests)
./.vs/build/cmake/windows-msvc-ninja/rtx_tests.exe

# 4. Run Phase 13 native CMake hard audit gates (or simply run .\build.bat)
cmake -P cmake/AuditTypes.cmake
cmake -P cmake/AuditSloc.cmake
cmake -P cmake/AuditSpdx.cmake
cmake -P cmake/AuditPrivacy.cmake
cmake -P cmake/ContractGuard.cmake
cmake -DTARGET_BIN=.vs/build/cmake/windows-msvc-ninja/CineRTX.exe -P cmake/AuditImports.cmake
```

Biner berada di bawah `.vs/build/cmake/<preset>/` (lihat `CMakePresets.json`).

---

## Mengemas rilis portabel

Untuk membuat paket rilis mandiri yang bersih (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Menghasilkan `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` yang disertai manifest SHA-256 dan petunjuk.

---

## Ringkasan arsitektur

```
 [ Kontainer video input (MP4/MKV) ]
                |
                v  (Demuxer FFmpeg statis)
 [ Paket bitstream terkompresi ]  --------> [ Salinan aliran audio ]
                |                                     |
                v                                     |
 [ Decoder NVDEC ] (cuvidMapVideoFrame64)             |
                |                                     |
                v  (Memori perangkat NV12)            |
 [ Interpolasi sejati dua jalur ]                     |
   (aliran optik NVOFA | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ Interop zero-copy D3D12 / CUDA ]                   |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (Jembatan NGX)           |
                |                                     |
                v  (Permukaan RGBA16F)                |
 [ Kernel CUDA packing P010 terfusi ]                 |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ Encoder perangkat keras NVENC ]                    |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Muxer FFmpeg statis (Extradata av1C / HVCC + Audio Passthrough) ]
                |
                v
 [ Output 4K HDR10 hasil remaster (MP4/MKV) ]
```

---

## Lisensi dan kepatuhan open-source

- Kode inti engine berlisensi **GPL-3.0-or-later WITH Plugin-Exception** (lihat [LICENSE](../../LICENSE) dan [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- Komponen SDK proprietari NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) berjalan di balik batas dinamis ketat yang diatur oleh Plugin-Exception.
