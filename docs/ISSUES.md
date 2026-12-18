# CineRTX 系统性问题与改进记录

本文保留会重复影响工程质量的根因，避免记录局部修补流水账、易变数字、机器路径、个人信息或对话原话。当前规范见 [docs/SPEC.md](SPEC.md)。

## ISSUE-001 隐私扫描覆盖不完整

- **root cause**：扫描规则只覆盖部分文件形态或转义写法，敏感路径可能藏在文档、脚本和代码块中。
- **impact**：公开文件可能泄露开发环境信息。
- **response**：所有跟踪资产都由隐私门禁扫描；新增表达形式时同步补齐覆盖和例证。

## ISSUE-002 表面验证被误当作真实闭环

- **root cause**：mock、合成输出、日志和单条成功样本未能证明真实算子、设备和用户路径工作。
- **impact**：实现缺口可能被误报为功能完成，直到生产路径才暴露。
- **response**：报告分开列出静态核对、自动化结果和硬件实测；测试必须触达目标实现与失败条件。

## ISSUE-003 交付物与基线边界混乱

- **root cause**：生成物进入源码树、交接只存在于临时对话，或用旧快照覆盖当前工作。
- **impact**：产生不可复现工件、丢失协作信息或覆盖未提交变更。
- **response**：构建产物留在构建目录；开始任务先检查 Git 状态；跨角色要求写入受控文档。

## ISSUE-004 路径、忽略规则和资产改动缺少依据

- **root cause**：通过额外 `.gitignore` 规则遮住生成垃圾，或未核查用途便移动、恢复、删除工具链与资产。
- **impact**：工作区问题被隐藏，或已支持的构建能力被意外移除。
- **response**：先确认资产用途和门禁扫描范围，只修复来源；调整支持矩阵须提供当前构建与 CI 证据。

## ISSUE-005 TensorRT 资源计划与模型构建脱节

- **root cause**：profile 尺寸与实际输入不符，或手动注入生成模型掩盖自动构建链断裂。
- **impact**：显存与性能行为不可预测，干净环境无法复现。
- **response**：profile 约束跟随真实输入；模型产物由声明的构建流程生成，并在干净环境验证。

## ISSUE-006 复杂度指标与许可证边界被绕开

- **root cause**：用无效包装、删注释或静态链接专有库达成表面目标。
- **impact**：维护成本和许可风险同时上升，审计结果失去意义。
- **response**：保留源码真实语义，按类型、SLOC、SPDX 和导入门禁检查，不以改扫描范围代替修复。

## ISSUE-007 媒体几何与像素语义测试覆盖不足

- **root cause**：测试只覆盖单一尺寸或字段映射，没有覆盖真实 pitch、有效区域、色彩和时序组合。
- **impact**：旋转画面、特定尺寸或前后处理组合可能出现越界、错位或无效帧。
- **response**：以显式帧描述符和真实消费者契约设计横竖屏、超宽、方形及边界用例，并补充需要的实机步骤。

## ISSUE-008 Win32 控件尺寸按局部尺寸推导

- **root cause**：布局把编辑区高度当作包含下拉区在内的控件总尺寸。
- **impact**：不同 DPI/系统主题下可能裁切弹出区或阻断参数交互。
- **response**：控件布局依据完整包络尺寸并在目标 DPI/主题下验证真实交互。

## ISSUE-009 不保留基线就整文件覆盖

- **root cause**：用过期工作副本覆盖正在演进的文件，未先比较当前差异和共享状态。
- **impact**：无关改动被删除，回归来源难以追溯。
- **response**：修改前核对状态与差异；优先按小范围补丁集成，并复查目标文件的最终差异。

## ISSUE-010 专家修正结论未同步到施工方案

- **meta_type**：裁决未落地
- **phase**：Phase 14
- **summary**：03 号外部评审修正了 02 号报告的 5 项结论，但 04 号施工方案仍保留被修正的条目（如拔除 `RTX_EMBEDDED_SHIM`、新建 Shot-GOP 分组器）。
- **impact**：Wave 0 若按 04 号编码，可能误删保留宏，或重复实现已存在的分组器。
- **root_cause**：评审结论发布后未回写施工方案，Wave 0 的“与评审对齐”前置步骤未执行。
- **solutions_tried**：04 号已按 03 号 §0.2 修订（宏保留、`ShotGroupSegmenter` 复用、temporal hints 组级启用、`activeSyncIds` 编辑语义、`physical_pitch_bytes` 与分配容量对齐）。状态：已解决。

## ISSUE-011 规范权威层级与草案状态不一致

- **meta_type**：规范治理
- **phase**：全项目
- **summary**：SPEC 自称草案却列为第二权威层级；门禁数值来源与阈值审批人在 §2、§4.2、§6 之间相互矛盾。
- **impact**：读者无法判定哪些规约生效，门禁阈值的变更路径不明确。
- **root_cause**：状态声明、权威顺序与门禁章节分别撰写，缺少交叉校对。
- **solutions_tried**：SPEC §2、§4.2、§6 已补生效条件，统一数值来源为配置、审批人为项目负责人；SPEC 已批准为 1.0（2026-11-29）；决策记录位置按 AGENTS.md 确定为 SPEC。状态：已解决。

## ISSUE-012 CI 硬编码 ABI 版本号

- **meta_type**：门禁漂移
- **phase**：Phase 13–14
- **summary**：CI 冒烟校验接受的 ABI 版本集合与头文件中的版本常量不一致。
- **impact**：CI 冒烟校验按静态比对预计失败（待 CI 实跑确认）。
- **root_cause**：版本数字写入 CI 配置，ABI 升级时未同步更新。
- **solutions_tried**：SPEC §5.1 已规定 CI 与测试读取头文件常量；`ci.yml` 三处作业已改为读取头文件常量，待 CI 实跑确认（TODO G-1）。状态：代码已修复，待验证。

## ISSUE-013 隐私审计漏报且行号错位

- **meta_type**：门禁缺陷
- **phase**：Phase 14
- **summary**：`AuditPrivacy` 每个文件仅报 1 处，且行号与真实 URL 行不符（02 号报 129 行，URL 实际位于 216/220/221/224 行；04 号报 154 行，URL 实际位于 253/254/255/257 行）；另有 1 处 `workspace_resource` 链接不在审计规则内。
- **impact**：PASS 不能证明无云盘泄露，隐私门禁结论不可单独采信。
- **root_cause**：待定位。报告行号与物理行不一致，匹配覆盖不足；原因未确定（TODO G-2）。
- **solutions_tried**：人工脱敏为 `[REDACTED_ID]`；PowerShell 独立扫描 540 个跟踪文件（云盘 URL 含 `workspace_resource://`、用户路径、文件 URI、局域网 IP、邮箱、密钥）结果 0 残留；SPEC §6 规定提交前须独立扫描。

## ISSUE-014 脚本约定未落入规约

- **meta_type**：规约来源
- **phase**：全项目
- **summary**：项目负责人记得存在“除 `build.bat` 外不再有任何脚本文件”的约定。AGENTS.md（仅有“仅执行经请求、经验证且在范围内的脚本”）、SPEC、TODO、ISSUES 与 phase 文档中均未找到该条文。受跟踪的脚本类文件另有 `webui/app.js`、`webui/server.py` 与 17 个 `cmake/*.cmake`；`docs/HISTORY_SUMMARY.md` 的 P9.1「封板后再次 P0」与 P12「四波次」记录 `tools/` 脚本目录已由原生 CMake 取代。
- **impact**：WebUI 迁移的动因无法在文档中核对；若按字面执行，现有 WebUI 与 CMake 模块都属于例外。
- **root_cause**：约定未形成书面规约。
- **solutions_tried**：项目负责人确认白名单（`build.bat`、`cmake/*.cmake`、`webui/app.js`），登记于 SPEC §2.1；`webui/server.py` 不在白名单内，随 WebUI 迁移移除（TODO D-3）。状态：已解决。

## ISSUE-015 引擎 schema 不可用时界面暴露键名，启动不校验

- **meta_type**：缺陷（启动期契约缺失）
- **phase**：Phase 14
- **summary**：`server.py` 启动时不校验引擎 `--schema-json`；引擎路径错误时服务照常启动，浏览器 `/api/schema` 返回 502，界面残留未翻译键名（如 `WuiNavEncoder`），标签页标题显示 `AppTitle`。
- **impact**：错误配置只在浏览器中暴露，且呈现为不可读的键名界面。
- **root_cause**：删除静态中文回退后词表完全依赖 schema，但 schema 未作为启动前置条件校验；`applyI18n` 在词表加载前即执行。
- **solutions_tried**：服务端启动时校验 schema（缺失或无效则 `FATAL` 退出，码 2，已用不可用引擎验证）；浏览器端 `schema-ready` 门控前界面主体保持隐藏，`applyI18n` 在词表为空时不写入 DOM 与标题；失败态仅显示横幅（已用路由注入 502 验证）。状态：已修复。

## ISSUE-016 播放器只做原始播放，超分读数与按钮语义失真

- **meta_type**：用户否决
- **phase**：Phase 14
- **summary**：单文件启动进入播放器后仅原始解码播放，未见超分、HDR、插帧。播放区 OSD 显示“RTX VSR 2.6667x -> 1708 x 960”，该读数由视口几何推导，播放链并未启用 VSR；底部“导出到转码器”按钮在播放器中复用 NLE 导出，时间线为空时无任何响应；播放器仅有前后帧、播放/暂停与一个含义不明的按钮。
- **impact**：用户会把原始播放误认为增强输出；按钮无法被理解，控制项不足以作为播放器使用。
- **root_cause**：播放路径与转码预览路径分离，P-3 尚未完成（`createHeadlessPreviewSink` 固定 `vsr_quality=0`、`enable_truehdr=0`，`playback_pack` 不做 VSR/ITM，`MediaPlaybackSession` 无插帧）；OSD 由 `computeViewportVsrTarget` 的几何结果驱动，未读取实际 VSR 状态；播放器按钮复用了 NLE 导出分派。
- **solutions_tried**：播放器隐藏 VSR OSD；按钮改为“在编码器中打开”（停止播放、载入当前文件、切换至转码器，不自动入队）；补充时间码（`当前 / 总时长`）、全屏按钮与左右方向键逐帧。超分、HDR、插帧接入列为 TODO P-3（待决策）。状态：部分修复，P-3 待决策。

## ISSUE-017 播放器显示随鼠标移动的绿色分割线

- **meta_type**：用户否决
- **phase**：Phase 14
- **summary**：播放器画面中出现 NVIDIA 绿色竖线并随鼠标移动，即转码预览的 A/B 分割线被带入播放器。
- **impact**：播放画面被无关线条干扰，与“单画面监看”的产品边界不符（SPEC §3.1）。
- **root_cause**：视口把所有鼠标消息转发为分割更新，`WM_MOUSEMOVE` 无按键也写入分割比；播放器沿用转码器默认的 0.5 分割比。
- **solutions_tried**：非转码器工作区忽略分割拖动，并将分割比置 0；转码器保留原有行为。已用像素扫描验证：播放器视口在鼠标扫过时无连续绿色竖线。状态：已修复。

## ISSUE-018 WebUI 深绿配色陈旧

- **meta_type**：用户否决（视觉方向）
- **phase**：Phase 14
- **summary**：负责人认为深绿界面“像千禧年前的产物”，要求先出多套配色，经主题下拉快速切换对齐。
- **impact**：视觉方向未定；需要可比较的候选，并保留与 Win32 GUI 的对齐路径。
- **root_cause**：颜色与辉光在 `app.css` 中硬编码，缺少主题机制。
- **solutions_tried**：颜色令牌化并提供四套 `:root[data-theme]` 配色；去除绿色辉光硬编码；顶栏新增主题选择器，本地存储记忆选择。状态：候选已就绪，待负责人选定（TODO T-1）。

## ISSUE-019 颜色函数语法不一致导致选中态静默失效

- **meta_type**：缺陷（自引入，已自修复）
- **phase**：Phase 14
- **summary**：令牌 `--accent-rgb` 以逗号分隔，而 `rgb(var(--accent-rgb) / 0.2)` 要求空格分隔分量；非法声明被浏览器静默丢弃，选中卡片边框回退为文字色，强调底色消失，且无报错。
- **impact**：切换主题后选中态颜色错误，肉眼易被忽视。
- **root_cause**：令牌取值格式与现代 `rgb()` 斜杠语法不一致，未经逐主题计算样式核验。
- **solutions_tried**：四套配色的 `--accent-rgb` 统一改为空格分隔；逐主题读取计算样式，确认选中卡片边框与底色为强调色的 0.2 与 0.04 透明度。状态：已修复。

## ISSUE-020 播放器停止时 0xC0000005 访问冲突

- **meta_type**：缺陷（P-3 引入，已修复）
- **phase**：P-3
- **summary**：重复播放后停止会话时进程以 0xC0000005 退出。
- **impact**：播放器停止或切换源即崩溃，GPU 资源未释放。
- **root_cause**：`ensureCudaContext` 在调用线程已有当前上下文时直接返回，桥接层未持有 primary context 的引用；外层 shim 守卫随后释放了上下文，导致销毁时访问已失效的上下文。元根因：上下文所有权由调用方持有，桥接层须自持引用。
- **solutions_tried**：`ensureCudaContext` 无论是否已有当前上下文都保留 primary context 引用。CLI 连续 `--play` 退出码均为 0。状态：已修复。

## ISSUE-021 增强路径将 SDR 输出误标为 PQ

- **meta_type**：缺陷（P-3 引入，已修复）
- **phase**：P-3
- **summary**：VSR 开启且 TrueHDR 关闭时，SDR 源的输出被标记为 PQ、100 nits。
- **impact**：超分后的 SDR 画面按 PQ 解释，颜色与亮度错误。
- **root_cause**：`PlaybackPipeline` 增强路径固定 `pq=true`，未与非增强路径一致地使用源的传输函数；元根因：输出标记须由实际的传输函数决定，而不是路径分支的默认值。
- **solutions_tried**：输出 PQ 标记改为 `truehdr || source_pq`；CLI 复测 VSR 2x 为 `pq:false, maxNits:100`，TrueHDR on 为 `pq:true, maxNits:1000`。状态：已修复。

## ISSUE-022 暂停后拖动进度条 GUI 无响应，VSR 下偶发 seek 丢失

- **meta_type**：缺陷（P-3 引入，已修复）
- **phase**：P-3a
- **summary**：暂停后拖动进度条，GUI 无响应；开启 VSR 2x 时偶发 seek 请求超时。
- **impact**：播放中拖动正常，暂停后拖动即挂死。
- **root_cause**：`fillQueue` 在音频队列满时以仅看大小的谓词阻塞于 `audio_queue_space.wait`。暂停若发生在该等待期间，无人唤醒：`audioLoop` 暂停时不消费队列。pending seek 未到达 `videoLoop`，`dispatchControlRequest` 10 s 超时。此前的 `consumer_paused` 检查只在等待前执行一次。元根因：阻塞等待须同时监听控制状态变化，不能只监听数据条件。
- **solutions_tried**：`fillQueue` 的等待改为循环：队列满时在 `ctl_mutex` 下重读 `ctl_state`，暂停则退出，否则 `wait_for(10 ms)`。两把锁不嵌套。暂停时跳过音频等待。实测 VSR 2x 三次：`hungPlaying=False`、`hungAfterSeek=False`，`rtx_tests --filter playback` 13/13。状态：已修复。

## ISSUE-023 VSR 计算超过帧间隔时画面冻结

- **meta_type**：缺陷（P-3 引入，已修复；动态降档待 P-3b）
- **phase**：P-3a
- **summary**：开启 VSR 任何挡位后画面冻结，仅有声音；开启 TrueHDR 时同样冻结。
- **impact**：增强播放不可用，画面静止而音频继续。
- **root_cause**：音频主时钟超前于每帧解码期限（VSR 2x 单帧耗时大于帧间隔）。`classifyFrameDeadline` 判为 Drop，帧被丢弃；`fillQueue` 受实时音频消耗节奏限制，无法追上，形成丢帧螺旋，呈现端无新帧。元根因：丢弃策略须以呈现连续性为前提，计算不足时的应对是降档，而不是只丢帧。
- **solutions_tried**：`pumpOnce` 的 Drop 分支改为弹出过期帧后呈现当前帧（`presentFront(true)`）；`presentSynth` 同策略（仅当 `synth_queue[1]` 已到期时才丢弃）。VSR 2x 下画面持续运动，VSR 关闭对照一致。HDR 源未验证（缺样本，见 P-3e）。动态降档属 P-3b。状态：已修复（动作连续性），吞吐达标待 P-3b。

## ISSUE-024 插帧与逐帧：插帧路径有效，逐帧不插帧

- **meta_type**：设计缺口（P-3 引入，待设计）
- **phase**：P-3a
- **summary**：负责人观察"光流/RIFE 插帧无效，逐帧按钮无效，视频仍为 24 帧"。
- **impact**：播放中插帧后用户感知无变化，逐帧按钮始终按源帧步进。
- **root_cause**：GUI 实测（RIFE ×2，VSR 关闭）：`presentFront(true)` 调用 208 次，GUI 收到的 `DIAG gui ok` 呈现为 410 次，即显示端确实收到约 2 倍帧；RIFE 场景切换判定仅 6 次（约 3%）回退源帧。插帧管线本身有效。`StepForward` 走 `presentFront(false)`（`playback_session_video.cpp` 约 437 行），按设计不生成插帧，故逐帧按源帧步进，表现为 24 帧。元根因：逐帧语义未随插帧模式定义。
- **solutions_tried**：插帧管线与 GUI 呈现已验证有效（临时日志已删除）。逐帧语义定为 SPEC §3.3「暂停态单步」：`performSeek` 在插帧开启时入队目标源帧的区间插帧（`presentFront(interp_factor > 1u)`，并先 `applyPendingInterpolation`）；`stepForwardFrame` 先呈现已入队插帧，再呈现下一源帧。新增用例 `tests/test_playback_session.cpp` 的插帧单步断言，`rtx_tests --filter playback` 13/13、`--filter gui` 15/15 通过。
  第二轮（OpenCode 只读审查 T-002 后）：(a) 向后单步不再生成插帧（`performSeek(..., allow_interpolation)`，仅 Seek 允许）；(b) 插帧失败不再置 `front_synth_queued`；(c) 单步在源帧栅栏未完成时等待退役，修复末段插帧后单步无效果；(d) 测试改为插帧 ×3 精确截止时刻，并计数断言向后单步 0 次插帧调用，新增 `playback_session_paused_step_waits_for_fence`。`playback` 14/14、`gui` 15/15 通过。审查所称「暂停清空 synth_queue 致丢帧」经代码路径核对不成立（`videoLoop` 暂停分支仅在无请求且非 Playing 时可达，该条件不可达），不作修复。  第三轮（OpenCode T-003 只读复审后，均经代码核对）：(e) 栅栏等待加 5 s 上限，超时经 `ctl_last_error` 报 `Timeout`（原为无限等待）；(f) 完成确认改为取请求时记录的代数，修复新请求在单步途中到达时被误确认的问题；(g) 停止请求后不再呈现帧；(h) 测试在 join 释放线程后再断言，避免断言失败时线程析构终止进程。`playback` 14/14、`gui` 15/15 通过。状态：代码完成，待 Win32 实测。

## ISSUE-025 VSR/HDR 播放视频快于音频并卡顿

- **meta_type**：缺陷（P-3a 引入，已修复，待负责人 Win32 确认）
- **phase**：P-3a
- **summary**：开启 VSR 或 HDR 播放时，视频比音频快，并有明显卡顿；与挡位高低无关。GPU 与显存占用低。
- **impact**：增强播放的音画不同步，与挡位无关地卡顿。
- **root_cause**：NGX 桥接体在首帧时才惰性构建。`PlaybackPipeline::create` 不构建桥接体；首次 `presentFrame` → `applyRequest` 发现请求为脏，调用 `rebuildBridge` → `loader_->create()`（NGX 特征创建约 2.2 s），该耗时在视频线程执行，而 `play()` 已启动音频时钟。结果：视频线程停顿约 2.2 s，丢帧策略连续跳过帧，恢复后以约 24 fps 步进，表现为视频快于音频。该耗时为一次性成本，与挡位无关，故 1.5x/q1 与 4x/q4 表现一致。元根因：启动期的一次性重建须在音频时钟启动前完成，不能留在首帧路径。
- **solutions_tried**：`PlaybackPipeline::create` 末尾调用 `applyRequest()` 预热桥接体。无头复测 `--json`：Off 148 呈现 / 0 丢帧；VSR 1.5x q1 148 / 0；VSR 4x q4 148 / 1；HDR 源 + VSR 1.5x q1 148 / 0，无 2 s 间隙。`rtx_tests --filter playback` 13/13，`--filter gui` 15/15。残留风险：播放中改变 VSR/TrueHDR 形态仍触发同等重建停顿，尚未处理（见 ISSUE-026）。状态：负责人 Win32 实测确认已修复。

## ISSUE-026 播放中切换 VSR/TrueHDR/RIFE 时画面冻结

- **meta_type**：缺陷（P-3a 引入，代码修复完成，待负责人 Win32 实测；Phase 16 A5 已修复 (a)）
- **phase**：P-3a
- **summary**：播放中切换 VSR 挡位、TrueHDR 或 RIFE 时，画面冻结约 2.2 s，音频继续。
- **impact**：播放器必备的运行中切换不可用，违背“切换不卡死”的验收要求。
- **root_cause**：`presentFrame` → `applyRequest` → `rebuildBridge` → `loader_->create()`（NGX 特征创建约 2.2 s）在视频线程同步执行；RIFE 启用走 `ensureRife` → `initRifeEx`，同样同步阻塞。视频线程停顿即画面冻结，音频时钟不停。元根因：可变重建耗时与呈现路径耦合。
- **solutions_tried**：`PlaybackPipeline` 改为后台构建。`startBuild` 以 `std::async` 在工作线程执行 `buildBridge`（含 RIFE 初始化与明文回退）；视频线程只做 `wait_for(0)` 轮询与 `adoptBuild`，在视频线程内替换 `bridge_` 并旧桥接体入 `retired_bridge_`；构建期间旧桥接体继续呈现；构建失败保持旧桥接体且不置脏，避免每帧重试。`create()` 首次构建仍同步完成，保证音频时钟启动前预热完成。`rtx_tests --filter playback` 14/14、`--filter gui` 15/15，CLI 无头 `--player-vsr-scale 2x --player-vsr-quality 2` 74 呈现 / 0 失败，`hdr_sample.mp4` + `2x` 73 呈现 / 0 失败。残留风险：(a) `lastError(nullptr)` 读取全局错误，依赖同一时刻仅一次构建；(b) 工作线程 `create` 与旧桥接体 `remaster` 并发的安全性未在 Win32 验证；(c) 旧桥接体在视频线程释放可能有一次停顿；(d) NVOFA 首次 `interpolateNv12` 惰性初始化仍在视频线程。状态：代码完成，待负责人 Win32 实测（播放中切换 VSR、TrueHDR、RIFE 均不冻结）。Phase 16 A5 更新 (a)：`g_last_bridge_create_error` 读写已加 `g_bridge_error_mutex`，`rtx_ngx_bridge_last_error(nullptr)` 返回每线程副本（`src/shim/ngx_bridge/bridge_exports.cpp:563-568,848-852,864-872`；`cmake/AuditGlobals.cmake:72-73`）。(b) 负责人选加锁策略 A（现有实现方向），待施工；(c) 退役线程见 TODO W-7；(d) `warmBridge` 已覆盖首过，仅剩暂停单步边界。P-3r 现行实现已是同步重建，不再使用 `std::async`。

## ISSUE-027 无超分原始分辨率 + HDR 画面呈块状，需 4x 超分才正常

- **meta_type**：缺陷（Phase 16 更新：DPI 根因已在基线修复并实测证实；待负责人 HDR 主观验收）
- **phase**：P-3a
- **summary**：无 VSR 时原始分辨率 HDR 播放呈块状（像素感）；仅 4x VSR 时勉强正常。负责人怀疑画布分辨率取值为原始 DPI（3840×2160）还是受 Windows 缩放影响后的逻辑像素。
- **impact**：增强关闭时的画质不可接受；画布尺寸与显示尺寸可能不一致。
- **root_cause**（Phase 16 更新）：原结论“进程无 DPI 感知声明”已过时。`SetProcessDpiAwarenessContext(Per-Monitor V2)` 自 `2c9b29d`（Phase 14）已在 `src/gui/rtx_gui.cpp:1421-1424` 于首个窗口创建前调用；A3 在 225% 缩放下 A/B 实测：正常进程交换链 2560×1600（物理像素），强制 unaware 对照为 1138×711（逻辑像素，由 DWM 放大）。同画面亮度梯度能量 2.133 vs 1.754。缩放链路未发现最近邻/逻辑像素残留。转码/WebUI 预览路径的固定 960 包络仍属 TODO P-1 范围；无超分 HDR 的块状感剩余部分待负责人主观验收。
- **solutions_tried**：仅代码勘查，未改动。待办：(1) 在启动时声明 Per-Monitor DPI Aware V2（清单或 `SetProcessDpiAwarenessContext`），使画布取物理像素；(2) 增加日志输出交换链尺寸、呈现帧尺寸与 DPI，在 Win32 上核对 3840×2160 与缩放后的差异；(3) 据日志决定是否还需修改采样路径。状态：待定位，已登记 TODO（P-3h）。

## ISSUE-028 10 位源自动挡位降档目标误计插帧倍率

- **meta_type**：缺陷（P-3b 引入；Phase 16 更新：NVOFA 10 位插帧已在基线生效，门控已删；RIFE 10 位见 TODO W-4）
- **phase**：P-3b
- **summary**：HDR 样本（10 位 PQ，23.97 fps）开启自动挡位（目标 60）时，`interpolated` 为 0，超分被逐级降至 1.5x，画面与帧率无插帧收益。
- **impact**：自动模式在 10 位源上以错误目标降档，浪费超分质量并无法达到目标帧率。
- **root_cause**：`interpolateFrames` 只接受 8 位 NV12（`src/core/playback_pipeline.cpp` ~441–473），10 位 P010 源运行时不插帧；但 `resolvePlayerGears`、`playerGoalFps` 与静态 `interpolationFactor` 仍假定插帧可用，降档目标按倍率 3 计算，实测帧率永远达不到目标。元根因：插帧能力判定只在运行时发生，未进入挡位解析的前置条件。
- **solutions_tried**：`PlaybackPipeline` 新增 `interp_capable_`（`info.bit_depth <= 8`）；`applyRequest` 在 10 位源上将插帧强制为 Off 后再计算 `goal_fps_`；`interpolationFactor` 对 `bit_depth > 8` 返回 1；`publishApplied` 追加“10-bit source: interpolation not applied”。`--filter playback` 17/17（新增 `playback_interpolation_factor_requires_8bit_source`）。无头复测：HDR 自动挡位 VSR 4x 稳定、measuredFps 24.92、interpolated 0；SDR `gemini_generated_video_6eaef4a7.mp4` 自动挡位 NVOFA 仍生效（interpolated 476，measuredFps 71.87）。状态：NVOFA 路径已在基线生效。Phase 16 A2 更新：`interp_capable_` 与状态文本已在 `41344bc`（Phase 15）删除；10 位 NVOFA 实测自动挡 8 s presented 572 / interpolated 378 / failed 0（69.94 fps），手动 ×4 284/213/0（95.70 fps）。RIFE 10 位仍阻塞（NV12 8 位 PTX，需 CUDA Toolkit），见 TODO W-4。

## ISSUE-029 播放中切换 VSR 或插帧后 TrueHDR 效果消失

- **meta_type**：缺陷
- **phase**：P-3k
- **summary**：开启 TrueHDR 后画面有 HDR；此时切换 VSR 挡位或插帧，HDR 效果消失。
- **impact**：播放中切换应保持 HDR（SPEC §3.3 同步契约，D1）。
- **root_cause**：已证实。NGX 每进程仅允许一个存活的 TrueHDR 特征实例（`NGX_D3D12_CREATE_TRUEHDR_EXT` 返回 `0xBAD00003`）。重建在旧桥接仍存活时后台创建新桥接，创建失败后 `buildBridge` 回退为 `enable_truehdr = 0`，HDR（以及 VSR）静默丢失。
- **solutions_tried**：`PlaybackPipeline::applyRequest` 在活动桥接持有 TrueHDR 时先调用 `releaseActiveBridge()` 释放旧桥接，再同步 `startBuild` + `awaitBuild`（SPEC §3.3 同步契约，播放暂停直至新桥接就绪）。验证：`--filter playback` 17/17、`--filter gui` 15/15；`CineRTX.exe --play gemini_generated_video_6eaef4a7.mp4 --player-vsr-scale 2x --player-truehdr on` 运行中切换 VSR 为 Off，输出 `applied: truehdr=true`、`pq=true`、无 note。仅 SDR 源可复测（HDR 源不做 TrueHDR，属设计）。状态：代码完成，待负责人 Win32 实测。
- **residual_risk**：已修复。原先释放后构建路径中，后继构建失败使 `bridge_` 为空，`presentFrame` 返回 `{}` 静默丢帧。现 `adoptBuild` 为：挡位构建失败且桥接体仍在时保留运行中挡位并发布实际生效挡位（gap a）；无可呈现桥接体时任一构建失败记为 `fatal_`（gap b）。默认策略待负责人确认，见 TODO F-2。
- **TrueHDR 不降级（负责人决断）**：`buildBridge` 删除 TrueHDR 失败后的无 TrueHDR 重试；`adoptBuild` 将 TrueHDR 构建失败记为视频线程的粘滞致命错误（`fatal_`），`presentFrame` 返回该错误，`presentFront` 调用 `fail()` 停止播放。`PlaybackPipeline::create` 在首次构建失败时返回 `nullptr`，调用方不进入无增强播放。状态：代码完成，`--filter playback` 17/17、`--filter gui` 15/15 通过。

## ISSUE-030 播放接近末尾时切换 VSR 档位崩溃

- **meta_type**：缺陷（修复 G 已施工，待负责人 Win32 验证；根因为假设 H-R，未在本机无头复现）
- **phase**：P-3b
- **summary**：播放接近末尾时切换 VSR 档位，应用崩溃；`.vs` 下留有 2 个 `.dmp`（负责人报告）。
- **impact**：播放中切换挡位必须不崩溃（SPEC §3.3 同步契约；ISSUE-029 之后的运行中切换为播放器必备功能）。
- **root_cause**（假设 H-R；代码证据充分，dump 与之一致，未在本机无头复现）：两份 dump（`.vs\CineRTX_crash_7956_134406686901544919.dmp`、`.vs\CineRTX.exe.7956.dmp`）均为异常 `0xC0000005`，故障 RVA `0x5183C1` 位于 `nvwgf2umx.dll`（NVIDIA D3D12 用户态驱动）内。故障线程为 GUI 线程 17596：`presentShared` → `waitForGpuIdle` → `gpuCollect` → `releaseComUnknown`。大 dump 中视频线程 3900 阻塞于 `awaitBuild` 条件变量，说明 `releaseActiveBridge` 已完成。栈为启发式扫描（无 UMD 符号、无 `cdb`），帧顺序不可靠；原记录读取地址 `0x53C` 未经核实。机制：`PlaybackPipeline::borrow()` 在锁外调用 `borrowPreview`，返回不带 AddRef 的裸指针；`presentShared` 在自身 AddRef 之前仍使用该资源，窗口含最长 16 ms 的交换链等待。若视频线程在此窗口内销毁桥接，`release_shared_buffer_ring` 释放环资源，GUI 随后访问已释放对象。H-X：CUDA 外部内存销毁与 GUI 在途 GPU 读取无同步，良性（资源存活即可消除）。次要嫌疑：`publish()` 丢弃 `published_bridge_`、非 TrueHDR 路径的 `adoptBuild` 移动 `retired_bridge_`，均可能使借出期间的最后一个桥接引用被释放。H-C：`rife_pack_runtime.cpp` CUDA 主上下文 retain 未释放（弱证据）。EOF 特异性未解释。
- **solutions_tried**：(0) 临时探针（已还原，未提交），`tests/test_playback_session.cpp` 同款 bridge 搭建、`borrowPreview` 后对 ring 资源与设备 AddRef，共 5 组：①对照（GUI 引用先释放）②实验（bridge 先销毁，GUI 引用后释放）③②并设备引用存活 ④40 次 GUI Release 与 `releaseBridge` 并发（64×64、无 NGX）⑤8 次并发，1920×1080→3840×2160、`vsr_quality=2`（NGX VSR 特征存在）。结果：全部 0 崩溃。结论：H-F（retirement 持有 ring 引用跨越 CUDA 拆除）与 H-D（裸并发 Release）单独均不足以复现；崩溃需要 GUI 在途 GPU 工作或接近末尾的特定状态，待 dump 分析或 Win32 实测定位。(1) 将 D3D12 互操作所有权（设备、队列、环、CUDA 上下文）通过 C ABI 句柄与 GUI 的 retirement 条目共享，NGX 特征仍在 `release()` 中同步释放（TrueHDR 单实例约束）；(2) `adoptDevice` 在 `device_.reset` 之前显式释放旧子对象；(3) 停止路径与管线析构先排空 retirement 队列。(1)–(3) 为备选方案（D3D12 所有权句柄化、`adoptDevice` 释放顺序、排空 retirement 队列），未施工。(4) **修复 G（已施工）**：`NgxRemasterBridge::retainPreview` 在 `borrow()` 中、本地 bridge 拷贝仍存活时对 device 与 resource 各 AddRef，返回 `shared_ptr<void>` 保活句柄；句柄只持有 COM 引用，不持有 bridge，以免延迟 TrueHDR 特征释放而触发 `0xBAD00003`。GUI 在 `presentSlotToViewport` / `presentPlaybackFrame` 中持有该句柄至 present 结束。回归：`playback_session_2d_preview_ring_integrity` 增加保活检查（`retainPreview` → `releaseBridge` → AddRef 返回 ≥2 → 释放）。`--filter playback` 17/0、`--filter gui` 15/0 通过。残留：①转码路径（`borrowPreviewSlot`，未加锁、裸 `preview_bridge_`）未保活，`installTranscodeBorrow` 传空句柄，同类窗口仍在，记入 TODO P-3n；②非 Windows 下 `retainPreview` 返回空，借出失败（环为 D3D12 专属，随 P-11 清理）；③GUI 线程若成为桥接最后持有者，桥接析构可能阻塞 GUI，未验证；④`!bridge_` 静默丢帧已修复（见 ISSUE-029 residual_risk；策略待 TODO F-2 确认）。**Win32 复现/确认待负责人实测。**

## ISSUE-031 工程师未遵循 AGENTS.md，代码膨胀，项目健康度低

- **meta_type**：流程缺陷（负责人拒绝）
- **phase**：Phase 14 返工
- **summary**：工程师历经约 10 小时修复，未严格遵循 `AGENTS.md`，产生大量代码膨胀。
- **impact**：项目健康度已显著下降；超出 SPEC §4.2 代码规模与类型预算的风险。
- **root_cause**：待核实。负责人判断为执行时未遵循 AGENTS.md 的最简机制与 KISS 规则；膨胀来源尚未统计。
- **solutions_tried**：负责人决断，Phase 14 收尾改由监督者完成，不再分派工程师（见 SPEC §7）。待办：SLOC 与类型数审计（TODO H-1）。

## ISSUE-032 `gui_job_queue_concurrent_pool_and_vram_retry_gate` 间歇失败（约 62 s）；VRAM 重试路径持队列锁执行任务

- **meta_type**：缺陷（测试时序假设 + 产品锁持有范围，已修复）
- **phase**：Phase 16 返工（W-13）
- **summary**：全量套件中该用例偶发失败，耗时约 62.7 s；断言 `!queue.isWorkerRunning()` 与 `Completed` 失败。
- **impact**：`build.bat` 退出码非 0，阻断验收门禁。
- **root_cause**：(1) 测试 runner 以 `sleep_for(1ms)` 轮询等待第二个 worker 进入。Windows 计时器粒度约 15.6 ms，4000 次轮询实测 62.4 s（`Thread.Sleep(1)` × 4000 = 62,351 ms），与失败耗时吻合；对端窗口短于一个轮询周期时可永远观察不到并发，且主线程在未持 `seen_mutex` 时读取 `seen`。(2) 产品侧：`EncoderJobQueue::workerLoop` 在持有 `mutex_` 的作用域内调用 `runner_`，长时间转码期间阻塞同队列的 `isWorkerRunning`/`snapshot`/入队。基线 `a14991b` 同源码 20+6+10 次未复现，故本机失败为间歇性而非确定性回归。
- **solutions_tried**：(a) 测试改为条件变量事件握手，断言保持不变（`tests/test_gui_workstation.cpp:640-770`）；(b) `src/core/job_queue.cpp:435` 调用 `runner_` 前 `wait_lock.unlock()`。验证：单项 50/50 空闲、20/20 32 忙循环负载；全量 3 次 198/0/1；修复后 15/15。

## ISSUE-033 桥接创建失败的真实原因被替换为“RTX Video SDK 不可用”文案

- **meta_type**：诊断缺陷（错误信息被掩盖）
- **phase**：Phase 16 验收（E2E 转码）
- **summary**：`--resolution fhd` 转 4K 源时，`rtx_ngx_bridge_create` 因 `validConfig` 要求输出不小于输入而返回 `RTX_ERR_INVALID_ARGUMENT`，CLI 却打印 “Reach RTX Video SDK is not available”。
- **impact**：误导定位（本次验收先被误判为 SDK 缺失）；SDK 缺失与参数非法不可区分。
- **root_cause**：`src/shim/ngx_bridge/bridge_exports.cpp` 中，`validConfig` 失败、以及 `interop->create` 失败时仅写 `impl->error`，未写入 `g_last_bridge_create_error`；`rtx_ngx_bridge_last_error(nullptr)`（约 `bridge_exports.cpp:862-870`）于是回退到 `kSdkMissingDiagnostic`（约 `bridge_exports.cpp:570-572`）。
- **solutions_tried**：未修复。修复方向：每次 create 失败时将 `impl->error` 复制到 `g_last_bridge_create_error`（约 `bridge_exports.cpp:811-830`），并为 `validConfig` 失败补充测试。验收中以 `--resolution 4k`（输出=输入）绕过，转码通过。


