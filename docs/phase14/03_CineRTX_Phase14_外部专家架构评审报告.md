# CineRTX Phase 14 外部领域专家架构评审与总体方案裁决

- **项目**：`zhaotong96/CineRTX`
- **评审身份**：外部领域专家 / 媒体系统与异构计算架构评审
- **评审基线**：`main` / `8dcf02f3f02f6e7291ea415ff9c99b2016e656ec` / `v0.5.0` / Phase 13
- **评审日期**：2026-11-27
- **输入材料**：Phase 14 委托书 `CINERTX-P14-DELEGATION-001`；02 号顶层调研报告
- **评审性质**：只读源码评审与总体设计；未修改仓库、未创建分支、未提交代码

---

## 0. 评审结论与批准边界

### 0.1 总体结论

**建议有条件批准 Phase 14 的总体方向，但不批准照搬 02 号报告的全部实现细节。** Phase 14 的核心不应是 10 个缺陷逐条打补丁，而应是把 CineRTX 从“固定 16:9、单任务串行、硬编码处理顺序”的工具，演进为“任务参数隔离、拓扑可验证、实时播放独立编排、多画幅 UI 与统一本地化”的媒体工作站。

02 号报告提出的 L1 硬件互操作、L2 媒体计算、L3 会话编排、L4 UI 四层模型是正确的方向。需补上四项基础契约，才能把这四层真正隔离：

1. **Frame Descriptor 契约**：逻辑有效矩形、物理 stride、像素格式、色彩元数据、时间戳、资源生命周期必须明确，禁止从资源字节数反推宽高。
2. **Immutable Job Snapshot 契约**：每个 Job 入队时冻结其输入列表、Profile、输出策略；参数编辑必须指向明确的任务或明确选择的任务集合。
3. **Pipeline Graph 契约**：UI 展示的拓扑必须与真正执行的 DAG 一一对应；非法排序在提交前拒绝，不能只有卡片换位而底层仍走旧顺序。
4. **Temporal Epoch 契约**：NVOFA、FRUC、VSR、播放器缓冲队列与时间线操作共享明确的 discontinuity/epoch 语义；RIFE 仍作为独立稳定路径保护。

### 0.2 五项必须修正的 02 号报告结论

| 议题 | 02 号报告中的风险点 | 本次裁决 |
|---|---|---|
| NVOFA Shot-GOP | 把现状描述得像完全没有分组基础 | 已存在 `ShotGroupSegmenter` 及相关检测函数，但当前主 NVOFA 插帧调用链未接入；应复用、接线、补测试，而不是另起炉灶 |
| NVOFA temporal hints | 只提出在新镜头首对帧禁用 temporal hints | 当前 `NvofEngine::execute()` 每帧都设置 `disableTemporalHints = 1`；应改为组内启用、跨镜/Seek/断流/几何变化后的首对帧禁用 |
| Shim 宏清理 | 建议删除 `RTX_SHIM_STATIC`、`RTX_EMBEDDED_SHIM` 等宏 | 这些宏正服务于静态嵌入的 `rtx_shim_static` 及 DLL 导入/导出边界，不能简单删除 |
| 队列参数串扰 | 倾向于认定 `activeSyncIds` 是全队列广播污染 | `activeSyncIds` 是当前参数面板的编辑目标集合；入队即快照已存在。重点是默认参数、目标集合变化和“编辑是否自动同步”的 UI 语义 |
| Preview pitch | 将竖屏有效行宽写成物理 pitch | 线性 Buffer 的物理 stride 由分配容量确定；`active_w` 与 `physical_pitch` 必须分离 |

### 0.3 当前评审不能替代的证据

本次通过 GitHub 默认分支源码核对了结构、调用与配置实现，但没有在项目 Windows 构建机和目标 GPU 上执行编译、媒体回归、Nsight 采集或 2 小时 Soak。因此：

- 源码结构结论可作为 Wave 0 施工输入。
- `60 NVOFA` 的单次复现根因仍需在目标工作站按任务 ID 打日志验证。
- 两种 VSR/FG 顺序的画质优劣不能由吞吐公式决定，必须同片源 A/B 实测。
- 播放器是否达到 60/120 Hz 平滑输出、长时 A/V 漂移、TDR 与显存稳定性，均需真机证明。

---

## 1. 评审基线、证据等级与项目红线

### 1.1 基线一致性

GitHub `main` 当前 HEAD 为 `8dcf02f3f02f6e7291ea415ff9c99b2016e656ec`，与委托书声明的 `8dcf02f` / `v0.5.0` Phase 13 基线一致。本评审以此提交为源码事实基线。

### 1.2 证据等级

| 标记 | 含义 | 可用于何种决定 |
|---|---|---|
| **S：源码事实** | 当前提交中可直接定位到的代码、配置或函数调用 | 可直接形成接口/施工项 |
| **A：架构推论** | 由当前数据流、状态机或底层 API 约束推导 | 可形成设计，但须通过测试验证 |
| **H：硬件/实机待验证** | 依赖特定 GPU、驱动、SDK、媒体内容、显示器或操作系统的结果 | 不得在未测前写成已完成 |

### 1.3 必须继续遵守的红线

| 约束 | 当前基线声明 | 本次处理原则 |
|---|---|---|
| AuditTypes | `33/35` | 最多新增一个具名类型 `UiNode`，最终目标 `34/35`，保留一席余量；任何其他类型增长须先做类型预算置换 |
| AuditImports | 黑名单系统 DLL 不得静态导入 | 新增 DirectWrite/Direct2D/DWM 等接口走既有动态加载边界；不得为了组件库破坏 PE IAT 红线 |
| Core Pure SLOC | 上限 `23,000`，基线 `13,756` | 以复用现有工具函数、元组和值语义方式解决，禁止框架式堆叠 |
| AuditPrivacy | `0` 违规 | 日志、测试 fixture、文档和生成资产均不得泄露本机绝对路径或隐私信息 |
| RIFE | 当前稳定路径保持不变 | NVOFA Shot-GOP 改造不可侵入 RIFE；拓扑实验应独立受控，默认不改变 RIFE 行为 |
| 零开关 | 禁止新增非必要产品构建开关 | 不新增 `RTX_BUILD_*`、环境变量旁路或幽灵回退路径；必要的 ABI/平台/SDK 宏有明确保留白名单 |

---

## 2. 最高层级系统诊断：真正的问题是跨层契约不完整

### 2.1 因果诊断矩阵

| 问题表象 | 直接源码事实 | 更深层的架构原因 | 影响域 | 正确修复层级 |
|---|---|---|---|---|
| 竖屏预览裁切 | 共享预览环固定 `960x540`；bridge 对外报告固定尺寸；消费端 `derivePreviewDimensions` 反推几何 | 生产者、共享 Buffer、消费 Shader 没有统一 Frame Descriptor；逻辑尺寸与物理 stride 混用 | NV12/P010 打包、D3D12/CUDA 共享内存、PreviewViewport | L1/L2 帧描述符契约 + L4 消费 |
| 第 1 个任务落到 `60 NVOFA` | `TranscodeProfile` 默认 `fps_mode=60-nvofa`；入队冻结 Profile；`activeSyncIds` 控制哪些 Pending 任务跟随 UI 改动 | UI 的草稿 Profile、当前选中任务、批量编辑集合和已入队快照语义不够显式 | GUI、JobQueue、Profile normalize、pipeline dispatch | L3 控制面语义 + 任务级日志 |
| 播放器无插帧 | `createHeadlessPreviewSink` 把 VSR/TrueHDR 置零；`presentFront` 直接呈现解码帧 | 播放会话与离线 Remaster Pipeline 尚未共享一个可调度的实时增强子图 | Player session、FRUC、VSR、音频主时钟、呈现 | L3 播放会话 + L2 realtime subgraph |
| 绿色分割线 | `split_ratio_` 默认 0.5；Shader 按 `splitOn` 绘制绿色线 | PreviewViewport 没有明确的消费模式语义 | Encoder preview、Player | L4 视口模式 |
| 条件编译开关疑虑 | `RTX_BUILD_TESTS` 不存在；若干 Shim 宏参与实际链接与导出；CUDA Header 宏只留注释 | 将“编译分支”混同于“可选产品功能开关” | CMake、PE IAT、单 EXE/Bridge 部署 | Wave 0 编译边界审计 |
| NVOFA 切镜果冻 | 已有 pair-wise 8x8 SAD 检查；`ShotGroupSegmenter` 函数存在但未接入；`disableTemporalHints=1` 每帧设置 | 只有局部帧对检测，没有持续镜头组状态；硬件时域预测被全程禁用，状态语义也不统一 | NVOFA、VSR、播放/转码 discontinuity | L2 NVOFA 分支 |
| Label 不换行 | 固定坐标、固定行高；没有统一测量—布局阶段 | UI 组件缺少字体测量与内容驱动布局 | Win32 GUI、DPI、i18n、JobCard/PipelineCard | L4 组件/布局引擎 |
| VSR/FG 顺序不可试 | Profile 已有 pipeline order 字段；实际 RIFE 初始化里仍出现 `const bool use_fg_first = true` | UI 配置、Profile 到 Options、实际帧执行路径不是一套已验证 DAG | Profile、RIFE/NVOFA、VSR、FG、HDR、编码 | L2 topology compiler + L3 immutable plan |
| 外部翻译困难 | C++ `kTableW`、`chromeText()`、WebUI 字典并存 | 本地化没有统一源文件及生成闭环 | GUI、CLI、WebUI、Profile schema | L4/构建期资产生成 |
| TODO 自相矛盾 | TODO 一处声称无待办/历史项闭环，另处列远期未完成事项 | TODO 状态、阶段归属和实际代码状态没有统一追踪 | 全仓治理、Phase 15 路线 | Wave 0 清单重整 + Wave 5 收官 |

### 2.2 系统主因果图

```mermaid
flowchart TD
    UI[Win32 GUI / WebUI] -->|草稿与编辑目标| JOB[Job Queue / immutable Job Snapshot]
    JOB -->|Job-specific Profile| ORCH[Session Orchestrator]
    ORCH -->|Validated Pipeline Plan| MEDIA[Media Compute Graph]
    MEDIA --> DEC[NVDEC / Software Decode]
    DEC -->|Frame Descriptor + PTS| FRUC[FRUC Router]
    FRUC -->|NVOFA branch| SHOT[Shot Boundary / Shot-GOP State]
    FRUC -->|RIFE branch - unchanged| RIFE[RIFE TRT path]
    SHOT --> NVOF[NVOFA Execute + Warp]
    NVOF --> VSR[VSR]
    RIFE --> VSR
    VSR --> COLOR[TrueHDR / LUT / Color Domain]
    COLOR --> SPLIT{Output Consumer}
    SPLIT -->|Encode| ENC[NVENC / CPU SVT-AV1]
    SPLIT -->|Playback| PLAY[Playback Frame Scheduler]
    PLAY --> PRESENT[PlayerClean Preview]
    ENC --> PREVIEW[EncoderCompare Preview]
    PREVIEW --> VIEW[Shared Frame Ring / Viewport]
    PRESENT --> VIEW
    ORCH --> RESOURCE[VRAM Budget / NVENC Capability / Worker Admission]
    RESOURCE --> ORCH
    I18N[Locale Source + Validator + Generator] --> UI
    I18N --> CLI[CLI]
    I18N --> WEB[WebUI]
```

**依赖原则**：L4 只提交意图并显示状态，不持有媒体引擎对象；L3 创建会话、冻结参数并协调资源；L2 执行已经验证的数据图；L1 管理设备、共享资源、驱动 API 与物理生命周期。不得让 GUI 直接控制 NVOFA context 或 CUDA stream。

---

## 3. 总体程序架构：四层模型与四个基础契约

### 3.1 L1：设备、共享内存与互操作

- 管理 CUDA Driver、NVDEC/NVENC/NVOFA、D3D12 Resource、Fence、Shared Handle。
- 单个 GPU/设备上下文优先采用可复用的 CUDA Primary Context；不要为每个 Job 无条件创建独立 CUDA context。NVIDIA NVOF 文档建议尽量复用 CUDA context，并将预处理、后处理放到不同 CUDA stream。
- 每个会话拥有自己的资源所有权/引用计数/retirement fence；只有设备级不可变对象和驱动函数表允许共享。
- Preview Ring 是 UI 旁路输出，不应成为编码任务执行的必要依赖。预览失效不得使编码失败。

### 3.2 L2：媒体算子与数据路径

建议固定为以下分段：

`Decode → Optional FRUC → Optional VSR → Color/HDR/LUT → Output Adaptation → Encode/Present`

其中：

- NVOFA 与 RIFE 是不同 FRUC backend，不共用内部历史状态。
- NVOFA 有 Shot Boundary Guard；RIFE 继续当前稳定实现。
- VSR 和 FG 的顺序由经过验证的 Pipeline Plan 决定，不由 GUI 临时拼接函数调用。
- 编码输出和播放呈现是两个不同 Sink：编码 Sink 服从离线完整性，播放 Sink 服从时延预算。

### 3.3 L3：Job、Session、时序和资源仲裁

- Job 是用户提交的不可变输入/配置单元；Session 是一次实际运行实例；Pipeline Plan 是经过规则校验的处理 DAG；三者不要混为一体。
- Job Queue 当前串行 worker；优先把任务生命周期、错误状态、取消和快照语义做正确，再引入并发 Worker Pool。
- 播放单独拥有 Timeline Epoch、音频主时钟、展示时钟、预读队列和增强历史状态。
- Resource Admission 必须查看 DXGI 进程 Video Memory Budget/CurrentUsage，并结合各算子峰值估算、显存预留、实际运行水位；仅用 `cuMemGetInfo` 不足以反映 WDDM 进程预算。

### 3.4 L4：工作站 UI

- 一个 UI 树模型；原生窗口控件与 D2D/DWrite 自绘组件混合。
- Inspector 明确绑定某个 Job 或 Draft；禁止隐含的“之前一起入队的任务都跟着改”。
- JobCard 管理任务和任务内部的多文件列表；PipelineCard 显示可执行的拓扑计划。
- `PreviewViewport` 至少区分 `EncoderCompare` 与 `PlayerClean` 两种语义模式。

### 3.5 Job Profile、Pipeline Plan、Frame Descriptor 三个契约

| 契约 | 必须包含的内容 | 禁止的做法 |
|---|---|---|
| Job Snapshot | `job_id`、输入文件数组、输出模式、Profile 完整快照、Profile 版本/修订号、提交时间、来源 UI 操作 | 入队后由全局 GUI Profile 静默覆盖 Running Job |
| Pipeline Plan | 阶段序列、输入/输出尺寸、输入/输出帧率、像素格式、色彩域、内存域、能力需求、资源预算、顺序合法性 | UI 显示 VSR→FG，但引擎仍固定先 FG |
| Frame Descriptor | `frame_seq`、PTS/timebase、active rect、storage width/height、physical pitch、format、color metadata、device/resource handle、fence/epoch | 从资源总字节数或 pitch 单独反推真实宽高 |

---

## 4. 十项需求的逐项专家方案

## 4.1 议题 1：任意画幅预览，修复竖屏裁切

### 源码事实

- `bridge_exports.cpp` 创建共享预览环时使用 `960x540`，remaster 预览出口也将宽高固定为 `960x540`。
- `workstation_canvas.h` 的 `derivePreviewDimensions` 尝试由 `resource_bytes` 与 `pitch` 推导几何。
- `D3D12Interop::create_shared_buffer_ring()` 创建的是 `D3D12_RESOURCE_DIMENSION_BUFFER` 线性 Buffer，按分配宽度计算 256B 对齐行字节数，并把该物理 row stride 用于 CUDA 映射。

### 设计裁决

采用**固定方形容量 + 显式活动矩形 + 固定物理 pitch**。默认容量建议 `960x960`，除非实际 UI/预览需求证明 960 采样精度不足，再考虑 `1280x1280`。不要根据每条视频的宽高比频繁销毁/重建 ring。

对于 `960x960`、4Bpp：

- `resource_pitch_bytes = 3840`；
- `resource_capacity = 960x960`；
- 单槽有效物理存储 `3,686,400 bytes`（约 3.52 MiB）；
- 三槽约 10.55 MiB。

竖屏 `1080x1920` 长边限 960 后，有效图像为 `540x960`，但 Buffer 仍以 `3840B` 物理行距写入。**逻辑有效行宽是 2160B，不等于物理 pitch 3840B。** Shader 以 active rect 限定有效区域，按物理 pitch 寻址。

### 建议的槽位几何契约

| 字段 | 定义 | 示例（竖屏） |
|---|---|---:|
| `capacity_width/height` | 资源创建时的物理容量 | 960 / 960 |
| `active_x/y` | 有效画面在容量中的起点 | 0 / 0 |
| `active_width/height` | 有效画面尺寸 | 540 / 960 |
| `physical_pitch_bytes` | 每行实际字节跨度 | 3840 |
| `pixel_format` | 资源像素格式 | 按现有 pack 输出确定 |
| `color_flags/peak_nits` | 色彩与 HDR 描述 | 来源元数据 |
| `frame_seq/epoch` | 帧序列与时间线世代 | 单调递增 |

### 关键实现规则

1. 删除 `derivePreviewDimensions`，消费端不得反推尺寸。
2. 预览槽位元数据必须先于“槽位可读”状态发布；用 slot sequence/epoch + fence 保证元数据和像素属于同一帧。
3. CUDA pack kernel 用 `physical_pitch_bytes` 写入；Shader 用同一物理 stride 读取并按 `active_rect` letterbox/pillarbox。
4. 容量不足时在打包前等比缩放到容量内，不允许越界写入；极端宽高比使用明确的活动矩形偏移，不得把无效区当有效图像。
5. Bridge 的共享结构若发生 ABI 可见字段变化，统一提升 ABI 版本并由 loader 做版本校验；不要隐式扩大结构体后仍宣称旧 ABI。

### 验收门禁

- 9:16、16:9、1:1、21:9、4:3 五类测试图：几何无裁切、无拉伸、无错行。
- 随机切换横竖屏 1,000 次：共享 Handle 不因单次画幅切换反复创建；无 GPU 错误、无 UI 卡死。
- Shader 读取最后一行/最后一个有效像素时不越界；Canary/Guard Buffer 测试无写越界。
- 元数据序号、像素序号、Fence 序号一致；丢帧不会把前一帧的几何应用于后一帧。

## 4.2 议题 2：双任务时第一个任务用 60 NVOFA

### 源码事实

- `TranscodeProfile` 的默认 `fps_mode` 是 `60-nvofa`；`validateAndNormalizeProfile()` 对空 fps mode 也归一到 `60-nvofa`。
- `EncoderJobQueue::enqueueJob()` 已将传入 Profile 复制进 Job；Worker 取得任务时也会复制 Job。
- `rtx_gui.cpp` 的 `syncActivePendingJobs()` 仅同步 `activeSyncIds` 集合中的 Pending Job。
- 队列项选择时，Pending Job 会成为 Inspector 当前编辑目标；Running Job 则清空待编辑目标。
- 文件对话框多选可把多个输入文件放入一个 Job；拖放路径则可按每个文件分别创建 Job，并建立一个联动 ID 集合。
- Worker 目前只有一个 `worker_thread_`，按队列串行运行，不是两个独立 Pipeline 同时执行。

### 根因判断

最可能的解释不是“NVENC/NVOFA 运行时把两个 Job 的状态互相覆盖”，而是**任务创建时的 Profile 快照与用户后来修改的 Inspector 配置不是同一时刻**。例如：第一个 Job 在默认 `60-nvofa` 配置下创建；第二个 Job 创建后被选中，用户将其切为 RIFE；此时第一个 Job 仍保留自己的默认快照。这是当前代码语义允许的结果，但 UI 如果没有清楚显示“每个 Job 独立配置”，就会被用户感知为串扰。

这一推论仍需用实际复现日志确认。尤其应分别检查：文件对话框多选、逐次点击 Add、一次拖入多文件三种交互，其任务分组本来就不同。

### 修复裁决

1. 明确三个 UI 概念：`Draft Profile`、`Selected Job Profile`、`Explicit Multi-select Apply`。
2. Inspector 默认只编辑 Draft；选中单个 Pending Job 时只编辑该 Job。编辑器标题/卡片必须明确显示当前作用对象。
3. 入队时冻结 Profile。默认不再隐式把编辑器变化同步到此前创建的 Job。
4. 若保留批量编辑，必须有明确的“应用到所选任务”动作，目标集合来自真正的多选控件，而不是隐含的 `activeSyncIds` 历史状态。
5. 启动按钮只启动队列，不应再隐含改写某些 Job 的 Profile。
6. 对 Profile 的来源、变更与启动必须记录任务级日志。

### 必须新增的诊断日志

```text
[Job][Enqueue] id=... inputs=... fps_mode=... codec=... rate_control=... source=AddDialog|Drop|Start
[Job][ProfileEdit] id=... revision=... changed_fields=... actor=Inspector|ApplySelected
[Job][Start] id=... fps_mode=... codec=... topology=...
[Pipeline][FRUC] job_id=... selected_backend=NVOFA|RIFE|OFF target_fps=...
```

日志要带 Job ID、Profile revision、交互来源；不记录完整本机绝对路径。

### 验收门禁

- 构造“先建 Job A，默认 60-nvofa；再建 Job B，改 60-rife”的确定性测试，确认 A/B 分别按各自冻结配置运行。
- 同时覆盖单次多选、连续 Add、拖放三种入口。
- Pending Job 编辑后仅对应 Job revision 增长；Running Job Profile 不变。
- 现阶段串行队列连续运行 20 个异构任务，无参数漂移；并发执行另列后续验收，不要把串行结果称作并发。

## 4.3 议题 3：播放器真正接入插帧

### 源码事实

当前播放链路在 `createHeadlessPreviewSink()` 中把 `vsr_quality` 和 `enable_truehdr` 设置为 0，`presentFront()` 把原始解码帧直接交给 sink；没有 FRUC 插帧处理阶段。因此播放器“有播放控件但无插帧”是明确的数据路径断环，不是只缺一个 UI 开关。

### 专家架构

不要把离线 `RemasterPipeline` 整体复制到播放器。应抽出可复用的 L2 算子调用能力，再分别由离线转码会话和实时播放会话编排：

```mermaid
flowchart LR
    NVDEC[NVDEC / Decode] --> RING[Bounded decoded-frame queue]
    RING --> CLOCK[PTS / Display-time scheduler]
    CLOCK --> FRUC[FRUC: NVOFA or RIFE]
    FRUC --> VSR[Adaptive VSR]
    VSR --> HDR[HDR / LUT]
    HDR --> PRESENT[Present sink]
    CLOCK --> AUDIO[WASAPI audio master]
    AUDIO --> CLOCK
```

### 时间轴规则

- 保留仓库当前 `kFlicksPerSecond = 706,305,600,000` ticks/s 的既有 1001 时基实现，不再引入第二套 705.6MHz/1001-Flicks 体系。
- 以帧 PTS 和 time_base 进行有理数重映射，不仅依赖名义 FPS；对 VFR 内容必须按真实 PTS 计算 alpha。
- 插值帧的 `alpha = (t_display - pts0)/(pts1 - pts0)`，并限定 `0 < alpha < 1`；源帧相位直接呈现原始帧。
- 音频存在时以 WASAPI 实际播放时间为主时钟；无音频时以 QPC/呈现时钟作主参考。视频调度器不应通过累加浮点毫秒做长期时间轴。
- Seek、Pause→Resume、Step、倍速切换、设备重建、解码丢帧/断流必须递增 `timeline_epoch`，废弃旧帧队列与 FRUC/VSR 历史，并在新 epoch 的首帧使用干净参考状态。
- 单帧 Step 必须旁路插帧，显示真实源帧。

### 实时预算与降级

不要在 Windows/WDDM/NVIDIA 驱动环境声称严格 hard real-time。工程目标应定义为 **soft real-time / bounded latency**：

- 60Hz 显示周期 16.67ms；120Hz 为 8.33ms。
- 分别统计 decode wait、FRUC、VSR、color、present 的 P50/P95/P99；基于滚动窗口判断是否超预算。
- 预算不足时按可见、可解释的顺序降级：降低 VSR 目标分辨率/质量 → 降低 FRUC 计算尺度或频率 → 旁路 FRUC、保持真实源帧连续呈现；不得无声地把播放帧率标为 60fps 却输出重复帧。
- OSD 应显示当前实际输出 FPS、是否 FRUC、当前 VSR 档位与降级原因。

### 验收门禁

- 23.976、24、25、29.97、30fps 视频分别在 60/120Hz 目标上验证时间戳与输出节奏。
- Seek/Step/倍速切换 1,000 次，无旧 epoch 画面回灌、无跨镜残影。
- 有音频/无音频、VFR/恒定帧率均测试；2 小时运行 A/V drift 给出实际数值，不以“理论整数时基”替代实测。
- 对 GPU 超预算注入负载，播放器能够按策略降级并维持可操作性。

## 4.4 议题 4：播放器移除绿色对比分割线

这是纯粹的视口模式问题，不应让播放会话为此了解 Shader 内部细节。

- 加入明确的 `EncoderCompare` / `PlayerClean` 模式语义。
- `PlayerClean` 下无条件令 `splitOn=0`，同时关闭分割线绘制、鼠标 hit-test、拖拽与分割比率持久化。
- `EncoderCompare` 才允许 A/B 分割，并且对比功能状态属于 Encoder Workspace，不是全局 PreviewViewport 的默认行为。
- 播放器首次打开默认 Clean；播放器全屏、窗口化、切换显示器都不得恢复分割线。

验收：Shader 常量缓冲 `splitOn` 在 PlayerClean 全路径均为 0；自动化 UI 测试验证鼠标拖动屏幕中心不会修改 split ratio。

## 4.5 议题 5：全仓编译开关与条件编译宏

### 当前核验结论

| 标识 | 当前源码角色 | 裁决 |
|---|---|---|
| `RTX_BUILD_TESTS` | 当前仓库未检索到；`rtx_tests` 被无条件添加 | 已不存在，不要重新引入产品开关 |
| `RTX_SHIM_STATIC` | 静态 Shim 构建时控制导入/导出装饰，适配静态归档 | 保留，除非先改变真实链接拓扑并完成 IAT/ABI 审计 |
| `RTX_EMBEDDED_SHIM` | `rtx_core` 使用内嵌 Shim API 表；当前单 EXE 链接依赖 | 保留；它不是“把 NGX 专有逻辑塞进主 EXE”的同义词 |
| `RTX_SHIM_EXPORTS` | DLL 侧 `__declspec(dllexport)` 边界 | 保留，属于 ABI 导出机制 |
| `RTX_HAVE_NGX_SDK` | 区分 SDK 可用的 NGX Bridge 实现/平台构建分支 | 保留为 SDK/平台边界；Windows 生产构建应明确要求 SDK，不能无声空桩 |
| `RTX_HAVE_SYSTEM_CUDA_HEADER` | 当前检索只发现注释中的名称，没有可执行宏分支/定义 | 清除陈旧注释；如需 ABI 校验，应在专门构建检查中实现，而非留幽灵宏 |
| `_WIN32`、`_MSC_VER`、`__AVX2__` 等 | 平台/编译器/指令集分支 | 不属于产品功能开关，不应为了“零宏”而删除 |

### 审计方法

Wave 0 对 `CMakeLists.txt`、`cmake/`、`include/`、`src/`、`.github/workflows/`、脚本与资源部署逐项建立宏清单：定义位置、使用位置、目标、平台、ABI/IAT 影响、是否死代码、删除后验证方式。禁止仅用 grep 命中数判死刑。

**特别裁决：** `rtx_shim_static` 的静态归档包含的是驱动 API 动态解析包装，不等于把 NVIDIA 驱动 DLL 静态链接进 PE；CineRTX.exe→rtx_core→rtx_shim_static 的结构与独立 NGX Bridge 的加载/部署边界不能混为一谈。

## 4.6 议题 6：NVOFA Shot-GOP 防切镜果冻，RIFE 保持不变

### 当前源码事实

- `bridge_exports.cpp` 已对相邻帧对做 8×8 block-SAD 检测；命中 cut 时绕过 NVOFA warp，选择端点帧拷贝。
- `include/rtx/shot_segmenter.h` 已定义 `ShotGroupSegmenter`（元组别名）、`evaluateShot()`、`evaluateShotTransition()` 与 `analyze_temporal_boundary()`。
- 这些分组/边界函数目前没有接入主 NVOFA 插帧执行路径。`evaluateShotTransition()` 中的 histogram 指标还未被实际使用。
- `NvofEngine::execute()` 当前每次都将 `disableTemporalHints=1`，等于始终关闭跨连续帧的时域提示。

NVIDIA Optical Flow SDK 的建议是：连续视频序列默认保留 temporal hints，以利用上一帧流场改善下一帧估计；仅在场景变化或无时间相关性时禁用。详见 NVIDIA [NVOFA Programming Guide](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html) 与 [nvOpticalFlowCommon.h](https://github.com/NVIDIA/NVIDIAOpticalFlowSDK/blob/master/nvOpticalFlowCommon.h)。

### Shot-GOP 状态模型

建议复用既有 `ShotGroupSegmenter`，以值语义元组保存当前组 ID、组内帧数、运动 EMA；避免新增命名类型。边界 bus 至少能表达：`None`、`HardCut`、`FadeToBlack`、`HighMotion`。单次帧对判别负责快速阻断，组状态负责连续性管理。

| 输入情形 | NVOFA 动作 | 插值输出 | 状态处理 |
|---|---|---|---|
| 同组连续正常帧对 | 执行 NVOFA，组内启用 temporal hints | 正常 warp | 更新运动 EMA/组帧数 |
| 新组首个有效帧对 | `disableTemporalHints=1` | 对组内帧对可正常估流；绝不处理跨组帧对 | 清理上一组时域状态 |
| 硬切边界帧对 | 不调用 NVOFA warp | 按 PTS/alpha 在端点源帧间确定性硬切 | 增加 shot group ID；复位 VSR 时域历史 |
| 单帧闪光/频闪 | 不以单次突变直接误判为硬切 | 闪光帧作为光流禁区，呈现原始锚点/受控混合 | 保持组 ID，下一对稳定帧恢复估流 |
| Fade-to-black/黑场 | 禁止低信噪比区域的强光流扭曲 | 端点/黑场确定性呈现 | 按检测器状态保留/结束组 |
| Seek/断流/分辨率变化 | 不复用旧 temporal hints | 第一帧/首对帧旁路 | 新 epoch，清空所有缓存 |

### 前瞻窗口与延迟

- 离线转码可使用 3–4 帧前瞻窗口，对硬切、闪光、淡入淡出做上下文判定。
- 实时播放器不得不加分析就固定增加 3–4 帧延迟；应使用低延迟判定模式，允许 1 帧确认缓冲，必要时对不确定边界优先采取“不做 warp”的安全策略。
- 直方图与亮度统计可作为补充特征，但必须用难例集校准：硬切、快速闪光、白场、镜头闪白、渐隐、字幕闪烁、快速镜头摇移、局部爆光。

### 输出/编码边界

NVOFA 边界导致的是源时间线视觉硬切，不意味着每个切镜必须无条件强制 IDR。默认先维持现有编码 GOP 语义；只有产品要求随机访问/剪辑边界独立解码，且 muxer/codec 正确处理时才强制 IDR。H.264/HEVC 的 SPS/PPS 与 AV1 Sequence Header 处理也应按 codec 分支配置，不能无条件给所有编码器设置同一标志。

### RIFE 保持不变

- Shot-GOP 检测器只挂接 NVOFA backend。
- RIFE 模型、TensorRT engine、RIFE 推理窗口、对齐/缩放参数和现有历史管理不修改。
- 新测试覆盖 RIFE 的代码 diff，确保本次切镜修复不侵入其稳定实现。

## 4.7 议题 7：现代 Win32 组件库与自动换行

### 选型裁决

采用“原生输入宿主 + DWrite 测量 + D2D 自绘 + 值语义布局树”的混合模型。不要把所有 Win32 控件一律推倒重写，也不要把所有交互继续堆在绝对坐标上。

- **继续复用**：原生 `EDIT` 输入宿主和 IME；简单、成熟、无需自绘的 USER32 基础控件；系统文件对话框/剪贴板/窗口消息模型。
- **动态复用**：DirectWrite、Direct2D、DWM 等依照 AuditImports 规则经 `sys_dynload` 按需解析。
- **自研**：Label 自动折行、Inspector row、ScrollContainer、Toggle/Slider 外观、JobCard、PipelineCard 与拖拽命中/吸附逻辑。
- **D3D11On12**：可作为 D2D 接入现有 D3D12 的候选路径，但微软明确指出该层并非性能优化路径，会有中等 CPU 开销及显著内存开销，适合简单 2D 场景。必须与直接使用 D2D/DXGI Surface 的方案实测后选型，不可把 D3D11On12 视为无成本桥梁。

### 最小布局引擎

新增唯一具名类型 `UiNode`；其余控件通过 `NodeKind` enum、数组/向量、tuple 和自由函数描述。不增加 Label/Toggle/Card 等派生类。

两阶段布局：

1. **Measure**：父级传入可用宽度；Label 创建 `IDWriteTextLayout`，调用 `SetMaxWidth()`，再用 `GetMetrics()` 得到折行后的真实高度；计算子节点自然尺寸、最小/最大尺寸。
2. **Arrange**：分配最终矩形、裁剪区域、滚动偏移、焦点与 hit-test 区域；统一执行绘制。

布局至少支持：Vertical Stack、Horizontal Stack、Wrap/Flow、固定/弹性尺寸、内容撑高、滚动容器、DPI 变化与语言变化后的重新测量。

DirectWrite 的 `SetMaxWidth` 和 `GetMetrics` 正是适合此用途的系统接口：[SetMaxWidth](https://learn.microsoft.com/en-us/windows/win32/api/dwrite/nf-dwrite-idwritetextlayout-setmaxwidth)、[GetMetrics](https://learn.microsoft.com/en-us/windows/win32/api/dwrite/nf-dwrite-idwritetextlayout-getmetrics)。

### 交互层验收

- 中文/英文/数字混排和超长路径自动折行；无横向裁切。
- 100%、125%、150%、200% DPI 与窗口缩放下重新布局正确。
- 滚动容器内容区域准确，鼠标拖动滚动条与卡片点击不串事件。
- 原生 EDIT 在自绘 Inspector 中能正确获得焦点、输入法、复制粘贴及键盘导航。
- AuditTypes 不超过 34/35；AuditImports 零违规。

## 4.8 议题 8：拖拽卡片，实测 FG→VSR 与 VSR→FG

### 当前源码风险

`TranscodeProfile` 已有 `pipeline_order`，`profileToHwOptions()` 也将其映射为 `vsr_before_fg`；但 `hw_transcode_stages.cpp` 的 RIFE 初始化仍写有 `const bool use_fg_first = true`，并以原始分辨率初始化 RIFE。注释宣称尊重 `vsr_before_fg`，实际常量却固定为 true，存在配置与执行不一致。必须审查两个 backend 各自真实帧执行路径，不能只删掉这个 bool 就认定双拓扑已经打通。

### Pipeline Card 设计

- 固定首节点 Decode，固定末节点 Encode/Present。
- VSR 与 FG 是唯一允许在本轮拖动换序的核心节点；HDR/LUT 在色彩域转换规则限定的下游区间操作。
- 拖动时生成候选 Plan，释放鼠标后先做拓扑校验、能力验证和资源估算，再确认应用；不能在拖动动画过程中重建真实 GPU 资源。
- 卡片显示 `input → output` 分辨率、帧率、像素格式、color domain、估算 VRAM 与实测最近耗时。

### 两种拓扑的定量代价

对于 1920×1080@24 → 3840×2160@60：

| 拓扑 | VSR 处理量 | FG 处理量 | 主要代价 |
|---|---:|---:|---|
| FG→VSR | VSR 在 4K×60，约 497.7 MP/s | FG 在 1080p×60，约 124.4 MP/s | VSR 处理插值后的 60fps 帧；高分辨率 VSR 吞吐是主要代价 |
| VSR→FG | VSR 在源帧 1080p×24，按 4K 输出像素计约 199.1 MP/s | FG 在 4K×60，约 497.7 MP/s | VSR 以源帧率运行；FG 处理 4K 像素，显存/流场开销显著提高 |

**重要：** 上表中的业务帧数和像素工作量必须以真实 pipeline 目标帧数、VSR 执行频次及 FG backend 的输入输出合同重新计算。02 号报告给出的数字不能直接当作运行时 profiler 结果。以纯输出像素计算，4K RGBA FP16 一帧约 63.3 MiB；这还未包含多帧参考、模型中间张量、双向流场、NV12/P010 surfaces 和编码参考帧。真实峰值必须由 Nsight + DXGI budget 采集。

### 试验矩阵

- 内容：动画/高运动、真人运动、低照度、细线/字幕、粒子/烟雾、硬切/闪光。
- 对比：FG→VSR、VSR→FG、FRUC OFF 基线。
- 固定：输入源、目标尺寸、目标帧率、编码器、QP/CQ、模型版本、GPU clock/power、驱动、预热、运行轮次。
- 量化：吞吐、每阶段 GPU 时间 P50/P95/P99、VRAM peak、输出码率、VMAF/SSIM/PSNR（适用时）、人工双盲伪影评分、场景切换边界伪影。

### 专家建议

先把两条拓扑在 NVOFA backend 跑通，避免同时改变 RIFE 的既有路径与模型输入尺寸。RIFE 的拓扑实验单列为后续试验；没有实际证据前，默认 RIFE 仍走原稳定顺序。卡片可以展示“RIFE 顺序暂不支持/固定”，不能显示可拖动却执行不一致。

## 4.9 议题 9：按行为单位的外部 i18n 协作

### 现状

`include/rtx/i18n.h` / `src/core/i18n.cpp` 有 C++ 词条表；`workstation_canvas.cpp` 还存在 `chromeText()`；WebUI 有独立词典/字符串来源。现阶段有本地化功能，并不等于存在可独立交给外部译者的协作流程。

### 推荐方案

采用**单一翻译源 + TSV 外部协作 + 构建期生成内嵌资产**，而不是给单 EXE 运行时增加必须依赖的外部 JSON 文件。

建议资产：

```text
locales/
  en-US.tsv
  zh-CN.tsv
  ja-JP.tsv          # 新增语言按相同 schema 添加
 tools/
  validate_locales.py
  export_translation_sheet.py
  generate_i18n.py
```

每一行是一条可独立翻译的行为文案，列建议为：

`key | source | translation | context | placeholders | status`

规则：

- `key` 稳定、不可翻译；`source` 为源语言；`context` 说明界面位置/行为语境；`placeholders` 记录变量集合；`status` 标记 new/reviewed/final。
- 翻译文件以 UTF-8 保存；校验 key 唯一、必需 key 无缺失、占位符集合完全一致、禁止不必要的空字符串。
- 工具生成 C++ 内嵌查找表、WebUI JSON/JS 词典和 CLI 使用的同源数据；`chromeText()` 及独立 WebUI 字典移除。
- 单 EXE 默认语言资产在构建期嵌入，不依赖启动时读取 sidecar 文件。
- 可额外提供 TSV 导出/回写工具，使翻译人员无需理解 C++；社区翻译通过独立 locale 文件 PR 进入工程。

### 占位符格式

若保留 `{fps}` 等具名占位符，需要一个小型、有确定性、无递归副作用的替换器，并在构建期验证占位符集合；不能直接假设 `std::format` 原生支持任意具名参数。若不想增加 formatter，可统一使用 `{0}` positional placeholder，但语序复杂的语言需要在翻译指南中明确使用规则。

### 验收

- 翻译人员仅编辑 TSV/locale 文件，不修改 C++/JS。
- 缺 key、重 key、placeholder 缺失/多余均在构建期失败。
- zh-CN/en-US 完成全量生成，WebUI/GUI/CLI 文案一致。
- 语言切换后重新执行 UI Measure/Arrange，标签无截断。

## 4.10 议题 10：TODO 收编与 SPEC 单一权威文档

当前 `docs/TODO/README.md` 出现“历史待办已闭环/暂无待办”与后续远期列表并存的问题。另有部分状态与代码不一致：当前 time model 已使用 `706,305,600,000` Flicks 时基，而 TODO 仍以 1001-Flicks 扩展列作远期；CPU CRF 则仍有 `hevc_cpu` schema 入口却缺实际 x265 编码器。

### 收编裁决

| 待办 | Phase 14 处理方式 | 裁决 |
|---|---|---|
| 全仓 fallback/backup/retry 路径必要性审计 | Wave 0 完成逐条清单，记录保留理由和触发条件 | Phase 14 必做 |
| 统一 `SPEC.md` | Wave 0 收集既有契约；Wave 5 对齐实现与门禁后封板 | Phase 14 必做，不能先写一个与代码脱节的“愿景文档” |
| FFmpeg 8.x 迁移 | Phase 14 固定现有静态构建基线，仅修正实际废弃 API；大版本升级独立评估 | Phase 15 候选，不与主重构并行 |
| Nsight 线程级零拷贝证据 | Wave 4 采集，包含预览统计/切镜统计等小型 DtoH，不得写“零 PCIe 读回”而忽略元数据读回 | Phase 14 必做证据 |
| HDR10 物理徽标/Color Matrix | Wave 4 真机显示器与信号链校验 | Phase 14 验证项 |
| 2 小时 Soak | Wave 5 独立执行播放与队列长稳测试 | Phase 14 必做门禁 |
| Linux Headless | 本期仅保证 L2/L3 接口不绑定 Win32；不实施 Linux 产品形态 | Phase 15+ 架构项 |
| CPU CRF | 重新开放为当前代码缺陷/验收项，重点闭合 AV1 SVT-AV1 CPU encoder | Phase 14 必做 |
| 1001 Flicks | 源码已完成当前 706,305,600,000 ticks/s 的 1001 因子时基；核对 TODO 与测试后关闭重复事项 | Wave 0 状态纠偏 |

> 注：时基为 `706,305,600,000 ticks/s`；这里不应误写为 GHz 规格或新增第二条时间线。

---

## 5. 两项附加核验任务的最终裁决

## 5.1 A：Encoder 动态异构多任务队列

**裁决：部分完成；数据模型/API 有基础，GUI 控制面不完整，执行仍然是串行。**

| 子能力 | 当前状态 | 结论 |
|---|---|---|
| 多个 Job 入队/删除/移动 | 核心队列 API 已有 | 部分完成 |
| 每个 Job 有独立 Profile | `enqueueJob()` 保存 Profile 快照，Worker 使用 Job 副本 | 核心已具备 |
| Pending Job 参数更新 | `updatePendingJob()` 仅允许 Pending | 已具备接口 |
| Job 内文件动态增删/排序 | `addJobInputs/removeJobInput/moveJobInput` 等 API 已有 | 底层具备；GUI 未完整暴露 |
| BatchSeparate/Merge | `setJobOutputMode()` API 与状态存在 | GUI 未提供完整控制和状态回显 |
| 多 Job 同时运行 | 只有一个 `worker_thread_` | 不支持真正并发 |
| GUI 参数编辑语义 | `activeSyncIds` 目标集合会变化；入队快照存在 | 语义不够显式，需改造 |

### 补齐方案

- 第一阶段（Wave 1/2）：保持 `max_concurrent_jobs=1`，完成任务快照与 UI 编辑语义、任务内部文件操作、Batch/Merge 设置、每个 Job 的状态/参数回显。
- 第二阶段（Wave 4）：经过 GPU Profile、VRAM 预算与 NVENC capability 采集后，再启用受控并发。
- 每个 Job 独立 decoder/encoder/session/桥接状态/时间轴/错误状态；同 GPU 共享一个可复用 CUDA context，任务使用分开的 stream 和各自资源池。
- 仅当前 Preview Focus Job 发布共享预览；其他运行任务不执行预览 pack，以免 UI 观察带宽影响编码。
- 资源准入以 DXGI process budget、当前占用、Pipeline 峰值估算和保守余量为主；NVENC session 上限通过当前硬件/驱动能力探测和 session 创建结果判定，不硬编码“8/12 路”。

Batch/Merge 语义必须明确：BatchSeparate 是一个 Job 多个独立输出；Merge 是一个 Job 多输入串接为一个媒体输出，前置检查时间基、分辨率、像素格式、色彩属性、音频布局/采样率、编码兼容性。规格不一致时要求规范化处理或拒绝，不得静默拼接。

## 5.2 B：CQ、QP 与 CPU CRF

**裁决：未达到生产级闭环。Schema 中模式枚举存在，不代表 GUI→Profile→Encoder→码流链路完整。**

### 当前问题

1. `param_schema` 把 rate control 作为 `cq/vbr/cbr/qp/crf`，但共用一个 `qp` 字段和 `0..51` 区间，没有按编码器与模式建模。
2. NVENC 当前 CQ 实际使用 VBR + `targetQuality`，源码将 `targetQuality` 限制在 `1..51`；NVIDIA Video Codec SDK 13.0 文档规定 H.264/HEVC target quality `0..51`，AV1 `0..63`。AV1 CQ 因此被当前实现截断。
3. 当前 NVENC `q_val` 用 `config.qp > 0 ? config.qp : 22`，导致用户指定 0 时回落到 22，0 不能按明确值传下去。
4. QP 使用 `NV_ENC_PARAMS_RC_CONSTQP`，但应用侧仍硬编码统一量程及 Intra/P/B 偏移；需要按 codec/capability/SDK 约束定义独立验证，不应套用 CQ 量程。
5. CPU encoder 目前只实际识别 `libsvtav1`；`hevc_cpu` 被 Schema 暴露但 `codecEncoderName()` 对 HEVC 返回空，入口无有效执行器。
6. `av1_cpu` 的 CRF 在 CPU encoder 初始化中做 0..63 限制，但共用参数 Schema 的 `qp` 上限 51，实际 UI/JSON 入口先把它截断。
7. 当前“CPU encoder”是编码阶段 CPU：前置解码、VSR/FRUC/色彩转换仍可能在 GPU，且 P010 帧需从 GPU staging 回到主机内存。这不是全流程纯 CPU 转码。
8. SVT-AV1 是条件编联：构建脚本只在 `SvtAv1Enc.lib` 存在时开启对应 FFmpeg encoder；需让部署/运行时 capability 检查能够清楚报告缺失，不能让用户得到伪成功配置。

### 生产级目标

| 模式 | 适用编码路径 | 语义 | 参数建模 |
|---|---|---|---|
| CQ / Constant Quality | NVENC | NVENC VBR + targetQuality；AV1 与 HEVC/H.264 分别量程 | `quality` 独立字段，按 codec 量程校验；明确 maxBitRate 上限可能限制质量 |
| QP / Constant QP | NVENC | `NV_ENC_PARAMS_RC_CONSTQP` | QP 独立字段；按 codec SDK caps 与实现规则校验 0 值语义 |
| CRF | CPU AV1 / libsvtav1 | FFmpeg libsvtav1 CRF | `crf` 独立字段，SVT-AV1 当前 FFmpeg 上游参数范围 0..63；仍需对项目锁定 FFmpeg 构建验证 |

CQ/QP/CRF 不应继续共用同一个 UI 数值编辑框及 schema range。可复用一行 Inspector，但控制值与校验元数据必须按当前 codec + rate_control 动态变化。

### 验收门禁

- GUI 输入、profile JSON、CLI schema、encoder initialize log、ffprobe 输出五层一致。
- CQ 测试 AV1 quality 0/1/51/63 和 maxBitRate 高低边界；检查最终码率是否因 cap 受限。
- QP 测试最小、默认、最大、0 值与不同帧类型；确认不是 0 被重映射为 22。
- CPU CRF 测试 0/20/35/51/63；检查实际 libsvtav1 option 回传、编码器打开状态、输出可解码和码率变化趋势。
- `hevc_cpu` 要么在能力尚未实现前从 Schema/GUI/CLI 全面删除，要么真正恢复合法编码器并完成 License/构建审计；不可留无效入口。本阶段建议删除入口，保留 AV1 SVT-AV1 CPU CRF。

参考：NVIDIA [NVENC Video Encoder API Programming Guide 13.0](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html)；FFmpeg [libsvtav1 encoder options](https://github.com/FFmpeg/FFmpeg/blob/master/libavcodec/libsvtav1.c)。项目必须以所锁定 FFmpeg 源码版本复验，不要仅依赖 upstream master。

---

## 6. AuditTypes 与系统依赖预算

### 6.1 命名类型预算

| 类型/子系统 | 计划策略 | 名额变化 |
|---|---|---:|
| `UiNode` | 唯一新具名类型，`NodeKind` 区分组件种类，使用 vector/索引构树 | +1 |
| Frame Descriptor | 扩展既有 C ABI/slot metadata 结构，不另造新的包装类；若必须新增类型，先置换预算 | 0 |
| Shot-GOP | 复用 `ShotGroupSegmenter` 元组别名和现有自由函数 | 0 |
| Pipeline Plan | 用现有 Profile/Options 与 `std::array`/tuple 承载，避免建立类继承层次 | 0 |
| Playback FRUC state | 扩展既有 Session，使用 deque/tuple/epoch 值状态 | 0 |
| i18n | 生成静态表和自由函数，不增加 LocaleManager 类 | 0 |

### 6.2 动态加载边界

| 能力 | 建议加载边界 | 原因 |
|---|---|---|
| DirectWrite | `dwrite.dll` 经 `sys_dynload` | 文字测量/换行；避免静态 IAT 命中黑名单 |
| Direct2D | `d2d1.dll` 经 `sys_dynload` | 自绘卡片、矢量与文字合成 |
| D3D11On12（若选用） | `d3d11.dll` 经动态解析 | 复用现有 D3D12 Device，但先做 CPU/内存 overhead 基准 |
| DWM 外观 | `dwmapi.dll` 经动态解析 | 可选外观能力；功能失败不影响核心工作流 |
| Common Item Dialog | 继续经现有 `sys_dynload` COM 包装 | 保留系统文件对话体验 |
| NVIDIA 驱动 DLL | 只允许函数动态解析，不静态链接驱动运行库 | 延续现有 shim 物理隔离 |

---

## 7. Phase 14 分波次施工路线与依赖排序

不建议在 Wave 0 一次性删除宏、回退分支与重写 UI。先量化和冻结契约，再按风险拆波次。

### Wave 0 — 事实基线、复现、契约冻结

**工作**
- 建立 10 个议题 + A/B 核验任务的源码地图。
- 加 Job ID / Profile revision / backend route 结构化日志，真机复现 `60 NVOFA`。
- 审计宏、回退路径、备份路径、重试路径、静默 fallback。
- 核对现有 TODO 的“完成/远期/Phase 归属”，清除重复 1001 Flicks 事项。
- 冻结 Frame Descriptor、Job Snapshot、Pipeline Plan、Timeline Epoch 四项契约。
- 定义 Wave 0 以后所有功能测试片源和硬件信息记录格式。

**门禁**
- 不改变现有媒体执行行为。
- 编译/单测零回归；AuditTypes、AuditImports、AuditPrivacy 数值重新实测并归档。
- 双 Job `60 NVOFA` 问题有包含任务 ID 的复现日志或明确标记“未复现”。
- 条件编译宏形成“保留/删除/注释清理”白名单。

### Wave 1 — 预览几何、NVOFA 分组与编码码控闭环

**工作**
- Frame Descriptor 与方形 Buffer ring；删除 `derivePreviewDimensions`。
- 接入现有 ShotGroupSegmenter；补充 boundary tests；组内 temporal hints 重新启用，跨边界禁用。
- 不修改 RIFE 核心路径。
- 重新建模 NVENC CQ/QP 与 AV1 CPU CRF；移除无效 `hevc_cpu`。

**门禁**
- 横屏/竖屏/方屏/超宽屏 geometry tests 全通过。
- NVOFA hard cut 边界 0 次跨镜头 warp；连续同组帧对 temporal hints 打开；Seek 后首对禁用。
- RIFE 相关源代码无非必要差异，原有 RIFE 测试全通过。
- AV1 CQ/QP 与 SVT-AV1 CPU CRF 端到端编码、ffprobe、完整解码验证。

### Wave 2 — Player FRUC 与 Clean Viewport

**工作**
- Player FRUC scheduler + PTS/alpha、WASAPI/QPC master clock、epoch reset。
- 插入独立 Player enhancement subgraph。
- PlayerClean 关闭分割线；显示实际输出状态与降级 OSD。

**门禁**
- 帧率组合矩阵播放；Seek/Step/倍速/暂停恢复回归。
- 60/120Hz 记录 P50/P95/P99 和 missed deadline，而非只凭肉眼。
- 2 小时 A/V drift 报告实际偏移。

### Wave 3 — Pipeline topology + Win32 UI + i18n + JobCard

**工作**
- Pipeline compiler/validator 与 VSR/FG 两拓扑；卡片拖拽只允许合法阶段交换。
- `UiNode` 两阶段布局；DirectWrite 自动换行；滚动容器；D2D 自绘。
- JobCard 暴露文件增删/排序、Batch/Merge、Profile 快照摘要。
- i18n TSV/JSON 数据源、翻译工具、构建期校验和 C++/WebUI 生成。
- 删除隐含 `activeSyncIds` 同步，改成明确的单任务/显式批量编辑。

**门禁**
- UI 显示的 Pipeline Plan 与引擎实际日志拓扑完全相同。
- 双 Job 异构参数、文件数、输出模式不串扰。
- 语言/DPI/窗口变化下无标签裁切、输入焦点丢失或滚动命中错误。
- AuditTypes ≤34/35，AuditImports 黑名单零命中。

### Wave 4 — 受控并发、Nsight 与物理输出验证

**工作**
- 在资源测量有充分数据后引入可配置并发 Worker Pool；默认并发仍为 1，受控 2 路作为目标试验。
- DXGI budget/usage 监控与 pipeline peak model。
- 单 Preview Focus；非焦点任务跳过预览打包。
- Nsight Systems/Compute/Video Engine 证据；HDR10 实物显示器/信号链验证。
- 两种 VSR/FG 拓扑同源片 A/B 评估。

**门禁**
- VRAM 不超进程 budget；发生资源不足时排队等待而非任务互相抢占崩溃。
- NVENC session admission 以设备能力和实际创建结果为准。
- Nsight 报告区分“大帧 PCIe 传输”和小型 DtoH 统计数据；不得绝对声称没有任何读回。
- HDR10 物理输出和 metadata/Color Matrix 记录完整。
- 输出 VSR/FG 性能/质量/资源对照报告。

### Wave 5 — 2 小时 Soak、SPEC 与 Phase 封板

**工作**
- 连续 2 小时 AI 播放（随机 seek、pause/resume、倍速切换）。
- 连续 2 小时多任务队列转码（异构配置、取消、失败恢复、预览焦点切换）。
- 汇总 SPEC.md；更新 TODO 状态、实现坐标和验收记录。

**门禁**
- 零 crash、零 device removed/TDR；句柄、VRAM、队列深度无持续增长。
- 所有输出可解码，时间戳单调与音画漂移在门限内。
- 完整 CTest 与 UI 自动化通过。
- TODO 不得保留已完成事项为“远期”，也不得把未验证事项写为完成。

---

## 8. 应调整的 02 号报告具体表述

1. **“硬实时播放器”改为“软实时/有界时延播放器”。** Windows WDDM、GPU 驱动和 AI 推理没有应用层能够承诺的严格最坏执行时间。
2. **不要宣称“2 小时零漂移 0.0000ms”。** 整数有理数时基可消除内部累计舍入误差，但实际输出仍受音频设备时钟、呈现队列、解码 PTS、丢帧与设备调度影响；需要实测报告。
3. **不要默认 NVOFA 每个 cut 都 force IDR + SPS/PPS。** IDR 与 Sequence Header/SPS/PPS 是编码/封装语义，不是场景检测器的通用副作用。
4. **不要以 3–4 帧前瞻为所有场景统一策略。** 离线转码容忍更深 lookahead；实时播放必须单独控制延迟。
5. **不要把 `D3D11On12` 当作零成本 Direct2D 入口。** 有明显 CPU/内存开销，需要和其他 D2D interop 路线比较。
6. **不要按 8/12 NVENC session 常量设计调度器。** 用 capability query、实际 session 创建结果和 GPU 资源预算做 admission。
7. **不要把 `RTX_SHIM_STATIC` / `RTX_EMBEDDED_SHIM` 归为专有 NGX 代码的嵌入开关。** 先区分 Shim ABI、NGX Bridge DLL 与 NVIDIA 驱动动态解析三个物理边界。
8. **不要只清理 docs/TODO，不核对当前代码。** `hevc_cpu` 和 CPU CRF 是最明显的 TODO/源码状态不一致案例。

---

## 9. 最终决议建议

建议 Coordinator 将 Phase 14 拆成以下批准项：

- **批准总体架构**：四层正交模型 + 四项跨层契约。
- **批准 Wave 0**：先加证据链、建立复现与冻结设计，不允许在没有基线测量时扩大改动面。
- **批准 Wave 1–3 的实现方向**：预览、NVOFA、Player FRUC、Pipeline DAG、UI、i18n、任务模型。
- **有条件批准 Wave 4 并发**：只有完成 GPU budget、阶段耗时、NVENC admission 和资源所有权验证后才能启用并发；否则保持串行。
- **批准 Wave 5 封板条件**：2h Soak、Nsight 报告、SPEC.md 和 TODO 追溯完成后才能宣布 Phase 14 完成。

### 当前仍需真机确认的事项

| 待验证项 | 必须提供的物证 |
|---|---|
| 第一个 Job 为什么用 60 NVOFA | 任务 ID/Profile revision/backend route 日志及复现操作序列 |
| 竖屏 Buffer 写入是否越界 | GPU Debug Layer、Shader/Kernel canary、实际 frame descriptor dump |
| Shot-GOP 能否消除果冻 | 难例片源、cut boundary 检测日志、NVOFA 调用/temporal hint 标志、A/B 视频 |
| 播放 FRUC 是否稳定 | PTS/alpha trace、audio clock trace、P99 frame time、seek epoch trace |
| VSR→FG 是否更好 | 同源片、相同 encode 参数、质量评分与 Nsight/VRAM 数据 |
| 多任务并发是否安全 | DXGI budget trace、NVENC 创建结果、各任务 GPU resource 生命周期、2h Soak |
| HDR10 输出是否正确 | 显示器/采集卡 OSD、Windows HDR 状态、输出色彩 metadata 与实拍记录 |

---

## 10. 源码与外部技术参考

### CineRTX 源码（均以评审 HEAD 为准）

- [Repository / main](https://github.com/zhaotong96/CineRTX/tree/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec)
- [CMakeLists.txt](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/CMakeLists.txt)
- [bridge_exports.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/shim/ngx_bridge/bridge_exports.cpp)
- [d3d12_interop.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/shim/ngx_bridge/d3d12_interop.cpp)
- [nvof_engine.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/shim/ngx_bridge/nvof_engine.cpp)
- [shot_segmenter.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/core/shot_segmenter.cpp)
- [job_queue.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/core/job_queue.cpp)
- [rtx_gui.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/gui/rtx_gui.cpp)
- [hw_transcode_stages.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/core/hw_transcode_stages.cpp)
- [param_schema.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/core/param_schema.cpp)
- [nv_encoder.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/shim/loader/nv_encoder.cpp)
- [cpu_video_encoder.cpp](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/src/io/cpu_video_encoder.cpp)
- [time_model.h](https://github.com/zhaotong96/CineRTX/blob/8dcf02f3f02f6e7291ea415ff9c99b2016e656ec/include/rtx/time_model.h)
- [TODO.md](https://github.com/zhaotong96/CineRTX/blob/main/docs/TODO.md)

### 上游技术文档

- [NVIDIA NVOFA Programming Guide](https://docs.nvidia.com/video-technologies/optical-flow-sdk/nvofa-programming-guide/index.html)
- [NVIDIA Optical Flow SDK nvOpticalFlowCommon.h](https://github.com/NVIDIA/NVIDIAOpticalFlowSDK/blob/master/nvOpticalFlowCommon.h)
- [NVIDIA NVENC Video Encoder API Programming Guide 13.0](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html)
- [FFmpeg libsvtav1 encoder options](https://github.com/FFmpeg/FFmpeg/blob/master/libavcodec/libsvtav1.c)
- [Microsoft DirectWrite SetMaxWidth](https://learn.microsoft.com/en-us/windows/win32/api/dwrite/nf-dwrite-idwritetextlayout-setmaxwidth)
- [Microsoft DirectWrite GetMetrics](https://learn.microsoft.com/en-us/windows/win32/api/dwrite/nf-dwrite-idwritetextlayout-getmetrics)
- [Microsoft DXGI QueryVideoMemoryInfo](https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-queryvideomemoryinfo)
- [Microsoft D3D11On12](https://learn.microsoft.com/en-us/windows/win32/direct3d12/direct3d-11-on-12)

---

**外部评审结语：** Phase 14 应先收敛“数据、状态、时间、拓扑”四个基础契约，再建设播放器、队列卡片和可拖拽处理链。最危险的做法是同时推进 UI 重写、worker 并发、NVOFA 重构和 FFmpeg 大版本迁移；那会让原本可定位的单点缺陷变成不可证伪的跨层故障。建议按 Wave 0→5 的顺序执行，每一波只扩展一个主要风险面，所有“更好”“更快”“零漂移”“零拷贝”结论均要求相应物证。
