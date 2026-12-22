# Phase 16 A4 施工报告（R6：作业队列满；R7：日志与 trace 死代码；R8：P-9 缺陷核实 / P-10 死代码与重复实现）

- 基线：`a14991b`（tag `phase16-baseline`），工作树除未跟踪的 A1/A2/A3 报告外干净
- 环境：Windows / MSVC（Ninja）；本步为静态调查，未依赖 GPU 实测
- 性质：静态调查 + 最小死代码清理（5 文件，32 行删除，0 行新增）
- 日志目录：`.vs\phase16\`

## 1. 目标

按 R6（TODO P-12）、R7（TODO P-14）、R8（TODO P-9 / P-10）取证；对仍存在且可独立修复的缺陷做最小修复并验证。

| 子项 | 要求 | 本步结果 |
|---|---|---|
| R6 入队入口与容量 | 所有入队入口、容量上限来源、完整“队列满”调用链、CLI 复现结论 | `EncoderJobQueue::jobs_` 无界（`include/rtx/job_queue.h:180`），无“队列满”错误路径；唯一实际满等待是播放音频队列（64 槽，`playback_session.h:280`），调用链见附录 A.3。CLI 不可复现（无错误文本，0 命中） |
| R7 日志/trace 引用检索 | 每个公开入口给“调用方数量 + 路径”，无调用方标死代码候选 | 全部入口有调用方；trace 设施 0 命中；日志无文件 sink（不落盘）。无死代码可删，见附录 B |
| R8 / P-9 | 逐条核对 TODO P-9 缺陷 | 12 项已修复/已完成；C07-07 部分修复（`nle.fps` 无写入源）；C09-73 的 AuditTypes `.ptx` 一项判为不成立。见附录 C |
| R8 / P-10 | 死代码候选引用检索，证明后删除 | 本步删除 4 组内部死符号/只写状态（附录 D.1）；公共头 API 与剩余重复实现按规则记录（附录 D.3–D.5） |

## 2. 改动文件列表

| 路径（改动前位置） | 改动 | 理由 |
|---|---|---|
| `src/shim/ngx_bridge/d3d12_interop.h`（:49、:63、:67） | 删除 `fence_shared_handle()`、`adapterRemovalDeclared()`、`packStreamHighPriority()` 三个 getter | 全仓引用检索仅命中声明本身，0 调用方（附录 D.1） |
| `src/shim/loader/nv_func_tables.h`（:272） | 删除 `resultName(CUresult)` 声明 | 0 调用方（附录 D.1） |
| `src/shim/loader/nv_func_tables.cpp`（:122-145） | 删除 `resultName` 定义（24 行静态 switch） | 同上 |
| `src/shim/ngx_bridge/ngx_d3d12_bridge.h`（:109） | 删除只写成员 `diagnostics_` | 原 getter 已不存在，0 读者（附录 D.1） |
| `src/shim/ngx_bridge/ngx_d3d12_bridge.cpp`（:302-303） | 删除仅用于写 `diagnostics_` 的 `text` 构造与赋值 | 同上 |

`git diff --stat`：5 files changed, 32 deletions(-), 0 insertions。

## 3. 构建结果

| 命令 | 退出码 | 结果 | 日志 |
|---|---|---|---|
| `.\build.bat`（仓库根，pwsh 直接调用） | 0 | configure + Ninja 构建 + 全部静态审计 + 内置测试通过 | `.vs\phase16\A4_build.log` |

构建期审计（摘自日志）：

```
-- [AuditPrivacy] PASS: 0 violations across 248 file(s) ([REDACTED_*] compliant).
-- [ContractGuard] PASS: Protected baseline symbols (lastBlockSad, isPreviewEnabled) intact.
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 118 mutable global(s), all on documented boundary allowlist
-- [AuditImports] PASS (SINGLE-EXE): 1/1 physical DLL(s) = [kernel32.dll]; 1 STL API Set(s) = [api-ms-win-core-synch-l1-2-0.dll]
```

（`AuditPrivacy` 文件数由 A3 的 247 变为 248，原因是新增了未跟踪的 A3 报告。）

## 4. 测试结果

| 运行 | 总数 | 失败 | SKIP | 日志 |
|---|---|---|---|---|
| `build.bat` 内置 `rtx_tests.exe`（default 树） | 198 | 0 | 1 | `.vs\phase16\A4_build.log` |
| `.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe`（全量，无过滤） | 198 | 0 | 0（汇总行未计；日志内有 2 条 `[RIFE-GATE-SKIP]` 标记，与 A3 观察一致） | `.vs\phase16\A4_tests_windows-msvc-ninja.log` |

- 基线对照 198/0/1：一致。
- 唯一 SKIP（default 树）：`[ SKIPPED ] rife_trt_throughput_dual_engine_gate (2 skip(s))`（headless 主机无 4K RIFE 门控）。SKIP 不计失败。
- 本步改动均为删除无引用符号，编译通过即证明无残留引用；测试结果与基线一致。

## 5. AuditTypes / AuditGlobals 结果

独立实跑（`cmake -P`，改动后）：

```
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 118 mutable global(s), all on documented boundary allowlist
```

两者退出码均为 0；具名类型 34/35、全局 118 与基线相同。日志：`.vs\phase16\A4_audit_types.log`、`.vs\phase16\A4_audit_globals.log`。

## 6. 未解决问题（含需负责人裁定项）

| 编号 | 问题 | 证据 | 需要谁做什么 |
|---|---|---|---|
| P-12-1 | **“队列满”原始症状缺失**：现行源码无队列满拒绝路径，也无该错误文本；ISSUE-036 的结论是“无修复对象” | 附录 A；`docs/ISSUES.md`（ISSUE-036，phase14 登记） | 负责人提供原始错误文本与操作序列；否则 P-12 只能维持“无可复现对象” |
| P-10-1 | **公共头死 API 待裁定（D-h）**：`videoCodecFromName`（`include/rtx/types.h:77`）、`getRemasterStats`/`latestPreviewGeneration`/`hasInterpSlotApi`（`include/rtx/ngx_remaster.h:60,104,128`）、`warnings()`（`include/rtx/io.h:82`）、`setPreviewEnabled`、`enqueue()`/`start()`/`cancelCurrent()` 别名（`include/rtx/job_queue.h:135,154,155,163`）、`setJobOutputMode`/`addJobInputs`/`removeJobInput`/`moveJobInput`（`include/rtx/job_queue.h:128-132`）均 0 生产调用 | 附录 D.3 | 负责人按安装 API 契约裁定保留或弃用 |
| P-10-2 | **重复实现残留**：`localizedMessage` 2 份（`src/cli/main.cpp:100-107`、`src/cli/shim_probe.cpp:50-56`）；`launchChecked` 2 份（`p010_pack_runtime.cpp:128`、`rife_pack_runtime.cpp:128`）；`shimCodec` 2 份（`hw_transcode.cpp:16`、`playback_session.cpp:17`）；C++/JS 输出路径推导各 1 份 | 附录 D.5 | 负责人决定是否继续统一（P-10 低优先级） |
| P-10-3 | **隐藏 OSD 链仍在**：`IDC_LBL_VSR_OSD` 永久隐藏（`src/gui/rtx_gui.cpp:151`）但仍创建（`workstation_canvas.cpp:1166`）并更新/写日志（`rtx_gui.cpp:409-411`）；`activeVsrTarget` 已删除 | 附录 D.4 | 删除该控件链或接入真实 VSR 状态，需 UI 验收 |
| P-10-4 | **双播放状态**：`WorkstationApp::playing`（atomic，`workstation_canvas.h:382`）与 `isPlaying`（bool，`:388`）仍并存 | 附录 D.4 | 需 GUI 行为验证，未修 |
| P-10-5 | **重复初始化/重复 I/O**：`setWorkspace` 双写 workspace（`rtx_gui.cpp:329-330`）；`applyProbedMedia` 对同一文件两次 open（`rtx_gui.cpp:416-422`） | 附录 D.4 | 需 GUI 验收，未修 |
| P-10-6 | **只写状态残留**：`D3D12Interop::diagnostics_`、`adapter_removal_declared_`、`pack_stream_high_priority_`（`d3d12_interop.h:132,134,142`）已无读者；删除会级联到 `g_d3d12_removal_declared` 全局 | 附录 D.4 | 负责人决定是否做级联清理 |
| P-10-7 | **仅测试 API**：`computeAspectFitDrawRect`、`createMappedUploadResource`、`validateDagEdge` 只有测试调用 | `tests/test_gui_workstation.cpp:534-546,797-806`；`tests/test_raii_retirement.cpp:510-533` | 移入测试或接入生产，需负责人决定 |
| P-14-1 | **Debug/Silent 无生产者**：`LogLevel::Debug` 只被阈值读取（`src/core/logger.cpp:106`），`Silent` 只被守卫（`:103`）；`--verbose` 无额外日志 | 附录 B | 保留（枚举契约）或补生产者，属日志语义设计 |
| C07-07-1 | **`nle.fps` 无写入源**：前端以 `state.nle.fps` 计算时间码（`webui/app.js:1731-1740`），但 `webui/state.json` 与服务端均不写该字段，NTSC 序列仍会回退 60 | 附录 C | 负责人决定 NLE 序列 fps 的事实来源 |
| 台账 | TODO 的 P-9/P-10/P-12/P-14 仍标“待开始/调查”，与现行代码状态不符；本报告附录 C/D 可作为更新依据 | `docs/TODO.md:46-51` | 监督者更新台账 |

## 7. 结论

**完成。**

- **R6**：作业队列无容量上限，全仓不存在“队列满”错误路径；有界资源只产生等待或跳过（remaster 在途 3、播放解码 4、播放音频 64、SSE 512 丢最旧、NVENC 会话数 = worker 数）。唯一“满则等待”的调用链是播放音频队列，其暂停死锁已修（ISSUE-022）。CLI 无法复现“队列满”，需原始症状。
- **R7**：日志与 trace 的每个公开入口都有调用方；trace 设施在现行树中不存在；日志不落盘（DebugView + 可选 stderr + 回调）。无可删除的死代码。
- **R8 / P-9**：逐条核实完毕，绝大多数已在 Phase 14 修复；C07-07 为部分修复；C09-73 的 `.ptx` 子项不构成缺陷。
- **R8 / P-10**：本步删除 4 组已证明无引用的内部死符号/只写状态；公共头 API 与剩余重复实现按 D-h/低优先级规则记录，未擅自删除。
- 构建 `.\build.bat` 退出码 0；全量 198 测试 0 失败，SKIP 1（default 树）；AuditTypes 34/35、AuditGlobals 118 不变。

---

## 附录 A：R6 证据（P-12 作业队列满）

### A.1 入队入口

| 入口 | 路径:行号 | 说明 |
|---|---|---|
| 唯一入队 API | `include/rtx/job_queue.h:112-115`（声明）；`src/core/job_queue.cpp:62-90`（定义） | 只校验 `inputs.empty()`（`:66-68`），随后 `jobs_.push_back`（`:85`） |
| 便捷别名 `enqueue()` | `include/rtx/job_queue.h:163-173` | 0 调用方 |
| WebUI `/api/job` enqueue | `src/web/webui_server.cpp:1125` | action=`enqueue` |
| WebUI `start`（无 Pending 时自动入队） | `src/web/webui_server.cpp:1240-1261`（入队 `:1258`，`startWorker` `:1261`） | action=`start` |
| WebUI 启动恢复 | `src/web/webui_server.cpp:1947` | 从持久化状态恢复 Pending 作业 |
| GUI 开始转码 | `src/gui/rtx_gui.cpp:528` | `onStartTranscode` |
| GUI 批量开始 | `src/gui/rtx_gui.cpp:756` | 多输入 |
| GUI 拖放/探测入队 | `src/gui/rtx_gui.cpp:958-965` | 逐文件入队 |

### A.2 容量与上限来源

| 资源 | 上限 | 来源 | 满时行为 |
|---|---|---|---|
| `EncoderJobQueue::jobs_` | **无上限** | `include/rtx/job_queue.h:180`（`std::deque<EncoderJob>`） | 永远接受；无拒绝路径 |
| 并发执行作业数 | `max_concurrent_jobs_`，默认 1 | `include/rtx/job_queue.h:190`；worker 线程 `src/core/job_queue.cpp:186-200` | 多出的作业保持 Pending，不报错 |
| 并发上限的生产设置 | 无 | `setMaxConcurrentJobs` 只被测试调用（`tests/test_gui_workstation.cpp:678,725`） | 生产恒为 1 个 worker |
| remaster 在途槽 | 3 | `src/core/hw_transcode_stages.cpp:492-494`（`remasters_issued_ - encodes_completed_ < 3`） | 生产者阻塞等待 `slot_free_`（消费端 `:443` notify） |
| 播放解码队列 | 4 | `include/rtx/playback_session.h:334`；`src/core/playback_session.cpp:75`；`pushDecodeSlot` 满即拒绝 `playback_session.h:119-121`；`playback_session_video.cpp:70,83-91` | 拒绝入队，稍后重试；不报错 |
| 播放音频队列 | 64 | `include/rtx/playback_session.h:280`；等待 `playback_session_video.cpp:117-139`；消费 `playback_session_audio.cpp:157-164` | 生产者等待 `audio_queue_space`（10 ms 轮询） |
| WebUI SSE 事件队列 | 512 | `src/web/webui_server.cpp:75`（`kMaxEvents`）；`:342`（`pop_front`） | 丢弃最旧事件，不报错 |
| 预览环 | 3 槽 | `src/shim/ngx_bridge/bridge_exports.cpp:615-629`（分配）；借出失败丢帧继续 `src/core/playback_pipeline.cpp:692`（注释）、`:223-224`（借出/保活） | 跳过呈现，不阻塞 |
| NVENC 会话 | = worker 数 | `include/rtx/job_queue.h:148-152`（注释）；`:190` | 作业失败（编码器错误），不是“队列满” |

### A.3 完整“队列满”调用链

1. **作业队列：不存在满分支。**
   `enqueueJob`（`job_queue.cpp:62`）→ `jobs_.push_back`（`:85`）→ `cv_.notify_all`（`:87`）→ `workerLoop` 取首个 Pending（`:255-273`）→ `runner_(opts)`（`:419`）。容量判断只有入队前的空输入校验（`:66-68`），没有“队列满”判断。
2. **播放音频队列（唯一实际“满则等待”的链）：**
   `playback_session_video.cpp:115-117`（音频包且音频就绪）→ `:120` 锁 `audio_queue_mutex` → `:121` `while (audio_queue.size() >= kAudioQueueCapacity)` → `:124-129` 在 `ctl_mutex` 下重读播放状态，暂停则退出 → `:130-132` `audio_queue_space.wait_for(10 ms, 队列有空位)` → 消费端 `playback_session_audio.cpp:157-164` 弹出并 `audio_queue_space.notify_one()` → `playback_session_video.cpp:134-138` 入队并 `audio_queue_ready.notify_one()`。
   该链的暂停死锁（ISSUE-022）已修复：等待循环同时监听控制状态，暂停时不再等待。
3. **remaster 在途槽：** `remasterFrame`（`hw_transcode_stages.cpp:486`）→ 等待 `:492-494` → `queueEncodeItem` 入 `encode_queue_`（`:458-464`）→ `encodeWorkerBody` 弹出（`:350-351`）→ 完成后 `slot_free_.notify_all`（`:443`）。这是背压，不是错误。
4. **VRAM 不足重试：** `workerLoop`（`job_queue.cpp:419-436`）遇到 `OutOfMemory` 时等待其他 Running 作业结束（100 ms 轮询，`:432-434`），无其他作业则终止重试并报告真实错误。

### A.4 CLI 复现结论

- 全仓检索 `queue full|Queue full|queueFull|queue_full|队列已满|队列满`：**0 命中**（src/include/webui/docs 均无）。
- 作业队列无界，无法通过 CLI/GUI 制造“队列满”。
- 音频背压可用 `--play` 在有真实音频设备时触发等待，但不会产生错误文本，且暂停路径已修复；无法作为“队列满”复现。
- **结论：CLI 不可复现。** 若原始症状来自 NVENC 会话耗尽，表现为作业 Failed（编码器错误文本），不是“队列满”。需负责人提供原始错误文本与操作序列。（静态结论；未实测：无错误路径可观察。）

## 附录 B：R7 证据（P-14 日志与 trace）

### B.1 公开入口引用检索

入口集合 = `include/rtx/logger.h` 的公开符号。

| 符号 | 调用方数量 | 路径 | 裁定 |
|---|---|---|---|
| `makeLogger` | 18（生产 2，测试 16） | `src/cli/main.cpp:735`；`src/gui/workstation_canvas.h:376`；`tests/test_raii_retirement.cpp:560,628,880`；`tests/test_playback_session.cpp:386,423,1059,1180,1209,1259,1455,1528`；`tests/test_gui_workstation.cpp:253,407,462,676,746` | 保留 |
| `setLogLevel` | 3 | `src/cli/main.cpp:760,762,764` | 保留 |
| `setConsoleLogEnabled` | 2 | `src/cli/main.cpp:551,769` | 保留 |
| `isConsoleLogEnabled` | 1 | `src/cli/main.cpp:542` | 保留 |
| `setLogCallback` | 2 | `src/cli/main.cpp:554,675` | 保留 |
| `logWrite` | 3 | `include/rtx/logger.h:110,114,118`（三个 inline 包装；无其他直接调用） | 保留（内部核心入口） |
| `logInfo` / `logWarn` / `logError` | 68 行（`src/` 内） | 见 `src/` 各文件（本步实测计数 68，与 12 号维度文档一致） | 保留 |
| `logLevelName` | 3 | `src/cli/main.cpp:558`；`src/core/logger.cpp:116,132` | 保留 |
| `kLogLevelWireNames` | 1 | `include/rtx/logger.h:64`（`logLevelName`） | 保留 |
| `LogSinkCallback` | 3 | `include/rtx/logger.h:69,84`；`src/cli/main.cpp:554` | 保留 |
| `LogLevel::Debug` | 0 生产者 | 只被阈值读取 `src/core/logger.cpp:106`；CLI 只设置阈值 `main.cpp:762` | 无调用方能力，但属枚举契约；保留并记录（P-14-1） |
| `LogLevel::Silent` | 0 生产者 | 只在 `src/core/logger.cpp:103` 被守卫；`logger.h:51` 有 wire name | 同上 |

**死代码候选：无。** 每个公开函数至少有一个调用方。

### B.2 trace 与落盘

| 检索 | 结果 |
|---|---|
| `RTX_TRACE`、`nv_trace`、`traceEnabled`、`traceEvent`、`logDebug`、`currentLogLevel` | 0 命中；`nv_trace.h` 不存在 |
| 日志文件 sink（`ofstream` / `fopen` / `freopen` / `spdlog`） | `src/core/logger.cpp` 无；只有 `OutputDebugStringW`（`:68,75`）、`fwrite(stderr)`（`:133-134`）与回调（`:125-127`） |
| DebugView 通道 | 始终写入（Windows，`:111-118`） |

结论：项目确实以 DebugView 为主通道，日志不落盘；trace 设施已不存在。DebugView 的外部保存不在本项目范围（`docs/SPEC.md:168` 的决策与代码一致）。

## 附录 C：R8 / P-9 逐条裁定（行号以现行源码为准）

编号映射：`C07-nn` = `docs/phase14/07_...审计报告.md` 表格第 nn 行；`C09-nn` = `docs/phase14/09_...审计报告.md` 表格第 nn 行（`C09-34` 对应 `clock_state` 行已验证该映射）。

| 编号 | 原问题 | 裁定 | 现行源码证据 |
|---|---|---|---|
| C07-01 / C09-44 | 双引号未转义，产出非法 JSON | **已修复** | `src/core/hw_transcode.cpp:96-148`：`toJson` 经 `rtx::json::dumpJson`；转义实现现只剩 `rtx::json::dumpJson`（`include/rtx/json.h:43`）与委托包装 `cli::escapeJson`（`src/cli/shim_probe.cpp:42-48`） |
| C07-02 | 非 ASCII 逐字节转 `\u00xx` | **已修复** | 同上；用例断言 UTF-8 原样保留且可解析（`tests/test_types.cpp:230-241`） |
| C07-04 | `HwTranscodeReport::toJson()` 无测试 | **已修复** | `tests/test_types.cpp:230-241`（`hw_transcode_report_json_escaping`：引号、反斜杠、UTF-8、JSON 可解析性） |
| C07-07 | WebUI 时间码 1001× 偏差 | **部分修复** | `webui/app.js:1731-1740` 以 `state.nle.fps` 计算并保留 NTSC 分数分母；但 `nle.fps` 无写入源（`webui/state.json` 的 `nle` 无该字段；`src/web/webui_server.cpp` 无写入），实际回退 60（`app.js:1733`）。原引用 `app.js:1579,1593` 已失效 |
| C07-10 | C++ session-stdio `done` 与队列 `completed` 不一致 | **已修复** | `src/cli/main.cpp:662` 输出 `"status":"completed"`；队列状态名 `include/rtx/job_queue.h:48-57`；WebUI 前端兼容两者（`webui/app.js:526,572,597,954`） |
| C09-34 | `clock_state` 只写 | **已修复（删除）** | `clock_state` 0 命中；`FractionalPresentationInfo`、`computeFractionalFramePhase` 0 命中 |
| C09-35 | RenderGraph 音频被编译后丢弃 | **已修复（删除音频图）** | `audio_segments`、`AudioGraphSegment`、`compileAudioRenderGraph` 0 命中 |
| C09-36 | VRAM 档位只打日志 | **已修复（删除伪调度）** | `VramScheduler`、`vram_scheduler`、`vramSetDxgiBudgetBytes` 0 命中；`include/rtx/vram_scheduler.h` 不存在 |
| C09-37 | `verbose`、`null_sink`、`cpu_preset` 空操作 | **已修复** | `HwTranscodeOptions` 无 `verbose`/`cpu_preset` 字段（0 命中；CLI 的 `--verbose` 是日志级别开关 `main.cpp:81,356-357,761`）；`null_sink` 生效：`src/core/playback_session.cpp:93`（true 时不打开 WASAPI） |
| C09-42 | 死 trace 设施 | **已完成** | 见附录 B.2（0 命中，`nv_trace.h` 不存在） |
| C09-65 | FPS 空分支与破坏性 `jsonText()` | **已修复** | `src/cli/playback_cli.cpp:71-75` 的 `jsonText` 委托 `rtx::json::dumpJson`（非破坏性）；`src/cli/main.cpp:376-380` 有 `else` 分支 |
| C09-72 | Linux CI 无法链接 | **已修复（随 P-11）** | `.github/workflows/ci.yml` 全部 `runs-on: windows-2022`（`:27,54,110,176`）；`CMakePresets.json` 无 linux 预设 |
| C09-73 | AuditSloc/AuditTypes 跳过 `.cu/.ptx/.hlsl` | **已修复（AuditTypes 的 `.ptx` 除外）** | `cmake/AuditSloc.cmake:19-31` 含 `.cu/.cuh/.hlsl/.ptx`；`cmake/AuditTypes.cmake:34-43` 含 `.cu/.cuh/.hlsl`，不含 `.ptx`。PTX 为机器码文本、无 C++ 具名类型，该子项判为**不成立** |
| C09-62（归 P-5） | `use_fg_first = true` 硬编码 | 代码已接线（P-5 范围） | `use_fg_first` 0 命中；`vsr_before_fg` 在 `src/core/hw_transcode_stages.cpp:205-230` 生效，`src/gui/ui_node.cpp:311-316` 显示顺序 |
| C09-63（归 P-1） | `derivePreviewDimensions` 废弃设计 | 已删除（P-1 范围） | `derivePreviewDimensions` 0 命中 |

## 附录 D：R8 / P-10 死代码与重复实现检索

### D.1 本步删除项（删除前引用计数 → 删除后 0）

| 符号 | 删除前命中 | 证据 | 删除后 |
|---|---|---|---|
| `D3D12Interop::fence_shared_handle()` | 1（仅声明） | `src/shim/ngx_bridge/d3d12_interop.h:49`；成员 `fence_shared_handle_` 另有 4 处内部使用（`d3d12_interop.cpp:353,364,815,1120`），故只删 getter | 0 |
| `D3D12Interop::adapterRemovalDeclared()` | 1（仅声明） | `d3d12_interop.h:63`；成员内部 2 处（`d3d12_interop.cpp:333,753`） | 0 |
| `D3D12Interop::packStreamHighPriority()` | 1（仅声明） | `d3d12_interop.h:67`；成员内部 2 处（`d3d12_interop.cpp:335,562`） | 0 |
| `NgxD3D12Bridge::diagnostics_` | 2（声明 + 唯一写入） | `ngx_d3d12_bridge.h:109`；`ngx_d3d12_bridge.cpp:303`；无读者 | 0 |
| `resultName(CUresult)` | 2（声明 + 定义） | `src/shim/loader/nv_func_tables.h:272`；`nv_func_tables.cpp:122-145`；无调用方（`\bresultName\(` 检索 0） | 0（`rtxResultName` 的 4 处不受影响：`rtx_shim_abi.h:59` 定义，`nv_backend_shim.cpp:228`、`hw_transcode.cpp:49`、`shim_probe.cpp:58` 使用） |

### D.2 已在 Phase 14/15 删除或接线（本步复核 0 命中/有生产调用）

| 候选 | 现行结果 |
|---|---|
| C09-01 `pq_to_srgb_cs.hlsl` 死文件 | 不存在 |
| C09-02 `evaluatePipelinePlan/PipelinePlan` 未引用 | 已接线：`src/core/hw_transcode_stages.cpp:212`、`src/gui/workstation_canvas.cpp:599`、`tests/test_gui_workstation.cpp:832` |
| C09-03 `fastErr`/`timestampGuardPrimed`/`currentLogLevel`/`logDebug` | 0 命中 |
| C09-04 `extractParameterSets` | 0 命中 |
| C09-05 `memoryAvio*` 死重载 | 0 命中 |
| C09-06 `syncControlStatesHwnd` | 0 命中 |
| C09-07 `presentSlotToViewport` | 0 命中 |
| C09-08 `getWindowApp`/`goldenPresetList`/`hdrOutput` | 0 命中 |
| C09-09 `kWorkspaceModeCount`/`kClrHdrGold`/`ChromeText::*Title` | 0 命中 |
| C09-11 `hFontBold`/`font_bold` | 0 命中 |
| C09-12 `paintOwnerDrawButton(..., hovered)` | 现行签名无 hovered（`workstation_canvas.h:564`、`workstation_canvas.cpp:430`） |
| C09-17 `Fps23976Duration`/`Fps60000Duration` | 0 命中 |
| C09-18 `computeFractionalFramePhase` | 0 命中 |
| C09-19 `encoderJobToJson`/`formatEncoderJobSummary` | 0 命中 |
| C09-23 `NvidiaTranscodeSession` 四个 getter | 0 命中 |
| C09-24 `PendingEncodeItem` 第五项 `pinned_slot` | 现为 4 元组（`hw_transcode_internal.h:178`） |
| C09-25 `RifeEngine` 六个 getter | 0 命中 |
| C09-29 `nv_cuda::{ctxPushCurrent,ctxPopCurrent,getErrorName}` | 0 命中 |
| C09-30 `launchFusedRemaster`/`launchInterpolateNv12` | 0 命中 |
| C09-31 `trt_loader::{isRuntimeLoaded,isParserLoaded}` | 0 命中 |
| C09-32 `sys_dynload` D2D/DWrite/messageBoxA | D2D/DWrite 已接入（`src/gui/ui_node.cpp:31,71`），`setProcessDpiAwarenessContext` 已接入（`rtx_gui.cpp:1422`），`messageBoxA` 0 命中 |
| C09-33 `ShotGroupSegmenter` 仅 reset | 已接线：`hw_transcode_stages.cpp:686,832` 调用 `evaluateShot` |
| C09-40 `RtxBackend::{config,probed}` 等 | 字段已删除（`nv_backend_shim.cpp:27-39` 无）；`flushed` 有读（`nv_encoder.cpp:969,1041`） |
| C09-41 NVENC B-frame 死分支 | `frameIntervalP = 1`（`nv_encoder.cpp:266`）、`zeroReorderDelay`（`:332`） |
| C09-43 `cuda_drv` 未用指针 | 收敛为 5 项（`hw_transcode_internal.h:85-97`），均有 getter 使用 |
| C09-58 `CUresult` 静态名称表 | 本步删除 `resultName`（D.1）；bridge 使用驱动动态查询 |
| C09-60/69 CMake RIFE 旧桶名 | `include/shim/rife_bucket.h` 为现行来源（Phase 15 已迁移；本步未逐项复核 CMake 列表） |

### D.3 仍存在：公共头 API 无生产调用（按 D-h 规则保留，待负责人裁定）

| 符号 | 位置 | 调用方 |
|---|---|---|
| `videoCodecFromName` | `include/rtx/types.h:77` | 0 |
| `getRemasterStats` | `include/rtx/ngx_remaster.h:60`（定义 `src/core/ngx_remaster.cpp:301`） | 0 |
| `latestPreviewGeneration` | `include/rtx/ngx_remaster.h:104`（定义 `src/core/ngx_remaster.cpp:94`） | 0 |
| `hasInterpSlotApi` | `include/rtx/ngx_remaster.h:128` | 0 |
| `Demuxer::warnings()` | `include/rtx/io.h:82` | 0（字段仍有写入，`src/io/ffmpeg_demuxer.cpp:349-389`） |
| `Demuxer::audioStreamIndex()` | `include/rtx/io.h:83` | 1（仅测试 `tests/test_io.cpp:45`） |
| `EncoderJobQueue::setPreviewEnabled` | `include/rtx/job_queue.h:135` | 0（`isPreviewEnabled` 被 `src/core/job_queue.cpp:270,339` 与 ContractGuard 使用） |
| `EncoderJobQueue::enqueue` | `include/rtx/job_queue.h:163-173` | 0 |
| `EncoderJobQueue::start` / `cancelCurrent` | `include/rtx/job_queue.h:154-155` | 0 |
| `EncoderJobQueue::setJobOutputMode` / `addJobInputs` / `removeJobInput` / `moveJobInput` | `include/rtx/job_queue.h:128-132`（定义 `job_queue.cpp:501-587`） | 0（`retryJob` 已由 `src/web/webui_server.cpp:1190,1199` 使用） |
| `JobQueueEventKind::QueueIdle` | `include/rtx/job_queue.h:84` | 0 生产者（全仓仅枚举定义） |

### D.4 仍存在：内部冗余/只写状态（本步只记录）

| 项 | 现行证据 | 说明 |
|---|---|---|
| 隐藏 OSD 链 | 永久隐藏 `rtx_gui.cpp:151`；仍创建 `workstation_canvas.cpp:1166`；仍更新/写日志 `rtx_gui.cpp:409-411` | 删除需 UI 验收 |
| 双播放状态 | `workstation_canvas.h:382`（atomic `playing`）与 `:388`（`isPlaying`） | 需 GUI 行为验证 |
| workspace 双写 | `rtx_gui.cpp:329` 赋值后 `:330` 再调 `setActiveWorkspace`（`workstation_canvas.cpp:659-661` 再赋值） | 可独立修复但需 GUI 验收 |
| 重复打开同一媒体 | `rtx_gui.cpp:416-420`（`demux->open`）与 `:422`（`probeMediaFile` 内部再次 open） | 可独立修复但需 GUI 验收 |
| `D3D12Interop` 只写状态 | `diagnostics_`（`d3d12_interop.h:139`，写 `d3d12_interop.cpp:332`）；`adapter_removal_declared_`（`:131`，写 `:753`）；`pack_stream_high_priority_`（`:129`，写 `:562`） | 删除会级联到 `g_d3d12_removal_declared` 全局（`d3d12_interop.cpp:67,86`） |
| 仅测试 helper | `computeAspectFitDrawRect`（`preview_viewport.h:40`）、`createMappedUploadResource`（`d3d12_raii.h:199`）、`validateDagEdge`（`workstation_canvas.h:589`） | 生产 0 调用；`hitTestRect` 已接入生产（`workstation_canvas.cpp:226`） |

### D.5 统一类项现状（抽检）

| 项 | 现状 | 证据 |
|---|---|---|
| JSON 转义（C07-03） | 单一实现 + 委托包装 | `rtx::json::dumpJson`（`include/rtx/json.h:43`）；`cli::escapeJson`（`src/cli/shim_probe.cpp:42-48`） |
| UTF-8/16 转换（C07-05） | 统一到 `rtx::str`；logger 局部栈缓冲有理由保留 | `include/rtx/string_utils.h:68-95`；转发 `src/gui/workstation_canvas.h:103-104`、`src/shim/loader/nv_runtime.cpp:24`；`src/core/logger.cpp:50-52` 注释 |
| 整数解析（C07-06） | 统一 `parseInt`；仅浮点 `from_chars` 保留 | `include/rtx/string_utils.h:43`；`src/core/rational.cpp:226` |
| 输出路径推导（C07-09） | 两份：C++ 与 WebUI JS（跨语言边界） | `src/core/param_schema.cpp:134-158`；`webui/app.js:443-445,1391-1392` |
| RtxResult 名称（C07-11） | 单一表 | `include/shim/rtx_shim_abi.h:59`；使用 `nv_backend_shim.cpp:228`、`hw_transcode.cpp:49`、`shim_probe.cpp:58` |
| VideoCodec 映射（C07-14） | `videoCodecName` 单一；`shimCodec` 2 份 | `include/rtx/types.h:71`；`src/core/hw_transcode.cpp:16-23`、`src/core/playback_session.cpp:17-24` |
| `localizedMessage`（C07-15） | 仍有 2 份 | `src/cli/main.cpp:100-107`、`src/cli/shim_probe.cpp:50-56` |
| `pathToUtf8`/`utf8ToPath`（C07-16） | 统一 + 转发 | `include/rtx/string_utils.h:51,68`；`src/shim/loader/nv_runtime.cpp:24` |
| 可执行目录（C09-50） | `moduleDirectory` 存在，仍有内联 `GetModuleFileNameW(nullptr)` | `src/web/webui_server.cpp:1900`；`src/shim/ngx_bridge/rife_engine.cpp:150`（`trt_loader`/`d3d12_interop` 解析的是指定模块，不属重复） |
| `launchChecked`（C09-52） | 仍有 2 份 | `p010_pack_runtime.cpp:128`、`rife_pack_runtime.cpp:128` |
| `formatI18n`/`formatI18nVFormat`（C09-61） | 已委托复用 | `include/rtx/i18n.h:386-394` |

## 附录 E：本步产物索引

| 文件 | 内容 |
|---|---|
| `.vs\phase16\A4_build.log` | `.\build.bat` 全量输出 |
| `.vs\phase16\A4_tests_windows-msvc-ninja.log` | 指定测试二进制全量输出 |
| `.vs\phase16\A4_audit_types.log`、`A4_audit_globals.log` | 独立静态审计输出 |
| `docs\phase16\16_Phase16_A4_施工报告.md` | 本报告 |
