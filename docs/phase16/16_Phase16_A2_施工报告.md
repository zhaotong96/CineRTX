# Phase 16 A2 施工报告（R3：P010 插帧可行性）

- 基线：`a14991b`（tag `phase16-baseline`），工作树除未跟踪的 A1/A2 报告外干净
- 环境：Windows / MSVC（Ninja）/ NVIDIA RTX 5060 Laptop GPU（8123 MiB，sm_120，CUDA 13.5）
- 性质：算法可行性调查 + 最小修复核验；**产品代码零改动**
- 日志目录：`.vs\phase16\`

## 1. 目标

按 R3（TODO P-3i）要求：核对 NVOFA 对 P010 输入的支持、检查 RIFE 路径的位深假设、评估 P010 光流 warp 参考实现可否复用，给出改动面估计；若证据充分且改动可控，实施最小修复（删除 `interp_capable_` 门控与状态文本、接通 10 位插帧），并用现有测试与 `.vs\hdr_sample.mp4` 验证。

| 子项 | 要求 | 本步结果 |
|---|---|---|
| NVOFA 对 P010 | 本地 SDK/头文件与文档核对 | NVOF 原生只收 8 位 YUV/RGB；项目采用“P010→NV12 估流 + 10 位 warp”，已在基线实现并实测通过（附录 A） |
| RIFE 位深假设 | `rife_engine.*`、`src/core/` 中 NV12 假设（file:line） | 全链路 NV12 8 位（附录 B） |
| P010 warp 参考实现 | 22 号报告 §8，可否复用 | 可复用：已是 NVOFA P010 生产路径；对 RIFE 不可直接复用（附录 D） |
| 最小修复 | 门控删除 + 10 位插帧接线 | 门控与状态文本已在 Phase 15 提交 `41344bc` 删除；NVOFA 10 位接线已在基线生效。**无需改动**（附录 A.3、C） |
| RIFE 10 位 | 实现 10 位 NVOFA/RIFE 插帧（负责人决断 B1 A） | **阻塞**：RIFE 前后处理为 NV12 8 位 PTX 内核，本机无 nvcc，PTX 为签入产物（附录 B.3、E） |

## 2. 改动文件列表

无。产品代码、测试、审计脚本、CMake、PTX 均未改动；本报告的 `git status --short` 只含 A1、A2 两份报告（未跟踪）。

本报告与 `.vs\phase16\` 下的日志是唯一产物：

| 路径 | 内容 |
|---|---|
| `docs/phase16/16_Phase16_A2_施工报告.md` | 本报告 |
| `.vs\phase16\A2_build.log` | `.\build.bat` 全量输出（含审计与内置测试） |
| `.vs\phase16\A2_tests_windows-msvc-ninja.log` | 指定测试二进制全量输出 |
| `.vs\phase16\A2_audit_types.log`、`A2_audit_globals.log` | 独立静态审计输出 |
| `.vs\phase16\A2_p010_auto_play.out/.err`、`A2_p010_auto_play_8s.out/.err` | 10 位样本自动挡位播放（3 s / 8 s） |
| `.vs\phase16\A2_p010_nvofa_x4.out/.err` | 10 位样本手动 NVOFA ×4 |
| `.vs\phase16\A2_rife_10bit.out/.err` | 10 位样本手动 RIFE（失败取证） |
| `.vs\phase16\A2_rife_8bit.out/.err` | 8 位样本手动 RIFE（对照） |

## 3. 构建结果

| 命令 | 退出码 | 结果 | 日志 |
|---|---|---|---|
| `.\build.bat`（仓库根，pwsh 直接调用） | 0 | configure + Ninja 构建 + 全部静态审计 + 内置测试通过 | `.vs\phase16\A2_build.log` |

构建期审计（摘自日志）：

```
[AuditPrivacy] PASS: 0 violations across 246 file(s) ([REDACTED_*] compliant).
[ContractGuard] PASS: Protected baseline symbols (lastBlockSad, isPreviewEnabled) intact.
[AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
[AuditGlobals] OK: 118 mutable global(s), all on documented boundary allowlist
[AuditImports] PASS (SINGLE-EXE): 1/1 physical DLL(s) = [kernel32.dll]; 1 STL API Set(s) = [api-ms-win-core-synch-l1-2-0.dll]
```

## 4. 测试结果

| 运行 | 总数 | 失败 | SKIP | 日志 |
|---|---|---|---|---|
| `build.bat` 内置 `rtx_tests.exe`（default 树） | 198 | 0 | 1 | `.vs\phase16\A2_build.log` |
| `.vs\build\cmake\windows-msvc-ninja\rtx_tests.exe`（全量，无过滤） | 198 | 0 | 0 | `.vs\phase16\A2_tests_windows-msvc-ninja.log` |
| `rtx_tests.exe --filter playback_p010`（本步重点） | 2 | 0 | 0 | 输出见附录 C（571 ms） |

- 基线对照 198/0/1：一致。
- SKIP 数为 1（default 树）：`[ SKIPPED ] rife_trt_throughput_dual_engine_gate (2 skip(s))`（headless 主机无 4K RIFE 门控，`RIFE-GATE-SKIP`×2）。SKIP 不计失败，按要求报告。
- 指定测试二进制这一次运行 0 skip，汇总 `198 test(s) run, 0 failed`（与 A1 同口径）。

## 5. AuditTypes / AuditGlobals 结果

独立实跑（`cmake -P`，基线同值，无改动）：

```
-- [AuditTypes] OK: 34/35 named types, all uniquely justified (Wave 12.2 Std-First law)
-- [AuditGlobals] OK: 118 mutable global(s), all on documented boundary allowlist
```

退出码均为 0。日志：`.vs\phase16\A2_audit_types.log`、`.vs\phase16\A2_audit_globals.log`。`build.bat` 内的同名审计结果一致（§3）。

## 6. 未解决问题（含需要负责人裁定的问题）

| 编号 | 问题 | 证据 | 需要谁做什么 |
|---|---|---|---|
| P-3i-1 | **RIFE 10 位插帧未实现，且本机无法实现**：RIFE 前后处理是 NV12 8 位 PTX 内核；10 位需改 `rife_pack.cu` 并重建 `rife_pack.ptx`。本机无 CUDA Toolkit/nvcc，且构建只嵌入已签入 PTX | 附录 B；`where.exe nvcc` 无命中；`C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA` 不存在 | 负责人裁决：在有 CUDA Toolkit 的机器排期，或接受仅 NVOFA |
| P-3i-2 | **折中方案 B**：复用 `rife_pack.ptx` 中已存在但从未接线的 `rtx_p010_guided_interp` 内核（RIFE RGB 引导 + P010 端点合成），无需 nvcc。但它是死代码、混合算法而非纯 RIFE，画质未验证 | `rife_pack.cu:318-386`、`rife_pack.ptx:794`；无绑定/启动（phase14 09 号审计已列为死 kernel） | 负责人裁定是否接受；本步未实施 |
| P-3i-3 | **台账过时**：`interp_capable_` 门控与状态文本“10-bit source: interpolation not applied”已在 `41344bc`（Phase 15）删除；NVOFA 10 位插帧在基线已生效 | 附录 A.3；`git merge-base --is-ancestor 41344bc HEAD` 退出码 0 | 监督者更新 `docs/TODO.md` P-3i 与 `docs/ISSUES.md` ISSUE-028 状态 |
| P-3i-4 | 剩余位深条件判断（`playback_pipeline.cpp:443-445,449-453,620,806`）是 **RIFE 能力守卫**，不是临时门控。在 RIFE 支持 P010 之前删除会让 8 位内核写 P010 缓冲，产生错误输出/越界语义 | 附录 B | 负责人裁定 SPEC §3.3 “不保留按位深判定的临时门控”的解释；我建议保留至 RIFE 10 位实现完成 |
| P-3i-5 | 手动 RIFE + 10 位源时播放器直接无法打开（`create` 返回 fatal），而不是播放中报错。符合 SPEC “RIFE 构建失败为严重错误”，但用户观感需确认 | `.vs\phase16\A2_rife_10bit.err`：`NGX_FAILURE: RIFE bridge build failed (RIFE needs an 8-bit source; )`，退出码 1 | 负责人确认是否可接受 |

## 7. 结论

**部分完成。**

- **门控删除：已完成于基线。** `interp_capable_` 与状态文本在 Phase 15 提交 `41344bc` 中删除（该提交是 HEAD 的祖先）；当前 `src/`、`include/`、`tests/` 无命中，`playback_pipeline.h:107-111` 的 `interpolationFactor` 已与位深无关。
- **10 位 NVOFA 插帧：已完成于基线，本步实测验证。** `.vs\hdr_sample.mp4`（10 位 PQ）自动挡位 8 s：`applied: interp=nvofa`，presented 572 / interpolated 378 / failed 0，measuredFps 69.94（goal 60，4 次窗口均 `holding`，无 ISSUE-028 式误降档）；手动 NVOFA ×4：presented 284 / interpolated 213 / failed 0，measuredFps 95.70。P010 单元测试 2/2 通过。
- **10 位 RIFE 插帧：阻塞。** RIFE 全链路 NV12 8 位，需改 PTX；本机无 nvcc，PTX 是签入产物。8 位 RIFE 对照正常（presented 143 / interpolated 71 / failed 0），10 位手动 RIFE 明确报错。改动面估计见附录 E：方案 A 约 12 文件 / 11 函数（已知可行，唯 PTX 重建阻塞），方案 B 约 10 文件 / 9 函数（无需 nvcc，画质未知，需负责人裁定）。
- 构建与测试：`.\build.bat` 退出码 0；198 测试 0 失败（SKIP 1 或 0，见 §4）；AuditTypes 34/35、AuditGlobals 118 不变。

---

## 附录 A：NVOFA 对 P010 的支持核对

### A.1 官方文档（已联网核对）

来源：NVIDIA Optical Flow SDK 5.0，NVOFA Programming Guide
（`https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html`，2026-12-17 读取）。

原文：“The NVIDIA OFAPI is designed to accept raw video frames (8-bit YUV or RGB format) and output the flow vectors.”

结论：NVOF 接口的输入是 8 位 YUV/RGB，**没有 P010/10 位输入格式**。文档同时说明输入缓冲格式由 `NV_OF_INIT_PARAMS` 的 “Input buffer format” 从 `NV_OF_BUFFER_FORMAT` 中选择。

### A.2 本地 ABI 证据

项目没有 vendor `nvOFApi.h`，只镜像了所用子集：

| 位置 | 证据 |
|---|---|
| `src/shim/ngx_bridge/bridge_exports.cpp:47-48` | 注释：NVIDIA Optical Flow Accelerator C ABI subset (nvOFApi.h)，运行时从 nvofapi64.dll 绑定 |
| `src/shim/ngx_bridge/bridge_exports.cpp:101-110` | `NV_OF_BUFFER_FORMAT`：UNDEFINED、GRAYSCALE8、NV12、ABGR8、SHORT、SHORT2、UINT、UINT8 —— 无 P010 |

### A.3 项目的 P010 方案（已实现，已实测）

NVOFA 只能吃 8 位，因此 CineRTX 的做法是：

1. 把 P010 的高 8 位暂存成 NV12 视图供 NVOFA 估流：`bridge_exports.cpp:1298-1301`（注释）、`:1327-1341`（`launchP010ToNv12` 两次）。
2. NVOFA 输出光流：`bridge_exports.cpp:1370-1375`。
3. 用光流对 10 位 P010 平面做 warp 混合：`bridge_exports.cpp:1376-1381`（`launchNvofWarpP010`）；导出为 `rtx_ngx_bridge_interpolate_p010_ex`（`bridge_exports.cpp:1394-1402`，ABI `include/shim/ngx_bridge_abi.h:303`）。

播放侧接线：`src/core/playback_pipeline.cpp:816-821`（`interpolateFrames` 的 P010 分支）、`:611-619`（`warmBridge`）。

实测（附录 C）：10 位样本插帧计数非零、失败 0；`playback_p010_interpolation_keeps_ten_bits`、`playback_p010_warp_follows_texture` 通过。

## 附录 B：RIFE 路径的位深假设（file:line）

### B.1 引擎与内核

| 位置 | 假设 |
|---|---|
| `src/shim/ngx_bridge/rife_engine.h:76-78` | `interpolate(uint64_t prev_nv12, uint64_t curr_nv12, uint32_t pitch, ..., uint64_t out_nv12, ...)`：接口即 NV12 |
| `src/shim/ngx_bridge/rife_engine.cpp:568-573` | 形状/对齐守卫；`pitch < width_`、`pitch & 1` |
| `src/shim/ngx_bridge/rife_engine.cpp:582` | `total_nv12_bytes = pitch * height_ * 3 / 2`（切镜端点拷贝按 8 位 NV12 字节数） |
| `src/shim/ngx_bridge/rife_engine.cpp:617-622` | 预处理 `launchRifePreprocess`（NV12→NCHW 7ch fp32） |
| `src/shim/ngx_bridge/rife_engine.cpp:690-695` | 后处理 `launchRifePostprocess`（fp32 RGB→NV12） |
| `src/shim/ngx_bridge/rife_pack.cu:87-100` | `rife_nv12_to_nchw_7ch_fp32(const uint8_t* prev_nv12, const uint8_t* curr_nv12, ...)` |
| `src/shim/ngx_bridge/rife_pack.cu:112-146` | 逐字节读取 Y/U/V（`uint8_t`） |
| `src/shim/ngx_bridge/rife_pack.cu:182-192` | `rife_nchw_3ch_fp32_to_nv12(..., uint8_t* dst_nv12, ...)` |
| `src/shim/ngx_bridge/rife_pack.cu:238-269` | 逐字节写 Y/U/V（`uint8_t`） |
| `src/shim/ngx_bridge/rife_pack_runtime.h:25-54` | 预处理/后处理启动参数布局（无位深字段） |

### B.2 Core 侧

| 位置 | 假设 |
|---|---|
| `src/core/playback_pipeline.cpp:165` | `source_10bit_ = info.bit_depth > 8` |
| `src/core/playback_pipeline.cpp:443-445` | 10 位源自动挡位强制 NVOFA（RIFE 起始被置为已切换） |
| `src/core/playback_pipeline.cpp:449-453` | 手动 RIFE + 10 位源 → `fatal_`（“RIFE needs an 8-bit source”） |
| `src/core/playback_pipeline.cpp:620` | `warmBridge`：P010 跳过 RIFE 预热 |
| `src/core/playback_pipeline.cpp:805-812` | `interpolateFrames`：`if (ten_bit) return 1u;`（RIFE 分支） |
| `include/rtx/playback_pipeline.h:143` | 成员注释：“RIFE takes 8-bit NV12 input: 10-bit sources run NVOFA only” |
| `include/rtx/ngx_remaster.h:133-135`、`src/core/ngx_remaster.cpp:416-422` | `interpolateRife` 包装（NV12 指针，无位深参数） |
| `include/shim/ngx_bridge_abi.h:325` | `rtx_ngx_bridge_interpolate_rife` C ABI（NV12） |

### B.3 为什么 10 位 RIFE 本机不可实施

- 构建只嵌入已签入的 PTX：`CMakeLists.txt:302-326` + `cmake/EmbedPtx.cmake`；`.cu` 是参照源（`p010_pack.cu` 头注释同）。
- 本机无 CUDA Toolkit：`where.exe nvcc` 无输出；`C:\Program Files\NVIDIA GPU Computing Toolkit\CUDA` 不存在。
- 因此修改 `rife_pack.cu` 不会影响实际产物；手改 PTX 不属于项目既定流程且风险高，本步不做。
- 另：`rtx_p010_to_nv12`（输入侧转换）已在 `p010_pack_runtime.cpp:314,711,879-887` 存在；但**没有 NV12→P010 的反向内核**（`p010_pack.ptx` 与 `rife_pack.ptx` 的入口清单均无），所以“8 位中间结果直接塞回 P010 缓冲”也不可行。

## 附录 C：实测记录

### C.1 播放（`CineRTX.exe`，headless `--play`）

| # | 命令（仓库根） | 结果 |
|---|---|---|
| C1 | `--play .vs\hdr_sample.mp4 --play-seconds 8 --player-target-fps 60` | exit 0；`applied: vsr=3x truehdr=false interp=nvofa`；presented 572、interpolated 378、failed 0；measuredFps 69.94；4 次 `auto gears ... holding`（goal 60）；日志 `A2_p010_auto_play_8s.*` |
| C2 | 同上，3 s | exit 0；presented 212、interpolated 140、failed 0；measuredFps 72.15；日志 `A2_p010_auto_play.*` |
| C3 | `--play .vs\hdr_sample.mp4 --play-seconds 3 --player-interp nvofa --player-interp-factor 4 --player-target-fps 0 --player-vsr-scale off --player-truehdr off` | exit 0；`applied: interp=nvofa`；presented 284、interpolated 213、failed 0；measuredFps 95.70；日志 `A2_p010_nvofa_x4.*` |
| C4 | `--play .vs\hdr_sample.mp4 --play-seconds 3 --player-interp rife --player-interp-factor 2 --player-target-fps 0` | exit 1；`NGX_FAILURE: RIFE bridge build failed (RIFE needs an 8-bit source; )`；日志 `A2_rife_10bit.*` |
| C5 | `--play .vs\gemini_generated_video_6eaef4a7.mp4 --play-seconds 3 --player-interp rife --player-interp-factor 2 --player-target-fps 0` | exit 0；`applied: interp=rife`；presented 143、interpolated 71、failed 0；日志 `A2_rife_8bit.*` |

说明：C1/C2 中 `requested: interp=off` 是手动参数的原值，自动挡位由 `resolvePlayerGears` 在管线内解析为 NVOFA（`applied` 为准）。

### C.2 P010 单元测试

```
[ RUN      ] playback_p010_interpolation_keeps_ten_bits
[       OK ] playback_p010_interpolation_keeps_ten_bits
[ RUN      ] playback_p010_warp_follows_texture
[p010-warp] alpha=0 matches prev: 1
[p010-warp] alpha=1 matches curr: 1
[p010-warp] block-SAD scene-cut=0
[p010-warp] MAE vs true intermediate: warp=0.000 crossfade=17.971
[       OK ] playback_p010_warp_follows_texture
[==========] 2 test(s) run, 0 failed (571 ms)
```

未实测项：真实 4K P010 输出质量（主观）；NVOFA P010 的长期稳定性（soak）。

## 附录 D：P010 光流 warp 参考实现复用评估

22 号报告 §8 的“P010 光流局部 warp 参考版本”（主观 65/100，已知运动物体周围局部液化、饱和度下降）：

| 问题 | 结论 | 证据 |
|---|---|---|
| 现在在哪里 | 活的实现是 `p010_pack_runtime.cpp` 内联 PTX `rtx_nvof_warp_p010`；22 号 R3 删除了 `p010_pack.cu` 中的死副本，保留单一源 | `p010_pack_runtime.cpp:376-421,702-713,907-926`；22 号 §4 R3 |
| 可否复用 | **可以，且已经复用**：它是 NVOFA P010 生产路径的 warp 阶段（`bridge_exports.cpp:1376-1381`），由 C.2 的测试覆盖 | 同上 |
| 对 RIFE 可否复用 | **不可直接复用**：RIFE 输出合成帧而非光流场，没有可 warp 的 flow/cost。唯一与 RIFE 兼容的 P010 输出内核是 `rife_pack.ptx` 中的 `rtx_p010_guided_interp`（`rife_pack.cu:318-386`），但它从未接线、画质未知 | `rife_pack.ptx:794`；无绑定/启动 |

## 附录 E：改动面估计（RIFE 10 位）

### 方案 A：真正的 10 位 RIFE（首选；PTX 重建阻塞）

| # | 文件 | 函数/符号 | 改动 |
|---|---|---|---|
| 1 | `src/shim/ngx_bridge/rife_pack.cu` | `rife_nv12_to_nchw_7ch_fp32`（87-180） | 增加 P010 读取（16 位容器，10 位值） |
| 2 | `src/shim/ngx_bridge/rife_pack.cu` | `rife_nchw_3ch_fp32_to_nv12`（182-270） | 增加 P010 写出 |
| 3 | `src/shim/ngx_bridge/rife_pack.ptx` | 全部 | 由 1/2 重新生成（**阻塞：无 nvcc**） |
| 4 | `src/shim/ngx_bridge/rife_pack_runtime.h/.cpp` | `launchRifePreprocess`、`launchRifePostprocess` | 位深参数 |
| 5 | `src/shim/ngx_bridge/rife_engine.h/.cpp` | `RifeEngine::interpolate`（568-700） | 接受 P010 指针/位深 |
| 6 | `src/shim/ngx_bridge/bridge_exports.cpp` | `rtx_ngx_bridge_interpolate_rife`（1450 起） | P010 分支 |
| 7 | `include/shim/ngx_bridge_abi.h` | `rtx_ngx_bridge_interpolate_rife`（325） | 签名或新导出 |
| 8 | `include/rtx/ngx_remaster.h`、`src/core/ngx_remaster.cpp` | `interpolateRife`（133-135 / 416-422） | 位深参数 |
| 9 | `src/core/playback_pipeline.cpp` | `applyRequest`（443-453）、`warmBridge`（620）、`interpolateFrames`（805-812） | 删除 RIFE 位深门控 |
| 10 | `tests/test_playback_session.cpp` | 新用例 | P010 RIFE 精度/端点 |

**规模：12 个文件、11 个函数**（含 2 个头文件的声明与 1 个新测试）。

| 分类 | 内容 |
|---|---|
| 已知可行 | ABI/包装/管线接线；P010→NV12 输入暂存（现有 `rtx_p010_to_nv12`）；推理本身（模型吃 float RGB，与位深无关）；桥级单元测试 |
| 未知/阻塞 | PTX 重建（无 nvcc）；10 位输出的画质与性能；TensorRT 引擎在同尺寸下复用（预期可行，未实测） |

### 方案 B：复用已存在的 `rtx_p010_guided_interp`（无需 nvcc；非纯 RIFE）

| # | 文件 | 函数/符号 | 改动 |
|---|---|---|---|
| 1 | `src/shim/ngx_bridge/rife_pack_runtime.h/.cpp` | 新增 `launchP010GuidedInterp` + 内核绑定 | 绑定已存在于 PTX 的内核 |
| 2 | `src/shim/ngx_bridge/rife_engine.h/.cpp` | 新增 P010 引导插值方法 | 预处理用 NV12 暂存，推理后走引导内核而非 NV12 后处理 |
| 3 | `src/shim/ngx_bridge/bridge_exports.cpp` | `interpolate_rife` P010 分支或新导出 | 暂存 P010→NV12（现有内核） |
| 4 | `include/shim/ngx_bridge_abi.h`、`include/rtx/ngx_remaster.h`、`src/core/ngx_remaster.cpp` | ABI/包装 | 接线 |
| 5 | `src/core/playback_pipeline.cpp` | `interpolateFrames`、`warmBridge` | 10 位走新路径 |
| 6 | `tests/test_playback_session.cpp` | 新用例 | 画质判据未知 |

**规模：10 个文件、9 个函数。**

| 分类 | 内容 |
|---|---|
| 已知可行 | 内核已在 `rife_pack.ptx:794`；绑定/启动可照现有 launcher 模式；P010→NV12 暂存已有 |
| 未知 | 画质（50% 端点混合 + 50% RIFE 亮度引导，最近邻采样；不是纯 RIFE 合成）；性能；是否满足负责人对“10 位 RIFE”的定义；该内核从未被验证 |

**建议**：方案 A 在有 CUDA Toolkit 的机器上排期；方案 B 仅在负责人明确接受混合算法时再考虑。本步不实施任何方案。
