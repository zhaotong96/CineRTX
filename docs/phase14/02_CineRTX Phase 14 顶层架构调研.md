# **CineRTX Phase 14 顶层调研与全栈架构演进方案书**

针对 CineRTX Phase 14（基于 Commit 8dcf02f / Tag v0.5.0）集中暴露的 10 项全栈演进需求与 2 项前置核验任务1，本报告严格遵循“最高层级系统调研—总体程序架构设计—分模块实现规约—专项核验裁决—分波次门禁路线”展开。核心诊断结论先行：竖屏预览裁切、双视频队列参数串扰、播放器零插帧与绿色分割线、NVOFA 切镜果冻、组件库无换行能力及 VSR/FG 拓扑僵化，并非孤立单点故障，而是早期以“单任务、横屏 16:9 固定尺寸、硬编码串行管线”为隐含前提的架构已无法承载多画幅异构交互工作站。在不突破具名类型上限 35 个（当前 33 / 35，仅余 2 席）、PE 静态物理 DLL 导入黑名单零容忍（\[DEC-018\]）、Core Pure SLOC 上限 23,000（当前 13,756）及 RIFE 既有稳定路径严格隔离不变的红线约束下1，Phase 14 必须采用“值语义数据表驱动 \+ 跨层显式契约 \+ 动态加载混合 UI”策略，仅消耗 1 个新具名类型（封顶 34 / 35）即可完成全栈根治。  
对于两项专项核验任务，经穿透比对基线源码坐标与编解码规范，均判定为“底层骨架局部先行、控制面与校验闭环未足量完成”1。核验任务 A（Encoder 动态多任务队列）方面，include/rtx/job\_queue.h 虽已声明多文件增删与输出模式接口，但底层 EncoderJobQueue 仍仅维持单工作线程串行循环，前端 Win32 界面仍由单行 LISTBOX 承担且缺失任务内文件管理与 Batch/Merge 切换，更因 activeSyncIds 群体广播同步机制极易引发任务间参数污染1；核验任务 B（CQ、QP 与纯 CPU CRF 码控）方面，由于 param\_schema.cpp 仍放行已被静态编联裁剪移除的 hevc\_cpu（libx265），且缺乏分编码器的 CQ/QP 量程校验与 libsvtav1（av1\_cpu）纯 CPU CRF 下传验证闭环，当前尚未达到生产级可用标准1。  
需事先界定本方案的取证边界：所有当前仓库内部坐标与门禁计数均严格依据协调负责人委托书 CINERTX-P14-DELEGATION-001 所载的 v0.5.0 只读源码取证1（辅以同工作区 v0.4.0 委托与架构文档中的演进背景5）；由于未直接挂载完整源码树执行现场运行或全仓检索，诸如 rtx\_gui.cpp 中双视频落入 60 NVOFA 的确切分支落点、全仓隐藏回退路径的逐行清点、以及 VSR \-\> FG 对比 FG \-\> VSR 在实机片源上的客观画质指标（当前业内亦缺乏针对 CineRTX NGX/RIFE 栈的受控实测对比基准），均在本方案中标注为 Wave 0 至 Wave 4 的实证闭环任务，严禁凭猜测下断语。

## **一、 最高层级系统调研与全局因果诊断**

在启动架构重塑前，必须先从底层 API 契约、GPU 吞吐物理规律、硬件光流特性及上游多媒体生态四个维度完成顶层技术调研，将“工程假设”与“物理硬约束”彻底剥离。

### **1.1 跨子系统因果耦合诊断矩阵**

将 Phase 14 委托书披露的源码断点与底层硬件/系统机理对齐后，10 项核心诉求与 2 项核验任务的跨层联动关系归纳如下：

| 问题域与当前现象 | v0.5.0 只读取证坐标 | 底层系统与硬件硬约束 | 跨模块耦合影响 |
| :---- | :---- | :---- | :---- |
| 竖屏预览超出画布被裁切（议题 1） | bridge\_exports.cpp:252-267, 478-482 硬编码 960x540 共享环（pitch=3840）；workstation\_canvas.h:420-435 用 derivePreviewDimensions 从字节反推尺寸 | D3D12 默认资源堆须按 64 KB（65,536 B）对齐（论坛实证 \<64 KB 在 cuMemMap 下可能报 CUDA\_ERROR\_NOT\_SUPPORTED）8；行步长需 256 B 对齐1 | 决定播放器与转码器共享视口的零重建稳定性和任意画幅切换能力 |
| 双视频转码第 1 个用 60 NVOFA（议题 2） | job\_queue.cpp:199-245 仅单 worker\_thread\_ 串行循环；rtx\_gui.cpp:349-370 靠 activeSyncIds 批量同步 Pending 任务参数，且缺少任务配置隔离快照 | NVIDIA 官方 SDK 12.2 / 驱动 551.76+ 将非认证 GeForce 并发 NVENC 上限提至 8 路（社区与百科资料反映 2025 年底 591.44+ 驱动进一步放宽至 12 路），但高负载仍优先受限于显存容量12 | 直接制约核验任务 A 的多任务并发调度、显存仲裁与预览焦点切换 |
| 播放器无插帧且带绿色对比线（议题 3、4） | ngx\_remaster.cpp:111-203 将 vsr\_quality、enable\_truehdr 置 0 仅直通原始解码帧；preview\_viewport.h:136 默认 split\_ratio\_=0.5f 且 Shader 无模式屏蔽 | 60fps 周期上限 16.67 ms；第三方发行注记（TheAnimeScripter）测得 RIFE v4.26 1080p 2× CUDA 在 RTX 3090 上约 3.61 ms（720p FP16 TRT 约 3.01 ms）6；23.976fps 转 60fps 需无累计漂移分数步进9 | 与 NVOFA Shot-GOP 重置、WASAPI 主时钟同步、Seek/Step 状态清零及算力看门狗强绑定 |
| NVOFA 切镜果冻，RIFE 保持不变（议题 6） | bridge\_exports.cpp:714-758 仅对相邻帧对做单次 8x8 block-SAD 评估（evalBlockSadSceneCut），跨镜未阻止插值亦未重置硬件时间提示 | NVIDIA 官方 SDK 文档明确当帧间无时间连续性时须设 NV\_OF\_EXECUTE\_INPUT\_PARAMS::disableTemporalHints \= 17；社区实测（VapourSynth nvof-test）指出 NVOFA 无内建切镜检测且 cost 缓冲在静止场景仍有噪点6 | 需同步驱动 VSR 时域记忆复位与 NVENC 关键帧强制插入3；同时须严格与 RIFE 路线隔离1 |
| Win32 组件库无法换行且硬编码（议题 7） | rtx\_gui.cpp 与 workstation\_canvas.cpp 依赖坐标写死与 STATIC/EDIT/COMBOBOX/LISTBOX，缺自动折行与垂直滚动 | AuditImports 禁止静态导入 comctl32, uxtheme, d3d12, dxgi, ole32, shell32, dwmapi, comdlg321；DirectWrite IDWriteTextLayout 原生支持跨语言折行与精确行高测量16 | 决定可拖拽管线卡片、可展开任务卡以及多语言热切换后的自动回流布局是否成立 |
| 管线锁死 FG-\>VSR 与 VSR-\>FG 探索（议题 8） | hw\_transcode\_stages.cpp:185 硬编码 const bool use\_fg\_first \= true; | 1080p24 转 4K60 时，VSR-\>FG 将 VSR 吞吐降至 0.40x，但 FG 吞吐放大 4.00x（4K FP16 单帧达 63.3 MB）9；NVIDIA Maxine VFX 文档指出 TrueHDR 接收 RGBA u8 输出 RGB10A219 | 需在 4K 场景配置显存安全门禁、流估降采样适配及 TrueHDR 色域拓扑防呆规则 |
| 外部 i18n 困难、残留开关与 TODO（议题 5、9、10） | i18n.cpp 与 chromeText() 双裂；残留 RTX\_HAVE\_NGX\_SDK、RTX\_EMBEDDED\_SHIM、RTX\_SHIM\_STATIC 等宏；docs/TODO 存 7 项待办 | FFmpeg 8.0/8.1（2025.08–2026.03）移除了旧通道布局与旧帧计数等 API 并引入 D3D12 编码/滤镜20；SVT-AV1 采用 BSD 系许可并支持 CRF 0–634 | 关乎单 EXE 分发纯净度、静态合规与 Phase 14/15 演进边界 |

### **1.2 核心底层机理量化推演与生态选型调研**

在进入总体设计之前，三组跨模块物理规律的定量推演直接决定了 Phase 14 的关键工程取舍。  
首先是 **VSR \-\> FG 与 FG \-\> VSR 双拓扑的吞吐量、显存与画质权衡**。根据像素吞吐量（MP/s）与显存足迹的精确推算9，两种排列存在剧烈的非线性资源交换：

| 典型转码场景 | 拓扑顺序 | VSR 输出吞吐 | FG 输出吞吐 | 单帧像素显存（FP16 RGBA / NV12） | NVOFA 4×4 流场大小 |
| :---- | :---- | :---- | :---- | :---- | :---- |
| 1080p@24 \-\> 4K@60（空间 2.0×，时间 2.5×） | FG \-\> VSR（基线） | 497.7 MP/s | 124.4 MP/s | FG 工作在 1080p：15.8 MB / 3.0 MB | 0.49 MB |
| 1080p@24 \-\> 4K@60（空间 2.0×，时间 2.5×） | VSR \-\> FG（目标） | 199.1 MP/s（0.40×） | 497.7 MP/s（4.00×） | FG 工作在 4K：63.3 MB / 11.9 MB | 1.98 MB（等效精细度提高 4×） |
| 1080p@30 \-\> 4K@120（空间 2.0×，时间 4.0×） | FG \-\> VSR（基线） | 995.3 MP/s | 248.8 MP/s | FG 工作在 1080p：15.8 MB / 3.0 MB | 0.49 MB |
| 1080p@30 \-\> 4K@120（空间 2.0×，时间 4.0×） | VSR \-\> FG（目标） | 248.8 MP/s（0.25×） | 995.3 MP/s（4.00×） | FG 工作在 4K：63.3 MB / 11.9 MB | 1.98 MB |
| 720p@24 \-\> 1440p@60（空间 2.0×，时间 2.5×） | VSR \-\> FG vs FG \-\> VSR | 88.5 MP/s vs 221.2 MP/s（0.40×） | 221.2 MP/s vs 55.3 MP/s（4.00×） | 720p 7.0 MB/1.3 MB；1440p 28.1 MB/5.3 MB | 0.22 MB vs 0.88 MB |

从算法机理上看，行业实践文章指出超分算子应当先完成压缩去块与降噪重建，再由插帧阶段估计运动，否则低分辨率压缩块效应会污染光流或神经插帧匹配，而先插帧产生的伪影也会被超分器二次放大23；此外 VSR \-\> FG 让昂贵的 VSR 模型只需以源帧率（0.25×–0.40× 吞吐）运行，在 NVOFA 路径上还能借由 4K 下等效 4× 加密的 4×4 光流网格捕捉更细微的边缘运动9。但其反面约束同样严酷：插帧阶段吞吐量骤升 4.00×，且 SVP TensorRT 用户指南警示 4K 分辨率下的 RIFE TensorRT 往往要求 10 GB 以上显存6，社区对帧生成算法的经验亦显示高分辨下过高的光流估计尺度并不总能带来正收益24。**必须指出，目前尚无针对 NVIDIA RTX VSR 与 NVOFA/RIFE 组合的公开受控对比评测基准能够直接断言 VSR \-\> FG 在所有片源上必然胜出**；因此 Phase 14 的架构目标并非用新硬编码取代旧硬编码，而是通过可拖拽卡片开放两条拓扑并建立显存保护门禁，为实机 A/B 画质评测提供确定性通道。  
其次是 **NTSC 1001 时基与零漂移帧插值精度**。以音频为主时钟的 60fps/120fps 播放与多段拼接对时间戳整数整除性要求极高。依据精确整除验证，标准 Flicks（705,600,000 ticks/s）不仅可零余数整除 24、25、30、50、60、120 fps，亦可零余数整除 24000/1001（29,429,400 ticks/帧）、30000/1001（23,543,520 ticks/帧）与 60000/1001（11,771,760 ticks/帧），2 小时连续运行累积误差严格为 0.0000 ms9；若在跨帧率内部插值步进中按需引入 1001-Flicks（706,305,600,000 ticks/s，64 位整数可覆盖约 0.4 年连续时长，远超单部媒体长度），可使 23.976 \-\> 60 等非整数倍率采样完全在整数域内完成比较而彻底杜绝浮点舍入偏移9。  
最后是 **FFmpeg 8.x 上游演进窗口研判**。上游已分别于 2025 年 8 月与 2026 年 3 月发布 FFmpeg 8.0 "Huffman" 与 FFmpeg 8.1 "Hoare"（并已进入 9.x 周期）20。FFmpeg 8.0 正式确立每年一个大版本并每 3 个大版本清理废弃接口的策略，移除了旧的 channels/channel\_layout 位掩码（强制迁移至 AVChannelLayout::ch\_layout）等旧接口20；8.1 则引入 D3D12 H.264/AV1 硬件编码、scale\_d3d12 / deinterlace\_d3d12 / mestimate\_d3d12 计算滤镜以及 SVT-AV1 2-pass 支持20。然而，开发者资料亦指出跨越大版本会导致滤镜默认值与编解码行为漂移，建议生产环境谨慎锁版本（如 7.1.x 稳定线或 8.1.x 新硬件线）22。在 Phase 14 集中修复预览、队列、播放、Shot-GOP 与 UI 组件库的攻坚期同步更换静态 FFmpeg 大版本属于高风险并行变更，因此调研裁决为：Phase 14 保持当前静态 FFmpeg 基线并清扫已废弃的 frame\_number/ch\_layout/sws\_init\_context 等前向兼容点21，将 FFmpeg 8.1 迁移列为 Phase 15 独立演进任务。

## **二、 Phase 14 总体程序架构设计**

基于最高层级调研结论，Phase 14 将 CineRTX 总体架构收敛为严格单向依赖的四层正交模型，使转码队列与增强播放器共享同一套 L1 硬件互操作、L2 计算管线与 L4 呈现视口契约，仅在 L3 会话编排层的源端与汇端分叉1。

### **2.1 四层正交拓扑与端到端数据/控制流**

| 架构层级 | 核心组成部分 | Phase 14 关键结构演化 | 单向交互契约 |
| :---- | :---- | :---- | :---- |
| L4 交互与视口层 | Win32 宿主、D2D/DWrite 组件引擎、PipelineCard 画布、JobCard 队列、统一 PreviewViewport | 引入唯一新具名类型 UiNode 执行两阶段换行回流；分离 PlayerClean 与 EncoderCompare 视口模式；开放任务内多文件增删与 Batch/Merge 切换；接入 JSON i18n 热更新 | 仅通过 sys\_dynload 动态解析系统 UI/D2D 接口；向 L3 投递不可变指令，只读消费帧描述符与状态快照 |
| L3 编排与会话层 | EncoderJobQueue、增强版 MediaPlaybackSession、管线拓扑校验器、Flicks 时基调度器 | 废除 activeSyncIds 广播同步，确立入队不可变 TranscodeProfile 快照；升级工作池支持 VRAM 与 NVENC 水位仲裁并发；打通播放 FRUC/VSR/TrueHDR 调度与 16.67 ms 看门狗 | 持有工作线程生命周期与独立参数快照；将已验证拓扑（FG-\>VSR 或 VSR-\>FG）与单焦点预览权限下发 L2 |
| L2 媒体与计算管线层 | NVDEC/软解、NVOFA Shot-GOP 滑窗分组器、RIFE 引擎（保持不变）、VSR、TrueHDR/LUT、NVENC/CpuVideoEncoder | 在 NVOFA 分支前置 3–4 帧前瞻切镜/闪光/黑场分组（RIFE 路由完全不动）；解除 use\_fg\_first=true 硬编码；闭合 av1\_nvenc / hevc\_nvenc CQ/QP 与 libsvtav1 CRF 链路并删除 hevc\_cpu | 全程 GPU VRAM 驻留（仅 av1\_cpu 出口允许显式 GpuToCpuStaging 下传）；以 (active\_w, active\_h, active\_pitch) 槽位元数据驱动预览打包 |
| L1 硬件抽象与互操作层 | sys\_dynload 动态加载器、rtx\_ngx\_bridge.dll、CreateSharedHandle \+ cudaImportExternalMemory 共享环、WasapiAudioOutput | 将共享预览环扩展至 960×960（或 1280×1280）对称包络；拔除 RTX\_EMBEDDED\_SHIM/RTX\_SHIM\_STATIC/RTX\_HAVE\_NGX\_SDK 等冗余宏；强制 NVOFA 跨镜 disableTemporalHints=1 契约 | 严格隔离专有 NGX/TRT/NVOFA 边界（\[DEC-010\]）；严守静态物理 DLL 导入黑名单零命中（\[DEC-018\]） |

在端到端流转契约上，控制流与数据流实现完全解耦：当用户在 L4 拖拽换序 \[VSR\] 与 \[FG\] 卡片或切换任务输入列表时，L3 拓扑编译器首先校验阶段色彩域合法性并刷新卡片张量与显存预估徽章；任务提交后，L2 严格执行 L3 下发的不可变拓扑计划，并通过显式槽位四元组将有效矩形交给 PreviewViewport；无论处于转码还是播放状态，L4 均禁止通过资源字节数反推宽高，也禁止跨模式漏出对比分割线。

### **2.2 具名类型配额（AuditTypes \<= 35）与静态导入边界治理**

当前全仓具名类与结构体已占用 33 / 35（仅余 2 个名额）1。为防止 UI 组件、管线卡片与分组状态击穿门禁，Phase 14 锁定“全期仅新增 1 个具名类型（UiNode），以 34 / 35 保留 1 席安全余量”的总配额规则1：

| 演进子系统 | 具名类型预算策略 | 名额增量 | 零膨胀数据结构替代方案 |
| :---- | :---- | :---- | :---- |
| D2D/DWrite 自绘控件与两阶段换行引擎 | 新增值语义结构体 UiNode（通过枚举标签区分 Label、ScrollContainer、Toggle、Slider、JobCard、PipelineCard） | \+1（34 / 35） | 以扁平 std::vector\<UiNode\> 树结合自由函数实现排版与命中测试，避免为十余种控件各自建类 |
| D3D11On12 / D2D1 / DWrite COM 设备包装与文本缓存 | 不新增具名类/结构体 | 0 | 直接以成员数组或标准库智能指针/元组托管于既有 WorkstationCanvas 内部实现中 |
| 任意画幅动态预览契约 | 不新增具名类/结构体 | 0 | 利用 std::array\<uint32\_t, 6\> 或扩展既有共享环槽位头传递 (active\_w, active\_h, active\_pitch, color\_flags, peak\_nits, seq\_id) |
| NVOFA Shot-GOP 镜头分组与多特征切镜 | 不新增具名类/结构体 | 0 | 若 v0.5.0 仍保留 v0.4.0 曾记录的 ShotGroupSegmenter5 则直接复用；若已被移除，则在桥接/转码既有上下文内用 std::deque 滑窗帧描述符与自由函数实现（RIFE 保持零改动） |
| 实时增强播放器 FRUC \+ 16.67 ms 看门狗 | 不新增具名类/结构体 | 0 | 以 std::deque、std::tuple 及 std::atomic\<int64\_t\> 直接内置于 MediaPlaybackSession 与无头桥接上下文 |
| VSR ⇄ FG 排序及 JSON i18n 运行时覆盖表 | 不新增具名类/结构体 | 0 | 管线排序采用 std::array\<uint8\_t, 4\>；语言覆盖表采用 std::unordered\_map\<std::string, std::wstring\> |

在 PE 静态 IAT 净空方面，依据 \[DEC-018\]，主程序静态导入必须维持最小 Win32 基座（v0.4.0 实测红线为 GUI \<= 4 个基础系统 DLL、HEADLESS \== 2，严禁静态链入 comctl32, uxtheme, d3d12, dxgi, ole32, shell32, dwmapi, comdlg32 等黑名单 DLL）1。Phase 14 所有新增系统调用全部经既有 sys\_dynload 动态绑定，具体边界如下：

| 目标系统能力 | 运行时动态加载 DLL（经 sys\_dynload） | 关键入口与使用约束 |
| :---- | :---- | :---- |
| 字体测量、自动折行与 CJK 混排 | dwrite.dll | 动态加载 DWriteCreateFactory，生成设备无关 IDWriteFactory 与 IDWriteTextLayout，支撑换行测高16 |
| 硬件加速矢量组件绘制与文字合成 | d3d11.dll \+ d2d1.dll | 动态加载 D3D11On12CreateDevice 与 D2D1CreateFactory，包装已有 ID3D12Device 队列创建 ID2D1DeviceContext27 |
| 暗色标题栏与现代窗口外观 | dwmapi.dll | 运行时探针获取 DwmSetWindowAttribute，设置 DWMWA\_USE\_IMMERSIVE\_DARK\_MODE6 |
| 现代文件拾取器与任务栏总进度 | ole32.dll \+ shell32.dll | 仅在用户点击文件对话框或汇报 ITaskbarList3 进度时按需调用，不触发静态依赖 |
| 文本输入法（IME）与高阶编辑宿主 | user32.dll（允许的静态基础库） | 仅在激活文本/数字输入节点时，将单一复用的原生 EDIT 子窗口动态移位覆于 UiNode 坐标之上 |

## **三、 分模块深度设计与实现规约**

### **3.1 任意画幅零裁切动态预览契约（议题 1）**

现行架构之所以在竖屏转码时发生画面被按横屏画布裁切，源于三处硬编码链条耦合：ensurePreviewResources 将共享缓冲环锁死为 960×540（pitch \= 3840），rtx\_ngx\_bridge\_remaster 向外部报告固定 960×540 尺寸，而消费端 workstation\_canvas.h 的 derivePreviewDimensions 则试图从缓冲总字节数反推宽高，导致竖屏像素写出或采样与实际物理包络彻底错位1。此外，若每次切换横竖屏视频都销毁并重建 CreateSharedHandle \+ cudaImportExternalMemory 资源，不仅容易因小资源触发 \<64 KB 页对齐陷阱（开发者论坛实证小于 64 KB 在 cuMemMap 下会触发 CUDA\_ERROR\_NOT\_SUPPORTED）8，还会引起高频 cudaFree 导致的隐式 GPU 全局同步卡顿6。  
Phase 14 通过“对称方形最大包络缓冲池 \+ 显式有效矩形元数据”一举解耦：

> 1. **物理包络池定型**：将 ensurePreviewResources 分配的共享槽位由 960×540 扩容为正方形最大包络 960×960（默认推荐；高分屏配置可选 1280×1280）的 R10G10B10A2\_UNORM（4 B/px）线性共享缓冲环。按照 D3D12 行距 256 B 对齐与堆大小 64 KB（D3D12\_DEFAULT\_RESOURCE\_PLACEMENT\_ALIGNMENT）对齐规范计算，960×960 包络的单槽步长仍为 3840 B，单槽仅占 3.56 MB（以 3 槽环形缓冲计总占 10.69 MB；1280×1280 包络下步长为 5120 B，单槽 6.25 MB、3 槽总占 18.75 MB，具体槽位数随 kPreviewSlots 而定）1。整套工作寿命周期内共享句柄与 CUDA 映射只需创建一次，切换任意纵横比片源完全实现零重建。  
> 2. **任意纵横比偶数对齐写入表**：CUDA 打包核函数 launchPackV2 接收到源/目标帧尺寸 (src\_w, src\_h) 后，按长边不超过物理包络边长 M（如 960）进行等比缩放并偶数对齐，同时保证行步长 active\_pitch \= align\_up(active\_w × 4, 256\) 严格对齐且不超出 3840 B 物理包络上限：

| 输入/输出视频画幅 | 长边 960 有效尺寸 | 256 B 对齐行步长 active\_pitch | 有效帧数据（64 KB 页对齐） |
| :---- | :---- | :---- | :---- |
| 16:9 横屏（1920×1080 / 3840×2160） | 960 × 540 | 3840 B | 2048 KB |
| 9:16 竖屏（1080×1920 / 2160×3840） | 540 × 960 | 2304 B | 2176 KB |
| 1:1 方屏（2560×2560） | 960 × 960 | 3840 B | 3648 KB |
| 21:9 超宽屏（3440×1440） | 960 × 402 | 3840 B | 1536 KB |
| 4:3 标准（3072×2304） | 960 × 720 | 3840 B | 2752 KB |

> 3. **消费端零反推与 Letterbox/Pillarbox 居中**：彻底删除 derivePreviewDimensions 及两处 960/540 硬编码1。rtx\_ngx\_bridge\_remaster 在每次提交预览槽位时，通过原子槽位元数据同步发布 (active\_w, active\_h, active\_pitch, input\_is\_pq, peak\_nits, frame\_seq)；PreviewViewport 仅当 frame\_seq 递增（杜绝首帧未写出时借阅空槽位5）时才将该元数据精确装入 preview\_tone\_map\_cs.hlsl 常量缓冲。Compute Shader 据此计算等比内接视口矩形 scale \= min(dstSize.x / srcSize.x, dstSize.y / srcSize.y)，将居中框外区域填黑，按 srcPitch 精确寻址有效字节区域，彻底消除竖屏溢出裁切与超宽屏拉伸变形。

### **3.2 多任务队列状态隔离与显存/会话门控并发调度（议题 2）**

委托书披露，现行队列由单一 worker\_thread\_ 串行消费，而 rtx\_gui.cpp:349-370 的 syncActivePendingJobs 依靠 activeSyncIds 向队列内 Pending 任务批量同步参数，WM\_DROPFILES 与启动前预检又缺乏每任务独立配置文件快照及运行时状态隔离1。这正是“同时处理 2 个视频时第 1 个任务参数落入默认或相邻配置的 60 NVOFA”的架构级温床——由于未能读取 rtx\_gui.cpp 全文，确切是 activeSyncIds 群体覆写触发还是 validateAndNormalizeProfile 默认值回落，须在 Wave 0/1 通过单元测试断点锁定，但无论哪种分支诱因，均可由以下三项状态机重构彻底根绝1：  
首先，**废除 activeSyncIds 群体广播，实行“草稿与任务单焦隔离 \+ 入队即冻结快照”**。界面右侧检查器永远只绑定唯一目标：用户未选中排队项时编辑全局新建草稿 draft\_profile\_，点击某张 Pending 卡片时则仅绑定该 selected\_job\_id\_ 的私有副本；任何拖入（WM\_DROPFILES）或入队动作都在入队瞬间执行 TranscodeProfile 深拷贝快照。任务状态一旦迁跃为 Running，其关联参数面板即在 UI 上切换为锁定只读状态，任何外部参数改动或新增任务均无法反向改写已入队或正在运行的其他任务。  
其次，**升级 EncoderJobQueue 为“显存水位 \+ NVENC 会话上限双门控并发工作池”**。在硬件能力上，NVIDIA 官方与 SDK 资料表明现代 GeForce 驱动（551.76+）已允许最多 8 路并发 NVENC 编码（近期社区及百科资料亦报告 591.44+ 驱动进一步放宽至 12 路），但高分辨率 AI 管线往往远在触及编码器路数上限之前就先耗尽显存12。因此工作池调度器支持用户在 1..N 之间配置最大并发度（默认 1 稳健模式或自动受控 2 路），在每次试图从队列头部拉起新 Pending 任务时执行两道硬检查：一是评估该任务依据分辨率与管线拓扑（尤其 VSR \-\> FG 4K 峰值）估算的显存需求，只有通过 cuMemGetInfo\_v2 探测的当前空闲 VRAM 达到预估需求 1.25× 安全冗余时才予放行；二是为每个并发任务实例分配完全私有的 CUDA Stream、独立 HwTranscodeOptions 实例与独立 rtx\_ngx\_bridge 上下文，绝不通过全局静态指针或单例共享预览与编码状态，并在捕获 NVENC 会话上限错误时自动将任务安全回退至就绪队列等待前序任务释放槽位。  
最后，**引入单预览焦点仲裁机制**。当 2 个及以上任务并行转码时，仅当前在 UI 队列中被点选设为“预览焦点（preview\_focus\_job\_id\_）”的任务开启 launchPackV2 与共享环发布，其余并发任务静默旁路预览打包核以把全部 GPU 带宽留给推理与编码；用户在队列卡片间切换焦点时通过原子交换焦点 ID 无缝切入对应任务的实时画面。

### **3.3 硬实时 AI 增强播放器与纯净视口模式（议题 3 & 议题 4）**

当前播放器之所以有播放进度而无任何画质增强且画面被绿色竖线劈开，分别源于 createHeadlessPreviewSink 将 vsr\_quality 与 enable\_truehdr 强行置 0 仅通过 playbackPack 直通解码帧，以及 PreviewViewport 默认保留 split\_ratio\_ \= 0.5f 未按工作区语义隔离1。  
针对**绿色对比竖线（议题 4）**，在 PreviewViewport 内建立明确的双模式枚举状态 ViewportMode::EncoderCompare 与 ViewportMode::PlayerClean。进入播放器或无对比需求页面时强制切至 PlayerClean：每帧下发 preview\_tone\_map\_cs.hlsl 常量缓冲前物理锁死 splitOn \= 0u（阻断 float3(0.463, 0.725, 0.0) 竖线着色器分支1），同时屏蔽视图中央分隔线的鼠标命中测试与拖拽改变 split\_ratio\_ 逻辑，确保全画面纯净无遮挡；仅在转码预览启用 A/B 对比时才切回 EncoderCompare。  
针对**硬实时 60fps / 120fps AI 增强播控（议题 3）**，在 MediaPlaybackSession 的解码输出与 PreviewViewport 呈现沉没器之间插入确定性的 GPU 异步实时增强链（NVDEC \-\> \[NVOFA Shot-GOP 守卫\] \-\> FRUC 插帧 \-\> 自适应 VSR \-\> TrueHDR / 3D LUT \-\> Pack \-\> D3D12 ToneMap），按以下三大实时控制机制保证零飘移与硬实时预算1：

> 1. **有理数 Flicks 精确时间轴重映射与 ![][image1] 计算**：沿用并巩固 705,600,000 ticks/s 的标准 Flicks（以及必要时可拓展至 706,305,600,000 ticks/s 的 1001-Flicks）整数时基，确保 24/25/30/50/60/120 与 24000/1001、30000/1001、60000/1001 源帧和目标刷新率全部实现整数精确对齐与 2 小时 0.0000 ms 累计漂移9。实时重定时调度器维护一组解码滑窗帧对 ![][image2]，针对显示器目标周期槽位 ![][image3] 锁定 ![][image4] 的帧对并求取插值因子：

![][image5]  
当 ![][image6]（命中源帧原始相位）或当前帧对跨越镜头切分边界时，直接零损耗透传原始解码帧（或边界硬切帧），避免多余推理。对于 23.976fps \-\> 60fps 场景，该机制自动以连续平滑的有理数相位步进序列均匀采样中间流场，彻底根除传统 3:2 重复帧抖动。

> 2. **WASAPI 主时钟零漂移耦合与非线性操作清理**：WasapiAudioOutput 已消费音频采样时钟始终担任主时间基准 ![][image7]，视频呈现线程在满足 DXGI 可等待交换链句柄同步（GetFrameLatencyWaitableObject 帧步调机制，微软文档及图形分析表明每帧渲染前均须等待该对象以避免帧队列阻塞6）的前提下追踪 t\_audio × speed：视频略快则步调微候，音频超前则平滑丢弃中间虚拟插帧追赶。任何用户触发 Seek、StepForward(+1)、StepBackward(-1) 或倍速切换，立即递增原子 timeline\_epoch\_，瞬间丢弃解码预读队列与 FRUC 前后参考帧缓存 ![][image8]，下发 NVOFA disableTemporalHints \= 1 并清空 VSR 时域历史7；执行逐帧步进（Step \+/-1）时强制锁定 ![][image9] 并跳过插帧，保证审片人员始终观察到真实源帧。  
> 3. **16.67 ms 周期预算门控与自适应降载梯**：实时播放与离线转码的关键差异在于“不可卡顿”。参考第三方测试注记报告（TheAnimeScripter 在 RTX 3090 上测得 RIFE v4.26 1080p 2× CUDA 约 3.61 ms、720p FP16 TRT 约 3.01 ms）6，1080p 片源在主流 RTX 显卡上有充分余量跑满 60fps；但面对 4K 片源或 120Hz 高刷时极易撞击 16.67 ms / 8.33 ms 硬件算力墙（实际 GPU 各阶段耗时须待 Wave 4 Nsight Systems 实机采集确认）。为此播放流水线强制施加两道默认护栏：其一，默认播放 VSR 目标分辨率**自适应视口实际物理像素宽高**而非无谓放大到 4K，且 4K 输入下默认开启半尺度流估保护；其二，部署 GPU 事件耗时 EMA 看门狗，若连续 5 帧渲染总耗时超过目标帧周期的 85%，状态机自动按“下调 VSR 质量档 \-\> 降尺度流场或切换低耗挡插帧 \-\> 暂时旁路 FRUC 优先保 VSR 与流畅原帧率”三阶平稳降载并在视口角标明示，彻底防止音画撕裂或掉帧死锁。

### **3.4 NVOFA 类 GOP 镜头分组补帧架构与 RIFE 正交隔离（议题 6）**

当前 NVOFA 路径（bridge\_exports.cpp:714-758）仅对相邻两帧执行单一 8×8 block-SAD 检测（evalBlockSadSceneCut），既缺乏前瞻上下文来区分渐隐/闪光与硬切，又在误漏检跨越镜头时继续调用 nvOFExecute 与扭曲核函数，更未清除 NVOFA 驱动内部保留的跨帧时间运动提示，从而催生严重“果冻效应”1。按照用户明确指示：**仅改造 NVOFA 光流路线，RIFE 现有稳定路径保持原封不动**1。  
本方案引入借鉴视频编码 GOP（Group of Pictures）思想的 **NVOFA Shot-GOP 分组补帧流水线**，在解码与 NVOFA 调度之间注入确定性的镜头边界隔离层：  
在分组与前瞻机制上，系统在 NVDEC 输出与 rtx\_ngx\_bridge\_interpolate\_nv12 之间建立深度为 3–4 帧的 NV12 设备端前瞻滑窗 (F\_{t-1}, F\_t, F\_{t+1}, F\_{t+2})。滑窗内的帧在内存带宽受限的单一 CUDA 规约核函数内完成亮度平面 Y 的三项联合特征提取（不执行昂贵的全色域直方图）：8×8 分块 SAD 均值与 P90 分布、64-bin 亮度直方图 L1 距离、以及全帧均值亮度 mean\_Y 与方差 sigma\_Y（注：具体切镜、全黑 mean\_Y 与低方差 sigma\_Y 判定阈值以及 120 帧最大安全分组上限均为工程初始化参数，须在 Wave 1 测试夹具上校准定标）。联合前瞻滑窗可清晰裁决三类极易导致光流失效的边界条件：当 F\_{t-1} \-\> F\_t 与 F\_{t-1} \-\> F\_{t+1} 特征突变且 F\_t \-\> F\_{t+1} 稳定时，切分 ShotGroup\_k 结束于 F\_end \= F\_{t-1}、ShotGroup\_{k+1} 起始于 F'\_start \= F\_t；当 F\_{t-1} \-\> F\_t 与 F\_t \-\> F\_{t+1} 双双剧变但 F\_{t-1} \-\> F\_{t+1} 高度相似时，识别为**单帧爆闪/频闪（Strobe）**，不切裂镜头组而仅将该闪光帧标为光流禁区；当画面处于低均值、低方差的黑场/渐隐渐显（Fade-to-Black）区间时，因微弱压缩噪点会主导光流生成剧烈虚假拉扯矢量，同样将其锁定为禁止扭曲的平直锚定区。  
在组内推理与跨组边界执行契约上，系统严格践行“组内共享连续流场、跨组绝对停机复位”两原则：

> 1. **组内配对执行与首帧复位**：仅当相邻两帧严格隶属于同一同质镜头组（F\_i, F\_{i+1} ∈ ShotGroup\_k）且均未落入闪光/黑场保护区时，才调度 nvOFExecute 与 launchNvofWarpNv12。依据 NVIDIA Optical Flow SDK 头文件规范，处理每个新 ShotGroup\_k 的**第一对有效帧**（即 i \== start）时，必须在 NV\_OF\_EXECUTE\_INPUT\_PARAMS 中强制设置 **disableTemporalHints \= 1**（令硬件彻底抛弃上一个镜头的历史流场提示）7，同步清零宿主侧前向参考缓存；仅从该组第二对帧起才恢复 disableTemporalHints \= 0 以维持组内光流平滑度。  
> 2. **跨组边界（F\_end \-\> F'\_start）硬切保护**：凡跨越镜头组边界的时间戳槽位（落在 \[PTS(F\_end), PTS(F'\_start)) 之间），**物理禁止**向 NVOFA 传入跨镜帧对，改为由零消耗拷贝核按确定性相位策略输出最近源帧（α \< 0.5 输出 F\_end，α ≥ 0.5 洁净切换 F'\_start）；当推进至 F'\_start 时，同时向下游 VSR 发送 force\_reset\_temporal \= true 信号清除超分时域缓存，并向 NVENC 注入 per-frame IDR 与 NV\_ENC\_PIC\_FLAG\_OUTPUT\_SPSPPS 标志以确保编码关键帧精确对准新镜头首帧3。  
> 3. **RIFE 物理正交隔离**：上述前瞻滑窗、多特征判别器与 Shot-GOP 状态机完全旁路于 backend \== NVOFA 分支内部；一旦选用 RIFE，调用直接走回既有已验证通路，RIFE 模型推理、对齐与切镜逻辑零修改1。

### **3.5 可拖拽管线卡片交互与 VSR/FG 双向拓扑引擎（议题 8）**

为彻底废除 src/core/hw\_transcode\_stages.cpp:185 的 const bool use\_fg\_first \= true; 硬编码1，并探索“先超分再插帧（VSR \-\> FG）”与“先插帧再超分（FG \-\> VSR）”在不同片源下的实际表现，Phase 14 在 UI 与执行内核层同步推行可编排双拓扑方案。  
在卡片式交互设计（UI 层）上，工作区顶部开辟横向可拖拽管线导轨（由 UiNode 在 D2D 画布内渲染），将处理流程呈现为首尾锁定的模块化卡片：\[解码 NVDEC/Soft\] \-\> \[VSR 超分\] ⇄ \[FG 补帧\] \-\> \[TrueHDR\] \-\> \[3D LUT\] \-\> \[编码 / 视口呈现\]。中间核心 AI 节点 \[VSR\] 与 \[FG\] 支持直接鼠标左右拖拽换序、单击切换启用/旁路状态及展开参数微调；每当完成拖拽换序，导轨即时沿链传播分辨率与帧率变换标签（例如在 1080p24 转 4K60 下拖成 VSR \-\> FG 后，卡片底部实时更新为 1080p@24 \-\> \[VSR L4\] \-\> 4K@24 \-\> \[NVOFA 60\] \-\> 4K@60）以及显存占用与吞吐倍率预估警示。同时为保证色彩物理自洽，依照 NVIDIA Maxine VFX SDK 契约（TrueHDR 期望 RGBA u8 输入并升维输出 RGB10A2 PQ）19，导轨对 \[TrueHDR\] 与 \[3D LUT\] 实施合法性拓扑吸附——若用户将其拖至 \[VSR\] 或 \[FG\] 之前，卡片自动弹性吸附回 AI 算子下游并弹出 DirectWrite 气泡说明“HDR 色域变换必须位于 SDR 超分/补帧算子之后”。  
在底层执行引擎（L2 内核层）上，将分支决策权交还给 TranscodeProfile 中的拓扑有序数组 std::array\<uint8\_t, 4\>，完整打通并隔离两条物理数据路径：

| 拓扑模式 | GPU 数据流与格式演进 | 工程权衡与 4K 显存安全保护 |
| :---- | :---- | :---- |
| FG \-\> VSR（既有稳定基准） | NV12 \-\> \[FG: NVOFA/RIFE @ src\] \-\> NV12/RGB \-\> \[VSR: src-\>dst @ dst\_fps\] \-\> TrueHDR/LUT \-\> Encode | 保持既有显存峰与稳定基准不变；若跨镜重置发生在 FG 阶段，VSR 须接收 force\_reset\_temporal 避免残影叠加 |
| VSR \-\> FG（超分后插帧通道） | NV12 \-\> \[VSR: src-\>dst @ src\_fps\] \-\> RGBA/NV12(4K) \-\> \[FG: NVOFA Shot-GOP 或 RIFE @ dst\] \-\> TrueHDR/LUT \-\> Encode | VSR 仅计算 0.40×（24-\>60fps）或 0.25×（30-\>120fps）源帧9；NVOFA 可在 4K 网格获得 4× 矢量精细度并继续享受 Shot-GOP 防果冻保护9；针对 RIFE 4K 高显存风险（SVP 资料提示常需 \>10 GB VRAM6），启动前执行显存水位核验，并在 4K VSR \-\> FG 模式下默认提供半尺度流场保护开关（flow\_scale \= 0.5f）与全尺度对比选项24，高显存卡可直接切换全分辨率对比画质 |

### **3.6 Direct2D 与 DirectWrite 混合组件库及自适应换行排版（议题 7）**

现行界面大量拼装 STATIC、EDIT、BUTTON、COMBOBOX、LISTBOX 与写死行高（rowH \= 26）的坐标循环，一旦切换长文言或调整 DPI 便发生文本裁切与控件溢出1。面对“尽可能复用 Windows UI 组件，复用不了再设计”的诉求与 AuditImports 黑名单红线，经过底层技术选型，确立“动态加载 DirectWrite/Direct2D \+ 按需复用原生编辑宿 \+ 自研表驱动 UiNode 布局”的最优混合边界：  
在 **Windows 体系复用边界**上，全面淘汰脆弱的 Win32 通用控件外壳（comctl32 暗黑支持极差且不可静态导入1），转而通过 sys\_dynload 动态加载 dwrite.dll、d3d11.dll、d2d1.dll 与 dwmapi.dll：直接复用微软设备无关的 IDWriteFactory 与 IDWriteTextLayout 承担中英多语言自动换行排版、CJK 断行、双向文本与 ClearType 抗锯齿渲染（官方及技术实证表明其跨设备重建零开销且支持精确行度量）6；通过 D3D11On12CreateDevice 桥接主 D3D12 设备构建 ID2D1DeviceContext，在 GPU 侧完成抗锯齿圆角矢量绘制与 DrawTextLayout 合批呈现27；通过 DwmSetWindowAttribute 维持暗色标题栏6；并将唯一的原生 EDIT（白名单 user32.dll）按需移位叠加至激活的数值/路径节点上方，完美承接 Windows 原生中文输入法（IME）、光标准确度与剪贴板体验。  
在 自研设计核心（UiNode 两阶段自动回流排版引擎）上，仅使用 1 个新增具名类型 UiNode（描述 Label、ScrollContainer、Toggle、ComboPopup、Slider、JobCard、PipelineCard）通过树状数组构建全界面，每当窗口尺寸改变、DPI 变化或切换语言时，自顶向下严格运行两遍确定性布局：

> 1. **Pass 1（自顶向下约束宽度 \+ DirectWrite 换行测高）**：遍历检查器与卡片节点，对所有文本标签节点将当前面板可用宽度 avail\_w 传入 IDWriteTextFormat::SetWordWrapping(DWRITE\_WORD\_WRAPPING\_WRAP) 对应的 IDWriteTextLayout::SetMaxWidth(avail\_w)，随即调用 GetMetrics(\&DWRITE\_TEXT\_METRICS) 读取折行后的实际包络高度 metrics.height16。单行检查器控件高度动态扩展为 max(base\_ctrl\_h, ceil(metrics.height) \+ pad\_y)，彻底告别文本横向截断；父级 ScrollContainer 汇总所有子行真实高度形成 content\_height\_，自动算出垂直滚动条滑块比例并钳位滚动偏移。  
> 2. **Pass 2（物理布局与合批光栅化）**：在单一 ID2D1DeviceContext::BeginDraw/EndDraw 周期内按最终计算矩形裁剪并绘制滚动面板内容、矢量滑动开关、展开式任务卡片与可拖拽管线卡片，最后调用 DeferWindowPos 将受焦的原生 EDIT 框精准对齐到当前输入槽位。

### **3.7 面向外部译者的工程化 i18n 单源方案（议题 9）**

针对目前 i18n.cpp 的 kTableW、workstation\_canvas.cpp 的 chromeText()、cli/main.cpp 的 printHelp() 与 webui/app.js 四处词典分裂且全数硬编码在源码内的问题1，Phase 14 设计一套兼顾“外部非编程人员友好协作”与“单 EXE 绿色免配置分发”的 i18n 单源闭环架构：  
首先，确立**扁平按行有序 UTF-8 JSON 主词典**（locales/en-US.json、locales/zh-CN.json），严禁嵌套多级 JSON 对象，强制每一行对应一个独立键值与译文，全面支持具名占位符以适配语序差异（如 "queue.summary": "{codec} · {rc} {val} · {count} 项输入"）。同时在 tools/ 提供一个纯无头转换工具，能随时把标准 JSON 无损展开为按行对照制表符文档 locales/translation\_sheet.tsv（列格式为 key \| en-US \| target\_lang \| context\_hint），方便不熟悉花括号语法的外部译者直接用文本编辑器或电子表格逐行翻译并一键回写 JSON。  
其次，构建**CMake 编译期校验内嵌与运行期外挂热更新双闭环**：CMake 在每次构建阶段运行检查脚本，严格核对各 locales/\*.json 的键集合与 en-US.json 完全一致，且每条译文包含的 {placeholder} 变量名集合分毫不差（缺键或变量拼写错误直接在编译期报错拦截）；校验通过后将内置语种自动生成至只读 .rdata 表内嵌于 CineRTX.exe，彻底拔除 chromeText() 与重复的 CLI/WebUI 硬编码词条（WebUI 改由后端 /api/i18n/\<lang\> 直接透传统一词典）。与此同时，软件运行期每次启动或切换语言菜单时扫描可执行文件同级 locales/\*.json 目录，若发现外挂语言包（如社区译者调试中的 ja-JP.json 或校对版 zh-CN.json），立即经轻量内置解析器加载覆盖内置表并触发 DirectWrite Pass 1 自动换行重排与全局重绘，使译者脱离编译器即可实时检验界面文字是否溢出或误译。

### **3.8 编译开关审计与回退/兜底/备份路径清洗（议题 5 & 议题 10）**

依照 docs/TODO/README.md §1 奥卡姆剃刀原则及 2026-11-27 登记的“全仓回退路径/兜底路径/备份路径必要性审计”待办项1，对当前取证命中的全部条件编译宏及遗留旁路出具裁决清单：

| 审查目标与坐标 | 现有语义与行为 | 奥卡姆剃刀裁决 | Phase 14 清理执行方案 |
| :---- | :---- | :---- | :---- |
| RTX\_BUILD\_TESTS（CMakeLists.txt:667-689） | 旧式测试目标编译开关 | 确认已移除（当前无条件编联 rtx\_tests）1 | 维持现状，严禁任何 CMake/脚本重新挂回测试开关 |
| RTX\_SHIM\_EXPORTS（rtx\_shim\_abi.h:17-19） | 标记 DLL 构建侧导出函数符号 | **不可替代的工具链导出边界（留存）** | 仅保留于 rtx\_ngx\_bridge.dll 编译单元内部控制 \_\_declspec(dllexport) |
| RTX\_SHIM\_STATIC / RTX\_EMBEDDED\_SHIM（nvidia\_shim.h:66）1 | 允许将专有 NGX/TRT shim 静态内嵌主程序 | **违反 \[DEC-010\] 专有隔离与双轨冗余（拔除）** | 删除静态/内嵌条件宏与分支，主程序统一唯一走动态 rtx\_ngx\_bridge.dll 加载 |
| RTX\_HAVE\_NGX\_SDK（bridge\_exports.cpp:42, 392）1 | 无 NGX SDK 时编译空桩静默分支 | **典型的隐藏降级兜底桩（拔除）** | 将 NGX SDK 确立为 rtx\_ngx\_bridge 明确前置依赖，缺 SDK 在 CMake 配置期明确报错阻断，拔除无 SDK 假桩代码 |
| RTX\_HAVE\_SYSTEM\_CUDA\_HEADER（nv\_func\_tables.h:9）1 | 在仓内 CUDA 声明表与系统 CUDA 头文件间切换 | **导致工具链编译环境分裂的冗余开关（拔除）** | 锁定仓内唯一自包含 CUDA Driver ABI 声明表，通过 nvcuda.dll 动态解析，消除双路分叉 |
| derivePreviewDimensions 及跨期疑似遗留卫生项（nv\_encoder.cpp 死变量、build.bat 预设分叉等）1 | 字节反推画幅兜底、Phase 13 曾记录的环境变量死分支与多份 Help/词典 | **历史冗余旁路（全量核查拔除）** | 在 Wave 0 运行全仓 grep 清点全仓 483 个文件中的 \#ifdef RTX\_、fallback、backup、getenv 及 Phase 13 登记项是否已清净，仅保留经明确记录在案的架构级安全通道（播放 16.67 ms 看门狗降载与 NVDEC 不支持格式的规范 FFmpeg 软解上传通道） |

## **四、 附加专项核验任务裁决与补齐方案**

### **4.1 核验任务 A：Encoder 模式动态异构任务队列**

* **足量完成度裁决**：**存在控制面与并发调度断环（未足量完成）**1。  
* **全链路取证评估**：虽然 include/rtx/job\_queue.h:104-124 已声明了 enqueueJob、updatePendingJob、removeJob、moveJob、setJobOutputMode、removeJobInput 与 moveJobInput 等底层队列操作契约1，能够承载每任务不同转码参数与异构文件数量的模型底座，但在交互与运行期控制面存在三处未闭环：首先，Win32 GUI 前端（src/gui/rtx\_gui.cpp:71, 163, 593-640）仅接通了 IDC\_BTN\_QUEUE\_ADD / REMOVE / CLEAR 与平铺单行 IDC\_LST\_QUEUE（LISTBOX）1，根本未向用户暴露针对单一任务的内部多文件动态增删（addJobInput/removeJobInput）、顺序调整（moveJobInput）以及“独立逐一导出 (Batch)” vs “无缝拼接合并为单一 .mp4 (Merge)”开关控件1；其次，rtx\_gui.cpp:349-370 的 syncActivePendingJobs 依赖 activeSyncIds 集合把 UI 参数同步至待处理任务，导致队列选中态切换与多文件入队时参数隔离失效，无法保证异构任务独立配置不被误覆盖；最后，EncoderJobQueue 运行时仅有一个串行 worker\_thread\_1，缺乏多任务受控并发调度与多文件合并时的异构流规格对齐检验。  
* **闭环补齐方案**：依第 3.2 节彻底取消 activeSyncIds 并改用“单任务选定编辑 \+ 入队冻结快照”；借助第 3.6 节自研 JobCard 控件在队列卡片内原生展开显示每个任务的输入文件列表（带 \+添加文件、-移除、↑/↓移序 与 Batch/Merge 模式胶囊）及独立摘要参数，并结合多任务显卡 VRAM 水位调度，完整闭合底层 job\_queue.h 至 Win32/WebUI 的控制链路。

### **4.2 核验任务 B：编码码控模式（CQ、QP 与纯 CPU CRF）**

* **足量完成度裁决**：**存在失效入口与量程/导出校验缺口（未足量完成）**1。  
* **全链路取证评估**：穿透核查显示当前链路存在三项关键缺陷。第一，cmake/RtxFfmpegStatic.cmake:302-307 与 src/io/cpu\_video\_encoder.cpp:58-60 已明确因 GPL 隔离红线移除 libx265 而仅静态编联宽松许可的 libsvtav1（av1\_cpu）1，但 src/core/param\_schema.cpp:196, 220, 304 仍允许 hevc\_cpu 通过 Schema 校验，导致用户选择 hevc\_cpu 后直至运行时调用 avcodec\_find\_encoder\_by\_name 才失败1。第二，**CQ 与 QP 在不同编码器下的底层有效量程截然不同**：依据 NVIDIA Video Codec SDK 13.0/13.1 官方文档，NVENC 目标质量模式（CQ，VBR \+ targetQuality）在 H.264/HEVC 下的合法区间为 **0–51**，在 AV1 下为 **0–63**3（另需警惕：若某些路径经由 FFmpeg libavcodec/nvenc.c 包装调用，上游 FFmpeg 历史版本曾将 \-cq 选项范围限制在 0–51（0 为自动），且 \-cq 若未解除码率封顶容易触发带宽钳制30）；而恒定量化模式（QP，constqp）在 H.264/HEVC 下合法区间为 **0–51**，在 AV1 下则扩展为 **0–255**2。若校验层与滑块使用统一写死区间，必然引发 AV1 QP 截断或 HEVC CQ 越界。第三，纯 CPU CRF 模式对应 libsvtav1 软编，FFmpeg Wiki 规范与 SVT-AV1 官方指南确认其合法 crf 区间为 **0–63**（SVT-AV1 v3.0+ 支持 crf 0 / lossless=1 无损，标准有损甜点 25–35，预设 preset 0–13，10-bit Main 须明确指定 yuv420p10le）4，必须实证核查经唯一显式许可的 GpuToCpuStaging GPU-\>CPU 下传通道送入 CpuVideoEncoder 后确由 libsvtav1 编码产出而非回落至硬件通道。  
* **闭环补齐方案**：立即从 param\_schema.cpp、Win32 下拉框、WebUI Schema 与 CLI 帮助中物理删除 hevc\_cpu 残留入口；在 Schema 与 UI 滑块层引入如下联动量程映射，并在集成测试加入 ffprobe 码流实测断言（验证码流确属 SVT-AV1 / NVENC 且高低 QP/CRF 值对应码率单调收敛）：

| 编码后端与模式 | 合法控制参数与区间 | 像素格式与架构关键约束 |
| :---- | :---- | :---- |
| hevc\_nvenc CQ / QP | CQ: 1–51（0 自动）3；QP: 0–512 | 全程 GPU 零拷贝输入；CQ 需解除不必要的低平均码率上限以防假恒定质量32 |
| av1\_nvenc CQ / QP | 原生 SDK CQ: 0–63（FFmpeg 封装层如受限于 0–51 须在 Wave 1 实测对齐）3；QP: 0–2552 | 10-bit P010 输入优先；需在 Schema 中对 av1\_nvenc 放开 QP \> 51 区间并检验 nv\_encoder.cpp 实际绑定接口 |
| av1\_cpu（libsvtav1 CRF） | CRF: 0–63（默认建议 30 或 35，0 对应无损）4；Preset: 0–13（平衡 4–7）34 | 强制使用显式 GpuToCpuStaging 唯一 D2H 下传通道转换为 yuv420p10le 送入 CpuVideoEncoder4，严禁静默切回 NVENC |

## **五、 docs/TODO 残留收编与分波次验收门禁路线**

依据项目进度纪律，将 docs/TODO/README.md §3 及 Phase 13 归档表中尚未闭环的 7 项历史待办逐一分流收编至 Phase 14 交付周期与后续主线规划中1：

| docs/TODO 残留待办项 | 归属裁决与交付位置 | 客观完成判定标准 |
| :---- | :---- | :---- |
| 1\. 全仓回退路径 / 兜底路径 / 备份路径必要性审计 | **Phase 14 核心交付（Wave 0）** | 完成全仓 483 文件审计清单，拔除 RTX\_HAVE\_NGX\_SDK 空桩、RTX\_EMBEDDED\_SHIM、derivePreviewDimensions 等多余旁路1 |
| 2\. 融合高可读 SPEC.md | **Phase 14 封板交付（Wave 5）** | 将四层架构、类型红线、预览包络、Shot-GOP、双拓扑、码控矩阵与状态机收敛为单一权威 SPEC.md |
| 3\. Nsight Systems 线程级零拷贝线级证据补全 | **Phase 14 实证门禁（Wave 4）** | 导出 .nsys-rep 与 Memcpy D2H/H2D 画像，证实除 av1\_cpu 显式出口外全管线零意外 GPU-\>CPU 回读 |
| 4\. HDR10 物理徽标现场确认与 Color Matrix 闭环 | **Phase 14 实证门禁（Wave 4）** | 物理 HDR10 显示器点亮检验与输出 .mp4 BT.2020/PQ 容器标签 ffprobe 一致性通过 |
| 5\. 2 小时 Soak 长稳压测纳入资格认证门禁 | **Phase 14 封板门禁（Wave 5）** | 连续 2 小时播放（含高频 Seek）与 2 小时多任务并发队列压测，无 OOM、无句柄泄漏、无 A/V 漂移 |
| 6\. FFmpeg 8.x 主线演进评估 | **完成评估，定案 Phase 15 启动** | 已明确 FFmpeg 8.0/8.1 ABI 废弃变化（ch\_layout、frame\_num、sws\_frame\_setup）与 D3D12 滤镜/编码特性20；Phase 14 仅清扫废弃 API 调用以稳保核心重构，Phase 15 独立升级至 8.1+ |
| 7\. Linux 无头 Headless 形态评估 | **定案远期跨平台架构项（Phase 15+）** | Phase 14 通过 L1/L2 与 Win32/D3D12 严格隔离，确保未来接入 Linux Headless 形态时 L2/L3 零返工 |

为保证所有改动受控推进且每一步均有硬性门禁兜底，全栈工程实施划分为以下 6 个正交波次：

> 1. **Wave 0 — 编译卫生清剿、回退路径审计与 hevc\_cpu 剔除**：拔除 RTX\_EMBEDDED\_SHIM、RTX\_SHIM\_STATIC、RTX\_HAVE\_NGX\_SDK 空桩与 RTX\_HAVE\_SYSTEM\_CUDA\_HEADER 分叉；完成全仓回退/兜底/备份路径逐文件清点并形成保留白名单；剔除 param\_schema.cpp 残留的 hevc\_cpu 入口；锁定 rtx\_gui.cpp 中双任务落入 60 NVOFA 的精确断点日志。**验收门禁**：全仓编译零新增告警，AuditTypes \<= 33/35、AuditImports 黑名单零命中、AuditPrivacy \= 0。  
> 2. **Wave 1 — 任意画幅预览环、NVOFA Shot-GOP 与三码控闭环**：升级共享预览环至 960×960（或 1280×1280）对称包络并废除 derivePreviewDimensions；实现 NVOFA 3–4 帧前瞻滑窗分组、GPU 单遍多特征切镜/闪光/黑场检测与跨组 disableTemporalHints \= 1 \+ IDR 重置（经代码 diff 核验 RIFE 路径 0 字节修改）；校准 NVENC CQ/QP 分编码器量程并打通 av1\_cpu（libsvtav1 CRF）全链路。**验收门禁**：1080×1920 竖屏与 3440×1440 超宽屏预览零裁切单测通过；切镜与爆闪样本 NVOFA 跨界 0 推理调用；ffprobe 验证 CQ、QP 与 libsvtav1 CRF 输出均真实有效。  
> 3. **Wave 2 — 硬实时增强播放器、纯净视口与 VSR/FG 双拓扑引擎**：在 PreviewViewport 分离 PlayerClean 模式物理关闭 splitOn 与绿色竖线；打通播放链路 NVDEC \-\> Shot-GOP \-\> FRUC(α) \-\> 自适应 VSR \-\> TrueHDR \-\> ToneMap 实时流水线，接入 Flicks 音画同步、Seek/Step 状态清零与 16.67 ms 看门狗；解除 use\_fg\_first \= true 硬编码，打通 VSR \-\> FG 与 4K 显存/流尺度门控。**验收门禁**：23.976fps 片源实时播控出现平滑插帧且无绿色分割线；Seek 与 Step \+/-1 无残影且无 A/V 累计漂移；VSR \-\> FG 与 FG \-\> VSR 均可端到端完成 1080p-\>4K 转码。  
> 4. **Wave 3 — 动态异构多任务队列、D2D/DWrite 组件库与全栈 i18n**：引入唯一新类型 UiNode，经 sys\_dynload 动态加载 dwrite/d2d1/d3d11/dwmapi 实现两阶段自动换行与滚动检查器；上线水平可拖拽 PipelineCard 与可展开 JobCard（开放任务内多文件增删排序与 Batch/Merge 切换）；废除 activeSyncIds 并上线 VRAM/NVENC 门控工作池与单预览焦点切换；落地扁平按行 locales/\*.json（附 TSV 转换器）、CMake 构建期占位符校验与运行期热加载回流。**验收门禁**：AuditTypes \<= 34/35、AuditImports 零违规；连续双视频异构入队及并发执行下第 1 任务配置 0 串扰；中/英语言包热修改及 DPI 切换下标签无截断。  
> 5. **Wave 4 — Nsight 线级取证、HDR10 现场点亮与双拓扑实测**：通过 NVIDIA Nsight Systems 采集增强播放与转码完整硬件画像，确认除 av1\_cpu 出口外零意外 PCIe 回读并测出各阶段真实微秒级耗时；在物理 HDR10 显示器验证 PQ/BT.2020 信号点亮；实机采集 VSR \-\> FG 与 FG \-\> VSR 在真实片源上的吞吐、VRAM 峰值与客观/主观画质对比基线。**验收门禁**：产出可审计的 .nsys-rep 证据摘要、HDR10 实机记录及双拓扑实测对比表。  
> 6. **Wave 5 — 2 小时 Soak 压测与 SPEC.md 权威收官**：执行连续 2 小时 AI 增强播放（含脚本化随机 Seek/倍速）及 2 小时异构多任务队列满载转码压测；汇总全套架构契约、门禁数字与 Phase 15 FFmpeg 8.1 迁移规划撰写单一权威 SPEC.md，刷新 docs/TODO/README.md 后封板发布。**验收门禁**：2 小时 Soak 零崩溃、零 TDR、句柄数与显存占用平稳收敛，全仓 ctest 全绿通过。

#### **引用的著作**

> 1. 01\_CineRTX Phase 14 顶层架构演进与全栈缺陷根治领域专家咨询委托书.md, [REDACTED_ID]  
> 2. Using FFmpeg with NVIDIA GPU Hardware Acceleration, [https\://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/ffmpeg-with-nvidia-gpu/index.html](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.1/ffmpeg-with-nvidia-gpu/index.html)  
> 3. NVENC Video Encoder API Programming Guide, [https\://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html](https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html)  
> 4. Encode/AV1 \- FFmpeg Wiki, [https\://trac.ffmpeg.org/wiki/Encode/AV1](https://trac.ffmpeg.org/wiki/Encode/AV1)  
> 5. 01\_CineRTX Phase 13 顶层架构重塑与全栈能力演进领域专家咨询委托书.md, [REDACTED_ID]  
> 6. CineRTX Phase 13 顶层架构设计, [REDACTED_ID]  
> 7. NVIDIAOpticalFlowSDK/nvOpticalFlowCommon.h at master \- GitHub, [https\://github.com/NVIDIA/NVIDIAOpticalFlowSDK/blob/master/nvOpticalFlowCommon.h](https://github.com/NVIDIA/NVIDIAOpticalFlowSDK/blob/master/nvOpticalFlowCommon.h)  
> 8. Problem importing small committed resources from D3D12, [https\://forums.developer.nvidia.com/t/problem-importing-small-committed-resources-from-d3d12/297867](https://forums.developer.nvidia.com/t/problem-importing-small-committed-resources-from-d3d12/297867)  
> 9. [REDACTED_ID]  
> 10. D3D12 Memory Allocator: Optimal resource allocation, [https\://gpuopen-librariesandsdks.github.io/D3D12MemoryAllocator/html/optimal\_allocation.html](https://gpuopen-librariesandsdks.github.io/D3D12MemoryAllocator/html/optimal_allocation.html)  
> 11. Secrets of Direct3D 12: Resource Alignment \- Adam Sawicki, [https\://asawicki.info/news\_1726\_secrets\_of\_direct3d\_12\_resource\_alignment](https://asawicki.info/news_1726_secrets_of_direct3d_12_resource_alignment)  
> 12. NVIDIA quietly increased NVENC limit again from 5 to 8 concurrent, [https\://www\.reddit.com/r/PleX/comments/1afeno2/nvidia\_quietly\_increased\_nvenc\_limit\_again\_from\_5/](https://www.reddit.com/r/PleX/comments/1afeno2/nvidia_quietly_increased_nvenc_limit_again_from_5/)  
> 13. How to Increase number of NVENC concurrent sessions, [https\://forums.developer.nvidia.com/t/how-to-increase-number-of-nvenc-concurrent-sessions/169367](https://forums.developer.nvidia.com/t/how-to-increase-number-of-nvenc-concurrent-sessions/169367)  
> 14. NVENC \- Wikipedia, [https\://en.wikipedia.org/wiki/NVENC](https://en.wikipedia.org/wiki/NVENC)  
> 15. 8 Hardware Encodes With NVENC and the latest NVIDIA drivers, [https\://www\.youtube.com/watch?v=Uuj31fl60uo](https://www.youtube.com/watch?v=Uuj31fl60uo)  
> 16. DirectWrite \- Win32 apps \- Microsoft Learn, [https\://learn.microsoft.com/en-us/windows/win32/api/\_directwrite/](https://learn.microsoft.com/en-us/windows/win32/api/_directwrite/)  
> 17. Introduction to DirectWrite \| CodeGuru, [https\://www\.codeguru.com/cplusplus/introduction-to-directwrite/](https://www.codeguru.com/cplusplus/introduction-to-directwrite/)  
> 18. DirectX Factor \- Text Formatting and Scrolling with DirectWrite, [https\://learn.microsoft.com/en-us/archive/msdn-magazine/2013/october/directx-factor-text-formatting-and-scrolling-with-directwrite](https://learn.microsoft.com/en-us/archive/msdn-magazine/2013/october/directx-factor-text-formatting-and-scrolling-with-directwrite)  
> 19. NVIDIA Video Effects (VFX) SDK User Guide, [https\://docs.nvidia.com/maxine/vfx/1.3.0/nvidia-vfx-sdk-user-guide.pdf](https://docs.nvidia.com/maxine/vfx/1.3.0/nvidia-vfx-sdk-user-guide.pdf)  
> 20. FFmpeg, [https\://www\.ffmpeg.org/](https://www.ffmpeg.org/)  
> 21. FFmpeg/doc/APIchanges at master \- GitHub, [https\://github.com/FFmpeg/FFmpeg/blob/master/doc/APIchanges](https://github.com/FFmpeg/FFmpeg/blob/master/doc/APIchanges)  
> 22. FFmpeg: A Must-Know Cheat Sheet for Developers \- Fora Soft, [https\://www\.forasoft.com/learn/video-encoding/articles/ffmpeg-cheat-sheet-developers](https://www.forasoft.com/learn/video-encoding/articles/ffmpeg-cheat-sheet-developers)  
> 23. Real-Time Video Upscaling: 5 Tools for Streaming 2026 \- Fora Soft, [https\://www\.forasoft.com/blog/article/5-best-ai-video-enhancement-tools-for-perfect-streaming-2026-guide](https://www.forasoft.com/blog/article/5-best-ai-video-enhancement-tools-for-perfect-streaming-2026-guide)  
> 24. NVIDIA 590.26 preview drivers introduce Smooth Motion frame, [https\://www\.reddit.com/r/nvidia/comments/1lyojgb/nvidia\_59026\_preview\_drivers\_introduce\_smooth/](https://www.reddit.com/r/nvidia/comments/1lyojgb/nvidia_59026_preview_drivers_introduce_smooth/)  
> 25. FFmpeg 8.0 Released With OpenAI Whisper Filter, Many Vulkan, [https\://www\.phoronix.com/news/FFmpeg-8.0-Released](https://www.phoronix.com/news/FFmpeg-8.0-Released)  
> 26. public inbox for ffmpeg-devel@ffmpeg.org, [https\://lists.ffmpeg.org/lore/ffmpeg-devel/?t=20251201124214-](https://lists.ffmpeg.org/lore/ffmpeg-devel/?t=20251201124214-)  
> 27. D3D11On12CreateDevice function (d3d11on12.h) \- Win32 apps, [https\://learn.microsoft.com/en-us/windows/win32/api/d3d11on12/nf-d3d11on12-d3d11on12createdevice](https://learn.microsoft.com/en-us/windows/win32/api/d3d11on12/nf-d3d11on12-d3d11on12createdevice)  
> 28. 使用D3D11on12 的D2D \- Win32 apps \- Microsoft Learn, [https\://learn.microsoft.com/zh-cn/windows/win32/direct3d12/d2d-using-d3d11on12](https://learn.microsoft.com/zh-cn/windows/win32/direct3d12/d2d-using-d3d11on12)  
> 29. D2D using D3D11on12 \- Win32 apps \- Microsoft Learn, [https\://learn.microsoft.com/en-us/windows/win32/direct3d12/d2d-using-d3d11on12](https://learn.microsoft.com/en-us/windows/win32/direct3d12/d2d-using-d3d11on12)  
> 30. AV1 NVENC Config for FFMPEG \- GitHub Gist, [https\://gist.github.com/Nicklas373/6cf92b3594561bff326697a93ffb2e5b](https://gist.github.com/Nicklas373/6cf92b3594561bff326697a93ffb2e5b)  
> 31. Suggestions for AV1\_NVENC and FFMPEG Improvements, [https\://www\.voukoder.org/forum/thread/1478-suggestions-for-av1-nvenc-and-ffmpeg-improvements/](https://www.voukoder.org/forum/thread/1478-suggestions-for-av1-nvenc-and-ffmpeg-improvements/)  
> 32. ffmpeg av1\_nvenc: using constant quality \-cq seems to cap bitrate, [https\://superuser.com/questions/1937888/ffmpeg-av1-nvenc-using-constant-quality-cq-seems-to-cap-bitrate](https://superuser.com/questions/1937888/ffmpeg-av1-nvenc-using-constant-quality-cq-seems-to-cap-bitrate)  
> 33. \[FFmpeg-devel\] \[PATCH\] avcodec/nvenc: add AV1 encoding support, [https\://ffmpeg.org/pipermail/ffmpeg-devel/2022-November/303539.html](https://ffmpeg.org/pipermail/ffmpeg-devel/2022-November/303539.html)  
> 34. SVT-AV1/Docs/Ffmpeg.md at master \- GitHub, [https\://github.com/AliveTeam/SVT-AV1/blob/master/Docs/Ffmpeg.md](https://github.com/AliveTeam/SVT-AV1/blob/master/Docs/Ffmpeg.md)  
> 35. Minimalist Guide to AV1 Video Encoding \- Tech Blog, [https\://tech.marksblogg.com/av1-video-encoding.html](https://tech.marksblogg.com/av1-video-encoding.html)  
> 36. Does AV1 really undeniable compress more efficient than H.265?, [https\://www\.reddit.com/r/AV1/comments/1qiampv/does\_av1\_really\_undeniable\_compress\_more/](https://www.reddit.com/r/AV1/comments/1qiampv/does_av1_really_undeniable_compress_more/)

[image1]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAA0AAAAVCAYAAACdbmSKAAAAmElEQVR4XmNgGAVDFSgD8SQgjkCXwAXuAHEdlB0DxP+B2ATKl4ZiFPAXiN+jiZ1ggGiEsfmR5BgOMUAkUQSBIBoqzsiAZiBIIUjiK7IgFJgyQOSagdgWWaIcKgEyFR0YM0DkMtAlYJo00SUYEJowgBgDRMIDTZwTKo5VEwg0MEAk9YHYDIifMkCCHwReM0BcAQpdFqjYsAMAnF8gItqAq5YAAAAASUVORK5CYII=>

[image2]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAFIAAAAVCAYAAADVcblPAAAChUlEQVR4Xu2YP0gcQRTGn2ChaBD/QJQkhWJjZSEJBFIqaG9nelOkSyGkSpMqjb3CYSGBkDZdikDKtJFAQDhEtLSKjZhkPmafjt/NzM7uztrc/eBxd9+8m7f79s3s2xUZMGBAnzBk7Kr47GdOWKjKHxYc/iXaA/1DTXi+kH3XP7QACgkxJngghVfGFlkkOmIDvOUBw6jYsRzoifjm0zgHPJCZl8YuWEzBd9AMKhZ+j3igINfJrYiN0yVdQZxtFlsAx/CcxRjrkpbIUJUo71moiVb+Dg8UIA6S3TbfjP1iMcalsc8sesDJuX7Dxk6d31vO9yboBcP8ykdjj4vviOOOtcWSxAunBziXJWFSrN8LR9uXfFWoaBx0D0rO/bcKI1Ih7rhY57Klgj1JK8W1BdcpA6E4567TPZKcyDmxzviMcWTsL2mhILg4dUEczLvqaD8kf+WjM0CllxE6xx5SEwmfL6T5qmRMrC/2lzpoBWJZKdiXfZX/VarHQcfxU2yMslUIkhP5UKzzMg84PBXrE2p7coI4XRZrUNaKZU8k7n5w3uABh0NJnxCPV7MsJqKNeKjtcdkrLMS9JxLA2fe0ouAOmjLhJ7HVe0b6vNwu2RjoCFIqH3GQdLRtIXIkUjuIZI7FbvKMnjwb9kEfHbFNLN8Ynkg8kbiZcAwY9kAfiKPdRogcicQqjcXoQffJHMTmKetVq4AnjtcsOuRIJB6J37FYBpZj09dn2G/xBIK2wpc09ymoCbqv49MXBzRNpBZX5ZxMG9tlsSIzYg/OtySfiV2SOUAcVEvsphZK5JTY5CNJH4xt3h2+AS3SGxZTuZaa7+AcQm9LfD1nE3DhYSFCiUxhzdhvFkP8B7FOs2sGMcreAAAAAElFTkSuQmCC>

[image3]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAHkAAAAVCAYAAABizEFoAAADWklEQVR4Xu2ZTegNURTAj7CQ748SKR9JSaJEkSVRYoEdihQWVhaUjZWSFRYWNv8kSWwslIX0YiNKKVZSjwVFUopCPu7Pvac5/9O8+c/7v3nzXplfnd6dc+7MnLmf59wn0tDQ0NDQ0NDQPQuC/Eny1Nn6Ce/77JU53JbMv7HkTbqndlYGeeiVQ8YyiY101Bv6xCnJOmaVs3moczlHd9fpvge57nS1gTMjXjlknJXYcPO8oU/wrnvp952zWZggL5wOH7lvi9NfCrLb6WoDh9Z55ZDxSaKfdXAsyI0gUySbzctH1chggix1OlYb7pnk9MziRU7XVyZK3OvWSHSIMjKs4CN7n7IiyPkgE4yuCuZKXFYVZp52dB5nvCLwVfLrn/OKfvMsyNsgPyQ6RBkZVvBxcyqvl9j4B4O0kq4qHgfZ6nRFnexh0HVTvxbeS3UOrZbsA8vK1H93FjNdYl2Wvx1BTkoWGD0y9XplZpBfXhnYL/Fdx70hBwYgdV97wyDBoby05IFEm48QBwGz9meQw5I1NHsb6U3RIMHGNxzwhg60gmz3yoQOyrFg36XeCW8YFJqW7POGBMHOLq8cAMxW/HweZKGzFXFVyncO/PYKA8EYz2FWF/FNYr353tAjt7yiLMxSHMoLXmZL+cZReI4GcGWlDPihqdP9dF017MMs10XogOlUT1MnVp2qGfc3M3IZeYrdj5jdzGQgEi+z91Fvb5cyFrraKDvNNbYRY+sFG1F34pXEd7ecXtHUyWYBnhlB2hLbWicXufYViasFXAxyM5UZUATEPJf2mpP0pbEOEczsMTb2aZL3xRKXbDub6kQPQRQNuIBctoplcaPEZ2qG0Uk+pHoIObSnLdGmWYBng4w+OKHu5FReK/HbFHucyhmGbYOu4EFEgexz15yNhx4Ksild09iDoC2jP5CAi2sa5YnR94Lmtd0Ip2Gge3WeMAgt6OwAaEkW2LJ12U62Z9w9dXIR+lBG8AVraBg3tKk9WSQw/JLKZTt5ltH3TCv9nk5lZnJegNZQHlZO+wfLS8kmkO9k7XywnczAqAQCGk2dcIrc705mbhgnmrcTfDFhPhob1yOpvE3inyJH0rWeoS+RGD9UAlGypdZD9f8Azsfz0sdpkumJkzQoA/oEe2n+AgVP8p1qkA4XAAAAAElFTkSuQmCC>

[image4]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAHUAAAAVCAYAAAB48KHmAAADD0lEQVR4Xu2ZTcgOURTHj1BE5ONNvhIWko93oSgfG7EkRSIWlrJRFCW9OwspC2VDeslCPjeykcUTpUSSSIl6WBBCFhTycf6duc2d0zMzd+6dee+zmF/9mzvnzL3PmTn33rl3HqKWlpaWlpaWlhYnFrPuamPNTGB9Y3WVvYhRrH+s7drRZ1xnfdfG2NxiDWtjjZxmvWCN1o4SNpAkdYV29BmIsauNsWniwWGU3SZpe5XyuXKHpD7aGikOkfzmZO3IYQbJ9Ye1IwYYNTNZgyRBoQyFsoPS9nyZSFIf7TxLylVHeRWWk1/nQ1xXSerOZU3Lukeex6y3rF8kQaEM+XKUpJ392uEB4vhI0t6X5Hxe5op6WE/yG8Pa4cB5krhQ3zy/m/YFMXlPElQIB1gXtDGQYyRxTdGOGhhP0mmOa0dFxpDEeE07YoOgHmpjAqY812nPTLsntMOTos72jvVXGx2YxPpBklAkNpS1JDHi2Iup2lAB7Ba8WEAS1C7tSIDvlDaWYKa0RdpRkaLOBjra4AA6wlhtDAAjFHFixPYCvnHaWMI+1gfK79ClYCuDyk2tLs+RtI9EVwX18lbk6ITokD6Y/TIUCmLsaqMDWAhu0kYL+L2Tip6L6cjwxyo/YW21zkPAIuoNuY8S9G67s+Em7S2GPYLPsoasc1cQC34De2hfUP+IdX7JKt+j/PttNKmoaF7y2J+ZJK6j9GtOXeAGkdiusvcCI/S3df7SKgOT8Cusvcm5L9jGoP4N7XAA9cyMsZLSJD5PjpeTo6bRpH5lvWbNYl207I9Ym0kWKzEwq0pMla9IviwZsBqG70xyjj3mltTtzXySdldrRwG4fidrN8lzBIgZzw4dM28B1WhSi0Cj+FrSb2Dh1mGdZH3KumoDDzxv6nSlaHUeLak/k+P9jDU+n0lGwhxKb/xp6u4LzKhfSr0XdNGSio8Je8jtG+gaSr9IlQn/aISAm8VNTydZ5A2wNmauiA9eFx3WA2U3FCV1G+sgyX2iPDvrDmMJhU9BTbDMKuPh9OMrAizUBouipHrzH5CSqEzp/uubAAAAAElFTkSuQmCC>

[image5]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAmwAAABKCAYAAAAG/wgnAAAEsklEQVR4Xu3dTahtYxgA4E+oK/JT8hNFEik/AyMDkm5mDFAUEwxMZEBRBrrFHRqZSd2ukkhJUpLBzUjuVDERbqJISijJz/e21sq3v73WPuvszlpnn7ufp972Wu/af+fswXr7flMCAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABOZ//WiYk9l+O7OgkAQL+L0/wF2z85DtdJAACWvZrjyxy/tMdTeyw1nxMFYjy+vHgZAIA+UTzdUCcndCjN36IHAHCg1cXTOW0uukqnMDR+7ew6AQDA8Pi1P+pEj8t3iPP+f+qCofFr19UJAABSOpbjZHt8R5HvK+L2SvneTxXHAAD0+D3Hre3x5+3jWTk+yPFujvfT3o9v6wq2+3OckePa9vzM9nFOXWvgFC6sEwAA67gsNQXUZ0XuidR0W07lp9R85vlF7khxPKeuWJ3CBTmeqZMAAHuhG7/WtYTFJISpxWeVXbJzKQu2aO2L7xEtfe/leLa4tsqVqXldTKaofZGaFksAgD3VFWrRynZXeWFCJ3JcXeXWFZMduq7OnWaelgVb/N2x5Eh5PtZQwRZF4J91EgBgW8XkibGtYp26YCtFS+PTVW7IUMEW6vcFADbMKzl+S00LUozdYhrdhInd6gq2aJWrC6uYkPFVlRuyqmCL97moTgIAmyG2e3qwOI/FYh9KzazL6CobqxtbtSpOpe0eK/VknRipK9ii+7SvYIsYY1XBdiLHPXUSANh/N6blAuD5HL+mxRmYr+d4pzhn96J17Fhq9iat4+bieX26gu3StPx7RbH2bZUbsqpgO56GrwEA++iHtLz9Uty048Ze7gAQS2hcUZxP5c7TIIZEy2LM1FzHqjFsUbDFenRj7FSwxe8MAGyYn9PyDTy6xeqi4K/2MZa0uLu8UKm3feqLbbbuTMxVBVucX1Ocr5pxuqpgi3Fwt9RJAGD/XZLj7+L8hRyPpubGHjf+uB7iPHYUiILr0zbH7sX/9JM6OUJZsMUM0+hGDd24wU60ttUFXSmuvV0nW6teBwBsgAfSYnddjJXqNjmPrryvkxv6XvoxNf/PLh5fvLyk3ung+tS87qUqH9bdosvvCwAHWDd+7b7UtLB9uHh5EtES9Uad3CDf14mJ1QXbKuv8PrfneKROAgAHR7cuWxRRc63RFoPoxw6kn9vhNO0epn3GFmzn5ri3To6gdQ0A2LV6IP0m+SbH0To5sa7rdAqxDh8AwGixzEg5titmsW6S8rtNVUABAGy8GC+3ycXQJn83AIBZDI1fG1sovZV2fu7DaXm3gTqG9I1f2+nzAABOK1H8HKqTA4YG409VQMWEgwgAgK3WFVux/lsUZLHkRCwQe6R7QmHugi12A+i8lpqZs/Hd5l7mAwBgX0WxdVWOk0XuzdQUcOFUEbEAbXd8U3s9TFWwvZiaBYbL3SFuawMAYKtFARZrjNXmbmHr0zemDQBg6xzP8VGdTP0FW2yzFQVbPM4h9u/8uE4CANDoK9gAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAACA1f4D2+re9NDoyZcAAAAASUVORK5CYII=>

[image6]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAFoAAAAVCAYAAADGpvm7AAACRElEQVR4Xu2Yv0sdQRDHJyQphIARQYVYaAKKjRZiOvtAQCtB1EJMkyJEQgpBRASxF/EfSGFrHcTi0EYUQgptxBQRLIMg2gghmS8zq/fG893bvbsQufvAlztn7r1dvzu3Px5RRcUDYJgV2WBFvjxi/aHK6MKJWF/0Wjr6WR9tMMYE65r1lfXU5HxoJqnoUhn9nLVC8hpDc7XpG85ZO3rfRfLs65usH8d6LZXR71hjrEG63+hlklycJRPrYZ3W0Vt97jNJRYMHb/QW3TUmjXpGI/7TxDo1PmLiabg3x8qbV6w11rhNFMwsSYcXbKJB0oyOTOyZxu0A+BCpvDlhLer9FNWO1AtV3rSStJN1YEONvjLxRgmu6N8kC0acPdaH2L2bm/Kgl6SD+zYRSKjRXiZlBasxGrRGTrIuSLYy8UFoY11SWCfdRn/TJjLy3xsNc9FY0is0RJLDqo3jZpw+zfngzCiCUKOT/u9CQMfQIKrX4jr/3iaYA5L9awg4WOB7sbtAhedBmtG7Jtau8W0TLwxnNCrUUq8C3Wces76TmOdLN8naMGoTAaQZ/cvEBjTuu70LBvMtGnxj4k0aTzK6hW7j6Ogh6+g27Q22dPi+GZvwoJ7RSQeW9YRY4SyRNIpRxrH0jGSrB1zlovKeaAzTDCrkm/79idWh91nAFg/tYcvXKO6NtIpizwAs5j/03q09oUfwfwZMRiWjw6smlxfzNlBGUA1YtUGkV7yKFTnykmrntg3WNMmcXpEj2GXE51D8OJPlt91S8BfwSqZ5p8dekQAAAABJRU5ErkJggg==>

[image7]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAACsAAAAVCAYAAADfLRcdAAABoklEQVR4Xu2WzSsFURjGH0kR+YiUj5WysJIUZWHFQr4KOxtlY2ND2fsnJCnJwsaChZ2FZKfYKxspSysW5ON9es9p3ntm7jWXSaPur57u+zHnnmdmzjn3AhUqVPgz+kQXYTGvnIr2wmJe+RQNhsU8US3qEPVDzTKmcsm16F70CjXLmMo1j1Cz/wIavQqLGbCC+F6YMHHZ9EC/cDFsZMQcIrP8/NUb5JHFL6gKGxkxjQxPmQ/Ri8nfTTwJvZFL6MlBRkU7iDYi42PRmMvJMLS/jUKzW6Izf5FjHjrHalBPhBceuXgDOpg0uB5pNTGZCnLeME0RjuMNeGjOPtk3E7M37uIh0a3pJfIkuhN1ig6CXpOJ/TlMwrX3jMjsuag+asWWAa8lXYivX+b82S+bGuhg//rTmvVmPMXMsp5kdi2opWJX9GDyUmYZe7OHohbTK2a2Djqu1vSYt5s8NQOIDG1CJ5lxuZ+IJ8iy691AXyFrXFakEbph96GvfQG6vmddfwk6jpyI1l38Izhxr8mbTUz8k+5G4RPhuBHoUmqDbtBSfPt/5AvkU1pZISLBqwAAAABJRU5ErkJggg==>

[image8]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAGsAAAAVCAYAAABBlxC9AAADV0lEQVR4Xu2YTcgOURTHj1CEhPImUoQopfAmJVn52FBYKLFlw4LyuXoXFspCllJPkhBWspH0lI2ysSEbhcRCsqIkH+ffuafndObe+Xqfed95a371b+6ce2fm3Lkf58wQdXR0dHQ4prF+h2NHM+xn3ffGOvzwBsO/kpqnF7SIa5T1M6WJmKiLWGe8sQrHWau80dEj6dAFX8HMJqlrM31K+/iM0nVNgGfN9caylHEUKw/tlvqKwE1vaBm6emLgxf31xgZ5EVSZ3ZTuhCWvs+CSN7QIDEae/zNYH7yxQTZRzW33J+uBN0bAzW07dPCTOT9sym0DEwn+2wk1n/U8lGeydpq6iQD+xEJKLrio6EUvIGm3zdhuULtXk+ULif8rjQ1xqqjfTfKN9dIb89DtAcsyj2M02EasbOfbjPdbhUk4WWBV52XgGZaQOI1jHq8pG4Bx3VRgHYmvmMnK2mCbTJ5SRR/KDhbaPHY2bC1TAf3OwlHBiqq0BTUAsudKgzVCcsEGX2EYJWmTStnbjm55tb9rGqJPktyVBhkdOrLHVxhuU7kZcJ1kH8bH9SvWXVcH24nQRlPW7aw/rPesOazNrINBh0hiop7XRQerDGMkbS+H85Mkfi8O59pHcI51j7WM9TEc95K0x1+KtyT9S4FPhcqfC3AuL4XE/8IyncUAoN3CcL6FpHO2DumyTg7YHoV6pM76jPWmDBCE8YfE84vK+YU2fW+M8J11gLJJF8oaJuCzfcFPWOdJ4s+7YNPnnQrlFHivWAiVwEOQQHh0RnphBaTw2Q3a6yryjiPtR/BXbAy0L6tn7Bb9oxLLSNdQ1m9VDP1IVew/TthtTLeDhbjjt1frex5oZz+FSqFxaxjEBgv317IFszGV2GwlyT7v+AoHBjx1jyqcpax/StFgeXz7GHgedoZafKYavz4ixAYrVgYYEMQlxW91aF80WLU77NAJi+1YORKO/uUPY7AwEfGbrxYIiFe9sQZwdFcoP6TBNocEAXU4IqlRYFsRym+MHfRosCpTIF4Miys0mGzwXf38ShJ/wS0Sn/eRxF2Ej6M06Cfaof4ia0ewxUB8HBfIypAAjAft7EbWLFuRA2bhcm9kpnuD47Q3DAHsLqu9kSQb1IlTtGqKwKKwK7iQ/0Bj6t7kWVznAAAAAElFTkSuQmCC>

[image9]: <data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAADMAAAAVCAYAAADrVNYBAAABQElEQVR4Xu2WvUoDQRSFj5hCUUiniFiIQhAEC386e0sLi0DyAL5BuhDIG6T0aYKV4CtY2FhZWFmK3pM7yc5e98YkkNWV+eCQyTk77L2zzO4AiUTiP9IQvYieRXv5qFrciT5Eq0Ec06sch6JP0Xbk7QePv5XiEVq4hd7QmkUciAaipg1+ARbtNVPk53gSdcO4DZ1wFv7vBpXFBvyiPX8CN9ab8R6QTeK4HmWWK2Q3mVXT2IR/neePuIeGtthW8FfwvdFls1AzbIDBuw2Ec2jWF12abNmswS/a89GBBnwKllNodmuDAvgN2JlTP+EV7fmTZo5sgKyZWVgX3cyha502lXjPxtAbWpNsQUNu4BgW565ASYw/mvEH8rjAy9GDXnAiuoCeg/iaJq/Qp8a3XS14ZcKjC2vj4o4XuJLHmUTir/EFZj9eMN1ILRAAAAAASUVORK5CYII=>