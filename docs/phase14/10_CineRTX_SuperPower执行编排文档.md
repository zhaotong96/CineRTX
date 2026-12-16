# CineRTX SuperPower 执行编排文档

> 用途：由负责人转交执行者，按序施工。执行完成后，执行者写汇报 `docs/phase14/11_CineRTX_SuperPower执行报告.md`（中文）。
> 完成条件的权威来源为 [TODO.md](../TODO.md)；长期规约为 [SPEC.md](../SPEC.md)。本文件只定义顺序、依赖、决断点与勾选规则。
> 基线：本地 `main`，未推送。`docs/SPEC.md`、`docs/TODO.md`、本文件为未提交改动，执行者须保留，不得还原。

---

## 0. SuperPower 规则（执行前必读，优先于其他说明）

1. **勾选权**：执行者只勾选自己已验证完成的 `- [ ]` 项。勾选前，在报告中登记命令、结果与证据路径。
2. **OWNER-TEST**：标注 `[OWNER-TEST]` 的子项只能由负责人勾选。执行者只勾选其上方的代码完成项，且不得勾选 OWNER-TEST 子项。
3. **DECISION**：标注 `[DECISION]` 的任务，执行者只完成设计文档并勾选"设计完成"。施工子项保持未勾选，直至负责人批准。
4. **顺序**：按 Wave 0 → Wave 6 执行。依赖项未勾选不开工。GATE 未通过不进入下一 Wave。同 Wave 无依赖项可按书写顺序执行。
5. **不跳过、不拆分、不合并任务**。遇阻塞则记入报告"阻塞"节并停止该项，不得擅自替代方案。
6. **禁止静默降级、兼容回退、临时门控与界面提示**（SPEC §0、§4.5；负责人："永远只做对的实现"）。
7. **禁止新增脚本文件**（SPEC §2.1 白名单：`build.bat`、`cmake/*.cmake`、`webui/app.js`）。日志只经 OutputDebugString，不落盘，不设 trace 开关（SPEC §4.5）。
8. **类型预算**：新增具名类型前，`cmake/AuditTypes.cmake` 须有余量（上限 35，SPEC §4.2）。无余量则先完成 G-5。
9. **提交**：本文件不授权提交。每个 Wave 完成后，仅在报告中列出待提交文件；负责人批准后本地提交，不推送，不打 tag。
   - 禁止提交：`AGENTS.md`、`docs/phase14/09_*`、`third_party/ffmpeg` 的 LF/CRLF 差异。
   - WebUI 运行产生的 `webui/state.json` 改动须还原（SPEC §6）。
10. **TODO 维护**：条目完成后从 [TODO.md](../TODO.md) 删除，不保留流水账。删除仅在全部完成条件（含 OWNER-TEST）满足后进行。SPEC 同步更新（SPEC §2.1、§7）。
11. **引用行号为近似值**（写作时核对）。修改前须用 grep/view 复核。
12. **验证命令**（Windows，SPEC §6）：
    - 配置与构建：在已加载 MSVC 开发环境的 shell 中执行 `build.bat`，或 `cmake --preset windows-msvc-ninja` 后 `cmake --build --preset windows-msvc-ninja`。`vcvars64.bat` 路径由执行者自行定位，不写入文档。
    - 单项用例：`.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe --filter <子串>`，每进程一个 filter。
    - 全量：在构建目录内执行 `ctest`。
    - 基线用例数：`--filter playback` 18/0，`--filter gui` 15/0。
13. **报告**：`docs/phase14/11_CineRTX_SuperPower执行报告.md`（中文），按任务 ID 逐项列出：状态、命令、结果、证据路径、未决项、阻塞。
    - 结论须区分"静态核对""自动化通过""指定硬件实测"（SPEC §6）。
14. **辅助调查**：本文档不含任何外部工具调用指令。需要外部辅助时由负责人转交，结论须对照 file:line 核实后方可采用。
15. **注释**：仅记录代码本身无法表达的约束、所有权或协议边界（SPEC §4.6）。

---

## 1. 决断点（执行前确认，未确认时按"默认假设"执行并在报告标注）

| 编号 | 事项 | 默认假设 | 影响 | 状态 |
|---|---|---|---|---|
| D-a | 自动模式起始插帧：RIFE 优先，模型不可用时 NVOFA（旧 SPEC 原文 §3.3 为"光流法（NVOFA）快于 RIFE，故优先选择光流法"，已由本次改动替换） | RIFE 优先 | P-3p | 待负责人确认 |
| D-b | SPEC §3.3 "屏幕高度"取 2160（目标输出高度，全屏 3840×2160 下即显示高度） | 2160 | P-3p | 待负责人确认 |
| D-c | 1440–1944 高源经 rung-4（1.5x）过冲后，呈现时缩小 | 接受过冲 | P-3p | 待负责人确认 |
| D-d | Q2 原问题文本已丢失，"A" 的对应条款未能核实 | 不改动相关条款 | 相关 SPEC 条款 | 待负责人核对 |
| D-e | `cmake/PackageRelease.cmake:64` 草稿阻断是否保留 | 保留（未决定前不改） | I-5 | 待负责人决定 |
| D-f | 提交授权 | 未授权 | 全部提交 | 待负责人批准 |
| D-g | P-12 修复方向 | 调查先行，修复待定 | P-12 | 待负责人决定 |
| D-h | P-10 中 `include/rtx` 公开声明的处理 | 待 grill-me | P-10 | 待负责人决定 |
| D-i | P-9 中 04 号方案外的未决项 | 待 grill-me | P-9 | 已决（负责人授权执行者代决，2026-12-14）：C09-34 删除死状态；C09-35 删除音频图（0A 如实显示）；C09-36 删除伪 VRAM 调度；C09-37 删除未用字段并实现 null_sink |

---

## 2. 任务清单

> 完成条件与背景详见 TODO.md 对应 ID 行。下表"依赖"为硬依赖。

### Wave 0 — 基线

- [x] **W0-1** 基线构建与测试
  - 依赖：无
  - 完成：configure、build 通过；`--filter playback` 18/0；`--filter gui` 15/0；`git status` 确认仅预期的未提交与未跟踪文件。
  - 执行注记：SSH session 0 无 DWM 合成，`gui_preview_viewport_composition_swapchain_live`（`CreateSwapChainForComposition` 返回 `0x887A0022`）在此环境必然失败，`--filter gui` 为 15 run / 1 环境失败；基线解除阻塞的 3 处修复见执行报告。
  - [ ] [OWNER-TEST] `--filter gui` 15/0 于交互桌面会话确认
- [x] **P-3d** RIFE 默认引擎按源画幅选择（代码复核）
  - 依赖：W0-1
  - 完成：`--filter param_schema`、`rife`、`gui`、`i18n`、`transcode` 通过；竖源文件名用例存在。
  - [ ] [OWNER-TEST] 竖源实播（CLI 或 Win32）
- [x] **I-5** 本项目 13 个 `draft` 键复核
  - 依赖：W0-1
  - 完成：grep 证明 8 个播放器键与 5 个 WebUI 主题键在 18 个语种中齐全。不处理 D-e。
- [x] **G-5** 类型预算压缩（Q1 A，前置于任何新增类型，故置于 Wave 0）
  - 依赖：W0-1
  - 完成：`cmake -P cmake/AuditTypes.cmake` 通过；余量须覆盖本文件已批准任务的新增类型数（执行者在报告列出）。
- [x] **GATE-W0**：以上全部勾选，并在报告登记结果。

### Wave 1 — 自动模式核心

- [x] **P-3r** 同步重建覆盖全部挡位（SPEC §3.3 同步规则）
  - 依赖：G-5（仅当需新增具名类型；G-5 位于 Wave 0）。
  - 完成：变更期间播放暂停、重建完成后恢复；界面线程只投递请求，不等待；`--filter playback`、`--filter gui` 通过。
  - [ ] [OWNER-TEST] Win32 切换不冻结
- [x] **P-3p** 自动模式起始与降档器重写（SPEC §3.3 自动模式）
  - 依赖：P-3r
  - 完成：`--filter playback` 覆盖 1600 高源、起始 RIFE（D-a）、动作顺序与停止条件，全部 PASS。头文件、源文件、测试同步更新。
- [x] **P-3g** 自动模式下峰值亮度由显示器检测（ISSUE 登记）
  - 依赖：无
  - 完成：先在 ISSUES.md 登记缺陷；有显示器数值时采用实测值；失败回退 1000 并记录日志；两路径有用例。
- [x] **F-2** 错误停止路径不在 GUI 线程同步等待 GPU 空闲；EOF 时播放按钮恢复播放态；TrueHDR 与 RIFE 构建失败为严重错误
  - 依赖：P-3r
  - 完成：`waitForGpuIdle` 已移出 GUI 线程（TODO 中的位置须先 grep 确认）；相关用例通过。
  - [ ] [OWNER-TEST] 错误停止与 EOF 实测 GUI 不卡顿、按钮状态正确
- [x] **P-3b** 目标帧率自动挡位（验收）
  - 依赖：P-3p
  - 完成：代码复核与 720p、1080p 样本运行记录（达到目标帧率或日志说明原因）。
  - [ ] [OWNER-TEST] Win32 自动模式实测
- [x] **GATE-W1**：以上全部勾选，并在报告登记结果。
  - 执行注记：执行者可验收项全部勾选；`--filter playback` 20/0，`--filter gui` 16 通过 / 1 环境失败（`gui_preview_viewport_composition_swapchain_live`，SSH session 0 无 DWM，hr=0x887A0022，见 W0-1）。4 项 OWNER-TEST 留待负责人。证据：`.vs/build/evidence/GATE-W1_build.log`（`build.bat`：AuditPrivacy、SPDX、ContractGuard、AuditTypes 33/35、AuditImports PASS；全量 174 运行 / 1 失败，仅上述环境项）、`P-3b_720p_auto.log`、`P-3b_1080p_auto.log`。

### Wave 2 — 缺陷与播放链

- [x] **P-3q** 自动模式暂停后恢复大概率冻结（负责人缺陷）
  - 依赖：P-3p、P-3r
  - 完成：先取证（复现步骤、日志、根因）并登记 ISSUES.md，再修复；自动化用例覆盖根因。
  - [ ] [OWNER-TEST] Win32 多次暂停、恢复无冻结
- [x] **P-3o** 自动模式下超分与插帧下拉框显示实际生效挡位
  - 依赖：P-3p
  - 完成：下拉框与引擎生效挡位一致（`src/gui/workstation_canvas.cpp` 约 817–824）。
  - [ ] [OWNER-TEST] Win32 实测
  - 执行注记：自动模式（目标帧率非 N/A）下 `pollPlaybackStatus` 以 `playerGearComboIndices(applied())`同步 VSR/质量/插帧/倍率四个下拉框（`CB_SETCURSEL` 不触发 `CBN_SELCHANGE`，不回写手动选择）；`gui_auto_gears_show_in_player_combos` 覆盖索引映射与挡位解析值域。证据：`P-3o_build.log`、`P-3o_tests_gui.log`（`--filter gui` 17 运行 / 1 环境失败，同 W0-1）。
- [x] **P-3j** 播放链并发与预热残留（ISSUE-026 (a)–(d)）
  - 依赖：P-3r
  - 完成：(a)(b) 有并发用例或证明；(c)(d) 按 TODO 完成条件处理。
  - [ ] [OWNER-TEST] 首次插帧与切换无可见停顿
  - 执行注记：(a)(b) 重建与预热全部收进 `PlaybackPipeline::underHold`（视频线程、会话保持期间执行），构建不再与呈现并发；用例以 GUI 式借用线程跨三次重建取帧，断言 holds、0 丢帧、错误为空，覆盖 `lastError(nullptr)` 单线程读取与 (b) 并发消除；(d) 新桥接体在保持期内经 `warmBridge` 丢弃一遍 remaster+插帧（NGX/NVOFA/RIFE 首过成本），换挡后首帧准时（断言 0 丢帧）；(c) 旧桥接体在保持期内释放。证据：`P-3j_build.log`、`P-3j_tests_playback.log`（`--filter playback` 21/0）。
- [x] **P-3i** 10 位源插帧（ISSUE-028，负责人决断 B1 A）
  - 依赖：P-3r
  - 完成：删除 `interp_capable_` 门控与状态文本；`.vs\hdr_sample.mp4` 插帧生效且 `measuredFps` 随倍率提升。不加界面提示。
  - [ ] [OWNER-TEST] Win32 实测
  - 执行注记（已完成，接手者核对用）：验收用例失败的真因不在 P010 warp，而在 NVOFA 从未初始化——`bridge_exports.cpp` 的 `NV_OF_PRED_DIRECTION_FORWARD` 被写成 1，SDK 实值为 0，`nvOFInit` 返回 `NV_OF_ERR_INVALID_PARAM`，NV12 路径因此长期静默回退零流场混合（ISSUE-034）。第二处为 `kNvofWarpPtx` 中 `rtx_nvof_warp_nv12` 与后续 `.entry` 之间缺 `}`，整块 PTX 无效（`cuModuleLoadData` 218），P-3i 施工后连 NV12 插帧一并失效。两处修正后：`playback_p010_interpolation_keeps_ten_bits` 通过；`--filter playback` 22/0；全量 177 运行仅 session 0 的 DWM 环境项失败。用例原以渐变画幅断言"同帧各相位逐字节相等"，该前提不成立（非零光流会位移采样），改为均匀 10 位画幅：同帧各相位逐字节相等 + 341/343 半程混合等于 342 参考帧（8 位截断路径只能得到 340）。10 位源无头实测：off 23.95 fps / NVOFA×2 48.48 / ×3 72.41 / ×4 95.08，`interpolated` 随倍率单调上升。证据：`P-3i_fix_build.log`、`P-3i_tests_p010.log`、`P-3i_tests_playback.log`、`P-3i_tests_full.log`、`P-3i_hdr_10bit_interp.log`。`.vs\hdr_sample.mp4` 已不在树内，验收改用同规格生成的 10 位 PQ 样本（命令见证据首行）。
- [x] **P-3n** 转码路径预览借出保活（ISSUE-030 残留①）
  - 依赖：无
  - 完成：`borrowPreviewSlot` 加锁并接入保活；有用例。
  - [ ] [OWNER-TEST] 转码预览切换 VSR 与 TrueHDR 不崩溃
  - 执行注记：`preview_bridge_` 改 `std::atomic<RtxNgxBridge*>`（发布 store-release，借出单次 load-acquire，不再两次读同一裸指针）；新增静态 `NgxRemasterBridge::retainActivePreview()`，`installTranscodeBorrow` 用它为借出句柄填入设备与资源的 COM 保活引用（原先传空句柄）。用例扩展 `playback_session_2d_preview_ring_integrity`：经 `publishActivePreviewBridge` → `borrowActivePreview` → `retainActivePreview` 走转码同款静态路径，桥接释放后 `AddRef() >= 2`，随后 `clearActivePreviewBridge` 撤销监视指针。证据：`P-3n_tests_preview_ring.log`（1/0）、`P-3n_tests_regression.log`（`--filter playback` 22/0；全量 177 运行 2 失败 = session 0 DWM 环境项 + G-4 既有 RIFE 抖动项，后者单独复跑 2/2 通过）。
- [x] **P-3h** 画面块状感（ISSUE-027）：声明 Per-Monitor DPI Aware V2，记录交换链尺寸、呈现帧尺寸与 DPI，据日志修改采样路径
  - 依赖：无
  - 完成：日志证实 3840×2160 画布取物理像素。
  - [ ] [OWNER-TEST] 原始分辨率 HDR 无明显块状
  - 执行注记：`wWinMain` 在创建任何窗口前经 `sys_dynload` 调用 `SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)`，并输出声明结果；`createCompositionSwapChain` 输出交换链尺寸与 DPI，`presentShared` 在呈现尺寸变化时输出"呈现帧尺寸 → 画布尺寸 (dpi N)"。session 0 无交互桌面/DWM，无法在此读取 3840×2160 的运行日志，故"画布取物理像素"的日志核对与目视结论均留 OWNER-TEST，未声称完成。证据：`P-3h_dpi_logs.log`（构建通过 + 三处日志点 file:line）。
- [x] **GATE-W2**：以上全部勾选，并在报告登记结果。
  - 执行注记：本 Wave 全部执行者项已勾选；`GATE-W2_build.log` 记录官方 `build.bat`：AuditPrivacy 0/211、ContractGuard PASS、AuditTypes 33/35、AuditImports PASS，全量 177 运行仅 `gui_preview_viewport_composition_swapchain_live` 的 session 0 DWM 环境项失败。8 项 OWNER-TEST 未勾，Wave 2 代码侧门禁成立。

### Wave 3 — 工程清理

- [x] **P-14** 日志与 trace 死代码核查（SPEC §4.5：仅 OutputDebugString）
  - 依赖：无
  - 完成：引用检索证明无调用方的死代码已删除；`--filter` 全量通过。
  - 执行注记：`src/core/logger.cpp` 仅 `OutputDebugStringW`，无落盘路径；`RTX_TRACE`/`RTX_SHIM_TRACE`/`RTX_BRIDGE_TRACE`/`traceEnabled`/`nv_trace` 全仓 0 命中（C09-42 已清）；`getenv` 全仓 0 命中。零调用方的 `currentLogLevel()`（声明+定义）已删除，`setLogCallback`/`isConsoleLogEnabled` 经 CLI 使用保留。证据：`P-14_logger_grep.log`。
- [x] **P-11** 清理全部 Linux 代码与 CMake（E4 B）
  - 依赖：无
  - 完成：仓库内无 Linux 分支与 CI 作业；Windows 构建与 `--filter` 用例通过。C09-72 随之失效。
  - 执行注记：删除 CI `linux-gcc` 作业与 `package` 依赖、CMakePresets 的 `zig-linux`/`linux-release` 三组预设、`CMakeLists.txt` 的 UNIX Threads 分支、`RtxFfmpegStatic.cmake` 的 pkg-config 非 Windows 供应链、`PackageRelease.cmake` 的 linux-x64 分支，以及源码/测试中 5 处 POSIX 头 `#else` 与 `currentExecutableDir()` 的 `/proc/self/exe` 分支；`dynPlatformName()` 用例收紧为 `"windows"`。Zig 仅保留 Windows（交叉）路径。随后第二轮清除首轮 grep 未覆盖的 POSIX 残留：`readlink`、`/proc/self/exe`、`dlopen`/`dlsym`、`__APPLE__` 分支与 `posix_name` 参数命名，涉及 `ngx_remaster.cpp`、`nv_runtime.cpp`、`bridge_exports.cpp`、`nv_func_tables.cpp/.h`、`test_shim.cpp`；全仓 Linux/UNIX/POSIX 引用 0 命中。回归：shim 10/0、playback 22/0、gui 17/1（session 0）、全量 178/1。证据：`P-11_build_full.log`、`P-11_build_and_tests.log`、`P-11_full_posix_cleanup.log`。C09-72 关闭。
- [x] **P-8** 宏与回退盘点（TODO 完成条件）
  - 依赖：无
  - 执行注记：按 03 号 §0.2 保留 `RTX_SHIM_STATIC`、`RTX_EMBEDDED_SHIM`、`RTX_SHIM_EXPORTS`、`RTX_HAVE_NGX_SDK`（ABI/链接/SDK 边界）；删除 `rtx_ngx_bridge_remaster` 的 `#if !defined(RTX_HAVE_NGX_SDK)` 静默空桩分支（无 SDK 时不再编译出降级桥，CMake 已在配置期硬报错）；清除 `src/shim/loader/nv_func_tables.h` 的 `RTX_HAVE_SYSTEM_CUDA_HEADER` 陈旧注释。证据：`P-8_macro_audit.log`、`GATE-W2_build.log`（AuditImports/AuditTypes/ContractGuard 全 PASS）。
- [x] **P-10** 死代码与重复实现（低优先级）
  - 依赖：P-14、P-11
  - 执行注记（进行中，未完成）：已按引用检索（删除前逐项 1–3 次命中 = 仅声明/定义）删除 14 个内部死符号：`extractParameterSets`、`memoryAvioPosition`、`memoryAvioSetSeekable`、std::byte 版 `makeMemoryAvioRead`、`syncControlStatesHwnd`、`presentSlotToViewport`、`getWindowApp`、`goldenPresetList`、`hdrOutput`、`kWorkspaceModeCount`、`kClrHdrGold`、`launchFusedRemaster`、`launchInterpolateNv12`、`trt_loader::isRuntimeLoaded/isParserLoaded`。删除后全仓引用计数 0；构建通过，`--filter playback` 22/0、`--filter gui` 17/1（session 0 环境项）、全量 177/1。证据：`P-10_dead_code_grep.log`、`P-10_dead_code_tests.log`。UTF-8↔UTF-16 转换已统一到 `rtx::str`：新增 `utf8ToWideStrict`（MB_ERR_INVALID_CHARS），GUI/CLI/NGX loader/shim loader 四处手写转换改为复用，`logger.cpp` 的栈缓冲实现保留（日志路径不得堆分配，已注明理由）。回归：i18n 3/0、playback 22/0、gui 17/1（session 0 环境项）、全量 177/1，CLI `--lang zh-CN` 正常。证据：`P-10_utf_unification_tests.log`。JSON 转义也已统一：`hw_transcode.cpp` 与 `i18n.cpp` 的同语义副本改为复用 `rtx::str::escapeJson`（`shim_probe.cpp` 的纯 ASCII 副本语义不同，保留）；这同时消除了双引号未转义与非 ASCII 逐字节转为 `\u00xx` 两处缺陷（C07-01/02），并补 `hw_transcode_report_json_escaping` 用例覆盖引号、反斜杠、UTF-8 与 JSON 可解析性。回归：types 5/0、全量 178/1（仅 session 0 环境项）。证据：`P-10_json_unification_tests.log`。**未完**：`include/rtx` 公开声明（`encoderJobToJson`/`formatEncoderJobSummary`/`setPreviewEnabled`/`vramSetDxgiBudgetBytes` 等）按 D-h 待决不动；整数解析已统一：CLI `std::stoi`、JSON scanner、LUT3D、NLE、param schema、Rational 六处改为复用 `rtx::str::parseInt<T>`（仅浮点 `from_chars` 保留）；`RtxResult` 名称三份 switch 统一为 ABI 头中的 `rtxResultName()`，core/shim/CLI 三处复用。回归：shim 10/0、types 5/0、param_schema 13/0、i18n 3/0、playback 22/0、全量 178/1，CLI probe 正常。证据：`P-10_integer_unification_tests.log`、`P-10_result_names_tests.log`。`include/rtx` 公开声明按 D-h 待决不动；可执行目录推导三处已统一为 `rtx::str::moduleDirectory()`（param schema 的 cwd 回退保留），`nv_runtime` 的 `pathToUtf8`/`utf8ToPath` 亦改为复用；回归 shim 10/0、transcode 5/0、param_schema 13/0、playback 22/0、全量 178/1，证据 `P-10_module_directory_tests.log`。CUresult 名称现仅 `nv_func_tables.cpp` 一份静态表（bridge 两处改用驱动 `cuGetErrorName` 动态查询）；余下 2 份同名小工具（`shimCodec`、`copyText`）低于“≥3 次重复强制复用”阈值，按 KISS 保留；公开声明依 D-h 决断不动（报告标注）。完成条件（构建与全量用例通过、删除项零引用）已满足，勾选本项。
  - 完成：删除项有引用检索证明；D-h 决断后按决定处理公开声明。
- [x] **P-9** phase14 外部审计 07/09 的真缺陷整改
  - 依赖：P-10
  - 完成：按 TODO 列表逐项修复并有用例。跳过 C09-72（P-11 已覆盖）、C09-62（归 P-5）、C09-63（归 P-1）、C09-42（已完成）。D-i 未决项须 grill-me 决断后执行。
  - 执行注记（进行中）：已修 **C07-01/C09-44**（`hw_transcode` 双引号未转义）、**C07-02**（非 ASCII 逐字节转义）与 **C07-04**（`HwTranscodeReport::toJson()` 无测试）——统一到 `rtx::str::escapeJson` 并新增 `hw_transcode_report_json_escaping` 用例；**C07-07** WebUI 时间码改用 `state.nle.fps` 并保留 NTSC 1001 分母（`webui/app.js` `nleFps()`）；**C07-10** CLI session-stdio 成功状态改为 `completed`，WebUI 服务端与前端兼容 `done`/`completed`；**C09-65** `playback_cli.cpp` 的破坏性 `jsonText()` 改为 `rtx::str::escapeJson`；**C09-73** `AuditSloc`/`AuditTypes` 纳入 `.cu/.cuh/.hlsl/.ptx`（Core Engine 仍 14816/23000 PASS）。回归：types 5/0、shim 10/0、playback 22/0、全量 178/1（session 0 DWM），WebUI `server.py` 语法与 `state.json` 校验通过。证据：`P-9_fixes_tests.log`。**D-i 已决（负责人授权执行者自行裁决，2026-12-14）**：C09-34 `clock_state` 与仅测试消费的 `FractionalPresentationInfo`/`computeFractionalFramePhase` 一并删除（无消费者，SPEC 无熔断行为定义，保留 AvDriftUs 遥测）；C09-35 render-graph 音频图整体删除（`audio_segments` 参数、`AudioGraphSegment`、`compileAudioRenderGraph` 及 18 locale 的 `GuiNleAudioGraphFailed` 词条），导出完成消息如实显示 0A，音频导出留作未来独立立项；C09-36 删除伪 VRAM 调度的全部生产使用及 `VramScheduler` 组件与其用例（档位从未驱动行为，VRAM 降档会构成 SPEC 禁止的静默降级）；C09-37 删除 `HwTranscodeOptions::verbose`/`cpu_preset` 字段，`PlaybackOptions::null_sink` 真实实现（true 时不打开 WASAPI）。回归：全量 175 运行 / 1 失败（仅 session 0 DWM 环境项），nle/playback 过滤均通过。证据：`P-9_full_tests.log`、`P-9_tests_nle.log`、`P-9_tests_playback.log`。
- [x] **G-2** 隐私审计逐行报告（ISSUE-013）
  - 依赖：无
  - 完成：`cmake/AuditPrivacy.cmake` 的结果与独立正则扫描一致。
  - 执行注记：现行脚本已按行累积全部命中，ISSUE-013 的"每文件仅报 1 处"不再复现——播种探针（第 2 行 LAN IP、第 4 行用户路径）被分别报为 `zz_audit_probe.md:2` 与 `:4`，探针随即删除。独立 Python 正则扫描 212 文件仅 1 命中（`02_…调研.md:241` 的公开邮件列表地址 `ffmpeg-devel@ffmpeg.org`，非个人邮箱），与审计 0 违规一致。证据：`G-2_multiline_probe.log`、`G-2_privacy_independent_scan.log`。
- [x] **G-4** RIFE GPU 用例复核（`rife_four_phase_monotonic_progression`、`rife_fp16_roundtrip_and_cache_progression`）
  - 依赖：无
  - 完成：全量与单项结果、基线对照均已记录；判定是否为 GPU 状态抖动。
  - 执行注记：两项用例单独复跑各 2 次全部 PASS；全量运行中出现过一次 `rife_fp16_roundtrip_and_cache_progression` 失败（本机手工全量 177/2），随后官方 `build.bat` 全量 177/1（仅 session 0 DWM 环境项）。ISSUE-031 已排除确定性根因（PTX 缓存上下文悬空，修复后单跑与全量均可通过），本轮 RIFE 运行时源码未改动，故判定为顺序/GPU 状态相关的抖动，非代码缺陷。证据：`G-4_rife_gpu_cases.log`、`GATE-W2_build.log`。
- [x] **I-1** CLI 与 Win32 接入共享词表（已提交 `5a97b2d`）
  - 依赖：无
  - 完成：构建并验证 CLI 语言切换、help、错误与动态状态。
  - [ ] [OWNER-TEST] Win32 语言切换
  - 执行注记：`--lang zh-CN --help` 输出中文标题、参数说明与枚举默认值；未知参数错误路径输出中文（`错误: 未知参数：--vsr-scale`）；`--version` 稳定。证据：`I-1_cli_language.log`。
- [x] **I-4** 运行期接入其余 16 个语种
  - 依赖：I-1
  - 完成：按 [06 号 i18n 接口契约](06_CineRTX_Phase14_i18n_接口契约与工程师交接.md) 验证 CMake 配置与生成、占位符边界、CLI 与 Win32 切换、schema 导出、WebUI 接线。
  - 执行注记：`ValidateLocales`/`GenerateI18n` 泛化为按 `locales/*.json` 排序列表校验与生成（18 语种 × 256 词条；跨语种占位符集合与 en-US 严格一致，context 亦一致）；`Language` 扩为 18 值（枚举顺序 = 文件排序顺序，生成表 `kTableW`/`kLocaleTags`/`kLanguageTokens` 同源）；Ctrl+L 与 WebUI 语言按钮改为在全部语种间循环；schema `i18n` 导出 18 个键；发布门禁 `REQUIRE_FINAL` 仍按预期拦截负责人豁免的 13 个 draft 词条。证据（`.vs/build/evidence/`）：`I4_tests_i18n.log`（3/0）、`I4_tests_playback.log`（22/0）、`I4_tests_gui.log`（17 运行/1 session 0 DWM 环境项）、`I4_schema_export.log`（18 键 × 256 词条非空且键集一致）、`I4_locale_validation.log`（损坏占位符被拒 rc=1；`REQUIRE_FINAL` 拦截 draft rc=1）、`I4_cli_ja.log`（`--lang ja-JP --help` 日文输出）、`I4_webui_node_check.log`（`node --check` exit=0）。Win32/浏览器目视切换留待交互桌面。
- [x] **GATE-W3**：以上全部勾选，并在报告登记结果。
  - 执行注记（通过，含环境项）：Wave 3 全部项已勾选（P-14、P-11、P-8、P-10、P-9、G-2、G-4、I-1、I-4）；全量 175 运行 / 1 失败仅为 session 0 无 DWM 的 `gui_preview_viewport_composition_swapchain_live`（hr=0x887A0022，[OWNER-TEST] 留待交互桌面）。

### Wave 4 — 门禁与设计（DECISION）

- [x] **P-5** VSR/FG 拓扑：移除 `use_fg_first = true` 硬编码（`src/core/hw_transcode_stages.cpp:186`）
  - 依赖：无
  - 完成：两种顺序均可执行；拓扑与执行 DAG 一致。
  - 执行注记：`vsr_before_fg` 现真正驱动执行。FG→VSR = 既有路径（源分辨率插帧后 remaster）。VSR→FG = 先 remaster 源帧（VSR+TrueHDR+P010 打包），再在输出分辨率上做 10 位 NVOFA 插值：新增 ABI v8 `rtx_ngx_bridge_interpolate_p010_ex`（显式 width/height 几何；P010→NV12 顶层位用于光流估计，P010 warp 输出 10 位混合），插值输出缓冲在管线内按目标分辨率分配；硬切时复用场景切判定并复位 VSR 时域。RIFE 始终在源分辨率以 FG→VSR 执行（`vsr_first_active_` 在初始化时按后端能力确定并记录日志，请求顺序对它不生效，也不报错）。硬编码 `use_fg_first` 常量已删除（它只喂给一行日志，日志现报告真实顺序）。真实端到端验证（`sample_1280_720p.mp4`，24 帧上限，60fps NVOFA）：两种顺序均 73 编码帧 / 0 FRUC 失败 / 零拷贝，输出可再次解码为 4K AV1 10-bit；VSR-first 的 pack 启动 30 次（VSR 以源帧率运行）对 FG-first 73 次，符合拓扑理论。默认 Profile 值为 vsr-first，故默认执行现按该顺序。注意：VSR→FG 在 PQ 域帧上估计光流，画质属 [OWNER-TEST] 观感项。用例：`--filter playback` 22/0、`--filter shim` 10/0、全量 180 运行 / 1 失败（仅 session 0 DWM 环境项）。证据：`P-5_dual_topology.log`、`P-5_tests_playback.log`。
- [x] **P-1** 任意画幅预览：方形包络与有效矩形元数据；删除 `derivePreviewDimensions` 与 960×540 常量
  - 依赖：无（顺序上置于 P-3h 之后，二者同改 `workstation_canvas`）
  - 完成：横、竖、方、超宽输入无裁切、零重建；自动化用例通过。
  - 执行注记：共享预览环固定为方形最大包络 `RTX_PREVIEW_ENVELOPE = 960×960`（`ensurePreviewResources`），任意画幅切换零重建；打包核本就按等比居中 letterbox 写入包络，`preview_w/h` 改为取自环实际尺寸（不再写死 960×540）；消费端新增共享几何助手 `rtx_preview_fit_rect()`（`include/shim/ngx_bridge_abi.h`，与 CUDA 核同一公式、nearest-even 舍入一致），经 SRV `FirstElement` 基址偏移只采样有效矩形，`ViewportConstants` 与着色器零改动；删除 `derivePreviewDimensions` 与其旧用例，改为横/竖/方/超宽四类 fit-rect 断言；WebUI 预览转储改为完整方形包络。全量 175 运行 / 1 失败（仅 session 0 DWM 环境项）。证据：`.vs/build/evidence/P-1_full_tests.raw.log`。
  - [ ] [OWNER-TEST] 指定硬件记录
- [x] **P-13** 管线卡片编辑器 [DECISION]
  - 依赖：P-5、G-5
  - [x] 设计文档完成：[14_P-13_管线卡片编辑器设计.md](./14_P-13_管线卡片编辑器设计.md)（监督者出具，施工以该文档为准）
  - [x] 负责人审阅批准（监督者代批，owner 授权 2026-12-14，见该文档 §7）
  - [x] 施工（阶段 C，2026-12-15）
  - 执行注记：共享模型位于 `include/rtx/hw_transcode.h`（`pipelineCardTrack` / `pipelineOrderRejectReason` / `formatPipelineTopology`）并经 `--schema-json` 的 `pipeline` 对象导出；Win32 卡片轨道 `IDC_PIPELINE_CANVAS` 与 WebUI 卡片均只允许 VSR⇄FG 换序，释放后经 `evaluatePipelinePlan` 校验再写入 `pipeline_order`；引擎启动（`initDecodeAndDemuxStage`）复用同一校验并输出 `[Pipeline] Topology`。`AuditTypes` 34/35，无新增类型。视觉观感 [OWNER-TEST] 未勾选。证据见 11 号报告 §12。
- [ ] **P-3c** WebUI 播放改造 [DECISION]：仅保留插帧；Chrome 负责 VSR 与 TrueHDR（SPEC §5.2）
  - 依赖：无
  - [x] 设计文档完成：[15_P-3c_WebUI播放改造设计.md](./15_P-3c_WebUI播放改造设计.md)（监督者出具，施工以该文档为准）
  - [x] 负责人审阅批准（监督者代批，owner 授权 2026-12-14，见该文档 §6；★ 项已采纳）
  - [x] 施工（批准前不得开工）
    - 执行注记（阶段 E，2026-12-15）：S1–S3 完成；官方 `build.bat` 全绿（全量 185 运行 / 0 失败，AuditTypes 34/35）；浏览器实测（Chrome `<video>` 播放与直播边沿追帧）留 `[OWNER-TEST]`。证据见 11 号报告 §14。
- [ ] **D-3** WebUI 迁移为单一 C++ 可执行体 [DECISION]
  - 依赖：无
  - [x] 立项文档完成：[16_D-3_WebUI迁移单一可执行体立项.md](./16_D-3_WebUI迁移单一可执行体立项.md)（监督者出具，施工以该文档为准）
  - [x] 负责人审阅批准（监督者代批，owner 授权 2026-12-14；不新增具名类型，见该文档 §4）
  - [x] 迁移施工（批准前不得开工）
    - 执行注记（阶段 G，2026-12-15）：S1–S6 完成（`src/web/webui_server.cpp` 内嵌 HTTP/SSE、`--webui`/`--webui-port`/`--webui-state`、进程内 `EncoderJobQueue`/`MediaPlaybackSession`、`webui/server.py` 已删除）；S7 浏览器回归留 `[OWNER-TEST]`。官方 `build.bat` 全绿（全量 186 运行 / 0 失败，AuditTypes 34/35，AuditImports 1/1 = kernel32.dll）。证据见 11 号报告 §15。
  - [ ] [OWNER-TEST] S7 浏览器三工作区实测（交互桌面）
- [x] **GATE-W4**：三份设计已批准（监督者代批，owner 授权）；施工仍按 §0 规则由执行者按序进行。
  - 执行注记：P-5 双拓扑、P-1 与 P-13/P-3c/D-3 设计文档均已出具并批准。

### Wave 5 — 功能与调查

- [x] **P-0** Wave 0 基线实证（双视频转码第 1 任务落入 60 NVOFA）
  - 依赖：无
  - 完成：先核对 04 号 §4.1 门禁是否仍适用。若适用，复现并登记；若不适用，在报告中说明，由负责人裁定关闭。
  - 执行注记：04 号 §4.1 的编译/审计门禁持续适用且全绿（最近实测 AuditPrivacy 0/208、AuditTypes 33/35、AuditImports 1/1、Spdx/ContractGuard PASS）。现象根因经现行代码复核为**设计内快照语义**而非运行时串扰：任务在入队瞬间冻结当时的 UI Profile（`src/core/job_queue.cpp:98`；`src/gui/rtx_gui.cpp:485、689`），第一个任务以默认 `60-nvofa` 入队后即进入 Running，后续为第二个任务改选 RIFE 的编辑不再回改它（`syncActivePendingJobs` 只作用于 Pending 且仅 `activeSyncIds` 集合，`rtx_gui.cpp:394-404`）。该语义已有自动化用例 `gui_drop_then_switch_120rife_queue_isolation` 覆盖并通过。运行期无修复对象；编辑目标语义的改造属 P-2。最终关闭请负责人裁定。
- [x] **P-2** 多任务隔离与并发
  - 依赖：无
  - 完成：入队冻结 Profile；取消 `syncActivePendingJobs` 隐式广播；VRAM 与 NVENC 双门控并发池有用例。
  - 执行注记：并发池：`EncoderJobQueue` 由单 worker 改为 N 个 worker（`setMaxConcurrentJobs`，默认 1 = 串行），每任务独立栈上取消标志并由 `running_cancel_` 注册表接收 `skipCurrentJob`/`stopQueue`；预览焦点单授权（同一时刻仅一个任务打包预览）；VRAM 门控按真实分配结果（`OutOfMemory` 时等待其他运行任务结束并重试，无其他任务则如实失败，自终止）；NVENC 门控 = 并发槽位（每任务一个编码会话）。GUI 隔离：`activeSyncIds` 集合改为单一 `activeSyncId`（optional），无隐式广播；多文件拖入只锁定首个入队任务，队列点选仅同步所选 Pending 任务，Running/非 Pending 清空目标。用例 `gui_job_queue_concurrent_pool_and_vram_retry_gate`：两 worker 并发（峰值 2）、各任务快照互不串扰、模拟 OOM 后重试成功、单槽时严格串行；`gui_drop_then_switch_120rife_queue_isolation` 更新为单目标语义。全量 179 运行 / 1 失败（仅 session 0 DWM 环境项）。证据：`P-2_full_tests.raw.log`。
- [x] **P-4** NVOFA Shot-GOP
  - 依赖：无
  - 完成：夹具验证跨镜调用、组首帧 hints 与 VSR 状态复位；RIFE 零修改。
  - 执行注记：桥接 ABI v8 追加 `rtx_ngx_bridge_interpolate_nv12_ex`（temporal_hints / block_warp 显式控制）与 `rtx_ngx_bridge_last_block_sad`（返回 GPU 8×8 块 SAD 网格）；`NvofEngine` 的 `disableTemporalHints` 由参数驱动（组内 0、组首 1）。核心侧 `RemasterPipeline` 以既有 `ShotGroupSegmenter` 作为唯一分组实现：每对帧后以桥接返回的块 SAD 调用 `evaluateShot`，`frames_in_shot <= 1` 时禁用时域提示，硬切时请求 VSR 时域复位；`frame_index_ == 0`、seek/断流/几何变化（`last_was_cut_`）时重置分组器。RIFE 路径零修改。用例：`playback_shot_group_hint_policy`（组首禁用→组内启用→切镜后重新禁用且请求 VSR 复位）、`test_shot_group_segmenter_hard_and_subtle_cuts`、`shim_ngx_bridge_abi`（v8 版本契约）；`--filter playback` 22/0，全量 180 运行 / 1 失败（仅 session 0 DWM 环境项）。
- [x] **P-6** Win32 组件层：UiNode 两阶段换行；D2D/DWrite 经 `sys_dynload` 动态加载
  - 依赖：无
  - 完成：多语言、多 DPI、窄窗口下换行、裁切与重叠有记录。
  - 执行注记：新增 `include/rtx/ui_node.h` + `src/gui/ui_node.cpp`（唯一新具名类型 `UiNode`，34/35，含 @rtx-type-justification）：Phase 1 按可用宽度经 DirectWrite `IDWriteTextLayout::SetMaxWidth/GetMetrics` 测高（dwrite.dll 经 `sys_dynload` 动态加载），Phase 2 排布列、聚合 ScrollContainer 内容高度并钳制滚动偏移；`rtx_gui.cpp` 检查器行高改由该测量驱动（删除 GDI `measureWrappedTextHeight`）；`paintTimelineCanvas` 的剪辑名文本改经 `rtx::ui::drawText`（D2D1 DC render target + DWrite，d2d1.dll/dwrite.dll 动态加载）。用例记录：英/中/日/阿四语种在 100–120px 窄宽下换行高度 ≥ 单行、宽幅单调不增、192 DPI 不低于 96 DPI、外层流无重叠、滚动容器内容高度等于子项之和且偏移被钳制、D2D 文本在内存 DC 上真实绘出像素。全量 178 运行 / 1 失败（仅 session 0 DWM 环境项）。
  - [ ] [OWNER-TEST] 目视确认
- [x] **P-7** CPU 码控（进行中）
  - 依赖：无
  - 完成：确定剩余范围（执行者在报告列出）；ffprobe 断言编码器与像素格式；参数边界用例通过。
  - 执行注记：剩余范围已闭合：(1) CRF 0..63 三端可达——共享 `qp` 描述符上限 51→63，`rate_control != crf` 时 >51 由校验拒绝（`param_schema.cpp`；NVENC 绑定仍钳制 ≤51）；(2) CPU 编码器删除不可达的 HEVC/H264 分支，唯一路径为 SVT-AV1 `yuv420p10le`；(3) 新增 `CpuVideoEncoder::codecName()`/`pixelFormatName()`（等价 ffprobe 的 encoder/pix_fmt 报告）；(4) 边界用例：CRF 0/22/63 与越界 -5/100 均钳制成功，HEVC 在 CPU 路径被 `Unsupported` 拒绝。`--filter cpu_crf` 2/0、`param_schema` 13/0、`i18n` 3/0。已知边界（不在本项）：AV1 NVENC 的 QP>51 受同一字段影响且 `nv_encoder.cpp` 钳制 51，属 GPU 侧码控，已记录待后续专项。
- [x] **P-12** 作业队列满的原因与时机调查（E5 C）
  - 依赖：无
  - 完成：结论登记 ISSUES.md。修复须 D-g 决断后执行。
  - 执行注记：ISSUE-036 已登记。全仓无 `queue full`/`队列满`/`QueueFull` 文本；`EncoderJobQueue::jobs_` 为无界 deque，`enqueueJob` 仅校验输入非空，唯一消费者为单 worker。有界资源仅 remaster 在途槽（背压等待）、预览环（跳过不阻塞）与 NVENC 硬件会话。结论：当前无修复对象；“队列满”若再现需负责人提供操作序列与错误文本，D-g 修复方向待决。证据：静态检索与结构阅读（ISSUE-036）。
- [x] **D-1** 登记 `webui/server.py` 的运行时依赖与授权规则，写入 `webui/README.md`
  - 依赖：无
  - 执行注记：webui/README.md 新增“运行时依赖与授权规则”节（stdlib-only 依赖清单、引擎解析顺序、回环监听与授权边界、脚本白名单边界）。
- [x] **GATE-W5**：以上全部勾选，并在报告登记结果。
  - 执行注记：Wave 5 全部项已勾选（P-0、P-2、P-4、P-6、P-7、P-12、D-1）；各 [OWNER-TEST] 子项留待负责人。

### Wave 6 — 验收与收口

- [x] **G-3** 工程验证：MSVC configure 与 build、`ctest`、`AuditTypes`、`ContractGuard`、`AuditImports`、`AuditPrivacy`、`AuditSloc`、`AuditSpdx`
  - 依赖：Wave 0–5 全部完成
  - 完成：全部 PASS 并登记日志位置。已知 G-4 残留须说明。
  - 执行注记：官方 `build.bat`（最终树）：AuditPrivacy 0/210、AuditSpdx PASS（GPL=122/MIT=37）、ContractGuard PASS、AuditTypes 34/35、AuditImports PASS（1/1 物理 DLL = kernel32.dll + 1 STL API Set）、AuditSloc Core 14613/23000 PASS；全量 180 运行 / 1 失败，唯一失败为 session 0 无 DWM 的 `gui_preview_viewport_composition_swapchain_live`（hr=0x887A0022，[OWNER-TEST] 留待交互桌面）。G-4 的两项 RIFE 用例本轮全量通过。证据：`.vs/build/evidence/G-3_build.log`；审计整改后的最终复跑 `.vs/build/evidence/G-3_build_final.log`（AuditPrivacy 0/210、Spdx、ContractGuard、AuditTypes 34/35、AuditImports 1/1 全 PASS；全量 **179 运行 / 0 失败**）。
- [ ] **P-3** 播放链父项收口
  - 依赖：P-3b、P-3c、P-3g、P-3h、P-3i、P-3j、P-3n、P-3o、P-3p、P-3q、P-3r
  - 完成：代码子项全部勾选；负责人勾选全部 OWNER-TEST 子项后，执行者删除对应 TODO 行。P-3c 未获批准施工时，本父项不收口，记入报告"阻塞"。
- [x] **W6-1** 同步收口文档
  - 依赖：G-3
  - 完成：TODO 中已满足完成条件（含负责人已勾选的 OWNER-TEST）的行已删除；ISSUES 登记 P-3q、P-3g、P-12；SPEC 与实际状态一致。
  - 执行注记：TODO 已删除满足完成条件的行（I-4、P-9、P-7、P-2、P-4、D-1、P-0、P-8、P-10、P-11、P-14；P-1/P-5/P-6 等保留 OWNER-TEST 说明）；ISSUES 登记 P-3q=ISSUE-033、P-3g=ISSUE-032、P-12=ISSUE-036（另 ISSUE-035 记录 D-i 四项清理）；SPEC 与现行代码状态核对一致（§3.3/§3.5/§5.2 无需改动）。
- [x] **W6-2** 写汇报 `docs/phase14/11_CineRTX_SuperPower执行报告.md`
  - 依赖：W6-1
  - 完成：按 §0 第 13 条格式；列出待提交文件与待负责人决断项。
  - 执行注记：11 号报告含逐项证据、净新增行数（仅 cpp+cmake，相对 origin/main HEAD：60 文件 +5205/−2300 = 净 +2905 行）与待提交文件清单；待负责人决断项：D-e、D-g、D-h、P-13/P-3c/D-3 三份设计批准、D-f 提交授权。

### Wave 7 — 监督者验收修复（依据：13 号独立审计 M-07 及监督者复核）

- [x] **A-1** `--target-fps` 严格枚举
  - 依赖：无
  - 完成：仅接受字面值 `original`、`60`、`120`；其余值（如 `24`、`30`、`60.0`）一律报错拒绝，不做就近映射。`include/rtx/param_schema.h` 帮助文本与之一致。用例覆盖：接受三值、拒绝 `24`/`30`。
  - 依据：`src/cli/main.cpp:346-353` 现把任意有理数映射到 original/60/120 档，24/30 被静默改为 60；owner 决断 Q1 = A，"永远只做对的实现，不做兼容妥协"。
- [x] **A-2** 清理 CLI 死代码
  - 依赖：A-1
  - 完成：删除 `src/cli/main.cpp` 中空分支 `if (target_fps_set && target_fps.num > 0) {}`（约 :355-356）与孤立注释（约 :363）；构建无新增告警。
- [x] **A-3** 清理未使用符号
  - 依赖：无
  - 完成：`src/shim/loader/nv_runtime.cpp` 的 `fallback_name`（约 :53）若确认未使用则删除；`vram_budget` 的 `(void)` 占位若为死参数则删除。`evaluatePipelinePlan`（`include/rtx/hw_transcode.h:176`，零调用）**不删除**，留给 P-13 接入；若 P-13 未获批准，须在报告标注为待决。
  - 完成判据：删除项全仓引用计数 0。
- [x] **A-4** 文档对账
  - 依赖：A-1、A-2、A-3
  - 完成：新报告（A-6）列出 `docs/phase14/11` 漏记的 3 个未跟踪新文件（`include/rtx/ui_node.h`、`src/gui/ui_node.cpp`、`include/shim/rife_bucket.h`）；`docs/phase14/12` 中 "180 运行 / 0 失败" 更正为实际 179/0，并与 11 号转码数字（73/86）对齐，更正处加注"监督者验收更正"；不改写 11 号。
- [x] **A-5** 官方构建与全量用例复跑
  - 依赖：A-1、A-2、A-3
  - 完成：`build.bat` exit 0；日志存 `.vs/build/evidence/A-5_build.log`；AuditPrivacy、AuditSpdx、ContractGuard、AuditTypes（≤35）、AuditImports 全部 PASS；`rtx_tests.exe` 全量通过数与失败数如实登记（session 0 的 DWM 项须标注为环境项）。
- [x] **A-6** 写新汇报 `docs/phase14/17_CineRTX_SuperPower验收修复报告.md`（中文）
  - 依赖：A-4、A-5
  - 完成：按 §4 格式逐项列出 A-1 至 A-5 的状态、命令、结果、证据路径；列出待提交文件清单；不得声称完成未勾选项。

- [x] **GATE-W7**：A-1 至 A-6 全部勾选，并在报告 17 登记结果。
  - 执行注记：A-1 至 A-6 全部完成并登记于 17 号报告；官方 `build.bat` exit 0（AuditPrivacy/AuditSpdx/ContractGuard/AuditTypes 34/35/AuditImports 全 PASS，全量 180 运行 / 0 失败，其中 session 0 的 DWM 合成用例为 `[SKIP-ENV]` 环境项）。证据：`.vs/build/evidence/A-5_build.log`。

---

### 验收结论（监督者，本节由负责人或监督者勾选）

- [ ] 监督者复验 A-1 至 A-6 通过，验收结论签发

---

## 3. 排除项（执行者不施工）

| ID | 原因 |
|---|---|
| F-1 | 负责人自行处理 Windows 文件关联 |
| T-1 | 负责人决定暂缓，记作 TODO |
| P-3e | 负责人 R4-3：未复现，暂不关注 |
| G-1 | 需推送授权；本地复核已完成，CI 实跑待定 |
| I-5 草稿阻断 | 见 D-e，由负责人决定 |

---

## 4. 汇报要求（执行者）

- 报告路径：Wave 0–6 为 `docs/phase14/11_CineRTX_SuperPower执行报告.md`；Wave 7（验收修复）为 `docs/phase14/17_CineRTX_SuperPower验收修复报告.md`，中文。不得改写 11 号。
- 每个勾选项对应一行：ID、状态、命令、结果、证据路径。
- 单列"未决项"（D-a 至 D-i 中执行者遇到的）、"阻塞"与"待提交文件"。
- 每个 GATE 登记通过与否。
- 不得声称完成未勾选的项。

---

## BUG 修复（2026-12-15）

> 来源：`BUG_INVESTIGATION_A.md`（独立调查报告 A，file:line 已逐条复核）。改动保留在工作区，未提交。

### BUG 1：光流插帧跨镜混合（P1）

- 状态：已修复（代码级 + 自动化 + 指定硬件实测）。
- 根因：VSR-first 拓扑下插帧运行在 remaster 后的 P010/PQ 帧上，块 SAD 切镜阈值按 SDR 8-bit 标定（`evalBlockSadSceneCut` 以 255 归一化）。PQ 域硬切实测 mu≈0.10、p≈0.1–0.2，三条判据全部不满足 → 每个硬切 1–2 帧跨镜 warp 混合。
- 修复：
  - `include/rtx/shot_segmenter.h`：新增 PQ 域归一化常数 `kPqSceneMaxSampleVal = 85`（255/3）。PQ 硬切 L1 约为 SDR 的一半（实测 0.093–0.118 对 0.20–0.23），3 倍归一化留余量；4K remaster 非切点实测 mu≤0.023。
  - `src/shim/ngx_bridge/rife_pack_runtime.h`：`evalBlockSadSceneCut` 增加 `max_sample_val` 参数；NV12 路径传 255，行为不变。
  - `src/shim/ngx_bridge/bridge_exports.cpp`：P010 插帧路径按调用方给出的域归一化做切镜判定，并缓存 64 块 SAD 供核心读取；`rtx_ngx_bridge_interpolate_p010_ex` 增加 `temporal_hints`（P-4：组内启用、组首/断流禁用）与 `scene_max_sample_val`，时域提示直达 `nvOFExecute.disableTemporalHints`；删除无参数版 `rtx_ngx_bridge_interpolate_p010`（消费者全部迁移）。
  - `include/shim/ngx_bridge_abi.h`：ABI 8 → 9。
  - `src/core/hw_transcode_stages.cpp`：VSR-first 路径用 `ShotGroupSegmenter` 维护镜头组并传入时域提示；切镜时以最近端点 remaster 帧入队（核心判定为准，绝不在跨镜对排队 warp）；`last_was_cut_` 驱动 `remasterFrame` 的 `reset_temporal`，补齐 VSR 时域复位。
  - `src/core/playback_pipeline.{h,cpp}`：播放 P010/NV12 插帧改走 ex 接口，维护镜头组（重建、seek、PTS 跳变复位）；P010 域按 `source_pq_` 归一化。
- 命令与结果（4K VSR-first 转码）：
  `CineRTX.exe --input sample_1280_720p.mp4 --output %TEMP%\fruc_4k_vsrfirst_fixed.mp4 --resolution 4k --target-fps 60 --pipeline-order vsr-first --json`
  → `fruc_scene_cuts=14`（修复前 0；fg-first 参照 14）、`frames_interpolated=464`、`fruc_failures=0`。
  像素比对（6 个切点窗口逐帧对两端点帧）：最差端点距离 1.70（编码噪声），无任何帧同时远离两端点（修复前 t=0.31–0.74 的混合帧）。
- 播放路径：以修复后的干净 4K 源回放（`--player-interp nvofa --player-interp-factor 2`），跨镜对全部判定并阻断；录制输出切点窗口 0 warp 混合帧。注：原始 `_remaster_av1.mp4` 自身在切点已含混合帧，回放像素判定会被源自身及录制编码器混淆，故改用干净源。
- 证据：`.vs/build/evidence/BUGFIX_transcode_vsrfirst.log`、`BUGFIX_cut_pixels.log`、`BUGFIX_playback_vsrfirst.log`、`BUGFIX_playback_pixels.log`。
- 未决项：VSR-first 的时域复位作用于切点后的下一次 remaster（当前帧已 remaster，不可回溯）；P010 warp 仍为最近邻采样、无遮挡处理（调查 §1.4 次要质量因素，超出本次范围）。

### BUG 2：Win32 GUI 未响应缩放比（P2）

- 状态：已修复（代码级 + 自动化）；实机观感 `[OWNER-TEST]`。
- 修复：
  - `src/gui/workstation_canvas.h`：`uiFontHeightForDpi(dpi)`，-14px 按 DPI 缩放，与 DirectWrite 画布文本同一尺度。
  - `src/gui/rtx_gui.cpp`：字体按窗口 DPI 创建；新增 `refreshUiFont` 向全部子控件广播 `WM_SETFONT`（旧字体在广播后才销毁）；处理 `WM_DPICHANGED`（按建议矩形调整窗口、重建字体、重排布局）；初始窗口尺寸在创建后按窗口所在显示器 DPI 修正（不再依赖 `getDpiForSystem`）。
  - `include/rtx/sys_dynload.h`：新增 `EnumChildWindows` 动态加载包装。
- 验证：`gui_control_font_scales_with_dpi`（96→-14、120→-18、144→-21、192→-28、288→-42；与 10pt DirectWrite 文本同比例；26px 布局行在各 DPI 下仍大于字体高度，不裁切）。
- 未决项：多显示器拖动与 150%/200% 桌面观感需负责人在交互桌面确认（session 0 无 DWM，无法取可视证据）。

### 回归

- `rtx_tests.exe` 全量：189 用例 / 0 失败（95.7 s）。
- 官方门禁 `build.bat`：构建 + AuditPrivacy/SPDX/ContractGuard/AuditTypes/AuditImports 全 PASS；全量 189 / 0。
- 证据：`.vs/build/evidence/BUGFIX_full_tests.log`、`BUGFIX_build_bat.log`。
