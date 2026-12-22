# CineRTX Phase 18：代码收敛、冗余清理与构建系统压缩总方案

- 阶段定位：**Codebase Rationalization / Dead-Code Removal / Build-System Compression**
- 目标基线：`main@e66b54ddbc9ff6620f16dcc8f7810bea61155919`（2026-12-20 本次审查时 GitHub 最新提交）
- 上一阶段：Phase 17，已推送但尚不能视为完全验收通过
- 执行角色：工程师/Agent 负责调查与施工；独立监督者负责验收；项目负责人批准高风险删除、行为变更和最终提交
- 核心原则：**先证明代码为什么存在，再证明它可以删除；行数下降是结果，不是正确性的证明。**

---

## 0. 执行裁决

Phase 18 不再以新增架构、抽象层、审计器或规范文档为主要产出，而是对既有实现进行一次有证据约束的收敛：删除已经失去调用者的代码，消除真正重复的实现，合并重复的数据定义与配置来源，缩小 CMake 的职责范围，并让每一块剩余代码都能说明自己的运行时责任。

本阶段有两条独立但互相约束的主线：

1. **C++ 主线：** 清理无效实现、重复实现、陈旧兼容逻辑、无效状态和过度封装；对超大翻译单元按职责拆解，但不把“拆文件”伪装成“减少代码”。
2. **CMake 主线：** 修复 Phase 17 引入的脚本运行环境问题，清除下载/解压/校验的重复实现，压缩 `CMakeLists.txt` 与 FFmpeg 构建编排，淘汰不能证明价值的脆弱审计逻辑。

**不接受**为达成数字而删测试、删错误处理、删许可证文件、删 ABI 保护、删 GPU 生命周期保护，或将具名语义状态改成更难阅读的 tuple/数组/裸整数。

## 1. Phase 17 审查结论与前置返工

### 1.1 提交状态

审查基线为 `e66b54d`：

- GitHub compare 显示该提交相对 `4cceaf1` 前进 2 个提交，涉及约 138 个文件变更（GitHub compare 统计）。
- 提交说明称将 48 个本地提交 squash 为一个提交。
- 变更包含运行时逻辑、CMake、测试、供应链、Phase 17 报告，并删除 Phase 14/15 的 26 份历史文档。
- 当前 `main` 对应的 GitHub Actions run `50604025176` 结论为 `failure`，所以不能给 Phase 17 盖“主线 CI 全部通过”的章。

### 1.2 CI 失败根因已经定位

失败不是已经证实的“类型数量超过 35”，而是 `cmake/AuditTypes.cmake` 被 CI 以独立脚本 `cmake -P` 运行时，没有声明 CMake policy version：

- `AuditTypes.cmake:180` 使用 `IN_LIST`。
- GitHub Actions 日志显示 `CMP0057` 未设置，`IN_LIST` 按旧策略解析，最终报 `Unknown arguments specified`。
- `AuditTypes.cmake:85` 同时产生大量 `CMP0007` 未设置警告。
- 失败 job 为 `SPDX and boundary audit`，失败步骤为 `Audit named types (Std-First <= 35)`；后续 `Audit mutable global state`、SLOC、Privacy、ContractGuard 步骤被跳过；MSVC、Zig 和发布打包 jobs 也被跳过。

**P18-00 必须先修：** 对所有可独立执行的 `cmake -P` 入口统一声明与项目一致的最低策略版本（当前项目为 CMake 3.25），或显式设置所需 policy；不得通过关闭审计、跳过 CI 或改成宽松通过来绕开。修复后必须重跑 CI，确认不再有新的后续失败。

参考：
- [失败的 GitHub Actions run](https://github.com/zhaotong96/CineRTX/actions/runs/50604025176)
- [AuditTypes.cmake](https://github.com/zhaotong96/CineRTX/blob/main/cmake/AuditTypes.cmake)
- [CMakeLists.txt](https://github.com/zhaotong96/CineRTX/blob/main/CMakeLists.txt)

### 1.3 Phase 17 完成度裁决

| 领域 | Phase 17 交付 | 当前裁决 | 未闭环/限制 |
|---|---|---|---|
| 桥接并发与生命周期 | `metadata_mutex`、进程级 NGX 协调、TrueHDR 交接、loader 生命周期保护 | **代码层完成，实机验收未完成** | Phase17/09 明确将双线程 pack+borrow、TrueHDR 播放/转码并发、卸载重载、退役耗时等列为 `INFRA_FAILURE`；静态/CPU 测试不等价于 GPU 实机通过 |
| 播放错误语义 | `FrameOutcome`、`PresentDisposition`、DeviceLost/Fatal/Recoverable 路径 | **主体完成，边界仍有残留** | Phase17/10 有状态机残留与未实测项；必须保留为后续验证债务，不能将 `ACCEPT` 误读为 GUI/GPU 全链路实测 |
| 帧代际 | bridge generation 与合成帧过期检测 | **实现完成，限定范围内通过** | Phase17/11 报告了本地测试路径与独立监督者复核；仍缺长期运行/GPU 场景覆盖 |
| PipelinePlan / FrameDescriptor | 校验与部分数据契约收敛 | **部分完成** | Phase17/12 明确延期 PP-5、FD-4、FD-7、FD-8，并记录 FD-5 接收点仍使用旧 Rational 换算；不能宣称所有契约项都已统一 |
| 可观测性 | `decoder.receive`、FPS=0 原因分析、P-3 诊断等 | **诊断能力增强，系统遥测尚未闭环** | 缺少统一事件 schema、持续采样、Soak/资源遥测门禁；GPU 数据不完整 |
| 静态审计 | SLOC、Type inventory、Globals、Layers 等修订及正反例 | **部分完成；审计器仍需治理** | CI 的 AuditTypes policy 缺失直接导致红灯；若干审计器仍是词法/正则近似，AuditImports 等在调研阶段未能全部实跑 |
| 工具链/可复现构建 | Zig hash、Actions SHA pin、C++23 选项、`/Brepro`、manifest | **本地有证据，CI/发布链路未完全闭环** | 工具链调研中的 CI Zig 步骤标为 SKIP；整包发布受 locale `draft` 状态阻断 |
| P-3n 预览借出 | 保活路径已存在，改为验收 | **代码不应重复施工** | 仍须在目标 Win32/GPU 运行环境验收 |
| 发布合规 | notices、SBOM、license 文本、FFmpeg build record | **机制增加，发布物未闭环** | I-5 的 421 条 draft 阻断整包验证；NVIDIA/TensorRT/FFmpeg 许可结论仍需负责人/法务确认 |

### 1.4 Phase 17 的重要副作用

相对 `4cceaf1`，GitHub compare 显示 CMake 相关文件约 **+1,417 / -46 行**（净增约 1,371 行）。这意味着 Phase 17 虽然修复了一些架构问题，却同时显著扩大了构建/审计/发布脚本体量。Phase 18 的职责之一，就是验证这些新增脚本是否都值得长期维护，而不是默认它们因为“有审计作用”就不可删除。

Phase 17 删除的 Phase 14/15 历史文件共约 6,025 行；这些删除主要是文档，不是产品代码压缩。不得把这类历史文档清理计入 C++/CMake 缩减成果。

## 2. 当前代码体量：已知事实与口径

### 2.1 CMake 体量复核

按当前 `main@e66b54d` 对纳入构建的文件逐一抓取并计物理行数，得到：

| 文件/集合 | 文件数 | 物理行数 | 备注 |
|---|---:|---:|---|
| `cmake/*.cmake` | 22 | 4,447 | 纯 CMake 脚本 |
| 根 `CMakeLists.txt` | 1 | 1,101 | 项目主入口 |
| `CMakePresets.json` | 1 | 95 | JSON 配置，不是 CMake 语言代码 |
| `build.bat` | 1 | 177 | Windows 构建包装脚本 |
| **合计** | **25** | **5,820** | 广义构建系统文本 |

因此用户估计的“CMake 约 5,000 行”并不夸张；严格计算 CMake 语言本身（22 个 `.cmake` + 根 `CMakeLists.txt`）约 **5,548 行**。

明显的大块：

| 文件 | 行数 | 初步观察 |
|---|---:|---|
| `CMakeLists.txt` | 1,101 | 同时承担工具链/依赖/目标/资源生成/后置部署/CTest 审计样例，职责过多 |
| `cmake/RtxFfmpegStatic.cmake` | 908 | 含多段用 `file(WRITE)` 写入的 Bash/Batch 脚本正文；CMake 文件承载了其他语言的长脚本 |
| `cmake/PackageRelease.cmake` | 454 | 同时探测工具链版本、运行多个审计、检查 locale、组装包与 manifest |
| `cmake/AuditGlobals.cmake` | 438 | 自定义 C++ 状态扫描器与大段 allowlist |
| `cmake/AuditTypes.cmake` | 312 | 自定义正则/列表解析与 35 类型门禁 |
| `cmake/AuditLayers.cmake` | 300 | 新增的文本 include resolver 与跨层检查 |
| `cmake/RtxToolchain.cmake` | 261 | 编译器优先级、探测、环境处理、Zig/GCC provision |
| `cmake/AuditPrivacy.cmake` | 223 | 大量启发式隐私正则 |
| `cmake/ValidateLocales.cmake` | 218 | locale schema / placeholder 检查 |
| `cmake/AuditSloc.cmake` | 202 | 自制 SLOC 词法近似与计数 |

### 2.2 明确的 CMake 重复/过载线索

1. **下载/解压逻辑重复：** `cmake/RtxFfmpegStatic.cmake` 内部实现 `_rtx_provision_tool()`，而 `cmake/RtxProvision.cmake` 已有 `rtx_fetch_archive()` / `rtx_provision_tool()`。两套代码都承担 URL、SHA-256、下载、解压、缓存检查。必须核实全部调用后收敛到一个实现。
2. **FFmpeg CMake 文件混入其他语言脚本：** `RtxFfmpegStatic.cmake` 在约 263–814 行通过 `file(WRITE)` 生成 MSVC/Zig Bash 与 Batch 构建脚本。这个做法把脚本生命周期、语法错误、调试和差异审查都隐藏在 CMake 字符串中。应将脚本变成可独立测试的源码文件，CMake 仅负责参数传递、调用与产物验证。
3. **根 CMake 过于臃肿：** `CMakeLists.txt` 同时做 bootstrap、toolchain、NVIDIA SDK/RIFE 供给、FFmpeg 构建、i18n/WebUI 生成、多个 target 定义、runtime staging、PDB 处理、二十余条 audit self-test。拆模块本身不等于减少总行数，但能暴露重复机制；本阶段必须同时给出真实删除/合并量。
4. **审计脚本各自重复解析 C++：** `AuditTypes`、`AuditGlobals`、`AuditSloc`、`AuditLayers` 各自实现不同程度的源码扫描/词法处理。它们不一定应全部合并，但不能继续各自演化成一套不完整的 C++ parser。
5. **发布流程脚本承担多重职责：** `PackageRelease`、`GenerateSbom`、`VerifyPackageNotices` 有合理边界，但需要明确唯一入口与数据流，防止重复遍历、重复配置和同一组件数据多处维护。

### 2.3 C++ 大文件分布

当前 GitHub 文件的实际物理行数（包含注释/空行）：

| 文件 | 行数 | 第一轮审计重点 |
|---|---:|---|
| `tests/test_playback_session.cpp` | 2,182 | 测试场景是否重复、fixture 是否重复；不能为了减行数删除覆盖 |
| `src/web/webui_server.cpp` | 2,159 | HTTP server、路由、静态资源、player/status、序列化是否混杂；是否有重复 response/codec/error 处理 |
| `src/shim/ngx_bridge/bridge_exports.cpp` | 1,730 | C ABI 导出、bridge 元数据、preview、NVOFA/RIFE 辅助函数边界；高风险，不可粗暴抽取 |
| `src/gui/workstation_canvas.cpp` | 1,561 | 工作站状态、动作路由、播放/转码控制、预览借出是否混杂 |
| `src/gui/rtx_gui.cpp` | 1,505 | Win32 消息循环/窗口生命周期/菜单命令/资源所有权是否过载 |
| `src/io/ffmpeg_io.cpp`（现 52 行；正文拆分至 `ffmpeg_demuxer.cpp` 443、`ffmpeg_muxer.cpp` 517、`ffmpeg_codec_map.cpp` 226、`ffmpeg_audio_transcode.cpp` 213） | 1,425（拆分前） | demux/mux/codec 参数映射、时间戳、错误转换重复 |
| `src/shim/ngx_bridge/d3d12_interop.cpp` | 1,198 | D3D12/CUDA 资源、同步与错误传播职责是否重复 |
| `src/core/hw_transcode_stages.cpp` | 1,252 | 多条 pipeline 顺序中的重复帧处理逻辑和状态分支 |
| `tests/test_gui_workstation.cpp` | 1,291 | GUI fake/stub 与断言重复；只允许抽取测试 fixture，不减少行为覆盖 |
| `tests/test_rife.cpp` | 1,215 | 模型/设备前置条件、重复测试 setup、SKIP 口径 |

大文件只是“需要审计”的信号，不构成删除或拆分依据。拆成 5 个文件但净增 200 行，不算代码压缩；可以作为可维护性改进单独计量。

### 2.4 体量统计的当前限制

Phase17/18 的 `AuditSloc` 不是准确的“C++ 业务代码总行数”工具。当前报告中的约 45,766 Pure SLOC 是它定义的扫描集合统计，不应直接等同于 C++ 行数，也不等同于产品运行时代码。至少要分开：

- 第一方生产 C++（`src/` 与自有 `include/`）；
- 第一方 C++ 测试（`tests/`）；
- HLSL/PTX/CUDA kernel；
- 供应商/SDK 头文件（例如 `cmake/cuda_headers/` 下 10 个 NVIDIA/TensorRT header，树中约 733 KB，不是 CineRTX 自有实现）；
- CMake 构建逻辑、内嵌 Shell/Batch 正文、`build.bat`、Presets；
- WebUI HTML/CSS/JS；
- 第三方 submodule、生成代码、模型与二进制资源。

Wave 0 必须重新建立统一口径。不得用一个“全仓 SLOC”数值覆盖上述不同类别。

## 3. Phase 18 目标与衡量方式

### 3.1 必须达到的工程结果

1. 主线所有 CI job 可运行并通过；不以跳过 job 作为通过。
2. 建立可复现的代码体量基线，至少分别报告生产 C++、测试 C++、shader/PTX、CMake 逻辑、嵌入脚本、WebUI、供应商头文件。
3. 每个删除项均有静态引用证据、动态入口核查和测试结果；无法证明无调用者的导出/回调不得删除。
4. 所有真实重复的实现只有一个权威实现；配置值、默认值、映射表、工具下载逻辑不得多份维护。
5. 根 `CMakeLists.txt` 只承担项目装配职责；FFmpeg、toolchain、provision、release、audit 的生命周期清晰。
6. 删除无效/陈旧实现后，产品行为不变，测试覆盖不下降，重要 GPU 生命周期路径不被“简化”。

### 3.2 临时量化目标（Wave 0 后由负责人确认）

| 指标 | 当前参考 | Phase 18 目标 |
|---|---:|---|
| CMake 语言物理行（`.cmake` + 根 `CMakeLists.txt`） | 约 5,548 | **初始目标净减少 15–25%**；若主要减少来自转移到 `.sh/.bat`，必须同时报告“构建脚本总行数”，不可冒充总代码删除 |
| 生产 C++ Pure SLOC | Wave 0 重测 | 以实际确认的冗余/死代码为准；**争取净减少 8–15%**，但不得为达标牺牲错误处理、资源所有权或功能 |
| 测试 C++ | Wave 0 重测 | 不设负向缩减指标；覆盖不减少。可抽取重复 fixture，行数变化如实报告 |
| 重复工具供给实现 | 至少已发现 FFmpeg provision helper 与 RtxProvision 重复 | 统一到一个实现 |
| 审计器 | 至少 7 类 CMake 检查 | 每个门禁必须有明确要证明的属性、已知盲区、正反例；不能证明的门禁降为报告或删除 |

若 Wave 0 证明生产 C++ 中真实可删除代码不足 8%，不允许通过“缩短变量名/去注释/合并语句/删测试”强行凑数；必须提交“可删代码不足”的证据和剩余复杂度原因，由负责人裁定目标调整。

### 3.3 禁止的伪压缩

- 不允许 minify、删除空格、把多条语句挤进一行。
- 不允许为降类型数将有语义的结构改成 tuple、pair、数组索引、裸整数或平行数组。
- 不允许把大型实现简单堆进单一 `.cpp` 或把多个职责塞进一个超长函数。
- 不允许降低测试数量、断言数、失败敏感性，或把 FAIL 改成 SKIP。
- 不允许删除注释来降低 SLOC；过时注释应修正，真正无用注释可删除但不得列为代码压缩成果。
- 不允许把 CMake 脚本搬到 Python/Shell 就宣称“项目代码减少”；必须分别报告语言迁移与净删除量。
- 不允许为了让审计器通过而放宽正则、增加通配 allowlist、降低门槛或绕开 CI。

## 4. Wave 0：恢复可信基线与代码法医盘点（P0）

**目的：** 在任何清理之前，得到可信的构建、测试、代码清单、入口清单和依赖图。

### P18-00：修复 Phase 17 CI

- 对 `cmake -P` 独立入口声明 CMake policy version。
- 检查全部 `cmake -P` 入口，不限于 AuditTypes；至少覆盖 CI 当前执行的 AuditSpdx、AuditTypes、AuditGlobals、AuditSloc、AuditPrivacy、ContractGuard，以及发布流程调用的脚本。
- 运行审计器正例/反例，确保不是简单地屏蔽 CMP 警告。
- 推送前先独立运行 `cmake -P` 门禁；推送后 GitHub Actions 所有预期 jobs 均必须启动。

验收：GitHub Actions run 全绿；MSVC、Zig、Package release 的 job 不得因依赖跳过。若某 job 本阶段明确不支持，需在 workflow 中有显式条件和原因，不能出现意外 skipped。

### P18-01：建立统一源代码统计报告

对 `git ls-files` 的文件建立机器可读分类清单，最少输出：路径、语言、类别、物理行、空行、注释行、预处理行、Pure SLOC、字节数、是否参与编译、所属 target。

要求：
- 统计必须以 Git 已跟踪文件为准，不扫 `.vs/`、构建目录、下载缓存。
- 第三方 submodule/SDK header 不计入第一方生产代码。
- PTX/HLSL、生成文件、WebUI、CMake/Batch/Shell 分开报告。
- 同时给出按目录、文件和 target 的 Top-N 排序。
- 指标工具版本固定；对 SLOC 算法做抽样人工校验。现有 `AuditSloc.cmake` 仅能作为历史对照，不能继续冒充词法级 C++ 统计器。

交付：`docs/phase18/01_code_inventory.md` + 原始机器可读 CSV/JSON。报告中给出当前“近 50k C++”说法的准确分解。

### P18-02：建立真实编译目标和入口注册表

- 导出 `compile_commands.json`，枚举所有编译单元、target、平台条件、宏定义和 include 根。
- 记录所有 C ABI 导出符号、动态加载入口、Win32 window proc/callback、CLI 命令、WebUI route、文件关联入口、注册表/COM callback、shader/PTX entry。
- 对每个 public header 和跨模块 API 记录生产者/消费者。
- 以链接 map、`dumpbin /symbols`/`/imports`、CMake target graph 辅助确认“是否真的被使用”。

注意：普通文本 `rg` 无法覆盖 `GetProcAddress`、函数指针表、Win32 callback、宏生成和 C ABI 动态入口。删除前必须逐类检查。

### P18-03：重复实现与死代码候选清单

每个候选至少包括：

- 唯一 ID、路径、符号/逻辑片段；
- 归类：dead / duplicate / obsolete fallback / redundant wrapper / duplicated configuration / over-generalized abstraction / oversized responsibility；
- 证明依据：引用、调用链、target、条件编译、运行时入口；
- 删除/合并后的唯一实现位置；
- 风险级别与验证路径；
- 预估净删除行数（不把移动/重排计为删除）。

Wave 0 未完成前禁止大规模删除。

## 5. Wave 1：CMake 构建系统压缩（P0/P1）

### CMake-01：统一工具 provision 实现

目标：以 `cmake/RtxProvision.cmake` 为唯一下载/哈希/解压实现。

施工：
- 对 `RtxBootstrap.cmake`、`RtxToolchain.cmake`、根 CMakeLists 的 SDK acquisition、`RtxFfmpegStatic.cmake` 的本地 `_rtx_provision_tool()` 逐项追踪。
- 将 FFmpeg 便携 NASM/Make 获取路径接入统一 API；统一下载缓存、SHA 大小写、临时文件、失败清理、解压目标与错误语义。
- 删除 `_rtx_provision_tool()` 的重复实现。
- URL/SHA/version/tool executable path 只能有一个权威定义；调用点只传参数，不复制常量。

验收：每个工具正常下载、缓存复用、hash 错误拒绝、损坏缓存重下、无网络失败路径都有测试或可复核实测。

### CMake-02：清理 FFmpeg 构建编排

`RtxFfmpegStatic.cmake` 是 908 行的大块，其中约 263–814 行通过 `file(WRITE)` 嵌入 Bash/Batch 源码。

施工：
- 把 MSVC/Zig 的 FFmpeg 构建脚本变成仓库内独立、可直接运行和单独审查的 `tools/ffmpeg/` 脚本。
- CMake 只负责选择构建分支、注入编译器/工具路径、调用脚本、验证产物和声明 imported target。
- 删除 CMake 文件内部重复的 provision helper。
- 检查两个 FFmpeg 路径是否存在可合并的共用参数/产物校验；平台专属 configure flags 不得被强行抽象成难读模板。
- 复核历史注释与实际支持矩阵是否一致，删掉已经不可能执行的旧路径和失效命令。
- 对静态归档真伪校验保留内容/ABI 证据，不能只用“文件大于 450 KB”作为唯一真实性依据；增加导入符号/归档成员检查，或明确大小阈值只是快速 sanity check。

验收：MSVC 与 Zig 两条构建链分别可从干净缓存重建；四个 FFmpeg 库、头文件、CRT 兼容、IAT/动态依赖结果与 Phase 17 基线一致；脚本移动不改变许可证配置。

### CMake-03：精简根 `CMakeLists.txt`

目标：让根文件只保留工程入口、核心 target 关系、必要的平台差异和模块 include。

重点审查：
- bootstrap/toolchain 的执行顺序及重复设置；
- FFmpeg/NVIDIA/TensorRT/RIFE 供给是否分别由唯一模块管理；
- i18n 与 WebUI 资源生成是否调用唯一入口；
- `CineRTX`、`rtx_core`、`rtx_shim_static`、`rtx_ngx_bridge`、`rtx_tests` source list 是否存在重复列举；
- POST_BUILD/runtime staging、install、PDB deterministic build 是否重复描述同一文件集合；
- 当前约 235 行的 audit self-test 注册与 fixture 内容是否应移入专用测试模块。

注意：把 1,101 行拆成 10 个同样总行数的 `.cmake` 文件只改善组织，不算净压缩。交付必须同时列出删除/合并行数和仅移动行数。

### CMake-04：审计器治理，而不是继续堆叠正则

逐个审计器必须回答：它证明什么、明确不证明什么、误报/漏报是什么、是否有正反例、是否有必要阻断构建。

| 审计器 | Phase 18 决策方向 |
|---|---|
| `AuditTypes.cmake` | 取消“35 个具名类型”作为唯一硬指标的默认合理性。它漏掉 tuple/alias/enum/typedef struct，反而奖励用 tuple 逃预算。改为结构形态报告 + 语义理由审查；若负责人坚持数值预算，只能作为报告指标，不能诱导不合理数据建模 |
| `AuditGlobals.cmake` | 保留有价值的全局状态盘点，但明确其不能证明线程安全。缩小通配 allowlist；逐项登记 owner/lifetime/thread/lock contract。优先 AST/编译器辅助，不继续扩写正则状态机 |
| `AuditSloc.cmake` | 不作为质量硬门禁。改为透明报告，明确扫描集合与词法近似；历史锁定 31,064 的基线无现行门禁价值时删除，不能让失效基线伪装成目标 |
| `AuditLayers.cmake` | 先审计 resolver 的实际 include 解析能力与条件编译误判；仅对规则清晰、正反例充分的层级边界保留阻断 |
| `AuditPrivacy.cmake` | 明确固定扫描文件集合和启发式边界；不得声称 PASS 等于无敏感信息；减少版本号特判、误报规则和自举文档问题 |
| `AuditSpdx.cmake` | 仅验证第一方 SPDX header 范围；许可证兼容和发布物检查不能由它代替 |
| `AuditImports.cmake` | 区分静态 IAT 与动态加载；对 EXE/DLL 分开审计，文档声明检查范围 |
| `ContractGuard.cmake` | 若只做子串检测，降级为极轻量守卫；真正 ABI 合约由 header static_assert、导出符号和负向编译测试证明 |

**核心裁决：不新增第 8、第 9 个大正则审计器。** 当 CMake 无法可靠解析 C++ 结构时，要么使用固定版本的 AST 工具链，要么降低断言范围，不要继续自行实现半套 parser。

### CMake-05：压缩发布打包数据流

- 画出 `PackageRelease → audit → locale validate → stage → notices verify → SBOM → ZIP → manifest` 的唯一数据流。
- 工具链组件版本、第三方组件清单、license 文件路径和实际 stage 文件不能在多个脚本各自维护一份。
- `GenerateSbom`、`VerifyPackageNotices` 保留前提是它们有明确输入/输出契约和独立正反例；否则合并重复遍历，但不能删除合规能力。
- 421 条 `draft` locale 阻断必须由产品负责人决定翻译/冻结策略；不能绕过 locale gate 让 PackageRelease 假通过。
- NVIDIA、TensorRT、FFmpeg 许可确认是法律/供应链问题，不得以脚本通过代替许可授权。

验收：以真实 Release stage 完整执行两次，核对 ZIP、manifest、SBOM、notices、licenses、FFmpeg source offer 和 NVIDIA EULA；记录哪些项目由于法务/外部 SDK 授权仍待负责人确认。

## 6. Wave 2：C++ 死代码与重复实现清理（P0/P1）

### CXX-01：先清理无调用者代码

优先查找：
- 已删除产品路径留下的 API、enum、状态字段、缓存、helper、旧参数映射；
- 仅定义不再使用的内部函数/模板/私有字段；
- 已被新实现替换的 fallback/compat code；
- CLI/GUI/WebUI 已统一后残留的旧解析/格式化/错误映射；
- 不再由任何 target 编译的源文件与头文件；
- 只在过期测试中引用、生产路径完全不可达的内部接口。

删除门槛：每个符号通过静态引用检索、编译目标、动态入口表、跨 DLL/ABI、条件编译和运行时入口核验。公共 C ABI 不因仓内零调用而自动判死。

### CXX-02：消除语义重复，而不是表面相似

全仓重点检查：
- `Result/ErrorCode` 与 FFmpeg/NGX/Win32 状态之间重复映射；
- codec/profile/locale/pipeline 参数的 GUI、CLI、WebUI 三端重复解析或重复校验；
- 时间戳、帧率、像素格式、位深、色域/传递函数的重复转换；
- 日志字段、错误事件、HTTP 响应结构、状态文本的多套 schema；
- 重复的临时文件、输出路径、hash、缓存和重试实现；
- 同一数据的多个“默认值”与多个 fallback。

只在语义、前置条件、错误语义和生命周期完全一致时抽取公共函数。不同阶段的错误恢复、线程模型、GPU 所有权不同，不能为了 DRY 强行共用一个模板。

### CXX-03：转码流水线专项

审查 `src/core/hw_transcode_stages.cpp`（1,252 行）、`hw_transcode.cpp`、`playback_enhance.cpp`、`ffmpeg_demuxer.cpp`、`ffmpeg_muxer.cpp`、`ffmpeg_codec_map.cpp`、`ffmpeg_audio_transcode.cpp`：

1. 将每条处理拓扑画成真实执行图，区分 VSR-first/FG-first、TrueHDR、RIFE、NVOFA、P010/NV12。
2. 对比共用窗口生成、PTS/Flicks 换算、scene cut、frame descriptor、encode queue、错误回退的重复片段。
3. 检查 `handleDecodedFrame` 与 `handleDecodedFrameVsrFirst` 的重复是否可收敛成共享的“窗口/输出时序”函数；平台/像素格式专属部分留在策略分支。
4. 删除失效的旧拓扑判断、无效的 profile 参数、只写日志但不影响执行的假计划。
5. 任何变更必须用同一组 SDR/HDR、8/10-bit、不同帧率、VSR/FG 顺序、RIFE/NVOFA 素材跑回归。

### CXX-04：NGX/D3D12/CUDA bridge 专项

审查 `bridge_exports.cpp`、`ngx_d3d12_bridge.cpp`、`d3d12_interop.cpp`、`p010_pack_runtime.cpp`、`rife_pack_runtime.cpp`：

- 识别重复的 CUDA 动态加载表、错误字符串、buffer/pitch 检查、stream/fence 等待、资源分配/释放和 kernel 参数打包。
- 将跨函数共享的元数据/锁不变量集中定义；不得把不同锁域合并成一个全局大锁。
- C ABI 导出符号视为稳定边界；不得为缩减行数随意改变 ABI struct layout、调用约定、错误值或 borrow/destroy 前置条件。
- 优先移除确定失效的 runtime path，再处理安全可证明的重复 helper。
- 需保留 DeviceLost、fence timeout、TrueHDR 单实例和 GPU 退役顺序的失败语义。

### CXX-05：GUI / WebUI 职责收敛

审查 `webui_server.cpp`（2,159 行）、`workstation_canvas.cpp`（1,561 行）、`rtx_gui.cpp`（1,505 行）：

- 核对共享 codec、locale、error/status、player state 是否真正单源；
- 消除重复 JSON/HTTP/error formatting 和重复参数验证；
- UI 事件 handler 不直接重实现业务规则；调用现有 core contract；
- GUI/WebUI 对“正在播放/播放失败/播放结束/播放器不存在”的状态含义保持一致；
- 不引入大型 MVC/event bus/framework 作为“拆文件”副作用。

大文件职责拆分可作为独立质量项；只有真实删除重复代码才计入缩减量。

### CXX-06：测试代码治理

- 保留所有关键测试及其失败敏感性。
- 重复 setup/fixture 可抽取，但禁止构造过度通用测试框架。
- 每个 `SKIP` 必须列出前置条件、原因、被跳过能力与替代证据；SKIP 不计 PASS。
- 保留真实失败历史，禁止以重跑通过覆盖首次 FAIL。
- 对大型测试文件按功能组拆分时，测试用例数量与覆盖路径必须不减少。

## 7. Wave 3：结构与接口收敛（P1）

### ARCH-01：状态最小化，不新增具名长期状态

负责人裁决（取代本节原草案）：

- 原则上不新增具名类型（`class/struct`）；现有 33/35 作为硬上限保留（见 SPEC §4.2）；
- 不为长期状态新增具名 aggregate。Phase18 的目标是减少长期存在的状态本身：数据优先以请求/返回值的形式在函数之间传递（无状态、RESTful 风格），而不是挂在长生命周期对象上；
- `tuple`、`using`、`enum`/`enum class`、`pair`、`variant`、`template` 属于允许且推崇的写法，不因位置索引而被视为问题。

### ARCH-02：单一数据定义

- 参数 schema、默认值、CLI 选项、WebUI 序列化、GUI 控件映射尽可能共享同一权威定义。
- `PipelinePlan` 必须描述真实执行拓扑，不能只是 UI/日志旁观数据。
- `FrameDescriptor` 的 timebase/format/pitch/planes/slot/resource identity 契约必须有唯一解释。
- 保留 ABI 外部表示与内部强类型之间的显式转换边界。

### ARCH-03：模块边界与 TU 责任

对所有超过 800 行的生产 `.cpp` 和超过 500 行的 CMake 脚本完成职责审计。若拆分，必须按稳定责任边界拆，不按任意行数切割。

`src/web/webui_server.cpp` 不按责任切分，改为彻底重写（负责人裁决，理由：现有后端是未完成状态，且 1139 行混合函数中解析、业务、回写纠缠，逐步搬迁成本不低于重写）。重写的前置条件：

1. 先以契约测试冻结现有 HTTP 契约（路由、状态码、JSON 形状、SSE 事件、job 动作、Range 行为），契约来源是 `webui/app.js` 与 `tests/test_webui_server.cpp`；
2. 重写目标：WebUI 是纯中间层，业务逻辑下沉到 Win32 后端服务，前端展示归 `webui/app.js`/HTML/CSS，状态归 JSON；
3. HTTP 传输层采用 cpp-httplib（负责人已裁决，MIT，header-only）。引入前必须验证其 SSE 流式输出与视频 Range（206）支持，不得直接假定已支持。手写 HTTP 服务器不再接受。
   - 负责人裁决 A：主 EXE 允许静态导入 `ws2_32.dll`（Windows 系统库，不随程序部署）。该例外写入 SPEC §4.3，并同步更新 `cmake/AuditImports.cmake` 白名单（kernel32 + ws2_32，上限 2）、`cmake/PackageRelease.cmake` 发布说明，以及 `tests/test_shim.cpp` 中禁止 ws2_32 的断言。例外仅限 WebUI 传输层所需的 Winsock，不得借机新增其他静态 DLL；
4. 已知前后端不一致（job id 格式、进度字段、视频扩展名）在重写中统一裁决，不得沿用。
5. 施工顺序（串行，每步独立门禁）：2b 业务下沉（传输层暂不动，纯搬迁，契约测试保持绿）→ 2a 传输替换为 cpp-httplib 并落地 ws2_32 例外 → 2c 不一致裁决（D7/D15/D19）。

## 8. Wave 4：最终验证与回归（P0）

### 8.1 构建与静态门禁

- MSVC Release/RelWithDebInfo 构建；
- Zig 0.13 构建；
- `AuditTypes`、`AuditGlobals`、`AuditLayers`、`AuditSloc`、`AuditPrivacy`、`AuditSpdx`、`AuditImports`、`ContractGuard` 全部有明确结果；
- `cmake -P` 和项目 configure/build 两种入口均运行；
- 无新增 compiler warnings；`/W4 /WX` 不得被放松。

### 8.2 自动化测试

- 全量测试 0 failed；
- 统计实际 run/pass/fail/skip 数；
- audit 正反例均通过；
- RIFE 每轮独立 scratch dir；
- `ctest --repeat` 若使用，首次失败必须保留，不能只呈现最后一次通过。

### 8.3 产品回归

至少覆盖：
- SDR NV12 与 HDR P010；
- FHD / 2K / 4K；
- HEVC / H.264 / AV1 现有支持范围；
- CLI 转码、GUI 转码、GUI 播放、WebUI 播放；
- VSR、TrueHDR、RIFE、NVOFA 的 enable/disable 与中途切换；
- seek、pause、step、stop、EOF、错误退出；
- 长时间播放/转码和资源反复创建销毁。

### 8.4 输出一致性

- 输入在运行前记录 SHA-256，严禁覆盖源文件。
- 对无损/确定性路径比较输出 hash；对 GPU 非确定性路径比较帧数量、PTS 单调性、尺寸/格式、黑帧/重复帧、色彩元数据和关键帧图像指标。
- 每次报告注明驱动、GPU、SDK、Windows、工具链版本。

## 9. 推荐施工顺序与并行方式

| 顺序 | 任务 | 并行性 | 依赖 |
|---|---|---|---|
| 0 | P18-00 CI policy 修复 | 单独优先 | 无 |
| 1 | P18-01 源代码体量审计 + P18-02 入口/target 清点 | 可并行只读 | CI 红灯先修或并行只读 |
| 2 | P18-03 重复/死代码候选登记 | 汇总后统一裁决 | Wave 0 |
| 3 | CMake-01 Provision 收敛 | 单独 | Wave 0 |
| 4 | CMake-02 FFmpeg 编排清理 | 与 CMake-04 文档/审计器调查可并行；不共享 build dir | CMake-01 |
| 5 | CMake-03 根 CMake 精简 | 单独或与 CMake-05 设计并行 | CMake-01/02 |
| 6 | CMake-04 审计器治理 | 单独 | P18-00、Wave0 |
| 7 | CXX-01 dead code | 按独立模块分支并行 | Wave0 入口清单 |
| 8 | CXX-02 重复实现 | 按 core/io/ui/shim 分开 | 候选清单 |
| 9 | CXX-03/04/05 专项 | 每个模块一个 owner/worktree | CXX-01/02 的依赖裁决 |
| 10 | ARCH-01/02/03 | 架构负责人统一评审 | 专项清理完成后 |
| 11 | 全量集成验收 | 单一集成工作树 | 全部施工完成 |

不同 Agent 不得共用同一个构建目录。涉及 C ABI、GPU 资源所有权、播放状态机的改动必须由同一负责人统一设计，禁止两个 Agent 同时编辑 `bridge_exports.cpp` 或共享头文件。

## 10. 每个清理项的强制交付格式

每个变更必须提交一份短报告：

1. **Before：** 文件、行数、符号/API、真实调用链。
2. **问题证据：** 死代码/重复语义/错误职责/多份配置来源，不能只说“感觉冗余”。
3. **Change：** 删除了什么、保留了什么、唯一权威实现迁移到哪里。
4. **LOC：** 删除行数、替换行数、移动行数、净变化分开统计；测试行数单列。
5. **Risk：** 是否改变 ABI、错误语义、线程/锁、GPU 生命周期、媒体输出。
6. **Validation：** 编译、单测、审计、E2E 的精确命令和原始结果；SKIP/INFRA_FAILURE 不得计为 PASS。
7. **Residual：** 未覆盖的设备、驱动、格式、平台和运行时路径。

## 11. Phase 18 最终验收门槛

Phase 18 必须同时满足：

- [ ] GitHub Actions 主线所有预期 jobs 通过；
- [ ] C++/CMake/Tests/WebUI/Shader/SDK/Third-party 的体量分账可复现；
- [ ] 每个生产目录、每个 CMake 文件已完成审计；
- [ ] 所有删除项均有入口/调用链证据；
- [ ] 下载/哈希/解压 provision 只有一个权威实现；
- [ ] FFmpeg 构建两条支持路径可独立复现；
- [ ] 根 CMake 不再承担嵌入式大段脚本正文；
- [ ] 所有有效审计门禁有正反例或明确降级为报告；
- [ ] named-type 硬预算不再诱导 tuple 化（须负责人裁决）；
- [ ] 自动化测试覆盖不下降，0 failed；
- [ ] 产品回归无功能回退，媒体输入没有被覆盖；
- [ ] 输出实际净删除 LOC，而不是“移动了多少行”；
- [ ] Phase 17 的 GPU/Win32 `INFRA_FAILURE` 遗留仍被单独跟踪，未被 Phase18 的代码清理误标为已验证；
- [ ] README、SPEC、TODO、ISSUES、Phase18 报告与实际代码一致。

## 12. 最终技术裁决

CineRTX 当前的问题不是简单的“代码行数多”，而是**实现、工具链、审计器、供应链、历史规则和测试框架同时增长，缺少持续淘汰机制**。最危险的趋势是：每遇到一个问题，就增加一个 helper、一个状态字段、一套 CMake 检查或一份新规范；很少回头删除旧路径。

Phase 18 必须反转这种演进方式：

- 每加入一个长期实现，就必须指出被替代的旧实现是否删除；
- 每增加一个 CMake 门禁，就必须指出它替代了哪项手工检查，以及它能证明什么；
- 每增加一种状态/缓存/映射，都必须证明不能复用现有状态；
- 每次架构拆分都要分别报告可维护性收益和真实 LOC 净变化；
- 不追求最少文件、最少类型或最少字符，而追求**最少的独立机制、最少的重复事实来源、最小的必要状态面和最短的可证明执行路径**。

Phase 18 的成功标准不是把工程压成最短，而是让 CineRTX 的每一行产品代码、每一条构建规则、每一个审计门禁都能说明：它为何存在、谁依赖它、如何验证它，以及什么条件下可以安全删除。


## 附录 A：Phase 17 关键证据入口

- [Phase 17 工作清单](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/01_Phase17_工作清单.md)
- [Phase 17 总体架构方案](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/03_Phase17_现状审查与后续架构演进方案.md)
- [桥接生命周期与并发安全](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/09_桥接生命周期与并发安全调研.md)
- [播放错误语义与状态机](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/10_播放错误语义与状态机调研.md)
- [帧代际与资源身份](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/11_帧代际与资源身份调研.md)
- [PipelinePlan 与 FrameDescriptor](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/12_PipelinePlan与FrameDescriptor一致性调研.md)
- [可观测性与性能治理](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/13_可观测性与性能治理调研.md)
- [静态审计器可信度](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/14_静态审计器可信度调研.md)
- [工具链与可复现构建](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/15_工具链与可复现构建调研.md)
- [工具链基线记录](https://github.com/zhaotong96/CineRTX/blob/main/docs/phase17/16_工具链基线与可复现构建记录.md)
