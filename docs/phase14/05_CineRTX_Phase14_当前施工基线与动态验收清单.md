# CineRTX Phase 14 当前施工基线与动态验收清单

- **记录日期**：2026-11-29
- **用途**：记录 Phase 14 的工作范围、交接入口、阶段状态和当前可变门禁快照。
- **代码基线参考**：`70cc69a docs: scope i18n contract to Phase 14`；本次修订的未提交改动见 Git 状态，执行任务时按目标工作树重新确认 HEAD 和现有改动。

## 1. 文档分工

- [`docs/SPEC.md`](../SPEC.md) 维护跨阶段长期有效的工程原则、架构边界和接口契约。
- [`04_全栈架构根治、专项核验裁决与分波次施工总方案.md`](04_全栈架构根治、专项核验裁决与分波次施工总方案.md) 提供 Phase 14 的技术方案与 Wave 0–5 施工路线。
- 本文维护施工期工作项、当前代码入口、阶段状态和会随 CMake/CI 调整的门禁值与命令。
- [`TODO.md`](../TODO.md) 维护当前开放任务与责任人交接状态。

每个 Wave 启动时，从当前源码、CMake、CTest Preset 和 CI workflow 刷新本文的状态与门禁快照。接口和工程原则继续按 SPEC 执行。

## 2. Phase 14 工作项

| 工作流 | 施工口径 | 主要验收证据 |
|---|---|---|
| 任意画幅预览 | 用 frame descriptor 表达 active rect、物理 pitch 和容量；按目标容量执行有界缩放 | 横屏、竖屏、方屏、超宽屏下画面无裁切与拉伸，记录格式和尺寸 |
| 多任务队列隔离 | 入队时冻结 Profile；Inspector 显示当前编辑目标；参数编辑限定在明确目标 | 两个参数、文件数不同的任务并发时互不串扰，记录目标选择和 job 快照 |
| 播放与转码预览 | 分开表达 PlayerClean 与 EncoderCompare；播放器接入真实解码、插帧、呈现链 | 播放、暂停、Seek、Step 验证帧序、画面和 A/V 时序；Compare 模式单独验证分割线 |
| NVOFA Shot-GOP | 在切镜、爆闪、黑场和 discontinuity 边界识别 temporal state 并重置；保持 RIFE 独立契约 | 夹具验证跨镜插值调用、组首帧 temporal hints、VSR 状态及关键帧行为 |
| VSR/FG 拓扑 | 让 UI 拓扑与执行 DAG 一致；候选顺序携带对应后端验证证据 | 固定素材记录吞吐、VRAM、PSNR/SSIM/VMAF 与测试参数 |
| Win32 组件布局 | 分离测量、布局与绘制；语言或 DPI 改变时重新测量和布局 | 多语言、多 DPI、长文案与窄窗口场景的换行、裁切和重叠结果 |
| 全栈 i18n | CLI/Win32 共享 locale catalog；WebUI 从 schema 读取同一词条集；译文由 locale JSON 管理 | CMake locale 校验、生成、CLI/Win32 切换、schema 导出、WebUI 接线和译者审校记录 |
| 编译宏与恢复路径盘点 | 按生产调用、链接边界和真实故障场景逐项登记；每个回退路径写清触发与终止条件 | 宏/路径清单、删除或保留理由、对应自动化或实机证据 |
| CPU 码控与动态队列 | 以当前参数 schema、编码器能力和 Job API 闭合控制面与执行面 | 编码器、参数范围、输出码流和多任务状态的自动化及实机记录 |
| 文档收口 | 每项施工同步更新 TODO 和对应接口材料；实现状态与验收证据分开记录 | 当前源代码、CI/CTest 和实机材料链接 |

## 3. i18n 工程师与译者入口

### 当前实现入口

Phase 14 i18n 的资产格式、运行时接口与跨端消费约定见[专项接口与交接文档](06_CineRTX_Phase14_i18n_接口契约与工程师交接.md)。

- 翻译源文件：`locales/*.json`（18 个语种，键集与 `locales/en-US.json` 一致）；运行期目录已接入全部 18 个语种。
- ID 与运行时 API：`include/rtx/i18n.h`、`src/core/i18n.cpp`。
- 配置校验与代码生成：`cmake/ValidateLocales.cmake`、`cmake/GenerateI18n.cmake`；生成文件位于构建目录。
- CLI/Win32 调用点：`src/cli/`、`src/gui/`，用户可见文案通过 `StrId` 进入共享 catalog。
- WebUI 调用入口：`CineRTX --schema-json` 与 `/api/schema` 中的 `i18n.<lang token>`（18 个键）；页面语言 token 为 `state.ui.lang`（短 token，如 `en`、`zh`、`ja`），DOM 文本使用安全 text API。

### 当前交接状态

- CLI 与 Win32 已接入共享 locale catalog；工程验证任务见 TODO。
- WebUI 已将 `webui/app.js` 的自有中英文案迁移到 schema 导出的 `i18n` 数据（`index.html` 中文回退文本已移除），并按 `state.ui.lang` 更新页面；浏览器页面级验证通过（控制台无错误、英文切换、schema 失败横幅）。
- 译者审校 `locales/zh-CN.json` 中 `draft` 条目，保持 key、context 和命名占位符集合与英文源一致；通过审校后标为 `reviewed`，发布前标为 `final`。
- 集成验收覆盖 JSON 校验/生成、命名占位符、CLI/Win32 语言切换、schema 导出、WebUI DOM 刷新及发布状态门禁。

工作项负责人和完成状态以 [`TODO.md`](../TODO.md) 为准。

## 4. 当前构建与门禁快照

以下数值由 2026-11-28 工作树中的 CMake 和 CI 配置核对。源码配置与 CI workflow 是实际执行依据；Wave 启动时同步刷新快照。

| 检查 | 当前配置快照 | 配置来源 |
|---|---|---|
| 构建基线 | CMake 3.25；`cxx_std_23`；MSVC 使用 `/std:c++latest`、`/W4 /WX /utf-8` | `CMakePresets.json`、`CMakeLists.txt`、当前 toolchain |
| 具名类型 | 最多 35 个；计入类型有逐项必要性说明 | `cmake/AuditTypes.cmake` |
| Core Engine Pure SLOC | 最多 23,000 行 | `cmake/AuditSloc.cmake` |
| Windows 主程序静态导入 | 物理 DLL 上限 1 个，当前允许 `kernel32.dll`；API Set 当前允许 `api-ms-win-core-synch-l1-2-0.dll` | `cmake/AuditImports.cmake` |
| 隐私、许可证、接口守卫 | 运行当前 CMake audit；隐私结果要求 0 项违规 | `cmake/AuditPrivacy.cmake`、`cmake/AuditSpdx.cmake`、`cmake/ContractGuard.cmake`、CI workflow |

### Windows MSVC/Ninja 常用验证

    cmake --preset windows-msvc-ninja
    cmake --build --preset windows-msvc-ninja
    ctest --preset windows-msvc-ninja --output-on-failure

### 当前静态门禁命令

    cmake -P cmake/AuditSpdx.cmake
    cmake -P cmake/AuditTypes.cmake
    cmake -P cmake/AuditSloc.cmake
    cmake -P cmake/AuditPrivacy.cmake
    cmake -P cmake/ContractGuard.cmake
    cmake -DTARGET_BIN=<CineRTX.exe 路径> -P cmake/AuditImports.cmake

CI workflow 中的平台矩阵、preset、构建目录及目标文件由当前配置生成；本表随这些配置同步更新。GPU 画质、零回读、HDR 呈现、A/V 漂移和持续运行结论由指定硬件上的实测记录支持。静态审查、自动化和实机证据分别登记。

### 4.1 指定硬件登记

| 项目 | 登记值 |
|---|---|
| 角色 | SPEC §6 指定硬件：本机开发工作站（不登记主机名与用户信息） |
| 操作系统 | Windows 11 Pro |
| GPU | NVIDIA GeForce RTX 5060 Laptop GPU，8151 MiB |
| 驱动 | 621.40 |
| CUDA（UMD） | 13.5 |
| TensorRT | 10.13.3.9 |
| RTX Video SDK | 1.1.0 |
| Optical Flow SDK | 5.0.7 |
| FFmpeg | release/7.1（子模块 `98581d54`） |
| 工具链 | CMake 4.3.1；MSVC（Visual Studio 18 Community）；Ninja，preset `windows-msvc-ninja` |
| 登记状态 | 本机探测值（2026-11-29），待项目负责人确认 |

## 5. Wave 收口记录

Wave 0–5 的任务拆分和方案详见 04 号施工总方案。每个 Wave 完成时在对应验收记录中列出：

1. 实际修改的接口、代码路径与调用者。
2. 构建、自动化门禁及设备条件。
3. PASS/FAIL/SKIP 结果、原始日志或实测文件位置。
4. 尚待推进的任务及其 TODO 条目。

本文件记录施工入口与可变快照，不声明未执行的构建、测试、CI 或实机验证结果。
