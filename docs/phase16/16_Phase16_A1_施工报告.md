# Phase 16 A1 施工报告（R1、R2）

- 基线：`a14991b`（tag `phase16-baseline`），工作树干净
- 环境：Windows / MSVC（Ninja）/ NVIDIA RTX 5060 Laptop GPU（8123 MiB，sm_120，CUDA 13.5）
- 性质：故障调查（R1）+ 规约对照（R2）；产品代码零改动
- 日志目录：`.vs\phase16\`

## 1. 目标

| 项 | 要求 | 本步结果 |
|---|---|---|
| R1（P-3q） | 复现“自动模式下暂停后重新播放冻结”，给出复现率、日志、根因候选排序 | 未能复现（0/10 次）；给出 5 个根因候选与验证办法，见附录 A |
| R2（P-3p / P-3b） | SPEC §3.3 自动模式每条规则与实现逐条对照 | 完成 31 条对照；4 条部分符合，其余符合，见附录 B |

R1 与 R2 的证据与推导在附录 A、B；本文件第 2–7 节为规定的交付字段。

## 2. 改动文件列表

无。产品代码、测试、审计脚本、CMake 均未改动；`git status --short` 为空（除本报告）。

本报告与 `.vs\phase16\` 下的日志/取证文件是唯一产物：

| 路径 | 内容 |
|---|---|
| `docs/phase16/16_Phase16_A1_施工报告.md` | 本报告 |
| `.vs\phase16\A1_build.log` | `.\build.bat` 全量输出 |
| `.vs\phase16\A1_tests_windows-msvc-ninja.log` | 指定测试二进制全量输出 |
| `.vs\phase16\A1_audit_types.log`、`A1_audit_globals.log` | 静态审计输出 |
| `.vs\phase16\P-3q_run1..6.log` | R1 自动测试 6 次取证 |
| `.vs\phase16\P-3q_gui_run1..4.err/.out` | R1 GUI quick-play 取证（4 次） |

副作用披露：取证时我误用了 `--probe --input` 的参数顺序，CLI 回退为整片转码模式，覆盖了未跟踪的临时样例
`.vs\hdr_sample_remaster_av1.mp4` 与 `.vs\gemini_generated_video_6eaef4a7_remaster_av1.mp4`（现各 48 字节，原为 87 MB / 146 MB，内容不可恢复）。
`.vs\sample_1280_720p_remaster_av1.mp4`（输入本身）未被改动。二者是 `.vs` 下的临时验证素材，不参与构建与测试。

## 3. 构建结果

| 命令 | 退出码 | 结果 | 日志 |
|---|---|---|---|
| `.\build.bat`（仓库根，pwsh 直接调用） | 0 | configure + Ninja 构建 + 全部静态审计 + 内置测试通过 | `.vs\phase16\A1_build.log` |

构建期审计（摘自日志）：

```
[AuditPrivacy] PASS: 0 violations across 245 file(s) ([REDACTED_*] compliant).
[ContractGuard] PASS: Protected baseline symbols (lastBlockSad, isPreviewEnabled) intact.
[AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
[AuditImports] PASS (SINGLE-EXE): 1/1 physical DLL(s) = [kernel32.dll]; 1 STL API Set(s) = [api-ms-win-core-synch-l1-2-0.dll]
```

（`AuditSpdx` 成功时不输出；失败才阻断。）

## 4. 测试结果

| 运行 | 总数 | 失败 | SKIP | 日志 |
|---|---|---|---|---|
| `build.bat` 内置 `rtx_tests.exe`（default 树） | 198 | 0 | 1 | `.vs\phase16\A1_build.log` |
| `.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe`（全量，无过滤） | 198 | 0 | 0 | `.vs\phase16\A1_tests_windows-msvc-ninja.log` |

- 基线对照 198/0/1：一致。
- SKIP 数为 1（default 树）：`[ SKIPPED ] rife_trt_throughput_dual_engine_gate`（headless 主机无 4K RIFE 门控，`RIFE-GATE-SKIP`×2）。SKIP 不计失败，按要求报告。
- 指定测试二进制这一次运行没有 skip 行，汇总为 `198 test(s) run, 0 failed`；两份日志的差异只是哪个构建树/时机，结果均为 0 失败。

R1 取证另跑了 6 次单测（不计入上表）：

| 命令 | 结果 |
|---|---|
| `rtx_tests.exe --filter playback_pause_resume_does_not_trip_the_governor` ×6 | 6/6 PASS（约 15.4–16.0 s/次） |

## 5. AuditTypes / AuditGlobals 结果

独立实跑（`cmake -P`，基线同值，无改动）：

```
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 118 mutable global(s), all on documented boundary allowlist
```

退出码均为 0。日志：`.vs\phase16\A1_audit_types.log`、`.vs\phase16\A1_audit_globals.log`。

## 6. 未解决问题（含需要负责人裁定的问题）

| 编号 | 问题 | 证据 | 需要谁做什么 |
|---|---|---|---|
| R1-1 | P-3q 未能复现：10 次尝试 0 次冻结 | 附录 A.1–A.2 | 负责人提供冻结现场（操作序列、素材、DebugView 日志） |
| R1-2 | 增强失败（含 DeviceLost）静默丢帧，会话不停，画面冻结而音频继续 | `playback_pipeline.cpp:755-760`；旧日志 `.vs\build\playback-test.log` 有 `D3D12 device removed`；10 号文档 S-1 | 负责人裁决是否在 A5/P-1 整改 |
| R1-3 | seek 期间的 pause/play 被请求时捕获的 `resume` 覆盖 | `playback_session.cpp:146-151`；`playback_session_video.cpp:471-477,517,545`；09 号文档 §2.3.1/7-3 | 负责人裁决（涉及状态机语义与用例） |
| R1-4 | WASAPI `resume()→reopen()→join(worker)` 与音频线程 `write()` 抢 `control_` 的死锁窗口 | `wasapi_audio_output.cpp:324,364-368,269-280` | 需设备失效注入实验；06 号文档并发项 |
| R2-1 | “相邻呈现间隔超过 1 s（暂停、seek）时重开窗口”未按字面实现，现为媒体时间钳制 | `playback_pipeline.cpp:670-674` | 负责人裁决：按墙钟重开会回归 P-3q 的旧根因，建议维持现状并写入 SPEC 注记 |
| R2-2 | 插帧“方式”变化未清空已排队合成帧（仅“倍率”变化会清） | `workstation_canvas.cpp:1385-1391`；`playback_session_video.cpp:253-261` | 建议并入 P-3p/P-3r；单独修需新增 GUI 状态字段与用例 |
| R2-3 | TrueHDR 开启时，超分构建失败无法保留旧挡位（NGX TrueHDR 单实例约束） | `playback_pipeline.cpp:493-516` | 负责人裁决：SPEC §3.3 的“保留旧挡位”与单实例约束冲突，需在 SPEC 或实现中二选一 |
| R2-4 | 10 位源起始插帧强制 NVOFA、手动 RIFE 直接失败 | `playback_pipeline.cpp:442-445,449-453,806` | 属 RIFE 引擎能力边界，交 R3（P-3i）/负责人 |
| R2-5 | 自动模式下的挡位显示由 poll 覆盖 combo（现已实现），是否应改为只读/禁用 combo | `workstation_canvas.cpp:1374-1392` | 负责人裁决（“启用档位显示”语义） |

## 7. 结论

**部分完成。**

- R1：**未能复现**。自动测试 6/6 通过，GUI quick-play 4 轮（含降档重建、在 hold 中暂停/恢复、5 次暂停/恢复循环）均未冻结，复现率 0/10。已给出日志摘录、5 个根因候选排序与各自验证办法（附录 A）。无法证明已消除负责人报告的缺陷，也没有可验证的证据支持任何代码修改，故未改代码。
- R2：**完成对照**。SPEC §3.3 的 31 条规则逐条给出结论（附录 B）：27 条符合、4 条部分符合（R2-1/R2-2/R2-3/R2-4）。TODO 中 P-3p/P-3b 声称的“起始恒为 NVOFA、1600 高源关闭、无 RIFE→NVOFA 动作、异步重建”在当前 HEAD 已不成立，这几项实现与 SPEC 一致；剩余差异均需负责人裁决或并入后续 P-3p/P-3r。
- 构建与测试：`.\build.bat` 退出码 0；全量 198 测试 0 失败（SKIP 1 或 0，见第 4 节）；AuditTypes 34/35、AuditGlobals 118 不变。

---

## 附录 A：R1 取证详情

### A.1 最小路径与尝试

路径 1（自动测试，可重复）：`tests/test_playback_session.cpp:1518-1613` 的
`playback_pause_resume_does_not_trip_the_governor`：H264 25 fps 样例，自动挡（target 60、TrueHDR 开），
播放稳定后做 3 轮“暂停 700 ms → 恢复”，每轮要求再呈现 ≥10 帧且挡位不变。

路径 2（GUI quick-play）：`.vs\build\cmake\windows-msvc-ninja\CineRTX.exe <素材>`（`rtx_gui.cpp:1468-1483`
自动进入 Player 全屏并开始播放），向主窗口 `PostMessage(WM_COMMAND, IDC_BTN_PLAYER_PLAY=2109)` 模拟按
Play/Pause（`rtx_gui.cpp:1061`），stderr 重定向取证。

| 尝试 | 素材/条件 | 暂停/恢复次数 | 结果 |
|---|---|---|---|
| 自动测试 ×6 | 720p H264，自动挡 60，TrueHDR | 3/次 | 6/6 通过，未冻结 |
| GUI run1 | `hdr_sample.mp4` 1280×720 PQ 10 位、10 s，默认 60 | 3 | 未冻结；10 s 素材播完后播放头归零重播（日志 `ph=0`） |
| GUI run2 | 同上，目标改 120（强制降档） | 4 | 降档 3x q2→2x q2→1.5x q1→关闭；每次恢复后播放头继续 |
| GUI run3 | 同上，在 `hold on` 后 40 ms 内暂停、400 ms 后恢复 | 2 | 未死锁：`session: hold off state=2` → `playback -> playing` 后继续出帧 |
| GUI run4 | `sample_1280_720p_remaster_av1.mp4`（AV1 720p，长片） | 5 | 10/10 次切换均被处理，最终 state=1、播放头前进 |

**复现率：0/10（本机）。** 不能据此宣称缺陷不存在。

### A.2 日志摘录

自动测试（`.vs\phase16\P-3q_run1.log`）：

```
playback: rebuild bridge vsr=true truehdr=true q=4 1280x960 interp=2
playback: hold on / hold off
playback: auto gears measured 76.0 fps of goal 60: holding
[PLAYBACK] settled after 3900 ms: vsr=4 q=4 interp=2 x3 (holds=1, interpolated=190)
[PLAYBACK] cycle 0: vsr=4 q=4 interp=2 x3 holds=1 presented=448 shown=134
[PLAYBACK] cycle 1: ... presented=608 shown=182
[PLAYBACK] cycle 2: ... presented=769 shown=229
```

GUI run2（`.vs\phase16\P-3q_gui_run2.err`）：

```
playback: auto gears measured 63.5 fps of goal 96: stepping down
playback: rebuild bridge vsr=true truehdr=false q=2 2560x1440 interp=1
playback: hold on
session: hold on state=1
session: hold off state=1
playback: hold off
...
playback -> paused / playback -> playing（各 4 次）
hb: state=1 hold=false ... ph=...（恢复后播放头继续）
```

GUI run3（在 hold 中暂停/恢复）：

```
playback: hold on
session: hold on state=1
playback -> paused
session: hold off state=2
playback: hold off
playback -> playing
hb: state=1 hold=false front=false dq=4 sq=0 ... ph=6467110650000 ...
```

**观测缺口**：日志不打印 `player_target_fps`、requested/applied 挡位、generation、重建耗时。目标帧率只能由
`goal` 反推（goal 96 ⇒ target 120）。这与 `docs/phase16/12_维度10_可观测性与性能治理.md:62,147` 的结论一致。
`hb:`/`watchdog:` 字段含义见 `playback_session_video.cpp:344-364,488-500`。

旧证据（非 HEAD）：`.vs\build\playback-test.log` 记录同一测试曾失败：
`playback: frame enhancement failed: ... D3D12 device removed (HRESULT 0x887a0006)`，
随后 `REQUIRE failed: playUntil(before + 10u)`（`tests/test_playback_session.cpp:1602`）。该次失败与设备丢失相关，
不能直接归因于 P-3q，但说明“增强失败 → 画面不再更新”的路径真实存在。

### A.3 根因候选排序（均为静态分析，未实测）

| 排序 | 候选 | 证据链 | 验证办法 | 置信度 |
|---|---|---|---|---|
| 1 | **增强失败静默丢帧**：`remaster`/`playbackPack` 失败时释放槽位、仅首次 `logError`、返回成功；会话继续推进播放头，最后一帧停在屏上（音频继续）→ 看似“冻结且无法恢复” | `playback_pipeline.cpp:755-760`；旧日志 DeviceRemoved；10 号文档 S-1 | 失败注入用例（让 bridge 连续失败 N 次，断言会话停止/报错）；检查负责人 DebugView 中 `frame enhancement failed` | 中 |
| 2 | **seek 期间的 pause/play 被覆盖**：`dispatchControl` 在请求时捕获 `resume`，`reportSeekDone` 用它覆盖期间用户的暂停/播放；seek 若卡在重建 hold 中可达数秒，用户连续点击会“越点越回不到播放” | `playback_session.cpp:146-151`；`playback_session_video.cpp:471-477,517,545`；09 号文档 §2.3.1、7-3 | 新增“慢 seek + 交错 pause/play”单测；或在 GUI 暂停/恢复时记录 state 转换 | 中 |
| 3 | **WASAPI 恢复死锁窗口**：`resume()` 持 `control_` 且设备失效时 `reopen()` join 音频线程；音频线程可能正卡在 `write()` 等 `control_` → 视频线程在 hold(false) 中永久阻塞，`ctl_hold` 永远为 true | `wasapi_audio_output.cpp:324,364-368,269-280`；`playback_session.cpp:180-187` | 注入 `invalidated_=true` 后 pause/resume；或 stress 设备切换 | 低 |
| 4 | **hold/时钟状态交错**：hold 与 pause/play 共用 `ctl_hold`/`clock`，`clock` 又在 seek 路径无锁写入，理论上可留下错误锚点或错误 `ctl_hold` | `playback_session.cpp:125-139,166-194`；`playback_session_video.cpp:457-462`（无锁写 clock）；`playback_pipeline.cpp:413-430` | 实现 12 号文档 10-1 的转换事件日志（play/pause/hold/rebuild，含 generation），在负责人现场抓取 | 低 |
| 5 | **降档重建风暴**：8 GB 笔记本 GPU 上每次窗口不达标就同步重建（实测多次 `stepping down`），hold 占据大部分时间，用户看到长时间冻结 | `playback_pipeline.cpp:664-689,493-501`；GUI run2 实测 | 统计 hold 占空比与挡位/rung；确认阶梯耗尽后是否恢复 | 低 |

### A.4 无法在本机复现的说明

- 无人工鼠标/键盘会话：GUI 取证是 `PostMessage(WM_COMMAND)` 注入，不是真实点击；未覆盖拖动进度条、长暂停、窗口最小化等操作。
- 自动测试使用 `null_sink`、无音频；GUI 运行虽含音轨，但无法确认 WASAPI 设备在本环境实际打开（日志无音频错误也无音频成功行）。
- 素材有限（10 s 720p HDR、AV1 720p 长片），分辨率/码率为 8 GB 笔记本 GPU 可承受，降档仅在中段发生。
- 因此“0/10”只代表这些路径未复现，不能代表负责人报告的场景。

---

## 附录 B：R2 SPEC §3.3 逐条对照

对照对象：`docs/SPEC.md` §3.3（第 83–95 行）自动模式相关条目。结论列只取 `符合 / 不符 / 未实现 / 部分符合`。

| # | 规则 | SPEC 原文摘要 | 当前实现（路径:行号） | 结论 |
|---|---|---|---|---|
| 1 | 挡位维度（83） | 挡位由超分倍率/质量、TrueHDR、插帧方法/倍率自由组合，不是固定 1–7 档 | `PlayerEnhancement` 五个字段：`playback_enhance.h:25-34` | 符合 |
| 2 | 挡位解析单一来源（83） | 解析与输出尺寸只在 `playback_enhance.h` | `playerVsrRatio/playerOutputSize/playerVsrRung/playerStartVsrRung`：`playback_enhance.h:36-60`、`playback_enhance.cpp:50-125` | 符合 |
| 3 | 目标帧率默认 60，自动接管超分/插帧（83） | 默认目标 60；N/A 且全关时等同单画面 | `playback_enhance.h:32`；GUI 默认选 60：`workstation_canvas.cpp:1026`；`resolvePlayerGears`：`playback_enhance.cpp:127-148` | 符合 |
| 4 | 唯一自动指标（84） | 唯一自动指标是 `player_target_fps` | 自动逻辑只读 `target_fps`：`playback_pipeline.cpp:440-448` | 符合 |
| 5 | 动态降档、无硬件上限（84） | 按实测帧率降档直到满足或无可降；不预设硬件上限 | `nextPlayerAutoGear`：`playback_enhance.cpp:155-168`；无硬件表 | 符合 |
| 6 | 手动指定退出自动、目标显示 N/A（84） | 手动超分或插帧后退出自动 | `onPlayerGearChanged` 把目标 combo 置 N/A：`workstation_canvas.cpp:1251-1257` | 符合 |
| 7 | 超分门槛（85） | 源高 < 2160×90%（1944）必须启用，否则关闭 | `playerStartVsrRung`：`playback_enhance.cpp:118-120`；`kPlayerVsrEnableHeight=1944`：`playback_enhance.h:56` | 符合 |
| 8 | 超分挡位表 6 档（85） | 0:4x q4 … 5:关闭 | `kLadder`：`playback_enhance.cpp:106-116` | 符合 |
| 9 | 起始档（85） | 首个输出高 ≤2160 的档；无档取 4 | `playback_enhance.cpp:121-124` | 符合 |
| 10 | 起始档示例（85） | 1080→3、720→2、540→0、1440→4、1600→4、≥2000→5 | 逐例断言：`tests/test_playback_session.cpp:329-340` | 符合 |
| 11 | 插帧 goal（86） | goal = min(目标帧率, 源帧率×倍率) | `playerGoalFps`：`playback_enhance.cpp:150-153` | 符合 |
| 12 | 98% 关闭插帧（86） | 源帧率 ≥ 目标 98% 时不插帧 | `playback_enhance.cpp:136-137` | 符合 |
| 13 | 起始插帧方法（86/92） | RIFE 优先，不可用 NVOFA；只在可用方法中选 | 起始 `switched=false` → RIFE：`playback_enhance.h:64-66`、`playback_enhance.cpp:145`；RIFE 失败回退 NVOFA：`playback_pipeline.cpp:531-537`；10 位源起始 NVOFA：`:443-445` | 符合（10 位见 #26） |
| 14 | 起始倍率（86） | 最小 {2,3,4} 使源×倍率 ≥ 目标，否则 4 | `playback_enhance.cpp:138-144` | 符合 |
| 15 | 生效方法与倍率显示（86/92） | 显示于挡位下拉框 | auto 时 poll 用 applied 覆盖 combo：`workstation_canvas.cpp:1374-1392`；映射：`workstation_canvas.h:459-463` | 符合 |
| 16 | 2 s 窗口、含插帧帧（87） | 2 s 窗口统计实测呈现帧率 | `observeOutput`：`playback_pipeline.cpp:664-676`；阈值 `2*90000`：`:676` | 符合 |
| 17 | 95% 阈值（87） | 低于 goal 95% 才动作 | `playback_enhance.cpp:159` | 符合 |
| 18 | 动作顺序 (a)(b)(c)（87） | (a) 一次性恢复起始档+RIFE→NVOFA；(b) 超分降一档；(c) 插帧倍率降一档且 goal 必须下降 | `playback_enhance.cpp:160-167` | 符合 |
| 19 | 无动作停止（87） | 无可用动作时停止 | `playback_enhance.cpp:167`；`playback_pipeline.cpp:685` | 符合 |
| 20 | 每次动作后重开窗口（87） | 动作后重开窗口 | 请求处理时清零：`playback_pipeline.cpp:455-456`；测量后清零：`:680-681` | 符合 |
| 21 | 相邻间隔 > 1 s 重开窗口（87） | 暂停、seek 时重开窗口 | `playback_pipeline.cpp:670-674`：按媒体时间把间隔钳到 [0, 3×帧间隔]，不是重开 | **部分符合**（R2-1） |
| 22 | 目标帧率变化重算起始档与倍率（87） | 按新目标重算 | `playback_pipeline.cpp:440-445`（重置 `auto_gear_`）、`:455-456` | 符合 |
| 23 | 峰值亮度（88） | 由 DXGI 输出检测；失败用 1000 并记日志 | 检测：`playback_pipeline.cpp:41-85,173`；用于自动：`:447`；失败日志 `:43`；回退：`playback_enhance.cpp:170-172`。GUI 实测无告警，测试进程（无 monitor）打印回退告警 | 符合 |
| 24 | 打开默认状态（89） | 全屏、输出 3840×2160@60、TrueHDR 开；超分按源高 | `rtx_gui.cpp:1468-1483`（全屏+Player+播放）；combo 默认：`workstation_canvas.cpp:1021-1026`；日志实测 viewport 3840×2160 | 符合 |
| 25 | 峰值亮度不受自动模式外影响（88） | 仅自动模式由显示器决定 | `playback_pipeline.cpp:447`（仅 `target_fps>0` 覆盖） | 符合 |
| 26 | 10 位源插帧、无位深门控（92） | P010 同样插帧，不保留按位深判定的临时门控 | NVOFA P010：`playback_pipeline.cpp:612-619,816-821`；但 RIFE 仍限 8 位：`:806`；10 位手动 RIFE 直接失败：`:449-453` | **部分符合**（R2-4：RIFE 引擎能力边界） |
| 27 | 手动 RIFE 缺模型必须报失败（92） | 不得静默改用 NVOFA | `adoptBuild` 手动路径置 fatal：`playback_pipeline.cpp:531-541` | 符合 |
| 28 | 同步状态机（95） | 挡位变化全部在视频线程：暂停→同步重建→恢复；界面只投递 | `request`：`playback_pipeline.cpp:380-384`；`underHold`：`:413-430`；同步 `buildBridge+adoptBuild+warm`：`:493-501`；会话 hold：`playback_session.cpp:180-187` | 符合（TODO P-3r 的“异步”记载已过时；06 号文档:232 同结论） |
| 29 | 构建失败语义（95） | 超分/NVOFA 失败保留旧挡位并报告；RIFE/TrueHDR 为严重错误 | `adoptBuild`：`playback_pipeline.cpp:506-542`；TrueHDR 交接先释放旧桥：`:493-496` | **部分符合**（R2-3：TrueHDR 开启时超分失败无法保留旧挡位） |
| 30 | 插帧方式或倍率变化清空合成帧（95） | 方式或倍率变化都要清 | 会话按 generation 清：`playback_session_video.cpp:253-261`；GUI 只在倍率变化时调用：`workstation_canvas.cpp:1385-1391` | **部分符合**（R2-2） |
| 31 | TrueHDR 保持生效（95） | 切超分/插帧时 TrueHDR 不丢（ISSUE-029） | 先释放后重建：`playback_pipeline.cpp:493-496`；`releaseActiveBridge`：`:546-558` | 符合 |

补充（非自动模式，但属 §3.3 同段，供核对）：暂停单步 `playback_session_video.cpp:266-299` 与 SPEC 93 行一致；时域记忆复位 `playback_pipeline.cpp:527-529,701-708,792-797`、`playback_session_video.cpp:286-288` 与 94 行一致。

### B.1 与 TODO 记载的差异

`docs/TODO.md:30,32` 的 P-3b/P-3p 描述（“起始插帧当前恒为 NVOFA”“1600 高源起始档当前关闭”“降档动作缺 RIFE→NVOFA”“变更当前异步重建”）在当前 HEAD 均**不成立**：
起始为 RIFE（10 位源除外）、`playerStartVsrRung(1600)==4`、动作 (a) 已实现、重建已同步。建议监督者更新台账。
