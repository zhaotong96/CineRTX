# Phase 16 A1–A6 工程师汇总

- 基线：`a14991b`（annotated tag `phase16-baseline`，剥壳后即 HEAD）；开工时工作树干净
- 执行方式：A1→A6 串行子代理（并发 1），每步落盘施工报告后启动下一步
- 约束：未执行任何 git 写操作；未新增脚本；未新增具名类型（AuditTypes 始终 34/35）；每步均执行 `.\build.bat` 并通过测试
- 子代理报告：`docs/phase16/16_Phase16_A1_施工报告.md` … `16_Phase16_A6_施工报告.md`

## 1. 各步结论

| 步 | 范围 | 结论 | 是否改产品代码 |
|---|---|---|---|
| A1 | R1 自动挡位暂停冻结；R2 SPEC §3.3 对照 | **部分完成**：R1 未能复现（0/10，单测 6/6 通过、GUI 4 轮未冻结），给出 5 个根因候选；R2 完成 31 条对照（27 符合、4 部分符合） | 否 |
| A2 | R3 P010 插帧可行性 | **部分完成**：10 位 NVOFA 已在基线生效并实测（69.94/95.70 fps，failed 0）；RIFE 10 位阻塞（NV12 8 位 PTX、本机无 nvcc）；门控已在 `41344bc` 删除 | 否 |
| A3 | R4 DPI/块状感；R5 HDR 峰值亮度 | **部分完成**：PMv2 已在基线且 A/B 实测证实（2.133 vs 1.754 梯度能量）；DXGI 峰值亮度本机返回 57096.77 nits（不可信，EDID 为 106），需裁定；HDR 主观验收待负责人 | 否 |
| A4 | R6 队列满；R7 日志死代码；R8 P-9/P-10 | **完成**：作业队列无界、无“队列满”路径；日志/trace 无死代码；P-9 12 项已修复、C07-07 部分修复；P-10 删除 4 组无引用内部死符号 | 是（5 文件，-32 行） |
| A5 | R12 P-3r / P-3j / P-13 | **完成**：P-3r 现行已是同步重建（改动面 0）；P-3j(a) 修复全局错误串并发 UB；(b)(c) 仅分析待裁定；P-13 代码已在 Phase 14 落地，TODO 过时 | 是（2 文件，+15/−2） |
| A6 | R9 WebUI；R10 平台；R11 nvcc；RIFE ONNX | **完成**：WebUI 为纯 C++ 单 EXE、无 Python 残留；P-11 已完成（0 条自身 Linux 残留）；nvcc 评估未实测；修复了使 RIFE ONNX 哈希 pin 永远失效的大小写比较缺陷 | 是（`CMakeLists.txt` +2 行） |

## 2. 全部改动清单

`git diff --stat`（相对 `a14991b` 的工作树，未提交）：

| 来源 | 文件 | 改动 |
|---|---|---|
| A4 | `src/shim/ngx_bridge/d3d12_interop.h` | 删除 3 个无调用 getter（-3） |
| A4 | `src/shim/loader/nv_func_tables.h` | 删除 `resultName(CUresult)` 声明（-2） |
| A4 | `src/shim/loader/nv_func_tables.cpp` | 删除 `resultName` 定义（-24） |
| A4 | `src/shim/ngx_bridge/ngx_d3d12_bridge.h` | 删除只写成员 `diagnostics_`（-1） |
| A4 | `src/shim/ngx_bridge/ngx_d3d12_bridge.cpp` | 删除该成员的构造与赋值（-2） |
| A5 | `src/shim/ngx_bridge/bridge_exports.cpp` | `g_bridge_error_mutex` + 每线程错误副本（+13/−2） |
| A5 | `cmake/AuditGlobals.cmake` | 登记上述两个声明（+2） |
| A6 | `CMakeLists.txt` | RIFE ONNX 哈希大小写归一化（+2，:385-386） |

合计：**8 文件，+17 / −34 行**。另有 6 份未跟踪子代理报告（本汇总为第 7 份）。

## 3. 最终构建与测试结果（A6 结束时）

| 项 | 结果 |
|---|---|
| `.\build.bat` | 退出码 0（`.vs\phase16\A6_build2.log`） |
| 全量测试（新鲜构建 `.vs\build\cmake\default\rtx_tests.exe`） | **198 run / 0 failed / SKIP 1**（基线 198/0/1 一致） |
| 全量测试（任务单指定 `.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe`，旧二进制） | 198 / 0 failed，退出码 0 |
| `--filter webui` | 1 / 0 |
| AuditTypes | **34/35**（未新增类型） |
| AuditGlobals | **120**（118 + A5 登记的两个声明） |
| AuditImports | PASS（单 EXE：`kernel32.dll` + 1 STL API Set） |
| SKIP 说明 | 唯一 SKIP 为 `rife_trt_throughput_dual_engine_gate`（无头主机无 4K RIFE 门控）；SKIP 不计失败 |

## 4. 残留问题

| 编号 | 问题 | 来源 |
|---|---|---|
| NEW-1 | `gui_job_queue_concurrent_pool_and_vram_retry_gate` 时序不稳：5 次复跑 2 次失败（约 62.7 s 挂起），与 A5 改动无调用关系 | A5 |
| R1-1 | P-3q 冻结未能复现（0/10）；需负责人提供现场 | A1 |
| R1-2 | 增强失败（含 DeviceLost）静默丢帧，会话不停 | A1 |
| R1-3 | seek 期间 pause/play 被覆盖 | A1 |
| R1-4 | WASAPI `resume→reopen→join` 与音频线程的死锁窗口 | A1 |
| R2-1 | >1 s 间隔重开窗口未按字面实现（现为媒体时间钳制） | A1 |
| R2-2 | 插帧“方式”变化未清空已排队合成帧 | A1 |
| R2-3 | TrueHDR 开启时超分失败无法保留旧挡位（单实例约束） | A1 |
| R2-4 | 10 位源起始插帧强制 NVOFA；手动 RIFE 直接失败 | A1/A2 |
| P-3i-1 | RIFE 10 位未实现且本机阻塞（无 CUDA Toolkit） | A2 |
| P-3i-2 | 折中方案 B：复用死内核 `rtx_p010_guided_interp`（画质未验证） | A2 |
| P-3h-1 | HDR 主观验收待负责人在 HDR 显示器实测 | A3 |
| P-3g-1 | DXGI 返回 57096 nits 不可信，被钳到 4000 | A3 |
| P-12-1 | “队列满”原始症状缺失，当前无复现对象 | A4 |
| P-10-1/2/3/4/5/6/7 | 公共头死 API、重复实现、隐藏 OSD 链、双播放状态、重复 I/O、只写状态、仅测试 API | A4 |
| C07-07-1 | `nle.fps` 无写入源，NTSC 序列回退 60 | A4 |
| P-3r-1/2 | 首次创建仍阻塞界面线程；重建期间 seek/单步等待 | A5 |
| P-3j(b)(c)(d) | `remaster_mutex` 不变量被绕过；`retired_bridge_` 在视频线程释放；暂停单步预热边界 | A5 |
| P-13-2/3 | “新增节点只需一张卡片”尚不成立；B4 解释待确认 | A5 |
| R9-5 | WebUI HTTP 低危稳健性（读超时、连接线程上限等） | A6 |
| R11-1 | nvcc 对比未实测（无 CUDA Toolkit） | A6 |
| RIFE-1 | 上游 URL 仍为 `resolve/main` 移动目标 | A6 |

## 5. 需要负责人裁定的事项

| 编号 | 事项 | 来源 |
|---|---|---|
| D-1 | R2-1：是否按墙钟重开自动挡位窗口（可能回归 P-3q 旧根因；建议维持现状并写入 SPEC 注记） | A1 |
| D-2 | R2-3：TrueHDR 单实例与 SPEC“保留旧挡位”二选一 | A1 |
| D-3 | R2-5：自动模式挡位显示是否改为只读/禁用 |
| D-4 | R1-2/R1-3：是否整改静默丢帧与 seek 状态覆盖 |
| D-5 | R1-4：是否安排设备失效注入实验 |
| D-6 | R2-2：插帧方式变化清合成帧是否并入 P-3p/P-3r |
| D-7 | P-3i：RIFE 10 位在有 CUDA Toolkit 的机器排期，或接受仅 NVOFA；是否接受折中方案 B |
| D-8 | P-3g：峰值亮度钳位 4000 / 加合理性上限回退 1000 / 交叉校验；成功时是否记录采用值 |
| D-9 | P-3r：首次创建异步化是否另立任务；重建期间 seek 等待是否在验收范围内 |
| D-10 | P-3j(b)：锁策略 A/B/C；P-3j(c)：是否立项退役线程 |
| D-11 | P-13：卡片扩展面是否作为后续；B4“播放中同步生效”的解释是否符合原意 |
| D-12 | P-10：公共头死 API 保留/弃用；重复实现是否继续统一；`diagnostics_` 等是否级联清理；仅测试 API 的归属 |
| D-13 | C07-07：NLE 序列 fps 的事实来源 |
| D-14 | R9-5：WebUI HTTP 加固是否立项 |
| D-15 | RIFE-1：是否把上游 URL 改为不可变 revision |
| D-16 | 台账更新：SPEC §3.1/§5.2、TODO（P-3b/p/q/r/g/h/i/j/n、P-5、P-9/P-10/P-11/P-12/P-14、D-1/D-3、G-4 等）、ISSUE-026/027/028 已过时 | 全部步骤 |

## 6. 约束遵守与偏差披露

| 项 | 状态 |
|---|---|
| git 写操作 | 0 次（未 add/commit/checkout/reset/stash/push/tag） |
| 新增脚本文件 | 0 个 |
| 新增具名类型 | 0 个（AuditTypes 始终 34/35） |
| 每步构建/测试 | 均执行；A5 第一次全量出现既有 flaky 用例失败，第二次全量通过，已登记 |
| SKIP | default 树 SKIP=1；指定 preset 二进制汇总行不打印 skipped 字段，但日志有 2 条 `[RIFE-GATE-SKIP]` 标记 |
| 副作用 | A1 取证时误覆盖 `.vs` 下两个未跟踪临时样例文件（现各 48 字节，不可恢复）；A6 发现任务单指定的 preset 路径二进制为旧构建，已以新鲜构建复核 |
| 工作树 | 含 8 个已修改文件与 7 份未跟踪报告，按约束未提交 |

## 7. 结论

六步全部执行完毕：A4、A5、A6 为完成，A1、A2、A3 为部分完成（未实测/待负责人验收项已在报告中列明）。产品代码改动集中在 A4（死代码删除）、A5（并发修复）与 A6（哈希 pin 缺陷修复）。最终构建退出码 0，全量 198/0/1，AuditTypes 34/35、AuditGlobals 120，均与约束一致。残余问题与 16 项待裁定事项见 §4、§5。
