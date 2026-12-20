# Pipeline Plan 与 Frame Descriptor 一致性调研（ARCH-04 / 方案 §4.4）

- 调研性质：只读架构调研（未修改产品代码，未执行 git 写操作，未运行构建、测试或 GPU）。
- 代码基线：`CineRTX@a434e14`（`git rev-parse --short HEAD` 实测；工作树只有文档、归档与 README 变更，`src/`、`include/` 未改）。
- 证据口径：以 `include/`、`src/`、`tests/`、`webui/app.js` 的当前工作树源码为准，行号为当前行号；计数不含 `third_party/`。
- 分工：C ABI 布局、强类型与数据不变量见 `docs/phase16/09_维度07_类型系统与数据不变量.md`；依赖方向见 `docs/phase16/08_维度06_架构边界与依赖方向.md`；帧代际字段落点见 `docs/phase17/11_帧代际与资源身份调研.md`；桥接并发/退役见 `docs/phase17/09_桥接生命周期与并发安全调研.md`。本文只判定 Pipeline Plan 的“UI→校验→执行”一致性和 Frame Descriptor 七类语义的落地，不重复相邻文档的结论。
- 结论标签：**已证实** = 源码静态可复核；**潜在** = 静态可达但依赖运行时时序/数据，未实测；**无法确定** = 需要运行期、驱动或外部库契约。

## 1. 摘要

1. **Pipeline Plan 不是执行权威**：执行分支由 `vsr_first_active_` 布尔量决定（`hw_transcode_stages.cpp:205`、`:710-712`），`PipelinePlan` 只被用于日志与 UI（`:212-228`；`workstation_canvas.cpp:599-605`），没有任何执行代码读取 `std::get<0>(plan)` 来排序算子（已证实）。
2. **方案 §4.4 的“UI 一种顺序、实际另一条分支”已证实，但根因不是旧的 `use_fg_first` 硬编码**（源码 0 命中）：RIFE + 请求 VSR-first 时执行被强制为 FG-first，只记一条日志（`hw_transcode_stages.cpp:205-208`），UI 卡片仍显示 VSR-first（`pipelineCardTrack`，`hw_transcode.h:227-233`）。
3. **计划对 TrueHDR/LUT3D 的位置在 VSR-first 下恒错**：VSR-first 执行是 `remaster(VSR+TrueHDR+pack/LUT) → 插帧`（`hw_transcode_stages.cpp:748-873`），而 `evaluatePipelinePlan` 把 TrueHdr/Lut3D 排在 Fruc 之后（`hw_transcode.h:190-199`）；日志同样如此（`:212-228`）。
4. **拓扑参数不是 GUI 专属**：`pipeline_order` 是 `kParamDescriptors` 的共享字段（`param_schema.h:136`），CLI `--pipeline-order`、WebUI `profile.pipelineOrder`、Win32 卡片同源（`param_schema.cpp:331`；`webui_server.cpp:930`）。三端没有各自的隐式拓扑（已证实）。
5. **校验顺序三端不一致**：GUI 额外调用 `validateProfilePipeline`（`rtx_gui.cpp:481-486`、`:747-753`），CLI/WebUI 只做枚举校验（`param_schema.cpp:259-276`）；worker 丢弃校验结果（`job_queue.cpp:332`、`:369`）；引擎的拓扑校验与候选计划同源，AI-order 分支不可达（`hw_transcode_stages.cpp:181-185`；`hw_transcode.h:274-286`）。
6. **卡片拖动只在 RIFE 场景下“成功但执行不变”**：拖动只写 `pipeline_order`（`ui_node.cpp:304-317`）；NVOFA 下它改变执行分支，RIFE 下 `vsr_first_active_` 恒为 false（`hw_transcode_stages.cpp:205`）。
7. **Frame Descriptor 七类语义没有一类被完整分离**：`RtxFrameDesc`（`rtx_shim_abi.h:137-150`）只有指针、pitch、宽高、格式、位深、PTS、fence、槽位、keyframe；`active_width/active_height`、`physical_pitch_bytes`、`storage_width/height` 全仓 0 命中，色彩/timebase/sequence/epoch/generation 不在描述符里。
8. **remaster 路径完全不读帧几何**：预处理核使用 `bridge->config.input_width/height`（`bridge_exports.cpp:924-929`），`RtxNgxRemasterInput` 本身没有宽高字段（`ngx_bridge_abi.h:130-146`）；编码器在 remaster 模式下也用会话目标尺寸（`hw_transcode.cpp:414-415`）。
9. **pitch 与 valid width 的关系没有统一校验**：只有播放插帧路径检查 `pitch >= src_w`（`playback_pipeline.cpp:789-790`）和 decoder download 检查目标 pitch（`nv_decoder.cpp:656-663`）；pack/remaster/encoder 入口只检查 `pitch != 0`（`p010_pack_runtime.cpp:743-745`；`bridge_exports.cpp:719-726`；`nv_encoder.cpp:481-494`）。
10. 未发现 P0；P1 为计划/执行不一致、描述符不变量不可检查、七类语义缺失、校验顺序不一致。类型预算实测 34/35（`cmake -P cmake/AuditTypes.cmake`），下列最小契约均可做到 0 新增具名类型。

## 2. 现状证据

### 2.1 Pipeline Plan：UI → 校验 → 执行完整链路

| 环节 | 位置 | 事实 |
|---|---|---|
| 计划模型 | `include/rtx/hw_transcode.h:170-204` | `PipelineStage` 6 值；`PipelinePlan = tuple<array<6>, uint8_t, uint64_t, bool>`（`:180`）；`evaluatePipelinePlan` 按 `vsr_before_fg` 生成顺序，数组尾部填 `Encode` 占位（`:184-199`），并估算 VRAM（`:200-202`）。 |
| 卡片模型 | `include/rtx/hw_transcode.h:206-289` | `kPipelineCardCount=6`（`:210`）；`pipelineCardTrack` 只按 `vsr_before_fg` 排列 VSR/FG（`:227-233`）；拒绝 token（`:236-240`）；`pipelineOrderRejectReason` 用同一 `opts` 推导计划再比较（`:247-289`）。 |
| 拓扑字符串 | `include/rtx/hw_transcode.h:291-302` | `formatPipelineTopology` 只格式化 `count` 前缀；无消费者解析。 |
| Win32 绘制 | `src/gui/workstation_canvas.cpp:585-646` | 轨道取 `pipelineTrackStages(app.profile)`（请求值，`:597`）；计划用 `evaluatePipelinePlan(profileToHwOptions(profile), 0, 0, target_w, target_h)`（`:599-601`）；卡片仅按“是否在计划中”变亮（`:620-622`），不显示有效顺序；VRAM 估算在每张卡片重复绘制（`:604-605`、`:640-643`）。 |
| Win32 拖动 | `src/gui/workstation_canvas.cpp:280-320` | 仅 VSR/FG 可开始拖动（`:286-290`）；`WM_MOUSEMOVE` 可与任意卡交换（`:301-306`）；释放时 `applyPipelineCardDrop`（`:310-319`）。 |
| Win32 拖动校验 | `src/gui/ui_node.cpp:304-318` | 先用候选顺序设置 `opts.vsr_before_fg`（`:311-312`），再调用 `pipelineOrderRejectReason(opts, candidate, ...)`（`:313-314`）；通过后只写 `pipeline_order`（`:316`）。 |
| Win32 入队校验 | `src/gui/rtx_gui.cpp:478-486`、`:745-753` | `validateProfilePipeline` 失败即状态栏提示并返回（`ui_node.cpp:293-303`）。 |
| WebUI 卡片 | `webui/app.js:109-146` | 轨道由 schema `orders[order]` 决定（`:109-112`）；卡片只渲染标题/徽标，不标注“不在执行计划中”。 |
| WebUI 拖动 | `webui/app.js:148-191` | 只有 VSR/FG 可拖（`:167`、`:174`）；交换后直接把 `pipelineOrder` 写成 `vsr-first`/`fg-first`（`:183-185`）；无引擎侧校验调用，注释明确拒绝规则只在 C++（`:181-182`）。 |
| Schema 导出 | `src/core/param_schema.cpp:475-509` | `pipeline.orders` 由 `pipelineCardTrack(default opts)` 生成（`:497-506`），不调用 `evaluatePipelinePlan`；`pipeline.cards` 固定 6 张（`:476-493`）。 |
| 参数定义 | `include/rtx/param_schema.h:136`、`:106` | `pipelineOrder` / `--pipeline-order`，枚举 `vsr-first,fg-first`，默认 `vsr-first`。 |
| 参数规范化 | `src/core/param_schema.cpp:196-278` | 字符串去空白/小写（`:200-202`）；空值补 `vsr-first`（`:215-217`）；枚举合法性由描述符表检查（`:259-276`）。 |
| profile→options | `src/core/param_schema.cpp:331` | `vsr_before_fg = (profile.pipeline_order != "fg-first")`：任何非 `fg-first` 值都静默变成 VSR-first。 |
| 入队 | `src/core/job_queue.cpp:62-90` | 只校验输入非空（`:66-68`），不校验 profile。 |
| Worker 启动转码 | `src/core/job_queue.cpp:332-333`、`:369-370` | `(void)validateAndNormalizeProfile(...)` 丢弃结果后立即 `profileToHwOptions`。 |
| 引擎启动校验 | `src/core/hw_transcode_stages.cpp:146-193` | 先创建解码会话（`:156`），后校验拓扑（`:181-185`）；候选是 `pipelineCardTrack(options_)`（`:182`），与计划同源。 |
| 后端路由 | `src/core/hw_transcode_stages.cpp:194-236` | `rife_requested = fruc_enabled && !rife_engine_path.empty()`（`:199`）；`vsr_first_active_ = vsr_before_fg && !rife_requested`（`:205`）；RIFE+vsr-first 只记日志（`:206-208`）；日志计划被手工交换（`:217-227`）；VSR-first 需要 P010 插值 ABI（`:230-236`）。 |
| 执行分派 | `src/core/hw_transcode_stages.cpp:708-712` | `if (vsr_first_active_) return handleDecodedFrameVsrFirst(frame);` 否则走 FG-first。 |
| FG-first 执行 | `src/core/hw_transcode_stages.cpp:713-747`、`:593-707` | 源分辨率 NV12/P010 插帧 → `remasterAndEnqueueFrame`（VSR+TrueHDR+pack）。 |
| VSR-first 执行 | `src/core/hw_transcode_stages.cpp:748-873` | 先 `remasterFrame`（VSR+TrueHDR+pack/LUT，`:753-756`），再在输出分辨率做 P010 插值（`:820-827`）。 |
| 收尾 | `src/core/hw_transcode_stages.cpp:875-886` | `vsr_first_active_` 决定最后锚点如何入队。 |

### 2.2 所有允许拓扑的可执行性核对

前提：`NVOFA` = FRUC 开且无 RIFE 引擎；`VSR on` = `vsr_enabled && vsr_quality>=1`；`T` = TrueHDR 开（`peak_nits>0`）；`L` = LUT 非空。

| # | 配置 | 实际执行入口 | UI / 日志计划 | 判定 |
|---|---|---|---|---|
| 1 | NVOFA, vsr-first, VSR on, FRUC on, T on, L on | `handleDecodedFrameVsrFirst`（`:710-712`、`:748-873`）：remaster(VSR+T+pack+L) → P010 插帧 | `D>V>F>T>L>E`（`hw_transcode.h:190-198`） | **可执行，但计划顺序与实际不一致**：T/L 实际在 F 之前（已证实）。 |
| 2 | NVOFA, fg-first, VSR on, FRUC on, T on, L on | FG-first（`:713-747`）：源分辨率插帧 → remaster | `D>F>V>T>L>E` | **可执行且顺序一致**（T/L 在 remaster 内，位于 F 之后）。 |
| 3 | RIFE, fg-first, T on, L on | FG-first + RIFE 初始化（`:238-293`） | `D>F>V>T>L>E` | **可执行且一致**。 |
| 4 | RIFE, vsr-first, T on, L on | 被强制 FG-first（`:205-208`） | UI 卡片 `D>V>F>T>L>E`；日志被交换为 `D>F>V>T>L>E`（`:217-227`） | **可执行但请求被忽略，UI 与实际不一致**（已证实）。 |
| 5 | NVOFA, vsr-first, VSR off, FRUC on, T on, L on | 仍走 VSR-first 分支（`vsr_first_active_` 不看 `vsr_enabled`，`:205`） | `D>F>T>L>E`（计划省略 V） | **可执行但计划漏掉“remaster(T/L) 先于 F”**（已证实）。 |
| 6 | FRUC off, vsr-first, T on, L on | VSR-first 分支，无插帧（`:748-873` 只做 remaster/入队） | `D>V>T>L>E` | 可执行；T/L 位置问题同上。 |
| 7 | FRUC off, fg-first, T on, L on | `:713-715` 直接 remaster | `D>T>L>E` | 可执行且一致。 |
| 8 | VSR off 且 T off 且 L 空, vsr-first | VSR-first 分支但只有 pack | FRUC on：`D>F>E`；FRUC off：`D>E` | 可执行；计划里 F 与 remaster 的先后无法区分，因为无 T/L。 |

结论：
- 两种 NVOFA 顺序都有真实执行代码（`:708-747` 与 `:748-873`），不是死分支（已证实）。
- RIFE 只有 FG-first 一条真实顺序（`:205`、`:238-293`）；请求顺序对它无效，且不报错（已证实）。
- `PipelinePlan` 对 TrueHDR/Lut3D 的排序在 VSR-first 下与执行相反（已证实，纯静态）。
- 真正端到端跑通两种顺序的证据仍只有 Phase 14 历史报告（`docs/phase14/11_CineRTX_SuperPower执行报告.md:174-186`），当前 HEAD 未复验（无法确定当前运行期仍成立；本文未运行测试）。

### 2.3 方案列出的五类不一致逐项判定

| 方案措辞（`docs/phase17/03_...md:474-480`） | 当前证据 | 判定 |
|---|---|---|
| UI 显示一种顺序 | Win32 显示请求轨道（`workstation_canvas.cpp:596-605`）；WebUI 显示请求 token（`app.js:109-112`、`:128`） | **已证实** |
| 实际执行通过另一条硬编码分支 | `use_fg_first` 源码 0 命中；但执行由 `vsr_first_active_` 独立布尔决定（`hw_transcode_stages.cpp:205`、`:710-712`），RIFE 覆盖是硬逻辑 | **部分证实**：旧常量已删，结构性问题仍在 |
| 某些参数只在 GUI 端有效 | 拓扑参数三端共享（`param_schema.h:136`；`webui_server.cpp:930`）；GUI 专属的是计划/VRAM 显示与拖动拒绝规则（`workstation_canvas.cpp:599-605`；`ui_node.cpp:293-318`） | **不成立**（对 `pipeline_order`）；校验强度反而是 GUI 更高 |
| CLI / WebUI 走不同的隐式拓扑 | 三端都落成 `TranscodeProfile` → `EncoderJobQueue` → `profileToHwOptions`（`job_queue.cpp:332-333`、`:369-370`）；`main.cpp` 无 pipeline 专属代码；WebUI 只序列化字段（`webui_server.cpp:930`） | **不成立**（无前端专属拓扑）；但 RIFE 覆盖是全局隐式拓扑 |
| UI 的卡片拖动成功，但执行计划没有变化 | NVOFA：拖动改变 `pipeline_order`，从而改变 `vsr_first_active_`；RIFE：拖动成功但 `vsr_first_active_` 恒 false（`hw_transcode_stages.cpp:205`） | **条件性证实**（仅 RIFE 场景） |

### 2.4 校验顺序（三前端与引擎）

| 阶段 | GUI | CLI | WebUI |
|---|---|---|---|
| token/枚举 | `ui_node.cpp:297-299` + 描述符 `param_schema.h:136` | `param_schema.cpp:259-276`（`main.cpp:383`、`:621` 调用） | `param_schema.cpp:259-276`（`webui_server.cpp:1119`、`:1150`、`:1251`、`:1940`） |
| 计划一致性 | **仅 GUI**：`rtx_gui.cpp:481-486`、`:747-753` → `ui_node.cpp:300-302` | 无 | 无 |
| 入队 | `job_queue.cpp:62-90` 不校验 | 同左 | 同左 |
| Worker | `job_queue.cpp:332`、`:369` 丢弃校验结果 | 同左 | 同左 |
| 引擎启动 | `hw_transcode_stages.cpp:181-185`（在 `:156` 创建会话之后） | 同左 | 同左 |
| 执行路由 | `hw_transcode_stages.cpp:205-208`、`:710-712` | 同左 | 同左 |

要点：
- GUI 是唯一在前端调用 `pipelineOrderRejectReason` 的入口；CLI/WebUI 只保证 token ∈ 两个合法值（已证实）。
- 引擎启动的检查用 `pipelineCardTrack(options_)` 作为候选，而计划也由同一 `options_` 推导；`kPipelineRejectAiOrder` 分支因此不可达（`hw_transcode.h:282-286`；同源论证见 `docs/phase14/19_修复报告_B.md:74`）。它只能拒绝端点/重复/色彩位置错误（已证实）。
- 引擎先建会话（`hw_transcode_stages.cpp:156`）再校验拓扑（`:181`），结构性错误本可更早拒绝（已证实的事实：顺序如此）。

### 2.5 Frame Descriptor：七类语义落地

`RtxFrameDesc` 定义：`include/shim/rtx_shim_abi.h:137-150`（10 个字段声明，仅 `slot_index`、`keyframe` 有注释）。

| 类别 | SPEC 要求（`docs/SPEC.md:113-117`） | 代码现状 | 判定 |
|---|---|---|---|
| 几何 | `active_width/height`、storage 几何分开 | `width/height`（`rtx_shim_abi.h:140-141`）由解码器填 display area（`nv_decoder.cpp:193-208`、`:387-388`）；没有 storage 几何字段；池按 display 几何分配、pitch 由驱动对齐（`nv_decoder.cpp:160-174`） | **部分**：有效宽高存在，storage/active 未分离 |
| 内存 | pitch、stride、分配容量 | 只有 `pitches[3]`（`:139`）；无容量字段；槽字节数留在 shim 内部（`nv_decoder.cpp:174`） | **部分**：pitch 有，容量无 |
| 像素 | NV12、P010、RGBA 等 | `format` + `bit_depth`（`:142-143`），生产者同时写（`nv_decoder.cpp:389-390`）；两套像素枚举集合不同（交叉引用 `docs/phase16/09_...md:215`） | **部分**：格式有，语义冗余 |
| 色彩 | primaries、transfer、matrix、range | FrameDesc 0 字段；remaster 输入只有 `full_range`/`matrix`（`ngx_bridge_abi.h:136-137`；`hw_transcode_stages.cpp:514-517`；`playback_pipeline.cpp:154-159`、`:739-740`）；编码器 HDR 元数据是会话级（`hw_transcode.cpp:55-71`、`:420`；`playback_pipeline.cpp:276`） | **缺失/分散** |
| 时间 | PTS、timebase、frame rate | 只有 `pts`（`:144`）；timebase 靠 `clock_rate=90000` 约定（`playback_session.cpp:56`；`hw_transcode.cpp:351`；`hw_transcode_stages.cpp:1102`）；消费端硬编码 `Rational{1,90000}`（`playback_session_video.cpp:82`；`hw_transcode_stages.cpp:1139`） | **部分**：PTS 有，单位/帧率无 |
| 身份 | sequence、epoch、generation | 只有 `slot_index`（`:146-148`）；`epoch` 在会话（`playback_session.h:347`；`playback_session_video.cpp:444`）；`retire_sequence` 在会话（`playback_session.h:343`）；bridge/preview generation 在别处（`playback_pipeline.h:158`；`ngx_remaster.h:146`） | **缺失** |
| 生命周期 | 所属资源、同步状态、可读性 | `slot_index` + decoder release（`rtx_shim_abi.h:323-325`；`nv_decoder.cpp:621-639`）；`fence_value`（`:145`）无生产者/消费者；retire fence 在队列条目里而非帧上（`playback_session.h:115`）；`PlaybackPipeline::completedFence()` 恒返回 `UINT64_MAX`（`playback_pipeline.h:65`），即立即退役 | **部分**：槽位所有权有，fence/可读性无 |

### 2.6 Frame Descriptor 字段级生产者/消费者矩阵

| 字段 | 生产者 | 消费者 | 校验 | 备注 |
|---|---|---|---|---|
| `planes[0..1]` | `nv_decoder.cpp:381-384` | pack（`playback_pipeline.cpp:727`、`:746`）、remaster（`hw_transcode_stages.cpp:508-509`）、encoder（`nv_encoder.cpp:459-471`） | 非 0：`p010_pack_runtime.cpp:743-745`；`bridge_exports.cpp:719-726`；`nv_encoder.cpp:482-484` | 合成帧由 `interp_frame = prev_f` 覆写（`hw_transcode_stages.cpp:625-631`、`:698-703`；`playback_pipeline.cpp:834-843`） |
| `planes[2]` | 无 | 无 | 无 | **0 生产/0 消费** |
| `pitches[0..1]` | `nv_decoder.cpp:385-386` | pack/remaster/encoder；插帧 `playback_pipeline.cpp:789-790` | 仅插帧比较 `pitch >= src_w` 且两帧相等；download 检查目标 pitch（`nv_decoder.cpp:656-663`）；其余只查非 0 | P010 未检查 `pitch >= width*2` |
| `pitches[2]` | 无 | 无 | 无 | **0 生产/0 消费** |
| `width/height` | `nv_decoder.cpp:387-388` | pack（`playback_pipeline.cpp:728-729`）、encoder（`nv_encoder.cpp:467-468`、`:511-512`）、插帧（`:788`） | 插帧要求等于 `src_w_/src_h_`；encoder 不比较 pitch | remaster 路径不读 |
| `format` | `nv_decoder.cpp:389` | pack/remaster/encoder/插帧 | encoder 要求等于会话格式（`nv_encoder.cpp:486-494`）；插帧只收 NV12/P010（`playback_pipeline.cpp:786`） | bit_depth 与 format 的一致性只在 `nv_encoder.cpp:959` 反推一次 |
| `bit_depth` | `nv_decoder.cpp:390` | `hw_transcode.cpp:406`、`:434` | 无 | 与 `format` 冗余 |
| `pts` | `nv_decoder.cpp:391`（单位取决于 `clock_rate`） | `playback_session_video.cpp:82`、`:144-152`；`playback_pipeline.cpp:703`、`:794`、`:841`；`hw_transcode_stages.cpp:718-723`、`:1139` | 无单位检查 | 90 kHz 靠约定 |
| `fence_value` | 无 | 无 | 无 | **0 生产/0 消费**；`docs/phase17/11` 建议复用它承载 generation |
| `slot_index` | `nv_decoder.cpp:392` | release：`playback_session_video.cpp:50`、`:62`、`:84`、`:178`、`:408`；`hw_transcode_stages.cpp:496`、`:539`、`:1166-1168` | release 校验 bounds 与 in_use（`nv_decoder.cpp:627-635`） | 合成帧哨兵 `0xFFFFFFFF`（`playback_pipeline.cpp:35`、`:842`；`hw_transcode_stages.cpp:496`、`:702`） |
| `keyframe` | 编码输入构造：`hw_transcode_stages.cpp:419`（解码器从不设置） | `nv_encoder.cpp:527-529` | `!=0` 即强制 IDR | 与 `RtxPacketDesc.keyframe` 同名不同义（`rtx_shim_abi.h:219`） |

全仓 0 命中的描述符字段/概念（代码检索，不含 `third_party/`）：
`active_width`、`active_height`、`physical_pitch_bytes`、`storage_width`、`storage_height`（全仓 0 命中）；`frame_sequence`、`playback_epoch`、`bridge_generation`、`pipeline_generation`（全仓代码 0 命中，散文文档除外）；`RtxFrameDesc` 内的 `timebase`、`primaries`、`transfer`、`matrix`、`range`、`capacity`、`generation`（0 命中）。

### 2.7 生产/消费链路（含前端与 FFmpeg）

- **唯一真实解码生产者**：`RtxDecoder::onDisplay` → `nv_decoder.cpp:381-393`；槽位由 shim 持有，`slot_pitch` 来自 `cuMemAllocPitch`（`:166-174`）。
- **合成帧生产者**：播放插帧 `playback_pipeline.cpp:834-843`（`generated = prev`，覆写 planes/pitch/format/bit_depth/pts，`slot_index=kSyntheticSlot`）；转码插帧 `hw_transcode_stages.cpp:625-631`、`:698-703`。二者从源帧复制宽高，不填写任何身份字段，也不携带 bridge 代际。
- **编码输入生产者**：`hw_transcode_stages.cpp:408-419`（来自 `RtxNgxRemasterOutput`，`slot_index=0`、`keyframe=force_keyframe`）；`nv_encoder.cpp:950-962`（host 上传路径）。
- **消费者**：`nv_encoder.cpp:481-529`（编码）、`playback_pipeline.cpp:693-768`（预览呈现/录制）、`playback_session_video.cpp:171-219`（呈现与退役）、`hw_transcode_stages.cpp:486-539`（remaster）、`:593-707`（FG-first 插帧）、`:748-873`（VSR-first 插帧）、`:1000-1013`/`:1138-1171`（转码与 render graph 解码循环）、`hw_transcode.cpp:394-438`（编码器创建）。
- **FFmpeg IO**：不生产/消费 `RtxFrameDesc`；它生产 `Packet`（`types.h:315-325`；`ffmpeg_io.cpp:856-873`）与 `MediaInfo`，帧描述符只在 shim 解码器边界出现。
- **Win32 GUI**：不直接持有 `RtxFrameDesc`；通过 `PlaybackFrameInfo = tuple<uint32_t,uint32_t,bool,float>`（`playback_pipeline.h:32`）与 `PreviewSlotBorrow` 消费预览（`workstation_canvas.cpp:1453-1473`）。转码预览的有效矩形不是从描述符读，而是从 profile 几何反推（`workstation_canvas.cpp:1489-1507`；`rtx_preview_fit_rect`，`ngx_bridge_abi.h:227-249`）——**潜在**不一致，未实测。
- **WebUI**：不直接持有 `RtxFrameDesc`；播放经 `PlaybackPipeline`（`webui_server.cpp:1326-1351`），预览经 JPEG 帧路由（SPEC §5.2）。

## 3. 与方案 §4.4 论断的差异

文档 = `docs/phase17/03_Phase17_现状审查与后续架构演进方案.md`（§4.4 在 `:460-513`）。

| # | 方案说法 | 代码事实 | 判定 |
|---|---|---|---|
| 1 | SPEC §3.4 的要求合理，但文件仍把它们描述为目标契约（`:462`） | `docs/SPEC.md:97` 原文“Pipeline Plan 与 Frame Descriptor 为 Phase 14 目标契约，对应施工交付前以 docs/TODO.md 跟踪” | **一致** |
| 2 | UI 显示顺序必须与真正执行顺序完全一致（`:468`） | RIFE 覆盖（`hw_transcode_stages.cpp:205-208`）；VSR-first 下 T/L 位置（`hw_transcode.h:190-198` vs `hw_transcode_stages.cpp:753-756`） | **不一致** |
| 3 | 不能出现“UI 一种顺序、实际另一条硬编码分支”（`:476-477`） | `use_fg_first` 已 0 命中；但 `vsr_first_active_` 是独立布尔分支，RIFE 时覆盖请求 | **部分不一致**（旧缺陷已修，结构仍在） |
| 4 | 不能出现“某些参数只在 GUI 端有效”（`:478`） | 拓扑参数三端共享；GUI 专属的是计划显示/VRAM/拖动校验 | **不一致**（方案的方向相反：GUI 校验更多） |
| 5 | 不能出现“CLI/WebUI 走不同的隐式拓扑”（`:479`） | 三端同一 profile→options→render graph 路径 | **不一致**（无前端专属拓扑；RIFE 覆盖是全局的） |
| 6 | 不能出现“卡片拖动成功，但执行计划没有变化”（`:480`） | NVOFA 下拖动改变执行；RIFE 下不改变 | **条件性一致** |
| 7 | 先建立“当前实现矩阵”，逐一验证所有允许拓扑（`:482`） | 本文 §2.1-2.2 即矩阵；两种 NVOFA 顺序有真实分支，RIFE 只有一种 | **一致（矩阵已建立）**，并发现 2 类新不一致 |
| 8 | Frame Descriptor 七类语义必须真正分离（`:484-498`） | §2.5：无一类完整分离；几何/内存/像素部分，色彩/时间/身份/生命周期缺失 | **不一致** |
| 9 | `physical_pitch_bytes` 与 `active_width` 不应混为一谈（`:500`） | 两者都不存在；现有 `width` 与 `pitches[0]` 是不同字段但无类型区分，也无覆盖校验 | **一致（问题成立，且比方案描述更基础：字段名都未落地）** |
| 10 | 完成判据：每个生产者写完整描述符、每个消费者按描述符解释、格式不匹配显式拒绝、generation 不匹配拒绝消费、pitch/有效矩形/容量关系有自动化测试、三前端同语义（`:506-513`） | 解码生产者不写 `fence_value`、`planes[2]`、`pitches[2]`、`keyframe`（`keyframe` 只在编码输入构造时写）；remaster 消费者不读几何；格式检查只在 encoder/插帧；generation 不存在；无 pitch/容量测试；三前端媒体执行语义相同但校验强度不同 | **多数未达成** |

## 4. 风险与优先级

### P0

- 无。未发现会导致确定性错误结果或内存破坏的可复现缺陷；下述均为不变量缺失/不可检查（与 `docs/phase16/09_...md:202-205` 同口径）。

### P1

- **P1-1 计划不是执行权威，且 UI 不显示有效拓扑（已证实）。**
  `vsr_first_active_` 独立决定分支（`hw_transcode_stages.cpp:205`、`:710-712`）；RIFE+vsr-first 时 UI 显示 VSR-first、执行 FG-first（`:206-208`）；VSR-first 时计划把 TrueHDR/LUT 排在 Fruc 之后（`hw_transcode.h:190-198` vs `hw_transcode_stages.cpp:753-756`）。用户和验收测试看到的顺序不是真实顺序。
- **P1-2 帧描述符的几何/内存不变量不可检查，且 remaster 路径完全忽略帧几何（已证实 + 潜在）。**
  `width/height` 与 `pitches[0]` 无覆盖关系校验；remaster 用 bridge 配置宽高（`bridge_exports.cpp:924-929`；`ngx_bridge_abi.h:130-146`）；若流中分辨率变化或帧几何与会话探测值不一致，代码不会拒绝，而是按旧配置处理（潜在静默错配；未实测）。
- **P1-3 七类语义缺失/分散，消费者从会话与配置反推（已证实）。**
  色彩在 `PlaybackPipeline` 成员与编码器配置；timebase 是 90 kHz 约定；身份在 `MediaPlaybackSession`/bridge；生命周期靠调用约定。任何新格式或新路径都必须同时改多处，且没有编译器帮助。
- **P1-4 校验顺序三端不一致，worker 丢弃校验结果（已证实）。**
  GUI 有额外计划校验（`rtx_gui.cpp:481`、`:747`），CLI/WebUI 没有；worker `(void)validate...`（`job_queue.cpp:332`、`:369`）；未校验路径上的非法 token 在 `param_schema.cpp:331` 被静默归一为 VSR-first。

### P2

- **P2-1 死字段/死槽位**：`fence_value`、`planes[2]`、`pitches[2]` 无生产者/消费者（`rtx_shim_abi.h:138-145`）；`keyframe` 在解码器从不设置。
- **P2-2 UI 计划输入与呈现不精确**：Win32 用 `src=0,0` 评估计划（`workstation_canvas.cpp:599-601`），VRAM 估算在每张卡重复绘制（`:640-643`）；WebUI 不标注不在计划中的卡片（`app.js:125-146`）。
- **P2-3 `PipelinePlan` 的 count 无上界**：`uint8_t` + `array<6>`，新增阶段会越界写而不是编译失败（`hw_transcode.h:180`、`:188-199`；同 `docs/phase16/09_...md:110`、`:228`）。
- **P2-4 `keyframe` 同名不同义**：`RtxFrameDesc.keyframe` = 强制 IDR（`rtx_shim_abi.h:149`），`RtxPacketDesc.keyframe` = 是否关键帧（`:219`）。
- **P2-5 预览几何反推**：转码预览用 profile 几何而不是描述符（`workstation_canvas.cpp:1489-1507`）——潜在。

## 5. 建议

### 5.1 Pipeline Plan 最小契约

目标：让“计划”成为 UI、校验、执行的同一份事实，而不是第三份描述。

| ID | 建议 | 落点 | 验收判据 | 类型预算 |
|---|---|---|---|---|
| PP-1 | 新增自由函数 `effectivePipelinePlan(opts, rife_requested, src_w, src_h, dst_w, dst_h)`（返回现有 `PipelinePlan`），在其中表达 RIFE 覆盖与真实阶段位置；`vsr_first_active_` 改为从计划 AI 顺序派生 | `include/rtx/hw_transcode.h:182-204`；`src/core/hw_transcode_stages.cpp:205-228`、`:710-712` | 表驱动测试覆盖 `vsr_before_fg × rife_requested × fruc_enabled × vsr_enabled × truehdr × lut`（2^6 组合）：断言计划的 AI 顺序 == 实际调用的分支；断言 TrueHdr/Lut3D 位置 == remaster 调用点。任一组合不一致即 FAIL。 | 0（自由函数） |
| PP-2 | 计划自身不变量：`evaluatePipelinePlan` 在每次 `stages[n++]` 前断言 `n < stages.size()`；或改为返回 `optional<PipelinePlan>` | `hw_transcode.h:184-199` | 注入第 7 个阶段时编译期/运行期必须失败；现有 6 阶段全部通过。 | 0 |
| PP-3 | UI 显示有效顺序：Win32 与 WebUI 都渲染 `effectivePipelinePlan`，并对“请求被覆盖”显示 note；或让 `pipelineOrderRejectReason` 在 RIFE+vsr-first 时返回新拒绝 token（需负责人裁决“显示”还是“拒绝”） | `workstation_canvas.cpp:596-605`；`app.js:109-112`、`:125-145`；`hw_transcode.h:247-289` | RIFE+vsr-first 时 UI 文本/顺序与 `[Pipeline] Topology` 日志字符串一致（快照测试）。 | 0（新 token 是 string_view） |
| PP-4 | 拓扑 token 与结构检查前移到 `NvidiaTranscodeSession::create` 之前；几何相关计划检查仍留在 probe 之后 | `hw_transcode_stages.cpp:146-185` | 非法 token/端点顺序时创建会话计数为 0（可用现有注入或计数器断言）。 | 0 |
| PP-5 | Schema 的 `pipeline.orders` 标注为“卡片轨道”，或直接由 `effectivePipelinePlan` 按当前默认参数生成并包含 `enabled` 标志 | `param_schema.cpp:475-509` | WebUI 不再把未启用的阶段呈现为将执行；schema 快照测试。 | 0 |
| PP-6 | 删除/标注同源自证式比较：`pipelineOrderRejectReason(opts, pipelineCardTrack(opts))` 不应作为“请求 vs 执行”的校验；测试应覆盖 RIFE 覆盖 | `hw_transcode_stages.cpp:181-185`；`ui_node.cpp:300-302`；`tests/test_gui_workstation.cpp:903-930` | 测试在 RIFE+vsr-first 时失败于旧实现、通过于新实现。 | 0 |

### 5.2 Frame Descriptor 最小契约

目标：不新增类型、不改 ABI 尺寸的前提下，把可静态检查的写进断言，把运行期可检查的写进入口校验。

| ID | 建议 | 落点 | 验收判据 | 类型预算 |
|---|---|---|---|---|
| FD-1 | 字段契约注释 + C++ 侧布局断言：每个字段注明几何/单位/所有权/同步；`static_assert(sizeof(RtxFrameDesc) == ...)`、`offsetof` 关键字段 | `include/shim/rtx_shim_abi.h:137-150`；一个 C++ TU（如 `src/core/nvidia_shim.cpp` 或 tests） | 注释逐项可检索；EXE 与 bridge DLL 的 `sizeof/offsetof` 断言一致；改字段顺序必须编译失败。 | 0 |
| FD-2 | 纯函数 `rtxBytesPerRow(format, width)` 与 `rtxPitchCoversWidth(format, width, pitch)`：C ABI 头保持纯 C，用 `static inline` C 函数或宏；C++ 侧只做别名 | `include/shim/rtx_shim_abi.h`（或新 `include/shim/frame_layout.h`）；参考 `include/rtx/types.h:160-207` 的现有 `frameByteSize` 语义 | 单元测试覆盖 NV12/P010 × 宽 {2,16,720,1920,3840,4095} × pitch {row-1,row,row+256}：函数返回 true 当且仅当 `pitch >= row`；`pitch=row-1` 必须为 false。 | 0（函数/宏，不是 class/struct） |
| FD-3 | 在四个 C ABI 入口统一校验 pitch 覆盖 valid width：decoder download（源 pitch）、pack、remaster、encoder | `nv_decoder.cpp:641-663`；`p010_pack_runtime.cpp:743-745`；`bridge_exports.cpp:719-726`；`nv_encoder.cpp:481-494` | 注入 `pitch = width*bytes-1` 时全部返回 `RTX_ERR_INVALID_ARGUMENT`；注入合法 pitch 全部通过。 | 0 |
| FD-4 | 几何一致性：remaster 入口断言 `frame.width/height == bridge->config.input_width/input_height`（或在 ABI v4 把宽高加入 `RtxNgxRemasterInput`） | `bridge_exports.cpp:719-726`、`:924-929`；`ngx_bridge_abi.h:130-146` | 伪造 1080p 帧送 4K 配置或反之必须显式失败；当前实现会静默按配置处理。 | 0（断言）；加字段不占类型预算但需 ABI 版本评审 |
| FD-5 | 时间单位：字段注释标注 `pts` 为 90 kHz tick；C++ 侧 `using Ticks90k = std::chrono::duration<int64_t, std::ratio<1,90000>>` 并在接收点转换 | `rtx_shim_abi.h:144`；`include/rtx/time_model.h`；`playback_session_video.cpp:82`；`hw_transcode_stages.cpp:709-723`、`:1139` | `static_assert(!is_same_v<Ticks90k, Flicks>)`；90k↔Flicks 往返测试；三个 `clock_rate=90000` 点集中到常量。 | 0（别名） |
| FD-6 | 身份/生命周期：按 `docs/phase17/11` 的建议复用 `fence_value` 承载 generation（0 ABI 尺寸），在 present 前校验；不采用时把 `fence_value` 注释为 reserved，并对合成帧断言 `slot_index == kSyntheticSlot` 或有效槽 | `rtx_shim_abi.h:145`；`playback_pipeline.h:65`；`playback_session_video.cpp:207-219` | 旧 generation 合成帧不得被 present（用例见 11 号文档）；双重 release 必须失败（现有 `nv_decoder.cpp:627-635` 已有 in_use 检查）。 | 0（复用字段） |
| FD-7 | 色彩归属：明确 primaries/transfer 是会话/编码器配置，帧描述符只携带 range/matrix；为 P010 + full/limited + matrix 组合建立映射测试 | `hw_transcode_stages.cpp:514-517`；`playback_pipeline.cpp:154-159`；`hw_transcode.cpp:55-71` | 每个组合的 bridge 输入与编码器元数据一致；未知 matrix 必须拒绝（现有 `bridge_exports.cpp:724-725` 允许 0/1/2/9/5/6）。 | 0 |
| FD-8 | 属性测试：随机 width/pitch/format/bit_depth 组合，断言“接受 ⇒ pitch 覆盖 width 且 format/bit_depth 一致” | `tests/`（现有 C++ 测试目标） | 10000 组随机输入 0 反例；失败时打印最小反例。 | 0 |

### 5.3 建议优先级

1. **PP-1、PP-3、PP-6**：用户可见顺序错误与验收假阳性，先做。
2. **FD-1、FD-2、FD-3**：内存安全边界，成本最低、收益最高。
3. **FD-4**：几何一致性（潜在静默错配）。
4. **PP-2、PP-4、PP-5、FD-5～FD-8**：契约完备性与可观测性。
5. **FD-6** 与 `docs/phase17/11` 的 generation 方案合并实施，避免两套身份。

### 5.4 类型预算影响

- 当前实测：`cmake -P cmake/AuditTypes.cmake` → `34/35 named types`（本机只读静态审计）。
- 上述 PP/FD 建议全部为自由函数、`static_assert`、别名、`static inline` C 函数或运行期断言，**0 新增具名 class/struct**，预算保持 34/35。
- 只有一种选择会占名额：若为几何/内存引入 `FrameGeometry`/`ValidatedFrameDesc` 包装类型，则占用最后 1 个名额（35/35）。不建议在 ABI 字段尚未定性前这样做。
- 注意 `AuditTypes` 只统计具名 `class/struct`（交叉引用 `docs/phase17/07_类型预算治理调研.md`），enum class、alias、concept、宏不占预算。

## 6. 检索方法与未覆盖范围

### 6.1 检索方法

- 全文阅读：`docs/phase17/03_Phase17_现状审查与后续架构演进方案.md`（§4.4 及上下文）、`docs/SPEC.md`（§3.3、§3.4、§5.1）、`docs/phase16/08_维度06_架构边界与依赖方向.md`、`docs/phase16/09_维度07_类型系统与数据不变量.md`、`docs/phase17/09`/`11`（前 50-80 行，确认分工）。
- 源码阅读（带行号范围）：
  - Pipeline：`include/rtx/hw_transcode.h`（全文）；`src/core/hw_transcode_stages.cpp:120-359`、`:400-529`、`:529-603`、`:660-889`、`:980-1109`、`:1120-1259`；`src/gui/workstation_canvas.cpp:260-339`、`:560-689`、`:1440-1517`；`src/gui/ui_node.cpp:230-319`；`src/gui/rtx_gui.cpp:470-534`、`:735-764`；`src/core/param_schema.cpp:190-389`、`:470-539`；`webui/app.js:100-194`；`src/core/job_queue.cpp:55-99`、`:320-379`。
  - Frame Descriptor：`include/shim/rtx_shim_abi.h`（全文）；`include/shim/ngx_bridge_abi.h:100-249`；`include/rtx/playback_session.h:30-269`、`:300-392`；`include/rtx/playback_pipeline.h`（全文）；`src/shim/loader/nv_decoder.cpp:160-239`、`:360-429`、`:620-684`；`src/shim/loader/nv_encoder.cpp:450-549`、`:890-974`；`src/shim/ngx_bridge/bridge_exports.cpp:700-749`、`:900-1034`；`src/shim/ngx_bridge/p010_pack_runtime.cpp:720-789`；`src/core/playback_pipeline.cpp:130-239`、`:240-359`、`:420-609`、`:690-849`；`src/core/playback_session_video.cpp:40-179`、`:190-289`、`:400-489`、`:520-566`；`src/core/playback_session_audio.cpp:130-184`；`src/core/playback_session.cpp:40-69`；`src/core/hw_transcode.cpp:55-94`、`:338-367`、`:390-444`。
- 模式检索（ripgrep，`include/`、`src/`、`tests/`、`webui/`，排除 `third_party/`）：`evaluatePipelinePlan|formatPipelineTopology|pipelineOrderRejectReason|pipelineCardTrack|vsr_before_fg`、`pipeline_order`、`use_fg_first`、`vsr_first_active_`、`pipelineDrag|applyPipelineCardDrop|validateProfilePipeline`、`RtxFrameDesc`、`fence_value|planes\[2\]|pitches\[2\]`、`active_width|active_height|physical_pitch_bytes|storage_width|storage_height|frame_sequence|pipeline_generation|bridge_generation|playback_epoch`、`epoch`、`preview_generation_|kSyntheticSlot|kNoSlot|0xFFFFFFFF`、`absoluteTimestampToFlicks|toClock90k`、`validateAndNormalizeProfile`、`RtxHdrMetadata|toShimHdr`、`offsetof|static_assert|sizeof\(Rtx`。
- 只读环境取证：`git rev-parse --short HEAD`（`a434e14`）、`git status --short`；`cmake -P cmake/AuditTypes.cmake`（`34/35`，静态审计脚本，不是构建或测试）。
- 唯一写入：本文档。

### 6.2 未覆盖范围与不确定项

- 全部结论为静态分析：未构建、未运行测试、未跑 GPU、未执行任何转码；§2.2 的“可执行”指代码路径存在且闭合，不是运行期实测。
- 未实际验证流中分辨率变化、旋转、裁剪或奇数几何是否会发生；`FD-4` 的风险标为潜在。
- 未审计 PTX/CUDA 内核内部的 pitch 使用；pitch 越界的后果判断来自内核参数语义，不是实测。
- `webui/app.js` 只读了 pipeline 相关段；未通读全部前端。
- `tests/` 只读与 pipeline/FrameDesc 相关的用例段（`test_gui_workstation.cpp:900-1014`、`test_playback_session.cpp` 相关行、`test_io.cpp:660` 预览代际测试名）；未审计全部测试。
- `third_party/` 全部排除；NVIDIA SDK 头未审计。
- 行号对应当前工作树 `a434e14`；Phase 16 文档中的部分行号已漂移。
- 未做 ABI 兼容性评审：`RtxFrameDesc` 的任何字段变化都必须与 `RTX_SHIM_ABI_VERSION`（`rtx_shim_abi.h:34`）和 `nvidia_shim.cpp` 的版本校验同步。
- 未确认 `RtxFrameDesc.width/height` 是否在所有解码路径都等于 `MediaInfo.width/height`（`nv_decoder.cpp:193-208` 的 display area 与容器探测值可能不同，例如裁剪/旋转）；这是 FD-4 的“无法确定”部分。

## 7. 施工记录（ARCH-04，2026-12-19）

- 起始 HEAD：`f0fab3b`（`git rev-parse --short HEAD`，分支 `main`）；工作树只有 `AGENTS.md` 的未提交修改（负责人所有，本轮未触碰）。
- 本轮范围：PP-1、PP-2、PP-4、PP-6；FD-1、FD-2、FD-3、FD-5；FD-6 仅核验。
- 延期（监督者裁定，verdict SKIP）：PP-3、PP-5、FD-4、FD-7、FD-8。
- 门禁：`build.bat` 退出码 0；`[==========] 218 test(s) run, 0 failed, 2 skipped`；`AuditTypes 34/35`（净增 0）；`AuditImports PASS`。

### 7.1 改动文件

| 文件 | 关联项 | 改动 |
|---|---|---|
| `include/rtx/hw_transcode.h` | PP-1、PP-2、PP-4、PP-6 | 新增 `effectivePipelinePlan`；`appendPipelineStage` 有界追加 + 容量 `static_assert`；拆出 `pipelineOrderStructuralReason`；注释标明 `pipelineOrderRejectReason` 只是卡片模型校验，不是请求/执行校验。 |
| `src/core/hw_transcode_stages.cpp` | PP-1、PP-4、PP-6、FD-5 | `vsr_first_active_` 从有效计划读回，日志直接打印有效计划（删除手工交换）；拓扑结构检查前移到 `NvidiaTranscodeSession::create` 之前；90 kHz 常量集中。 |
| `include/rtx/time_model.h` | FD-5 | 新增 `kClockRate90k`、`Ticks90k`、`kFlicksPerTick90k`、`ticks90kToFlicks`、`flicksToTicks90k` 与静态断言。 |
| `include/shim/rtx_shim_abi.h` | FD-1、FD-2、FD-5 | `RtxFrameDesc` 七类契约注释；`sizeof/offsetof` 静态断言；纯 C 的 `rtxBytesPerRow`/`rtxPitchCoversWidth`；`pts` 单位注释。 |
| `src/shim/loader/nv_decoder.cpp` | FD-3 | decoder download 校验描述符源 pitch 与槽位实际 pitch 覆盖有效宽度。 |
| `src/shim/ngx_bridge/p010_pack_runtime.cpp` | FD-3 | preprocess 入口校验 Y/UV pitch 覆盖宽度。 |
| `src/shim/ngx_bridge/bridge_exports.cpp` | FD-3 | remaster 入口按配置输入宽度校验 Y/UV pitch。 |
| `src/shim/loader/nv_encoder.cpp` | FD-3 | 编码入口校验 pitch 覆盖宽度。 |
| `src/core/hw_transcode.cpp`、`src/core/playback_session.cpp` | FD-5 | `clock_rate=90000` 收敛到 `kClockRate90k`。`playback_session_video.cpp` 的 PTS 换算保持原调用（见 §7.4）。 |
| `src/gui/ui_node.cpp` | PP-6 | 注释标明计划比较是卡片模型校验，不代表执行拓扑。 |
| `tests/test_gui_workstation.cpp` | PP-1、PP-2、PP-4 | 有效计划表驱动用例（2^6 组合）、有界追加用例、结构校验用例；保留 `pipeline_card_track_matches_engine_plan_topology`（卡片轨道 == 请求计划，两种顺序，LUT 开启）；工程师原稿删除，监督者复核时恢复。 |
| `tests/test_shim.cpp` | FD-2、FD-3 | pitch 纯函数矩阵、decoder/encoder/remaster pitch 拒绝用例。布局由头文件静态断言约束，不另设运行期用例（监督者复核删除重复用例）。 |
| `tests/test_flicks_timebase.cpp` | FD-5 | `Ticks90k` 与 `Flicks` 不同类型、精确往返用例。 |

### 7.2 逐项 verdict

| ID | verdict | 依据 |
|---|---|---|
| PP-1 | PASS | `effectivePipelinePlan`（`hw_transcode.h:256`）表达 RIFE 覆盖与 remaster 真实位置；`vsr_first_active_ = std::get<3>(effective)`（`hw_transcode_stages.cpp:216-219`）。取值公式仍为 `vsr_before_fg && !rife_requested`，执行顺序未变：RIFE+vsr-first 仍走 FG-first。用例 `effective_pipeline_plan_matches_executed_order`、`effective_pipeline_plan_table_covers_all_routing_combinations`（64 组合，断言 AI 顺序 == 分支、TrueHDR/LUT == remaster 调用点）。 |
| PP-2 | PASS | `appendPipelineStage` 越界返回 false（`hw_transcode.h:189-195`），构建器满即 `std::abort`；`static_assert` 把容量与 `PipelineStage` 枚举数绑定。用例 `pipeline_plan_append_is_bounded`：6 阶段全部成功，第 7 次失败且计数不变。 |
| PP-4 | PASS | `pipelineOrderStructuralReason(pipelineCardTrack(options_))` 在 `NvidiaTranscodeSession::create` 之前（`hw_transcode_stages.cpp:159-164`）；几何相关计划检查保留在 probe 之后（`:184-190`）。用例 `pipeline_order_structural_reason_rejects_bad_tracks`。**证据边界**：仓库没有会话创建计数器/注入点，未新增产品分支，“创建会话计数为 0”由代码顺序 + 纯函数用例证明，不是运行期计数。 |
| PP-6 | PASS | 引擎与 GUI 的计划比较均注明为“请求计划/卡片模型”校验，不是请求/执行校验（`hw_transcode_stages.cpp:184-190`、`ui_node.cpp:294-302`）；RIFE 覆盖由 `effectivePipelinePlan` 描述。用例 `effective_pipeline_plan_matches_executed_order` 设计上应在旧实现上失败（旧计划 VSR-first 时 V 在 F 前、无 RIFE 覆盖）；本轮未复跑旧实现核实。 |
| FD-1 | PASS | `RtxFrameDesc` 字段级 `[geometry]/[memory]/[pixel]/[color]/[time]/[identity]/[lifecycle]` 注释；`sizeof==88` 与 10 个 `offsetof` 静态断言在共享 ABI 头中同时约束 EXE 与 bridge DLL；布局由共享头静态断言约束（改字段顺序即编译失败），不另设运行期复述用例。 |
| FD-2 | PASS | `rtxBytesPerRow`/`rtxPitchCoversWidth` 为纯 C `static inline`（`rtx_shim_abi.h:141-159`）。用例 `shim_frame_pitch_helpers`：NV12/P010 × 宽 {2,16,720,1920,3840,4095} × pitch {row-1,row,row+256}，仅 `pitch>=row` 为真。 |
| FD-3 | INFRA_FAILURE | 四个入口均加入覆盖校验：decoder download（`nv_decoder.cpp:655` 及槽位 pitch）、pack preprocess（`p010_pack_runtime.cpp:748-749`）、remaster（`bridge_exports.cpp:930-931`）、encoder（`nv_encoder.cpp:495`）。decoder/encoder 拒绝用例在本机 GPU 实测通过；**remaster 入口运行期用例 SKIP（本机无 `nvngx_vsr.dll`/`nvngx_truehdr.dll`），因此 FD-3 整体判 INFRA_FAILURE，不作 PASS**；“合法 pitch 通过”由 `rtxPitchCoversWidth` 单测覆盖，未用伪造设备指针继续进入 GPU 路径。 |
| FD-5 | PASS | `Ticks90k` 与 `Flicks` 是不同类型（`time_model.h:46-47`，`static_assert`）；一 tick 精确等于 7,847,840 Flicks；`ticks90k_is_a_distinct_exact_unit` 验证精确往返；`playback_session.cpp`、`hw_transcode.cpp`、`hw_transcode_stages.cpp` 的 `clock_rate` 全部使用 `kClockRate90k`。 |
| FD-6 | PASS（仅核验） | 11 号文档的代际绑定已实现：合成帧写入 `generated.fence_value = bridge_generation_`（`playback_pipeline.cpp:961`）；呈现边界在把平面交给桥之前用 `acceptFrameGeneration` 拒绝旧代际（`playback_pipeline.cpp:757`、`:766-774`；`playback_pipeline.h:46-49`）；桥替换/释放时 `bumpBridgeGeneration`（`:558`、`:597`、`:607`）。用例 `playback_synthetic_frame_generation_gate`、`playback_stale_synthetic_frame_is_rejected` 通过；双重 release 由 `nv_decoder.cpp:635` 的 `in_use` 检查拒绝。本轮未改 FD-6 的行为或字段；`fence_value` 处仅有 FD-1 要求的契约注释补全。 |

### 7.3 延期项

| ID | verdict | 说明 |
|---|---|---|
| PP-3 | SKIP | 监督者裁定延期；UI 仍显示请求顺序，`effectivePipelinePlan` 已可供后续接入。 |
| PP-5 | SKIP | 监督者裁定延期。 |
| FD-4 | SKIP | 监督者裁定延期；remaster 几何一致性仍未校验。 |
| FD-7 | SKIP | 监督者裁定延期。 |
| FD-8 | SKIP | 监督者裁定延期。 |

### 7.4 未决与证据边界

- 未做端到端转码/播放验收（非本项门禁；本轮只跑自动化测试）。
- `RtxFrameDesc` 布局未变（88 字节），`RTX_SHIM_ABI_VERSION` 保持 4；布局侧只加注释与断言，入口校验复用纯函数，未新增字段或类型。
- remaster pitch 的运行期拒绝在本机无法验证（NGX 运行库缺失，见 FD-3）；未编造结果。
- 剩余架构缺口登记为 `docs/ISSUES.md` ISSUE-061。
- 监督者复核（撤销或修正工程师项）：
  - 删除运行期用例 `shim_frame_desc_layout_contract`（与头文件静态断言重复，同一约束只写一次）；删除 `tests/test_shim.cpp` 未使用的 `<array>`、`<cstddef>`。
  - 恢复 `pipeline_card_track_matches_engine_plan_topology`。工程师原稿删除后，“卡片轨道 == 请求计划”无覆盖。
  - `playback_session_video.cpp` 的 PTS 换算撤回为原 `absoluteTimestampToFlicks(frame.pts, kTimeBase90k)`。两者在正常范围内结果相同（每 tick = 7,847,840 Flicks）。差别在溢出：`ticks90kToFlicks` 是有符号乘法，溢出为未定义行为；原函数用无符号中间量，不构成 UB。两者在约 1.17e12 tick 以上都会溢出结果。为不改变既有接收路径，撤回。
  - **偏离（FD-5）**：接收点因此仍走原 Rational 换算，而非 `Ticks90k`。FD-5 设计文字“在接收点转换”未完全实现；验收条目（`static_assert`、往返测试、三处 `clock_rate` 集中到常量）已满足，判 PASS 并在此记录偏离。
  - FD-3 由 PASS 改判 INFRA_FAILURE（remaster 运行期 SKIP）。
- 残留（未改行为）：`src/core/hw_transcode_stages.cpp` 约 711–880 行的 `frame.pts * kFlicksPerTick90k` 沿用原有有符号乘法、无哨兵，属既有写法，本项未处理。
