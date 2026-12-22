# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Einstieg für Entwickler: [SPEC.md](../SPEC.md) ist der aktuelle projektweite Vertrag. Ältere Phase-Dokumente sind historische Aufzeichnungen und können eine überholte Baseline beschreiben.

> Next-Generation-Rein-GPU-Video-Remastering- & NLE-Engine für NVIDIA RTX (`v0.5.0`). Eine Zero-Copy-Hardware-Pipeline mit NVDEC, RTX Video Super Resolution (VSR), TrueHDR-Invers-Tonmapping, echter Frame-Interpolation mit zwei Pfaden (NVOFA-Optischer Fluss + TensorRT RIFE) und NVENC-AV1/HEVC-10-bit-Hardwarecodierung — bereitgestellt über drei isomorphe Workstations (Win32-nativ / WebUI / Headless-CLI), gesteuert durch einen einzigen SSOT-Parametervertrag.

---

## Highlights (`v0.5.0` Phase 13 Architektur)

- **C++23-Sprachbasis**: CMake fordert cxx_std_23 an; der aktuelle MSVC-Preset verwendet /std:c++latest. CMake-Audits erlauben höchstens 35 begründete benannte Typen und höchstens 23,000 Core Engine Pure SLOC; der aktuelle Checkout muss vor der Meldung gemessener Werte erneut auditiert werden.
- **Minimaler statischer System-DLL-Fußabdruck mit einer EXE**:
  - **Vereinheitlichte ausführbare Datei (`CineRTX.exe`)**: Streng **2 physische System-DLLs** (`kernel32.dll`, `ws2_32.dll`) + 1 MSVC-STL-Synchronisierungs-API-Set (`api-ms-win-core-synch-l1-2-0.dll`) — keine statischen Importe von `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` oder `advapi32.dll`.
  - Alle GUI/D3D12/Audio/NVOF/NGX-APIs werden bei Bedarf über `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` geladen; `--headless`-CLI-Aufrufe laden keine GUI-DLLs.
- **Reine-GPU-Zero-Copy-Pipeline**: Videoframes verbleiben zu 100 % im GPU-Gerätespeicher — vom Dekodieren (`NVDEC`) über die D3D12/CUDA-Zero-Copy-Interop für RTX Video SDK (`VSR` + `TrueHDR`) und das fusionierte CUDA-P010-Packing bis zur Hardwarecodierung (`NVENC`) —, mit null Preview-Readback (`D2H == 0 B`) über DirectComposition.
- **Echte Frame-Interpolation mit zwei Pfaden**: Pfad A nutzt den treiber-nativen NVOFA-Hardware-Optischen Fluss mit PTX-Bewegungskompensation; Pfad B nutzt TensorRT 10.13.3.9 + RIFE v4.25 Deep-Learning-Inferenz. Beide liegen im isolierten `rtx_ngx_bridge.dll`-Plugin und teilen einen `D3D12Interop`-CUDA-Kontext, mit hartem Scene-Cut-Duplikat-Bypass.
- **AV1-10-bit-Hardwarecodierung als Standard**: Moderne AV1-10-bit-HDR10-Codierung ist auf NVIDIA Ada Lovelace / Blackwell (>= sm_89) der Standard, mit automatischem, sanftem Fallback auf HEVC Main10 bei älteren RTX-Architekturen.
- **Gemeinsames Parameterschema**: Ein kParamDescriptors steuert Win32, WebUI und CLI mit gemeinsamen Feldern, Standardwerten, Bereichen und Kommando-Flags.
- **Win32-„3+1“-Vier-Zustands-Pro-Workstation**: NVIDIA Signature Green (`#76B900`) native Oberfläche, `[1] Encoder` Transcodierungs-Matrix, `[2] Player` Review-Wiedergabe, `[3] NLE` Vier-Spur-Timeline auf der **706,305,600,000 Hz Flicks** NTSC-exakten verlustfreien Zeitbasis und die vierte Form `+1` (Videodateien zuordnen und doppelklicken für randlose Vollbild-Dynamic-VSR-Schnellwiedergabe).
- **Zweisprachiger Sprachwechsel**: Win32 wechselt mit Ctrl+L zwischen Englisch und Chinesisch.
- **Selbstständige Einzel-EXE und DebugView-Logging**: Skalpellartig zugeschnittenes statisches FFmpeg (`libavformat`/`libavcodec` Bitstream-Filter) statisch gelinkt; Live-Diagnostik strömt über `OutputDebugStringW` (`[CineRTX]`) ohne Protokolldateien auf der Festplatte.

---

## Schnellstart

### 1. Win32-native „3+1“-Workstation (Windows)

Führen Sie `CineRTX.exe` ohne Argumente aus, um die native Vier-Zustands-Workstation zu starten:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: 20-Parameter-SSOT-Transcodierungsmatrix mit Drag & Drop.
- `[2] Player`: Review-Wiedergabe; `[3] NLE`: Vier-Spur-Bearbeitung auf der Flicks-Timeline.
- `+1` vierte Form: Videodateien mit `CineRTX.exe` verknüpfen und doppelklicken, um die randlose Vollbild-Dynamic-VSR-Schnellwiedergabe zu öffnen.
- **Hot-Sprachwechsel**: Drücken Sie `Ctrl+L`, um direkt vor Ort zwischen Englisch und Chinesisch umzuschalten.

### 2. WebUI-v3-Browser-Workstation (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
Die abhängigkeitsfreie JSON-Brücke spricht mit `CineRTX.exe` über `--schema-json` und `--session-stdio` — identische Parameter, identische Zustände.

### 3. Kommandozeilenschnittstelle (vereinheitlichte Single-EXE-CLI)
Verwenden Sie `CineRTX.exe` mit `--headless` oder Transcodierungsargumenten (im Headless-Modus werden keine GUI-DLLs geladen):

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

### 4. DebugView-Livediagnostik
Starten Sie Sysinternals DebugView, aktivieren Sie „Capture Win32 + Global Win32“ und filtern Sie nach `[CineRTX]` — jedes Decode/Encode/Probe-Ereignis strömt in Echtzeit in beiden UI-Sprachen dorthin.

---

## Aus Quellen bauen

### Anforderungen
- **Betriebssystem**: Windows 10/11 64-bit
- **Compiler**: Visual Studio 2026 / 2022 (MSVC 19.51+; der aktuelle Windows-Preset verwendet /std:c++latest, /W4 /WX und /arch:AVX2, während CMake das C++23-Sprachfunktionsniveau anfordert), oder das mitgelieferte Zig-0.13-Toolchain
- **Build-System**: CMake 3.25+ und Ninja
- **Hardware**: NVIDIA GeForce RTX 30 / 40 / 50 Series oder RTX Professional GPU
- **Treiber**: NVIDIA Game Ready / Studio Driver 550.00+ (621.24+ WHQL für RTX 50 Series empfohlen)

### Build- und Audit-Schritte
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

Binärdateien liegen unter `.vs/build/cmake/<preset>/` (siehe `CMakePresets.json`).

---

## Portable Release-Verpackung

Um ein sauberes, eigenständiges Release-Paket zu erstellen (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Erzeugt `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` zusammen mit SHA-256-Manifesten und Anweisungen.

---

## Architekturübersicht

```
 [ Eingabevideo-Container (MP4/MKV) ]
                |
                v  (Statischer FFmpeg-Demuxer)
 [ Komprimierte Bitstrom-Pakete ] -------> [ Audio-Stream-Kopie ]
                |                                     |
                v                                     |
 [ NVDEC-Decoder ] (cuvidMapVideoFrame64)             |
                |                                     |
                v  (Gerätespeicher NV12)              |
 [ Echte Zwei-Pfad-Interpolation ]                    |
   (NVOFA-Optischer Fluss | TensorRT RIFE)            |
                |                                     |
                v                                     |
 [ D3D12 / CUDA Zero-Copy-Interop ]                   |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (NGX-Brücke)             |
                |                                     |
                v  (RGBA16F-Oberfläche)               |
 [ Fusionierter CUDA-P010-Pack-Kernel ]               |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ NVENC-Hardware-Encoder ]                           |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Statischer FFmpeg-Muxer (av1C / HVCC Extradata + Audio-Passthrough) ]
                |
                v
 [ Remasterte 4K HDR10-Ausgabe (MP4/MKV) ]
```

---

## Lizenzierung und Open-Source-Compliance

- Der Core-Engine-Code steht unter **GPL-3.0-or-later WITH Plugin-Exception** (siehe [LICENSE](../../LICENSE) und [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- NVIDIA-proprietäre SDK-Komponenten (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) laufen hinter strengen dynamischen Grenzen, die vom Plugin-Exception geregelt werden.
