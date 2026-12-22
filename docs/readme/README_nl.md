# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Technisch ingangspunt: [SPEC.md](../SPEC.md) is het huidige projectbrede contract. Oudere Phase-documenten zijn historische verslagen en kunnen verouderde baselines beschrijven.

> Next-generation pure-GPU video-remastering- & NLE-engine voor NVIDIA RTX (`v0.5.0`). Zero-copy hardwarepijplijn met NVDEC, RTX Video Super Resolution (VSR), TrueHDR inverse tone mapping, dual-path true frame interpolation (NVOFA optical flow + TensorRT RIFE) en NVENC AV1/HEVC 10-bit hardware-encoding — geleverd via drie isomorfe werkstations (Win32 native / WebUI / headless CLI), aangestuurd door één SSOT-parametercontract.

---

## Hoogtepunten (`v0.5.0` Phase 13-architectuur)

- **C++23-taalbaseline**: CMake vraagt cxx_std_23 aan; de huidige MSVC-preset gebruikt /std:c++latest. CMake-audits handhaven maximaal 35 gerechtvaardigde benoemde typen en maximaal 23,000 Core Engine Pure SLOC; de huidige checkout moet opnieuw worden geaudit voordat gemeten aantallen worden gerapporteerd.
- **Minimale statische systeem-DLL-voetafdruk met één EXE**:
  - **Uniforme executable (`CineRTX.exe`)**: Strikt **2 fysieke systeem-DLL's** (`kernel32.dll`, `ws2_32.dll`) + 1 MSVC STL-synchronisatie-API Set (`api-ms-win-core-synch-l1-2-0.dll`) — geen statische imports van `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` of `advapi32.dll`.
  - Alle GUI-/D3D12-/Audio-/NVOF-/NGX-API's worden op aanvraag geladen via `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; `--headless`-CLI-aanroepen laden geen GUI-DLL's.
- **Pure-GPU zero-copy-pijplijn**: Videoframes verblijven voor 100% in het GPU-apparaatgeheugen, van decodering (`NVDEC`) via D3D12/CUDA zero-copy-interoperabiliteit voor RTX Video SDK (`VSR` + `TrueHDR`), gefuseerde CUDA P010-packing, tot hardware-encoding (`NVENC`), met zero preview-readback (`D2H == 0 B`) via DirectComposition.
- **Dual-path true frame interpolation**: Route A gebruikt driver-natieve NVOFA-hardware optical flow met PTX-bewegingscompensatie; Route B gebruikt TensorRT 10.13.3.9 + RIFE v4.25 deep-learning-inferentie. Beide bevinden zich in de geïsoleerde `rtx_ngx_bridge.dll`-plugin en delen één `D3D12Interop`-CUDA-context, met harde scene-cut-duplicaat-bypass.
- **Standaard AV1 10-bit hardware-encoding**: Moderne AV1 10-bit HDR10-encoding standaard op NVIDIA Ada Lovelace / Blackwell (>= sm_89), met automatische gracieuze fallback naar HEVC Main10 op eerdere RTX-architecturen.
- **Gedeeld parameterschema**: Eén kParamDescriptors stuurt Win32, WebUI en CLI aan met gedeelde velden, standaardwaarden, bereiken en commandovlaggen.
- **Win32 "3+1" vierstatus-professionele werkstation**: NVIDIA Signature Green (`#76B900`) native UI met `[1] Encoder` transcodematrix, `[2] Player` review-playback, `[3] NLE` viersporen-tijdlijn op de **706,305,600,000 Hz Flicks** NTSC-exacte verliesvrije tijdgrondslag, en de `+1` vierde vorm (dubbelklik op videoassociatie voor borderless fullscreen dynamische-VSR-snelafspeling).
- **Tweetalige taalwisseling**: Win32 wisselt tussen Engels en Chinees met Ctrl+L.
- **Zelfstandige single executable & DebugView-logging**: Chirurgisch uitgedunde statische FFmpeg (`libavformat`/`libavcodec` bitstreamfilters) statisch gelinkt; live-diagnostiek via `OutputDebugStringW` (`[CineRTX]`) zonder logbestanden op schijf.

---

## Snel aan de slag

### 1. Win32 native "3+1"-werkstation (Windows)

Voer `CineRTX.exe` zonder argumenten uit om het native vierstatus-werkstation te starten:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: 20-parameter SSOT-transcodematrix met drag & drop.
- `[2] Player`: review-playback; `[3] NLE`: viersporen-montage op de Flicks-tijdlijn.
- `+1` vierde vorm: koppel videobestanden aan `CineRTX.exe` en dubbelklik om borderless fullscreen dynamische VSR-snelafspeling te openen.
- **Snelle taalwissel**: Druk op `Ctrl+L` om ter plaatse tussen Engels en Chinees te wisselen.

### 2. WebUI v3 browserwerkstation (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
De zero-dependency JSON-brug communiceert met `CineRTX.exe` via `--schema-json` en `--session-stdio` — identieke parameters, identieke staten.

### 3. Command Line Interface (uniforme single-EXE CLI)
Gebruik `CineRTX.exe` met `--headless` of transcode-argumenten (laadt geen GUI-DLL's in headless-modus):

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

### 4. DebugView live-diagnostiek
Start Sysinternals DebugView, schakel "Capture Win32 + Global Win32" in en filter op `[CineRTX]` — elke decodeer-/encodeer-/probe-gebeurtenis verschijnt daar in realtime, in beide UI-talen.

---

## Bouwen vanuit broncode

### Vereisten
- **OS**: Windows 10/11 64-bit
- **Compiler**: Visual Studio 2026 / 2022 (MSVC 19.51+; de huidige Windows-preset gebruikt /std:c++latest, /W4 /WX en /arch:AVX2 terwijl CMake het C++23-taalniveau aanvraagt), of de meegeleverde Zig 0.13-toolchain
- **Bouwsysteem**: CMake 3.25+ en Ninja
- **Hardware**: NVIDIA GeForce RTX 30 / 40 / 50 Series of RTX Professional GPU
- **Driver**: NVIDIA Game Ready / Studio Driver 550.00+ (621.24+ WHQL aanbevolen voor RTX 50 Series)

### Bouw- en auditstappen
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

Binaries landen onder `.vs/build/cmake/<preset>/` (zie `CMakePresets.json`).

---

## Draagbare release verpakken

Om een schoon, zelfstandig releasepakket te maken (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Genereert `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` met SHA-256-manifesten en instructies.

---

## Architectuuroverzicht

```
 [ Invoervideocontainer (MP4/MKV) ]
                |
                v  (Statische FFmpeg-demuxer)
 [ Gecomprimeerde bitstreampakketten ] --------> [ Audiostroom-kopie ]
                |                                     |
                v                                     |
 [ NVDEC-decoder ] (cuvidMapVideoFrame64)             |
                |                                     |
                v  (Apparaatgeheugen NV12)            |
 [ Dual-path ware interpolatie ]                      |
   (NVOFA optical flow | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ D3D12 / CUDA zero-copy-interoperabiliteit ]        |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (NGX Bridge)             |
                |                                     |
                v  (RGBA16F-oppervlak)                |
 [ Gefuseerde CUDA P010-packkernel ]                  |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ NVENC-hardware-encoder ]                           |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Statische FFmpeg-muxer (av1C / HVCC Extradata + Audio Passthrough) ]
                |
                v
 [ Gere-masterde 4K HDR10-uitvoer (MP4/MKV) ]
```

---

## Licenties en open-source-compliance

- De kernengine-code is gelicentieerd onder **GPL-3.0-or-later WITH Plugin-Exception** (zie [LICENSE](../../LICENSE) en [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- NVIDIA propriëtaire SDK-componenten (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) draaien achter strikte dynamische grenzen die door de Plugin-Exception worden beheerst.
