# CineRTX Phase 14 顶层架构演进与全栈缺陷根治领域专家咨询委托书

- **文档编号**：`CINERTX-P14-DELEGATION-001`
- **归档路径**：[`docs/phase14/01_CineRTX Phase 14 顶层架构演进与全栈缺陷根治领域专家咨询委托书.md`](./01_CineRTX%20Phase%2014%20顶层架构演进与全栈缺陷根治领域专家咨询委托书.md)
- **呈报主体**：CineRTX 项目总协调负责人（Coordinator）
- **受呈报方**：多媒体系统工程、实时图形合成与异构计算首席领域专家组（Chief Domain Experts & Architecture Board）
- **当前基线**：Commit `8dcf02f` / Tag `v0.5.0`（Phase 13 单 EXE 统一、动态 UI 与 60fps 播放器框架封板态）
- **实测门禁状态**：`AuditTypes = 33/35`（仅余 2 个名额）、`AuditSloc Core = 13,756 / 23,000`（Full = `34,214` / `151` 文件）、`AuditPrivacy = 0 violations`（`483` 文件）
- **最高委托原则**：**严禁跳过顶层调研直接局部打补丁；必须先完成最高层级系统调研（Top-Level Investigation）与总体程序架构设计（Unified Top-Level Architecture），再下沉展开各子系统具体实现方案与分波次施工路线。**

---

## 零、 委托背景与不可逾越的架构宪法约束

在 Phase 13（`v0.5.0`）合龙后，CineRTX 在产品实机体验、多任务生产管线、UI 交互精度、本地化协作以及历史遗留收编方面，集中暴露出一批需要**从系统架构层面通盘统筹**的核心缺陷与演进需求。为避免多线局部修补引发架构撕裂或击穿门禁，所有方案必须严格服从以下不可妥协的工程红线：

| 约束维度 | 当前锁定红线（只读核验基线） | Phase 14 顶层设计面对的张力 |
| :--- | :--- | :--- |
| **具名类型预算 (`cmake/AuditTypes.cmake`)** | 全仓 `include/`+`src/` 具名类/结构体上限 **35 个**，实测已用 **`33 / 35`**（仅余 **2 个**名额，`[DEC-009]`） | 可拖拽卡片管线、Shot-GOP 分组状态、UI 组件布局引擎、增强播放 FRUC 状态必须优先采用标准库组合、值语义元组/变体或表驱动实现，不得无序膨胀具名类型。 |
| **PE 静态 IAT 净空 (`cmake/AuditImports.cmake`)** | 物理 DLL 静态导入黑名单零容忍（`comctl32, uxtheme, d3d12, dxgi, ole32, shell32, dwmapi, comdlg32` 等禁止静态导入，`[DEC-018]`） | 组件库重构必须明确划分“通过 `sys_dynload` 动态复用 Windows 体系”与“D2D/DirectWrite 自研定制”的物理边界。 |
| **奥卡姆剃刀与“零开关”铁律 (`docs/TODO/README.md`)** | 严禁新增环境变量旁路、幽灵编译开关、非必要回退路径与 `.gitignore` 遮蔽 | 必须借本次顶层调研同步完成全仓编译开关与回退/兜底/备份路径的必要性审计。 |
| **代码规模与隐私安全 (`AuditSloc` / `AuditPrivacy`)** | Core Engine Pure SLOC 上限 **`23,000`**（当前 `13,756`）；隐私扫描全仓 **`0` 违规** | 全套设计文档、i18n 资产与代码不得出现任何本机绝对路径或冗余样板 Slop。 |
| **RIFE 既有稳定路径保护** | 用户明确裁定：**RIFE 路径目前不存在光流切镜果冻问题，RIFE 核心逻辑保持不变** | NVOFA 切镜分组（Shot-GOP）改造必须与 RIFE 路径正交隔离；`VSR -> FG` 实验拓扑不得破坏现有稳定基准。 |

---

## 一、 10 大核心问题与演进诉求的只读取证与委托要求

以下所有问题描述与代码坐标均来自对当前 `8dcf02f`（`v0.5.0`）仓库源码与构建脚本的直接只读核查。

### 议题 1：转码预览窗口竖屏预览超出画布被裁切（竖屏画布仍是横屏大小）

- **只读取证坐标**：
  - `src/shim/ngx_bridge/bridge_exports.cpp:252-267`：`ensurePreviewResources` 硬编码调用 `interop.create_shared_buffer_ring(kPreviewSlots, 960u, 540u, 4u, &error)`，将共享预览环物理锁死为 `960x540`（16:9 横屏尺寸，固定 `pitch = 3840`）。
  - `src/shim/ngx_bridge/bridge_exports.cpp:478-482`：`rtx_ngx_bridge_remaster` 内同样写死 `preview_w = preview_ptr ? 960 : 0`、`preview_h = preview_ptr ? 540 : 0`。
  - `src/gui/workstation_canvas.h:420-435`：`derivePreviewDimensions` 从 `resource_bytes` 和 `pitch` 反推尺寸，在 `src_w/src_h` 无法突破横屏环形缓冲物理包络的情况下，竖屏帧写入与采样出现裁切/溢出。
- **委托专家解决**：
  1. 重新设计跨进程/跨 API 的动态预览缓冲几何契约：当输入/输出为竖屏（如 `1080x1920`、`2160x3840`）、方屏或超宽屏时，共享预览环应如何按目标宽高比自适应分配或动态调整有效采样包络（`preview_w x preview_h`），并在任务切换画幅时安全重建或复用缓冲池？
  2. 确保 `launchPackV2` 写入端与 `preview_tone_map_cs.hlsl`（Letterbox/Pillarbox）消费端的 `srcSize`、`pitch` 严格一一对应，实现任意画幅转码预览零裁切、不变形。

### 议题 2：同时转码 2 个视频时第 1 个视频使用 `60 NVOFA`（多视频队列状态与并发调度诊断）

- **只读取证坐标**：
  - `src/core/job_queue.cpp:199-245`：`EncoderJobQueue` 目前仅维持单 `worker_thread_` 串行循环消费任务，尚无真正受控的多视频并行/流水线并发调度模型。
  - `src/gui/rtx_gui.cpp:349-370`（`syncActivePendingJobs`）与 `763-777`（`WM_DROPFILES`）：拖入或入队多视频时，依赖 `activeSyncIds` 集合同步 UI 参数；`rtx_gui.cpp:439-452` 仅在启动前对 `Pending` 任务做 RIFE 字符串预检，缺乏每任务独立配置文件快照、运行时引擎状态隔离与队列项直观回显。
- **委托专家解决**：
  1. 从架构根源排查并解释：在同时转码/连续入队 2 个视频的场景下，为何第 1 个视频会保留或落入 `60-nvofa`（包括 UI `collectProfileFromUi` / `activeSyncIds` 同步时机、默认 Profile 初始化、`validateAndNormalizeProfile` 规范化或双任务间 `HwTranscodeOptions` 状态残留）。
  2. 给出多视频队列的顶层设计：明确“多任务独立参数隔离 + 串行/受控并发执行（含 VRAM 水位仲裁与单预览焦点切换机制）”的确定性状态机，杜绝任务间参数互相污染。

### 议题 3：播放器已具备基础功能，但完全没有插帧效果

- **只读取证坐标**：
  - `src/core/ngx_remaster.cpp:111-203`（`createHeadlessPreviewSink`）：播放路径创建的无头桥将 `config.vsr_quality = 0; config.enable_truehdr = 0;` 写死，且 `present_fn` 仅调用 `loader->playbackPack(...)` 将 NVDEC 原始解码帧直接写入预览槽。
  - `src/core/playback_session_video.cpp:151-167`（`presentFront`）：按原始解码帧 `deadline_flicks` 直接调用 `sink.first(frame, ...)` 送呈，**播放链路 0% 接入 NVOFA/RIFE 插帧、VSR 超分与 TrueHDR**。
- **委托专家解决**：
  1. 设计硬实时 AI 增强播放器的完整架构：在 `MediaPlaybackSession` 与视频渲染沉没器之间插入确定性的 **FRUC（60fps/120fps 插帧）+ VSR + TrueHDR** 实时处理阶段。
  2. 重点攻克三大实时难题：(a) 源帧率（23.976 / 24 / 25 / 29.97 / 30 fps）向显示器目标帧率（60fps / 120fps）的精确时间轴重映射与 `alpha` 生成；(b) `WasapiAudioOutput` 主时钟在插帧流水线下的 A/V 零漂移同步，以及 `Seek`、`Pause`、`StepForward/StepBackward` 后的插帧参考帧历史清空与无卡顿恢复；(c) 16.67ms（60fps）帧周期预算下的算力与显存实时门控。

### 议题 4：播放器不需要绿色竖线来对比

- **只读取证坐标**：
  - `src/gui/preview_viewport.h:136`：`PreviewViewport` 默认成员初始化 `float split_ratio_ = 0.5f;`。
  - `src/gui/preview_viewport.cpp:696`：`const bool split_on = split_ratio_ > 0.0f && split_ratio_ < 1.0f;`。
  - `src/gui/shaders/preview_tone_map_cs.hlsl:186-193`：只要 `splitOn != 0u`，Compute Shader 即在画面中央绘制 `float3(0.463, 0.725, 0.0)` 的 NVIDIA 绿色分割竖线。由于播放器模式并未关闭分割线，导致播放画面被绿色竖线强行劈开。
- **委托专家解决**：
  - 明确规范 `PreviewViewport` 的模式语义分离（`EncoderCompare` vs `PlayerClean`）：在播放器模式下物理关闭 `splitOn` 与绿色分割线绘制及鼠标拖拽分割交互，仅在需要 A/B 对比的转码预览场景按需激活。

### 议题 5：全仓残留编译开关审计（类似 `RTX_BUILD_TESTS`）

- **只读取证坐标**：
  - 对 `CMakeLists.txt` 与 `cmake/*.cmake` 的只读扫描显示：`RTX_BUILD_TESTS` 等旧式测试构建开关已移除（`CMakeLists.txt:667-689` 无条件编译 `rtx_tests`）。
  - 但全仓仍存在多处条件编译宏与构建期路径分支：`RTX_HAVE_NGX_SDK`（`src/shim/ngx_bridge/bridge_exports.cpp:42, 392` 等多处无 SDK 桩分支）、`RTX_EMBEDDED_SHIM`（`include/rtx/nvidia_shim.h:66`）、`RTX_SHIM_STATIC` / `RTX_SHIM_EXPORTS`（`include/shim/rtx_shim_abi.h:17-19`）、`RTX_HAVE_SYSTEM_CUDA_HEADER`（`src/shim/loader/nv_func_tables.h:9`）等。
- **委托专家解决**：
  - 依据 `docs/TODO/README.md` §1“奥卡姆剃刀与绝无冗余开关”铁律，对上述全部残留条件编译宏及静态/动态编译开关进行一次全面“去开关化”裁决：明确哪些是不可替代的结构性 ABI/工具链边界，哪些属于可合并拔除的冗余开关或死桩路径。

### 议题 6：NVOFA 场景切换果冻效应严重——基于“类 GOP”思想分组处理补帧（RIFE 保持不变）

- **只读取证坐标**：
  - `src/shim/ngx_bridge/bridge_exports.cpp:714-758`：`rtx_ngx_bridge_interpolate_nv12` 目前仅对相邻帧对 `(prev_nv12, curr_nv12)` 执行单次 `8x8` block-SAD 评估（`evalBlockSadSceneCut`）。一旦遇到快速渐隐、闪光、局部大幅度运动或阈值边缘切镜，仍会对跨镜头两帧强行调用 `nvOFExecute` 与 `launchNvofWarpNv12`，且 NVOFA 硬件上下文未按镜头组重置，产生严重的空间扭曲与“果冻效应”。
  - 用户明确要求：**仅针对光流法 NVOFA 进行改造；RIFE 不存在此问题，RIFE 路径保持不变。**
- **委托专家解决**：
  1. 设计基于**“类 GOP 镜头分组（Shot-GOP）”**的 NVOFA 补帧架构：在解码与 NVOFA 调度之间引入前瞻帧窗/分组器，将视频流切分为同质镜头组 `ShotGroup_k = [F_start, ..., F_end]`。
  2. 明确分组与边界规则：组内共享连续光流估计与时域状态；跨组边界（切镜点）严格禁止在 `F_end` 与下一组 `F'_start` 之间生成插值帧（改为边界帧确定性重复或洁净切换），并强制执行 NVOFA 引擎内部状态/历史缓存复位，彻底消灭跨镜头光流拉扯。
  3. 升级切镜检测算子（如亮度直方图差异 + 空间分块 SAD 分布 + 闪烁/淡入淡出抑制），降低误检与漏检率。

### 议题 7：Win32 UI 组件库粗糙（Label 自动换行等）与 Windows 原生复用边界设计

- **只读取证坐标**：
  - `src/gui/rtx_gui.cpp` 与 `src/gui/workstation_canvas.cpp` 当前仍大量依赖硬编码坐标与原生基础控件（`STATIC`、`EDIT`、`BUTTON`、`COMBOBOX`、`LISTBOX`），缺少基于字形测算的 `Label` 自动换行（Word Wrap）与动态行高自适应、垂直滚动容器、现代卡片与矢量状态反馈，中英文切换或 DPI 变化时易发生文字截断或控件挤压。
- **委托专家解决**：
  1. 在严守 `AuditImports`（禁止静态导入黑名单物理 DLL）与 `AuditTypes (<=35)` 的前提下，制定**“Windows 原生复用 vs 定制自研”**的清晰分层决策矩阵：
     - **必须复用 Windows 体系（经 `sys_dynload` 动态加载）**：DirectWrite（文本测算与自动换行排版）、Direct2D（抗锯齿矢量卡片/圆角/阴影）、DWM（暗色标题栏/边框圆角）、Common Item Dialog、TaskbarList3、原生 Edit/IME 文本输入宿主。
     - **必须高水准定制自研**：支持 `MeasureText(maxWidth)` 自动换行撑高与回流布局（Flex/Flow Layout）的 `Label`/检查器行模型、可滚动面板、现代下拉/开关/滑块、队列卡片与管线节点画布。
  2. 给出不增加（或极少占用）具名类型预算的轻量数据驱动 UI 架构方案。

### 议题 8：可拖动卡片式交互，探索“先超分再插帧（VSR -> FG）” vs “先插帧再超分（FG -> VSR）”

- **只读取证坐标**：
  - `src/core/hw_transcode_stages.cpp:185`：源码当前硬编码 `const bool use_fg_first = true;`，强制所有转码管线走“先 FG 插帧，再 VSR 超分”，实际上封死了用户对 `VSR -> FG`（超分后插帧）的测试与对比通道。
- **委托专家解决**：
  1. **交互设计**：设计一套“可拖动的卡片式管线交互（Draggable Pipeline Card UI）”，将处理阶段抽象为可拖拽排序、可开关、可展开参数的阶段卡片（例如：`[解码]` → `[VSR 超分]` ⇄ `[FG 补帧]` → `[TrueHDR / 3D LUT]` → `[编码]`），拖拽换序后即时更新管线拓扑与显存/耗时预估提示。
  2. **底层引擎双拓扑设计**：彻底解除 `use_fg_first = true` 硬编码，完整打通并对比 `FG -> VSR` 与 `VSR -> FG` 两条物理数据流。重点评估“超分后再插帧（如 1080p -> VSR 4K -> 4K FG）”在显存占用、RIFE 分块/降采样因子（`scale=0.5f` vs 原生 4K）、NVOFA 网格精度以及画质边缘稳定性（抗锯齿/细节保留）上的工程权衡与安全门禁。

### 议题 9：面向外部译者的工程化 i18n 方案（以行为单位或 JSON）

- **只读取证坐标**：
  - `include/rtx/i18n.h` 与 `src/core/i18n.cpp` 当前将所有双语文本硬编码在 C++ 静态数组 `kTableW` 中，且与 `src/gui/workstation_canvas.cpp:206-241` 的 `chromeText` 并存，外部译者无法脱离 C++ 代码进行独立翻译、校验或新增语种。
- **委托专家解决**：
  - 设计一套**对外部译者友好（以行为单位或标准 JSON 格式）**且兼顾 CineRTX 单 EXE 绿色发布/零运行开销约束的 i18n 全栈方案：
    1. 确定外部翻译文件格式规范（如扁平有序 JSON `locales/zh-CN.json`、`locales/en-US.json` 或按行对照格式，支持占位符 `{0}`、`{fps}` 与上下文注释/状态追踪）。
    2. 设计从外部 JSON 到运行时消费的闭环机制（构建期 CMake 原生编译/校验生成 + 可选运行时外挂语言包热加载覆盖），并统一收编 `chromeText`、CLI 帮助与 WebUI 词典，彻底消除双裂。

### 议题 10：全面收编 `docs/TODO/README.md` 残留待办项

- **只读取证坐标**：`docs/TODO/README.md` §3 与 Phase 13 归档映射表尚有以下 7 项未闭环待办：
  1. **全仓回退路径 / 兜底路径 / 备份路径必要性审计**（2026-11-27 用户登记 TODO）：逐文件清查源码、CMake 与工具脚本中的各类 fallback/兜底/备份路径，依据奥卡姆剃刀原则论证不可替代性并拔除冗余旁路。
  2. **融合高可读 `SPEC.md`**（2026-11-27 用户登记 TODO）：将分散在架构文档与各 Phase 规范中的核心契约、状态机与门禁红线收敛为单一高可读权威规格书 `SPEC.md`。
  3. **FFmpeg 8.x 主线演进评估**：评估静态白名单裁剪体系向 FFmpeg 8.x 演进的 API 兼容性与收益风险。
  4. **Nsight Systems 线程级零拷贝线级证据补全**：产出独立于进程内计数的 PCIe 流量画像，闭合零拷贝硬件证据链。
  5. **HDR10 物理徽标现场确认与 Color Matrix 闭环**。
  6. **2 小时 Soak 长稳压测纳入常规硬件资格认证门禁**。
  7. **Linux 无头 Headless 形态评估**。
- **委托专家解决**：
  - 在 Phase 14 总体规划中对上述 7 项进行明确分层定位：将“全仓回退路径审计”与“融合 `SPEC.md`”直接纳入 Phase 14 核心架构交付波次；对其余 5 项（FFmpeg 8.x、Nsight 证据、HDR10 物理徽标、2h Soak、Linux 无头）明确准入条件、验证方法与里程碑归属。

---

## 二、 附加专项核验任务（Verification Tasks）

除上述 10 项架构演进与缺陷根治议题外，现附带 **2 项产品能力足量完成度专项核验任务**，请领域专家组结合当前基线代码与真机表现给出明确核验裁决（已足量完成 / 局部残缺 / 存在断环）及补齐方案：

### 核验任务 A：Encoder 模式动态多任务队列（独立参数 + 异构文件数动态增减）

- **只读取证坐标**：
  - 底层能力：`include/rtx/job_queue.h:104-124` 已声明 `enqueueJob`、`updatePendingJob`、`removeJob`、`moveJob`、`setJobOutputMode`、`removeJobInput`、`moveJobInput`。
  - 前端与交互缺口：`src/gui/rtx_gui.cpp:71, 163, 593-640` 仅提供 `IDC_BTN_QUEUE_ADD / REMOVE / CLEAR` 与单行 `IDC_LST_QUEUE`（`LISTBOX`），**未暴露单个任务内部文件列表的动态增删（`addJobInput`/`removeJobInput`/`moveJobInput`）与 `JobOutputMode` 切换控件**；且队列选中项参数回显与 `activeSyncIds` 隔离机制在多任务增减、参数独立配置时是否仍存在误覆盖风险，需穿透复核。
- **核验要求**：逐层核验“核心队列数据结构 → 运行期并发/串行增删改 → Win32 GUI/WebUI 交互控制面”，判定当前是否已足量支持“随时动态增减任务、每任务独立文件个数（1 个或多个）与独立转码参数”，并给出缺失交互与状态隔离的补全设计。

### 核验任务 B：编码码控模式（`CQ`、`QP` 与纯 CPU `CRF` 模式）

- **只读取证坐标**：
  - 架构与 Schema：`src/core/param_schema.cpp:196-221, 304-356` 声明支持 `cq`、`qp`、`crf` 以及 `av1_cpu` / `hevc_cpu`。
  - 编联与合规现状：`cmake/RtxFfmpegStatic.cmake:302-307` 与 `src/io/cpu_video_encoder.cpp:58-60` 注明因 GPL 隔离红线已移除 `libx265`，仅编联纯 LGPL+BSD 的 `libsvtav1`（`av1_cpu`）；然而 `param_schema.cpp:196, 220, 304` 仍放行 `hevc_cpu`，可能导致运行时 `avcodec_find_encoder_by_name` 失败。
- **核验要求**：全面核验 `NVENC CQ`、`NVENC QP` 与纯 CPU `CRF`（`libsvtav1`）在 **GUI 控件暴露与校验范围（`0..63` vs `0..51`）→ `param_schema` 映射 → `HwTranscode` / `CpuVideoEncoder` 编码器真执行 → 输出码流实测** 全链路的完成度，明确 `hevc_cpu` 残留入口的处理裁决，确保三大码控模式均达到生产级可用闭环。

---

## 三、 专家交付物要求（Deliverables）

请首席领域专家组遵循**“先最高层级调研，再总体程序架构设计，最后分模块细化实现”**的顺序，在 `docs/phase14/` 目录下产出一份极具深度与可落地性的总体方案文档（建议命名 `02_CineRTX Phase 14 顶层调研与全栈架构设计方案书.md`），内容须涵盖：

1. **最高层级系统调研与因果总图**：对上述 10 项议题进行跨子系统耦合分析（预览缓冲、队列状态机、播放器时序、NVOFA Shot-GOP、VSR/FG 双拓扑、D2D/DirectWrite 组件库、i18n SSOT、回退路径审计），给出全局因果诊断矩阵。
2. **Phase 14 总体程序架构设计**：包含核心数据流与控制流架构图（Mermaid）、`AuditTypes (<=35)` 名额分配预算、`AuditImports` 动态加载边界表、以及全仓去开关/去冗余回退的清洗蓝图。
3. **分模块深度设计规格**：逐一给出议题 1–10 的精确数据结构、状态机转换、Shader/CUDA/D3D12/NVOFA/DirectWrite 接口契约与边界保护条件（明确 RIFE 保持不变）。
4. **分波次施工路线与验收门禁**：规划可直接拆解为执行施工单的正交波次（Wave 0 ~ Wave N），并为每一波次设定可量化、可真机复现的客观验收门禁（含 2h Soak 与 Nsight Profiling 门禁）。

---

**呈报人**：CineRTX 项目总协调负责人  
**日期**：2026-11-27
