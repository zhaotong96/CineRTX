# Phase 16 A3 施工报告（R4：P-3h 画面块状感与 DPI；R5：P-3g 峰值亮度检测）

- 基线：`a14991b`（tag `phase16-baseline`），工作树除未跟踪的 A1/A2 报告外干净
- 环境：Windows / MSVC（Ninja）/ NVIDIA RTX 5060 Laptop GPU；显示 BOE NE160QDM-NYL 2560×1600，系统缩放 225%（DPI 216），DXGI 报告 HDR10 色彩空间（`DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020`）
- 性质：实机调查 + 复核；**产品代码零改动**
- 日志目录：`.vs\phase16\`

## 1. 目标

按 R4（TODO P-3h、ISSUE-027）与 R5（TODO P-3g、SPEC §3.3 峰值亮度规则）取证；若根因明确且改动可控，实施最小修复。

| 子项 | 要求 | 本步结果 |
|---|---|---|
| R4 DPI 声明 | 清单或 `SetProcessDpiAwarenessContext` | 基线已在 `wWinMain` 声明 Per-Monitor V2（`src/gui/rtx_gui.cpp:1421-1424`，在首个窗口创建 `:1446` 之前）；本步 A/B 实测证实生效 |
| R4 缩放链路 | 预览环、视口缩放、纹理采样是否引入块状 | 视口交换链 = 物理客户区；采样为手工双线性；播放预览环 = 桥接体输出尺寸。未发现残留的最近邻/逻辑像素路径（附录 A） |
| R4 截图 | 225% 与 100% 各一张，与 `.vs\` 既有截图比对 | 225%：已截（2560×1600 物理像素，见附录 A.3）。100%：**本会话无法完成**——系统缩放固定 225%，改动需用户交互；以既有 96 DPI 日志为替代证据（附录 A.4） |
| R5 DXGI 输出描述 | `MaxLuminance` / `MaxFullFrameLuminance` 实际返回值与接口版本 | `IDXGIOutput6::GetDesc1` 实测：两者均为 **57096.7734 nits**（附录 B.2）；接口与读取方式已记录 |
| R5 规则 | 有值采用、失败回退 1000 并记日志、两路径有用例 | 基线已实现（`src/core/playback_pipeline.cpp:41-85,447`；`src/core/playback_enhance.cpp:170-178`；用例 `tests/test_playback_session.cpp:374-390`）；无需改动 |

## 2. 改动文件列表

无。产品代码、测试、审计脚本、CMake、PTX 均未改动。本报告的 `git status --short` 只含 A1、A2 两份报告（未跟踪）。

唯一产物：

| 路径 | 内容 |
|---|---|
| `docs/phase16/16_Phase16_A3_施工报告.md` | 本报告 |
| `.vs\phase16\A3_*.{log,err,out,png}` | 本步实验与截图（索引见附录 C） |
| `.vs\phase16\dxgi_output_probe.cpp/.exe`、`dxgi_probe_*.log` | R5 的临时 DXGI 探针（可删除） |

## 3. 构建结果

| 命令 | 退出码 | 结果 | 日志 |
|---|---|---|---|
| `.\build.bat`（仓库根，pwsh 直接调用） | 0 | configure + Ninja 构建 + 全部静态审计 + 内置测试通过 | `.vs\phase16\A3_build.log` |

构建期审计（摘自日志）：

```
-- [AuditPrivacy] PASS: 0 violations across 247 file(s) ([REDACTED_*] compliant).
-- [ContractGuard] PASS: Protected baseline symbols (lastBlockSad, isPreviewEnabled) intact.
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 118 mutable global(s), all on documented boundary allowlist
-- [AuditImports] PASS (SINGLE-EXE): 1/1 physical DLL(s) = [kernel32.dll]; 1 STL API Set(s) = [api-ms-win-core-synch-l1-2-0.dll]
```

（`AuditPrivacy` 文件数由 A2 的 246 变为 247，原因是新增了未跟踪的 A2 报告。）

## 4. 测试结果

| 运行 | 总数 | 失败 | SKIP | 日志 |
|---|---|---|---|---|
| `build.bat` 内置 `rtx_tests.exe`（default 树） | 198 | 0 | 1 | `.vs\phase16\A3_build.log` |
| `.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe`（全量，无过滤） | 198 | 0 | 0 | `.vs\phase16\A3_tests_windows-msvc-ninja.log` |
| `rtx_tests.exe --filter playback_peak_nits_from_display_or_default`（R5 重点） | 1 | 0 | 0 | `.vs\phase16\A3_peak_nits_test.log` |

- 基线对照 198/0/1：一致。
- SKIP 数为 1（default 树）：`[ SKIPPED ] rife_trt_throughput_dual_engine_gate (2 skip(s))`（headless 主机无 4K RIFE 门控）。SKIP 不计失败。

## 5. AuditTypes / AuditGlobals 结果

独立实跑（`cmake -P`，基线同值，无改动）：

```
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 118 mutable global(s), all on documented boundary allowlist
```

退出码均为 0。日志：`.vs\phase16\A3_audit_types.log`、`.vs\phase16\A3_audit_globals.log`。

## 6. 未解决问题（含需负责人裁定项）

| 编号 | 问题 | 证据 | 需要谁做什么 |
|---|---|---|---|
| P-3h-1 | **HDR 主观验收未完成**：P-3h 的完成判据含“负责人 Win32 实测原始分辨率 HDR 无明显块状”。本步只能给出客观清晰度指标与截图，不能替代人眼在 HDR 显示器上的判定 | 附录 A.3；4K HDR 无超分源梯度能量 PMv2 2.133 vs unaware 1.754 | 负责人在 HDR 显示器上实测（无超分、原始分辨率 HDR） |
| P-3h-2 | **台账过时**：ISSUE-027 的 root_cause 仍写“进程无 DPI 感知声明”，TODO P-3h 仍为“待开始”；实际 PMv2 声明自 `2c9b29d`（Phase 14）起就在基线中 | `git log -S "setProcessDpiAwarenessContext" -- src/gui/rtx_gui.cpp` → `2c9b29d`；`git merge-base --is-ancestor 2c9b29d HEAD` 退出码 0 | 监督者更新 `docs/ISSUE-027` 与 `docs/TODO.md` P-3h 状态 |
| P-3g-1 | **DXGI 返回值不可信，需裁定合理性规则**：本机 `MaxLuminance = MaxFullFrameLuminance = 57096.7734 nits`，被现有 `playerPeakNitsFromDisplay` 钳到 4000；而同面板 EDID 的 HDR static metadata 为 maxCLL = maxFALL = 106 nits。57096 nits 对任何消费级面板都不可能，疑为驱动默认值/单位错误。SPEC §3.3 原文“有显示器数值时采用实测值”按字面已满足，但结果很可能不是真实峰值 | 附录 B.2、B.3；`.vs\phase16\dxgi_probe_run.log`；`.vs\phase16\A3_edid_hdr_parse.log`；`[PLAYBACK] display peak nits: 4000.000000` | 负责人裁定：接受钳位 4000；或增加合理性上限（超限视为检测失败，回退 1000 并记日志）；或改用 EDID/其他来源交叉校验。涉及 SPEC §3.3 解释，本步未改 |
| P-3g-2 | 检测成功时不记录采用值（只在失败时告警），用户无法从日志看出实际用了 4000 | `src/core/playback_pipeline.cpp:75-77`（成功直接返回，无日志） | 负责人决定是否要求记录；改动很小但非 SPEC 必需 |
| P-3g-3 | **台账过时**：TODO P-3g 标“待开始”，而读取代码与两路径用例自 `2c9b29d` 起已存在 | `git log -S "detectDisplayPeakNits"`、`-S "playerPeakNitsFromDisplay"` → 均为 `2c9b29d` | 监督者更新 `docs/TODO.md` P-3g 状态 |

## 7. 结论

**部分完成。**

- **R4（P-3h）：根因已在基线修复，本步实测证实；HDR 主观验收待负责人。**
  - 225% 下 A/B 实测：正常 PMv2 进程的合成交换链为 **2560×1600（dpi 216，物理像素）**；强制 DPI-unaware（复现修复前状态）时为 **1138×711（dpi 96，逻辑像素）**，由 DWM 放大 2.25×。这证实 ISSUE-027 怀疑的 DPI 机制，且基线声明有效（`rtx_gui.cpp:1422`）。
  - 4K HDR 源、无超分、TrueHDR 关闭（`rebuild bridge vsr=false truehdr=false`）的同一画面：PMv2 截图的亮度梯度能量 2.133，unaware 1.754（约 +22% 细节），裁剪图肉眼可见 unaware 明显模糊/像素化。
  - 缩放链路无残留块状源：视口交换链取物理客户区（`preview_viewport.cpp:388-397`），采样为手工双线性（`preview_tone_map_cs.hlsl:38-48`），播放预览环按输出尺寸分配并按需扩展（`bridge_exports.cpp:615-629,1536-1552`）；固定 960 包络只属于转码/WebUI 预览路径（`ngx_bridge_abi.h:215`、`bridge_exports.cpp:697-712`）。
- **R5（P-3g）：读取接口与规则已存在且正确；本机返回值不可信，需负责人裁定。**
  - 接口：动态加载 dxgi → `IDXGIFactory1` → 按 LUID 选 `IDXGIAdapter1` → `IDXGIOutput` → QI `IDXGIOutput6` → `GetDesc1`（需 Windows 10 1607+）。
  - 本机实测：`MaxLuminance = MaxFullFrameLuminance = 57096.7734 nits`（MinLuminance 0.0483，ColorSpace 12 = HDR10）。生产路径取 `MaxFullFrameLuminance` 并钳到 4000（schema 范围 400..4000）；EDID 交叉证据为 106 nits，二者矛盾。
- **构建与测试**：`.\build.bat` 退出码 0；198 测试 0 失败（SKIP 1 或 0，见 §4）；AuditTypes 34/35、AuditGlobals 118 不变。

---

## 附录 A：R4 证据

### A.1 代码链路

| 环节 | 位置 | 事实 |
|---|---|---|
| DPI 声明 | `src/gui/rtx_gui.cpp:1421-1424` | `wWinMain` 内、首个窗口 `:1446` 之前调用 `SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)` 并记录 `system dpi` |
| 无应用清单 | 仓库检索 `manifest` | 仅 `third_party/ffmpeg/fftools/fftools.manifest` 与打包用 `manifest.json`；CineRTX.exe 无清单 |
| 布局换算 | `src/gui/rtx_gui.cpp:116-125`（`applyWorkspaceLayout`） | `getDpiForWindow(hwnd)` + `MulDiv(v, dpi, 96)`，全部尺寸按当前 DPI 换算 |
| 初始窗口尺寸 | `src/gui/rtx_gui.cpp:1458-1464` | 创建后按 `getDpiForWindow` 用 `AdjustWindowRectExForDpi` 校正 |
| 视口交换链尺寸 | `src/gui/preview_viewport.cpp:388-397` | `GetClientRect(child_hwnd_)` 直接作为交换链宽高（PMv2 下即物理像素） |
| 尺寸/DPI 日志 | `src/gui/preview_viewport.cpp:423-425,666-672` | 记录交换链尺寸与 DPI、呈现源尺寸 |
| 纹理采样 | `src/gui/shaders/preview_tone_map_cs.hlsl:38-48` | 手工 4 点 `lerp` 双线性，无最近邻 |
| 播放预览环 | `src/shim/ngx_bridge/bridge_exports.cpp:615-629,1536-1552` | 按桥接体输出尺寸分配；帧更大时按需重建 |
| 960 包络（仅转码/WebUI 预览） | `include/shim/ngx_bridge_abi.h:215`；`bridge_exports.cpp:697-712` | `RTX_PREVIEW_ENVELOPE = 960`，GUI 播放路径不使用（`presentFrame` 不设 `preview_rgba10_ptr`） |

### A.2 225% 运行时 A/B（本会话，系统 DPI 216）

| 运行 | 进程 DPI 感知 | 日志（`.vs\phase16\`） | 交换链 |
|---|---|---|---|
| 正常（基线行为） | PMv2 声明成功 | `A3_gui_pmv2_225.err:1`：`per-monitor DPI aware V2 declared, system dpi 216` | `2560×1600 (dpi 216)` |
| 强制 unaware（复现修复前） | `__COMPAT_LAYER=DPIUNAWARE` 垫片，声明失败 | `A3_gui_unaware_225.err:1`：`per-monitor DPI aware V2 unavailable, system dpi 96` | `1138×711 (dpi 96)` |

呈现日志两侧相同：`preview viewport: presenting 3840x2160 into 960x540 (dpi …)`，随后分别 resize 到上表尺寸。逻辑视口 1138×711 正是物理 2560×1600 除以 2.25，与 DWM 放大假设一致。

### A.3 4K HDR 无超分源对比

素材：`.vs\hdr_sample_remaster_av1.mp4`（3840×2160，10 位 PQ）。日志确认自动挡位选择了无超分、无 TrueHDR：`rebuild bridge vsr=false truehdr=false q=0 3840x2160 interp=0`。

| 指标 | PMv2 | unaware |
|---|---|---|
| 交换链 | 2560×1600（dpi 216） | 1138×711（dpi 96） |
| 裁剪区亮度梯度能量（640×400，同一坐标） | **2.133** | **1.754** |
| 截图 | `.vs\phase16\A3_4k_pmv2_225.png`、`A3_4k_crop_pmv2.png` | `.vs\phase16\A3_4k_unaware_225.png`、`A3_4k_crop_unaware.png` |

720p HDR 样本的同类对照：5.681 vs 4.867。unaware 裁剪图中人脸细节明显丢失、边缘发糊，与“块状/像素感”的报告一致。

既有 225% 截图比对：`.vs\build\evidence\acceptance\win32_cap_11.png` 等为 225% 下的窗口截图（2773×2014），UI 为物理像素渲染；与本次 PMv2 截图（2560×1600 全屏）一致。`.vs\*.jpg`（3840×2160）是转码输出图，不是 UI 截图。

### A.4 100% 截图为何未做，替代证据

当前会话所在显示固定为 225%（`GetDpiForSystem` = 216）。把 Windows 缩放改到 100% 需要进入“设置 → 显示”交互（PerMonitor 设置通常还要重新登录），属于用户交互，本步不做。替代证据：

- `.vs\r6_build.log:1003-1004,1347-1348`：96 DPI 会话中 `composition swap chain 320x180 (dpi 96)`、`presenting 960x540 into 960x540 (dpi 96)`，即 100% 时交换链 = 客户区，无 DWM 缩放。
- 代码上 `MulDiv(v, 96, 96) = v`，100% 时布局恒等。

## 附录 B：R5 证据

### B.1 代码位置与接口版本

| 项 | 位置 |
|---|---|
| DXGI 工厂动态加载 | `include/rtx/sys_dynload.h:131-140`（`CreateDXGIFactory1`，无静态 dxgi 导入，满足 AuditImports） |
| 亮度读取 | `src/core/playback_pipeline.cpp:41-85`：`IDXGIFactory1` → `IDXGIAdapter1`（按 LUID 匹配）→ `IDXGIOutput` → `QueryInterface(IDXGIOutput6)` → `GetDesc1` |
| 调用点 | `src/core/playback_pipeline.cpp:173`（创建管线时，GUI 传入窗口所在 monitor，headless 传 nullptr） |
| 公开包装 | `src/core/playback_pipeline.cpp:396-406` |
| 采用点 | `src/core/playback_pipeline.cpp:447`：自动模式（target_fps > 0）时 `want.peak_nits = playerPeakNits(display_peak_nits_)` |
| 纯函数 | `include/rtx/playback_enhance.h:82-87`；`src/core/playback_enhance.cpp:170-178`：优先 `MaxFullFrameLuminance`，否则 `MaxLuminance`；< 400 视为不可用；钳到 400..4000 |
| 下游使用 | `src/shim/ngx_bridge/ngx_d3d12_bridge.cpp:494`（TrueHDR eval `MaxLuminance`） |
| 参数范围 | `include/rtx/param_schema.h:132`（`peakNits` 400..4000，默认 1000） |
| 用例 | `tests/test_playback_session.cpp:374-390`（检测路径、回退路径、NaN、钳位、live 探针） |

接口版本：`IDXGIOutput6` 自 Windows 10 1607 起提供；本项目经 `QueryInterface` 取得，不静态链接 DXGI。

### B.2 本机实测（`.vs\phase16\dxgi_output_probe.cpp`，日志 `dxgi_probe_run.log`）

```
Adapter 0: NVIDIA GeForce RTX 5060 Laptop GPU LUID 00000000:0000D4CE
  Output 0: \\.\DISPLAY1 attached=1
    IDXGIOutput6::GetDesc1 OK: ColorSpace=12 BitsPerColor=10 MinLuminance=0.0483 MaxLuminance=57096.7734 MaxFullFrameLuminance=57096.7734
    Desktop=(0,0)-(2560,1600)
Adapter 1: Microsoft Basic Render Driver LUID 00000000:00010815
total outputs: 1
```

生产代码路径的输出（`A3_peak_nits_test.log`）：

```
[PLAYBACK] display peak nits: 4000.000000
```

即 `MaxFullFrameLuminance` 被钳到挡位上限 4000。

### B.3 交叉证据与疑点

- 面板：BOE NE160QDM-NYL（WMI `WmiMonitorID`）。
- EDID（`.vs\phase16\A3_edid_hdr_parse.log`）：CTA-861 HDR static metadata `maxCLL=106 nits maxFALL=106 nits`。
- 57096.7734 nits 远超任何消费级面板，也不符合 EDID；疑为 NVIDIA 驱动对该面板返回的默认/无效值（单位或初始化问题），**未能证实**具体来源。
- 现有规则不会把它当失败：`>= 400` 即视为检测成功并钳位。是否改规则属 SPEC §3.3 解释，见 P-3g-1。

## 附录 C：本步产物索引

| 文件 | 内容 |
|---|---|
| `.vs\phase16\A3_build.log` | `.\build.bat` 全量输出 |
| `.vs\phase16\A3_tests_windows-msvc-ninja.log` | 指定测试二进制全量 |
| `.vs\phase16\A3_audit_types.log`、`A3_audit_globals.log` | 独立静态审计 |
| `.vs\phase16\A3_gui_pmv2_225.*`、`A3_gui_unaware_225.*` | 225% A/B（720p HDR 样本）日志与截图 |
| `.vs\phase16\A3_4k_pmv2_225.*`、`A3_4k_unaware_225.*` | 225% A/B（4K HDR 无超分源）日志与截图 |
| `.vs\phase16\A3_crop_*.png`、`A3_4k_crop_*.png` | 同坐标 640×400 裁剪图 |
| `.vs\phase16\A3_gui_run1.*` | 首次 225% GUI 运行日志 |
| `.vs\phase16\dxgi_output_probe.cpp/.exe`、`dxgi_probe_build.log`、`dxgi_probe_run.log` | R5 DXGI 探针 |
| `.vs\phase16\A3_peak_nits_test.log` | R5 生产路径用例输出 |
| `.vs\phase16\A3_edid_hdr_parse.log` | EDID HDR 元数据解析 |
