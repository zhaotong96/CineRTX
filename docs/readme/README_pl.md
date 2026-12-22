# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Punkt wejścia dla inżynierów: [SPEC.md](../SPEC.md) jest aktualnym kontraktem obowiązującym w całym projekcie. Starsze dokumenty Phase to zapisy historyczne i mogą opisywać nieaktualne już wartości bazowe.

> Silnik nowej generacji do remasteringu wideo i montażu NLE w czystym GPU dla kart NVIDIA RTX (`v0.5.0`). Bezstratna (zero-copy) sprzętowa potokowość integrująca NVDEC, RTX Video Super Resolution (VSR), odwrotne mapowanie tonów TrueHDR, dwuścieżkową prawdziwą interpolację klatek (NVOFA optical flow + TensorRT RIFE) oraz sprzętowe kodowanie NVENC AV1/HEVC 10-bit — dostarczana za pośrednictwem trzech izomorficznych stacji roboczych (natywna Win32 / WebUI / CLI bez interfejsu), sterowanych jednym kontraktem parametrów SSOT.

---

## Najważniejsze cechy (architektura `v0.5.0` Phase 13)

- **Bazowy język C++23**: CMake żąda cxx_std_23; aktualny preset MSVC używa /std:c++latest. Audyty CMake egzekwują maksymalnie 35 uzasadnionych nazwanych typów oraz maksymalnie 23,000 Core Engine Pure SLOC; przed podaniem zmierzonych liczb należy ponownie przeprowadzić audyt bieżącego checkoutu.
- **Minimalny statyczny ślad systemowych DLL dla jednego EXE**:
  - **Ujednolicony plik wykonywalny (`CineRTX.exe`)**: Ściśle **2 fizyczne systemowe DLL** (`kernel32.dll`, `ws2_32.dll`) + 1 zestaw API synchronizacji MSVC STL (`api-ms-win-core-synch-l1-2-0.dll`) — zero statycznych importów `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` czy `advapi32.dll`.
  - Wszystkie interfejsy API GUI/D3D12/Audio/NVOF/NGX są ładowane na żądanie przez `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; wywołania CLI z `--headless` ładują zero DLL GUI.
- **Czysto-GPU potok zero-copy**: Klatki wideo w 100% przebywają w pamięci urządzenia GPU — od dekodowania (`NVDEC`), przez bezstratną współpracę D3D12/CUDA dla RTX Video SDK (`VSR` + `TrueHDR`), scalone pakowanie CUDA P010, po sprzętowe kodowanie (`NVENC`) — przy zerowym odczycie podglądu (`D2H == 0 B`) poprzez DirectComposition.
- **Dwuścieżkowa prawdziwa interpolacja klatek**: Ścieżka A wykorzystuje natywny dla sterownika sprzętowy optical flow NVOFA z kompensacją ruchu PTX; ścieżka B wykorzystuje wnioskowanie głębokiego uczenia TensorRT 10.13.3.9 + RIFE v4.25. Obie znajdują się w odizolowanej wtyczce `rtx_ngx_bridge.dll` i współdzielą jeden kontekst CUDA `D3D12Interop`, z twardym pomijaniem duplikatów przy cięciu sceny.
- **Domyślne sprzętowe kodowanie AV1 10-bit**: Nowoczesne kodowanie AV1 10-bit HDR10 domyślnie na NVIDIA Ada Lovelace / Blackwell (>= sm_89), z automatycznym, łagodnym przejściem na HEVC Main10 na starszych architekturach RTX.
- **Wspólny schemat parametrów**: Jeden kParamDescriptors steruje Win32, WebUI i CLI, zapewniając wspólne pola, wartości domyślne, zakresy i flagi poleceń.
- **Natywna stacja robocza Win32 "3+1" w czterech stanach**: Interfejs w kolorze NVIDIA Signature Green (`#76B900`) z matrycą transkodowania `[1] Encoder`, odtwarzaniem kontrolnym `[2] Player`, czterośladową osią czasu `[3] NLE` na **706,305,600,000 Hz Flicks** — bezstratnej, dokładnej bazie czasowej NTSC — oraz `+1` czwartą formą (dwuklik skojarzenia pliku wideo uruchamia szybkie odtwarzanie VSR na pełnym ekranie bez ramki).
- **Przełączanie języków dwujęzycznych**: Win32 przełącza się między angielskim i chińskim za pomocą Ctrl+L.
- **Samowystarczalny pojedynczy plik wykonywalny i logowanie DebugView**: Chirurgicznie okrojony statyczny FFmpeg (`libavformat`/`libavcodec` filtry strumienia bitów) połączony statycznie; diagnostyka na żywo przez `OutputDebugStringW` (`[CineRTX]`) bez plików dziennika na dysku.

---

## Szybki start

### 1. Natywna stacja robocza Win32 "3+1" (Windows)

Uruchom `CineRTX.exe` bez argumentów, aby otworzyć natywną stację roboczą w czterech stanach:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: 20-parametrowa matryca transkodowania SSOT z obsługą przeciągania i upuszczania.
- `[2] Player`: odtwarzanie kontrolne; `[3] NLE`: czterośladowy montaż na osi czasu Flicks.
- `+1` czwarta forma: skojarz pliki wideo z `CineRTX.exe` i kliknij dwukrotnie, aby otworzyć szybkie odtwarzanie VSR na pełnym ekranie bez ramki.
- **Szybka zmiana języka**: Naciśnij `Ctrl+L`, aby w miejscu przełączyć się między angielskim i chińskim.

### 2. Stacja robocza WebUI v3 w przeglądarce (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
Most JSON bez zależności komunikuje się z `CineRTX.exe` przez `--schema-json` i `--session-stdio` — identyczne parametry, identyczne stany.

### 3. Interfejs wiersza poleceń (ujednolicony CLI z jednym EXE)
Użyj `CineRTX.exe` z `--headless` lub argumentami transkodowania (w trybie bezgłowym ładuje zero DLL GUI):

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

### 4. Diagnostyka na żywo w DebugView
Uruchom Sysinternals DebugView, włącz "Capture Win32 + Global Win32" i filtruj `[CineRTX]` — wszystkie zdarzenia dekodowania/kodowania/probowania płyną tam na żywo, w obu językach interfejsu.

---

## Kompilacja ze źródła

### Wymagania
- **System operacyjny**: Windows 10/11 64-bit
- **Kompilator**: Visual Studio 2026 / 2022 (MSVC 19.51+; aktualny preset Windows używa /std:c++latest, /W4 /WX oraz /arch:AVX2, podczas gdy CMake żąda poziomu języka C++23), lub dołączony zestaw narzędzi Zig 0.13
- **System kompilacji**: CMake 3.25+ i Ninja
- **Sprzęt**: NVIDIA GeForce RTX 30 / 40 / 50 Series lub profesjonalna GPU RTX
- **Sterownik**: NVIDIA Game Ready / Studio Driver 550.00+ (zalecane 621.24+ WHQL dla RTX 50 Series)

### Kompilacja i audyt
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

Pliki binarne trafiają do `.vs/build/cmake/<preset>/` (patrz `CMakePresets.json`).

---

## Pakowanie przenośnej wersji

Aby utworzyć czysty, samodzielny pakiet wydania (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Generuje `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` wraz z manifestami SHA-256 i instrukcjami.

---

## Przegląd architektury

```
 [ Kontener wideo wejściowy (MP4/MKV) ]
                |
                v  (Statyczny demukser FFmpeg)
 [ Skompresowane pakiety strumienia bitów ] --------> [ Kopia strumienia audio ]
                |                                     |
                v                                     |
 [ Dekoder NVDEC ] (cuvidMapVideoFrame64)             |
                |                                     |
                v  (Pamięć urządzenia NV12)           |
 [ Dwuścieżkowa prawdziwa interpolacja ]              |
   (NVOFA optical flow | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ Współpraca D3D12 / CUDA zero-copy ]                |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (NGX Bridge)             |
                |                                     |
                v  (Powierzchnia RGBA16F)             |
 [ Scalony kernel pakowania CUDA P010 ]               |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ Sprzętowy koder NVENC ]                            |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Statyczny muxer FFmpeg (av1C / HVCC Extradata + Audio Passthrough) ]
                |
                v
 [ Zremasterowany wynik 4K HDR10 (MP4/MKV) ]
```

---

## Licencjonowanie i zgodność z oprogramowaniem open source

- Kod silnika jest na licencji **GPL-3.0-or-later WITH Plugin-Exception** (patrz [LICENSE](../../LICENSE) i [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- Własnościowe komponenty SDK firmy NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) działają za ścisłymi granicami dynamicznymi określonymi przez Plugin-Exception.
