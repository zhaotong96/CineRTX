# Phase 16 返工报告：构建稳定性（`gui_job_queue_concurrent_pool_and_vram_retry_gate`）

- 基线：`a14991b`（tag `phase16-baseline`）；本报告在返工后工作树上撰写，未提交任何 Git 变更
- 环境：Windows / MSVC（Ninja）/ NVIDIA RTX 5060 Laptop GPU；16 逻辑核

## 1. 取证方法

1. **基线副本**：`git archive a14991b -o .vs/baseline.tar` → 解压到 `.vs/baseline_src`（只读 Git 操作）。`third_party` 以 junction 指向工作树（两提交的子模块 gitlink 相同），`.vs/build/external` 以 junction 复用本地依赖缓存；在副本内运行其自带的 `build.bat`，构建到 `.vs/baseline_src/.vs/build/cmake/default`。
2. **基线测试二进制**：`.vs/baseline_src/.vs/build/cmake/default/rtx_tests.exe`。
3. **当前测试二进制**：`.vs/build/cmake/default/rtx_tests.exe`。
4. **负载工具**：以 `Start-Process pwsh` 启动 N 个忙循环进程（8 个 / 32 个），与测试同时运行。
5. **计时器粒度探针**：同一进程内 `Thread.Sleep(1)` 重复 4000 次与 100 次。

## 2. 多次运行数据

### 2.1 基线（a14991b）

| 条件 | 次数 | 通过 | 失败 | 耗时范围 |
|---|---|---|---|---|
| 空闲 | 20 | 20 | 0 | 263–407 ms |
| 8 个 CPU 忙循环 | 10 | 10 | 0 | 284–610 ms |
| 32 个 CPU 忙循环 | 6 | 6 | 0 | 364–564 ms |
| 全量套件（`build.bat` 内置） | 1 | 1 | 0 | 198 run / 0 failed / 1 skipped，91,865 ms |

### 2.2 当前工作树（修复前）

| 条件 | 次数 | 失败次数 | 备注 |
|---|---|---|---|
| 全量套件 | 5 | 0 | 均 198/0/1，74.6–83.5 s |
| 单项（A5 施工期间的历史日志） | 5 | **2** | 每次约 62.7 s；`.vs\phase16\A5_retry_gate_run1.log` 等 |

历史失败日志的关键行：

```
[CineRTX][WARN][job_queue.cpp:430] [Job 2] out of VRAM; retrying after a running job finishes
[  FAILED  ] gui_job_queue_concurrent_pool_and_vram_retry_gate
     ...test_gui_workstation.cpp:692: CHECK failed: !queue.isWorkerRunning()
     ...test_gui_workstation.cpp:698: CHECK failed: rtx::encoderJobStatus(job) == rtx::JobStatus::Completed
     ...test_gui_workstation.cpp:717: runs_a + runs_b == 3 (actual 2, expected 3)
     ...test_gui_workstation.cpp:718: std::min(runs_a, runs_b) == 1 (actual 0, expected 1)
[==========] 1 test(s) run, 1 failed (62732 ms)
```

**基线未在本机复现失败**（36 次单项运行 + 1 次全量均通过）。按负责人规则如实记录，不以未复现为由停止定位。

## 3. 根因

计时器探针实测：

| 操作 | 实测 |
|---|---|
| 4000 × `Thread.Sleep(1)` | **62,351 ms** |
| 100 × `Thread.Sleep(1)` | 1,553 ms |

即 Windows 默认计时器粒度下 `sleep_for(1ms)` 实际约 **15.6 ms/次**。

因果链：

1. 修复前测试的 runner（`tests/test_gui_workstation.cpp` 旧 657–661 行）以 `for (spin < 4000 && active < 2) sleep_for(1ms)` 轮询等待第二个 worker 进入，最坏耗时 = 4000 × 15.6 ms ≈ **62.4 s**，与实测失败耗时 **62,732 ms** 吻合。
2. 轮询间隔约 15.6 ms，而对端 runner 的窗口（10 ms 睡眠 + 记录）只有约一个 tick 的量级；对端完全可能在一个轮询间隔内进入并退出，轮询永远观察不到 `active >= 2`，于是空转满 62.4 s。
3. 在此期间，OOM 作业已完成重试并退出；主线程的 10 s 等待循环早已超时，`!queue.isWorkerRunning()` 与 Completed 断言失败。
4. 主线程随即在**未持 `seen_mutex`** 的情况下遍历 `seen`（旧 705 行），与仍在运行的 worker 并发，导致统计出自相矛盾的 `runs` 计数（sum=2、min=0）。

结论：这是**测试自身的时序假设缺陷**（依赖 1 ms 睡眠的真实粒度、依赖对端窗口恰好被轮询看到、依赖 worker 已停止后无锁读取共享向量），不是 A4–A6 产品改动引入的回归；改动文件不在该测试的调用路径上，且基线测试源码相同。

## 4. 修复改动

| 路径:行号（改后） | 改动 |
|---|---|
| `tests/test_gui_workstation.cpp:640-770` | 重写该测试的同步方式：`gate_mutex`/`gate_cv` + `ever_entered`/`oom_returned`/`retry_entered` 事件握手（652–684），取代 1 ms 轮询自旋；worker 等待改为 `steady_clock` 截止时间（719–721、765–767）；`seen` 在锁内快照后遍历（733–741）。**全部断言保持不变**（peak=2、两作业 Completed、runs 和=3、min=1、max=2、串行 peak=1） |
| `src/core/job_queue.cpp:435` | VRAM 重试路径在调用 `runner_` 前 `wait_lock.unlock()`，不再持队列互斥锁执行长任务（最小并发修复） |

设计要点：第一个 runner 调用等待“对端已进入 → OOM 已返回 → 重试已进入”，从而保证队列的 `other_running` 判定必然看到运行中的对端；5 s 界限仅为活性保护，不参与判定，失败仍由原断言报告。

## 5. 验证

| 项 | 结果 |
|---|---|
| `.\build.bat` | 退出码 **0**（`.vs\phase16\rework1_build.log`） |
| 全量套件（修复后） | 3 次均 **198 run / 0 failed / 1 skipped**（105,775 ms；100,971 ms；111,488 ms） |
| 单项空闲 | **50/50 通过**，最大 251 ms |
| 单项 32 忙循环负载 | **20/20 通过**，最大 1,793 ms |
| AuditTypes / AuditGlobals | 34/35；120 |

SKIP 1 为 `rife_trt_throughput_dual_engine_gate`（无头主机无 4K RIFE 门控），不计失败。
