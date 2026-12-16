# CineRTX Phase 14 返工执行文档（21）

依据：[20 号深度代码审查报告](./20_CineRTX%20Phase%2014%20深度代码审查报告.md) 中经监督者核实成立的条目。本文档只规定"做什么、不做什么、如何验收"，设计细节以 14–16 号设计为准（14–16 为后续实施设计，不在本返工范围）。

## 0. 基线与规则（先读）

| 项 | 规定 |
|---|---|
| 代码基线 | 分支 `wip/debug-artifacts` 当前 HEAD（`a38a7f5`）。规则文档已恢复（R0 由监督者完成）。`73ad302` 是未验收的执行者版本，只用于对照 |
| 工作位置 | 监督者主仓库 `<repo>`，已切换到 `wip/debug-artifacts`，工作区干净。你直接在此目录修改文件 |
| 你可以用的 git | 只读命令：`git --no-pager status`、`git --no-pager log`、`git --no-pager show <哈希>:<路径>`、`git --no-pager diff [路径]` |
| 你不得用的 git | 任何改变仓库状态的命令：`add`、`commit`、`checkout`、`switch`、`restore`、`reset`、`stash`、`clean`、`branch`、`merge`、`rebase`、`pull`、`fetch`、`push`、`worktree`。遇到需要这些操作的情况，停止并写入报告 22 |
| 提交与推送 | 由监督者负责。你不提交、不推送、不建分支、不建 worktree |
| 规则文档 | `docs/SPEC.md`、`docs/TODO.md`、`docs/ISSUES.md` 禁止修改 |
| 不入库 | `AGENTS.md`、`docs/phase14/09_*`、`webui/state.json`（运行时会改写）、`third_party/ffmpeg` 的 CRLF 噪声。若 `git status` 显示它们有变化，不要还原，在报告 22 中列出即可 |
| 行尾 | 不做全文件行尾转换 |
| 类型上限 | `cmake/AuditTypes.cmake` 的 35 个命名类型上限。本返工不得新增命名类型 |
| 注释 | 仅对需要澄清的代码加注释 |
| 交付 | `docs/phase14/22_Phase14返工交付报告.md`（中文）。列出改动文件清单、每条门禁的命令、退出码、关键输出、结论。做不到的写"未验证"并说明原因，不得写"通过" |

### 0.1 开工步骤与完成标准

1. 运行 `git --no-pager status -sb`。第一行应以 `## wip/debug-artifacts` 开头，之后没有任何文件行（没有 `M`、`??`、`A`、`D` 开头的行）。若有文件行，停止并告诉监督者，不要自行处理。
2. 按 R0 → R7 顺序执行，唯一例外：R3 步骤 1 依赖 R6 第 2 步，因此先做 R6 第 2 步，再回到 R3。每完成一项，在报告 22 中记一行：项目编号、改动文件、命令、退出码、结论。
3. 全部完成后，报告 22 写完即停止。不要继续做额外优化，不要改动范围外的代码。

完成标准：
- G-R0 至 G-R7 每一条在报告 22 中都有实际命令与输出。
- 没有实际执行过的项，写"未验证"及原因。只有实际跑过并看到结果的，才能写"通过"。
- 没有改动 §1 决策、§3 禁止项。
- 没有执行任何 git 写操作。

## 1. 已定决策（工程师不得重新决策）

| 编号 | 决策 | 含义 |
|---|---|---|
| D1 | 运行时内联 PTX 为 P010 warp 唯一源 | 以 [p010_pack_runtime.cpp](src/shim/ngx_bridge/p010_pack_runtime.cpp):139 的 `kNvofWarpPtx` 为准。[p010_pack.cu](src/shim/ngx_bridge/p010_pack.cu) 与 [p010_pack.ptx](src/shim/ngx_bridge/p010_pack.ptx) 中的 NVOF warp 副本是死代码，删除（R3）。NV12 运行时内核不变 |
| D2 | 遮挡渐变（[p010_pack_runtime.cpp](src/shim/ngx_bridge/p010_pack_runtime.cpp):560–590）保留 | 本轮不删、不改阈值语义 |
| D3 | 遮挡代价阈值 `140` 保留为常量 | 不参数化 |
| D4 | BOTH 预测方向不进生产 | 生产保持 `NV_OF_PRED_DIRECTION_FORWARD`（[bridge_exports.cpp](src/shim/ngx_bridge/bridge_exports.cpp):400） |
| D5 | 本轮不引入 nvcc | CMake 标准化与 nvcc 生成 PTX 是否优于手写 PTX 的问题记为 TODO G-6（见 [TODO.md](docs/TODO.md)），本轮不做 |

## 2. 工作项

### R0 规则文档（监督者已完成，你只核对）

1. 运行 `git --no-pager diff 8df421fe -- docs/SPEC.md docs/TODO.md docs/ISSUES.md`。
2. 允许的差异仅有一种：`docs/TODO.md` 相对 `8df421fe` 多出 G-6、G-7 两行（监督者按 owner 指令记入，提交 `fe2ce1b`）。`docs/SPEC.md` 与 `docs/ISSUES.md` 的输出必须为空。出现其他差异则停止，报告给监督者。你不得自行修改这三份文件。
- 门禁 G-R0：`SPEC.md`、`ISSUES.md` 的 diff 为空；`TODO.md` 的 diff 只包含 `G-6`、`G-7` 两行新增。

### R1 错误可见性（report 20 §3）

1. 运行 `grep -n "(void)" src/shim/ngx_bridge/bridge_exports.cpp`。以实际结果为准（约 34 行），记下实际数量。
2. 对每一处，在报告 22 的表格中填写：行号、所在函数、被忽略的返回值是什么、类别。
3. 类别只有两种：
   - 类别 A：CUDA 驱动调用、NVOF 调用、内核启动、同步、内存分配。
   - 类别 B：确实无业务意义的值。
4. 类别 A：改为检查返回值。失败时参照同文件中已有的写法返回 `RtxResult` 错误码。不得改成"失败后继续执行"（SPEC 禁止静默降级）。
5. 类别 B：保留 `(void)`，并在该行上方加一行注释说明原因。
- 门禁 G-R1：表格中每一处都有类别和处理方式；类别 A 没有未检查的返回值。

### R2 切镜判定单一所有者（report 20 §4，SPEC §3.2）

1. 阅读 [shot_segmenter.h](include/rtx/shot_segmenter.h)，确认 `ShotGroupSegmenter` 的公开接口。它是唯一的切镜判定实现。
2. 在 [bridge_exports.cpp](src/shim/ngx_bridge/bridge_exports.cpp) 中删除切镜判定，只保留原始运动量输出：
   - `nvof_ema_motion`（约 254 行）及其 EMA 计算；
   - `evalBlockSadSceneCut`（约 1193、1310 行）中的切镜判定。
3. 修改 Core 调用点，切镜结果改由 `ShotGroupSegmenter` 给出：
   - [hw_transcode_stages.cpp](src/core/hw_transcode_stages.cpp) 约 676、683、823、829 行；
   - [playback_pipeline.cpp](src/core/playback_pipeline.cpp) 约 818、822 行。
4. 接口有变化时直接修改所有调用方。不保留旧函数，不做兼容层。
5. 运行 `grep -rn "nvof_ema_motion\|evalBlockSadSceneCut\|consumeNvofSceneCut" src include tests`。结果中不得有切镜判定残留。
6. 运行 `build.bat`，记录退出码。
- 门禁 G-R2：上述 grep 无切镜判定残留；`build.bat` 退出码 0。

### R3 P010 warp 单一源（report 20 §2、§5.1）

决策（D1）：唯一源是运行时内联 PTX `kNvofWarpPtx`（[p010_pack_runtime.cpp](src/shim/ngx_bridge/p010_pack_runtime.cpp):139，18 个参数）。它由 `ensureInterpModule()` 加载。`.cu` 与 `.ptx` 中的 `rtx_nvof_warp_*` 副本从未被运行时取出，删除。不修改 `p010_pack_runtime.cpp`。

依据（监督者已核实，工程师无需复核）：
- `.cu` 中 `rtx_nvof_warp_p010` 与 `kNvofWarpPtx` 的差异：`.cu` 版缺遮挡渐变，Y 方向取最近格而不是插值。删除它不改变运行时行为。
- `.ptx` 中两个 warp 入口的参数个数与运行时不同（16 对 18）。运行时用 `kP010PackPtx` 时从未查找这两个符号。
- 本机无 nvcc、无 NVRTC DLL，不能重新生成 PTX。生成脚本 `tools/gen_p010_ptx.py` 已在提交 `74d4141` 删除，SPEC §2.1 禁止新增脚本文件。
- 将 nvcc 引入构建属于 D5 / TODO G-6，本轮不做。

执行顺序：先完成 R6 第 2 步（新用例），再执行本节步骤 1。

1. 基线哈希（不改任何代码）：
   a. 在 R6 新用例的 α=0.5 调用之后，临时把 `out_y`、`out_uv` 的原始字节写入 `.vs\r3\baseline_y.bin` 与 `.vs\r3\baseline_uv.bin`。用 `Get-FileHash -Algorithm SHA256` 计算哈希，记入报告 22。
   b. 用 edit 删除步骤 a 加入的临时代码。运行 `git --no-pager diff`，确认工作区只剩 R6 的新增用例。
   c. 重复运行一次步骤 a，记录第二组哈希。两次相同则基线有效；不同则记为"未验证：NVOFA 输出不确定，哈希不可比"，R3 以测试通过和 grep 为门禁。
   d. 若用例输出 `[SKIP-GPU]`，报告 22 写"未验证：无 GPU"，跳过哈希比较；步骤 2–5 仍执行，门禁依赖 grep 与 `build.bat`。
2. 删除 [p010_pack.cu](src/shim/ngx_bridge/p010_pack.cu) 第 523 行起至文件末尾的 NVOF warp 段（`// ---` 注释块、`sampleNv12Y`、`rtx_nvof_warp_nv12`、`rtx_nvof_warp_p010`）。第 520 行的 `}` 保留。删除前运行 `grep -n "sampleNv12Y\|rtx_nvof_warp" src/shim/ngx_bridge/p010_pack.cu`，确认所有命中都在第 523 行之后。若删除后有仅被该段使用的 `__device__` 辅助函数，一并删除。
3. 修正 `p010_pack.cu` 第 9–11 行的头注释。原句指向已删除的 `tools/gen_p010_ptx.py`，改为：该文件是参考源码，构建不编译它；生效的是入库的 `p010_pack.ptx`。注释其余部分不改。
4. 删除 [p010_pack.ptx](src/shim/ngx_bridge/p010_pack.ptx) 第 3135 行至第 3607 行（`rtx_nvof_warp_nv12` 与 `rtx_nvof_warp_p010` 两个入口，含各自的 `// .globl` 注释与函数体）。第 3608 行的 `// .globl	rtx_yuv_to_rgb10_buf` 保留。删除后 `.visible .entry` 行数应减少 2。
5. 验证：
   a. `grep -rn "rtx_nvof_warp" src tests` 的命中只允许出现在 `p010_pack_runtime.cpp`。
   b. `grep -rn "gen_p010_ptx" src tests cmake CMakeLists.txt` 无输出。
   c. 运行 `build.bat`，记录退出码，并记录 `playback_p010_interpolation_keeps_ten_bits` 与 `playback_p010_warp_follows_texture` 的结果。
   d. 若有 GPU，重复步骤 1a 计算哈希，与步骤 1a 的哈希比较。相同则哈希门禁通过。不同则停止并报告监督者，不得修改代码或哈希"对齐"。
6. 报告 22 中记录：步骤 1 的哈希（或"未验证"）、步骤 2–4 的改动文件与行号、步骤 5 的命令与退出码。
- NV12 运行时内核（`rtx_nvof_warp_nv12` 的 `kNvofWarpPtx` 版本）行为不变。
- 门禁 G-R3：`.cu` 与 `.ptx` 中无 `rtx_nvof_warp` 残留；`build.bat` 退出码 0；P010 两个用例结果已记录；哈希一致，或写明"未验证：无 GPU"或"未验证：NVOFA 不确定"。不得声称 P010 warp 之外的内核有变化。


### R4 CMake 与编译告警（report 20 §5.1、§6.3）

1. 在 [CMakeLists.txt](CMakeLists.txt) 约 255、266 行，删除两处 `execute_process` 生成块。保留约 277、289 行的 `add_custom_command(OUTPUT)`（有依赖跟踪）。
2. 删除约 106、208、233 行的 `-Wno-unused-function`。
3. 运行 `build.bat`。若出现 `unused-function` 告警，逐个删除真正未使用的函数（死代码），不得加抑制。
4. 再运行一次 `build.bat`，记录退出码。
- 门禁 G-R4：`build.bat` 退出码 0；输出无 `unused-function` 告警。

### R5 RIFE 命名（report 20 §6.3）

1. 打开 [rife_bucket.h](include/shim/rife_bucket.h) 约 18–35 行，记下 Ultra、Wide、Square、Tall 各自对应的引擎文件名。
2. 把 [CMakeLists.txt](CMakeLists.txt) 约 414、649 行的引擎文件名列表改为与第 1 步一致。当前列表仍是 landscape / portrait。
3. [EnsureRifeEngine.cmake](cmake/EnsureRifeEngine.cmake) 约 4 行的注释同步修改。
4. [test_rife_scale05.cpp](tests/test_rife_scale05.cpp) 约 121–122 行的 landscape / portrait 变量名改为 Wide / Tall。
5. 只改名字与列表。RIFE 模型、推理、选择逻辑不动。
6. 运行 `build.bat`，记录退出码。
- 门禁 G-R5：上述文件中与 RIFE 引擎名相关的 landscape / portrait 残留为零；`build.bat` 退出码 0。

### R6 测试与计数（report 20 §4）

1. 保留 [test_playback_session.cpp](tests/test_playback_session.cpp) 中的 `playback_p010_interpolation_keeps_ten_bits`（约 542–636 行）。它用均匀平面验证 10 位精度保持，是有效用例，不删除、不替换。
2. 在其后新增 GPU 门控用例 `playback_p010_warp_follows_texture`，沿用同文件现有的 `[SKIP-GPU]` 写法：
   a. 输入：Y 平面为非周期、非线性的确定性纹理（例如低频正弦叠加确定性扰动）。不要用纯哈希白噪声，NVOFA 估计不稳定。不要用线性梯度，线性梯度下交叉淡化与真实中间帧完全相同，断言没有区分力。UV 平面取常数中性值。
   b. prev 为该纹理；curr 为 prev 向右平移 4 像素，即 `curr(x,y)=prev(x-4,y)`，左边界复制。
   c. 通过 `NgxRemasterBridge::interpolateP010Ex`（[ngx_remaster.h](include/rtx/ngx_remaster.h) 约 112 行）调用。`temporal_hints` 与 `scene_max_sample_val` 取同文件现有 P010 用例的值。
   d. 断言，每条都要有输出：
      - 调用 `consumeNvofSceneCut`，必须为 0。若为 1，说明走了切镜直接复制路径，本用例不成立，记为"失败：误判切镜"，不计入通过。
      - α=0 时输出 Y 与 prev 逐像素相等；α=1 时输出 Y 与 curr 逐像素相等。两端点与 flow 无关，只验证接线。
      - α=0.5 时，在距边界 8 像素以上的内部区域：warp 输出与真实中间帧（prev 向右平移 2 像素）的 MAE，必须小于交叉淡化 `(prev+curr)/2` 与同一真实中间帧的 MAE。
   e. 遮挡分支（代价大于 140）无法经公开接口触发。报告 22 记为"未验证：无注入接口"。不得为测试新增专用导出或注入接口。
3. 运行 `build.bat`，记下实际的通过、失败、跳过数，写入报告 22。不沿用旧文档中的数字。历史文档 11、12、13、19、20 不改。
- 门禁 G-R6：`build.bat` 退出码 0；新增用例通过；官方门禁 AuditPrivacy、AuditSpdx、ContractGuard、AuditTypes、AuditImports 的结果均为 PASS，并在报告 22 中写明查看的输出位置。

### R7 doc 10 Wave 7 复验

1. 打开 [10_CineRTX_SuperPower执行编排文档.md](docs/phase14/10_CineRTX_SuperPower执行编排文档.md) 的 Wave 7（A-1 至 A-6）。
2. 不沿用文档中已有的 `[x]` 标记。每一项重新执行其验收条目，记录命令与输出。
3. A-1（`--target-fps` 严格枚举）：分支已实现（[param_schema.h](include/rtx/param_schema.h) 约 162 行 `original,60,120`，[main.cpp](src/cli/main.cpp) 约 277 行校验）。复验时用 `--target-fps 45` 运行，应被拒绝；用 `60`、`120`、`original` 运行，应被接受。
4. A-2 至 A-6 按 doc 10 中各自的验收条目执行。
- 门禁 G-R7：A-1 至 A-6 逐项有命令与结果。

## 3. 不得触碰

- 修改 `docs/SPEC.md`、`docs/TODO.md`、`docs/ISSUES.md`（R0 之后）。
- 将 BOTH 预测方向引入生产（D4）。
- 修改阈值 `140` 或其语义（D3）。
- 删除遮挡渐变（D2）。
- 改动 NV12 运行时内核行为（D1 范围外；删除 `.cu`/`.ptx` 中的 NV12 死副本属于 R3）。
- 改动 PipelinePlan。报告 20 §5.3 "未接线" 不成立，调用点见 [hw_transcode_stages.cpp](src/core/hw_transcode_stages.cpp):204。
- 依据 "ISSUE-039" 做任何改动。该编号不在 `8df421fe` 的 ISSUES 中。
- RIFE 模型、推理、选择逻辑。
- 非 Windows 构建相关改动（报告 20 §6.3 未经验证）。
- 新增命名类型。
- 任何 git 写操作（见 §0）。提交 `AGENTS.md`、`docs/phase14/09_*`、`webui/state.json` 也不允许。

## 4. 交付门禁汇总

| 门禁 | 通过条件 |
|---|---|
| G-R0 | `SPEC.md`、`ISSUES.md` 与 `8df421fe` 一致；`TODO.md` 仅多出 G-6、G-7 |
| G-R1 | `(void)` 34 处逐条分类，CUDA 返回值全部检查 |
| G-R2 | 切镜判定仅在 `ShotGroupSegmenter` |
| G-R3 | `.cu` 与 `.ptx` 中无 `rtx_nvof_warp` 残留；`build.bat` 退出 0；P010 两个用例结果已记录；哈希一致，或写明"未验证：无 GPU"或"未验证：NVOFA 不确定"。不得声称 P010 warp 之外的内核有变化 |
| G-R4 | 无重复 PTX 头生成，无 `-Wno-unused-function`，`build.bat` 退出 0 |
| G-R5 | RIFE 命名与 `rife_bucket.h` 一致，逻辑未变 |
| G-R6 | 原有 10 位用例保留并通过；新增 `playback_p010_warp_follows_texture` 在有 GPU 时通过，无 GPU 时记为 SKIP-GPU（未验证）；测试计数为实际数字 |
| G-R7 | A-1 至 A-6 逐项有命令与结果 |

全部门禁完成后，报告 22 写完即停止。你不提交。监督者读取改动后，按 R 项拆分提交并验收，兜底修复由监督者完成。
