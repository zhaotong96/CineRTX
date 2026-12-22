# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Punto de entrada para ingenieros: [SPEC.md](../SPEC.md) es el contrato actual de todo el proyecto. Los documentos de Phase anteriores son registros históricos y pueden describir bases ya superadas.

> Motor de remasterización de vídeo y NLE de nueva generación, 100 % GPU, para NVIDIA RTX (`v0.5.0`). Canalización hardware zero-copy que integra NVDEC, RTX Video Super Resolution (VSR), el mapeo inverso de tonos TrueHDR, la interpolación de fotogramas real de doble vía (flujo óptico NVOFA + inferencia de aprendizaje profundo TensorRT RIFE) y la codificación hardware AV1/HEVC 10-bit de NVENC — entregado a través de tres estaciones de trabajo isomórficas (Win32 nativa / WebUI / CLI headless), gobernadas por un único contrato de parámetros SSOT.

---

## Aspectos destacados (arquitectura `v0.5.0` Phase 13)

- **Línea base del lenguaje C++23**: CMake solicita cxx_std_23; el preset actual de MSVC usa /std:c++latest. Las auditorías de CMake exigen como máximo 35 tipos con nombre justificados y un máximo de 23,000 líneas de Core Engine Pure SLOC; la checkout actual debe volver a auditarse antes de informar recuentos medidos.
- **Huella mínima de DLL del sistema importadas estáticamente en un único EXE**:
  - **Ejecutable unificado (`CineRTX.exe`)**: estrictamente **2 DLL físicas del sistema** (`kernel32.dll`, `ws2_32.dll`) + 1 API Set de sincronización de la STL de MSVC (`api-ms-win-core-synch-l1-2-0.dll`) — cero importaciones estáticas de `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` o `advapi32.dll`.
  - Todas las API de GUI/D3D12/Audio/NVOF/NGX se cargan bajo demanda mediante `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; las invocaciones CLI con `--headless` cargan cero DLL de GUI.
- **Canalización zero-copy 100 % GPU**: los fotogramas de vídeo residen al 100 % en la memoria del dispositivo GPU desde la decodificación (`NVDEC`), pasan por la interoperación zero-copy D3D12/CUDA para RTX Video SDK (`VSR` + `TrueHDR`), por el empaquetado P010 fusionado en CUDA, hasta la codificación hardware (`NVENC`), con cero lecturas de vuelta de la vista previa (`D2H == 0 B`) mediante DirectComposition.
- **Interpolación de fotogramas real de doble vía**: la ruta A usa el flujo óptico hardware NVOFA nativo del controlador con compensación de movimiento PTX; la ruta B usa inferencia de aprendizaje profundo con TensorRT 10.13.3.9 + RIFE v4.25. Ambas residen dentro del plugin aislado `rtx_ngx_bridge.dll` y comparten un único contexto CUDA `D3D12Interop`, con desvío de duplicados ante cortes duros de escena.
- **Codificación hardware AV1 10-bit por defecto**: codificación AV1 10-bit HDR10 moderna por defecto en NVIDIA Ada Lovelace / Blackwell (>= sm_89), con respaldo automático y transparente a HEVC Main10 en arquitecturas RTX anteriores.
- **Esquema de parámetros compartido**: un único kParamDescriptors gobierna Win32, WebUI y CLI con campos, valores por defecto, rangos y flags de comando compartidos.
- **Estación de trabajo profesional Win32 "3+1" de cuatro estados**: interfaz nativa en NVIDIA Signature Green (`#76B900`) con la matriz de transcodificación `[1] Encoder`, la reproducción de revisión `[2] Player`, la línea de tiempo de cuatro pistas `[3] NLE` sobre la base temporal **706,305,600,000 Hz Flicks**, exacta para NTSC y sin pérdidas, y la cuarta forma `+1` (asociación de archivos de vídeo para abrir con doble clic la reproducción rápida VSR dinámica a pantalla completa sin bordes).
- **Cambio de idioma bilingüe**: Win32 alterna entre inglés y chino con Ctrl+L.
- **Ejecutable único autónomo y registro en DebugView**: FFmpeg estático recortado con precisión quirúrgica (filtros de bitstream `libavformat`/`libavcodec`) enlazado estáticamente; los diagnósticos en vivo fluyen por `OutputDebugStringW` (`[CineRTX]`) sin archivos de registro en disco.

---

## Inicio rápido

### 1. Estación de trabajo Win32 nativa "3+1" (Windows)

Ejecute `CineRTX.exe` sin argumentos para iniciar la estación nativa de cuatro estados:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: matriz de transcodificación SSOT de 20 parámetros con arrastrar y soltar.
- `[2] Player`: reproducción de revisión; `[3] NLE`: edición de cuatro pistas en la línea de tiempo Flicks.
- `+1` cuarta forma: asocie los archivos de vídeo con `CineRTX.exe` y haga doble clic para abrir la reproducción rápida VSR dinámica a pantalla completa sin bordes.
- **Cambio de idioma en caliente**: pulse `Ctrl+L` para alternar entre inglés y chino en el mismo lugar.

### 2. Estación de trabajo WebUI v3 en el navegador (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
El puente JSON sin dependencias se comunica con `CineRTX.exe` mediante `--schema-json` y `--session-stdio` — parámetros idénticos, estados idénticos.

### 3. Interfaz de línea de comandos (CLI unificada de un solo EXE)
Use `CineRTX.exe` con `--headless` o con argumentos de transcodificación (carga cero DLL de GUI en modo headless):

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

### 4. Diagnósticos en vivo con DebugView
Inicie Sysinternals DebugView, active "Capture Win32 + Global Win32" y filtre `[CineRTX]` — cada evento de decodificación, codificación o sondeo fluye allí en tiempo real, en ambos idiomas de la interfaz.

---

## Compilación desde el código fuente

### Requisitos
- **SO**: Windows 10/11 de 64 bits
- **Compilador**: Visual Studio 2026 / 2022 (MSVC 19.51+; el preset actual de Windows usa /std:c++latest, /W4 /WX y /arch:AVX2, mientras CMake solicita el nivel de característica del lenguaje C++23), o el toolchain Zig 0.13 incluido
- **Sistema de compilación**: CMake 3.25+ y Ninja
- **Hardware**: NVIDIA GeForce RTX Serie 30 / 40 / 50 o GPU profesional RTX
- **Controlador**: NVIDIA Game Ready / Studio Driver 550.00+ (se recomienda 621.24+ WHQL para la Serie RTX 50)

### Pasos de compilación y auditoría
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

Los binarios se generan en `.vs/build/cmake/<preset>/` (consulte `CMakePresets.json`).

---

## Empaquetado de una versión portable

Para crear un paquete de versión limpio y autónomo (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Genera `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` junto con manifiestos SHA-256 e instrucciones.

---

## Resumen de la arquitectura

```
 [ Contenedor de vídeo de entrada (MP4/MKV) ]
                |
                v  (Desmultiplexador estático de FFmpeg)
 [ Paquetes de flujo comprimido ] --------> [ Copia de flujo de audio ]
                |                                     |
                v                                     |
 [ Decodificador NVDEC ] (cuvidMapVideoFrame64)       |
                |                                     |
                v  (Memoria de dispositivo NV12)      |
 [ Interpolación real de doble vía ]                  |
   (flujo óptico NVOFA | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ Interoperación zero-copy D3D12 / CUDA ]            |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (puente NGX)             |
                |                                     |
                v  (Superficie RGBA16F)               |
 [ Kernel CUDA de empaquetado P010 fusionado ]        |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ Codificador hardware NVENC ]                       |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Multiplexador estático de FFmpeg (av1C / HVCC Extradata + paso de audio) ]
                |
                v
 [ Salida remasterizada 4K HDR10 (MP4/MKV) ]
```

---

## Licencias y cumplimiento de código abierto

- El código del motor central se distribuye bajo la licencia **GPL-3.0-or-later WITH Plugin-Exception** (consulte [LICENSE](../../LICENSE) y [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- Los componentes propietarios del SDK de NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) se ejecutan detrás de límites dinámicos estrictos regidos por la Plugin-Exception.
