# CineRTX 开放工作

本文件列出当前可继续推进的事项。长期规范以 [SPEC.md](SPEC.md) 为准；当前阶段工作清单见 [Phase 17 工作清单](phase17/01_Phase17_工作清单.md)；Phase 14 历史施工基线见 [当前施工基线](phase14/05_CineRTX_Phase14_当前施工基线与动态验收清单.md)，分波次方案见 [04 号施工总方案](phase14/04_全栈架构根治、专项核验裁决与分波次施工总方案.md)。

## 文档规则

- 本文只列未完成事项；完成后删除条目，不保留流水账。
- 状态取值：待开始、进行中、阻塞、待决策；每项写明完成条件。
- 数值门禁以 CMake/CI 配置为准，本文不复制数值。
- 失败根因与专家否决记入 [ISSUES.md](ISSUES.md)；长期规约变更同步更新 [SPEC.md](SPEC.md)。
- 合并或调整参数、API、依赖、构建配置或长期架构规则时，同步更新 [SPEC.md](SPEC.md) 与对应接口文档。
- 提交与推送仅在项目负责人明确授权后执行；不打 tag。

## i18n 交接

| 工作 | 状态 | 入场文件与完成条件 |
|---|---|---|
| I-1 CLI 与 Win32 接入共享词表 | 已提交（`5a97b2d`），待工程验证 | `include/rtx/i18n.h`、`locales/*.json`、`src/cli/`、`src/gui/`；构建并验证语言切换、help、错误和动态状态 |
| I-5 本项目补入 13 个 `draft` 键（播放器 8 键：`PlayerOpenInEncoder`、`PlayerVsrScale`、`PlayerInterp`、`PlayerInterpFactor`、`PlayerOptOff`、`PlayerOptOn`、`PlayerOptNvofa`、`PlayerOptRife`；WebUI 主题 5 键：`WuiThemeLabel`、`WuiThemeCinema`、`WuiThemeGraphite`、`WuiThemeDaylight`、`WuiThemeMidnight`），18 语种同名键齐全；负责人豁免审校（三端可用即可） | 键集齐全（已满足）；18 语种 key 集合与 en-US 一致、占位符一致、无空文本（已核实）；非英语语种另有 11 个 `PipelineCard*` 键为 `draft`（en-US 为 `final`）；`cmake/PackageRelease.cmake` 的 draft 阻断保留，是否翻为 `final` 由负责人发布前决定 | 待负责人决定（发布前） |
| I-4 运行期接入其余 16 个语种 | 待开始 | `cmake/ValidateLocales.cmake` 与 `cmake/GenerateI18n.cmake` 目前只读取 `en-US`、`zh-CN`；扩展到 18 语种后，按 [Phase 14 i18n 接口契约](phase14/06_CineRTX_Phase14_i18n_接口契约与工程师交接.md) 验证 CMake 配置/生成、占位符边界、CLI/Win32 切换、schema 导出和 WebUI 接线；发布打包由状态门禁检查译文状态 |

## Phase 14 代码工作

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| P-0 | Wave 0 基线实证：复现“双视频转码第 1 个任务落入 60 NVOFA”的代码路径（`rtx_gui.cpp`、`job_queue.cpp`、`hw_transcode_stages.cpp` 埋点）；交付宏与回退路径白名单 | 04 号 §4.1 Wave 0 门禁全部 PASS 并登记 | 待开始 |
| P-1 | 任意画幅预览：共享预览环改为方形包络并写入有效矩形元数据；删除 `derivePreviewDimensions`（`src/gui/workstation_canvas.h:464`，调用 `src/gui/workstation_canvas.cpp:1263`）与 960×540 常量（执行时复核位置） | 横、竖、方、超宽输入无裁切、零重建；自动化与指定硬件记录齐全 | 待开始 |
| P-2 | 多任务隔离与并发：入队冻结 Profile；取消 `syncActivePendingJobs` 隐式广播，明确编辑目标与显式批量应用（`src/gui/rtx_gui.cpp:360`；入队快照已存在）；VRAM 与 NVENC 双门控并发池 | 两个参数不同的任务并发互不串扰；门控有用例 | 待开始 |
| P-3 | 播放链接入超分、HDR 与插帧，三端共用同一参数包（SPEC §3.3、§5.2）。剩余缺陷与增强见 P-3g、P-3o、P-3p 至 P-3r、P-3c、P-3h、P-3i、P-3j、P-3n、P-13 | 三端挡位切换生效且不冻结、不崩溃；SDR 与 HDR 标记正确 | 进行中 |
| P-3b | 目标帧率自动挡位（SPEC §3.3 自动模式）：唯一自动指标 `player_target_fps`（默认 60）。 | (1) 720p 与 1080p 样本达到目标帧率或日志说明无法达到；(2) 负责人 Win32 实测自动模式 | 进行中：A1 对照 31 条 SPEC §3.3 规则（27 符合、4 部分符合，见 `docs/phase16/16_Phase16_A1_施工报告.md`）；原记载的“起始恒 NVOFA、1600 高源关闭、缺 RIFE→NVOFA、异步重建”在当前 HEAD 已不成立。待负责人 Win32 实测 |
| P-3o | 自动模式下超分与插帧下拉框显示实际生效挡位（负责人 Q5 A）。 | 下拉框与引擎实际生效挡位一致；Win32 实测 | 进行中：A1/A5 证实显示已由 poll 实现；负责人 D-3 裁定自动模式下显示为只读，改造见 W-1 |
| P-3p | 自动模式起始与降档器（SPEC §3.3 自动模式，负责人 Q1、Q7）：(1) 超分门槛：源高度低于 1944 一律启用，`playerStartVsrRung` 无满足档时取档 4；(2) 起始插帧 RIFE 优先，模型不可用时 NVOFA；(3) 降档器动作 (a)(b)(c)，(a) 为一次性 RIFE→NVOFA 并恢复起始档；(4) 变更统一经同步重建（P-3r）；(5) `playback_enhance.h`、`playback_enhance.cpp`、`tests/test_playback_session.cpp` 同步更新。并入：插帧方式变化未清空已排队合成帧（A1 R2-2） | `--filter playback` 覆盖 1600 高源、起始 RIFE、动作顺序与停止条件，全部 PASS | 进行中：A1 证实上述 (1)(2)(3) 在 HEAD 已实现；剩余 4 条部分符合项见 `docs/phase16/16_Phase16_A1_施工报告.md`；待用例覆盖与负责人 Win32 实测 |
| P-3q | 缺陷（负责人新发现）：自动模式下暂停后重新播放大概率冻结且无法恢复 | 先取证并登记 ISSUES.md（复现步骤、日志、根因）；修复后 Win32 实测暂停/恢复多次无冻结 | 进行中（调查）：A1 本机复现 0/10（自动化用例 6/6、GUI 4 轮未冻结），已给出 5 个根因候选与验证办法；需负责人提供冻结现场。静默丢帧整改见 W-2，seek 状态覆盖待裁决 |
| P-3r | 同步重建覆盖全部挡位（SPEC §3.3 同步规则，负责人 B4）：暂停→同步重建→恢复；界面线程只投递请求，不等待。并入：插帧方式变化清空已排队合成帧（A1 R2-2） | 变更期间播放暂停、重建完成后恢复；界面线程不等待；`--filter playback` 与 `--filter gui` 通过；Win32 切换不冻结 | 进行中：A5 核实现行实现已是同步重建（视频线程 `underHold` 内 build/adopt/warm；`playback_pipeline.cpp:493-501`），第一方 `std::async` 已 0 处；残留：首次创建阻塞界面（W-6）、重建期间 seek/单步等待（负责人 D-9：不纳入本阶段验收） |
| P-3c | WebUI 播放改造：移除 VSR 与 TrueHDR 挡位及其后端参数，仅保留插帧（SPEC §5.2；Chrome 负责 VSR 与 TrueHDR）；`webui/server.py` `player_command` 当前发送全部挡位（含 `targetFps` 默认 60），WebUI 误入自动挡位，须一并修正；画面改由 Chrome `<video>` 播放（设计：插帧结果落盘后经 `/api/media` 提供，或其他流式方案，待定） | 设计经审阅；WebUI 不再含 VSR/HDR 逻辑且默认不进入自动挡位；Chrome 中插帧结果可播放 | 待设计 |
| P-3d | RIFE 默认引擎按源画幅比例选择（SPEC §3.3）：共享分桶 `include/rtx/rife_bucket.h`；`resolveDefaultRifeEnginePath(explicit, w, h)` 按真实源尺寸选择；转码与播放在运行时传入源尺寸；profile 层仅记 `rife_engine_auto` | 构建与 `param_schema`/`rife`/`gui`/`i18n`/`transcode` 用例通过；竖源文件名用例已加；Win32 或 CLI 竖源实播待测 | 代码完成，待实播 |
| P-3e | 低优先级：在 HDR（PQ）源上使用 TrueHDR（负责人 R4-3：未复现，暂不关注）；样本 `.vs\hdr_sample.mp4` | 复现后立项 | 待开始（低优先级） |
| P-3g | 缺陷（负责人新发现）：自动模式下 `player_peak_nits` 应由显示器检测（DXGI 输出描述）；检测失败默认 1000（SPEC §3.3） | 有显示器数值时采用实测值；失败回退 1000 并记录日志；两路径有用例 | 进行中：A3 实测读取接口与规则已实现（`IDXGIOutput6::GetDesc1`），本机返回 57096.77 nits 被钳到 4000（EDID 为 106，数值不可信）；负责人 D-8：保持钳位 4000、不加回退，交叉校验见 W-5 |
| P-3h | 画面块状感（ISSUE-027）：无超分原始分辨率 HDR 呈块状，仅 4x 超分勉强正常。 | 日志证实 3840×2160 画布取物理像素；负责人 Win32 实测原始分辨率 HDR 无明显块状 | 进行中：A3 证实 Per-Monitor V2 自 Phase 14（`rtx_gui.cpp:1421-1424`）生效，225% A/B 交换链 2560×1600 物理像素 vs unaware 1138×711；梯度能量 2.133 vs 1.754；待负责人 HDR 主观验收 |
| P-3i | 10 位源插帧（SPEC §3.3；样本 `.vs\hdr_sample.mp4`；ISSUE-028）：负责人决断（B1 A）：实现 10 位 NVOFA/RIFE 插帧，不加界面提示。 | `.vs\hdr_sample.mp4` 插帧生效且 `measuredFps` 随倍率提升；门控已删除 | 进行中：A2 证实门控与状态文本已在 `41344bc` 删除，10 位 NVOFA 已在基线生效（自动挡 572/378/0，69.94 fps；×4 284/213/0，95.70 fps）；RIFE 10 位阻塞（NV12 8 位 PTX，本机无 nvcc），见 W-4；不采纳折中方案 B |
| P-3j | 播放链并发与预热残留（ISSUE-026 (a)–(d)）：(a) `lastError(nullptr)` 全局读取的并发安全；(b) 后台 `create` 与旧桥接体 `remaster` 并发（`remaster_mutex`）；(c) `retired_bridge_` 在视频线程释放的停顿；(d) NVOFA 首次惰性初始化卡顿 | (a)(b) 有并发用例或证明；(c)(d) 首次插帧与切换无可见停顿（预热或后台释放） | 进行中：(a) 已修复（A5：错误串加锁 + 每线程副本）；(b) 负责人 D-10 选加锁策略 A，待施工；(c) 退役线程见 W-7；(d) `warmBridge` 已预热，仅剩暂停单步边界 |
| P-3n | 转码路径预览借出保活（ISSUE-030 残留①）：`borrowPreviewSlot` 未加锁读取裸 `preview_bridge_`（`src/core/ngx_remaster.cpp` ~172），`installTranscodeBorrow` 传空保活句柄（`src/gui/workstation_canvas.cpp` ~1172）；需将 `retainPreview` 接入转码借出并加锁 | 转码借出路径保活并有用例；转码预览切换 VSR 与 TrueHDR 不崩溃 | 待开始：A5 复核 ISSUE-030 剩余窗口仍静态存在，需 Win32/dump 验证（与 P-3j (b)(c) 相关） |
| P-4 | NVOFA Shot-GOP：接线既有 `ShotGroupSegmenter`（`src/core/hw_transcode_internal.h:242`；`evaluateShot` 当前仅测试调用）；temporal hints 组内启用，组首/Seek/断流/几何变化后禁用；爆闪与黑场保护；RIFE 保持 0 修改 | 夹具验证跨镜调用、组首帧 hints 与 VSR 状态复位 | 待开始 |
| P-5 | VSR/FG 拓扑：移除 `use_fg_first = true` 硬编码，拓扑与执行 DAG 一致 | 两种顺序均可执行，UI 显示实际执行顺序 | 进行中：A5 检索 `use_fg_first` 已 0 命中，管线顺序已接线并经 Pipeline Plan 验证（`--filter pipeline` 9/0）；待两种顺序与 UI 显示实际顺序的验收 |
| P-6 | Win32 组件层：UiNode 两阶段换行；D2D/DWrite 经 `sys_dynload` 动态加载（`include/rtx/sys_dynload.h:255`） | 多语言、多 DPI、窄窗口下换行、裁切与重叠记录 | 待开始 |
| P-9 | phase14 外部审计 07/09 的真缺陷整改（T-004 核实：0 FALSE、0 NOT-FOUND）：C07-01 与 C09-44 未转义引号（`hw_transcode.cpp:117,134-141`）；C07-02 非 ASCII 逐字节转义（`hw_transcode.cpp:115-123`）；C07-04 `HwTranscodeReport::toJson()` 无测试；C07-07 WebUI 1001× 偏差（`webui/app.js:1579,1593`）；C07-10 C++ session-stdio `done` 与队列 `completed` 不一致；C09-34 `clock_state` 只写；C09-35 render-graph 音频被丢弃；C09-36 VRAM 档位只打日志；C09-37 `verbose`、`null_sink`、`cpu_preset` 空操作；C09-42 trace 设施已删除（`RTX_TRACE`、`nv_trace.h`，已完成）；C09-65 FPS 空分支与破坏性 `jsonText()`；C09-72 Linux CI 无法链接；C09-73 AuditSloc/AuditTypes 跳过 `.cu/.ptx/.hlsl`。C09-62 归 P-5，C09-63 归 P-1 | 上述缺陷修复并有用例；审计引用行号按现行源码更新（C07-05、C07-06、C07-07 引用已失效）；未决项按 grill-me 决断执行 | 已完成（A4 核实）：12 项已修复/已完成；C07-07 部分修复（`nle.fps` 无写入源，见 W-10）；C09-73 的 AuditTypes `.ptx` 子项判为不成立。证据见 `docs/phase16/16_Phase16_A4_施工报告.md` 附录 C |
| P-10 | phase14 审计死代码与重复实现（低优先级）：内部死代码（审计判定为真）直接删除；`include/rtx` 公开声明与已安装接口按负责人决断处理；统一类项（C07-03/05/06/09/11/14/15/16；C09-13–15/18/45–61/66–71；C09-60/69 CMake RIFE 暂存列表仍为旧名） | 构建与 `--filter` 全量用例通过；删除项有引用检索证明无调用方 | 进行中：A4 删除 4 组无引用内部死符号；A6 后公共头无引用死 API 已删除（负责人 D-12）；重复实现见 W-9；仅测试 API 保留。剩余统一类项待处理 |
| P-11 | 清理全部 Linux 代码与 CMake（E4 B）：删除 Linux 专用源码、CMake 分支与 CI 作业；仅保留 Windows 构建 | 仓库内无 Linux 分支与作业；Windows 构建与 `--filter` 用例通过 | 已完成（A6 核验）：CineRTX 自身 0 条 Linux/POSIX 残留；CI 仅 MSVC+Zig；第三方 NVIDIA 头文件平台说明不计 |
| P-12 | 作业队列满的原因与时机调查（E5 C）：定位队列满的触发路径与时机，再决定修复 | 调查结论记入 ISSUES.md；修复或保留由负责人决断 | 进行中（调查）：A4 证实 `EncoderJobQueue::jobs_` 无界、全仓无“队列满”错误路径（CLI 不可复现）；唯一实际满等待是播放音频队列（64 槽），其暂停死锁已修（ISSUE-022）。需原始症状文本 |
| P-13 | 管线卡片编辑器（设计，待负责人审阅）：以卡片展示渲染顺序（如 源输入→RTX VSR→FG→RTX TrueHDR→显示），拖动卡片即时生效预览；未来新增神经渲染节点仅需增加一张卡片（如 DLSS NR，仅为示例，不代表真实管线）。依赖 P-5（两种顺序可执行）与 G-5（类型预算余量）；拖动仅在该顺序通过 Pipeline Plan 验证后开放（SPEC §3.4） | 设计文档经负责人审阅后施工；施工后拖动即时预览且 UI 显示实际执行顺序 | 待设计 |
| P-14 | 日志与 trace 系统死代码核查（E3 与补充要求）：项目用 DebugView，核查是否落盘；若为死代码则清除 | 引用检索证明无调用方后删除；`--filter` 全量通过 | 已完成（A4 核查）：日志公开入口均有调用方；trace 设施 0 命中；无文件 sink（不落盘）；无死代码可删 |
| P-7 | CPU 码控：`hevc_cpu` 已删除（schema、WebUI、拒绝用例）；CRF 与 `qp` 范围解耦（`param_schema.h:103`）；NVENC CQ/QP 按编码器绑定范围 | ffprobe 断言编码器与像素格式；参数边界用例通过 | 进行中 |
| P-8 | 宏与回退盘点：03 号结论已采纳（保留 `RTX_SHIM_STATIC`、`RTX_EMBEDDED_SHIM`、`RTX_HAVE_NGX_SDK`）；清除 `src/shim/loader/nv_func_tables.h:9` 的 `RTX_HAVE_SYSTEM_CUDA_HEADER` 陈旧注释；删除 `RTX_HAVE_NGX_SDK` 静默空桩分支（`src/shim/ngx_bridge/bridge_exports.cpp:42, 392`） | 白名单文档与对应门禁通过 | 待开始 |

## Phase 15 架构纯化

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| P15-1 | 全仓去除 Java-like 的 getter/setter；除非必要，class 一律退化为 struct | 每项移除或退化均有引用检索证据（无调用方或调用方已迁移）；构建与 `--filter` 全量用例通过 | 待开始 |

## 工程门禁与 CI

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| G-1 | CI 冒烟改为读取 `include/shim/rtx_shim_abi.h` 的 `RTX_SHIM_ABI_VERSION`（`.github/workflows/ci.yml` 的 Linux 与两个 Windows 作业）；引擎未加载时跳过比对 | CI 冒烟通过（需 CI 实跑确认） | 进行中：提取与比对逻辑本地复核通过（`3u` → `3`）；待 CI 实跑 |
| G-2 | 隐私审计缺陷：`cmake/AuditPrivacy.cmake` 每文件仅报 1 处且行号不符（见 ISSUE-013）；修复为逐行完整报告 | 审计结果与独立正则扫描一致 | 待开始 |
| G-3 | 工程验证：MSVC configure/build、`ctest`、`AuditImports`、`ContractGuard`、`AuditPrivacy`、`AuditSloc`、`AuditSpdx`；记录日志位置 | 全部 PASS 并登记结果 | 进行中：configure/build、ContractGuard、AuditImports、AuditPrivacy、AuditSloc、AuditSpdx 通过；ctest 163/165（见 G-4） |
| G-4 | RIFE GPU 用例复核：`rife_four_phase_monotonic_progression`（`tests/test_rife.cpp:469`）、`rife_fp16_roundtrip_and_cache_progression`（`tests/test_rife.cpp:731`）在全量 ctest 中失败；单独复跑各 2 次均通过。对照 `docs/HISTORY_SUMMARY.md` 的 P11「11.2-R 治理事故」「11.4 与 11.4-F」历史记录判定是否为 GPU 状态抖动，并在基线构建上取证 | 两项用例的全量与单项结果、基线对照均有记录 | 进行中：全量 164/165（仅 `rife_fp16_roundtrip_and_cache_progression` 失败）；单项复跑 2 次：1 次通过、1 次失败（`tests/test_rife.cpp:731`）；RIFE 源码零改动，失败与本次改动无关。Phase 16 返工（W-13）：`gui_job_queue_concurrent_pool_and_vram_retry_gate` 时序缺陷已取证并修复（1 ms 睡眠实际约 15.6 ms，62.5 s 上界与 62.7 s 失败吻合；改为事件握手），修复后空闲 50/50、负载 20/20 通过，全量 3 次 198/0/1 |
| G-5 | 类型预算压缩（Q1 A）：`cmake/AuditTypes.cmake` 上限 35 已满，既有类型按职责合并或删除，腾出余量后才允许新增类型 | 新增类型前预算有余量；`cmake -P cmake/AuditTypes.cmake` 通过 | 进行中：Phase 15 已合并 1 对 CUDA 驱动入口表（35→34/35）；文档验收目标 ≤32 仍差 2，逐类型裁决见 Phase 15 Wave 5 报告；门禁当前通过 |
| G-6 | 引入 nvcc 评估（对应 doc 21 D5）：评估 `enable_language(CUDA)` 或 `CUDAToolkit` + `add_custom_command` 调用 `nvcc -ptx`，判断是否使 CMake 更规范；比较 nvcc 产出 PTX 与手写 PTX 的运行性能（如 `-O3`、`--use_fast_math`、`-arch`），判断是否存在 NVIDIA 专有优化 | 书面对比：构建方案改动、同一内核两种 PTX 的 SASS 与实测耗时；或记录不采用的结论 | 待开始（本机缺 CUDA Toolkit 与 NVRTC，需先安装） |
| G-7 | 光流杂色块根因复盘：待本轮返工（doc 21 R0–R7，含 R3 删除死副本）全部结束后，复盘根因。若证明是工程师改坏 PTX 或内核，评估引入 nvcc 后能否在编译期拦截（如 `.cu` 作唯一源、构建期生成 PTX 而非手改、编译期检查签名与参数个数）；结论与 G-6 相关 | 复盘报告落盘，写明根因证据（提交、行号、复现步骤）；编译期拦截方案的可行性结论已记录（含采纳与否） | 待开始（依赖 doc 21 R0–R7 全部完成） |
| H-1 | Phase 14 收尾审计（监督者执行，不分派工程师）：统计 Core Engine SLOC 与类型数，对照 SPEC §4.2 预算（`cmake/AuditTypes.cmake` 35 类型上限）；定位 ISSUE-031 所述膨胀来源并清理无用代码与重复实现 | SLOC 与类型数有实测数字并对照预算；膨胀来源已列出并处理或记录不处理理由；全量测试仍为 0 失败 | 进行中：采纳 doc 13 结论——规模与类型数均在预算内，ISSUE-031 的“膨胀”指控无实测依据，据此判定其不成立。类型 34/35（`cmake -P cmake/AuditTypes.cmake`）、Core SLOC ≈16.4k / 23000（当前树实测；doc 13 快照为 14934）。“全量 0 失败”不可复现，与 G-3（163/165）、G-4（164/165，RIFE 偶发失败）冲突，测试口径不一（191/177/165），零失败条件并入 G-4 取证 |
| H-2 | 推送前整理历史（监督者执行）：基于 `main@8df421fe` 生成 Phase 14 干净提交，首选单一提交；禁止保留 30–40 个中间提交 | `origin/main` 新增提交数为 1（或经负责人同意的少量拆分）；提交后工作树干净；`wip/debug-artifacts` 保留，删除与否待负责人决定 | 待开始（依赖 H-1 完成与负责人确认推送） |

## 规约与文档落地

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| D-1 | 登记 WebUI 运行时依赖与授权规则，写入 `webui/README.md` | 依赖与授权规则可检索 | 已作废：`webui/server.py` 已删除（A6 核验）；WebUI 为 C++ 内嵌服务 |

## Phase 16 返工衍生事项（负责人已裁定）

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| W-1 | 自动模式挡位显示改为只读（原 D-3；P-3o） | 自动模式下超分/插帧下拉框只读且显示实际生效挡位；Win32 实测 | 待开始 |
| W-2 | 静默丢帧整改（原 D-4；R1-2；Phase 17）：增强运行时失败（含 DeviceLost、TrueHDR/RIFE 运行时失败）不得被报告为成功 | `playback_pipeline.cpp:755-760` 路径整改并有用例 | 待开始（Phase 17） |
| W-3 | 设备失效注入实验（原 D-5；R1-4）：验证 WASAPI resume/reopen/join 与音频线程 write 的死锁窗口；本阶段不安排 | 实验结论或明确不做的记录 | 不排入本阶段 |
| W-4 | RIFE 10 位插帧（原 D-7；P-3i）：需装有 CUDA Toolkit 的机器修改 `rife_pack.cu` 并重建 PTX；不采纳复用 `rtx_p010_guided_interp` 的方案 B | 10 位 RIFE 实播生效且有用例 | 阻塞（需 CUDA Toolkit 机器） |
| W-5 | 峰值亮度交叉校验（原 D-8；P-3g）：保持钳位 4000、不加回退；用 EDID 或其他来源交叉校验 DXGI 数值 | 交叉校验结论落盘 | 待开始 |
| W-6 | 播放首次创建异步化（原 D-9；P-3r-1） | 界面线程不等待首次 bridge 创建 | 待开始 |
| W-7 | 桥接退役线程（原 D-10；P-3j(c)）：`retired_bridge_` 不在视频线程释放 | 退役在后台完成并有证据 | 待开始 |
| W-8 | 管线卡片扩展面（原 D-11；P-13-2）：新增一个节点仅需一张卡片 | 固定 6 卡的数组/常量收敛为描述符驱动（注意类型预算） | 待开始 |
| W-9 | 重复实现统一（原 D-12；P-10）：`localizedMessage`、`launchChecked`、`shimCodec` 等 | 每项统一或记录不统一理由 | 待开始（低优先级） |
| W-10 | NLE 序列 fps 事实来源（原 D-13；C07-07）：以序列元数据为唯一来源并写入 `state.nle.fps` | NTSC 序列时间码正确 | 待开始 |
| W-11 | WebUI HTTP 加固（原 D-14；R9-5）：读超时、连接线程上限、头部上限等 | 加固项通过审查 | 待开始 |
| W-12 | RIFE ONNX 上游 URL 改为不可变 revision（原 D-15；RIFE-1） | URL 固定 revision；本机无法确认具体 revision 时记录待确认 | 待开始 |

## Phase 16 验收遗留

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| E-1 | ISSUE-033 修复：桥接创建失败的真实错误写入 `g_last_bridge_create_error`；为 `validConfig` 失败补用例 | `--resolution fhd` 转 4K 源时 CLI 报参数非法而非 SDK 缺失；用例通过 | 待开始 |
| E-2 | ISSUE-034 修复：GUI 指定的 Output File 被丢弃 | Win32 指定输出后文件落在指定路径；GUI 入队用例通过；CLI/WebUI 不回归 | 待开始（现象已在 Phase 16 验收中观察；施工前补代码级复现） |
| E-3 | GUI 播放器取证：确认载入的是 Encoder Input File；定位“插帧倍率 3→2 自动变更”的原因 | 证据落盘；根因写入 ISSUES.md | 待开始 |
| E-4 | 播放日志取证：`watchdog: stage=decoder.receive` 与 `measuredFps=0.00` 在 CLI 源与输出播放中均出现，根因未明 | 根因或良性结论写入 ISSUES.md | 待开始 |
| E-5 | 验收矩阵：HEVC、2K/FHD（输出≥输入）、长时播放、其他媒体；CLI 与 GUI 各跑转码与播放 | 每项有日志与输出文件，PASS/FAIL 记录齐全 | 待开始（负责人验收） |
| E-6 | ISSUE-030 真机确认：播放中接近末尾切换 VSR 档位不崩溃 | Win32 实测通过 | 待负责人实测 |

## 全仓扫描处置（opencode，HEAD 4cceaf1）

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| S-1 | 发布包 NVIDIA 专有 DLL 许可处置（ISSUE-045）：DLL 随包分发并附 `NVIDIA_RTX_Video_SDK_License.pdf`；`THIRD_PARTY_NOTICES.md` 登记 | 打包含许可 PDF；通知表与包内容一致 | 已实现（已提交 `91b82da`，待发布前验证）；RTX Video SDK §2a（实质性附加功能）按假设满足，未经法务核实，发布前由负责人确认 |
| S-3 | 发布包附带第三方通知文件（ISSUE-047） | 打包清单含 `THIRD_PARTY_NOTICES.md`；包内 README 链接有效 | 已实现（`cmake/PackageRelease.cmake` 缺文件即失败；复制逻辑已单独验证；整包打包待 I-5 draft 清零后验证） |
| S-4 | CI 下载 Zig 无哈希校验（ISSUE-048）：复用工具链配置中的 SHA-256 | `ci.yml` 下载后校验哈希，不符即失败 | 待开始（发布前必须完成） |
| S-5 | 发布包补齐 GPL/LGPL 许可文本与源码获取说明（ISSUE-049，与 A-05 合并）：包含 `COPYING.GPLv3`、`COPYING.LGPLv3`，RELEASE_NOTES 含源码获取说明 | 包内文件齐全；`PackageRelease.cmake` 缺文本即失败 | 已实现（`cmake/PackageRelease.cmake` 缺文本即失败；待发布前验证） |
| S-6 | CI 供应链固定：Actions 固定到 commit SHA（8 处浮动 `@v4`）；`.gitmodules` 两个子模块 URL 由个人 fork 改为上游仓库并删除 `branch` 行（钉住的 SHA 已在上游验证存在，内容不变）；RIFE ONNX 条款登记（URL 固定见 W-12） | `ci.yml` 无浮动 tag；子模块指向上游并钉 SHA；条款登记于通知表 | 待开始 |
| S-7 | CI 的 `--repeat until-fail:10` 与已知抖动用例冲突（两处） | 抖动用例修复前该门禁不因已知抖动红灯；参数依 G-4 结论调整 | 待开始（依赖 G-4） |
| S-8 | `README.md` 测试数声明 165，实际 198 | 数字与 `build.bat` 输出一致（18 个语言版本同步） | 待开始 |
| S-9 | `.cu` 未进构建，手写 `.ptx` 随包分发，唯一源未声明（未逐条复核） | 唯一来源在构建说明中注明或改为构建期生成 | 待开始 |
| S-10 | 文档台账：`docs/README.md` 仅列简体中文；`TODO.md` P-3c 仍把 `webui/server.py` 写作现状（该文件已删除）；phase14 相对链接待逐条核实；phase16 `16_` 前缀重号 | 链接检查无死链；P-3c 文本与现状一致 | 待开始 |
| S-11 | 规范化：仓库根无 `.clang-format` | 格式配置入库 | 待开始 |

## 待决策功能

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| F-1 | Windows 文件关联（`.mp4` 打开方式）：`CineRTX.exe <文件>` 已直接进入播放器工作区（`src/gui/rtx_gui.cpp` 的 `wWinMain`）；注册表登记未实现（仓库内无 `Applications`、`SupportedTypes` 写入）。Windows 禁止程序静默设置默认应用，注册后仅出现在“打开方式”列表，默认值须用户在系统设置中选择 | 方案确定后实现，并验证“打开方式”列表与播放器入场；视频出帧需另行确认 | 已实现（未提交）：`src/gui/file_association.cpp` 登记 `Applications` 键；GUI 测试 21/21 与导入审计（仅 kernel32）通过。“打开方式”列表的系统界面与视频出帧未人工验证，待负责人确认 |
| F-2 | 错误停止路径不得在 GUI 线程同步等待 GPU 空闲（负责人 Q10 A）：`waitForGpuIdle(1000)` 移出 GUI 线程（`src/gui/rtx_gui.cpp`）；EOF 时播放按钮恢复为播放态（负责人 Q11 A）；TrueHDR 与 RIFE 构建失败为严重错误，VSR 与 NVOFA 失败保留旧挡位并报告（负责人 Q8 A，SPEC §3.3） | 错误停止与 EOF 实测 GUI 不卡顿、按钮状态正确；相关用例通过 | 已决策，待施工 |
| T-1 | WebUI 四套配色定稿（graphite 默认、cinema、daylight、midnight；`webui/app.css` 颜色令牌与 `webui/index.html` 顶栏选择器）；按所选配色同步 Win32 GUI 的取色与布局 | 负责人选定配色；Win32 GUI 以同一令牌取色，并经截图与 WebUI 对齐 | 暂缓（负责人决定，记作 TODO） |
