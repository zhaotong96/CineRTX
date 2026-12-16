# CineRTX SuperPower 验收修复报告（Wave 7）

> 性质：按 [10 号编排文档](10_CineRTX_SuperPower执行编排文档.md) Wave 7（A-1 至 A-6、GATE-W7）执行的返工报告；依据 13 号独立审计 M-07 及监督者复核。
> 11 号执行报告未改写；12 号收尾结论仅在更正处加注“监督者验收更正”。
> 环境：远端开发工作站（SSH），Windows，仓库根目录（主机路径不入库）；SSH session 0 无交互桌面/DWM。构建为已加载 MSVC 开发环境的 `build.bat`。
> 证据分级遵循 SPEC §6：静态核对 / 自动化通过 / 指定硬件实测分别陈述。证据目录 `.vs/build/evidence/`（gitignore 内，不提交）。
> 日期：2026-12-15

## 1. 逐项结果

| ID | 状态 | 命令 | 结果 | 证据路径 |
|---|---|---|---|---|
| A-1 | 完成（自动化通过 + 静态核对） | `%TEMP%\i4_build.bat`；`rtx_tests.exe --filter param_schema`；`CineRTX.exe --input C:/tmp/in.mp4 --output C:/tmp/out.mp4 --target-fps <v>` | 14 运行 / 0 失败（含新用例 `param_schema_target_fps_cli_strict_enum`）；`original`、`60`、`120` 接受（随后因输入文件不存在而失败，rc=1），`24`、`30`、`60.0`、`59.94`、`60-nvofa` 一律报“参数 --target-fps 的帧率值无效”拒绝（rc=2）；`--help` 显示 `{original,60,120，默认值=60}` | `A-1_cli_strict.log`、`A-1_tests_param_schema.log`、`A-5_build.log` |
| A-2 | 完成 | `grep` 复核后删除；`build.bat` | 空分支 `if (target_fps_set && target_fps.num > 0) {}` 与孤立注释“Preserve custom fractional rates…”已删除；随之无引用的 `#include "rtx/rational.h"` 一并删除；grep 0 命中；构建无新增告警（A-5 官方日志未见新增告警） | `A-2_grep.log`、`A-5_build.log` |
| A-3 | 完成（`evaluatePipelinePlan` 按指令保留，待 P-13） | `grep`；`rtx_tests.exe --filter shim` / `playback` / `gui` | `fallback_name` 生产链（`nv_func_tables.h`、`nv_runtime.cpp`、`nv_cuda_context.cpp`、`nv_decoder.cpp`、`nv_encoder.cpp`）与测试辅助参数全部删除；`PlaybackOptions` 的第 4 个元素 `vram_budget` 删除（8→7 元组，全部消费者同步：`playback_session.cpp`、`playback_session_video.cpp`、`playback_session_audio.cpp`、`playback_cli.cpp`、`workstation_canvas.cpp`、`test_playback_session.cpp`）；`fallback_name`/`opt_vram`/`o_vram` 全仓 0 命中。回归：shim 10/0、playback 21/0、gui 20/0（其中 DWM 合成用例为 `[SKIP-ENV]`，环境项）。`evaluatePipelinePlan` 零调用但未删除：P-13 尚未获负责人批准，标注待决 | `A-3_zero_refs.log`、`A-3_tests_shim.log`、`A-3_tests_playback.log`、`A-3_tests_gui.log`、`A-5_build.log` |
| A-4 | 完成 | `git diff -- docs/phase14/12*`；`git diff --numstat -- docs/phase14/11*`；`git status --short` | 12 号四处加注“监督者验收更正”：§1/§6 全量用例 179 运行 / 0 失败（旧稿 180 运行 / 0 失败）；§1/§3 转码数字与 11 号对齐（P-5 双拓扑各 73 编码帧、RIFE 修复 86 编码 / 64 插帧，原记 48 帧源 119 编码 / 94 插帧保留于注中）。11 号 diff 为空，未改写。11 号漏记的 3 个新文件见 §4 | `A-4_reconciliation.log` |
| A-5 | 完成（门禁 PASS；DWM 项为环境项） | 在仓库根目录执行 `build.bat` | exit 0。AuditPrivacy PASS（0 违规 / 216 文件）、AuditSpdx PASS（GPL=122 / MIT=37）、ContractGuard PASS、AuditTypes 34/35、AuditImports PASS（1/1 物理 DLL = kernel32.dll + 1 STL API Set）；全量 **180 运行 / 0 失败**。`gui_preview_viewport_composition_swapchain_live` 在 session 0 无 DWM（`CreateSwapChainForComposition` hr=0x887A0022）以 `[SKIP-ENV]` 通过，**标注为环境项，不代表合成/呈现路径真实验证** | `A-5_build.log` |
| A-6 | 完成 | — | 本报告 | `docs/phase14/17_CineRTX_SuperPower验收修复报告.md` |

**GATE-W7：通过**（A-1 至 A-6 已全部完成；监督者复验与验收结论签发不在执行者范围，保持未勾选）。

### 1.1 变更位置

- A-1：`include/rtx/param_schema.h:160-166`（`kTargetFpsCliOptions`、`isTargetFpsCliValue`、`targetFpsToFpsMode` 声明）；`src/core/param_schema.cpp:510-526`（严格枚举与映射）、`:549-560`（`--target-fps` 帮助显示 `original,60,120`、默认 `60`）；`src/cli/main.cpp:246-256`（解析时严格校验）、`:334-336`（全部参数解析完成后按 `rife_engine` 映射）；`tests/test_param_schema_reflection.cpp:99`（新用例）。
- A-2：`src/cli/main.cpp`（原 :352-353 空分支、:360 孤立注释，另删无引用的 `rtx/rational.h`）。
- A-3：`src/shim/loader/nv_func_tables.h:25-26`；`src/shim/loader/nv_runtime.cpp:53、61-64、79、95、125`；`src/shim/loader/nv_cuda_context.cpp:30`；`src/shim/loader/nv_decoder.cpp:439`；`src/shim/loader/nv_encoder.cpp:693`；`include/rtx/playback_session.h:216-220`；`src/core/playback_session.cpp:59`；`src/core/playback_session_video.cpp:310-312`；`src/core/playback_session_audio.cpp:196`；`src/cli/playback_cli.cpp:103`；`src/gui/workstation_canvas.cpp:1082`；`tests/test_playback_session.cpp`（7 处初始化）；`tests/test_shim.cpp:47、329`。

## 2. 未决项

| 编号 | 事项 | 状态 |
|---|---|---|
| P-13 | `evaluatePipelinePlan`（`include/rtx/hw_transcode.h:176`，零调用）按 A-3 保留，待 P-13 获批准后接入 | 待负责人批准 |
| C ABI | `RtxDecoderConfig::vram_budget_bytes`（`include/shim/rtx_shim_abi.h:239`）为公开 C ABI 字段，当前无消费者；不属 A-3 的 `PlaybackOptions` 死参数，未删除 | 待负责人决定 |
| DWM | session 0 无 DWM：`gui_preview_viewport_composition_swapchain_live` 为 `[SKIP-ENV]` 环境项，需在交互桌面复验 | [OWNER-TEST] |
| 12 号口径 | 转码数字按 A-4 以 11 号记录（73/86）更正；原 119/94 保留在更正注中供复核 | 待监督者确认口径 |

## 3. 阻塞

无。

## 4. 待提交文件

本 Wave 修改：

- 代码：`include/rtx/param_schema.h`、`include/rtx/playback_session.h`、`src/core/param_schema.cpp`、`src/core/playback_session.cpp`、`src/core/playback_session_video.cpp`、`src/core/playback_session_audio.cpp`、`src/cli/main.cpp`、`src/cli/playback_cli.cpp`、`src/gui/workstation_canvas.cpp`、`src/shim/loader/nv_runtime.cpp`、`src/shim/loader/nv_func_tables.h`、`src/shim/loader/nv_cuda_context.cpp`、`src/shim/loader/nv_decoder.cpp`、`src/shim/loader/nv_encoder.cpp`
- 测试：`tests/test_param_schema_reflection.cpp`、`tests/test_playback_session.cpp`、`tests/test_shim.cpp`
- 文档：`docs/phase14/10_CineRTX_SuperPower执行编排文档.md`（Wave 7 勾选）、`docs/phase14/12_CineRTX_SuperPower收尾结论.md`（监督者验收更正）、`docs/phase14/17_CineRTX_SuperPower验收修复报告.md`（新增）

11 号 §8 待提交清单的补充说明（当前索引状态：新文件为 A、rife_bucket 为 R 移动，不是未跟踪文件）：

- `include/rtx/ui_node.h`
- `src/gui/ui_node.cpp`
- `include/shim/rife_bucket.h`（由 `include/rtx/rife_bucket.h` 移入）

不提交：`AGENTS.md`（当前虽已在索引中为新增（A），规则禁止提交，提交时必须排除）、`third_party/ffmpeg` 的 LF/CRLF 噪声、`.vs/build/evidence/`（gitignore）、`webui/state.json` 的运行期改动（如有须还原）。

未执行任何 `git commit`/`git push`（D-f 未授权）。

## 5. 命令与环境

- 增量构建：`bash -c '[REDACTED_TEMP_DIR]/i4_build.bat'`（vcvars64 + `cmake --preset windows-msvc-ninja` + `cmake --build --preset windows-msvc-ninja`）。
- 官方全量门禁：在仓库根目录执行 `build.bat`（完整输出存 `.vs/build/evidence/A-5_build.log`）。
- 单项用例：`.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe --filter <子串>`（每进程一个 filter）。
- 本 Wave 未新增脚本文件；临时辅助脚本只放在 `%TEMP%`。

## 6. 阶段 B 独立复查后的修复（执行者）

复查报告：`STAGE_B_REVIEW.md`（本机 `%TEMP%\opencode\` 与远端 `.vs/build/evidence/`）。问题与修复：

| ID | 级别 | 修复 |
|---|---|---|
| P2-01 | P2 | `--schema-json` 的 `fpsMode.options` 为 JSON/Profile 词表（WebUI 下拉依赖），与 CLI `--target-fps` 的严格字面值集合不同：在 `include/rtx/param_schema.h` 描述符处与 `webui/README.md` 第 13 行明确两套词表（CLI 仅 `original`/`60`/`120`）。 |
| P2-02 | P2 | `gui_job_queue_concurrent_pool_and_vram_retry_gate` 偶发失败（并发时序依赖）：改为确定性同步（首个任务等待第二个 worker 进入后再返回，模拟 OOM 固定落在第二次调用且必有在跑的对端）。连续 10 次单测 + 全量均通过。 |
| P3-01 | P3 | 12 号数字刷新为本次实测：全量 180/0，工作树相对 HEAD 131 文件 +4999/−4896。 |
| P3-02 | P3 | 本文 §4 措辞更正：`rife_bucket` 移动 11 号 §8 已记录，三个文件当前为索引中的 A/R 状态而非未跟踪。 |
| P3-03 | P3 | `tests/test_param_schema_reflection.cpp` 遗留注释改为“--target-fps 解析严格字面值集合”。 |
| P3-04 | P3 | A-2 行的“仅既有 D9025 告警”无证据，改为“A-5 官方日志未见新增告警”。 |
| P3-05 | P3 | §4 的 `AGENTS.md` 说明更正：其当前已在索引中（A），提交时必须排除。 |

修复后全量：**180 运行 / 0 失败**。

## 7 阶段 B 复验注记（2026-12-15，执行者）

- **数字已过期**：本文 §1 A-5 与 §6 的 180 运行、AuditPrivacy 216 文件、AuditSpdx GPL=122 均为 Wave 7 时点值。阶段 B 修复后的最终实测见 12 号 §6：全量 **190 用例 / 0 失败**（最终一轮；此前两轮各 1 次既有 RIFE 顺序相关 GPU 抖动，单独运行通过）、`--filter playback` **22/0**、`--filter gui` **21/0**、AuditPrivacy **219 文件**、AuditSpdx **GPL=126 / MIT=37**、Core SLOC **15420/23000**、AuditTypes **34/35**。
- **索引状态已变**（对应 P3-05/§4）：`AGENTS.md` 当前为**未跟踪**（`??`），不在索引；`webui/server.py` 的删除已入索引（`D`）；`src/web/`、`cmake/GenerateWebAssets.cmake`、`tests/test_webui_server.cpp` 已入索引（`A`）。提交仍受 D-f 约束，本轮未执行任何提交。
- **证据保留**：`.vs\hdr_sample.mp4` 当前存在于工作树（7,981,074 B）；10/11 号“已不在树内”的表述为历史记录，按“不改写历史”保留，仅在此标注与当前树不符。
- [OWNER-TEST] 项与负责人决定（D-e/D-f/D-g/D-h）未改动；13 条 draft locale 政策维持 D-e。