# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Điểm khởi đầu kỹ thuật: [SPEC.md](../SPEC.md) là hợp đồng hiện hành cho toàn bộ dự án. Các tài liệu Phase cũ là hồ sơ lịch sử và có thể mô tả những cơ sở đã bị thay thế.

> Công cụ remastering video và NLE thuần GPU thế hệ mới cho NVIDIA RTX (`v0.5.0`). Pipeline phần cứng zero-copy tích hợp NVDEC, RTX Video Super Resolution (VSR), ánh xạ ngược tông màu TrueHDR, nội suy khung hình thật hai luồng (quang học NVOFA + TensorRT RIFE), và mã hóa phần cứng NVENC AV1/HEVC 10-bit — được cung cấp qua ba workstation đồng cấu trúc (Win32 bản địa / WebUI / CLI headless) do một hợp đồng tham số SSOT duy nhất điều khiển.

---

## Điểm nổi bật (Kiến trúc Phase 13 `v0.5.0`)

- **Cơ sở ngôn ngữ C++23**: CMake yêu cầu cxx_std_23; preset MSVC hiện tại dùng /std:c++latest. Kiểm toán CMake giới hạn tối đa 35 kiểu được đặt tên hợp lý và Core Engine Pure SLOC tối đa 23,000; cần kiểm toán lại bản checkout hiện tại trước khi báo cáo số đo được.
- **Dấu vết nhập DLL hệ thống tĩnh tối thiểu của một EXE duy nhất**:
  - **Tệp thực thi thống nhất (`CineRTX.exe`)**: Nghiêm ngặt **2 DLL hệ thống vật lý** (`kernel32.dll`, `ws2_32.dll`) + 1 API Set đồng bộ STL của MSVC (`api-ms-win-core-synch-l1-2-0.dll`) — không nhập tĩnh `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` hay `advapi32.dll`.
  - Tất cả API GUI/D3D12/Audio/NVOF/NGX được tải theo yêu cầu qua `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; các lời gọi CLI `--headless` không tải DLL GUI nào.
- **Pipeline zero-copy thuần GPU**: Khung video nằm 100% trong bộ nhớ thiết bị GPU từ giải mã (`NVDEC`), qua tương tác zero-copy D3D12/CUDA cho RTX Video SDK (`VSR` + `TrueHDR`), đóng gói P010 hợp nhất bằng CUDA, đến mã hóa phần cứng (`NVENC`), với không có readback xem trước (`D2H == 0 B`) qua DirectComposition.
- **Nội suy khung hình thật hai luồng**: Luồng A dùng luồng quang học phần cứng NVOFA gốc của trình điều khiển với bù chuyển động PTX; Luồng B dùng suy luận học sâu TensorRT 10.13.3.9 + RIFE v4.25. Cả hai nằm trong plugin `rtx_ngx_bridge.dll` cô lập và chia sẻ một ngữ cảnh CUDA `D3D12Interop`, kèm cơ chế bỏ qua bản sao khi cắt cảnh cứng.
- **Mã hóa phần cứng AV1 10-bit mặc định**: Mã hóa AV1 10-bit HDR10 hiện đại theo mặc định trên NVIDIA Ada Lovelace / Blackwell (>= sm_89), với khả năng chuyển về HEVC Main10 tự động và mượt mà trên các kiến trúc RTX cũ hơn.
- **Lược đồ tham số dùng chung**: Một kParamDescriptors điều khiển Win32, WebUI và CLI với các trường, giá trị mặc định, phạm vi và cờ lệnh dùng chung.
- **Workstation chuyên nghiệp bốn trạng thái "3+1" bản địa Win32**: UI bản địa NVIDIA Signature Green (`#76B900`) với ma trận transcode `[1] Encoder`, phát lại xem lại `[2] Player`, dòng thời gian bốn track `[3] NLE` trên cơ sở thời gian lossless chính xác NTSC **706,305,600,000 Hz Flicks**, và hình thái thứ tư `+1` (liên kết tệp video để nhấp đúp mở phát nhanh VSR động toàn màn hình không viền).
- **Chuyển đổi ngôn ngữ song ngữ**: Win32 chuyển giữa tiếng Anh và tiếng Trung bằng Ctrl+L.
- **Tệp thực thi đơn nhất tự chứa và ghi nhật ký DebugView**: FFmpeg tĩnh được cắt tỉa phẫu thuật (bộ lọc bitstream `libavformat`/`libavcodec`) được liên kết tĩnh; chẩn đoán trực tiếp chảy qua `OutputDebugStringW` (`[CineRTX]`) với không có tệp nhật ký trên đĩa.

---

## Bắt đầu nhanh

### 1. Workstation "3+1" bản địa Win32 (Windows)

Chạy `CineRTX.exe` không đối số để khởi chạy workstation bốn trạng thái bản địa:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: ma trận transcode SSOT 20 tham số với kéo và thả.
- `[2] Player`: phát lại xem lại; `[3] NLE`: chỉnh sửa bốn track trên dòng thời gian Flicks.
- Hình thái thứ tư `+1`: liên kết tệp video với `CineRTX.exe` và nhấp đúp để mở phát nhanh VSR động toàn màn hình không viền.
- **Chuyển ngôn ngữ nhanh**: Nhấn `Ctrl+L` để chuyển giữa tiếng Anh và tiếng Trung ngay tại chỗ.

### 2. Workstation trình duyệt WebUI v3 (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
Cầu nối JSON không phụ thuộc trao đổi với `CineRTX.exe` qua `--schema-json` và `--session-stdio` — tham số giống hệt, trạng thái giống hệt.

### 3. Giao diện dòng lệnh (CLI một-EXE thống nhất)
Dùng `CineRTX.exe` với `--headless` hoặc các đối số transcode (không tải DLL GUI nào ở chế độ headless):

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

### 4. Chẩn đoán trực tiếp DebugView
Khởi chạy Sysinternals DebugView, bật "Capture Win32 + Global Win32" và lọc `[CineRTX]` — mọi sự kiện giải mã/mã hóa/dò tìm đều chảy đến đó theo thời gian thực, trong cả hai ngôn ngữ UI.

---

## Xây dựng từ mã nguồn

### Yêu cầu
- **Hệ điều hành**: Windows 10/11 64-bit
- **Trình biên dịch**: Visual Studio 2026 / 2022 (MSVC 19.51+; preset Windows hiện tại dùng /std:c++latest, /W4 /WX và /arch:AVX2 trong khi CMake yêu cầu cấp độ tính năng ngôn ngữ C++23), hoặc bộ công cụ Zig 0.13 đi kèm
- **Hệ thống xây dựng**: CMake 3.25+ và Ninja
- **Phần cứng**: NVIDIA GeForce RTX 30 / 40 / 50 Series hoặc GPU RTX Professional
- **Trình điều khiển**: NVIDIA Game Ready / Studio Driver 550.00+ (khuyến nghị 621.24+ WHQL cho RTX 50 Series)

### Các bước xây dựng và kiểm toán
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

Tệp nhị phân nằm dưới `.vs/build/cmake/<preset>/` (xem `CMakePresets.json`).

---

## Đóng gói bản phát hành di động

Để tạo gói phát hành sạch, độc lập (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Tạo `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` kèm bảng kê SHA-256 và hướng dẫn.

---

## Tổng quan kiến trúc

```
 [ Thùng chứa video đầu vào (MP4/MKV) ]
                |
                v  (Bộ tách luồng FFmpeg tĩnh)
 [ Các gói bitstream nén ]        --------> [ Sao chép luồng âm thanh ]
                |                                     |
                v                                     |
 [ Bộ giải mã NVDEC ] (cuvidMapVideoFrame64)          |
                |                                     |
                v  (Bộ nhớ thiết bị NV12)             |
 [ Nội suy thật hai luồng ]                           |
   (luồng quang học NVOFA | TensorRT RIFE)            |
                |                                     |
                v                                     |
 [ Tương tác zero-copy D3D12 / CUDA ]                 |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (Cầu nối NGX)            |
                |                                     |
                v  (Bề mặt RGBA16F)                   |
 [ Nhân đóng gói P010 hợp nhất CUDA ]                 |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ Bộ mã hóa phần cứng NVENC ]                        |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Bộ ghép FFmpeg tĩnh (Extradata av1C / HVCC + Audio Passthrough) ]
                |
                v
 [ Đầu ra 4K HDR10 đã remaster (MP4/MKV) ]
```

---

## Cấp phép và tuân thủ mã nguồn mở

- Mã lõi engine được cấp phép theo **GPL-3.0-or-later WITH Plugin-Exception** (xem [LICENSE](../../LICENSE) và [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- Các thành phần SDK độc quyền của NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) chạy sau các ranh giới động nghiêm ngặt được quản lý bởi Plugin-Exception.
