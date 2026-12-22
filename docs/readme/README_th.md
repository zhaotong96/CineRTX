# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> จุดเริ่มต้นสำหรับวิศวกร: [SPEC.md](../SPEC.md) คือสัญญาปัจจุบันของทั้งโปรเจกต์ เอกสาร Phase เก่าเป็นบันทึกทางประวัติศาสตร์และอาจอธิบายฐานที่ถูกแทนที่แล้ว

> เอนจิน remastering วิดีโอและ NLE แบบ GPU ล้วนรุ่นใหม่สำหรับ NVIDIA RTX (`v0.5.0`) pipeline ฮาร์ดแวร์แบบ zero-copy ที่ผสาน NVDEC, RTX Video Super Resolution (VSR), การแปลงโทนสีผกผัน TrueHDR, การแทรกเฟรมจริงแบบสองเส้นทาง (การไหลเชิงแสง NVOFA + TensorRT RIFE), และการเข้ารหัสฮาร์ดแวร์ NVENC AV1/HEVC 10-bit — ส่งมอบผ่านสามเวิร์กสเตชันแบบไอโซมอร์ฟิก (Win32 แบบดั้งเดิม / WebUI / CLI แบบ headless) ซึ่งขับเคลื่อนด้วยสัญญาพารามิเตอร์ SSOT เดียว

---

## ไฮไลต์ (สถาปัตยกรรม Phase 13 `v0.5.0`)

- **ฐานภาษา C++23**: CMake ขอ cxx_std_23; preset MSVC ปัจจุบันใช้ /std:c++latest การตรวจสอบ CMake บังคับใช้ไม่เกิน 35 ประเภทที่ตั้งชื่ออย่างมีเหตุผลและ Core Engine Pure SLOC ไม่เกิน 23,000; ต้องตรวจสอบ checkout ปัจจุบันอีกครั้งก่อนรายงานจำนวนที่วัดได้
- **รอยนำเข้า DLL ระบบแบบคงที่น้อยที่สุดของ EXE เดียว**:
  - **ไฟล์ปฏิบัติการรวม (`CineRTX.exe`)**: เข้มงวด **DLL ระบบจริง 2 ตัว** (`kernel32.dll`, `ws2_32.dll`) + 1 MSVC STL synchronization API Set (`api-ms-win-core-synch-l1-2-0.dll`) — ไม่มีการนำเข้าแบบคงที่ของ `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` หรือ `advapi32.dll`
  - API GUI/D3D12/Audio/NVOF/NGX ทั้งหมดโหลดตามความต้องการผ่าน `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; การเรียก CLI แบบ `--headless` โหลด DLL GUI เป็นศูนย์
- **ไปป์ไลน์ zero-copy แบบ GPU ล้วน**: เฟรมวิดีโออยู่ในหน่วยความจำอุปกรณ์ GPU 100% ตั้งแต่การถอดรหัส (`NVDEC`) ผ่านการทำงานร่วมแบบ zero-copy ของ D3D12/CUDA สำหรับ RTX Video SDK (`VSR` + `TrueHDR`) การจัดแพ็ก P010 แบบผสานด้วย CUDA ไปจนถึงการเข้ารหัสฮาร์ดแวร์ (`NVENC`) โดยไม่มีการอ่านกลับตัวอย่าง (`D2H == 0 B`) ผ่าน DirectComposition
- **การแทรกเฟรมจริงแบบสองเส้นทาง**: เส้นทาง A ใช้การไหลเชิงแสงฮาร์ดแวร์ NVOFA แบบดั้งเดิมของไดรเวอร์พร้อมการชดเชยการเคลื่อนที่ PTX; เส้นทาง B ใช้อนุมานการเรียนรู้เชิงลึก TensorRT 10.13.3.9 + RIFE v4.25 ทั้งสองอยู่ภายในปลั๊กอิน `rtx_ngx_bridge.dll` ที่แยกขาดและใช้บริบท CUDA `D3D12Interop` ร่วมกัน โดยมีการข้ามการทำซ้ำเมื่อตัดฉากแบบ hard cut
- **การเข้ารหัสฮาร์ดแวร์ AV1 10-bit เป็นค่าเริ่มต้น**: เข้ารหัส AV1 10-bit HDR10 แบบสมัยใหม่เป็นค่าเริ่มต้นบน NVIDIA Ada Lovelace / Blackwell (>= sm_89) และถอยกลับไป HEVC Main10 โดยอัตโนมัติอย่างนุ่มนวลบนสถาปัตยกรรม RTX รุ่นก่อนหน้า
- **สคีมาพารามิเตอร์ร่วม**: kParamDescriptors ตัวเดียวขับเคลื่อน Win32, WebUI และ CLI ด้วยฟิลด์ ค่าเริ่มต้น ช่วงค่า และแฟล็กคำสั่งที่ใช้ร่วมกัน
- **เวิร์กสเตชันโปรสี่สถานะ "3+1" แบบ Win32 ดั้งเดิม**: UI ดั้งเดิม NVIDIA Signature Green (`#76B900`) พร้อมเมทริกซ์ transcode `[1] Encoder` การเล่นตรวจทาน `[2] Player` ไทม์ไลน์สี่แทร็ก `[3] NLE` บนฐานเวลาไร้การสูญเสียที่แม่นยำตาม NTSC **706,305,600,000 Hz Flicks** และรูปที่สี่ `+1` (การเชื่อมโยงไฟล์วิดีโอเพื่อดับเบิลคลิกเปิดการเล่นเร็ว VSR แบบไดนามิกเต็มหน้าจอไร้ขอบ)
- **การสลับภาษาสองภาษา**: Win32 สลับระหว่างภาษาอังกฤษและภาษาจีนด้วย Ctrl+L
- **ไฟล์ปฏิบัติการเดียวแบบพึ่งพาตัวเองและการบันทึก DebugView**: FFmpeg แบบคงที่ที่ตัดแต่งอย่างแม่นยำ (ตัวกรอง bitstream `libavformat`/`libavcodec`) ถูกเชื่อมโยงแบบคงที่; การวินิจฉัยแบบสดไหลผ่าน `OutputDebugStringW` (`[CineRTX]`) โดยไม่มีไฟล์บันทึกบนดิสก์

---

## เริ่มต้นอย่างรวดเร็ว

### 1. เวิร์กสเตชัน "3+1" แบบ Win32 ดั้งเดิม (Windows)

รัน `CineRTX.exe` โดยไม่ระบุอาร์กิวเมนต์เพื่อเปิดเวิร์กสเตชันสี่สถานะแบบดั้งเดิม:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: เมทริกซ์ transcode SSOT 20 พารามิเตอร์พร้อมลากและวาง
- `[2] Player`: การเล่นตรวจทาน; `[3] NLE`: การตัดต่อสี่แทร็กบนไทม์ไลน์ Flicks
- รูปที่สี่ `+1`: เชื่อมโยงไฟล์วิดีโอด้วย `CineRTX.exe` แล้วดับเบิลคลิกเพื่อเปิดการเล่นเร็ว VSR แบบไดนามิกเต็มหน้าจอไร้ขอบ
- **สลับภาษาด่วน**: กด `Ctrl+L` เพื่อสลับระหว่างภาษาอังกฤษและภาษาจีนทันที

### 2. เวิร์กสเตชันเบราว์เซอร์ WebUI v3 (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
สะพาน JSON ที่ไม่ต้องพึ่งพาใด ๆ สื่อสารกับ `CineRTX.exe` ผ่าน `--schema-json` และ `--session-stdio` — พารามิเตอร์เหมือนกัน สถานะเหมือนกัน

### 3. อินเทอร์เฟซบรรทัดคำสั่ง (CLI แบบ EXE เดียวรวมศูนย์)
ใช้ `CineRTX.exe` กับ `--headless` หรืออาร์กิวเมนต์ transcode (โหลด DLL GUI เป็นศูนย์ในโหมด headless):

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

### 4. การวินิจฉัยแบบสดด้วย DebugView
เปิด Sysinternals DebugView เปิดใช้ "Capture Win32 + Global Win32" และกรอง `[CineRTX]` — ทุกเหตุการณ์ถอดรหัส/เข้ารหัส/ตรวจสอบไหลมายังที่นั่นแบบเรียลไทม์ในทั้งสองภาษาของ UI

---

## สร้างจากซอร์สโค้ด

### ความต้องการ
- **ระบบปฏิบัติการ**: Windows 10/11 64-bit
- **คอมไพเลอร์**: Visual Studio 2026 / 2022 (MSVC 19.51+; preset Windows ปัจจุบันใช้ /std:c++latest, /W4 /WX และ /arch:AVX2 ขณะที่ CMake ขอระดับคุณสมบัติภาษา C++23) หรือชุดเครื่องมือ Zig 0.13 ที่จัดส่งมาด้วย
- **ระบบสร้าง**: CMake 3.25+ และ Ninja
- **ฮาร์ดแวร์**: NVIDIA GeForce RTX 30 / 40 / 50 Series หรือ GPU RTX Professional
- **ไดรเวอร์**: NVIDIA Game Ready / Studio Driver 550.00+ (แนะนำ 621.24+ WHQL สำหรับ RTX 50 Series)

### ขั้นตอนการสร้างและการตรวจสอบ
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

ไฟล์ไบนารีอยู่ภายใต้ `.vs/build/cmake/<preset>/` (ดู `CMakePresets.json`)

---

## การแพ็กรุ่นแบบพกพา

เพื่อสร้างแพ็กเกจรุ่นที่สะอาดและใช้งานได้อิสระ (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
สร้าง `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` พร้อมรายการ SHA-256 และคำแนะนำ

---

## ภาพรวมสถาปัตยกรรม

```
 [ คอนเทนเนอร์วิดีโอเข้า (MP4/MKV) ]
                |
                v  (Demuxer FFmpeg แบบคงที่)
 [ แพ็กเกตบิตสตรีมที่บีบอัด ]     --------> [ การก็อปปี้สตรีมเสียง ]
                |                                     |
                v                                     |
 [ ตัวถอดรหัส NVDEC ] (cuvidMapVideoFrame64)          |
                |                                     |
                v  (หน่วยความจำอุปกรณ์ NV12)          |
 [ การแทรกเฟรมจริงสองเส้นทาง ]                        |
   (การไหลเชิงแสง NVOFA | TensorRT RIFE)              |
                |                                     |
                v                                     |
 [ การทำงานร่วมแบบ zero-copy D3D12 / CUDA ]           |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (สะพาน NGX)              |
                |                                     |
                v  (พื้นผิว RGBA16F)                  |
 [ เคอร์เนลจัดแพ็ก P010 ด้วย CUDA แบบผสาน ]           |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ ตัวเข้ารหัสฮาร์ดแวร์ NVENC ]                       |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Muxer FFmpeg แบบคงที่ (Extradata av1C / HVCC + Audio Passthrough) ]
                |
                v
 [ ผลลัพธ์ 4K HDR10 ที่ remaster แล้ว (MP4/MKV) ]
```

---

## การอนุญาตและการปฏิบัติตามโอเพนซอร์ส

- โค้ดเอนจินหลักได้รับอนุญาตภายใต้ **GPL-3.0-or-later WITH Plugin-Exception** (ดู [LICENSE](../../LICENSE) และ [COPYING.EXCEPTION](../../COPYING.EXCEPTION))
- ส่วนประกอบ SDK ที่เป็นกรรมสิทธิ์ของ NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) ทำงานอยู่หลังขอบเขตไดนามิกที่เข้มงวดซึ่งอยู่ภายใต้ Plugin-Exception
