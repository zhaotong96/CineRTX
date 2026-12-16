# CineRTX Phase 14 返工交付报告（22）

## 0. 元信息

| 项 | 内容 |
|---|---|
| 执行者 | 子代理 A（执行者） |
| 日期 | 2026-12-15 |
| 工作目录 | `<repo>`（Windows x64，pwsh） |
| 代码基线 | `wip/debug-artifacts`，HEAD `a38a7f5`，开工时工作区干净 |
| 构建入口 | `build.bat`（MSVC + Ninja，preset `windows-msvc-ninja`） |
| git 使用 | 仅 `status`、`log`、`diff`、`show`、`ls-files --eol` 等只读命令；**未执行任何 git 写操作** |
| 依据 | 21 号（执行指令）、20 号（审查依据） |

## 1. 门禁总览

| 门禁 | 结论 | 证据位置 |
|---|---|---|
| G-R0 | **FAIL** | §4 R0：`docs/TODO.md` 相对 `8df421fe` 多出 G-6/G-7 两行（提交 `fe2ce1b`），本次未修改规则文档 |
| G-R1 | **PASS** | §4 R1：34 处 `(void)` 全部有类别与处理；23 处类别 A 全部检查返回值（其中 3 处随 R2 删除） |
| G-R2 | **PASS** | §4 R2：NVOFA 切镜判定残留为 0；`build.bat` 退出码 0 |
| G-R3 | **PASS** | §4 R3：`.cu/.ptx` 无 `rtx_nvof_warp` 残留；构建 0；P010 两用例通过；删除前后哈希一致 |
| G-R4 | **PASS** | §4 R4：两次 `build.bat` 均退出 0，无 `unused-function` 告警 |
| G-R5 | **PASS** | §4 R5：引擎名与 `rife_bucket.h` 一致；`build.bat` 重跑退出 0 |
| G-R6 | **PASS** | §4 R6：新用例通过；官方门禁 AuditPrivacy/AuditSpdx/ContractGuard/AuditTypes/AuditImports 全 PASS；最终全量 191/0 |
| G-R7 | **PASS（证据齐全）** | §4 R7：A-1/A-2/A-3/A-5/A-6 复验通过；**A-4 复验失败**（注记已被后续文档更新覆盖） |

### 1.1 构建与测试计数（实际数字，不沿用旧文档）

| 构建 | 结果 | 测试计数 |
|---|---|---|
| R2 | exit 0 | 190 运行 / 0 失败 |
| R3（含临时哈希代码） | exit 0 | 191 运行 / 0 失败 |
| R4 第 1 次 | exit 0 | 191 运行 / 0 失败 |
| R4 第 2 次 | exit 0 | 191 运行 / 0 失败 |
| R5 第 1 次 | exit 1 | 191 运行 / **1 失败**（既有抖动用例 `playback_gear_change_rebuilds_under_hold`） |
| R5 第 2 次（最终） | **exit 0** | **191 运行 / 0 失败** |

> 抖动用例说明见 §6.5。最终门禁以最后一次实际构建（exit 0，191/0）为准，中间的失败记录原样保留。

## 2. 改动文件清单

| 文件 | 对应项 | 说明 |
|---|---|---|
| `src/shim/ngx_bridge/bridge_exports.cpp` | R1、R2 | 错误返回值检查；删除 Bridge 侧切镜状态与判定，只保留 block-SAD 原始输出 |
| `include/shim/ngx_bridge_abi.h` | R2 | 删除 `rtx_ngx_bridge_consume_nvof_scene_cut` 声明，更新注释 |
| `include/rtx/ngx_remaster.h` | R2 | 删除 `consumeNvofSceneCut` 包装与函数指针成员 |
| `src/core/ngx_remaster.cpp` | R2 | 删除符号绑定与包装实现 |
| `src/core/hw_transcode_stages.cpp` | R2 | 仅由 `ShotGroupSegmenter` 决策；切镜时输出端点帧 |
| `src/core/playback_pipeline.cpp` | R2 | 删除第二套 Bridge 切镜决策 |
| `cmake/ContractGuard.cmake` | R2 | 受保护符号由已删除的 `consumeNvofSceneCut` 改为 `lastBlockSad`（见 §5.2） |
| `src/shim/ngx_bridge/p010_pack.cu` | R3 | 删除第 523–668 行 NVOF warp 死副本；修正第 9–11 行头注释 |
| `src/shim/ngx_bridge/p010_pack.ptx` | R3 | 删除第 3135–3607 行两个 NVOF warp 入口（`.visible .entry` 6→4） |
| `tests/test_playback_session.cpp` | R6 | 新增 GPU 门控用例 `playback_p010_warp_follows_texture` |
| `docs/phase14/21_CineRTX_Phase14_返工执行文档.md` | 额外 | 绝对用户路径清洗为相对路径（AuditPrivacy 阻塞，见 §5.1） |
| `docs/phase14/22_Phase14返工交付报告.md` | 交付物 | 本报告（新增） |

未改动：`docs/SPEC.md`、`docs/TODO.md`、`docs/ISSUES.md`、`src/shim/ngx_bridge/p010_pack_runtime.cpp`、RIFE 模型/推理/选择逻辑、`include/rtx/shot_segmenter.h`。

## 3. 初始状态核对

```text
$ git --no-pager status -sb
## wip/debug-artifacts...origin/wip/debug-artifacts [ahead 5]
```

退出码 0；只有分支行，无 `M`/`??`/`A`/`D` 文件行。与 21 号 §0.1 的要求一致。

## 4. 逐项记录

### R0 规则文档核对（只读）

| 项 | 内容 |
|---|---|
| 改动文件 | 无（禁止修改） |
| 命令 | `git --no-pager diff 8df421fe -- docs/SPEC.md docs/TODO.md docs/ISSUES.md` |
| 退出码 | 0（diff 自身成功） |
| 关键输出 | `docs/TODO.md` 相对基线多出两行：G-6（nvcc 评估）、G-7（光流杂色块复盘）。`git --no-pager diff --stat`：`docs/TODO.md | 2 ++`。`git log -- docs/TODO.md` 显示来源提交 `fe2ce1b docs(phase14): option C for P010 warp single source; record TODO G-6/G-7` |
| 结论 | **G-R0 FAIL**：输出非空。三份规则文档本次未被我修改。该差异是监督者后续提交造成的文档状态，与 21 号“规则文档已恢复”的前提不一致，请监督者裁决。 |

### R1 错误可见性

| 项 | 内容 |
|---|---|
| 改动文件 | `src/shim/ngx_bridge/bridge_exports.cpp` |
| 命令 | `grep -n "(void)" src/shim/ngx_bridge/bridge_exports.cpp` |
| 退出码 | 0 |
| 关键输出 | 初始命中 34 行；返工后同一文件剩 11 处，全部为类别 B 或非返回值（参数列表） |
| 结论 | **G-R1 PASS**：34 处逐条分类；类别 A 的 23 处全部改为检查返回值并返回 `RtxResult` 错误码（其中 3 处位于 R2 删除的切镜复制分支，随该分支删除）。 |

逐处分类（行号为 R1 开工时的原始行号）：

| 行号 | 所在函数 | 被忽略的返回值 | 类别 | 处理 |
|---|---|---|---|---|
| 286 | `~RtxNgxBridge` | `ngx->flush()`（NGX 调用） | B | 保留；注释：析构无法传播错误，NGX 上下文随即销毁 |
| 292 | `~RtxNgxBridge` | `interop->free_device()`（P010 ring） | B | 保留；注释：拆除清理，失败仅泄漏，进程退出回收 |
| 295 | `~RtxNgxBridge` | `interop->free_device()`（stats/upload/interp/block-SAD） | B | 同上 |
| 298 | `~RtxNgxBridge` | `interop->free_device()`（interp slot） | B | 同上 |
| 410 | `nvofInit` | `nvOFSetIOCudaStreams()`（NVOF 调用） | A | 已检查；失败设 error、`nvofRelease`、返回 false |
| 432 | `nvofInit::allocBuf` | `nvOFGPUBufferGetStrideInfo()`（NVOF 调用） | A | 已检查；失败设 error、返回 false |
| 496 | `nvofExecute::copyNv12` | `memcpy2DAsync()`（CUDA 拷贝，Y） | A | 已检查；lambda 改为返回 bool，失败返回 false |
| 500 | `nvofExecute::copyNv12` | `memcpy2DAsync()`（CUDA 拷贝，UV） | A | 同上 |
| 514 | `nvofRun` | 参数 `stream`（未使用） | B | 保留；注释：NVOFA 在 `nvofInit` 绑定的流上执行 |
| 633 | `ensureRemasterResources` | `interop.free_device()`（分配失败清理） | B | 保留；注释：真正的错误是分配失败，free 失败仅泄漏 |
| 703 | `ensureInterpBuffer` | `interop->free_device()`（重分配） | B | 保留；注释：旧缓冲被替换，free 失败仅泄漏 |
| 717 | `ensureInterpBuffer` | `memsetD32Async()`（CUDA） | A | 已检查；失败设 `impl->error`、返回 false |
| 726 | `ensureInterpSlot` | `interop->free_device()`（重分配） | B | 保留；注释同 703 |
| 738 | `ensureInterpSlot` | `memsetD32Async()`（CUDA） | A | 已检查；失败设 `impl->error`、返回 false |
| 829 | `rtx_ngx_bridge_abi_version` | 无（`(void)` 是参数列表） | N/A | 非忽略返回值，不改 |
| 842 | `rtx_ngx_bridge_remaster` | 参数 `stats`（可选出参，函数末尾非空时写回） | B | 保留；注释说明无值被忽略 |
| 1099 | `rtx_ngx_bridge_upload_frame` | `interop.free_device()`（重分配） | B | 保留；注释：失败仅泄漏 |
| 1179 | `interpolateNv12Bridge` | `memAlloc()`（CUDA 内存分配） | A | 已检查；失败设 error、返回 `RTX_ERR_OUT_OF_MEMORY` |
| 1183 | `interpolateNv12Bridge` | `memsetD32Async()`（CUDA） | A | 已检查；失败设 error、返回 `RTX_ERR_INTERNAL` |
| 1184 | `interpolateNv12Bridge` | `launchEvalBlockSad8x8()`（内核启动） | A | 已检查；同上 |
| 1187 | `interpolateNv12Bridge` | `stream_synchronize()`（同步） | A | 已检查；同上 |
| 1198 | `interpolateNv12Bridge` | `memcpyDtoDAsync()`（端点复制） | A | 已检查；失败设 error、返回 `RTX_ERR_INTERNAL` |
| 1199 | `interpolateNv12Bridge` | `stream_synchronize()`（端点复制后） | A | 已检查；同上 |
| 1218 | `interpolateNv12Bridge` | `stream_synchronize()`（warp 后） | A | 已检查；失败返回 `RTX_ERR_INTERNAL` |
| 1298 | `interpolateP010Bridge` | `memAlloc()`（CUDA 内存分配） | A | 已检查；返回 `RTX_ERR_OUT_OF_MEMORY` |
| 1301 | `interpolateP010Bridge` | `memsetD32Async()`（CUDA） | A | 已检查；返回 `RTX_ERR_INTERNAL` |
| 1302 | `interpolateP010Bridge` | `launchEvalBlockSad8x8()`（内核启动） | A | 已检查；同上 |
| 1305 | `interpolateP010Bridge` | `stream_synchronize()`（同步） | A | 已检查；同上 |
| 1317 | `interpolateP010Bridge` | `memcpyDtoDAsync()`（切镜端点 Y） | A | 该切镜分支已由 R2 删除，调用不复存在 |
| 1318 | `interpolateP010Bridge` | `memcpyDtoDAsync()`（切镜端点 UV） | A | 同上 |
| 1319 | `interpolateP010Bridge` | `stream_synchronize()`（切镜端点后） | A | 同上 |
| 1342 | `interpolateP010Bridge` | `stream_synchronize()`（warp 后） | A | 已检查；失败返回 `RTX_ERR_INTERNAL` |
| 1437 | `rtx_ngx_bridge_interpolate_rife` | `stream_synchronize()`（RIFE 后） | A | 已检查；失败返回 `RTX_ERR_INTERNAL` |
| 1492 | `rtx_ngx_bridge_playback_pack` | `stream_synchronize()`（重建 ring 前） | A | 已检查；失败返回 `RTX_ERR_INTERNAL` |

### R2 切镜判定单一所有者

| 项 | 内容 |
|---|---|
| 改动文件 | `bridge_exports.cpp`、`ngx_bridge_abi.h`、`ngx_remaster.h`、`ngx_remaster.cpp`、`hw_transcode_stages.cpp`、`playback_pipeline.cpp`、`cmake/ContractGuard.cmake` |
| 命令 1 | `grep -rn "nvof_ema_motion\|evalBlockSadSceneCut\|consumeNvofSceneCut" src include tests` |
| 退出码 1 | 0（仍有命中） |
| 关键输出 1 | 仅剩 RIFE 自有路径：`rife_engine.cpp:642`、`rife_pack_runtime.h:64`（共享 SAD 辅助函数）、`tests/test_rife.cpp:201/203/206/208`。`nvof_ema_motion` 与 `consumeNvofSceneCut` 命中为 **0** |
| 命令 2 | `build.bat` |
| 退出码 2 | 0 |
| 关键输出 2 | 190 运行 / 0 失败；AuditPrivacy、AuditSpdx、ContractGuard、AuditTypes、AuditImports 全 PASS |
| 结论 | **G-R2 PASS**：NVOFA 侧第二套切镜判定已完全删除；`ShotGroupSegmenter` 是唯一决策者。RIFE 的 `evalBlockSadSceneCut`/EMA 属于 RIFE 独立状态，21 号 §3 明令不得改动 RIFE 选择逻辑，保留 |

实现要点：
- 删除 `nvof_ema_motion`、`last_nvof_scene_cut` 成员与 `rtx_ngx_bridge_consume_nvof_scene_cut` 导出、加载器包装和绑定。
- Bridge 只计算并发布 64 个 8×8 block-SAD（`last_block_sad`），不再判定切镜。
- Core 在 `hw_transcode_stages.cpp` 中按 `evaluateShot()` 的决策直接输出最近端点帧并重置时域状态；`playback_pipeline.cpp` 同样只保留 Core 决策。
- `cmake/ContractGuard.cmake` 的受保护符号由已删除的 `consumeNvofSceneCut` 改为 `lastBlockSad`，避免门禁检查一个不存在的契约（见 §5.2）。

### R3 P010 warp 单一源

执行顺序：先完成 R6 第 2 步（新用例），再做本节。

| 项 | 内容 |
|---|---|
| 改动文件 | `src/shim/ngx_bridge/p010_pack.cu`、`src/shim/ngx_bridge/p010_pack.ptx` |
| 基线哈希（两次独立运行，相同） | `baseline_y.bin` = `157C848E76185918663B1AC8EE868320A8F0E3F47F1F42BB8C58DC4488BDB6A9`；`baseline_uv.bin` = `7266DD9154A04F151610FD77EA8B6C24B90A2D6CA63E0A7D1D4A7DA469235524` |
| 删除后哈希 | 与基线**逐字节一致**（同两个 SHA256） |
| 命令 | `grep -n "sampleNv12Y\|rtx_nvof_warp" src/shim/ngx_bridge/p010_pack.cu` → 命中全部 ≥527（>523），退出码 0 |
| 命令 | `grep -rn "rtx_nvof_warp" src tests` → 仅 `p010_pack_runtime.cpp` |
| 命令 | `grep -rn "gen_p010_ptx" src tests cmake CMakeLists.txt` → 无输出，退出码 1 |
| 命令 | `grep -c ".visible .entry" p010_pack.ptx`：删除前 6，删除后 4 |
| 命令 | `build.bat`（含临时哈希代码） |
| 退出码 | 0 |
| 关键输出 | 191 运行 / 0 失败；`playback_p010_interpolation_keeps_ten_bits` OK；`playback_p010_warp_follows_texture` OK |
| 结论 | **G-R3 PASS** |

细节：
- `p010_pack.cu`：668 → 522 行（删除 523–668：`// ---` 注释块、`sampleNv12Y`、`rtx_nvof_warp_nv12`、`rtx_nvof_warp_p010`）。剩余 `__device__` 辅助函数全部仍有引用。
- `p010_pack.cu` 头注释第 9–11 行改为：“This file is reference source only: the build does not compile it; the checked-in p010_pack.ptx is what ships and runs.”
- `p010_pack.ptx`：3813 → 3340 行（删除 3135–3607），第 3135 行现为 `// .globl rtx_yuv_to_rgb10_buf`。
- 行尾保持：删除用按行字节级处理，未做全文件行尾转换（工作区仍为 CRLF）。
- 哈希取证方式说明（见 §5.3）：Bridge ABI 没有原始 P010 的 D2H 通道，哈希取自经 `playbackPack` + `downloadPreview` 得到的 R10G10B10A2 打包字节；它是 out_y/out_uv 的确定性变换，两次独立运行一致，删除前后也一致。

### R4 CMake 与编译告警

| 项 | 内容 |
|---|---|
| 改动文件 | `CMakeLists.txt` |
| 改动 | 删除两处 `execute_process` PTX 头生成块（原 255–275 行）；删除三处 `-Wno-unused-function`（原 106、208、233 行）；保留 `add_custom_command(OUTPUT)` |
| 命令 1 | `build.bat`（第 1 次） |
| 退出码 1 | 0 |
| 关键输出 1 | 191 运行 / 0 失败；构建日志 `[N/..] Generating p010_pack_ptx.h in build tree (native CMake)` 表明 add_custom_command 仍在工作；无 `unused-function`/C4505 告警 |
| 命令 2 | `build.bat`（第 2 次，21 号步骤 4） |
| 退出码 2 | 0 |
| 关键输出 2 | 191 运行 / 0 失败 |
| 结论 | **G-R4 PASS**。本机为 MSVC，被删的抑制项位于非 MSVC 分支，因此没有出现新的 unused-function 告警，也就没有需要删除的死函数 |

### R5 RIFE 命名

| 项 | 内容 |
|---|---|
| 改动文件 | `CMakeLists.txt`、`cmake/EnsureRifeEngine.cmake`、`tests/test_rife_scale05.cpp` |
| 命名来源 | `include/shim/rife_bucket.h`：Ultra=`rife_v4.25_ultra.engine`、Wide=`rife_v4.25_wide.engine`、Square=`rife_v4.25_square.engine`、Tall=`rife_v4.25_tall.engine` |
| 改动 | `CMakeLists.txt` 两处 foreach 列表改为 ultra/wide/square/tall（保留遗留默认 `rife_v4.25.engine`，运行时仍会回退到它）；`EnsureRifeEngine.cmake` 头注释同步；`test_rife_scale05.cpp` 变量改名为 `wide_path`/`tall_path`/`wide_bytes`/`tall_bytes`，基准标签改为 `Wide-4K`/`Tall-4K` |
| 命令 | `grep -n "landscape\|portrait" CMakeLists.txt cmake/EnsureRifeEngine.cmake tests/test_rife_scale05.cpp include/shim/rife_bucket.h` |
| 关键输出 | 仅剩 `rife_bucket.h:18` 与 `:20` 的注释（描述画幅比，不是引擎名）。三个被改文件中为 0 |
| 命令 | `build.bat` |
| 退出码 | 第 1 次 1（既有抖动用例失败）；第 2 次 **0** |
| 关键输出 | 第 2 次：191 运行 / 0 失败；`[RIFE-GATE-SKIP] ... (Wide-4K)`、`(Tall-4K)` 表明新标签生效 |
| 结论 | **G-R5 PASS**（以第 2 次构建为准；第 1 次失败与命名改动无关，见 §6.5） |

### R6 测试与计数

| 项 | 内容 |
|---|---|
| 改动文件 | `tests/test_playback_session.cpp` |
| 保留用例 | `playback_p010_interpolation_keeps_ten_bits` 未删除、未替换 |
| 新增用例 | `playback_p010_warp_follows_texture`（紧随其后） |
| 用例设计 | 64×64 P010；Y 为确定性非周期纹理（多组不可通约正弦叠加 + 高频扰动），UV 为中性 512；`curr(x,y)=prev(x-4,y)`，左边界复制；经 `NgxRemasterBridge::interpolateP010Ex` 调用，`temporal_hints=0`、`scene_max_sample_val=255` |
| 断言 | ① `lastBlockSad` 返回 `RTX_OK`，且 Core `evaluateShot` 对同一 SAD 不判切镜；② α=0 输出与 prev 逐像素相等；③ α=1 输出与 curr 逐像素相等；④ α=0.5 时距边界 ≥8 像素区域，warp 与真实中间帧（prev 右移 2）的 MAE 小于交叉淡化与同一中间帧的 MAE |
| 实际输出 | `[p010-warp] alpha=0 matches prev: 1`；`alpha=1 matches curr: 1`；`block-SAD scene-cut=0`；`MAE vs true intermediate: warp=0.000 crossfade=17.971`；`[ OK ] playback_p010_warp_follows_texture` |
| 命令 | `build.bat` |
| 退出码 | 最终 0 |
| 测试计数 | **191 运行 / 0 失败**（最终构建；此前有 2 次构建因 §6.5 的既有抖动为 191/1） |
| 官方门禁 | AuditPrivacy PASS、AuditSpdx PASS、ContractGuard PASS、AuditTypes OK 34/35、AuditImports PASS。输出位置：`build.bat` 的输出开头（构建日志 `.vs\*.log` 第 3–9 行左右）以及构建后段 |
| 结论 | **G-R6 PASS** |

与 21 号的偏差：
- 21 号要求断言 `consumeNvofSceneCut` 必须为 0，但 R2 已按 21 号要求删除该接口。改为等价的 Core 断言：`lastBlockSad` 必须成功，且 `evaluateShot` 不得判定切镜；若判定切镜则用例失败。
- 遮挡分支（cost > 140）无法经公开接口触发：**未验证：无注入接口**。未新增专用导出或注入接口。

### R7 doc 10 Wave 7 复验（A-1 至 A-6）

| 项 | 命令 | 退出码 / 关键输出 | 结论 |
|---|---|---|---|
| A-1 | `CineRTX.exe --target-fps <v> --help`（逐个 v，`Start-Process -Wait`） | 45/24/30 → exit 2，stderr：`error: invalid frame rate for --target-fps: 45`；60/120/original → exit 0 | **PASS** |
| A-2 | `grep -n "target_fps_set && target_fps.num" src/cli/main.cpp` | 无匹配（exit 1）；空分支与孤立注释均不存在 | **PASS** |
| A-3 | `grep -rn "fallback_name" src include tests`；`grep -rn "vram_budget" ...`；`grep -rn "evaluatePipelinePlan" ...` | `fallback_name` 0 命中；`vram_budget` 仅剩真实字段 `vram_budget_bytes`（无 `(void)` 占位）；`evaluatePipelinePlan` 现有生产调用 `hw_transcode_stages.cpp:204`、`workstation_canvas.cpp:600`，不再是死抽象 | **PASS** |
| A-4 | `grep -n "监督者验收更正\|179" docs/phase14/12_*.md`；`git log --oneline -- "docs/phase14/12_*"` | 无匹配（exit 1）；当前 12 号第 14 行为“190 用例 / 0 失败”；第 82 行注明旧快照已被取代；git log 仅 `fb4d9e4` 一个快照提交。报告 17 第 16 行记录了当时的 A-4 完成证据 | **FAIL / 未验证**：注记已被后续 Phase B 文档更新覆盖，无法在当前树复验“179/0 + 监督者验收更正”；不改写 11/12 号 |
| A-5 | `build.bat` | exit 0；191/0；AuditPrivacy/AuditSpdx/ContractGuard/AuditTypes/AuditImports PASS | **PASS** |
| A-6 | 检查 `docs/phase14/17_CineRTX_SuperPower验收修复报告.md` | 文件存在；第 51–53 行列出 `ui_node.h`、`ui_node.cpp`、`rife_bucket.h` | **PASS** |

G-R7：A-1 至 A-6 每项都有实际命令与结果，证据齐全；其中 A-4 的复验结果为失败。

## 5. 偏离与额外必要改动

### 5.1 21 号文档的绝对路径清洗（AuditPrivacy 阻塞）

首次 `build.bat` 在 AuditPrivacy 处失败，退出码 1：21 号文档自身含 43 处绝对用户路径（Windows 用户目录与 POSIX home 形式），而 AuditPrivacy 递归扫描 `docs/*.md`。这是与代码无关的预先存在阻塞。

处理：把 21 号中指向仓库的绝对用户目录前缀（正斜杠形式，24 处）替换为空（链接变为相对路径），把反斜杠形式的仓库绝对路径（1 处）替换为 `<repo>`。**未改动任何指令、决策或禁止项语义。** 之后 `cmake -P cmake/AuditPrivacy.cmake` 输出 `PASS: 0 violations across 223 file(s)`。

### 5.2 ContractGuard 受保护符号更新

21 号 R2 要求删除 `consumeNvofSceneCut`，而 `cmake/ContractGuard.cmake` 当时强制要求该签名存在，导致构建中止。按 R2 步骤 4“接口有变化时直接修改所有调用方”的精神，把受保护符号改为新的契约输入 `lastBlockSad`（Core 侧切镜判定的唯一数据来源）。这不是放宽门禁，而是让门禁保护现行契约。

### 5.3 哈希取证方式

Bridge ABI 没有提供任意设备指针的 D2H 读取；唯一通道是 `playbackPack` + `downloadPreview`。因此 R3 的“原始字节”实际是打包后的 R10G10B10A2 字节。打包是确定性变换：同一输入两次独立运行哈希一致，删除死副本前后也一致。结论仍成立，但不能声称是原始 P010 平面的逐字节比较。

### 5.4 R6 用例与 R2 的接口冲突

见 §4 R6：`consumeNvofSceneCut` 已删除，断言改为 Core 侧不判切镜。

### 5.5 既有抖动用例

`playback_gear_change_rebuilds_under_hold`（`tests/test_playback_session.cpp:473`）在多次全量运行中出现 `holds.load() == expect_holds (actual 4, expected 5)`；单独复跑有时通过、有时失败。该用例与本轮改动没有共享状态，新增用例在其之后运行。该用例未修改。影响：R5 第 1 次构建与 R6 的两次中间构建退出码为 1；最终构建为 191/0。

## 6. 未验证、失败与需监督者裁决项汇总

| 编号 | 状态 | 原因与证据 |
|---|---|---|
| G-R0 | **FAIL** | `docs/TODO.md` 相对 `8df421fe` 多 G-6/G-7 两行（提交 `fe2ce1b`）。规则文档禁止修改，需监督者裁决基线口径 |
| R7 A-4 | **FAIL / 未验证** | “监督者验收更正”注记已被后续文档更新覆盖；当前 12 号为 190/0 |
| R6 遮挡分支 | **未验证** | 无法经公开接口注入 cost > 140；未新增注入接口 |
| R3 原始 P010 哈希 | **受限验证** | ABI 无原始 P010 D2H；以打包字节替代（§5.3） |
| 抖动用例 | 已记录 | §5.5；最终构建通过 |
| 21 号文档 | 已修改 | 仅路径清洗（§5.1） |

## 7. 仓库最终状态

- 未执行任何 git 写操作（无 add/commit/checkout/restore/reset/stash/clean/branch/merge/rebase/pull/fetch/push/worktree）。
- 工作区改动见 §2；本报告为新增未跟踪文件。
- 最终 `build.bat`：退出码 0，`rtx_tests.exe` 191 运行 / 0 失败。

## 8. 特殊思路参考版本（P010 光流 warp）

- **定位**：全新的 P010 光流局部 warp 思路，区别于原全画面重影的光流插帧；作为算法参考保留，不作为默认插帧路径。
- **主观评价（负责人，实测转码与播放）**：约 65/100。旧光流插帧约 70，RIFE 约 95。
- **已知问题**：运动物体（如手部）周围局部液化与液滴感；截图中出现偏灰/饱和度下降。
- **灰/饱和度对比**：同一样本 `gemini_generated_video_6eaef4a7.mp4`，60fps 输出下 `main@8df421fe` 的 SATAVG 为 29.4，当前分支为 29.9，几乎一致；不是本轮回归。两者输出均保留 BT.2020 / PQ 色彩标签。
- **后续优化方向**：若重启此路线，先从 warp 的光流场平滑与遮挡处理入手，并以同一样本对比饱和度。nvcc 与 PTX 质量的评估见 TODO G-6，根因复盘见 TODO G-7。
