# Phase 16 A5 施工报告（R12：P-3r 同步重建 / P-3j ISSUE-026 (a)–(d) / P-13 管线卡片编辑器）

- 基线：`a14991b`（tag `phase16-baseline`），工作树含 A1–A4 的未提交改动与未跟踪报告
- 环境：Windows / MSVC（Ninja）；本步未做人工 GPU 实测，自动化播放/管线用例在本机无头运行
- 性质：架构层代码分析 + 1 处最小并发修复（2 文件，+15/−2 行）
- 日志目录：`.vs\phase16\`
- 本步不修改 `docs/SPEC.md`、`docs/TODO.md`、`docs/ISSUES.md`；需要的台账更新列于第 6 节。

## 1. 目标

按 R12 对三项做代码层分析；仅在证据充分、改动可控且低风险时实施最小修复。

| 子项 | 任务要求 | 本步结果 |
|---|---|---|
| P-3r | 找出非 TrueHDR 超分与插帧挡位变更的异步路径，分析“暂停→同步重建→恢复”的改动面；界面线程只投递、不等待 | **现行代码已是同步重建**（见附录 A）：`applyRequest` 在视频线程内 `underHold` 完成 `buildBridge`+`adoptBuild`+`warmBridge`；界面线程只写请求。异步路径已不存在，改动面为 0 |
| P-3j | 列出 ISSUE-026 (a)–(d) 的代码位置与并发关系，标注可独立修复项；对已证实且低风险项可实施 | (a) **已实施**（全局错误串加锁 + 每线程副本）；(b) 仅分析：修复需改变 GUI 借用与 GPU remaster 的锁关系，需负责人裁定；(c) 仅分析：后台释放受 CUDA 上下文当前性约束；(d) 现行代码已有预热缓解，仅剩暂停单步边界 |
| P-13 | 仅做设计层面的代码层分析（依赖 P-5、G-5），不实施 | 未实施；分析见附录 C。**代码已在 Phase 14 实现**（TODO 的“待设计”已过时），剩余为负责人视觉验收、B4 解释确认与“新增一张卡片”的扩展面评估 |

## 2. 改动文件列表

| 路径 | 行号（改后） | 改动 | 理由 |
|---|---|---|---|
| `src/shim/ngx_bridge/bridge_exports.cpp` | :563-568 | 新增 `std::mutex g_bridge_error_mutex` 与 `thread_local std::string g_bridge_error_text`（带注释） | `g_last_bridge_create_error` 是进程级可变状态，多桥并发 create 时读/写无同步（P-3j(a)） |
| `src/shim/ngx_bridge/bridge_exports.cpp` | :848-852 | `rtx_ngx_bridge_create` 的 NGX 失败写入改为持 `g_bridge_error_mutex` | 同上 |
| `src/shim/ngx_bridge/bridge_exports.cpp` | :864-872 | `rtx_ngx_bridge_last_error(nullptr)` 在锁内把文本复制到每线程副本并返回其指针 | 返回的 `const char*` 不能指向会被他线程改写的字符串；调用方均立即复制文本 |
| `cmake/AuditGlobals.cmake` | :72-73 | 在既有“硬件边界”条目下为上述两个声明登记 allowlist | AuditGlobals 要求每个可变全局有文档化登记 |

`git diff --stat`（工作树含 A4 未提交改动）：本步自身为 2 文件、+15/−2 行（`cmake/AuditGlobals.cmake +2/−0` + `src/shim/ngx_bridge/bridge_exports.cpp +13/−2`，`git diff --numstat` 实测）。无其他文件改动。

## 3. 构建结果

| 命令 | 退出码 | 结果 | 日志 |
|---|---|---|---|
| `.\build.bat`（仓库根，pwsh 直接调用） | 0 | configure + Ninja 构建 + 全部静态审计 + 内置测试通过 | `.vs\phase16\A5_build.log` |

构建期审计（摘自日志）：

```
-- [AuditPrivacy] PASS: 0 violations across 249 file(s) ([REDACTED_*] compliant).
-- [ContractGuard] PASS: Protected baseline symbols (lastBlockSad, isPreviewEnabled) intact.
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 120 mutable global(s), all on documented boundary allowlist
-- [AuditImports] PASS (SINGLE-EXE): 1/1 physical DLL(s) = [kernel32.dll]; 1 STL API Set(s) = [api-ms-win-core-synch-l1-2-0.dll]
```

（`AuditPrivacy` 扫描文件数随未跟踪文档增减，249 与代码无关；A4 时为 248。）

## 4. 测试结果

| 运行 | 总数 | 失败 | SKIP | 退出码 | 日志 |
|---|---|---|---|---|---|
| `build.bat` 内置 `rtx_tests.exe`（default 树） | 198 | 0 | 1 | 0 | `.vs\phase16\A5_build.log` |
| 全量（无过滤），第一次 | 198 | **1**（`gui_job_queue_concurrent_pool_and_vram_retry_gate`） | 汇总行未计；日志内 2 条 `[RIFE-GATE-SKIP]` | 1 | `.vs\phase16\A5_tests_full.log` |
| 全量（无过滤），第二次 | 198 | 0 | 汇总行未计；同上 2 条标记 | 0 | `.vs\phase16\A5_tests_full_rerun.log` |
| `--filter playback` | 23 | 0 | 0 | 0 | `.vs\phase16\A5_tests_playback.log` |
| `--filter pipeline`（P-13 参考） | 9 | 0 | 0 | 0 | `.vs\phase16\A5_tests_pipeline.log` |

- 基线对照 198/0/1：`build.bat` 内置运行与基线一致（1 SKIP = `rife_trt_throughput_dual_engine_gate`，无头主机无 4K RIFE 门控；SKIP 不计失败）。第二次全量 198/0。
- **第一次全量的失败是既有时序不稳定用例，与本步改动无调用关系**：该用例只用本地 lambda runner 驱动 `EncoderJobQueue`（`tests/test_gui_workstation.cpp:639-734`），不经过 shim/桥接/`lastError`。单测 5 次复跑依次为 败/过/过/败/过（`.vs\phase16\A5_retry_gate_run1..5.log`），失败时耗时约 62.7 s（`CHECK failed: !queue.isWorkerRunning()`、`runs_a + runs_b == 3 (actual 2)`）。未在基线二进制上复测（构建目录已被本步构建覆盖）；判定依据是调用路径不相交 + 可重复的时序抖动。
- 本步修复的 `lastError(nullptr)` 路径由既有用例覆盖：`tests/test_shim.cpp:272-276`、`tests/test_rife.cpp:329-330,661,861`、`tests/test_playback_session.cpp:410-529` 均通过。未新增并发用例（见附录 B.2）。

## 5. AuditTypes / AuditGlobals 结果

改动后独立实跑（`cmake -P`，退出码均为 0）：

```
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 120 mutable global(s), all on documented boundary allowlist
```

- AuditTypes：34/35，与改动前相同（本步不新增具名类型）。
- AuditGlobals：118 → 120，增量恰为本步新增并登记的两个声明（`g_bridge_error_mutex`、`g_bridge_error_text`）。
- 日志：`.vs\phase16\A5_audit_types.log`、`.vs\phase16\A5_audit_globals.log`。

## 6. 未解决问题（含需负责人裁定项）

| 编号 | 问题 | 证据 | 需要谁做什么 |
|---|---|---|---|
| P-3r-1 | **首次播放创建仍阻塞界面线程**：`PlaybackPipeline::create` 在调用线程同步 `applyRequest`→`buildBridge`（GUI 下即界面线程）。这不是挡位变更，但同属“加载耗时阻塞界面”，SPEC §3.3:95 要求界面不等待 | `src/core/playback_pipeline.cpp:174-176`；`src/gui/workstation_canvas.cpp:1288-1291`；`src/web/webui_server.cpp:1326` | 负责人决定是否另立任务（异步 create + 待建状态需要会话 hold 先于音频时钟，属设计变更） |
| P-3r-2 | **重建期间 GUI 的 seek/单步会等待**：`dispatchControl` 持 `ctl_mutex` 等待视频线程（上限 10 s），若视频线程正在 2.2 s 级重建 hold 内则界面被阻塞。挡位请求本身不等待 | `src/core/playback_session.cpp:141-164`；`src/gui/workstation_canvas.cpp:1401,1413` | 负责人裁定是否属“界面线程不等待”的验收范围 |
| P-3j(b) | **`remaster_mutex` 不变量被打破**：注释称“所有成员变更受 remaster_mutex 保护”，但 `borrow_preview`、`playback_pack`、`last_error` 不取锁，`error`/预览元数据存在跨线程读写窗口 | `src/shim/ngx_bridge/bridge_exports.cpp:219`、`:1508-1523`、`:1525-1587`、`:871`；见附录 B.3 | 负责人选锁定策略（A/B/C，附录 B.3）；完整修复会改变 GUI 借用与 GPU remaster 的等待关系，需 Win32 延迟实测 |
| P-3j(c) | **`retired_bridge_` 在视频线程释放**：释放发生在 hold 内，表现为换挡停顿；后台释放受 CUDA 上下文当前性与 TrueHDR 单实例交接约束 | `src/core/playback_pipeline.cpp:517,552-553`；`src/shim/ngx_bridge/bridge_exports.cpp:283-313`；见附录 B.4 | 负责人决定是否立项（需要退役线程/上下文设计，见 B.4 选项） |
| P-3j(d) | **NVOFA 首过惰性初始化**：已有 `warmBridge` 在 hold 内预热；仅暂停单步路径可能在预热前调用插帧 | `src/shim/ngx_bridge/bridge_exports.cpp:1214-1221,1329-1336`；`src/core/playback_pipeline.cpp:582-624`；`src/core/playback_session_video.cpp:266-278` | 低优先级；负责人确认是否接受该边界 |
| P-13-1 | **TODO 与代码不一致**：P-13 已在 Phase 14 施工并通过测试，TODO 仍写“待设计”；P-5 也仍写“待开始” | `docs/TODO.md:44,50`；`docs/phase14/11_CineRTX_SuperPower执行报告.md:174-192` | 监督者按附录 C 更新台账 |
| P-13-2 | **“新增一个神经渲染节点只需加一张卡片”尚不成立**：固定 6 卡的数组与常量遍布模型、schema、Win32 布局、WebUI 与测试 | `include/rtx/hw_transcode.h:180,210-233`；`src/gui/workstation_canvas.cpp:213-234`；见附录 C.3 | 负责人决定是否作为 P-13 后续；若引入卡片描述符新类型会占用 G-5 最后一个名额 |
| P-13-3 | **B4“播放中同步生效”的解释待确认**：播放链不消费 `pipeline_order`，拖动落盘全程零重建 | `docs/phase14/11_CineRTX_SuperPower执行报告.md:192`；`tests/test_gui_workstation.cpp:890-922` | 负责人确认该解释是否符合 B4 原意 |
| NEW-1 | **测试不稳定**：`gui_job_queue_concurrent_pool_and_vram_retry_gate` 单跑 5 次 2 次失败（约 62.7 s 挂起） | 第 4 节；`.vs\phase16\A5_retry_gate_run1..5.log` | 负责人决定是否立项；与本步改动无关 |
| 台账 | TODO 的 P-3r/P-3j 仍写“异步/待开始”，ISSUE-026 仍描述 `std::async`；本报告附录 A/B 可作为更新依据 | `docs/TODO.md:34,41`；`docs/ISSUES.md:211` | 监督者更新 |

## 7. 结论

**完成。**

- **P-3r**：现行 HEAD 已是“暂停→同步重建→恢复”，重建全部在视频线程的 `underHold` 内，界面线程只投递请求并立即返回；TODO 所述异步路径在现行源码中不存在（对应行号现在是借用快照与请求存取）。改动面为 0，未改代码。剩余两项（首次创建阻塞界面、重建期间 seek 等待）已登记，需负责人裁定。
- **P-3j**：(a) 已实施最小修复并以既有用例回归；(b) 完成并发关系与修复选项分析，完整修复需负责人选策略；(c) 完成释放点与上下文约束分析；(d) 已有预热缓解，仅剩暂停单步边界。
- **P-13**：未实施。代码已在 Phase 14 落地（Win32 + WebUI + 共享 schema + 9/0 的 `--filter pipeline`）；本步给出 P-5/G-5 依赖、类型预算与扩展面的设计层分析。
- 构建 `.\build.bat` 退出码 0；全量第二次 198/0，`--filter playback` 23/0；AuditTypes 34/35 不变、AuditGlobals 118→120（均为已登记声明）。第一次全量的 1 个失败为既有时序抖动用例，已在本机多次复现其不稳定性。

---

## 附录 A：P-3r 证据（同步重建覆盖全部挡位）

### A.1 现行同步状态机（行号以现行源码为准）

| 环节 | 位置 | 线程 | 说明 |
|---|---|---|---|
| 请求投递 | `src/core/playback_pipeline.cpp:380-384`（`request`） | 界面/控制线程 | 只持 `control_mutex_` 写 `requested_` 与 `requested_dirty_`，不等待 |
| GUI 调用点 | `src/gui/workstation_canvas.cpp:1252-1266`（`onPlayerGearChanged`） | GUI | `request` + `setFrameInterpolation`（后者持 `ctl_mutex` 仅做入队）；不等待重建 |
| WebUI/CLI | `src/web/webui_server.cpp:1326-1352`；`src/cli/playback_cli.cpp:126-128` | 播放器线程/主线程 | 只在会话创建时设置挡位；生产代码中 `request()` 的唯一调用方是 GUI（全仓检索） |
| 请求消费 | `src/core/playback_pipeline.cpp:432-502`（`applyRequest`），由 `presentFrame` 在 `:693-695` 调用 | 视频线程 | 解析挡位、比较桥接形状；形状不同即重建 |
| 暂停/恢复 | `src/core/playback_pipeline.cpp:413-430`（`underHold`）→ `src/core/playback_session.cpp:180-187`（`hold`） | 视频线程回调 | hold 期间会话冻结时钟、音频与呈现；异常路径也确保 `hold(false)` |
| 同步重建 | `src/core/playback_pipeline.cpp:493-501`：`underHold` 内 `buildBridge`（:90-124）→ `adoptBuild`（:506-542）→ `warmBridge`（:582-625） | 视频线程 | 构建、接管、预热全部在 hold 内完成 |
| TrueHDR 交接 | `src/core/playback_pipeline.cpp:494-496`、`:546-558` | 视频线程 | 先释放旧桥（NGX 每进程单 TrueHDR），再建新桥 |
| 自动降档 | `src/core/playback_pipeline.cpp:664-689`（`observeOutput`）置 `requested_dirty_` | 视频线程 | 降档器与手动变更走同一 `applyRequest` 路径 |
| 插帧倍率/方式变更 | 无重建分支 `:468-479`；会话侧 `src/core/playback_session_video.cpp:253-261` | 视频线程 | 倍率变化经 `ctl_interp_generation` 清空 `synth_queue`；方式开启时 `warm_ = false`，下一帧在 hold 内预热（`:699`） |

### A.2 关键判定

- 第一方代码（`src/`、`include/`）中 `std::async`/`std::future`/`std::promise` 为 0（本步实测检索；`third_party/` 仅 Catch2 测试头有 1 处 `std::async`，与 `docs/phase16/06_维度04_并发与异步正确性.md` §2.9 一致）；TODO 的“异步（约 210–297、384–404）”对应的现行行号是 `borrow()`（:199-237）与 `request()`（:380-394）。
- 验收证据：`tests/test_playback_session.cpp:410-529`（`playback_gear_change_rebuilds_under_hold`）断言请求返回 <50 ms（:469）、hold 次数序列 1→5（:486,491,496,499,505）、切换后 0 丢帧（:477）、无会话错误（:478）。
- 改动面估计（若按 TODO 字面“重新引入异步”）：等于回退，属回归，不建议；若处理 A.3 的残留，估计 6–7 个文件、8–12 个函数（`playback_pipeline.h/cpp`、`playback_session.cpp`、`workstation_canvas.cpp`、`webui_server.cpp`、`playback_cli.cpp`）。

### A.3 残留（未实施）

1. **首次创建阻塞界面线程**：`PlaybackPipeline::create` 在 GUI 线程同步构建（`src/gui/workstation_canvas.cpp:1288-1291`；`src/core/playback_pipeline.cpp:174-176`）。设计上首次构建必须先于音频时钟，异步化需要“待建状态 + 先 hold 后播放”的会话改造。
2. **重建期间 seek/单步等待**：`dispatchControl`（`src/core/playback_session.cpp:141-164`）在 GUI 线程等待视频线程完成，重建 hold 会延长该等待（`src/gui/workstation_canvas.cpp:1401,1413`）。
3. 插帧方式变化若无形状变化，仅触发 hold 内预热而非重建；暂停单步路径可能先插帧后预热（见 B.5）。

## 附录 B：P-3j 证据（ISSUE-026 (a)–(d)）

### B.1 逐项位置与并发关系

| 项 | 位置 | 并发关系 | 本步裁定 |
|---|---|---|---|
| (a) `lastError(nullptr)` | 全局 `g_last_bridge_create_error`（`src/shim/ngx_bridge/bridge_exports.cpp:567`），写 `:851`，读 `:866-869`；`bridge->error` 读 `:871` | 多桥并发 create（GUI 播放 + 作业 worker + WebUI 播放）时，`std::string` 无同步读/写 = UB；读取方 `src/core/playback_pipeline.cpp:98`、`src/core/hw_transcode.cpp:318` | **可独立修复 → 已实施**（全局串）。`bridge->error` 的部分属 P1-1，未实施 |
| (b) `remaster_mutex` 不变量 | 注释 `:219`；成员 `:234`；持锁导出 `:879,896,1069,1076,1098,1108,1139,1175,1186,1200,1303,1323,1420,1442,1468,1504`；**不持锁**：`borrow_preview` `:1508-1523`、`playback_pack` `:1525-1587`、`last_error` `:864-872` | `borrow_preview` 在 GUI 线程写/清 `error`，与视频线程持锁 remaster 的写入并发；`playback_pack` 写 `last_preview_ptr`/`preview_ready`/`preview_pitch`，与持锁读的 `download_preview`（`:1105-1128`）并发 | 可独立修复，但**非低风险**（见 B.3），未实施 |
| (c) `retired_bridge_` 视频线程释放 | `src/core/playback_pipeline.cpp:517`（`adoptBuild` 移动赋值销毁上一代）、`:552-553`（`releaseActiveBridge` 重置）；析构在持有线程 | 释放包含 NGX flush 与 CUDA 设备缓冲释放（`bridge_exports.cpp:283-313`），需要 CUDA 上下文当前；发生在 hold 内 → 换挡停顿 | 需新退役机制，未实施（见 B.4） |
| (d) NVOFA 首过惰性初始化 | `bridge_exports.cpp:1214-1221`（NV12）、`:1329-1336`（P010）：`nvofInit` 在 `remaster_mutex` 内首次创建会话 | 与并发无关，是延迟；已被 `warmBridge`（`src/core/playback_pipeline.cpp:582-624`）在 hold 内支付 | 已缓解；边界见 B.5 |

### B.2 (a) 已实施的修复

- 改动：`bridge_exports.cpp:566-568`（`g_bridge_error_mutex` + `g_bridge_error_text` 线程副本）、`:848-852`（写加锁）、`:864-872`（读加锁并复制）；`cmake/AuditGlobals.cmake:72-73` 登记。
- 语义：返回指针的有效期从“下一次 create 失败”变为“本线程下一次 `lastError` 调用”；全部调用方都立即复制文本（`playback_pipeline.cpp:98`、`hw_transcode.cpp:318`、`tests/test_shim.cpp:272-276`、`tests/test_rife.cpp:329-330,661,861`），ABI 头未承诺更长生命周期（`include/shim/ngx_bridge_abi.h:69`）。
- 验证：构建通过；`--filter playback` 23/0；全量第二次 198/0。未新增并发用例：失败分支需要真实的 NGX 创建失败，无法确定性注入（记为未实测）。

### B.3 (b) 修复选项（需负责人裁定）

| 选项 | 做法 | 代价 | 风险 |
|---|---|---|---|
| A | 所有 `error`/预览元数据写入与读取统一持 `remaster_mutex` | 约 3 个函数 + `last_error`；语义简单 | GUI `borrow_preview` 会等待视频线程当前的 GPU remaster（毫秒级，未实测延迟），需 Win32 验证 |
| B | 为 `error` 与预览元数据增设每桥叶子互斥，热点路径只持叶子锁 | 需覆盖约 50 处 `error` 写入点（或引入写入辅助函数），diff 大 | 锁层次增加一层；但 GUI 不再等待 GPU |
| C | 不改代码，在 ABI 头写明“每桥同一时刻只允许一个调用者”的调用契约 | 零代码 | 当前 GUI 借用与视频 remaster 正是跨线程并发，契约与现实不符 |

不建议在无 Win32 延迟测量的情况下直接选 A。

### B.4 (c) 后续释放的约束与选项

- 必须先于新 TrueHDR 桥创建完成旧桥释放（`bridge_exports.cpp` 中 NGX 单实例约束；`src/core/playback_pipeline.cpp:494-496`）。
- 释放内部含 CUDA `free_device`/事件销毁与 NGX flush（`bridge_exports.cpp:283-313`），因此释放线程必须具备当前的 CUDA 上下文，或先显式 `waitForGpuIdle`。
- GUI 已有 `pipelineReaper` 线程承担整条流水线的销毁（`src/gui/workstation_canvas.cpp:1212-1218`），但它是 GUI 专有，且 CLI/WebUI 无等价物。
- 选项：①在 `PlaybackPipeline` 内增加受控退役线程（需绑定上下文 + stop/join）；②把退役句柄交给调用方的退役队列（需注入接口，三端各实现）；③保持现状并把“换挡停顿”写入验收口径。三者均非本步可低风险完成；建议负责人选 ① 或 ③。

### B.5 (d) 预热覆盖与边界

- `warmBridge`（`src/core/playback_pipeline.cpp:582-624`）在新桥上执行一次丢弃的 remaster 和插帧，触发 `nvofInit`；`presentFrame` 在 `:699` 以 hold 包住。
- 证据：`tests/test_playback_session.cpp:501-506`（NVOFA 在未重建桥上切换后 `framesInterpolated() > 0`）。
- 边界：暂停态单步（`src/core/playback_session_video.cpp:266-278`）在 `applyPendingInterpolation` 后可直接 `queueInterpolatedFrames`，而下一帧 `presentFrame` 尚未执行预热；此时首过延迟落在单步上（用户可感知度低）。未实测。

### B.6 与 (b) 相邻的进程级状态（不在 (a)–(d)，仅登记）

`trt_loader` 全局（`src/shim/ngx_bridge/trt_loader.cpp:35-48,78-128`）与 NGX TrueHDR 单实例（`src/shim/ngx_bridge/ngx_d3d12_bridge.cpp` 每实例锁；`bridge_exports.cpp` create 无进程级锁）在多桥并发下无互斥，属 `docs/phase16/06_维度04_并发与异步正确性.md` P1-2/P1-3，本步未处理。

## 附录 C：P-13 证据（管线卡片编辑器，仅设计层面分析）

### C.1 现行代码（Phase 14 已实现，TODO 未同步）

| 层 | 位置 | 内容 |
|---|---|---|
| 计划模型 | `include/rtx/hw_transcode.h:170-204` | `PipelineStage`（6 值）、`PipelinePlan = tuple<array<6>, uint8_t, uint64_t, bool>`、`evaluatePipelinePlan` |
| 卡片模型 | `include/rtx/hw_transcode.h:206-302` | `kPipelineCardCount = 6`、`pipelineCardTrack`、拒绝 token、`pipelineOrderRejectReason`、`formatPipelineTopology` |
| 共享 UI 节点 | `include/rtx/ui_node.h:17-23,30-44`；`src/gui/ui_node.cpp:253-318` | `UiNodeKind::PipelineCard`、`UiNode`；卡片标题、拖放校验、拒绝原因映射 |
| Win32 | `src/gui/workstation_canvas.cpp:208-234,247-329,585-646,1201-1205`；`workstation_canvas.h:284,328,423,537-551`；`src/gui/rtx_gui.cpp:209` | 画布窗口、命中测试、拖动只改候选轨道、释放后经校验写回、重绘标签 |
| Schema/WebUI | `src/core/param_schema.cpp:475-509`；`webui/index.html:323,426`；`webui/app.js:125-191`；`webui/app.css:1321-1326` | `pipeline.cards`/`pipeline.orders` 导出；WebUI 以同一 schema 渲染与拖放 |
| 测试 | `tests/test_gui_workstation.cpp:822-922`（5 项）、schema 用例 `:924+`；`--filter pipeline` 本步实跑 9/0 | 拓扑一致、非法拒绝、校验后应用、零重建、schema 共享 |

### C.2 依赖关系

- **P-5（两种顺序可执行）**：引擎侧接线在 `src/core/hw_transcode_stages.cpp:205-236`（RIFE 请求时强制 FG-first 并记录“effective topology is FG-first”）；UI 以 `evaluatePipelinePlan` 对照实际顺序（`src/gui/workstation_canvas.cpp:599-604,620-622`；`src/gui/ui_node.cpp:293-303`）。Phase 14 报告记录两种顺序端到端转码成功（`docs/phase14/11_CineRTX_SuperPower执行报告.md:174-186`）；TODO `:44` 的“待开始”已过时。
- **G-5（类型预算）**：`cmake/AuditTypes.cmake` 当前 34/35，只剩 1 个名额（`docs/TODO.md:69`）。P-13 现行设计不新增具名类型（复用 `UiNode`/`PipelineStage`/`PipelinePlan`），所以不占预算；若后续为卡片元数据引入新的描述符类型，将占用最后一个名额，必须先做 G-5。

### C.3 设计层差距

1. **“新增神经渲染节点只需增加一张卡片”不成立**：卡片数固定为 6，`PipelinePlan` 数组固定为 6，Win32 布局按 `kPipelineCardCount` 均分。新增一个阶段至少需要改 7 处：枚举与名称（`hw_transcode.h:170-177,212-222`）、计划数组与求值（`:180-204`）、轨道函数（`:227-233`）、schema 表（`param_schema.cpp:475-483`）、i18n 词条、Win32 布局/命中/绘制（`workstation_canvas.cpp:213-234,585-646`）、WebUI（`app.js:125-191`）与测试。估计 7 个文件、约 10 个函数；若引入卡片描述符类型则额外占 1 个类型名额。
2. **拖动“即时生效预览”的语义**：现行实现拖动期只重绘候选轨道与标签，释放并通过校验后才写 `pipeline_order`，且全程零 GPU 重建（`tests/test_gui_workstation.cpp:890-922`）。这是“零重建预览”，不是“即时重新执行预览”。
3. **B4“播放中同步生效”**：播放链不消费 `pipeline_order`（播放增益链在 `playback_pipeline.cpp` 中独立解析挡位），因此换序不需要重载 GPU 资源；该解释待负责人确认（`docs/phase14/11_CineRTX_SuperPower执行报告.md:192`）。

### C.4 本步未实施的理由

任务单只要求设计层面的代码层分析；且代码在 Phase 14 已完成并有自动化证据，剩余项需要负责人视觉验收、B4 解释确认或 G-5 预算决策，均超出 A5 的可低风险实施范围。

## 附录 D：本步产物索引

| 文件 | 内容 |
|---|---|
| `.vs\phase16\A5_build.log` | `.\build.bat` 全量输出 |
| `.vs\phase16\A5_tests_full.log` / `A5_tests_full_rerun.log` | 指定测试二进制全量两次输出（第一次含时序失败） |
| `.vs\phase16\A5_tests_playback.log`、`A5_tests_pipeline.log` | 过滤运行输出 |
| `.vs\phase16\A5_retry_gate_run1..5.log` | 时序用例单测复跑 |
| `.vs\phase16\A5_audit_types.log`、`A5_audit_globals.log` | 独立静态审计输出 |
| `docs\phase16\16_Phase16_A5_施工报告.md` | 本报告 |
