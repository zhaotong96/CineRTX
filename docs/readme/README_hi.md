# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> इंजीनियरिंग प्रवेश बिंदु: [SPEC.md](../SPEC.md) वर्तमान समग्र-परियोजना अनुबंध है। पुराने Phase दस्तावेज़ ऐतिहासिक रिकॉर्ड हैं और वे किसी ऐसी बेसलाइन का वर्णन कर सकते हैं जिसे बाद में बदल दिया गया हो।

> NVIDIA RTX (`v0.5.0`) के लिए अगली पीढ़ी का शुद्ध-GPU वीडियो रीमास्टरिंग और NLE इंजन। शून्य-कॉपी हार्डवेयर पाइपलाइन जो NVDEC, RTX Video सुपर रिज़ॉल्यूशन (VSR), TrueHDR इनवर्स टोन मैपिंग, दो-मार्गी वास्तविक फ़्रेम इंटरपोलेशन (NVOFA ऑप्टिकल फ़्लो + TensorRT RIFE), और NVENC AV1/HEVC 10-बिट हार्डवेयर एन्कोडिंग को एकीकृत करती है — तीन समरूप वर्कस्टेशन (Win32 नेटिव / WebUI / हेडलेस CLI) के माध्यम से प्रदान की जाती है, जिन्हें एक SSOT पैरामीटर अनुबंध संचालित करता है।

---

## मुख्य विशेषताएँ (`v0.5.0` Phase 13 आर्किटेक्चर)

- **C++23 भाषा आधार**: CMake cxx_std_23 का अनुरोध करता है; वर्तमान MSVC प्रीसेट /std:c++latest का उपयोग करता है। CMake ऑडिट अधिकतम 35 उचित नामित प्रकार और Core Engine Pure SLOC अधिकतम 23,000 लागू करते हैं; मापी गई संख्याएँ बताने से पहले वर्तमान चेकआउट का पुनः ऑडिट करना होगा।
- **एकल-EXE न्यूनतम स्टैटिक सिस्टम DLL फुटप्रिंट**:
  - **एकीकृत निष्पादन योग्य (`CineRTX.exe`)**: सख्ती से **2 भौतिक सिस्टम DLL** (`kernel32.dll`, `ws2_32.dll`) + 1 MSVC STL सिंक्रनाइज़ेशन API Set (`api-ms-win-core-synch-l1-2-0.dll`) — `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll`, या `advapi32.dll` का शून्य स्टैटिक आयात।
  - सभी GUI/D3D12/Audio/NVOF/NGX API `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` के माध्यम से माँग पर लोड किए जाते हैं; `--headless` CLI आवाहन शून्य GUI DLL लोड करते हैं।
- **शुद्ध-GPU शून्य-कॉपी पाइपलाइन**: वीडियो फ़्रेम डिकोडिंग (`NVDEC`) से लेकर RTX Video SDK (`VSR` + `TrueHDR`) के लिए D3D12/CUDA शून्य-कॉपी इंटरऑप, फ़्यूज़्ड CUDA P010 पैकिंग, और हार्डवेयर एन्कोडिंग (`NVENC`) तक 100% GPU डिवाइस मेमोरी में रहते हैं, जिसमें DirectComposition के माध्यम से शून्य प्रीव्यू रीडबैक (`D2H == 0 B`) होता है।
- **दो-मार्गी वास्तविक फ़्रेम इंटरपोलेशन**: मार्ग A ड्राइवर-नेटिव NVOFA हार्डवेयर ऑप्टिकल फ़्लो का उपयोग PTX मोशन कंपेंसेशन के साथ करता है; मार्ग B TensorRT 10.13.3.9 + RIFE v4.25 डीप-लर्निंग अनुमान का उपयोग करता है। दोनों अलग `rtx_ngx_bridge.dll` प्लगइन के अंदर रहते हैं और एक ही `D3D12Interop` CUDA संदर्भ साझा करते हैं, जिसमें हार्ड सीन-कट डुप्लिकेट बायपास है।
- **डिफ़ॉल्ट AV1 10-बिट हार्डवेयर एन्कोडिंग**: NVIDIA Ada Lovelace / Blackwell (>= sm_89) पर डिफ़ॉल्ट रूप से आधुनिक AV1 10-बिट HDR10 एन्कोडिंग, तथा पुरानी RTX आर्किटेक्चर पर HEVC Main10 में स्वतः सुरुचिपूर्ण फ़ॉलबैक।
- **साझा पैरामीटर स्कीमा**: एक kParamDescriptors Win32, WebUI और CLI को साझा फ़ील्ड, डिफ़ॉल्ट, सीमाएँ और कमांड फ़्लैग के साथ संचालित करता है।
- **Win32 "3+1" चार-अवस्था प्रो वर्कस्टेशन**: NVIDIA Signature Green (`#76B900`) नेटिव UI, `[1] Encoder` ट्रांसकोड मैट्रिक्स, `[2] Player` समीक्षा प्लेबैक, **706,305,600,000 Hz Flicks** NTSC-सटीक हानिरहित टाइमबेस पर `[3] NLE` चार-ट्रैक टाइमलाइन, और `+1` चौथा रूप (वीडियो फ़ाइल एसोसिएशन पर डबल-क्लिक करने से बॉर्डरलेस फ़ुलस्क्रीन डाइनेमिक-VSR त्वरित प्लेबैक)।
- **द्विभाषी भाषा स्विचिंग**: Win32 Ctrl+L से अंग्रेज़ी और चीनी के बीच स्विच करता है।
- **स्वयं-समाहित एकल निष्पादन योग्य और DebugView लॉगिंग**: सर्जरी-ट्रिम्ड स्टैटिक FFmpeg (`libavformat`/`libavcodec` बिटस्ट्रीम फ़िल्टर) स्थैतिक रूप से लिंक; लाइव निदान `OutputDebugStringW` (`[CineRTX]`) के माध्यम से बहते हैं, जिसमें शून्य डिस्क लॉग फ़ाइलें हैं।

---

## त्वरित शुरुआत

### 1. Win32 नेटिव "3+1" वर्कस्टेशन (Windows)

नेटिव चार-अवस्था वर्कस्टेशन लॉन्च करने के लिए `CineRTX.exe` को बिना तर्क के चलाएँ:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: ड्रैग और ड्रॉप के साथ 20-पैरामीटर SSOT ट्रांसकोड मैट्रिक्स।
- `[2] Player`: समीक्षा प्लेबैक; `[3] NLE`: Flicks टाइमलाइन पर चार-ट्रैक संपादन।
- `+1` चौथा रूप: वीडियो फ़ाइलों को `CineRTX.exe` से असोसिएट करें और बॉर्डरलेस फ़ुलस्क्रीन डाइनेमिक VSR त्वरित प्लेबैक खोलने के लिए डबल-क्लिक करें।
- **हॉट भाषा स्विच**: अंग्रेज़ी और चीनी के बीच तुरंत स्विच करने के लिए `Ctrl+L` दबाएँ।

### 2. WebUI v3 ब्राउज़र वर्कस्टेशन (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
शून्य-निर्भरता JSON ब्रिज `--schema-json` और `--session-stdio` के माध्यम से `CineRTX.exe` से बात करता है — समान पैरामीटर, समान अवस्थाएँ।

### 3. कमांड लाइन इंटरफ़ेस (एकीकृत एकल-EXE CLI)
`CineRTX.exe` को `--headless` या ट्रांसकोड तर्कों के साथ उपयोग करें (हेडलेस मोड में शून्य GUI DLL लोड होते हैं):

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

### 4. DebugView लाइव निदान
Sysinternals DebugView लॉन्च करें, "Capture Win32 + Global Win32" सक्षम करें, और `[CineRTX]` फ़िल्टर करें — हर डिकोड/एन्कोड/प्रोब घटना वहाँ वास्तविक समय में प्रवाहित होती है, दोनों UI भाषाओं में।

---

## स्रोत से निर्माण

### आवश्यकताएँ
- **OS**: Windows 10/11 64-बिट
- **कंपाइलर**: Visual Studio 2026 / 2022 (MSVC 19.51+; वर्तमान Windows प्रीसेट /std:c++latest, /W4 /WX और /arch:AVX2 का उपयोग करता है जबकि CMake C++23 भाषा सुविधा स्तर का अनुरोध करता है), या बंडल किया गया Zig 0.13 टूलचेन
- **बिल्ड सिस्टम**: CMake 3.25+ और Ninja
- **हार्डवेयर**: NVIDIA GeForce RTX 30 / 40 / 50 Series या RTX Professional GPU
- **ड्राइवर**: NVIDIA Game Ready / Studio Driver 550.00+ (RTX 50 Series के लिए 621.24+ WHQL अनुशंसित)

### निर्माण और ऑडिट चरण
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

बाइनरी `.vs/build/cmake/<preset>/` के अंतर्गत रखी जाती हैं (देखें `CMakePresets.json`)।

---

## पोर्टेबल रिलीज़ पैकेजिंग

एक स्वच्छ, स्वतंत्र रिलीज़ पैकेज (~34 MB) बनाने के लिए:
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
`.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` उत्पन्न होता है, जिसके साथ SHA-256 मैनिफ़ेस्ट और निर्देश हैं।

---

## आर्किटेक्चर अवलोकन

```
 [ इनपुट वीडियो कंटेनर (MP4/MKV) ]
                |
                v  (स्टैटिक FFmpeg डीमक्सर)
 [ संपीड़ित बिटस्ट्रीम पैकेट ]    --------> [ ऑडियो स्ट्रीम कॉपी ]
                |                                     |
                v                                     |
 [ NVDEC डीकोडर ]  (cuvidMapVideoFrame64)             |
                |                                     |
                v  (डिवाइस मेमोरी NV12)               |
 [ दो-मार्गी वास्तविक इंटरपोलेशन ]                    |
   (NVOFA ऑप्टिकल फ़्लो | TensorRT RIFE)              |
                |                                     |
                v                                     |
 [ D3D12 / CUDA शून्य-कॉपी इंटरऑप ]                   |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (NGX ब्रिज)              |
                |                                     |
                v  (RGBA16F सरफ़ेस)                   |
 [ फ़्यूज़्ड CUDA P010 पैक कर्नल ]                    |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ NVENC हार्डवेयर एन्कोडर ]                          |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ स्टैटिक FFmpeg मक्सर (av1C / HVCC Extradata + ऑडियो पासथ्रू) ]
                |
                v
 [ रीमास्टर किया गया 4K HDR10 आउटपुट (MP4/MKV) ]
```

---

## लाइसेंसिंग और ओपन-सोर्स अनुपालन

- कोर इंजन कोड **GPL-3.0-or-later WITH Plugin-Exception** के अंतर्गत लाइसेंस प्राप्त है ([LICENSE](../../LICENSE) और [COPYING.EXCEPTION](../../COPYING.EXCEPTION) देखें)।
- NVIDIA स्वामित्व SDK घटक (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) Plugin-Exception द्वारा शासित सख्त गतिशील सीमाओं के पीछे चलते हैं।
