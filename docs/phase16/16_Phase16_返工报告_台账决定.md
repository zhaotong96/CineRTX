# Phase 16 返工报告：台账决定（D-1 至 D-16）

- 性质：文档台账落地 + D-12 指定的公共头死 API 删除；除 D-12 与返工 1 的最小并发修复外未改产品代码
- 未执行任何 Git 写操作；提交由负责人执行
- 构建验证：`.\build.bat` 退出码 0；全量 198/0/1；AuditTypes 34/35、AuditGlobals 120

## 1. 逐项执行

| 编号 | 决定 | 落地位置与内容 |
|---|---|---|
| D-1 | 维持现状，SPEC §3.3 加注记 | `docs/SPEC.md` §3.3 自动降档器段末：注记“自动挡位统计窗口按媒体时间钳制；相邻呈现间隔超过 1 s 以媒体时间解释” |
| D-2 | 以实现为准 | `docs/SPEC.md` §3.3：TrueHDR 生效时超分构建失败无法保留旧挡位，按严重错误停止并报告（负责人 D-2 裁决） |
| D-3 | 挡位显示只读，登记 TODO | `docs/TODO.md` W-1；P-3o 状态更新为“显示已实现，只读改造见 W-1” |
| D-4 | 静默丢帧整改留 Phase 17 | `docs/TODO.md` W-2 |
| D-5 | 不安排设备失效注入 | `docs/TODO.md` W-3 |
| D-6 | 并入 P-3p/P-3r | `docs/TODO.md` P-3p、P-3r 任务描述追加“插帧方式变化清空已排队合成帧（A1 R2-2）” |
| D-7 | RIFE 10 位登记 TODO；不采纳方案 B | `docs/TODO.md` W-4（注明需 CUDA Toolkit 机器、不复用 `rtx_p010_guided_interp`）；P-3i 按 A2 结论更新；`docs/ISSUES.md` ISSUE-028 更新 |
| D-8 | 保持钳位 4000，不加回退；交叉校验登记 TODO | `docs/TODO.md` W-5；P-3g 状态记录 DXGI 57096.77 nits 与 EDID 106 的矛盾 |
| D-9 | 首次创建异步化另立 TODO；seek 等待不纳入本阶段验收 | `docs/TODO.md` W-6；P-3r 状态注明 |
| D-10 | 锁策略 A；退役线程另立 TODO | `docs/TODO.md` P-3j（策略 A 待施工）、W-7；`docs/ISSUES.md` ISSUE-026 更新 |
| D-11 | 卡片扩展面登记 TODO；B4 按字面保留并注记 | `docs/SPEC.md` §3.4 Pipeline Plan 注记；`docs/TODO.md` W-8 |
| D-12 | 删除公共头无引用死 API；重复实现登记 TODO；核对级联清理；测试 API 保留 | 见下节；`docs/TODO.md` W-9、P-10 更新 |
| D-13 | NLE fps 以序列元数据为事实来源，登记 TODO | `docs/TODO.md` W-10 |
| D-14 | WebUI HTTP 加固立项，登记 TODO | `docs/TODO.md` W-11 |
| D-15 | 上游 URL 改不可变 revision，登记 TODO | `docs/TODO.md` W-12 |
| D-16 | 更新 SPEC/TODO/ISSUES 过时条目 | `docs/SPEC.md` §2.1、§3.1、§5.2；`docs/TODO.md` P-3b/p/q/r/g/h/i/j/n、P-5、P-9/P-10/P-11/P-12/P-14、D-1/D-3、G-4；`docs/ISSUES.md` ISSUE-026/027/028 |

## 2. D-12：删除的公共头死 API

引用检索（全仓 `*.h/*.cpp/*.hpp/*.js`，排除 `third_party` 与 `.vs`）确认 0 调用方后删除：

| 符号 | 声明 | 定义 |
|---|---|---|
| `videoCodecFromName` | `include/rtx/types.h:77` | 头内 inline |
| `getRemasterStats` | `include/rtx/ngx_remaster.h:60` | `src/core/ngx_remaster.cpp:301` |
| `latestPreviewGeneration` | `include/rtx/ngx_remaster.h:104` | `src/core/ngx_remaster.cpp:94` |
| `hasInterpSlotApi` | `include/rtx/ngx_remaster.h:128` | 头内 inline |
| `setPreviewEnabled` | `include/rtx/job_queue.h:135` | 头内 inline |
| `start` / `cancelCurrent` | `include/rtx/job_queue.h:154-155` | 头内 inline |
| `enqueue(const TranscodeProfile&)` | `include/rtx/job_queue.h:163-173` | 头内 inline |
| `setJobOutputMode` | `include/rtx/job_queue.h:128` | `src/core/job_queue.cpp:501` |
| `addJobInputs` | `include/rtx/job_queue.h:130` | `src/core/job_queue.cpp:524` |
| `removeJobInput` | `include/rtx/job_queue.h:131` | `src/core/job_queue.cpp:545` |
| `moveJobInput` | `include/rtx/job_queue.h:132` | `src/core/job_queue.cpp:564` |

连带清理：`get_remaster_stats_` 函数指针成员、其 `bindSym` 与 `close()` 复位（`include/rtx/ngx_remaster.h`、`src/core/ngx_remaster.cpp`）。

保留（按 D-12“仅测试 API 保留”）：`warnings()`（`include/rtx/io.h:82`，`tests/test_io.cpp:44` 使用）。`isPreviewEnabled` 为 ContractGuard 保护符号，保留。

`diagnostics_` 级联清理：A4 已删除 `NgxD3D12Bridge::diagnostics_` 与其写入；本步复核 `D3D12Interop::diagnostics_` 等只写成员仍在，已作为待裁定项记录于 W-9/P-10（`docs/phase16/16_Phase16_A4_施工报告.md` §6 P-10-6）。

## 3. 新登记的 TODO 条目

`docs/TODO.md` 新增“Phase 16 返工衍生事项”节：W-1 至 W-13（W-13 为本次返工修复的时序缺陷，已完成）。

## 4. 验证

| 项 | 结果 |
|---|---|
| 构建 | `.\build.bat` 退出码 0 |
| 全量测试 | 198 run / 0 failed / 1 skipped（SKIP 为 `rife_trt_throughput_dual_engine_gate`） |
| AuditTypes | 34/35（未新增类型） |
| AuditGlobals | 120（A5 登记的 2 个声明） |
| 引用检索 | 上述符号删除后 0 命中 |
