# CineRTX 开放工作

本文件列出当前可继续推进的事项。长期规范以 [SPEC.md](SPEC.md) 为准；当前阶段工作清单见 [Phase 17 工作清单](phase17/01_Phase17_工作清单.md)；Phase 14 历史施工基线与分波次方案已移出工作区，取自 git 提交 `a434e14` 的 `docs/phase14/05` 与 `docs/phase14/04`。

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
| I-1 CLI 与 Win32 接入共享词表 | 进行中：CLI 已验证（`--lang` 切换 help 与报错；未知参数、未知命令、未知语言报错均本地化，退出码 2）；待 Win32 验证 | `include/rtx/i18n.h`、`locales/*.json`（CMake 已按 18 个语种全量生成，`CMakeLists.txt:149-168`）、`src/cli/`、`src/gui/`；Win32 验证语言切换与动态状态 |
| I-5 本项目补入 13 个 `draft` 键（播放器 8 键：`PlayerOpenInEncoder`、`PlayerVsrScale`、`PlayerInterp`、`PlayerInterpFactor`、`PlayerOptOff`、`PlayerOptOn`、`PlayerOptNvofa`、`PlayerOptRife`；WebUI 主题 5 键：`WuiThemeLabel`、`WuiThemeCinema`、`WuiThemeGraphite`、`WuiThemeDaylight`、`WuiThemeMidnight`），18 语种同名键齐全；负责人豁免审校（三端可用即可） | 键集齐全（已满足）；18 语种 key 集合与 en-US 一致、占位符一致、无空文本（已核实）；非英语语种另有 11 个 `PipelineCard*` 键为 `draft`（en-US 为 `final`）；`cmake/PackageRelease.cmake` 的 draft 阻断保留，是否翻为 `final` 由负责人发布前决定 | 待负责人决定（发布前） |

## Phase 14 代码工作

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| P-0 | Wave 0 基线实证：复现“双视频转码第 1 个任务落入 60 NVOFA”的代码路径（`rtx_gui.cpp`、`job_queue.cpp`、`hw_transcode_stages.cpp` 埋点）；交付宏与回退路径白名单 | 04 号 §4.1 Wave 0 门禁全部 PASS 并登记 | 待开始 |
| P-1 | 任意画幅预览：共享预览环为方形包络并写入有效矩形元数据（`RTX_PREVIEW_ENVELOPE`，`include/shim/ngx_bridge_abi.h:212-252`；`src/shim/ngx_bridge/bridge_exports.cpp:707`）；`derivePreviewDimensions` 已删除（A4 C09-63） | 横、竖、方、超宽输入无裁切、零重建；自动化与指定硬件记录齐全 | 进行中：包络与有效矩形已实现，GUI 用例见 `tests/test_gui_workstation.cpp:602-640`；待指定硬件记录 |
| P-2 | 多任务隔离与并发：入队冻结 Profile；取消 `syncActivePendingJobs` 隐式广播，明确编辑目标与显式批量应用（`src/gui/rtx_gui.cpp:443`；入队快照已存在）；VRAM 与 NVENC 双门控并发池 | 两个参数不同的任务并发互不串扰；门控有用例 | 待开始 |
| P-3 | 播放链接入超分、HDR 与插帧，三端共用同一参数包（SPEC §3.3、§5.2）。剩余缺陷与增强见 P-3g、P-3o、P-3p 至 P-3r、P-3c、P-3h、P-3i、P-3j、P-3n、P-13 | 三端挡位切换生效且不冻结、不崩溃；SDR 与 HDR 标记正确 | 进行中 |
| P-3b | 目标帧率自动挡位（SPEC §3.3 自动模式）：唯一自动指标 `player_target_fps`（默认 60）。 | (1) 720p 与 1080p 样本达到目标帧率或日志说明无法达到；(2) 负责人 Win32 实测自动模式 | 进行中：A1 对照 31 条 SPEC §3.3 规则（27 符合、4 部分符合，见 `docs/phase16/16_Phase16_A1_施工报告.md`）；原记载的“起始恒 NVOFA、1600 高源关闭、缺 RIFE→NVOFA、异步重建”在当前 HEAD 已不成立。待负责人 Win32 实测 |
| P-3o | 自动模式下超分与插帧下拉框显示实际生效挡位（负责人 Q5 A）。 | 下拉框与引擎实际生效挡位一致；Win32 实测 | 进行中：A1/A5 证实显示已由 poll 实现；负责人 D-3 裁定自动模式下显示为只读，改造见 W-1 |
| P-3p | 自动模式起始与降档器（SPEC §3.3 自动模式，负责人 Q1、Q7）：(1) 超分门槛：源高度低于 1944 一律启用，`playerStartVsrRung` 无满足档时取档 4；(2) 起始插帧 RIFE 优先，模型不可用时 NVOFA；(3) 降档器动作 (a)(b)(c)，(a) 为一次性 RIFE→NVOFA 并恢复起始档；(4) 变更统一经同步重建（P-3r）；(5) `playback_enhance.h`、`playback_enhance.cpp`、`tests/test_playback_session.cpp` 同步更新。并入：插帧方式变化未清空已排队合成帧（A1 R2-2） | `--filter playback` 覆盖 1600 高源、起始 RIFE、动作顺序与停止条件，全部 PASS | 进行中：A1 证实上述 (1)(2)(3) 在 HEAD 已实现；剩余 4 条部分符合项见 `docs/phase16/16_Phase16_A1_施工报告.md`；待用例覆盖与负责人 Win32 实测 |
| P-3q | 缺陷（负责人新发现）：自动模式下暂停后重新播放大概率冻结且无法恢复 | 先取证并登记 ISSUES.md（复现步骤、日志、根因）；修复后 Win32 实测暂停/恢复多次无冻结 | 进行中（调查）：A1 本机复现 0/10（自动化用例 6/6、GUI 4 轮未冻结），已给出 5 个根因候选与验证办法；诊断已加入（命令序列环形记录 + 心跳超时自动落盘），待 Win32 现场采集验证。残留：控制锁被占用（try_lock 失败）时只记心跳年龄行、不落完整转储；若冻结在界面线程，本诊断不覆盖。静默丢帧整改见 W-2，seek 状态覆盖待裁决 |
| P-3r | 同步重建覆盖全部挡位（SPEC §3.3 同步规则，负责人 B4）：暂停→同步重建→恢复；界面线程只投递请求，不等待。并入：插帧方式变化清空已排队合成帧（A1 R2-2） | 变更期间播放暂停、重建完成后恢复；界面线程不等待；`--filter playback` 与 `--filter gui` 通过；Win32 切换不冻结 | 进行中：A5 核实现行实现已是同步重建（视频线程 `underHold` 内 build/adopt/warm；`playback_pipeline.cpp:493-501`），第一方 `std::async` 已 0 处；残留：首次创建阻塞界面（W-6）、重建期间 seek/单步等待（负责人 D-9：不纳入本阶段验收） |
| P-3c | WebUI 播放改造（SPEC §5.2）：播放器只保留插帧挡位。现状：`webui/server.py` 已删除，服务端为 `src/web/webui_server.cpp`；`parsePlayerGears` 强制 VSR/TrueHDR 关闭、`target_fps = 0`（`src/web/webui_server.cpp:1504-1513`）；播放器 schema 只导出 `interp`、`interpFactor`、`rifeEngine`（`src/core/playback_enhance.cpp:180-200`）；画面由 Chrome `<video>` 经 `/api/media` 播放（`webui/app.js:1545-1551`、`webui/index.html:359`）。剩余：Chrome 实播验证 | 设计经审阅；WebUI 不再含 VSR/HDR 播放逻辑且默认不进入自动挡位；Chrome 中插帧结果可播放 | 进行中：代码已完成，待 Chrome 实播验证 |
| P-3d | RIFE 默认引擎按源画幅比例选择（SPEC §3.3）：共享分桶 `include/rtx/rife_bucket.h`；`resolveDefaultRifeEnginePath(explicit, w, h)` 按真实源尺寸选择；转码与播放在运行时传入源尺寸；profile 层仅记 `rife_engine_auto` | 构建与 `param_schema`/`rife`/`gui`/`i18n`/`transcode` 用例通过；竖源文件名用例已加；Win32 或 CLI 竖源实播待测 | 代码完成，待实播 |
| P-3e | 低优先级：在 HDR（PQ）源上使用 TrueHDR（负责人 R4-3：未复现，暂不关注）；样本 `.vs\hdr_sample.mp4` | 复现后立项 | 待开始（低优先级） |
| P-3g | 缺陷（负责人新发现）：自动模式下 `player_peak_nits` 应由显示器检测（DXGI 输出描述）；检测失败默认 1000（SPEC §3.3） | 有显示器数值时采用实测值；失败回退 1000 并记录日志；两路径有用例 | 进行中：A3 实测读取接口与规则已实现（`IDXGIOutput6::GetDesc1`），本机返回 57096.77 nits 被钳到 4000（EDID 亮度码 106 ≈ 496.74 nits，数值不可信；见 W-5）；负责人 D-8：保持钳位 4000、不加回退，交叉校验见 W-5 |
| P-3h | 画面块状感（ISSUE-027）：无超分原始分辨率 HDR 呈块状，仅 4x 超分勉强正常。 | 日志证实 3840×2160 画布取物理像素；负责人 Win32 实测原始分辨率 HDR 无明显块状 | 进行中：A3 证实 Per-Monitor V2 自 Phase 14（`rtx_gui.cpp:1421-1424`）生效，225% A/B 交换链 2560×1600 物理像素 vs unaware 1138×711；梯度能量 2.133 vs 1.754；待负责人 HDR 主观验收 |
| P-3i | 10 位源插帧（SPEC §3.3；样本 `.vs\hdr_sample.mp4`；ISSUE-028）：负责人决断（B1 A）：实现 10 位 NVOFA/RIFE 插帧，不加界面提示。 | `.vs\hdr_sample.mp4` 插帧生效且 `measuredFps` 随倍率提升；门控已删除 | 进行中：A2 证实门控与状态文本已在 `41344bc` 删除，10 位 NVOFA 已在基线生效（自动挡 572/378/0，69.94 fps；×4 284/213/0，95.70 fps）；RIFE 10 位阻塞（NV12 8 位 PTX，本机无 nvcc），见 W-4；不采纳折中方案 B |
| P-3j | 播放链并发与预热残留（ISSUE-026 (a)–(d)）：(a) `lastError(nullptr)` 全局读取的并发安全；(b) 后台 `create` 与旧桥接体 `remaster` 并发（`remaster_mutex`）；(c) `retired_bridge_` 在视频线程释放的停顿；(d) NVOFA 首次惰性初始化卡顿 | (a)(b) 有并发用例或证明；(c)(d) 首次插帧与切换无可见停顿（预热或后台释放） | 进行中：(a) 已修复（A5：错误串加锁 + 每线程副本）；(b) `bridge->error` 竞争已由 `d98aeaf` 的 `metadata_mutex` 覆盖（P3N-5：未覆盖才施工，故不重复施工），GUI 借出延迟问题留待实机；(c) 退役线程见 W-7；(d) `warmBridge` 已预热，仅剩暂停单步边界 |
| P-3n | 转码路径预览借出保活（ISSUE-030 残留①）：`preview_bridge_` 现为 `std::atomic<RtxNgxBridge*>`（`include/rtx/ngx_remaster.h:147`，acquire 读取 `src/core/ngx_remaster.cpp:130`）；`installTranscodeBorrow` 已经 `borrowAndRetainActivePreview` 传入保活句柄（`src/gui/workstation_canvas.cpp:1431-1436`）。剩余：ISSUE-030 的 CUDA external memory 销毁与 GUI 在途读取窗口需 Win32/dump 验证 | 转码借出路径保活并有用例；转码预览切换 VSR 与 TrueHDR 不崩溃 | 代码已实现，待 Win32 实机验收（E-6；A5、05 号维度核实） |
| P-4 | NVOFA Shot-GOP：`ShotGroupSegmenter` 已在 `src/core/hw_transcode_stages.cpp:686,832` 与 `src/core/playback_pipeline.cpp:827` 调用 `evaluateShot`（A4）；剩余 temporal hints 组内启用、组首/Seek/断流/几何变化后禁用、爆闪与黑场保护；RIFE 保持 0 修改 | 夹具验证跨镜调用、组首帧 hints 与 VSR 状态复位 | 进行中：分组器已接线；时域提示与保护待核验 |
| P-5 | VSR/FG 拓扑：`use_fg_first` 硬编码已 0 命中（A5），拓扑与执行 DAG 一致，`vsr_before_fg` 在 `src/core/hw_transcode_stages.cpp:205-230` 生效 | 两种顺序均可执行，UI 显示实际执行顺序 | 进行中：A5 检索确认已接线，`--filter pipeline` 9/0；Phase 14 报告记录两种顺序端到端成功（`docs/phase14/11_CineRTX_SuperPower执行报告.md:185-186`）与 UI 共用 schema；待当前 HEAD 复验 |
| P-6 | Win32 组件层：UiNode 两阶段布局（measure/arrange，`src/gui/ui_node.cpp:153-159`）；D2D/DWrite 经 `sys_dynload` 动态加载（`include/rtx/sys_dynload.h:249-268`；A4 核实已接入 `src/gui/ui_node.cpp:31,71`） | 多语言、多 DPI、窄窗口下换行、裁切与重叠记录 | 进行中：实现已在基线；待多语言/多 DPI/窄窗口记录 |
| P-10 | phase14 审计死代码与重复实现（低优先级）：内部死代码（审计判定为真）直接删除；`include/rtx` 公开声明与已安装接口按负责人决断处理；统一类项（C07-03/05/06/09/11/14/15/16；C09-13–15/18/45–61/66–71；C09-60/69 CMake RIFE 暂存列表仍为旧名） | 构建与 `--filter` 全量用例通过；删除项有引用检索证明无调用方 | 进行中：A4 删除 4 组无引用内部死符号；A6/D-12 后公共头无引用死 API 已删除；重复实现已统一 `localizedMessage`、`shimCodec`；`launchChecked` 保留各文件内定义（错误状态为文件内静态变量，统一需 GPU 验证）；仅测试 API 保留。剩余：隐藏 OSD 链、双播放状态、重复初始化/IO 等待裁定或验收（A4 P-10-3..7） |
| P-12 | 作业队列满的原因与时机调查（E5 C）：定位队列满的触发路径与时机，再决定修复 | 调查结论记入 ISSUES.md；修复或保留由负责人决断 | 阻塞：A4 证实 `EncoderJobQueue::jobs_` 无界、全仓无“队列满”错误路径（CLI 不可复现）；唯一实际满等待是播放音频队列（64 槽），其暂停死锁已修（ISSUE-022）。需负责人提供原始症状文本与操作序列 |
| P-13 | 管线卡片编辑器：以卡片展示渲染顺序（源输入→RTX VSR→FG→RTX TrueHDR→显示），拖动卡片即时生效预览；未来新增神经渲染节点仅需增加一张卡片（如 DLSS NR，仅为示例）。代码已在 Phase 14 落地（Win32 + WebUI + 共享 schema，A5）。依赖 P-5（已验证两种顺序）；若引入卡片描述符类型将占用 G-5 最后一个名额；拖动仅在该顺序通过 Pipeline Plan 验证后开放（SPEC §3.4） | 负责人视觉验收通过；拖动即时预览且 UI 显示实际执行顺序 | 进行中：A5 核实 `--filter pipeline` 9/0；剩余负责人视觉验收与扩展面 W-8（B4 解释已按字面注记 SPEC §3.4） |
| P-7 | CPU 码控：`hevc_cpu` 已删除（schema、WebUI、拒绝用例）；CRF 与 `qp` 范围解耦（`src/core/param_schema.cpp:229-236`）；NVENC CQ/QP 按编码器绑定范围 | 容器探测断言编码器与 10 位像素格式（静态构建 `--disable-ffprobe`，以 `test_cpu_crf_encoder_container_reports_av1_10bit` 的解封装读回代替）；参数边界用例通过 | 阻塞：本机静态 FFmpeg 未含 libsvtav1（`.vs\build\external\ffmpeg-static\lib\avcodec.lib` 无 `ff_libsvtav1_encoder`），CPU AV1 三个用例 SKIPPED，未断言。解除条件：带 libsvtav1 重建静态 FFmpeg 后三个用例实跑通过 |
| P-8 | 宏与回退盘点：03 号结论已采纳（保留 `RTX_SHIM_STATIC`、`RTX_EMBEDDED_SHIM`、`RTX_HAVE_NGX_SDK`）；`RTX_HAVE_SYSTEM_CUDA_HEADER` 陈旧注释已清除（0 命中）；`RTX_HAVE_NGX_SDK` 仍作为编译定义与条件分支存在（`CMakeLists.txt:597`；`src/shim/ngx_bridge/bridge_exports.cpp` 多处），静默空桩分支位置待按现行源码复核 | 白名单文档与对应门禁通过 | 已复核，保留守卫不改代码：`bridge_exports.cpp` 的 `RTX_HAVE_NGX_SDK` 分支是非 Windows 编译路径（`CMakeLists.txt:490-492` 不定义该宏）所必需，删除会破坏该路径；注释项已完成 |

## Phase 15 架构纯化

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| P15-1 | 全仓去除 Java-like 的 getter/setter；除非必要，class 一律退化为 struct | 每项移除或退化均有引用检索证据（无调用方或调用方已迁移）；构建与 `--filter` 全量用例通过 | 待开始 |

## 工程门禁与 CI

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| G-1 | CI 冒烟改为读取 `include/shim/rtx_shim_abi.h` 的 `RTX_SHIM_ABI_VERSION`（`.github/workflows/ci.yml` 的两个 Windows 作业 `windows-msvc`、`windows-zig`，`:92-95`、`:157-160`）；引擎未加载时跳过比对 | CI 冒烟通过（需 CI 实跑确认） | 进行中：提取与比对逻辑本地复核通过（`3u` → `3`）；待 CI 实跑 |
| G-2 | 隐私审计缺陷：`cmake/AuditPrivacy.cmake` 每文件仅报 1 处且行号不符（见 ISSUE-013）；修复为逐行完整报告 | 审计结果与独立正则扫描一致 | 已完成：行尾反斜杠导致列表分隔符合并行号，改为手工切分；临时复现树与独立扫描一致（修复前行号偏移，修复后正确）；仓库严格审计 0 违规 / 254 文件。云盘链接覆盖已扩展至常见网盘域名；未列入的域名为残留风险（ISSUE-013） |
| G-3 | 工程验证：MSVC configure/build、`ctest`、`AuditImports`、`ContractGuard`、`AuditPrivacy`、`AuditSloc`、`AuditSpdx`；记录日志位置 | 全部 PASS 并登记结果 | 进行中：configure/build、ContractGuard、AuditImports、AuditPrivacy、AuditSloc、AuditSpdx 通过（A6）；无过滤全量 198/0/1（A6，唯一 SKIP 为 `rife_trt_throughput_dual_engine_gate`）；CI 的 ctest `--repeat until-fail:10` 待推送后实跑 |
| G-5 | 类型预算压缩（Q1 A）：`cmake/AuditTypes.cmake` 上限 35 已满，既有类型按职责合并或删除，腾出余量后才允许新增类型 | 新增类型前预算有余量；`cmake -P cmake/AuditTypes.cmake` 通过 | 已完成：实测 33/35（`cmake -P cmake/AuditTypes.cmake`），余量 2。≤32 的旧目标已被 R-4 取代（`docs/phase17/02_Phase16_P0调查台账.md:16`，35 为硬上限、≤32 不再作为验收指标）。34 个带标记的类型逐一做引用检索，均有调用方（引用最少的 `CliOptions` 为 7 处），无可删项。决议：不放宽 35 上限，只允许净减少或持平类型数 |
| G-6 | 引入 nvcc 评估（对应 doc 21 D5）：评估 `enable_language(CUDA)` 或 `CUDAToolkit` + `add_custom_command` 调用 `nvcc -ptx`，判断是否使 CMake 更规范；比较 nvcc 产出 PTX 与手写 PTX 的运行性能（如 `-O3`、`--use_fast_math`、`-arch`），判断是否存在 NVIDIA 专有优化 | 书面对比：构建方案改动、同一内核两种 PTX 的 SASS 与实测耗时；或记录不采用的结论 | 阻塞（需 CUDA Toolkit 与 NVRTC；A6 文献对比已完成，结论为本阶段不引入 nvcc，SASS/性能对比未实测） |
| G-7 | 光流杂色块根因复盘：待本轮返工（doc 21 R0–R7，含 R3 删除死副本）全部结束后，复盘根因。若证明是工程师改坏 PTX 或内核，评估引入 nvcc 后能否在编译期拦截（如 `.cu` 作唯一源、构建期生成 PTX 而非手改、编译期检查签名与参数个数）；结论与 G-6 相关 | 复盘报告落盘，写明根因证据（提交、行号、复现步骤）；编译期拦截方案的可行性结论已记录（含采纳与否） | 待开始（依赖 doc 21 R0–R7 全部完成） |
| H-1 | Phase 14 收尾审计（监督者执行，不分派工程师）：统计 Core Engine SLOC 与类型数，对照 SPEC §4.2 预算（`cmake/AuditTypes.cmake` 35 类型上限）；定位 ISSUE-031 所述膨胀来源并清理无用代码与重复实现 | SLOC 与类型数有实测数字并对照预算；膨胀来源已列出并处理或记录不处理理由；全量测试仍为 0 失败 | 进行中：采纳 doc 13 结论——规模与类型数均在预算内，ISSUE-031 的“膨胀”指控无实测依据，据此判定其不成立负责人已否决该指控（依据本项实测）。类型 34/35（`cmake -P cmake/AuditTypes.cmake`）、Core SLOC 15,361 / 23000（AuditSloc 实测；按 `#` 预处理行修正口径约 16,395，见 `docs/phase16/14_维度12_工程治理与演进机制.md` §2.3.1）。全量 198/0/1（A6）；RIFE 偶发失败已修复（见 ISSUE-063） |
| H-2 | 推送前整理历史（监督者执行）：基于 `main@8df421fe` 生成 Phase 14 干净提交，首选单一提交；禁止保留 30–40 个中间提交 | `origin/main` 新增提交数为 1（或经负责人同意的少量拆分）；提交后工作树干净；`wip/debug-artifacts` 保留，删除与否待负责人决定 | 待开始（依赖 H-1 完成与负责人确认推送） |

## Phase 16 返工衍生事项（负责人已裁定）

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| W-1 | 自动模式挡位显示改为只读（原 D-3；P-3o） | 自动模式下超分/插帧下拉框只读且显示实际生效挡位；Win32 实测 | 代码已完成（自动模式只读、无管线显示 -1、切回手动恢复可编辑、降档提示持久可见），待 Win32 实测。残留：降档提示（`observeOutput` 写入的 `governor_note_`）无用例；该函数为私有，覆盖需测试接缝，本阶段未增加 |
| W-2 | 静默丢帧整改（原 D-4；R1-2；Phase 17）：增强运行时失败（含 DeviceLost、TrueHDR/RIFE 运行时失败）不得被报告为成功 | 增强失败与 RIFE 运行时丢帧均写入用户可见 note（`src/core/playback_pipeline.cpp` presentFrame 与 interpolateFrames，提交 `056ddbd`） | 已完成代码（待 GPU 实机验证）：本机无 GPU，两条路径无用例；NVOFA 的可恢复丢帧仍只记日志（已登记为后续） |
| W-3 | 设备失效注入实验（原 D-5；R1-4）：验证 WASAPI resume/reopen/join 与音频线程 write 的死锁窗口；本阶段不安排 | 实验结论或明确不做的记录 | 待决策（本阶段不安排） |
| W-4 | RIFE 10 位插帧（原 D-7；P-3i）：需装有 CUDA Toolkit 的机器修改 `rife_pack.cu` 并重建 PTX；不采纳复用 `rtx_p010_guided_interp` 的方案 B | 10 位 RIFE 实播生效且有用例 | 阻塞（需 CUDA Toolkit 机器） |
| W-5 | 峰值亮度交叉校验（原 D-8；P-3g）：保持钳位 4000、不加回退；用 EDID 或其他来源交叉校验 DXGI 数值 | 交叉校验结论落盘 | 已完成（2026-12-19）：结论见 `docs/phase17/02_Phase16_P0调查台账.md` R-5。内屏 EDID 亮度码 106 → 496.74 nits，同输出 DXGI 57096.7734 nits（≈115×，不可信）；当前 4K 输出 EDID 无亮度字段 → SKIP（DXGI 5900 nits 无法交叉校验）。D-8 不变：钳位 4000、无回退 |
| W-6 | 播放首次创建异步化（原 D-9；P-3r-1） | 界面线程不等待首次 bridge 创建 | 暂缓（需 Win32 实机）：`startPlaybackSession` 在界面线程同步执行 `waitForReaperIdle`、解复用器打开、`PlaybackPipeline::create`，以及 WASAPI COM 的 `MediaPlaybackSession::create`（`src/gui/workstation_canvas.cpp:1311-1343`；`src/core/playback_session.cpp:157-183` 等待 `decoder_ready`）。COM 必须留在界面线程，且 TrueHDR 交接等待（`src/shim/ngx_bridge/ngx_d3d12_bridge.cpp:284-291`）改变后有时序风险。无法在本机验证，待 Win32 实机确认后再实施 |
| W-7 | 桥接退役线程（原 D-10；P-3j(c)）：`retired_bridge_` 不在视频线程释放 | 退役在后台完成并有证据 | 暂缓：退役路径在调用线程绑定 CUDA 上下文，并持有进程级 NGX 互斥与 TrueHDR 单实例交接（`src/shim/ngx_bridge/ngx_d3d12_bridge.cpp:284-288`，有超时）；后台退役可能使 TrueHDR 创建超时。本机无 GPU，无法验证，待 GPU 实机再定设计 |
| ARCH-04 残留 | Pipeline Plan / Frame Descriptor 契约未完成项（`docs/ISSUES.md` ISSUE-061）：PP-3 界面显示有效顺序；FD-4 remaster 输入宽高与帧描述符一致性（需 ABI 字段变更与版本评审）；FD-7 色彩归属映射测试（校验函数为 bridge 内部函数，映射核对需 GPU 路径）；FD-3 remaster 运行期 pitch 拒绝用例（需 NGX 运行库） | 各项按 `docs/phase17/12_PipelinePlan与FrameDescriptor一致性调研.md` §5 判据通过 | 残留：PP-5、FD-8 已完成；其余延期（施工记录 §7）。FD-4 涉及 ABI，须先评审 |
| W-8 | 管线卡片扩展面（原 D-11；P-13-2）：新增一个节点仅需一张卡片 | 固定 6 卡的数组/常量收敛为描述符驱动（注意类型预算） | 待开始 |
| W-10 | NLE 序列 fps 事实来源（原 D-13；C07-07）：以序列元数据为唯一来源并写入 `state.nle.fps` | NTSC 序列时间码正确 | 待设计：`webui/app.js:1731-1738` 读取 `state.nle.fps`（缺省 60），服务端当前无写入路径；需先定写入方再改，不宜盲改 |
| W-11 | WebUI HTTP 加固（原 D-14；R9-5）：读超时、连接线程上限、头部上限等 | 加固项通过审查；监听范围决议为仅 loopback（127.0.0.1） | 监听范围已闭合：`src/web/webui_server.cpp` 固定回环，运行时核验 Listen `127.0.0.1`、LAN 连接失败（P17-W-11）；读超时（`SO_RCVTIMEO` 5 s）与并发连接线程上限（64，超限 503 并关闭）已实现，聚焦用例通过（P17-W-11h）；请求头 64 KiB / 正文 4 MiB 上限已有 |

## Phase 16 验收遗留

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| E-1 | ISSUE-033 修复：桥接创建失败的真实错误写入 `g_last_bridge_create_error`；为 `validConfig` 失败补用例 | `--resolution fhd` 转 4K 源时 CLI 报参数非法而非 SDK 缺失；用例通过 | 已修复并验收（用例通过；4K→FHD 端到端待 GPU 实机复现） |
| E-2 | ISSUE-034 修复：GUI 指定的 Output File 被丢弃 | Win32 指定输出后文件落在指定路径；GUI 入队用例通过；CLI/WebUI 不回归 | 已修复并验收（代码级：`gui_job_queue_*` 3 项通过，修复前 2 项 FAIL；Win32 指定输出落盘待 E-5/E-6 实机确认） |
| E-3 | GUI 播放器取证：确认载入的是 Encoder Input File；定位“插帧倍率 3→2 自动变更”的原因 | 证据落盘；根因写入 ISSUES.md | 根因已定位：自动挡位降级器（`observeOutput`，`src/core/playback_pipeline.cpp:722-750`）在实测帧率低于目标时逐级降档，插帧可由 3 降为 2；降档仅写日志，界面下拉框被同步改写且无提示。修复已并入 W-1（代码已完成，待 Win32 实测） |
| E-4 | 播放日志取证：`watchdog: stage=decoder.receive` 与 `measuredFps=0.00` 在 CLI 源与输出播放中均出现，根因未明 | 根因或良性结论写入 ISSUES.md | 仪表已落地：每秒 `playback.stage` 行带 `zero_reason`（`src/core/playback_session_video.cpp:457-473`；判别表 `include/rtx/playback_session.h:243`；用例 `tests/test_playback_session.cpp:1971`）。本机无法复现冻结现场，根因待新构建下的现场日志判定；未写入 ISSUES.md（尚无已证实缺陷） |
| E-5 | 验收矩阵：HEVC、2K/FHD（输出≥输入）、长时播放、其他媒体；CLI 与 GUI 各跑转码与播放 | 每项有日志与输出文件，PASS/FAIL 记录齐全 | 待开始（负责人验收） |
| E-6 | ISSUE-030 真机确认：播放中接近末尾切换 VSR 档位不崩溃 | Win32 实测通过 | 待开始（负责人实测；依赖 P-3n：代码已实现，待实机验收） |

## 全仓扫描处置（opencode，扫描基线 `4cceaf1` 仅历史，未经当前基线复核；登记册见 [phase17/18_扫描发现登记册.md](phase17/18_扫描发现登记册.md)，复核基线 `d3248634`）

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| S-1 | 发布包 NVIDIA 专有 DLL 许可处置（ISSUE-045）：DLL 随包分发并附 `NVIDIA_RTX_Video_SDK_License.pdf`；`THIRD_PARTY_NOTICES.md` 登记 | 打包含许可 PDF；通知表与包内容一致 | 工程实现完成，发布合规待验证（法务/负责人）：已提交 `91b82da`；RTX Video SDK §2a（实质性附加功能）按假设满足，未经法务核实 |
| S-2 | （编号空缺：全仓无对应任务） | 说明是漏号还是已合并，使 01/03/05 的 S 编号表述一致 | 已确认：无 S-2 条目；保留空号、不重排（重排会使既有引用失效），见 doc 05 §7 RA-13 |
| S-3 | 发布包附带第三方通知文件（ISSUE-047） | 打包清单含 `THIRD_PARTY_NOTICES.md`；包内 README 链接有效 | 工程实现完成，发布合规待验证：`cmake/PackageRelease.cmake` 缺文件即失败；复制逻辑已单独验证；整包打包待 I-5 draft 清零 |
| S-4 | CI 下载 Zig 无哈希校验（ISSUE-048）：复用工具链配置中的 SHA-256 | `ci.yml` 下载后校验哈希，不符即失败 | 进行中：`ci.yml` 已从 `RtxToolchain.cmake` 读取哈希并校验，本地正/负路径验证通过；待 CI 实跑（发布前必须完成） |
| S-5 | 发布包补齐 GPL/LGPL 许可文本与源码获取说明（ISSUE-049，与 A-05 合并）：包含 `COPYING.GPLv3`、`COPYING.LGPLv3`，RELEASE_NOTES 含源码获取说明 | 包内文件齐全；`PackageRelease.cmake` 缺文本即失败 | 工程实现完成，发布合规待验证：`cmake/PackageRelease.cmake` 缺文本即失败；发布前由负责人验证 |
| S-6 | CI 供应链固定：Actions 固定到 commit SHA（8 处浮动 `@v4`）；`.gitmodules` 两个子模块 URL 由个人 fork 改为上游仓库并删除 `branch` 行（钉住的 SHA 已在上游验证存在，内容不变）；RIFE ONNX 条款登记（URL 已固定 revision） | `ci.yml` 无浮动 tag；子模块指向上游并钉 SHA；条款登记于通知表 | 进行中：Actions 已固定 SHA、`.gitmodules` 已改上游并删除 `branch`、RIFE ONNX URL 已固定 revision；运行器镜像版本记入基线记录；待 CI 实跑 |
| S-7 | CI 的 `--repeat until-fail:10` 与已知抖动用例冲突（两处） | CI 实跑不因已知抖动红灯；参数保持不变（见 ISSUE-063） | 阻塞：待推送后 CI 实跑确认 |
| S-8 | `README.md` 测试数声明 165，实际 198 | 数字与 `build.bat` 输出一致（18 个语言版本同步） | 已完成（2026-12-18）：17 个 `docs/readme/README_*.md` 已改为 199（根 README 无该数字）；实测见 doc 05 §7 |
| S-9 | `.cu` 未进构建，手写 `.ptx` 随包分发，唯一源未声明（未逐条复核） | 唯一来源在构建说明中注明或改为构建期生成 | 已实现（doc 05 §7 RA-12）：`CMakeLists.txt` 声明 PTX 为受控来源（`.cu` 仅参考文档），`cmake/EmbedPtx.cmake` 以登记摘要校验 SHA-256 |
| S-11 | 规范化：仓库根无 `.clang-format` | 格式配置入库 | 已完成（2026-12-18）：根目录已入库 `.clang-format`（doc 05 §7 RA-11） |

## 待决策功能

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| F-1 | Windows 文件关联（`.mp4` 打开方式）：`CineRTX.exe <文件>` 已直接进入播放器工作区（`src/gui/rtx_gui.cpp` 的 `wWinMain`）；`src/gui/file_association.cpp` 已在 HKCU 下登记 `Applications\CineRTX.exe` 的 `shell\open\command` 与 `SupportedTypes`（SPEC §4.3），不写扩展名默认值或 UserChoice。Windows 禁止程序静默设置默认应用，注册后仅出现在“打开方式”列表，默认值须用户在系统设置中选择 | “打开方式”列表与播放器入场人工验证；视频出帧另行确认 | 进行中：已实现并提交（`a434e14`）；GUI 测试与导入审计通过；“打开方式”系统界面与视频出帧待人工验证 |
| F-2 | 错误停止路径不得在 GUI 线程同步等待 GPU 空闲（负责人 Q10 A）：`waitForGpuIdle(1000)` 移出 GUI 线程（`src/gui/rtx_gui.cpp`）；EOF 时播放按钮恢复为播放态（负责人 Q11 A）；TrueHDR 与 RIFE 构建失败为严重错误，VSR 与 NVOFA 失败保留旧挡位并报告（负责人 Q8 A，SPEC §3.3） | 错误停止与 EOF 实测 GUI 不卡顿、按钮状态正确；相关用例通过 | 代码已完成，待 GPU 实机验证：错误停止改由后台回收（`stopPlaybackSession` 经 `takeDrain` 与 reaper，`src/gui/workstation_canvas.cpp:1208-1224`）；EOF 按钮复位（`playbackUiPlaying`，`tests/test_gui_workstation.cpp:661-668`）；VSR/NVOFA 构建失败保留旧挡位、TrueHDR/RIFE 构建失败为严重错误（`adoptBuild`，`src/core/playback_pipeline.cpp:545`）。残留后续：设备切换时 `PreviewViewport::adoptDevice`（`src/gui/preview_viewport.cpp:462-476`）仍在 GUI 线程最长等 1 秒，属 GPU 相关，待实机定方案 |
| T-1 | WebUI 四套配色定稿（graphite 默认、cinema、daylight、midnight；`webui/app.css` 颜色令牌与 `webui/index.html` 顶栏选择器）；按所选配色同步 Win32 GUI 的取色与布局 | 负责人选定配色；Win32 GUI 以同一令牌取色，并经截图与 WebUI 对齐 | 暂缓（负责人决定，记作 TODO） |
