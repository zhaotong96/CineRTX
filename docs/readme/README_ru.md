# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Точка входа для инженеров: [SPEC.md](../SPEC.md) — текущий общепроектный контракт. Более старые документы Phase являются историческими записями и могут описывать устаревшие базовые линии.

> Движок ремастеринга видео и NLE нового поколения на чистом GPU для NVIDIA RTX (`v0.5.0`). Конвейер аппаратного обеспечения с нулевым копированием объединяет NVDEC, RTX Video Super Resolution (VSR), обратное тональное отображение TrueHDR, двухпутевую настоящую интерполяцию кадров (оптический поток NVOFA + глубокое обучение TensorRT RIFE) и аппаратное кодирование NVENC AV1/HEVC 10-bit — поставляется через три изоморфные рабочие станции (нативная Win32 / WebUI / headless CLI), управляемые единым контрактом параметров SSOT.

---

## Основные возможности (архитектура `v0.5.0` Phase 13)

- **База языка C++23**: CMake запрашивает cxx_std_23; текущий пресет MSVC использует /std:c++latest. Аудиты CMake ограничивают число обоснованных именованных типов 35, а Core Engine Pure SLOC — 23,000; перед публикацией измеренных значений текущий checkout необходимо перепроверить.
- **Минимальный статический след системных DLL в одном EXE**:
  - **Единый исполняемый файл (`CineRTX.exe`)**: строго **2 физические системные DLL** (`kernel32.dll`, `ws2_32.dll`) + 1 API Set синхронизации STL MSVC (`api-ms-win-core-synch-l1-2-0.dll`) — ноль статических импортов `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` и `advapi32.dll`.
  - Все API GUI/D3D12/Audio/NVOF/NGX загружаются по требованию через `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; вызовы CLI с `--headless` загружают ноль DLL GUI.
- **Конвейер с нулевым копированием полностью на GPU**: кадры видео на 100 % находятся в памяти устройства GPU — от декодирования (`NVDEC`), через взаимодействие D3D12/CUDA с нулевым копированием для RTX Video SDK (`VSR` + `TrueHDR`), объединённую упаковку P010 в CUDA, до аппаратного кодирования (`NVENC`) — с нулевым чтением предпросмотра (`D2H == 0 B`) через DirectComposition.
- **Двухпутевая настоящая интерполяция кадров**: маршрут A использует нативный аппаратный оптический поток NVOFA драйвера с компенсацией движения на PTX; маршрут B — вывод глубокого обучения TensorRT 10.13.3.9 + RIFE v4.25. Оба маршрута находятся внутри изолированного плагина `rtx_ngx_bridge.dll` и используют один контекст CUDA `D3D12Interop`, с обходом дубликатов при резкой смене сцены.
- **Аппаратное кодирование AV1 10-bit по умолчанию**: современное кодирование AV1 10-bit HDR10 по умолчанию на NVIDIA Ada Lovelace / Blackwell (>= sm_89) с автоматическим плавным откатом к HEVC Main10 на более ранних архитектурах RTX.
- **Общая схема параметров**: единый kParamDescriptors управляет Win32, WebUI и CLI с общими полями, значениями по умолчанию, диапазонами и флагами команд.
- **Профессиональная рабочая станция Win32 "3+1" с четырьмя состояниями**: нативный интерфейс в фирменном зелёном цвете NVIDIA (`#76B900`) с матрицей транскодирования `[1] Encoder`, воспроизведением для проверки `[2] Player`, четырёхдорожечной временной шкалой `[3] NLE` на безубыточной временной базе **706,305,600,000 Hz Flicks**, точной для NTSC, и четвёртой формой `+1` (связывание видеофайлов для открытия двойным щелчком в быстром воспроизведении с динамическим VSR на весь экран без рамки).
- **Переключение двух языков**: Win32 переключается между английским и китайским по Ctrl+L.
- **Единый автономный исполняемый файл и журналирование в DebugView**: статически скомпонованный FFmpeg, радикально урезанный (фильтры битовых потоков `libavformat`/`libavcodec`); оперативная диагностика выводится через `OutputDebugStringW` (`[CineRTX]`) без файлов журнала на диске.

---

## Быстрый старт

### 1. Нативная рабочая станция Win32 "3+1" (Windows)

Запустите `CineRTX.exe` без аргументов, чтобы открыть нативную рабочую станцию с четырьмя состояниями:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: матрица транскодирования SSOT с 20 параметрами и поддержкой перетаскивания.
- `[2] Player`: воспроизведение для проверки; `[3] NLE`: четырёхдорожечное редактирование на временной шкале Flicks.
- `+1` четвёртая форма: свяжите видеофайлы с `CineRTX.exe` и откройте их двойным щелчком для быстрого воспроизведения с динамическим VSR на весь экран без рамки.
- **Горячее переключение языка**: нажмите `Ctrl+L`, чтобы переключиться между английским и китайским на месте.

### 2. Рабочая станция WebUI v3 в браузере (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
Мост JSON без зависимостей взаимодействует с `CineRTX.exe` через `--schema-json` и `--session-stdio` — одинаковые параметры, одинаковые состояния.

### 3. Интерфейс командной строки (единый CLI в одном EXE)
Используйте `CineRTX.exe` с `--headless` или с аргументами транскодирования (в режиме headless загружается ноль DLL GUI):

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

### 4. Оперативная диагностика через DebugView
Запустите Sysinternals DebugView, включите "Capture Win32 + Global Win32" и установите фильтр `[CineRTX]` — все события декодирования/кодирования/зондирования выводятся туда в реальном времени на обоих языках интерфейса.

---

## Сборка из исходного кода

### Требования
- **ОС**: Windows 10/11 64-bit
- **Компилятор**: Visual Studio 2026 / 2022 (MSVC 19.51+; текущий Windows-пресет использует /std:c++latest, /W4 /WX и /arch:AVX2, в то время как CMake запрашивает уровень языка C++23), либо поставляемый набор инструментов Zig 0.13
- **Система сборки**: CMake 3.25+ и Ninja
- **Оборудование**: NVIDIA GeForce RTX 30 / 40 / 50 Series или профессиональная GPU RTX
- **Драйвер**: NVIDIA Game Ready / Studio Driver 550.00+ (для RTX 50 Series рекомендуется 621.24+ WHQL)

### Шаги сборки и аудита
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

Бинарные файлы находятся в `.vs/build/cmake/<preset>/` (см. `CMakePresets.json`).

---

## Упаковка портативного выпуска

Чтобы создать чистый автономный пакет выпуска (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Создаёт `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` с манифестами SHA-256 и инструкциями.

---

## Обзор архитектуры

```
 [ Входной контейнер видео (MP4/MKV) ]
                |
                v  (Статический демультиплексор FFmpeg)
 [ Сжатые пакеты битового потока ] -------> [ Копирование аудиопотока ]
                |                                     |
                v                                     |
 [ Декодер NVDEC ] (cuvidMapVideoFrame64)             |
                |                                     |
                v  (Память устройства NV12)           |
 [ Двухпутевая настоящая интерполяция ]               |
   (оптический поток NVOFA | TensorRT RIFE)           |
                |                                     |
                v                                     |
 [ Взаимодействие D3D12/CUDA без копирования ]        |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (мост NGX)               |
                |                                     |
                v  (Поверхность RGBA16F)              |
 [ Объединённое ядро упаковки P010 в CUDA ]           |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ Аппаратный кодер NVENC ]                           |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Статический мультиплексор FFmpeg (av1C / HVCC Extradata + передача аудио без изменений) ]
                |
                v
 [ Ремастерированный вывод 4K HDR10 (MP4/MKV) ]
```

---

## Лицензирование и соответствие требованиям открытого ПО

- Код ядра движка распространяется по лицензии **GPL-3.0-or-later WITH Plugin-Exception** (см. [LICENSE](../../LICENSE) и [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- Проприетарные компоненты SDK NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) работают за строгими динамическими границами, определяемыми Plugin-Exception.
