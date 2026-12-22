# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> エンジニアリングの入口：[SPEC.md](../SPEC.md) は現在のプロジェクト全体に対する契約です。古い Phase 文書は歴史的記録であり、既に置き換えられたベースラインを説明している場合があります。

> NVIDIA RTX 向けの次世代 Pure-GPU 動画リマスタリング／NLE エンジン（`v0.5.0`）。NVDEC、RTX Video Super Resolution（VSR）、TrueHDR 逆トーンマッピング、2 経路の真のフレーム補間（NVOFA 光流 + TensorRT RIFE）、NVENC AV1/HEVC 10-bit ハードウェアエンコードを統合したゼロコピー・ハードウェアパイプラインを、単一の SSOT パラメータ契約によって駆動される 3 つの同型ワークステーション（Win32 ネイティブ / WebUI / ヘッドレス CLI）で提供します。

---

## ハイライト（`v0.5.0` Phase 13 アーキテクチャ）

- **C++23 言語ベースライン**：CMake は cxx_std_23 を要求し、現在の MSVC preset は /std:c++latest を使用します。CMake 監査では正当化された名前付き型は最大 35 個、Core Engine Pure SLOC は最大 23,000 行と強制されます。実測値を報告する前に、現在の checkout を再監査する必要があります。
- **単一 EXE による最小静的システム DLL フットプリント**：
  - **統合実行ファイル（`CineRTX.exe`）**：静的インポートは厳密に **2 つの物理システム DLL**（`kernel32.dll`、`ws2_32.dll`）と 1 つの MSVC STL 同期 API Set（`api-ms-win-core-synch-l1-2-0.dll`）のみ——`user32.dll`、`gdi32.dll`、`d3d12.dll`、`dxgi.dll`、`bcrypt.dll`、`advapi32.dll` の静的インポートはゼロです。
  - すべての GUI/D3D12/Audio/NVOF/NGX API は `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` により必要時に読み込まれ、`--headless` CLI 呼び出しでは GUI DLL を一切読み込みません。
- **Pure-GPU ゼロコピーパイプライン**：動画フレームはデコード（`NVDEC`）から、RTX Video SDK（`VSR` + `TrueHDR`）のための D3D12/CUDA ゼロコピー相互運用、CUDA による融合 P010 パッキング、ハードウェアエンコード（`NVENC`）まで、100% GPU デバイスメモリ上に常駐します。DirectComposition によりプレビューの読み戻しはゼロ（`D2H == 0 B`）です。
- **2 経路の真のフレーム補間**：Route A はドライバネイティブの NVOFA ハードウェア光流と PTX モーション補正を使用し、Route B は TensorRT 10.13.3.9 + RIFE v4.25 の深層学習推論を使用します。両者は分離された `rtx_ngx_bridge.dll` プラグイン内に共存し、単一の `D3D12Interop` CUDA コンテキストを共有するとともに、ハードシーンカット時の重複フレームをバイパスする保護を備えています。
- **デフォルトの AV1 10-bit ハードウェアエンコード**：NVIDIA Ada Lovelace / Blackwell（>= sm_89）では最新の AV1 10-bit HDR10 エンコードをデフォルトで使用し、古い RTX アーキテクチャでは HEVC Main10 へ自動的に滑らかにフォールバックします。
- **共有パラメータスキーマ**：単一の kParamDescriptors が Win32、WebUI、CLI を駆動し、共通のフィールド、デフォルト値、範囲、コマンドフラグを提供します。
- **Win32「3+1」四状態プロワークステーション**：NVIDIA Signature Green（`#76B900`）のネイティブ UI、`[1] Encoder` トランスコード行列、`[2] Player` レビュー再生、`[3] NLE` では **706,305,600,000 Hz Flicks** の NTSC 厳密・無誤差・ロスレスタイムベース上で 4 トラック編集、さらに `+1` の第 4 の形態（動画ファイルを関連付けてダブルクリックすることで、ボーダーレス全画面の動的 VSR クイック再生）を備えます。
- **バイリンガル言語切り替え**：Win32 は Ctrl+L で英語と中国語を切り替えます。
- **自己完結型単一実行ファイルと DebugView ログ**：外科手術的なレベルまで削ぎ落とした静的 FFmpeg（`libavformat`/`libavcodec` ビットストリームフィルタ）を静的リンクし、ライブ診断は `OutputDebugStringW`（`[CineRTX]`）経由でストリーミングされ、ディスク上のログファイルはゼロです。

---

## クイックスタート

### 1. Win32 ネイティブ「3+1」ワークステーション（Windows）

引数なしで `CineRTX.exe` を実行すると、ネイティブの 4 状態ワークステーションが起動します：
```powershell
./CineRTX.exe
```
- `[1] Encoder`：20 パラメータの SSOT トランスコード行列。ドラッグ＆ドロップ対応。
- `[2] Player`：レビュー再生；`[3] NLE`：Flicks タイムライン上での 4 トラック編集。
- `+1` 第 4 の形態：動画ファイルを `CineRTX.exe` に関連付け、ダブルクリックでボーダーレス全画面の動的 VSR クイック再生を開きます。
- **ホット言語切り替え**：`Ctrl+L` を押すと、その場で英語と中国語を切り替えます。

### 2. WebUI v3 ブラウザワークステーション（Encoder / Player / NLE）
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
依存関係ゼロの JSON ブリッジは `--schema-json` と `--session-stdio` を介して `CineRTX.exe` と通信します——パラメータも状態も同一です。

### 3. コマンドラインインターフェース（統合単一 EXE CLI）
`--headless` またはトランスコード引数を付けて `CineRTX.exe` を使用します（ヘッドレスモードでは GUI DLL を一切読み込みません）：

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

### 4. DebugView ライブ診断
Sysinternals DebugView を起動し、「Capture Win32 + Global Win32」を有効にして `[CineRTX]` でフィルタします——すべてのデコード／エンコード／プローブイベントが両 UI 言語でリアルタイムにストリーミングされます。

---

## ソースからのビルド

### 要件
- **OS**：Windows 10/11 64-bit
- **コンパイラ**：Visual Studio 2026 / 2022（MSVC 19.51+；現在の Windows preset は /std:c++latest、/W4 /WX、/arch:AVX2 を使用し、CMake は C++23 言語機能レベルを要求します）、または同梱の Zig 0.13 ツールチェーン
- **ビルドシステム**：CMake 3.25+ と Ninja
- **ハードウェア**：NVIDIA GeForce RTX 30 / 40 / 50 シリーズまたは RTX プロフェッショナル GPU
- **ドライバ**：NVIDIA Game Ready / Studio Driver 550.00+（RTX 50 シリーズには 621.24+ WHQL を推奨）

### ビルドと監査の手順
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

バイナリは `.vs/build/cmake/<preset>/` に出力されます（`CMakePresets.json` を参照）。

---

## ポータブルリリースのパッケージング

クリーンな単体リリースパッケージ（約 34 MB）を作成するには：
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
`.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` を生成し、SHA-256 マニフェストと説明書を添付します。

---

## アーキテクチャ概要

```
 [ 入力動画コンテナ (MP4/MKV) ]
                |
                v  (静的 FFmpeg デマクサー)
 [ 圧縮ビットストリームパケット ] --------------------------> [ オーディオストリームコピー ]
                |                                     |
                v                                     |
 [ NVDEC デコーダー ] (cuvidMapVideoFrame64)               |
                |                                     |
                v  (デバイスメモリ NV12)                     |
 [ 2 経路の真の補間 ]                                        |
   (NVOFA 光流 | TensorRT RIFE)                         |
                |                                     |
                v                                     |
 [ D3D12 / CUDA ゼロコピー相互運用 ]                           |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (NGX ブリッジ)               |
                |                                     |
                v  (RGBA16F サーフェス)                    |
 [ CUDA 融合 P010 パッキングカーネル ]                           |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ NVENC ハードウェアエンコーダー ]                               |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ 静的 FFmpeg マクサー (av1C / HVCC Extradata + オーディオパススルー) ]
                |
                v
 [ リマスター済み 4K HDR10 出力 (MP4/MKV) ]
```

---

## ライセンスとオープンソースコンプライアンス

- コアエンジンコードは **GPL-3.0-or-later WITH Plugin-Exception** ライセンスです（[LICENSE](../../LICENSE) および [COPYING.EXCEPTION](../../COPYING.EXCEPTION) を参照）。
- NVIDIA 独自 SDK コンポーネント（`rtx_ngx_bridge.dll`、`nvngx_vsr.dll`、`nvngx_truehdr.dll`）は、Plugin-Exception が定める厳格な動的境界の背後で動作します。
