# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> نقطة الدخول الهندسية: [SPEC.md](../SPEC.md) هو العقد الحالي لعموم المشروع. وثائق Phase الأقدم سجلات تاريخية وقد تصف خطوط أساس (baselines) لم تعد معتمدة.

> محرك إعادة إتقان فيديو ومونتاج NLE من الجيل الجديد يعمل بالكامل على GPU لبطاقات NVIDIA RTX (`v0.5.0`). مسار عتادي بلا نسخ (zero-copy) يدمج NVDEC وRTX Video Super Resolution (VSR) وتعيين النغمات العكسي TrueHDR والاستيفاء الحقيقي للإطارات بمسارين (NVOFA optical flow + TensorRT RIFE) وترميز NVENC العتادي AV1/HEVC 10-bit — يُقدَّم عبر ثلاث محطات عمل متطابقة شكلياً (Win32 أصلي / WebUI / CLI بدون واجهة)، يقودها عقد معلمات SSOT واحد.

---

## أبرز المزايا (بنية `v0.5.0` Phase 13)

- **أساس لغة C++23**: يطلب CMake معيار cxx_std_23؛ وإعداد MSVC الحالي يستخدم /std:c++latest. تفرض تدقيقات CMake حداً أقصى 35 نوعاً مُسمَّاً مبرراً و23,000 سطر Core Engine Pure SLOC؛ يجب إعادة تدقيق النسخة الحالية قبل الإبلاغ عن الأرقام المقيسة.
- **أصغر بصمة ثابتة لمكتبات النظام مع ملف EXE واحد**:
  - **الملف التنفيذي الموحَّد (`CineRTX.exe`)**: مكتبتان نظاميتان فيزيائيتان بدقة (**2**) (`kernel32.dll`، `ws2_32.dll`) + مجموعة واجهة مزامنة MSVC STL واحدة (`api-ms-win-core-synch-l1-2-0.dll`) — دون أي استيراد ثابت لـ `user32.dll` أو `gdi32.dll` أو `d3d12.dll` أو `dxgi.dll` أو `bcrypt.dll` أو `advapi32.dll`.
  - تُحمَّل جميع واجهات GUI/D3D12/Audio/NVOF/NGX عند الطلب عبر `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`؛ ولا تُحمَّل أي مكتبة GUI عند استدعاء CLI بـ `--headless`.
- **مسار GPU خالص بلا نسخ**: تبقى إطارات الفيديو بنسبة 100% في ذاكرة جهاز GPU، من فك الترميز (`NVDEC`) مروراً بالتشغيل البيني بلا نسخ بين D3D12/CUDA لحزمة RTX Video SDK (`VSR` + `TrueHDR`) وتغليف CUDA الموحَّد بتنسيق P010، وصولاً إلى الترميز العتادي (`NVENC`)، مع صفر قراءة معاينة (`D2H == 0 B`) عبر DirectComposition.
- **استيفاء إطارات حقيقي بمسارين**: يستخدم المسار A تدفقاً ضوئياً عتادياً أصيلاً من برنامج التشغيل NVOFA مع تعويض حركة PTX؛ ويستخدم المسار B استدلال التعلم العميق TensorRT 10.13.3.9 + RIFE v4.25. كلاهما داخل المكوّن المعزول `rtx_ngx_bridge.dll` ويشتركان في سياق CUDA واحد `D3D12Interop`، مع تجاوز مكررات القطع الحاد للمشهد.
- **ترميز AV1 10-bit العتادي افتراضياً**: ترميز AV1 10-bit HDR10 الحديث هو الافتراضي على NVIDIA Ada Lovelace / Blackwell (>= sm_89)، مع عودة تلقائية سلسة إلى HEVC Main10 على معماريات RTX الأقدم.
- **مخطط معلمات مشترك**: مخطط kParamDescriptors واحد يقود Win32 وWebUI وCLI بحقول وقيم افتراضية ونطاقات وأعلام أوامر مشتركة.
- **محطة عمل Win32 احترافية بأربع حالات "3+1"**: واجهة أصلية بلون NVIDIA Signature Green (`#76B900`) مع مصفوفة تحويل `[1] Encoder`، وإعادة تشغيل المراجعة `[2] Player`، وجدول زمني بأربعة مسارات `[3] NLE` على أساس زمني NTSC دقيق بلا باقٍ **706,305,600,000 Hz Flicks**، والشكل الرابع `+1` (ربط ملف فيديو يفتح تشغيلاً سريعاً ديناميكياً بـ VSR بملء الشاشة بلا إطار).
- **تبديل لغوي ثنائي اللغة**: يبدّل Win32 بين الإنجليزية والصينية بـ Ctrl+L.
- **ملف تنفيذي واحد مكتفٍ ذاتياً وتسجيل DebugView**: مكتبات FFmpeg الثابتة المقلَّمة جراحياً (`libavformat`/`libavcodec` مرشحات تدفق البتات) مرتبطة ثابتةً؛ والتشخيص المباشر يتدفق عبر `OutputDebugStringW` (`[CineRTX]`) دون ملفات سجل على القرص.

---

## البدء السريع

### 1. محطة Win32 الأصلية "3+1" (Windows)

شغّل `CineRTX.exe` دون وسيطات لإطلاق محطة العمل الأصلية بأربع حالات:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: مصفوفة تحويل SSOT بـ20 معلمة مع دعم السحب والإفلات.
- `[2] Player`: إعادة تشغيل المراجعة؛ `[3] NLE`: مونتاج بأربعة مسارات على الجدول الزمني Flicks.
- الشكل الرابع `+1`: اربط ملفات الفيديو بـ `CineRTX.exe` وانقر نقراً مزدوجاً لفتح تشغيل سريع ديناميكي بـ VSR بملء الشاشة بلا إطار.
- **تبديل لغة سريع**: اضغط `Ctrl+L` للتبديل بين الإنجليزية والصينية في المكان.

### 2. محطة WebUI v3 في المتصفح (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
جسر JSON عديم التبعيات يتواصل مع `CineRTX.exe` عبر `--schema-json` و`--session-stdio` — معلمات متطابقة، حالات متطابقة.

### 3. واجهة سطر الأوامر (CLI موحَّد بملف EXE واحد)
استخدم `CineRTX.exe` مع `--headless` أو وسيطات التحويل (لا تُحمَّل مكتبات GUI في الوضع بدون واجهة):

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

### 4. تشخيص DebugView المباشر
شغّل Sysinternals DebugView، وفعّل "Capture Win32 + Global Win32"، وصفِّ على `[CineRTX]` — كل حدث فك ترميز/ترميز/فحص يتدفق هناك في الوقت الفعلي، بكلا لغتي الواجهة.

---

## البناء من المصدر

### المتطلبات
- **نظام التشغيل**: Windows 10/11 64-bit
- **المترجم**: Visual Studio 2026 / 2022 (MSVC 19.51+؛ إعداد Windows الحالي يستخدم /std:c++latest و/W4 /WX و/arch:AVX2 بينما يطلب CMake مستوى لغة C++23)، أو سلسلة أدوات Zig 0.13 المرفقة
- **نظام البناء**: CMake 3.25+ وNinja
- **العَتاد**: NVIDIA GeForce RTX 30 / 40 / 50 Series أو بطاقة RTX Professional GPU
- **برنامج التشغيل**: NVIDIA Game Ready / Studio Driver 550.00+ (يوصى بـ 621.24+ WHQL لسلسلة RTX 50)

### خطوات البناء والتدقيق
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

توضع الملفات الثنائية تحت `.vs/build/cmake/<preset>/` (راجع `CMakePresets.json`).

---

## حزم إصدار محمول

لإنشاء حزمة إصدار نظيفة ومستقلة (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
تُنشئ `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` مع قوائم تكامل SHA-256 وإرشادات.

---

## نظرة عامة على المعمارية

```
 [ حاوية الفيديو المدخلة (MP4/MKV) ]
                |
                v  (مُفكِّم FFmpeg الثابت)
 [ حزم تدفق البتات المضغوطة ] --------> [ نسخة تدفق الصوت ]
                |                                     |
                v                                     |
 [ مفك ترميز NVDEC ] (cuvidMapVideoFrame64)           |
                |                                     |
                v  (ذاكرة الجهاز NV12)                |
 [ الاستيفاء الحقيقي بمسارين ]                        |
   (NVOFA optical flow | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ التشغيل البيني بلا نسخ D3D12 / CUDA ]              |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (جسر NGX)                |
                |                                     |
                v  (سطح RGBA16F)                      |
 [ نواة تغليف CUDA الموحَّدة P010 ]                   |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ مُرمِّز NVENC العتادي ]                            |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ مجمِّع FFmpeg الثابت (av1C / HVCC Extradata + Audio Passthrough) ]
                |
                v
 [ إخراج 4K HDR10 بعد الإتقان (MP4/MKV) ]
```

---

## الترخيص والامتثال مفتوح المصدر

- شيفرة المحرك الأساسية مرخّصة بموجب **GPL-3.0-or-later WITH Plugin-Exception** (راجع [LICENSE](../../LICENSE) و[COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- مكوّنات SDK الاحتكارية من NVIDIA (`rtx_ngx_bridge.dll`، `nvngx_vsr.dll`، `nvngx_truehdr.dll`) تعمل خلف حدود ديناميكية صارمة تحكمها Plugin-Exception.
