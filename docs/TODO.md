# CineRTX 开放工作

本文件列出当前可继续推进的事项。长期规范以 [SPEC.md](SPEC.md) 为准；Phase 14 施工入口与门禁快照见 [当前施工基线](phase14/05_CineRTX_Phase14_当前施工基线与动态验收清单.md)，分波次方案见 [04 号施工总方案](phase14/04_全栈架构根治、专项核验裁决与分波次施工总方案.md)。

## 文档规则

- 本文只列未完成事项；完成后删除条目，不保留流水账。
- 状态取值：待开始、进行中、阻塞、待决策；每项写明完成条件。
- 数值门禁以 CMake/CI 配置为准，本文不复制数值。
- 失败根因与专家否决记入 [ISSUES.md](ISSUES.md)；长期规约变更同步更新 [SPEC.md](SPEC.md)。
- 合并或调整参数、API、依赖、构建配置或长期架构规则时，同步更新 [SPEC.md](SPEC.md) 与对应接口文档。
- 提交仅在项目负责人授权后于本地执行；不推送，不打 tag。

## i18n 交接

| 工作 | 状态 | 入场文件与完成条件 |
|---|---|---|
| I-1 CLI 与 Win32 接入共享词表 | 已提交（`5a97b2d`），待工程验证 | `include/rtx/i18n.h`、`locales/*.json`、`src/cli/`、`src/gui/`；构建并验证语言切换、help、错误和动态状态 |
| I-5 本项目补入 13 个 `draft` 键（播放器 8 键：`PlayerOpenInEncoder`、`PlayerVsrScale`、`PlayerInterp`、`PlayerInterpFactor`、`PlayerOptOff`、`PlayerOptOn`、`PlayerOptNvofa`、`PlayerOptRife`；WebUI 主题 5 键：`WuiThemeLabel`、`WuiThemeCinema`、`WuiThemeGraphite`、`WuiThemeDaylight`、`WuiThemeMidnight`），18 语种同名键齐全；负责人豁免审校（三端可用即可） | 键集齐全（已满足）；`cmake/PackageRelease.cmake` 的 draft 阻断是否保留由负责人发布前决定 | 待负责人决定 |
| I-4 运行期接入其余 16 个语种 | 待开始 | `cmake/ValidateLocales.cmake` 与 `cmake/GenerateI18n.cmake` 目前只读取 `en-US`、`zh-CN`；扩展到 18 语种后，按 [Phase 14 i18n 接口契约](phase14/06_CineRTX_Phase14_i18n_接口契约与工程师交接.md) 验证 CMake 配置/生成、占位符边界、CLI/Win32 切换、schema 导出和 WebUI 接线；发布打包由状态门禁检查译文状态 |

## Phase 14 代码工作

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| P-0 | Wave 0 基线实证：复现“双视频转码第 1 个任务落入 60 NVOFA”的代码路径（`rtx_gui.cpp`、`job_queue.cpp`、`hw_transcode_stages.cpp` 埋点）；交付宏与回退路径白名单 | 04 号 §4.1 Wave 0 门禁全部 PASS 并登记 | 待开始 |
| P-1 | 任意画幅预览：共享预览环改为方形包络并写入有效矩形元数据；删除 `derivePreviewDimensions`（`src/gui/workstation_canvas.h:464`，调用 `src/gui/workstation_canvas.cpp:1263`）与 960×540 常量（执行时复核位置） | 横、竖、方、超宽输入无裁切、零重建；自动化与指定硬件记录齐全 | 待开始 |
| P-2 | 多任务隔离与并发：入队冻结 Profile；取消 `syncActivePendingJobs` 隐式广播，明确编辑目标与显式批量应用（`src/gui/rtx_gui.cpp:360`；入队快照已存在）；VRAM 与 NVENC 双门控并发池 | 两个参数不同的任务并发互不串扰；门控有用例 | 待开始 |
| P-3 | 播放链接入超分、HDR 与插帧，三端共用同一参数包（SPEC §3.3、§5.2）。剩余缺陷与增强见 P-3g、P-3o、P-3p 至 P-3r、P-3c、P-3h、P-3i、P-3j、P-3n、P-13 | 三端挡位切换生效且不冻结、不崩溃；SDR 与 HDR 标记正确 | 进行中 |
| P-3b | 目标帧率自动挡位（SPEC §3.3 自动模式）：唯一自动指标 `player_target_fps`（默认 60）。旧版代码已接入，但与新规约不符，由 P-3p 重写：起始插帧（当前恒为 NVOFA）、1600 高源起始档（当前关闭）、降档动作（缺 RIFE→NVOFA 动作）。播放中变更的同步重建见 P-3r | 经 P-3p 重写后：(1) 720p 与 1080p 样本达到目标帧率或日志说明无法达到；(2) 负责人 Win32 实测自动模式 | 待 P-3p 重写后实测 |
| P-3o | 自动模式下超分与插帧下拉框显示实际生效挡位（负责人 Q5 A；当前 `workstation_canvas.cpp` ~817–824 仍显示 Off） | 下拉框与引擎实际生效挡位一致；Win32 实测 | 待开始 |
| P-3p | 自动模式起始与降档器重写（SPEC §3.3 自动模式，负责人 Q1、Q7）：(1) 超分门槛：源高度低于 1944 一律启用，`playerStartVsrRung` 无满足档时取档 4（当前返回关闭）；(2) 起始插帧 RIFE 优先，模型不可用时 NVOFA（当前恒为 NVOFA，`playback_enhance.cpp` ~101–122）；(3) 降档器动作 (a)(b)(c)，(a) 为一次性 RIFE→NVOFA 并恢复起始档（当前无 RIFE 动作）；(4) 变更统一经同步重建（P-3r）；(5) `playback_enhance.h`、`playback_enhance.cpp`、`tests/test_playback_session.cpp` 同步更新 | `--filter playback` 覆盖 1600 高源、起始 RIFE、动作顺序与停止条件，全部 PASS | 待开始 |
| P-3q | 缺陷（负责人新发现）：自动模式下暂停后重新播放大概率冻结且无法恢复 | 先取证并登记 ISSUES.md（复现步骤、日志、根因）；修复后 Win32 实测暂停/恢复多次无冻结 | 待开始（调查） |
| P-3r | 同步重建覆盖全部挡位（SPEC §3.3 同步规则，负责人 B4）：非 TrueHDR 的超分与插帧挡位变更当前异步（`src/core/playback_pipeline.cpp` ~210–297、~384–404），改为暂停→同步重建→恢复；界面线程只投递请求，不等待 | 变更期间播放暂停、重建完成后恢复；界面线程不等待；`--filter playback` 与 `--filter gui` 通过；Win32 切换不冻结 | 待开始 |
| P-3c | WebUI 播放改造：移除 VSR 与 TrueHDR 挡位及其后端参数，仅保留插帧（SPEC §5.2；Chrome 负责 VSR 与 TrueHDR）；`webui/server.py` `player_command` 当前发送全部挡位（含 `targetFps` 默认 60），WebUI 误入自动挡位，须一并修正；画面改由 Chrome `<video>` 播放（设计：插帧结果落盘后经 `/api/media` 提供，或其他流式方案，待定） | 设计经审阅；WebUI 不再含 VSR/HDR 逻辑且默认不进入自动挡位；Chrome 中插帧结果可播放 | 待设计 |
| P-3d | RIFE 默认引擎按源画幅比例选择（SPEC §3.3）：共享分桶 `include/rtx/rife_bucket.h`；`resolveDefaultRifeEnginePath(explicit, w, h)` 按真实源尺寸选择；转码与播放在运行时传入源尺寸；profile 层仅记 `rife_engine_auto` | 构建与 `param_schema`/`rife`/`gui`/`i18n`/`transcode` 用例通过；竖源文件名用例已加；Win32 或 CLI 竖源实播待测 | 代码完成，待实播 |
| P-3e | 低优先级：在 HDR（PQ）源上使用 TrueHDR（负责人 R4-3：未复现，暂不关注）；样本 `.vs\hdr_sample.mp4` | 复现后立项 | 待开始（低优先级） |
| P-3g | 缺陷（负责人新发现）：自动模式下 `player_peak_nits` 应由显示器检测（DXGI 输出描述）；检测失败默认 1000（SPEC §3.3） | 有显示器数值时采用实测值；失败回退 1000 并记录日志；两路径有用例 | 待开始 |
| P-3h | 画面块状感（ISSUE-027）：无超分原始分辨率 HDR 呈块状，仅 4x 超分勉强正常。范围：启动声明 Per-Monitor DPI Aware V2（清单或 `SetProcessDpiAwarenessContext`）；记录交换链尺寸、呈现帧尺寸与 DPI；据日志决定采样路径修改 | 日志证实 3840×2160 画布取物理像素；负责人 Win32 实测原始分辨率 HDR 无明显块状 | 待开始 |
| P-3i | 10 位源插帧：仅 8 位 NV12 源可插帧，10 位（P010）源显示为未接入（SPEC §3.3；样本 `.vs\hdr_sample.mp4`）。负责人决断（B1 A）：实现 10 位 NVOFA/RIFE 插帧，不加界面提示；删除 `interp_capable_` 临时门控（`include/rtx/playback_pipeline.h:114`，`src/core/playback_pipeline.cpp:109, 215`）及状态文本“10-bit source: interpolation not applied”（`src/core/playback_pipeline.cpp:331`，违反 SPEC 不设界面提示）（ISSUE-028） | `.vs\hdr_sample.mp4` 插帧生效且 `measuredFps` 随倍率提升；门控已删除 | 待开始 |
| P-3j | 播放链并发与预热残留（ISSUE-026 (a)–(d)）：(a) `lastError(nullptr)` 全局读取的并发安全；(b) 后台 `create` 与旧桥接体 `remaster` 并发（`remaster_mutex`，`bridge_exports.cpp:60`）；(c) `retired_bridge_` 在视频线程释放的一次停顿；(d) NVOFA 首次 `interpolateNv12` 惰性初始化造成首次卡顿（`bridge_exports.cpp:742-746`） | (a)(b) 有并发用例或证明；(c)(d) 首次插帧与切换无可见停顿（预热或后台释放） | 待开始 |
| P-3n | 转码路径预览借出保活（ISSUE-030 残留①）：`borrowPreviewSlot` 未加锁读取裸 `preview_bridge_`（`src/core/ngx_remaster.cpp` ~172），`installTranscodeBorrow` 传空保活句柄（`src/gui/workstation_canvas.cpp` ~1172），同一窗口仍在；需将 `retainPreview` 接入转码借出并加锁 | 转码借出路径保活并有用例；转码预览切换 VSR 与 TrueHDR 不崩溃 | 待开始 |
| P-4 | NVOFA Shot-GOP：接线既有 `ShotGroupSegmenter`（`src/core/hw_transcode_internal.h:242`；`evaluateShot` 当前仅测试调用）；temporal hints 组内启用，组首/Seek/断流/几何变化后禁用；爆闪与黑场保护；RIFE 保持 0 修改 | 夹具验证跨镜调用、组首帧 hints 与 VSR 状态复位 | 待开始 |
| P-5 | VSR/FG 拓扑：移除 `use_fg_first = true` 硬编码（`src/core/hw_transcode_stages.cpp:186`），拓扑与执行 DAG 一致 | 两种顺序均可执行，UI 显示实际执行顺序 | 待开始 |
| P-6 | Win32 组件层：UiNode 两阶段换行；D2D/DWrite 经 `sys_dynload` 动态加载（`include/rtx/sys_dynload.h:255`） | 多语言、多 DPI、窄窗口下换行、裁切与重叠记录 | 待开始 |
| P-9 | phase14 外部审计 07/09 的真缺陷整改（T-004 核实：0 FALSE、0 NOT-FOUND）：C07-01 与 C09-44 未转义引号（`hw_transcode.cpp:117,134-141`）；C07-02 非 ASCII 逐字节转义（`hw_transcode.cpp:115-123`）；C07-04 `HwTranscodeReport::toJson()` 无测试；C07-07 WebUI 1001× 偏差（`webui/app.js:1579,1593`）；C07-10 C++ session-stdio `done` 与队列 `completed` 不一致；C09-34 `clock_state` 只写；C09-35 render-graph 音频被丢弃；C09-36 VRAM 档位只打日志；C09-37 `verbose`、`null_sink`、`cpu_preset` 空操作；C09-42 trace 设施已删除（`RTX_TRACE`、`nv_trace.h`，已完成）；C09-65 FPS 空分支与破坏性 `jsonText()`；C09-72 Linux CI 无法链接；C09-73 AuditSloc/AuditTypes 跳过 `.cu/.ptx/.hlsl`。C09-62 归 P-5，C09-63 归 P-1 | 上述缺陷修复并有用例；审计引用行号按现行源码更新（C07-05、C07-06、C07-07 引用已失效）；未决项按 grill-me 决断执行 | 待开始 |
| P-10 | phase14 审计死代码与重复实现（低优先级）：内部死代码（审计判定为真）直接删除；`include/rtx` 公开声明与已安装接口按负责人决断处理（见 grill-me）；统一类项（C07-03/05/06/09/11/14/15/16；C09-13–15/18/45–61/66–71；C09-60/69 CMake RIFE 暂存列表仍为旧名） | 构建与 `--filter` 全量用例通过；删除项有引用检索证明无调用方 | 待开始（低优先级） |
| P-11 | 清理全部 Linux 代码与 CMake（E4 B）：删除 Linux 专用源码、CMake 分支与 CI 作业；仅保留 Windows 构建 | 仓库内无 Linux 分支与作业；Windows 构建与 `--filter` 用例通过 | 待开始 |
| P-12 | 作业队列满的原因与时机调查（E5 C）：定位队列满的触发路径与时机，再决定修复 | 调查结论记入 ISSUES.md；修复或保留由负责人决断 | 待开始（调查） |
| P-13 | 管线卡片编辑器（设计，待负责人审阅）：以卡片展示渲染顺序（如 源输入→RTX VSR→FG→RTX TrueHDR→显示），拖动卡片即时生效预览；未来新增神经渲染节点仅需增加一张卡片（如 DLSS NR，仅为示例，不代表真实管线）。依赖 P-5（两种顺序可执行）与 G-5（类型预算余量）；拖动仅在该顺序通过 Pipeline Plan 验证后开放（SPEC §3.4） | 设计文档经负责人审阅后施工；施工后拖动即时预览且 UI 显示实际执行顺序 | 待设计 |
| P-14 | 日志与 trace 系统死代码核查（E3 与补充要求）：项目用 DebugView，核查是否落盘；若为死代码则清除 | 引用检索证明无调用方后删除；`--filter` 全量通过 | 待开始（核查） |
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
| G-4 | RIFE GPU 用例复核：`rife_four_phase_monotonic_progression`（`tests/test_rife.cpp:469`）、`rife_fp16_roundtrip_and_cache_progression`（`tests/test_rife.cpp:731`）在全量 ctest 中失败；单独复跑各 2 次均通过。对照 `docs/HISTORY_SUMMARY.md` 的 P11「11.2-R 治理事故」「11.4 与 11.4-F」历史记录判定是否为 GPU 状态抖动，并在基线构建上取证 | 两项用例的全量与单项结果、基线对照均有记录 | 进行中：全量 164/165（仅 `rife_fp16_roundtrip_and_cache_progression` 失败）；单项复跑 2 次：1 次通过、1 次失败（`tests/test_rife.cpp:731`）；RIFE 源码零改动，失败与本次改动无关 |
| G-5 | 类型预算压缩（Q1 A）：`cmake/AuditTypes.cmake` 上限 35 已满，既有类型按职责合并或删除，腾出余量后才允许新增类型 | 新增类型前预算有余量；`cmake -P cmake/AuditTypes.cmake` 通过 | 进行中：Phase 15 已合并 1 对 CUDA 驱动入口表（35→34/35）；文档验收目标 ≤32 仍差 2，逐类型裁决见 Phase 15 Wave 5 报告；门禁当前通过 |
| G-6 | 引入 nvcc 评估（对应 doc 21 D5）：评估 `enable_language(CUDA)` 或 `CUDAToolkit` + `add_custom_command` 调用 `nvcc -ptx`，判断是否使 CMake 更规范；比较 nvcc 产出 PTX 与手写 PTX 的运行性能（如 `-O3`、`--use_fast_math`、`-arch`），判断是否存在 NVIDIA 专有优化 | 书面对比：构建方案改动、同一内核两种 PTX 的 SASS 与实测耗时；或记录不采用的结论 | 待开始（本机缺 CUDA Toolkit 与 NVRTC，需先安装） |
| G-7 | 光流杂色块根因复盘：待本轮返工（doc 21 R0–R7，含 R3 删除死副本）全部结束后，复盘根因。若证明是工程师改坏 PTX 或内核，评估引入 nvcc 后能否在编译期拦截（如 `.cu` 作唯一源、构建期生成 PTX 而非手改、编译期检查签名与参数个数）；结论与 G-6 相关 | 复盘报告落盘，写明根因证据（提交、行号、复现步骤）；编译期拦截方案的可行性结论已记录（含采纳与否） | 待开始（依赖 doc 21 R0–R7 全部完成） |
| H-1 | Phase 14 收尾审计（监督者执行，不分派工程师）：统计 Core Engine SLOC 与类型数，对照 SPEC §4.2 预算（`cmake/AuditTypes.cmake` 35 类型上限）；定位 ISSUE-031 所述膨胀来源并清理无用代码与重复实现 | SLOC 与类型数有实测数字并对照预算；膨胀来源已列出并处理或记录不处理理由；全量测试仍为 0 失败 | 已完成：类型 34/35（AuditTypes 配置输出），Core Engine SLOC 近似 16.7k / 23000（`include`+`src/core`+`src/io`+`src/cli`，去空行与注释；与 doc 12 的 15420 口径不同，待统一）；全量 191 运行 / 0 失败。ISSUE-031 所述"膨胀"未超预算，未发现需清理项，留待按行为死代码扫描 |
| H-2 | 推送前整理历史（监督者执行）：基于 `main@8df421fe` 生成 Phase 14 干净提交，首选单一提交；禁止保留 30–40 个中间提交 | `origin/main` 新增提交数为 1（或经负责人同意的少量拆分）；提交后工作树干净；`wip/debug-artifacts` 保留，删除与否待负责人决定 | 待开始（依赖 H-1 完成与负责人确认推送） |
| H-3 | P010 光流 warp 作为特殊思路参考版本保留（负责人采纳）：在 doc 22 或 TODO 记录 65 分评价、已知问题（局部液化、液滴感、灰/饱和度下降在 main 同样存在）及算法思路参考 | 文档落盘，含主观评分与基线对比结论；无代码改动 | 已完成：记入 doc 22 §8 |

## 规约与文档落地

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| D-1 | 登记 `webui/server.py`（Python）的运行时依赖与授权规则，写入 `webui/README.md` | 依赖与授权规则可检索 | 待开始 |
| D-3 | WebUI 迁移为单一 C++ 可执行体（HTTP/SSE 内嵌）：`webui/server.py` 不在脚本白名单内（SPEC §2.1），须立项迁移；完成后移除 `webui/server.py` 与 Python 依赖 | 立项文档经审阅；迁移验收通过；`webui/server.py` 已删除 | 待立项 |

## 待决策功能

| ID | 任务 | 完成条件 | 状态 |
|---|---|---|---|
| F-1 | Windows 文件关联（`.mp4` 打开方式）：`CineRTX.exe <文件>` 已直接进入播放器工作区（`src/gui/rtx_gui.cpp` 的 `wWinMain`）；注册表登记未实现（仓库内无 `Applications`、`SupportedTypes` 写入）。Windows 禁止程序静默设置默认应用，注册后仅出现在“打开方式”列表，默认值须用户在系统设置中选择 | 方案确定后实现，并验证“打开方式”列表与播放器入场；视频出帧需另行确认 | 待决策（负责人后续处理） |
| F-2 | 错误停止路径不得在 GUI 线程同步等待 GPU 空闲（负责人 Q10 A）：`waitForGpuIdle(1000)` 移出 GUI 线程（`src/gui/rtx_gui.cpp`）；EOF 时播放按钮恢复为播放态（负责人 Q11 A）；TrueHDR 与 RIFE 构建失败为严重错误，VSR 与 NVOFA 失败保留旧挡位并报告（负责人 Q8 A，SPEC §3.3） | 错误停止与 EOF 实测 GUI 不卡顿、按钮状态正确；相关用例通过 | 已决策，待施工 |
| T-1 | WebUI 四套配色定稿（graphite 默认、cinema、daylight、midnight；`webui/app.css` 颜色令牌与 `webui/index.html` 顶栏选择器）；按所选配色同步 Win32 GUI 的取色与布局 | 负责人选定配色；Win32 GUI 以同一令牌取色，并经截图与 WebUI 对齐 | 暂缓（负责人决定，记作 TODO） |
