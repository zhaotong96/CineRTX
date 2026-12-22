# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Mühendislik giriş noktası: [SPEC.md](../SPEC.md) güncel proje geneli sözleşmedir. Eski Phase belgeleri tarihi kayıtlardır ve kullanımdan kaldırılmış temelleri (baseline) anlatabilir.

> NVIDIA RTX (`v0.5.0`) için yeni nesil saf GPU video remastering & NLE motoru. NVDEC, RTX Video Super Resolution (VSR), TrueHDR ters ton eşleme, çift yollu gerçek kare interpolasyonu (NVOFA optical flow + TensorRT RIFE) ve NVENC AV1/HEVC 10-bit donanım kodlamasını bir araya getiren sıfır kopyalı donanım hattı — tek bir SSOT parametre sözleşmesiyle yönlendirilen üç izomorfik iş istasyonu (Win32 yerel / WebUI / başsız CLI) üzerinden sunulur.

---

## Öne çıkanlar (`v0.5.0` Phase 13 mimarisi)

- **C++23 dil tabanı**: CMake cxx_std_23 talep eder; mevcut MSVC preset'i /std:c++latest kullanır. CMake denetimleri en fazla 35 gerekçeli adlandırılmış tipe ve en fazla 23,000 Core Engine Pure SLOC'a izin verir; ölçülen sayıları bildirmeden önce mevcut checkout yeniden denetlenmelidir.
- **Tek EXE ile minimum statik sistem DLL ayak izi**:
  - **Birleşik çalıştırılabilir dosya (`CineRTX.exe`)**: Kesin olarak **2 fiziksel sistem DLL'i** (`kernel32.dll`, `ws2_32.dll`) + 1 MSVC STL eşitleme API Set'i (`api-ms-win-core-synch-l1-2-0.dll`) — `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` veya `advapi32.dll` statik importu yoktur.
  - Tüm GUI/D3D12/Audio/NVOF/NGX API'leri `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` aracılığıyla talep üzerine yüklenir; `--headless` CLI çağrıları sıfır GUI DLL'i yükler.
- **Saf GPU sıfır kopya hattı**: Video kareleri, (`NVDEC`) deşifrelemeden D3D12/CUDA sıfır kopya birlikte çalışabilirliğiyle RTX Video SDK (`VSR` + `TrueHDR`) üzerinden, birleşik CUDA P010 paketlemesine ve donanım kodlamasına (`NVENC`) kadar %100 GPU aygıt belleğinde kalır; DirectComposition ile sıfır önizleme geri okuması (`D2H == 0 B`) sağlanır.
- **Çift yollu gerçek kare interpolasyonu**: Yol A, PTX hareket telafisiyle sürücü yerel NVOFA donanım optik akışını kullanır; Yol B, TensorRT 10.13.3.9 + RIFE v4.25 derin öğrenme çıkarımını kullanır. İkisi de yalıtılmış `rtx_ngx_bridge.dll` eklentisinde bulunur ve tek bir `D3D12Interop` CUDA bağlamını paylaşır; sabit sahne kesiminde kopyalama atlanır.
- **Varsayılan AV1 10-bit donanım kodlaması**: NVIDIA Ada Lovelace / Blackwell (>= sm_89) üzerinde modern AV1 10-bit HDR10 kodlaması varsayılandır; eski RTX mimarilerinde HEVC Main10'a otomatik ve sorunsuz geri dönüş yapılır.
- **Paylaşılan parametre şeması**: Tek bir kParamDescriptors, Win32, WebUI ve CLI'ı ortak alanlar, varsayılanlar, aralıklar ve komut bayraklarıyla yönlendirir.
- **Win32 "3+1" dört durumlu profesyonel iş istasyonu**: NVIDIA Signature Green (`#76B900`) yerel arayüzde `[1] Encoder` transkod matrisi, `[2] Player` inceleme oynatması, **706,305,600,000 Hz Flicks** NTSC tam hassasiyetli kayıpsız zaman tabanında dört parallı `[3] NLE` zaman çizelgesi ve `+1` dördüncü biçim (video ilişkilendirmesine çift tıklayarak çerçevesiz tam ekran dinamik-VSR hızlı oynatma) bulunur.
- **İki dilli dil değiştirme**: Win32, Ctrl+L ile İngilizce ve Çince arasında geçiş yapar.
- **Tek dosyalık bağımsız çalıştırılabilir ve DebugView günlüğü**: Cerrahi olarak inceltilmiş statik FFmpeg (`libavformat`/`libavcodec` bit akışı filtreleri) statik olarak bağlanır; canlı tanılama `OutputDebugStringW` (`[CineRTX]`) üzerinden akar, diskte günlük dosyası oluşmaz.

---

## Hızlı başlangıç

### 1. Win32 yerel "3+1" iş istasyonu (Windows)

Yerel dört durumlu iş istasyonunu başlatmak için `CineRTX.exe` dosyasını bağımsız çalıştırın:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: Sürükle ve bırak destekli 20 parametreli SSOT transkod matrisi.
- `[2] Player`: inceleme oynatması; `[3] NLE`: Flicks zaman çizelgesinde dört parçalı kurgu.
- `+1` dördüncü biçim: Video dosyalarını `CineRTX.exe` ile ilişkilendirin ve çerçevesiz tam ekran dinamik VSR hızlı oynatmasını açmak için çift tıklayın.
- **Hızlı dil değiştirme**: İngilizce ve Çince arasında yerinde geçiş yapmak için `Ctrl+L` tuşuna basın.

### 2. WebUI v3 tarayıcı iş istasyonu (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
Bağımlılıksız JSON köprüsü `CineRTX.exe` ile `--schema-json` ve `--session-stdio` üzerinden konuşur — aynı parametreler, aynı durumlar.

### 3. Komut satırı arayüzü (Birleşik tek EXE CLI)
`CineRTX.exe` dosyasını `--headless` veya transkod bağımsız değişkenleriyle kullanın (başsız modda sıfır GUI DLL'i yükler):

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

### 4. DebugView canlı tanılama
Sysinternals DebugView'ı başlatın, "Capture Win32 + Global Win32" seçeneğini etkinleştirin ve `[CineRTX]` filtresini uygulayın — her deşifre/kodla/probe olayı her iki UI dilinde gerçek zamanlı olarak buraya akar.

---

## Kaynaktan derleme

### Gereksinimler
- **İşletim sistemi**: Windows 10/11 64-bit
- **Derleyici**: Visual Studio 2026 / 2022 (MSVC 19.51+; mevcut Windows preset'i /std:c++latest, /W4 /WX ve /arch:AVX2 kullanırken CMake C++23 dil seviyesini talep eder) veya paketlenmiş Zig 0.13 araç zinciri
- **Derleme sistemi**: CMake 3.25+ ve Ninja
- **Donanım**: NVIDIA GeForce RTX 30 / 40 / 50 Series veya RTX Professional GPU
- **Sürücü**: NVIDIA Game Ready / Studio Driver 550.00+ (RTX 50 Series için 621.24+ WHQL önerilir)

### Derleme ve denetim adımları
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

İkili dosyalar `.vs/build/cmake/<preset>/` altında yer alır (`CMakePresets.json` dosyasına bakın).

---

## Taşınabilir sürüm paketleme

Temiz, bağımsız bir sürüm paketi (~34 MB) oluşturmak için:
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
SHA-256 bildirimleri ve yönergelerle birlikte `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` dosyasını üretir.

---

## Mimari genel bakış

```
 [ Giriş Video Konteyneri (MP4/MKV) ]
                |
                v  (Statik FFmpeg Demuxer)
 [ Sıkıştırılmış Bit Akışı Paketleri ] --------> [ Ses Akışı Kopyası ]
                |                                     |
                v                                     |
 [ NVDEC Deşifreleyici ] (cuvidMapVideoFrame64)       |
                |                                     |
                v  (Aygıt Belleği NV12)               |
 [ Çift Yollu Gerçek İnterpolasyon ]                  |
   (NVOFA optical flow | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ D3D12 / CUDA Sıfır Kopya Birlikte Çalışma ]        |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (NGX Bridge)             |
                |                                     |
                v  (RGBA16F Yüzey)                    |
 [ Birleşik CUDA P010 Paketleme Çekirdeği ]           |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ NVENC Donanım Kodlayıcı ]                          |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Statik FFmpeg Muxer (av1C / HVCC Extradata + Audio Passthrough) ]
                |
                v
 [ Yeniden Masterlanmış 4K HDR10 Çıktı (MP4/MKV) ]
```

---

## Lisanslama ve açık kaynak uyumluluğu

- Çekirdek motor kodu **GPL-3.0-or-later WITH Plugin-Exception** lisansı altındadır ([LICENSE](../../LICENSE) ve [COPYING.EXCEPTION](../../COPYING.EXCEPTION) dosyalarına bakın).
- NVIDIA'nın tescilli SDK bileşenleri (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) Plugin-Exception tarafından yönetilen katı dinamik sınırların arkasında çalışır.
