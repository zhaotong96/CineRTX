# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> 엔지니어링 진입점: [SPEC.md](../SPEC.md) 는 현재 프로젝트 전반의 계약입니다. 오래된 Phase 문서는 기록용 문서이며 이미 대체된 기준을 설명할 수 있습니다.

> NVIDIA RTX를 위한 차세대 순수 GPU 비디오 리마스터링 & NLE 엔진 (`v0.5.0`). NVDEC, RTX Video Super Resolution (VSR), TrueHDR 역 톤 매핑, 이중 경로 실제 프레임 보간 (NVOFA 광류 + TensorRT RIFE), NVENC AV1/HEVC 10-bit 하드웨어 인코딩을 통합한 제로카피 하드웨어 파이프라인을 단일 SSOT 매개변수 계약으로 구동되는 세 가지 동형 워크스테이션(Win32 네이티브 / WebUI / 헤드리스 CLI)으로 제공합니다.

---

## 하이라이트 (`v0.5.0` Phase 13 아키텍처)

- **C++23 언어 기준**: CMake는 cxx_std_23을 요청하며 현재 MSVC preset은 /std:c++latest를 사용합니다. CMake 감사는 정당화된 명명 타입을 최대 35개, Core Engine Pure SLOC를 최대 23,000줄로 제한합니다. 측정값을 보고하기 전에 현재 checkout을 다시 감사해야 합니다.
- **단일 EXE 최소 정적 시스템 DLL 발자국**:
  - **통합 실행 파일 (`CineRTX.exe`)**: 정적 링크는 엄격히 **2개의 물리 시스템 DLL**(`kernel32.dll`, `ws2_32.dll`) + 1개의 MSVC STL 동기화 API Set(`api-ms-win-core-synch-l1-2-0.dll`)뿐이며, `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll`, `advapi32.dll` 정적 임포트는 없습니다.
  - 모든 GUI/D3D12/Audio/NVOF/NGX API는 `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`로 필요할 때 로드되며, `--headless` CLI 호출은 GUI DLL을 전혀 로드하지 않습니다.
- **순수 GPU 제로카피 파이프라인**: 비디오 프레임은 디코딩(`NVDEC`)부터 RTX Video SDK(`VSR` + `TrueHDR`)용 D3D12/CUDA 제로카피 상호운용, CUDA 융합 P010 패킹, 하드웨어 인코딩(`NVENC`)까지 100% GPU 디바이스 메모리에 상주하며, DirectComposition을 통해 미리보기 역복사는 없습니다(`D2H == 0 B`).
- **이중 경로 실제 프레임 보간**: 경로 A는 드라이버 기본 NVOFA 하드웨어 광류와 PTX 모션 보상을 사용하고, 경로 B는 TensorRT 10.13.3.9 + RIFE v4.25 딥러닝 추론을 사용합니다. 두 경로는 격리된 `rtx_ngx_bridge.dll` 플러그인 안에 함께 존재하며 단일 `D3D12Interop` CUDA 컨텍스트를 공유하고, 하드 장면 전환 시 중복 프레임을 우회합니다.
- **기본 AV1 10-bit 하드웨어 인코딩**: NVIDIA Ada Lovelace / Blackwell (>= sm_89)에서는 최신 AV1 10-bit HDR10 인코딩을 기본으로 사용하며, 이전 RTX 아키텍처에서는 HEVC Main10으로 자동이고 매끄럽게 폴백합니다.
- **공유 매개변수 스키마**: 단일 kParamDescriptors가 Win32, WebUI, CLI를 구동하며 공유 필드, 기본값, 범위, 명령 플래그를 제공합니다.
- **Win32 "3+1" 4상태 프로 워크스테이션**: NVIDIA Signature Green(`#76B900`) 네이티브 UI, `[1] Encoder` 트랜스코드 매트릭스, `[2] Player` 검토 재생, `[3] NLE`는 **706,305,600,000 Hz Flicks** NTSC 정확·무오차·무손실 타임베이스 위의 4트랙 타임라인, 그리고 `+1` 네 번째 형태(비디오 파일을 연결한 뒤 더블클릭하여 테두리 없는 전체 화면 동적 VSR 빠른 재생)를 제공합니다.
- **이중 언어 전환**: Win32는 Ctrl+L로 영어와 중국어를 전환합니다.
- **자기완결형 단일 실행 파일 & DebugView 로깅**: 외과적 수준으로 다듬은 정적 FFmpeg(`libavformat`/`libavcodec` 비트스트림 필터)를 정적으로 링크하고, 실시간 진단은 `OutputDebugStringW`(`[CineRTX]`)로 스트리밍되며 디스크 로그 파일은 없습니다.

---

## 빠른 시작

### 1. Win32 네이티브 "3+1" 워크스테이션 (Windows)

인수 없이 `CineRTX.exe`를 실행하면 네이티브 4상태 워크스테이션이 시작됩니다:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: 드래그 앤 드롭을 지원하는 20개 매개변수 SSOT 트랜스코드 매트릭스.
- `[2] Player`: 검토 재생; `[3] NLE`: Flicks 타임라인에서 4트랙 편집.
- `+1` 네 번째 형태: 비디오 파일을 `CineRTX.exe`에 연결한 뒤 더블클릭하면 테두리 없는 전체 화면 동적 VSR 빠른 재생이 열립니다.
- **핫 언어 전환**: `Ctrl+L`을 누르면 그 자리에서 영어와 중국어가 전환됩니다.

### 2. WebUI v3 브라우저 워크스테이션 (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
의존성 없는 JSON 브리지가 `--schema-json` 및 `--session-stdio`를 통해 `CineRTX.exe`와 통신합니다——매개변수도 상태도 동일합니다.

### 3. 명령줄 인터페이스 (통합 단일 EXE CLI)
`--headless` 또는 트랜스코드 인수를 붙여 `CineRTX.exe`를 사용하세요(헤드리스 모드에서는 GUI DLL을 전혀 로드하지 않습니다):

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

### 4. DebugView 실시간 진단
Sysinternals DebugView를 실행하고 "Capture Win32 + Global Win32"를 켠 다음 `[CineRTX]`로 필터링하세요——모든 디코드/인코드/프로브 이벤트가 두 UI 언어로 실시간 스트리밍됩니다.

---

## 소스에서 빌드하기

### 요구 사항
- **OS**: Windows 10/11 64-bit
- **컴파일러**: Visual Studio 2026 / 2022(MSVC 19.51+; 현재 Windows preset은 /std:c++latest, /W4 /WX, /arch:AVX2를 사용하며 CMake는 C++23 언어 기능 수준을 요청합니다) 또는 함께 제공되는 Zig 0.13 툴체인
- **빌드 시스템**: CMake 3.25+ 및 Ninja
- **하드웨어**: NVIDIA GeForce RTX 30 / 40 / 50 시리즈 또는 RTX 프로페셔널 GPU
- **드라이버**: NVIDIA Game Ready / Studio Driver 550.00+ (RTX 50 시리즈는 621.24+ WHQL 권장)

### 빌드 및 감사 단계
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

바이너리는 `.vs/build/cmake/<preset>/` 아래에 생성됩니다(`CMakePresets.json` 참조).

---

## 휴대용 릴리스 패키징

깔끔한 독립형 릴리스 패키지(약 34 MB)를 만들려면:
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
SHA-256 매니페스트와 안내 문서가 함께 제공되는 `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip`을 생성합니다.

---

## 아키텍처 개요

```
 [ 입력 비디오 컨테이너 (MP4/MKV) ]
                |
                v  (정적 FFmpeg 디멀서)
 [ 압축 비트스트림 패킷 ] --------------------------------> [ 오디오 스트림 복사 ]
                |                                     |
                v                                     |
 [ NVDEC 디코더 ] (cuvidMapVideoFrame64)                 |
                |                                     |
                v  (디바이스 메모리 NV12)                    |
 [ 이중 경로 실제 보간 ]                                      |
   (NVOFA 광류 | TensorRT RIFE)                         |
                |                                     |
                v                                     |
 [ D3D12 / CUDA 제로카피 상호운용 ]                           |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (NGX 브리지)                |
                |                                     |
                v  (RGBA16F 서페이스)                     |
 [ CUDA 융합 P010 패킹 커널 ]                               |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ NVENC 하드웨어 인코더 ]                                   |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ 정적 FFmpeg 멀서 (av1C / HVCC Extradata + 오디오 패스스루) ]
                |
                v
 [ 리마스터링된 4K HDR10 출력 (MP4/MKV) ]
```

---

## 라이선스 및 오픈소스 준수

- 코어 엔진 코드는 **GPL-3.0-or-later WITH Plugin-Exception** 라이선스입니다([LICENSE](../../LICENSE) 및 [COPYING.EXCEPTION](../../COPYING.EXCEPTION) 참조).
- NVIDIA 독점 SDK 구성 요소(`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`)는 Plugin-Exception이 정한 엄격한 동적 경계 뒤에서 실행됩니다.
