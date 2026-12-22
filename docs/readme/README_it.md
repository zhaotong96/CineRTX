# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Punto di ingresso per gli ingegneri: [SPEC.md](../SPEC.md) è il contratto attuale dell'intero progetto. I documenti Phase più vecchi sono registri storici e possono descrivere baseline superate.

> Motore di remasterizzazione video e NLE di nuova generazione, interamente su GPU, per NVIDIA RTX (`v0.5.0`). Pipeline hardware zero-copy che integra NVDEC, RTX Video Super Resolution (VSR), l'inverse tone mapping TrueHDR, l'interpolazione di fotogrammi reale a doppio percorso (flusso ottico NVOFA + inferenza di deep learning TensorRT RIFE) e la codifica hardware AV1/HEVC 10-bit di NVENC — distribuito tramite tre workstation isomorfe (Win32 nativa / WebUI / CLI headless), guidate da un unico contratto di parametri SSOT.

---

## In evidenza (architettura `v0.5.0` Phase 13)

- **Baseline del linguaggio C++23**: CMake richiede cxx_std_23; il preset MSVC attuale usa /std:c++latest. Le verifiche CMake impongono al massimo 35 tipi denominati giustificati e al massimo 23,000 SLOC puri del Core Engine; il checkout attuale deve essere riverificato prima di riportare conteggi misurati.
- **Ingombro minimo di DLL di sistema statiche in un solo EXE**:
  - **Eseguibile unificato (`CineRTX.exe`)**: rigorosamente **2 DLL fisiche di sistema** (`kernel32.dll`, `ws2_32.dll`) + 1 API Set di sincronizzazione della STL di MSVC (`api-ms-win-core-synch-l1-2-0.dll`) — zero importazioni statiche di `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` o `advapi32.dll`.
  - Tutte le API GUI/D3D12/Audio/NVOF/NGX vengono caricate su richiesta tramite `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; le invocazioni CLI con `--headless` caricano zero DLL GUI.
- **Pipeline zero-copy interamente GPU**: i fotogrammi video risiedono al 100 % nella memoria del dispositivo GPU dalla decodifica (`NVDEC`), attraverso l'interoperabilità zero-copy D3D12/CUDA per RTX Video SDK (`VSR` + `TrueHDR`), il packaging P010 fuso in CUDA, fino alla codifica hardware (`NVENC`), con zero readback dell'anteprima (`D2H == 0 B`) tramite DirectComposition.
- **Interpolazione di fotogrammi reale a doppio percorso**: il percorso A usa il flusso ottico hardware NVOFA nativo del driver con compensazione del movimento PTX; il percorso B usa l'inferenza di deep learning con TensorRT 10.13.3.9 + RIFE v4.25. Entrambi risiedono nel plugin isolato `rtx_ngx_bridge.dll` e condividono un unico contesto CUDA `D3D12Interop`, con bypass dei duplicati in caso di taglio netto di scena.
- **Codifica hardware AV1 10-bit predefinita**: codifica AV1 10-bit HDR10 moderna per impostazione predefinita su NVIDIA Ada Lovelace / Blackwell (>= sm_89), con fallback automatico graduale a HEVC Main10 su architetture RTX precedenti.
- **Schema di parametri condiviso**: un solo kParamDescriptors guida Win32, WebUI e CLI con campi, valori predefiniti, intervalli e flag di comando condivisi.
- **Workstation professionale Win32 "3+1" a quattro stati**: UI nativa in NVIDIA Signature Green (`#76B900`) con la matrice di transcodifica `[1] Encoder`, la riproduzione di revisione `[2] Player`, la timeline a quattro tracce `[3] NLE` sulla base temporale **706,305,600,000 Hz Flicks**, esatta per NTSC e senza perdite, e la quarta forma `+1` (associazione dei file video per l'apertura con doppio clic nella riproduzione rapida VSR dinamica a schermo intero senza bordi).
- **Cambio di lingua bilingue**: Win32 passa dall'inglese al cinese con Ctrl+L.
- **Eseguibile singolo autonomo e logging su DebugView**: FFmpeg statico potato con precisione chirurgica (filtri bitstream `libavformat`/`libavcodec`) collegato staticamente; la diagnostica in tempo reale scorre tramite `OutputDebugStringW` (`[CineRTX]`) senza file di log su disco.

---

## Avvio rapido

### 1. Workstation nativa Win32 "3+1" (Windows)

Eseguire `CineRTX.exe` senza argomenti per avviare la workstation nativa a quattro stati:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: matrice di transcodifica SSOT a 20 parametri con drag & drop.
- `[2] Player`: riproduzione di revisione; `[3] NLE`: modifica a quattro tracce sulla timeline Flicks.
- `+1` quarta forma: associare i file video a `CineRTX.exe` e fare doppio clic per aprire la riproduzione rapida VSR dinamica a schermo intero senza bordi.
- **Cambio di lingua istantaneo**: premere `Ctrl+L` per passare dall'inglese al cinese in luogo.

### 2. Workstation WebUI v3 nel browser (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
Il bridge JSON senza dipendenze comunica con `CineRTX.exe` tramite `--schema-json` e `--session-stdio` — stessi parametri, stessi stati.

### 3. Interfaccia a riga di comando (CLI unificata a singolo EXE)
Usare `CineRTX.exe` con `--headless` o con argomenti di transcodifica (carica zero DLL GUI in modalità headless):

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

### 4. Diagnostica in tempo reale con DebugView
Avviare Sysinternals DebugView, abilitare "Capture Win32 + Global Win32" e filtrare `[CineRTX]` — ogni evento di decodifica/codifica/probe scorre lì in tempo reale, in entrambe le lingue dell'interfaccia.

---

## Compilazione dal sorgente

### Requisiti
- **SO**: Windows 10/11 a 64 bit
- **Compilatore**: Visual Studio 2026 / 2022 (MSVC 19.51+; il preset Windows attuale usa /std:c++latest, /W4 /WX e /arch:AVX2, mentre CMake richiede il livello di linguaggio C++23), oppure il toolchain Zig 0.13 incluso
- **Sistema di build**: CMake 3.25+ e Ninja
- **Hardware**: NVIDIA GeForce RTX Serie 30 / 40 / 50 o GPU professionale RTX
- **Driver**: NVIDIA Game Ready / Studio Driver 550.00+ (621.24+ WHQL consigliato per la Serie RTX 50)

### Passaggi di compilazione e verifica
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

I binari vengono generati in `.vs/build/cmake/<preset>/` (vedere `CMakePresets.json`).

---

## Creazione di una release portatile

Per creare un pacchetto di rilascio pulito e autonomo (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Genera `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` con manifest SHA-256 e istruzioni.

---

## Panoramica dell'architettura

```
 [ Contenitore video di input (MP4/MKV) ]
                |
                v  (Demuxer FFmpeg statico)
 [ Pacchetti bitstream compressi ] -------> [ Copia del flusso audio ]
                |                                     |
                v                                     |
 [ Decodificatore NVDEC ] (cuvidMapVideoFrame64)      |
                |                                     |
                v  (Memoria del dispositivo NV12)     |
 [ Interpolazione reale a doppio percorso ]           |
   (flusso ottico NVOFA | TensorRT RIFE)              |
                |                                     |
                v                                     |
 [ Interoperabilità zero-copy D3D12 / CUDA ]          |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (ponte NGX)              |
                |                                     |
                v  (Superficie RGBA16F)               |
 [ Kernel CUDA di packaging P010 fuso ]               |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ Codificatore hardware NVENC ]                      |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Muxer FFmpeg statico (av1C / HVCC Extradata + pass-through audio) ]
                |
                v
 [ Output 4K HDR10 rimasterizzato (MP4/MKV) ]
```

---

## Licenze e conformità open source

- Il codice del motore principale è concesso in licenza **GPL-3.0-or-later WITH Plugin-Exception** (vedere [LICENSE](../../LICENSE) e [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- I componenti proprietari dell'SDK NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) operano dietro rigorosi confini dinamici regolati dalla Plugin-Exception.
