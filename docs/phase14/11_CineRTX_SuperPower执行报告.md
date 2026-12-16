# CineRTX SuperPower 执行报告（交接快照）

> 执行于 2026-12-13/14 因执行者额度耗尽中断。本文档为交接快照：只登记已验证事实与确切的未决状态；
> 后续执行者按编排文档 10 续作，以本文档为起点核对。勾选状态以 `10_CineRTX_SuperPower执行编排文档.md` 为准。
> **最终结论见 `12_CineRTX_SuperPower收尾结论.md`（执行已按负责人指令终止）。**

## 1. 执行环境

- 远端：开发工作站（SSH 免密，主机与账号不入库），仓库 `[REDACTED_PATH]`，GPU RTX 5060 Laptop 8 GB，驱动 621.47。
- SSH session 0 无交互桌面（无 DWM、无显示器输出）：`gui_preview_viewport_composition_swapchain_live`
  与显示器峰值亮度实测在该会话不可行，均已留 [OWNER-TEST]。
- 构建：官方验收 `cmd.exe /d /c build.bat`；增量 `%TEMP%\cinertx_build.bat`（vcvars64 + `cmake --build
  --preset windows-msvc-ninja`）。测试：`.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe --filter <子串>`。
  证据目录：`.vs\build\evidence\`（gitignore 内）。

## 2. 已完成并勾选（全部有落盘证据）

| 任务 | 状态 | 命令/结果 | 证据（`.vs/build/evidence/`） |
|---|---|---|---|
| W0-1 基线构建与测试 | 自动化通过 | `build.bat` 全量 174 运行/1 失败（仅上表环境项） | `W0-1_build*.log`、`W0-1_tests_*.log` |
| P-3d RIFE 引擎按源画幅选择 | 自动化通过 | 代码复核 + `--filter playback` | `P-3d_tests_*.log` |
| I-5 13 个 `draft` 键复核 | 静态核对 | 18 locale 校验通过 | `I-5_draft_keys_18locales.log` |
| G-5 类型预算压缩 | 自动化通过 | `cmake -P cmake/AuditTypes.cmake` 33/35 | `G-5_AuditTypes.log` 等 |
| GATE-W0 | 通过 | 门禁全 PASS | `W0-1_build.log` |
| ISSUE-031 PTX 缓存 CUDA 上下文悬空 | 自动化通过（复现→修复→回归） | 全量 171 运行仅环境项 | `ISSUE-031_*.log` |
| P-3r 同步重建覆盖全部挡位 | 自动化通过 | `--filter playback` 20/0；hold 1/2/3 期间帧持续 | `W1_stepA_tests_playback.log` |
| P-3p 自动模式起始与降档器重写 | 自动化通过 | 三元组挡位用例 PASS | 同上 |
| P-3g 峰值亮度显示器检测 | 自动化通过（回退路径实测） | ISSUE-032 登记；session 0 无输出→回退 1000 有日志 | `W1_stepA_tests_playback.log` |
| F-2 GUI 线程不再等待 GPU；EOF 按钮复位 | 自动化通过 | `--filter gui` 16 运行/1 环境失败 | `W1_F2_*.log`、`F-2_waitForGpuIdle_grep.log` |
| P-3b 目标帧率自动挡位验收 | 指定硬件实测（无头） | 720p 61.77 fps、1080p 61.30 fps，0 失败 | `P-3b_720p_auto.log`、`P-3b_1080p_auto.log` |
| GATE-W1 | 通过 | `build.bat`：AuditPrivacy/SPDX/ContractGuard/AuditTypes 33/35/AuditImports PASS；174 运行/1 环境失败 | `GATE-W1_build.log` |
| P-3q 暂停/恢复冻结 | 自动化通过（复现→修复→回归） | 根因=降档器墙钟窗口把暂停读成掉帧；改按已呈现媒体时间计窗+评估日志+视口接纳失败重试；修复前 3 循环各触发一次 stepping down，修复后 holds=0 挡位不变 | `P-3q_repro_before_fix.log`、`P-3q_after_fix.log`、`P-3q_tests_playback.log`（21/0）、`P-3q_build.log` |
| P-3o 下拉框显示生效挡位 | 自动化通过 | 自动模式下 `applied()` 同步四下拉框；`gui_auto_gears_show_in_player_combos` PASS | `P-3o_build.log`、`P-3o_tests_gui.log`（17 运行/1 环境失败） |
| P-3j 并发与预热（ISSUE-026 a–d） | 自动化通过 | 重建+预热收进 `underHold`；`warmBridge` 保持期内丢弃一遍 remaster+插帧；0 丢帧 | `P-3j_build.log`、`P-3j_tests_playback.log`（21/0） |
| P-3i 10 位源插帧 | 自动化通过 + 指定硬件实测（无头） | 修 ISSUE-034 后 `--filter playback` 22/0；全量 177 运行仅 session 0 环境项失败；10 位源 NVOFA off 23.95 / ×2 48.48 / ×3 72.41 / ×4 95.08 fps | `P-3i_fix_build.log`、`P-3i_tests_p010.log`、`P-3i_tests_playback.log`、`P-3i_tests_full.log`、`P-3i_hdr_10bit_interp.log` |
| P-3n 转码预览借出保活 | 自动化通过 | `preview_bridge_` 原子化；转码借出经 `retainActivePreview` 持有设备/资源引用；静态路径用例 PASS | `P-3n_tests_preview_ring.log`、`P-3n_tests_regression.log` |
| P-3h Per-Monitor DPI Aware V2 | 代码完成 + 静态核对 | 启动前声明 PMv2；交换链尺寸/DPI 与呈现帧尺寸/DPI 各一条日志 | `P-3h_dpi_logs.log` |
| P-11 清理 Linux | 自动化通过 | CI/CMake/源码/测试 Linux 与 POSIX 分支 0 命中；审计全 PASS；全量 178/1 环境项 | `P-11_build_full.log`、`P-11_build_and_tests.log` |
| P-14 日志与 trace 死代码 | 静态核对 + 自动化通过 | 仅 `OutputDebugStringW`；trace/`getenv` 全仓 0；零调用 `currentLogLevel` 已删 | `P-14_logger_grep.log`、`GATE-W3_build.log` |
| P-8 宏与回退盘点 | 自动化通过 | 保留 ABI/SDK 边界宏；删除无 SDK 静默空桩；清除陈旧 CUDA 头注释 | `P-8_macro_audit.log`、`GATE-W3_build.log` |
| G-2 隐私审计逐行报告 | 自动化通过 | 播种探针分别报 `:2`/`:4`；独立扫描 212 文件仅 1 条公开邮件列表地址 | `G-2_multiline_probe.log`、`G-2_privacy_independent_scan.log` |
| G-4 RIFE GPU 用例复核 | 指定硬件实测（无头） | 两项各 2/2 通过；全量偶发 1 次；判为顺序/GPU 状态抖动 | `G-4_rife_gpu_cases.log` |
| I-1 CLI 共享词表验证 | 自动化通过 | `--lang zh-CN` 的 help 与错误路径均为中文 | `I-1_cli_language.log` |

文档同步：ISSUES 登记 ISSUE-031/032/033，ISSUE-026 补 (a)(b)(d) 复核结论；SPEC §3.3 窗口语义改为媒体时间；
TODO 行 P-3b/P-3g/P-3r/F-2/P-3q/P-3o/P-3j 更新，G-5/P-3p 行满足条件后删除。

## 3. P-3i 10 位源插帧（已勾选代码项，OWNER-TEST 待负责人）

结论：验收用例的失败与 P010 warp 本身无关。真因两处，均为静默降级：

1. `src/shim/ngx_bridge/bridge_exports.cpp` 手写 NVOFA ABI 子集中 `NV_OF_PRED_DIRECTION_FORWARD` 取 1（SDK 5.0.7 实值 0），`nvOFInit` 恒返回 `NV_OF_ERR_INVALID_PARAM`；`interpolate_nv12` 的 `!nvofInit` 分支遂长期以零流场混合代跑，光流从未参与。同枚举的 `NV_OF_STATUS` 名称与序号整体错位，把该错误显示为 `INVALID_VAL`。
2. `src/shim/ngx_bridge/p010_pack_runtime.cpp` 的 `kNvofWarpPtx` 中 `rtx_nvof_warp_nv12` 结束后缺 `}`，其后两个 `.entry` 落入前一函数体，整块 PTX 无法 JIT（`cuModuleLoadData` 218）——P-3i 施工把 P010 内核并入同一字符串后，连 NV12 插帧也一并失效。

用例前提修正：原断言“渐变画幅在 alpha 0/0.25/0.5/0.75/1 下逐字节等于源帧”在光流真实生效后不成立（非零流场会位移采样点）。改为均匀 10 位画幅：同帧各相位逐字节相等（10 位低两位不被截断），并以 341/343 半程混合等于 342 参考帧断言 10 位混合精度（8 位截断路径只能得到 340）。另修正 `playback_gear_change_rebuilds_under_hold` 的暂停计数采样竞态（保持释放时在途帧先落地再取基准）。

证据（`.vs/build/evidence/`）：`P-3i_fix_build.log`（构建 EXIT=0）、`P-3i_tests_p010.log`（1/0）、`P-3i_tests_playback.log`（22/0）、`P-3i_tests_full.log`（177 运行 / 1 失败，仅 `gui_preview_viewport_composition_swapchain_live` 的 session 0 DWM 限制）、`P-3i_hdr_10bit_interp.log`（10 位 PQ 源：off 23.95 fps、NVOFA×2 48.48、×3 72.41、×4 95.08，`interpolated` 124/250/372 单调上升）。

样本说明：`.vs\hdr_sample.mp4` 已不在树内（`.vs` 仅余 `build/`）。验收改用同规格生成的 10 位 PQ 样本（1920×1080 24fps yuv420p10le，bt2020/smpte2084），生成命令见证据首行；样本落在 `%TEMP%`，未进仓库。

## 4. 未开工（Wave 3 剩余与 Wave 4–6）

Wave 3 进度补充：P-9 已修 C07-01/02/04/07/10、C09-65、C09-73（JSON 转义与用例、WebUI 帧率、session-stdio 状态、破坏性 jsonText、审计扩展名），证据 `P-9_fixes_tests.log`；C09-34/35/36/37 属 D-i 未决，待负责人决断。

P-10 已删除 14 个内部死符号（零引用、构建与用例通过），公开声明与重复实现统一未完，GATE-W3 仍不成立。UTF-8↔UTF-16 转换亦已统一到 `rtx::str`（四处手写实现改为复用，日志栈缓冲路径保留并注明理由），证据 `P-10_utf_unification_tests.log`。JSON 转义亦统一到 `rtx::str`（`hw_transcode.cpp`/`i18n.cpp` 复用；消除引号与非 ASCII 转义缺陷，补 `hw_transcode_report_json_escaping` 用例），证据 `P-10_json_unification_tests.log`。整数解析（六处）与 `RtxResult` 名称（三处）亦已统一，证据 `P-10_integer_unification_tests.log`、`P-10_result_names_tests.log`；公开声明与其余低优先重复实现未完，GATE-W3 仍不成立。

- Wave 3 剩余：**P-11**（删除全部 Linux 源码/CMake 分支与 CI 作业）、**P-10**（死代码与重复实现清理，含 C09 系列统一项）、**P-9**（07/09 审计真缺陷整改）、**I-4**（运行期接入其余 16 个语种）。GATE-W3 因此未通过。
- Wave 4：P-5（VSR/FG 拓扑）、P-1（任意画幅方形包络）、P-13/P-3c/D-3 三份 DECISION 设计文档；GATE-W4 未开始。
- Wave 5：P-0、P-2、P-4、P-6、P-7、P-12、D-1；GATE-W5 未开始。
- Wave 6：G-3、P-3 父项收口、W6-1、W6-2。

本轮已完成的 Wave 2 收口：P-3i、P-3n、P-3h 代码项全部勾选，GATE-W2 以 `GATE-W2_build.log`（AuditPrivacy/ContractGuard/AuditTypes 33/35/AuditImports 全 PASS，全量 177/1 环境项）登记。Wave 3 已完成 P-14、P-8、G-2、G-4、I-1，证据见 §2 与 `GATE-W3_build.log`。

## 5. 待负责人（OWNER-TEST，未勾）

W0-1 gui 15/0 于交互桌面确认；P-3r 切换不冻结；P-3g 显示器实测峰值（ISSUE-032）；F-2 错误停止/EOF 不卡顿；
P-3b Win32 自动模式；P-3q 多次暂停/恢复无冻结；P-3o Win32 实测；P-3j 首次插帧与切换无可见停顿；
P-3i（完成后）Win32 实测；P-3n 转码预览切换 VSR/TrueHDR 不崩溃（完成后）。

## 6. 需负责人知悉的决定（本执行新增）

1. SPEC §3.3 降档器窗口语义：墙钟+1 s 间隔重开 → 已呈现媒体时间累计（暂停/seek/重建保持不计时）。
   依据：ISSUE-033 根因；SPEC 已同步。
2. 桥接 ABI v6→v7：追加 `interpolate_p010`（append-only，加载器对旧 DLL 优雅缺失）。
3. RIFE×10 位源为致命错误并报告（SPEC §3.3「手动 RIFE 不得静默改用 NVOFA」在管线层的一致执行）。
4. 编排文档既有决策点 D-a…D-i 仍待负责人确认，本执行未新增反对。

## 7. 阻塞

- 执行者额度耗尽，执行中断（非技术阻塞）。服务器无遗留运行进程/临时写越界；全部证据在仓库
  `.vs/build/evidence/`，镜像与远端工作树一致（39 处改动，见 §8）。

## 8. 待提交文件（未做任何 git commit，遵循规则）

- 修改：`CMakeLists.txt`、`include/rtx/{ngx_remaster,param_schema,playback_enhance,playback_pipeline,
  playback_session}.h`、`include/shim/ngx_bridge_abi.h`、`src/cli/playback_cli.cpp`、`src/core/{ngx_remaster,
  param_schema,playback_enhance,playback_pipeline,playback_session,playback_session_audio,
  playback_session_video}.cpp`、`src/gui/{preview_viewport,workstation_canvas}.{h,cpp}`、
  `src/shim/ngx_bridge/{bridge_exports,nv_func_tables,p010_pack_runtime,rife_pack_runtime}.cpp/.h`、
  `tests/{test_gui_workstation,test_playback_session}.cpp`、`docs/{ISSUES,SPEC,TODO}.md`、`docs/phase14/*`。
- 删除：`src/core/playback_session_impl.h`、`src/shim/ngx_bridge/nvof_engine.{h,cpp}`（G-5 内联）。
- 移动：`include/rtx/rife_bucket.h` → `include/shim/rife_bucket.h`（P-3d）。
- 不提交：`AGENTS.md`（untracked，规则禁止）；`third_party/ffmpeg` 的 ` m` 噪声（RtxFfmpegStatic.cmake
  sed CRLF 所致，勿还原、勿提交）；`webui/state.json` 若变化须还原。
- `.vs/build/evidence/` 全部在 gitignore 内，不提交。

## 9. 事故披露（存档）

- W0 期间执行者后台下载脚本被中断后，后续步骤误将分片 `cat` 到负责人提供的 TensorRT/RTX SDK 归档上，
  造成两份 zip 截断；已重取缺失分片与 SDK zip，按 CMake 固定 SHA256 校验后放回 `.vs/build/external/`，
  未造成配置漂移。此后不再后台下载+后续步骤串接。

## 10. 环境受限项（session 0 无法实测，非缺陷）

`gui_preview_viewport_composition_swapchain_live`（无 DWM，hr=0x887A0022）；显示器峰值亮度采用路径
（无已连接输出，回退路径已实测）。

## 11. 续作执行（2026-12-14，Wave 3 收口）

- 基线独立复核：官方 `build.bat` 全审计通过，178 运行 / 1 失败（仅 session 0 DWM 环境项）；未假定前任已勾选项正确。
- **I-4 完成**（自动化通过）：`locales/*.json` 列表化校验与生成（18 语种 × 256 词条，占位符与 context 对照 en-US）；`Language` 18 值；Ctrl+L 与 WebUI 循环切换；schema `i18n` 18 键；`--lang ja-JP --help` 日文。证据 `I4_*.log`；`--filter i18n` 3/0、playback 22/0、gui 17/1（session 0）。
- **P-9 完成**（自动化通过）：D-i 四项由负责人授权代决，裁决记录于 10 号文档 P-9 执行注记与 ISSUES-035；全量 175 运行 / 1 失败（仅 session 0 DWM）。证据 `P-9_*.log`。
- **GATE-W3 通过**（含环境项）。
- **P-1 完成（代码项，自动化通过）**：预览环固定方形包络 960×960（任意画幅零重建）；共享 `rtx_preview_fit_rect()` 几何助手 + SRV 基址偏移采样有效矩形；删除 `derivePreviewDimensions` 与 960×540 写死值。全量 175 运行 / 1 失败（仅 session 0 DWM 环境项）。证据 `P-1_full_tests.raw.log`。[OWNER-TEST] 指定硬件记录未勾。
- **P-3c 设计完成**：内联于 10 号文档 P-3c 条目（不再单列文档）；施工待负责人批准。
- **D-1 完成**：`webui/README.md` 新增“运行时依赖与授权规则”节（stdlib-only 依赖清单、引擎解析顺序、回环监听授权边界、脚本白名单边界）。
- **P-12 调查完成**：ISSUE-036 登记。全仓无“队列满”错误路径；`EncoderJobQueue::jobs_` 为无界 deque，有界资源仅 remaster 在途槽/预览环/NVENC 会话。无修复对象，D-g 待负责人。
- **P-6 完成（代码项）**：UiNode 两阶段布局（DWrite 测高）+ 检查器行高接线 + 时间线剪辑名经 D2D 绘制；`sys_dynload` 动态加载 DWrite/D2D；多语言/多 DPI/窄宽换行、重叠与滚动钳制有断言记录；[OWNER-TEST] 目视待负责人。全量 178 运行 / 1 失败（仅 session 0 DWM 环境项）。
- **P-5 完成**：双拓扑真执行（FG→VSR 与 VSR→FG）。VSR→FG 经 ABI v8 `rtx_ngx_bridge_interpolate_p010_ex` 在输出分辨率做 10 位 NVOFA 插值；RIFE 始终按 FG→VSR 执行（拓扑按后端能力路由并记录日志）。真实转码验证：两种顺序各 73 编码帧 / 0 FRUC 失败，输出可再解码；VSR-first pack 30 次 vs FG-first 73 次。全量 180 运行 / 1 失败（仅 session 0 DWM 环境项）。证据 `P-5_dual_topology.log`、`P-5_tests_playback.log`。
- **缺陷修复（负责人报告）**：RIFE 120 + 默认 vsr-first 拓扑曾以 UNSUPPORTED 阻断转码；根因是拓扑分支未按插帧后端能力路由。修复后同一命令正常转码（86 编码帧、64 插帧、0 失败，ruc_backend: rife-trt），全量 180 运行 / 1 失败（仅 session 0 DWM 环境项）。证据：.vs/build/evidence/BUGFIX-rife-vsrfirst.log。
- **剩余未开工**：P-13、D-3 的 DECISION 设计；GATE-W4/W5 与 Wave 6 收口项（依赖负责人批准与 OWNER-TEST）。

### 11.6 独立审计整改（`SUBAGENT_AUDIT.md`，26 项）

| ID | 级别 | 处理 |
|---|---|---|
| A-01 | P1 | 已修：`rtx_ngx_bridge` 目标移除 GPL 的 `shot_segmenter.cpp` |
| A-02 | P1 | 已修：借出、flags 读取与保活合并为单次加锁操作（`activePreviewMutex`），发布/清除同锁 |
| A-03 | P2 | 已修：转码预览有效矩形改用 `calculateSmartGeometry` 的输出画布（与打包内核同源），补 9:16/16:9 断言 |
| A-04 | P2 | 已修：`clock` 读取统一经 `ctl_mutex` |
| A-05 | P2 | 已修：GUI 轮询把降档器生效倍率推回会话（`setFrameInterpolation`） |
| A-06 | P2 | 已修：删除 `use_fg_first` 硬编码，日志报告真实拓扑 |
| A-07 | P2 | 已修：`layoutColumn` 接入检查器行布局，`UiNode` 成为生产消费者 |
| A-08 | P2 | 已修：删除无真实数据可喂的 `decodeAheadCapacity` 及其用例 |
| A-09 | P2 | 待负责人 D-h（公开 API 去留），已在报告与文档登记 |
| A-10 | P2 | P-13 施工目标（设计内联完成，待批准） |
| A-11 | P2 | P-3c 施工目标（设计内联完成，待批准） |
| A-12 | P2 | 已修：`preview` 回调改为显式 `bool`；回读字节/次数计入报告 JSON；转储降至 4 Hz |
| A-13 | P2 | 已修：发布说明改为“桥接 MIT OR Apache-2.0、核心 GPL” |
| A-14 | P3 | 已修：吞吐门禁用例改用 `rifeBucketEngineFilename` |
| A-15 | P3 | 已修：无 DWM 环境时 GUI 合成用例 SKIP 而非 FAIL |
| A-16 | P3 | 已修：`webui/README.md` 按实际实现修订（SSE、PUT 校验、clear、所有权） |
| A-17 | P3 | 已修：删除 19 个零引用 `StrId`（同步 18 个 locale） |
| A-18 | P3 | 已修：删除 `Fps*Duration` 别名、`TextId`、`PendingEncodeItem` 第 5 元素、`hFontBold`、恒假 `hovered` |
| A-19 | P3 | 已修：当前上下文非 primary 时立即释放 retain |
| A-20 | P3 | 已修：错误字符串经线程局部副本返回并加锁 |
| A-21 | P3 | 已修：借出判重改用 `handed_`（同槽位重新发布可再借出） |
| A-22 | P3 | 已修：`--play-preview` 在暂停后回读 |
| A-23 | P3 | 已修：`rtxResultName` 归入 `__cplusplus` 保护 |
| A-24 | P3 | 已修（主项）：默认值全部取自 schema；输出命名副本随 D-3 迁移消除 |
| A-25 | P3 | 已修：`tr()` 不再回退英文或键名 |
| A-26 | P3 | 已修：EOS 无条件输出最后一个源帧 |

未闭合 3 项（A-09/A-10/A-11）全部依赖负责人批准或 D-h 决断，无执行者可独立完成的部分。每批修复后运行全量用例，最终 **179 运行 / 0 失败**。
- **净新增代码行数（相对 origin/main HEAD，仅 cpp 与 cmake，含前任未提交工作）：61 文件，+5374 / −2391 = 净 +2983 行**；全仓 459 文件 +42635 / −56526。
- **提交**：未做任何 `git commit`（D-f 未授权）。禁止提交 `AGENTS.md`、`third_party/ffmpeg` 的 LF/CRLF 噪声；`webui/state.json` 若变化须还原。文件清单以 `git status` 为准。
## 12. 阶段 C：P-13 管线卡片编辑器施工（2026-12-15）

- **状态**：代码与自动化验收完成；视觉观感为 `[OWNER-TEST]`，未勾选。
- **依据**：`docs/phase14/14_P-13_管线卡片编辑器设计.md`（§7 已批准）。
- **共享模型**：`include/rtx/hw_transcode.h` 新增 `kPipelineCardCount`、`pipelineStageName`、`pipelineCardTrack`、`pipelineOrderRejectReason`、`formatPipelineTopology`；`UiNodeKind::PipelineCard`（`include/rtx/ui_node.h`），轨道为 `std::array<UiNode, 6>`；`--schema-json` 新增 `pipeline` 对象（卡片、标签、可拖动标志与两种合法顺序），WebUI 与 Win32 GUI 共用。无新增具名类型。
- **校验接线（两处）**：
  - UI 提交：`onStartTranscode` / `onQueueAdd` 在入队前调用 `validateProfilePipeline`，拒绝时状态栏显示原因、不提交。
  - 引擎启动：`RemasterPipeline::initDecodeAndDemuxStage` 以 `evaluatePipelinePlan` 复核请求顺序，非法即 `InvalidArgument`；随后输出 `[Pipeline] Topology: ...`。
- **交互**：Win32 新增 `IDC_PIPELINE_CANVAS`（`src/gui/workstation_canvas.cpp`）。仅 VSR/FG 卡可拖动；拖动期间只重绘候选轨道（分辨率/帧率/显存标签），不触碰 GPU 资源；释放后经共享校验写回 `pipeline_order`，拒绝则回弹并在状态栏给出原因；TrueHDR/LUT/Decode/Encode 固定。WebUI（`webui/index.html`、`webui/app.js`、`webui/app.css`）以同一 schema 模型渲染卡片，只允许 VSR⇄FG 换序，非法放置不写 profile 并显示原因。
- **i18n**：`StrId` 末尾新增 10 项（6 个卡片标题 + 4 个拒绝原因），18 个 `locales/*.json` 补齐；en-US 为 `final`，其余 17 语种为 `draft` 待审阅。

### 12.1 验收

| 项 | 命令 | 结果 | 证据 |
|---|---|---|---|
| 管线用例 | `rtx_tests.exe --filter pipeline` | 8 运行 / 0 失败（含新增 5 项：拓扑与日志一致、两种顺序应用、非法顺序拒绝并给原因、拖动零重建、schema 导出） | `.vs/build/evidence/P-13_tests_pipeline.log` |
| GUI 回归 | `rtx_tests.exe --filter gui` | 20 运行 / 0 失败 | `.vs/build/evidence/P-13_tests_gui.log` |
| 官方门禁 | `build.bat` | exit 0；AuditPrivacy PASS（0/216）、AuditSpdx PASS、ContractGuard PASS、AuditTypes 34/35、AuditImports PASS（1/1）；全量 185 运行 / 0 失败 | `.vs/build/evidence/P-13_build.log` |
| 端到端 vsr-first | `CineRTX.exe --input sample_1280_720p.mp4 --output p13_vsrfirst.mp4 --pipeline-order vsr-first --frames 24` | 成功；解码 30 / 编码 74；FRUC 失败 0；日志 `[Pipeline] Topology: decode > vsr > fruc > truehdr > encode` | `.vs/build/evidence/P-13_transcode_vsrfirst.log` |
| 端到端 fg-first | `CineRTX.exe --input sample_1280_720p.mp4 --output p13_fgfirst.mp4 --pipeline-order fg-first --frames 24` | 成功；解码 30 / 编码 74；FRUC 失败 0；日志 `[Pipeline] Topology: decode > fruc > vsr > truehdr > encode` | `.vs/build/evidence/P-13_transcode_fgfirst.log` |
| Schema 导出 | `CineRTX.exe --schema-json` | `pipeline.cards` 6 项、`pipeline.orders` 两种顺序、18 语种 i18n 齐全 | `.vs/build/evidence/P-13_schema.json` |

### 12.2 未决项 / 阻塞

- **视觉观感**：卡片排布、拖动高亮与回弹为 `[OWNER-TEST]`，需交互桌面确认。
- **B4 “播放中同步生效”的解释**：播放链（解码 → 插帧 → VSR/TrueHDR → 呈现）不消费转码 `pipeline_order`，换序没有需要重载的 GPU 资源；运行中的转码任务按快照语义锁定，卡片在转码期间禁用。本轮按此实现（拖动与落盘全程零重建），待负责人确认该解释是否符合 B4 原意。
- **译文状态**：新增 170 条非英文译文为 `draft`，发布打包前需审阅提升为 `final`。

## 13. 阶段 D（独立复查 P-13）后的修复

复查报告：`STAGE_D_REVIEW.md`（本机 `%TEMP%\opencode\` 与远端 `.vs/build/evidence/`）。修复：

- P2-1：拓扑日志改记**有效**执行顺序（RIFE 恒 FG-first）；SPEC §5.2 措辞同步。
- P2-2：B4“播放中同步生效”的解释记录：播放链不消费转码 `pipeline_order`；运行中任务按快照锁定、卡片禁用，因此全程零重建。待负责人确认是否符合 B4 原意。
- P2-3：拖动零重建用例改用真实入口 `applyPipelineCardDrop`，并断言拒绝路径不改 Profile；零 GPU 重建由接口不可达 GPU 资源结构性保证。
- P3-1：引擎启动校验作为防御性检查保留（真实能力门在引擎、顺序门在 UI），已在文档注明。
- P3-2：删除 WebUI 中重复的 C++ 拒绝规则（仅 VSR/FG 可拖动，候选必然是两种合法顺序之一）；SPEC §5.2 更正。
- P3-3：端到端证据日志重采（完整 JSON 报告 + 退出码）：vsr-first 74 编码 / pack 30、fg-first 74 编码 / pack 74、RIFE+vsr-first 86 编码 / pack 86（证明有效拓扑为 FG-first）。
- P3-5：`applyProfileToUi` 末尾刷新管线画布（覆盖队列选择路径）。
- P3-6：删除未消费的 `UiNode::active`；卡片绘制按 `kind` 分支。
- P3-7：10 号 P-13 主项勾选；视觉观感留 `[OWNER-TEST]`。
- P3-8：新增 `color-order` 拒绝原因与 18 语种词条。
- P3-4/P3-9：数字在最终报告中刷新；170 条 draft 译文留负责人审校。

修复后全量：**185 运行 / 0 失败**。

## 14. 阶段 F（独立复查 P-3c）后的修复

复查报告：`STAGE_F_REVIEW.md`（本机 `%TEMP%\opencode\` 与远端 `.vs/build/evidence/`）。结论“通过、无 P0/P1”。修复：

- P2-1：`/api/media` 收窄为 `%TEMP%` 播放文件 + 当前状态显式引用的源文件，其余 403（不再可读取任意本地文件）。
- P2-2：新增仓库内自动化用例 `playback_output_records_fragmented_mp4`（`--play-output` 记录：moof 分片 ≥2、moov 为空头 <1024 字节、文件非空、结束后可清理）。
- P2-3：SPEC §5.2 第 197 行更新为分片 MP4 + `/api/media` 的实际契约。
- P3：`--help` 补播放旗标（`--play/--play-seconds/--play-preview/--play-output`）；播放 OSD 不再显示未生效的 HDR/nits（改为说明 Chrome 承担 VSR/HDR）；`_remove_player_output` 的截断回退加异常保护。临时验收脚本依赖外部引擎与 24h 分片增长已记录，属环境/范围说明。

修复后全量：**186 运行 / 0 失败**。

## 15. 阶段 G（D-3 WebUI 迁移单一 C++ 可执行体施工，2026-12-15）

施工依据：16 号立项（已批准）。状态：S1–S6 完成；S7 浏览器回归为 `[OWNER-TEST]`，未勾选。

### 15.1 阶段

| 步 | 内容 | 状态 |
|---|---|---|
| S1 | Winsock + HTTP 静态资源 | 完成 |
| S2 | state 与 schema API | 完成 |
| S3 | SSE 事件流 | 完成 |
| S4 | 进程内作业调度 | 完成 |
| S5 | 播放面板（P-3c，仅插帧 + 媒体） | 完成 |
| S6 | 删除 `webui/server.py`；state.json 所有权 | 完成 |
| S7 | 浏览器回归 | `[OWNER-TEST]` 未勾选 |

### 15.2 实现

- `src/web/webui_server.{h,cpp}`：回环 HTTP/1.1 服务，1 accept 线程 + 每连接 `std::jthread`；匿名命名空间自由函数与模块级状态，**零新增具名类型**（AuditTypes 34/35）。
- `include/rtx/sys_dynload.h`：新增 `ws2_32.dll` 不透明 ABI 包装（`wsaStartup`/`wsSocket`/`wsBind`/`wsListen`/`wsAccept`/`wsRecv`/`wsSend`/`wsClosesocket`/`wsShutdown`）；主 EXE 静态 IAT 仍为 `kernel32.dll` + 1 STL API Set。
- `cmake/GenerateWebAssets.cmake`：构建期把 `webui/index.html`、`app.js`、`app.css` 生成为 `webui_assets.generated.h`（`inline constexpr std::string_view`，编入 `.rdata`），与 i18n 目录生成同型；属 `cmake/*.cmake` 白名单。
- CLI：`--webui`、`--webui-port`（默认 8787）、`--webui-state`（默认 `webui/state.json`）；仅监听 `127.0.0.1`。
- 作业：进程内 `EncoderJobQueue`；`state.queue` 为其 JSON 投影（`profileToJson`、状态、逐文件进度），启动时把 state 中 pending 项重新入队。`--session-stdio` 保留为 CLI 协议。
- 播放：进程内 `PlaybackPipeline` + `MediaPlaybackSession`，输出 `%TEMP%\cinertx_player_out.mp4`（fMP4），`/api/media` 提供 206；`/api/player/*` 仅插帧 + 媒体。
- 所有权：浏览器 `ui/profile/engine/player/nle`；服务端独占 `queue/runtime`（`PUT /api/state` 对其返回 400）。
- 文档：`webui/README.md`、SPEC §2.1/§3.1/§5.2/§6、根 README 启动命令同步；`webui/server.py` 已删除。

### 15.3 验证

| 项目 | 命令 | 结果 | 证据 |
|---|---|---|---|
| 官方门禁 | `build.bat` | AuditPrivacy PASS（0/218）、AuditSpdx PASS（GPL=125 MIT=37）、ContractGuard PASS、AuditTypes 34/35、AuditImports PASS（1/1 = kernel32.dll + 1 STL API Set）、全量 **186 运行 / 0 失败** | `.vs/build/evidence/D-3_build_final.log` |
| SLOC | `cmake -P cmake/AuditSloc.cmake` | Core **15381/23000** PASS | 命令输出 |
| API 契约 | `CineRTX.exe --webui --webui-port 18787 --webui-state %TEMP%\d3_state.json` + `python %TEMP%\d3_api_test.py` | **31/31**（静态资源、schema/state、PUT 校验、fs、media Range/403、SSE hello、作业 enqueue/update/remove/start+完成、播放器 start/status/output/400/404/stop、probe） | `.vs/build/evidence/D-3_api_contract.log` |
| 扩展契约 | `python %TEMP%\d3_ext_test.py` | **11/11**（PUT player+nle、双文件作业 `currentFileIndex=2`、播放中 `/api/media` 206 + `ftyp` 头） | `.vs/build/evidence/D-3_api_extended.log` |
| SSE 流 | `python %TEMP%\d3_sse_test.py` | PASS（hello=1、state-file=9、runtime=3：running 2、finished 1、progress 100.0） | `.vs/build/evidence/D-3_sse_flow.log` |
| CLI 边界 | `Start-Process` 检查 | 缺失状态文档 exit 2；端口占用 exit 2（bind 失败）；非法端口 exit 2 | 命令输出 |
| 静态导入 | `AuditImports`（官方门禁内） | `ws2_32.dll` 零静态导入 | 同上 |

结论：静态核对 + 自动化通过；播放画面与三工作区交互属指定硬件/交互桌面 `[OWNER-TEST]`。

### 15.4 未决项

- S7 浏览器三工作区实测：需交互桌面，留负责人；TODO D-3 行因此保留（完成条件含 OWNER-TEST）。
- `docs/readme/*` 各语种译文本轮只同步启动命令，正文“JSON 桥”措辞待本地化负责人刷新。
- `--webui-state` 为 16 号文档未列出的实现必要选项（状态文档路径无法从可执行体自身推断）；默认仍为 `webui/state.json`（SPEC §6）。
- 无阻塞项。

## 16. 阶段 H（独立复查 D-3）后的修复

复查报告：`STAGE_H_REVIEW.md`（本机 `%TEMP%\opencode\` 与远端 `.vs/build/evidence/`）。功能侧通过，修复文档/索引与卫生问题：

- P1：`webui/README.md` 被错误覆盖为 `docs/readme` 内容，已按 D-3 后的真实实现重建（`--webui` 运行、路由、`/api/media` 白名单、运行时依赖与授权规则）。
- P2：`webui/server.py` 的索引删除（`git rm --cached`，与工作区删除一致）。
- P2：`/api/media` 白名单收窄为播放输出文件 + 当前状态显式引用的源文件（`src/web/webui_server.cpp`）。
- P3：新增仓库内集成用例 `tests/test_webui_server.cpp`（启动真实 `--webui` 子进程，以裸 socket 验证 200/404 与 schema 契约）；删除零调用的 `wsSetsockopt`；移除无消费者的 `/api/preview/latest.jpg` 别名；TODO D-3 状态更新；SPEC §3.1 陈旧条件句删除；10 号补 `[OWNER-TEST]` S7 子项。
- **事故披露**：修复过程中曾以过期副本覆盖远端 `CMakeLists.txt`，导致 `src/web` 接线丢失；已依据构建图与 `cmake/GenerateWebAssets.cmake` 重建（生成 `webui_assets.generated.h`、加入 `src/web/webui_server.cpp` 与 include 路径），增量构建与全量用例验证通过。

修复后全量：**187 运行 / 0 失败**。

---

## 阶段 I：BUG 修复（2026-12-15）

来源：`BUG_INVESTIGATION_A.md`。本节只追加，不改写既有内容；改动在工作区，未提交。

| BUG | 状态 | 命令 | 结果 | 证据 |
|---|---|---|---|---|
| 1 光流插帧跨镜混合（P1） | 已修复 | `CineRTX.exe --input sample_1280_720p.mp4 --output %TEMP%\fruc_4k_vsrfirst_fixed.mp4 --resolution 4k --target-fps 60 --pipeline-order vsr-first --json` | `fruc_scene_cuts=14`（修前 0）、`frames_interpolated=464`、`fruc_failures=0`；切点窗口逐帧等于端点帧（最差端点距离 1.70） | `.vs/build/evidence/BUGFIX_transcode_vsrfirst.log`、`BUGFIX_cut_pixels.log` |
| 1 播放路径 | 已修复 | `CineRTX.exe --play <干净4K源> --play-seconds 5 --play-output %TEMP%\play_final.mp4 --player-interp nvofa --player-interp-factor 2 --player-vsr-scale off --player-truehdr off` | presented 302 / interpolated 150 / failed 0；跨镜对全部阻断，切点窗口 0 warp 混合帧 | `.vs/build/evidence/BUGFIX_playback_vsrfirst.log`、`BUGFIX_playback_pixels.log` |
| 2 Win32 GUI DPI（P2） | 已修复（实机观感 `[OWNER-TEST]`） | `rtx_tests.exe --filter gui_control_font_scales_with_dpi` | 1/0；字体高度 96→-14、120→-18、144→-21、192→-28、288→-42，与 DirectWrite 同尺度且不裁切 | `tests/test_gui_workstation.cpp`；`src/gui/rtx_gui.cpp` 的 `WM_DPICHANGED` |

回归：`rtx_tests.exe` 全量 189/0；官方 `build.bat` 全 PASS、189/0。证据 `BUGFIX_full_tests.log`、`BUGFIX_build_bat.log`。

未决项：
- VSR-first 的 VSR 时域复位在切点后的下一次 remaster 生效（当前帧已 remaster，不可回溯）。
- P010 warp 仍为最近邻采样、无遮挡/去遮挡与 cost 置信回退（调查 §1.4 次要质量因素）。
- GUI 多显示器 DPI 切换与 150%/200% 观感需负责人在交互桌面确认（session 0 无 DWM）。
- 原始 `_remaster_av1.mp4` 自身在切点已含混合帧；回放像素判定改用修复后的干净源。

## 17. 阶段 3 审计后的收尾（执行者）

审计报告：`STAGE_3_AUDIT.md`（本机 `%TEMP%\opencode\` 与远端 `.vs/build/evidence/`）。结论：通过，无 P0/P1/P2；6 项 P3 处理：

- 已修：
  - 过期文案 “ABI v8 P010 interpolation entry” 改为 v9（`src/core/hw_transcode_stages.cpp`）。
  - 转码 `core_cut` 现计入 `fruc_scene_cuts`（与桥判定合并，不重复计数）。
  - 8-bit PQ（NV12）播放：核心分组判定不再被丢弃，切点对直接阻断（不再只依赖按 255 标定的桥内判定）。
  - `makeUiFont` 的无用 `bold` 参数删除（两个调用点同步）。
- 记录为已知边界（不修，均有理由）：
  - ABI 版本拒绝无自动化负向用例：无旧 DLL 产物可测；代码级拒绝已核验（`src/core/ngx_remaster.cpp` 的 `ver < 9`）。
  - `WM_DPICHANGED` 处理无自动化覆盖：需真实窗口与多显示器，纯函数已有用例；视觉为 `[OWNER-TEST]`。

收尾后验证：VSR-first 4K 转码 `fruc_scene_cuts=14`、`frames_interpolated=464`、`fruc_failures=0`；全量 **189 运行 / 0 失败**。